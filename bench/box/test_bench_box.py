#!/usr/bin/env python3
"""Unit tests for bench/box helpers (proc_mem, http_ab, http_report, density_ab)."""

from __future__ import annotations

import csv
import errno
import hashlib
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock

_BOX_DIR = str(Path(__file__).resolve().parent)
if _BOX_DIR not in sys.path:
    sys.path.insert(0, _BOX_DIR)

import density_ab  # noqa: E402
import http_ab  # noqa: E402
import http_report  # noqa: E402
import perf_profile  # noqa: E402
import proc_mem  # noqa: E402


class ProcMemTests(unittest.TestCase):
    def test_parsers(self) -> None:
        status = "Name:\tjam\nUid:\t1001\t1001\t1001\t1001\nVmRSS:\t12345 kB\n"
        self.assertEqual(proc_mem.parse_status_rss_kb(status), 12345)
        self.assertEqual(proc_mem.parse_status_uids(status), (1001, 1001, 1001, 1001))
        setuid_status = "Name:\tsudo\nUid:\t1001\t0\t0\t0\nVmRSS:\t100 kB\n"
        self.assertFalse(
            proc_mem._uids_all_match(proc_mem.parse_status_uids(setuid_status), 1001)
        )
        rollup = (
            "00400000-ffff p 00000000 00:00 0 [rollup]\n"
            "Rss:                12345 kB\n"
            "Pss:                 4567 kB\n"
            "Shared_Clean:        3000 kB\n"
            "Private_Dirty:       1567 kB\n"
        )
        self.assertEqual(
            proc_mem.parse_smaps_rollup(rollup),
            {"pssKb": 4567, "privateDirtyKb": 1567, "sharedCleanKb": 3000},
        )
        self.assertIsNone(proc_mem.parse_smaps_rollup("Pss: 100 kB\n"))
        self.assertIsNone(
            proc_mem.parse_smaps_rollup("Pss: 100 MB\nPrivate_Dirty: 10 kB\nShared_Clean: 10 kB\n")
        )

    def test_direct_tree_sum_and_uid_check(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            proc_dir = Path(tmp)
            for pid, ppid, uids, rss, pss, dirty, shared in (
                (100, 1, "1001\t1001\t1001\t1001", 4000, 3000, 2000, 1000),
                (101, 100, "1001\t1001\t1001\t1001", 3000, 1500, 500, 1000),
                (102, 101, "1001\t1001\t1001\t1001", 3000, 1200, 400, 800),
                (103, 100, "1001\t0\t0\t0", 5000, 5000, 5000, 0),
                (200, 1, "9999\t9999\t9999\t9999", 9999, 9999, 9999, 0),
            ):
                p = proc_dir / str(pid)
                p.mkdir()
                (p / "stat").write_text(f"{pid} (jam) S {ppid} 1 1 0 0 0\n")
                (p / "status").write_text(f"Uid:\t{uids}\nVmRSS:\t{rss} kB\n")
                (p / "smaps_rollup").write_text(
                    f"Pss: {pss} kB\nPrivate_Dirty: {dirty} kB\nShared_Clean: {shared} kB\n"
                )
            res = proc_mem.read_process_tree_direct(100, require_uid=1001, proc_dir=proc_dir)
            self.assertTrue(res["foundRoot"])
            self.assertEqual(res["processCount"], 3)
            self.assertEqual(res["rssKb"], 10000)
            self.assertEqual(res["pssKb"], 5700)
            self.assertEqual(res["privateDirtyKb"], 2900)
            self.assertEqual(res["sharedCleanKb"], 2800)
            self.assertFalse(res["smapsPermissionDenied"])

            with self.assertRaises(PermissionError):
                proc_mem.read_process_tree_direct(200, require_uid=1001, proc_dir=proc_dir)
            with self.assertRaises(PermissionError):
                proc_mem.read_process_tree_direct(103, require_uid=1001, proc_dir=proc_dir)

    def test_permission_denied_triggers_helper_fallback(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            proc_dir = Path(tmp) / "proc"
            proc_dir.mkdir()
            p = proc_dir / "100"
            p.mkdir()
            (p / "stat").write_text("100 (jam) S 1 1 1 0 0 0\n")
            (p / "status").write_text("Uid:\t1001\t1001\t1001\t1001\nVmRSS:\t4000 kB\n")
            (p / "smaps_rollup").write_text("Pss: 1000 kB\nPrivate_Dirty: 500 kB\nShared_Clean: 500 kB\n")

            helper = Path(tmp) / "jam-proc-mem"
            helper.write_text("#!/bin/sh\n")
            helper.chmod(0o755)

            orig_read = proc_mem._read_dir_file

            def fake_read(dir_fd: int, filename: str) -> str:
                if filename == "smaps_rollup":
                    raise OSError(errno.EACCES, "Permission denied")
                return orig_read(dir_fd, filename)

            helper_payload = {
                "foundRoot": True,
                "processCount": 2,
                "rssKb": 4000,
                "pssKb": 2200,
                "privateDirtyKb": 900,
                "sharedCleanKb": 1300,
                "smapsReadable": 2,
                "smapsTotal": 2,
                "smapsPermissionDenied": False,
            }
            with mock.patch.object(proc_mem, "_read_dir_file", fake_read), mock.patch(
                "proc_mem.subprocess.run"
            ) as run_mock:
                run_mock.return_value = mock.Mock(
                    returncode=0, stdout=json.dumps(helper_payload)
                )
                out = proc_mem.process_tree_memory_kb(100, helper_path=helper, proc_dir=proc_dir)
                run_mock.assert_called_once()
                self.assertEqual(out["pssKb"], 2200)
                self.assertEqual(out["privateDirtyKb"], 900)


class HttpWorkloadAndReportTests(unittest.TestCase):
    def test_js_workloads_registered_and_validated(self) -> None:
        self.assertIn("js_light", http_ab.WORKLOADS)
        self.assertIn("js_heavy", http_ab.WORKLOADS)
        light = http_ab.routes_for_workload("js_light", "a.jam")[0]
        self.assertEqual(light["path"], "/light?name=jam")
        light["expect"](json.dumps({"service": "js-light", "path": "/light", "name": "jam"}))
        with self.assertRaises(AssertionError):
            light["expect"](json.dumps({"service": "wrong", "path": "/light", "name": "jam"}))

        heavy = http_ab.routes_for_workload("js_heavy", "b.jam")[0]
        self.assertEqual(heavy["path"], "/heavy?msg=jam-bench")
        digest = hashlib.sha256(b"jam-bench").hexdigest()
        heavy["expect"](
            json.dumps(
                {
                    "service": "js-heavy",
                    "len": 9,
                    "sha256": digest,
                    "roundtrip": "jam-bench",
                }
            )
        )

    def _base_meta(self) -> dict:
        return {
            "schema": 2,
            "binaries": [
                {"name": "before", "revision": "aaaaaaaaaaaa"},
                {"name": "after", "revision": "bbbbbbbbbbbb"},
            ],
            "server": [0, 1],
            "client": [2],
            "topology": "0,0,0\n1,1,0\n2,2,0\n",
            "cpu": "Test CPU",
            "options": {"pairs": 2, "samples": 1, "workers": [1]},
            "routes": [{"id": "js_light", "connections": 32}],
        }

    def _make_row(self, name: str, block: int, rps: float, rss: float, smaps: bool) -> dict:
        row = {
            "block": block,
            "name": name,
            "route": "js_light",
            "workers": 1,
            "connections": 32,
            "mask": "0,1",
            "coldMs": 10.0,
            "responseHash": "deadbeef",
            "rssMiB": rss,
            "warmup": {"requests": 200, "status": {"200": 200}, "errors": {}, "rps": rps, "p50Ms": 1.0, "p99Ms": 2.0},
            "windows": [{"requests": 200, "status": {"200": 200}, "errors": {}, "rps": rps, "p50Ms": 1.0, "p99Ms": 2.0}],
        }
        if smaps:
            row["pssMiB"] = rss * 0.6
            row["privateDirtyMiB"] = rss * 0.3
            row["sharedCleanMiB"] = rss * 0.2
        return row

    def test_report_legacy_and_smaps_modes(self) -> None:
        meta = self._base_meta()
        legacy_rows = [
            self._make_row("before", 0, 1000.0, 20.0, False),
            self._make_row("after", 0, 1100.0, 10.0, False),
            self._make_row("after", 1, 1120.0, 10.0, False),
            self._make_row("before", 1, 1000.0, 20.0, False),
        ]
        legacy_out = http_report.reports(meta, legacy_rows)
        self.assertNotIn("End PSS MiB", legacy_out["md"])
        self.assertNotIn("pssMiBBase", legacy_out["csv"])

        smaps_rows = [
            self._make_row("before", 0, 1000.0, 20.0, True),
            self._make_row("after", 0, 1100.0, 10.0, True),
            self._make_row("after", 1, 1120.0, 10.0, True),
            self._make_row("before", 1, 1000.0, 20.0, True),
        ]
        smaps_out = http_report.reports(meta, smaps_rows)
        self.assertIn("End PSS MiB", smaps_out["md"])
        self.assertIn("Private Dirty MiB", smaps_out["md"])
        self.assertIn("Shared Clean MiB", smaps_out["md"])
        self.assertIn("pssMiBBase", smaps_out["csv"])


class DensityReportTests(unittest.TestCase):
    def test_density_marginal_math(self) -> None:
        meta = {
            "schema": 1,
            "binaries": [
                {"name": "before", "revision": "aaaaaaaaaaaa"},
                {"name": "prewarm", "revision": "bbbbbbbbbbbb"},
            ],
            "server": [0, 1],
            "client": [2],
            "topology": "0,0,0\n1,1,0\n2,2,0\n",
            "cpu": "Test CPU",
            "options": {
                "workloads": ["js_light"],
                "counts": [1, 17],
                "rounds": 1,
                "tightMemory": "2mb",
                "tightRequests": 200,
                "tightConcurrency": 8,
            },
        }
        rows = [
            {
                "kind": "density",
                "round": 0,
                "name": "before",
                "workload": "js_light",
                "count": 1,
                "coldP50Ms": 10.0,
                "coldP99Ms": 10.0,
                "coldMaxMs": 10.0,
                "warmAllMs": 10.0,
                "processCount": 3,
                "rssMiB": 20.0,
                "pssMiB": 12.0,
                "privateDirtyMiB": 6.0,
                "sharedCleanMiB": 4.0,
            },
            {
                "kind": "density",
                "round": 0,
                "name": "before",
                "workload": "js_light",
                "count": 17,
                "coldP50Ms": 30.0,
                "coldP99Ms": 45.0,
                "coldMaxMs": 45.0,
                "warmAllMs": 50.0,
                "processCount": 19,
                "rssMiB": 180.0,
                "pssMiB": 76.0,
                "privateDirtyMiB": 38.0,
                "sharedCleanMiB": 30.0,
            },
            {
                "kind": "density",
                "round": 0,
                "name": "prewarm",
                "workload": "js_light",
                "count": 1,
                "coldP50Ms": 3.0,
                "coldP99Ms": 3.0,
                "coldMaxMs": 3.0,
                "warmAllMs": 3.0,
                "processCount": 3,
                "rssMiB": 18.0,
                "pssMiB": 10.0,
                "privateDirtyMiB": 4.0,
                "sharedCleanMiB": 4.0,
            },
            {
                "kind": "density",
                "round": 0,
                "name": "prewarm",
                "workload": "js_light",
                "count": 17,
                "coldP50Ms": 6.0,
                "coldP99Ms": 9.0,
                "coldMaxMs": 9.0,
                "warmAllMs": 12.0,
                "processCount": 19,
                "rssMiB": 130.0,
                "pssMiB": 26.0,
                "privateDirtyMiB": 12.0,
                "sharedCleanMiB": 10.0,
            },
            {
                "kind": "tight_memory",
                "name": "prewarm",
                "workload": "js_light",
                "maxMemory": "2mb",
                "total": 200,
                "ok200": 200,
                "ok": True,
                "statusCounts": {"200": 200},
                "sampleErrors": [],
                "processCount": 6,
                "rssMiB": 20.0,
                "pssMiB": 12.0,
                "privateDirtyMiB": 5.0,
                "sharedCleanMiB": 5.0,
            },
        ]
        agg = density_ab.summarize(meta, rows)["density"]
        before_17 = next(r for r in agg if r["build"] == "before" and r["count"] == 17)
        prewarm_17 = next(r for r in agg if r["build"] == "prewarm" and r["count"] == 17)
        # (76 - 12) * 1024 / 16 = 4096 KiB
        self.assertAlmostEqual(before_17["marginalPssKiB"], 4096.0)
        # (26 - 10) * 1024 / 16 = 1024 KiB
        self.assertAlmostEqual(prewarm_17["marginalPssKiB"], 1024.0)
        rendered = density_ab.reports(meta, rows)
        self.assertIn("4096.0", rendered["md"])
        self.assertIn("1024.0", rendered["md"])
        self.assertIn("200/200", rendered["md"])

    def test_cold_spawn_uses_loopback_connect_and_host_header(self) -> None:
        route = http_ab.routes_for_workload("js_light", "")[0]
        seen_calls: list[tuple[int, str, str, dict[str, str] | None]] = []

        def fake_with_server(_cmd, _args, run):
            return run("http://127.0.0.1:45678", 1234, None)

        def fake_http_request(port, path, *, host="127.0.0.1", headers=None, timeout=5.0, **_kw):
            seen_calls.append((port, path, host, headers))
            return 200, {}, json.dumps({"service": "js-light", "path": "/light", "name": "jam"})

        fake_mem = {
            "foundRoot": True,
            "processCount": 4,
            "rssKb": 4096,
            "pssKb": 2048,
            "privateDirtyKb": 1024,
            "sharedCleanKb": 1024,
            "smapsReadable": 4,
            "smapsTotal": 4,
            "smapsPermissionDenied": False,
        }
        with mock.patch.object(density_ab, "with_server", fake_with_server), mock.patch.object(
            density_ab, "http_request", fake_http_request
        ), mock.patch.object(density_ab, "process_tree_memory_kb", return_value=fake_mem):
            row = density_ab._cold_spawn_sample("prewarm", "js_light", route, "a.jam", 2, "0,1")
        self.assertEqual(row["processCount"], 4)
        self.assertEqual(len(seen_calls), 2)
        for port, path, connect_host, headers in seen_calls:
            self.assertEqual(port, 45678)
            self.assertEqual(path, "/light?name=jam")
            self.assertEqual(connect_host, "127.0.0.1")
            self.assertIn(headers, ({"Host": "t0.test"}, {"Host": "t1.test"}))
        cfg = density_ab._build_tenant_config("a.jam", 2)
        self.assertEqual(cfg["max_workers"], 2)
        opts = density_ab.parse_options({"workloads": "hello,js_light,js_heavy"})
        self.assertEqual(opts["workloads"], ["hello", "js_light", "js_heavy"])
        default_opts = density_ab.parse_options({})
        self.assertEqual(default_opts["workloads"], ["js_light", "js_heavy"])


class FrameworkMicroAndBunAotTests(unittest.TestCase):
    def test_twelve_http_workloads_and_framework_routes(self) -> None:
        self.assertEqual(len(http_ab.WORKLOADS), 12)
        for fw in ("hono", "zod", "preact_ssr"):
            self.assertIn(fw, http_ab.WORKLOADS)
            self.assertIn(fw, http_ab.FRAMEWORK_WORKLOADS)

        repo_root = Path(_BOX_DIR).resolve().parents[1]
        bench_dir = repo_root / "bench"
        for fw in ("hono", "zod", "preact_ssr"):
            entry = http_ab.workload_entry_path(fw, bench_dir, repo_root)
            self.assertTrue(entry.is_file(), f"missing framework entry: {entry}")

        hono = http_ab.routes_for_workload("hono", "a.jam")[0]
        self.assertEqual(hono["path"], "/hello/jam")
        hono["expect"](json.dumps({"greeting": "hi jam"}))
        with self.assertRaises(AssertionError):
            hono["expect"](json.dumps({"greeting": "wrong"}))

        zod = http_ab.routes_for_workload("zod", "a.jam")[0]
        self.assertEqual(zod["path"], "/?name=Ada&age=36")
        zod["expect"](json.dumps({"ok": True, "user": {"name": "Ada", "age": 36, "role": "user"}}))
        with self.assertRaises(AssertionError):
            zod["expect"](json.dumps({"ok": False, "issues": 1}))

        preact = http_ab.routes_for_workload("preact_ssr", "a.jam")[0]
        self.assertEqual(preact["path"], "/?title=Edge&count=7")
        preact["expect"]('<section class="card"><h1>Edge</h1><span>7</span></section>')
        with self.assertRaises(AssertionError):
            preact["expect"]("<section>wrong</section>")

        built_entries: list[str] = []

        def fake_build(_compiler: str, entry: str, _artifact: str) -> str:
            built_entries.append(entry)
            return ""

        paired = http_ab.prepare_workloads(
            ["hello", "hono", "zod", "preact_ssr"],
            ["base", "cand"],
            {
                "benchDir": str(bench_dir),
                "repoRoot": str(repo_root),
                "outDir": str(Path(tempfile.gettempdir()) / "jam-test-out"),
                "buildSimple": fake_build,
                "ensureFrameworkDeps": lambda _sel, _root: None,
            },
        )
        self.assertEqual(len(paired), 4)
        self.assertTrue(any(e.endswith("10-hono-router/src/worker.ts") for e in built_entries))
        self.assertTrue(any(e.endswith("04-zod-validation/src/worker.ts") for e in built_entries))
        self.assertTrue(any(e.endswith("06-preact-ssr/src/worker.tsx") for e in built_entries))

    def test_bun_1_5_aot_guard_and_checksums(self) -> None:
        self.assertEqual(http_ab.BUN_PINNED_TAG, "bun-v1.5.0")
        self.assertEqual(http_ab.BUN_PINNED_VERSION, "1.5.0")
        self.assertEqual(len(http_ab.BUN_SHA256["bun-linux-x64.zip"]), 64)
        self.assertEqual(len(http_ab.BUN_SHA256["bun-darwin-aarch64.zip"]), 64)
        self.assertEqual(http_ab.validate_bun_aot_version("1.5.0"), "1.5.0")
        self.assertEqual(http_ab.validate_bun_aot_version("1.5.2\n"), "1.5.2")
        for bad in ("1.4.4", "1.3.14", "2.0.0", "unknown"):
            with self.assertRaises(ValueError):
                http_ab.validate_bun_aot_version(bad)
        self.assertEqual(
            http_ab.bun_aot_build_cmd("/home/jamrun/bin/bun", "in.ts", "out"),
            ["/home/jamrun/bin/bun", "build", "--compile", "--aot", "in.ts", "--outfile", "out"],
        )

    def test_micro_manifest_cli_and_checksum_validation(self) -> None:
        repo_root = Path(_BOX_DIR).resolve().parents[1]
        bench_dir = repo_root / "bench"
        self.assertEqual(len(http_ab.MICRO_WORKLOADS), 7)
        for m in http_ab.MICRO_WORKLOADS:
            path = http_ab.micro_entry_path(m, bench_dir)
            self.assertTrue(path.is_file(), f"missing microbenchmark: {path}")
            if m == "dynamic_js":
                self.assertEqual(path.suffix, ".js")
            else:
                self.assertEqual(path.suffix, ".ts")

        default_opts = http_ab.micro_options([])
        self.assertEqual(default_opts["micros"], list(http_ab.MICRO_WORKLOADS))
        self.assertEqual(default_opts["runs"], 5)
        self.assertEqual(default_opts["comparator"], "bun-aot")

        custom_opts = http_ab.micro_options(
            ["--micros=numeric_loop,dynamic_js", "--runs", "3", "--warmup=2", "--comparator=none"]
        )
        self.assertEqual(custom_opts["micros"], ["numeric_loop", "dynamic_js"])
        self.assertEqual(custom_opts["runs"], 3)
        self.assertEqual(custom_opts["warmup"], 2)
        self.assertEqual(custom_opts["comparator"], "none")

        with self.assertRaises(ValueError):
            http_ab.micro_options(["--comparator=bun-1.4"])
        with self.assertRaises(ValueError):
            http_ab.micro_options(["--micros=does_not_exist"])

        exp_iters, exp_sum = http_ab.EXPECTED_MICRO_CHECKSUMS["numeric_loop"]
        ok = http_ab.parse_micro_output(
            json.dumps({"micro": "numeric_loop", "iters": exp_iters, "checksum": exp_sum, "elapsedMs": 1.2}),
            "numeric_loop",
        )
        self.assertEqual(ok["checksum"], exp_sum)
        with self.assertRaises(AssertionError):
            http_ab.parse_micro_output(
                json.dumps({"micro": "numeric_loop", "iters": exp_iters, "checksum": exp_sum + 1, "elapsedMs": 1.2}),
                "numeric_loop",
            )

    def test_micro_ratio_math_and_comparator_columns(self) -> None:
        self.assertAlmostEqual(http_report.ratio(10.0, 2.5), 4.0)
        self.assertIsNone(http_report.ratio(10.0, 0.0))
        meta = {
            "schema": 1,
            "mode": "micros",
            "cpu": "Test CPU",
            "binaries": [
                {"name": "base", "revision": "111111111111"},
                {"name": "cand", "revision": "222222222222"},
            ],
            "comparator": {"name": "bun-aot", "label": "Bun 1.5.0 AOT"},
            "options": {"micros": ["numeric_loop"], "runs": 3},
        }
        rows = [
            {"name": "base", "micro": "numeric_loop", "iters": 2000, "checksum": 1770420380, "elapsedMs": 20.0},
            {"name": "base", "micro": "numeric_loop", "iters": 2000, "checksum": 1770420380, "elapsedMs": 22.0},
            {"name": "base", "micro": "numeric_loop", "iters": 2000, "checksum": 1770420380, "elapsedMs": 18.0},
            {"name": "cand", "micro": "numeric_loop", "iters": 2000, "checksum": 1770420380, "elapsedMs": 10.0},
            {"name": "cand", "micro": "numeric_loop", "iters": 2000, "checksum": 1770420380, "elapsedMs": 9.0},
            {"name": "cand", "micro": "numeric_loop", "iters": 2000, "checksum": 1770420380, "elapsedMs": 11.0},
            {"name": "bun-aot", "micro": "numeric_loop", "iters": 2000, "checksum": 1770420380, "elapsedMs": 15.0},
            {"name": "bun-aot", "micro": "numeric_loop", "iters": 2000, "checksum": 1770420380, "elapsedMs": 14.0},
            {"name": "bun-aot", "micro": "numeric_loop", "iters": 2000, "checksum": 1770420380, "elapsedMs": 16.0},
        ]
        summary = http_report.summarize_micros(meta, rows)
        self.assertEqual(len(summary), 1)
        row = summary[0]
        self.assertAlmostEqual(row["baseMs"], 20.0)
        self.assertAlmostEqual(row["candidateMs"], 10.0)
        self.assertAlmostEqual(row["comparatorMs"], 15.0)
        self.assertAlmostEqual(row["baseOverCandidateRatio"], 2.0)
        self.assertAlmostEqual(row["comparatorOverCandidateRatio"], 1.5)
        self.assertAlmostEqual(row["candidatePct"], -50.0)

        rendered = http_report.micro_reports(meta, rows)
        self.assertIn("Bun 1.5.0 AOT ms", rendered["md"])
        self.assertIn("2.00x", rendered["md"])
        self.assertIn("1.50x", rendered["md"])
        self.assertIn("baseOverCandidateRatio", rendered["csv"])

        # Mismatched checksum across arms must fail loudly.
        bad_rows = [dict(r) for r in rows]
        bad_rows[-1]["checksum"] = 999
        with self.assertRaises(ValueError):
            http_report.summarize_micros(meta, bad_rows)

    def test_compare_is_bun_1_5(self) -> None:
        bench_dir = str(Path(_BOX_DIR).resolve().parent)
        if bench_dir not in sys.path:
            sys.path.insert(0, bench_dir)
        import compare  # noqa: E402

        self.assertTrue(compare.is_bun_1_5("1.5.0"))
        self.assertTrue(compare.is_bun_1_5("1.5.3"))
        self.assertFalse(compare.is_bun_1_5("1.4.4"))
        self.assertFalse(compare.is_bun_1_5("1.3.14"))
        self.assertFalse(compare.is_bun_1_5(""))

    def test_parse_micro_output_rejects_nonfinite_and_bad_iters(self) -> None:
        exp_iters, exp_sum = http_ab.EXPECTED_MICRO_CHECKSUMS["numeric_loop"]
        for bad_elapsed in ("NaN", "Infinity", "-Infinity", "-1.0"):
            raw = (
                f'{{"micro":"numeric_loop","iters":{exp_iters},'
                f'"checksum":{exp_sum},"elapsedMs":{bad_elapsed}}}'
            )
            with self.assertRaises(ValueError):
                http_ab.parse_micro_output(raw, "numeric_loop")
        wrong_iters = json.dumps(
            {"micro": "numeric_loop", "iters": exp_iters + 1, "checksum": 0, "elapsedMs": 1.0}
        )
        with self.assertRaises(ValueError):
            http_ab.parse_micro_output(wrong_iters, "numeric_loop")

    def test_ensure_framework_deps_actionable_error_and_pnpm_invocation(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            app_dir = root / "tests" / "apps" / "10-hono-router"
            (app_dir / "src").mkdir(parents=True)
            (app_dir / "src" / "worker.ts").write_text("", encoding="utf-8")

            with mock.patch.object(http_ab.shutil, "which", return_value=None):
                with self.assertRaisesRegex(RuntimeError, "pnpm is required"):
                    http_ab.ensure_framework_deps(["hono"], root)

            calls: list[list[str]] = []

            def fake_run(cmd: list[str], **_kw) -> mock.Mock:
                calls.append(cmd)
                (app_dir / "node_modules").mkdir()
                return mock.Mock(returncode=0)

            with mock.patch.object(http_ab.shutil, "which", return_value="/usr/bin/pnpm"), mock.patch.object(
                http_ab.subprocess, "run", fake_run
            ):
                http_ab.ensure_framework_deps(["hono"], root)
            self.assertEqual(len(calls), 1)
            self.assertIn("--frozen-lockfile", calls[0])
            self.assertIn("--ignore-scripts", calls[0])
            self.assertIn("@jam-test/app-10-hono-router", calls[0])

    def test_http_report_main_dispatches_micros_mode(self) -> None:
        meta = {
            "schema": 1,
            "mode": "micros",
            "cpu": "Test CPU",
            "binaries": [
                {"name": "base", "revision": "111111111111"},
                {"name": "cand", "revision": "222222222222"},
            ],
            "options": {"micros": ["numeric_loop"], "runs": 1},
        }
        rows = [
            {"name": "base", "micro": "numeric_loop", "iters": 2000, "checksum": 1770420380, "elapsedMs": 10.0},
            {"name": "cand", "micro": "numeric_loop", "iters": 2000, "checksum": 1770420380, "elapsedMs": 5.0},
        ]
        rendered = http_report.micro_reports(meta, rows)
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp)
            (d / "metadata.json").write_text(json.dumps(meta), encoding="utf-8")
            (d / "raw.jsonl").write_text("\n".join(json.dumps(r) for r in rows) + "\n", encoding="utf-8")
            (d / "summary.csv").write_text(rendered["csv"], encoding="utf-8")
            (d / "report.md").write_text(rendered["md"], encoding="utf-8")
            self.assertEqual(http_report.main([str(d)]), 0)
            (d / "report.md").write_text("tampered\n", encoding="utf-8")
            with self.assertRaises(AssertionError):
                http_report.main([str(d)])

    def test_compare_run_micros_local_validates_golden_checksum(self) -> None:
        bench_dir = str(Path(_BOX_DIR).resolve().parent)
        if bench_dir not in sys.path:
            sys.path.insert(0, bench_dir)
        import compare  # noqa: E402

        self.assertEqual(compare.EXPECTED_MICRO_CHECKSUMS, http_ab.EXPECTED_MICRO_CHECKSUMS)

        class FakeResp:
            status = 200

            def __init__(self, payload: dict) -> None:
                self._bytes = json.dumps(payload).encode("utf-8")

            def read(self) -> bytes:
                return self._bytes

        class FakeConn:
            def __init__(self, payload: dict) -> None:
                self._payload = payload

            def request(self, _method: str, _path: str) -> None:
                pass

            def getresponse(self) -> FakeResp:
                return FakeResp(self._payload)

            def close(self) -> None:
                pass

        exp_iters, exp_sum = compare.EXPECTED_MICRO_CHECKSUMS["numeric_loop"]
        bad_payload = {"micro": "numeric_loop", "iters": exp_iters, "checksum": exp_sum + 1, "elapsedMs": 1.0}
        good_payload = {"micro": "numeric_loop", "iters": exp_iters, "checksum": exp_sum, "elapsedMs": 1.0}

        def make_fake_srv(payload: dict):
            class FakeSrv:
                def __init__(self, *_a, **_kw) -> None:
                    pass

                def __enter__(self):
                    return self

                def __exit__(self, *_a):
                    return False

                def wait_for_http(self, *_a, **_kw):
                    return 200, {}, json.dumps(payload)

            return FakeSrv

        with mock.patch.object(compare, "MICRO_WORKLOADS", ("numeric_loop",)), \
            mock.patch.object(compare, "BUN_BIN", ""), \
            mock.patch.object(compare.subprocess, "check_call") as cc_mock, \
            mock.patch.object(compare, "ManagedProcess", make_fake_srv(good_payload)), \
            mock.patch.object(compare.http.client, "HTTPConnection", lambda *_a, **_kw: FakeConn(good_payload)):
            res = compare.run_micros_local(runs=1)
            self.assertEqual(res["numeric_loop"]["checksum"], exp_sum)
            self.assertIn("timeout", cc_mock.call_args.kwargs)

        with mock.patch.object(compare, "MICRO_WORKLOADS", ("numeric_loop",)), \
            mock.patch.object(compare, "BUN_BIN", ""), \
            mock.patch.object(compare.subprocess, "check_call"), \
            mock.patch.object(compare, "ManagedProcess", make_fake_srv(bad_payload)):
            err_res = compare.run_micros_local(runs=1)
            self.assertIn("error", err_res["numeric_loop"])
            self.assertIn("checksum mismatch", err_res["numeric_loop"]["error"])

    def test_measure_micro_bun_aot_timeout_and_cleanup(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            out_dir = Path(tmp)
            holder: dict = {}
            orig_popen = http_ab.subprocess.Popen

            def fake_popen(cmd: list[str], **kw):
                # Silent hanging child that ignores stdout until killed.
                proc = orig_popen(
                    [sys.executable, "-c", "import time; time.sleep(30)"],
                    stdin=kw.get("stdin"),
                    stdout=kw.get("stdout"),
                    stderr=kw.get("stderr"),
                    env=kw.get("env"),
                )
                holder["proc"] = proc
                return proc

            with mock.patch.object(http_ab.subprocess, "run", return_value=mock.Mock(returncode=0)), \
                mock.patch.object(http_ab.subprocess, "Popen", fake_popen):
                with self.assertRaises(TimeoutError):
                    http_ab._measure_micro_bun_aot(
                        "bun",
                        "bun-aot",
                        "numeric_loop",
                        "/tmp/fake.ts",
                        out_dir,
                        {"warmup": 0, "runs": 1},
                        "0",
                        startup_timeout_sec=0.3,
                        spawn_prefix=[],
                    )
            proc = holder["proc"]
            self.assertIsNotNone(proc.poll())
            self.assertTrue(proc.stdout.closed)
            self.assertTrue(proc.stderr.closed)

    def test_holdout_manifest_suites_and_checksums(self) -> None:
        bench_dir_path = Path(_BOX_DIR).resolve().parent
        bench_dir_str = str(bench_dir_path)
        if bench_dir_str not in sys.path:
            sys.path.insert(0, bench_dir_str)
        import compare  # noqa: E402

        self.assertEqual(len(http_ab.HOLDOUT_WORKLOADS), 5)
        self.assertEqual(http_ab.HOLDOUT_WORKLOADS, compare.HOLDOUT_WORKLOADS)
        self.assertEqual(http_ab.EXPECTED_HOLDOUT_CHECKSUMS, compare.EXPECTED_HOLDOUT_CHECKSUMS)
        for name in http_ab.HOLDOUT_WORKLOADS:
            path = http_ab.micro_entry_path(name, bench_dir_path)
            self.assertTrue(path.is_file(), f"missing holdout benchmark: {path}")
            self.assertEqual(path.parent.name, "holdout")
            self.assertEqual(compare.micro_path(name), str(path))
            exp_iters, exp_sum = http_ab.EXPECTED_HOLDOUT_CHECKSUMS[name]
            ok = http_ab.parse_micro_output(
                json.dumps({"micro": name, "iters": exp_iters, "checksum": exp_sum, "elapsedMs": 0.5}),
                name,
            )
            self.assertEqual(ok["checksum"], exp_sum)
            with self.assertRaises(AssertionError):
                http_ab.parse_micro_output(
                    json.dumps(
                        {"micro": name, "iters": exp_iters, "checksum": exp_sum + 1, "elapsedMs": 0.5}
                    ),
                    name,
                )

        core_opts = http_ab.micro_options(["--suite=core"])
        self.assertEqual(core_opts["suite"], "core")
        self.assertEqual(core_opts["micros"], list(http_ab.MICRO_WORKLOADS))

        holdout_opts = http_ab.micro_options(["--suite", "holdout"])
        self.assertEqual(holdout_opts["suite"], "holdout")
        self.assertEqual(holdout_opts["micros"], list(http_ab.HOLDOUT_WORKLOADS))

        all_opts = http_ab.micro_options(["--suite=all"])
        self.assertEqual(all_opts["suite"], "all")
        self.assertEqual(
            all_opts["micros"],
            list(http_ab.all_micro_workloads()),
        )
        self.assertEqual(len(all_opts["micros"]), 20)

        single_holdout = http_ab.micro_options(["--micros=ast_eval"])
        self.assertEqual(single_holdout["micros"], ["ast_eval"])

        with self.assertRaises(ValueError):
            http_ab.micro_options(["--suite=bogus"])

        self.assertEqual(compare._workloads_for_suite("core"), compare.MICRO_WORKLOADS)
        self.assertEqual(compare._workloads_for_suite("holdout"), compare.HOLDOUT_WORKLOADS)
        self.assertEqual(compare._workloads_for_suite("extended"), compare.EXTENDED_WORKLOADS)
        self.assertEqual(compare._workloads_for_suite("realworld"), compare.REALWORLD_WORKLOADS)
        self.assertEqual(
            compare._workloads_for_suite("all"),
            compare.MICRO_WORKLOADS
            + compare.HOLDOUT_WORKLOADS
            + compare.EXTENDED_WORKLOADS
            + compare.REALWORLD_WORKLOADS,
        )
        with self.assertRaises(ValueError):
            compare._workloads_for_suite("bogus")

    def test_compare_main_holdout_and_suite_flags(self) -> None:
        bench_dir = str(Path(_BOX_DIR).resolve().parent)
        if bench_dir not in sys.path:
            sys.path.insert(0, bench_dir)
        import compare  # noqa: E402

        with mock.patch.object(compare.os.path, "exists", return_value=True), \
            mock.patch.object(compare, "collect_metadata", return_value={}), \
            mock.patch.object(compare, "run_micros_local", return_value={}) as rm_mock:
            with mock.patch.object(sys, "argv", ["compare.py", "--holdout", "--no-write"]):
                self.assertEqual(compare.main(), 0)
            rm_mock.assert_called_with(runs=3, suite="holdout")

            with mock.patch.object(sys, "argv", ["compare.py", "--micros", "--suite", "all", "--micro-runs", "2", "--no-write"]):
                self.assertEqual(compare.main(), 0)
            rm_mock.assert_called_with(runs=2, suite="all")

            with mock.patch.object(sys, "argv", ["compare.py", "--suite", "holdout", "--no-write"]):
                self.assertEqual(compare.main(), 0)
            rm_mock.assert_called_with(runs=3, suite="holdout")

            with mock.patch.object(sys, "argv", ["compare.py", "--holdout", "--suite", "core", "--no-write"]):
                with self.assertRaises(SystemExit):
                    compare.main()

    def test_micro_geomean_summary_row(self) -> None:
        self.assertIsNone(http_report.geomean([]))
        self.assertIsNone(http_report.geomean([None, 0.0, -2.0]))
        self.assertAlmostEqual(http_report.geomean([1.0, 4.0]), 2.0)
        self.assertAlmostEqual(http_report.geomean([1.0, 4.0, None, 0.0]), 2.0)

        meta = {
            "schema": 1,
            "mode": "micros",
            "cpu": "Test CPU",
            "binaries": [
                {"name": "base", "revision": "111111111111"},
                {"name": "cand", "revision": "222222222222"},
            ],
            "comparator": {"name": "bun-aot", "label": "Bun 1.5.0 AOT"},
            "options": {"micros": ["ast_eval", "raytrace_vec"], "runs": 1},
        }
        rows = [
            # ast_eval: base/cand = 4.0x, base/comp = 2.0x, comp/cand = 2.0x
            {"name": "base", "micro": "ast_eval", "iters": 150, "checksum": 1, "elapsedMs": 8.0},
            {"name": "cand", "micro": "ast_eval", "iters": 150, "checksum": 1, "elapsedMs": 2.0},
            {"name": "bun-aot", "micro": "ast_eval", "iters": 150, "checksum": 1, "elapsedMs": 4.0},
            # raytrace_vec: base/cand = 1.0x, base/comp = 2.0x, comp/cand = 0.5x
            {"name": "base", "micro": "raytrace_vec", "iters": 60, "checksum": 2, "elapsedMs": 4.0},
            {"name": "cand", "micro": "raytrace_vec", "iters": 60, "checksum": 2, "elapsedMs": 4.0},
            {"name": "bun-aot", "micro": "raytrace_vec", "iters": 60, "checksum": 2, "elapsedMs": 2.0},
        ]
        summary = http_report.summarize_micros(meta, rows)
        geo = http_report.micro_geomean_ratios(summary)
        # geomean(4.0, 1.0) = 2.0, geomean(2.0, 2.0) = 2.0, geomean(2.0, 0.5) = 1.0
        self.assertAlmostEqual(geo["baseOverCandidateRatio"], 2.0)
        self.assertAlmostEqual(geo["baseOverComparatorRatio"], 2.0)
        self.assertAlmostEqual(geo["comparatorOverCandidateRatio"], 1.0)

        rendered = http_report.micro_reports(meta, rows)
        self.assertIn("| **Geomean** | — | — | — | — | — | 2.00x | — | 2.00x | 1.00x |", rendered["md"])

    def test_extended_and_realworld_manifests_and_checksums(self) -> None:
        bench_dir_path = Path(_BOX_DIR).resolve().parent
        repo_root = bench_dir_path.parent
        bench_dir_str = str(bench_dir_path)
        if bench_dir_str not in sys.path:
            sys.path.insert(0, bench_dir_str)
        import compare  # noqa: E402

        self.assertEqual(len(http_ab.EXTENDED_WORKLOADS), 5)
        self.assertEqual(len(http_ab.REALWORLD_WORKLOADS), 3)
        self.assertEqual(http_ab.EXTENDED_WORKLOADS, compare.EXTENDED_WORKLOADS)
        self.assertEqual(http_ab.REALWORLD_WORKLOADS, compare.REALWORLD_WORKLOADS)
        self.assertEqual(http_ab.EXPECTED_EXTENDED_CHECKSUMS, compare.EXPECTED_EXTENDED_CHECKSUMS)
        self.assertEqual(http_ab.EXPECTED_REALWORLD_CHECKSUMS, compare.EXPECTED_REALWORLD_CHECKSUMS)

        for name in http_ab.EXTENDED_WORKLOADS:
            path = http_ab.micro_entry_path(name, bench_dir_path, repo_root)
            self.assertTrue(path.is_file(), f"missing extended benchmark: {path}")
            self.assertEqual(path.parent.name, "extended")
            self.assertEqual(compare.micro_path(name), str(path))
            exp_iters, exp_sum = http_ab.EXPECTED_EXTENDED_CHECKSUMS[name]
            ok = http_ab.parse_micro_output(
                json.dumps({"micro": name, "iters": exp_iters, "checksum": exp_sum, "elapsedMs": 0.4}),
                name,
            )
            self.assertEqual(ok["checksum"], exp_sum)
            with self.assertRaises(AssertionError):
                http_ab.parse_micro_output(
                    json.dumps({"micro": name, "iters": exp_iters, "checksum": exp_sum + 1, "elapsedMs": 0.4}),
                    name,
                )

        for name in http_ab.REALWORLD_WORKLOADS:
            path = http_ab.micro_entry_path(name, bench_dir_path, repo_root)
            self.assertTrue(path.is_file(), f"missing realworld benchmark: {path}")
            self.assertEqual(compare.micro_path(name), str(path))
            exp_iters, exp_sum = http_ab.EXPECTED_REALWORLD_CHECKSUMS[name]
            ok = http_ab.parse_micro_output(
                json.dumps({"micro": name, "iters": exp_iters, "checksum": exp_sum, "elapsedMs": 0.9}),
                name,
            )
            self.assertEqual(ok["checksum"], exp_sum)
            with self.assertRaises(AssertionError):
                http_ab.parse_micro_output(
                    json.dumps({"micro": name, "iters": exp_iters, "checksum": exp_sum + 1, "elapsedMs": 0.9}),
                    name,
                )

        ext_opts = http_ab.micro_options(["--suite=extended"])
        self.assertEqual(ext_opts["micros"], list(http_ab.EXTENDED_WORKLOADS))
        rw_opts = http_ab.micro_options(["--suite", "realworld"])
        self.assertEqual(rw_opts["micros"], list(http_ab.REALWORLD_WORKLOADS))

    def test_compare_filter_resilient_errors_and_bun_cache_key(self) -> None:
        bench_dir = str(Path(_BOX_DIR).resolve().parent)
        if bench_dir not in sys.path:
            sys.path.insert(0, bench_dir)
        import compare  # noqa: E402

        # 1. CLI forwarding for --suite extended/realworld, --filter, --no-bun-cache
        with mock.patch.object(compare.os.path, "exists", return_value=True), \
            mock.patch.object(compare, "collect_metadata", return_value={}), \
            mock.patch.object(compare, "run_micros_local", return_value={}) as rm_mock:
            with mock.patch.object(
                sys,
                "argv",
                ["compare.py", "--suite", "extended", "--filter", "binary", "--no-bun-cache", "--no-write"],
            ):
                self.assertEqual(compare.main(), 0)
            rm_mock.assert_called_with(
                runs=3, suite="extended", filter_substr="binary", use_bun_cache=False
            )

        # 2. Resilient error handling: first workload fails build, second completes cleanly
        exp_iters, exp_sum = compare.EXPECTED_MICRO_CHECKSUMS["object_shape"]
        good_payload = {"micro": "object_shape", "iters": exp_iters, "checksum": exp_sum, "elapsedMs": 1.25}

        def fake_check_call(cmd, **_kw):
            if any("numeric_loop" in str(x) for x in cmd):
                raise compare.subprocess.CalledProcessError(1, cmd)
            out_idx = cmd.index("-o") + 1
            Path(cmd[out_idx]).write_bytes(b"x" * 2048)

        class FakeResp:
            status = 200

            def read(self) -> bytes:
                return json.dumps(good_payload).encode("utf-8")

        class FakeConn:
            def request(self, _m: str, _p: str) -> None:
                pass

            def getresponse(self) -> FakeResp:
                return FakeResp()

            def close(self) -> None:
                pass

        class FakeSrv:
            def __init__(self, *_a, **_kw) -> None:
                pass

            def __enter__(self):
                return self

            def __exit__(self, *_a):
                return False

            def wait_for_http(self, *_a, **_kw):
                return 200, {}, json.dumps(good_payload)

        with mock.patch.object(compare, "MICRO_WORKLOADS", ("numeric_loop", "object_shape")), \
            mock.patch.object(compare, "BUN_BIN", ""), \
            mock.patch.object(compare.subprocess, "check_call", fake_check_call), \
            mock.patch.object(compare, "ManagedProcess", FakeSrv), \
            mock.patch.object(compare.http.client, "HTTPConnection", lambda *_a, **_kw: FakeConn()):
            res = compare.run_micros_local(runs=1, suite="core")
            self.assertIn("error", res["numeric_loop"])
            self.assertNotIn("error", res["object_shape"])
            self.assertEqual(res["object_shape"]["checksum"], exp_sum)
            self.assertAlmostEqual(res["object_shape"]["jam_kb"], 2.0)
            self.assertIsNotNone(res["object_shape"]["compile_ms"])

            filtered = compare.run_micros_local(runs=1, suite="core", filter_substr="object")
            self.assertEqual(list(filtered.keys()), ["object_shape"])

        # 3. Bun AOT binary cache key invalidation & cache hit
        with tempfile.TemporaryDirectory() as tmp:
            entry = Path(tmp) / "w.ts"
            lock = Path(tmp) / "pnpm-lock.yaml"
            entry.write_text("export default { fetch: () => new Response('1') };\n", encoding="utf-8")
            lock.write_text("lockfileVersion: '9.0'\n", encoding="utf-8")

            k1 = compare.bun_aot_cache_key("1.5.0", str(entry), str(lock))
            k2 = compare.bun_aot_cache_key("1.5.0", str(entry), str(lock))
            self.assertEqual(k1, k2)
            self.assertEqual(len(k1), 64)
            self.assertNotEqual(k1, compare.bun_aot_cache_key("1.5.1", str(entry), str(lock)))

            entry.write_text("export default { fetch: () => new Response('2') };\n", encoding="utf-8")
            k3 = compare.bun_aot_cache_key("1.5.0", str(entry), str(lock))
            self.assertNotEqual(k1, k3)

            lock.write_text("lockfileVersion: '9.1'\n", encoding="utf-8")
            k4 = compare.bun_aot_cache_key("1.5.0", str(entry), str(lock))
            self.assertNotEqual(k3, k4)

            cache_dir = Path(tmp) / "cache"
            build_calls: list[list[str]] = []

            def fake_bun_build(cmd, **_kw):
                build_calls.append(cmd)
                out_idx = cmd.index("--outfile") + 1
                p = Path(cmd[out_idx])
                p.write_bytes(b"#!/bin/sh\n")
                p.chmod(0o755)

            with mock.patch.object(compare, "BUN_AOT_CACHE_DIR", str(cache_dir)), \
                mock.patch.object(compare, "ROOT", tmp), \
                mock.patch.object(compare, "BUN_BIN", "/fake/bun"), \
                mock.patch.object(compare.subprocess, "check_call", fake_bun_build):
                bin1, hit1 = compare._get_or_build_bun_aot_binary("w", str(entry), "1.5.0", tmp, use_bun_cache=True)
                self.assertFalse(hit1)
                self.assertEqual(Path(bin1).name, "bun_bin")
                self.assertEqual(len(build_calls), 1)
                bin2, hit2 = compare._get_or_build_bun_aot_binary("w", str(entry), "1.5.0", tmp, use_bun_cache=True)
                self.assertTrue(hit2)
                self.assertEqual(bin1, bin2)
                self.assertEqual(len(build_calls), 1)
                _bin3, hit3 = compare._get_or_build_bun_aot_binary("w", str(entry), "1.5.0", tmp, use_bun_cache=False)
                self.assertFalse(hit3)
                self.assertEqual(len(build_calls), 2)

    def test_http_ab_comparator_options_wrappers_and_report(self) -> None:
        default_opts = http_ab.options([], 6)
        self.assertEqual(default_opts["comparator"], "none")
        comp_opts = http_ab.options(["--comparator=bun-aot", "--workloads=hono,zod,preact_ssr,hello"], 6)
        self.assertEqual(comp_opts["comparator"], "bun-aot")
        self.assertEqual(comp_opts["workloads"], ["hono", "zod", "preact_ssr", "hello"])
        with self.assertRaises(ValueError):
            http_ab.options(["--comparator=bun-1.4"], 6)

        hello_wrap = http_ab._bun_http_wrapper_source("hello", "/src/bench/hello.ts")
        self.assertIn("req.url.indexOf", hello_wrap)
        hono_wrap = http_ab._bun_http_wrapper_source("hono", "/src/tests/apps/10-hono-router/src/worker.ts")
        self.assertIn("fetch: (req: Request) => worker.fetch(req)", hono_wrap)
        self.assertEqual(
            http_ab.bun_aot_build_cmd("bun", "in.ts", "out", extra_flags=("--jsx-runtime", "classic")),
            ["bun", "build", "--compile", "--aot", "--jsx-runtime", "classic", "in.ts", "--outfile", "out"],
        )

        meta = {
            "schema": 2,
            "binaries": [
                {"name": "base", "revision": "aaaaaaaaaaaa"},
                {"name": "cand", "revision": "bbbbbbbbbbbb"},
            ],
            "comparator": {"name": "bun-aot", "label": "Bun 1.5.0 AOT"},
            "server": [0, 1],
            "client": [2],
            "topology": "0,0,0\n1,1,0\n2,2,0\n",
            "cpu": "Test CPU",
            "options": {"pairs": 2, "samples": 1, "workers": [1]},
            "routes": [{"id": "hono", "connections": 32}],
        }

        def mk_row(name: str, block: int, rps: float, resp_hash: str = "abc123") -> dict:
            return {
                "block": block,
                "name": name,
                "route": "hono",
                "workers": 1,
                "connections": 32,
                "mask": "0,1",
                "coldMs": 5.0,
                "responseHash": resp_hash,
                "rssMiB": 12.0,
                "warmup": {"requests": 200, "status": {"200": 200}, "errors": {}, "rps": rps, "p50Ms": 0.5, "p99Ms": 1.0},
                "windows": [{"requests": 200, "status": {"200": 200}, "errors": {}, "rps": rps, "p50Ms": 0.5, "p99Ms": 1.0}],
            }

        rows = [
            mk_row("base", 0, 10000.0),
            mk_row("cand", 0, 15000.0),
            mk_row("bun-aot", 0, 30000.0),
            mk_row("cand", 1, 15000.0),
            mk_row("base", 1, 10000.0),
            mk_row("bun-aot", 1, 30000.0),
        ]
        summary = http_report.summarize(meta, rows)
        self.assertEqual(len(summary), 1)
        self.assertAlmostEqual(summary[0]["comparatorRps"], 30000.0)
        self.assertAlmostEqual(summary[0]["candOverBaseRatio"], 1.5)
        self.assertAlmostEqual(summary[0]["candOverCompRatio"], 0.5)

        out = http_report.reports(meta, rows)
        self.assertIn("Bun 1.5.0 AOT req/s | Cand/Base | Cand/Bun", out["md"])
        self.assertIn("30000 | 1.50x | 0.50x", out["md"])
        self.assertIn("comparatorRps", out["csv"])

        # Mismatched comparator response hash must fail loudly.
        bad_rows = [dict(r) for r in rows]
        bad_rows[2]["responseHash"] = "different"
        with self.assertRaisesRegex(ValueError, "comparator response mismatch"):
            http_report.summarize(meta, bad_rows)

        # Build name colliding with comparator name must be rejected.
        with self.assertRaisesRegex(ValueError, "cannot collide"):
            http_ab._validate_comparator_build_names(("base", "bun-aot"), {"name": "bun-aot"})
        with self.assertRaisesRegex(ValueError, "cannot collide"):
            http_ab._validate_comparator_build_names(("bun-aot", "cand"), {"name": "bun-aot"})
        http_ab._validate_comparator_build_names(("base", "bun-aot"), None)

        bad_meta = dict(meta)
        bad_meta["binaries"] = [
            {"name": "bun-aot", "revision": "aaaaaaaaaaaa"},
            {"name": "cand", "revision": "bbbbbbbbbbbb"},
        ]
        with self.assertRaisesRegex(ValueError, "cannot collide"):
            http_report.summarize(bad_meta, rows)

        # Multi-worker Bun reusePort wrapper, cluster spawn count, and block rotation.
        rp_wrap = http_ab._bun_http_wrapper_source("hono", "/src/worker.ts", reuse_port=True)
        self.assertIn("reusePort", rp_wrap)
        self.assertIn("BUN_REUSE_PORT", rp_wrap)

        bins = [{"name": "base"}, {"name": "cand"}]
        comp = {"name": "bun-aot"}
        sched = [
            [x[1]["name"] for x in http_ab._block_arm_schedule(bins, comp, blk)]
            for blk in range(6)
        ]
        self.assertEqual(
            sched,
            [
                ["base", "cand", "bun-aot"],
                ["bun-aot", "cand", "base"],
                ["base", "bun-aot", "cand"],
                ["cand", "base", "bun-aot"],
                ["bun-aot", "base", "cand"],
                ["cand", "bun-aot", "base"],
            ],
        )

        # Multi-worker _measure_http_bun_aot passes BUN_REUSE_PORT=1 and spawns `workers` procs.
        cluster_calls: list[tuple[int, str]] = []

        def fake_cluster(cmd, env, workers, run, **_kw):
            cluster_calls.append((workers, env.get("BUN_REUSE_PORT", "")))
            pids = [1000 + i for i in range(workers)]
            return run("http://127.0.0.1:45678", pids, http_ab.threading.Event())

        fake_win = {"requests": 200, "status": {"200": 200}, "errors": {}, "rps": 25000.0, "p50Ms": 0.4, "p99Ms": 0.9}
        fake_mem = {
            "foundRoot": True,
            "processCount": 1,
            "rssKb": 4096,
            "pssKb": 2048,
            "privateDirtyKb": 1024,
            "sharedCleanKb": 1024,
        }
        route = {
            "id": "hono",
            "path": "/hello/jam",
            "connections": 32,
            "expect": lambda b: b,
            "bunBinary": "/tmp/hono-bun-bin",
        }
        meta_6w = {
            "server": [0, 1, 2],
            "options": {"connections": 32, "samples": 1, "warmupMs": 100, "durationMs": 100},
        }
        with mock.patch.object(http_ab, "_with_bun_cluster", fake_cluster), \
            mock.patch.object(http_ab, "_http_get_no_redirect", return_value=(200, '{"greeting":"hi jam"}')), \
            mock.patch.object(http_ab, "_load", return_value=fake_win), \
            mock.patch.object(http_ab, "process_tree_memory_kb", return_value=fake_mem):
            row_3w = http_ab._measure_http_bun_aot(comp, route, 3, meta_6w, spawn_prefix=[])
            row_1w = http_ab._measure_http_bun_aot(comp, route, 1, meta_6w, spawn_prefix=[])
        self.assertEqual(cluster_calls, [(3, "1"), (1, "0")])
        self.assertEqual(row_3w["processCount"], 3)
        self.assertAlmostEqual(row_3w["rssMiB"], 12.0)
        self.assertAlmostEqual(row_3w["pssMiB"], 6.0)
        self.assertEqual(row_1w["processCount"], 1)
        self.assertAlmostEqual(row_1w["rssMiB"], 4.0)

        # _BenchmarkAborted propagates out of _with_bun_cluster when aborted mid-run.
        orig_popen = http_ab.subprocess.Popen
        with mock.patch.object(
            http_ab.subprocess,
            "Popen",
            lambda cmd, **kw: orig_popen(
                [sys.executable, "-c", 'print("bun listening on http://127.0.0.1:45679", flush=True); import time; time.sleep(30)'],
                stdin=kw.get("stdin"),
                stdout=kw.get("stdout"),
                stderr=kw.get("stderr"),
                env=kw.get("env"),
            ),
        ):
            def abort_during_run(_addr, _pids, abort_ev):
                abort_ev.set()
                return "ignored"

            with self.assertRaises(http_ab._BenchmarkAborted):
                http_ab._with_bun_cluster(
                    ["fake"], {}, 1, abort_during_run, label="abort-test", startup_timeout_sec=5.0
                )

    def test_micro_report_handles_error_rows_gracefully(self) -> None:
        meta = {
            "schema": 1,
            "mode": "micros",
            "cpu": "Test CPU",
            "binaries": [
                {"name": "base", "revision": "111111111111"},
                {"name": "cand", "revision": "222222222222"},
            ],
            "comparator": {"name": "bun-aot", "label": "Bun 1.5.0 AOT"},
            "options": {"micros": ["async_pipeline", "rw_zod"], "runs": 1},
        }
        rows = [
            {"name": "base", "micro": "async_pipeline", "iters": 300, "checksum": 996407231, "elapsedMs": 8.0},
            {"name": "cand", "micro": "async_pipeline", "iters": 300, "checksum": 996407231, "elapsedMs": 4.0},
            {"name": "bun-aot", "micro": "async_pipeline", "iters": 300, "checksum": 996407231, "elapsedMs": 2.0},
            {"name": "base", "micro": "rw_zod", "error": 'HTTP 507, "memory limit", exceeded'},
            {"name": "cand", "micro": "rw_zod", "iters": 100, "checksum": 990973331, "elapsedMs": 5.0},
            {"name": "bun-aot", "micro": "rw_zod", "iters": 100, "checksum": 990973331, "elapsedMs": 1.0},
        ]
        rendered = http_report.micro_reports(meta, rows)
        self.assertIn("| rw_zod | 100 | 990973331 | ERR | 5.000 |", rendered["md"])
        self.assertIn("## Errors", rendered["md"])
        self.assertIn('HTTP 507, "memory limit", exceeded', rendered["md"])
        self.assertIn("| **Geomean** |", rendered["md"])

        # CSV escaping via csv.writer preserves exact column counts even with commas & quotes.
        parsed_csv = list(csv.reader(io.StringIO(rendered["csv"])))
        self.assertEqual(len(parsed_csv), 3)
        header, row_ok, row_err = parsed_csv
        self.assertEqual(len(row_ok), len(header))
        self.assertEqual(len(row_err), len(header))
        err_col = header.index("baseError")
        self.assertEqual(row_err[err_col], 'HTTP 507, "memory limit", exceeded')

        # Build name colliding with comparator name must fail in summarize_micros too.
        bad_micro_meta = dict(meta)
        bad_micro_meta["binaries"] = [
            {"name": "base", "revision": "111111111111"},
            {"name": "bun-aot", "revision": "222222222222"},
        ]
        with self.assertRaisesRegex(ValueError, "cannot collide"):
            http_report.summarize_micros(bad_micro_meta, rows)

    def test_ensure_framework_deps_bun_fallback_and_realworld(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            app_dir = root / "tests" / "apps" / "08-markdown-yaml"
            (app_dir / "src").mkdir(parents=True)
            (app_dir / "src" / "bench_cpu.ts").write_text("", encoding="utf-8")

            calls: list[list[str]] = []

            def fake_which(name: str):
                return "/home/jamrun/bin/bun" if name == "bun" else None

            def fake_run(cmd: list[str], **_kw):
                calls.append(cmd)
                (app_dir / "node_modules").mkdir()
                return mock.Mock(returncode=0)

            with mock.patch.object(http_ab.shutil, "which", fake_which), \
                mock.patch.object(http_ab.subprocess, "run", fake_run):
                http_ab.ensure_framework_deps(["rw_markdown_yaml"], root)
            self.assertEqual(len(calls), 1)
            self.assertEqual(
                calls[0],
                ["/home/jamrun/bin/bun", "install", "--cwd", str(app_dir), "--ignore-scripts", "--no-save"],
            )

    def test_calibrated_iters_table_clamps_and_cli_parsing(self) -> None:
        import re

        bench_dir_path = Path(_BOX_DIR).resolve().parent
        repo_root = bench_dir_path.parent
        if str(bench_dir_path) not in sys.path:
            sys.path.insert(0, str(bench_dir_path))
        import compare  # noqa: E402

        self.assertEqual(http_ab.CALIBRATED_ITERS, compare.CALIBRATED_ITERS)
        all_names = http_ab.all_micro_workloads()
        self.assertEqual(len(all_names), 20)
        self.assertEqual(set(http_ab.CALIBRATED_ITERS.keys()), set(all_names))

        for name in all_names:
            cal = http_ab.calibrated_iters_for(name)
            self.assertEqual(cal, compare.calibrated_iters_for(name))
            def_iters, _ = compare._expected_micro_entry(name)
            self.assertGreater(cal, def_iters, f"{name} calibrated iters must exceed default")
            self.assertEqual(http_ab._micro_request_path(name, "default"), "/run")
            self.assertEqual(http_ab._micro_request_path(name, "calibrated"), f"/?iters={cal}")
            self.assertEqual(compare._micro_request_path(name, "default"), "/run")
            self.assertEqual(compare._micro_request_path(name, "calibrated"), f"/?iters={cal}")

            # Verify every workload's parseIters upper clamp allows calibrated iters.
            src = http_ab.micro_entry_path(name, bench_dir_path, repo_root).read_text(encoding="utf-8")
            m = re.search(r"Math\.min\(Math\.floor\(n\),\s*([0-9_]+)\)", src)
            self.assertIsNotNone(m, f"{name} missing parseIters upper clamp")
            clamp = int(m.group(1).replace("_", ""))
            self.assertGreaterEqual(
                clamp, cal, f"{name} parseIters clamp {clamp} truncates calibrated {cal}"
            )

        with self.assertRaises(KeyError):
            http_ab.calibrated_iters_for("nonexistent_micro")
        with self.assertRaises(KeyError):
            compare.calibrated_iters_for("nonexistent_micro")

        self.assertEqual(http_ab.micro_options([])["itersMode"], "default")
        self.assertEqual(http_ab.micro_options(["--iters-mode", "calibrated"])["itersMode"], "calibrated")
        self.assertEqual(http_ab.micro_options(["--iters-mode=both"])["itersMode"], "both")
        with self.assertRaises(ValueError):
            http_ab.micro_options(["--iters-mode=bogus"])

        # Strict expected_iters validation in parse_micro_output.
        cal_nl = http_ab.calibrated_iters_for("numeric_loop")
        ok = http_ab.parse_micro_output(
            json.dumps({"micro": "numeric_loop", "iters": cal_nl, "checksum": 939606859, "elapsedMs": 6.8}),
            "numeric_loop",
            expected_iters=cal_nl,
        )
        self.assertEqual(ok["iters"], cal_nl)
        with self.assertRaises(ValueError):
            http_ab.parse_micro_output(
                json.dumps({"micro": "numeric_loop", "iters": cal_nl - 1, "checksum": 1, "elapsedMs": 6.8}),
                "numeric_loop",
                expected_iters=cal_nl,
            )

        # compare.main forwards --iters-mode calibrated / both and keeps default unchanged.
        with mock.patch.object(compare.os.path, "exists", return_value=True), \
            mock.patch.object(compare, "collect_metadata", return_value={}), \
            mock.patch.object(compare, "run_micros_local", return_value={}) as rm_mock:
            with mock.patch.object(
                sys, "argv", ["compare.py", "--micros", "--iters-mode", "calibrated", "--no-write"]
            ):
                self.assertEqual(compare.main(), 0)
            rm_mock.assert_called_with(runs=3, suite="core", iters_mode="calibrated")

            with mock.patch.object(
                sys, "argv", ["compare.py", "--micros", "--suite", "all", "--iters-mode", "both", "--no-write"]
            ):
                self.assertEqual(compare.main(), 0)
            rm_mock.assert_called_with(runs=3, suite="all", iters_mode="both")

    def test_compare_calibrated_and_both_modes_with_checksum_crosscheck(self) -> None:
        bench_dir = str(Path(_BOX_DIR).resolve().parent)
        if bench_dir not in sys.path:
            sys.path.insert(0, bench_dir)
        import compare  # noqa: E402

        cal_nl = compare.calibrated_iters_for("numeric_loop")
        def_nl, def_sum = compare.EXPECTED_MICRO_CHECKSUMS["numeric_loop"]
        seen_paths: list[str] = []

        def make_fake_srv(jam_payload: dict, bun_payload: dict):
            class FakeSrv:
                def __init__(self, cmd, **_kw) -> None:
                    self._is_bun = any("bun_bin" in str(x) for x in cmd)

                def __enter__(self):
                    return self

                def __exit__(self, *_a):
                    return False

                def wait_for_http(self, _port, path, **_kw):
                    seen_paths.append(path)
                    payload = bun_payload if self._is_bun else jam_payload
                    return 200, {}, json.dumps(payload)

            return FakeSrv

        class FakeResp:
            status = 200

            def __init__(self, payload: dict) -> None:
                self._payload = payload

            def read(self) -> bytes:
                return json.dumps(self._payload).encode("utf-8")

        def make_fake_conn(jam_payload: dict, bun_payload: dict):
            state = {"n": 0}

            class FakeConn:
                def __init__(self, *_a, **_kw) -> None:
                    state["n"] += 1
                    self._is_bun = state["n"] % 2 == 0

                def request(self, _m: str, path: str) -> None:
                    seen_paths.append(path)

                def getresponse(self) -> FakeResp:
                    return FakeResp(bun_payload if self._is_bun else jam_payload)

                def close(self) -> None:
                    pass

            return FakeConn

        jam_cal = {"micro": "numeric_loop", "iters": cal_nl, "checksum": 939606859, "elapsedMs": 14.0}
        bun_cal_ok = {"micro": "numeric_loop", "iters": cal_nl, "checksum": 939606859, "elapsedMs": 7.0}
        bun_cal_bad = {"micro": "numeric_loop", "iters": cal_nl, "checksum": 939606860, "elapsedMs": 7.0}

        with mock.patch.object(compare, "MICRO_WORKLOADS", ("numeric_loop",)), \
            mock.patch.object(compare, "BUN_BIN", "/fake/bun"), \
            mock.patch.object(compare.os.path, "exists", lambda p: p == "/fake/bun"), \
            mock.patch.object(compare, "run_text", return_value="1.5.0"), \
            mock.patch.object(compare, "_get_or_build_bun_aot_binary", return_value=("/tmp/bun_bin", True)), \
            mock.patch.object(compare.subprocess, "check_call"), \
            mock.patch.object(compare, "ManagedProcess", make_fake_srv(jam_cal, bun_cal_ok)), \
            mock.patch.object(compare.http.client, "HTTPConnection", make_fake_conn(jam_cal, bun_cal_ok)):
            res = compare.run_micros_local(runs=1, suite="core", iters_mode="calibrated")
        self.assertEqual(res["numeric_loop"]["iters"], cal_nl)
        self.assertEqual(res["numeric_loop"]["iters_mode"], "calibrated")
        self.assertEqual(res["numeric_loop"]["checksum"], 939606859)
        self.assertAlmostEqual(res["numeric_loop"]["bun_over_jam_ratio"], 0.5)
        self.assertTrue(all(p == f"/?iters={cal_nl}" for p in seen_paths))

        # Checksum mismatch between Jam and Bun in calibrated mode must fail loudly.
        with mock.patch.object(compare, "MICRO_WORKLOADS", ("numeric_loop",)), \
            mock.patch.object(compare, "BUN_BIN", "/fake/bun"), \
            mock.patch.object(compare.os.path, "exists", lambda p: p == "/fake/bun"), \
            mock.patch.object(compare, "run_text", return_value="1.5.0"), \
            mock.patch.object(compare, "_get_or_build_bun_aot_binary", return_value=("/tmp/bun_bin", True)), \
            mock.patch.object(compare.subprocess, "check_call"), \
            mock.patch.object(compare, "ManagedProcess", make_fake_srv(jam_cal, bun_cal_bad)), \
            mock.patch.object(compare.http.client, "HTTPConnection", make_fake_conn(jam_cal, bun_cal_bad)):
            err_res = compare.run_micros_local(runs=1, suite="core", iters_mode="calibrated")
        self.assertIn("error", err_res["numeric_loop"])
        self.assertIn("checksum mismatch", err_res["numeric_loop"]["error"])

        # both mode runs default and calibrated and returns both dicts.
        def fake_single(**kw):
            if kw["iters_mode"] == "default":
                return {"numeric_loop": {"checksum": def_sum, "jam_ms": 1.0, "iters": def_nl}}
            return {"numeric_loop": {"checksum": 939606859, "jam_ms": 14.0, "iters": cal_nl}}

        with mock.patch.object(compare, "_run_micros_single", side_effect=fake_single) as rs_mock:
            both_res = compare.run_micros_local(runs=1, suite="core", iters_mode="both")
        self.assertEqual(rs_mock.call_count, 2)
        self.assertEqual(both_res["default"]["numeric_loop"]["iters"], def_nl)
        self.assertEqual(both_res["calibrated"]["numeric_loop"]["iters"], cal_nl)

    def test_micro_report_calibrated_and_both_modes(self) -> None:
        all_core = list(http_report.CORE_MICROS)
        micros = [*all_core, "ast_eval"]
        meta_cal = {
            "schema": 1,
            "mode": "micros",
            "cpu": "Test CPU",
            "binaries": [
                {"name": "base", "revision": "111111111111"},
                {"name": "cand", "revision": "222222222222"},
            ],
            "comparator": {"name": "bun-aot", "label": "Bun 1.5.0 AOT"},
            "options": {"micros": micros, "runs": 1, "itersMode": "calibrated"},
        }
        cal_rows = []
        for idx, m in enumerate(micros):
            cal = http_ab.calibrated_iters_for(m)
            cs = 1000 + idx
            # core base/cand = 2.0x; ast_eval base/cand = 16.0x (so 7-core vs 8-all differ!)
            base_ms = 32.0 if m == "ast_eval" else 20.0
            cand_ms = 2.0 if m == "ast_eval" else 10.0
            cal_rows.extend(
                [
                    {"name": "base", "micro": m, "iters": cal, "checksum": cs, "elapsedMs": base_ms, "itersMode": "calibrated"},
                    {"name": "cand", "micro": m, "iters": cal, "checksum": cs, "elapsedMs": cand_ms, "itersMode": "calibrated"},
                    {"name": "bun-aot", "micro": m, "iters": cal, "checksum": cs, "elapsedMs": 10.0, "itersMode": "calibrated"},
                ]
            )
        rendered_cal = http_report.micro_reports(meta_cal, cal_rows)
        self.assertIn("calibrated iters (target >= 5 ms on Bun 1.5.0 AOT)", rendered_cal["md"])
        self.assertIn("| **Geomean (7-core)** | — | — | — | — | — | 2.00x |", rendered_cal["md"])
        # (2^7 * 16)^(1/8) = 2^(11/8) = 2.593679... -> 2.59x
        self.assertIn("| **Geomean (8-all)** | — | — | — | — | — | 2.59x |", rendered_cal["md"])

        # Mismatched base vs cand checksum fails loudly in calibrated mode.
        bad_cal = [dict(r) for r in cal_rows]
        bad_cal[1]["checksum"] = 999999
        with self.assertRaisesRegex(ValueError, "checksum mismatch"):
            http_report.summarize_micros(meta_cal, bad_cal)

        # both mode separates default & calibrated sections and CSV itersMode column.
        meta_both = dict(meta_cal)
        meta_both["options"] = {"micros": ["numeric_loop", "ast_eval"], "runs": 1, "itersMode": "both"}
        both_rows = [
            {"name": "base", "micro": "numeric_loop", "iters": 2000, "checksum": 1770420380, "elapsedMs": 2.0, "itersMode": "default"},
            {"name": "cand", "micro": "numeric_loop", "iters": 2000, "checksum": 1770420380, "elapsedMs": 1.0, "itersMode": "default"},
            {"name": "bun-aot", "micro": "numeric_loop", "iters": 2000, "checksum": 1770420380, "elapsedMs": 0.4, "itersMode": "default"},
            {"name": "base", "micro": "ast_eval", "iters": 80, "checksum": 3137887204, "elapsedMs": 1.0, "itersMode": "default"},
            {"name": "cand", "micro": "ast_eval", "iters": 80, "checksum": 3137887204, "elapsedMs": 1.0, "itersMode": "default"},
            {"name": "bun-aot", "micro": "ast_eval", "iters": 80, "checksum": 3137887204, "elapsedMs": 0.2, "itersMode": "default"},
            {"name": "base", "micro": "numeric_loop", "iters": 60000, "checksum": 939606859, "elapsedMs": 30.0, "itersMode": "calibrated"},
            {"name": "cand", "micro": "numeric_loop", "iters": 60000, "checksum": 939606859, "elapsedMs": 15.0, "itersMode": "calibrated"},
            {"name": "bun-aot", "micro": "numeric_loop", "iters": 60000, "checksum": 939606859, "elapsedMs": 7.0, "itersMode": "calibrated"},
            {"name": "base", "micro": "ast_eval", "iters": 10000, "checksum": 2568826067, "elapsedMs": 40.0, "itersMode": "calibrated"},
            {"name": "cand", "micro": "ast_eval", "iters": 10000, "checksum": 2568826067, "elapsedMs": 10.0, "itersMode": "calibrated"},
            {"name": "bun-aot", "micro": "ast_eval", "iters": 10000, "checksum": 2568826067, "elapsedMs": 8.5, "itersMode": "calibrated"},
        ]
        rendered_both = http_report.micro_reports(meta_both, both_rows)
        self.assertIn("## Default iters", rendered_both["md"])
        self.assertIn("## Calibrated iters (target >= 5 ms on Bun 1.5.0 AOT)", rendered_both["md"])
        parsed_csv = list(csv.reader(io.StringIO(rendered_both["csv"])))
        self.assertEqual(len(parsed_csv), 5)  # header + 2 default + 2 calibrated
        mode_idx = parsed_csv[0].index("itersMode")
        self.assertEqual([r[mode_idx] for r in parsed_csv[1:]], ["default", "default", "calibrated", "calibrated"])

        # Round-trip via http_report.main succeeds.
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp)
            (d / "metadata.json").write_text(json.dumps(meta_both), encoding="utf-8")
            (d / "raw.jsonl").write_text("\n".join(json.dumps(r) for r in both_rows) + "\n", encoding="utf-8")
            (d / "summary.csv").write_text(rendered_both["csv"], encoding="utf-8")
            (d / "report.md").write_text(rendered_both["md"], encoding="utf-8")
            self.assertEqual(http_report.main([str(d)]), 0)


class PerfProfileTests(unittest.TestCase):
    def test_parse_perf_args_and_workload_resolution(self) -> None:
        opts = perf_profile.parse_perf_args(["cand", "numeric_loop"])
        self.assertEqual(opts["build"], "cand")
        self.assertEqual(opts["workload"], "numeric_loop")
        self.assertIsNone(opts["url"])
        self.assertEqual(opts["duration"], 5)
        self.assertFalse(opts["profile"])

        custom = perf_profile.parse_perf_args(
            ["cand", "hono", "--url", "/hello/jam", "--duration=10", "--warmup", "2", "--profile", "--top", "15"]
        )
        self.assertEqual(custom["url"], "/hello/jam")
        self.assertEqual(custom["duration"], 10)
        self.assertEqual(custom["warmup"], 2)
        self.assertTrue(custom["profile"])
        self.assertEqual(custom["top"], 15)

        for bad in (
            ["cand"],
            ["bad name", "numeric_loop"],
            ["cand", "numeric_loop", "--url", "no-slash"],
            ["cand", "numeric_loop", "--duration", "0"],
            ["cand", "numeric_loop", "--bogus", "1"],
        ):
            with self.assertRaises(ValueError):
                perf_profile.parse_perf_args(bad)

        repo_root = Path(_BOX_DIR).resolve().parents[1]
        bench_dir = repo_root / "bench"
        ext_entry, ext_url = perf_profile.resolve_workload("async_pipeline", bench_dir, repo_root)
        self.assertTrue(ext_entry.is_file())
        self.assertEqual(ext_url, "/run")

        rw_entry, rw_url = perf_profile.resolve_workload("rw_zod", bench_dir, repo_root)
        self.assertTrue(rw_entry.is_file())
        self.assertEqual(rw_url, "/run")

        hono_entry, hono_url = perf_profile.resolve_workload("hono", bench_dir, repo_root)
        self.assertTrue(hono_entry.is_file())
        self.assertEqual(hono_url, "/hello/jam")

        with self.assertRaisesRegex(ValueError, "inside repo root"):
            perf_profile.resolve_workload("/etc/hosts", bench_dir, repo_root)
        with self.assertRaisesRegex(ValueError, "inside repo root"):
            perf_profile.resolve_workload("../../outside.ts", bench_dir, repo_root)

    def test_discover_worker_pids_and_output_parsers(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            proc_dir = Path(tmp)
            for pid, ppid in ((100, 1), (101, 100), (102, 101), (200, 1)):
                p = proc_dir / str(pid)
                p.mkdir()
                (p / "stat").write_text(f"{pid} (jam) S {ppid} 1 1 0 0 0\n", encoding="utf-8")
            self.assertEqual(perf_profile.discover_worker_pids(100, proc_dir=proc_dir), [101, 102])
            self.assertEqual(perf_profile.discover_worker_pids(200, proc_dir=proc_dir), [200])

        sample_report = """
# Overhead  Command  Shared Object      Symbol
# ........  .......  .................  ..................................
    34.21%  jam      worker.jam         [.] __jam_fn_runNumericLoop
    18.50%  jam      jam                [.] jam_host_json_stringify
     4.12%  jam      libc.so.6          [.] __memcpy_avx_unaligned_erms
"""
        syms = perf_profile.parse_perf_report(sample_report, top=2)
        self.assertEqual(len(syms), 2)
        self.assertAlmostEqual(syms[0]["overheadPct"], 34.21)
        self.assertEqual(syms[0]["symbol"], "__jam_fn_runNumericLoop")
        self.assertEqual(syms[1]["dso"], "jam")

        sample_stat = """
 Performance counter stats for process id '101,102':

          4,992.10 msec task-clock                #    0.998 CPUs utilized
    14,200,123,456      cycles                    #    2.844 GHz
    28,400,000,000      instructions              #    2.00  insn per cycle
       5.001234567 seconds time elapsed
"""
        counters = perf_profile.parse_perf_stat(sample_stat)
        metrics = {c["metric"]: c["value"] for c in counters}
        self.assertEqual(metrics["cycles"], "14,200,123,456")
        self.assertEqual(metrics["instructions"], "28,400,000,000")
        self.assertIn("task-clock", metrics)

        sample_stderr = "\n".join(
            [
                "unrelated log line",
                "__JAM_AOT_PROF__ host_call=obj_get count=100 total_ns=5000",
                "__JAM_AOT_PROF__ host_call=obj_get count=50 total_ns=2500",
                '__JAM_AOT_PROF__ {"host_call": "str_concat", "count": 40, "total_ns": 9000}',
            ]
        )
        prof = perf_profile.parse_aot_profile_lines(sample_stderr)
        self.assertEqual(len(prof["rawLines"]), 3)
        self.assertEqual(prof["aggregated"][0]["name"], "str_concat")
        self.assertEqual(prof["aggregated"][0]["total_ns"], 9000)
        self.assertEqual(prof["aggregated"][1]["name"], "obj_get")
        self.assertEqual(prof["aggregated"][1]["count"], 150)
        self.assertEqual(prof["aggregated"][1]["total_ns"], 7500)

        md = perf_profile.format_perf_report(
            {"build": "cand", "workload": "numeric_loop", "duration": 5, "workers": 1, "connections": 1, "profile": True},
            Path("/src/bench/micros/numeric_loop.ts"),
            "/run",
            120.5,
            32.0,
            {"driver": "oha", "rps": 450.0, "requests": 2250, "errors": 0, "p50Ms": 2.1, "p99Ms": 2.8},
            {"mode": "perf_record", "symbols": syms, "counters": [], "note": ""},
            prof,
        )
        self.assertIn("__jam_fn_runNumericLoop", md)
        self.assertIn("str_concat", md)
        self.assertIn("obj_get", md)

    def test_capture_perf_falls_back_to_perf_stat(self) -> None:
        calls: list[list[str]] = []

        def fake_tracked(cmd: list[str], **_kw):
            calls.append(cmd)
            if "record" in cmd:
                return mock.Mock(returncode=1, stdout="", stderr="Error: perf_event_paranoid=2 denies access\n")
            return mock.Mock(
                returncode=0,
                stdout="",
                stderr="    1,234,567      cycles                    #    2.500 GHz\n",
            )

        fake_load = {"driver": "oha", "requests": 100, "errors": 0, "rps": 20.0}
        with mock.patch.object(perf_profile.shutil, "which", return_value="/usr/bin/perf"), \
            mock.patch.object(perf_profile, "_drive_load", return_value=fake_load), \
            mock.patch.object(perf_profile.time, "sleep", lambda _s: None), \
            mock.patch.object(perf_profile, "_run_tracked_cmd", fake_tracked):
            perf_res, load_res = perf_profile.capture_perf(
                [101, 102], 1, url="http://127.0.0.1:18000/run", connections=1
            )
        self.assertEqual(perf_res["mode"], "perf_stat_fallback")
        self.assertIn("perf_event_paranoid", perf_res["note"])
        self.assertEqual(perf_res["counters"][0]["metric"], "cycles")
        self.assertEqual(load_res["rps"], 20.0)
        self.assertEqual(len(calls), 2)
        self.assertIn("record", calls[0])
        self.assertIn("stat", calls[1])

    def test_spawn_jam_for_perf_times_out_and_closes_pipes(self) -> None:
        holder: dict = {}
        orig_popen = perf_profile.subprocess.Popen

        def fake_popen(_cmd, **kw):
            proc = orig_popen(
                [sys.executable, "-c", "import time; time.sleep(30)"],
                stdin=kw.get("stdin"),
                stdout=kw.get("stdout"),
                stderr=kw.get("stderr"),
                env=kw.get("env"),
            )
            holder["proc"] = proc
            return proc

        with mock.patch.object(perf_profile.subprocess, "Popen", fake_popen):
            with self.assertRaises(TimeoutError):
                perf_profile._spawn_jam_for_perf(
                    ["fake-jam"], {}, startup_timeout_sec=0.3
                )
        proc = holder["proc"]
        self.assertIsNotNone(proc.poll())
        self.assertTrue(proc.stdout.closed)
        self.assertTrue(proc.stderr.closed)


if __name__ == "__main__":
    unittest.main()
