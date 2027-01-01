#!/usr/bin/env python3
"""Profile a single Jam build & workload on an isolated Linux benchbox.

Invoked via `bench/box/benchbox perf <build> <workload> [--url /run] [--duration 5] [--profile]`.
Builds `<workload>` with `bins/<build>`, runs `bins/<build> serve` (with optional
`JAM_AOT_PROFILE=1` to capture `__JAM_AOT_PROF__` host-call lines), warms up,
drives steady load, and captures Linux `perf record`/`perf report` (falling back
cleanly to `perf stat` if `perf_event_paranoid` restricts sampling or `perf` is
unavailable).
"""

from __future__ import annotations

import http.client
import json
import os
from pathlib import Path
import re
import select
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time
from typing import Any
from urllib.parse import urlsplit

for _p in (
    str(Path(__file__).resolve().parents[2] / "scripts"),
    str(Path(__file__).resolve().parent),
):
    if _p not in sys.path:
        sys.path.insert(0, _p)

import http_ab  # noqa: E402
from http_cpus import placement  # noqa: E402
from lib.common import free_port, http_request  # noqa: E402

_VALID_NAME_RE = re.compile(r"^[a-zA-Z0-9_-]+$")
_POS_INT_RE = re.compile(r"^[1-9][0-9]*$")
_NONNEG_INT_RE = re.compile(r"^[0-9]+$")
_LISTENING_RE = re.compile(r"^jam listening on (http://127\.0\.0\.1:[1-9][0-9]*)\b")
_PERF_REPORT_ROW_RE = re.compile(
    r"^\s*(?P<overhead>\d+(?:\.\d+)?)%\s+"
    r"(?P<command>\S+)\s+"
    r"(?P<dso>\S+)\s+"
    r"\[(?P<scope>[^\]]+)\]\s+"
    r"(?P<symbol>.+?)\s*$"
)
_PERF_STAT_ROW_RE = re.compile(
    r"^\s*(?P<value>[0-9][0-9,.]*|<not supported>|<not counted>)\s+"
    r"(?P<unit>(?:msec|sec|seconds)\s+)?"
    r"(?P<metric>[A-Za-z0-9_.:/-]+)"
    r"(?:\s+#\s*(?P<note>.+?))?\s*$"
)
_KV_RE = re.compile(r"([A-Za-z0-9_.-]+)=([^\s]+)")
_AOT_PROF_PREFIX = "__JAM_AOT_PROF__"


def parse_perf_args(argv: list[str]) -> dict[str, Any]:
    """Parse CLI arguments for perf_profile.py."""
    if len(argv) < 2:
        raise ValueError(
            "usage: perf_profile.py <build> <workload> "
            "[--url /run] [--duration 5] [--warmup 1] [--workers 1] "
            "[--connections 1] [--top 30] [--freq 999] [--profile]"
        )
    build = argv[0]
    workload = argv[1]
    if not _VALID_NAME_RE.fullmatch(build):
        raise ValueError(f"invalid build name: {build!r}")
    if not workload or workload.startswith("-"):
        raise ValueError(f"invalid workload: {workload!r}")

    opts: dict[str, Any] = {
        "build": build,
        "workload": workload,
        "url": None,
        "duration": 5,
        "warmup": 1,
        "workers": 1,
        "connections": 1,
        "top": 30,
        "freq": 999,
        "profile": False,
    }

    i = 2
    while i < len(argv):
        arg = argv[i]
        if arg == "--profile":
            opts["profile"] = True
            i += 1
            continue
        if not arg.startswith("--"):
            raise ValueError(f"unexpected positional argument: {arg}")
        body = arg[2:]
        if "=" in body:
            key, val = body.split("=", 1)
            i += 1
        else:
            key = body
            if i + 1 >= len(argv):
                raise ValueError(f"missing value for --{key}")
            val = argv[i + 1]
            i += 2

        if key == "url":
            if not val.startswith("/"):
                raise ValueError(f"--url must start with '/', got {val!r}")
            opts["url"] = val
        elif key == "duration":
            if not _POS_INT_RE.fullmatch(val) or int(val) > 120:
                raise ValueError(f"--duration must be 1..120, got {val!r}")
            opts["duration"] = int(val)
        elif key == "warmup":
            if not _NONNEG_INT_RE.fullmatch(val) or int(val) > 30:
                raise ValueError(f"--warmup must be 0..30, got {val!r}")
            opts["warmup"] = int(val)
        elif key == "workers":
            if not _POS_INT_RE.fullmatch(val) or int(val) > 64:
                raise ValueError(f"--workers must be 1..64, got {val!r}")
            opts["workers"] = int(val)
        elif key == "connections":
            if not _POS_INT_RE.fullmatch(val) or int(val) > 512:
                raise ValueError(f"--connections must be 1..512, got {val!r}")
            opts["connections"] = int(val)
        elif key == "top":
            if not _POS_INT_RE.fullmatch(val) or int(val) > 200:
                raise ValueError(f"--top must be 1..200, got {val!r}")
            opts["top"] = int(val)
        elif key == "freq":
            if not _POS_INT_RE.fullmatch(val) or int(val) > 10000:
                raise ValueError(f"--freq must be 1..10000, got {val!r}")
            opts["freq"] = int(val)
        else:
            raise ValueError(f"unknown option: --{key}")
    return opts


def resolve_workload(
    workload: str,
    bench_dir: Path,
    repo_root: Path,
    url_override: str | None = None,
) -> tuple[Path, str]:
    """Resolve `<workload>` to `(entry_path, default_url)` across micros, HTTP routes, or repo-confined file paths."""
    all_micros = http_ab.all_micro_workloads()
    if workload in all_micros:
        entry = http_ab.micro_entry_path(workload, bench_dir, repo_root)
        return entry, url_override or "/run"
    if workload in http_ab.WORKLOADS:
        entry = http_ab.workload_entry_path(workload, bench_dir, repo_root)
        default_url = http_ab.routes_for_workload(workload, "")[0]["path"]
        return entry, url_override or default_url
    resolved_root = repo_root.resolve()
    cand = Path(workload)
    resolved = cand.resolve() if cand.is_absolute() else (resolved_root / cand).resolve()
    if not resolved.is_relative_to(resolved_root):
        raise ValueError(f"workload path must reside inside repo root: {workload!r}")
    if resolved.is_file():
        return resolved, url_override or "/run"
    raise ValueError(f"unknown workload: {workload!r}")


def discover_worker_pids(root_pid: int, proc_dir: Path = Path("/proc")) -> list[int]:
    """Discover child/descendant PIDs under `root_pid` on Linux `/proc` (falls back to `[root_pid]`)."""
    children: dict[int, list[int]] = {}
    if proc_dir.is_dir():
        for entry in proc_dir.iterdir():
            if not entry.name.isdigit():
                continue
            pid = int(entry.name)
            try:
                stat_text = (entry / "stat").read_text(encoding="utf-8", errors="replace")
            except OSError:
                continue
            rparen = stat_text.rfind(")")
            if rparen < 0:
                continue
            fields = stat_text[rparen + 2 :].split()
            if len(fields) < 2 or not fields[1].lstrip("-").isdigit():
                continue
            ppid = int(fields[1])
            children.setdefault(ppid, []).append(pid)

    descendants: list[int] = []
    stack = list(children.get(root_pid, []))
    seen = {root_pid}
    while stack:
        pid = stack.pop()
        if pid in seen:
            continue
        seen.add(pid)
        descendants.append(pid)
        stack.extend(children.get(pid, []))
    descendants.sort()
    return descendants if descendants else [root_pid]


def parse_perf_report(report_text: str, *, top: int = 30) -> list[dict[str, Any]]:
    """Parse `perf report --stdio --no-children` into top symbol rows."""
    rows: list[dict[str, Any]] = []
    for raw_line in report_text.splitlines():
        line = raw_line.strip()
        if not line or line.startswith("#"):
            continue
        m = _PERF_REPORT_ROW_RE.match(raw_line)
        if not m:
            continue
        rows.append(
            {
                "overheadPct": float(m.group("overhead")),
                "command": m.group("command"),
                "dso": m.group("dso"),
                "scope": m.group("scope"),
                "symbol": m.group("symbol"),
            }
        )
        if len(rows) >= top:
            break
    return rows


def parse_perf_stat(stat_text: str) -> list[dict[str, str]]:
    """Parse `perf stat` stderr counters."""
    counters: list[dict[str, str]] = []
    for raw_line in stat_text.splitlines():
        line = raw_line.strip()
        if not line or line.startswith("#") or line.startswith("Performance counter"):
            continue
        m = _PERF_STAT_ROW_RE.match(raw_line)
        if not m:
            continue
        metric = m.group("metric")
        if metric in ("seconds", "time", "elapsed"):
            continue
        unit = (m.group("unit") or "").strip()
        value = m.group("value")
        if unit:
            value = f"{value} {unit}"
        counters.append(
            {
                "metric": metric,
                "value": value,
                "note": (m.group("note") or "").strip(),
            }
        )
    return counters


def parse_aot_profile_lines(stderr_text: str) -> dict[str, Any]:
    """Extract and aggregate `__JAM_AOT_PROF__` lines emitted on stderr."""
    raw_lines: list[str] = []
    aggregated: dict[str, dict[str, Any]] = {}
    records: list[dict[str, Any]] = []

    for line in stderr_text.splitlines():
        idx = line.find(_AOT_PROF_PREFIX)
        if idx < 0:
            continue
        payload = line[idx + len(_AOT_PROF_PREFIX) :].strip()
        if not payload:
            continue
        raw_lines.append(payload)

        parsed: dict[str, Any] | None = None
        if payload.startswith("{"):
            try:
                obj = json.loads(payload)
                if isinstance(obj, dict):
                    parsed = obj
            except json.JSONDecodeError:
                parsed = None
        if parsed is None:
            pairs = _KV_RE.findall(payload)
            if pairs:
                parsed = {}
                for k, v in pairs:
                    if re.fullmatch(r"-?\d+", v):
                        parsed[k] = int(v)
                    else:
                        try:
                            parsed[k] = float(v)
                        except ValueError:
                            parsed[k] = v

        if parsed is not None:
            records.append(parsed)
            name_key = None
            for cand in ("host_call", "fn", "name", "op", "symbol"):
                if cand in parsed and isinstance(parsed[cand], str):
                    name_key = parsed[cand]
                    break
            if name_key is not None:
                slot = aggregated.setdefault(name_key, {"name": name_key})
                for k, v in parsed.items():
                    if isinstance(v, (int, float)) and not isinstance(v, bool):
                        slot[k] = slot.get(k, 0) + v

    ranked = sorted(
        aggregated.values(),
        key=lambda row: (
            -(row.get("total_ns") or row.get("ns") or row.get("total_us") or 0),
            -(row.get("count") or row.get("calls") or 0),
            row["name"],
        ),
    )
    return {
        "rawLines": raw_lines,
        "records": records,
        "aggregated": ranked,
    }


_PROC_LOCK = threading.Lock()
_ACTIVE_PROCS: set[subprocess.Popen[Any]] = set()


def _kill_proc(proc: subprocess.Popen[Any] | None) -> None:
    if proc is None:
        return
    if proc.poll() is None:
        try:
            proc.kill()
        except ProcessLookupError:
            pass


def _track_proc(proc: subprocess.Popen[Any]) -> None:
    with _PROC_LOCK:
        _ACTIVE_PROCS.add(proc)


def _untrack_proc(proc: subprocess.Popen[Any]) -> None:
    with _PROC_LOCK:
        _ACTIVE_PROCS.discard(proc)


def _kill_all_tracked_procs() -> None:
    with _PROC_LOCK:
        procs = list(_ACTIVE_PROCS)
    for proc in procs:
        _kill_proc(proc)


def _run_tracked_cmd(
    cmd: list[str],
    *,
    timeout: float,
    abort_event: threading.Event | None = None,
) -> subprocess.CompletedProcess[str]:
    proc = subprocess.Popen(
        cmd,
        stdin=subprocess.DEVNULL,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
    )
    _track_proc(proc)
    try:
        if abort_event is not None and abort_event.is_set():
            _kill_proc(proc)
        deadline = time.monotonic() + timeout
        out_chunks: list[str] = []
        err_chunks: list[str] = []

        def _read_stream(stream, bucket: list[str]) -> None:
            try:
                bucket.append(stream.read())
            finally:
                stream.close()

        t_out = threading.Thread(target=_read_stream, args=(proc.stdout, out_chunks), daemon=True)
        t_err = threading.Thread(target=_read_stream, args=(proc.stderr, err_chunks), daemon=True)
        t_out.start()
        t_err.start()
        while proc.poll() is None:
            if abort_event is not None and abort_event.is_set():
                _kill_proc(proc)
                break
            if time.monotonic() >= deadline:
                _kill_proc(proc)
                proc.wait()
                t_out.join(timeout=1.0)
                t_err.join(timeout=1.0)
                raise subprocess.TimeoutExpired(cmd, timeout)
            time.sleep(0.05)
        rc = proc.wait()
        t_out.join(timeout=2.0)
        t_err.join(timeout=2.0)
        return subprocess.CompletedProcess(
            cmd, rc, "".join(out_chunks), "".join(err_chunks)
        )
    finally:
        _kill_proc(proc)
        if proc.poll() is None:
            proc.wait()
        _untrack_proc(proc)


def _drive_load_python(
    url: str,
    duration_sec: float,
    connections: int,
    *,
    abort_event: threading.Event | None = None,
) -> dict[str, Any]:
    parts = urlsplit(url)
    host = parts.hostname or "127.0.0.1"
    port = parts.port or 80
    path = parts.path or "/"
    if parts.query:
        path = f"{path}?{parts.query}"

    deadline = time.monotonic() + duration_sec
    counts = [0] * connections
    errors = [0] * connections

    def _worker(idx: int) -> None:
        conn = http.client.HTTPConnection(host, port, timeout=10.0)
        try:
            while time.monotonic() < deadline:
                if abort_event is not None and abort_event.is_set():
                    break
                try:
                    conn.request("GET", path)
                    resp = conn.getresponse()
                    resp.read()
                    if resp.status == 200:
                        counts[idx] += 1
                    else:
                        errors[idx] += 1
                except Exception:
                    errors[idx] += 1
                    try:
                        conn.close()
                    except Exception:
                        pass
                    conn = http.client.HTTPConnection(host, port, timeout=10.0)
        finally:
            conn.close()

    t0 = time.perf_counter()
    threads = [threading.Thread(target=_worker, args=(i,), daemon=True) for i in range(connections)]
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    elapsed = max(time.perf_counter() - t0, 1e-6)
    total_ok = sum(counts)
    total_err = sum(errors)
    return {
        "driver": "python-http",
        "requests": total_ok,
        "errors": total_err,
        "rps": total_ok / elapsed,
        "elapsedSec": elapsed,
    }


def _drive_load(
    url: str,
    duration_sec: float,
    connections: int,
    *,
    abort_event: threading.Event | None = None,
) -> dict[str, Any]:
    oha_bin = shutil.which("oha")
    if oha_bin:
        ms = max(100, int(round(duration_sec * 1000)))
        cmd = [
            oha_bin,
            "-w",
            "-z",
            f"{ms}ms",
            "-r",
            "0",
            "-c",
            str(connections),
            "--no-tui",
            "--output-format",
            "json",
            url,
        ]
        proc = _run_tracked_cmd(
            cmd, timeout=max(60.0, duration_sec + 30.0), abort_event=abort_event
        )
        if proc.returncode == 0 and proc.stdout.strip():
            data = json.loads(proc.stdout)
            status = data.get("statusCodeDistribution", {})
            ok = int(status.get("200") or status.get(200) or 0)
            summary = data.get("summary", {})
            lat = data.get("latencyPercentiles", {})
            return {
                "driver": "oha",
                "requests": ok,
                "errors": sum(int(v) for v in (data.get("errorDistribution") or {}).values()),
                "rps": float(summary.get("requestsPerSec") or 0.0),
                "p50Ms": float(lat["p50"]) * 1000.0 if isinstance(lat.get("p50"), (int, float)) else None,
                "p99Ms": float(lat["p99"]) * 1000.0 if isinstance(lat.get("p99"), (int, float)) else None,
                "elapsedSec": duration_sec,
            }
    return _drive_load_python(url, duration_sec, connections, abort_event=abort_event)


def capture_perf(
    worker_pids: list[int],
    duration_sec: int,
    *,
    url: str,
    connections: int,
    top: int = 30,
    freq: int = 999,
    abort_event: threading.Event | None = None,
) -> tuple[dict[str, Any], dict[str, Any]]:
    """Run load concurrently with `perf record`/`perf report`, falling back cleanly to `perf stat`."""
    perf_bin = shutil.which("perf")
    load_holder: dict[str, Any] = {}

    def _run_load(dur: float) -> None:
        load_holder["result"] = _drive_load(
            url, dur, connections, abort_event=abort_event
        )

    if not perf_bin:
        _run_load(float(duration_sec))
        return (
            {
                "mode": "unavailable",
                "note": "perf binary not found in PATH",
                "symbols": [],
                "counters": [],
            },
            load_holder["result"],
        )

    pid_csv = ",".join(str(p) for p in worker_pids)
    with tempfile.TemporaryDirectory(prefix="jam-perf-") as td:
        perf_data = Path(td) / "perf.data"
        load_thread = threading.Thread(
            target=_run_load, args=(float(duration_sec) + 0.5,), daemon=True
        )
        load_thread.start()
        time.sleep(0.15)
        rec = _run_tracked_cmd(
            [
                perf_bin,
                "record",
                "-F",
                str(freq),
                "-g",
                "--call-graph",
                "fp",
                "-p",
                pid_csv,
                "-o",
                str(perf_data),
                "--",
                "sleep",
                str(duration_sec),
            ],
            timeout=duration_sec + 30,
            abort_event=abort_event,
        )
        load_thread.join(timeout=duration_sec + 30)
        load_res = load_holder.get("result", {})

        if abort_event is not None and abort_event.is_set():
            raise RuntimeError("perf capture interrupted")

        if rec.returncode == 0 and perf_data.is_file() and perf_data.stat().st_size > 0:
            rep = _run_tracked_cmd(
                [
                    perf_bin,
                    "report",
                    "--stdio",
                    "--no-children",
                    "--percent-limit",
                    "0.5",
                    "-i",
                    str(perf_data),
                ],
                timeout=60,
                abort_event=abort_event,
            )
            if rep.returncode == 0:
                return (
                    {
                        "mode": "perf_record",
                        "pids": worker_pids,
                        "symbols": parse_perf_report(rep.stdout, top=top),
                        "counters": [],
                        "note": "",
                    },
                    load_res,
                )
            rec_err = (rep.stderr or rep.stdout).strip()
        else:
            rec_err = (rec.stderr or rec.stdout).strip()

        # Fallback cleanly to `perf stat` if `perf_event_paranoid` or PMU restricts sampling.
        load_holder.clear()
        stat_thread = threading.Thread(
            target=_run_load, args=(float(duration_sec) + 0.5,), daemon=True
        )
        stat_thread.start()
        time.sleep(0.15)
        st = _run_tracked_cmd(
            [perf_bin, "stat", "-p", pid_csv, "--", "sleep", str(duration_sec)],
            timeout=duration_sec + 30,
            abort_event=abort_event,
        )
        stat_thread.join(timeout=duration_sec + 30)
        stat_load = load_holder.get("result") or load_res
        if abort_event is not None and abort_event.is_set():
            raise RuntimeError("perf capture interrupted")
        if st.returncode == 0:
            return (
                {
                    "mode": "perf_stat_fallback",
                    "pids": worker_pids,
                    "symbols": [],
                    "counters": parse_perf_stat(st.stderr or st.stdout),
                    "note": (
                        f"perf record unavailable ({rec_err.splitlines()[0] if rec_err else f'rc={rec.returncode}'}); "
                        "fell back to perf stat"
                    ),
                },
                stat_load,
            )
        st_err = (st.stderr or st.stdout).strip()
        return (
            {
                "mode": "unavailable",
                "pids": worker_pids,
                "symbols": [],
                "counters": [],
                "note": (
                    f"perf record failed ({rec_err.splitlines()[0] if rec_err else 'unknown'}) "
                    f"and perf stat failed ({st_err.splitlines()[0] if st_err else 'unknown'})"
                ),
            },
            stat_load,
        )


def format_perf_report(
    opts: dict[str, Any],
    entry: Path,
    url_path: str,
    compile_ms: float,
    jam_kb: float,
    load_res: dict[str, Any],
    perf_res: dict[str, Any],
    aot_prof: dict[str, Any],
) -> str:
    """Format a human-readable profiling summary."""
    lines = [
        f"# Jam Perf Profile: {opts['build']} / {opts['workload']}",
        "",
        f"- Entry: `{entry}`",
        f"- URL: `{url_path}` · duration={opts['duration']}s · workers={opts['workers']} · connections={opts['connections']}",
        f"- Build: compile={compile_ms:.1f}ms · artifact={jam_kb:.1f}KB",
    ]
    if load_res:
        rps = load_res.get("rps", 0.0)
        reqs = load_res.get("requests", 0)
        errs = load_res.get("errors", 0)
        extra = ""
        if load_res.get("p50Ms") is not None and load_res.get("p99Ms") is not None:
            extra = f" · p50={load_res['p50Ms']:.2f}ms · p99={load_res['p99Ms']:.2f}ms"
        lines.append(
            f"- Load ({load_res.get('driver', 'http')}): {rps:,.1f} req/s ({reqs} ok, {errs} err{extra})"
        )
    lines.append(f"- Perf mode: `{perf_res.get('mode', 'unknown')}`")
    if perf_res.get("note"):
        lines.append(f"- Note: {perf_res['note']}")

    symbols = perf_res.get("symbols") or []
    if symbols:
        lines.extend(
            [
                "",
                f"## Top {len(symbols)} Symbols (`perf report --stdio --no-children --percent-limit 0.5`)",
                "",
                "| Overhead | DSO | Symbol |",
                "|---:|---|---|",
            ]
        )
        for row in symbols:
            lines.append(f"| {row['overheadPct']:.2f}% | `{row['dso']}` | `{row['symbol']}` |")

    counters = perf_res.get("counters") or []
    if counters:
        lines.extend(
            [
                "",
                "## Hardware Counters (`perf stat` fallback)",
                "",
                "| Metric | Value | Notes |",
                "|---|---:|---|",
            ]
        )
        for c in counters:
            lines.append(f"| `{c['metric']}` | {c['value']} | {c['note']} |")

    raw_prof = aot_prof.get("rawLines") or []
    ranked_prof = aot_prof.get("aggregated") or []
    if opts.get("profile") or raw_prof:
        lines.extend(["", "## Dynamic Host-Call Profile (`JAM_AOT_PROFILE=1`)", ""])
        if ranked_prof:
            lines.append("| Host Call / Op | Details |")
            lines.append("|---|---|")
            for row in ranked_prof[:30]:
                details = ", ".join(
                    f"{k}={v}" for k, v in row.items() if k != "name"
                )
                lines.append(f"| `{row['name']}` | {details} |")
        elif raw_prof:
            for item in raw_prof[:50]:
                lines.append(f"- `{item}`")
        else:
            lines.append("_No `__JAM_AOT_PROF__` lines emitted on stderr._")

    lines.append("")
    return "\n".join(lines)


def _spawn_jam_for_perf(
    cmd: list[str],
    env: dict[str, str],
    *,
    startup_timeout_sec: float = 30.0,
    abort_event: threading.Event | None = None,
) -> tuple[subprocess.Popen[bytes], str, list[str], threading.Thread, threading.Thread]:
    proc = subprocess.Popen(
        cmd,
        stdin=subprocess.DEVNULL,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        env=env,
    )
    _track_proc(proc)
    assert proc.stdout is not None and proc.stderr is not None
    stderr_lines: list[str] = []
    err_lock = threading.Lock()

    def _drain_err() -> None:
        assert proc.stderr is not None
        try:
            for raw in proc.stderr:
                text = raw.decode("utf-8", errors="replace").rstrip("\r\n")
                with err_lock:
                    stderr_lines.append(text)
        finally:
            proc.stderr.close()

    def _drain_out() -> None:
        assert proc.stdout is not None
        try:
            while proc.stdout.read(4096):
                pass
        finally:
            proc.stdout.close()

    err_thread = threading.Thread(target=_drain_err, daemon=True)
    err_thread.start()

    address: str | None = None
    deadline = time.monotonic() + startup_timeout_sec
    stdout_fd = proc.stdout.fileno()
    pending = b""
    while True:
        if abort_event is not None and abort_event.is_set():
            break
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            break
        readable, _, _ = select.select([stdout_fd], [], [], min(remaining, 0.1))
        if not readable:
            if proc.poll() is not None:
                break
            continue
        chunk = os.read(stdout_fd, 4096)
        if not chunk:
            break
        pending += chunk
        while b"\n" in pending:
            raw_line, pending = pending.split(b"\n", 1)
            line = raw_line.decode("utf-8", errors="replace").rstrip("\r\n")
            m = _LISTENING_RE.match(line)
            if m:
                address = m.group(1)
                break
        if address is not None:
            break

    if address is None:
        _kill_proc(proc)
        try:
            proc.wait(timeout=5.0)
        except subprocess.TimeoutExpired:
            _kill_proc(proc)
            proc.wait()
        _untrack_proc(proc)
        err_thread.join(timeout=1.0)
        if proc.stdout is not None and not proc.stdout.closed:
            proc.stdout.close()
        if proc.stderr is not None and not proc.stderr.closed and not err_thread.is_alive():
            proc.stderr.close()
        with err_lock:
            tail = " | ".join(stderr_lines[-10:])
        if abort_event is not None and abort_event.is_set():
            raise RuntimeError(f"Jam startup aborted: {tail}")
        if time.monotonic() >= deadline:
            raise TimeoutError(f"Jam startup timed out after {startup_timeout_sec}s: {tail}")
        raise RuntimeError(f"Jam failed to start: {tail}")

    out_thread = threading.Thread(target=_drain_out, daemon=True)
    out_thread.start()
    return proc, address, stderr_lines, err_thread, out_thread


def main(argv: list[str]) -> int:
    opts = parse_perf_args(argv)
    bench_dir = Path("src/bench").resolve()
    repo_root = bench_dir.parent
    entry, url_path = resolve_workload(opts["workload"], bench_dir, repo_root, opts["url"])
    http_ab.ensure_framework_deps([opts["workload"]], repo_root)

    bin_path = Path("bins", opts["build"]).resolve()
    if not bin_path.is_file():
        raise FileNotFoundError(f"missing binary: {bin_path}")

    server_mask: str | None = None
    client_mask: str | None = None
    lscpu_bin = shutil.which("lscpu")
    if lscpu_bin:
        topology = subprocess.check_output([lscpu_bin, "-p=CPU,CORE,SOCKET"], text=True).strip()
        cpu_layout = placement(
            topology,
            os.environ.get("JAM_SERVER_CPUS") or None,
            os.environ.get("JAM_CLIENT_CPUS") or None,
        )
        server_mask = ",".join(str(x) for x in cpu_layout["server"])
        client_mask = ",".join(str(x) for x in cpu_layout["client"])
        if shutil.which("taskset"):
            subprocess.run(
                ["taskset", "-apc", client_mask, str(os.getpid())],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
                check=False,
            )

    abort_event = threading.Event()
    prev_handlers: dict[int, Any] = {}

    def _on_signal(_signum: int, _frame: Any) -> None:
        abort_event.set()
        _kill_all_tracked_procs()

    if threading.current_thread() is threading.main_thread():
        for sig in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP):
            prev_handlers[sig] = signal.signal(sig, _on_signal)

    try:
        with tempfile.TemporaryDirectory(prefix="jam-perf-art-") as td:
            artifact = Path(td) / f"{opts['build']}.jam"
            t0 = time.perf_counter()
            subprocess.run(
                [str(bin_path), "build", str(entry), "-o", str(artifact)],
                stdin=subprocess.DEVNULL,
                check=True,
                timeout=180,
            )
            compile_ms = (time.perf_counter() - t0) * 1000.0
            jam_kb = artifact.stat().st_size / 1024.0

            port = free_port()
            serve_cmd = [
                str(bin_path),
                "serve",
                str(artifact),
                "--host",
                "127.0.0.1",
                "--port",
                str(port),
                "--max-workers",
                str(opts["workers"]),
                "--max-memory",
                "64mb",
                "--max-cpu",
                "5s",
            ]
            if server_mask and shutil.which("taskset"):
                serve_cmd = ["taskset", "-c", server_mask, *serve_cmd]

            env = os.environ.copy()
            if opts["profile"]:
                env["JAM_AOT_PROFILE"] = "1"

            proc, address, stderr_lines, err_thread, out_thread = _spawn_jam_for_perf(
                serve_cmd, env, abort_event=abort_event
            )
            try:
                url = address + url_path
                parts = urlsplit(url)
                status, _hdrs, _body = http_request(
                    parts.port or port,
                    url_path,
                    host=parts.hostname or "127.0.0.1",
                    timeout=15.0,
                )
                if status != 200:
                    raise RuntimeError(f"initial probe to {url} returned HTTP {status}")

                if opts["warmup"] > 0 and not abort_event.is_set():
                    _drive_load(
                        url,
                        float(opts["warmup"]),
                        opts["connections"],
                        abort_event=abort_event,
                    )

                if abort_event.is_set():
                    raise RuntimeError("perf run interrupted")

                worker_pids = discover_worker_pids(proc.pid)
                perf_res, load_res = capture_perf(
                    worker_pids,
                    opts["duration"],
                    url=url,
                    connections=opts["connections"],
                    top=opts["top"],
                    freq=opts["freq"],
                    abort_event=abort_event,
                )
            finally:
                if proc.poll() is None:
                    try:
                        proc.send_signal(signal.SIGTERM)
                        proc.wait(timeout=2.0)
                    except (ProcessLookupError, subprocess.TimeoutExpired):
                        _kill_proc(proc)
                        proc.wait()
                _untrack_proc(proc)
                err_thread.join(timeout=2.0)
                out_thread.join(timeout=1.0)
                if proc.stdout is not None and not proc.stdout.closed and not out_thread.is_alive():
                    proc.stdout.close()
                if proc.stderr is not None and not proc.stderr.closed and not err_thread.is_alive():
                    proc.stderr.close()

            aot_prof = parse_aot_profile_lines("\n".join(stderr_lines))
            print(
                format_perf_report(
                    opts,
                    entry,
                    url_path,
                    compile_ms,
                    jam_kb,
                    load_res,
                    perf_res,
                    aot_prof,
                )
            )
    finally:
        _kill_all_tracked_procs()
        for sig, handler in prev_handlers.items():
            signal.signal(sig, handler)
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
