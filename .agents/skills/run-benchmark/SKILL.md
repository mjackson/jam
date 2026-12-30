---
name: run-benchmark
description: Run official Jam benchmarks and paired HTTP A/B comparisons on a temporary, isolated Hetzner Cloud Linux server using the jam-bench project, retrieve verified results, and confirm deletion.
---

# Run Jam benchmarks on Linux

All **official** benchmarks must run on a dedicated, isolated Linux server provisioned through the Hetzner `jam-bench` project using `bench/box/benchbox`. Light or quick local benchmarks (`make bench BENCH_ARGS="200 8 3"`, `python3 bench/compare.py`) may be used during development for quick directional numbers, but they are too noisy to report as official results.

Run `bench/box/benchbox` from the repository root (or inside an isolated feature worktree). Provisioning a funded server requires user authorization for temporary cloud infrastructure. Do not create snapshots or modify shared `jam-bench` project resources (snapshots, firewall, SSH keys), and do not touch sessions belonging to other repositories (`jam-jsc`, `jam-qjs`).

To explain a performance gap after measuring it, use [profile-performance](../profile-performance/SKILL.md).

## Prerequisites

- Install Git, Python 3, OpenSSH, and the Hetzner `hcloud` CLI locally.
- Use the dedicated `jam-bench` project read/write token from `~/.config/jam-bench/hcloud-token` (mode `600`) or `HCLOUD_TOKEN`. Never print or commit the token. Override the directory with `JAM_BENCH_BOX_CONFIG_DIR` if needed.
- The shared `jam-bench` setup must already provide:
  - Registered `id_ed25519` / `id_ed25519.pub` key pair in `~/.config/jam-bench` (matched as `jam-benchbox-<first-12-md5-hex>`).
  - The `jam-benchbox` firewall.
  - An available trusted x86 snapshot labeled `managed-by=jam-benchbox,role=image,arch=x86`.
  - Preinstalled Ubuntu build tools (`clang`, `ld.lld`, `nm`, `python3`, `libssl-dev`).
- On build, `bench/box/build.sh` reads the pinned Blood toolchain version from each synced revision's `workspace.blood` and installs it automatically under `/home/jamrun/.blood` if not already present.
- `benchbox` delivers the Hetzner token over SSH to a root-only file (`/root/.hcloud-token`, mode `600`) for the on-box TTL self-destruct timer. Cloud-init never contains the token. Builds and benchmarks run as the unprivileged `jamrun` user. Only sync trusted, reviewed commits.
- This repository's sessions use label `managed-by=jam-blood-benchbox` and names `jam-blood-<hex>`, keeping them isolated from `jam-jsc` and `jam-qjs` sessions.

Before provisioning for a historical comparison, verify that each revision has `workspace.blood` and can build `jam.main` (and `tools/bench/package.blood` if running `benchbox bench`).

## Session and cleanup

The default server is `ccx33` in Hillsboro (`hil`) with 8 dedicated vCPUs and a 240 GB disk. Override with `JAM_BENCH_BOX_TYPE` and `JAM_BENCH_BOX_LOCATION`, keeping in mind that the `jam-benchbox` snapshot is sized from a `ccx33` disk — smaller server types (`ccx23`, `ccx13`) fail with `image disk is bigger than server type disk`.

A stopped server still bills. **Always destroy the session and verify deletion**, including on error. Use the `EXIT` trap below in unattended scripts. State is stored under `.cache/bench/`; keep it until deletion is verified, and do not share a checkout between sessions. The two-hour on-box self-destruct timer is a backup (override with `JAM_BENCH_BOX_TTL_HOURS`, whole number `1`–`8`, before `create`).

If provisioning is interrupted, check `bench/box/benchbox list` for the exact server name printed at creation. If local state is missing, verify that session's ID, name, and `managed-by=jam-blood-benchbox` label before deleting only that server. Never bulk-delete other sessions.

```bash
set -euo pipefail
box=bench/box/benchbox
"$box" list
"$box" create
trap '"$box" destroy && "$box" list' EXIT
trap 'exit 130' INT TERM HUP
"$box" status
"$box" sync HEAD
"$box" build candidate
"$box" prepare
"$box" exec lscpu -p=cpu,core,socket
# Example only for an 8-vCPU VM with SMT pairs 0/4, 1/5, 2/6, 3/7 (adjust to lscpu output).
export JAM_SERVER_CPUS=0,1,2,4,5,6
"$box" bench smoke candidate 10000 32 100
```

- `sync [ref]` transfers a committed source archive (`workspace.blood`, `Makefile`, `packages`, `scripts`, and conditional `package.lock`, `tools`, `bench`, `examples`), excluding local caches and credentials, and atomically replaces `/home/jamrun/src`. Release binaries in `~/bins` and results in `~/results` survive syncs.
- `build <name>` runs `blood build --release --lto thin --opt 3` for `jam.main` (and `jam_bench.main` if `tools/bench/package.blood` exists), matching `scripts/package.py`, and records compiler metadata plus `readelf -p .comment` in `~/bins/<name>.toolchain`.
- `prepare` installs and SHA-256-verifies the pinned Linux x86-64 `oha` (`v1.17.0`) binary into `~/bin/oha` and prints host CPU topology and tool versions.
- `bench <result> <build> [reqs] [concurrency] [density]` runs `bins/<build>-bench` (pinned with `JAM_SERVER_CPUS` if set) and saves metadata plus output to `.cache/bench/results/<result>.txt`.
- `exec <cmd> [args...]` runs inspection commands as `jamrun`.
- `pull <filename>` recovers a file from `~/results/<filename>` if a transfer is interrupted. Always use unique result names.

## Comparing two revisions (HTTP A/B)

Use the same session and deletion trap as above. Replace the `sync`/`build`/`prepare`/`bench` commands with:

```bash
"$box" sync "$BASE"
"$box" build before
"$box" sync "$CANDIDATE"
"$box" build after
"$box" sync HEAD
"$box" prepare
"$box" exec lscpu -p=cpu,core,socket
# Optional: override both masks after inspecting lscpu (never share a physical core).
# export JAM_SERVER_CPUS=0,1,2,4,5,6 JAM_CLIENT_CPUS=3,7
JAM_HTTP_RESULT=hello-compute "$box" http-ab before after \
  --workloads hello,compute --workers 1,6 --pairs 6
study=.cache/bench/results/hello-compute
python3 bench/box/http_report.py "$study"
(cd "$study" && shasum -a 256 -c checksums.txt)
```

How `http-ab` works:

- Compiles separate `.jam` artifacts for each binary from the synced harness (`bench/hello.ts`, `bench/compute.ts`).
- Reserves the final physical core and its SMT siblings for the client (`Python` + `oha`) by default, and pins `jam serve` to the remaining physical cores. If overriding, set **both** `JAM_SERVER_CPUS` and `JAM_CLIENT_CPUS`; the runner rejects shared physical cores.
- Defaults are `--workloads hello,compute --pairs 6 --samples 5 --warmup-ms 1000 --duration-ms 1000` (and `--workers 1,<server-cpu-count>`). Use `--connections` to override the default `32`. Use `--requests N` instead of `--warmup-ms`/`--duration-ms` for fixed-work windows. One pair with short windows is a smoke test only.
- Runs alternating paired blocks (`A,B` then `B,A`) with a fresh `jam serve` process on an ephemeral `127.0.0.1` port per arm. Measures time to first HTTP 200 response (`coldMs`), validates startup response bodies and SHA-256 `responseHash`, requires 100% HTTP 200 and zero `oha` errors in warmup and measured windows, and sums Linux `VmRSS` across the full process tree via `/proc/<pid>/status`.
- `JAM_HTTP_RESULT` sets a unique study directory name (defaults to UTC timestamp). Dropped SSH reads are retried once before cleanup; recover manually with `"$box" http-pull <name>` before destroying the box.
- Keep `README.md`, `metadata.json`, `raw.jsonl`, `summary.csv`, `report.md`, and `checksums.txt` together. Archive results and deletion confirmation outside the worktree before removing any temporary worktree, excluding credentials and private data.

## Reporting and follow-up

Report the host (`ccx33`, kernel, CPU topology/pinning), exact revisions, Blood/clang/lld versions, flags, worker counts, connection counts, request counts, paired medians, both run orders (`base first / candidate first`), min–max range, p50/p99, first-response time, end-of-run process-tree RSS, artifact path, and final `benchbox list` deletion confirmation.

| Observation | Follow-up |
|---|---|
| A faster arm retains more RSS | Compare equal request counts (`--requests`) after equal warmup work. Separate host RSS from per-worker anonymous pages. |
| A p99 spike in a short run | Lengthen `--duration-ms` or increase `--requests`, repeat both orders, and inspect error counts. |
| High spread between pairs | Inspect `lscpu -p=cpu,core,socket` and verify `JAM_SERVER_CPUS` and `JAM_CLIENT_CPUS` are on disjoint physical cores. |
| Unexpected speedup | Verify response bodies, `responseHash`, completed request counts, and compiled `.jam` artifact sizes/hashes. |
| Toolchain or flag change | Check `bins/<name>.toolchain` (`blood --version`, `clang --version`, `ld.lld --version`, `readelf -p .comment`). |
| Rebase after measurement | Rerun affected workloads and report the exact tested revisions separately from the pushed/PR head. |
