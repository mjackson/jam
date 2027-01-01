#!/usr/bin/env python3
"""Differential Layer 2 (Node ESM) + Layer 3 (Jam HTTP E2E + security) app test runner."""

from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from typing import Any

REPO_ROOT = Path(__file__).resolve().parent.parent.parent
APPS_DIR = REPO_ROOT / "tests" / "apps"
DEFAULT_JAM_BIN = REPO_ROOT / "jam"
BUNDLE_TEST_BIN = REPO_ROOT / ".cache" / "jam-bundle-test"

_SCRIPTS_DIR = str(REPO_ROOT / "scripts")
if _SCRIPTS_DIR not in sys.path:
    sys.path.insert(0, _SCRIPTS_DIR)
from lib.common import ManagedProcess, free_port, http_request, run_checked  # noqa: E402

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


def _run_jam(jam_bin: Path, jam_args: list[str]) -> str:
    return run_checked([str(jam_bin), *jam_args], cwd=REPO_ROOT, timeout=120).decode(
        "utf-8", errors="replace"
    )


def _run_bundle_test(bundle_args: list[str]) -> str:
    return run_checked([str(BUNDLE_TEST_BIN), *bundle_args], cwd=REPO_ROOT, timeout=60).decode(
        "utf-8", errors="replace"
    )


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
    run_checked(
        [node_bin, "--input-type=module", "-e", NODE_EVAL_ESM_SCRIPT, "--", str(out_mjs), str(result_path)],
        cwd=REPO_ROOT,
        input_bytes=json.dumps(requests).encode("utf-8"),
        timeout=30,
        label="Node ESM execution",
    )
    return json.loads(result_path.read_text(encoding="utf-8"))


def _check_app_deps_preflight(app_filter: str | None = None) -> None:
    if not APPS_DIR.is_dir():
        raise RuntimeError(f"tests/apps directory not found at {APPS_DIR}")
    from worktree_setup import find_missing_app_deps  # noqa: E402

    missing, corrupt = find_missing_app_deps(REPO_ROOT, app_filter=app_filter)
    if corrupt:
        raise RuntimeError(
            f"Invalid tests/apps package.json: {', '.join(corrupt)}"
        )
    if missing:
        raise RuntimeError(
            "Missing tests/apps npm dependencies "
            f"({', '.join(missing)}). Run 'python3 scripts/worktree_setup.py' "
            "(or 'pnpm install --frozen-lockfile --ignore-scripts') first."
        )


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(
        description="Run differential Layer 2 (Node ESM) + Layer 3 (Jam HTTP E2E) app tests.",
        allow_abbrev=False,
    )
    parser.add_argument("--app", default=None, help="Filter tests to apps matching substring.")
    parser.add_argument(
        "--jam-bin",
        default=None,
        help="Path to the jam binary to test (defaults to JAM_BIN env var or ./jam).",
    )
    parser.add_argument(
        "--esm-only", action="store_true", help="Skip Layer 3 Jam HTTP E2E and security tests."
    )
    parser.add_argument(
        "--preflight",
        action="store_true",
        help="Check that tests/apps npm dependencies are installed and exit.",
    )
    cpu_count = os.cpu_count() or 2
    default_jobs = 1 if cpu_count < 3 else min(3, max(2, cpu_count // 2))
    parser.add_argument(
        "--jobs",
        type=int,
        default=default_jobs,
        help="Max parallel workers for running independent test apps (default: 2 on 3-5 CPUs, 3 on 6+ CPUs).",
    )
    args = parser.parse_args(argv)
    if args.app is not None and not args.app:
        raise RuntimeError("Missing value for --app")
    if args.jam_bin is not None and not args.jam_bin:
        raise RuntimeError("Missing value for --jam-bin")
    app_filter: str | None = args.app
    skip_layer3: bool = args.esm_only
    raw_jam_bin = args.jam_bin or os.environ.get("JAM_BIN")
    jam_bin = Path(raw_jam_bin).resolve() if raw_jam_bin else DEFAULT_JAM_BIN

    _check_app_deps_preflight(app_filter)
    if args.preflight:
        return 0

    if not skip_layer3 and not (jam_bin.is_file() and os.access(jam_bin, os.X_OK)):
        raise RuntimeError(
            f"jam binary not found or not executable at {jam_bin}; run 'make build' or pass --jam-bin"
        )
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
    jobs = max(1, int(args.jobs))
    # Serialize ephemeral port allocation + server startup so parallel apps never
    # collide on the same localhost port before `jam serve` binds it.
    serve_bind_lock = threading.Lock()

    # Schedule heaviest bundling/AOT apps first (LPT) to avoid long tail stragglers.
    heavy_priority = {
        "08-markdown-yaml": 0,
        "09-date-serialization": 1,
        "07-cjs-classics": 2,
        "04-zod-validation": 3,
        "05-jose-jwt": 4,
        "06-preact-ssr": 5,
        "10-hono-router": 6,
    }

    def _run_one_app(app_name: str) -> tuple[str, bool, str]:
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
                _run_jam(jam_bin, ["build", str(entry_path), "-o", str(out_jam)])
                inspect_raw = _run_jam(jam_bin, ["inspect", str(out_jam), "--json"])
                info = json.loads(inspect_raw)
                if info.get("valid") is not True:
                    raise AssertionError(
                        f"{app_name}: jam inspect failed: {info.get('error')}"
                    )
                if info.get("abi_version") != 8:
                    raise AssertionError(f"{app_name}: expected JAM1 abi_version == 8")
                if (info.get("flags", {}).get("raw", 0) & 16) == 0:
                    raise AssertionError(f"{app_name}: expected JAM1 AOT_TOTAL flag (16)")
                if len(info.get("sha256", "")) != 64:
                    raise AssertionError(f"{app_name}: expected 64-char SHA-256 hex")

                with serve_bind_lock:
                    port = free_port()
                    srv_ctx = ManagedProcess(
                        [str(jam_bin), "serve", str(out_jam), "--port", str(port)],
                        cwd=REPO_ROOT,
                    )
                    srv = srv_ctx.__enter__()
                    try:
                        srv.wait_for_port(port)
                    except Exception:
                        srv_ctx.__exit__(*sys.exc_info())
                        raise
                try:
                    try:
                        for idx, tc in enumerate(spec["requests"]):
                            status, _hdrs, body = http_request(
                                port, tc["path"], method=tc.get("method", "GET"), timeout=10.0
                            )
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
                        srv.stop()
                        raise RuntimeError(f"{exc}\njam serve stderr:\n{srv.stderr_text()}") from exc
                finally:
                    srv_ctx.__exit__(None, None, None)

                layer3_label = f"Layer2+Layer3 ({info['total_size']}B)"

            ms = round((time.perf_counter() - t0) * 1000)
            return app_name, True, f"  [PASS] {app_name} — {layer3_label} in {ms}ms"
        except Exception as exc:
            return app_name, False, f"  [FAIL] {app_name}: {exc}"

    try:
        app_names = sorted(
            entry.name
            for entry in APPS_DIR.iterdir()
            if entry.is_dir() and (not app_filter or app_filter in entry.name)
        )
        scheduled = sorted(app_names, key=lambda n: (heavy_priority.get(n, 99), n))
        results_by_name: dict[str, tuple[bool, str]] = {}

        if jobs <= 1 or len(scheduled) <= 1:
            for app_name in scheduled:
                name, ok, line = _run_one_app(app_name)
                results_by_name[name] = (ok, line)
        else:
            with ThreadPoolExecutor(max_workers=min(jobs, len(scheduled))) as executor:
                for name, ok, line in executor.map(_run_one_app, scheduled):
                    results_by_name[name] = (ok, line)

        for app_name in app_names:
            ok, line = results_by_name[app_name]
            if ok:
                print(line)
                passed_apps += 1
            else:
                print(line, file=sys.stderr)
                failures += 1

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
