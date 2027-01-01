#!/usr/bin/env python3
"""Unit tests for bench/box helpers (proc_mem, http_ab, http_report, density_ab)."""

from __future__ import annotations

import errno
import hashlib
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
            with self.assertRaisesRegex(RuntimeError, "checksum mismatch"):
                compare.run_micros_local(runs=1)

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
            list(http_ab.MICRO_WORKLOADS) + list(http_ab.HOLDOUT_WORKLOADS),
        )

        single_holdout = http_ab.micro_options(["--micros=ast_eval"])
        self.assertEqual(single_holdout["micros"], ["ast_eval"])

        with self.assertRaises(ValueError):
            http_ab.micro_options(["--suite=bogus"])

        self.assertEqual(compare._workloads_for_suite("core"), compare.MICRO_WORKLOADS)
        self.assertEqual(compare._workloads_for_suite("holdout"), compare.HOLDOUT_WORKLOADS)
        self.assertEqual(
            compare._workloads_for_suite("all"),
            compare.MICRO_WORKLOADS + compare.HOLDOUT_WORKLOADS,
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


if __name__ == "__main__":
    unittest.main()
