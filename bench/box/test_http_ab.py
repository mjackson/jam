"""Offline unit tests for bench/box/http_cpus.py, http_report.py, and http_ab.py."""

from __future__ import annotations

import copy
import http.client
import json
import os
from pathlib import Path
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import unittest

BOX_DIR = Path(__file__).resolve().parent
sys.path.insert(0, str(BOX_DIR))

from http_ab import (  # noqa: E402
    get_ephemeral_port,
    options,
    pair_route_artifacts,
    prepare_workloads,
    with_server,
)
from http_cpus import placement  # noqa: E402
from http_report import median, reports, summarize, window_stats  # noqa: E402

TOPOLOGY = "# CPU,Core,Socket\n0,0,0\n2,0,0\n1,1,0\n3,1,0"

RESPONSE = {
    "summary": {"requestsPerSec": 1234},
    "latencyPercentiles": {"p50": 0.001, "p99": 0.01},
    "statusCodeDistribution": {"200": 40},
    "errorDistribution": {},
}

META = {
    "schema": 2,
    "server": [0, 2],
    "client": [1, 3],
    "topology": TOPOLOGY,
    "cpu": "Mock CPU",
    "options": {"pairs": 2, "samples": 3, "workers": [1]},
    "binaries": [
        {"name": "a", "revision": "abc"},
        {"name": "b", "revision": "def"},
    ],
    "routes": [{"id": "hello", "connections": 32}],
}


def _trial(block: int, name: str, rps: float) -> dict:
    return {
        "block": block,
        "name": name,
        "workers": 1,
        "mask": "0,2",
        "warmup": window_stats(RESPONSE),
        "connections": 32,
        "route": "hello",
        "coldMs": 12,
        "rssMiB": 18,
        "responseHash": "body",
        "windows": [
            {**window_stats(RESPONSE), "rps": rate} for rate in (1, rps, 9999)
        ],
    }


ROWS = [
    _trial(0, "a", 100),
    _trial(0, "b", 200),
    _trial(1, "b", 450),
    _trial(1, "a", 300),
]

FIXTURE_SERVER_CODE = """
import http.server, os, sys
port = int(sys.argv[1])
class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        sys.stderr.write("x" * (1024 * 1024))
        sys.stderr.flush()
        body = str(os.getpid()).encode("ascii")
        self.send_response(200)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)
    def log_message(self, format, *args):
        pass
srv = http.server.HTTPServer(("127.0.0.1", port), Handler)
actual_port = srv.server_address[1]
print("unrelated admin=http://127.0.0.1:1", flush=True)
print(f"jam listening on http://127.0.0.1:{actual_port} (workers=1 max_workers=1 max_cpu=1000ms)", flush=True)
srv.serve_forever()
"""


def _serve(fn):
    port = get_ephemeral_port()
    return with_server(
        sys.executable, ["-c", FIXTURE_SERVER_CODE, str(port)], fn
    )


class TestHttpAb(unittest.TestCase):
    def test_placement_defaults_and_overlap_rejection(self) -> None:
        self.assertEqual(placement(TOPOLOGY), {"client": [1, 3], "server": [0, 2]})
        self.assertEqual(
            placement(TOPOLOGY, "1,3", "0"), {"server": [1, 3], "client": [0]}
        )
        with self.assertRaisesRegex(ValueError, "share a physical core"):
            placement(TOPOLOGY, "0", "2")
        for args in (
            (TOPOLOGY, "0-1", "3"),
            (TOPOLOGY, "4", "0"),
            (TOPOLOGY, "0"),
            ("0,0,0\n1,0,0",),
        ):
            with self.assertRaises(ValueError):
                placement(*args)

    def test_options_defaults_fixed_work_and_validation(self) -> None:
        self.assertEqual(options([], 6)["workers"], [1, 6])
        self.assertEqual(options([], 6)["workloads"], ["hello", "compute"])
        self.assertEqual(options(["--workers", "1,3"], 6)["workers"], [1, 3])
        self.assertIsNone(options(["--requests", "700"], 6)["durationMs"])
        for args in (
            ["--workers", "0"],
            ["--workers", "1025"],
            ["--pairs", "0"],
            ["--samples", "2.4"],
            ["--workloads", "foo"],
            ["--workloads", "hello,hello"],
            ["--requests", "500", "--duration-ms", "1000"],
            ["--requests", "500", "--warmup-ms", "500"],
        ):
            with self.assertRaises(ValueError):
                options(args, 6)

    def test_window_stats_validation(self) -> None:
        self.assertEqual(
            window_stats(RESPONSE, 40),
            {
                "requests": 40,
                "status": {"200": 40},
                "errors": {},
                "rps": 1234,
                "p50Ms": 1,
                "p99Ms": 10,
            },
        )
        for bad_dist in ({}, {"200": 0}, {"200": 40, "500": 1}):
            with self.assertRaises(ValueError):
                window_stats({**RESPONSE, "statusCodeDistribution": bad_dist})
        with self.assertRaises(ValueError):
            window_stats({**RESPONSE, "errorDistribution": {"timeout": 1}})
        with self.assertRaises(ValueError):
            window_stats({**RESPONSE, "latencyPercentiles": {}})
        with self.assertRaises(ValueError):
            window_stats(RESPONSE, 41)

    def test_summarize_and_reports(self) -> None:
        r = summarize(META, ROWS)[0]
        self.assertEqual(median([1, 900, 50, 20]), 35)
        self.assertEqual(r["rpsBase"], 200)
        self.assertEqual(r["rpsCandidate"], 325)
        self.assertEqual(r["rpsPct"], 75)
        self.assertEqual(r["baseFirstPct"], 100)
        self.assertEqual(r["candidateFirstPct"], 50)
        self.assertEqual(r["requests"], 480)
        out = reports(META, ROWS)
        self.assertIn("| Route | Workers |", out["md"])
        self.assertIn("75.0%", out["md"])
        self.assertIn("hello,1,2,3,480,200,325,75", out["csv"])

        # CLI recomputation matches stored summary.csv and report.md.
        with tempfile.TemporaryDirectory() as tmp_str:
            tmp = Path(tmp_str)
            (tmp / "metadata.json").write_text(json.dumps(META), encoding="utf-8")
            (tmp / "raw.jsonl").write_text(
                "\n".join(json.dumps(row) for row in ROWS) + "\n", encoding="utf-8"
            )
            (tmp / "summary.csv").write_text(out["csv"], encoding="utf-8")
            (tmp / "report.md").write_text(out["md"], encoding="utf-8")
            proc = subprocess.run(
                [sys.executable, str(BOX_DIR / "http_report.py"), str(tmp)],
                capture_output=True,
                text=True,
                check=True,
            )
            self.assertIn("75.0%", proc.stdout)

    def test_refuse_incomplete_mismatched_or_misordered(self) -> None:
        with self.assertRaises(ValueError):
            summarize(META, ROWS[1:])
        bad_win = copy.deepcopy(ROWS)
        bad_win[1]["windows"] = []
        with self.assertRaises(ValueError):
            summarize(META, bad_win)
        bad_hash = copy.deepcopy(ROWS)
        bad_hash[3]["responseHash"] = "wrong"
        with self.assertRaises(ValueError):
            summarize(META, bad_hash)
        bad_order = copy.deepcopy(ROWS)
        bad_order[2] = copy.deepcopy(ROWS[3])
        with self.assertRaises(ValueError):
            summarize(META, bad_order)

    def test_fixed_work_includes_warmup_and_settings(self) -> None:
        fixed = copy.deepcopy(META)
        fixed["options"]["requests"] = 40
        self.assertEqual(summarize(fixed, ROWS)[0]["requests"], 480)
        bad_warmup = copy.deepcopy(ROWS)
        bad_warmup[2]["warmup"] = {"requests": 41}
        with self.assertRaises(ValueError):
            summarize(fixed, bad_warmup)
        bad_conn = copy.deepcopy(ROWS)
        bad_conn[0]["connections"] = 1
        with self.assertRaises(ValueError):
            summarize(fixed, bad_conn)

    def test_recheck_masks_contents_and_window_invariants(self) -> None:
        both = copy.deepcopy(META)
        both["options"]["workers"] = [1, 2]
        multi = [{**copy.deepcopy(r), "workers": 2, "mask": "0,2"} for r in ROWS]
        self.assertEqual(len(summarize(both, [*ROWS, *multi])), 2)

        bad_multi = [{**copy.deepcopy(r), "responseHash": "other"} for r in multi]
        with self.assertRaisesRegex(ValueError, "response mismatch"):
            summarize(both, [*ROWS, *bad_multi])

        bad_client = copy.deepcopy(META)
        bad_client["client"] = [2]
        with self.assertRaisesRegex(ValueError, "physical core"):
            summarize(bad_client, ROWS)

        for patch in (
            {"mask": "1,3"},
            {"warmup": None},
            {"warmup": {**ROWS[0]["warmup"], "requests": 0}},
        ):
            mutated = copy.deepcopy(ROWS)
            mutated[0].update(patch)
            with self.assertRaises(ValueError):
                summarize(META, mutated)

        for win_patch in (
            {"p50Ms": 99},
            {"rps": -1},
            {"errors": {"timeout": 1}},
            {"status": {"200": 39, "503": 1}},
        ):
            mutated = copy.deepcopy(ROWS)
            mutated[0]["windows"][0].update(win_patch)
            with self.assertRaises(ValueError):
                summarize(META, mutated)

    def test_two_live_arms_and_large_stderr_drain(self) -> None:
        def check(address: str, pid: int) -> None:
            host_port = address.removeprefix("http://")
            host, port_str = host_port.split(":")
            conn = http.client.HTTPConnection(host, int(port_str), timeout=5.0)
            try:
                conn.request("GET", "/")
                resp = conn.getresponse()
                body = resp.read().decode("ascii")
                self.assertEqual(body, str(pid))
            finally:
                conn.close()

        def outer(a: str, pid: int, _ev: threading.Event) -> None:
            def inner(b: str, other: int, _ev2: threading.Event) -> None:
                self.assertNotEqual(a, b)
                check(b, other)
                check(a, pid)

            _serve(inner)

        _serve(outer)

    def test_startup_failure_rejects(self) -> None:
        with self.assertRaisesRegex(RuntimeError, r"Jam (exited|closed)"):
            with_server(
                sys.executable,
                ["-c", "import sys; sys.exit(1)"],
                lambda *_: self.fail("should not run"),
            )
        with self.assertRaisesRegex(RuntimeError, r"No such file|ENOENT"):
            with_server(
                "/nonexistent-jam-runner",
                [],
                lambda *_: self.fail("should not run"),
            )

    def test_interruption_aborts_and_reaps_server(self) -> None:
        captured_pid: dict[str, int] = {}

        def _run(_addr: str, child_pid: int, abort_event: threading.Event) -> None:
            captured_pid["pid"] = child_pid
            os.kill(os.getpid(), signal.SIGTERM)
            self.assertTrue(abort_event.wait(timeout=2.0))

        with self.assertRaisesRegex(RuntimeError, "interrupted"):
            _serve(_run)
        with self.assertRaises(ProcessLookupError):
            os.kill(captured_pid["pid"], 0)

    def test_early_child_exit_during_run_aborts(self) -> None:
        code = (
            "import sys, time\n"
            "print('jam listening on http://127.0.0.1:12345 (workers=1)', flush=True)\n"
            "time.sleep(0.05)\n"
            "sys.exit(42)\n"
        )

        def _run(_addr: str, _pid: int, abort_event: threading.Event) -> None:
            self.assertTrue(abort_event.wait(timeout=2.0))

        with self.assertRaisesRegex(RuntimeError, r"Jam exited \(42\)"):
            with_server(sys.executable, ["-c", code], _run)

    def test_nested_with_server_signal_aborts_both(self) -> None:
        pids: list[int] = []
        events: list[threading.Event] = []

        def outer(_a: str, pid: int, ev_outer: threading.Event) -> None:
            pids.append(pid)
            events.append(ev_outer)

            def inner(_b: str, pid2: int, ev_inner: threading.Event) -> None:
                pids.append(pid2)
                events.append(ev_inner)
                os.kill(os.getpid(), signal.SIGTERM)
                self.assertTrue(ev_inner.wait(timeout=2.0))
                self.assertTrue(ev_outer.wait(timeout=2.0))

            _serve(inner)

        with self.assertRaisesRegex(RuntimeError, "interrupted"):
            _serve(outer)
        for pid in pids:
            with self.assertRaises(ProcessLookupError):
                os.kill(pid, 0)

    def test_pair_route_artifacts(self) -> None:
        paired = pair_route_artifacts(
            [{"id": "hello", "artifact": "results/hello-a.jam"}],
            [{"id": "hello", "artifact": "results/hello-b.jam"}],
            "a",
            "b",
        )
        self.assertEqual(
            paired[0]["artifactsByBinary"],
            {"a": "results/hello-a.jam", "b": "results/hello-b.jam"},
        )
        with self.assertRaises(AssertionError):
            pair_route_artifacts(
                [{"id": "hello", "artifact": "results/hello.jam"}],
                [{"id": "hello", "artifact": "results/hello.jam"}],
                "a",
                "b",
            )
        with self.assertRaises(AssertionError):
            pair_route_artifacts(
                [{"id": "hello", "artifact": "results/hello-a.jam"}],
                [
                    {"id": "hello", "artifact": "results/hello-b.jam"},
                    {"id": "compute", "artifact": "results/compute-b.jam"},
                ],
                "a",
                "b",
            )

    def test_prepare_workloads(self) -> None:
        root = Path(tempfile.mkdtemp(prefix="jam-bench-workloads-"))
        try:
            bench_dir = root / "bench"
            out_dir = root / "out"
            bench_dir.mkdir(parents=True)
            (bench_dir / "hello.ts").write_text("export default {};", encoding="utf-8")
            (bench_dir / "compute.ts").write_text("export default {};", encoding="utf-8")
            stub_bin = root / "stub-jam"
            stub_bin.write_text(
                f"#!{sys.executable}\n"
                "import pathlib, sys\n"
                "args = sys.argv[1:]\n"
                "out = args[args.index('-o') + 1]\n"
                "pathlib.Path(out).write_text(' '.join(args), encoding='utf-8')\n",
                encoding="utf-8",
            )
            stub_bin.chmod(0o755)

            routes = prepare_workloads(
                ["hello", "compute"],
                ["base", "cand"],
                {
                    "benchDir": os.path.relpath(bench_dir, Path.cwd()),
                    "outDir": os.path.relpath(out_dir, Path.cwd()),
                    "compilerFor": lambda _name: str(stub_bin),
                },
            )
            self.assertEqual([r["id"] for r in routes], ["hello", "compute", "compute:health"])
            for r in routes:
                base_art = r["artifactsByBinary"]["base"]
                cand_art = r["artifactsByBinary"]["cand"]
                self.assertTrue(os.path.isabs(base_art))
                self.assertTrue(os.path.isabs(cand_art))
                self.assertNotEqual(base_art, cand_art)
            self.assertRegex(
                Path(routes[0]["artifactsByBinary"]["base"]).read_text(encoding="utf-8"),
                r"^build .*hello\.ts -o .*hello-base-http\.jam$",
            )
            self.assertRegex(
                Path(routes[1]["artifactsByBinary"]["cand"]).read_text(encoding="utf-8"),
                r"^build .*compute\.ts -o .*compute-cand-http\.jam$",
            )
            self.assertEqual(
                routes[0]["expect"]('{"ok":true,"url":"/hello"}'),
                '{"ok":true,"url":"/hello"}',
            )
            self.assertEqual(
                routes[1]["expect"]('{"url":"/compute","sum":500500,"bonus":1001001}'),
                '{"url":"/compute","sum":500500,"bonus":1001001}',
            )
            self.assertEqual(routes[2]["expect"]("ok"), "ok")
            with self.assertRaises(AssertionError):
                routes[0]["expect"]('{"ok":false,"url":"/hello"}')
        finally:
            shutil.rmtree(root, ignore_errors=True)


if __name__ == "__main__":
    unittest.main()
