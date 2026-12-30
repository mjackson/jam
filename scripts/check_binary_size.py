#!/usr/bin/env python3
"""Verify packaged release binary and archive sizes stay within target budgets."""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import sys
import tarfile

_SCRIPTS_DIR = str(Path(__file__).resolve().parent)
if _SCRIPTS_DIR not in sys.path:
    sys.path.insert(0, _SCRIPTS_DIR)

from lib.changes import get_current_version  # noqa: E402
from lib.common import host_target  # noqa: E402

REQUIRED_BUDGET_KEYS: tuple[str, ...] = (
    "baseline_bin_bytes",
    "max_bin_bytes",
    "baseline_archive_bytes",
    "max_archive_bytes",
)


def _format_mib(num_bytes: int) -> str:
    return f"{num_bytes / (1024 * 1024):.2f} MiB"


def _format_delta(current: int, baseline: int) -> str:
    diff = current - baseline
    pct = (diff / baseline * 100.0) if baseline > 0 else 0.0
    sign = "+" if diff >= 0 else ""
    return f"{sign}{diff:,} B ({sign}{pct:.2f}%)"


def _load_target_budget(budgets_path: Path, target: str) -> dict[str, int]:
    try:
        raw = json.loads(budgets_path.read_text(encoding="utf-8"))
    except FileNotFoundError as exc:
        raise RuntimeError(f"Budget file not found: {budgets_path}") from exc
    except json.JSONDecodeError as exc:
        raise RuntimeError(f"Invalid JSON in budget file {budgets_path}: {exc}") from exc

    if not isinstance(raw, dict):
        raise RuntimeError(f"Budget file {budgets_path} must contain a JSON object.")

    extra_top = set(raw.keys()) - {"targets"}
    if extra_top:
        raise RuntimeError(
            f"Unexpected top-level keys in {budgets_path}: {', '.join(sorted(extra_top))}"
        )

    targets = raw.get("targets")
    if not isinstance(targets, dict):
        raise RuntimeError(f"Budget file {budgets_path} missing 'targets' object.")

    entry = targets.get(target)
    if not isinstance(entry, dict):
        known = ", ".join(sorted(targets.keys()))
        raise RuntimeError(
            f"No binary size budget configured for target '{target}' in {budgets_path}. "
            f"Configured targets: {known}"
        )

    extra_entry = set(entry.keys()) - set(REQUIRED_BUDGET_KEYS)
    if extra_entry:
        raise RuntimeError(
            f"Unexpected keys in budget '{target}' ({budgets_path}): "
            f"{', '.join(sorted(extra_entry))}"
        )

    parsed: dict[str, int] = {}
    for key in REQUIRED_BUDGET_KEYS:
        val = entry.get(key)
        if isinstance(val, bool) or not isinstance(val, int) or val <= 0:
            raise RuntimeError(
                f"Budget '{target}.{key}' in {budgets_path} must be a positive integer."
            )
        parsed[key] = val

    if parsed["max_bin_bytes"] < parsed["baseline_bin_bytes"]:
        raise RuntimeError(
            f"Budget '{target}.max_bin_bytes' must be >= baseline_bin_bytes."
        )
    if parsed["max_archive_bytes"] < parsed["baseline_archive_bytes"]:
        raise RuntimeError(
            f"Budget '{target}.max_archive_bytes' must be >= baseline_archive_bytes."
        )
    return parsed


def _is_safe_stem(stem: str) -> bool:
    return bool(stem) and stem not in (".", "..") and "/" not in stem and "\\" not in stem


def _measure_archive(archive_path: Path, expected_stem: str | None) -> tuple[int, int, str]:
    if not archive_path.is_file():
        raise RuntimeError(f"Release archive not found: {archive_path}")
    archive_bytes = archive_path.stat().st_size
    if archive_bytes <= 0:
        raise RuntimeError(f"Release archive is empty: {archive_path}")

    if expected_stem is not None and not _is_safe_stem(expected_stem):
        raise RuntimeError(f"Invalid archive stem derived from {archive_path}: {expected_stem!r}")

    try:
        with tarfile.open(archive_path, "r:gz") as tf:
            members = tf.getmembers()
    except (tarfile.TarError, EOFError, OSError) as exc:
        raise RuntimeError(f"Failed to read release archive {archive_path}: {exc}") from exc

    if expected_stem is not None:
        expected_member = f"{expected_stem}/bin/jam"
        matches = [m for m in members if m.name == expected_member]
        if len(matches) != 1:
            raise RuntimeError(
                f"Expected exactly one '{expected_member}' member in {archive_path}, "
                f"found {len(matches)}."
            )
        member = matches[0]
    else:
        matches = []
        for m in members:
            parts = m.name.split("/")
            if len(parts) == 3 and _is_safe_stem(parts[0]) and parts[1:] == ["bin", "jam"]:
                matches.append(m)
        if len(matches) != 1:
            raise RuntimeError(
                f"Expected exactly one '<stem>/bin/jam' member in {archive_path}, "
                f"found {len(matches)}."
            )
        member = matches[0]

    if not member.isfile():
        raise RuntimeError(
            f"Archive member '{member.name}' in {archive_path} is not a regular file."
        )
    if member.size <= 0:
        raise RuntimeError(
            f"Archive member '{member.name}' in {archive_path} is empty."
        )
    return member.size, archive_bytes, member.name


def _write_summary(
    summary_path: Path,
    *,
    target: str,
    bin_bytes: int,
    archive_bytes: int,
    budget: dict[str, int],
    passed: bool,
) -> None:
    bin_status = "PASS" if bin_bytes <= budget["max_bin_bytes"] else "FAIL"
    arch_status = "PASS" if archive_bytes <= budget["max_archive_bytes"] else "FAIL"
    overall = "PASS" if passed else "FAIL"
    lines = [
        f"### Binary size budget (`{target}`) — {overall}",
        "",
        "| Artifact | Actual | Baseline | Delta | Max Budget | Status |",
        "| --- | ---: | ---: | ---: | ---: | :---: |",
        (
            f"| `bin/jam` | `{bin_bytes:,}` B ({_format_mib(bin_bytes)}) "
            f"| `{budget['baseline_bin_bytes']:,}` B "
            f"| {_format_delta(bin_bytes, budget['baseline_bin_bytes'])} "
            f"| `{budget['max_bin_bytes']:,}` B | {bin_status} |"
        ),
        (
            f"| `.tar.gz` | `{archive_bytes:,}` B ({_format_mib(archive_bytes)}) "
            f"| `{budget['baseline_archive_bytes']:,}` B "
            f"| {_format_delta(archive_bytes, budget['baseline_archive_bytes'])} "
            f"| `{budget['max_archive_bytes']:,}` B | {arch_status} |"
        ),
        "",
    ]
    summary_path.parent.mkdir(parents=True, exist_ok=True)
    needs_leading_nl = False
    if summary_path.exists() and summary_path.stat().st_size > 0:
        with summary_path.open("rb") as rfh:
            rfh.seek(-1, 2)
            needs_leading_nl = rfh.read(1) != b"\n"
    prefix = "\n" if needs_leading_nl else ""
    with summary_path.open("a", encoding="utf-8") as fh:
        fh.write(prefix + "\n".join(lines) + "\n")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Check packaged release binary and archive sizes against budgets.",
        allow_abbrev=False,
    )
    parser.add_argument(
        "--archive",
        default=None,
        help="Path to jam-<version>-<target>.tar.gz (defaults to .cache/dist/...).",
    )
    parser.add_argument(
        "--target",
        default=None,
        help="Release target key in budgets JSON (defaults to host target).",
    )
    parser.add_argument(
        "--budgets",
        default="scripts/binary_size_budgets.json",
        help="Path to binary size budget JSON file.",
    )
    parser.add_argument(
        "--summary",
        default=None,
        help="Optional Markdown summary path (e.g., $GITHUB_STEP_SUMMARY).",
    )
    parser.add_argument(
        "--warn-only",
        action="store_true",
        help="Report budget violations as warnings and exit 0.",
    )
    args = parser.parse_args(argv)

    target = args.target if args.target is not None else host_target()
    budgets_path = Path(args.budgets)
    budget = _load_target_budget(budgets_path, target)

    expected_stem: str | None = None
    if args.archive is not None:
        archive_path = Path(args.archive)
        if archive_path.name.endswith(".tar.gz"):
            expected_stem = archive_path.name[: -len(".tar.gz")]
            if not _is_safe_stem(expected_stem):
                raise RuntimeError(
                    f"Invalid archive stem derived from {archive_path}: {expected_stem!r}"
                )
            if not expected_stem.endswith(f"-{target}") and expected_stem.startswith("jam-"):
                raise RuntimeError(
                    f"Archive '{archive_path.name}' does not match --target '{target}'."
                )
    else:
        version = get_current_version()
        expected_stem = f"jam-{version}-{target}"
        archive_path = Path(".cache/dist") / f"{expected_stem}.tar.gz"

    bin_bytes, archive_bytes, member_name = _measure_archive(archive_path, expected_stem)

    bin_delta = _format_delta(bin_bytes, budget["baseline_bin_bytes"])
    arch_delta = _format_delta(archive_bytes, budget["baseline_archive_bytes"])
    print(
        f"binary-size[{target}]: {member_name}={bin_bytes} B "
        f"({bin_delta}, max={budget['max_bin_bytes']} B); "
        f"archive={archive_bytes} B "
        f"({arch_delta}, max={budget['max_archive_bytes']} B)"
    )

    violations: list[str] = []
    if bin_bytes > budget["max_bin_bytes"]:
        over = bin_bytes - budget["max_bin_bytes"]
        violations.append(
            f"{member_name} is {bin_bytes:,} B ({bin_delta} vs baseline), "
            f"exceeding max_bin_bytes {budget['max_bin_bytes']:,} B by {over:,} B."
        )
    if archive_bytes > budget["max_archive_bytes"]:
        over = archive_bytes - budget["max_archive_bytes"]
        violations.append(
            f"{archive_path.name} is {archive_bytes:,} B ({arch_delta} vs baseline), "
            f"exceeding max_archive_bytes {budget['max_archive_bytes']:,} B by {over:,} B."
        )

    passed = len(violations) == 0
    if args.summary:
        _write_summary(
            Path(args.summary),
            target=target,
            bin_bytes=bin_bytes,
            archive_bytes=archive_bytes,
            budget=budget,
            passed=passed,
        )

    if violations:
        prefix = "WARNING" if args.warn_only else "ERROR"
        for msg in violations:
            print(f"{prefix}: {msg}", file=sys.stderr)
        print(
            f"{prefix}: Update {budgets_path} in the same change (commit/push or PR) only if this growth is intentional.",
            file=sys.stderr,
        )
        return 0 if args.warn_only else 1

    near_limit: list[str] = []
    if bin_bytes * 100 >= budget["max_bin_bytes"] * 95:
        rem = budget["max_bin_bytes"] - bin_bytes
        near_limit.append(
            f"{member_name} is at {bin_bytes / budget['max_bin_bytes'] * 100.0:.1f}% "
            f"of max_bin_bytes ({rem:,} B remaining)"
        )
    if archive_bytes * 100 >= budget["max_archive_bytes"] * 95:
        rem = budget["max_archive_bytes"] - archive_bytes
        near_limit.append(
            f"{archive_path.name} is at {archive_bytes / budget['max_archive_bytes'] * 100.0:.1f}% "
            f"of max_archive_bytes ({rem:,} B remaining)"
        )
    if near_limit:
        print(
            f"NOTE: binary-size[{target}] nearing cap: {'; '.join(near_limit)}. "
            "Other release targets (e.g., linux-x64/linux-arm64) may have tighter headroom; "
            "watch compiler/web emitter growth early.",
            file=sys.stderr,
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
