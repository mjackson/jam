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


if __name__ == "__main__":
    unittest.main()
