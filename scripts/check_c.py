#!/usr/bin/env python3
"""Mechanical C safety guardrail for Jam.

Enforces:
  1. Explicit allowlist of first-party C/H files across the ENTIRE repo
     (no symlinks, no deep subdirs, no stray C/C++/asm)
  2. packages/runtime/package.blood `c_sources` cross-check against
     ALLOWED_FILES + vendor/quickjs-ng/*.c
  3. Zero forbidden unsafe libc calls (source regex + compiled object `nm -u`)
  4. Zero diagnostic-suppression escapes
     (`#pragma clang diagnostic ignored`, `__clang_analyzer__`, GCC equivalent)
  5. Zero strict clang warnings
     (-Wall -Wextra -Wshadow -Wconversion -Wundef -Wformat=2 -Werror)
  6. Zero Clang Static Analyzer warnings
"""

from __future__ import annotations

from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import platform
import re
import subprocess
import sys
import tempfile

_SCRIPTS_DIR = str(Path(__file__).resolve().parent)
if _SCRIPTS_DIR not in sys.path:
    sys.path.insert(0, _SCRIPTS_DIR)
from lib.common import resolve_darwin_openssl_prefix  # noqa: E402

# Policy: New `node_*_qjs.c` and `web_*_qjs.c` built-in implementation files are frozen.
# Implement new JS-facing Web and Node built-ins in TypeScript/JavaScript under
# `packages/web/builtins/` (precompiled via `make gen-builtins`), delegating untrusted
# byte parsing and hot byte loops to Blood `@c_fn` primitives in `packages/web/src/`.
# See AGENTS.md §1.
ALLOWED_FILES: tuple[str, ...] = (
    "packages/runtime/c/aot_abi.c",
    "packages/runtime/c/aot_abi.h",
    "packages/runtime/c/crypto_shim.c",
    "packages/runtime/c/crypto_shim.h",
    "packages/runtime/c/node_assert_qjs.c",
    "packages/runtime/c/node_buffer_qjs.c",
    "packages/runtime/c/node_events_qjs.c",
    "packages/runtime/c/node_process_qjs.c",
    "packages/runtime/c/node_qjs.c",
    "packages/runtime/c/node_qjs_internal.h",
    "packages/runtime/c/node_test_qjs.c",
    "packages/runtime/c/node_timers_qjs.c",
    "packages/runtime/c/node_util_qjs.c",
    "packages/runtime/c/os_shim.c",
    "packages/runtime/c/os_shim.h",
    "packages/runtime/c/qjs_adapter.c",
    "packages/runtime/c/qjs_adapter.h",
    "packages/runtime/c/sandbox.h",
    "packages/runtime/c/sandbox_linux.c",
    "packages/runtime/c/sandbox_macos.c",
    "packages/runtime/c/seccomp_bpf.c",
    "packages/runtime/c/web_abort_qjs.c",
    "packages/runtime/c/web_buffer_qjs.c",
    "packages/runtime/c/web_clone_qjs.c",
    "packages/runtime/c/web_console_qjs.c",
    "packages/runtime/c/web_crypto_qjs.c",
    "packages/runtime/c/web_crypto_qjs.h",
    "packages/runtime/c/web_encoding_qjs.c",
    "packages/runtime/c/web_events_qjs.c",
    "packages/runtime/c/web_qjs.c",
    "packages/runtime/c/web_qjs.h",
    "packages/runtime/c/web_qjs_internal.h",
    "packages/runtime/c/web_streams_qjs.c",
    "packages/runtime/c/web_timers_qjs.c",
    "packages/runtime/c/web_url_qjs.c",
    "packages/runtime/c/zygote.c",
    "packages/runtime/c/zygote.h",
)
ALLOWED_SET: frozenset[str] = frozenset(ALLOWED_FILES)

# C LOC ratchets: these ceilings may only stay flat or decrease as legacy C built-ins
# migrate to `packages/web/builtins/` + Blood `@c_fn` primitives.
MAX_FIRST_PARTY_C_LOC: int = 40480
MAX_BUILTIN_QJS_C_LOC: int = 29293
BUILTIN_QJS_C_RE = re.compile(r"^packages/runtime/c/(node|web)_.*qjs(_internal)?\.(c|h)$")

C_EXTENSIONS: frozenset[str] = frozenset(
    {".c", ".h", ".cc", ".cpp", ".cxx", ".S", ".s", ".inc", ".inl"}
)
PRUNE_DIRS: frozenset[str] = frozenset({".cache", ".blood", ".git", "target", "build"})

FORBIDDEN_API_RE = re.compile(
    r"\b(strcpy|strcat|sprintf|vsprintf|gets|sscanf|system|popen|mktemp|tmpnam)\s*\("
)
FORBIDDEN_PRAGMA_RE = re.compile(
    r"pragma\s+clang\s+diagnostic\s+ignored|__clang_analyzer__|GCC\s+diagnostic\s+ignored"
)
FORBIDDEN_NM_RE = re.compile(
    r"(^|\s)_?(strcpy|strcat|sprintf|vsprintf|gets|sscanf|system|popen|mktemp|tmpnam)($|\$|\.)"
)
QUOTED_STRING_RE = re.compile(r'"([^"]+)"')
VENDOR_QUICKJS_C_RE = re.compile(r"^vendor/quickjs-ng/[^/]+\.c$")


def check_no_symlinks(c_dir: Path) -> list[str]:
    """Return paths of any symlinks at or under `c_dir`."""
    symlinks: list[str] = []
    if c_dir.is_symlink():
        symlinks.append(str(c_dir))
        return symlinks
    if not c_dir.exists():
        return symlinks
    for dirpath, dirnames, filenames in os.walk(c_dir, followlinks=False):
        base = Path(dirpath)
        for name in dirnames:
            p = base / name
            if p.is_symlink():
                symlinks.append(str(p))
        for name in filenames:
            p = base / name
            if p.is_symlink():
                symlinks.append(str(p))
    return sorted(symlinks)


def find_repo_c_files(
    repo_root: Path, allowed: frozenset[str] = ALLOWED_SET
) -> tuple[list[str], list[str]]:
    """Scan `repo_root` for C/C++/asm/inc files outside pruned dirs.

    Returns `(sorted_allowed_files, unapproved_files)`. Skips `bench/qjs_bench.c`.
    """
    actual: list[str] = []
    unapproved: list[str] = []
    vendor_dir = repo_root / "packages" / "runtime" / "vendor"

    for dirpath, dirnames, filenames in os.walk(repo_root, followlinks=False):
        current = Path(dirpath)
        # Prune excluded directories in place.
        kept: list[str] = []
        for name in dirnames:
            child = current / name
            if current == repo_root and name in PRUNE_DIRS:
                continue
            if child == vendor_dir:
                continue
            kept.append(name)
        dirnames[:] = kept

        for name in filenames:
            p = current / name
            if not p.is_file() or p.is_symlink():
                continue
            if p.suffix not in C_EXTENSIONS:
                continue
            rel = p.relative_to(repo_root).as_posix()
            if rel == "bench/qjs_bench.c":
                continue
            if rel in allowed:
                actual.append(rel)
            else:
                unapproved.append(rel)

    actual.sort()
    unapproved.sort()
    return actual, unapproved


def _strip_comments_outside_strings(text: str) -> str:
    """Strip `//` line comments and `/* ... */` block comments outside double quotes."""
    out: list[str] = []
    i = 0
    n = len(text)
    in_string = False
    while i < n:
        ch = text[i]
        if in_string:
            out.append(ch)
            if ch == "\\" and i + 1 < n:
                out.append(text[i + 1])
                i += 2
                continue
            if ch == '"':
                in_string = False
            i += 1
            continue
        if ch == '"':
            in_string = True
            out.append(ch)
            i += 1
            continue
        if ch == "/" and i + 1 < n and text[i + 1] == "/":
            newline = text.find("\n", i + 2)
            if newline == -1:
                break
            out.append("\n")
            i = newline + 1
            continue
        if ch == "/" and i + 1 < n and text[i + 1] == "*":
            end = text.find("*/", i + 2)
            if end == -1:
                break
            # Preserve line breaks for clarity while removing comment body.
            out.append("\n" * text.count("\n", i + 2, end))
            i = end + 2
            continue
        out.append(ch)
        i += 1
    return "".join(out)


def check_package_blood_c_sources(
    package_blood: Path, allowed: frozenset[str] = ALLOWED_SET
) -> list[str]:
    """Return unapproved `c_sources` entries from `packages/runtime/package.blood`."""
    raw = package_blood.read_text(encoding="utf-8", errors="replace")
    stripped = _strip_comments_outside_strings(raw)
    unapproved: list[str] = []

    for match in re.finditer(r"\bc_sources\s*:\s*\[", stripped):
        pos = match.end()
        in_string = False
        end_pos = -1
        while pos < len(stripped):
            ch = stripped[pos]
            if in_string:
                if ch == "\\" and pos + 1 < len(stripped):
                    pos += 2
                    continue
                if ch == '"':
                    in_string = False
            else:
                if ch == '"':
                    in_string = True
                elif ch == "]":
                    end_pos = pos
                    break
            pos += 1

        if end_pos == -1:
            unapproved.append("<unclosed c_sources>")
            break

        body = stripped[match.end() : end_pos]
        for str_match in QUOTED_STRING_RE.finditer(body):
            src = str_match.group(1)
            if VENDOR_QUICKJS_C_RE.match(src):
                continue
            if f"packages/runtime/{src}" not in allowed:
                unapproved.append(src)
    return unapproved


def count_loc(repo_root: Path, files: list[str]) -> int:
    """Count newline bytes across `files` (matches `wc -l`)."""
    total = 0
    for rel in files:
        data = (repo_root / rel).read_bytes()
        total += data.count(b"\n")
    return total


def scan_forbidden_patterns(
    repo_root: Path, files: list[str]
) -> tuple[list[str], list[str]]:
    """Return `(api_matches, pragma_matches)` formatted as `rel:lineno:line`."""
    api_matches: list[str] = []
    pragma_matches: list[str] = []
    for rel in files:
        text = (repo_root / rel).read_text(encoding="utf-8", errors="replace")
        for lineno, line in enumerate(text.splitlines(), start=1):
            if FORBIDDEN_API_RE.search(line):
                api_matches.append(f"{rel}:{lineno}:{line}")
            if FORBIDDEN_PRAGMA_RE.search(line):
                pragma_matches.append(f"{rel}:{lineno}:{line}")
    return api_matches, pragma_matches


def resolve_darwin_openssl_include() -> str:
    """Locate OpenSSL 3 include directory on macOS."""
    prefix = resolve_darwin_openssl_prefix(
        required_path="include", fallback="/opt/homebrew/opt/openssl@3"
    )
    return f"{prefix}/include"


def host_c_files(files: list[str], system: str) -> list[str]:
    """Filter `.c` files compilable on `system` (`Darwin`, `Linux`, ...)."""
    out: list[str] = []
    for rel in files:
        if not rel.endswith(".c"):
            continue
        if system == "Darwin" and rel == "packages/runtime/c/sandbox_linux.c":
            continue
        if system == "Linux" and rel == "packages/runtime/c/sandbox_macos.c":
            continue
        out.append(rel)
    return out


def check_nm_output(nm_stdout: str) -> list[str]:
    """Return lines from `nm -u` importing forbidden unsafe libc symbols."""
    return [line for line in nm_stdout.splitlines() if FORBIDDEN_NM_RE.search(line)]


def _compile_and_audit(
    rel: str, tmp_dir: Path, extra_isystem: list[str]
) -> tuple[bool, str]:
    safe_name = rel.replace("/", "_")
    obj = tmp_dir / f"{safe_name}.o"
    cmd = [
        "clang",
        "-c",
        "-std=c11",
        "-D_GNU_SOURCE",
        "-DQUICKJS_NG_BUILD",
        "-Wall",
        "-Wextra",
        "-Wshadow",
        "-Wconversion",
        "-Wundef",
        "-Wformat=2",
        "-Werror",
        "-Ipackages/runtime/c",
        "-isystem",
        "packages/runtime/vendor/quickjs-ng",
        *extra_isystem,
        rel,
        "-o",
        str(obj),
    ]
    proc = subprocess.run(cmd, capture_output=True, text=True, check=False)
    if proc.returncode != 0:
        return False, (proc.stderr or proc.stdout).rstrip()

    nm_proc = subprocess.run(
        ["nm", "-u", str(obj)], capture_output=True, text=True, check=False
    )
    if nm_proc.returncode != 0:
        return False, (nm_proc.stderr or nm_proc.stdout).rstrip()

    bad = check_nm_output(nm_proc.stdout)
    if bad:
        lines = [
            f"FAIL: compiled object '{rel}' imports forbidden unsafe libc symbol!",
            *bad,
        ]
        return False, "\n".join(lines)
    return True, ""


def _analyze_file(
    rel: str, tmp_dir: Path, extra_isystem: list[str]
) -> tuple[bool, str]:
    safe_name = rel.replace("/", "_")
    plist = tmp_dir / f"{safe_name}.plist"
    cmd = [
        "clang",
        "--analyze",
        "-std=c11",
        "-D_GNU_SOURCE",
        "-DQUICKJS_NG_BUILD",
        "-Ipackages/runtime/c",
        "-isystem",
        "packages/runtime/vendor/quickjs-ng",
        *extra_isystem,
        "-Xanalyzer",
        "-analyzer-output=text",
        rel,
        "-o",
        str(plist),
    ]
    proc = subprocess.run(
        cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, check=False
    )
    out = proc.stdout or ""
    if proc.returncode != 0 or out.strip() != "":
        return False, out.rstrip()
    return True, ""


def main() -> int:
    repo_root = Path.cwd()

    # 1a. Forbid symlinks anywhere under packages/runtime/c/.
    symlinks = check_no_symlinks(repo_root / "packages" / "runtime" / "c")
    if symlinks:
        print("FAIL: symlinks are forbidden under packages/runtime/c/", file=sys.stderr)
        return 1

    # 1b. Scan ENTIRE repo for any unapproved C/C++/asm/inc files.
    actual_files, unapproved_files = find_repo_c_files(repo_root)
    if unapproved_files:
        for rel in unapproved_files:
            print(
                f"FAIL: unapproved C/C++/asm file '{rel}' "
                "(see AGENTS.md and scripts/check_c.py)",
                file=sys.stderr,
            )
        return 1

    # 1c. Cross-check packages/runtime/package.blood `c_sources`.
    bad_c_sources = check_package_blood_c_sources(
        repo_root / "packages" / "runtime" / "package.blood"
    )
    if bad_c_sources:
        for src in bad_c_sources:
            print(
                f"FAIL: unapproved c_sources entry '{src}' "
                "in packages/runtime/package.blood",
                file=sys.stderr,
            )
        return 1

    # 2. Enforce first-party C & built-in QJS C LOC ratchets.
    total_loc = count_loc(repo_root, actual_files)
    builtin_files = [rel for rel in actual_files if BUILTIN_QJS_C_RE.match(rel)]
    builtin_loc = count_loc(repo_root, builtin_files)
    print(
        f"check-c: first-party runtime C LOC = {total_loc} / {MAX_FIRST_PARTY_C_LOC} max "
        f"(built-in QJS C LOC = {builtin_loc} / {MAX_BUILTIN_QJS_C_LOC} max, {len(builtin_files)} files)"
    )
    if total_loc > MAX_FIRST_PARTY_C_LOC:
        print(
            f"FAIL: first-party runtime C LOC ({total_loc}) exceeds ratchet ceiling "
            f"({MAX_FIRST_PARTY_C_LOC}). Put new JS-facing built-ins in packages/web/builtins/ "
            "and hot/untrusted byte logic in Blood (see AGENTS.md §1).",
            file=sys.stderr,
        )
        return 1
    if builtin_loc > MAX_BUILTIN_QJS_C_LOC:
        print(
            f"FAIL: built-in QJS C LOC ({builtin_loc}) exceeds ratchet ceiling "
            f"({MAX_BUILTIN_QJS_C_LOC}). Put new JS-facing built-ins in packages/web/builtins/ "
            "and hot/untrusted byte logic in Blood (see AGENTS.md §1).",
            file=sys.stderr,
        )
        return 1

    # 3. Forbid unsafe libc functions & analyzer/diagnostic-suppression pragmas.
    api_matches, pragma_matches = scan_forbidden_patterns(repo_root, actual_files)
    if api_matches:
        for line in api_matches:
            print(line, file=sys.stderr)
        print("FAIL: forbidden unsafe C API found in packages/runtime/c/", file=sys.stderr)
        return 1
    if pragma_matches:
        for line in pragma_matches:
            print(line, file=sys.stderr)
        print(
            "FAIL: diagnostic/analyzer suppression pragma found in packages/runtime/c/",
            file=sys.stderr,
        )
        return 1

    # 4. Determine host-compilable C files and OpenSSL include flag on macOS.
    system = platform.system()
    c_files = host_c_files(actual_files, system)
    extra_isystem: list[str] = []
    if system == "Darwin":
        extra_isystem = ["-isystem", resolve_darwin_openssl_include()]

    with tempfile.TemporaryDirectory(prefix="jam_check_c.") as tmp:
        tmp_dir = Path(tmp)
        max_workers = max(1, min(len(c_files), os.cpu_count() or 4))

        # 5. Strict clang compile (-Werror) + `nm -u` unsafe-symbol audit.
        compile_failed = False
        with ThreadPoolExecutor(max_workers=max_workers) as executor:
            futures = [
                executor.submit(_compile_and_audit, rel, tmp_dir, extra_isystem)
                for rel in c_files
            ]
            for fut in futures:
                ok, msg = fut.result()
                if not ok:
                    if msg:
                        print(msg, file=sys.stderr)
                    compile_failed = True
        if compile_failed:
            return 1
        print(
            f"check-c: strict clang -Werror + nm unsafe-symbol check passed "
            f"({len(c_files)} files)"
        )

        # 6. Clang Static Analyzer (zero warnings).
        sa_failed = False
        with ThreadPoolExecutor(max_workers=max_workers) as executor:
            futures = [
                executor.submit(_analyze_file, rel, tmp_dir, extra_isystem)
                for rel in c_files
            ]
            for fut in futures:
                ok, msg = fut.result()
                if not ok:
                    if msg:
                        print(msg, file=sys.stderr)
                    sa_failed = True
        if sa_failed:
            return 1
        print(f"check-c: clang --analyze passed ({len(c_files)} files, 0 findings)")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
