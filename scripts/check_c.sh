#!/usr/bin/env bash
set -euo pipefail

# Mechanical C safety & budget guardrail for Jam.
# Enforces:
#   1. Explicit allowlist of first-party C/H files across the ENTIRE repo (no symlinks, no deep subdirs, no stray C/C++/asm)
#   2. package.blood `c_sources` cross-check against ALLOWED_FILES + vendor/quickjs-ng/
#   3. Hard total line-count cap (ratcheted tightly down as C is migrated to Blood)
#   4. Zero forbidden unsafe libc calls (source grep + compiled object `nm -u` symbol check)
#   5. Zero diagnostic-suppression escapes (`#pragma clang diagnostic ignored`, `__clang_analyzer__`)
#   6. Zero strict clang warnings (-Wall -Wextra -Wshadow -Wconversion -Wundef -Wformat=2 -Werror)
#   7. Zero Clang Static Analyzer warnings

MAX_C_LOC=5560

ALLOWED_FILES=(
    "runtime/aot_abi.c"
    "runtime/aot_abi.h"
    "runtime/ipc.h"
    "runtime/os_shim.c"
    "runtime/os_shim.h"
    "runtime/qjs_adapter.c"
    "runtime/qjs_adapter.h"
    "runtime/sandbox.h"
    "runtime/sandbox_linux.c"
    "runtime/sandbox_macos.c"
    "runtime/seccomp_bpf.c"
    "runtime/web_bridge.c"
    "runtime/web_bridge.h"
    "runtime/web_qjs.c"
    "runtime/web_qjs.h"
    "runtime/zygote.c"
    "runtime/zygote.h"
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

# 1a. Forbid symlinks anywhere under runtime/.
if find runtime -type l | grep -q .; then
    echo "FAIL: symlinks are forbidden under runtime/" >&2
    exit 1
fi

# 1b. Scan ENTIRE repo (excluding vendor/, .cache/, .blood/, .git/) for ANY C/C++/asm/inc files.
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
    \( -path './vendor' -o -path './.cache' -o -path './.blood' -o -path './.git' -o -path './target' -o -path './build' \) -prune -o \
    -type f \( -name '*.c' -o -name '*.h' -o -name '*.cc' -o -name '*.cpp' -o -name '*.cxx' -o -name '*.S' -o -name '*.s' -o -name '*.inc' -o -name '*.inl' \) \
    -print | sort)

# 1c. Cross-check package.blood `c_sources` entries against ALLOWED_FILES + vendor/quickjs-ng/.
while IFS= read -r src; do
    if [[ "$src" == vendor/quickjs-ng/*.c ]]; then
        continue
    fi
    if ! is_allowed "$src"; then
        echo "FAIL: unapproved c_sources entry '$src' in package.blood" >&2
        exit 1
    fi
done < <(awk '/c_sources:/{flag=1;next} /\]/{if(flag)flag=0} flag' package.blood | grep -Eo '"[^"]+"' | tr -d '"')

# 2. Enforce hard C line-count cap.
total_loc=0
for f in "${actual_files[@]}"; do
    n=$(wc -l < "$f" | tr -d ' ')
    total_loc=$((total_loc + n))
done
echo "check-c: first-party runtime C LOC = ${total_loc} / ${MAX_C_LOC}"
if [[ "$total_loc" -gt "$MAX_C_LOC" ]]; then
    echo "FAIL: runtime C LOC (${total_loc}) exceeds budget (${MAX_C_LOC}). Move logic to Blood!" >&2
    exit 1
fi

# 3. Forbid unsafe libc functions & analyzer/diagnostic-suppression pragmas in runtime/*.
if grep -En '\b(strcpy|strcat|sprintf|vsprintf|gets|sscanf|system|popen|mktemp|tmpnam)\s*\(' "${actual_files[@]}"; then
    echo "FAIL: forbidden unsafe C API found in runtime/" >&2
    exit 1
fi
if grep -En 'pragma\s+clang\s+diagnostic\s+ignored|__clang_analyzer__|GCC\s+diagnostic\s+ignored' "${actual_files[@]}"; then
    echo "FAIL: diagnostic/analyzer suppression pragma found in runtime/" >&2
    exit 1
fi

# 4. Determine host-compilable C files.
OS="$(uname -s)"
HOST_C_FILES=()
for f in "${actual_files[@]}"; do
    [[ "$f" == *.c ]] || continue
    if [[ "$OS" == "Darwin" && "$f" == "runtime/sandbox_linux.c" ]]; then
        continue
    fi
    if [[ "$OS" == "Linux" && "$f" == "runtime/sandbox_macos.c" ]]; then
        continue
    fi
    HOST_C_FILES+=("$f")
done

TMP_DIR="$(mktemp -d /tmp/jam_check_c.XXXXXX)"
trap 'rm -rf "$TMP_DIR"' EXIT

# 5. Strict clang compile (-Werror) + compiled object `nm -u` unsafe-symbol audit (parallel).
compile_pids=()
for f in "${HOST_C_FILES[@]}"; do
    (
        obj="$TMP_DIR/$(basename "$f").o"
        clang -c -std=c11 -D_GNU_SOURCE -DQUICKJS_NG_BUILD \
            -Wall -Wextra -Wshadow -Wconversion -Wundef -Wformat=2 -Werror \
            -Iruntime -isystem vendor/quickjs-ng \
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
            -Iruntime -isystem vendor/quickjs-ng \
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
    echo "FAIL: Clang Static Analyzer reported findings in runtime/" >&2
    exit 1
fi
echo "check-c: clang --analyze passed (${#HOST_C_FILES[@]} files, 0 findings)"
