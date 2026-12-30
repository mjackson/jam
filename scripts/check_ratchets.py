#!/usr/bin/env python3
"""Monotonic anti-cheat ratchet verifier for Jam.

Enforces two invariants:
  1. Runtime verification:
     - `tools/wpt/ratchet.json` floors against `.cache/jam-wpt --json`
     - `tools/aot_conformance/ratchet.json` floors against `.cache/jam-aot-conformance --json`
  2. Monotonicity vs `--base <git-ref>` (used in CI on PRs):
     - `scripts/check_c.py` `MAX_FIRST_PARTY_C_LOC` and every `PER_FILE_MAX_LOC`
       ceiling may only stay flat or decrease.
     - `tools/wpt/ratchet.json` pass floors may only stay flat or increase, and
       `max_xfail_files` ceilings may only stay flat or decrease.
     - `tools/aot_conformance/ratchet.json` `min_*` floors may only stay flat or
       increase, and `max_*` ceilings may only stay flat or decrease.
"""

from __future__ import annotations

import argparse
import ast
import json
from pathlib import Path
import subprocess
import sys
from typing import Any


def _load_json(path: Path) -> dict[str, Any]:
    return json.loads(path.read_text(encoding="utf-8"))


def _git_show(ref: str, rel_path: str) -> str | None:
    proc = subprocess.run(
        ["git", "show", f"{ref}:{rel_path}"],
        capture_output=True,
        text=True,
        check=False,
    )
    if proc.returncode != 0:
        return None
    return proc.stdout


def _extract_check_c_ceilings(src: str) -> tuple[int | None, dict[str, int]]:
    tree = ast.parse(src)
    total_cap: int | None = None
    per_file: dict[str, int] = {}
    for node in tree.body:
        if isinstance(node, ast.AnnAssign) and isinstance(node.target, ast.Name):
            name = node.target.id
            if name == "MAX_FIRST_PARTY_C_LOC" and node.value is not None:
                total_cap = int(ast.literal_eval(node.value))
            elif name == "PER_FILE_MAX_LOC" and node.value is not None:
                per_file = {
                    str(k): int(v) for k, v in ast.literal_eval(node.value).items()
                }
        elif isinstance(node, ast.Assign) and len(node.targets) == 1 and isinstance(node.targets[0], ast.Name):
            name = node.targets[0].id
            if name == "MAX_FIRST_PARTY_C_LOC":
                total_cap = int(ast.literal_eval(node.value))
            elif name == "PER_FILE_MAX_LOC":
                per_file = {
                    str(k): int(v) for k, v in ast.literal_eval(node.value).items()
                }
    return total_cap, per_file


def check_monotonic_against_base(repo_root: Path, base_ref: str) -> list[str]:
    errors: list[str] = []

    # 1. C LOC ceilings in scripts/check_c.py
    base_c_src = _git_show(base_ref, "scripts/check_c.py")
    if base_c_src is not None:
        base_total, base_per_file = _extract_check_c_ceilings(base_c_src)
        cur_src = (repo_root / "scripts" / "check_c.py").read_text(encoding="utf-8")
        cur_total, cur_per_file = _extract_check_c_ceilings(cur_src)
        if base_total is not None and cur_total is not None and cur_total > base_total:
            errors.append(
                f"check_c.py MAX_FIRST_PARTY_C_LOC increased: {base_total} -> {cur_total}"
            )
        for rel, bcap in base_per_file.items():
            if rel in cur_per_file and cur_per_file[rel] > bcap:
                errors.append(
                    f"check_c.py PER_FILE_MAX_LOC['{rel}'] increased: {bcap} -> {cur_per_file[rel]}"
                )

    # 2. WPT ratchet floors
    base_wpt_raw = _git_show(base_ref, "tools/wpt/ratchet.json")
    if base_wpt_raw is not None:
        base_wpt = json.loads(base_wpt_raw)
        cur_wpt = _load_json(repo_root / "tools" / "wpt" / "ratchet.json")
        for key in ("min_total_pass_files", "min_total_pass_subtests"):
            if cur_wpt[key] < base_wpt[key]:
                errors.append(f"tools/wpt/ratchet.json {key} lowered: {base_wpt[key]} -> {cur_wpt[key]}")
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

    # 3. AOT ratchet floors
    base_aot_raw = _git_show(base_ref, "tools/aot_conformance/ratchet.json")
    if base_aot_raw is not None:
        base_aot = json.loads(base_aot_raw)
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

    return errors


def _run_json_tool(cmd: list[str]) -> tuple[int, dict[str, Any], str]:
    proc = subprocess.run(cmd, capture_output=True, text=True, check=False)
    try:
        data = json.loads(proc.stdout)
    except json.JSONDecodeError as exc:
        return proc.returncode, {}, f"invalid JSON from {' '.join(cmd)}: {exc}\nstdout={proc.stdout}\nstderr={proc.stderr}"
    return proc.returncode, data, proc.stderr


def check_wpt_ratchet(repo_root: Path) -> list[str]:
    errors: list[str] = []
    ratchet = _load_json(repo_root / "tools" / "wpt" / "ratchet.json")
    rc, report, stderr = _run_json_tool([str(repo_root / ".cache" / "jam-wpt"), "--json"])
    if not report:
        return [f"jam-wpt failed: {stderr}"]
    if rc != 0 or not report.get("ok", False):
        errors.append(
            f"jam-wpt reported failures (rc={rc}, ok={report.get('ok')}, "
            f"files_failed={report.get('files_failed')}, unclassified={report.get('unclassified')})"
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


def check_aot_ratchet(repo_root: Path) -> list[str]:
    errors: list[str] = []
    ratchet = _load_json(repo_root / "tools" / "aot_conformance" / "ratchet.json")
    rc, report, stderr = _run_json_tool([str(repo_root / ".cache" / "jam-aot-conformance"), "--json"])
    if not report:
        return [f"jam-aot-conformance failed: {stderr}"]
    if rc != 0:
        errors.append(
            f"jam-aot-conformance failed (rc={rc}, failed={report.get('failed')}, "
            f"target_failed={report.get('target_failed')}, drift='{report.get('drift_error')}', "
            f"budget='{report.get('budget_error')}')"
        )
    passed = int(report.get("passed", 0))
    failed = int(report.get("failed", 0))
    aot = int(report.get("aot", 0))
    thunk = int(report.get("hybrid_thunk", 0))
    hybrid = int(report.get("hybrid", 0))

    if failed != 0:
        errors.append(f"AOT differential conformance has {failed} failing case(s)")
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


def main() -> int:
    parser = argparse.ArgumentParser(description="Verify Jam monotonic C, WPT, and AOT ratchets.")
    parser.add_argument("--base", default=None, help="Git ref to enforce monotonic ratchet rules against")
    parser.add_argument("--monotonic-only", action="store_true", help="Only run git --base monotonicity check")
    args = parser.parse_args()

    repo_root = Path.cwd()
    errors: list[str] = []

    if args.base:
        mono_errors = check_monotonic_against_base(repo_root, args.base)
        if not mono_errors:
            print(f"check-ratchets: monotonicity vs '{args.base}' ok")
        errors.extend(mono_errors)

    if not args.monotonic_only:
        errors.extend(check_wpt_ratchet(repo_root))
        errors.extend(check_aot_ratchet(repo_root))

    if errors:
        for err in errors:
            print(f"FAIL: {err}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
