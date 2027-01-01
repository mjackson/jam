#!/usr/bin/env python3
"""Run paired HTTP A/B benchmarks on an isolated Linux benchbox.

Invoked as the unprivileged `jamrun` user with a single synced harness.
"""

from __future__ import annotations

from collections.abc import Callable
from datetime import datetime, timezone
import hashlib
import json
import math
import os
from pathlib import Path
import platform
import re
import select
import shutil
import signal
import subprocess
import sys
import threading
import time
import traceback
from typing import Any, TypeVar
from urllib.parse import urlsplit

for _p in (
    str(Path(__file__).resolve().parents[2] / "scripts"),
    str(Path(__file__).resolve().parent),
):
    if _p not in sys.path:
        sys.path.insert(0, _p)
from http_cpus import placement, unique  # noqa: E402
from http_report import micro_reports, reports, window_stats  # noqa: E402
from lib.common import free_port, http_request, run_checked, sha256_bytes, sha256_file  # noqa: E402
from proc_mem import process_tree_memory_kb  # noqa: E402

T = TypeVar("T")

# Pinned Bun 1.5.x release for AOT comparator (`bun build --compile --aot`).
# Official checksums from:
#   https://github.com/oven-sh/bun/releases/download/bun-v1.5.0/SHASUMS256.txt
BUN_PINNED_TAG = "bun-v1.5.0"
BUN_PINNED_VERSION = "1.5.0"
BUN_SHA256: dict[str, str] = {
    "bun-linux-x64.zip": "a88270d43012c3dd0bf41f1977af753851c383b179c889ae1dba822c43533b8e",
    "bun-darwin-aarch64.zip": "f194c2c97c18cf3b1e55b5be86bcc6f31d8fb614e196da266986df44027e6e67",
}
BUN_AOT_FLAGS: tuple[str, ...] = ("build", "--compile", "--aot")

WORKLOADS: tuple[str, ...] = (
    "hello",
    "compute",
    "webapi",
    "router_json",
    "scoring",
    "hybrid_mix",
    "hybrid_str",
    "js_light",
    "js_heavy",
    "hono",
    "zod",
    "preact_ssr",
)
FRAMEWORK_WORKLOADS: dict[str, str] = {
    "hono": "tests/apps/10-hono-router/src/worker.ts",
    "zod": "tests/apps/04-zod-validation/src/worker.ts",
    "preact_ssr": "tests/apps/06-preact-ssr/src/worker.tsx",
}
FRAMEWORK_PACKAGES: dict[str, str] = {
    "hono": "@jam-test/app-10-hono-router",
    "zod": "@jam-test/app-04-zod-validation",
    "preact_ssr": "@jam-test/app-06-preact-ssr",
}
MICRO_WORKLOADS: tuple[str, ...] = (
    "numeric_loop",
    "object_shape",
    "json_serde",
    "closure_hof",
    "ssr_string",
    "regex_route",
    "dynamic_js",
)
HOLDOUT_WORKLOADS: tuple[str, ...] = (
    "ast_eval",
    "constraint_solver",
    "raytrace_vec",
    "api_transform",
    "component_ssr",
)
EXTENDED_WORKLOADS: tuple[str, ...] = (
    "async_pipeline",
    "map_set_graph",
    "binary_codec",
    "spread_destruct",
    "unicode_text",
)
REALWORLD_WORKLOADS: tuple[str, ...] = (
    "rw_zod",
    "rw_preact",
    "rw_markdown_yaml",
)
REALWORLD_WORKLOAD_PATHS: dict[str, str] = {
    "rw_zod": "tests/apps/04-zod-validation/src/bench_cpu.ts",
    "rw_preact": "tests/apps/06-preact-ssr/src/bench_cpu.tsx",
    "rw_markdown_yaml": "tests/apps/08-markdown-yaml/src/bench_cpu.ts",
}
REALWORLD_PACKAGES: dict[str, str] = {
    "rw_zod": "@jam-test/app-04-zod-validation",
    "rw_preact": "@jam-test/app-06-preact-ssr",
    "rw_markdown_yaml": "@jam-test/app-08-markdown-yaml",
}
EXPECTED_MICRO_CHECKSUMS: dict[str, tuple[int, int]] = {
    "numeric_loop": (2000, 1770420380),
    "object_shape": (5000, 3784547189),
    "json_serde": (500, 23500186),
    "closure_hof": (500, 3375093542),
    "ssr_string": (400, 3279398394),
    "regex_route": (2000, 567929972),
    "dynamic_js": (5000, 615339348),
}
EXPECTED_HOLDOUT_CHECKSUMS: dict[str, tuple[int, int]] = {
    "ast_eval": (80, 3137887204),
    "constraint_solver": (200, 3842431641),
    "raytrace_vec": (15, 516307668),
    "api_transform": (200, 1513662967),
    "component_ssr": (15, 1398297894),
}
EXPECTED_EXTENDED_CHECKSUMS: dict[str, tuple[int, int]] = {
    "async_pipeline": (300, 996407231),
    "map_set_graph": (3, 3964256963),
    "binary_codec": (400, 231383378),
    "spread_destruct": (1000, 1377838223),
    "unicode_text": (500, 1299377973),
}
EXPECTED_REALWORLD_CHECKSUMS: dict[str, tuple[int, int]] = {
    "rw_zod": (100, 990973331),
    "rw_preact": (30, 489933114),
    "rw_markdown_yaml": (10, 2702263711),
}
VALID_ITERS_MODES: tuple[str, ...] = ("default", "calibrated", "both")
# Calibrated iteration counts so every workload runs >= 5 ms (target ~6-15 ms)
# on pinned Bun 1.5.0 AOT, avoiding Jam's 100 us Spectre timer quantization.
CALIBRATED_ITERS: dict[str, int] = {
    # core (7)
    "numeric_loop": 60_000,
    "object_shape": 3_000_000,
    "json_serde": 10_000,
    "closure_hof": 80_000,
    "ssr_string": 2_000,
    "regex_route": 80_000,
    "dynamic_js": 4_000_000,
    # holdout (5)
    "ast_eval": 10_000,
    "constraint_solver": 20_000,
    "raytrace_vec": 3_000,
    "api_transform": 3_000,
    "component_ssr": 1_000,
    # extended (5)
    "async_pipeline": 12_000,
    "map_set_graph": 40,
    "binary_codec": 10_000,
    "spread_destruct": 80_000,
    "unicode_text": 20_000,
    # realworld (3)
    "rw_zod": 4_000,
    "rw_preact": 400,
    "rw_markdown_yaml": 250,
}
_PATH_ONLY_REQ_WORKLOADS: frozenset[str] = frozenset({"hello", "compute"})
_MICRO_OPTION_KEYS: frozenset[str] = frozenset(
    {"micros", "suite", "runs", "warmup", "comparator", "bun-bin", "iters-mode"}
)
_JS_HEAVY_MSG = "jam-bench"
_JS_HEAVY_SHA256 = hashlib.sha256(_JS_HEAVY_MSG.encode("utf-8")).hexdigest()
_PREACT_SSR_EXPECTED = '<section class="card"><h1>Edge</h1><span>7</span></section>'
_VALID_NAME_RE = re.compile(r"[a-zA-Z0-9_-]+")
_POS_INT_RE = re.compile(r"[1-9][0-9]*")
_DIGITS_RE = re.compile(r"[0-9]+")
_LISTENING_RE = re.compile(r"^jam listening on (http://127\.0\.0\.1:[1-9][0-9]*)\b")
_OPTION_KEYS: frozenset[str] = frozenset(
    {
        "workloads",
        "workers",
        "pairs",
        "samples",
        "duration-ms",
        "warmup-ms",
        "requests",
        "connections",
        "comparator",
        "bun-bin",
    }
)
MAX_OHA_BUFFER = 16 * 1024 * 1024


class _BenchmarkAborted(RuntimeError):
    """Raised when the benchmark process receives SIGINT/SIGTERM/SIGHUP."""


# Async-signal-safe, nestable self-pipe dispatcher for SIGINT/SIGTERM/SIGHUP.
_SIGNAL_LOCK = threading.Lock()
_ACTIVE_ABORTS: list[Callable[[str], None]] = []
_ORIG_HANDLERS: dict[int, Any] = {}
_WAKE_R: int | None = None
_WAKE_W: int | None = None
_WAKE_THREAD: threading.Thread | None = None


def _ensure_wake_pipe() -> None:
    global _WAKE_R, _WAKE_W, _WAKE_THREAD
    if _WAKE_R is not None and _WAKE_W is not None:
        return
    r_fd, w_fd = os.pipe()
    os.set_blocking(w_fd, False)
    _WAKE_R = r_fd
    _WAKE_W = w_fd

    def _watcher() -> None:
        assert _WAKE_R is not None
        while True:
            try:
                data = os.read(_WAKE_R, 64)
            except InterruptedError:
                continue
            except OSError:
                break
            if not data:
                break
            with _SIGNAL_LOCK:
                callbacks = list(_ACTIVE_ABORTS)
            for cb in callbacks:
                try:
                    cb("benchmark interrupted")
                except Exception:
                    pass

    _WAKE_THREAD = threading.Thread(target=_watcher, daemon=True)
    _WAKE_THREAD.start()


def _handle_sig(_signum: int, _frame: Any) -> None:
    w_fd = _WAKE_W
    if w_fd is None:
        return
    try:
        os.write(w_fd, b"\x01")
    except OSError:
        pass


def _register_abort(callback: Callable[[str], None]) -> bool:
    if threading.current_thread() is not threading.main_thread():
        return False
    with _SIGNAL_LOCK:
        _ensure_wake_pipe()
        first = len(_ACTIVE_ABORTS) == 0
        _ACTIVE_ABORTS.append(callback)
        if first:
            for sig in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP):
                _ORIG_HANDLERS[sig] = signal.signal(sig, _handle_sig)
    return True


def _unregister_abort(callback: Callable[[str], None], registered: bool) -> None:
    if not registered:
        return
    with _SIGNAL_LOCK:
        if callback in _ACTIVE_ABORTS:
            _ACTIVE_ABORTS.remove(callback)
        if not _ACTIVE_ABORTS and _ORIG_HANDLERS:
            for sig, handler in _ORIG_HANDLERS.items():
                signal.signal(sig, handler)
            _ORIG_HANDLERS.clear()


def _exec(cmd: list[str], *, cwd: Path | str | None = None) -> str:
    return run_checked(cmd, cwd=cwd, inherit_stderr=True).decode("utf-8").strip()


def _read(file_path: Path | str) -> str:
    return Path(file_path).read_text(encoding="utf-8").strip()


def _parse_int(value: str, max_val: int = 1_000_000) -> int:
    if not _POS_INT_RE.fullmatch(value):
        raise ValueError(f"expected 1..{max_val}, got {value}")
    num = int(value)
    if num > max_val:
        raise ValueError(f"expected 1..{max_val}, got {value}")
    return num


def validate_bun_aot_version(version_text: str) -> str:
    """Ensure the Bun comparator is a 1.5.x release (never earlier 1.4.x/1.3.x)."""
    cleaned = version_text.strip()
    match = re.match(r"^(\d+)\.(\d+)\.(\d+)", cleaned)
    if not match:
        raise ValueError(f"unrecognized Bun version string: {version_text!r}")
    major, minor = int(match.group(1)), int(match.group(2))
    if (major, minor) != (1, 5):
        raise ValueError(
            f"Bun comparator must be 1.5.x AOT ({BUN_PINNED_TAG}), got {cleaned!r}"
        )
    return cleaned


def bun_aot_build_cmd(
    bun_bin: str,
    entry_path: str,
    outfile: str,
    *,
    extra_flags: tuple[str, ...] = (),
) -> list[str]:
    """Return the exact Bun 1.5 AOT standalone compile command."""
    return [bun_bin, *BUN_AOT_FLAGS, *extra_flags, entry_path, "--outfile", outfile]


def _bun_http_wrapper_source(
    name: str, entry_path: str, *, reuse_port: bool = False
) -> str:
    """Generate a Bun.serve wrapper matching Jam's HTTP fetch contract for a workload."""
    default_reuse = "true" if reuse_port else "false"
    reuse_line = (
        f'const reusePort = process.env.BUN_REUSE_PORT === "1" ? true : '
        f'(process.env.BUN_REUSE_PORT === "0" ? false : {default_reuse});\n'
    )
    if name in _PATH_ONLY_REQ_WORKLOADS:
        return (
            f"import worker from {json.dumps(entry_path)};\n"
            'const port = Number(process.env.PORT || "18889");\n'
            f"{reuse_line}"
            "const srv = Bun.serve({\n"
            "  port,\n"
            '  hostname: "127.0.0.1",\n'
            "  reusePort,\n"
            "  fetch(req: Request) {\n"
            '    const idx = req.url.indexOf("/", 7);\n'
            '    const path = idx >= 0 ? req.url.slice(idx) : "/";\n'
            "    return worker.fetch({ url: path } as Request);\n"
            "  },\n"
            "});\n"
            'console.log("bun listening on http://127.0.0.1:" + srv.port);\n'
        )
    return (
        f"import worker from {json.dumps(entry_path)};\n"
        'const port = Number(process.env.PORT || "18889");\n'
        f"{reuse_line}"
        "const srv = Bun.serve({\n"
        "  port,\n"
        '  hostname: "127.0.0.1",\n'
        "  reusePort,\n"
        "  fetch: (req: Request) => worker.fetch(req),\n"
        "});\n"
        'console.log("bun listening on http://127.0.0.1:" + srv.port);\n'
    )


def _validate_comparator_build_names(
    bin_names: tuple[str, str], comparator_meta: dict[str, Any] | None
) -> None:
    """Reject Jam build names that collide with the active comparator name."""
    if comparator_meta is None:
        return
    comp_name = comparator_meta.get("name")
    if comp_name and comp_name in bin_names:
        raise ValueError(
            f"build name cannot collide with comparator name {comp_name!r}"
        )


def _block_arm_schedule(
    binaries: list[dict[str, Any]],
    comparator_meta: dict[str, Any] | None,
    block: int,
) -> list[tuple[str, dict[str, Any]]]:
    """Return balanced arm execution order for a paired block.

    Preserves base-first on even blocks and candidate-first on odd blocks for Jam
    pairs while rotating the comparator position (after, before, between) across blocks.
    """
    jam_pair: list[tuple[str, dict[str, Any]]] = (
        [("jam", binaries[1]), ("jam", binaries[0])]
        if block % 2
        else [("jam", binaries[0]), ("jam", binaries[1])]
    )
    if comparator_meta is None:
        return jam_pair
    comp_arm: tuple[str, dict[str, Any]] = ("comparator", comparator_meta)
    slot = block % 3
    if slot == 0:
        return [jam_pair[0], jam_pair[1], comp_arm]
    if slot == 1:
        return [comp_arm, jam_pair[0], jam_pair[1]]
    return [jam_pair[0], comp_arm, jam_pair[1]]


def all_micro_workloads() -> tuple[str, ...]:
    """Return all 20 registered pure-CPU micro/holdout/extended/realworld workloads."""
    return (
        MICRO_WORKLOADS
        + HOLDOUT_WORKLOADS
        + EXTENDED_WORKLOADS
        + REALWORLD_WORKLOADS
    )


def workload_entry_path(
    name: str, bench_dir: Path, repo_root: Path | None = None
) -> Path:
    """Resolve the source entry file for any of the 12 HTTP benchmark workloads."""
    if name in FRAMEWORK_WORKLOADS:
        root = repo_root if repo_root is not None else bench_dir.parent
        return (root / FRAMEWORK_WORKLOADS[name]).resolve()
    if name in WORKLOADS:
        return (bench_dir / f"{name}.ts").resolve()
    raise ValueError(f"unknown workload: {name}")


def _workloads_for_suite(suite: str) -> tuple[str, ...]:
    if suite == "core":
        return MICRO_WORKLOADS
    if suite == "holdout":
        return HOLDOUT_WORKLOADS
    if suite == "extended":
        return EXTENDED_WORKLOADS
    if suite == "realworld":
        return REALWORLD_WORKLOADS
    if suite == "all":
        return all_micro_workloads()
    raise ValueError(
        f"unknown suite: {suite!r} (expected core, holdout, extended, realworld, or all)"
    )


def micro_entry_path(
    name: str, bench_dir: Path, repo_root: Path | None = None
) -> Path:
    """Resolve the source file for any benchmark in core, holdout, extended, or realworld suites."""
    if name in REALWORLD_WORKLOAD_PATHS:
        root = repo_root if repo_root is not None else bench_dir.parent
        return (root / REALWORLD_WORKLOAD_PATHS[name]).resolve()
    if name in EXTENDED_WORKLOADS:
        return (bench_dir / "extended" / f"{name}.ts").resolve()
    if name in HOLDOUT_WORKLOADS:
        return (bench_dir / "holdout" / f"{name}.ts").resolve()
    if name in MICRO_WORKLOADS:
        ext = ".js" if name == "dynamic_js" else ".ts"
        return (bench_dir / "micros" / f"{name}{ext}").resolve()
    raise ValueError(f"unknown microbenchmark: {name}")


def _expected_micro_checksum_entry(micro: str) -> tuple[int, int] | None:
    for table in (
        EXPECTED_MICRO_CHECKSUMS,
        EXPECTED_HOLDOUT_CHECKSUMS,
        EXPECTED_EXTENDED_CHECKSUMS,
        EXPECTED_REALWORLD_CHECKSUMS,
    ):
        if micro in table:
            return table[micro]
    return None


def calibrated_iters_for(micro: str) -> int:
    """Return the calibrated iteration count (>= 5 ms on Bun 1.5.0 AOT) for a workload."""
    if micro not in CALIBRATED_ITERS:
        raise KeyError(f"missing calibrated iters for {micro}")
    return CALIBRATED_ITERS[micro]


def _micro_iters_modes(iters_mode: str) -> tuple[str, ...]:
    if iters_mode == "default":
        return ("default",)
    if iters_mode == "calibrated":
        return ("calibrated",)
    if iters_mode == "both":
        return ("default", "calibrated")
    raise ValueError(
        f"unknown iters-mode: {iters_mode!r} (expected one of {', '.join(VALID_ITERS_MODES)})"
    )


def _micro_request_path(micro: str, iters_mode: str) -> str:
    if iters_mode == "calibrated":
        return f"/?iters={calibrated_iters_for(micro)}"
    if iters_mode == "default":
        return "/run"
    raise ValueError(f"invalid single iters_mode: {iters_mode!r}")


def parse_micro_output(
    text: str,
    expected_micro: str | None = None,
    *,
    strict_iters: bool = True,
    expected_iters: int | None = None,
) -> dict[str, Any]:
    """Parse and validate a microbenchmark JSON response."""
    data = json.loads(text)
    if not isinstance(data, dict):
        raise ValueError("microbenchmark output must be a JSON object")
    for key in ("micro", "iters", "checksum", "elapsedMs"):
        if key not in data:
            raise ValueError(f"microbenchmark output missing field: {key}")
    micro = data["micro"]
    iters = data["iters"]
    checksum = data["checksum"]
    elapsed = data["elapsedMs"]
    if not isinstance(micro, str) or not micro:
        raise ValueError(f"invalid micro name: {micro!r}")
    if expected_micro is not None and micro != expected_micro:
        raise ValueError(f"expected micro {expected_micro!r}, got {micro!r}")
    if type(iters) is not int or iters <= 0:
        raise ValueError(f"invalid iters: {iters!r}")
    if type(checksum) is not int or checksum < 0:
        raise ValueError(f"invalid checksum: {checksum!r}")
    if (
        isinstance(elapsed, bool)
        or not isinstance(elapsed, (int, float))
        or not math.isfinite(elapsed)
        or elapsed < 0
    ):
        raise ValueError(f"invalid elapsedMs: {elapsed!r}")
    expected_entry = _expected_micro_checksum_entry(micro)
    if expected_iters is not None:
        if iters != expected_iters:
            raise ValueError(
                f"microbenchmark {micro} expected iters={expected_iters}, got {iters}"
            )
        if expected_entry is not None and iters == expected_entry[0] and checksum != expected_entry[1]:
            raise AssertionError(
                f"microbenchmark {micro} checksum mismatch: expected {expected_entry[1]}, got {checksum}"
            )
    elif expected_entry is not None:
        exp_iters, exp_sum = expected_entry
        if strict_iters and iters != exp_iters:
            raise ValueError(
                f"microbenchmark {micro} expected iters={exp_iters}, got {iters}"
            )
        if iters == exp_iters and checksum != exp_sum:
            raise AssertionError(
                f"microbenchmark {micro} checksum mismatch: expected {exp_sum}, got {checksum}"
            )
    return data


def _expect_hono(text: str) -> str:
    parsed = json.loads(text)
    if parsed != {"greeting": "hi jam"}:
        raise AssertionError(f"unexpected hono body: {text!r}")
    return text


def _expect_zod(text: str) -> str:
    parsed = json.loads(text)
    expected = {"ok": True, "user": {"name": "Ada", "age": 36, "role": "user"}}
    if parsed != expected:
        raise AssertionError(f"unexpected zod body: {text!r}")
    return text


def _expect_preact_ssr(text: str) -> str:
    if text != _PREACT_SSR_EXPECTED:
        raise AssertionError(f"unexpected preact_ssr body: {text!r}")
    return text


def _parse_cli_flags(
    args: list[str], allowed_keys: frozenset[str] = _OPTION_KEYS
) -> dict[str, str]:
    values: dict[str, str] = {}
    i = 0
    while i < len(args):
        arg = args[i]
        if not arg.startswith("--"):
            raise ValueError(f"unexpected positional argument: {arg}")
        body = arg[2:]
        if "=" in body:
            key, val = body.split("=", 1)
            if key not in allowed_keys:
                raise ValueError(f"unknown option: --{key}")
            i += 1
        else:
            key = body
            if key not in allowed_keys:
                raise ValueError(f"unknown option: --{key}")
            if i + 1 >= len(args):
                raise ValueError(f"missing value for --{key}")
            val = args[i + 1]
            i += 2
        values[key] = val
    return values


def micro_options(args: list[str]) -> dict[str, Any]:
    values = _parse_cli_flags(args, _MICRO_OPTION_KEYS)
    suite = values.get("suite", "core")
    suite_workloads = _workloads_for_suite(suite)
    all_workloads = all_micro_workloads()
    selected = (
        unique(values["micros"].split(","))
        if "micros" in values
        else list(suite_workloads)
    )
    for m in selected:
        if m not in all_workloads:
            raise ValueError(f"unknown microbenchmark: {m}")
    comparator = values.get("comparator", "bun-aot")
    if comparator not in ("none", "bun-aot"):
        raise ValueError(f"unknown comparator: {comparator!r} (expected none or bun-aot)")
    iters_mode = values.get("iters-mode", "default")
    if iters_mode not in VALID_ITERS_MODES:
        raise ValueError(
            f"unknown iters-mode: {iters_mode!r} (expected one of {', '.join(VALID_ITERS_MODES)})"
        )
    return {
        "suite": suite,
        "micros": selected,
        "runs": _parse_int(values.get("runs", "5"), 100),
        "warmup": _parse_int(values.get("warmup", "1"), 20),
        "comparator": comparator,
        "bunBin": values.get("bun-bin"),
        "itersMode": iters_mode,
    }


def options(args: list[str], available: int) -> dict[str, Any]:
    values = _parse_cli_flags(args)
    selected = unique(values["workloads"].split(",")) if "workloads" in values else list(WORKLOADS)
    for w in selected:
        if w not in WORKLOADS:
            raise ValueError(f"unknown workload: {w}")
    if "requests" in values and ("duration-ms" in values or "warmup-ms" in values):
        raise ValueError("choose timed windows or fixed requests, including warmup")

    comparator = values.get("comparator", "none")
    if comparator not in ("none", "bun-aot"):
        raise ValueError(f"unknown comparator: {comparator!r} (expected none or bun-aot)")

    if "workers" in values:
        raw_workers = values["workers"].split(",")
    else:
        raw_workers = ["1", str(available)] if available > 1 else ["1"]

    has_requests = "requests" in values
    return {
        "workloads": selected,
        "workers": unique([_parse_int(w, 1024) for w in raw_workers]),
        "pairs": _parse_int(values.get("pairs", "6"), 100),
        "samples": _parse_int(values.get("samples", "5"), 100),
        "connections": (
            _parse_int(values["connections"], 4096) if "connections" in values else None
        ),
        "warmupMs": None if has_requests else _parse_int(values.get("warmup-ms", "1000"), 60000),
        "durationMs": None if has_requests else _parse_int(values.get("duration-ms", "1000"), 60000),
        "requests": _parse_int(values["requests"], 100_000_000) if has_requests else None,
        "comparator": comparator,
        "bunBin": values.get("bun-bin"),
    }


def _workload_route(
    route_id: str, path: str, artifact: str, expect: Callable[[str], str]
) -> dict[str, Any]:
    return {
        "id": route_id,
        "path": path,
        "artifact": artifact,
        "expect": expect,
        "memory": "64mb",
        "connections": 32,
    }


def _expect_hello(text: str) -> str:
    parsed = json.loads(text)
    if parsed != {"ok": True, "url": "/hello"}:
        raise AssertionError(f"unexpected /hello body: {text!r}")
    return text


def _expect_compute(text: str) -> str:
    parsed = json.loads(text)
    if parsed != {"url": "/compute", "sum": 500500, "bonus": 1001001}:
        raise AssertionError(f"unexpected /compute body: {text!r}")
    return text


def _expect_health(text: str) -> str:
    if text != "ok":
        raise AssertionError(f"unexpected /health body: {text!r}")
    return text


def _expect_webapi(text: str) -> str:
    parsed = json.loads(text)
    if parsed != {"greeting": "Hello, jam!", "encoded": "amFt"}:
        raise AssertionError(f"unexpected /api/greet body: {text!r}")
    return text


def _expect_router_json(text: str) -> str:
    parsed = json.loads(text)
    expected = {
        "version": "v1",
        "role": "admin",
        "tier": "privileged",
        "count": 3,
        "segs": ["v1", "users", "42"],
        "total": 9,
    }
    if parsed != expected:
        raise AssertionError(f"unexpected /v1/users/42 body: {text!r}")
    return text


def _expect_scoring(text: str) -> str:
    parsed = json.loads(text)
    expected = {"user": "jam", "n": 500, "score": 16683, "tier": "gold"}
    if parsed != expected:
        raise AssertionError(f"unexpected /score body: {text!r}")
    return text


def _expect_hybrid_mix(text: str) -> str:
    parsed = json.loads(text)
    expected = {"mult": 3, "n": 500, "score": 16683, "total": 50049}
    if parsed != expected:
        raise AssertionError(f"unexpected /mix body: {text!r}")
    return text


def _expect_hybrid_str(text: str) -> str:
    parsed = json.loads(text)
    expected = {"enabled": True, "prefix": "jam", "tag": "edge", "allowed": True}
    if parsed != expected:
        raise AssertionError(f"unexpected /norm body: {text!r}")
    return text


def _expect_js_light(text: str) -> str:
    parsed = json.loads(text)
    expected = {"service": "js-light", "path": "/light", "name": "jam"}
    if parsed != expected:
        raise AssertionError(f"unexpected /light body: {text!r}")
    return text


def _expect_js_heavy(text: str) -> str:
    parsed = json.loads(text)
    expected = {
        "service": "js-heavy",
        "len": len(_JS_HEAVY_MSG.encode("utf-8")),
        "sha256": _JS_HEAVY_SHA256,
        "roundtrip": _JS_HEAVY_MSG,
    }
    if parsed != expected:
        raise AssertionError(f"unexpected /heavy body: {text!r}")
    return text


def routes_for_workload(name: str, artifact: str) -> list[dict[str, Any]]:
    if name == "hello":
        return [_workload_route("hello", "/hello", artifact, _expect_hello)]
    if name == "compute":
        return [
            _workload_route("compute", "/compute", artifact, _expect_compute),
            _workload_route("compute:health", "/health", artifact, _expect_health),
        ]
    if name == "webapi":
        return [_workload_route("webapi", "/api/greet?name=jam", artifact, _expect_webapi)]
    if name == "router_json":
        return [_workload_route("router_json", "/v1/users/42?role=admin", artifact, _expect_router_json)]
    if name == "scoring":
        return [_workload_route("scoring", "/score?name=jam&n=500", artifact, _expect_scoring)]
    if name == "hybrid_mix":
        return [_workload_route("hybrid_mix", "/mix?n=500", artifact, _expect_hybrid_mix)]
    if name == "hybrid_str":
        return [_workload_route("hybrid_str", "/norm?tag=%20Edge%20", artifact, _expect_hybrid_str)]
    if name == "js_light":
        return [_workload_route("js_light", "/light?name=jam", artifact, _expect_js_light)]
    if name == "js_heavy":
        return [_workload_route("js_heavy", f"/heavy?msg={_JS_HEAVY_MSG}", artifact, _expect_js_heavy)]
    if name == "hono":
        return [_workload_route("hono", "/hello/jam", artifact, _expect_hono)]
    if name == "zod":
        return [_workload_route("zod", "/?name=Ada&age=36", artifact, _expect_zod)]
    if name == "preact_ssr":
        return [_workload_route("preact_ssr", "/?title=Edge&count=7", artifact, _expect_preact_ssr)]
    raise ValueError(f"unknown workload: {name}")


def pair_route_artifacts(
    routes_a: list[dict[str, Any]],
    routes_b: list[dict[str, Any]],
    a: str,
    b: str,
) -> list[dict[str, Any]]:
    if len(routes_a) != len(routes_b):
        raise AssertionError(f"route counts must match for {a} and {b}")
    paired: list[dict[str, Any]] = []
    for r, rb in zip(routes_a, routes_b):
        if rb["id"] != r["id"]:
            raise AssertionError(f"route id mismatch: {r['id']} vs {rb['id']}")
        if r["artifact"] == rb["artifact"]:
            raise AssertionError(
                f"{r['id']} must compile separate artifacts for {a} and {b}"
            )
        entry = dict(r)
        entry["artifactsByBinary"] = {a: r["artifact"], b: rb["artifact"]}
        paired.append(entry)
    return paired


def ensure_framework_deps(selected: list[str], repo_root: Path) -> None:
    """Install node_modules via frozen pnpm lockfile (or bun fallback) for selected npm apps."""
    npm_workloads = {**FRAMEWORK_WORKLOADS, **REALWORLD_WORKLOAD_PATHS}
    npm_packages = {**FRAMEWORK_PACKAGES, **REALWORLD_PACKAGES}
    missing = [
        name
        for name in selected
        if name in npm_workloads
        and not (repo_root / npm_workloads[name]).parents[1].joinpath("node_modules").is_dir()
    ]
    if not missing:
        return
    pnpm_bin = shutil.which("pnpm")
    if pnpm_bin:
        cmd = [pnpm_bin, "--dir", str(repo_root), "install", "--frozen-lockfile", "--ignore-scripts"]
        seen_pkgs: set[str] = set()
        for name in missing:
            pkg = npm_packages[name]
            if pkg not in seen_pkgs:
                seen_pkgs.add(pkg)
                cmd.extend(["--filter", pkg])
        subprocess.run(cmd, check=True, timeout=180)
    else:
        bun_bin = shutil.which("bun")
        if not bun_bin:
            raise RuntimeError(
                f"pnpm is required to install dependencies for framework workload(s) "
                f"{', '.join(missing)} from pnpm-lock.yaml; install pnpm or exclude them via --workloads"
            )
        seen_dirs: set[Path] = set()
        for name in missing:
            app_dir = (repo_root / npm_workloads[name]).parents[1]
            if app_dir in seen_dirs:
                continue
            seen_dirs.add(app_dir)
            subprocess.run(
                [bun_bin, "install", "--cwd", str(app_dir), "--ignore-scripts", "--no-save"],
                check=True,
                timeout=180,
            )
    still_missing = [
        name
        for name in missing
        if not (repo_root / npm_workloads[name]).parents[1].joinpath("node_modules").is_dir()
    ]
    if still_missing:
        raise RuntimeError(
            f"dependency install completed but node_modules is still missing for: {', '.join(still_missing)}"
        )


def prepare_workloads(
    selected: list[str],
    bin_names: list[str],
    deps: dict[str, Any] | None = None,
) -> list[dict[str, Any]]:
    if len(bin_names) != 2 or bin_names[0] == bin_names[1]:
        raise AssertionError("expected two distinct builds")
    a, b = bin_names
    d = deps or {}
    bench_dir = Path(d.get("benchDir", "src/bench")).resolve()
    repo_root = Path(d.get("repoRoot", bench_dir.parent)).resolve()
    out_dir = Path(d.get("outDir", bench_dir / "results")).resolve()
    compiler_for = d.get("compilerFor", lambda bin_name: str(Path("bins", bin_name).resolve()))
    ensure_deps = d.get("ensureFrameworkDeps", ensure_framework_deps)
    ensure_deps(selected, repo_root)

    def default_build(compiler: str, entry_path: str, artifact: str) -> str:
        Path(artifact).parent.mkdir(parents=True, exist_ok=True)
        return _exec([compiler, "build", entry_path, "-o", artifact])

    build_simple = d.get("buildSimple", default_build)
    routes_by_bin: dict[str, list[dict[str, Any]]] = {a: [], b: []}
    for name in selected:
        if name not in WORKLOADS:
            raise ValueError(f"unknown workload: {name}")
        entry_path = str(workload_entry_path(name, bench_dir, repo_root))
        for bin_name in (a, b):
            compiler = compiler_for(bin_name)
            artifact = str(out_dir / f"{name}-{bin_name}-http.jam")
            build_simple(compiler, entry_path, artifact)
            routes_by_bin[bin_name].extend(routes_for_workload(name, artifact))
    return pair_route_artifacts(routes_by_bin[a], routes_by_bin[b], a, b)


def _drain_stderr(stream, state: dict[str, Any], lock: threading.Lock) -> None:
    try:
        while True:
            chunk = stream.read(4096)
            if not chunk:
                break
            text = chunk.decode("utf-8", errors="replace")
            with lock:
                state["stderr"] = (state["stderr"] + text)[-2000:]
    finally:
        stream.close()


def _drain_stdout(stream) -> None:
    try:
        while stream.read(4096):
            pass
    finally:
        stream.close()


def _kill_process(proc: subprocess.Popen[bytes] | None) -> None:
    if proc is None:
        return
    if proc.poll() is None:
        try:
            proc.kill()
        except ProcessLookupError:
            pass


def _load(
    url: str,
    connections: int,
    opts: dict[str, Any],
    warmup: bool,
    abort_event: threading.Event,
) -> dict[str, Any]:
    if abort_event.is_set():
        raise _BenchmarkAborted("benchmark interrupted")

    requests = opts.get("requests")
    if requests:
        limit = ["-n", str(requests)]
        timeout_sec = 600.0
    else:
        ms = opts["warmupMs"] if warmup else opts["durationMs"]
        limit = ["-w", "-z", f"{ms}ms"]
        timeout_sec = 90.0

    cmd = [
        "oha",
        *limit,
        "-r",
        "0",
        "-c",
        str(connections),
        "--no-tui",
        "--output-format",
        "json",
        url,
    ]
    out_chunks: list[bytes] = []
    err_chunks: list[bytes] = []
    buf_state: dict[str, Any] = {"overflow": False}

    def _reader(stream, bucket: list[bytes]) -> None:
        total = 0
        try:
            while True:
                data = stream.read(65536)
                if not data:
                    break
                total += len(data)
                if total > MAX_OHA_BUFFER:
                    buf_state["overflow"] = True
                    break
                bucket.append(data)
        finally:
            stream.close()

    with subprocess.Popen(
        cmd,
        stdin=subprocess.DEVNULL,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
    ) as proc:
        t_out = threading.Thread(target=_reader, args=(proc.stdout, out_chunks), daemon=True)
        t_err = threading.Thread(target=_reader, args=(proc.stderr, err_chunks), daemon=True)
        t_out.start()
        t_err.start()
        deadline = time.monotonic() + timeout_sec
        try:
            while proc.poll() is None:
                if buf_state["overflow"]:
                    _kill_process(proc)
                    proc.wait()
                    raise RuntimeError("oha output exceeded 16 MiB limit")
                if abort_event.is_set():
                    _kill_process(proc)
                    proc.wait()
                    raise _BenchmarkAborted("benchmark interrupted")
                if time.monotonic() >= deadline:
                    _kill_process(proc)
                    proc.wait()
                    raise TimeoutError(f"oha timed out after {timeout_sec}s")
                time.sleep(0.02)
            rc = proc.wait()
        finally:
            if proc.poll() is None:
                _kill_process(proc)
                proc.wait()
            t_out.join(timeout=2.0)
            t_err.join(timeout=2.0)
    if buf_state["overflow"]:
        raise RuntimeError("oha output exceeded 16 MiB limit")
    if rc != 0:
        err_text = b"".join(err_chunks).decode("utf-8", errors="replace")
        raise RuntimeError(f"oha failed ({rc}): {err_text}")
    stdout_text = b"".join(out_chunks).decode("utf-8")
    return window_stats(json.loads(stdout_text), requests)


def with_server(
    command: str,
    args: list[str],
    run: Callable[[str, int, threading.Event], T],
) -> T:
    """Spawn Jam and wait for its listening banner, guaranteeing cleanup on exit/signal."""
    abort_event = threading.Event()
    signal_aborted = threading.Event()
    teardown = threading.Event()
    abort_lock = threading.Lock()
    abort_state: dict[str, Any] = {"reason": None}
    err_state: dict[str, Any] = {"stderr": ""}
    err_lock = threading.Lock()
    child_holder: dict[str, subprocess.Popen[bytes] | None] = {"proc": None}

    def _trigger_abort(reason: str) -> None:
        with abort_lock:
            if abort_state["reason"] is None:
                abort_state["reason"] = reason
        abort_event.set()
        _kill_process(child_holder["proc"])

    def _trigger_signal_abort(reason: str) -> None:
        signal_aborted.set()
        _trigger_abort(reason)

    registered = _register_abort(_trigger_signal_abort)
    timer: threading.Timer | None = None
    err_thread: threading.Thread | None = None
    out_thread: threading.Thread | None = None
    exit_thread: threading.Thread | None = None

    try:
        try:
            child = subprocess.Popen(
                [command, *args],
                stdin=subprocess.DEVNULL,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
            )
        except OSError as exc:
            _trigger_abort(str(exc))
            raise RuntimeError(f"{exc}: ") from exc

        try:
            child_holder["proc"] = child
            if abort_event.is_set():
                _kill_process(child)
            assert child.stdout is not None
            assert child.stderr is not None

            err_thread = threading.Thread(
                target=_drain_stderr, args=(child.stderr, err_state, err_lock), daemon=True
            )
            err_thread.start()

            def _watch_exit() -> None:
                rc = child.wait()
                if not teardown.is_set():
                    _trigger_abort(f"Jam exited ({rc})")

            exit_thread = threading.Thread(target=_watch_exit, daemon=True)
            exit_thread.start()

            timer = threading.Timer(30.0, _trigger_abort, args=("Jam startup timed out",))
            timer.daemon = True
            timer.start()

            address: str | None = None
            while not abort_event.is_set():
                raw_line = child.stdout.readline()
                if not raw_line:
                    break
                line = raw_line.decode("utf-8", errors="replace").rstrip("\r\n")
                match = _LISTENING_RE.match(line)
                if match:
                    address = match.group(1)
                    break

            timer.cancel()
            if address is None:
                if abort_event.is_set():
                    raise RuntimeError(abort_state["reason"] or "benchmark aborted")
                rc = child.poll()
                if rc is None:
                    try:
                        rc = child.wait(timeout=0.5)
                    except subprocess.TimeoutExpired:
                        rc = None
                if rc is not None:
                    raise RuntimeError(f"Jam exited ({rc})")
                raise RuntimeError("Jam closed stdout before reporting its address")

            out_thread = threading.Thread(
                target=_drain_stdout, args=(child.stdout,), daemon=True
            )
            out_thread.start()

            if abort_event.is_set():
                raise RuntimeError(abort_state["reason"] or "benchmark aborted")
            result = run(address, child.pid, abort_event)
            if abort_event.is_set():
                raise RuntimeError(abort_state["reason"] or "benchmark aborted")
            return result
        except BaseException as cause:
            if timer is not None:
                timer.cancel()
            teardown.set()
            _kill_process(child)
            child.wait()
            if err_thread is not None:
                err_thread.join(timeout=1.0)
            with err_lock:
                stderr_tail = err_state["stderr"]
            with abort_lock:
                reason = abort_state["reason"] or str(cause)
            if signal_aborted.is_set() or isinstance(cause, _BenchmarkAborted):
                raise _BenchmarkAborted(f"{reason}: {stderr_tail}") from cause
            raise RuntimeError(f"{reason}: {stderr_tail}") from cause
        finally:
            if timer is not None:
                timer.cancel()
            teardown.set()
            _kill_process(child)
            child.wait()
            if exit_thread is not None:
                exit_thread.join(timeout=1.0)
            if out_thread is not None:
                out_thread.join(timeout=1.0)
            if err_thread is not None:
                err_thread.join(timeout=1.0)
            if (
                child.stdout is not None
                and not child.stdout.closed
                and (out_thread is None or not out_thread.is_alive())
            ):
                child.stdout.close()
            if (
                child.stderr is not None
                and not child.stderr.closed
                and (err_thread is None or not err_thread.is_alive())
            ):
                child.stderr.close()
    finally:
        if timer is not None:
            timer.cancel()
        _unregister_abort(_trigger_signal_abort, registered)


def process_tree_rss_kb(root_pid: int) -> int:
    """Sum Linux VmRSS across the host server and all live child worker processes."""
    from proc_mem import read_process_tree_direct

    return int(read_process_tree_direct(root_pid)["rssKb"])


def count_label(workers: int) -> str:
    return f"{workers}w"


def _http_get_no_redirect(url: str, timeout_sec: float = 5.0) -> tuple[int, str]:
    parts = urlsplit(url)
    path = parts.path or "/"
    if parts.query:
        path = f"{path}?{parts.query}"
    status, _hdrs, body = http_request(
        parts.port or 80,
        path,
        host=parts.hostname or "127.0.0.1",
        timeout=timeout_sec,
    )
    return status, body


def _cpu_model() -> str:
    cpuinfo = Path("/proc/cpuinfo")
    if cpuinfo.is_file():
        for line in cpuinfo.read_text(encoding="utf-8", errors="replace").splitlines():
            if line.startswith("model name"):
                _, _, val = line.partition(":")
                if val.strip():
                    return val.strip()
    return platform.processor() or platform.machine()


def _total_memory_bytes() -> int:
    try:
        return int(os.sysconf("SC_PAGE_SIZE") * os.sysconf("SC_PHYS_PAGES"))
    except (ValueError, OSError, AttributeError):
        return 0


def _measure(
    binary: dict[str, Any],
    route: dict[str, Any],
    workers: int,
    meta: dict[str, Any],
) -> dict[str, Any]:
    opts = meta["options"]
    mask = ",".join(str(x) for x in meta["server"])
    connections = opts["connections"] if opts["connections"] is not None else route["connections"]
    port = free_port()
    start = time.perf_counter()
    artifact = route.get("artifactsByBinary", {}).get(binary["name"], route["artifact"])
    args = [
        "-c",
        mask,
        f"bins/{binary['name']}",
        "serve",
        artifact,
        "--host",
        "127.0.0.1",
        "--port",
        str(port),
        "--max-workers",
        str(workers),
        "--max-memory",
        route["memory"],
        "--max-cpu",
        "1s",
    ]

    def _run(address: str, pid: int, abort_event: threading.Event) -> dict[str, Any]:
        url = address + route["path"]
        status, body = _http_get_no_redirect(url, timeout_sec=5.0)
        if status != 200:
            raise AssertionError(f"expected HTTP 200 from {url}, got {status}")
        cold_ms = (time.perf_counter() - start) * 1000.0
        response_hash = sha256_bytes(route["expect"](body))
        warmup = _load(url, connections, opts, True, abort_event)
        windows = [
            _load(url, connections, opts, False, abort_event)
            for _ in range(opts["samples"])
        ]
        mem = process_tree_memory_kb(pid)
        total_rss_kb = mem["rssKb"]
        if not mem["foundRoot"] or total_rss_kb <= 0:
            raise AssertionError("server exited or RSS unavailable")
        row: dict[str, Any] = {
            "name": binary["name"],
            "route": route["id"],
            "workers": workers,
            "connections": connections,
            "mask": mask,
            "address": address,
            "coldMs": cold_ms,
            "responseHash": response_hash,
            "rssMiB": total_rss_kb / 1024.0,
            "processCount": mem["processCount"],
            "warmup": warmup,
            "windows": windows,
        }
        if mem["pssKb"] is not None:
            row["pssMiB"] = mem["pssKb"] / 1024.0
            row["privateDirtyMiB"] = mem["privateDirtyKb"] / 1024.0
            row["sharedCleanMiB"] = mem["sharedCleanKb"] / 1024.0
        elif mem["smapsPermissionDenied"] or mem.get("helperError") or mem.get("smapsMissing"):
            print(
                f"warning: smaps_rollup unavailable for {binary['name']} "
                f"{route['id']} {count_label(workers)} ({mem['smapsReadable']}/{mem['smapsTotal']} readable, "
                f"helper={mem.get('helperError')!r})",
                file=sys.stderr,
            )
        return row

    return with_server("taskset", args, _run)


def _measure_micro_jam(
    binary_name: str,
    micro: str,
    artifact: str,
    opts: dict[str, Any],
    server_mask: str,
    *,
    iters_mode: str = "default",
    tag_mode: bool = False,
) -> list[dict[str, Any]]:
    port = free_port()
    args = [
        "-c",
        server_mask,
        f"bins/{binary_name}",
        "serve",
        artifact,
        "--host",
        "127.0.0.1",
        "--port",
        str(port),
        "--max-workers",
        "1",
        "--max-memory",
        "64mb",
        "--max-cpu",
        "5s",
    ]
    req_path = _micro_request_path(micro, iters_mode)
    expected_iters = calibrated_iters_for(micro) if iters_mode == "calibrated" else None

    def _run(address: str, _pid: int, _abort_event: threading.Event) -> list[dict[str, Any]]:
        url = address + req_path
        for _ in range(opts["warmup"]):
            status, body = _http_get_no_redirect(url, timeout_sec=30.0)
            if status != 200:
                raise AssertionError(f"micro {micro} warmup HTTP {status}")
            parse_micro_output(body, micro, expected_iters=expected_iters)
        rows: list[dict[str, Any]] = []
        for run_idx in range(opts["runs"]):
            status, body = _http_get_no_redirect(url, timeout_sec=30.0)
            if status != 200:
                raise AssertionError(f"micro {micro} run {run_idx} HTTP {status}")
            parsed = parse_micro_output(body, micro, expected_iters=expected_iters)
            row: dict[str, Any] = {"name": binary_name, "run": run_idx, **parsed}
            if tag_mode or iters_mode != "default":
                row["itersMode"] = iters_mode
            rows.append(row)
        return rows

    return with_server("taskset", args, _run)


def _with_bun_cluster(
    cmd: list[str],
    env: dict[str, str],
    workers: int,
    run: Callable[[str, list[int], threading.Event], T],
    *,
    label: str,
    startup_timeout_sec: float = 15.0,
) -> T:
    """Spawn `workers` compiled Bun AOT HTTP servers (sharing a port via reusePort when >1)."""
    if workers < 1:
        raise ValueError(f"workers must be >= 1, got {workers}")
    abort_event = threading.Event()
    abort_lock = threading.Lock()
    abort_state: dict[str, Any] = {"reason": None}
    procs: list[subprocess.Popen[bytes]] = []
    procs_lock = threading.Lock()

    def _trigger_abort(reason: str) -> None:
        with abort_lock:
            if abort_state["reason"] is None:
                abort_state["reason"] = reason
        abort_event.set()
        with procs_lock:
            for p in procs:
                _kill_process(p)

    registered = _register_abort(_trigger_abort)
    err_state: dict[str, Any] = {"stderr": ""}
    err_lock = threading.Lock()
    err_threads: list[threading.Thread | None] = []
    out_threads: list[threading.Thread | None] = []
    try:
        for _ in range(workers):
            proc = subprocess.Popen(
                cmd,
                stdin=subprocess.DEVNULL,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                env=env,
            )
            with procs_lock:
                procs.append(proc)
            out_threads.append(None)
            err_threads.append(None)
            if abort_event.is_set():
                _kill_process(proc)
                raise _BenchmarkAborted(abort_state["reason"] or "benchmark interrupted")
            assert proc.stdout is not None
            assert proc.stderr is not None
            t_err = threading.Thread(
                target=_drain_stderr, args=(proc.stderr, err_state, err_lock), daemon=True
            )
            err_threads[-1] = t_err
            t_err.start()

        deadline = time.monotonic() + startup_timeout_sec
        addresses: list[str | None] = [None] * workers
        pending_bufs: list[bytes] = [b""] * workers
        remaining_indices = list(range(workers))
        while remaining_indices and not abort_event.is_set():
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                break
            fd_to_idx: dict[int, int] = {}
            for idx in list(remaining_indices):
                p = procs[idx]
                assert p.stdout is not None
                fd_to_idx[p.stdout.fileno()] = idx
            readable, _, _ = select.select(list(fd_to_idx.keys()), [], [], min(remaining, 0.1))
            if not readable:
                if any(procs[idx].poll() is not None for idx in remaining_indices):
                    break
                continue
            for fd in readable:
                idx = fd_to_idx[fd]
                chunk = os.read(fd, 4096)
                if not chunk:
                    remaining_indices.remove(idx)
                    continue
                pending_bufs[idx] += chunk
                while b"\n" in pending_bufs[idx]:
                    raw_line, pending_bufs[idx] = pending_bufs[idx].split(b"\n", 1)
                    line = raw_line.decode("utf-8", errors="replace").strip()
                    if line.startswith("bun listening on http://127.0.0.1:"):
                        addresses[idx] = line.split("bun listening on ", 1)[1].strip()
                        remaining_indices.remove(idx)
                        break

        if any(addr is None for addr in addresses):
            if abort_event.is_set():
                raise _BenchmarkAborted(abort_state["reason"] or "benchmark interrupted")
            with err_lock:
                tail = err_state["stderr"]
            if time.monotonic() >= deadline:
                raise TimeoutError(
                    f"bun AOT comparator timed out after {startup_timeout_sec}s for {label}: {tail}"
                )
            raise RuntimeError(f"bun AOT comparator failed to start for {label}: {tail}")

        address = addresses[0]
        assert address is not None
        for idx, proc in enumerate(procs):
            assert proc.stdout is not None
            t_out = threading.Thread(
                target=_drain_stdout, args=(proc.stdout,), daemon=True
            )
            out_threads[idx] = t_out
            t_out.start()

        if abort_event.is_set():
            raise _BenchmarkAborted(abort_state["reason"] or "benchmark interrupted")
        result = run(address, [p.pid for p in procs], abort_event)
        if abort_event.is_set():
            raise _BenchmarkAborted(abort_state["reason"] or "benchmark interrupted")
        return result
    finally:
        with procs_lock:
            to_stop = list(procs)
        for proc in to_stop:
            _kill_process(proc)
        for idx, proc in enumerate(to_stop):
            try:
                proc.wait(timeout=5.0)
            except subprocess.TimeoutExpired:
                _kill_process(proc)
                proc.wait()
            t_out = out_threads[idx] if idx < len(out_threads) else None
            t_err = err_threads[idx] if idx < len(err_threads) else None
            if t_out is not None:
                t_out.join(timeout=1.0)
            if t_err is not None:
                t_err.join(timeout=1.0)
            if (
                proc.stdout is not None
                and not proc.stdout.closed
                and (t_out is None or not t_out.is_alive())
            ):
                proc.stdout.close()
            if (
                proc.stderr is not None
                and not proc.stderr.closed
                and (t_err is None or not t_err.is_alive())
            ):
                proc.stderr.close()
        _unregister_abort(_trigger_abort, registered)


def _with_bun_server(
    cmd: list[str],
    env: dict[str, str],
    run: Callable[[str, int, threading.Event], T],
    *,
    label: str,
    startup_timeout_sec: float = 15.0,
) -> T:
    """Spawn a single compiled Bun AOT HTTP server, wait for listening banner, and guarantee cleanup."""
    return _with_bun_cluster(
        cmd,
        env,
        1,
        lambda address, pids, abort_event: run(address, pids[0], abort_event),
        label=label,
        startup_timeout_sec=startup_timeout_sec,
    )


def _measure_micro_bun_aot(
    bun_bin: str,
    comp_name: str,
    micro: str,
    entry_path: str,
    out_dir: Path,
    opts: dict[str, Any],
    server_mask: str,
    *,
    iters_mode: str = "default",
    tag_mode: bool = False,
    prebuilt_bin: str | None = None,
    startup_timeout_sec: float = 15.0,
    build_timeout_sec: float = 180.0,
    spawn_prefix: list[str] | None = None,
) -> list[dict[str, Any]]:
    if prebuilt_bin is not None:
        outfile = Path(prebuilt_bin)
    else:
        wrapper = out_dir / f"{micro}-bun-aot.ts"
        outfile = out_dir / f"{micro}-bun-aot-bin"
        wrapper.write_text(
            _bun_http_wrapper_source(micro, entry_path),
            encoding="utf-8",
        )
        extra_flags = ("--jsx-runtime", "classic") if entry_path.endswith(".tsx") else ()
        subprocess.run(
            bun_aot_build_cmd(bun_bin, str(wrapper), str(outfile), extra_flags=extra_flags),
            stdin=subprocess.DEVNULL,
            check=True,
            timeout=build_timeout_sec,
        )
    port = free_port()
    env = os.environ.copy()
    env["PORT"] = str(port)
    env["BUN_REUSE_PORT"] = "0"
    prefix = ["taskset", "-c", server_mask] if spawn_prefix is None else spawn_prefix
    req_path = _micro_request_path(micro, iters_mode)
    expected_iters = calibrated_iters_for(micro) if iters_mode == "calibrated" else None

    def _run(address: str, _pid: int, abort_event: threading.Event) -> list[dict[str, Any]]:
        url = address + req_path
        for _ in range(opts["warmup"]):
            if abort_event.is_set():
                raise _BenchmarkAborted("benchmark interrupted")
            status, body = _http_get_no_redirect(url, timeout_sec=30.0)
            if status != 200:
                raise AssertionError(f"bun micro {micro} warmup HTTP {status}")
            parse_micro_output(body, micro, expected_iters=expected_iters)
        rows: list[dict[str, Any]] = []
        for run_idx in range(opts["runs"]):
            if abort_event.is_set():
                raise _BenchmarkAborted("benchmark interrupted")
            status, body = _http_get_no_redirect(url, timeout_sec=30.0)
            if status != 200:
                raise AssertionError(f"bun micro {micro} run {run_idx} HTTP {status}")
            parsed = parse_micro_output(body, micro, expected_iters=expected_iters)
            row: dict[str, Any] = {"name": comp_name, "run": run_idx, **parsed}
            if tag_mode or iters_mode != "default":
                row["itersMode"] = iters_mode
            rows.append(row)
        return rows

    return _with_bun_server(
        [*prefix, str(outfile)],
        env,
        _run,
        label=micro,
        startup_timeout_sec=startup_timeout_sec,
    )


def _prepare_bun_http_binaries(
    bun_bin: str,
    selected: list[str],
    bench_dir: Path,
    repo_root: Path,
    out_dir: Path,
    *,
    build_timeout_sec: float = 180.0,
) -> dict[str, str]:
    """Compile each requested HTTP workload with Bun 1.5 --compile --aot."""
    compiled: dict[str, str] = {}
    for name in selected:
        entry_path = str(workload_entry_path(name, bench_dir, repo_root))
        wrapper = out_dir / f"{name}-bun-aot-http.ts"
        outfile = out_dir / f"{name}-bun-aot-http-bin"
        wrapper.write_text(
            _bun_http_wrapper_source(name, entry_path, reuse_port=True),
            encoding="utf-8",
        )
        extra_flags = ("--jsx-runtime", "classic") if entry_path.endswith(".tsx") else ()
        subprocess.run(
            bun_aot_build_cmd(bun_bin, str(wrapper), str(outfile), extra_flags=extra_flags),
            stdin=subprocess.DEVNULL,
            check=True,
            timeout=build_timeout_sec,
        )
        compiled[name] = str(outfile)
    return compiled


def _sum_cluster_memory_kb(pids: list[int]) -> dict[str, Any]:
    """Aggregate Linux process-tree memory metrics across a multi-process cluster."""
    total_rss = 0
    total_procs = 0
    total_pss = 0
    total_dirty = 0
    total_shared = 0
    all_found = True
    all_smaps = True
    for pid in pids:
        mem = process_tree_memory_kb(pid)
        if not mem["foundRoot"] or mem["rssKb"] <= 0:
            all_found = False
        total_rss += int(mem["rssKb"])
        total_procs += int(mem["processCount"])
        if mem.get("pssKb") is None:
            all_smaps = False
        else:
            total_pss += int(mem["pssKb"])
            total_dirty += int(mem["privateDirtyKb"])
            total_shared += int(mem["sharedCleanKb"])
    return {
        "foundRoot": all_found and bool(pids),
        "processCount": total_procs,
        "rssKb": total_rss,
        "pssKb": total_pss if (all_smaps and pids) else None,
        "privateDirtyKb": total_dirty if (all_smaps and pids) else None,
        "sharedCleanKb": total_shared if (all_smaps and pids) else None,
    }


def _measure_http_bun_aot(
    comparator: dict[str, Any],
    route: dict[str, Any],
    workers: int,
    meta: dict[str, Any],
    *,
    spawn_prefix: list[str] | None = None,
) -> dict[str, Any]:
    """Measure `workers` Bun 1.5 AOT HTTP process(es) under the exact same oha load & CPU mask."""
    opts = meta["options"]
    mask = ",".join(str(x) for x in meta["server"])
    connections = opts["connections"] if opts["connections"] is not None else route["connections"]
    port = free_port()
    env = os.environ.copy()
    env["PORT"] = str(port)
    env["BUN_REUSE_PORT"] = "1" if workers > 1 else "0"
    prefix = ["taskset", "-c", mask] if spawn_prefix is None else spawn_prefix
    bun_binary = route["bunBinary"]
    start = time.perf_counter()

    def _run(address: str, pids: list[int], abort_event: threading.Event) -> dict[str, Any]:
        url = address + route["path"]
        status, body = _http_get_no_redirect(url, timeout_sec=5.0)
        if status != 200:
            raise AssertionError(f"expected HTTP 200 from bun {url}, got {status}")
        cold_ms = (time.perf_counter() - start) * 1000.0
        response_hash = sha256_bytes(route["expect"](body))
        warmup = _load(url, connections, opts, True, abort_event)
        windows = [
            _load(url, connections, opts, False, abort_event)
            for _ in range(opts["samples"])
        ]
        mem = _sum_cluster_memory_kb(pids)
        total_rss_kb = mem["rssKb"]
        if not mem["foundRoot"] or total_rss_kb <= 0:
            raise AssertionError("bun comparator server exited or RSS unavailable")
        row: dict[str, Any] = {
            "name": comparator["name"],
            "arm": "comparator",
            "route": route["id"],
            "workers": workers,
            "connections": connections,
            "mask": mask,
            "address": address,
            "coldMs": cold_ms,
            "responseHash": response_hash,
            "rssMiB": total_rss_kb / 1024.0,
            "processCount": mem["processCount"],
            "warmup": warmup,
            "windows": windows,
        }
        if mem["pssKb"] is not None:
            row["pssMiB"] = mem["pssKb"] / 1024.0
            row["privateDirtyMiB"] = mem["privateDirtyKb"] / 1024.0
            row["sharedCleanMiB"] = mem["sharedCleanKb"] / 1024.0
        return row

    return _with_bun_cluster(
        [*prefix, bun_binary],
        env,
        workers,
        _run,
        label=f"{comparator['name']} {route['id']} {workers}w",
        startup_timeout_sec=15.0,
    )


def _resolve_bun_comparator(opts: dict[str, Any]) -> tuple[dict[str, Any] | None, str | None]:
    if opts.get("comparator") != "bun-aot":
        return None, None
    bun_bin = opts.get("bunBin") or shutil.which("bun") or str(Path.home() / "bin" / "bun")
    if not Path(bun_bin).exists():
        raise RuntimeError(
            f"Bun 1.5 AOT comparator requested but not found at {bun_bin}. "
            "Run bench/box/http-prepare.sh --install-only first or pass --comparator none."
        )
    bun_ver = validate_bun_aot_version(_exec([bun_bin, "--version"]))
    return (
        {
            "name": "bun-aot",
            "label": f"Bun {bun_ver} AOT",
            "version": bun_ver,
            "tag": BUN_PINNED_TAG,
            "flags": list(BUN_AOT_FLAGS),
            "sha256": sha256_file(bun_bin),
        },
        bun_bin,
    )


def run_micros(argv: list[str]) -> int:
    if len(argv) < 3:
        raise AssertionError(
            "usage: http_ab.py micros <result> <base> <candidate> [--suite core|holdout|extended|realworld|all] [--micros ...] [--runs N] [--warmup N] [--comparator bun-aot|none] [--iters-mode default|calibrated|both]"
        )
    name, a, b, *args = argv
    if not (all(_VALID_NAME_RE.fullmatch(n) for n in (name, a, b)) and a != b):
        raise AssertionError("expected a result and two distinct builds")

    opts = micro_options(args)
    iters_mode = opts["itersMode"]
    modes_to_run = _micro_iters_modes(iters_mode)
    tag_mode = iters_mode != "default"
    topology = _exec(["lscpu", "-p=CPU,CORE,SOCKET"])
    cpu_layout = placement(
        topology,
        os.environ.get("JAM_SERVER_CPUS") or None,
        os.environ.get("JAM_CLIENT_CPUS") or None,
    )
    server = cpu_layout["server"]
    client = cpu_layout["client"]
    server_mask = ",".join(str(x) for x in server)

    binaries = [
        {
            "name": bin_name,
            "revision": _read(f"bins/{bin_name}.rev"),
            "sha256": sha256_file(f"bins/{bin_name}"),
        }
        for bin_name in (a, b)
    ]

    comparator_meta, bun_bin = _resolve_bun_comparator(opts)
    _validate_comparator_build_names((a, b), comparator_meta)

    out = Path("results") / name
    out.mkdir(parents=True, exist_ok=True)
    artifact_out = Path("results") / f"{name}-artifacts"
    artifact_out.mkdir(parents=True, exist_ok=True)
    bench_dir = Path("src/bench").resolve()
    repo_root = bench_dir.parent
    ensure_framework_deps(opts["micros"], repo_root)

    def write_exclusive(filename: str, text: str) -> None:
        with (out / filename).open("x", encoding="utf-8") as fh:
            fh.write(text)

    meta_opts: dict[str, Any] = {
        "suite": opts["suite"],
        "micros": opts["micros"],
        "runs": opts["runs"],
        "warmup": opts["warmup"],
        "comparator": opts["comparator"],
    }
    if iters_mode != "default":
        meta_opts["itersMode"] = iters_mode

    meta: dict[str, Any] = {
        "schema": 1,
        "mode": "micros",
        "name": name,
        "binaries": binaries,
        "comparator": comparator_meta,
        "harness": _read("revision"),
        "options": meta_opts,
        "server": server,
        "client": client,
        "topology": topology,
        "started": datetime.now(timezone.utc).isoformat().replace("+00:00", "Z"),
        "cpu": _cpu_model(),
        "totalMemory": _total_memory_bytes(),
        "kernel": platform.release(),
        "python": platform.python_version(),
        "command": ["bench/box/benchbox", "micros-ab", a, b, *args],
    }
    if iters_mode != "default":
        meta["calibratedIters"] = {m: calibrated_iters_for(m) for m in opts["micros"]}
    write_exclusive("metadata.json", json.dumps(meta, indent=2) + "\n")

    _exec(["taskset", "-apc", ",".join(str(x) for x in client), str(os.getpid())])
    raw_path = out / "raw.jsonl"
    rows: list[dict[str, Any]] = []
    for micro in opts["micros"]:
        entry = str(micro_entry_path(micro, bench_dir, repo_root))
        print(f"Micro {micro}", file=sys.stderr)
        for bin_name in (a, b):
            art = str((artifact_out / f"{micro}-{bin_name}.jam").resolve())
            try:
                _exec([str(Path("bins", bin_name).resolve()), "build", entry, "-o", art])
            except _BenchmarkAborted:
                raise
            except Exception as exc:
                err_msg = str(exc).strip().splitlines()[0] if str(exc).strip() else type(exc).__name__
                print(f"Micro {micro} [{bin_name}] ERR: {err_msg}", file=sys.stderr)
                for m in modes_to_run:
                    err_row: dict[str, Any] = {"name": bin_name, "micro": micro, "error": err_msg}
                    if tag_mode:
                        err_row["itersMode"] = m
                    with raw_path.open("a", encoding="utf-8") as fh:
                        fh.write(json.dumps(err_row) + "\n")
                    rows.append(err_row)
                continue
            for m in modes_to_run:
                try:
                    bin_rows = _measure_micro_jam(
                        bin_name,
                        micro,
                        art,
                        opts,
                        server_mask,
                        iters_mode=m,
                        tag_mode=tag_mode,
                    )
                    for row in bin_rows:
                        with raw_path.open("a", encoding="utf-8") as fh:
                            fh.write(json.dumps(row) + "\n")
                        rows.append(row)
                except _BenchmarkAborted:
                    raise
                except Exception as exc:
                    err_msg = str(exc).strip().splitlines()[0] if str(exc).strip() else type(exc).__name__
                    print(f"Micro {micro} [{bin_name}/{m}] ERR: {err_msg}", file=sys.stderr)
                    err_row = {"name": bin_name, "micro": micro, "error": err_msg}
                    if tag_mode:
                        err_row["itersMode"] = m
                    with raw_path.open("a", encoding="utf-8") as fh:
                        fh.write(json.dumps(err_row) + "\n")
                    rows.append(err_row)
        if comparator_meta is not None and bun_bin is not None:
            bun_prebuilt: str | None = None
            bun_build_err: str | None = None
            if len(modes_to_run) > 1:
                try:
                    wrapper = artifact_out / f"{micro}-bun-aot.ts"
                    outfile = artifact_out / f"{micro}-bun-aot-bin"
                    wrapper.write_text(
                        _bun_http_wrapper_source(micro, entry),
                        encoding="utf-8",
                    )
                    extra_flags = ("--jsx-runtime", "classic") if entry.endswith(".tsx") else ()
                    subprocess.run(
                        bun_aot_build_cmd(bun_bin, str(wrapper), str(outfile), extra_flags=extra_flags),
                        stdin=subprocess.DEVNULL,
                        check=True,
                        timeout=180.0,
                    )
                    bun_prebuilt = str(outfile)
                except _BenchmarkAborted:
                    raise
                except Exception as exc:
                    bun_build_err = str(exc).strip().splitlines()[0] if str(exc).strip() else type(exc).__name__
            for m in modes_to_run:
                if bun_build_err is not None:
                    print(
                        f"Micro {micro} [{comparator_meta['name']}/{m}] ERR: {bun_build_err}",
                        file=sys.stderr,
                    )
                    err_row = {
                        "name": comparator_meta["name"],
                        "micro": micro,
                        "error": bun_build_err,
                    }
                    if tag_mode:
                        err_row["itersMode"] = m
                    with raw_path.open("a", encoding="utf-8") as fh:
                        fh.write(json.dumps(err_row) + "\n")
                    rows.append(err_row)
                    continue
                try:
                    comp_rows = _measure_micro_bun_aot(
                        bun_bin,
                        comparator_meta["name"],
                        micro,
                        entry,
                        artifact_out,
                        opts,
                        server_mask,
                        iters_mode=m,
                        tag_mode=tag_mode,
                        prebuilt_bin=bun_prebuilt,
                    )
                    for row in comp_rows:
                        with raw_path.open("a", encoding="utf-8") as fh:
                            fh.write(json.dumps(row) + "\n")
                        rows.append(row)
                except _BenchmarkAborted:
                    raise
                except Exception as exc:
                    err_msg = str(exc).strip().splitlines()[0] if str(exc).strip() else type(exc).__name__
                    print(
                        f"Micro {micro} [{comparator_meta['name']}/{m}] ERR: {err_msg}",
                        file=sys.stderr,
                    )
                    err_row = {
                        "name": comparator_meta["name"],
                        "micro": micro,
                        "error": err_msg,
                    }
                    if tag_mode:
                        err_row["itersMode"] = m
                    with raw_path.open("a", encoding="utf-8") as fh:
                        fh.write(json.dumps(err_row) + "\n")
                    rows.append(err_row)

    rendered = micro_reports(meta, rows)
    write_exclusive("summary.csv", rendered["csv"])
    write_exclusive("report.md", rendered["md"])
    readme = (
        f"# Reproduce {name}\n\n"
        f"Build {a} and {b} at their metadata.json revisions with benchbox build, "
        f"then sync harness {meta['harness']}.\n\n"
        f"    JAM_SERVER_CPUS={server_mask} "
        f"JAM_CLIENT_CPUS={','.join(str(x) for x in client)} "
        f"{' '.join(meta['command'])}\n\n"
        "Verify files with shasum -a 256 -c checksums.txt.\n"
    )
    write_exclusive("README.md", readme)
    checksum_files = ("README.md", "metadata.json", "raw.jsonl", "summary.csv", "report.md")
    checksum_lines = [
        f"{sha256_file(out / filename)}  {filename}\n" for filename in checksum_files
    ]
    write_exclusive("checksums.txt", "".join(checksum_lines))
    print(rendered["md"])
    return 0


def main(argv: list[str]) -> int:
    if argv and argv[0] == "micros":
        return run_micros(argv[1:])
    if len(argv) < 3:
        raise AssertionError("expected a result and two distinct builds")
    name, a, b, *args = argv
    if not (
        all(_VALID_NAME_RE.fullmatch(n) for n in (name, a, b)) and a != b
    ):
        raise AssertionError("expected a result and two distinct builds")

    topology = _exec(["lscpu", "-p=CPU,CORE,SOCKET"])
    cpu_layout = placement(
        topology,
        os.environ.get("JAM_SERVER_CPUS") or None,
        os.environ.get("JAM_CLIENT_CPUS") or None,
    )
    server = cpu_layout["server"]
    client = cpu_layout["client"]
    opts = options(args, len(server))
    comparator_meta, bun_bin = _resolve_bun_comparator(opts)
    _validate_comparator_build_names((a, b), comparator_meta)
    binaries = [
        {
            "name": bin_name,
            "revision": _read(f"bins/{bin_name}.rev"),
            "sha256": sha256_file(f"bins/{bin_name}"),
            "toolchain": (
                _read(f"bins/{bin_name}.toolchain")
                if Path(f"bins/{bin_name}.toolchain").exists()
                else None
            ),
        }
        for bin_name in (a, b)
    ]

    out = Path("results") / name
    out.mkdir(parents=True, exist_ok=True)

    def write_exclusive(filename: str, text: str) -> None:
        with (out / filename).open("x", encoding="utf-8") as fh:
            fh.write(text)

    artifact_out = Path("results") / f"{name}-artifacts"
    artifact_out.mkdir(parents=True, exist_ok=True)
    bench_dir = Path("src/bench").resolve()
    repo_root = bench_dir.parent
    routes = prepare_workloads(
        opts["workloads"],
        [a, b],
        {"benchDir": str(bench_dir), "repoRoot": str(repo_root), "outDir": str(artifact_out)},
    )

    if comparator_meta is not None and bun_bin is not None:
        bun_binaries = _prepare_bun_http_binaries(
            bun_bin, opts["workloads"], bench_dir, repo_root, artifact_out
        )
        for r in routes:
            workload_key = r["id"].split(":", 1)[0]
            r["bunBinary"] = bun_binaries[workload_key]

    cwd_resolved = Path.cwd().resolve()
    oha_bin = shutil.which("oha")
    if not oha_bin:
        raise RuntimeError("oha binary not found in PATH")

    meta: dict[str, Any] = {
        "schema": 2,
        "name": name,
        "binaries": binaries,
        "harness": _read("revision"),
        "options": opts,
        "server": server,
        "client": client,
        "topology": topology,
        "started": datetime.now(timezone.utc).isoformat().replace("+00:00", "Z"),
        "cpu": _cpu_model(),
        "totalMemory": _total_memory_bytes(),
        "kernel": platform.release(),
        "build": "blood build --release --lto thin --opt 3 jam.main",
        "loaderSha256": sha256_file(oha_bin),
        "python": platform.python_version(),
        "oha": _exec(["oha", "--version"]),
        "routes": [
            {
                "id": r["id"],
                "path": r["path"],
                "memory": r["memory"],
                "connections": (
                    opts["connections"]
                    if opts["connections"] is not None
                    else r["connections"]
                ),
                "artifacts": {
                    a: {
                        "path": os.path.relpath(r["artifactsByBinary"][a], cwd_resolved),
                        "sha256": sha256_file(r["artifactsByBinary"][a]),
                    },
                    b: {
                        "path": os.path.relpath(r["artifactsByBinary"][b], cwd_resolved),
                        "sha256": sha256_file(r["artifactsByBinary"][b]),
                    },
                },
            }
            for r in routes
        ],
        "cpuLimit": "1s",
        "command": ["bench/box/benchbox", "http-ab", a, b, *args],
    }
    if comparator_meta is not None:
        meta["comparator"] = comparator_meta
    write_exclusive("metadata.json", json.dumps(meta, indent=2) + "\n")

    # The server gets its own mask. This Python client and all oha children inherit this one.
    _exec(["taskset", "-apc", ",".join(str(x) for x in client), str(os.getpid())])

    rows: list[dict[str, Any]] = []
    hashes: dict[str, str] = {}
    raw_path = out / "raw.jsonl"
    for block in range(opts["pairs"]):
        for route in routes:
            for count in opts["workers"]:
                schedule = _block_arm_schedule(binaries, comparator_meta, block)
                print(
                    f"Pair {block + 1}/{opts['pairs']} · {route['id']} · {count}w",
                    file=sys.stderr,
                )
                for kind, target in schedule:
                    try:
                        if kind == "comparator":
                            result = _measure_http_bun_aot(target, route, count, meta)
                        else:
                            result = _measure(target, route, count, meta)
                    except _BenchmarkAborted:
                        raise
                    except Exception as exc:
                        raise RuntimeError(
                            f"{target['name']} {route['id']} {count}w failed"
                        ) from exc
                    row = {"block": block, **result}
                    if route["id"] not in hashes:
                        hashes[route["id"]] = row["responseHash"]
                    if row["responseHash"] != hashes[route["id"]]:
                        label = "comparator response mismatch" if kind == "comparator" else "response mismatch"
                        raise AssertionError(f"{route['id']} {label}")
                    with raw_path.open("a", encoding="utf-8") as fh:
                        fh.write(json.dumps(row) + "\n")
                    rows.append(row)

    rendered = reports(meta, rows)
    write_exclusive("summary.csv", rendered["csv"])
    write_exclusive("report.md", rendered["md"])
    server_str = ",".join(str(x) for x in server)
    client_str = ",".join(str(x) for x in client)
    readme = (
        f"# Reproduce {name}\n\n"
        f"Build {a} and {b} at their metadata.json revisions with benchbox build, "
        f"then sync harness {meta['harness']}.\n\n"
        f"    JAM_SERVER_CPUS={server_str} JAM_CLIENT_CPUS={client_str} "
        f"{' '.join(meta['command'])}\n\n"
        "Check topology first. Verify files with shasum -a 256 -c checksums.txt "
        "and recompute the report with python3 bench/box/http_report.py <result-directory> "
        "from the harness checkout. Keep raw.jsonl with the report.\n"
    )
    write_exclusive("README.md", readme)
    checksum_files = ("README.md", "metadata.json", "raw.jsonl", "summary.csv", "report.md")
    checksum_lines = [
        f"{sha256_file(out / filename)}  {filename}\n" for filename in checksum_files
    ]
    write_exclusive("checksums.txt", "".join(checksum_lines))
    print(rendered["md"])
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main(sys.argv[1:]))
    except Exception as exc:
        traceback.print_exception(exc, file=sys.stderr)
        raise SystemExit(1)
