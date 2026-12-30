#!/usr/bin/env python3
"""Bootstrap a repository checkout or sibling git worktree for fast local verification.

Links `.cache/wpt` from an existing sibling worktree already at the pinned WPT revision
(falling back to `scripts/setup_wpt.py`) and ensures `tests/apps/` pnpm workspace
dependencies are installed with `--frozen-lockfile --ignore-scripts`.
"""

from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys

_SCRIPTS_DIR = str(Path(__file__).resolve().parent)
if _SCRIPTS_DIR not in sys.path:
    sys.path.insert(0, _SCRIPTS_DIR)

from setup_wpt import WPT_DIR, WPT_REV, _is_at_pinned_rev, _remove_path  # noqa: E402


def _resolve_repo_root() -> Path:
    proc = subprocess.run(
        ["git", "rev-parse", "--show-toplevel"],
        capture_output=True,
        text=True,
        check=False,
    )
    if proc.returncode == 0 and proc.stdout.strip():
        return Path(proc.stdout.rstrip("\r\n")).resolve()
    return Path(__file__).resolve().parent.parent


def _discover_worktrees(repo_root: Path) -> list[Path]:
    proc = subprocess.run(
        ["git", "-C", str(repo_root), "worktree", "list", "--porcelain"],
        capture_output=True,
        text=True,
        check=False,
    )
    if proc.returncode != 0:
        return []
    worktrees: list[Path] = []
    for line in proc.stdout.splitlines():
        if line.startswith("worktree "):
            wt = Path(line[len("worktree ") :].rstrip("\r\n"))
            if wt.is_dir():
                worktrees.append(wt)
    return worktrees


def _find_pinned_wpt_source(repo_root: Path, target_wpt: Path) -> Path | None:
    target_real = target_wpt.resolve() if target_wpt.exists() else None
    for wt in _discover_worktrees(repo_root):
        try:
            if wt.resolve() == repo_root.resolve():
                continue
        except OSError:
            continue
        candidate = wt / WPT_DIR
        if not candidate.exists():
            continue
        try:
            resolved = candidate.resolve(strict=True)
        except OSError:
            continue
        if target_real is not None and resolved == target_real:
            continue
        if _is_at_pinned_rev(resolved, WPT_REV):
            return resolved
    return None


def _ensure_wpt(repo_root: Path, *, check_only: bool) -> tuple[bool, str]:
    target_wpt = repo_root / WPT_DIR
    if target_wpt.exists() and _is_at_pinned_rev(target_wpt, WPT_REV):
        kind = "symlinked" if target_wpt.is_symlink() else "present"
        return True, f"wpt={kind}@{WPT_REV[:8]}"

    if check_only:
        return False, f"wpt=missing(expected {WPT_REV[:8]})"

    source = _find_pinned_wpt_source(repo_root, target_wpt)
    if source is not None:
        try:
            if target_wpt.is_symlink() or target_wpt.exists():
                _remove_path(target_wpt)
            target_wpt.parent.mkdir(parents=True, exist_ok=True)
            os.symlink(str(source), str(target_wpt), target_is_directory=True)
            label = source.parent.parent.name or str(source.parent.parent)
            return True, f"wpt=linked->{label}"
        except OSError as exc:
            print(
                f"worktree-setup: symlink failed ({exc}); falling back to setup_wpt.py",
                file=sys.stderr,
            )

    proc = subprocess.run(
        [sys.executable, str(repo_root / "scripts" / "setup_wpt.py")],
        cwd=repo_root,
        check=False,
    )
    if proc.returncode != 0:
        return False, f"wpt=setup-failed(rc={proc.returncode})"
    return True, f"wpt=fetched@{WPT_REV[:8]}"


def find_missing_app_deps(
    repo_root: Path, app_filter: str | None = None
) -> tuple[list[str], list[str]]:
    """Return (missing_apps, corrupt_package_jsons) for tests/apps/."""
    apps_dir = repo_root / "tests" / "apps"
    if not apps_dir.is_dir():
        return [], [str(apps_dir)]
    missing: list[str] = []
    corrupt: list[str] = []
    root_nm = repo_root / "node_modules"
    for app_dir in sorted(apps_dir.iterdir()):
        if not app_dir.is_dir() or (app_filter and app_filter not in app_dir.name):
            continue
        pkg_json = app_dir / "package.json"
        if not pkg_json.is_file():
            continue
        try:
            data = json.loads(pkg_json.read_text(encoding="utf-8"))
        except (OSError, json.JSONDecodeError) as exc:
            corrupt.append(f"{app_dir.name} ({exc})")
            continue
        if not isinstance(data, dict):
            corrupt.append(f"{app_dir.name} (package.json must be a JSON object)")
            continue
        app_nm = app_dir / "node_modules"
        dep_names: list[str] = []
        for field in ("dependencies", "devDependencies", "optionalDependencies"):
            section = data.get(field)
            if isinstance(section, dict):
                dep_names.extend(str(k) for k in section.keys())
        app_missing = [
            pkg
            for pkg in dep_names
            if not (app_nm / pkg).exists() and not (root_nm / pkg).exists()
        ]
        if app_missing:
            missing.append(app_dir.name)
    return missing, corrupt


def _ensure_pnpm(repo_root: Path, *, check_only: bool) -> tuple[bool, str]:
    missing, corrupt = find_missing_app_deps(repo_root)
    if corrupt:
        return False, f"pnpm=corrupt-package-json({','.join(corrupt)})"
    if not missing:
        return True, "pnpm=ok"

    if check_only:
        return False, f"pnpm=missing({','.join(missing)})"

    pnpm_bin = shutil.which("pnpm")
    if not pnpm_bin:
        return False, "pnpm=not-found-in-PATH"

    proc = subprocess.run(
        [pnpm_bin, "install", "--frozen-lockfile", "--ignore-scripts"],
        cwd=repo_root,
        check=False,
    )
    if proc.returncode != 0:
        return False, f"pnpm=install-failed(rc={proc.returncode})"

    still_missing, still_corrupt = find_missing_app_deps(repo_root)
    if still_corrupt:
        return False, f"pnpm=corrupt-package-json({','.join(still_corrupt)})"
    if still_missing:
        return False, f"pnpm=still-missing({','.join(still_missing)})"
    return True, f"pnpm=installed({len(missing)} apps)"


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Bootstrap .cache/wpt and pnpm workspace deps for a checkout or worktree.",
        allow_abbrev=False,
    )
    parser.add_argument(
        "--check",
        action="store_true",
        help="Read-only check; exit 1 if WPT fixtures or tests/apps deps are missing.",
    )
    parser.add_argument(
        "--no-pnpm",
        action="store_true",
        help="Skip pnpm workspace dependency installation/check.",
    )
    args = parser.parse_args(argv)

    repo_root = _resolve_repo_root()
    wpt_ok, wpt_msg = _ensure_wpt(repo_root, check_only=args.check)
    parts = [wpt_msg]
    ok = wpt_ok

    if not args.no_pnpm:
        pnpm_ok, pnpm_msg = _ensure_pnpm(repo_root, check_only=args.check)
        parts.append(pnpm_msg)
        ok = ok and pnpm_ok

    print(f"worktree-setup: {' '.join(parts)}")
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
