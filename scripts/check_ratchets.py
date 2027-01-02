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
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import subprocess
import sys
from typing import Any

WPT_STATUS_RANK = {"skip": 0, "xfail": 1, "pass": 2}
AOT_TIER_RANK = {"hybrid": 0, "hybrid_thunk": 1, "aot": 2}

# Exact Test262 cases excluded strictly for Jam's closed-world ESM dialect rules
# (banned eval / new Function / with, or mutating frozen built-in prototypes).
# Removals from `tools/aot_conformance/test262_manifest.json` are permitted ONLY
# for exact keys listed here and only while total case count stays >= base.
DIALECT_EXCLUDED_TEST262: dict[str, str] = {
    ".cache/test262/test/language/eval-code/direct/cptn-nrml-empty-while.js": "eval",
    ".cache/test262/test/language/eval-code/direct/lex-env-no-init-let.js": "eval",
    ".cache/test262/test/language/eval-code/direct/super-call-arrow.js": "eval",
    ".cache/test262/test/language/eval-code/direct/var-env-var-strict-source.js": "eval",
    ".cache/test262/test/language/eval-code/indirect/cptn-nrml-empty-block.js": "eval",
    ".cache/test262/test/language/eval-code/indirect/lex-env-no-init-cls.js": "eval",
    ".cache/test262/test/language/eval-code/indirect/parse-failure-4.js": "eval",
    ".cache/test262/test/language/eval-code/indirect/var-env-lower-lex-non-strict.js": "eval",
    ".cache/test262/test/language/expressions/addition/S11.6.1_A1.js": "eval",
    ".cache/test262/test/language/expressions/bitwise-and/S11.10.1_A1.js": "eval",
    ".cache/test262/test/language/expressions/bitwise-not/S11.4.8_A1.js": "eval",
    ".cache/test262/test/language/expressions/bitwise-or/S11.10.3_A1.js": "eval",
    ".cache/test262/test/language/expressions/bitwise-xor/S11.10.2_A1.js": "eval",
    ".cache/test262/test/language/expressions/comma/S11.14_A1.js": "eval",
    ".cache/test262/test/language/expressions/compound-assignment/11.13.2-1-s.js": "eval",
    ".cache/test262/test/language/expressions/concatenation/S9.8_A1_T2.js": "eval",
    ".cache/test262/test/language/expressions/conditional/S11.12_A1.js": "eval",
    ".cache/test262/test/language/expressions/delete/11.4.1-4.a-10.js": "frozen-builtin-mutation",
    ".cache/test262/test/language/expressions/division/S11.5.2_A1.js": "eval",
    ".cache/test262/test/language/expressions/does-not-equals/S11.9.2_A1.js": "eval",
    ".cache/test262/test/language/expressions/equals/S11.9.1_A1.js": "eval",
    ".cache/test262/test/language/expressions/greater-than-or-equal/S11.8.4_A1.js": "eval",
    ".cache/test262/test/language/expressions/grouping/S11.1.6_A1.js": "eval",
    ".cache/test262/test/language/expressions/in/S11.8.7_A1.js": "eval",
    ".cache/test262/test/language/expressions/instanceof/S11.8.6_A1.js": "eval",
    ".cache/test262/test/language/expressions/instanceof/S15.3.5.3_A2_T2.js": "new-function",
    ".cache/test262/test/language/expressions/left-shift/S11.7.1_A1.js": "eval",
    ".cache/test262/test/language/expressions/less-than/S11.8.1_A1.js": "eval",
    ".cache/test262/test/language/expressions/logical-and/S11.11.1_A1.js": "eval",
    ".cache/test262/test/language/expressions/logical-not/S11.4.9_A1.js": "eval",
    ".cache/test262/test/language/expressions/logical-or/S11.11.2_A1.js": "eval",
    ".cache/test262/test/language/expressions/modulus/S11.5.3_A1.js": "eval",
    ".cache/test262/test/language/expressions/multiplication/S11.5.1_A1.js": "eval",
    ".cache/test262/test/language/expressions/new/S11.2.2_A1.1.js": "eval",
    ".cache/test262/test/language/expressions/object/11.1.5_4-4-a-3.js": "eval",
    ".cache/test262/test/language/expressions/property-accessors/S11.2.1_A1.1.js": "eval",
    ".cache/test262/test/language/expressions/right-shift/S11.7.2_A1.js": "eval",
    ".cache/test262/test/language/expressions/strict-does-not-equals/S11.9.5_A1.js": "eval",
    ".cache/test262/test/language/expressions/strict-equals/S11.9.4_A1.js": "eval",
    ".cache/test262/test/language/expressions/subtraction/S11.6.2_A1.js": "eval",
    ".cache/test262/test/language/expressions/tagged-template/cache-differing-expressions-new-function.js": "new-function",
    ".cache/test262/test/language/expressions/this/S11.1.1_A4.2.js": "eval",
    ".cache/test262/test/language/expressions/typeof/native-call.js": "new-function",
    ".cache/test262/test/language/expressions/unary-minus/S11.4.7_A1.js": "eval",
    ".cache/test262/test/language/expressions/unsigned-right-shift/S11.7.3_A1.js": "eval",
    ".cache/test262/test/language/expressions/void/S11.4.2_A1.js": "eval",
    ".cache/test262/test/language/function-code/10.4.3-1-15-s.js": "new-function",
    ".cache/test262/test/language/literals/regexp/7.8.5-1.js": "eval",
    ".cache/test262/test/language/literals/regexp/S7.8.5_A2.3_T6.js": "eval",
    ".cache/test262/test/language/statements/async-function/cptn-decl.js": "eval",
    ".cache/test262/test/language/statements/const/cptn-value.js": "eval",
    ".cache/test262/test/language/statements/continue/S12.7_A7.js": "eval",
    ".cache/test262/test/language/statements/do-while/cptn-normal.js": "eval",
    ".cache/test262/test/language/statements/expression/S12.4_A2_T2.js": "eval",
    ".cache/test262/test/language/statements/for-in/cptn-expr-abrupt-empty.js": "eval",
    ".cache/test262/test/language/statements/function/13.0-12-s.js": "new-function",
    ".cache/test262/test/language/statements/labeled/cptn-break.js": "eval",
    ".cache/test262/test/language/statements/let/cptn-value.js": "eval",
    ".cache/test262/test/language/statements/switch/cptn-abrupt-empty.js": "eval",
    ".cache/test262/test/language/statements/switch/cptn-dflt-abrupt-empty.js": "eval",
    ".cache/test262/test/language/statements/switch/cptn-dflt-fall-thru-nrml.js": "eval",
    ".cache/test262/test/language/statements/switch/cptn-no-dflt-match-final.js": "eval",
    ".cache/test262/test/language/statements/try/cptn-finally-empty-continue.js": "eval",
    ".cache/test262/test/language/statements/variable/12.2.1-16-s.js": "new-function",
    ".cache/test262/test/language/statements/while/cptn-no-iter.js": "eval",
    ".cache/test262/test/language/statements/with/let-identifier-with-newline.js": "with",
    ".cache/test262/test/language/types/string/S8.4_A7.4.js": "eval",
}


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
        allowed_removals: dict[str, str] | None = None,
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
        if allowed_removals and len(cur_entries) < len(base_entries):
            errors.append(
                f"{manifest_rel} shrank {section} count: {len(base_entries)} -> {len(cur_entries)}"
            )
        for path, b_item in b_map.items():
            if path not in c_map:
                if allowed_removals and path in allowed_removals:
                    continue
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
            allowed_removals=DIALECT_EXCLUDED_TEST262,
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


def _default_jobs() -> int:
    return max(1, min(os.cpu_count() or 2, 6))


def _run_json_tool(cmd: list[str]) -> tuple[int, dict[str, Any], str]:
    proc = subprocess.run(cmd, capture_output=True, text=True, check=False)
    try:
        data = json.loads(proc.stdout)
    except json.JSONDecodeError as exc:
        return proc.returncode, {}, f"invalid JSON from {' '.join(cmd)}: {exc}\nstdout={proc.stdout}\nstderr={proc.stderr}"
    return proc.returncode, data, proc.stderr


def _run_wpt_parallel(repo_root: Path, jobs: int) -> tuple[int, dict[str, Any], str]:
    wpt_bin = str(repo_root / ".cache" / "jam-wpt")
    manifest = _load_json(repo_root / "tools" / "wpt" / "manifest.json")
    manifest_suites = manifest.get("suites", [])
    if jobs <= 1 or len(manifest_suites) <= 1:
        return _run_json_tool([wpt_bin, "--json"])

    # Schedule largest active suites first (LPT) so heavy suites like webcrypto/streams
    # start immediately instead of trailing at the end of the pool.
    indexed_suites: list[tuple[int, str, int]] = []
    for idx, suite in enumerate(manifest_suites):
        name = str(suite.get("name", ""))
        active = sum(1 for e in suite.get("entries", []) if e.get("status") != "skip")
        indexed_suites.append((idx, name, active))
    work_order = sorted(indexed_suites, key=lambda item: (-item[2], item[0]))

    def _run_suite(item: tuple[int, str, int]) -> tuple[int, int, dict[str, Any], str]:
        idx, name, _active = item
        cmd = [wpt_bin, "--suite", name, "--json"]
        if idx != 0:
            cmd.append("--no-drift")
        rc, rep, err = _run_json_tool(cmd)
        return idx, rc, rep, err

    per_suite: dict[int, tuple[int, dict[str, Any], str]] = {}
    with ThreadPoolExecutor(max_workers=min(jobs, len(work_order))) as executor:
        for idx, rc, rep, err in executor.map(_run_suite, work_order):
            per_suite[idx] = (rc, rep, err)

    merged_suites: list[dict[str, Any]] = []
    merged_entries: list[dict[str, Any]] = []
    unclassified: list[str] = []
    tot_files = tot_pass = tot_xfail = tot_skip = tot_failed = 0
    tot_sub_pass = tot_sub_fail = tot_sub_total = tot_dur = 0
    any_nonzero = False

    for idx in range(len(manifest_suites)):
        rc, rep, err = per_suite[idx]
        if not rep:
            return rc or 1, {}, err
        if rc != 0:
            any_nonzero = True
        if idx == 0:
            unclassified = list(rep.get("unclassified", []))
        merged_suites.extend(rep.get("suites", []))
        merged_entries.extend(rep.get("entries", []))
        tot_files += int(rep.get("files_total", 0))
        tot_pass += int(rep.get("files_pass", 0))
        tot_xfail += int(rep.get("files_xfail", 0))
        tot_skip += int(rep.get("files_skip", 0))
        tot_failed += int(rep.get("files_failed", 0))
        tot_sub_pass += int(rep.get("subtests_passed", 0))
        tot_sub_fail += int(rep.get("subtests_failed", 0))
        tot_sub_total += int(rep.get("subtests_total", 0))
        tot_dur += int(rep.get("duration_ms", 0))

    merged_ok = (tot_failed == 0) and (len(unclassified) == 0) and (not any_nonzero)
    merged: dict[str, Any] = {
        "ok": merged_ok,
        "files_total": tot_files,
        "files_pass": tot_pass,
        "files_xfail": tot_xfail,
        "files_skip": tot_skip,
        "files_failed": tot_failed,
        "subtests_passed": tot_sub_pass,
        "subtests_failed": tot_sub_fail,
        "subtests_total": tot_sub_total,
        "duration_ms": tot_dur,
        "suites": merged_suites,
        "unclassified": unclassified,
        "entries": merged_entries,
    }
    return (0 if merged_ok else 1), merged, ""


def _check_manifest_budgets(manifest: dict[str, Any], aot: int, thunk: int, hybrid: int) -> str:
    budgets = manifest.get("budgets")
    if not isinstance(budgets, dict):
        return ""
    min_aot = int(budgets.get("min_aot", 0))
    max_thunk = int(budgets.get("max_hybrid_thunk", 0))
    max_hybrid = int(budgets.get("max_hybrid", 0))
    if aot < min_aot:
        return f"budget regression: aot={aot} < min_aot={min_aot}"
    if thunk > max_thunk:
        return f"budget regression: hybrid_thunk={thunk} > max_hybrid_thunk={max_thunk}"
    if hybrid > max_hybrid:
        return f"budget regression: hybrid={hybrid} > max_hybrid={max_hybrid}"
    if aot > min_aot:
        return f"unrecorded budget improvement: aot={aot} > min_aot={min_aot} (tighten manifest.json or pass --allow-upgrades)"
    if thunk < max_thunk:
        return f"unrecorded budget improvement: hybrid_thunk={thunk} < max_hybrid_thunk={max_thunk} (tighten manifest.json or pass --allow-upgrades)"
    if hybrid < max_hybrid:
        return f"unrecorded budget improvement: hybrid={hybrid} < max_hybrid={max_hybrid} (tighten manifest.json or pass --allow-upgrades)"
    return ""


def _run_aot_sharded(
    repo_root: Path,
    manifest_rel: str,
    extra_args: list[str],
    jobs: int,
) -> tuple[int, dict[str, Any], str]:
    aot_bin = str(repo_root / ".cache" / "jam-aot-conformance")
    manifest = _load_json(repo_root / manifest_rel)
    total_cases = len(manifest.get("cases", []))
    n_shards = min(jobs, max(1, total_cases))
    if n_shards <= 1:
        return _run_json_tool([aot_bin, *extra_args, "--json"])

    def _run_shard(shard_idx: int) -> tuple[int, int, dict[str, Any], str]:
        cmd = [aot_bin, *extra_args, "--shard", f"{shard_idx}/{n_shards}", "--json"]
        rc, rep, err = _run_json_tool(cmd)
        return shard_idx, rc, rep, err

    shard_reports: dict[int, tuple[int, dict[str, Any], str]] = {}
    with ThreadPoolExecutor(max_workers=n_shards) as executor:
        for shard_idx, rc, rep, err in executor.map(_run_shard, range(n_shards)):
            shard_reports[shard_idx] = (rc, rep, err)

    passed = failed = target_failed = aot = thunk = hybrid = upgraded = 0
    drift_error = ""
    any_nonzero = False
    ordered_results: list[dict[str, Any] | None] = [None] * total_cases
    overflow_results: list[dict[str, Any]] = []

    for shard_idx in range(n_shards):
        rc, rep, err = shard_reports[shard_idx]
        if not rep:
            return rc or 1, {}, err
        if rc != 0:
            any_nonzero = True
        passed += int(rep.get("passed", 0))
        failed += int(rep.get("failed", 0))
        if shard_idx == 0:
            target_failed = int(rep.get("target_failed", 0))
            drift_error = str(rep.get("drift_error", ""))
        aot += int(rep.get("aot", 0))
        thunk += int(rep.get("hybrid_thunk", 0))
        hybrid += int(rep.get("hybrid", 0))
        upgraded += int(rep.get("upgraded", 0))
        for local_i, r in enumerate(rep.get("results", [])):
            global_i = shard_idx + local_i * n_shards
            if global_i < total_cases:
                ordered_results[global_i] = r
            else:
                overflow_results.append(r)

    results = [r for r in ordered_results if r is not None] + overflow_results
    budget_error = _check_manifest_budgets(manifest, aot, thunk, hybrid)
    has_err = any_nonzero or failed > 0 or target_failed > 0 or bool(drift_error) or bool(budget_error)
    merged: dict[str, Any] = {
        "passed": passed,
        "failed": failed,
        "target_failed": target_failed,
        "aot": aot,
        "hybrid_thunk": thunk,
        "hybrid": hybrid,
        "upgraded": upgraded,
        "drift_error": drift_error,
        "budget_error": budget_error,
        "results": results,
    }
    return (1 if has_err else 0), merged, ""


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


def check_wpt_ratchet(
    repo_root: Path, *, summary_path: Path | None = None, jobs: int = 1
) -> list[str]:
    errors: list[str] = []
    ratchet = _load_json(repo_root / "tools" / "wpt" / "ratchet.json")
    rc, report, stderr = _run_wpt_parallel(repo_root, jobs)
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


def check_aot_ratchet(
    repo_root: Path, *, summary_path: Path | None = None, jobs: int = 1
) -> list[str]:
    errors: list[str] = []
    ratchet = _load_json(repo_root / "tools" / "aot_conformance" / "ratchet.json")
    rc, report, stderr = _run_aot_sharded(
        repo_root, "tools/aot_conformance/manifest.json", [], jobs
    )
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


def check_test262_ratchet(
    repo_root: Path, *, summary_path: Path | None = None, jobs: int = 1
) -> list[str]:
    errors: list[str] = []
    ratchet = _load_json(repo_root / "tools" / "aot_conformance" / "test262_ratchet.json")
    expected_failures = {str(p) for p in ratchet.get("expected_failures", [])}
    rc, report, stderr = _run_aot_sharded(
        repo_root,
        "tools/aot_conformance/test262_manifest.json",
        ["--manifest", "tools/aot_conformance/test262_manifest.json", "--no-drift"],
        jobs,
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


def run_aot_fuzz_parallel(
    repo_root: Path,
    *,
    trials: int,
    seed: int = 1,
    include_unicode: bool = False,
    jobs: int = 1,
) -> list[str]:
    if trials <= 0:
        return []
    aot_bin = str(repo_root / ".cache" / "jam-aot-conformance")
    n_shards = min(max(1, jobs), trials)
    base_cmd = [aot_bin, "--fuzz-trials", str(trials), "--seed", str(seed)]
    if include_unicode:
        base_cmd.append("--fuzz-unicode")

    def _run_shard(shard_idx: int) -> tuple[int, int, dict[str, Any], str]:
        cmd = [*base_cmd, "--json"]
        if n_shards > 1:
            cmd.extend(["--shard", f"{shard_idx}/{n_shards}"])
        rc, rep, err = _run_json_tool(cmd)
        return shard_idx, rc, rep, err

    shard_reports: dict[int, tuple[int, dict[str, Any], str]] = {}
    if n_shards == 1:
        _, rc, rep, err = _run_shard(0)
        shard_reports[0] = (rc, rep, err)
    else:
        with ThreadPoolExecutor(max_workers=n_shards) as executor:
            for shard_idx, rc, rep, err in executor.map(_run_shard, range(n_shards)):
                shard_reports[shard_idx] = (rc, rep, err)

    passed = failed = aot = thunk = hybrid = err_cnt = omitted = 0
    failures: list[dict[str, Any]] = []
    any_nonzero = False
    for shard_idx in range(n_shards):
        rc, rep, err = shard_reports[shard_idx]
        if not rep:
            return [f"jam-aot-conformance fuzz shard {shard_idx}/{n_shards} failed: {err}"]
        if rc != 0:
            any_nonzero = True
        passed += int(rep.get("passed", 0))
        failed += int(rep.get("failed", 0))
        aot += int(rep.get("aot", 0))
        thunk += int(rep.get("hybrid_thunk", 0))
        hybrid += int(rep.get("hybrid", 0))
        err_cnt += int(rep.get("error", 0))
        omitted += int(rep.get("omitted_failures", 0))
        failures.extend(rep.get("failures", []))

    failures.sort(key=lambda f: int(f.get("trial", 0)))
    for f in failures:
        print(
            f"[FUZZ:FAIL] seed={f.get('seed')} trial={f.get('trial')} tier={f.get('tier')} "
            f"variant={f.get('variant')} req={f.get('req')} fp_delta={f.get('fp_delta_bytes')}B :: {f.get('reason')}",
            file=sys.stderr,
        )
        src = str(f.get("source", ""))
        if src:
            print(f"--- reproducer (seed={f.get('seed')}, trial={f.get('trial')}) ---", file=sys.stderr)
            print(src, file=sys.stderr, end="" if src.endswith("\n") else "\n")
            print("--- end reproducer ---", file=sys.stderr)
    if omitted > 0:
        print(f"[FUZZ:NOTE] omitted {omitted} additional failure reproducers", file=sys.stderr)

    uni_tag = "unicode=on" if include_unicode else "unicode=off"
    print(
        f"fuzz summary: seed={seed} trials={passed + failed} {uni_tag} passed={passed} "
        f"failed={failed} aot={aot} hybrid_thunk={thunk} hybrid={hybrid} error={err_cnt}"
    )
    if failed > 0 or any_nonzero or (passed + failed) != trials:
        return [
            f"AOT differential fuzz failed (passed={passed}, failed={failed}, expected_trials={trials})"
        ]
    return []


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
        "--fuzz-trials",
        type=int,
        default=0,
        help="Run N deterministic 3-way AOT differential fuzz trials in parallel",
    )
    parser.add_argument("--fuzz-seed", type=int, default=1, help="Seed for --fuzz-trials (default: 1)")
    parser.add_argument("--fuzz-unicode", action="store_true", help="Include non-ASCII Unicode strings in fuzz trials")
    parser.add_argument("--fuzz-only", action="store_true", help="Only run --fuzz-trials (skip WPT/AOT/Test262 ratchets)")
    parser.add_argument(
        "--jobs",
        type=int,
        default=_default_jobs(),
        help="Max parallel shard workers for WPT, AOT conformance, Test262, and fuzzing",
    )
    parser.add_argument(
        "--summary",
        default=None,
        help="Optional Markdown summary path (e.g., $GITHUB_STEP_SUMMARY) for WPT & AOT reports",
    )
    args = parser.parse_args()
    jobs = max(1, int(args.jobs))

    repo_root = Path.cwd()
    summary_path = Path(args.summary) if args.summary else None
    errors: list[str] = []

    if args.base:
        mono_errors = check_monotonic_against_base(repo_root, args.base)
        if not mono_errors:
            print(f"check-ratchets: monotonicity vs '{args.base}' ok")
        errors.extend(mono_errors)

    if not args.monotonic_only:
        if args.fuzz_only:
            errors.extend(
                run_aot_fuzz_parallel(
                    repo_root,
                    trials=args.fuzz_trials,
                    seed=args.fuzz_seed,
                    include_unicode=args.fuzz_unicode,
                    jobs=jobs,
                )
            )
        elif args.test262_only:
            errors.extend(check_test262_ratchet(repo_root, summary_path=summary_path, jobs=jobs))
        elif args.test262_builtins_only:
            errors.extend(check_test262_builtins_ratchet(repo_root, summary_path=summary_path))
        else:
            errors.extend(check_wpt_ratchet(repo_root, summary_path=summary_path, jobs=jobs))
            errors.extend(check_aot_ratchet(repo_root, summary_path=summary_path, jobs=jobs))
            if args.test262:
                errors.extend(check_test262_ratchet(repo_root, summary_path=summary_path, jobs=jobs))
            if args.test262_builtins:
                errors.extend(check_test262_builtins_ratchet(repo_root, summary_path=summary_path))
            if args.fuzz_trials > 0:
                errors.extend(
                    run_aot_fuzz_parallel(
                        repo_root,
                        trials=args.fuzz_trials,
                        seed=args.fuzz_seed,
                        include_unicode=args.fuzz_unicode,
                        jobs=jobs,
                    )
                )

    if errors:
        for err in errors:
            print(f"FAIL: {err}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
