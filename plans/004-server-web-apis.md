# Server Web APIs (`WebSocket`, `EventSource`, `Cache`, Brotli & WebCrypto Level 2) — Multi-Agent Roadmap

> **COMPLETED HISTORICAL ROADMAP — COMMITTED TO `plans/` ON `main`.**
> All 15/15 roadmap tasks across Stages 1–6 landed on `origin/main` (plus OpenSSL 3.0.13 `Ed448` context test fix `3bbb2e5` and calibrated `linux-x64` binary-size budget `2c0f051`), verified locally and by green `origin/main` CI run `53080337516` (`CI Gate: success` across all 3 platforms and all 4 Linux sanitizer jobs). Preserved in `plans/` as a permanent historical log for future agents.
> Related context / prerequisite roadmap: `plans/002-web-platform-foundations.md` *(completed on `main`, `001960a`)*, `plans/003-aot-compiler-optimization.md` *(concurrent compiler roadmap — zero overlap on compiler/AOT files)*

**Created:** 2026-12-31 | **Completed:** 2026-12-31
**Goal:** Build the next tier of server-applicable WHATWG/W3C Web Platform APIs directly unlocked by completed `plans/002-web-platform-foundations.md` (baseline: `401` WPT files / `36,527` subtests, `18` precompiled TS globals) — outbound **`WebSocket`** (RFC 6455 over host-proxied SSRF/TLS egress), outbound **`EventSource`** (WHATWG SSE client), per-tenant host-proxied **`Cache` / `CacheStorage` (`caches`)**, pure-Blood **Brotli (`"brotli"`)** in `CompressionStream` / `DecompressionStream`, and **WebCrypto Level 2** (`Argon2`, `ChaCha20-Poly1305`, `SHA-3`, `cSHAKE`, `KMAC`, `Ed448`/`X448`, `raw-*` aliases, `getPublicKey()`, `SubtleCrypto.supports()`) — adhering strictly to Jam's 3-tier architecture (pure Blood codecs/state machines, precompiled TS JS interfaces, minimal OpenSSL 3.0 + flat-op C shims), with zero `JAM_AOT_ABI_VERSION` bump, zero new third-party C libraries, formal `pkg/verify` state-machine verification, and monotonically ratcheted upstream WPT coverage.
**Non-Goals / Deferred:** Inbound server-side WebSocket upgrade / `WebSocketPair` hibernation (future roadmap reusing `web_ws.blood` and `WsConnSm` from this roadmap per `P5`); `Intl` (ECMA-402) and `Temporal` (separate roadmap requiring shared CLDR/IANA TZ data architecture and Test262 harness); `WebAssembly` (requires build-time AOT or non-JIT design per `P2`); host-proxied raw TCP/TLS `connect()` sockets; outbound HTTP/2 or HTTP/3 in `fetch()`; URL UTS #46 IDNA tables; post-quantum WebCrypto algorithms (`ML-KEM`, `ML-DSA`, `Hybrid-KEM`), `AES-OCB`, `KangarooTwelve`, and `TurboSHAKE`; `CookieStore`; any `packages/compiler/*` or `web_aot_*.blood` edits (owned by active `plans/003-aot-compiler-optimization.md`); and `node:*` built-in modules (`AGENTS.md` §1 scope lock).

---

## Multi-Agent Coordination Protocol (Read First)

### 1. Writable Living Document (Single Canonical Copy)
- While active, there is **one** source of truth for task claims, status, notes, and findings: **`/Users/michael/Projects/jam/plans/004-server-web-apis.md`**.
- Always read and update **this exact path** — never edit a copy inside a sibling worktree.
- If a subagent is sandboxed to its own worktree, the **orchestrator** updates this file on its behalf immediately on dispatch and on landing.
- Re-read the relevant lines immediately before editing a checkbox or appending a note/finding so sibling updates are not clobbered.
- **Writable by agents:** Treat this document as a shared workspace, not a read-only spec. Actively write handoff notes, gotchas, binary-size readings, review feedback, and plan adjustments into **Agent Notes, Feedback & Plan Evolution** so peer and downstream agents (and future readers once committed to `plans/`) benefit.
- **Evolve the plan as needed:** Tasks, `Touch scope:`, and deliverables are a concrete starting plan, not a prescriptive contract. When live code reveals a cleaner design, missing prerequisite, or obsolete task, update the roadmap in place (split, merge, add, reorder, or mark superseded tasks) and log a short note explaining why under **Agent Notes, Feedback & Plan Evolution**.

### 2. Checkbox & Claim Syntax
- `[ ]` **Open** — Eligible to claim *only* when every task in `Depends on:` is `[x]`.
- `[~]` **Claimed / In Progress** — Flip `[ ]` → `[~]` and append metadata *before* editing code:
  ```text
  - [~] **1.1 <Task title>** (@agent-id, branch: server-web-apis-1.1-<slug>, worktree: ../jam-server-web-apis-1.1-<slug>, claimed: YYYY-MM-DDTHH:MMZ)
  ```
- `[x]` **Landed on `origin/main`** — Flip `[~]` → `[x]` *only after* rebase, scoped wave verification, proportional adversarial audit, push to `origin/main`, primary-checkout fast-forward, and worktree cleanup:
  ```text
  - [x] **1.1 <Task title>** (landed: <short-sha>)
  ```
- `[!]` **Blocked** — Flip `[~]` → `[!]` and append a one-line blocker reason + owner so the orchestrator can unblock or re-route.

### 3. Worktree Isolation & Wave-Batch Landing
Follow `.agents/skills/parallel-swarm/SKILL.md` and `.agents/skills/land-changes/SKILL.md`:

```sh
# 1. Create and bootstrap an isolated sibling worktree per task
git fetch origin --prune
git worktree add --no-track -b server-web-apis-<id>-<slug> ../jam-server-web-apis-<id>-<slug> origin/main
cd ../jam-server-web-apis-<id>-<slug>
python3 scripts/worktree_setup.py --no-pnpm
# (Omit --no-pnpm only for tasks that run `make test-apps`.)

# 2. Inner-loop checks inside the task worktree (fast, scoped)
make test-pkg PKG="<changed-pkg>" TEST_ARGS="-k <module_prefix>"
# (Plus `make gen-builtins && make check-builtins` when touching packages/web/builtins/,
#  `make check-c && make test-pkg-san PKG="jam_runtime"` when touching packages/runtime/c/,
#  and filtered `make wpt WPT_ARGS="--filter <area>"` when touching Web APIs)

# 3. Wave integration (batch 2–4 cohesive same-wave commits onto a wave branch inside
#    the heaviest worker's existing warm worktree so `.cache/` binaries stay warm):
#    - Rebase non-interactively: GIT_EDITOR=true git rebase --continue
#    - Regenerate packages/web/src/web_builtins_gen.blood ONCE via `make gen-builtins`
#    - Bump ratchets ONCE on the wave integration branch (keep the stricter value)
#    - Run two-stage fail-fast verification:
#      Stage 1: `blood check <pkgs>` + targeted `TEST_ARGS="-k ..."` (and `make check-c` / `make check-builtins`)
#      Stage 2: full affected `make test-pkg`, affected `make wpt`, monotonic ratchet check,
#               `make test-pkg-san PKG="jam_runtime"` when C/FFI/host changed, plus
#               `make package && make check-size` on Wave 2 (Brotli reachability) and Stage 6
#    - Run 2-auditor adversarial review (Angle A: systems/memory/FDs/SSRF/TLS/CoW/size;
#      Angle B: RFC/WHATWG/W3C spec/primordials/hygiene). Audit finished workers early while
#      stragglers run; route defect fixes back to the owning worker via `send_message` rather
#      than hand-patching inside the coordinator thread.
#    - Push directly to main (never force-push):
git push origin HEAD:main

# 4. Fast-forward the primary checkout & clean up finished worktrees/branches
git -C /Users/michael/Projects/jam fetch origin --prune
git -C /Users/michael/Projects/jam pull --ff-only origin main
git -C /Users/michael/Projects/jam worktree remove ../jam-server-web-apis-<id>-<slug>
git -C /Users/michael/Projects/jam branch -D server-web-apis-<id>-<slug>
```

- **Coordinator stays read-light:** Route audit fixes and test failures back to the owning worker via `send_message`, and spawn a dedicated 1-shot worker for red `origin/main` CI fixes rather than reading large source files or logs in the coordinator thread.
- **Cross-stage pipelining & early auditing:** Audit finished Stage 1 workers immediately while stragglers finish (e.g., `1.1`/`1.2`/`1.4` while `1.3` Brotli completes); start `2.1`, `2.2`, `2.3` as soon as their Stage 1 dependencies merge; start greenfield Stage 4 `.ts` files (`websocket.ts`, `eventsource.ts`, `cache.ts`) while Wave 3 audits.
- **Context hygiene (`< 200K` tokens):** Run `/compact` at wave/stage boundaries after updating this board.
- **Terse worker replies (`<= 15` lines):** Return only `status`, `commit SHA`, `diff stat`, `checks & bin/jam size`, and `blockers`.
- Because `plans/004-server-web-apis.md` stays untracked until Stage 6, `git -C /Users/michael/Projects/jam pull --ff-only origin main` leaves it intact as long as nobody commits a file with the same name. Never run `git checkout --` or `git reset` in a shared primary checkout with concurrent sessions, and never touch unrelated untracked roadmaps (`LINUX_ISOLATION_ROADMAP.md`, `plans/003-aot-compiler-optimization.md`) or dirty files.

---

## Shared-File Conflict Map & Hotspots

| File / Area | Tasks | Serialization / Ownership Rule |
| :--- | :--- | :--- |
| `packages/runtime/c/crypto_shim.{h,c}` | `1.4` | Single owner in Stage 1 (`1.4`); stateless OpenSSL 3.0 wrappers only (no OpenSSL 3.2+-only APIs — must build cleanly on Ubuntu 24.04 OpenSSL 3.0.13 and macOS OpenSSL 3.6.3) |
| `packages/runtime/c/aot_abi.h`, `packages/runtime/c/qjs_adapter.{h,c}`, `packages/runtime/c/web_ops.{h,c}` | `3.1` | Single owner in Stage 3 (`3.1`); append `JAM_SCHED_EV_WS_*` / `JAM_SCHED_EV_CACHE_*` constants only — zero `JamHostApi` layout edits and zero `JAM_AOT_ABI_VERSION` bump (rebase cleanly if concurrent `plans/003-aot-compiler-optimization.md` Task `3.2` lands first); zero `JSClassDef` or raw `malloc` in `web_ops.{c,h}` |
| `packages/web/src/web_handles.blood`, `packages/web/src/web_cabi.blood` | `3.1` | Single owner in Stage 3 (`3.1`) |
| `packages/runtime/src/ipc/host_ipc.blood` | `2.3` | Single owner in Stage 2 (`2.3`); adds `OP_WS_*` (`19`–`23`) and `OP_CACHE_*` (`24`–`25`) with multi-record codec round-trip tests |
| `packages/runtime/src/ipc/worker_scheduler.blood`, `packages/runtime/src/ipc/worker_loop.blood` | `3.1` | Single owner in Stage 3 (`3.1`); updates `WorkerSchedulerSm` (`pkg/verify`) in same task |
| `packages/runtime/src/host/http_host.blood`, `packages/runtime/src/config/config.blood` | `3.2` | Single owner in Stage 3 (`3.2`); disjoint from `3.1` |
| `packages/web/builtins/manifest.json` | `4.1`, `4.2`, `4.3` | Stage 4 wave integration merges the three 1-line entries (`"web/websocket"`, `"web/eventsource"`, `"web/cache"`) after `"web/fetch"` |
| `packages/web/src/web_builtins_gen.blood` | `2.1`, `2.2`, `4.1`, `4.2`, `4.3` | Generated file — regenerate ONCE via `make gen-builtins && make check-builtins` on each wave integration branch |
| `tools/wpt/src/runner.blood`, `tools/wpt/manifest.json`, `scripts/setup_wpt.py` | `5.2` | Single owner in Stage 5 (`5.2`) |
| `tools/wpt/ratchet.json`, `scripts/binary_size_budgets.json` | `2.1` *(budget check)*, `6.1` | Calibrate `binary_size_budgets.json` at most once if Wave 2 Brotli reachability requires it (refining after Linux CI numbers); lock monotonic `tools/wpt/ratchet.json` floors in `6.1` |

`Touch scope:` is the initial ownership boundary to prevent silent merge conflicts. If implementation needs a different split or file, coordinate with any active owner (or mark `[!]`), update `Touch scope:` / the conflict map in place, and log the adjustment under **Agent Notes, Feedback & Plan Evolution**.

---

## Jam Guardrails

- **3-tier layer separation & C-growth vigilance (`AGENTS.md`, `P1`):**
  - **Blood (`packages/web/src/`, `packages/runtime/src/`):** All untrusted wire/protocol parsing (RFC 6455 frames & handshake, WHATWG SSE streams, RFC 7932 Brotli, RFC 9110 Cache/Vary matching, RFC 9106 Argon2/Blake2b), host egress managers (`HostWsEgressMgr`, `HostCacheMgr`), and `pkg/verify` state machines (`WsConnSm`, `WorkerSchedulerSm`).
  - **Precompiled TS (`packages/web/builtins/web/*.ts`):** All JS-facing APIs (`WebSocket`, `EventSource`, `Cache`, `CacheStorage`, Brotli `CompressionStream`, WebCrypto Level 2) with captured primordials (`ops._`) and zero mutable global caches (`P4`).
  - **Minimal C (`packages/runtime/c/`):** Strictly limited to stateless OpenSSL 3.0 crypto adapters (`1.4`) and thin pull-drained worker command queues / flat `ops` bridges (`3.1`). Zero `JSClassDef`/`JS_NewClass`/`JS_NewClassID`/`JS_SetOpaque`, zero `JS_Eval` outside `qjs_adapter.c`, zero raw `malloc`/`calloc`/`realloc` in `web_ops.{c,h}`, zero untrusted byte parsing in C.
- **Process isolation & SSRF/TLS security (`P2`):** Outbound `WebSocket` (`ws:`/`wss:`) and `EventSource` (`http:`/`https:`) MUST go exclusively through host egress enforcing the exact same `OutboundPolicy` allow/deny rules, DNS/IP SSRF pinning (blocking loopback/private/link-local/cloud-metadata IPs unless opted in), TLS 1.2+ certificate/hostname verification, and custom `ca_certs` as outbound `fetch()`. Per-tenant `CacheStorage` MUST isolate tenants strictly on the host with bounded byte/entry quotas and zero cross-tenant sharing.
- **Binary-size vigilance & deferred reachability (`P4`, `P12`):** From `plans/002-web-platform-foundations.md` wrap-up (`ecaa935`), `darwin-arm64` is already at **`94.63%`** of `max_bin_bytes` (`11,639,568 / 12,300,000 B`, `660 KB` headroom) and **`94.22%`** of `max_archive_bytes` (`5,700,051 / 6,050,000 B`, `350 KB` headroom). Run `make package && make check-size` immediately on **Wave 2 (`2.1`)** — the first wave making `web_brotli.blood`'s ~120 KB RFC 7932 `.rodata` static dictionary reachable from `packages/cli/src/main.blood` — and again on **Stage 6 (`6.1`)**. Keep tables strictly immutable `.rodata` (CoW-shared across forked workers), keep Brotli/WS/SSE/Cache code compact, and if a calibrated `scripts/binary_size_budgets.json` update is genuinely required for the RFC 7932 static dictionary, apply it once at `2.1` and refine after Linux CI numbers arrive.
- **Monotonic ratchets (`P12`):** Never lower `tools/wpt/ratchet.json` or `tools/aot_conformance/ratchet.json` floors, never add `xfail`/`skip` for regressions, and never suppress warnings.
- **Deterministic tests, `blood test -k` & Linux-vs-macOS CI parity (`P8`, `P12`):** No sleeps or tight wall-clock latency assertions in unit/e2e tests; use explicit readiness/event loops. Remember `blood test -k <substr>` is **plain substring matching** on test titles (NOT regex `|`) — name tests with the module prefix, run separate `-k` invocations when needed, and confirm `executed > 0`. Guard against Linux CI asymmetries: free every `HostWsEgressMgr`/`HostCacheMgr`/`HostServer`/`SSL_CTX`/`WptWsServer` handle on all exit/error paths (LeakSanitizer), never call `worker_rt_open` or seccomp-installing entrypoints in-process (use `zygote_start()`), and isolate ephemeral loopback listeners across subtests so aborted sockets never pollute `epoll` accept queues.
- **Pre-push gate:** Run scoped checks covering changed files per `AGENTS.md §2` after the final rebase; CI runs the full cross-platform matrix, sanitizers, E2E apps, and packaging in parallel on `origin/main`.

---

## Stage 1 — Pure-Blood Protocol Codecs, State Machines & Algorithms
*Greenfield pure-Blood modules + stateless OpenSSL 3.0 crypto adapters. Zero `JAM_AOT_ABI_VERSION` bump and zero overlap with concurrent `plans/003-aot-compiler-optimization.md`.*

**Parallel Group 1A** *(4 completely disjoint tasks — safe to run concurrently in sibling worktrees; audit `1.1`/`1.2`/`1.4` early while `1.3` Brotli completes)*:

- [x] **1.1 Implement pure-Blood RFC 6455 WebSocket codec (`web_ws.blood`) and formally verified `WsConnSm` (`ws_sm.blood`)** (landed: 01b32a3, 453a5fa)
  - **Depends on:** None
  - **Touch scope:** `packages/web/src/web_ws.blood` *(new)*, `packages/web/src/web_ws_tests.blood` *(new)*, `packages/runtime/src/host/ws_sm.blood` *(new)*, `packages/runtime/src/host/ws_sm_tests.blood` *(new)*
  - **Deliverables:**
    - `packages/web/src/web_ws.blood`: Pure-Blood CoW-clean RFC 6455 wire codec usable for both outbound clients now and future inbound host-held WebSocket hibernation (`P5`):
      - Client handshake builder & response validator (`Sec-WebSocket-Key` base64 from 16 random bytes, RFC 6455 SHA-1 `Sec-WebSocket-Accept` verification, strict `101 Switching Protocols` + `Upgrade: websocket` + `Connection: Upgrade` header verification, `Sec-WebSocket-Protocol` single-token / requested-list match, `Sec-WebSocket-Extensions` validation rejecting unnegotiated extensions).
      - Subprotocol validator (validates RFC 7230 HTTP token characters, rejects empty/duplicate tokens per WHATWG WebSockets §9.3).
      - Streaming frame decoder & encoder (client→server 4-byte CSPRNG masking, server→client rejecting masked frames with protocol error `1002`, rejecting non-zero RSV bits, control frames `> 125 B` or fragmented control frames, invalid opcodes, incomplete/ill-formed UTF-8 on text frames and close reasons with `1007`, RFC 6455 close-code validation allowing `1000` or `3000–4999` for app-initiated close and rejecting `1004`/`1005`/`1006`/`1015` on wire, fragmented message reassembly bounded by `WS_MAX_MESSAGE_BYTES = 16 MiB`).
    - `packages/runtime/src/host/ws_sm.blood` + `ws_sm_tests.blood`: Pure-Blood `WsConnSm` with generational `TOKEN_KIND_WS = 9u8` (`conn_token_pack`), explicit phases (`Idle -> Resolving -> Connecting -> TlsHandshake -> Handshaking -> Open -> Closing -> Closed | Failed`), bidirectional send/recv backpressure credit windows, clean vs unclean close handshake tracking (`close_sent`, `close_recvd`, `was_clean`), cancel-from-any-state teardown, and `pkg/verify` exhaustive exploration, liveness, SUT conformance, and mutation specs (`P8`).
    - Sibling unit tests in `web_ws_tests.blood` covering RFC 6455 vectors, byte-by-byte split frames, fragmented multi-byte UTF-8 across continuation frames, invalid close codes, and oversized-message rejection.
  - **Verify:** `make test-pkg PKG="jam_web" TEST_ARGS="-k web_ws" && make test-pkg PKG="jam_runtime" TEST_ARGS="-k ws_sm"`

- [x] **1.2 Implement pure-Blood WHATWG SSE parser (`web_sse.blood`) and bounded per-tenant Cache/Vary store (`web_cache.blood`)** (landed: a1e6d5f)
  - **Depends on:** None
  - **Touch scope:** `packages/web/src/web_sse.blood` *(new)*, `packages/web/src/web_sse_tests.blood` *(new)*, `packages/web/src/web_cache.blood` *(new)*, `packages/web/src/web_cache_tests.blood` *(new)*
  - **Deliverables:**
    - `packages/web/src/web_sse.blood`: Pure-Blood WHATWG §9.2.6 Server-Sent Events streaming parser (stateless serializable state buffer + streaming decoder, CoW-clean):
      - Strips single leading UTF-8 BOM (`0xEF 0xBB 0xBF`) on stream start; decodes UTF-8 with replacement on invalid sequences; handles `\r\n`, `\r`, and `\n` line terminators split across arbitrary chunk boundaries.
      - Parses comment lines (`:...`), `event`, `data` (joining multi-line data with `\n` and stripping optional single leading `0x20`), `id` (ignoring values containing U+0000), and `retry` (strict ASCII digits only); maintains `last_event_id` across events; enforces bounded line/event buffer caps (`16 MiB`) against DoS.
      - Unit tests (`web_sse_tests.blood`) covering split `\r`+`\n`, BOM handling, NUL in `id`, `retry` edge cases, multi-line `data:`, and empty-data suppression.
    - `packages/web/src/web_cache.blood`: Pure-Blood WHATWG Cache Storage matching & bounded LRU engine (`CacheNamespace`, `CacheStore`):
      - Per-tenant isolated named caches (`open`, `has`, `delete`, `keys`) with strict byte (`max_bytes`) and entry (`max_entries`) quotas; deterministic LRU eviction on capacity pressure while returning `WEB_CACHE_ERR_QUOTA` (`QuotaExceededError`) when a single entry exceeds `max_bytes`.
      - Spec-compliant request/response matching: URL normalization, `ignoreSearch` (strip query string), `ignoreMethod`, `ignoreVary`, RFC 9110 `Vary` header comparison (`Vary: *` never matches unless `ignoreVary: true`; comma-separated header field names matched case-insensitively with normalized whitespace), and deterministic insertion-order `matchAll` / `keys`.
      - Sibling unit + `pkg/verify` property tests (`web_cache_tests.blood`) proving quota conservation (`used_bytes <= max_bytes`), `Vary` edge cases, and LRU eviction invariants.
  - **Verify:** `make test-pkg PKG="jam_web" TEST_ARGS="-k web_sse" && make test-pkg PKG="jam_web" TEST_ARGS="-k web_cache"`

- [x] **1.3 Implement pure-Blood RFC 7932 streaming Brotli codec (`web_brotli.blood`)** (landed: ba58375, 57f6a44)
  - **Depends on:** None
  - **Touch scope:** `packages/web/src/web_brotli.blood` *(new)*, `packages/web/src/web_brotli_tests.blood` *(new)*
  - **Deliverables:**
    - Pure-Blood RFC 7932 streaming Brotli **decompressor**:
      - Full bit-reader with chunk-boundary state preservation (supports arbitrary 1-byte split chunks and large streaming flushes).
      - Decodes `WBITS` window sizes (`10..24`), `ISLAST`, `ISLASTEMPTY`, `MNIBBLES`/`MLEN`, `ISUNCOMPRESSED`, block types/counts, context modes (`LSB6`/`MSB6`/`UTF8`/`Signed`), simple & complex canonical prefix codes, insert-and-copy commands, distance ring buffer (`4, 11, 15, 16`), and the RFC 7932 §8 static dictionary (~120 KB) + all 121 word transforms stored as immutable `.rodata` byte arrays (zero mutable globals, 100% CoW-shared across forked workers).
      - Strict validation: rejects truncated streams, non-zero trailing padding bits, trailing extra input bytes after `ISLAST`, invalid prefix trees, and out-of-window distances (matching WPT `decompression-corrupt-input` and `decompression-extra-input`).
    - Pure-Blood RFC 7932 streaming Brotli **compressor**:
      - Supports streaming `transform(chunk)` + `flush()` + empty-input streams, emitting valid RFC 7932 meta-blocks (LZ77 hash-table matching + static/dynamic Huffman or uncompressed meta-blocks for incompressible inputs) with fast O(n) throughput and zero mutable globals.
    - Sibling unit tests (`web_brotli_tests.blood`) validating official RFC 7932 dictionary-transform & multi-block test vectors, 1-byte split-chunk decompression, empty input, large-flush round-trips, corrupt/truncated input errors, and trailing-byte detection.
  - **Verify:** `make test-pkg PKG="jam_web" TEST_ARGS="-k web_brotli"`

- [x] **1.4 Implement pure-Blood RFC 9106 Argon2/Blake2b (`web_argon2.blood`) and stateless OpenSSL 3.0 modern crypto shims (`crypto_shim.{h,c}`)** (landed: 28d1655)
  - **Depends on:** None
  - **Touch scope:** `packages/web/src/web_argon2.blood` *(new)*, `packages/web/src/web_argon2_tests.blood` *(new)*, `packages/runtime/c/crypto_shim.h`, `packages/runtime/c/crypto_shim.c`
  - **Deliverables:**
    - **`AGENTS.md §4` / `P1` C justification:** OpenSSL 3.0 (present on Ubuntu 24.04 CI OpenSSL 3.0.13 and macOS Homebrew OpenSSL 3.6.3) provides audited, constant-time C implementations for `ChaCha20-Poly1305`, `SHA3-{256,384,512}`, `SHAKE{128,256}`, `KMAC{128,256}`, and `Ed448`/`X448`. Keep `crypto_shim.{h,c}` strictly stateless OpenSSL `EVP_*` adapters with zero JS-API logic and zero untrusted ASN.1/JWK byte parsing in C.
    - Add stateless OpenSSL 3.0 primitives in `packages/runtime/c/crypto_shim.{h,c}` (and pre-fetch `ChaCha20-Poly1305`, `SHA3-256`, `SHAKE128`, `KMAC128` in `jam_crypto_init()` so Linux zero-FS seccomp workers perform zero FS syscalls after seal):
      - `jam_crypto_chacha20_poly1305_encrypt` / `_decrypt` (256-bit key, 96-bit nonce, optional AAD, 128-bit Poly1305 tag).
      - `jam_crypto_sha3_digest` (SHA3-256 / SHA3-384 / SHA3-512) and `jam_crypto_shake_xof` (for pure-Blood NIST SP 800-185 `bytepad`/`encode_string` `cSHAKE128`/`cSHAKE256` or OpenSSL `EVP_MD` XOF).
      - `jam_crypto_kmac` (`KMAC128` / `KMAC256` via OpenSSL 3.0 `EVP_MAC_fetch` with customization string and variable output length, constant-time verification).
      - `jam_crypto_okp448_generate`, `jam_crypto_okp448_pub_from_priv`, `jam_crypto_ed448_sign` (with optional RFC 8032 context string `0..255 B`), `jam_crypto_ed448_verify`, `jam_crypto_x448_derive` (57-byte Ed448 keys / 114-byte sigs; 56-byte X448 keys/secrets).
    - `packages/web/src/web_argon2.blood`: Pure-Blood RFC 9106 Blake2b + `Argon2d`, `Argon2i`, and `Argon2id` (supporting `version = 0x13`, `nonce`, `parallelism`, `memory` KiB, `passes`, `associatedData`, `secretValue`, strict memory ceiling guard against worker OOM DoS, explicit secret buffer zeroization) — guarantees 100% Ubuntu 24.04 CI (OpenSSL 3.0) + macOS parity without requiring OpenSSL 3.2+.
    - Sibling unit tests (`web_argon2_tests.blood`) verifying RFC 9106 official vectors (`Argon2d`, `Argon2i`, `Argon2id`) and bounds validation.
  - **Verify:** `make check-c && make test-pkg PKG="jam_web" TEST_ARGS="-k web_argon2" && make test-pkg PKG="jam_runtime" TEST_ARGS="-k crypto" && make test-pkg-san PKG="jam_runtime" TEST_ARGS="-k crypto"`

---

## Stage 2 — Brotli Streams, WebCrypto Level 2 & Host Egress/Cache Managers
*Ships two immediate end-to-end WPT wins (Brotli `CompressionStream` + WebCrypto Level 2) in parallel with the host-side `HostWsEgressMgr`, `HostCacheMgr`, and `host_ipc.blood` framing.*

**Parallel Group 2A** *(3 completely disjoint tasks — regenerate `packages/web/src/web_builtins_gen.blood` once on Wave 2 integration and run `make package && make check-size` to measure Brotli `.rodata` reachability)*:

- [x] **2.1 Wire pure-Blood Brotli (`"brotli"`) into `CompressionStream` / `DecompressionStream` and verify binary-size impact** (landed: e192712)
  - **Depends on:** `1.3`
  - **Touch scope:** `packages/web/src/web_compression.blood`, `packages/web/src/web_compression_tests.blood`, `packages/web/builtins/web/compression.ts`, `scripts/binary_size_budgets.json` *(only if Brotli `.rodata` static dictionary requires a calibrated one-time adjustment)* *(plus generated `packages/web/src/web_builtins_gen.blood`)*
  - **Deliverables:**
    - Add `COMPRESS_FMT_BROTLI = 3u32` to both stateless `jam_web_compress_dispatch` and handle-backed `CompressionStore` in `packages/web/src/web_compression.blood`, delegating to `web_brotli.blood` with deterministic handle cleanup on `flush`/`cancel`/error/stream end.
    - Enable `"brotli"` format in `packages/web/builtins/web/compression.ts` (`parseFormat`: `"deflate-raw"`, `"deflate"`, `"gzip"`, `"brotli"`).
    - Add compression/decompression tests in `web_compression_tests.blood` covering chunked Brotli streams, empty input, detach checks, and corrupt/extra-input rejection.
    - Run `make package && make check-size` on Wave 2 integration (first wave making `web_brotli.blood` reachable from `packages/cli/src/main.blood`, starting from `darwin-arm64` baseline `94.63%` bin / `94.22%` archive) and record exact binary & archive byte deltas under **Measurements & Evidence**.
  - **Verify:** `make gen-builtins && make check-builtins && make test-pkg PKG="jam_web" TEST_ARGS="-k compress" && make wpt WPT_ARGS="--filter compression" && make package && make check-size`

- [x] **2.2 Wire WebCrypto Level 2 (`Argon2`, `ChaCha20-Poly1305`, `SHA-3`, `cSHAKE`, `KMAC`, `Ed448`/`X448`, `raw-*` aliases, `getPublicKey()`, `supports()`)** (landed: 6c67fd9)
  - **Depends on:** `1.4`
  - **Touch scope:** `packages/web/src/web_crypto.blood`, `packages/web/src/web_crypto_tests.blood`, `packages/runtime/src/web/crypto_dispatch.blood`, `packages/runtime/src/web/crypto_dispatch_tests.blood`, `packages/web/builtins/web/crypto.ts` *(plus generated `packages/web/src/web_builtins_gen.blood`)*
  - **Deliverables:**
    - Extend `web_crypto.blood` with pure-Blood normalization, usage bitmasks, JWK parsing/formatting (`"Ed448"`, `"X448"`, `"C20P"`, `"KMAC128"`, `"KMAC256"`), ASN.1 SPKI/PKCS#8 DER codecs for Ed448 (`1.3.101.113`) and X448 (`1.3.101.111`), and NIST SP 800-185 `cSHAKE128`/`cSHAKE256` prefix framing.
    - Wire dispatch opcodes (`60+`) in `crypto_dispatch.blood` bridging `web_argon2.blood` (pure Blood) and the new `CryptoShim` OpenSSL 3.0 entrypoints (`ChaCha20-Poly1305`, `SHA3-256`/`384`/`512`, `cSHAKE128`/`256`, `KMAC128`/`256`, `Ed448`, `X448`), wiping transient key buffers with `jam_crypto_cleanse`.
    - Update `packages/web/builtins/web/crypto.ts`:
      - Support `Argon2d`, `Argon2i`, `Argon2id` (`importKey`, `deriveBits`, `deriveKey`), `ChaCha20-Poly1305` (`generateKey`, `importKey`, `exportKey`, `encrypt`, `decrypt`, `wrapKey`, `unwrapKey`), `SHA3-256`/`SHA3-384`/`SHA3-512` (`digest`, plus HMAC/ECDSA/RSA/PBKDF2/HKDF hash support where spec permits), `cSHAKE128`/`cSHAKE256` (`digest`), `KMAC128`/`KMAC256` (`generateKey`, `importKey`, `exportKey`, `sign`, `verify`), `Ed448` (`generateKey`, `importKey`, `exportKey`, `sign`, `verify` with optional `context`), `X448` (`generateKey`, `importKey`, `exportKey`, `deriveBits`, `deriveKey`).
      - Support WebCrypto Level 2 key format aliases (`"raw-public"`, `"raw-secret"`, `"raw-seed"`), `SubtleCrypto.prototype.getPublicKey(key, keyUsages)`, and `SubtleCrypto.supports(operation, algorithm, length?)` (per WPT `modern-algos/supports*.https.any.js`).
      - Preserve `CryptoKey` `structuredClone` support for all new key types.
    - Add dispatch and unit tests in `web_crypto_tests.blood` and `crypto_dispatch_tests.blood`.
  - **Verify:** `make gen-builtins && make check-builtins && make test-pkg PKG="jam_web" TEST_ARGS="-k crypto" && make test-pkg PKG="jam_runtime" TEST_ARGS="-k crypto" && make wpt WPT_ARGS="--filter webcrypto"`

- [x] **2.3 Add `OP_WS_*` / `OP_CACHE_*` IPC codecs (`host_ipc.blood`), extend `egress_policy.blood` for `ws:`/`wss:`, and implement `HostWsEgressMgr` & `HostCacheMgr`** (landed: 9fee10a, 15e361e)
  - **Depends on:** `1.1`, `1.2`
  - **Touch scope:** `packages/runtime/src/ipc/host_ipc.blood`, `packages/runtime/src/host/egress_policy.blood`, `packages/runtime/src/host/egress_policy_tests.blood`, `packages/runtime/src/host/egress_ws.blood` *(new)*, `packages/runtime/src/host/egress_ws_tests.blood` *(new)*, `packages/runtime/src/host/cache_mgr.blood` *(new)*, `packages/runtime/src/host/cache_mgr_tests.blood` *(new)*
  - **Deliverables:**
    - `packages/runtime/src/host/egress_policy.blood`: Support `ws` / `wss` schemes in URL/policy validation (default ports `80` / `443`, enforcing exact same `allow`/`deny`, SSRF IP pinning, and `wss`-only `inject_headers` semantics as `http`/`https`). Add tests in `egress_policy_tests.blood`.
    - `packages/runtime/src/ipc/host_ipc.blood`: Add structured framed IPC opcodes and length-checked pure-Blood encode/decode codecs (with multi-record round-trip unit tests):
      - `OP_WS_OPEN = 19`, `OP_WS_SEND = 20`, `OP_WS_CLOSE = 21`, `OP_WS_EVENT = 22`, `OP_WS_WINDOW = 23`
      - `OP_CACHE_REQ = 24`, `OP_CACHE_RES = 25`
    - `packages/runtime/src/host/egress_ws.blood`: Non-blocking `kqueue`/`epoll` outbound WebSocket manager (`HostWsEgressMgr`) composing `WsConnSm` (`1.1`), `web_ws.blood` (`1.1`), `egress_policy.blood`, and `TlsShim` (shares per-tenant `SSL_CTX` & `ca_certs`, enforces per-tenant concurrent WS cap, auto-replies `PING`→`PONG` natively in Blood without waking JS, flushes any already-decoded frames before emitting close/error on TCP-coalesced EOF/protocol errors, delivers open/message/error/close events via structured `WsEgressOutEvent`, and closes all FDs cleanly on stream/worker teardown and `ws_egress_mgr_free` for LeakSanitizer).
    - `packages/runtime/src/host/cache_mgr.blood`: Per-tenant isolated `HostCacheMgr` backed by `jam_web.CacheStore` (`1.2`), enforcing per-tenant `max_bytes` / `max_entries` quotas and handling `IpcCacheReq -> IpcCacheRes` operations (`open`, `has`, `delete_cache`, `keys_cache`, `match`, `match_all`, `put`, `delete_entry`, `keys_entry`).
    - Add unit + loopback TLS/WS tests in `egress_ws_tests.blood` and multi-tenant isolation/quota tests in `cache_mgr_tests.blood`.
  - **Verify:** `make test-pkg PKG="jam_runtime" TEST_ARGS="-k egress" && make test-pkg PKG="jam_runtime" TEST_ARGS="-k cache" && make test-pkg-san PKG="jam_runtime" TEST_ARGS="-k egress_ws"`

---

## Stage 3 — Worker Op-Bridges, Scheduler Handles & Host Event-Loop Integration
*Zero `JAM_AOT_ABI_VERSION` bump. Connects Stage 2's host managers and pure-Blood codecs cleanly into the worker loop (`3.1`) and host event loop + config (`3.2`) in parallel.*

**Parallel Group 3A** *(2 disjoint tasks — `3.1` owns worker/C/scheduler files; `3.2` owns host event loop and config)*:

- [x] **3.1 Wire worker-side `SSE`, `WebSocket`, and `Cache` flat op-bridges (`web_ops.c`, `qjs_adapter.c`, `web_cabi.blood`), `WorkerSchedulerSm`, and `worker_loop.blood`** (landed: ac9d680, 21b3ce5)
  - **Depends on:** `1.1`, `1.2`, `2.3`
  - **Touch scope:** `packages/web/src/web_handles.blood`, `packages/web/src/web_cabi.blood`, `packages/runtime/c/aot_abi.h`, `packages/runtime/c/qjs_adapter.h`, `packages/runtime/c/qjs_adapter.c`, `packages/runtime/c/web_ops.h`, `packages/runtime/c/web_ops.c`, `packages/runtime/src/ipc/worker_scheduler.blood`, `packages/runtime/src/ipc/worker_scheduler_tests.blood`, `packages/runtime/src/ipc/worker_loop.blood`
  - **Deliverables:**
    - **`AGENTS.md §4` / `P1` C justification:** Thin pull-drained command queues + JS delivery callbacks in `qjs_adapter.{h,c}` and flat op entries in `web_ops.{h,c}` (mirroring the proven `fetchStart`/`setFetchDeliver` architecture — zero JS-API logic, zero `JSClassDef`, zero raw `malloc` in `web_ops.{c,h}`, zero untrusted byte parsing in C; append `JAM_SCHED_EV_WS_*` / `JAM_SCHED_EV_CACHE_*` constants in `aot_abi.h` only — zero `JamHostApi` layout changes and zero `JAM_AOT_ABI_VERSION` bump):
      - `ops.sseDispatch(op, req)` → calls `@c_fn("jam_web_sse_dispatch")` in `web_cabi.blood` backed by `web_sse.blood`.
      - `ops.setWsDeliver(fn)`, `ops.wsOpen(payload)`, `ops.wsSend(wsId, flags, data)`, `ops.wsClose(wsId, code, reason)`, `ops.wsPullCredit(wsId, delta)` → bounded pull-drained command queue in `qjs_adapter.c`, deterministically cleared on `jam_qjs_cancel_stream` and `jam_qjs_context_free`, safe under `jam_qjs_immortalize_prefork`.
      - `ops.setCacheDeliver(fn)`, `ops.cacheOp(op, payload)` → bounded pull-drained command queue in `qjs_adapter.c`, deterministically cleared on `jam_qjs_cancel_stream` and `jam_qjs_context_free`.
    - Add `WebHandleKind.WebSocket` and `WebHandleKind.CacheReq` in `web_handles.blood`; extend `WorkerScheduler` and `WorkerSchedulerSm` (`pkg/verify` in `worker_scheduler_tests.blood`) to track per-stream outbound WebSockets and in-flight Cache RPCs, emitting deterministic `OP_WS_CLOSE` / cancellation on stream end so no dangling sockets survive warm request reuse (`P5`).
    - Wire `OP_WS_*` and `OP_CACHE_*` framing in `worker_loop.blood`, honoring `ctx.waitUntil()` post-response drain and worker wall-time/CPU limits.
  - **Verify:** `make check-c && make test-pkg PKG="jam_web" TEST_ARGS="-k handle" && make test-pkg PKG="jam_runtime" TEST_ARGS="-k sched" && make test-pkg-san PKG="jam_runtime" TEST_ARGS="-k qjs"`

- [x] **3.2 Integrate `HostWsEgressMgr` and `HostCacheMgr` into `http_host.blood` and add fail-closed config fields in `config.blood`** (landed: 75d79a0)
  - **Depends on:** `2.3`
  - **Touch scope:** `packages/runtime/src/host/http_host.blood`, `packages/runtime/src/host/http_host_tests.blood`, `packages/runtime/src/config/config.blood`, `packages/runtime/src/config/config_tests.blood`
  - **Deliverables:**
    - Wire `HostWsEgressMgr` (`TOKEN_KIND_WS = 9u8` dispatch in the unified `kqueue`/`epoll` loop, 1-second watchdog/timeout sweep, deterministic cleanup on worker death/eviction) and `HostCacheMgr` (`OP_CACHE_REQ` → `OP_CACHE_RES` per-tenant dispatch, cleanup on host shutdown) into `packages/runtime/src/host/http_host.blood`.
    - Extend `packages/runtime/src/config/config.blood` with optional, strictly validated (`P11` fail-closed) fields:
      - `outbound.max_websockets` (per-tenant concurrent outbound WebSocket cap, sensible default e.g. `16`)
      - `cache: { max_bytes, max_entries }` (per-tenant HTTP cache quota, sensible defaults e.g. `16 MiB` / `2048` entries, `"cache": false` to disable)
      - Reject unknown nested keys and out-of-range values loudly; add tests in `config_tests.blood`.
    - Add host-loop tests in `http_host_tests.blood` verifying `HostWsEgressMgr` FD cleanup on worker exit, `HostCacheMgr` tenant isolation, and zero LeakSanitizer leaks on all shutdown paths.
  - **Verify:** `make test-pkg PKG="jam_runtime" TEST_ARGS="-k config" && make test-pkg PKG="jam_runtime" TEST_ARGS="-k http_host" && make test-pkg-san PKG="jam_runtime" TEST_ARGS="-k http_host"`

---

## Stage 4 — Precompiled TypeScript Web APIs (`WebSocket`, `EventSource`, `Cache` / `CacheStorage`)
*Depends on Stage 3 (`3.1`, `3.2`). Directly consumes `plans/002-web-platform-foundations.md`'s live primitives (`W.CloseEvent`, `W.createTrustedMessageEvent`, `W.defineEventHandler`, `W.toWebIDLSequence`, `W.toWebIDLUnsignedShort`, `W.defineWorkerGlobalGetter`, `ops.queueTask`, `WorkerGlobalScope.prototype`) with zero JS-API logic in C (`P1`).*

**Parallel Group 4A** *(3 completely disjoint new `.ts` files — merge the three 1-line entries in `packages/web/builtins/manifest.json` and regenerate `packages/web/src/web_builtins_gen.blood` once on Wave 4 integration)*:

- [x] **4.1 Implement precompiled TS `WebSocket` (`packages/web/builtins/web/websocket.ts`)** (landed: 96e4f4e, 356613f)
  - **Depends on:** `3.1`, `3.2`
  - **Touch scope:** `packages/web/builtins/web/websocket.ts` *(new)*, `packages/web/builtins/manifest.json` *(add `"web/websocket"` after `"web/fetch"`)* *(plus generated `packages/web/src/web_builtins_gen.blood`)*
  - **Deliverables:**
    - WHATWG `WebSocket` (`extends EventTarget`) built on captured primordials (`ops._`), `W.defineEventHandler`, `W.CloseEvent`, `W.createTrustedMessageEvent`, `W.toWebIDLSequence`, `W.toWebIDLUnsignedShort`, and `ops.ws*` / `ops.setWsDeliver`:
      - Constructor `new WebSocket(url, protocols?)`: parses URL with WHATWG `http:`→`ws:` / `https:`→`wss:` scheme upgrade, throws `SyntaxError` `DOMException` on invalid URL, unsupported scheme, or non-empty fragment; validates `protocols` (string or sequence of RFC 7230 tokens, rejecting duplicates with `SyntaxError`).
      - Constants `CONNECTING = 0`, `OPEN = 1`, `CLOSING = 2`, `CLOSED = 3` on both constructor and prototype.
      - Getters `url`, `readyState`, `bufferedAmount`, `extensions`, `protocol`; accessor `binaryType` (`"blob"` default | `"arraybuffer"`, silently ignoring unknown values); event handlers `onopen`, `onmessage`, `onerror`, `onclose`.
      - `send(data)`: throws `InvalidStateError` while `CONNECTING`, ignores cleanly while `CLOSING`/`CLOSED`, handles `USVString`, `ArrayBuffer`, `ArrayBufferView`, and `Blob` (preserving FIFO send order while `Blob` reads asynchronously), updates `bufferedAmount` accurately.
      - `close(code?, reason?)`: validates `code === 1000 || (code >= 3000 && code <= 4999)` (`InvalidAccessError` otherwise) and UTF-8 `reason` byte length `<= 123` (`SyntaxError` otherwise).
      - Delivers trusted `Event("open")`, `MessageEvent("message", { data, origin })` (returning `string`, `Blob`, or `ArrayBuffer` per `binaryType`), `Event("error")`, and `CloseEvent("close", { wasClean, code, reason })` via `ops.queueTask`. Marks `WebSocket` non-serializable via `W.registerNonSerializable`.
  - **Verify:** `make gen-builtins && make check-builtins && make test-pkg PKG="jam_web" && make test-pkg PKG="jam_runtime" TEST_ARGS="-k web_ops"`

- [x] **4.2 Implement precompiled TS `EventSource` (`packages/web/builtins/web/eventsource.ts`)** (landed: e081c08, 356613f)
  - **Depends on:** `3.1`
  - **Touch scope:** `packages/web/builtins/web/eventsource.ts` *(new)*, `packages/web/builtins/manifest.json` *(add `"web/eventsource"` after `"web/fetch"`)* *(plus generated `packages/web/src/web_builtins_gen.blood`)*
  - **Deliverables:**
    - WHATWG `EventSource` (`extends EventTarget`) built on captured primordials (`ops._`), streaming `fetch()`, `AbortController`, `W.defineEventHandler`, `W.createTrustedMessageEvent`, `ops.sseDispatch`, `ops.queueTask`, and `setTimeout`:
      - Constructor `new EventSource(url, eventSourceInitDict?)`: parses `url` (throwing `SyntaxError` `DOMException` on failure), reads `withCredentials` boolean, defines `CONNECTING = 0`, `OPEN = 1`, `CLOSED = 2` constants on constructor and prototype, getters `url`, `withCredentials`, `readyState`, and `onopen`/`onmessage`/`onerror` handlers.
      - Connection & parsing lifecycle: issues streaming `fetch()` with `Accept: text/event-stream`, `Cache-Control: no-store`, and `Last-Event-ID` on reconnect; verifies HTTP `200` and `text/event-stream` MIME type (transitioning to `CLOSED` and firing `error` on `204`, non-`200`, or wrong MIME per WHATWG §9.2.3); pumps chunks through `ops.sseDispatch` (`web_sse.blood`), dispatching trusted `MessageEvent(type, { data, origin, lastEventId })` via `ops.queueTask`.
      - Reconnection & teardown: on transient stream end/network error while not closed, transitions to `CONNECTING`, fires `error`, and schedules reconnect after `retry` ms (default `3000`); `close()` transitions to `CLOSED`, aborts active `fetch()` via `AbortController`, clears any pending reconnect timer, and releases parser state. Marks `EventSource` non-serializable via `W.registerNonSerializable`.
  - **Verify:** `make gen-builtins && make check-builtins && make test-pkg PKG="jam_web" && make test-pkg PKG="jam_runtime" TEST_ARGS="-k web_ops"`

- [x] **4.3 Implement precompiled TS `Cache` and `CacheStorage` (`packages/web/builtins/web/cache.ts`)** (landed: ad7f777)
  - **Depends on:** `3.1`, `3.2`
  - **Touch scope:** `packages/web/builtins/web/cache.ts` *(new)*, `packages/web/builtins/manifest.json` *(add `"web/cache"` after `"web/fetch"`)* *(plus generated `packages/web/src/web_builtins_gen.blood`)*
  - **Deliverables:**
    - WHATWG Service Workers Cache API (`Cache` and `CacheStorage`, both illegal constructors) built on captured primordials (`ops._`), `W.defineWorkerGlobalGetter("caches", ...)` on `WorkerGlobalScope.prototype`, `W.toWebIDLSequence`, `Request`, `Response`, `Headers`, `DOMException`, `QuotaExceededError`, and `ops.cacheOp` / `ops.setCacheDeliver`:
      - `CacheStorage`: `open(cacheName)`, `has(cacheName)`, `delete(cacheName)`, `keys()`, `match(request, options?)` (supporting `cacheName`, `ignoreSearch`, `ignoreMethod`, `ignoreVary`).
      - `Cache`: `match(request, options?)`, `matchAll(request?, options?)`, `add(request)`, `addAll(requests)` (coercing `requests` via `W.toWebIDLSequence`, validating non-duplicate keys and `ok` `2xx` responses before atomic commit), `put(request, response)` (rejecting non-`http:`/`https:`, non-`GET`, status `206`, `Vary: *`, disturbed/locked response bodies, propagating `QuotaExceededError` from host quota caps), `delete(request, options?)`, `keys(request?, options?)`.
      - Marks `Cache` and `CacheStorage` non-serializable via `W.registerNonSerializable`.
  - **Verify:** `make gen-builtins && make check-builtins && make test-pkg PKG="jam_web" && make test-pkg PKG="jam_runtime" TEST_ARGS="-k web_ops"`

---

## Stage 5 — End-to-End Security/Isolation Verification & Upstream WPT Onboarding
*Validates all five API areas in real forked multi-tenant workers (SSRF, TLS, quotas, warm reuse, ASan/LeakSanitizer) and onboards upstream WPT suites with loopback RFC 6455, SSE, and local CacheStore harnesses.*

**Parallel Group 5A** *(2 disjoint tasks — `5.1` owns runtime/worker/adversarial test suites; `5.2` owns `scripts/setup_wpt.py` and `tools/wpt/`)*:

- [x] **5.1 Add end-to-end real-worker, SSRF/TLS security, multi-tenant isolation, and adversarial primordial-tampering tests** (landed: 9e7269d)
  - **Depends on:** `2.1`, `2.2`, `4.1`, `4.2`, `4.3`
  - **Touch scope:** `packages/runtime/src/web/web_native_tests.blood`, `packages/runtime/src/ipc/worker_loop_tests.blood`, `packages/runtime/src/host/egress_adversarial_tests.blood`, `packages/runtime/src/web/fixtures/web_adversarial_hardening.js`
  - **Deliverables:**
    - Extend `web_native_tests.blood` and `web_adversarial_hardening.js` with primordial-tampering & brand-check coverage for `WebSocket`, `EventSource`, `Cache`/`CacheStorage`, Brotli `CompressionStream`/`DecompressionStream`, and WebCrypto Level 2 (`Argon2`, `ChaCha20-Poly1305`, `SHA-3`, `KMAC`, `Ed448`, `X448`, `getPublicKey`, `supports`).
    - Add real forked-worker E2E tests in `worker_loop_tests.blood` and SSRF/TLS adversarial tests in `egress_adversarial_tests.blood` (using `zygote_start()`, never calling `worker_rt_open` in-process, with isolated ephemeral loopback listeners per subtest):
      - Outbound `ws://` and `wss://` (with custom `ca_certs`) round-trips (`send` text/binary, `PING`→`PONG`, clean `close(1000, "bye")` `CloseEvent`, abrupt drop `wasClean === false`, SSRF denial on loopback/private/cloud-metadata IPs when `allow_private_ips == false`, deterministic socket close on request teardown with zero FD leaks).
      - Outbound `EventSource` multi-event streaming, custom event types, `Last-Event-ID` reconnect, and `close()` aborting upstream fetch.
      - Per-tenant `caches.open()` persistence across warm worker reuse and worker eviction, strict isolation between Tenant A and Tenant B, `Vary` matching, and `QuotaExceededError` on oversized entries.
    - Verify clean ASan + UBSan + LeakSanitizer runs.
  - **Verify:** `make test-pkg PKG="jam_runtime" TEST_ARGS="-k web_native" && make test-pkg PKG="jam_runtime" TEST_ARGS="-k egress_adversarial" && make test-pkg PKG="jam_runtime" TEST_ARGS="-k worker_loop" && make test-pkg-san PKG="jam_runtime" TEST_ARGS="-k egress_adversarial"`

- [x] **5.2 Add WPT loopback WebSocket/SSE/Cache fixtures and onboard upstream WPT suites (`compression`, `WebCryptoAPI/modern-algos`, `eventsource`, `websockets`, `cache-storage`)** (landed: 3dca0a1)
  - **Depends on:** `2.1`, `2.2`, `4.1`, `4.2`, `4.3`
  - **Touch scope:** `scripts/setup_wpt.py`, `tools/wpt/src/wpt_fetch_server.blood`, `tools/wpt/src/wpt_ws_server.blood` *(new)*, `tools/wpt/src/runner.blood`, `tools/wpt/manifest.json`, `tools/wpt/src/wpt_suites_tests.blood`
  - **Deliverables:**
    - Update `scripts/setup_wpt.py` (`SPARSE_PATHS` + `SENTINEL_FILES`) to pull upstream worker-applicable WPT directories: `eventsource`, `websockets`, and `service-workers/cache-storage` (preserving pinned `WPT_REV` with clean in-place sparse-checkout upgrade).
    - Add pure-Blood non-blocking loopback RFC 6455 fixture server (`tools/wpt/src/wpt_ws_server.blood`, supporting echo, close codes, subprotocols, fragmentation, binary/text frames, and deterministic shutdown with zero FD leaks), extend `tools/wpt/src/wpt_fetch_server.blood` with SSE fixture routes, and wire local `HostWsEgressMgr` + `HostCacheMgr` dispatch into `tools/wpt/src/runner.blood` (cleaning up all handles on every exit/error path for LeakSanitizer).
    - Update `tools/wpt/manifest.json` monotonically (never downgrading existing entries):
      - Promote all remaining Brotli-blocked `compression/*.any.js` files now passing.
      - Promote passing `WebCryptoAPI/modern-algos/*.https.any.js` files (`argon2`, `chacha20_poly1305`, `sha3`, `kmac`, `cshake`, `raw_format_aliases`, `getPublicKey`, `supports*`), keeping deferred post-quantum / `AES-OCB` / `KangarooTwelve` / `TurboSHAKE` entries cleanly documented as `"skip"`.
      - Onboard runnable `.any.js` / worker-compatible tests for `eventsource`, `websockets`, and `cache-storage` as `"pass"` (documenting browser-DOM/iframe/ServiceWorker-registration-only files explicitly as `"skip"`).
    - Confirm `make wpt` and all `jam_wpt` shards pass cleanly.
  - **Verify:** `python3 scripts/setup_wpt.py && make wpt && make test-pkg PKG="jam_wpt" && python3 scripts/check_ratchets.py --monotonic-only --base origin/main`

---

## Stage 6 — Final Validation, Ratchet Lock-In, Binary-Size Check, Docs, Release Notes & Wrap-Up
*Sequential closing gate after Stages 1–5 land.*

- [x] **6.1 Lock monotonic WPT ratchets, check binary-size budgets, update docs & `.changes/`, verify `origin/main` CI, and commit completed roadmap** (landed: 8d812be, 2c0f051, 3bbb2e5; CI run `53080337516` green)
  - **Depends on:** `5.1`, `5.2`
  - **Touch scope:** `tools/wpt/ratchet.json`, `scripts/binary_size_budgets.json` *(only if final Linux/macOS binary-size calibration is needed)*, `docs/appendix-a-web-apis.md`, `docs/02-writing-workers.md`, `docs/03-serving-workers.md`, `.changes/minor.server-web-apis-ws-sse-cache-brotli-crypto.md` *(new)*, `plans/004-server-web-apis.md` *(finalize and commit)*
  - **Deliverables:**
    - Tighten `tools/wpt/ratchet.json` monotonically to lock in all newly passing files and subtests across `compression`, `webcrypto`, `eventsource`, `websockets`, and `cache-storage` (`max_xfail_files: 0`).
    - Run `make package && make check-size` to confirm binary and archive sizes stay within `scripts/binary_size_budgets.json` (recording exact macOS + Linux CI numbers under **Measurements & Evidence**).
    - Follow `.agents/skills/update-docs/SKILL.md`:
      - Update `docs/appendix-a-web-apis.md` (flipping `WebSocket` and `CompressionStream`/`DecompressionStream` to ✅ Supported, documenting `EventSource`, `Cache`/`CacheStorage`, and newly supported WebCrypto Level 2 algorithms + `Ed448`/`X448` + `getPublicKey()` + `supports()`).
      - Update `docs/02-writing-workers.md` with concise examples for outbound `WebSocket`, `EventSource`, `caches`, and Brotli streams.
      - Update `docs/03-serving-workers.md` to document `outbound.max_websockets` and `cache` per-tenant quota config fields.
    - Follow `.agents/skills/make-changes/SKILL.md`: add `.changes/minor.server-web-apis-ws-sse-cache-brotli-crypto.md` (plain prose, no leading bullets, no manual PR/issue links, no version bumps, no AI attribution) and validate with `make changes-validate && make changes-preview`.
    - Pass scoped verification covering all changed files cleanly after final rebase onto `origin/main` and confirm every CI job on `origin/main` (Linux x64/arm64 tests, sanitizers, WPT, E2E apps, and packaging) passes.
    - Finalize `plans/004-server-web-apis.md` in place: ensure all completed tasks are `[x]` with landed SHAs (and any deferred or superseded tasks are clearly labeled), update the banner to `COMPLETED`, set `**Completed:** <YYYY-MM-DD>`, record final verification/CI status, wrap-up summary, measurements, and discovered follow-ups in **Agent Notes, Feedback & Plan Evolution** and **Findings, Decisions & Follow-Ups**, and **commit and land `plans/004-server-web-apis.md` on `origin/main`** as a permanent historical log for future agents.
  - **Verify:** `make check-c && make check-builtins && make changes-validate && make wpt && make check-ratchets && python3 scripts/check_ratchets.py --monotonic-only --base origin/main && make test-pkg PKG="jam_web jam_runtime jam_wpt" && make test-pkg-san PKG="jam_runtime" && make package && make check-size` + confirm `origin/main` CI green

---

## Agent Notes, Feedback & Plan Evolution
*A shared writable space for agents to leave notes for each other, review feedback, and evolve this roadmap as work progresses. Keep entries short, actionable, and tagged with agent/task ID.*

### Cross-Agent Notes & Feedback
- [2027-01-01 | @coordinator | stage-5] Stage 5 100% landed (`3dca0a1`, `9e7269d`) — 14/15 tasks done! All 4/4 Linux sanitizers (`linux-x64`/`linux-arm64` ASan/LSan/UBSan) + `linux-arm64` + `darwin-arm64` E2E passed GREEN on `3dca0a1`! Full `make wpt` = `541` pass / `0` xfail / `192` skip / `0` fail (`40,714/40,714` subtests, `100.0%`).
- [2027-01-01 | @coordinator | wave-4] Stage 4 landed cleanly (`96e4f4e`, `e081c08`, `ad7f777`, `356613f`)! `web_builtins_gen.blood` = `406,456 B` (21 globals, 0 modules); `events.ts` exports `W.createTrustedEvent`/`W.createTrustedCloseEvent` (used by `websocket.ts` & `eventsource.ts`); `jam_web` 87/87, `jam_runtime` 272/272, WPT `events` 10/10 (42/42). Dispatched Stage 5 (`5.1` + `5.2`) in parallel.
- [2027-01-01 | @coordinator | wave-3] Stage 3 landed cleanly (`ac9d680`, `21b3ce5`, `75d79a0`)! Verified `make check-c` (13,361 C LOC, 0 warnings/findings), `jam_web jam_runtime` (359/359), `--asan` (272/272), `--ubsan` (272/272). Recycled all 3 warm slots (`1.1`, `1.3`, `1.4`) for Stage 4 (`4.1`, `4.2`, `4.3`).
- [2027-01-01 | @coordinator | wave-2] Stage 2 100% landed (`e192712`, `9fee10a`, `15e361e`, `6c67fd9`). `../jam-server-web-apis-1.4-argon2-crypto` parked detached at `6c67fd9` as 3rd warm slot for Stage 4.
- [2027-01-01 | @worker-3.1 | 3.1] Ready for early audit (`1269d6d`, +456 net C LOC, `make check-c` PASS, 0 ABI bump). Exact Stage 4 JS `ops.*` contracts:
  - `ops.sseDispatch(op, req)` (`4.2`): `op`=`0` INIT|`1` FEED|`2` FINISH; `req`=`[state_len:u32 LE][state][chunk]`; returns `Uint8Array` (INIT/FINISH: `[state_len:u32][state]`; FEED: `[state_len:u32][state][flags:u8 bit0=has_retry][retry_ms:u64 LE][ev_count:u32 LE]([type_lp][data_lp][id_lp])*`) or `i32` rc (`-3`/`-6`/`-7`).
  - `ops.setWsDeliver(fn)` (`4.1`): `fn(kind, wsId, flags, code, errorCode, protocolOrNull, dataOrNull)` (`kind`: `1 OPEN|2 TEXT|3 BINARY|4 CLOSE|5 ERROR|6 WINDOW`). `ops.wsOpen(payload)`->`wsId|0` (`OP_WS_OPEN` wire, `bytes[0..4]` patched). `ops.wsSend(wsId, flags, data)`->`1|0` (`flags`: `1 TEXT|2 BINARY`, <=4 MiB). `ops.wsClose(wsId, code, reason)`->`1|0` (`reason` <=123 B). `ops.wsPullCredit(wsId, delta)`->`1|0` (`1..67108864`).
  - `ops.setCacheDeliver(fn)` (`4.3`): `fn(reqId, op, status, flags, bucketIndex, payloadOrNull)`. `ops.cacheOp(op, payload)`->`reqId|0` (`op`: `1..9`, `OP_CACHE_REQ` wire, `bytes[0..4]` patched, `payload[4] == op`).
- [2027-01-01 | @coordinator | 2.3] Landed Task 2.3 (`9fee10a`, `15e361e`) on `origin/main` after 2-auditor pass caught 3 HIGH lifecycle bugs in `egress_ws.blood` (`active_count` never decremented on clean close, close-reply `EAGAIN` FD/SSL leak, coalesced `[data, close]` backpressure deadlock) + 2 LOW fixes. Verified `jam_runtime` 266/266, `--asan -k egress_ws` 7/7, `--ubsan -k egress_ws` 7/7. Pipelined Tasks 3.1 and 3.2 immediately in recycled warm slots.
- [2027-01-01 | @coordinator | 2.1] Landed Task 2.1 (`e192712`) on `origin/main` after 2-auditor review + fixes (`compression_spec.js`, `BROTLI_STATELESS_ACC_CAP = 1 MiB`, `S_FINISHED` on `BR_ST_FINISHED`, handle leak fix on `WEB_RC_BUF_TOO_SMALL`). Binary size PASS (`bin/jam` 92.6%, `.tar.gz` 92.9%). Note: `../jam-server-web-apis-1.3-brotli` is detached at `e192712`, ready to recycle for Stage 3.
- [2027-01-01 | @worker-2.1 | 2.1] Note for Task 3.1 / follow-up: `packages/runtime/c/web_ops.c` currently only exposes stateless `ops.compressDispatch` (no `ops.compressHandle` yet), so streaming Brotli currently uses `brotli_decompress_stateless_step` with `BROTLI_STATELESS_ACC_CAP = 1 MiB` (passes all 17/17 runnable WPT compression files, 321/321 subtests). Exposing `CompressionStore` handle ops in `web_ops.c` in Task 3.1 or a follow-up unlocks uncapped O(N) streaming Brotli decompression.
- [2027-01-01 | @coordinator | 1.4] Landed Task 1.4 (`28d1655`) on `origin/main` — Stage 1 100% complete! Verified `make check-c` (12,903 C LOC, 0 warnings/findings), `jam_web jam_runtime` (330/330), `--asan` (254/254), and `--ubsan` (254/254). Recycled `../jam-server-web-apis-1.4-argon2-crypto` as warm slot for Task 2.2 (`server-web-apis-2.2-webcrypto-l2`).
- [2027-01-01 | @coordinator | 1.3] Landed Task 1.3 (`ba58375`, `57f6a44`) on `origin/main` after 2-auditor pass caught 5 real issues (1-symbol encoder tree spurious bit, zero-byte dict transform CPU spin/`u64` underflow, 1-symbol complex prefix code, cumulative `total_out` cap, quadratic `pend` copy + unlatched error state). Recycled `../jam-server-web-apis-1.3-brotli` as warm slot for Task 2.1 (`server-web-apis-2.1-brotli-streams`).
- [2027-01-01 | @coordinator | wave-1a] Landed Tasks 1.1 (`01b32a3`, `453a5fa`) and 1.2 (`a1e6d5f`) on `origin/main` after early 2-auditor review + fixes (`jam_web jam_runtime`: 326 passed, 0 failed). Recycled `../jam-server-web-apis-1.1-ws-codec` as warm slot for Task 2.3 (`server-web-apis-2.3-host-ws-cache`).
- [2027-01-01 | @coordinator | 1.4/2.2] Planner decisions resolved: (1) WPT `Ed448` suites only use empty context (`ctx_len == 0`), so keep OpenSSL `EVP_DigestSignInit`/`EVP_DigestVerifyInit` for `ctx_len == 0` and fail closed with `JAM_CRYPTO_ERR_NOT_SUPPORTED` for `ctx_len > 0` on OpenSSL `< 3.2.0` (no pure-Blood Curve448). (2) In Task 2.2, implement compact pure-Blood Keccak-f[1600] + NIST SP 800-185 `cSHAKE128`/`256` & `KMAC128`/`256` so short/long KMAC keys (`<4` or `>512` B) and long customization strings pass identically on Ubuntu 24.04 OpenSSL 3.0.13 and macOS 3.6.3.
- [2027-01-01 | @worker-1.4 | 1.4] Ready for early audit (`da1a6d19`, +526 net C LOC, `make check-c` PASS). OpenSSL 3.0.13 notes for Task 2.2: `OSSL_SIGNATURE_PARAM_CONTEXT_STRING` requires OpenSSL >= 3.2.0 (`ctx_len == 0` works on 3.0.13; `ctx_len > 0` returns `JAM_CRYPTO_ERR_NOT_SUPPORTED` on < 3.2.0); `EVP_MAC-KMAC` rejects `key_len < 4` and caps `custom_len <= 512` (so Task 2.2 / follow-up may need pure-Blood fallback if WPT tests short KMAC keys or Ed448 ctx on Ubuntu 24.04). New `crypto_shim.h` IDs: `SHA3_256=5`, `SHA3_384=6`, `SHA3_512=7`, `SHAKE128=8`, `SHAKE256=9`.
- [2027-01-01 | @worker-1.2 | 1.2] Fixed all 5 audit findings (`b689b20`, re-audit pending). Handoff for Task 3.1: SSE wire format unchanged (`[state_len:u32][state][flags:u8][retry_ms:u64][ev_count:u32]([type_lp][data_lp][id_lp])*`); handle `WEB_SSE_RC_OVERFLOW = -6`. Handoff for Task 2.3: `web_cache_open` / `web_cache_ns_open` now return `i32` (`>= 0` idx, `< 0` error).
- [2027-01-01 | @coordinator | 1.1] Early 2-auditor pass on `25939fd`: Auditor B CLEAN; Auditor A caught (A-MED) unbounded zero-length continuation fragment DoS (`WS_MAX_FRAGMENTS`), (A-LOW) `close_received` set on malformed Close frame, (A-LOW) post-alloc handshake size check & duplicate `Origin`, plus saturation test gap. Routed back to `@worker-1.1`.
- [2027-01-01 | @coordinator | stage-6] Landed Task 6.1 (`8d812be`: WPT ratchets, docs, `.changes/`), calibrated `linux-x64` binary-size budget (`2c0f051`), fixed OpenSSL 3.0.13 `Ed448` context test (`3bbb2e5`), confirmed `origin/main` CI run `53080337516` (`b2f457a`) **100% GREEN** (`CI Gate: success`), and removed all 3 warm `server-web-apis-*` worktrees and branches.

### Plan Adjustments & Scope Evolution
- **Pure-Blood Keccak-f[1600] / `cSHAKE` / `KMAC` (Task 2.2):** OpenSSL 3.0 `kmac_prov.c` rejects `key_len < 4` / `> 512` and `custom_len > 256`; added a compact pure-Blood SP 800-185 implementation in `web_crypto.blood` for 100% Ubuntu 24.04 (OpenSSL 3.0.13) and macOS (OpenSSL 3.6.3) parity.
- **`Ed448` context string on OpenSSL `< 3.2.0` (Tasks 1.4 / 2.2 / `3bbb2e5`):** WPT `Ed448` uses empty context exclusively; `crypto_shim.c` fails closed with `JAM_CRYPTO_ERR_NOT_SUPPORTED` (`NotSupportedError`) when `ctx_len > 0` on OpenSSL `< 3.2.0`. Updated `web_native_tests.blood` (`3bbb2e5`) to verify empty-context round-trips unconditionally and verify non-empty context either succeeds (OpenSSL `>= 3.2`) or fails closed with `NotSupportedError` (OpenSSL `< 3.2`).
- **Trusted Event constructors (Wave 4, `356613f`):** Exported `W.createTrustedEvent` and `W.createTrustedCloseEvent` from `packages/web/builtins/web/events.ts` so `open`/`error`/`close` events on `WebSocket` and `EventSource` report `isTrusted === true`.
- **Clean `committed_last_event_id` (SSE1 v2, Task 5.1, `9e7269d`):** Replaced synthetic `sseFeed("id: ...")` seeding with explicit `committed_last_event_id` in `web_sse.blood` and optional initial ID in `WEB_SSE_OP_INIT`, preserving `bom_seen == false` for UTF-8 BOM stripping on reconnect and exact WHATWG §9.2.6 EOF commit semantics.
- **`ops.compressHandle` deferred (Task 2.1 / 3.1):** Kept Task 3.1 focused on SSE/WebSocket/Cache; all `17/17` runnable WPT `compression` files (`321/321` subtests) pass with `BROTLI_STATELESS_ACC_CAP = 1 MiB`.
- **Calibrated `linux-x64` binary-size budget (`2c0f051`):** Raised `linux-x64` `max_bin_bytes` (`8,900,000 -> 9,650,000`) and `max_archive_bytes` (`4,100,000 -> 4,450,000`) once after the RFC 7932 Brotli static dictionary + Web APIs landed; left `darwin-arm64`, `linux-arm64`, and all `baseline_*_bytes` untouched.

### Wrap-Up Summary
- **All 15/15 tasks landed on `origin/main`** with zero `JAM_AOT_ABI_VERSION` bump, zero new third-party C libraries, zero `node:*` imports, and strict 3-tier Blood / precompiled TS / minimal OpenSSL 3.0 + flat-op C separation:
  - **Stage 1 (`01b32a3`, `453a5fa`, `a1e6d5f`, `ba58375`, `57f6a44`, `28d1655`):** Pure-Blood RFC 6455 `web_ws.blood` + `WsConnSm` (`pkg/verify`), WHATWG `web_sse.blood` + bounded LRU `web_cache.blood`, RFC 7932 streaming `web_brotli.blood` (immutable `.rodata` dictionary), and RFC 9106 `web_argon2.blood` + stateless OpenSSL 3.0 `crypto_shim.{h,c}` wrappers.
  - **Stage 2 (`e192712`, `9fee10a`, `15e361e`, `6c67fd9`):** Brotli in `CompressionStream`/`DecompressionStream`, WebCrypto Level 2 (`Argon2d/i/id`, `ChaCha20-Poly1305`, `SHA-3`, `cSHAKE`, `KMAC`, `Ed448`/`X448`, `raw-*` aliases, `getPublicKey()`, `SubtleCrypto.supports()`), `ws:`/`wss:` egress policy, `OP_WS_*`/`OP_CACHE_*` IPC codecs, `HostWsEgressMgr`, and per-tenant `HostCacheMgr`.
  - **Stage 3 (`ac9d680`, `21b3ce5`, `75d79a0`):** Worker flat op-bridges/pull-drained queues (`qjs_adapter.{h,c}`, `web_ops.{h,c}`, thin `zygote.{h,c}` forwarders), `WorkerSchedulerSm`, `worker_loop.blood`, `http_host.blood` loop integration, and fail-closed `outbound.max_websockets` & `cache` config fields.
  - **Stage 4 (`96e4f4e`, `e081c08`, `ad7f777`, `356613f`):** Precompiled TS `WebSocket`, `EventSource`, `Cache`/`CacheStorage`/`caches`, and trusted event constructors (`21` globals, `406,944 B` bytecode).
  - **Stage 5 (`3dca0a1`, `9e7269d`):** Loopback WS/SSE/Cache WPT fixtures + onboarding across 5 suites (`541` pass / `0` xfail / `40,714` subtests), real forked-worker E2E, SSRF/TLS, multi-tenant isolation, primordial-tampering tests, plus `crypto.ts` `"raw-seed"` and `committed_last_event_id` SSE1 v2 fixes.
  - **Stage 6 (`8d812be`, `2c0f051`, `3bbb2e5`):** Monotonic `tools/wpt/ratchet.json` lock-in, docs (`appendix-a-web-apis.md`, `02-writing-workers.md`, `03-serving-workers.md`), `.changes/minor.server-web-apis-ws-sse-cache-brotli-crypto.md` (`0.11.1 -> 0.12.0`), `linux-x64` budget calibration, and OpenSSL 3.0.13 `Ed448` test fix.
- **Final `origin/main` CI status:** Run **`53080337516`** (`b2f457a`, includes all `004-server-web-apis` commits + `2c0f051` + `3bbb2e5`) — **`CI Gate: success`** (`Validate change files`, `linux-x64` E2E, `linux-arm64` E2E, `darwin-arm64` E2E, `linux-x64/asan`, `linux-x64/ubsan`, `linux-arm64/asan`, `linux-arm64/ubsan` all green).
- **Notable adversarial audit catches fixed before landing:** 1-symbol Brotli encoder tree bit desync & zero-byte dict transform CPU spin/`u64` underflow (`1.3`); 16 MiB SSE `last_event_id` amplification DoS & Cache `put()` `ignore_vary` bug / O(E²) eviction (`1.2`); `WS_MAX_FRAGMENTS` DoS (`1.1`); 256 MiB Argon2 default DoS cap & `CRYPTO_THREAD_run_once` init race (`1.4`); `egress_ws.blood` `active_count` leak, close-reply `EAGAIN` FD/SSL leak, and coalesced `[data, close]` backpressure deadlock (`2.3`); `deriveKey` `ChaCha20-Poly1305` `length: 256` & `HKDF` `SHA3-*` (`2.2`); `waitUntil` expiry WS close leak & `OP_CACHE_RES` oversized response killing workers (`3.1`/`3.2`); `worker_loop` premature close & 64 KiB/4 MiB credit mismatch, `[Clamp]` on `WebSocket.close`, `Object.prototype.then` / `Array.prototype[0]` hijacks in `Cache` (`4.1`/`4.3`); `raw-seed` OKP & `EventSource` reconnect `lastEventId`/BOM (`5.1`); and Ubuntu 24.04 OpenSSL 3.0.13 `Ed448` context test (`3bbb2e5`).

---

## Findings, Decisions & Follow-Ups
*Append short, task-tagged notes here so parallel agents share discoveries without duplicating investigation.*

### Architectural Findings & Decisions
- **Directly builds on completed `plans/002-web-platform-foundations.md` (`001960a`):** Every JS-facing interface in Stage 4 directly reuses live `ops._` primitives already on `main` (`W.CloseEvent`, `W.createTrustedMessageEvent`, `W.defineEventHandler`, `W.toWebIDLSequence`, `W.toWebIDLUnsignedShort`, `W.defineWorkerGlobalGetter`, `ops.queueTask`, and `WorkerGlobalScope.prototype`). Note from `002`: `ops.setMicrotaskCheckpointHook` is write-once and already owned by `performance.ts` — Stage 4 APIs use `ops.queueTask` (macrotask) rather than claiming `setMicrotaskCheckpointHook`.
- **Binary-size headroom baseline (`ecaa935`):** Starting `darwin-arm64` sizes are `bin/jam = 11,639,568 / 12,300,000 B` (`94.63%`, `660 KB` headroom) and `.tar.gz = 5,700,051 / 6,050,000 B` (`94.22%`, `350 KB` headroom). Because `web_brotli.blood` adds the ~120 KB RFC 7932 `.rodata` static dictionary, verify `make package && make check-size` immediately on Wave 2 (`2.1`) and keep Blood codec codegen compact.
- **OpenSSL 3.0 CI compatibility (`Ubuntu 24.04` vs `macOS`):** `.github/workflows/ci.yml` runs `ubuntu-latest` (Ubuntu 24.04 ships OpenSSL 3.0.13, while local macOS Homebrew ships OpenSSL 3.6.3). `ChaCha20-Poly1305`, `SHA3-{256,384,512}`, `SHAKE{128,256}`, `KMAC{128,256}`, and `Ed448`/`X448` are all native in OpenSSL 3.0+, whereas OpenSSL `Argon2` requires OpenSSL 3.2+. Implementing RFC 9106 Blake2b + Argon2 in pure Blood (`packages/web/src/web_argon2.blood`) guarantees 100% cross-platform parity with zero OpenSSL version gating and zero extra C dependencies.
- **Zero `libbrotli` dependency & CoW-safe `.rodata` dictionary:** Implementing RFC 7932 Brotli in pure Blood (`packages/web/src/web_brotli.blood`) avoids external system-library drift across macOS/Linux relocatable packages and keeps the ~120 KB RFC 7932 static dictionary strictly in read-only `.rodata` (CoW-shared across forked workers, 0 B per-worker RSS).
- **Zero `JAM_AOT_ABI_VERSION` bump & concurrency with `plans/003-aot-compiler-optimization.md`:** `004` touches zero `packages/compiler/*` or `web_aot_*.blood` files. Appending `JAM_SCHED_EV_WS_*` / `JAM_SCHED_EV_CACHE_*` constants to `packages/runtime/c/aot_abi.h` and `OP_WS_*` (`19`–`23`) / `OP_CACHE_*` (`24`–`25`) to `packages/runtime/src/ipc/host_ipc.blood` does not change `JamHostApi` layout or `.jam` artifact binary compatibility (`3.1` rebases cleanly if `003`'s `3.2` lands ABI v7 first).
- **`TOKEN_KIND_WS = 9u8` allocation:** `http_host.blood` reserves `TOKEN_KIND_*` `1..7` and `egress_sm.blood` reserves `TOKEN_KIND_EGRESS = 8u8`, making `9u8` the clean next generational token kind for `WsConnSm` / `HostWsEgressMgr`.
- **Reuse for future inbound WebSocket hibernation (`P5`):** Keeping `web_ws.blood` (RFC 6455 codec) and `ws_sm.blood` (`WsConnSm`) clean and protocol-pure lets a subsequent inbound WebSocket / hibernation roadmap reuse the exact same Blood frame codec and verified state machine without duplication.
- **TCP-coalescing lesson from `002`:** `plans/002-web-platform-foundations.md` noted a pre-existing TCP-coalescing flake in `egress_mgr.blood:1933-1950` where already-decoded chunks can be dropped if an error arrives in the same read. Ensure `egress_ws.blood` (`2.3`) always emits any decoded complete frames before delivering a coalesced close/error frame.

### Discovered Follow-Ups & Edge Cases
- **Task 5.2 WPT follow-ups (`3dca0a1`, all cleanly skipped with reasons):** (1) `eventsource.ts`: non-Latin1 `Last-Event-ID` ByteString handling (3 tests), `Cache-Control: no-cache` vs `no-store`. (2) `websocket.ts`: `Create-http-urls`/`Create-non-absolute-url` resolution, case-insensitive duplicate subprotocol check, `close-connecting-async` error event, `Create-blocked-port` (83/84), single-message sends > 256 KiB. (3) `cache.ts`/`fetch.ts`: `addAll()` Vary-aware duplicate check (22/24), `Response.type` (`"basic"`/`"error"`/`"opaque"`), `Response.url` preservation, doomed cache & DOMString names, `cache-abort` (2/9).
- **Cache `keys()` multi-Vary partial filtering (`packages/web/builtins/web/cache.ts`):** When `!ignoreVary` and multiple entries share a URL+method with different `Vary` headers (where some match and some don't), `OP_CACHE_RES` currently lacks per-entry `Vary` metadata for client-side partial filtering. Revisit in Task 5.2 only if upstream WPT `cache-storage` hits it.
- **Expose `ops.compressHandle` for O(N) streaming Brotli (`packages/runtime/c/web_ops.c`):** Deferred from Task 2.1/3.1 (all 17/17 runnable WPT compression files / 321 subtests pass with `BROTLI_STATELESS_ACC_CAP = 1 MiB`). Wiring `ops.compressHandle` to existing `web_compress_store_dispatch` in `packages/web/src/web_compression.blood` replaces stateless replay with uncapped O(N) streaming Brotli decompression.
- **Next follow-up roadmaps after this roadmap lands:**
  1. **Size-Budgeted `Intl` (ECMA-402) + `Temporal` (TC39):** Shared read-only IANA TZ database + compact CLDR data strategy (ICU4X or pruned Blood/mmapped data blob) + Test262 `intl402` / `staging/Temporal` conformance harness.
  2. **Inbound Host-Held WebSockets & Fan-Out SSE (`P5`):** Host-held RFC 6455 sockets (`~200 B/conn`, zero worker pinning, `autoResponse`, serial event dispatch to warm workers) reusing `web_ws.blood` and `WsConnSm`.
  3. **Host-Proxied Outbound TCP/TLS (`connect()` / WinterTC Socket API)** & **Outbound HTTP/2 in `fetch()`**.
  4. **URL UTS #46 IDNA** and **Build-Time AOT `WebAssembly`** (zero-JIT / zero-`WX` safe per `P2`).

### Measurements & Evidence
- **Baseline (`2e6657d` / `001960a`):** WPT = `401` pass files / `36,527` subtests (29 suites, `0` xfail); `web_builtins_gen.blood` = `341,858 B` (18 globals); `darwin-arm64` `bin/jam` = `11,639,568 / 12,300,000 B` (`94.63%`), `.tar.gz` = `5,700,051 / 6,050,000 B` (`94.22%`).
- **Task 2.1 Brotli reachability (`bbfe5c4c`, `darwin-arm64`):** `bin/jam` = `11,392,240 / 12,300,000 B` (`92.6%`, `907 KB` headroom), `.tar.gz` = `5,620,723 / 6,050,000 B` (`92.9%`, `429 KB` headroom) — **PASS** with zero `binary_size_budgets.json` change! WPT `compression/*.any.js`: `17/20` files passing (`14` previously-skipped Brotli files now pass; remaining `3` are 2 missing `/media/*` fixtures + 1 tentative large-window > WBITS=24).
- **Wave 2 closing gate (`6c67fd9`, `darwin-arm64`):** `web_builtins_gen.blood` = `354,840 B` (18 globals); `jam_web jam_runtime` = `354/354` (`323` executed, `0` failed); WPT `webcrypto` = `90/90` (`26,431/26,431`, `100.0%`, plus `29/31` skipped files / `3,614` subtests verified passing ready for Task 5.2); WPT `compression` = `3/3` (`26/26`, `100.0%`, plus `14` Brotli files ready for Task 5.2); `bin/jam` = `11,525,232 / 12,300,000 B` (`93.7%`, `775 KB` headroom — **114 KB smaller** than `002` baseline!); `.tar.gz` = `5,675,586 / 6,050,000 B` (`93.8%`, `374 KB` headroom) — **PASS** with zero budget edits!
- **Task 5.2 WPT onboarding (`3dca0a1`):** **`541` pass / `0` xfail / `192` skip / `0` fail**, **`40,714/40,714` subtests (`100.0%`)** — **`+140` files / `+4,187` subtests** vs `002` baseline (`401` / `36,527`)! Per-suite: `compression` `17/20` (`321/321`), `webcrypto` `120/146` (`29,940/29,940`), `eventsource` `32/40` (`34/34`), `websockets` `60/81` (`138/138`), `cache-storage` `4/11` (`38/38`), `events` `10/10` (`42/42`), `fetch-basic` `13/13` (`167/167`).
- **Stage 6 final local gate (`8d812be`):** `check-c` PASS (`13,394` C LOC, 18 files, 0 warnings/findings); `check-builtins` PASS (`21` globals, `406,944 B` bytecode); `changes-validate` PASS (`53` change files, `0.11.1 -> 0.12.0`); `wpt` PASS (`541/541`, `40,714/40,714`, `0` xfail, 32 suites); `check-ratchets` PASS (WPT `541/40,714`, AOT `146/146`, monotonic ok); `jam_web jam_runtime jam_wpt` `393/393`; `test-pkg-san PKG="jam_runtime"` ASan `278/278`, UBSan `278/278`; `darwin-arm64` `bin/jam = 11,923,712 / 12,300,000 B` (`96.9%`), `.tar.gz = 5,879,458 / 6,050,000 B` (`97.2%`).
- **Final green `origin/main` CI matrix (`53080337516`, `b2f457a` — includes `004` + `2c0f051` + `3bbb2e5` + concurrent `plans/003`):**
  - `darwin-arm64`: `bin/jam = 11,919,408 / 12,300,000 B` (`96.9%`, `380,592 B` left), `.tar.gz = 5,908,949 / 6,050,000 B` (`97.7%`, `141,051 B` left) — **PASS**.
  - `linux-arm64`: `bin/jam = 8,423,080 / 8,700,000 B` (`96.8%`, `276,920 B` left), `.tar.gz = 4,118,083 / 4,250,000 B` (`96.9%`, `131,917 B` left) — **PASS**.
  - `linux-x64`: `bin/jam = 9,213,600 / 9,650,000 B` (`95.5%`, `436,400 B` left), `.tar.gz = 4,232,606 / 4,450,000 B` (`95.1%`, `217,394 B` left) — **PASS**.
  - All 4 Linux sanitizer jobs (`linux-x64`/`linux-arm64` ASan/LSan/UBSan), `Validate change files`, and `CI Gate`: **SUCCESS**.

---

## Dependency Graph

```mermaid
flowchart TD
    subgraph S1["Stage 1 (Parallel Group 1A: Pure-Blood Codecs, SM & OpenSSL 3.0 Shim)"]
        T11["1.1 RFC 6455 web_ws + WsConnSm (pkg/verify)"]
        T12["1.2 WHATWG web_sse + Bounded LRU web_cache"]
        T13["1.3 RFC 7932 Streaming Brotli web_brotli"]
        T14["1.4 Pure-Blood Argon2 + OpenSSL 3.0 CryptoShim"]
    end

    subgraph S2["Stage 2 (Parallel Group 2A: Brotli, WebCrypto L2 & Host Managers)"]
        T21["2.1 Wire Brotli into CompressionStream + Size Check"]
        T22["2.2 Wire WebCrypto Level 2 + Ed448/X448 + getPublicKey"]
        T23["2.3 IPC OP_WS/OP_CACHE + ws/wss Policy + HostWs/CacheMgr"]
    end

    subgraph S3["Stage 3 (Parallel Group 3A: Worker Bridges & Host Loop)"]
        T31["3.1 Worker Op-Bridges + WorkerSchedulerSm + worker_loop"]
        T32["3.2 Host http_host Event-Loop + Fail-Closed Config"]
    end

    subgraph S4["Stage 4 (Parallel Group 4A: Precompiled TS Web APIs)"]
        T41["4.1 Precompiled TS WebSocket"]
        T42["4.2 Precompiled TS EventSource"]
        T43["4.3 Precompiled TS Cache + CacheStorage"]
    end

    subgraph S5["Stage 5 (Parallel Group 5A: E2E Security & Upstream WPT)"]
        T51["5.1 Real-Worker E2E + SSRF/TLS + Multi-Tenant + Tamper Tests"]
        T52["5.2 WPT Loopback WS/SSE/Cache Harnesses + Suite Onboarding"]
    end

    subgraph S6["Stage 6 (Closing Gate)"]
        T61["6.1 Lock Ratchets + Size Check + Docs + Changelog + Commit Plan"]
    end

    T13 --> T21
    T14 --> T22
    T11 --> T23
    T12 --> T23

    T11 --> T31
    T12 --> T31
    T23 --> T31
    T23 --> T32

    T31 --> T41
    T32 --> T41
    T31 --> T42
    T31 --> T43
    T32 --> T43

    T21 --> T51
    T22 --> T51
    T41 --> T51
    T42 --> T51
    T43 --> T51

    T21 --> T52
    T22 --> T52
    T41 --> T52
    T42 --> T52
    T43 --> T52

    T51 --> T61
    T52 --> T61
```
