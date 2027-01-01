#!/usr/bin/env bash
# Runs as jamrun on the x86 Linux session image, inside the session lock.
set -euo pipefail

oha_version=v1.17.0
oha_digest=85c6eb98066b8c8bd513b2dd96fafd8f9863249ea653606bae1ca2e3a75c43d2

# Pinned Bun 1.5.x release for AOT comparator (`bun build --compile --aot`).
# Official SHASUMS256.txt:
#   https://github.com/oven-sh/bun/releases/download/bun-v1.5.0/SHASUMS256.txt
bun_tag=bun-v1.5.0
bun_version=1.5.0

mkdir -p "$HOME/bin"
bin="$HOME/bin/oha"
if ! echo "$oha_digest  $bin" | sha256sum -c --status 2>/dev/null; then
  tmp=$(mktemp "$bin.XXXXXXXX")
  trap 'rm -f "$tmp"' EXIT
  curl --fail --silent --show-error --location --retry 3 \
    "https://github.com/hatoo/oha/releases/download/$oha_version/oha-linux-amd64" -o "$tmp"
  echo "$oha_digest  $tmp" | sha256sum -c -
  chmod 755 "$tmp"
  mv "$tmp" "$bin"
  trap - EXIT
fi

sha256_verify() {
  local expected=$1
  local target=$2
  if command -v sha256sum >/dev/null 2>&1; then
    echo "$expected  $target" | sha256sum -c -
  else
    echo "$expected  $target" | shasum -a 256 -c -
  fi
}

os_name=$(uname -s)
arch_name=$(uname -m)
case "${os_name}-${arch_name}" in
  Linux-x86_64)
    bun_asset="bun-linux-x64.zip"
    bun_inner="bun-linux-x64/bun"
    bun_digest="a88270d43012c3dd0bf41f1977af753851c383b179c889ae1dba822c43533b8e"
    ;;
  Darwin-arm64)
    bun_asset="bun-darwin-aarch64.zip"
    bun_inner="bun-darwin-aarch64/bun"
    bun_digest="f194c2c97c18cf3b1e55b5be86bcc6f31d8fb614e196da266986df44027e6e67"
    ;;
  *)
    echo "http-prepare.sh: unsupported platform for pinned $bun_tag: ${os_name}-${arch_name}" >&2
    exit 1
    ;;
esac

bun_bin="$HOME/bin/bun"
bun_stamp="$HOME/bin/.bun.sha256"
if [ ! -x "$bun_bin" ] \
  || [ "$(cat "$bun_stamp" 2>/dev/null || true)" != "$bun_digest" ] \
  || [ "$("$bun_bin" --version 2>/dev/null || true)" != "$bun_version" ]; then
  bun_tmp_dir=$(mktemp -d "$HOME/bin/.bun.XXXXXXXX")
  trap 'rm -rf "$bun_tmp_dir"' EXIT
  curl --fail --silent --show-error --location --retry 3 \
    "https://github.com/oven-sh/bun/releases/download/$bun_tag/$bun_asset" \
    -o "$bun_tmp_dir/$bun_asset"
  sha256_verify "$bun_digest" "$bun_tmp_dir/$bun_asset"
  python3 - "$bun_tmp_dir/$bun_asset" "$bun_inner" "$bun_tmp_dir/bun" <<'PY'
import sys, zipfile
zip_path, inner_name, out_path = sys.argv[1:4]
with zipfile.ZipFile(zip_path, "r") as zf:
    with zf.open(inner_name, "r") as src, open(out_path, "wb") as dst:
        dst.write(src.read())
PY
  chmod 755 "$bun_tmp_dir/bun"
  installed_ver=$("$bun_tmp_dir/bun" --version)
  if [ "$installed_ver" != "$bun_version" ]; then
    echo "http-prepare.sh: expected Bun $bun_version, got $installed_ver" >&2
    exit 1
  fi
  mv "$bun_tmp_dir/bun" "$bun_bin"
  printf '%s\n' "$bun_digest" > "$bun_stamp"
  rm -rf "$bun_tmp_dir"
  trap - EXIT
fi

install_workspace_deps() {
  if [ ! -f "src/pnpm-workspace.yaml" ]; then
    return 0
  fi
  if command -v pnpm >/dev/null 2>&1; then
    pnpm --dir src install --frozen-lockfile --ignore-scripts \
      --filter @jam-test/app-10-hono-router \
      --filter @jam-test/app-04-zod-validation \
      --filter @jam-test/app-06-preact-ssr \
      --filter @jam-test/app-08-markdown-yaml
    return 0
  fi

  local app_dir
  for app_dir in \
    src/tests/apps/10-hono-router \
    src/tests/apps/04-zod-validation \
    src/tests/apps/06-preact-ssr \
    src/tests/apps/08-markdown-yaml; do
    if [ -f "$app_dir/package.json" ] && [ ! -d "$app_dir/node_modules" ]; then
      "$bun_bin" install --cwd "$app_dir" --ignore-scripts --no-save
    fi
    if [ -f "$app_dir/package.json" ] && [ ! -d "$app_dir/node_modules" ]; then
      echo "http-prepare.sh: bun install failed to populate $app_dir/node_modules" >&2
      exit 1
    fi
  done
}

install_workspace_deps

if [ "${1:-}" = "--install-only" ]; then
  exit 0
fi
exec python3 src/bench/box/http_ab.py "$@"
