#!/usr/bin/env bash
set -euo pipefail

# Mechanical C safety & budget guardrail for Jam.
# Enforces:
#   1. Explicit allowlist of first-party C files under runtime/
#   2. Hard total line-count cap (ratcheted down as C is migrated to Blood)
#   3. Zero forbidden unsafe libc calls
#   4. Zero strict clang warnings (-Wall -Wextra -Wshadow -Wconversion -Wundef -Wformat=2 -Werror)
#   5. Zero Clang Static Analyzer warnings

MAX_C_LOC=5900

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

# 1. Verify exact allowlist (no unapproved C/H files added under runtime/).
actual_files=()
while IFS= read -r f; do
    actual_files+=("$f")
done < <(find runtime -maxdepth 2 -type f \( -name '*.c' -o -name '*.h' \) | sort)

for f in "${actual_files[@]}"; do
    found=0
    for a in "${ALLOWED_FILES[@]}"; do
        if [[ "$f" == "$a" ]]; then
            found=1
            break
        fi
    done
    if [[ "$found" -eq 0 ]]; then
        echo "FAIL: unapproved C file '$f' (see AGENTS.md and scripts/check_c.sh)" >&2
        exit 1
    fi
done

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

# 3. Forbid unsafe libc functions in runtime/*.c and runtime/*.h.
if grep -En '\b(strcpy|strcat|sprintf|vsprintf|gets|sscanf)\s*\(' "${actual_files[@]}"; then
    echo "FAIL: forbidden unsafe C string function found in runtime/" >&2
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

# 5. Strict clang syntax + warning check (-Werror) with third_party as -isystem.
clang -fsyntax-only -std=c11 -DQUICKJS_NG_BUILD \
    -Wall -Wextra -Wshadow -Wconversion -Wundef -Wformat=2 -Werror \
    -Iruntime -isystem third_party/quickjs-ng \
    "${HOST_C_FILES[@]}"
echo "check-c: strict clang -Werror passed (${#HOST_C_FILES[@]} files)"

# 6. Clang Static Analyzer (zero warnings).
TMP_PLIST="$(mktemp /tmp/jam_clang_sa.XXXXXX.plist)"
trap 'rm -f "$TMP_PLIST"' EXIT
sa_failed=0
for f in "${HOST_C_FILES[@]}"; do
    out="$(clang --analyze -std=c11 -DQUICKJS_NG_BUILD \
        -Iruntime -isystem third_party/quickjs-ng \
        -Xanalyzer -analyzer-output=text \
        "$f" -o "$TMP_PLIST" 2>&1)"
    if [[ -n "$out" ]]; then
        echo "$out" >&2
        sa_failed=1
    fi
done
if [[ "$sa_failed" -ne 0 ]]; then
    echo "FAIL: Clang Static Analyzer reported findings in runtime/" >&2
    exit 1
fi
echo "check-c: clang --analyze passed (${#HOST_C_FILES[@]} files, 0 findings)"
