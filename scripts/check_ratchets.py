#!/usr/bin/env python3
"""Monotonic anti-cheat ratchet verifier for Jam.

Enforces two invariants:
  1. Runtime verification:
     - `tools/wpt/ratchet.json` floors against `.cache/jam-wpt --json`
     - `tools/aot_conformance/ratchet.json` floors against `.cache/jam-aot-conformance --json`
  2. Monotonicity vs `--base <git-ref>` (used locally via `make verify` and in CI on `main` pushes and PRs):
     - Hard-fails if `<git-ref>` cannot be resolved locally (prevents shallow-clone no-ops).
     - `scripts/check_c.py` `MAX_FIRST_PARTY_C_LOC` ceiling may only stay flat or
       decrease.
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
import ast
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


def _extract_check_c_max_loc(src: str) -> tuple[int | None, str | None]:
    """Extract the single top-level integer literal `MAX_FIRST_PARTY_C_LOC`.

    Rejects missing, duplicated, non-literal, bool, augmented, deleted, or nested
    assignments/mutations anywhere in the AST.
    """
    tree = ast.parse(src)
    top_level_ids = {id(node) for node in tree.body}
    writes: list[ast.AST] = []

    for node in ast.walk(tree):
        if isinstance(node, ast.Name) and node.id == "MAX_FIRST_PARTY_C_LOC":
            if isinstance(node.ctx, (ast.Store, ast.Del)):
                writes.append(node)

    if not writes:
        return None, "missing top-level MAX_FIRST_PARTY_C_LOC"
    if len(writes) > 1:
        return None, "multiple assignments/mutations to MAX_FIRST_PARTY_C_LOC"

    for node in tree.body:
        if id(node) not in top_level_ids:
            continue
        target: ast.AST | None = None
        val: ast.AST | None = None
        if isinstance(node, ast.AnnAssign) and isinstance(node.target, ast.Name):
            target = node.target
            val = node.value
        elif isinstance(node, ast.Assign) and len(node.targets) == 1 and isinstance(node.targets[0], ast.Name):
            target = node.targets[0]
            val = node.value
        if target is not None and target.id == "MAX_FIRST_PARTY_C_LOC":
            if val is None:
                return None, "MAX_FIRST_PARTY_C_LOC has no assigned value"
            try:
                evaluated = ast.literal_eval(val)
            except (ValueError, TypeError, SyntaxError, MemoryError, RecursionError) as exc:
                return None, f"MAX_FIRST_PARTY_C_LOC is not an integer literal: {exc}"
            if type(evaluated) is not int:
                return None, f"MAX_FIRST_PARTY_C_LOC must be an int literal, got {type(evaluated).__name__}"
            return evaluated, None

    return None, "MAX_FIRST_PARTY_C_LOC must be a single top-level Assign/AnnAssign"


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

    # 1. Total C LOC ceiling in scripts/check_c.py (must always exist in base_ref).
    if not _git_path_exists(base_sha, "scripts/check_c.py"):
        errors.append(f"scripts/check_c.py missing from base commit '{base_sha}'")
    else:
        base_total, base_err = _extract_check_c_max_loc(
            _git_show_required(base_sha, "scripts/check_c.py")
        )
        cur_total, cur_err = _extract_check_c_max_loc(
            (repo_root / "scripts" / "check_c.py").read_text(encoding="utf-8")
        )
        if base_err is not None or base_total is None:
            errors.append(f"base scripts/check_c.py: {base_err or 'missing MAX_FIRST_PARTY_C_LOC'}")
        if cur_err is not None or cur_total is None:
            errors.append(f"scripts/check_c.py: {cur_err or 'missing MAX_FIRST_PARTY_C_LOC'}")
        elif base_total is not None and cur_total > base_total:
            errors.append(
                f"check_c.py MAX_FIRST_PARTY_C_LOC increased: {base_total} -> {cur_total}"
            )

    # 2. WPT ratchet floors + manifest entry monotonicity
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

    # 3. AOT ratchet floors + manifest case/target monotonicity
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
                b_items = {str(x["path"]): str(x["tier"]) for x in base_m.get(section, [])}
                c_items = {str(x["path"]): str(x["tier"]) for x in cur_m.get(section, [])}
                for path, btier in b_items.items():
                    if path not in c_items:
                        errors.append(
                            f"tools/aot_conformance/manifest.json removed {section} entry '{path}'"
                        )
                    elif AOT_TIER_RANK.get(c_items[path], -1) < AOT_TIER_RANK.get(btier, 0):
                        errors.append(
                            f"tools/aot_conformance/manifest.json downgraded {section} '{path}': "
                            f"{btier} -> {c_items[path]}"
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
