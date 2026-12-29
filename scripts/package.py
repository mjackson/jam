#!/usr/bin/env python3
"""Assemble and smoke-test a relocatable native `jam` release archive.

Builds from a clean release-only workspace copy so local caches and dev tools
never leak into releases.
"""

from __future__ import annotations

import gzip
import hashlib
import http.client
import os
from pathlib import Path
import platform
import re
import shlex
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from lib.changes import get_current_version  # noqa: E402

SUPPORTED_TARGETS: frozenset[str] = frozenset(
    {"darwin-arm64", "linux-x64", "linux-arm64"}
)
RELEASE_PACKAGES: tuple[str, ...] = ("web", "ts", "compiler", "runtime", "cli")
BUILD_TIMEOUT_SEC = 600
SMOKE_TIMEOUT_SEC = 60
IGNORED_BASENAMES: frozenset[str] = frozenset({".blood", ".cache", ".DS_Store"})
IGNORED_SUFFIXES: tuple[str, ...] = (".o", ".a", ".jam", ".ll", ".dylib", ".so")
REQUIRED_BLOOD_NOTICES: tuple[str, ...] = (
    "LICENSE",
    "THIRD-PARTY-NOTICES.md",
    "UNICODE-LICENSE.txt",
)


def _detect_target() -> str:
    if sys.platform == "darwin":
        os_name = "darwin"
    elif sys.platform.startswith("linux"):
        os_name = "linux"
    else:
        os_name = sys.platform

    machine = platform.machine().lower()
    if machine in ("arm64", "aarch64"):
        arch = "arm64"
    elif machine in ("x86_64", "amd64"):
        arch = "x64"
    else:
        arch = machine

    target = f"{os_name}-{arch}"
    if target not in SUPPORTED_TARGETS:
        supported = ", ".join(sorted(SUPPORTED_TARGETS))
        raise RuntimeError(
            f'Unsupported host target "{target}". Supported release targets: {supported}.'
        )
    return target


def _parse_toolchain_version(workspace_path: Path) -> str:
    text = workspace_path.read_text(encoding="utf-8")
    match = re.search(r'toolchain:\s*"([^"]+)"', text)
    if not match:
        raise RuntimeError("Could not find toolchain version in workspace.blood")
    return match.group(1)


def _find_in_path(executable: str) -> str | None:
    path_env = os.environ.get("PATH", "")
    for directory in path_env.split(os.pathsep):
        if not directory:
            continue
        candidate = Path(directory) / executable
        if candidate.is_file() and os.access(candidate, os.X_OK):
            return str(candidate)
    return None


def _locate_blood(toolchain_version: str) -> str:
    env_blood = os.environ.get("BLOOD")
    if env_blood:
        if "/" in env_blood:
            if not Path(env_blood).exists():
                raise RuntimeError(f"BLOOD binary not found at {env_blood}")
            return os.path.realpath(env_blood)
        found = _find_in_path(env_blood)
        if not found:
            raise RuntimeError(
                f'BLOOD="{env_blood}" was not found as an executable in PATH.'
            )
        return os.path.realpath(found)

    home = Path.home()
    candidates = [
        _find_in_path("blood"),
        str(home / ".blood" / "bin" / "blood"),
        str(home / ".blood" / "toolchains" / f"v{toolchain_version}" / "blood"),
    ]
    for candidate in candidates:
        if candidate and Path(candidate).exists():
            return os.path.realpath(candidate)
    raise RuntimeError(
        f"Could not locate blood compiler (toolchain {toolchain_version}). "
        "Set BLOOD=/path/to/blood."
    )


def _locate_blood_home(blood_bin: str, toolchain_version: str) -> Path:
    def has_all(directory: Path) -> bool:
        return all((directory / name).exists() for name in REQUIRED_BLOOD_NOTICES)

    env_home = os.environ.get("BLOOD_HOME")
    if env_home:
        home_path = Path(env_home)
        if not has_all(home_path):
            raise RuntimeError(
                f'BLOOD_HOME="{env_home}" is missing one of: '
                f"{', '.join(REQUIRED_BLOOD_NOTICES)}"
            )
        return home_path

    bin_dir = Path(blood_bin).parent
    candidates = [
        bin_dir,
        bin_dir.parent.resolve(),
        Path.home() / ".blood" / "toolchains" / f"v{toolchain_version}",
    ]
    for candidate in candidates:
        if has_all(candidate):
            return candidate
    raise RuntimeError(
        f"Could not locate Blood {', '.join(REQUIRED_BLOOD_NOTICES)} near {blood_bin}. "
        "Set BLOOD_HOME."
    )


def _locate_clang_dir(excluded_dir: str) -> str:
    clang_path = _find_in_path("clang")
    if not clang_path:
        raise RuntimeError(
            "System clang is required for the relocated `jam build` smoke test."
        )
    real_clang_dir = os.path.realpath(os.path.dirname(clang_path))
    raw_clang_dir = os.path.dirname(clang_path)
    resolved_excluded = os.path.realpath(excluded_dir)
    # Avoid leaking the Blood toolchain directory into the smoke test PATH.
    if real_clang_dir == resolved_excluded or raw_clang_dir == resolved_excluded:
        raise RuntimeError(
            "Resolved clang directory unexpectedly matches Blood toolchain directory."
        )
    return raw_clang_dir


def _get_ephemeral_port() -> int:
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as sock:
        sock.bind(("127.0.0.1", 0))
        return int(sock.getsockname()[1])


def _http_get(
    port: int, path: str, headers: dict[str, str] | None = None
) -> tuple[int, dict[str, str], str]:
    conn = http.client.HTTPConnection("127.0.0.1", port, timeout=1.0)
    try:
        conn.request("GET", path, headers=headers or {})
        resp = conn.getresponse()
        body = resp.read().decode("utf-8", errors="replace")
        resp_headers = {k.lower(): v for k, v in resp.getheaders()}
        return resp.status, resp_headers, body
    finally:
        conn.close()


def _drain_stream(stream, chunks: list[bytes]) -> None:
    try:
        while True:
            data = stream.read(4096)
            if not data:
                break
            chunks.append(data)
    finally:
        stream.close()


def _stop_child(proc: subprocess.Popen[bytes]) -> None:
    if proc.poll() is not None:
        return
    proc.terminate()
    try:
        proc.wait(timeout=3.0)
    except subprocess.TimeoutExpired:
        proc.kill()
        proc.wait()


def _wait_for_http(
    proc: subprocess.Popen[bytes],
    stderr_chunks: list[bytes],
    err_thread: threading.Thread,
    port: int,
    path: str,
    *,
    headers: dict[str, str] | None = None,
    label: str,
    timeout_sec: float = 8.0,
) -> tuple[int, dict[str, str], str]:
    deadline = time.monotonic() + timeout_sec
    while time.monotonic() < deadline:
        if proc.poll() is not None:
            err_thread.join(timeout=1.0)
            err = b"".join(stderr_chunks).decode("utf-8", errors="replace")
            raise RuntimeError(f"{label} exited early ({proc.returncode}): {err}")
        try:
            return _http_get(port, path, headers=headers)
        except (OSError, http.client.HTTPException):
            time.sleep(0.025)
    err = b"".join(stderr_chunks).decode("utf-8", errors="replace")
    raise RuntimeError(f"{label} on port {port} did not respond in time: {err}")


def _ignore_build_artifacts(_directory: str, names: list[str]) -> set[str]:
    ignored: set[str] = set()
    for name in names:
        if name in IGNORED_BASENAMES or name.endswith(IGNORED_SUFFIXES):
            ignored.add(name)
    return ignored


def _smoke_test(
    *,
    test_dir: Path,
    name: str,
    version: str,
    blood_bin: str,
    clang_dir: str,
) -> None:
    checkout = test_dir / name
    executable = checkout / "bin" / "jam"
    bin_dir = str(executable.parent)
    cwd = test_dir / "app"
    cwd.mkdir(parents=True, exist_ok=True)

    base_env: dict[str, str] = {"HOME": str(test_dir), "TMPDIR": str(test_dir)}
    for key in ("DEVELOPER_DIR", "SDKROOT"):
        if os.environ.get(key):
            base_env[key] = os.environ[key]

    def run(
        args: list[str],
        *,
        expected: int = 0,
        env_path: str = "",
        via_path: bool = False,
    ) -> subprocess.CompletedProcess[str]:
        env = dict(base_env, PATH=env_path)
        if via_path:
            cmd_bin = shutil.which("jam", path=env_path)
            if not cmd_bin:
                raise RuntimeError(f"Could not find 'jam' in PATH={env_path!r}")
            argv = ["jam", *args]
            exe: str | None = cmd_bin
        else:
            argv = [str(executable), *args]
            exe = None
        proc = subprocess.run(
            argv,
            executable=exe,
            cwd=cwd,
            env=env,
            capture_output=True,
            text=True,
            timeout=SMOKE_TIMEOUT_SEC,
            check=False,
        )
        if proc.returncode != expected:
            raise AssertionError(
                f"Expected exit {expected} from {args}, got {proc.returncode}: "
                f"{proc.stderr or proc.stdout}"
            )
        return proc

    if run(["--version"]).stdout.strip() != f"jam {version}":
        raise AssertionError("Direct --version output mismatch")
    if run(["--version"], env_path=bin_dir, via_path=True).stdout.strip() != f"jam {version}":
        raise AssertionError("PATH --version output mismatch")
    if not re.search(r"usage:\s*jam", run(["--help"]).stdout):
        raise AssertionError("--help output missing usage banner")

    worker_path = cwd / "worker.ts"
    worker_path.write_text(
        "\n".join(
            [
                "export default {",
                "  async fetch(req: Request): Promise<Response> {",
                '    if (req.url === "/health") {',
                '      return new Response("ok", { status: 200 });',
                "    }",
                '    return new Response("hello from relocated jam: " + req.url, { status: 200 });',
                "  },",
                "};",
                "",
            ]
        ),
        encoding="utf-8",
    )

    resolved_blood_dir = os.path.realpath(os.path.dirname(blood_bin))
    build_path_entries = [bin_dir, clang_dir]
    for sys_dir in ("/usr/bin", "/bin"):
        if (
            Path(sys_dir).exists()
            and os.path.realpath(sys_dir) != resolved_blood_dir
            and sys_dir not in build_path_entries
        ):
            build_path_entries.append(sys_dir)
    build_result = run(
        ["build", "worker.ts", "-o", "worker.jam"],
        env_path=os.pathsep.join(build_path_entries),
        via_path=True,
    )
    if "built worker.jam" not in build_result.stdout:
        raise AssertionError(f"Unexpected build stdout: {build_result.stdout!r}")
    if not (cwd / "worker.jam").exists():
        raise AssertionError("Expected worker.jam output")

    # Single-worker serve smoke test with zero clang in PATH.
    port = _get_ephemeral_port()
    srv_env = dict(base_env, PATH=bin_dir)
    jam_in_path = shutil.which("jam", path=bin_dir)
    if not jam_in_path:
        raise RuntimeError(f"Could not find 'jam' in PATH={bin_dir!r}")
    srv = subprocess.Popen(
        ["jam", "serve", "worker.jam", "--port", str(port)],
        executable=jam_in_path,
        cwd=cwd,
        env=srv_env,
        stdin=subprocess.DEVNULL,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.PIPE,
    )
    srv_err: list[bytes] = []
    err_thread = threading.Thread(target=_drain_stream, args=(srv.stderr, srv_err), daemon=True)
    err_thread.start()
    try:
        status, _headers, body = _wait_for_http(
            srv, srv_err, err_thread, port, "/health", label="relocated jam serve"
        )
        if status != 200 or body != "ok":
            raise AssertionError(f"Unexpected /health response: {status} {body!r}")

        status, headers, body = _http_get(port, "/smoke")
        if status != 200 or "/smoke" not in body:
            raise AssertionError(f"Unexpected /smoke response: {status} {body!r}")
        if not headers.get("date"):
            raise AssertionError("Expected RFC 7231 Date header on response")
    finally:
        _stop_child(srv)
        err_thread.join(timeout=2.0)

    # Multi-tenant jam.json smoke test with zero clang in PATH (precompiled .jam).
    cfg_port = _get_ephemeral_port()
    (cwd / "jam.json").write_text(
        "\n".join(
            [
                "{",
                "  // Multi-tenant JSONC smoke config",
                f'  "port": {cfg_port},',
                '  "max_cpu": "100ms",',
                '  "workers": {',
                '    "api": {',
                '      "main": "worker.jam",',
                '      "routes": [{ "host": "api.local", "path_prefix": "/v1", "strip_prefix": true }],',
                "    },",
                "  },",
                "}",
                "",
            ]
        ),
        encoding="utf-8",
    )
    cfg_srv = subprocess.Popen(
        ["jam", "serve"],
        executable=jam_in_path,
        cwd=cwd,
        env=srv_env,
        stdin=subprocess.DEVNULL,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.PIPE,
    )
    cfg_err: list[bytes] = []
    cfg_thread = threading.Thread(target=_drain_stream, args=(cfg_srv.stderr, cfg_err), daemon=True)
    cfg_thread.start()
    try:
        status, headers, body = _wait_for_http(
            cfg_srv,
            cfg_err,
            cfg_thread,
            cfg_port,
            "/v1/health",
            headers={"Host": "api.local"},
            label="relocated jam serve (jam.json)",
        )
        if status != 200 or body != "ok":
            raise AssertionError(f"Unexpected /v1/health response: {status} {body!r}")
        if not headers.get("date"):
            raise AssertionError("Expected Date header from jam.json server")

        miss_status, _miss_headers, _miss_body = _http_get(
            cfg_port, "/", headers={"Host": "unknown.local"}
        )
        if miss_status != 404:
            raise AssertionError(f"Expected 404 for unknown.local, got {miss_status}")
    finally:
        _stop_child(cfg_srv)
        cfg_thread.join(timeout=2.0)

    print(
        "Relocated jam binary passed version, help, PATH lookup, build, "
        "single-worker, and jam.json serve smoke tests."
    )


def _setup_macos_static_openssl(temp: Path, build_env: dict[str, str]) -> None:
    openssl_prefix = ""
    try:
        proc = subprocess.run(
            ["brew", "--prefix", "openssl@3"],
            capture_output=True,
            text=True,
            check=False,
        )
        if proc.returncode == 0:
            openssl_prefix = proc.stdout.strip()
    except OSError:
        pass

    if not openssl_prefix or not (Path(openssl_prefix) / "lib" / "libcrypto.a").exists():
        for cand in ("/opt/homebrew/opt/openssl@3", "/usr/local/opt/openssl@3"):
            if (Path(cand) / "lib" / "libcrypto.a").exists():
                openssl_prefix = cand
                break

    if not openssl_prefix or not (Path(openssl_prefix) / "lib" / "libcrypto.a").exists():
        raise RuntimeError(
            "Could not locate OpenSSL 3 static libcrypto.a on macOS. "
            "Install via `brew install openssl@3`."
        )

    static_lib_dir = temp / "openssl-static-lib"
    static_lib_dir.mkdir(parents=True, exist_ok=True)
    (static_lib_dir / "libcrypto.a").symlink_to(
        Path(openssl_prefix) / "lib" / "libcrypto.a"
    )
    inc_dir = str(Path(openssl_prefix) / "include")
    q_inc = shlex.quote(inc_dir)
    q_lib = shlex.quote(str(static_lib_dir))

    cc_wrap = temp / "blood-cc-static.sh"
    ld_wrap = temp / "blood-ld-static.sh"
    cc_wrap.write_text(
        "\n".join(
            [
                "#!/usr/bin/env bash",
                "set -euo pipefail",
                'REAL_CLANG="/usr/bin/clang"',
                'if [ ! -x "$REAL_CLANG" ]; then REAL_CLANG="$(command -v clang)"; fi',
                "HAS_C=0; HAS_LC=0",
                'for a in "$@"; do',
                '  if [ "$a" = "-c" ]; then HAS_C=1; elif [ "$a" = "-lcrypto" ]; then HAS_LC=1; fi',
                "done",
                "EXTRA=()",
                f'if [ "$HAS_C" = "1" ]; then EXTRA+=("-isystem" {q_inc}); fi',
                f'if [ "$HAS_LC" = "1" ]; then EXTRA+=("-L"{q_lib}); fi',
                'if [ "${#EXTRA[@]}" -gt 0 ]; then exec "$REAL_CLANG" "${EXTRA[@]}" "$@"; fi',
                'exec "$REAL_CLANG" "$@"',
                "",
            ]
        ),
        encoding="utf-8",
    )
    ld_wrap.write_text(
        "\n".join(
            [
                "#!/usr/bin/env bash",
                "set -euo pipefail",
                "HAS_LC=0",
                'for a in "$@"; do if [ "$a" = "-lcrypto" ]; then HAS_LC=1; break; fi; done',
                f'if [ "$HAS_LC" = "1" ]; then exec /usr/bin/ld "-L"{q_lib} "$@"; fi',
                'exec /usr/bin/ld "$@"',
                "",
            ]
        ),
        encoding="utf-8",
    )
    cc_wrap.chmod(0o755)
    ld_wrap.chmod(0o755)
    build_env.pop("CPATH", None)
    build_env.pop("LIBRARY_PATH", None)
    build_env["BLOOD_CC"] = str(cc_wrap)
    build_env["BLOOD_LD"] = str(ld_wrap)


def main(argv: list[str]) -> int:
    version = get_current_version()
    if not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+", version):
        raise RuntimeError(f"Invalid version: {version!r}")

    target = _detect_target()
    toolchain_version = _parse_toolchain_version(Path("workspace.blood"))
    tool = _locate_blood(toolchain_version)
    blood_home = _locate_blood_home(tool, toolchain_version)
    clang_dir = _locate_clang_dir(os.path.dirname(tool))

    stage_path: Path | None = None
    if "--stage" in argv:
        stage_idx = argv.index("--stage")
        stage_arg = argv[stage_idx + 1] if stage_idx + 1 < len(argv) else ""
        if not stage_arg or stage_arg.startswith("-"):
            raise RuntimeError("Missing path argument for --stage")
        stage_path = Path(stage_arg).resolve()

    name = f"jam-{version}-{target}"
    dist = Path(".cache/dist").resolve()
    dist.mkdir(parents=True, exist_ok=True)
    temp = Path(tempfile.mkdtemp(prefix=".build-", dir=dist))
    test_dir = Path(tempfile.mkdtemp(prefix="jam-install-"))
    root = temp / name
    bin_path = root / "bin" / "jam"
    files = ["bin/jam"]

    def put(rel_file: str, data: bytes) -> None:
        dest = root / rel_file
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(data)
        files.append(rel_file)

    try:
        bin_path.parent.mkdir(parents=True, exist_ok=True)

        # Build from a clean release-only workspace copy so tools/* and local caches
        # never influence object ordering or leak into the packaged binary.
        build_dir = temp / "source"
        (build_dir / "packages").mkdir(parents=True, exist_ok=True)
        release_workspace = "\n".join(
            [
                "Workspace {",
                f'    toolchain: "{toolchain_version}"',
                "    members: [",
                *[f'        "packages/{pkg}",' for pkg in RELEASE_PACKAGES],
                "    ]",
                "}",
                "",
            ]
        )
        (build_dir / "workspace.blood").write_text(release_workspace, encoding="utf-8")
        if Path("package.lock").exists():
            shutil.copy2("package.lock", build_dir / "package.lock")
        for pkg in RELEASE_PACKAGES:
            shutil.copytree(
                Path("packages") / pkg,
                build_dir / "packages" / pkg,
                symlinks=True,
                ignore=_ignore_build_artifacts,
            )

        build_env = dict(os.environ)
        if sys.platform == "darwin":
            _setup_macos_static_openssl(temp, build_env)

        subprocess.run(
            [
                tool,
                "build",
                "--release",
                "--lto",
                "thin",
                "--opt",
                "3",
                "jam.main",
                "-o",
                str(bin_path),
            ],
            cwd=build_dir,
            env=build_env,
            timeout=BUILD_TIMEOUT_SEC,
            check=True,
        )

        if sys.platform == "darwin":
            otool_out = subprocess.check_output(["otool", "-L", str(bin_path)], text=True)
            for line in otool_out.splitlines()[1:]:
                trimmed = line.strip()
                if not trimmed:
                    continue
                if "/opt/homebrew/" in trimmed or "/usr/local/" in trimmed:
                    raise RuntimeError(
                        f"Packaged macOS binary links non-system library: {trimmed}"
                    )

        put("share/doc/jam/LICENSE", Path("LICENSE").read_bytes())
        put("share/doc/jam/README.md", Path("README.md").read_bytes())
        put(
            "share/doc/jam/THIRD-PARTY-NOTICES.md",
            Path("THIRD-PARTY-NOTICES.md").read_bytes(),
        )
        put("share/doc/jam/ROADMAP.md", Path("ROADMAP.md").read_bytes())
        put("share/doc/jam/blood/LICENSE", (blood_home / "LICENSE").read_bytes())
        put(
            "share/doc/jam/blood/THIRD-PARTY-NOTICES.md",
            (blood_home / "THIRD-PARTY-NOTICES.md").read_bytes(),
        )
        put(
            "share/doc/jam/blood/UNICODE-LICENSE.txt",
            (blood_home / "UNICODE-LICENSE.txt").read_bytes(),
        )
        put(
            "share/doc/jam/quickjs-ng/LICENSE",
            Path("packages/runtime/vendor/quickjs-ng/LICENSE").read_bytes(),
        )

        for rel_file in files:
            full = root / rel_file
            full.chmod(0o755 if rel_file == "bin/jam" else 0o644)
            os.utime(full, (0, 0))

        tar_ver = subprocess.check_output(["tar", "--version"], text=True)
        if "bsdtar" in tar_ver:
            tar_flags = [
                "--no-xattrs",
                "--no-mac-metadata",
                "--uid",
                "0",
                "--gid",
                "0",
                "--uname",
                "root",
                "--gname",
                "root",
            ]
        else:
            tar_flags = ["--owner=0", "--group=0", "--numeric-owner"]

        tar_env = dict(os.environ, COPYFILE_DISABLE="1")
        tar_bytes = subprocess.check_output(
            [
                "tar",
                "--format",
                "ustar",
                *tar_flags,
                "-cf",
                "-",
                *[f"{name}/{f}" for f in sorted(files)],
            ],
            cwd=temp,
            env=tar_env,
            timeout=SMOKE_TIMEOUT_SEC,
        )
        archive = f"{name}.tar.gz"
        gz_bytes = gzip.compress(tar_bytes, compresslevel=9, mtime=0)
        (temp / archive).write_bytes(gz_bytes)
        subprocess.run(
            ["tar", "-xzf", str(temp / archive), "-C", str(test_dir)],
            timeout=SMOKE_TIMEOUT_SEC,
            check=True,
        )
        extracted = os.listdir(test_dir)
        if extracted != [name]:
            raise AssertionError(
                f"Expected single extracted dir [{name!r}], got {extracted!r}"
            )

        _smoke_test(
            test_dir=test_dir,
            name=name,
            version=version,
            blood_bin=tool,
            clang_dir=clang_dir,
        )

        if stage_path is not None:
            stage_path.parent.mkdir(parents=True, exist_ok=True)
            stage_tmp = Path(f"{stage_path}.tmp-{os.getpid()}")
            shutil.copy2(test_dir / name / "bin" / "jam", stage_tmp)
            stage_tmp.chmod(0o755)
            os.replace(stage_tmp, stage_path)

        digest = hashlib.sha256(gz_bytes).hexdigest()
        (temp / f"{archive}.sha256").write_text(
            f"{digest}  {archive}\n", encoding="utf-8"
        )
        for out_name in (archive, f"{archive}.sha256"):
            os.replace(temp / out_name, dist / out_name)
        print(f"{digest} {dist / archive}")
        return 0
    finally:
        shutil.rmtree(temp, ignore_errors=True)
        shutil.rmtree(test_dir, ignore_errors=True)


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
