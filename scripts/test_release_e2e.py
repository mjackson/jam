#!/usr/bin/env python3
"""End-to-end verification of a packaged native `jam` release archive and `npm` wrapper.

Exercises the actual `--release --lto thin --opt 3` shipping artifact:
  1. Verifies `.tar.gz` checksum, archive structure, license/notice files, and `--version`.
  2. Runs all 4 `examples/` end-to-end (direct `jam serve <entry.ts>` and prebuilt
     `jam build` -> `jam inspect --json` -> `jam serve <out.jam>` with zero `clang` in PATH).
  3. Runs a real CLI resilience & isolation test (multi-tenant `jam.json`, CPU timeout 408,
     memory limit 507, SSRF outbound block, and healthy sibling recovery).
  4. Optionally (or required with `--require-npm`) packs `npm/`, serves the archive +
     `SHA256SUMS.txt` over localhost HTTP, asserts corrupted checksums are rejected, installs
     via `npm install`, and runs `jam --version` and `jam build` through `npm/bin/jam.mjs`.
"""

from __future__ import annotations

import argparse
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile
import threading
import time

_SCRIPTS_DIR = str(Path(__file__).resolve().parent)
if _SCRIPTS_DIR not in sys.path:
    sys.path.insert(0, _SCRIPTS_DIR)
from lib.changes import BASELINE_VERSIONS, get_current_version  # noqa: E402
from lib.common import (  # noqa: E402
    ManagedProcess,
    free_port,
    host_target,
    http_request,
    run_checked,
    sha256_file,
)

REPO_ROOT = Path(__file__).resolve().parent.parent
REQUIRED_ARCHIVE_DOCS: tuple[str, ...] = (
    "share/doc/jam/LICENSE",
    "share/doc/jam/README.md",
    "share/doc/jam/THIRD-PARTY-NOTICES.md",
    "share/doc/jam/blood/LICENSE",
    "share/doc/jam/blood/THIRD-PARTY-NOTICES.md",
    "share/doc/jam/blood/UNICODE-LICENSE.txt",
    "share/doc/jam/quickjs-ng/LICENSE",
)
REQUIRED_NPM_PACK_FILES: tuple[str, ...] = (
    "package/package.json",
    "package/bin/install.mjs",
    "package/bin/jam.mjs",
    "package/README.md",
    "package/LICENSE",
    "package/THIRD-PARTY-NOTICES.md",
)


def _system_build_path(bin_dir: str) -> str:
    clang_path = shutil.which("clang")
    if not clang_path:
        raise RuntimeError("System clang is required for release E2E build checks.")
    entries = [bin_dir, os.path.abspath(os.path.dirname(clang_path))]
    for sys_dir in ("/usr/bin", "/bin"):
        if Path(sys_dir).exists() and sys_dir not in entries:
            entries.append(sys_dir)
    return os.pathsep.join(entries)


def _base_env(home_dir: Path, path_val: str) -> dict[str, str]:
    env = {"HOME": str(home_dir), "TMPDIR": str(home_dir), "PATH": path_val}
    for key in ("DEVELOPER_DIR", "SDKROOT"):
        if os.environ.get(key):
            env[key] = os.environ[key]
    return env


def _verify_archive_and_extract(
    archive_path: Path,
    version: str,
    target: str,
    extract_dir: Path,
    *,
    require_sha_sidecar: bool = True,
) -> Path:
    if not archive_path.is_file():
        raise RuntimeError(f"Release archive not found: {archive_path} (run `make package` first)")

    actual_sha = sha256_file(archive_path)
    sha_file = Path(f"{archive_path}.sha256")
    if sha_file.is_file():
        expected_line = sha_file.read_text(encoding="utf-8").strip()
        expected_parts = expected_line.split()
        if (
            len(expected_parts) != 2
            or expected_parts[0].lower() != actual_sha
            or expected_parts[1].lstrip("*") != archive_path.name
        ):
            raise AssertionError(
                f"Invalid or mismatched sidecar {sha_file}: expected "
                f"'{actual_sha}  {archive_path.name}', got {expected_line!r}"
            )
    elif require_sha_sidecar:
        raise AssertionError(f"Missing SHA-256 sidecar file: {sha_file}")

    stem = f"jam-{version}-{target}"
    extract_dir.mkdir(parents=True, exist_ok=True)
    subprocess.run(
        ["tar", "-xzf", str(archive_path), "-C", str(extract_dir)],
        timeout=60,
        check=True,
    )
    root = extract_dir / stem
    jam_bin = root / "bin" / "jam"
    if not jam_bin.is_file():
        raise AssertionError(f"Extracted archive missing {stem}/bin/jam")
    for rel in REQUIRED_ARCHIVE_DOCS:
        if not (root / rel).is_file():
            raise AssertionError(f"Extracted archive missing required doc {stem}/{rel}")

    ver_out = run_checked([str(jam_bin), "--version"], timeout=30).decode("utf-8").strip()
    if ver_out != f"jam {version}":
        raise AssertionError(f"Expected 'jam {version}', got {ver_out!r}")
    help_out = run_checked([str(jam_bin), "--help"], timeout=30).decode("utf-8")
    if "usage: jam" not in help_out:
        raise AssertionError("--help missing usage banner")

    print(f"  [PASS] archive integrity & notices ({archive_path.name}, sha256={actual_sha[:12]})")
    return jam_bin


def _test_examples(jam_bin: Path, tmp_dir: Path) -> None:
    bin_dir = str(jam_bin.parent)
    home_dir = tmp_dir / "examples-home"
    home_dir.mkdir(parents=True, exist_ok=True)
    build_env = _base_env(home_dir, _system_build_path(bin_dir))
    serve_only_env = _base_env(home_dir, bin_dir)  # zero clang / zero blood
    out_dir = tmp_dir / "examples-out"
    out_dir.mkdir(parents=True, exist_ok=True)

    # 1. examples/hello/worker.ts — direct TS serve + build -> inspect -> serve .jam (zero clang)
    hello_src = REPO_ROOT / "examples" / "hello" / "worker.ts"
    port = free_port()
    with ManagedProcess(
        [str(jam_bin), "serve", str(hello_src), "--port", str(port)],
        cwd=REPO_ROOT,
        env=build_env,
    ) as srv:
        st, _h, body = srv.wait_for_http(port, "/health", timeout=15.0, label="examples/hello ts")
        assert st == 200 and body == "ok", f"hello /health: {st} {body!r}"
        st, _h, body = http_request(port, "/world")
        assert st == 200 and body == "Hello from jam! You requested /world", f"hello /world: {st} {body!r}"

    hello_jam = out_dir / "hello.jam"
    run_checked([str(jam_bin), "build", str(hello_src), "-o", str(hello_jam)], cwd=REPO_ROOT, env=build_env, timeout=60)
    insp = json.loads(run_checked([str(jam_bin), "inspect", str(hello_jam), "--json"], env=serve_only_env, timeout=30))
    assert insp.get("valid") is True and insp.get("abi_version") == 7, f"hello inspect: {insp}"
    port = free_port()
    with ManagedProcess(
        [str(jam_bin), "serve", str(hello_jam), "--port", str(port)],
        cwd=out_dir,
        env=serve_only_env,
    ) as srv:
        st, _h, body = srv.wait_for_http(port, "/built", label="examples/hello jam")
        assert st == 200 and body == "Hello from jam! You requested /built", f"hello jam: {st} {body!r}"

    # 2. examples/aot-compute/worker.ts — verify --explain-aot mode=aot + serve .jam (zero clang)
    compute_src = REPO_ROOT / "examples" / "aot-compute" / "worker.ts"
    compute_jam = out_dir / "aot-compute.jam"
    explain_out = run_checked(
        [str(jam_bin), "build", str(compute_src), "-o", str(compute_jam), "--explain-aot"],
        cwd=REPO_ROOT,
        env=build_env,
        timeout=60,
    ).decode("utf-8", errors="replace")
    assert "mode=aot" in explain_out, f"expected mode=aot for aot-compute, got: {explain_out!r}"
    port = free_port()
    with ManagedProcess(
        [str(jam_bin), "serve", str(compute_jam), "--port", str(port)],
        cwd=out_dir,
        env=serve_only_env,
    ) as srv:
        st, _h, body = srv.wait_for_http(port, "/health", label="examples/aot-compute")
        assert st == 200 and body == "ok", f"aot-compute /health: {st} {body!r}"
        st, _h, body = http_request(port, "/")
        assert st == 200 and json.loads(body) == {"url": "/", "sum": 500500}, f"aot-compute /: {st} {body!r}"

    # 3. examples/web-api/api.ts — direct TS serve with GET query, POST echo, and 404
    webapi_src = REPO_ROOT / "examples" / "web-api" / "api.ts"
    port = free_port()
    with ManagedProcess(
        [str(jam_bin), "serve", str(webapi_src), "--port", str(port)],
        cwd=REPO_ROOT,
        env=build_env,
    ) as srv:
        st, _h, body = srv.wait_for_http(port, "/greet?name=Ada", timeout=15.0, label="examples/web-api")
        assert st == 200 and json.loads(body) == {"greeting": "Hello, Ada!", "encoded": "QWRh"}, f"web-api greet: {st} {body!r}"
        st, _h, body = http_request(port, "/echo", method="POST", body="hello jam")
        assert st == 200 and json.loads(body) == {"bytes": 9, "body": "hello jam"}, f"web-api echo: {st} {body!r}"
        st, _h, body = http_request(port, "/missing")
        assert st == 404 and body == "Not Found", f"web-api missing: {st} {body!r}"

    # 4. examples/multi-file/index.ts — bundle TS + JSON -> inspect -> serve .jam (zero clang)
    multi_src = REPO_ROOT / "examples" / "multi-file" / "index.ts"
    multi_jam = out_dir / "multi-file.jam"
    run_checked([str(jam_bin), "build", str(multi_src), "-o", str(multi_jam)], cwd=REPO_ROOT, env=build_env, timeout=60)
    insp = json.loads(run_checked([str(jam_bin), "inspect", str(multi_jam), "--json"], env=serve_only_env, timeout=30))
    assert insp.get("valid") is True, f"multi-file inspect: {insp}"
    port = free_port()
    with ManagedProcess(
        [str(jam_bin), "serve", str(multi_jam), "--port", str(port)],
        cwd=out_dir,
        env=serve_only_env,
    ) as srv:
        st, _h, body = srv.wait_for_http(port, "/quote?amount=25", label="examples/multi-file")
        assert st == 200 and json.loads(body) == {"service": "pricing", "amount": 25, "total": 27}, f"multi-file quote: {st} {body!r}"

    print("  [PASS] examples E2E (4/4: hello, aot-compute, web-api, multi-file)")


def _test_runtime_isolation(jam_bin: Path, tmp_dir: Path) -> None:
    bin_dir = str(jam_bin.parent)
    iso_dir = tmp_dir / "isolation"
    iso_dir.mkdir(parents=True, exist_ok=True)
    build_env = _base_env(iso_dir, _system_build_path(bin_dir))
    serve_only_env = _base_env(iso_dir, bin_dir)

    # Local sentinel HTTP server that the worker MUST NOT be able to reach (default deny SSRF).
    secret_hits: list[str] = []

    class _SecretHandler(SimpleHTTPRequestHandler):
        def do_GET(self) -> None:
            secret_hits.append(self.path)
            self.send_response(200)
            self.end_headers()
            self.wfile.write(b"TOP_SECRET")

        def log_message(self, _fmt: str, *_args: object) -> None:
            pass

    secret_srv = ThreadingHTTPServer(("127.0.0.1", 0), _SecretHandler)
    secret_port = secret_srv.server_address[1]
    secret_thread = threading.Thread(target=secret_srv.serve_forever, daemon=True)
    secret_thread.start()

    try:
        fault_ts = iso_dir / "fault.ts"
        fault_ts.write_text(
            "\n".join(
                [
                    "export default {",
                    "  async fetch(req: Request): Promise<Response> {",
                    '    if (req.url === "/ok") return new Response("ok", { status: 200 });',
                    '    if (req.url === "/spin") { while (true) {} }',
                    '    if (req.url === "/oom") {',
                    "      const chunks: Uint8Array[] = [];",
                    "      while (true) { chunks.push(new Uint8Array(65536)); }",
                    "    }",
                    '    if (req.url === "/ssrf") {',
                    "      try {",
                    f'        const r = await fetch("http://127.0.0.1:{secret_port}/secret");',
                    '        return new Response("leaked:" + r.status, { status: 200 });',
                    "      } catch (e) {",
                    '        return new Response("blocked:" + String(e), { status: 403 });',
                    "      }",
                    "    }",
                    '    return new Response("not-found", { status: 404 });',
                    "  },",
                    "};",
                    "",
                ]
            ),
            encoding="utf-8",
        )
        healthy_ts = iso_dir / "healthy.ts"
        healthy_ts.write_text(
            'export default { async fetch(): Promise<Response> { return new Response("sibling-ok", { status: 200 }); } };\n',
            encoding="utf-8",
        )

        fault_jam = iso_dir / "fault.jam"
        healthy_jam = iso_dir / "healthy.jam"
        run_checked([str(jam_bin), "build", str(fault_ts), "-o", str(fault_jam)], cwd=iso_dir, env=build_env, timeout=60)
        run_checked([str(jam_bin), "build", str(healthy_ts), "-o", str(healthy_jam)], cwd=iso_dir, env=build_env, timeout=60)

        port = free_port()
        (iso_dir / "jam.json").write_text(
            json.dumps(
                {
                    "port": port,
                    "max_memory": "8mb",
                    "max_cpu": "80ms",
                    "max_wall_time": "2s",
                    "workers": {
                        "fault": {
                            "main": "fault.jam",
                            "routes": [{"host": "fault.local", "path_prefix": "/"}],
                        },
                        "healthy": {
                            "main": "healthy.jam",
                            "routes": [{"host": "healthy.local", "path_prefix": "/"}],
                        },
                    },
                },
                indent=2,
            )
            + "\n",
            encoding="utf-8",
        )

        def assert_fault_recovered(label: str) -> None:
            # Poisoned workers must be retired synchronously before the fault response completes,
            # so immediate follow-up requests (including across multi-shard SO_REUSEPORT pools)
            # must succeed on a fresh worker with zero transient 502 retries.
            for attempt in range(4):
                st_r, _hr, body_r = http_request(
                    port, "/ok", headers={"Host": "fault.local"}, timeout=5.0
                )
                assert st_r == 200 and body_r == "ok", (
                    f"fault worker recovery after {label} (probe {attempt}): "
                    f"{st_r} {body_r!r}; stderr={srv.stderr_text()!r}"
                )

        with ManagedProcess(
            [str(jam_bin), "serve"],
            cwd=iso_dir,
            env=serve_only_env,
        ) as srv:
            st, _h, body = srv.wait_for_http(port, "/ok", headers={"Host": "fault.local"}, label="isolation jam serve")
            assert st == 200 and body == "ok", f"initial /ok: {st} {body!r}"

            # 1. CPU spin timeout -> 408; sibling MUST stay immediately healthy, and fault recovers.
            st, _h, body = http_request(port, "/spin", headers={"Host": "fault.local"}, timeout=10.0)
            assert st == 408, f"expected 408 on /spin, got {st} ({body!r}); stderr={srv.stderr_text()!r}"
            st, _h, body = http_request(port, "/", headers={"Host": "healthy.local"}, timeout=5.0)
            assert st == 200 and body == "sibling-ok", f"sibling after spin: {st} {body!r}"
            assert_fault_recovered("spin")

            # 2. Memory OOM -> 507; sibling MUST stay immediately healthy, and fault recovers.
            st, _h, body = http_request(port, "/oom", headers={"Host": "fault.local"}, timeout=10.0)
            assert st == 507, f"expected 507 on /oom, got {st} ({body!r}); stderr={srv.stderr_text()!r}"
            st, _h, body = http_request(port, "/", headers={"Host": "healthy.local"}, timeout=5.0)
            assert st == 200 and body == "sibling-ok", f"sibling after oom: {st} {body!r}"
            assert_fault_recovered("oom")

            # 3. Default-deny outbound SSRF -> blocked across multiple connections, zero hits on sentinel.
            for attempt in range(4):
                st, _h, body = http_request(port, "/ssrf", headers={"Host": "fault.local"}, timeout=10.0)
                assert st == 403 and body.startswith("blocked:"), (
                    f"expected blocked SSRF 403 (probe {attempt}), got {st} {body!r}; "
                    f"stderr={srv.stderr_text()!r}"
                )
            assert not secret_hits, f"SSRF sentinel was contacted: {secret_hits}"

        print("  [PASS] release runtime isolation E2E (timeout 408, OOM 507, sibling recovery, SSRF block)")
    finally:
        secret_srv.shutdown()
        secret_srv.server_close()


def _test_npm_installer(archive_path: Path, version: str, target: str, tmp_dir: Path) -> None:
    node_bin = shutil.which("node")
    npm_bin = shutil.which("npm")
    if not node_bin or not npm_bin:
        raise RuntimeError("node and npm are required for npm installer E2E test")

    # Stage a clean copy of npm/ + top-level docs (mirrors publish.yml without touching repo tree).
    pkg_stage = tmp_dir / "npm-pkg"
    shutil.copytree(
        REPO_ROOT / "npm",
        pkg_stage,
        ignore=shutil.ignore_patterns("vendor", "node_modules"),
    )
    for doc_name in ("README.md", "LICENSE", "THIRD-PARTY-NOTICES.md"):
        shutil.copy2(REPO_ROOT / doc_name, pkg_stage / doc_name)

    pack_dir = tmp_dir / "npm-pack"
    pack_dir.mkdir(parents=True, exist_ok=True)
    pack_out = run_checked(
        [npm_bin, "pack", "--pack-destination", str(pack_dir)],
        cwd=pkg_stage,
        timeout=60,
    ).decode("utf-8", errors="replace").strip().splitlines()[-1].strip()
    tarball_path = pack_dir / pack_out
    if not tarball_path.is_file():
        raise AssertionError(f"npm pack did not produce {tarball_path}")

    with tarfile.open(tarball_path, "r:gz") as tf:
        members = set(tf.getnames())
    missing = [m for m in REQUIRED_NPM_PACK_FILES if m not in members]
    if missing:
        raise AssertionError(f"npm tarball missing required files: {missing}")

    # Serve the packaged release archive + SHA256SUMS.txt over localhost HTTP.
    serve_dir = tmp_dir / "release-http"
    serve_dir.mkdir(parents=True, exist_ok=True)
    archive_name = f"jam-{version}-{target}.tar.gz"
    shutil.copy2(archive_path, serve_dir / archive_name)
    valid_sha = sha256_file(archive_path)
    sums_path = serve_dir / "SHA256SUMS.txt"
    requested_paths: list[str] = []

    class _QuietReleaseHandler(SimpleHTTPRequestHandler):
        def do_GET(self) -> None:
            requested_paths.append(self.path)
            super().do_GET()

        def log_message(self, _fmt: str, *_args: object) -> None:
            pass

    handler = partial(_QuietReleaseHandler, directory=str(serve_dir))
    http_srv = ThreadingHTTPServer(("127.0.0.1", 0), handler)
    http_port = http_srv.server_address[1]
    http_thread = threading.Thread(target=http_srv.serve_forever, daemon=True)
    http_thread.start()
    base_url = f"http://127.0.0.1:{http_port}"

    npm_home = tmp_dir / "npm-home"
    npm_home.mkdir(parents=True, exist_ok=True)
    empty_npmrc = tmp_dir / "empty.npmrc"
    empty_npmrc.write_text("", encoding="utf-8")

    def _isolated_npm_env(cache_dir: Path) -> dict[str, str]:
        env = dict(os.environ)
        for key in (
            "JAM_SKIP_DOWNLOAD",
            "JAM_REPO",
            "NPM_CONFIG_IGNORE_SCRIPTS",
            "npm_config_ignore_scripts",
            "NPM_CONFIG_USERCONFIG",
            "npm_config_userconfig",
        ):
            env.pop(key, None)
        env.update(
            {
                "HOME": str(npm_home),
                "TMPDIR": str(tmp_dir),
                "JAM_DOWNLOAD_BASE_URL": base_url,
                "JAM_ALLOW_INSECURE_HTTP": "1",
                "JAM_CACHE_DIR": str(cache_dir),
                "npm_config_cache": str(tmp_dir / "npm-cli-cache"),
                "npm_config_ignore_scripts": "false",
                "npm_config_userconfig": str(empty_npmrc),
            }
        )
        return env

    try:
        # 1. Negative security test: tampered SHA256SUMS.txt MUST be rejected.
        sums_path.write_text(f"{'0' * 64}  {archive_name}\n", encoding="utf-8")
        bad_env = _isolated_npm_env(tmp_dir / "npm-cache-bad")
        bad_proc = subprocess.run(
            [
                node_bin,
                "--input-type=module",
                "-e",
                "import { ensureBinary } from './bin/install.mjs'; await ensureBinary();",
            ],
            cwd=pkg_stage,
            env=bad_env,
            capture_output=True,
            text=True,
            timeout=60,
            check=False,
        )
        if bad_proc.returncode == 0 or "SHA-256 mismatch" not in bad_proc.stderr:
            raise AssertionError(
                f"Expected SHA-256 mismatch rejection from install.mjs, got rc={bad_proc.returncode}: "
                f"{bad_proc.stderr or bad_proc.stdout}"
            )

        # 2. Positive test: valid SHA256SUMS.txt -> npm install -> run via node_modules/.bin/jam.
        sums_path.write_text(f"{valid_sha}  {archive_name}\n", encoding="utf-8")
        requested_paths.clear()

        consumer = tmp_dir / "npm-consumer"
        consumer.mkdir(parents=True, exist_ok=True)
        (consumer / "package.json").write_text(
            json.dumps({"name": "jam-npm-e2e", "private": True}) + "\n", encoding="utf-8"
        )
        npm_env = _isolated_npm_env(tmp_dir / "npm-cache-good")
        run_checked(
            [npm_bin, "install", "--no-audit", "--no-fund", str(tarball_path)],
            cwd=consumer,
            env=npm_env,
            timeout=120,
        )

        # On real release versions (not baseline 0.0.0/0.11.1), postinstall must have fetched the archive.
        if version not in BASELINE_VERSIONS:
            if f"/{archive_name}" not in requested_paths or "/SHA256SUMS.txt" not in requested_paths:
                raise AssertionError(
                    f"Expected npm postinstall for release {version} to fetch archive and SHA256SUMS.txt, "
                    f"saw requests: {requested_paths}"
                )

        jam_wrapper = consumer / "node_modules" / ".bin" / "jam"
        ver_out = run_checked([str(jam_wrapper), "--version"], cwd=consumer, env=npm_env, timeout=60).decode(
            "utf-8", errors="replace"
        ).strip()
        if ver_out != f"jam {version}":
            raise AssertionError(f"npm wrapper --version mismatch: expected 'jam {version}', got {ver_out!r}")

        if f"/{archive_name}" not in requested_paths or "/SHA256SUMS.txt" not in requested_paths:
            raise AssertionError(
                f"Expected npm wrapper to download {archive_name} and SHA256SUMS.txt, saw: {requested_paths}"
            )

        # Verify the npm-installed wrapper can build a worker end-to-end.
        worker_ts = consumer / "hi.ts"
        worker_ts.write_text(
            'export default { async fetch(): Promise<Response> { return new Response("npm-ok"); } };\n',
            encoding="utf-8",
        )
        run_checked([str(jam_wrapper), "build", "hi.ts", "-o", "hi.jam"], cwd=consumer, env=npm_env, timeout=60)
        if not (consumer / "hi.jam").is_file():
            raise AssertionError("npm wrapper `jam build` did not produce hi.jam")

        print(f"  [PASS] npm wrapper E2E ({tarball_path.name}, SHA-256 verification, install, build)")
    finally:
        http_srv.shutdown()
        http_srv.server_close()


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Run E2E verification on a packaged native jam release archive and npm wrapper.",
        allow_abbrev=False,
    )
    parser.add_argument(
        "--archive",
        default=None,
        help="Path to jam-<version>-<target>.tar.gz (defaults to .cache/dist/...).",
    )
    parser.add_argument(
        "--target",
        default=None,
        help="Target triple (defaults to host target).",
    )
    parser.add_argument(
        "--require-npm",
        action="store_true",
        help="Fail if node/npm are missing instead of skipping the npm wrapper test.",
    )
    parser.add_argument(
        "--skip-npm",
        action="store_true",
        help="Skip the npm pack/install wrapper test.",
    )
    args = parser.parse_args(argv)

    version = get_current_version()
    target = args.target or host_target()
    archive_path = (
        Path(args.archive).resolve()
        if args.archive
        else (REPO_ROOT / ".cache" / "dist" / f"jam-{version}-{target}.tar.gz")
    )

    tmp_dir = Path(tempfile.mkdtemp(prefix="jam-release-e2e-"))
    try:
        jam_bin = _verify_archive_and_extract(
            archive_path,
            version,
            target,
            tmp_dir / "extracted",
            require_sha_sidecar=(args.archive is None),
        )
        _test_examples(jam_bin, tmp_dir)
        _test_runtime_isolation(jam_bin, tmp_dir)
        if not args.skip_npm:
            if shutil.which("node") and shutil.which("npm"):
                _test_npm_installer(archive_path, version, target, tmp_dir)
            elif args.require_npm:
                raise RuntimeError("--require-npm was passed, but node/npm were not found in PATH")
            else:
                print("  [SKIP] npm wrapper E2E (node/npm not in PATH)")
        print("release-e2e: all checks passed.")
        return 0
    finally:
        shutil.rmtree(tmp_dir, ignore_errors=True)


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except Exception as exc:
        print(f"FAIL: {exc}", file=sys.stderr)
        raise SystemExit(1)
