#!/usr/bin/env python3
"""Assemble and smoke-test a relocatable native `jam` release archive.

Builds from a clean release-only workspace copy so local caches and dev tools
never leak into releases.
"""

from __future__ import annotations

import argparse
import gzip
import io
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import sys
import tarfile
import tempfile

_SCRIPTS_DIR = str(Path(__file__).resolve().parent)
if _SCRIPTS_DIR not in sys.path:
    sys.path.insert(0, _SCRIPTS_DIR)
from lib.changes import get_current_version  # noqa: E402
from lib.common import (  # noqa: E402
    ManagedProcess,
    free_port,
    host_target,
    http_request,
    parse_toolchain_version,
    resolve_darwin_openssl_prefix,
    sha256_bytes,
)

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
    target = host_target()
    if target not in SUPPORTED_TARGETS:
        supported = ", ".join(sorted(SUPPORTED_TARGETS))
        raise RuntimeError(
            f'Unsupported host target "{target}". Supported release targets: {supported}.'
        )
    return target


def _which(executable: str) -> str | None:
    raw = os.environ.get("PATH", "")
    sanitized = os.pathsep.join(
        os.path.abspath(d) for d in raw.split(os.pathsep) if d
    )
    if not sanitized:
        return None
    return shutil.which(executable, path=sanitized)


def _locate_blood(toolchain_version: str) -> str:
    env_blood = os.environ.get("BLOOD")
    if env_blood:
        if "/" in env_blood:
            if not Path(env_blood).exists():
                raise RuntimeError(f"BLOOD binary not found at {env_blood}")
            return os.path.realpath(env_blood)
        found = _which(env_blood)
        if not found:
            raise RuntimeError(
                f'BLOOD="{env_blood}" was not found as an executable in PATH.'
            )
        return os.path.realpath(found)

    home = Path.home()
    candidates = [
        _which("blood"),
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
    clang_path = _which("clang")
    if not clang_path:
        raise RuntimeError(
            "System clang is required for the relocated `jam build` smoke test."
        )
    real_clang_dir = os.path.realpath(os.path.dirname(clang_path))
    raw_clang_dir = os.path.abspath(os.path.dirname(clang_path))
    resolved_excluded = os.path.realpath(excluded_dir)
    # Avoid leaking the Blood toolchain directory into the smoke test PATH.
    if real_clang_dir == resolved_excluded or raw_clang_dir == resolved_excluded:
        raise RuntimeError(
            "Resolved clang directory unexpectedly matches Blood toolchain directory."
        )
    return raw_clang_dir


def _ignore_build_artifacts(_directory: str, names: list[str]) -> set[str]:
    return {
        name for name in names if name in IGNORED_BASENAMES or name.endswith(IGNORED_SUFFIXES)
    }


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
    port = free_port()
    srv_env = dict(base_env, PATH=bin_dir)
    jam_in_path = shutil.which("jam", path=bin_dir)
    if not jam_in_path:
        raise RuntimeError(f"Could not find 'jam' in PATH={bin_dir!r}")
    with ManagedProcess(
        ["jam", "serve", "worker.jam", "--port", str(port)],
        executable=jam_in_path,
        cwd=cwd,
        env=srv_env,
    ) as srv:
        status, _headers, body = srv.wait_for_http(
            port, "/health", label="relocated jam serve"
        )
        if status != 200 or body != "ok":
            raise AssertionError(f"Unexpected /health response: {status} {body!r}")

        status, headers, body = http_request(port, "/smoke", timeout=1.0)
        if status != 200 or "/smoke" not in body:
            raise AssertionError(f"Unexpected /smoke response: {status} {body!r}")
        if not headers.get("date"):
            raise AssertionError("Expected RFC 7231 Date header on response")

    # Multi-tenant jam.json smoke test with zero clang in PATH (precompiled .jam).
    cfg_port = free_port()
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
    with ManagedProcess(
        ["jam", "serve"],
        executable=jam_in_path,
        cwd=cwd,
        env=srv_env,
    ) as cfg_srv:
        status, headers, body = cfg_srv.wait_for_http(
            cfg_port,
            "/v1/health",
            headers={"Host": "api.local"},
            label="relocated jam serve (jam.json)",
        )
        if status != 200 or body != "ok":
            raise AssertionError(f"Unexpected /v1/health response: {status} {body!r}")
        if not headers.get("date"):
            raise AssertionError("Expected Date header from jam.json server")

        miss_status, _miss_headers, _miss_body = http_request(
            cfg_port, "/", headers={"Host": "unknown.local"}, timeout=1.0
        )
        if miss_status != 404:
            raise AssertionError(f"Expected 404 for unknown.local, got {miss_status}")

    print(
        "Relocated jam binary passed version, help, PATH lookup, build, "
        "single-worker, and jam.json serve smoke tests."
    )


def _setup_macos_static_openssl(temp: Path, build_env: dict[str, str]) -> None:
    openssl_prefix = resolve_darwin_openssl_prefix(
        required_path="lib/libcrypto.a", prefer_brew=True
    )
    libssl_a = openssl_prefix / "lib" / "libssl.a"
    if not libssl_a.is_file():
        raise FileNotFoundError(f"Expected OpenSSL static archive at {libssl_a}")
    static_lib_dir = temp / "openssl-static-lib"
    static_lib_dir.mkdir(parents=True, exist_ok=True)
    (static_lib_dir / "libcrypto.a").symlink_to(openssl_prefix / "lib" / "libcrypto.a")
    (static_lib_dir / "libssl.a").symlink_to(libssl_a)
    q_inc = shlex.quote(str(openssl_prefix / "include"))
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
                '  if [ "$a" = "-c" ] || [ "$a" = "-E" ]; then HAS_C=1; elif [ "$a" = "-lcrypto" ]; then HAS_LC=1; fi',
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
                f'if [ "$HAS_LC" = "1" ]; then exec /usr/bin/ld -dead_strip "-L"{q_lib} "$@"; fi',
                'exec /usr/bin/ld -dead_strip "$@"',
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


def _strip_release_binary(bin_path: Path) -> None:
    strip_bin = _which("strip")
    if sys.platform == "darwin":
        if strip_bin:
            subprocess.run([strip_bin, str(bin_path)], check=True)
        codesign_bin = _which("codesign")
        if codesign_bin:
            subprocess.run(
                [codesign_bin, "--force", "--sign", "-", str(bin_path)], check=True
            )
    elif sys.platform.startswith("linux"):
        if strip_bin:
            subprocess.run([strip_bin, "--strip-all", str(bin_path)], check=True)


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(
        description="Assemble and smoke-test a relocatable native jam release archive.",
        allow_abbrev=False,
    )
    parser.add_argument(
        "--stage",
        default=None,
        help="Optional destination path to copy the verified jam binary.",
    )
    args = parser.parse_args(argv)
    if args.stage is not None and (not args.stage or args.stage.startswith("-")):
        raise RuntimeError("Missing or invalid path argument for --stage")
    stage_path: Path | None = Path(args.stage).resolve() if args.stage else None

    version = get_current_version()
    if not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+", version):
        raise RuntimeError(f"Invalid version: {version!r}")

    target = _detect_target()
    toolchain_version = parse_toolchain_version(Path("workspace.blood"))
    tool = _locate_blood(toolchain_version)
    blood_home = _locate_blood_home(tool, toolchain_version)
    clang_dir = _locate_clang_dir(os.path.dirname(tool))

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

        _strip_release_binary(bin_path)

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

        gz_buf = io.BytesIO()
        with gzip.GzipFile(fileobj=gz_buf, mode="wb", compresslevel=9, mtime=0) as gz:
            with tarfile.open(fileobj=gz, mode="w", format=tarfile.USTAR_FORMAT) as tf:
                for rel_file in sorted(files):
                    data = (root / rel_file).read_bytes()
                    info = tarfile.TarInfo(name=f"{name}/{rel_file}")
                    info.size = len(data)
                    info.mode = 0o755 if rel_file == "bin/jam" else 0o644
                    info.uid = 0
                    info.gid = 0
                    info.uname = "root"
                    info.gname = "root"
                    info.mtime = 0
                    tf.addfile(info, io.BytesIO(data))
        archive = f"{name}.tar.gz"
        gz_bytes = gz_buf.getvalue()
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

        digest = sha256_bytes(gz_bytes)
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
