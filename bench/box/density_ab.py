#!/usr/bin/env python3
"""Multi-worker cold-spawn, memory density (Pss/Private_Dirty/Shared_Clean/VmRSS),
and tight-max_memory verification benchmark on an isolated Linux benchbox.
"""

from __future__ import annotations

from collections import Counter
from datetime import datetime, timezone
import http.client
import json
import math
import os
from pathlib import Path
import platform
import re
import shlex
import sys
import tempfile
import threading
import time
import traceback
from typing import Any
from urllib.parse import urlsplit

for _p in (
    str(Path(__file__).resolve().parents[2] / "scripts"),
    str(Path(__file__).resolve().parent),
):
    if _p not in sys.path:
        sys.path.insert(0, _p)

from http_ab import (  # noqa: E402
    _cpu_model,
    _exec,
    _read,
    _total_memory_bytes,
    routes_for_workload,
    with_server,
)
from http_cpus import placement, unique  # noqa: E402
from http_report import median  # noqa: E402
from lib.common import free_port, http_request, run_checked, sha256_file  # noqa: E402
from proc_mem import process_tree_memory_kb  # noqa: E402

_VALID_NAME_RE = re.compile(r"[a-zA-Z0-9_-]+")
_POS_INT_RE = re.compile(r"[1-9][0-9]*")
_MEM_RE = re.compile(r"[1-9][0-9]*(kb|mb|gb)")
_DENSITY_WORKLOADS: tuple[str, ...] = ("hello", "js_light", "js_heavy")
_OPTION_KEYS: frozenset[str] = frozenset(
    {"workloads", "counts", "rounds", "tight-memory", "tight-requests", "tight-concurrency"}
)


def _parse_int(value: str, max_val: int = 100_000) -> int:
    if not _POS_INT_RE.fullmatch(value):
        raise ValueError(f"expected 1..{max_val}, got {value}")
    num = int(value)
    if num > max_val:
        raise ValueError(f"expected 1..{max_val}, got {value}")
    return num


def _parse_cli_flags(args: list[str]) -> tuple[list[str], dict[str, str]]:
    positionals: list[str] = []
    values: dict[str, str] = {}
    i = 0
    while i < len(args):
        arg = args[i]
        if not arg.startswith("--"):
            if values:
                raise ValueError(f"unexpected positional argument after flags: {arg}")
            positionals.append(arg)
            i += 1
            continue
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
    return positionals, values


def parse_options(flags: dict[str, str]) -> dict[str, Any]:
    workloads = (
        unique(flags["workloads"].split(","))
        if "workloads" in flags
        else ["js_light", "js_heavy"]
    )
    for w in workloads:
        if w not in _DENSITY_WORKLOADS:
            raise ValueError(f"unsupported density workload: {w}")
    counts = sorted(
        unique(
            [_parse_int(c, 512) for c in flags.get("counts", "1,16,50").split(",")]
        )
    )
    tight_memory = flags.get("tight-memory", "2mb")
    if not _MEM_RE.fullmatch(tight_memory):
        raise ValueError(f"invalid --tight-memory: {tight_memory}")
    return {
        "workloads": workloads,
        "counts": counts,
        "rounds": _parse_int(flags.get("rounds", "3"), 20),
        "tightMemory": tight_memory,
        "tightRequests": _parse_int(flags.get("tight-requests", "200"), 10000),
        "tightConcurrency": _parse_int(flags.get("tight-concurrency", "8"), 128),
    }


def percentile(values: list[float], pct: float) -> float:
    if not values:
        raise ValueError("empty samples")
    ordered = sorted(values)
    rank = max(0, min(len(ordered) - 1, math.ceil(pct / 100.0 * len(ordered)) - 1))
    return ordered[rank]


def _fmt_num(value: Any, places: int = 2) -> str:
    if value is None:
        return "—"
    return f"{float(value):.{places}f}"


def _build_tenant_config(
    artifact: str,
    count: int,
    *,
    max_memory: str = "64mb",
    max_cpu: str = "1s",
    idle_timeout: str = "300s",
) -> dict[str, Any]:
    workers: dict[str, Any] = {}
    for i in range(count):
        workers[f"t{i}"] = {
            "main": artifact,
            "routes": [{"host": f"t{i}.test"}],
        }
    return {
        "max_workers": count,
        "max_workers_per_tenant": 1,
        "max_memory": max_memory,
        "max_cpu": max_cpu,
        "idle_timeout": idle_timeout,
        "max_connections": max(count * 4, 256),
        "workers": workers,
    }


def _cold_spawn_sample(
    binary_name: str,
    workload: str,
    route: dict[str, Any],
    artifact: str,
    count: int,
    server_mask: str,
) -> dict[str, Any]:
    port = free_port()
    cfg = _build_tenant_config(artifact, count)
    with tempfile.NamedTemporaryFile(
        mode="w", suffix=".json", prefix=f"jam-density-{binary_name}-{count}-", delete=False
    ) as cfg_fh:
        json.dump(cfg, cfg_fh)
        cfg_path = cfg_fh.name

    try:
        args = [
            "-c",
            server_mask,
            f"bins/{binary_name}",
            "serve",
            cfg_path,
            "--host",
            "127.0.0.1",
            "--port",
            str(port),
        ]

        def _run(address: str, pid: int, _abort_event: threading.Event) -> dict[str, Any]:
            parts = urlsplit(address)
            host = parts.hostname or "127.0.0.1"
            srv_port = parts.port or port
            t_start = [0.0]

            def _mark_start() -> None:
                t_start[0] = time.perf_counter()

            barrier = threading.Barrier(count, action=_mark_start)
            latencies: list[float] = [0.0] * count
            errors: list[BaseException | None] = [None] * count
            t_end = [0.0]
            end_lock = threading.Lock()

            def _hit(idx: int) -> None:
                try:
                    barrier.wait(timeout=30.0)
                    now = time.perf_counter()
                    status, _hdrs, body = http_request(
                        srv_port,
                        route["path"],
                        host=host,
                        headers={"Host": f"t{idx}.test"},
                        timeout=30.0,
                    )
                    done = time.perf_counter()
                    if status != 200:
                        raise AssertionError(f"tenant t{idx}: expected HTTP 200, got {status}")
                    route["expect"](body)
                    latencies[idx] = (done - now) * 1000.0
                    with end_lock:
                        if done > t_end[0]:
                            t_end[0] = done
                except BaseException as exc:  # noqa: BLE001
                    errors[idx] = exc

            threads = [threading.Thread(target=_hit, args=(i,)) for i in range(count)]
            for t in threads:
                t.start()
            join_deadline = time.monotonic() + 60.0
            for idx, t in enumerate(threads):
                remaining = max(0.0, join_deadline - time.monotonic())
                t.join(timeout=remaining)
                if t.is_alive() and errors[idx] is None:
                    errors[idx] = TimeoutError(f"cold spawn thread t{idx} timed out")
            for idx, exc in enumerate(errors):
                if exc is not None:
                    raise RuntimeError(f"cold spawn t{idx} failed: {exc}") from exc

            mem = process_tree_memory_kb(pid)
            if not mem["foundRoot"] or mem["rssKb"] <= 0:
                raise AssertionError("server exited or RSS unavailable")
            if mem["processCount"] < count + 2:
                raise AssertionError(
                    f"expected at least {count + 2} processes (host + zygote + {count} workers), "
                    f"got {mem['processCount']}"
                )
            if mem["processCount"] != count + 2:
                print(
                    f"warning: {binary_name} {workload} N={count} observed {mem['processCount']} "
                    f"processes (expected {count + 2})",
                    file=sys.stderr,
                )
            if mem["pssKb"] is None and (
                mem["smapsPermissionDenied"] or mem.get("helperError") or mem.get("smapsMissing")
            ):
                print(
                    f"warning: smaps_rollup unavailable for {binary_name} "
                    f"{workload} N={count} ({mem['smapsReadable']}/{mem['smapsTotal']} readable, "
                    f"helper={mem.get('helperError')!r})",
                    file=sys.stderr,
                )

            row: dict[str, Any] = {
                "kind": "density",
                "name": binary_name,
                "workload": workload,
                "count": count,
                "coldP50Ms": percentile(latencies, 50.0),
                "coldP99Ms": percentile(latencies, 99.0),
                "coldMaxMs": max(latencies),
                "warmAllMs": (t_end[0] - t_start[0]) * 1000.0,
                "processCount": mem["processCount"],
                "rssMiB": mem["rssKb"] / 1024.0,
                "pssMiB": (mem["pssKb"] / 1024.0) if mem["pssKb"] is not None else None,
                "privateDirtyMiB": (
                    mem["privateDirtyKb"] / 1024.0
                    if mem["privateDirtyKb"] is not None
                    else None
                ),
                "sharedCleanMiB": (
                    mem["sharedCleanKb"] / 1024.0
                    if mem["sharedCleanKb"] is not None
                    else None
                ),
            }
            return row

        return with_server("taskset", args, _run)
    finally:
        try:
            os.unlink(cfg_path)
        except OSError:
            pass


def _tight_memory_check(
    binary_name: str,
    route: dict[str, Any],
    artifact: str,
    server_mask: str,
    *,
    max_memory: str,
    total_requests: int,
    concurrency: int,
) -> dict[str, Any]:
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
        "4",
        "--max-memory",
        max_memory,
        "--max-cpu",
        "1s",
    ]
    base_count = total_requests // concurrency
    remainder = total_requests % concurrency
    counts_per_thread = [
        base_count + (1 if i < remainder else 0) for i in range(concurrency)
    ]

    def _run(address: str, pid: int, _abort_event: threading.Event) -> dict[str, Any]:
        parts = urlsplit(address)
        host = parts.hostname or "127.0.0.1"
        srv_port = parts.port or port
        status_lock = threading.Lock()
        statuses: Counter[str] = Counter()
        body_mismatches = [0]
        errors: list[str] = []

        def _worker(n_reqs: int) -> None:
            for _ in range(n_reqs):
                try:
                    status, _hdrs, body = http_request(
                        srv_port,
                        route["path"],
                        host=host,
                        timeout=10.0,
                    )
                except (OSError, http.client.HTTPException, ValueError) as exc:
                    with status_lock:
                        statuses["error"] += 1
                        if len(errors) < 5:
                            errors.append(str(exc))
                    continue
                ok_body = True
                if status == 200:
                    try:
                        route["expect"](body)
                    except (AssertionError, json.JSONDecodeError) as exc:
                        ok_body = False
                        with status_lock:
                            body_mismatches[0] += 1
                            if len(errors) < 5:
                                errors.append(str(exc))
                with status_lock:
                    statuses[str(status) if ok_body else "bad_body"] += 1

        threads = [threading.Thread(target=_worker, args=(n,)) for n in counts_per_thread if n > 0]
        for t in threads:
            t.start()
        join_deadline = time.monotonic() + 60.0
        timed_out_threads = 0
        for t in threads:
            remaining = max(0.0, join_deadline - time.monotonic())
            t.join(timeout=remaining)
            if t.is_alive():
                timed_out_threads += 1

        mem = process_tree_memory_kb(pid)
        if mem["pssKb"] is None and (
            mem["smapsPermissionDenied"] or mem.get("helperError") or mem.get("smapsMissing")
        ):
            print(
                f"warning: tight_memory smaps_rollup unavailable for {binary_name} "
                f"({mem['smapsReadable']}/{mem['smapsTotal']} readable, helper={mem.get('helperError')!r})",
                file=sys.stderr,
            )
        with status_lock:
            if timed_out_threads > 0:
                statuses["thread_timeout"] += timed_out_threads
                if len(errors) < 5:
                    errors.append(f"{timed_out_threads} worker thread(s) timed out")
            status_counts = dict(sorted(statuses.items()))
            sample_errors = list(errors)
            mismatches = body_mismatches[0]
            ok_200 = statuses.get("200", 0)
        return {
            "kind": "tight_memory",
            "name": binary_name,
            "workload": "js_light",
            "maxMemory": max_memory,
            "total": total_requests,
            "ok200": ok_200,
            "ok": ok_200 == total_requests and mismatches == 0 and timed_out_threads == 0,
            "statusCounts": status_counts,
            "sampleErrors": sample_errors,
            "processCount": mem["processCount"],
            "rssMiB": (mem["rssKb"] / 1024.0) if mem["foundRoot"] else None,
            "pssMiB": (mem["pssKb"] / 1024.0) if mem["pssKb"] is not None else None,
            "privateDirtyMiB": (
                mem["privateDirtyKb"] / 1024.0
                if mem["privateDirtyKb"] is not None
                else None
            ),
            "sharedCleanMiB": (
                mem["sharedCleanKb"] / 1024.0
                if mem["sharedCleanKb"] is not None
                else None
            ),
        }

    try:
        return with_server("taskset", args, _run)
    except Exception as exc:  # noqa: BLE001
        return {
            "kind": "tight_memory",
            "name": binary_name,
            "workload": "js_light",
            "maxMemory": max_memory,
            "total": total_requests,
            "ok200": 0,
            "ok": False,
            "statusCounts": {"server_error": total_requests},
            "sampleErrors": [str(exc)[:300]],
            "processCount": 0,
            "rssMiB": None,
            "pssMiB": None,
            "privateDirtyMiB": None,
            "sharedCleanMiB": None,
        }


def _median_optional(values: list[float | None]) -> float | None:
    if not values or any(v is None for v in values):
        return None
    return median([float(v) for v in values if v is not None])


def summarize(meta: dict[str, Any], rows: list[dict[str, Any]]) -> dict[str, Any]:
    opts = meta["options"]
    builds = [b["name"] for b in meta["binaries"]]
    density_rows = [r for r in rows if r.get("kind") == "density"]
    tight_rows = [r for r in rows if r.get("kind") == "tight_memory"]

    summary: list[dict[str, Any]] = []
    baseline_by_bw: dict[tuple[str, str], dict[str, float | None]] = {}

    for workload in opts["workloads"]:
        for build in builds:
            for count in opts["counts"]:
                group = [
                    r
                    for r in density_rows
                    if r["workload"] == workload
                    and r["name"] == build
                    and r["count"] == count
                ]
                if len(group) != opts["rounds"]:
                    raise ValueError(
                        f"incomplete density samples for {build} {workload} N={count}"
                    )
                entry: dict[str, Any] = {
                    "workload": workload,
                    "build": build,
                    "count": count,
                    "rounds": len(group),
                    "processCount": median([float(r["processCount"]) for r in group]),
                    "coldP50Ms": median([float(r["coldP50Ms"]) for r in group]),
                    "coldP99Ms": median([float(r["coldP99Ms"]) for r in group]),
                    "coldMaxMs": median([float(r["coldMaxMs"]) for r in group]),
                    "warmAllMs": median([float(r["warmAllMs"]) for r in group]),
                    "rssMiB": median([float(r["rssMiB"]) for r in group]),
                    "pssMiB": _median_optional([r.get("pssMiB") for r in group]),
                    "privateDirtyMiB": _median_optional(
                        [r.get("privateDirtyMiB") for r in group]
                    ),
                    "sharedCleanMiB": _median_optional(
                        [r.get("sharedCleanMiB") for r in group]
                    ),
                    "marginalPssKiB": None,
                    "marginalPrivateDirtyKiB": None,
                    "marginalRssKiB": None,
                }
                if count == 1:
                    baseline_by_bw[(build, workload)] = {
                        "rssMiB": entry["rssMiB"],
                        "pssMiB": entry["pssMiB"],
                        "privateDirtyMiB": entry["privateDirtyMiB"],
                    }
                elif (build, workload) in baseline_by_bw:
                    base = baseline_by_bw[(build, workload)]
                    denom = float(count - 1)
                    entry["marginalRssKiB"] = (
                        (entry["rssMiB"] - float(base["rssMiB"])) * 1024.0 / denom
                        if base["rssMiB"] is not None
                        else None
                    )
                    if entry["pssMiB"] is not None and base["pssMiB"] is not None:
                        entry["marginalPssKiB"] = (
                            (entry["pssMiB"] - base["pssMiB"]) * 1024.0 / denom
                        )
                    if (
                        entry["privateDirtyMiB"] is not None
                        and base["privateDirtyMiB"] is not None
                    ):
                        entry["marginalPrivateDirtyKiB"] = (
                            (entry["privateDirtyMiB"] - base["privateDirtyMiB"])
                            * 1024.0
                            / denom
                        )
                summary.append(entry)

    return {"density": summary, "tight": tight_rows}


def reports(meta: dict[str, Any], rows: list[dict[str, Any]]) -> dict[str, str]:
    agg = summarize(meta, rows)
    density = agg["density"]
    tight = agg["tight"]
    columns = [
        "workload",
        "build",
        "count",
        "rounds",
        "processCount",
        "coldP50Ms",
        "coldP99Ms",
        "coldMaxMs",
        "warmAllMs",
        "rssMiB",
        "pssMiB",
        "privateDirtyMiB",
        "sharedCleanMiB",
        "marginalPssKiB",
        "marginalPrivateDirtyKiB",
        "marginalRssKiB",
    ]
    csv_lines = [",".join(columns)]
    for row in density:
        csv_lines.append(
            ",".join("" if row[k] is None else str(row[k]) for k in columns)
        )
    csv_text = "\n".join(csv_lines) + "\n"

    opts = meta["options"]
    server_str = ",".join(str(x) for x in meta["server"])
    client_str = ",".join(str(x) for x in meta["client"])
    md_lines = [
        "# Jam multi-worker cold-spawn & density study",
        "",
        " vs ".join(f"{b['name']} ({b['revision'][:12]})" for b in meta["binaries"]),
        "",
        f"{meta['cpu']} · server CPUs {server_str} · client CPUs {client_str}",
        "",
        (
            f"{opts['rounds']} rounds per (workload, count, build) with rotated build order. "
            "All values are medians across rounds. Marginal per-worker KiB is computed as "
            "`(Mem_N - Mem_1) * 1024 / (N - 1)`."
        ),
        "",
        "| Workload | Build | N | Procs | Cold p50 ms | Cold p99 ms | Warm all ms | Total PSS MiB | Private Dirty MiB | Shared Clean MiB | Total RSS MiB | Marginal PSS KiB/w | Marginal Dirty KiB/w | Marginal RSS KiB/w |",
        "|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|",
    ]
    for r in density:
        md_lines.append(
            "| "
            + " | ".join(
                [
                    str(r["workload"]),
                    str(r["build"]),
                    str(r["count"]),
                    f"{r['processCount']:.0f}",
                    _fmt_num(r["coldP50Ms"]),
                    _fmt_num(r["coldP99Ms"]),
                    _fmt_num(r["warmAllMs"]),
                    _fmt_num(r["pssMiB"]),
                    _fmt_num(r["privateDirtyMiB"]),
                    _fmt_num(r["sharedCleanMiB"]),
                    _fmt_num(r["rssMiB"]),
                    _fmt_num(r["marginalPssKiB"], 1),
                    _fmt_num(r["marginalPrivateDirtyKiB"], 1),
                    _fmt_num(r["marginalRssKiB"], 1),
                ]
            )
            + " |"
        )

    if tight:
        md_lines.extend(
            [
                "",
                f"## Tight `max_memory` (`{opts['tightMemory']}`) `js_light` verification",
                "",
                "| Build | OK 200 / Total | Status counts | Total PSS MiB | Private Dirty MiB | Total RSS MiB |",
                "|---|---:|---|---:|---:|---:|",
            ]
        )
        for t in tight:
            statuses = ", ".join(f"{k}:{v}" for k, v in t["statusCounts"].items())
            md_lines.append(
                "| "
                + " | ".join(
                    [
                        str(t["name"]),
                        f"{t['ok200']}/{t['total']}",
                        statuses,
                        _fmt_num(t.get("pssMiB")),
                        _fmt_num(t.get("privateDirtyMiB")),
                        _fmt_num(t.get("rssMiB")),
                    ]
                )
                + " |"
            )
    md_lines.append("")
    return {"csv": csv_text, "md": "\n".join(md_lines)}


def verify_dir(result_dir: Path) -> int:
    raw_text = (result_dir / "raw.jsonl").read_text(encoding="utf-8").strip()
    rows = [json.loads(line) for line in raw_text.split("\n")] if raw_text else []
    meta = json.loads((result_dir / "metadata.json").read_text(encoding="utf-8"))
    rendered = reports(meta, rows)
    if rendered["csv"] != (result_dir / "summary.csv").read_text(encoding="utf-8"):
        raise AssertionError("Recomputed summary.csv does not match stored summary.csv")
    if rendered["md"] != (result_dir / "report.md").read_text(encoding="utf-8"):
        raise AssertionError("Recomputed report.md does not match stored report.md")
    print(rendered["md"])
    return 0


def main(argv: list[str]) -> int:
    if len(argv) == 2 and argv[0] == "--verify":
        return verify_dir(Path(argv[1]))

    positionals, flags = _parse_cli_flags(argv)
    if len(positionals) < 3:
        raise AssertionError("usage: density_ab.py <result> <build1> <build2> [...] [flags...]")
    name, *builds = positionals
    if not _VALID_NAME_RE.fullmatch(name):
        raise AssertionError(f"invalid result name: {name}")
    if len(builds) < 2 or len(set(builds)) != len(builds):
        raise AssertionError("supply at least two distinct builds")
    for b in builds:
        if not _VALID_NAME_RE.fullmatch(b):
            raise AssertionError(f"invalid build name: {b}")

    opts = parse_options(flags)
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
            "name": b,
            "revision": _read(f"bins/{b}.rev"),
            "sha256": sha256_file(f"bins/{b}"),
            "toolchain": (
                _read(f"bins/{b}.toolchain")
                if Path(f"bins/{b}.toolchain").exists()
                else None
            ),
        }
        for b in builds
    ]

    out = Path("results") / name
    out.mkdir(parents=True, exist_ok=True)
    artifact_out = Path("results") / f"{name}-artifacts"
    artifact_out.mkdir(parents=True, exist_ok=True)
    bench_dir = Path("src/bench").resolve()

    artifacts: dict[tuple[str, str], str] = {}
    routes: dict[str, dict[str, Any]] = {}
    for w in opts["workloads"]:
        entry_path = str(bench_dir / f"{w}.ts")
        for b in builds:
            artifact = str((artifact_out / f"{w}-{b}-density.jam").resolve())
            run_checked(
                [str(Path("bins", b).resolve()), "build", entry_path, "-o", artifact],
                inherit_stderr=True,
            )
            artifacts[(w, b)] = artifact
        routes[w] = routes_for_workload(w, "")[0]

    def write_exclusive(filename: str, text: str) -> None:
        with (out / filename).open("x", encoding="utf-8") as fh:
            fh.write(text)

    cwd_resolved = Path.cwd().resolve()
    meta: dict[str, Any] = {
        "schema": 1,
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
        "python": platform.python_version(),
        "artifacts": {
            f"{w}:{b}": {
                "path": os.path.relpath(path, cwd_resolved),
                "sha256": sha256_file(path),
            }
            for (w, b), path in artifacts.items()
        },
        "command": ["bench/box/benchbox", "density-ab", *argv[1:]],
    }
    write_exclusive("metadata.json", json.dumps(meta, indent=2) + "\n")

    _exec(["taskset", "-apc", ",".join(str(x) for x in client), str(os.getpid())])

    rows: list[dict[str, Any]] = []
    raw_path = out / "raw.jsonl"
    for round_idx in range(opts["rounds"]):
        shift = round_idx % len(builds)
        order = builds[shift:] + builds[:shift]
        for w in opts["workloads"]:
            for count in opts["counts"]:
                for b in order:
                    print(
                        f"Density round {round_idx + 1}/{opts['rounds']} · {w} · N={count} · {b}",
                        file=sys.stderr,
                    )
                    row = {
                        "round": round_idx,
                        **_cold_spawn_sample(b, w, routes[w], artifacts[(w, b)], count, server_mask),
                    }
                    with raw_path.open("a", encoding="utf-8") as fh:
                        fh.write(json.dumps(row) + "\n")
                    rows.append(row)

    if "js_light" in opts["workloads"]:
        for b in builds:
            print(
                f"Tight memory check ({opts['tightMemory']}) · js_light · {b}",
                file=sys.stderr,
            )
            t_row = _tight_memory_check(
                b,
                routes["js_light"],
                artifacts[("js_light", b)],
                server_mask,
                max_memory=opts["tightMemory"],
                total_requests=opts["tightRequests"],
                concurrency=opts["tightConcurrency"],
            )
            with raw_path.open("a", encoding="utf-8") as fh:
                fh.write(json.dumps(t_row) + "\n")
            rows.append(t_row)

    rendered = reports(meta, rows)
    write_exclusive("summary.csv", rendered["csv"])
    write_exclusive("report.md", rendered["md"])
    readme = (
        f"# Reproduce {name}\n\n"
        f"Build {', '.join(builds)} at their metadata.json revisions with benchbox build, "
        f"then sync harness {meta['harness']}.\n\n"
        f"    JAM_SERVER_CPUS={server_mask} "
        f"JAM_CLIENT_CPUS={','.join(str(x) for x in client)} "
        f"{shlex.join(meta['command'])}\n\n"
        "Verify files with shasum -a 256 -c checksums.txt and recompute the report with "
        "python3 bench/box/density_ab.py --verify <result-directory>.\n"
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
