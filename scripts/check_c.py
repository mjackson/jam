#!/usr/bin/env python3
"""Mechanical C safety guardrail for Jam.

Enforces:
  1. First-party C/C++/asm files confined to `packages/runtime/c/` (`.c`/`.h` only,
     outside pruned dirs, `bench/`, `node_modules/`, and `packages/runtime/vendor/`)
  2. Total first-party C/H LOC ceiling (`MAX_FIRST_PARTY_C_LOC`)
  3. Structural boundary bans & zero diagnostic-suppression escapes (comment-stripped):
     - `JS_Eval()` forbidden outside `packages/runtime/c/qjs_adapter.c`
     - `JSClassDef`/`JS_NewClass`/`JS_NewClassID`/`JS_SetOpaque` forbidden in first-party C/H
     - raw libc `malloc`/`calloc`/`realloc` forbidden in `web_ops.{c,h}`
     - `#pragma clang diagnostic ignored`, `__clang_analyzer__`, GCC equivalent
  4. Zero strict clang warnings
     (-Wall -Wextra -Wshadow -Wconversion -Wundef -Wformat=2 -Werror)
     and zero forbidden unsafe libc imports via `nm -u`
  5. Zero Clang Static Analyzer warnings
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

# Policy: Keep first-party C minimal (OS/sandbox glue, C-library adapters, QuickJS
# driver, AOT arena/vtable, and the flat Web op-bridge). Implement JS-facing built-ins
# in TypeScript under `packages/web/builtins/`, delegating untrusted byte parsing and
# hot byte loops to Blood `@c_fn` primitives in `packages/web/src/`.
# See AGENTS.md §1.
#
# Total C LOC ratchet: this ceiling may only stay flat or decrease.
# Checked monotonically against the base branch by `scripts/check_ratchets.py --base`.
MAX_FIRST_PARTY_C_LOC: int = 12000
JS_CLASS_FORBIDDEN_RE = re.compile(
    r"\b(JSClassDef|JS_NewClass|JS_NewClassID|JS_SetOpaque)\b"
)
RAW_MALLOC_FORBIDDEN_RE = re.compile(r"\b(malloc|calloc|realloc)\b")
JS_EVAL_RE = re.compile(r"\bJS_Eval\s*\(")

C_EXTENSIONS: frozenset[str] = frozenset(
    {".c", ".h", ".cc", ".cpp", ".cxx", ".S", ".s", ".inc", ".inl"}
)
PRUNE_DIRS: frozenset[str] = frozenset({".cache", ".blood", ".git", "target", "build"})

FORBIDDEN_PRAGMA_RE = re.compile(
    r"pragma\s+clang\s+diagnostic\s+ignored|__clang_analyzer__|GCC\s+diagnostic\s+ignored|_Pragma\s*\(\s*\"(?:clang|GCC)\s+diagnostic\s+ignored"
)
FORBIDDEN_NM_RE = re.compile(
    r"(?:^|\s)_{0,3}(?:isoc(?:99|23)_)?(strcpy|strcat|sprintf|vsprintf|gets|sscanf|system|popen|mktemp|tmpnam)(?:_chk)?(?:$|\$|\.|@)"
)


def find_repo_c_files(repo_root: Path) -> tuple[list[str], list[str]]:
    """Scan `repo_root` for C/C++/asm/inc files outside pruned dirs.

    First-party `.c`/`.h` files directly under `packages/runtime/c/` are accepted;
    `bench/qjs_bench.c`, `node_modules/` outside `packages/runtime/`, and
    `packages/runtime/vendor/` are excluded; everything else is reported as unapproved.
    """
    actual: list[str] = []
    unapproved: list[str] = []
    runtime_dir = repo_root / "packages" / "runtime"
    c_dir = runtime_dir / "c"
    vendor_dir = runtime_dir / "vendor"

    for dirpath, dirnames, filenames in os.walk(repo_root, followlinks=False):
        current = Path(dirpath)
        in_runtime = current == runtime_dir or runtime_dir in current.parents
        kept: list[str] = []
        for name in dirnames:
            child = current / name
            if current == repo_root and name in PRUNE_DIRS:
                continue
            if name == "node_modules" and not in_runtime:
                continue
            if child == vendor_dir:
                continue
            kept.append(name)
        dirnames[:] = kept

        for name in filenames:
            p = current / name
            if not p.is_file():
                continue
            if p.suffix not in C_EXTENSIONS:
                continue
            rel = p.relative_to(repo_root).as_posix()
            if rel == "bench/qjs_bench.c":
                continue
            if p.parent == c_dir and p.suffix in {".c", ".h"}:
                actual.append(rel)
            else:
                unapproved.append(rel)

    actual.sort()
    unapproved.sort()
    return actual, unapproved


def _strip_comments_outside_strings(text: str) -> str:
    """Collapse `\\\n` splices and strip `//` and `/* ... */` outside literals."""
    text = re.sub(r"\\\r?\n", "", text)
    out: list[str] = []
    i = 0
    n = len(text)
    in_string = False
    in_char = False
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
        if in_char:
            out.append(ch)
            if ch == "\\" and i + 1 < n:
                out.append(text[i + 1])
                i += 2
                continue
            if ch == "'":
                in_char = False
            i += 1
            continue
        if ch == '"':
            in_string = True
            out.append(ch)
            i += 1
            continue
        if ch == "'":
            in_char = True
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


def count_loc(repo_root: Path, files: list[str]) -> int:
    """Count newline bytes across `files` (matches `wc -l`)."""
    total = 0
    for rel in files:
        data = (repo_root / rel).read_bytes()
        total += data.count(b"\n")
    return total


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

    # 1. Confine first-party C/H files to packages/runtime/c/.
    actual_files, unapproved_files = find_repo_c_files(repo_root)
    if unapproved_files:
        for rel in unapproved_files:
            print(
                f"FAIL: C/C++/asm file outside packages/runtime/c/: '{rel}' "
                "(see AGENTS.md and scripts/check_c.py)",
                file=sys.stderr,
            )
        return 1
    if not actual_files:
        print("FAIL: no first-party C/H files found under packages/runtime/c/", file=sys.stderr)
        return 1

    # 2. Enforce total first-party C LOC ceiling.
    total_loc = count_loc(repo_root, actual_files)
    print(
        f"check-c: first-party runtime C LOC = {total_loc} / {MAX_FIRST_PARTY_C_LOC} max "
        f"({len(actual_files)} files)"
    )
    if total_loc > MAX_FIRST_PARTY_C_LOC:
        print(
            f"FAIL: first-party runtime C LOC ({total_loc}) exceeds ratchet ceiling "
            f"({MAX_FIRST_PARTY_C_LOC}). Put Web APIs in packages/web/builtins/web/*.ts "
            "and untrusted/hot byte logic in Blood (see AGENTS.md §1).",
            file=sys.stderr,
        )
        return 1

    # 3. Structural boundary bans & diagnostic-suppression escapes (comment-stripped):
    # - JS_Eval is forbidden outside qjs_adapter.c
    # - JSClassDef / JS_NewClass / JS_NewClassID / JS_SetOpaque forbidden in all first-party C/H
    # - raw libc malloc/calloc/realloc forbidden in web_ops.{c,h}
    # - analyzer/diagnostic-suppression pragmas forbidden in all first-party C/H
    for rel in actual_files:
        raw_text = (repo_root / rel).read_text(encoding="utf-8", errors="replace")
        code_text = _strip_comments_outside_strings(raw_text)
        for lineno, line in enumerate(code_text.splitlines(), start=1):
            if rel != "packages/runtime/c/qjs_adapter.c" and JS_EVAL_RE.search(line):
                print(
                    f"{rel}:{lineno}:{line}\n"
                    "FAIL: JS_Eval() is forbidden outside packages/runtime/c/qjs_adapter.c",
                    file=sys.stderr,
                )
                return 1
            if JS_CLASS_FORBIDDEN_RE.search(line):
                print(
                    f"{rel}:{lineno}:{line}\n"
                    "FAIL: custom QuickJS class definitions/opaque pointers are forbidden in first-party C/H "
                    "(classes live in packages/web/builtins/)",
                    file=sys.stderr,
                )
                return 1
            if rel in ("packages/runtime/c/web_ops.c", "packages/runtime/c/web_ops.h") and RAW_MALLOC_FORBIDDEN_RE.search(line):
                print(
                    f"{rel}:{lineno}:{line}\n"
                    "FAIL: raw libc malloc/calloc/realloc is forbidden in web_ops.{c,h} "
                    "(use stack buffers or js_malloc/js_free)",
                    file=sys.stderr,
                )
                return 1
            if FORBIDDEN_PRAGMA_RE.search(line):
                print(
                    f"{rel}:{lineno}:{line}\n"
                    "FAIL: diagnostic/analyzer suppression pragma found in packages/runtime/c/",
                    file=sys.stderr,
                )
                return 1

    # 4. Determine host-compilable C files and OpenSSL include flag on macOS.
    system = platform.system()
    c_files = host_c_files(actual_files, system)
    if not c_files:
        print(
            f"FAIL: no host-compilable .c files found under packages/runtime/c/ for {system}",
            file=sys.stderr,
        )
        return 1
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
