#!/usr/bin/env bash
set -euo pipefail

resolve_openssl_prefix() {
  if [ -d /opt/homebrew/opt/openssl@3/lib ]; then
    echo /opt/homebrew/opt/openssl@3
    return
  fi
  if [ -d /usr/local/opt/openssl@3/lib ]; then
    echo /usr/local/opt/openssl@3
    return
  fi
  if command -v brew >/dev/null 2>&1; then
    local p
    p="$(brew --prefix openssl@3 2>/dev/null || true)"
    if [ -n "$p" ] && [ -d "$p/lib" ]; then
      echo "$p"
      return
    fi
  fi
  echo "error: OpenSSL 3 not found. Install via 'brew install openssl@3'." >&2
  exit 1
}

HAS_LCRYPTO=0
for arg in "$@"; do
  if [ "$arg" = "-lcrypto" ]; then
    HAS_LCRYPTO=1
    break
  fi
done

if [ "$HAS_LCRYPTO" = "1" ]; then
  OPENSSL_PREFIX="$(resolve_openssl_prefix)"
  exec /usr/bin/ld "-L${OPENSSL_PREFIX}/lib" "$@"
fi
exec /usr/bin/ld "$@"
