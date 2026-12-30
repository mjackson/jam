#!/usr/bin/env python3
"""Run paired HTTP A/B benchmarks on an isolated Linux benchbox.

Invoked as the unprivileged `jamrun` user with a single synced harness.
"""

from __future__ import annotations

from collections.abc import Callable
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import platform
import re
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
from http_report import reports, window_stats  # noqa: E402
from lib.common import free_port, http_request, run_checked, sha256_bytes, sha256_file  # noqa: E402
from proc_mem import process_tree_memory_kb  # noqa: E402

T = TypeVar("T")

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
)
_JS_HEAVY_MSG = "jam-bench"
_JS_HEAVY_SHA256 = hashlib.sha256(_JS_HEAVY_MSG.encode("utf-8")).hexdigest()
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
    }
)
MAX_OHA_BUFFER = 16 * 1024 * 1024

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


def _parse_cli_flags(args: list[str]) -> dict[str, str]:
    values: dict[str, str] = {}
    i = 0
    while i < len(args):
        arg = args[i]
        if not arg.startswith("--"):
            raise ValueError(f"unexpected positional argument: {arg}")
        body = arg[2:]
        if "=" in body:
            key, val = body.split("=", 1)
            if key not in _OPTION_KEYS:
                raise ValueError(f"unknown option: --{key}")
            i += 1
        else:
            key = body
            if key not in _OPTION_KEYS:
                raise ValueError(f"unknown option: --{key}")
            if i + 1 >= len(args):
                raise ValueError(f"missing value for --{key}")
            val = args[i + 1]
            i += 2
        values[key] = val
    return values


def options(args: list[str], available: int) -> dict[str, Any]:
    values = _parse_cli_flags(args)
    selected = unique(values["workloads"].split(",")) if "workloads" in values else list(WORKLOADS)
    for w in selected:
        if w not in WORKLOADS:
            raise ValueError(f"unknown workload: {w}")
    if "requests" in values and ("duration-ms" in values or "warmup-ms" in values):
        raise ValueError("choose timed windows or fixed requests, including warmup")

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
    out_dir = Path(d.get("outDir", bench_dir / "results")).resolve()
    compiler_for = d.get("compilerFor", lambda bin_name: str(Path("bins", bin_name).resolve()))

    def default_build(compiler: str, entry_path: str, artifact: str) -> str:
        Path(artifact).parent.mkdir(parents=True, exist_ok=True)
        return _exec([compiler, "build", entry_path, "-o", artifact])

    build_simple = d.get("buildSimple", default_build)
    routes_by_bin: dict[str, list[dict[str, Any]]] = {a: [], b: []}
    for name in selected:
        if name not in WORKLOADS:
            raise ValueError(f"unknown workload: {name}")
        entry_path = str(bench_dir / f"{name}.ts")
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
        raise RuntimeError("benchmark interrupted")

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
                    raise RuntimeError("benchmark interrupted")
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

    registered = _register_abort(_trigger_abort)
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
        _unregister_abort(_trigger_abort, registered)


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


def main(argv: list[str]) -> int:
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
    routes = prepare_workloads(opts["workloads"], [a, b], {"outDir": str(artifact_out)})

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
    write_exclusive("metadata.json", json.dumps(meta, indent=2) + "\n")

    # The server gets its own mask. This Python client and all oha children inherit this one.
    _exec(["taskset", "-apc", ",".join(str(x) for x in client), str(os.getpid())])

    rows: list[dict[str, Any]] = []
    hashes: dict[str, str] = {}
    raw_path = out / "raw.jsonl"
    for block in range(opts["pairs"]):
        for route in routes:
            for count in opts["workers"]:
                order = [binaries[1], binaries[0]] if block % 2 else binaries
                print(
                    f"Pair {block + 1}/{opts['pairs']} · {route['id']} · {count}w",
                    file=sys.stderr,
                )
                for binary in order:
                    try:
                        result = _measure(binary, route, count, meta)
                    except Exception as exc:
                        raise RuntimeError(
                            f"{binary['name']} {route['id']} {count}w failed"
                        ) from exc
                    row = {"block": block, **result}
                    if route["id"] not in hashes:
                        hashes[route["id"]] = row["responseHash"]
                    if row["responseHash"] != hashes[route["id"]]:
                        raise AssertionError(f"{route['id']} response mismatch")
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
