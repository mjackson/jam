#!/usr/bin/env bash
# Runs as jamrun on the x86 Linux session image, inside the session lock.
set -euo pipefail
version=v1.17.0
digest=85c6eb98066b8c8bd513b2dd96fafd8f9863249ea653606bae1ca2e3a75c43d2
mkdir -p "$HOME/bin"
bin="$HOME/bin/oha"
if ! echo "$digest  $bin" | sha256sum -c --status 2>/dev/null; then
  tmp=$(mktemp "$bin.XXXXXXXX")
  trap 'rm -f "$tmp"' EXIT
  curl --fail --silent --show-error --location --retry 3 \
    "https://github.com/hatoo/oha/releases/download/$version/oha-linux-amd64" -o "$tmp"
  echo "$digest  $tmp" | sha256sum -c -
  chmod 755 "$tmp"
  mv "$tmp" "$bin"
fi
if [ "${1:-}" = "--install-only" ]; then
  exit 0
fi
exec python3 src/bench/box/http_ab.py "$@"
