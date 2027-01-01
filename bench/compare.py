#!/usr/bin/env python3
"""Head-to-head performance benchmark: jam vs QuickJS-NG vs Bun."""

import argparse
from datetime import datetime, timezone
import http.client
import json
import math
import os
import platform
import re
import shutil
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
_SCRIPTS_DIR = os.path.join(ROOT, "scripts")
if _SCRIPTS_DIR not in sys.path:
    sys.path.insert(0, _SCRIPTS_DIR)
from lib.common import ManagedProcess, free_port  # noqa: E402
JAM_BIN = os.path.join(ROOT, "jam")
JAM_BENCH_BIN = os.path.join(ROOT, ".cache", "jam-bench")
BUN_BIN = os.environ.get("BUN_BIN") or shutil.which("bun") or ""
BUN_REQUIRED_MINOR = (1, 5)
DEFAULT_OUTPUT = os.path.join(ROOT, "bench", "results.json")
MICROS_DIR = os.path.join(ROOT, "bench", "micros")
HOLDOUT_DIR = os.path.join(ROOT, "bench", "holdout")
MICRO_WORKLOADS = (
    "numeric_loop",
    "object_shape",
    "json_serde",
    "closure_hof",
    "ssr_string",
    "regex_route",
    "dynamic_js",
)
HOLDOUT_WORKLOADS = (
    "ast_eval",
    "constraint_solver",
    "raytrace_vec",
    "api_transform",
    "component_ssr",
)
EXPECTED_MICRO_CHECKSUMS = {
    "numeric_loop": (2000, 1770420380),
    "object_shape": (5000, 3784547189),
    "json_serde": (500, 23500186),
    "closure_hof": (500, 3375093542),
    "ssr_string": (400, 3279398394),
    "regex_route": (2000, 567929972),
    "dynamic_js": (5000, 615339348),
}
EXPECTED_HOLDOUT_CHECKSUMS = {
    "ast_eval": (80, 3137887204),
    "constraint_solver": (200, 3842431641),
    "raytrace_vec": (15, 516307668),
    "api_transform": (200, 1513662967),
    "component_ssr": (15, 1398297894),
}

JAM_BATCH_REQUESTS = 10000
JAM_CONCURRENCY = 32
JAM_DENSITY_WORKERS = 100
HTTP_KEEPALIVE_REQUESTS = 5000
QJS_BATCH_REQUESTS = 10000

WORKER_LINE_RE = re.compile(
    r"^\s*\[(?P<name>hello|compute)\]\s+"
    r"size=(?P<size>\d+)B\s+"
    r"compile=(?P<compile>[0-9.eE+-]+)ms\s+"
    r"cold=(?P<cold>[0-9.eE+-]+)ms\s+"
    r"\(first_load=(?P<first_load>[0-9.eE+-]+)ms\)\s+"
    r"rps=(?P<rps>[0-9.eE+-]+)\s+"
    r"batch=(?P<batch>[0-9.eE+-]+)ms\s+"
    r"rss=(?P<rss_before>\d+)KB->(?P<rss_after>\d+)KB\s+"
    r"fp=(?P<fp>\d+)KB\s+"
    r"body=(?P<body>.*)$"
)
DENSITY_LINE_RE = re.compile(
    r"^\s*\[density\]\s+"
    r"workers=(?P<workers>\d+)\s+"
    r"spawn_total=(?P<spawn_ms>[0-9.eE+-]+)ms\s+"
    r"avg_rss=(?P<avg_rss>\d+)KB/worker\s+"
    r"avg_fp=(?P<avg_fp>\d+)KB/worker\s+"
    r"est_per_GiB=(?P<est_per_gib>\d+)$"
)
QJS_LINE_RE = re.compile(
    r"^qjs-ng\s+"
    r"cold=(?P<cold>[0-9.eE+-]+)ms\s+"
    r"batch=(?P<batch>[0-9.eE+-]+)ms\s+"
    r"rps=(?P<rps>[0-9.eE+-]+)\s+"
    r"mem=(?P<mem>\d+)B\s+"
    r"body=(?P<body>.*)$"
)


def run_text(cmd) -> str:
    try:
        return subprocess.check_output(cmd, text=True, stderr=subprocess.DEVNULL).strip()
    except Exception:
        return ""


def collect_metadata() -> dict:
    sys_name = platform.system()
    os_version = platform.version()
    cpu = platform.processor()
    if sys_name == "Darwin":
        prod = run_text(["sw_vers", "-productName"])
        ver = run_text(["sw_vers", "-productVersion"])
        build = run_text(["sw_vers", "-buildVersion"])
        if prod and ver:
            os_version = f"{prod} {ver} ({build})" if build else f"{prod} {ver}"
        brand = run_text(["sysctl", "-n", "machdep.cpu.brand_string"])
        if brand:
            cpu = brand
    elif sys_name == "Linux":
        try:
            with open("/proc/cpuinfo", "r", encoding="utf-8", errors="replace") as f:
                for line in f:
                    if line.startswith("model name"):
                        cpu = line.split(":", 1)[1].strip()
                        break
        except OSError:
            pass

    clang_out = run_text(["clang", "--version"])
    clang_version = clang_out.splitlines()[0].strip() if clang_out else ""

    return {
        "timestamp_utc": datetime.now(timezone.utc).isoformat().replace("+00:00", "Z"),
        "git_commit": run_text(["git", "-C", ROOT, "rev-parse", "HEAD"]),
        "jam_version": run_text([JAM_BIN, "--version"]),
        "platform": {
            "system": sys_name,
            "release": platform.release(),
            "machine": platform.machine(),
            "os_version": os_version,
            "cpu": cpu,
        },
        "clang_version": clang_version,
        "params": {
            "jam_batch_requests": JAM_BATCH_REQUESTS,
            "jam_concurrency": JAM_CONCURRENCY,
            "jam_density_workers": JAM_DENSITY_WORKERS,
            "http_keepalive_requests": HTTP_KEEPALIVE_REQUESTS,
            "qjs_batch_requests": QJS_BATCH_REQUESTS,
        },
    }


def get_rss_kb(pid: int) -> int:
    try:
        out = subprocess.check_output(["ps", "-o", "rss=", "-p", str(pid)], text=True).strip()
        return int(out) if out else 0
    except Exception:
        return 0


def bench_http_keepalive(port: int, path: str, total_reqs: int = HTTP_KEEPALIVE_REQUESTS):
    conn = http.client.HTTPConnection("127.0.0.1", port, timeout=5.0)
    try:
        # Warmup
        for _ in range(50):
            conn.request("GET", path)
            conn.getresponse().read()
        t0 = time.perf_counter()
        for _ in range(total_reqs):
            conn.request("GET", path)
            r = conn.getresponse()
            r.read()
            if r.status != 200:
                raise RuntimeError(f"unexpected HTTP status {r.status}")
        t1 = time.perf_counter()
    finally:
        conn.close()
    dt = t1 - t0
    return total_reqs / dt, dt * 1000.0


def parse_jam_bench_output(out: str) -> dict:
    parsed = {}
    for line in out.splitlines():
        m = WORKER_LINE_RE.match(line)
        if m:
            parsed[m.group("name")] = {
                "artifact_bytes": int(m.group("size")),
                "compile_ms": float(m.group("compile")),
                "steady_cold_start_ms": float(m.group("cold")),
                "first_cold_start_ms": float(m.group("first_load")),
                "req_per_sec": float(m.group("rps")),
                "batch_ms": float(m.group("batch")),
                "rss_before_kb": int(m.group("rss_before")),
                "rss_after_kb": int(m.group("rss_after")),
                "footprint_after_kb": int(m.group("fp")),
            }
            continue
        dm = DENSITY_LINE_RE.match(line)
        if dm:
            parsed["density"] = {
                "workers": int(dm.group("workers")),
                "spawn_ms": float(dm.group("spawn_ms")),
                "avg_rss_kb": int(dm.group("avg_rss")),
                "avg_footprint_kb": int(dm.group("avg_fp")),
                "est_workers_per_gib": int(dm.group("est_per_gib")),
            }
    missing = [k for k in ("hello", "compute", "density") if k not in parsed]
    if missing:
        raise RuntimeError(
            f"failed to parse jam-bench output (missing {', '.join(missing)}):\n{out}"
        )
    return parsed


def measure_max_rss_kb(cmd) -> int:
    if platform.system() == "Darwin":
        time_out = subprocess.check_output(
            ["/usr/bin/time", "-l", *cmd], stderr=subprocess.STDOUT, text=True
        )
        for line in time_out.splitlines():
            if "maximum resident set size" in line:
                return int(line.strip().split()[0]) // 1024
        raise RuntimeError(f"failed to parse macOS max RSS from:\n{time_out}")

    time_out = subprocess.check_output(
        ["/usr/bin/time", "-v", *cmd], stderr=subprocess.STDOUT, text=True
    )
    for line in time_out.splitlines():
        if "Maximum resident set size (kbytes):" in line:
            return int(line.split(":", 1)[1].strip())
    raise RuntimeError(f"failed to parse Linux max RSS from:\n{time_out}")


def run_jam_benchmarks() -> dict:
    print("=== 1. JAM (AOT LLVM + Pre-warmed Worker Launcher) ===")
    out = subprocess.check_output(
        [JAM_BENCH_BIN, str(JAM_BATCH_REQUESTS), str(JAM_CONCURRENCY), str(JAM_DENSITY_WORKERS)],
        text=True,
    )
    print(out.strip())
    result = parse_jam_bench_output(out)

    # Also measure real TCP HTTP/1.1 keep-alive via `jam serve`
    with tempfile.TemporaryDirectory() as td:
        so_path = os.path.join(td, "compute.jam")
        subprocess.check_call(
            [JAM_BIN, "build", os.path.join(ROOT, "bench", "compute.ts"), "-o", so_path],
            stdout=subprocess.DEVNULL,
        )
        port = free_port()
        with ManagedProcess([JAM_BIN, "serve", so_path, "--port", str(port)]) as srv:
            status, _hdrs, body = srv.wait_for_http(
                port, "/compute", timeout=5.0, poll_interval=0.001, label="jam serve"
            )
            rps, ms = bench_http_keepalive(port, "/compute", HTTP_KEEPALIVE_REQUESTS)
            print(
                f"  [http1.1] {HTTP_KEEPALIVE_REQUESTS} keep-alive reqs: "
                f"{rps:,.0f} req/s ({ms:.1f}ms) status={status} body={body}"
            )
            result["http_keepalive"] = {
                "requests": HTTP_KEEPALIVE_REQUESTS,
                "req_per_sec": rps,
                "elapsed_ms": ms,
                "status": status,
            }
    return result


def run_qjs_benchmark() -> dict:
    print("\n=== 2. QuickJS-NG (Interpreted, in-process C harness) ===")
    with tempfile.TemporaryDirectory() as td:
        bin_path = os.path.join(td, "qjs_bench")
        qjs_dir = os.path.join(ROOT, "packages", "runtime", "vendor", "quickjs-ng")
        subprocess.check_call([
            "clang", "-O3", "-std=c11", "-DQUICKJS_NG_BUILD",
            f"-I{qjs_dir}",
            os.path.join(ROOT, "bench", "qjs_bench.c"),
            os.path.join(qjs_dir, "quickjs.c"),
            os.path.join(qjs_dir, "dtoa.c"),
            os.path.join(qjs_dir, "libregexp.c"),
            os.path.join(qjs_dir, "libunicode.c"),
            "-lm", "-lpthread",
            "-o", bin_path,
        ])
        sz = os.path.getsize(bin_path)
        out = subprocess.check_output([bin_path, str(QJS_BATCH_REQUESTS)], text=True).strip()
        m = QJS_LINE_RE.match(out)
        if not m:
            raise RuntimeError(f"failed to parse qjs_bench output:\n{out}")

        # Measure process cold-start + max RSS
        t0 = time.perf_counter()
        subprocess.check_call([bin_path, "1"], stdout=subprocess.DEVNULL)
        proc_cold_ms = (time.perf_counter() - t0) * 1000.0
        max_rss_kb = measure_max_rss_kb([bin_path, "100"])

        print(
            f"  [qjs-ng]  bin_size={sz:,}B proc_cold={proc_cold_ms:.2f}ms "
            f"max_rss={max_rss_kb}KB {out}"
        )
        return {
            "binary_bytes": sz,
            "proc_cold_start_ms": proc_cold_ms,
            "max_rss_kb": max_rss_kb,
            "in_proc_cold_start_ms": float(m.group("cold")),
            "in_proc_batch_ms": float(m.group("batch")),
            "in_proc_req_per_sec": float(m.group("rps")),
            "heap_bytes": int(m.group("mem")),
            "requests": QJS_BATCH_REQUESTS,
        }


def is_bun_1_5(version_text: str) -> bool:
    m = re.match(r"^(\d+)\.(\d+)\.(\d+)", version_text.strip())
    if not m:
        return False
    return (int(m.group(1)), int(m.group(2))) == BUN_REQUIRED_MINOR


def run_bun_benchmarks():
    if not BUN_BIN or not os.path.exists(BUN_BIN):
        print("\n=== 3. Bun: not installed (requires Bun 1.5.x AOT) ===")
        return None
    ver = subprocess.check_output([BUN_BIN, "--version"], text=True).strip()
    if not is_bun_1_5(ver):
        print(
            f"\n=== 3. Bun {ver}: skipped (requires pinned Bun 1.5.x AOT; "
            "earlier 1.4.x/1.3.x versions are disallowed) ==="
        )
        return None
    bun_worker_src = """
async function computeSum(n: number): Promise<number> {
  let sum = 0;
  let i = 1;
  while (i <= n) {
    sum += i;
    i += 1;
  }
  return sum;
}
function bonus(x: number): number {
  return x * 2 + 1;
}
const port = Number(process.env.PORT || "18888");
Bun.serve({
  port,
  async fetch(req: Request): Promise<Response> {
    const url = new URL(req.url).pathname;
    if (url === "/health") {
      return new Response("ok", { status: 200 });
    }
    const s = await computeSum(1000);
    const b = bonus(s);
    return new Response(
      '{"url":"' + url + '","sum":' + s + ',"bonus":' + b + "}",
      { headers: { "content-type": "application/json; charset=utf-8" } }
    );
  },
});
"""
    with tempfile.TemporaryDirectory() as td:
        src_path = os.path.join(td, "bun_compute.ts")
        with open(src_path, "w", encoding="utf-8") as f:
            f.write(bun_worker_src)

        standalone_bin = os.path.join(td, "bun_compute_bin")
        aot_only_bin = os.path.join(td, "bun_compute_aot_mod")

        build_help = run_text([BUN_BIN, "build", "--help"])
        supports_aot = bool(re.search(r"(?m)^\s*--aot(?:\s|=|$)", build_help))
        supports_no_compile_runtime = bool(
            re.search(r"(?m)^\s*--no-compile-runtime(?:\s|=|$)", build_help)
        )
        if not supports_aot:
            print(
                f"\n=== 3. Bun {ver}: skipped (--aot flag missing in bun build --help) ==="
            )
            return None

        build_flags = ["--compile", "--aot"]
        t0 = time.perf_counter()
        subprocess.check_call(
            [BUN_BIN, "build", *build_flags, src_path, "--outfile", standalone_bin],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        compile_ms = (time.perf_counter() - t0) * 1000.0
        standalone_sz = os.path.getsize(standalone_bin)

        mode_label = " ".join(build_flags)
        print(f"\n=== 3. Bun {ver} ({mode_label}) ===")

        aot_mod_sz = None
        if supports_no_compile_runtime:
            try:
                subprocess.check_call(
                    [BUN_BIN, "build", "--compile", "--aot", "--no-compile-runtime", src_path, "--outfile", aot_only_bin],
                    stdout=subprocess.DEVNULL,
                    stderr=subprocess.DEVNULL,
                )
                aot_mod_sz = os.path.getsize(aot_only_bin)
            except subprocess.CalledProcessError:
                aot_mod_sz = None

        # Measure steady-state cold start (process spawn -> first HTTP 200 response) over 5 runs
        # First warmup run clears macOS Gatekeeper/AMFI scan of freshly compiled binary.
        cold_samples = []
        rss_kb = 0
        http_rps = 0.0
        http_ms = 0.0
        first_body = ""
        for run_idx in range(6):
            port = free_port()
            env = os.environ.copy()
            env["PORT"] = str(port)
            s0 = time.perf_counter()
            with ManagedProcess([standalone_bin], env=env) as srv:
                _status, _hdrs, body = srv.wait_for_http(
                    port, "/compute", timeout=5.0, poll_interval=0.001, label="bun"
                )
                s1 = time.perf_counter()
                if run_idx > 0:
                    cold_samples.append((s1 - s0) * 1000.0)
                if run_idx == 5:
                    first_body = body
                    http_rps, http_ms = bench_http_keepalive(
                        port, "/compute", HTTP_KEEPALIVE_REQUESTS
                    )
                    assert srv.proc is not None
                    rss_kb = get_rss_kb(srv.proc.pid)

        avg_cold = sum(cold_samples) / len(cold_samples)
        mod_str = f"{aot_mod_sz:,}B" if aot_mod_sz is not None else "n/a"
        print(
            f"  [bun]     standalone_size={standalone_sz:,}B ({standalone_sz/1024/1024:.1f}MB) "
            f"aot_module_only={mod_str} compile={compile_ms:.1f}ms"
        )
        print(
            f"  [bun]     steady_cold={avg_cold:.2f}ms rss={rss_kb:,}KB ({rss_kb/1024:.1f}MB) "
            f"http1.1={http_rps:,.0f} req/s ({http_ms:.1f}ms) body={first_body}"
        )
        return {
            "version": ver,
            "build_flags": build_flags,
            "compile_ms": compile_ms,
            "standalone_bytes": standalone_sz,
            "aot_module_bytes": aot_mod_sz,
            "steady_cold_start_ms": avg_cold,
            "cold_start_samples_ms": cold_samples,
            "rss_kb": rss_kb,
            "http_keepalive": {
                "requests": HTTP_KEEPALIVE_REQUESTS,
                "req_per_sec": http_rps,
                "elapsed_ms": http_ms,
            },
        }


def micro_path(name: str) -> str:
    if name in HOLDOUT_WORKLOADS:
        return os.path.join(HOLDOUT_DIR, f"{name}.ts")
    if name in MICRO_WORKLOADS:
        ext = ".js" if name == "dynamic_js" else ".ts"
        return os.path.join(MICROS_DIR, f"{name}{ext}")
    raise ValueError(f"unknown microbenchmark: {name}")


def _workloads_for_suite(suite: str) -> tuple[str, ...]:
    if suite == "core":
        return MICRO_WORKLOADS
    if suite == "holdout":
        return HOLDOUT_WORKLOADS
    if suite == "all":
        return MICRO_WORKLOADS + HOLDOUT_WORKLOADS
    raise ValueError(f"unknown suite: {suite!r} (expected core, holdout, or all)")


def _expected_micro_entry(name: str) -> tuple[int, int]:
    if name in EXPECTED_MICRO_CHECKSUMS:
        return EXPECTED_MICRO_CHECKSUMS[name]
    if name in EXPECTED_HOLDOUT_CHECKSUMS:
        return EXPECTED_HOLDOUT_CHECKSUMS[name]
    raise KeyError(f"missing expected checksum for {name}")


def _median(values: list[float]) -> float:
    ordered = sorted(values)
    mid = len(ordered) // 2
    if len(ordered) % 2:
        return ordered[mid]
    return (ordered[mid - 1] + ordered[mid]) / 2.0


def _geomean(values: list[float]) -> float | None:
    positives = [float(v) for v in values if math.isfinite(v) and v > 0.0]
    if not positives:
        return None
    return math.exp(sum(math.log(v) for v in positives) / len(positives))


def _validate_micro_payload(name: str, data: dict) -> tuple[int, float]:
    if not isinstance(data, dict) or data.get("micro") != name:
        raise RuntimeError(f"micro {name} unexpected payload: {data!r}")
    iters = data.get("iters")
    checksum = data.get("checksum")
    elapsed = data.get("elapsedMs")
    exp_iters, exp_sum = _expected_micro_entry(name)
    if type(iters) is not int or iters != exp_iters:
        raise RuntimeError(f"micro {name} expected iters={exp_iters}, got {iters!r}")
    if type(checksum) is not int or checksum != exp_sum:
        raise RuntimeError(f"micro {name} checksum mismatch: expected {exp_sum}, got {checksum!r}")
    if (
        isinstance(elapsed, bool)
        or not isinstance(elapsed, (int, float))
        or not math.isfinite(elapsed)
        or elapsed < 0
    ):
        raise RuntimeError(f"micro {name} invalid elapsedMs: {elapsed!r}")
    return checksum, float(elapsed)


def run_micros_local(runs: int = 3, suite: str = "core") -> dict:
    """Directional local runner for bench/micros/* and bench/holdout/* against jam and Bun 1.5 AOT."""
    workloads = _workloads_for_suite(suite)
    results: dict[str, dict] = {}
    bun_ver = run_text([BUN_BIN, "--version"]) if BUN_BIN and os.path.exists(BUN_BIN) else ""
    use_bun_aot = is_bun_1_5(bun_ver)
    if bun_ver and not use_bun_aot:
        print(
            f"Note: skipping Bun {bun_ver} for micros (requires Bun 1.5.x AOT)."
        )

    print(
        f"\n=== Pure-AOT Microbenchmarks [{suite}] ({runs} runs each, directional local check) ==="
    )
    with tempfile.TemporaryDirectory() as td:
        for name in workloads:
            entry = micro_path(name)
            jam_art = os.path.join(td, f"{name}.jam")
            subprocess.check_call(
                [JAM_BIN, "build", entry, "-o", jam_art],
                stdout=subprocess.DEVNULL,
                timeout=120,
            )
            port = free_port()
            jam_samples: list[float] = []
            checksum = None
            with ManagedProcess(
                [
                    JAM_BIN,
                    "serve",
                    jam_art,
                    "--port",
                    str(port),
                    "--max-memory",
                    "64mb",
                    "--max-cpu",
                    "5s",
                ]
            ) as srv:
                _status, _hdrs, body = srv.wait_for_http(
                    port, "/run", timeout=10.0, poll_interval=0.005, label=f"jam {name}"
                )
                checksum, _ = _validate_micro_payload(name, json.loads(body))
                conn = http.client.HTTPConnection("127.0.0.1", port, timeout=30.0)
                try:
                    for _ in range(runs):
                        conn.request("GET", "/run")
                        resp = conn.getresponse()
                        raw = resp.read().decode("utf-8")
                        if resp.status != 200:
                            raise RuntimeError(f"jam micro {name} HTTP {resp.status}: {raw}")
                        got_sum, elapsed = _validate_micro_payload(name, json.loads(raw))
                        if got_sum != checksum:
                            raise RuntimeError(f"jam micro {name} checksum drift: {got_sum} != {checksum}")
                        jam_samples.append(elapsed)
                finally:
                    conn.close()

            jam_med = _median(jam_samples)
            bun_med = None
            if use_bun_aot:
                wrapper = os.path.join(td, f"{name}_bun.ts")
                outfile = os.path.join(td, f"{name}_bun_bin")
                with open(wrapper, "w", encoding="utf-8") as fh:
                    fh.write(
                        f'import worker from {json.dumps(entry)};\n'
                        'const port = Number(process.env.PORT || "18889");\n'
                        'Bun.serve({ port, fetch: worker.fetch });\n'
                    )
                subprocess.check_call(
                    [BUN_BIN, "build", "--compile", "--aot", wrapper, "--outfile", outfile],
                    stdout=subprocess.DEVNULL,
                    stderr=subprocess.DEVNULL,
                    timeout=180,
                )
                b_port = free_port()
                env = os.environ.copy()
                env["PORT"] = str(b_port)
                b_samples: list[float] = []
                with ManagedProcess([outfile], env=env) as bsrv:
                    _st, _h, b_body = bsrv.wait_for_http(
                        b_port, "/run", timeout=10.0, poll_interval=0.005, label=f"bun {name}"
                    )
                    b_sum, _ = _validate_micro_payload(name, json.loads(b_body))
                    if b_sum != checksum:
                        raise RuntimeError(
                            f"checksum mismatch for {name}: jam={checksum} bun={b_sum}"
                        )
                    conn = http.client.HTTPConnection("127.0.0.1", b_port, timeout=30.0)
                    try:
                        for _ in range(runs):
                            conn.request("GET", "/run")
                            resp = conn.getresponse()
                            raw = resp.read().decode("utf-8")
                            if resp.status != 200:
                                raise RuntimeError(f"bun micro {name} HTTP {resp.status}: {raw}")
                            got_sum, elapsed = _validate_micro_payload(name, json.loads(raw))
                            if got_sum != checksum:
                                raise RuntimeError(f"bun micro {name} checksum drift: {got_sum} != {checksum}")
                            b_samples.append(elapsed)
                    finally:
                        conn.close()
                bun_med = _median(b_samples)

            ratio_str = f" (bun/jam={bun_med / jam_med:.2f}x)" if bun_med and jam_med > 0 else ""
            bun_str = f" bun_aot={bun_med:.3f}ms" if bun_med is not None else ""
            print(f"  [{name:17s}] checksum={checksum} jam={jam_med:.3f}ms{bun_str}{ratio_str}")
            results[name] = {
                "checksum": checksum,
                "jam_ms": jam_med,
                "jam_samples_ms": jam_samples,
                "bun_aot_ms": bun_med,
                "bun_over_jam_ratio": (bun_med / jam_med) if (bun_med is not None and jam_med > 0) else None,
            }
    ratios = [
        r["bun_over_jam_ratio"]
        for r in results.values()
        if r["bun_over_jam_ratio"] is not None
    ]
    geo = _geomean(ratios)
    if geo is not None and len(ratios) > 1:
        print(f"  [{'geomean':17s}] bun/jam={geo:.2f}x ({len(ratios)} workloads)")
    return results


def main():
    parser = argparse.ArgumentParser(
        description="Run head-to-head benchmarks for jam, QuickJS-NG, and Bun."
    )
    parser.add_argument(
        "--output",
        default=DEFAULT_OUTPUT,
        help="Path to write raw JSON results (default: bench/results.json).",
    )
    parser.add_argument(
        "--no-write",
        action="store_true",
        help="Print benchmark output without writing JSON results.",
    )
    parser.add_argument(
        "--micros",
        action="store_true",
        help="Run pure-AOT microbenchmarks (defaults to --suite core).",
    )
    parser.add_argument(
        "--holdout",
        action="store_true",
        help="Shorthand for --micros --suite holdout (runs bench/holdout/*).",
    )
    parser.add_argument(
        "--suite",
        choices=("core", "holdout", "all"),
        default=None,
        help="Microbenchmark suite to run: core, holdout, or all (implies --micros).",
    )
    parser.add_argument(
        "--micro-runs",
        type=int,
        default=3,
        help="Measured runs per microbenchmark when --micros or --holdout is set (default: 3).",
    )
    args = parser.parse_args()

    if args.holdout and args.suite not in (None, "holdout"):
        parser.error("--holdout conflicts with --suite " + args.suite)
    run_micros = args.micros or args.holdout or (args.suite is not None)
    suite = "holdout" if args.holdout else (args.suite or "core")

    missing = []
    if not os.path.exists(JAM_BIN):
        missing.append(JAM_BIN)
    if not run_micros and not os.path.exists(JAM_BENCH_BIN):
        missing.append(JAM_BENCH_BIN)
    if missing:
        print(
            f"error: missing required benchmark binary: {', '.join(missing)}\n"
            "Run 'make build bench-build' first.",
            file=sys.stderr,
        )
        return 1

    metadata = collect_metadata()
    if run_micros:
        micro_res = run_micros_local(runs=max(1, args.micro_runs), suite=suite)
        payload = {"schema_version": 2, "suite": suite, "metadata": metadata, "micros": micro_res}
    else:
        jam_res = run_jam_benchmarks()
        qjs_res = run_qjs_benchmark()
        bun_res = run_bun_benchmarks()
        payload = {
            "schema_version": 1,
            "metadata": metadata,
            "jam": jam_res,
            "quickjs_ng": qjs_res,
            "bun": bun_res,
        }

    if not args.no_write:
        out_dir = os.path.dirname(os.path.abspath(args.output))
        if out_dir:
            os.makedirs(out_dir, exist_ok=True)
        with open(args.output, "w", encoding="utf-8") as f:
            json.dump(payload, f, indent=2)
            f.write("\n")
        print(f"\nSaved raw results to {args.output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
