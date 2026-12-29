#!/usr/bin/env python3
"""Compare complete parser and file-local binder traces across pinned TypeScript 7.1.2 fixtures."""

from __future__ import annotations

import json
from pathlib import Path
import shutil
import sys
import tempfile
from typing import Any

for _p in (
    str(Path(__file__).resolve().parents[3] / "scripts"),
    str(Path(__file__).resolve().parent),
):
    if _p not in sys.path:
        sys.path.insert(0, _p)
from driver import TIMEOUT_SEC, build_driver, sources  # noqa: E402
from jam_lib.common import run_checked  # noqa: E402
from upstream import REVISION, build_reference, git  # noqa: E402

ROOT = "tsc/testdata/tests/cases/"


def _run(
    cmd: str, args: list[str], payload: str | None, count: int
) -> list[dict[str, Any]]:
    raw = run_checked(
        [cmd, *args],
        input_bytes=payload.encode("utf-8") if payload is not None else None,
        timeout=TIMEOUT_SEC,
        fallback_stdout=False,
        max_err_chars=400,
    )
    trimmed = raw.decode("utf-8", errors="replace").rstrip("\n")
    rows = [json.loads(line) for line in trimmed.split("\n")] if trimmed else []
    if len(rows) != count:
        raise AssertionError(f"row count mismatch: expected {count}, got {len(rows)}")
    return rows


def _mismatch(expected: str, actual: str, sort_lines: bool) -> dict[str, Any] | None:
    if expected == actual:
        return None
    a = expected.rstrip().split("\n")
    b = actual.rstrip().split("\n")
    if sort_lines:
        a.sort()
        b.sort()
    for i in range(max(len(a), len(b))):
        want = a[i] if i < len(a) else None
        got = b[i] if i < len(b) else None
        if want != got:
            return {
                "line": i + 1,
                "want": want[:300] if want is not None else None,
                "got": got[:300] if got is not None else None,
            }
    return None


def main(argv: list[str]) -> int:
    details = "--details" in argv
    listing = git("ls-tree", "-rz", REVISION, ROOT + "compiler", ROOT + "conformance")
    cases: list[dict[str, str]] = []
    for line in listing.split("\0"):
        if not line or "\t" not in line:
            continue
        meta, file_path = line.split("\t", 1)
        if not (file_path.endswith(".ts") or file_path.endswith(".tsx")):
            continue
        cases.append({"id": meta.split(" ")[2], "path": file_path[len(ROOT) :]})

    conformance_count = sum(1 for c in cases if c["path"].startswith("conformance/"))
    compiler_count = sum(1 for c in cases if c["path"].startswith("compiler/"))
    if conformance_count != 5948:
        raise AssertionError(f"expected 5948 conformance fixtures, got {conformance_count}")
    if compiler_count != 7265:
        raise AssertionError(f"expected 7265 compiler fixtures, got {compiler_count}")

    results_dir = Path(".cache/ts-corpus").resolve()
    results_dir.mkdir(parents=True, exist_ok=True)
    work = Path(tempfile.mkdtemp(prefix="work-", dir=results_dir))
    input_file = work / "units.json"
    failures: list[dict[str, Any]] = []
    mismatches: list[dict[str, Any]] = []
    invalid: set[str] = set()
    totals: dict[str, int] = {
        "inputs": 0,
        "files": 0,
        "syntax": 0,
        "bindings": 0,
        "both": 0,
        "excluded": 0,
        "invalidEncoding": 0,
        "empty": 0,
        "limits": 0,
        "failures": 0,
    }

    def candidate(binary: str, units: list[dict[str, Any]]) -> list[dict[str, Any]]:
        if not units:
            return []
        input_file.write_text(
            json.dumps([[u["name"], u["source"]] for u in units]), encoding="utf-8"
        )
        try:
            return _run(binary, ["--corpus", str(input_file)], None, len(units))
        except Exception as exc:
            failures.append({"first": units[0]["path"], "size": len(units), "reason": str(exc)})
            if len(units) == 1:
                return [{"error": str(exc)}]
            pivot = len(units) // 2
            return candidate(binary, units[:pivot]) + candidate(binary, units[pivot:])

    def compare(batch: list[dict[str, str]], oracle: str, binary: str) -> None:
        expected = _run(oracle, [], json.dumps(sources(batch, invalid)), len(batch))
        units: list[dict[str, Any]] = []
        for i, test in enumerate(expected):
            if test["path"] != batch[i]["path"]:
                raise AssertionError(f"path mismatch: {test['path']} != {batch[i]['path']}")
            if test.get("error"):
                raise RuntimeError(f"Reference error in {test['path']}: {test['error']}")
            if test["path"] in invalid:
                continue
            for file_entry in test["files"]:
                if not file_entry.get("excluded"):
                    units.append({**file_entry, "path": test["path"]})

        actual = candidate(binary, units)
        at = 0
        for test in expected:
            if test["path"] in invalid:
                totals["inputs"] += 1
                totals["invalidEncoding"] += 1
                continue
            status: list[str] = []
            for file_entry in test["files"]:
                name = file_entry["name"]
                if file_entry.get("excluded"):
                    totals["excluded"] += 1
                    continue
                row = actual[at]
                at += 1
                result: dict[str, Any] = {"name": name}
                totals["files"] += 1
                if row.get("error"):
                    result["error"] = row["error"]
                    totals["failures"] += 1
                elif "limit" in row:
                    result["limit"] = row["limit"]
                    totals["limits"] += 1
                else:
                    result["syntax"] = _mismatch(file_entry["syntax"], row["syntax"], False)
                    result["bindings"] = _mismatch(file_entry["bindings"], row["bindings"], True)

                if row.get("error"):
                    code = "!"
                elif "limit" in row:
                    code = "L"
                elif result.get("syntax") and result.get("bindings"):
                    code = "X"
                elif result.get("syntax"):
                    code = "P"
                elif result.get("bindings"):
                    code = "B"
                else:
                    code = "."

                status.append(code)
                if code in (".", "B"):
                    totals["syntax"] += 1
                if code in (".", "P"):
                    totals["bindings"] += 1
                if code == ".":
                    totals["both"] += 1
                if code != ".":
                    mismatches.append({"path": test["path"], "code": code, "result": result})
                    if details:
                        print(test["path"], json.dumps(result), file=sys.stderr)
            if not status:
                totals["empty"] += 1
            totals["inputs"] += 1
        if at != len(actual):
            raise AssertionError(f"result cursor mismatch: {at} != {len(actual)}")

    try:
        oracle = build_reference("corpus")
        binary = build_driver()
        for i in range(0, len(cases), 128):
            compare(cases[i : i + 128], oracle, binary)
        summary = {
            **totals,
            "matchingFixtures": (
                totals["inputs"]
                - totals["empty"]
                - totals["invalidEncoding"]
                - len(mismatches)
            ),
        }
        print("TS 7.1.2 Corpus", summary)
        if failures:
            raise RuntimeError(f"Compiler process failures: {json.dumps(failures[-5:])}")
        if mismatches:
            raise RuntimeError(
                f"Corpus mismatches ({len(mismatches)}): {json.dumps(mismatches[:10])}"
            )
    finally:
        shutil.rmtree(work, ignore_errors=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
