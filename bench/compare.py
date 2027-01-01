#!/usr/bin/env python3
"""Head-to-head performance benchmark: jam vs QuickJS-NG vs Bun."""

import argparse
from datetime import datetime, timezone
import hashlib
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
from typing import Any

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
EXTENDED_DIR = os.path.join(ROOT, "bench", "extended")
BUN_AOT_CACHE_DIR = os.path.join(ROOT, ".cache", "bench-bun-aot")
_BUN_WRAPPER_CACHE_VER = "v1-bun-serve-bound"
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
EXTENDED_WORKLOADS = (
    "async_pipeline",
    "map_set_graph",
    "binary_codec",
    "spread_destruct",
    "unicode_text",
)
REALWORLD_WORKLOADS = (
    "rw_zod",
    "rw_preact",
    "rw_markdown_yaml",
)
REALWORLD_PATHS = {
    "rw_zod": os.path.join("tests", "apps", "04-zod-validation", "src", "bench_cpu.ts"),
    "rw_preact": os.path.join("tests", "apps", "06-preact-ssr", "src", "bench_cpu.tsx"),
    "rw_markdown_yaml": os.path.join("tests", "apps", "08-markdown-yaml", "src", "bench_cpu.ts"),
}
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
EXPECTED_EXTENDED_CHECKSUMS = {
    "async_pipeline": (300, 996407231),
    "map_set_graph": (3, 3964256963),
    "binary_codec": (400, 231383378),
    "spread_destruct": (1000, 1377838223),
    "unicode_text": (500, 1299377973),
}
EXPECTED_REALWORLD_CHECKSUMS = {
    "rw_zod": (100, 990973331),
    "rw_preact": (30, 489933114),
    "rw_markdown_yaml": (10, 2702263711),
}
VALID_ITERS_MODES = ("default", "calibrated", "both")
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
    if name in REALWORLD_PATHS:
        return os.path.join(ROOT, REALWORLD_PATHS[name])
    if name in EXTENDED_WORKLOADS:
        return os.path.join(EXTENDED_DIR, f"{name}.ts")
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
    if suite == "extended":
        return EXTENDED_WORKLOADS
    if suite == "realworld":
        return REALWORLD_WORKLOADS
    if suite == "all":
        return (
            MICRO_WORKLOADS
            + HOLDOUT_WORKLOADS
            + EXTENDED_WORKLOADS
            + REALWORLD_WORKLOADS
        )
    raise ValueError(
        f"unknown suite: {suite!r} (expected core, holdout, extended, realworld, or all)"
    )


def _expected_micro_entry(name: str) -> tuple[int, int]:
    for table in (
        EXPECTED_MICRO_CHECKSUMS,
        EXPECTED_HOLDOUT_CHECKSUMS,
        EXPECTED_EXTENDED_CHECKSUMS,
        EXPECTED_REALWORLD_CHECKSUMS,
    ):
        if name in table:
            return table[name]
    raise KeyError(f"missing expected checksum for {name}")


def calibrated_iters_for(name: str) -> int:
    if name not in CALIBRATED_ITERS:
        raise KeyError(f"missing calibrated iters for {name}")
    return CALIBRATED_ITERS[name]


def _micro_request_path(name: str, iters_mode: str) -> str:
    if iters_mode == "calibrated":
        return f"/?iters={calibrated_iters_for(name)}"
    if iters_mode == "default":
        return "/run"
    raise ValueError(f"invalid single iters_mode: {iters_mode!r}")


def _sha256_file_hex(path: str) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as fh:
        while True:
            chunk = fh.read(65536)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def bun_aot_cache_key(
    bun_version: str, entry_path: str, lockfile_path: str | None = None
) -> str:
    """Compute a deterministic cache key for a Bun 1.5 AOT compiled micro binary."""
    abs_entry = os.path.abspath(entry_path)
    entry_sha = _sha256_file_hex(abs_entry)
    lock_sha = ""
    if lockfile_path and os.path.isfile(lockfile_path):
        lock_sha = _sha256_file_hex(lockfile_path)
    material = "\n".join(
        (
            _BUN_WRAPPER_CACHE_VER,
            bun_version.strip(),
            abs_entry,
            entry_sha,
            lock_sha,
        )
    ).encode("utf-8")
    return hashlib.sha256(material).hexdigest()


def _get_or_build_bun_aot_binary(
    name: str,
    entry: str,
    bun_ver: str,
    td: str,
    *,
    use_bun_cache: bool,
) -> tuple[str, bool]:
    """Return `(binary_path, cache_hit)` for the Bun 1.5 AOT worker binary."""
    wrapper_code = (
        f"import worker from {json.dumps(entry)};\n"
        'const port = Number(process.env.PORT || "18889");\n'
        "Bun.serve({ port, fetch: (req: Request) => worker.fetch(req) });\n"
    )
    extra_flags = ["--jsx-runtime", "classic"] if entry.endswith(".tsx") else []

    if not use_bun_cache:
        wrapper = os.path.join(td, f"{name}_bun.ts")
        outfile = os.path.join(td, f"{name}_bun_bin")
        with open(wrapper, "w", encoding="utf-8") as fh:
            fh.write(wrapper_code)
        subprocess.check_call(
            [BUN_BIN, "build", "--compile", "--aot", *extra_flags, wrapper, "--outfile", outfile],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            timeout=180,
        )
        return outfile, False

    lockfile = os.path.join(ROOT, "pnpm-lock.yaml")
    key = bun_aot_cache_key(bun_ver, entry, lockfile if os.path.isfile(lockfile) else None)
    cache_slot = os.path.join(BUN_AOT_CACHE_DIR, key)
    cached_bin = os.path.join(cache_slot, "bun_bin")
    if os.path.isfile(cached_bin) and os.access(cached_bin, os.X_OK):
        return cached_bin, True

    os.makedirs(cache_slot, exist_ok=True)
    wrapper = os.path.join(td, f"{name}_bun.ts")
    tmp_bin = os.path.join(cache_slot, f".bun_bin.{os.getpid()}.tmp")
    with open(wrapper, "w", encoding="utf-8") as fh:
        fh.write(wrapper_code)
    try:
        subprocess.check_call(
            [BUN_BIN, "build", "--compile", "--aot", *extra_flags, wrapper, "--outfile", tmp_bin],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            timeout=180,
        )
        os.replace(tmp_bin, cached_bin)
    except BaseException:
        try:
            os.unlink(tmp_bin)
        except OSError:
            pass
        raise
    return cached_bin, False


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


def _validate_micro_payload(
    name: str,
    data: dict,
    *,
    expected_iters: int | None = None,
    verify_expected_checksum: bool = True,
) -> tuple[int, float]:
    if not isinstance(data, dict) or data.get("micro") != name:
        raise RuntimeError(f"micro {name} unexpected payload: {data!r}")
    iters = data.get("iters")
    checksum = data.get("checksum")
    elapsed = data.get("elapsedMs")
    exp_iters, exp_sum = _expected_micro_entry(name)
    target_iters = exp_iters if expected_iters is None else expected_iters
    if type(iters) is not int or iters != target_iters:
        raise RuntimeError(f"micro {name} expected iters={target_iters}, got {iters!r}")
    if type(checksum) is not int or checksum < 0:
        raise RuntimeError(f"micro {name} invalid checksum: {checksum!r}")
    if verify_expected_checksum and iters == exp_iters and checksum != exp_sum:
        raise RuntimeError(f"micro {name} checksum mismatch: expected {exp_sum}, got {checksum!r}")
    if (
        isinstance(elapsed, bool)
        or not isinstance(elapsed, (int, float))
        or not math.isfinite(elapsed)
        or elapsed < 0
    ):
        raise RuntimeError(f"micro {name} invalid elapsedMs: {elapsed!r}")
    return checksum, float(elapsed)


def _format_error_reason(exc: Exception) -> str:
    msg = str(exc).strip().splitlines()[0] if str(exc).strip() else type(exc).__name__
    if len(msg) > 160:
        msg = msg[:157] + "..."
    return msg


def _run_micros_single(
    runs: int = 3,
    suite: str = "core",
    *,
    filter_substr: str | None = None,
    use_bun_cache: bool = True,
    iters_mode: str = "default",
) -> dict:
    """Run a single iters_mode ('default' or 'calibrated') across selected workloads."""
    if iters_mode not in ("default", "calibrated"):
        raise ValueError(f"unknown iters_mode: {iters_mode!r} (expected default or calibrated)")
    workloads = _workloads_for_suite(suite)
    if filter_substr:
        workloads = tuple(w for w in workloads if filter_substr in w)
    results: dict[str, dict] = {}
    if not workloads:
        print(
            f"Note: no workloads in suite {suite!r} matched --filter {filter_substr!r}.",
            file=sys.stderr,
        )
        return results

    bun_ver = run_text([BUN_BIN, "--version"]) if BUN_BIN and os.path.exists(BUN_BIN) else ""
    use_bun_aot = is_bun_1_5(bun_ver)
    if bun_ver and not use_bun_aot:
        print(
            f"Note: skipping Bun {bun_ver} for micros (requires Bun 1.5.x AOT)."
        )

    is_calibrated = iters_mode == "calibrated"
    mode_note = ", iters=calibrated" if is_calibrated else ""
    filter_note = f", filter={filter_substr!r}" if filter_substr else ""
    print(
        f"\n=== Pure-AOT Microbenchmarks [{suite}{mode_note}{filter_note}] ({runs} runs each, directional local check) ==="
    )
    ok_count = 0
    err_count = 0
    with tempfile.TemporaryDirectory() as td:
        for name in workloads:
            entry = micro_path(name)
            jam_art = os.path.join(td, f"{name}.jam")
            compile_ms: float | None = None
            jam_kb: float | None = None
            target_iters = (
                calibrated_iters_for(name) if is_calibrated else _expected_micro_entry(name)[0]
            )
            req_path = _micro_request_path(name, iters_mode)
            try:
                t_build = time.perf_counter()
                subprocess.check_call(
                    [JAM_BIN, "build", entry, "-o", jam_art],
                    stdout=subprocess.DEVNULL,
                    timeout=180,
                )
                compile_ms = (time.perf_counter() - t_build) * 1000.0
                if os.path.exists(jam_art):
                    jam_kb = os.path.getsize(jam_art) / 1024.0

                port = free_port()
                jam_samples: list[float] = []
                checksum: int | None = None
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
                    status, _hdrs, body = srv.wait_for_http(
                        port, req_path, timeout=15.0, poll_interval=0.005, label=f"jam {name}"
                    )
                    if status != 200:
                        raise RuntimeError(f"jam micro {name} warmup HTTP {status}: {body[:160]}")
                    checksum, _ = _validate_micro_payload(
                        name,
                        json.loads(body),
                        expected_iters=target_iters if is_calibrated else None,
                        verify_expected_checksum=not is_calibrated,
                    )
                    conn = http.client.HTTPConnection("127.0.0.1", port, timeout=30.0)
                    try:
                        for _ in range(runs):
                            conn.request("GET", req_path)
                            resp = conn.getresponse()
                            raw = resp.read().decode("utf-8", errors="replace")
                            if resp.status != 200:
                                raise RuntimeError(f"jam micro {name} HTTP {resp.status}: {raw[:160]}")
                            got_sum, elapsed = _validate_micro_payload(
                                name,
                                json.loads(raw),
                                expected_iters=target_iters if is_calibrated else None,
                                verify_expected_checksum=not is_calibrated,
                            )
                            if got_sum != checksum:
                                raise RuntimeError(
                                    f"jam micro {name} checksum drift: {got_sum} != {checksum}"
                                )
                            jam_samples.append(elapsed)
                    finally:
                        conn.close()

                jam_med = _median(jam_samples)
                bun_med: float | None = None
                bun_cache_hit = False
                if use_bun_aot:
                    outfile, bun_cache_hit = _get_or_build_bun_aot_binary(
                        name, entry, bun_ver, td, use_bun_cache=use_bun_cache
                    )
                    b_port = free_port()
                    env = os.environ.copy()
                    env["PORT"] = str(b_port)
                    b_samples: list[float] = []
                    with ManagedProcess([outfile], env=env) as bsrv:
                        b_st, _h, b_body = bsrv.wait_for_http(
                            b_port, req_path, timeout=15.0, poll_interval=0.005, label=f"bun {name}"
                        )
                        if b_st != 200:
                            raise RuntimeError(f"bun micro {name} warmup HTTP {b_st}: {b_body[:160]}")
                        b_sum, _ = _validate_micro_payload(
                            name,
                            json.loads(b_body),
                            expected_iters=target_iters if is_calibrated else None,
                            verify_expected_checksum=not is_calibrated,
                        )
                        if b_sum != checksum:
                            raise RuntimeError(
                                f"checksum mismatch for {name}: jam={checksum} bun={b_sum}"
                            )
                        conn = http.client.HTTPConnection("127.0.0.1", b_port, timeout=30.0)
                        try:
                            for _ in range(runs):
                                conn.request("GET", req_path)
                                resp = conn.getresponse()
                                raw = resp.read().decode("utf-8", errors="replace")
                                if resp.status != 200:
                                    raise RuntimeError(
                                        f"bun micro {name} HTTP {resp.status}: {raw[:160]}"
                                    )
                                got_sum, elapsed = _validate_micro_payload(
                                    name,
                                    json.loads(raw),
                                    expected_iters=target_iters if is_calibrated else None,
                                    verify_expected_checksum=not is_calibrated,
                                )
                                if got_sum != checksum:
                                    raise RuntimeError(
                                        f"bun micro {name} checksum drift: {got_sum} != {checksum}"
                                    )
                                b_samples.append(elapsed)
                        finally:
                            conn.close()
                    bun_med = _median(b_samples)

                ratio_val = (bun_med / jam_med) if (bun_med is not None and jam_med > 0) else None
                ratio_str = f" (bun/jam={ratio_val:.2f}x)" if ratio_val is not None else ""
                bun_str = f" bun_aot={bun_med:.3f}ms" if bun_med is not None else ""
                iters_str = f" iters={target_iters}" if is_calibrated else ""
                compile_str = f" compile={compile_ms:.1f}ms" if compile_ms is not None else ""
                size_str = f" size={jam_kb:.1f}KB" if jam_kb is not None else ""
                print(
                    f"  [{name:17s}]{iters_str} checksum={checksum} jam={jam_med:.3f}ms"
                    f"{bun_str}{ratio_str}{compile_str}{size_str}"
                )
                entry_res: dict[str, Any] = {
                    "checksum": checksum,
                    "jam_ms": jam_med,
                    "jam_samples_ms": jam_samples,
                    "bun_aot_ms": bun_med,
                    "bun_over_jam_ratio": ratio_val,
                    "compile_ms": compile_ms,
                    "jam_kb": jam_kb,
                    "bun_cache_hit": bun_cache_hit if use_bun_aot else None,
                }
                if is_calibrated:
                    entry_res["iters"] = target_iters
                    entry_res["iters_mode"] = iters_mode
                results[name] = entry_res
                ok_count += 1
            except Exception as exc:
                reason = _format_error_reason(exc)
                print(f"  [{name:17s}] ERR ({reason})")
                err_res: dict[str, Any] = {
                    "error": reason,
                    "compile_ms": compile_ms,
                    "jam_kb": jam_kb,
                }
                if is_calibrated:
                    err_res["iters"] = target_iters
                    err_res["iters_mode"] = iters_mode
                results[name] = err_res
                err_count += 1

    ratios = [
        r["bun_over_jam_ratio"]
        for r in results.values()
        if "error" not in r and r.get("bun_over_jam_ratio") is not None
    ]
    core_ratios = [
        r["bun_over_jam_ratio"]
        for w, r in results.items()
        if w in MICRO_WORKLOADS and "error" not in r and r.get("bun_over_jam_ratio") is not None
    ]
    if is_calibrated:
        core_geo = _geomean(core_ratios)
        if core_geo is not None and len(core_ratios) > 1:
            core_label = "7-core" if len(core_ratios) == len(MICRO_WORKLOADS) else f"{len(core_ratios)}-core"
            print(f"  [{f'geomean {core_label}':17s}] bun/jam={core_geo:.2f}x ({len(core_ratios)} workloads)")
        all_geo = _geomean(ratios)
        if all_geo is not None and len(ratios) > 1:
            all_total = len(MICRO_WORKLOADS) + len(HOLDOUT_WORKLOADS) + len(EXTENDED_WORKLOADS) + len(REALWORLD_WORKLOADS)
            all_label = "20-all" if len(ratios) == all_total else f"{len(ratios)}-all"
            print(f"  [{f'geomean {all_label}':17s}] bun/jam={all_geo:.2f}x ({len(ratios)} workloads)")
    else:
        geo = _geomean(ratios)
        if geo is not None and len(ratios) > 1:
            print(f"  [{'geomean':17s}] bun/jam={geo:.2f}x ({len(ratios)} workloads)")
    print(f"  [{'summary':17s}] passed={ok_count}/{len(workloads)} errors={err_count}")
    return results


def run_micros_local(
    runs: int = 3,
    suite: str = "core",
    *,
    filter_substr: str | None = None,
    use_bun_cache: bool = True,
    iters_mode: str = "default",
) -> dict:
    """Directional local runner for micro/holdout/extended/realworld suites against jam and Bun 1.5 AOT."""
    if iters_mode not in VALID_ITERS_MODES:
        raise ValueError(
            f"unknown iters_mode: {iters_mode!r} (expected one of {', '.join(VALID_ITERS_MODES)})"
        )
    if iters_mode == "both":
        return {
            "default": _run_micros_single(
                runs=runs,
                suite=suite,
                filter_substr=filter_substr,
                use_bun_cache=use_bun_cache,
                iters_mode="default",
            ),
            "calibrated": _run_micros_single(
                runs=runs,
                suite=suite,
                filter_substr=filter_substr,
                use_bun_cache=use_bun_cache,
                iters_mode="calibrated",
            ),
        }
    return _run_micros_single(
        runs=runs,
        suite=suite,
        filter_substr=filter_substr,
        use_bun_cache=use_bun_cache,
        iters_mode=iters_mode,
    )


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
        choices=("core", "holdout", "extended", "realworld", "all"),
        default=None,
        help="Microbenchmark suite to run: core, holdout, extended, realworld, or all (implies --micros).",
    )
    parser.add_argument(
        "--filter",
        default=None,
        help="Filter selected microbenchmarks by substring (e.g. --filter numeric_loop).",
    )
    parser.add_argument(
        "--no-bun-cache",
        action="store_true",
        help="Disable .cache/bench-bun-aot binary caching for Bun 1.5 AOT microbenchmarks.",
    )
    parser.add_argument(
        "--micro-runs",
        type=int,
        default=3,
        help="Measured runs per microbenchmark when --micros or --holdout is set (default: 3).",
    )
    parser.add_argument(
        "--iters-mode",
        choices=VALID_ITERS_MODES,
        default="default",
        help="Iteration count mode for microbenchmarks: default, calibrated (>=5ms on Bun 1.5.0 AOT), or both.",
    )
    args = parser.parse_args()

    if args.holdout and args.suite not in (None, "holdout"):
        parser.error("--holdout conflicts with --suite " + args.suite)
    run_micros = args.micros or args.holdout or (args.suite is not None) or (args.filter is not None)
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
        micro_kwargs: dict[str, Any] = {"runs": max(1, args.micro_runs), "suite": suite}
        if args.filter is not None:
            micro_kwargs["filter_substr"] = args.filter
        if args.no_bun_cache:
            micro_kwargs["use_bun_cache"] = False
        if args.iters_mode != "default":
            micro_kwargs["iters_mode"] = args.iters_mode
        micro_res = run_micros_local(**micro_kwargs)
        payload = {"schema_version": 2, "suite": suite, "metadata": metadata, "micros": micro_res}
        if args.iters_mode != "default":
            payload["iters_mode"] = args.iters_mode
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
