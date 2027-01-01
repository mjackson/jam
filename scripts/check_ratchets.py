#!/usr/bin/env python3
"""Monotonic anti-cheat ratchet verifier for Jam.

Enforces two invariants:
  1. Runtime verification:
     - `tools/wpt/ratchet.json` floors against `.cache/jam-wpt --json`
     - `tools/aot_conformance/ratchet.json` floors against `.cache/jam-aot-conformance --json`
  2. Monotonicity vs `--base <git-ref>` (used locally via `make verify` and in CI on `main` pushes and PRs):
     - Hard-fails if `<git-ref>` cannot be resolved locally (prevents shallow-clone no-ops).
     - `tools/wpt/ratchet.json` pass floors may only stay flat or increase, and
       `max_xfail_files` ceilings may only stay flat or decrease; once present in base,
       `tools/wpt/manifest.json` may not downgrade existing entries or add expected failures.
     - `tools/aot_conformance/ratchet.json` `min_*` floors may only stay flat or
       increase, and `max_*` ceilings may only stay flat or decrease; once present in base,
       `tools/aot_conformance/manifest.json` may not remove or downgrade existing
       `cases` or `tracked_targets`.
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import subprocess
import sys
from typing import Any

WPT_STATUS_RANK = {"skip": 0, "xfail": 1, "pass": 2}
AOT_TIER_RANK = {"hybrid": 0, "hybrid_thunk": 1, "aot": 2}


def _load_json(path: Path) -> dict[str, Any]:
    return json.loads(path.read_text(encoding="utf-8"))


def _verify_base_commit(base_ref: str) -> str:
    proc = subprocess.run(
        ["git", "rev-parse", "--verify", "--quiet", f"{base_ref}^{{commit}}"],
        capture_output=True,
        text=True,
        check=False,
    )
    if proc.returncode != 0 or not proc.stdout.strip():
        raise RuntimeError(
            f"base ref '{base_ref}' could not be resolved locally (ensure fetch-depth: 0 in CI)"
        )
    return proc.stdout.strip()


def _git_path_exists(commit_sha: str, rel_path: str) -> bool:
    proc = subprocess.run(
        ["git", "ls-tree", "-r", "--name-only", commit_sha, "--", rel_path],
        capture_output=True,
        text=True,
        check=False,
    )
    if proc.returncode != 0:
        raise RuntimeError(f"git ls-tree failed for {commit_sha}:{rel_path}: {proc.stderr.strip()}")
    return rel_path in {line.strip() for line in proc.stdout.splitlines() if line.strip()}


def _git_show_required(commit_sha: str, rel_path: str) -> str:
    proc = subprocess.run(
        ["git", "show", f"{commit_sha}:{rel_path}"],
        capture_output=True,
        text=True,
        check=False,
    )
    if proc.returncode != 0:
        raise RuntimeError(f"git show failed for {commit_sha}:{rel_path}: {proc.stderr.strip()}")
    return proc.stdout


def _wpt_entry_map(manifest: dict[str, Any]) -> dict[tuple[str, str], dict[str, Any]]:
    out: dict[tuple[str, str], dict[str, Any]] = {}
    for suite in manifest.get("suites", []):
        for entry in suite.get("entries", []):
            key = (str(entry.get("path", "")), str(entry.get("variant", "")))
            out[key] = entry
    return out


def check_monotonic_against_base(repo_root: Path, base_ref: str) -> list[str]:
    errors: list[str] = []
    try:
        base_sha = _verify_base_commit(base_ref)
    except RuntimeError as exc:
        return [str(exc)]

    # 1. WPT ratchet floors + manifest entry monotonicity
    if _git_path_exists(base_sha, "tools/wpt/ratchet.json"):
        base_wpt = json.loads(_git_show_required(base_sha, "tools/wpt/ratchet.json"))
        cur_wpt = _load_json(repo_root / "tools" / "wpt" / "ratchet.json")
        for key in ("min_total_pass_files", "min_total_pass_subtests"):
            if cur_wpt[key] < base_wpt[key]:
                errors.append(
                    f"tools/wpt/ratchet.json {key} lowered: {base_wpt[key]} -> {cur_wpt[key]}"
                )
        for sname, bsuite in base_wpt.get("suites", {}).items():
            csuite = cur_wpt.get("suites", {}).get(sname)
            if csuite is None:
                errors.append(f"tools/wpt/ratchet.json removed locked suite '{sname}'")
                continue
            for key in ("min_pass_files", "min_pass_subtests"):
                if csuite[key] < bsuite[key]:
                    errors.append(
                        f"tools/wpt/ratchet.json suites.{sname}.{key} lowered: {bsuite[key]} -> {csuite[key]}"
                    )
            if csuite["max_xfail_files"] > bsuite["max_xfail_files"]:
                errors.append(
                    f"tools/wpt/ratchet.json suites.{sname}.max_xfail_files increased: "
                    f"{bsuite['max_xfail_files']} -> {csuite['max_xfail_files']}"
                )

        if _git_path_exists(base_sha, "tools/wpt/manifest.json"):
            base_map = _wpt_entry_map(
                json.loads(_git_show_required(base_sha, "tools/wpt/manifest.json"))
            )
            cur_map = _wpt_entry_map(_load_json(repo_root / "tools" / "wpt" / "manifest.json"))
            for key, bentry in base_map.items():
                label = f"{key[0]}{key[1]}"
                centry = cur_map.get(key)
                if centry is None:
                    errors.append(f"tools/wpt/manifest.json removed tracked entry '{label}'")
                    continue
                bst = str(bentry.get("status", "skip"))
                cst = str(centry.get("status", "skip"))
                if WPT_STATUS_RANK.get(cst, -1) < WPT_STATUS_RANK.get(bst, 0):
                    errors.append(
                        f"tools/wpt/manifest.json downgraded '{label}': {bst} -> {cst}"
                    )
                base_xf = set(bentry.get("expected_failures", []))
                cur_xf = set(centry.get("expected_failures", []))
                added_xf = sorted(cur_xf - base_xf)
                if added_xf:
                    errors.append(
                        f"tools/wpt/manifest.json added expected_failures for '{label}': {added_xf}"
                    )

    def _check_aot_manifest_section(
        manifest_rel: str,
        section: str,
        base_entries: list[dict[str, Any]],
        cur_entries: list[dict[str, Any]],
    ) -> None:
        b_map: dict[str, dict[str, Any]] = {}
        for x in base_entries:
            b_map[str(x["path"])] = x
        c_map: dict[str, dict[str, Any]] = {}
        for x in cur_entries:
            path = str(x["path"])
            if path in c_map:
                errors.append(f"{manifest_rel} has duplicate {section} entry '{path}'")
            c_map[path] = x
        for path, b_item in b_map.items():
            if path not in c_map:
                errors.append(f"{manifest_rel} removed {section} entry '{path}'")
                continue
            c_item = c_map[path]
            btier = str(b_item["tier"])
            ctier = str(c_item["tier"])
            if AOT_TIER_RANK.get(ctier, -1) < AOT_TIER_RANK.get(btier, 0):
                errors.append(
                    f"{manifest_rel} downgraded {section} '{path}': {btier} -> {ctier}"
                )
            if section == "cases" and b_item.get("exact", True) is True and c_item.get("exact", True) is False:
                errors.append(
                    f"{manifest_rel} weakened {section} '{path}': exact true -> false"
                )

    # 2. AOT ratchet floors + manifest case/target monotonicity
    if _git_path_exists(base_sha, "tools/aot_conformance/ratchet.json"):
        base_aot = json.loads(_git_show_required(base_sha, "tools/aot_conformance/ratchet.json"))
        cur_aot = _load_json(repo_root / "tools" / "aot_conformance" / "ratchet.json")
        for key in ("min_total_cases", "min_aot_cases"):
            if cur_aot[key] < base_aot[key]:
                errors.append(
                    f"tools/aot_conformance/ratchet.json {key} lowered: {base_aot[key]} -> {cur_aot[key]}"
                )
        for key in ("max_hybrid_thunk_cases", "max_hybrid_cases"):
            if cur_aot[key] > base_aot[key]:
                errors.append(
                    f"tools/aot_conformance/ratchet.json {key} increased: {base_aot[key]} -> {cur_aot[key]}"
                )

        if _git_path_exists(base_sha, "tools/aot_conformance/manifest.json"):
            base_m = json.loads(_git_show_required(base_sha, "tools/aot_conformance/manifest.json"))
            cur_m = _load_json(repo_root / "tools" / "aot_conformance" / "manifest.json")
            for section in ("cases", "tracked_targets"):
                _check_aot_manifest_section(
                    "tools/aot_conformance/manifest.json",
                    section,
                    base_m.get(section, []),
                    cur_m.get(section, []),
                )

    # 3. Test262 AOT differential ratchet + manifest monotonicity
    if _git_path_exists(base_sha, "tools/aot_conformance/test262_ratchet.json"):
        base_t262 = json.loads(
            _git_show_required(base_sha, "tools/aot_conformance/test262_ratchet.json")
        )
        cur_t262 = _load_json(repo_root / "tools" / "aot_conformance" / "test262_ratchet.json")
        for key in ("min_passed_cases", "min_aot_cases"):
            if cur_t262[key] < base_t262[key]:
                errors.append(
                    f"tools/aot_conformance/test262_ratchet.json {key} lowered: "
                    f"{base_t262[key]} -> {cur_t262[key]}"
                )
        if cur_t262["max_failed_cases"] > base_t262["max_failed_cases"]:
            errors.append(
                f"tools/aot_conformance/test262_ratchet.json max_failed_cases increased: "
                f"{base_t262['max_failed_cases']} -> {cur_t262['max_failed_cases']}"
            )
        base_xf = set(base_t262.get("expected_failures", []))
        cur_xf = set(cur_t262.get("expected_failures", []))
        added_xf = sorted(cur_xf - base_xf)
        if added_xf:
            errors.append(
                f"tools/aot_conformance/test262_ratchet.json added expected_failures: {added_xf}"
            )

    if _git_path_exists(base_sha, "tools/aot_conformance/test262_manifest.json"):
        base_tm = json.loads(
            _git_show_required(base_sha, "tools/aot_conformance/test262_manifest.json")
        )
        cur_tm = _load_json(
            repo_root / "tools" / "aot_conformance" / "test262_manifest.json"
        )
        _check_aot_manifest_section(
            "tools/aot_conformance/test262_manifest.json",
            "cases",
            base_tm.get("cases", []),
            cur_tm.get("cases", []),
        )

    # 4. Test262 built-ins ratchet floors + manifest entry monotonicity
    if _git_path_exists(base_sha, "tools/test262/ratchet.json"):
        base_tb = json.loads(_git_show_required(base_sha, "tools/test262/ratchet.json"))
        cur_tb = _load_json(repo_root / "tools" / "test262" / "ratchet.json")
        if cur_tb["min_total_pass_files"] < base_tb["min_total_pass_files"]:
            errors.append(
                f"tools/test262/ratchet.json min_total_pass_files lowered: "
                f"{base_tb['min_total_pass_files']} -> {cur_tb['min_total_pass_files']}"
            )
        if cur_tb["max_xfail_files"] > base_tb["max_xfail_files"]:
            errors.append(
                f"tools/test262/ratchet.json max_xfail_files increased: "
                f"{base_tb['max_xfail_files']} -> {cur_tb['max_xfail_files']}"
            )
        for sname, bsuite in base_tb.get("suites", {}).items():
            csuite = cur_tb.get("suites", {}).get(sname)
            if csuite is None:
                errors.append(f"tools/test262/ratchet.json removed locked suite '{sname}'")
                continue
            if csuite["min_pass_files"] < bsuite["min_pass_files"]:
                errors.append(
                    f"tools/test262/ratchet.json suites.{sname}.min_pass_files lowered: "
                    f"{bsuite['min_pass_files']} -> {csuite['min_pass_files']}"
                )
            if csuite["max_xfail_files"] > bsuite["max_xfail_files"]:
                errors.append(
                    f"tools/test262/ratchet.json suites.{sname}.max_xfail_files increased: "
                    f"{bsuite['max_xfail_files']} -> {csuite['max_xfail_files']}"
                )

        if _git_path_exists(base_sha, "tools/test262/manifest.json"):
            def _tb_entry_map(manifest: dict[str, Any]) -> dict[str, dict[str, Any]]:
                out: dict[str, dict[str, Any]] = {}
                for s_cfg in manifest.get("suites", {}).values():
                    for entry in s_cfg.get("entries", []):
                        out[str(entry.get("path", ""))] = entry
                return out

            base_tb_map = _tb_entry_map(
                json.loads(_git_show_required(base_sha, "tools/test262/manifest.json"))
            )
            cur_tb_map = _tb_entry_map(_load_json(repo_root / "tools" / "test262" / "manifest.json"))
            for path, bentry in base_tb_map.items():
                centry = cur_tb_map.get(path)
                if centry is None:
                    errors.append(f"tools/test262/manifest.json removed tracked entry '{path}'")
                    continue
                bst = str(bentry.get("status", "skip"))
                cst = str(centry.get("status", "skip"))
                if WPT_STATUS_RANK.get(cst, -1) < WPT_STATUS_RANK.get(bst, 0):
                    errors.append(
                        f"tools/test262/manifest.json downgraded '{path}': {bst} -> {cst}"
                    )

    return errors


def _run_json_tool(cmd: list[str]) -> tuple[int, dict[str, Any], str]:
    proc = subprocess.run(cmd, capture_output=True, text=True, check=False)
    try:
        data = json.loads(proc.stdout)
    except json.JSONDecodeError as exc:
        return proc.returncode, {}, f"invalid JSON from {' '.join(cmd)}: {exc}\nstdout={proc.stdout}\nstderr={proc.stderr}"
    return proc.returncode, data, proc.stderr


def _append_summary(summary_path: Path, markdown: str) -> None:
    summary_path.parent.mkdir(parents=True, exist_ok=True)
    needs_leading_nl = False
    if summary_path.exists() and summary_path.stat().st_size > 0:
        with summary_path.open("rb") as rfh:
            rfh.seek(-1, 2)
            needs_leading_nl = rfh.read(1) != b"\n"
    prefix = "\n" if needs_leading_nl else ""
    with summary_path.open("a", encoding="utf-8") as fh:
        fh.write(prefix + markdown.rstrip() + "\n")


def _pct_str(passed: int, total: int) -> str:
    if total <= 0:
        return "0.0%"
    return f"{passed * 100.0 / total:.1f}%"


def _format_wpt_summary_markdown(report: dict[str, Any]) -> str:
    lines = [
        "## WPT Coverage Report",
        "",
        "| Suite | Pass | XFail | Skip | Fail | Subtests | Pass Rate | Time |",
        "|---|---:|---:|---:|---:|---:|---:|---:|",
    ]
    for s in report.get("suites", []):
        sub_pass = int(s.get("subtests_passed", 0))
        sub_tot = int(s.get("subtests_total", 0))
        lines.append(
            f"| `{s.get('name', '')}` | {int(s.get('files_pass', 0))} | "
            f"{int(s.get('files_xfail', 0))} | {int(s.get('files_skip', 0))} | "
            f"{int(s.get('files_failed', 0))} | {sub_pass}/{sub_tot} | "
            f"{_pct_str(sub_pass, sub_tot)} | {int(s.get('duration_ms', 0))}ms |"
        )
    tot_pass = int(report.get("subtests_passed", 0))
    tot_sub = int(report.get("subtests_total", 0))
    lines.append(
        f"| **TOTAL** | **{int(report.get('files_pass', 0))}** | "
        f"**{int(report.get('files_xfail', 0))}** | **{int(report.get('files_skip', 0))}** | "
        f"**{int(report.get('files_failed', 0))}** | **{tot_pass}/{tot_sub}** | "
        f"**{_pct_str(tot_pass, tot_sub)}** | **{int(report.get('duration_ms', 0))}ms** |"
    )
    failed_entries = [
        e for e in report.get("entries", []) if not e.get("skipped") and not e.get("ok")
    ]
    if failed_entries:
        lines.append("")
        lines.append("Failed WPT entries:")
        for e in failed_entries[:25]:
            spec = f"{e.get('path', '')}{e.get('variant', '')}"
            lines.append(
                f"- `{spec}` (passed={e.get('passed')}, failed={e.get('failed')}, total={e.get('total')})"
            )
    return "\n".join(lines) + "\n"


def _format_aot_summary_markdown(report: dict[str, Any]) -> str:
    passed = int(report.get("passed", 0))
    failed = int(report.get("failed", 0))
    target_failed = int(report.get("target_failed", 0))
    aot = int(report.get("aot", 0))
    thunk = int(report.get("hybrid_thunk", 0))
    hybrid = int(report.get("hybrid", 0))
    upgraded = int(report.get("upgraded", 0))
    lines = [
        "## AOT Differential Conformance Report",
        "",
        f"- **Passed:** {passed} / {passed + failed} (target failures: {target_failed})",
        f"- **Tiers:** `aot={aot}`, `hybrid_thunk={thunk}`, `hybrid={hybrid}` (upgraded={upgraded})",
    ]
    if report.get("drift_error"):
        lines.append(f"- **Drift Error:** {report['drift_error']}")
    if report.get("budget_error"):
        lines.append(f"- **Budget Error:** {report['budget_error']}")

    by_cat: dict[str, list[int]] = {}
    failed_cases: list[dict[str, Any]] = []
    for r in report.get("results", []):
        cat = str(r.get("category", "uncategorized"))
        stats = by_cat.setdefault(cat, [0, 0, 0])  # [pass, fail, aot]
        if r.get("passed"):
            stats[0] += 1
        else:
            stats[1] += 1
            failed_cases.append(r)
        if r.get("actual_tier") == "aot":
            stats[2] += 1

    if by_cat:
        lines.extend(
            [
                "",
                "| Category | Passed | Failed | Pure AOT |",
                "|---|---:|---:|---:|",
            ]
        )
        for cat in sorted(by_cat):
            p_cnt, f_cnt, a_cnt = by_cat[cat]
            lines.append(f"| `{cat}` | {p_cnt} | {f_cnt} | {a_cnt} |")

    if failed_cases:
        lines.append("")
        lines.append("Failed AOT cases:")
        for r in failed_cases[:25]:
            lines.append(
                f"- `{r.get('path', '')}` ({r.get('expected_tier')} -> {r.get('actual_tier')}): {r.get('reason', '')}"
            )
    return "\n".join(lines) + "\n"


def check_wpt_ratchet(repo_root: Path, *, summary_path: Path | None = None) -> list[str]:
    errors: list[str] = []
    ratchet = _load_json(repo_root / "tools" / "wpt" / "ratchet.json")
    rc, report, stderr = _run_json_tool([str(repo_root / ".cache" / "jam-wpt"), "--json"])
    if not report:
        return [f"jam-wpt failed: {stderr}"]
    if summary_path is not None:
        _append_summary(summary_path, _format_wpt_summary_markdown(report))
    if rc != 0 or not report.get("ok", False):
        failed_specs = [
            f"{e.get('path', '')}{e.get('variant', '')}"
            for e in report.get("entries", [])
            if not e.get("skipped") and not e.get("ok")
        ]
        detail = f", failed_entries={failed_specs[:10]}" if failed_specs else ""
        errors.append(
            f"jam-wpt reported failures (rc={rc}, ok={report.get('ok')}, "
            f"files_failed={report.get('files_failed')}, unclassified={report.get('unclassified')}{detail})"
        )

    files_pass = int(report.get("files_pass", 0))
    subtests_pass = int(report.get("subtests_passed", 0))
    if files_pass < int(ratchet["min_total_pass_files"]):
        errors.append(
            f"WPT files_pass ({files_pass}) below ratchet min_total_pass_files ({ratchet['min_total_pass_files']})"
        )
    if subtests_pass < int(ratchet["min_total_pass_subtests"]):
        errors.append(
            f"WPT subtests_passed ({subtests_pass}) below ratchet min_total_pass_subtests ({ratchet['min_total_pass_subtests']})"
        )

    by_suite = {s["name"]: s for s in report.get("suites", [])}
    for sname, cfg in ratchet.get("suites", {}).items():
        actual = by_suite.get(sname)
        if actual is None:
            errors.append(f"WPT suite '{sname}' missing from report")
            continue
        if int(actual.get("files_pass", 0)) < int(cfg["min_pass_files"]):
            errors.append(
                f"WPT suite '{sname}' files_pass ({actual.get('files_pass')}) < min_pass_files ({cfg['min_pass_files']})"
            )
        if int(actual.get("subtests_passed", 0)) < int(cfg["min_pass_subtests"]):
            errors.append(
                f"WPT suite '{sname}' subtests_passed ({actual.get('subtests_passed')}) < min_pass_subtests ({cfg['min_pass_subtests']})"
            )
        if int(actual.get("files_xfail", 0)) > int(cfg["max_xfail_files"]):
            errors.append(
                f"WPT suite '{sname}' files_xfail ({actual.get('files_xfail')}) > max_xfail_files ({cfg['max_xfail_files']})"
            )

    if not errors:
        print(
            f"check-ratchets: WPT ok (files_pass={files_pass} >= {ratchet['min_total_pass_files']}, "
            f"subtests_passed={subtests_pass} >= {ratchet['min_total_pass_subtests']})"
        )
    return errors


def check_aot_ratchet(repo_root: Path, *, summary_path: Path | None = None) -> list[str]:
    errors: list[str] = []
    ratchet = _load_json(repo_root / "tools" / "aot_conformance" / "ratchet.json")
    rc, report, stderr = _run_json_tool([str(repo_root / ".cache" / "jam-aot-conformance"), "--json"])
    if not report:
        return [f"jam-aot-conformance failed: {stderr}"]
    if summary_path is not None:
        _append_summary(summary_path, _format_aot_summary_markdown(report))
    if rc != 0:
        failed_cases = [
            f"{r.get('path', '')}: {r.get('reason', '')}"
            for r in report.get("results", [])
            if not r.get("passed")
        ]
        detail = f", cases={failed_cases[:10]}" if failed_cases else ""
        errors.append(
            f"jam-aot-conformance failed (rc={rc}, failed={report.get('failed')}, "
            f"target_failed={report.get('target_failed')}, drift='{report.get('drift_error')}', "
            f"budget='{report.get('budget_error')}'{detail})"
        )
    passed = int(report.get("passed", 0))
    failed = int(report.get("failed", 0))
    target_failed = int(report.get("target_failed", 0))
    drift_error = str(report.get("drift_error", ""))
    budget_error = str(report.get("budget_error", ""))
    aot = int(report.get("aot", 0))
    thunk = int(report.get("hybrid_thunk", 0))
    hybrid = int(report.get("hybrid", 0))

    if failed != 0:
        errors.append(f"AOT differential conformance has {failed} failing case(s)")
    if target_failed != 0:
        errors.append(f"AOT tracked targets have {target_failed} failure(s)")
    if drift_error:
        errors.append(f"AOT manifest drift error: {drift_error}")
    if budget_error:
        errors.append(f"AOT budget error: {budget_error}")
    if passed < int(ratchet["min_total_cases"]):
        errors.append(
            f"AOT passed cases ({passed}) < min_total_cases ({ratchet['min_total_cases']})"
        )
    if aot < int(ratchet["min_aot_cases"]):
        errors.append(
            f"AOT pure-aot cases ({aot}) < min_aot_cases ({ratchet['min_aot_cases']})"
        )
    if thunk > int(ratchet["max_hybrid_thunk_cases"]):
        errors.append(
            f"AOT hybrid_thunk cases ({thunk}) > max_hybrid_thunk_cases ({ratchet['max_hybrid_thunk_cases']})"
        )
    if hybrid > int(ratchet["max_hybrid_cases"]):
        errors.append(
            f"AOT hybrid cases ({hybrid}) > max_hybrid_cases ({ratchet['max_hybrid_cases']})"
        )

    if not errors:
        print(
            f"check-ratchets: AOT ok (passed={passed}, aot={aot} >= {ratchet['min_aot_cases']}, "
            f"hybrid_thunk={thunk} <= {ratchet['max_hybrid_thunk_cases']}, "
            f"hybrid={hybrid} <= {ratchet['max_hybrid_cases']})"
        )
    return errors


def _format_test262_summary_markdown(report: dict[str, Any], expected_failures: set[str]) -> str:
    passed = int(report.get("passed", 0))
    failed = int(report.get("failed", 0))
    aot = int(report.get("aot", 0))
    thunk = int(report.get("hybrid_thunk", 0))
    hybrid = int(report.get("hybrid", 0))
    lines = [
        "## Test262 AOT Differential Report",
        "",
        f"- **Passed:** {passed} / {passed + failed} (expected failures: {len(expected_failures)})",
        f"- **Tiers:** `aot={aot}`, `hybrid_thunk={thunk}`, `hybrid={hybrid}`",
    ]
    unexpected = [
        r
        for r in report.get("results", [])
        if not r.get("passed") and str(r.get("path", "")) not in expected_failures
    ]
    if unexpected:
        lines.append("")
        lines.append("Unexpected Test262 failures:")
        for r in unexpected[:25]:
            lines.append(f"- `{r.get('path', '')}`: {r.get('reason', '')}")
    return "\n".join(lines) + "\n"


def check_test262_ratchet(repo_root: Path, *, summary_path: Path | None = None) -> list[str]:
    errors: list[str] = []
    ratchet = _load_json(repo_root / "tools" / "aot_conformance" / "test262_ratchet.json")
    expected_failures = {str(p) for p in ratchet.get("expected_failures", [])}
    rc, report, stderr = _run_json_tool(
        [
            str(repo_root / ".cache" / "jam-aot-conformance"),
            "--manifest",
            "tools/aot_conformance/test262_manifest.json",
            "--no-drift",
            "--json",
        ]
    )
    if not report:
        return [f"jam-aot-conformance (test262) failed: {stderr}"]
    if summary_path is not None:
        _append_summary(summary_path, _format_test262_summary_markdown(report, expected_failures))

    passed = int(report.get("passed", 0))
    failed = int(report.get("failed", 0))
    target_failed = int(report.get("target_failed", 0))
    drift_error = str(report.get("drift_error", ""))
    budget_error = str(report.get("budget_error", ""))
    aot = int(report.get("aot", 0))
    actual_failed_paths = {
        str(r.get("path", "")) for r in report.get("results", []) if not r.get("passed")
    }
    unexpected_failures = sorted(actual_failed_paths - expected_failures)
    unexpected_passes = sorted(expected_failures - actual_failed_paths)

    if target_failed != 0:
        errors.append(f"Test262 tracked targets have {target_failed} failure(s)")
    if drift_error:
        errors.append(f"Test262 manifest drift error: {drift_error}")
    if budget_error:
        errors.append(f"Test262 budget error: {budget_error}")
    if unexpected_failures:
        errors.append(
            f"Test262 unexpected failure(s): {unexpected_failures[:10]}"
        )
    if unexpected_passes:
        errors.append(
            f"Test262 expected failure(s) now pass — tighten tools/aot_conformance/test262_ratchet.json: "
            f"{unexpected_passes}"
        )
    if passed < int(ratchet["min_passed_cases"]):
        errors.append(
            f"Test262 passed cases ({passed}) < min_passed_cases ({ratchet['min_passed_cases']})"
        )
    if aot < int(ratchet["min_aot_cases"]):
        errors.append(
            f"Test262 pure-aot cases ({aot}) < min_aot_cases ({ratchet['min_aot_cases']})"
        )
    if failed > int(ratchet["max_failed_cases"]):
        errors.append(
            f"Test262 failed cases ({failed}) > max_failed_cases ({ratchet['max_failed_cases']})"
        )
    if rc != 0 and not actual_failed_paths:
        errors.append(f"jam-aot-conformance (test262) exited {rc} with no failing case listed")

    if not errors:
        print(
            f"check-ratchets: Test262 ok (passed={passed} >= {ratchet['min_passed_cases']}, "
            f"aot={aot} >= {ratchet['min_aot_cases']}, failed={failed} <= {ratchet['max_failed_cases']})"
        )
    return errors


def _format_test262_builtins_summary_markdown(report: dict[str, Any]) -> str:
    lines = [
        "## Test262 Built-ins Report",
        "",
        "| Suite | Pass | XFail | Skip | Fail | Time |",
        "|---|---:|---:|---:|---:|---:|",
    ]
    for s in report.get("suites", []):
        lines.append(
            f"| `{s.get('name', '')}` | {int(s.get('files_pass', 0))} | "
            f"{int(s.get('files_xfail', 0))} | {int(s.get('files_skip', 0))} | "
            f"{int(s.get('files_failed', 0))} | {int(s.get('duration_ms', 0))}ms |"
        )
    lines.append(
        f"| **TOTAL** | **{int(report.get('files_pass', 0))}** | "
        f"**{int(report.get('files_xfail', 0))}** | **{int(report.get('files_skip', 0))}** | "
        f"**{int(report.get('files_failed', 0))}** | **{int(report.get('duration_ms', 0))}ms** |"
    )
    failed_entries = [
        e for e in report.get("entries", []) if not e.get("skipped") and not e.get("ok")
    ]
    if failed_entries:
        lines.append("")
        lines.append("Failed Test262 built-ins entries:")
        for e in failed_entries[:25]:
            lines.append(f"- `{e.get('path', '')}`: {e.get('summary', '')}")
    return "\n".join(lines) + "\n"


def check_test262_builtins_ratchet(repo_root: Path, *, summary_path: Path | None = None) -> list[str]:
    errors: list[str] = []
    ratchet = _load_json(repo_root / "tools" / "test262" / "ratchet.json")
    rc, report, stderr = _run_json_tool([str(repo_root / ".cache" / "jam-test262"), "--json"])
    if not report:
        return [f"jam-test262 failed: {stderr}"]
    if summary_path is not None:
        _append_summary(summary_path, _format_test262_builtins_summary_markdown(report))
    if rc != 0 or not report.get("ok", False):
        failed_paths = [
            str(e.get("path", ""))
            for e in report.get("entries", [])
            if not e.get("skipped") and not e.get("ok")
        ]
        detail = f", failed_entries={failed_paths[:10]}" if failed_paths else ""
        errors.append(
            f"jam-test262 reported failures (rc={rc}, ok={report.get('ok')}, "
            f"files_failed={report.get('files_failed')}, unclassified={report.get('unclassified')}{detail})"
        )

    files_pass = int(report.get("files_pass", 0))
    files_xfail = int(report.get("files_xfail", 0))
    if files_pass < int(ratchet["min_total_pass_files"]):
        errors.append(
            f"Test262 built-ins files_pass ({files_pass}) below ratchet "
            f"min_total_pass_files ({ratchet['min_total_pass_files']})"
        )
    if files_xfail > int(ratchet["max_xfail_files"]):
        errors.append(
            f"Test262 built-ins files_xfail ({files_xfail}) above ratchet "
            f"max_xfail_files ({ratchet['max_xfail_files']})"
        )

    by_suite = {s["name"]: s for s in report.get("suites", [])}
    for sname, cfg in ratchet.get("suites", {}).items():
        actual = by_suite.get(sname)
        if actual is None:
            errors.append(f"Test262 built-ins suite '{sname}' missing from report")
            continue
        if int(actual.get("files_pass", 0)) < int(cfg["min_pass_files"]):
            errors.append(
                f"Test262 built-ins suite '{sname}' files_pass ({actual.get('files_pass')}) "
                f"< min_pass_files ({cfg['min_pass_files']})"
            )
        if int(actual.get("files_xfail", 0)) > int(cfg["max_xfail_files"]):
            errors.append(
                f"Test262 built-ins suite '{sname}' files_xfail ({actual.get('files_xfail')}) "
                f"> max_xfail_files ({cfg['max_xfail_files']})"
            )

    if not errors:
        print(
            f"check-ratchets: Test262 built-ins ok "
            f"(files_pass={files_pass} >= {ratchet['min_total_pass_files']}, "
            f"files_xfail={files_xfail} <= {ratchet['max_xfail_files']})"
        )
    return errors


def main() -> int:
    parser = argparse.ArgumentParser(description="Verify Jam monotonic WPT and AOT ratchets.")
    parser.add_argument("--base", default=None, help="Git ref to enforce monotonic ratchet rules against")
    parser.add_argument("--monotonic-only", action="store_true", help="Only run git --base monotonicity check")
    parser.add_argument("--test262", action="store_true", help="Also verify pinned Test262 AOT differential ratchet")
    parser.add_argument("--test262-only", action="store_true", help="Only verify pinned Test262 AOT differential ratchet")
    parser.add_argument(
        "--test262-builtins",
        action="store_true",
        help="Also verify pinned Test262 built-ins ratchet via .cache/jam-test262",
    )
    parser.add_argument(
        "--test262-builtins-only",
        action="store_true",
        help="Only verify pinned Test262 built-ins ratchet via .cache/jam-test262",
    )
    parser.add_argument(
        "--summary",
        default=None,
        help="Optional Markdown summary path (e.g., $GITHUB_STEP_SUMMARY) for WPT & AOT reports",
    )
    args = parser.parse_args()

    repo_root = Path.cwd()
    summary_path = Path(args.summary) if args.summary else None
    errors: list[str] = []

    if args.base:
        mono_errors = check_monotonic_against_base(repo_root, args.base)
        if not mono_errors:
            print(f"check-ratchets: monotonicity vs '{args.base}' ok")
        errors.extend(mono_errors)

    if not args.monotonic_only:
        if args.test262_only:
            errors.extend(check_test262_ratchet(repo_root, summary_path=summary_path))
        elif args.test262_builtins_only:
            errors.extend(check_test262_builtins_ratchet(repo_root, summary_path=summary_path))
        else:
            errors.extend(check_wpt_ratchet(repo_root, summary_path=summary_path))
            errors.extend(check_aot_ratchet(repo_root, summary_path=summary_path))
            if args.test262:
                errors.extend(check_test262_ratchet(repo_root, summary_path=summary_path))
            if args.test262_builtins:
                errors.extend(check_test262_builtins_ratchet(repo_root, summary_path=summary_path))

    if errors:
        for err in errors:
            print(f"FAIL: {err}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
