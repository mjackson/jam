#!/usr/bin/env bash
# Sent over stdin so the checked-out revision need not contain this helper.
set -euo pipefail
name=${1:?supply a build name}
cd src

sha256_cmd() {
  if command -v sha256sum >/dev/null 2>&1; then
    sha256sum "$@"
  else
    shasum -a 256 "$@"
  fi
}

version=$(sed -n 's/.*toolchain:[[:space:]]*"\([^"]*\)".*/\1/p' workspace.blood | head -n 1)
if [ -z "$version" ]; then
  echo "build.sh: could not parse pinned Blood toolchain version from workspace.blood" >&2
  exit 1
fi

blood=""
if [ -x "$HOME/.blood/toolchains/v${version}/blood" ]; then
  blood="$HOME/.blood/toolchains/v${version}/blood"
elif command -v blood >/dev/null 2>&1; then
  cand=$(command -v blood)
  ver_out=$("$cand" --version 2>/dev/null || true)
  if [[ "$ver_out" == "blood ${version} "* || "$ver_out" == *"${version}"* ]]; then
    blood="$cand"
  fi
fi

if [ -z "$blood" ]; then
  curl -fsSL "https://raw.githubusercontent.com/anomalyco/blood/v${version}/tools/install/install.sh" | sh -s -- --version "${version}"
  if [ -x "$HOME/.blood/toolchains/v${version}/blood" ]; then
    blood="$HOME/.blood/toolchains/v${version}/blood"
  elif [ -x "$HOME/.blood/bin/blood" ]; then
    blood="$HOME/.blood/bin/blood"
  else
    echo "build.sh: Blood toolchain ${version} not found after install" >&2
    exit 1
  fi
fi

"$blood" --version
"$blood" pkg fetch

mkdir -p ../bins
tmp=$(mktemp -d "../bins/.${name}.XXXXXX")
trap 'rm -rf "$tmp"' EXIT

"$blood" build --release --lto thin --opt 3 jam.main -o "$tmp/jam"
has_bench=0
if [ -f tools/bench/package.blood ]; then
  "$blood" build --release --lto thin --opt 3 jam_bench.main -o "$tmp/jam-bench"
  has_bench=1
fi

test -x "$tmp/jam"

{
  "$blood" --version
  if command -v clang >/dev/null 2>&1; then clang --version; fi
  if command -v ld.lld >/dev/null 2>&1; then ld.lld --version; fi
  uname -smr
  if command -v readelf >/dev/null 2>&1; then
    echo "--- readelf -p .comment jam ---"
    readelf -p .comment "$tmp/jam" || true
  fi
} > "$tmp/toolchain.txt"

rm -rf "../bins/${name}.d"
mv "$tmp" "../bins/${name}.d"
trap - EXIT

rm -f "../bins/${name}"
ln -s "${name}.d/jam" "../bins/${name}"
cp ../revision "../bins/${name}.rev"
mv "../bins/${name}.d/toolchain.txt" "../bins/${name}.toolchain"

if [ "$has_bench" -eq 1 ] && [ -x "../bins/${name}.d/jam-bench" ]; then
  rm -f "../bins/${name}-bench"
  ln -s "${name}.d/jam-bench" "../bins/${name}-bench"
  sha256_cmd "../bins/${name}" "../bins/${name}-bench"
else
  rm -f "../bins/${name}-bench"
  sha256_cmd "../bins/${name}"
fi
