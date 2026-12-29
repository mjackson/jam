#!/usr/bin/env bash
set -euo pipefail

# Mechanical C safety guardrail for Jam.
# Enforces:
#   1. Explicit allowlist of first-party C/H files across the ENTIRE repo (no symlinks, no deep subdirs, no stray C/C++/asm)
#   2. packages/runtime/package.blood `c_sources` cross-check against ALLOWED_FILES + vendor/quickjs-ng/
#   3. Zero forbidden unsafe libc calls (source grep + compiled object `nm -u` symbol check)
#   4. Zero diagnostic-suppression escapes (`#pragma clang diagnostic ignored`, `__clang_analyzer__`)
#   5. Zero strict clang warnings (-Wall -Wextra -Wshadow -Wconversion -Wundef -Wformat=2 -Werror)
#   6. Zero Clang Static Analyzer warnings

ALLOWED_FILES=(
    "packages/runtime/c/aot_abi.c"
    "packages/runtime/c/aot_abi.h"
    "packages/runtime/c/crypto_shim.c"
    "packages/runtime/c/crypto_shim.h"
    "packages/runtime/c/os_shim.c"
    "packages/runtime/c/os_shim.h"
    "packages/runtime/c/qjs_adapter.c"
    "packages/runtime/c/qjs_adapter.h"
    "packages/runtime/c/sandbox.h"
    "packages/runtime/c/sandbox_linux.c"
    "packages/runtime/c/sandbox_macos.c"
    "packages/runtime/c/seccomp_bpf.c"
    "packages/runtime/c/web_abort_qjs.c"
    "packages/runtime/c/web_buffer_qjs.c"
    "packages/runtime/c/web_clone_qjs.c"
    "packages/runtime/c/web_console_qjs.c"
    "packages/runtime/c/web_crypto_qjs.c"
    "packages/runtime/c/web_crypto_qjs.h"
    "packages/runtime/c/web_encoding_qjs.c"
    "packages/runtime/c/web_events_qjs.c"
    "packages/runtime/c/web_qjs.c"
    "packages/runtime/c/web_qjs.h"
    "packages/runtime/c/web_qjs_internal.h"
    "packages/runtime/c/web_timers_qjs.c"
    "packages/runtime/c/web_url_qjs.c"
    "packages/runtime/c/zygote.c"
    "packages/runtime/c/zygote.h"
)

is_allowed() {
    local target="$1"
    for a in "${ALLOWED_FILES[@]}"; do
        if [[ "$target" == "$a" ]]; then
            return 0
        fi
    done
    return 1
}

# 1a. Forbid symlinks anywhere under packages/runtime/c/.
if find packages/runtime/c -type l | grep -q .; then
    echo "FAIL: symlinks are forbidden under packages/runtime/c/" >&2
    exit 1
fi

# 1b. Scan ENTIRE repo (excluding packages/runtime/vendor/, .cache/, .blood/, .git/) for ANY C/C++/asm/inc files.
actual_files=()
while IFS= read -r f; do
    f="${f#./}"
    if [[ "$f" == "bench/qjs_bench.c" ]]; then
        continue
    fi
    if ! is_allowed "$f"; then
        echo "FAIL: unapproved C/C++/asm file '$f' (see AGENTS.md and scripts/check_c.sh)" >&2
        exit 1
    fi
    actual_files+=("$f")
done < <(find . \
    \( -path './packages/runtime/vendor' -o -path './.cache' -o -path './.blood' -o -path './.git' -o -path './target' -o -path './build' \) -prune -o \
    -type f \( -name '*.c' -o -name '*.h' -o -name '*.cc' -o -name '*.cpp' -o -name '*.cxx' -o -name '*.S' -o -name '*.s' -o -name '*.inc' -o -name '*.inl' \) \
    -print | sort)

# 1c. Cross-check packages/runtime/package.blood `c_sources` entries against ALLOWED_FILES + vendor/quickjs-ng/.
while IFS= read -r src; do
    if [[ "$src" == vendor/quickjs-ng/*.c ]]; then
        continue
    fi
    if ! is_allowed "packages/runtime/$src"; then
        echo "FAIL: unapproved c_sources entry '$src' in packages/runtime/package.blood" >&2
        exit 1
    fi
done < <(awk '/c_sources:/{flag=1;next} /\]/{if(flag)flag=0} flag' packages/runtime/package.blood | grep -Eo '"[^"]+"' | tr -d '"')

# 2. Report first-party C line count (informational).
total_loc=0
for f in "${actual_files[@]}"; do
    n=$(wc -l < "$f" | tr -d ' ')
    total_loc=$((total_loc + n))
done
echo "check-c: first-party runtime C LOC = ${total_loc}"

# 3. Forbid unsafe libc functions & analyzer/diagnostic-suppression pragmas in packages/runtime/c/*.
if grep -En '\b(strcpy|strcat|sprintf|vsprintf|gets|sscanf|system|popen|mktemp|tmpnam)\s*\(' "${actual_files[@]}"; then
    echo "FAIL: forbidden unsafe C API found in packages/runtime/c/" >&2
    exit 1
fi
if grep -En 'pragma\s+clang\s+diagnostic\s+ignored|__clang_analyzer__|GCC\s+diagnostic\s+ignored' "${actual_files[@]}"; then
    echo "FAIL: diagnostic/analyzer suppression pragma found in packages/runtime/c/" >&2
    exit 1
fi

# 4. Determine host-compilable C files.
OS="$(uname -s)"
HOST_C_FILES=()
for f in "${actual_files[@]}"; do
    [[ "$f" == *.c ]] || continue
    if [[ "$OS" == "Darwin" && "$f" == "packages/runtime/c/sandbox_linux.c" ]]; then
        continue
    fi
    if [[ "$OS" == "Linux" && "$f" == "packages/runtime/c/sandbox_macos.c" ]]; then
        continue
    fi
    HOST_C_FILES+=("$f")
done

TMP_DIR="$(mktemp -d /tmp/jam_check_c.XXXXXX)"
trap 'rm -rf "$TMP_DIR"' EXIT

EXTRA_ISYSTEM=()
if [[ "$OS" == "Darwin" ]]; then
    OPENSSL_PREFIX="$(brew --prefix openssl@3 2>/dev/null || echo /opt/homebrew/opt/openssl@3)"
    EXTRA_ISYSTEM=(-isystem "${OPENSSL_PREFIX}/include")
fi

# 5. Strict clang compile (-Werror) + compiled object `nm -u` unsafe-symbol audit (parallel).
compile_pids=()
for f in "${HOST_C_FILES[@]}"; do
    (
        obj="$TMP_DIR/$(basename "$f").o"
        clang -c -std=c11 -D_GNU_SOURCE -DQUICKJS_NG_BUILD \
            -Wall -Wextra -Wshadow -Wconversion -Wundef -Wformat=2 -Werror \
            -Ipackages/runtime/c -isystem packages/runtime/vendor/quickjs-ng "${EXTRA_ISYSTEM[@]}" \
            "$f" -o "$obj"
        if nm -u "$obj" | grep -Eq '(^|[[:space:]])_?(strcpy|strcat|sprintf|vsprintf|gets|sscanf|system|popen|mktemp|tmpnam)($|\$|\.)'; then
            echo "FAIL: compiled object '$f' imports forbidden unsafe libc symbol!" >&2
            nm -u "$obj" | grep -E '(^|[[:space:]])_?(strcpy|strcat|sprintf|vsprintf|gets|sscanf|system|popen|mktemp|tmpnam)($|\$|\.)' >&2
            exit 1
        fi
    ) &
    compile_pids+=("$!")
done
compile_failed=0
for pid in "${compile_pids[@]}"; do
    if ! wait "$pid"; then
        compile_failed=1
    fi
done
if [[ "$compile_failed" -ne 0 ]]; then
    exit 1
fi
echo "check-c: strict clang -Werror + nm unsafe-symbol check passed (${#HOST_C_FILES[@]} files)"

# 6. Clang Static Analyzer (zero warnings, parallel).
sa_pids=()
for f in "${HOST_C_FILES[@]}"; do
    (
        base="$(basename "$f")"
        out="$(clang --analyze -std=c11 -D_GNU_SOURCE -DQUICKJS_NG_BUILD \
            -Ipackages/runtime/c -isystem packages/runtime/vendor/quickjs-ng "${EXTRA_ISYSTEM[@]}" \
            -Xanalyzer -analyzer-output=text \
            "$f" -o "$TMP_DIR/${base}.plist" 2>&1)"
        if [[ -n "$out" ]]; then
            echo "$out" >&2
            exit 1
        fi
    ) &
    sa_pids+=("$!")
done
sa_failed=0
for pid in "${sa_pids[@]}"; do
    if ! wait "$pid"; then
        sa_failed=1
    fi
done
if [[ "$sa_failed" -ne 0 ]]; then
    exit 1
fi
echo "check-c: clang --analyze passed (${#HOST_C_FILES[@]} files, 0 findings)"
