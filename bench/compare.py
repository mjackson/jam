#!/usr/bin/env python3
"""Head-to-head performance benchmark: jam vs QuickJS-NG vs Bun."""

import argparse
from datetime import datetime, timezone
import http.client
import json
import os
import platform
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
JAM_BIN = os.path.join(ROOT, "jam")
JAM_BENCH_BIN = os.path.join(ROOT, ".cache", "jam-bench")
BUN_BIN = shutil.which("bun") or os.environ.get("BUN_BIN") or ""
DEFAULT_OUTPUT = os.path.join(ROOT, "bench", "results.json")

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


def free_port() -> int:
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def wait_and_fetch(port: int, path: str, timeout_s: float = 5.0):
    deadline = time.perf_counter() + timeout_s
    while time.perf_counter() < deadline:
        try:
            conn = http.client.HTTPConnection("127.0.0.1", port, timeout=1.0)
            conn.request("GET", path)
            resp = conn.getresponse()
            body = resp.read()
            conn.close()
            return resp.status, body.decode("utf-8", errors="replace")
        except Exception:
            time.sleep(0.001)
    raise RuntimeError(f"server on port {port} did not respond in {timeout_s}s")


def bench_http_keepalive(port: int, path: str, total_reqs: int = HTTP_KEEPALIVE_REQUESTS):
    conn = http.client.HTTPConnection("127.0.0.1", port, timeout=5.0)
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
        proc = subprocess.Popen(
            [JAM_BIN, "serve", so_path, "--port", str(port)],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        try:
            status, body = wait_and_fetch(port, "/compute")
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
        finally:
            proc.terminate()
            try:
                proc.wait(timeout=2)
            except subprocess.TimeoutExpired:
                proc.kill()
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


def run_bun_benchmarks():
    if not BUN_BIN or not os.path.exists(BUN_BIN):
        print("\n=== 3. Bun: not installed ===")
        return None
    ver = subprocess.check_output([BUN_BIN, "--version"], text=True).strip()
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

        build_flags = ["--compile", "--aot"] if supports_aot else ["--compile"]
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
        if supports_aot and supports_no_compile_runtime:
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
            proc = subprocess.Popen(
                [standalone_bin],
                env=env,
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
            )
            try:
                status, body = wait_and_fetch(port, "/compute")
                s1 = time.perf_counter()
                if run_idx > 0:
                    cold_samples.append((s1 - s0) * 1000.0)
                if run_idx == 5:
                    first_body = body
                    http_rps, http_ms = bench_http_keepalive(port, "/compute", HTTP_KEEPALIVE_REQUESTS)
                    rss_kb = get_rss_kb(proc.pid)
            finally:
                proc.terminate()
                try:
                    proc.wait(timeout=2)
                except subprocess.TimeoutExpired:
                    proc.kill()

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
    args = parser.parse_args()

    missing = []
    if not os.path.exists(JAM_BIN):
        missing.append(JAM_BIN)
    if not os.path.exists(JAM_BENCH_BIN):
        missing.append(JAM_BENCH_BIN)
    if missing:
        print(
            f"error: missing required benchmark binary: {', '.join(missing)}\n"
            "Run 'make build bench-build' first.",
            file=sys.stderr,
        )
        return 1

    metadata = collect_metadata()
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
