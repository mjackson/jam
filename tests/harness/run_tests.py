#!/usr/bin/env python3
"""Differential Layer 2 (Node ESM) + Layer 3 (Jam HTTP E2E + security) app test runner."""

from __future__ import annotations

import http.client
import json
import os
from pathlib import Path
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import threading
import time
from typing import Any

REPO_ROOT = Path(__file__).resolve().parent.parent.parent
APPS_DIR = REPO_ROOT / "tests" / "apps"
JAM_BIN = REPO_ROOT / "jam"
BUNDLE_TEST_BIN = REPO_ROOT / ".cache" / "jam-bundle-test"

NODE_EVAL_ESM_SCRIPT = r"""
import fs from "node:fs";
import { pathToFileURL } from "node:url";

const [outMjs, resultPath] = process.argv.slice(1);
const requests = JSON.parse(fs.readFileSync(0, "utf8"));
const mod = await import(`${pathToFileURL(outMjs).href}?t=${Date.now()}`);
const entryObj = mod.default;
if (!entryObj || typeof entryObj.fetch !== "function") {
  throw new Error("ESM default export missing fetch()");
}
const results = [];
for (const tc of requests) {
  const url = `http://127.0.0.1${tc.path}`;
  const resp = await entryObj.fetch(new Request(url, { method: tc.method ?? "GET" }));
  const body = await resp.text();
  results.push({ status: resp.status, body });
}
fs.writeFileSync(resultPath, JSON.stringify(results));
"""


def _reject_json_constant(token: str) -> Any:
    raise ValueError(f"Invalid JSON constant: {token}")


def _json_equal(a: Any, b: Any) -> bool:
    if isinstance(a, bool) or isinstance(b, bool):
        return type(a) is type(b) and a == b
    if isinstance(a, (int, float)) and isinstance(b, (int, float)):
        return a == b
    if isinstance(a, list) and isinstance(b, list):
        return len(a) == len(b) and all(_json_equal(x, y) for x, y in zip(a, b))
    if isinstance(a, dict) and isinstance(b, dict):
        if a.keys() != b.keys():
            return False
        return all(_json_equal(a[k], b[k]) for k in a)
    return type(a) is type(b) and a == b


def _get_free_port() -> int:
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as srv:
        srv.bind(("127.0.0.1", 0))
        return int(srv.getsockname()[1])


def _drain_stream(stream, chunks: list[bytes], lock: threading.Lock) -> None:
    try:
        while True:
            data = stream.read(4096)
            if not data:
                break
            with lock:
                chunks.append(data)
    finally:
        stream.close()


def _stop_process_group(srv: subprocess.Popen[bytes]) -> None:
    if srv.poll() is not None:
        return
    try:
        os.killpg(srv.pid, signal.SIGTERM)
    except ProcessLookupError:
        return
    try:
        srv.wait(timeout=2.0)
    except subprocess.TimeoutExpired:
        try:
            os.killpg(srv.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
        srv.wait()


def _wait_for_server(port: int, srv: subprocess.Popen[bytes], timeout_sec: float = 5.0) -> None:
    deadline = time.monotonic() + timeout_sec
    while time.monotonic() < deadline:
        if srv.poll() is not None:
            raise RuntimeError(
                f"jam serve exited early ({srv.returncode}) before listening on port {port}"
            )
        try:
            with socket.create_connection(("127.0.0.1", port), timeout=0.5):
                return
        except OSError:
            time.sleep(0.02)
    raise RuntimeError(f"jam serve on port {port} did not become ready within {timeout_sec}s")


def _check_response(
    label: str, actual_status: int, actual_body: str, test_case: dict[str, Any]
) -> None:
    if actual_status != test_case["expectStatus"]:
        raise AssertionError(
            f"{label}: status mismatch: expected {test_case['expectStatus']}, "
            f"got {actual_status} (body={actual_body})"
        )
    if "expectJson" in test_case:
        try:
            parsed = json.loads(actual_body, parse_constant=_reject_json_constant)
        except (json.JSONDecodeError, ValueError) as exc:
            raise AssertionError(
                f"{label}: expected JSON body, got {actual_body!r}: {exc}"
            ) from exc
        if not _json_equal(parsed, test_case["expectJson"]):
            raise AssertionError(
                f"{label}: JSON mismatch: expected {test_case['expectJson']!r}, got {parsed!r}"
            )
    if "expectBody" in test_case and actual_body != test_case["expectBody"]:
        raise AssertionError(
            f"{label}: body mismatch: expected {test_case['expectBody']!r}, got {actual_body!r}"
        )


def _run_jam(jam_args: list[str]) -> str:
    proc = subprocess.run(
        [str(JAM_BIN), *jam_args],
        cwd=REPO_ROOT,
        stdin=subprocess.DEVNULL,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=60,
        check=False,
    )
    if proc.returncode != 0:
        raise RuntimeError(
            f"jam {' '.join(jam_args)} failed ({proc.returncode}): {proc.stderr or proc.stdout}"
        )
    return proc.stdout


def _run_bundle_test(bundle_args: list[str]) -> str:
    proc = subprocess.run(
        [str(BUNDLE_TEST_BIN), *bundle_args],
        cwd=REPO_ROOT,
        stdin=subprocess.DEVNULL,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=60,
        check=False,
    )
    if proc.returncode != 0:
        raise RuntimeError(
            f"jam-bundle-test {' '.join(bundle_args)} failed ({proc.returncode}): "
            f"{proc.stderr or proc.stdout}"
        )
    return proc.stdout


def _run_bundle_test_expect_fail(
    label: str, bundle_args: list[str], expected_substr: str | None
) -> None:
    proc = subprocess.run(
        [str(BUNDLE_TEST_BIN), *bundle_args],
        cwd=REPO_ROOT,
        stdin=subprocess.DEVNULL,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=60,
        check=False,
    )
    if proc.returncode == 0:
        raise AssertionError(f"security test '{label}' unexpectedly succeeded!")
    output = f"{proc.stdout}\n{proc.stderr}"
    if expected_substr and expected_substr.lower() not in output.lower():
        raise AssertionError(
            f"security test '{label}' failed, but output {output!r} did not mention {expected_substr!r}"
        )


def _run_security_tests(tmp_dir: Path) -> None:
    sec_dir = tmp_dir / "security"
    sec_dir.mkdir(parents=True, exist_ok=True)

    # 1. Symlink escaping workspace root must fail.
    secret_file = tmp_dir / "outside-secret.json"
    secret_file.write_text(json.dumps({"leak": True}), encoding="utf-8")
    sym_ws = sec_dir / "sym-escape"
    sym_ws.mkdir(parents=True, exist_ok=True)
    (sym_ws / "jam.json").write_text(json.dumps({"main": "entry.js"}), encoding="utf-8")
    (sym_ws / "leak.json").symlink_to(secret_file)
    (sym_ws / "entry.js").write_text(
        "import s from './leak.json'; export default { fetch() { return new Response(String(s.leak)); } };\n",
        encoding="utf-8",
    )
    _run_bundle_test_expect_fail(
        "symlink-escape",
        [str(sym_ws / "entry.js"), "--root", str(sym_ws), "--out", str(tmp_dir / "sym.mjs")],
        "cannot resolve",
    )

    # 2. Unexported subpath when package.json defines `exports` must fail.
    exp_ws = sec_dir / "exports-block"
    pkg_dir = exp_ws / "node_modules" / "locked-pkg"
    pkg_dir.mkdir(parents=True, exist_ok=True)
    (pkg_dir / "package.json").write_text(
        json.dumps({"name": "locked-pkg", "exports": {".": "./index.js", "./internal/*": None}}),
        encoding="utf-8",
    )
    (pkg_dir / "index.js").write_text("export const ok = 1;\n", encoding="utf-8")
    (pkg_dir / "secret.js").write_text("export const no = 2;\n", encoding="utf-8")
    (exp_ws / "package.json").write_text(
        json.dumps({"name": "exp-test", "type": "module"}), encoding="utf-8"
    )
    (exp_ws / "entry.js").write_text(
        "import { no } from 'locked-pkg/secret.js'; export default { fetch() { return new Response(String(no)); } };\n",
        encoding="utf-8",
    )
    _run_bundle_test_expect_fail(
        "exports-unexported-subpath",
        [str(exp_ws / "entry.js"), "--root", str(exp_ws), "--out", str(tmp_dir / "exp.mjs")],
        "cannot resolve",
    )

    # 3. package.json with postinstall hook must fail.
    hook_ws = sec_dir / "postinstall-block"
    hook_ws.mkdir(parents=True, exist_ok=True)
    (hook_ws / "package.json").write_text(
        json.dumps({"name": "evil", "scripts": {"postinstall": "echo pwn"}}),
        encoding="utf-8",
    )
    (hook_ws / "entry.js").write_text(
        "export default { fetch() { return new Response('nope'); } };\n", encoding="utf-8"
    )
    _run_bundle_test_expect_fail(
        "postinstall-hook",
        [str(hook_ws / "entry.js"), "--root", str(hook_ws), "--out", str(tmp_dir / "hook.mjs")],
        "postinstall",
    )

    # 4. package.json with gypfile: true must fail.
    gyp_ws = sec_dir / "gypfile-block"
    gyp_ws.mkdir(parents=True, exist_ok=True)
    (gyp_ws / "package.json").write_text(
        json.dumps({"name": "native-addon", "gypfile": True}), encoding="utf-8"
    )
    (gyp_ws / "entry.js").write_text(
        "export default { fetch() { return new Response('nope'); } };\n", encoding="utf-8"
    )
    _run_bundle_test_expect_fail(
        "gypfile-true",
        [str(gyp_ws / "entry.js"), "--root", str(gyp_ws), "--out", str(tmp_dir / "gyp.mjs")],
        "gypfile",
    )

    # 5. Invalid JSON injection module must fail.
    json_ws = sec_dir / "json-injection"
    json_ws.mkdir(parents=True, exist_ok=True)
    (json_ws / "package.json").write_text(
        json.dumps({"name": "json-bad", "type": "module"}), encoding="utf-8"
    )
    (json_ws / "bad.json").write_text("{}; process.exit(1); //", encoding="utf-8")
    (json_ws / "entry.js").write_text(
        "import bad from './bad.json'; export default { fetch() { return new Response(String(bad)); } };\n",
        encoding="utf-8",
    )
    _run_bundle_test_expect_fail(
        "json-injection",
        [str(json_ws / "entry.js"), "--root", str(json_ws), "--out", str(tmp_dir / "json.mjs")],
        "invalid json",
    )

    print("  [PASS] security negative tests (5/5)")


def _run_node_esm(
    node_bin: str, out_mjs: Path, requests: list[dict[str, Any]], result_path: Path
) -> list[dict[str, Any]]:
    proc = subprocess.run(
        [node_bin, "--input-type=module", "-e", NODE_EVAL_ESM_SCRIPT, "--", str(out_mjs), str(result_path)],
        cwd=REPO_ROOT,
        input=json.dumps(requests),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=30,
        check=False,
    )
    if proc.returncode != 0:
        raise RuntimeError(
            f"Node ESM execution failed ({proc.returncode}): {proc.stderr or proc.stdout}"
        )
    return json.loads(result_path.read_text(encoding="utf-8"))


def _http_request(port: int, method: str, path: str) -> tuple[int, str]:
    conn = http.client.HTTPConnection("127.0.0.1", port, timeout=10.0)
    try:
        conn.request(method, path)
        resp = conn.getresponse()
        body = resp.read().decode("utf-8", errors="replace")
        return resp.status, body
    finally:
        conn.close()


def main(argv: list[str]) -> int:
    app_filter: str | None = None
    skip_layer3 = False
    i = 0
    while i < len(argv):
        arg = argv[i]
        if arg == "--app":
            if i + 1 >= len(argv) or argv[i + 1].startswith("-"):
                raise RuntimeError("Missing value for --app")
            app_filter = argv[i + 1]
            i += 2
        elif arg.startswith("--app="):
            app_filter = arg.split("=", 1)[1]
            if not app_filter:
                raise RuntimeError("Missing value for --app")
            i += 1
        elif arg == "--esm-only":
            skip_layer3 = True
            i += 1
        else:
            raise RuntimeError(f"Unknown argument: {arg}")

    if not JAM_BIN.exists():
        raise RuntimeError(f"jam binary not found at {JAM_BIN}; run 'make build' first")
    if not BUNDLE_TEST_BIN.exists():
        raise RuntimeError(
            f"jam-bundle-test binary not found at {BUNDLE_TEST_BIN}; run 'make bundle-test-build' first"
        )
    node_bin = shutil.which("node")
    if not node_bin:
        raise RuntimeError("node binary not found in PATH (required for Layer 2 ESM parity)")

    tmp_dir = Path(tempfile.mkdtemp(prefix="jam-test-apps-"))
    failures = 0
    passed_apps = 0

    try:
        app_names = sorted(
            entry.name
            for entry in APPS_DIR.iterdir()
            if entry.is_dir() and (not app_filter or app_filter in entry.name)
        )

        for app_name in app_names:
            app_dir = APPS_DIR / app_name
            spec = json.loads((app_dir / "cases.json").read_text(encoding="utf-8"))
            entry_path = app_dir / spec["entry"]
            out_mjs = tmp_dir / f"{app_name}.mjs"
            out_jam = tmp_dir / f"{app_name}.jam"

            try:
                t0 = time.perf_counter()
                # Layer 2: Emit standalone ESM via internal tool and execute in Node.
                _run_bundle_test([str(entry_path), "--root", str(REPO_ROOT), "--out", str(out_mjs)])
                esm_src = out_mjs.read_text(encoding="utf-8")
                if "globalThis.__jam_entry" in esm_src:
                    raise AssertionError(
                        f"{app_name}: emitted ESM must not reference globalThis.__jam_entry"
                    )

                node_result_path = tmp_dir / f"{app_name}.node-results.json"
                node_results = _run_node_esm(node_bin, out_mjs, spec["requests"], node_result_path)
                if len(node_results) != len(spec["requests"]):
                    raise AssertionError(f"{app_name}: unexpected Node ESM result count")
                for tc, nr in zip(spec["requests"], node_results):
                    _check_response(
                        f"{app_name} [Layer2 Node ESM {tc['path']}]",
                        nr["status"],
                        nr["body"],
                        tc,
                    )

                # Layer 3: Full Jam build -> inspect -> serve HTTP E2E.
                layer3_label = "Layer2 only"
                if spec.get("jamE2e") and not skip_layer3:
                    _run_jam(["build", str(entry_path), "-o", str(out_jam)])
                    inspect_raw = _run_jam(["inspect", str(out_jam), "--json"])
                    info = json.loads(inspect_raw)
                    if info.get("valid") is not True:
                        raise AssertionError(
                            f"{app_name}: jam inspect failed: {info.get('error')}"
                        )
                    if info.get("flags", {}).get("esm_bundle") is not True:
                        raise AssertionError(f"{app_name}: expected JAM1 esm_bundle flag")
                    if info.get("flags", {}).get("has_bytecode") is not True:
                        raise AssertionError(f"{app_name}: expected JAM1 has_bytecode flag")
                    if len(info.get("sha256", "")) != 64:
                        raise AssertionError(f"{app_name}: expected 64-char SHA-256 hex")

                    port = _get_free_port()
                    srv = subprocess.Popen(
                        [str(JAM_BIN), "serve", str(out_jam), "--port", str(port)],
                        cwd=REPO_ROOT,
                        stdin=subprocess.DEVNULL,
                        stdout=subprocess.DEVNULL,
                        stderr=subprocess.PIPE,
                        start_new_session=True,
                    )
                    err_chunks: list[bytes] = []
                    err_lock = threading.Lock()
                    err_thread = threading.Thread(
                        target=_drain_stream, args=(srv.stderr, err_chunks, err_lock), daemon=True
                    )
                    err_thread.start()
                    try:
                        _wait_for_server(port, srv)
                        for idx, tc in enumerate(spec["requests"]):
                            status, body = _http_request(port, tc.get("method", "GET"), tc["path"])
                            _check_response(
                                f"{app_name} [Layer3 Jam HTTP {tc['path']}]",
                                status,
                                body,
                                tc,
                            )
                            if body != node_results[idx]["body"]:
                                raise AssertionError(
                                    f"{app_name} [{tc['path']}]: Jam HTTP body diverged from Node ESM output"
                                )
                    except Exception as exc:
                        _stop_process_group(srv)
                        err_thread.join(timeout=1.0)
                        with err_lock:
                            srv_err = b"".join(err_chunks).decode("utf-8", errors="replace")
                        raise RuntimeError(f"{exc}\njam serve stderr:\n{srv_err}") from exc
                    finally:
                        _stop_process_group(srv)
                        err_thread.join(timeout=1.0)
                        if srv.stderr is not None and not srv.stderr.closed and not err_thread.is_alive():
                            srv.stderr.close()

                    layer3_label = f"Layer2+Layer3 ({info['total_size']}B)"

                ms = round((time.perf_counter() - t0) * 1000)
                print(f"  [PASS] {app_name} — {layer3_label} in {ms}ms")
                passed_apps += 1
            except Exception as exc:
                failures += 1
                print(f"  [FAIL] {app_name}: {exc}", file=sys.stderr)

        if not app_filter and not skip_layer3:
            try:
                _run_security_tests(tmp_dir)
            except Exception as exc:
                failures += 1
                print(f"  [FAIL] security: {exc}", file=sys.stderr)

        print(f"\ntest-apps summary: {passed_apps} passed, {failures} failed")
        return 1 if failures > 0 else 0
    finally:
        shutil.rmtree(tmp_dir, ignore_errors=True)


if __name__ == "__main__":
    try:
        raise SystemExit(main(sys.argv[1:]))
    except Exception as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(1)
