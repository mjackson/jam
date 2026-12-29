#!/usr/bin/env bash
# Offline checks. Never touch the live checkout's session or cloud account.
set -euo pipefail
dir=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
git init -q "$tmp"
cp "$dir"/{benchbox,self-destruct.sh,cloud-init-session.yaml} "$tmp/"
chmod +x "$tmp/benchbox" "$tmp/self-destruct.sh"
cd "$tmp"
export HOME="$tmp"
export HCLOUD_TOKEN=offline-sentinel
export PATH="$tmp:$PATH"
cat > hcloud <<'MOCK'
#!/usr/bin/env bash
set -eu
case "$*" in
  "server list -o json") cat servers ;;
  "server delete 123") echo "$2 $3" >> deleted; echo '[]' > servers ;;
  *) echo "unexpected cloud command: $*" >&2; exit 1 ;;
esac
MOCK
chmod +x hcloud

# 1. render checks
./benchbox render > userdata
if grep -Eq '@@|offline-sentinel' userdata; then exit 1; fi
grep -Fq "content: \"$(base64 < self-destruct.sh | tr -d '\n')\"" userdata
grep -q 'enable --now jam-bench-self-destruct.timer' userdata
if JAM_BENCH_BOX_TTL_HOURS=0 ./benchbox render 2>/dev/null; then exit 1; fi
if JAM_BENCH_BOX_TTL_HOURS=9 ./benchbox render 2>/dev/null; then exit 1; fi

# 2. destroy label & identity checks
mkdir -p .cache/bench
record() {
  echo '{"name":"jam-blood-abc","ip":"192.0.2.1","id":"123"}' >.cache/bench/box.json
}
record
echo '[{"id":123,"name":"jam-blood-abc","public_net":{"ipv4":{"ip":"192.0.2.1"}},"labels":{"managed-by":"other","session":"jam-blood-abc"}}]' >servers
if ./benchbox destroy 2>/dev/null; then exit 1; fi
test -f .cache/bench/box.json && test ! -e deleted

echo '[{"id":123,"name":"jam-blood-abc","public_net":{"ipv4":{"ip":"192.0.2.1"}},"labels":{"managed-by":"jam-blood-benchbox","session":"jam-blood-abc"}}]' >servers
./benchbox destroy
test ! -e .cache/bench/box.json

# Already-gone session clears state cleanly without calling delete again.
record
./benchbox destroy
test ! -e .cache/bench/box.json
test "$(cat deleted)" = 'delete 123'

# 3. HTTP transfers publish only complete studies with matching checksums.
record
echo '[{"id":123,"name":"jam-blood-abc","public_net":{"ipv4":{"ip":"192.0.2.1"}},"labels":{"managed-by":"jam-blood-benchbox","session":"jam-blood-abc"}}]' > servers
cat > ssh <<'MOCK'
#!/usr/bin/env bash
set -eu
test -z "${HCLOUD_TOKEN:-}"
file=${!#}
[[ $file == *" cat results/study/"* ]]
if [[ $file == *raw.jsonl && -f drop-read ]]; then
  rm drop-read
  echo partial
  exit 255
fi
cat "remote/${file##*/}"
MOCK
chmod +x ssh
mkdir remote
(
  cd remote
  files=(README.md metadata.json raw.jsonl summary.csv report.md)
  for file in "${files[@]}"; do echo "$file" > "$file"; done
  shasum -a 256 "${files[@]}" > checksums.txt
  echo corrupt >> raw.jsonl
)
if ./benchbox http-pull study >/dev/null 2>&1; then exit 1; fi
test ! -e .cache/bench/results/study
echo raw.jsonl > remote/raw.jsonl
touch drop-read
./benchbox http-pull study
test ! -e drop-read
diff -r remote .cache/bench/results/study
if ./benchbox http-pull study 2>/dev/null; then exit 1; fi
if ./benchbox http-ab same same 2>/dev/null; then exit 1; fi
if ./benchbox http-pull ../study 2>/dev/null; then exit 1; fi

# 4. build.sh checks with mocked blood, clang, ld.lld, and readelf.
mkdir -p src/tools/bench bins
printf 'Workspace {\n    toolchain: "0.0.22"\n}\n' > src/workspace.blood
touch src/tools/bench/package.blood
echo rev-trial > revision
cat > blood <<'MOCK'
#!/usr/bin/env bash
set -eu
printf '%s\n' "$*" >> "$(dirname "$0")/blood.log"
case "${1:-}" in
  --version) echo "blood 0.0.22 (mock)" ;;
  pkg) exit 0 ;;
  build)
    out=""
    prev=""
    for a in "$@"; do
      if [ "$prev" = "-o" ]; then out="$a"; fi
      prev="$a"
    done
    test -n "$out"
    if [ "${FAIL_BUILD:-0}" = "1" ]; then exit 1; fi
    printf '#!/bin/sh\necho mock\n' > "$out"
    chmod +x "$out"
    ;;
  *) exit 1 ;;
esac
MOCK
for cmd in clang ld.lld readelf; do
  printf '#!/bin/sh\necho "%s $*"\n' "$cmd" > "$cmd"
  chmod +x "$cmd"
done
chmod +x blood

bash "$dir/build.sh" trial
test -x bins/trial && test -x bins/trial.d/jam && test -x bins/trial-bench && test -x bins/trial.d/jam-bench
test "$(cat bins/trial.rev)" = "rev-trial"
test -s bins/trial.toolchain
grep -q '^pkg fetch$' blood.log
grep -q '^build --release --lto thin --opt 3 jam\.main -o ' blood.log
grep -q '^build --release --lto thin --opt 3 jam_bench\.main -o ' blood.log
grep -q 'readelf -p .comment' bins/trial.toolchain

# Without tools/bench/package.blood, jam-bench must not be built or symlinked.
: > blood.log
rm src/tools/bench/package.blood
bash "$dir/build.sh" no-bench
test -x bins/no-bench && test -x bins/no-bench.d/jam
test ! -e bins/no-bench-bench && test ! -e bins/no-bench.d/jam-bench
if grep -q 'jam_bench\.main' blood.log; then exit 1; fi

# Failed builds must not leave partial bins/bad artifacts behind.
if FAIL_BUILD=1 bash "$dir/build.sh" bad 2>/dev/null; then exit 1; fi
test ! -e bins/bad && test ! -e bins/bad.d && test ! -e bins/bad-bench

echo 'Offline benchbox checks passed'
