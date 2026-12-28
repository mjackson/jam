#!/usr/bin/env python3
"""Head-to-head performance benchmark: jam vs Bun 1.5.0 (AOT) vs QuickJS-NG."""

import http.client
import os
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


def bench_http_keepalive(port: int, path: str, total_reqs: int = 5000):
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


def run_jam_benchmarks():
    print("=== 1. JAM (AOT LLVM IR + Pre-warmed Zygote) ===")
    out = subprocess.check_output([JAM_BENCH_BIN, "10000", "32", "100"], text=True)
    print(out.strip())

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
            rps, ms = bench_http_keepalive(port, "/compute", 5000)
            print(f"  [http1.1] 5000 keep-alive reqs: {rps:,.0f} req/s ({ms:.1f}ms) status={status} body={body}")
        finally:
            proc.terminate()
            try:
                proc.wait(timeout=2)
            except subprocess.TimeoutExpired:
                proc.kill()


def run_qjs_benchmark():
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
        out = subprocess.check_output([bin_path, "10000"], text=True).strip()
        # Measure process cold-start + RSS with /usr/bin/time -l
        t0 = time.perf_counter()
        subprocess.check_call([bin_path, "1"], stdout=subprocess.DEVNULL)
        t1 = time.perf_counter()
        time_out = subprocess.check_output(["/usr/bin/time", "-l", bin_path, "100"], stderr=subprocess.STDOUT, text=True)
        max_rss_kb = 0
        for line in time_out.splitlines():
            if "maximum resident set size" in line:
                max_rss_kb = int(line.strip().split()[0]) // 1024
        print(f"  [qjs-ng]  bin_size={sz:,}B proc_cold={(t1 - t0)*1000:.2f}ms max_rss={max_rss_kb}KB {out}")


def run_bun_benchmarks():
    if not BUN_BIN or not os.path.exists(BUN_BIN):
        print("\n=== 3. Bun: not installed ===")
        return
    ver = subprocess.check_output([BUN_BIN, "--version"], text=True).strip()
    print(f"\n=== 3. Bun {ver} (--compile --aot & --no-compile-runtime) ===")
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
        with open(src_path, "w") as f:
            f.write(bun_worker_src)

        standalone_bin = os.path.join(td, "bun_compute_aot")
        aot_only_bin = os.path.join(td, "bun_compute_aot_mod")

        t0 = time.perf_counter()
        subprocess.check_call(
            [BUN_BIN, "build", "--compile", "--aot", src_path, "--outfile", standalone_bin],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        compile_ms = (time.perf_counter() - t0) * 1000.0
        standalone_sz = os.path.getsize(standalone_bin)

        aot_mod_sz = 0
        try:
            subprocess.check_call(
                [BUN_BIN, "build", "--compile", "--aot", "--no-compile-runtime", src_path, "--outfile", aot_only_bin],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
            )
            aot_mod_sz = os.path.getsize(aot_only_bin)
        except subprocess.CalledProcessError:
            aot_mod_sz = -1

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
            proc = subprocess.Popen([standalone_bin], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            try:
                status, body = wait_and_fetch(port, "/compute")
                s1 = time.perf_counter()
                if run_idx > 0:
                    cold_samples.append((s1 - s0) * 1000.0)
                if run_idx == 5:
                    first_body = body
                    http_rps, http_ms = bench_http_keepalive(port, "/compute", 5000)
                    rss_kb = get_rss_kb(proc.pid)
            finally:
                proc.terminate()
                try:
                    proc.wait(timeout=2)
                except subprocess.TimeoutExpired:
                    proc.kill()

        avg_cold = sum(cold_samples) / len(cold_samples)
        print(f"  [bun-aot] standalone_size={standalone_sz:,}B ({standalone_sz/1024/1024:.1f}MB) aot_module_only={aot_mod_sz:,}B compile={compile_ms:.1f}ms")
        print(f"  [bun-aot] steady_cold={avg_cold:.2f}ms rss={rss_kb:,}KB ({rss_kb/1024:.1f}MB) http1.1={http_rps:,.0f} req/s ({http_ms:.1f}ms) body={first_body}")


if __name__ == "__main__":
    run_jam_benchmarks()
    run_qjs_benchmark()
    run_bun_benchmarks()
