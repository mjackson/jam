#!/usr/bin/env bash
set -euo pipefail

resolve_openssl_prefix() {
  if [ -d /opt/homebrew/opt/openssl@3/include ]; then
    echo /opt/homebrew/opt/openssl@3
    return
  fi
  if [ -d /usr/local/opt/openssl@3/include ]; then
    echo /usr/local/opt/openssl@3
    return
  fi
  if command -v brew >/dev/null 2>&1; then
    local p
    p="$(brew --prefix openssl@3 2>/dev/null || true)"
    if [ -n "$p" ] && [ -d "$p/include" ]; then
      echo "$p"
      return
    fi
  fi
  echo "error: OpenSSL 3 not found. Install via 'brew install openssl@3'." >&2
  exit 1
}

REAL_CLANG="/usr/bin/clang"
if [ ! -x "$REAL_CLANG" ]; then
  REAL_CLANG="$(command -v clang)"
fi

HAS_C=0
HAS_LCRYPTO=0
for arg in "$@"; do
  if [ "$arg" = "-c" ] || [ "$arg" = "-E" ]; then
    HAS_C=1
  elif [ "$arg" = "-lcrypto" ]; then
    HAS_LCRYPTO=1
  fi
done

EXTRA=()
if [ "$HAS_C" = "1" ] || [ "$HAS_LCRYPTO" = "1" ]; then
  if [ -d /opt/homebrew/opt/openssl@3/include ]; then
    OPENSSL_PREFIX=/opt/homebrew/opt/openssl@3
  elif [ -d /usr/local/opt/openssl@3/include ]; then
    OPENSSL_PREFIX=/usr/local/opt/openssl@3
  else
    OPENSSL_PREFIX="$(resolve_openssl_prefix)"
  fi
  if [ "$HAS_C" = "1" ]; then
    EXTRA+=("-isystem" "${OPENSSL_PREFIX}/include")
  fi
  if [ "$HAS_LCRYPTO" = "1" ]; then
    EXTRA+=("-L${OPENSSL_PREFIX}/lib")
  fi
fi

if [ "${#EXTRA[@]}" -gt 0 ]; then
  exec "$REAL_CLANG" "${EXTRA[@]}" "$@"
fi
exec "$REAL_CLANG" "$@"
