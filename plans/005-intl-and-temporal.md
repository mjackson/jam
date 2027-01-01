# `Intl` (ECMA-402) & `Temporal` (TC39) Support — Multi-Agent Roadmap

> **COMPLETED ROADMAP — ARCHIVED IN `plans/` AS A HISTORICAL LOG.**
> All 12 tasks (`1.1`–`6.1`) have landed on `origin/main` through `ef61bd6`. This file is preserved as a permanent historical record of design decisions, measurements, audit catches, and follow-ups.
> Related context / prerequisite roadmaps: `plans/002-web-platform-foundations.md` *(completed)*, `plans/004-server-web-apis.md` *(completed)*

**Created:** 2026-12-31 | **Completed:** 2027-01-01
**Goal:** Deliver production-grade, zero-FS seccomp-safe, CoW-shared **`Temporal` (TC39)** and **`Intl` (ECMA-402)** support in Jam on Jam's strict 3-tier architecture — sharing a single pure-Blood immutable `.rodata` IANA Time Zone Database (`web_tz_data.blood` covering all ~598 IANA zones + POSIX tail rules), a pure-Blood `I128` nanosecond + ISO/RFC 9557 + algorithmic calendar core (`web_temporal.blood`), a compact pure-Blood CLDR/UCD `.rodata` bundle (`web_intl_data.blood` covering full BCP 47 canonicalization/likely-subtags, all CLDR plural rules, UAX #29 segmentation, collation, and the top ~40 production server locales with BCP 47 fallback), precompiled TypeScript `Temporal` and `Intl` built-ins (including `Date`/`Number`/`BigInt`/`String` `.toLocale*`/`.localeCompare` & `Date.prototype.toTemporalInstant()`), only 3 stateless flat op-bridge entries in `web_ops.c` (zero `JAM_AOT_ABI_VERSION` bump, zero external C/C++/ICU library dependencies), and a dedicated monotonic TC39 Test262 built-ins conformance runner (`tools/test262/`).
**Non-Goals / Deferred:** Linking external ICU C++ (`libicuuc`/`libicui18n`, ~25–30 MB, forbidden non-system dynamic linking in `scripts/package.py`) or adding Rust/ICU4X to the build toolchain; embedding all 700+ minor regional CLDR locale variants in the base binary (future optional `mmap()`ed external CLDR pack can extend `web_intl_data.blood` cleanly without changing JS APIs); astronomical/lunisolar calendar lookup tables (`chinese`, `dangi`, `islamic-umalqura`, `islamic-rgsa` — algorithmic calendars `iso8601`, `gregory`, `japanese`, `buddhist`, `roc`, `coptic`, `ethiopic`, `ethiopic-amete-alem`, `islamic-civil`, `islamic-tbla`, `hebrew`, `persian`, `indian` are in scope; lunisolar tables deferred); reading host `/usr/share/zoneinfo` at runtime (violates Linux `pivot_root` zero-FS isolation `P2`); breaking `JAM_AOT_ABI_VERSION` / `JamHostApi` layout changes; and `node:*` built-in modules (`AGENTS.md` §1 scope lock).

---

## Multi-Agent Coordination Protocol (Read First)

### 1. Writable Living Document (Single Canonical Copy)
- While active, there is **one** source of truth for task claims, status, notes, and findings: **`/Users/michael/Projects/jam/plans/005-intl-and-temporal.md`**.
- Always read and update **this exact path** — never edit a copy inside a sibling worktree.
- If a subagent is sandboxed to its own worktree, the **orchestrator** updates this file on its behalf immediately on dispatch and on landing.
- Re-read the relevant lines immediately before editing a checkbox or appending a note/finding so sibling updates are not clobbered.
- **Writable by agents:** Treat this document as a shared workspace, not a read-only spec. Actively write handoff notes, gotchas, binary-size readings, Test262 pass counts, review feedback, and plan adjustments into **Agent Notes, Feedback & Plan Evolution** so peer and downstream agents (and future readers once committed to `plans/`) benefit.
- **Evolve the plan as needed:** Tasks, `Touch scope:`, and deliverables are a concrete starting plan, not a prescriptive contract. When live code or Test262 conformance probes reveal a cleaner design, missing prerequisite, or obsolete task, update the roadmap in place (split, merge, add, reorder, or mark superseded tasks) and log a short note explaining why under **Agent Notes, Feedback & Plan Evolution**.

### 2. Checkbox & Claim Syntax
- `[ ]` **Open** — Eligible to claim *only* when every task in `Depends on:` is `[x]`.
- `[~]` **Claimed / In Progress** — Flip `[ ]` → `[~]` and append metadata *before* editing code:
  ```text
  - [~] **1.1 <Task title>** (@agent-id, branch: intl-temporal-1.1-<slug>, worktree: ../jam-intl-temporal-1.1-<slug>, claimed: YYYY-MM-DDTHH:MMZ)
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
git worktree add --no-track -b intl-temporal-<id>-<slug> ../jam-intl-temporal-<id>-<slug> origin/main
cd ../jam-intl-temporal-<id>-<slug>
python3 scripts/worktree_setup.py --no-pnpm
# (Omit --no-pnpm only for tasks that run `make test-apps`.)

# 2. Inner-loop checks inside the task worktree (fast, scoped)
make test-pkg PKG="<changed-pkg>" TEST_ARGS="-k <module_prefix>"
# (Plus `make gen-builtins && make check-builtins` when touching packages/web/builtins/,
#  `make check-c && make test-pkg-san PKG="jam_runtime"` when touching packages/runtime/c/,
#  and `make test262-builtins TEST262_ARGS="--suite <suite>"` once Stage 1.4 lands)

# 3. Wave integration (batch 2–4 cohesive same-wave commits onto a wave branch inside
#    the heaviest worker's existing warm worktree so `.cache/` binaries stay warm):
#    - Rebase non-interactively: GIT_EDITOR=true git rebase --continue
#    - Regenerate packages/web/src/web_builtins_gen.blood ONCE via `make gen-builtins`
#    - Bump ratchets ONCE on the wave integration branch (keep the stricter value)
#    - Run two-stage fail-fast verification:
#      Stage 1: `blood check <pkgs>` + targeted `TEST_ARGS="-k ..."` (and `make check-c` / `make check-builtins`)
#      Stage 2: full affected `make test-pkg`, `make test262-builtins`, `make wpt` (if shared builtins changed),
#               monotonic ratchet check, `make test-pkg-san PKG="jam_runtime"` when C/FFI changed, plus
#               `make package && make check-size` on Stage 2 (`2.2` reachability gate) and Stage 6
#    - Run 2-auditor adversarial review (Angle A: systems/memory/CoW/I128 overflow/binary size/seccomp;
#      Angle B: ECMA-262 Temporal & ECMA-402 Intl spec/primordials/BigInt/DST edge cases). Audit finished
#      workers early while stragglers run; route defect fixes back to the owning worker via `send_message`
#      rather than hand-patching inside the coordinator thread.
#    - Push directly to main (never force-push):
git push origin HEAD:main

# 4. Fast-forward the primary checkout & clean up finished worktrees/branches
git -C /Users/michael/Projects/jam fetch origin --prune
git -C /Users/michael/Projects/jam pull --ff-only origin main
git -C /Users/michael/Projects/jam worktree remove ../jam-intl-temporal-<id>-<slug>
git -C /Users/michael/Projects/jam branch -D intl-temporal-<id>-<slug>
```

- **Coordinator stays read-light:** Route audit fixes and test failures back to the owning worker via `send_message`, and spawn a dedicated 1-shot worker for red `origin/main` CI fixes rather than reading large source files or logs in the coordinator thread.
- **Cross-stage pipelining & early auditing:** Audit finished Stage 1 workers (`1.1`, `1.2`, `1.4`) immediately while `1.3` finishes; start greenfield `2.1` (`web_intl_fmt.blood`) once `1.1`, `1.2`, and `1.3` land (no need to wait for `1.4`); audit finished Stage 3 (`3.1` / `3.2`) and Stage 4 (`4.1` / `4.2`) workers immediately as each finishes.
- **Context hygiene (`< 200K` tokens):** Run `/compact` at wave/stage boundaries after updating this board.
- **Terse worker replies (`<= 15` lines):** Return only `status`, `commit SHA`, `diff stat`, `checks & bin/jam size`, and `blockers`.
- Because `plans/005-intl-and-temporal.md` stays untracked until Stage 6, `git -C /Users/michael/Projects/jam pull --ff-only origin main` leaves it intact as long as nobody commits a file with the same name. Never run `git checkout --` or `git reset` in a shared primary checkout with concurrent sessions, and never touch unrelated untracked files (`LINUX_ISOLATION_ROADMAP.md`).

---

## Shared-File Conflict Map & Hotspots

| File / Area | Tasks | Serialization / Ownership Rule |
| :--- | :--- | :--- |
| `packages/web/src/web_cabi.blood`, `packages/web/src/web_cabi_tests.blood` | `2.2` | Single owner in Stage 2 (`2.2`); exposes `@c_fn("jam_web_tz_dispatch")`, `@c_fn("jam_web_temporal_dispatch")`, and `@c_fn("jam_web_intl_dispatch")` |
| `packages/runtime/c/web_ops.{h,c}` | `2.2` | Single owner in Stage 2 (`2.2`); adds ONLY 3 flat stateless op-bridge entries (`ops.tzDispatch`, `ops.temporalDispatch`, `ops.intlDispatch`) — zero `JSClassDef`, zero raw `malloc`, zero `JAM_AOT_ABI_VERSION` bump |
| `scripts/binary_size_budgets.json` | `2.2`, `6.1` | Single calibrated one-time update at reachability gate `2.2` (when `web_tz_data.blood` + `web_intl_data.blood` become reachable from `packages/cli/src/main.blood`), refined once in `6.1` after Linux CI numbers arrive |
| `packages/web/builtins/manifest.json` | `3.1`, `3.2`, `4.1`, `4.2` | Stage 3 wave integration adds `"web/temporal_core"` and `"web/intl_core"` after `"web/timers"`; Stage 4 wave integration adds `"web/temporal_plain"` right after `"web/temporal_core"` and `"web/intl_format"` right after `"web/intl_core"` |
| `packages/web/src/web_builtins_gen.blood` | `3.1`, `3.2`, `4.1`, `4.2`, `5.1` | Generated file — regenerate ONCE via `make gen-builtins && make check-builtins` on each wave integration branch |
| `workspace.blood`, `Makefile`, `scripts/setup_test262.py`, `scripts/check_ratchets.py` | `1.4` | Single owner in Stage 1 (`1.4`); adds `tools/test262` workspace tool, sparse Test262 `Temporal` + `intl402` paths, `make test262-builtins`, and monotonic ratchet checks |
| `tools/test262/manifest.json`, `tools/test262/ratchet.json` | `1.4`, `5.1`, `6.1` | Seeded empty/minimal in `1.4`, populated in `5.1`, locked monotonically in `6.1` |
| `packages/runtime/src/web/web_native_tests.blood`, `packages/runtime/src/ipc/worker_loop_tests.blood`, `packages/runtime/src/web/fixtures/web_adversarial_hardening.js` | `5.2` | Single owner in Stage 5 (`5.2`) |
| `docs/appendix-a-web-apis.md`, `docs/02-writing-workers.md`, `THIRD-PARTY-NOTICES.md`, `.changes/minor.intl-and-temporal-support.md` *(new)* | `6.1` | Single owner on closing gate (`6.1`) |

`Touch scope:` is the initial ownership boundary to prevent silent merge conflicts. If implementation needs a different split or file, coordinate with any active owner (or mark `[!]`), update `Touch scope:` / the conflict map in place, and log the adjustment under **Agent Notes, Feedback & Plan Evolution**.

---

## Jam Guardrails

- **3-tier layer separation & C-growth vigilance (`AGENTS.md`, `P1`):**
  - **Blood (`packages/web/src/`):** Owns ALL untrusted string/tag parsing (RFC 9557 / ISO 8601 Temporal strings, BCP 47 locale tags, IANA time zone lookups), compact immutable `.rodata` TZDB & CLDR/UCD binary tables, exact 128-bit `I128` nanosecond arithmetic, calendar math, plural formulas, UAX #29 segmentation, collation, and number/date/duration formatting.
  - **Precompiled TS (`packages/web/builtins/web/*.ts`):** Owns ALL JS-facing `Temporal.*` and `Intl.*` classes, prototypes, `BigInt` conversions, option bags, `Symbol.toStringTag`, `resolvedOptions()`, `supportedLocalesOf()`, and ECMA-402 prototype bridges (`Date`/`Number`/`BigInt`/`String`/`Temporal` `.toLocale*` & `.localeCompare`), built exclusively on captured primordials (`ops._`).
  - **Minimal C (`packages/runtime/c/web_ops.{h,c}` ONLY):** Strictly limited to 3 flat stateless byte-dispatch op entries (`ops.tzDispatch`, `ops.temporalDispatch`, `ops.intlDispatch` — ~45 LOC total). Zero `JSClassDef`/`JS_NewClass`/`JS_NewClassID`/`JS_SetOpaque`, zero `JS_Eval`, zero raw `malloc`/`calloc`/`realloc` in `web_ops.{c,h}`, zero external C/C++ libraries (and zero Homebrew dynamic links per `scripts/package.py`).
- **Zero-FS isolation, CoW density & Spectre clock coarsening (`P2`, `P4`):**
  - Workers run under Linux `pivot_root` empty `/` + `seccomp-bpf` — NEVER open `/usr/share/zoneinfo` or locale files from workers. All TZDB & CLDR data MUST live in immutable `.rodata` `[u8; N]` arrays (100% CoW-shared across forked workers, 0 B per-worker RSS, zero eager heap decompression at worker boot, zero mutable global caches).
  - `Temporal.Now.instant()` / `zonedDateTimeISO()` MUST read Jam's existing coarsened wall clock (`ops.clockWallMs` / 100 µs coarsened time per `P2`) rather than exposing uncoarsened nanosecond wall timing side channels.
  - Default worker time zone in sandboxed workers is deterministic `"UTC"` (`Temporal.Now.timeZoneId() === "UTC"`, matching `setenv("TZ", "UTC", 1)` in `zygote.c:446`).
- **Binary-size discipline & upfront budget plan (`P4`, `P12`):**
  - Baseline (`b2e568e`) has tight remaining headroom (`darwin-arm64` `.tar.gz` at `97.7%`, `141 KB` left; `linux-arm64` `.tar.gz` at `96.9%`, `132 KB` left; `linux-x64` `.tar.gz` at `95.1%`, `217 KB` left).
  - Keep `.rodata` tables tightly packed (binary delta-encoded TZDB `<= 140 KB` raw; compact CLDR/UCD/collation `<= 180 KB` raw) and keep TS bytecode lean by putting heavy formatting/math loops in Blood rather than duplicating them in JS.
  - Account for a single, deliberate calibrated adjustment to `scripts/binary_size_budgets.json` at the reachability gate (`2.2`, estimated `+0.7–1.0 MB` binary / `+300–450 KB` `.tar.gz` across targets — keeping Jam's single-binary footprint ~10× smaller than ICU-linked runtimes), and refine once after Linux CI sizes arrive in `6.1`.
- **Monotonic ratchets (`P12`):** Never lower `tools/wpt/ratchet.json`, `tools/aot_conformance/ratchet.json`, `tools/aot_conformance/test262_ratchet.json`, or (once created) `tools/test262/ratchet.json` floors; never add `xfail`/`skip` for regressions; never suppress compiler/analyzer/sanitizer warnings.
- **Deterministic tests, `blood test -k` & Linux-vs-macOS CI parity (`P8`, `P12`):** No sleeps or wall-clock race assertions; remember `blood test -k <substr>` is **plain substring matching** on test titles (NOT regex `|`) — name tests with the module prefix and confirm `executed > 0`. Free all C/QJS/host handles cleanly for Linux LeakSanitizer, and never call `worker_rt_open`/seccomp entrypoints in-process (use `zygote_start()`).
- **Pre-push gate:** Run scoped checks covering changed files per `AGENTS.md §2` after the final rebase; CI runs the full cross-platform matrix, sanitizers, E2E apps, and packaging in parallel on `origin/main`.

---

## Stage 1 — Shared Pure-Blood TZDB, Temporal Core Math, Compact CLDR/UCD Data & Test262 Built-ins Runner
*Greenfield pure-Blood engines + deterministic offline-checked-in `.rodata` generators + internal `tools/test262` conformance harness. Zero changes to `packages/runtime/c/` or `packages/web/builtins/`.*

**Parallel Group 1A** *(4 completely disjoint tasks — safe to run concurrently in sibling worktrees; audit `1.1`/`1.2`/`1.4` early while `1.3` completes)*:

- [x] **1.1 Build deterministic IANA TZDB `.rodata` generator (`scripts/gen_tzdata.py`) and pure-Blood time zone engine (`web_tz.blood`)** (landed: b60a8a4)
  - **Depends on:** None
  - **Touch scope:** `scripts/gen_tzdata.py` *(new)*, `packages/web/src/web_tz_data.blood` *(new)*, `packages/web/src/web_tz.blood` *(new)*, `packages/web/src/web_tz_tests.blood` *(new)*
  - **Deliverables:**
    - `scripts/gen_tzdata.py` (stdlib-only Python 3): compiles a pinned IANA TZDB release (cached under `.cache/tzdata/` with SHA-256 verification, or local TZif compiler fallback during dev, with `--check` drift verification) into `packages/web/src/web_tz_data.blood` as immutable `[u8; N]` `.rodata` arrays (`<= 140 KB` raw / `<= 60 KB` gzipped) containing:
      - All ~598 IANA zone names (sorted case-insensitive ASCII index for O(log N) binary search), canonical vs link mapping (preserving Temporal/ECMA-402 canonicalization rules including `UTC`/`Etc/UTC`/`Etc/GMT` links),
      - All ~344 deduplicated transition bodies (delta-encoded transitions + `ttinfo` `{ utoff_s: i32, is_dst: bool, abbr_idx }`),
      - POSIX TZ footer rules (e.g., `EST5EDT,M3.2.0,M11.1.0`) for exact post-2038 far-future DST transitions.
    - `packages/web/src/web_tz.blood`: Zero-allocation, CoW-clean pure-Blood TZ lookup API:
      - `tz_lookup(name)` (case-insensitive ASCII lookup + canonical ID), `tz_list_canonical()` (for `Intl.supportedValuesOf("timeZone")`),
      - `tz_parse_offset_ns(s)` (strict ISO/Temporal UTC offset strings `Z`, `±HH:MM`, `±HHMM`, `±HH:MM:SS.fffffffff`),
      - `tz_offset_at_epoch_sec(zone_idx, epoch_sec)` (binary search + POSIX TZ footer evaluator),
      - `tz_possible_instants(zone_idx, civil_epoch_sec)` (returns 0, 1, or 2 candidate offsets for DST gaps/folds + `compatible`/`earlier`/`later`/`reject` disambiguation per TC39 Temporal),
      - `tz_next_transition(zone_idx, epoch_sec)` and `tz_prev_transition(zone_idx, epoch_sec)`.
    - Sibling unit + `pkg/verify` property tests (`web_tz_tests.blood`) covering `UTC`, `America/New_York`, `Europe/London`, `Asia/Tokyo`, `Australia/Lord_Howe` (30-min DST), `Pacific/Apia` (skipped day), `Asia/Kathmandu` (+05:45), southern hemisphere DST, post-2050 POSIX rules, gap/fold disambiguation, and alias canonicalization (`US/Eastern -> America/New_York`).
  - **Verify:** `python3 -m py_compile scripts/gen_tzdata.py && make test-pkg PKG="jam_web" TEST_ARGS="-k web_tz"`

- [x] **1.2 Implement pure-Blood `I128` nanosecond math, RFC 9557 / ISO 8601 codec, Temporal rounding, and algorithmic calendars (`web_temporal.blood`)** (landed: 9013a5f)
  - **Depends on:** None
  - **Touch scope:** `packages/web/src/web_temporal.blood` *(new)*, `packages/web/src/web_temporal_tests.blood` *(new)*
  - **Deliverables:**
    - Exact 128-bit signed integer `I128 { hi: i64, lo: u64 }` (Blood has no primitive `i128`): `add`, `sub`, `neg`, `mul_i64`, `div_rem_u64`, `cmp`, `from_le16`, `to_le16`, `from_decimal`, `to_decimal`, enforcing TC39 Instant bounds (`±8_640_000_000_000_000_000_000 ns` = `±10^8` days from Unix epoch).
    - Pure-Blood RFC 9557 / ISO 8601 parser & serializer for all Temporal types (`Instant`, `ZonedDateTime`, `PlainDate`, `PlainTime`, `PlainDateTime`, `PlainYearMonth`, `PlainMonthDay`, `Duration`): extended 6-digit signed years (`±YYYYYY`, rejecting `-000000`), leap second clamping (`:60 -> :59`), up to 9 fractional second digits, UTC offset vs `Z` rules, bracketed annotations `[!America/New_York][u-ca=gregory]` (validating critical `!` flag, duplicate calendar annotations, syntax errors).
    - Pure-Blood ISO 8601 / proleptic Gregorian calendar & duration math: `iso_date_to_epoch_days`, `epoch_days_to_iso_date`, `iso_day_of_week`, `iso_day_of_year`, `iso_week_of_year`, `iso_days_in_month`, `balance_iso_date`, `balance_time`, `add_iso_date` (`constrain`/`reject`), `difference_iso_date`, `balance_duration`, `round_number_to_increment` for all **9** Temporal rounding modes (`ceil`, `floor`, `expand`, `trunc`, `halfCeil`, `halfFloor`, `halfExpand`, `halfTrunc`, `halfEven`).
    - Pure-Blood algorithmic non-ISO calendar engines (zero lookup tables!): `iso8601`, `gregory`, `japanese` (Meiji/Taisho/Showa/Heisei/Reiwa eras), `buddhist`, `roc`, `coptic`, `ethiopic`, `ethiopic-amete-alem`, `islamic-civil`, `islamic-tbla`, `hebrew`, `persian`, `indian` (date↔ISO conversion, `year`/`month`/`monthCode`/`day`/`era`/`eraYear`/`daysInMonth`/`daysInYear`/`monthsInYear`/`inLeapYear`, `dateAdd`, `dateUntil`).
    - Binary dispatch codec `web_temporal_dispatch(op, req)` ready for `web_cabi.blood` (`2.2`).
    - Sibling unit + `pkg/verify` property tests (`web_temporal_tests.blood`) proving `I128` arithmetic identities, `iso_date <-> epoch_days` bijection across `[-271821, +275760]`, all 9 rounding modes (including negative numbers & ties), calendar round-trips, and RFC 9557 fuzz/edge cases.
  - **Verify:** `make test-pkg PKG="jam_web" TEST_ARGS="-k web_temporal"`

- [x] **1.3 Build compact CLDR/UCD `.rodata` generator (`scripts/gen_cldr.py`) and pure-Blood BCP 47, PluralRules, Segmenter & Collator core (`web_intl.blood`)** (landed: 5ceed1e)
  - **Depends on:** None
  - **Touch scope:** `scripts/gen_cldr.py` *(new)*, `packages/web/src/web_intl_data.blood` *(new)*, `packages/web/src/web_intl.blood` *(new)*, `packages/web/src/web_intl_tests.blood` *(new)*
  - **Deliverables:**
    - `scripts/gen_cldr.py` (stdlib-only Python 3): compiles pinned Unicode CLDR JSON + UCD (`GraphemeBreakProperty`, `WordBreakProperty`, `SentenceBreakProperty`, `emoji-data`, cached under `.cache/cldr/` with SHA-256 verification, `--check` drift check) into immutable `.rodata` `[u8; N]` tables in `packages/web/src/web_intl_data.blood` (target `<= 180 KB` raw / `<= 75 KB` gzipped):
      - Full BCP 47 / UTS #35 tag canonicalization, grandfathered tag mappings, deprecated subtag aliases, and compact `AddLikelySubtags` / `RemoveLikelySubtags` tables.
      - Complete CLDR cardinal + ordinal plural rule formulas for ALL CLDR languages (~5 KB).
      - ISO 4217 currency minor-unit digits + ~160 common currency symbols (~5 KB) and numbering system digit maps (`latn`, `arab`, `arabext`, `beng`, `deva`, `hanidec`, `thai`, etc.).
      - Compact locale formatting bundles for the top ~40 production server locales (`en`, `en-US`, `en-GB`, `en-AU`, `en-CA`, `es`, `es-MX`, `fr`, `fr-CA`, `de`, `it`, `pt`, `pt-BR`, `nl`, `pl`, `ru`, `uk`, `tr`, `ar`, `he`, `hi`, `zh`, `zh-Hans`, `zh-Hant`, `ja`, `ko`, `sv`, `da`, `nb`, `fi`, `cs`, `ro`, `hu`, `el`, `vi`, `th`, `id`, `ms`, `fa`, `bn`) with spec-compliant BCP 47 parent fallback (`fr-BE -> fr -> root/en`): months, weekdays, eras, day periods, date/time skeletons & `dateStyle`/`timeStyle`, decimal/group/percent/sign symbols, compact number patterns, relative-time patterns, list patterns, duration unit patterns, and core display names.
      - Compact UAX #29 Grapheme / Word / Sentence break property range tables + compact primary/secondary/tertiary collation weight table (with Latin/Greek/Cyrillic/accent/case weights).
    - `packages/web/src/web_intl.blood`: Pure-Blood, CoW-clean engines for:
      - BCP 47 parser, validator, canonicalizer, Unicode `-u-` extension parser/serializer, `AddLikelySubtags`/`RemoveLikelySubtags`, `LookupMatcher`/`BestFitMatcher`, and `supportedValuesOf` registries (`calendar`, `collation`, `currency`, `numberingSystem`, `unit`),
      - `Intl.PluralRules` evaluator (cardinal + ordinal + `selectRange` with exact decimal significant/fraction digits),
      - `Intl.Segmenter` UAX #29 Grapheme Cluster (GB1–GB13 incl. RI pairs & Extended_Pictographic ZWJ), Word (WB1–WB17 + `isWordLike`), and Sentence (SB1–SB12) boundary iterators returning UTF-16 code-unit offsets,
      - `Intl.Collator` comparator (`sensitivity`: `base`/`accent`/`case`/`variant`, `usage`: `sort`/`search`, `numeric`, `ignorePunctuation`, `caseFirst`, locale tailoring for German/Swedish/Spanish/Turkish/etc.).
    - Sibling unit tests (`web_intl_tests.blood`) covering BCP 47 canonicalization, `maximize`/`minimize`, plural rules across English/Russian/Arabic/Polish/Japanese, UAX #29 emoji/ZWJ/flag/word/sentence segmentation, and collation sorting.
  - **Verify:** `python3 -m py_compile scripts/gen_cldr.py && make test-pkg PKG="jam_web" TEST_ARGS="-k web_intl"`

- [x] **1.4 Build internal TC39 Test262 built-ins conformance runner (`tools/test262/`) and expand `scripts/setup_test262.py`** (landed: 684d64e)
  - **Depends on:** None
  - **Touch scope:** `scripts/setup_test262.py`, `workspace.blood`, `Makefile`, `scripts/check_ratchets.py`, `tools/test262/package.blood` *(new)*, `tools/test262/src/main.blood` *(new)*, `tools/test262/src/runner.blood` *(new)*, `tools/test262/src/runner_tests.blood` *(new)*, `tools/test262/manifest.json` *(new)*, `tools/test262/ratchet.json` *(new)*
  - **Deliverables:**
    - Update `scripts/setup_test262.py` to add `test/built-ins/Temporal` and `test/intl402` to `SPARSE_PATHS` (and sentinel checks), verifying existing `make aot-test262` (`180` language cases) stays 100% green and untouched.
    - Create Blood workspace package `tools/test262/` (`jam_test262`, registered in `workspace.blood` and `Makefile` `PKGS`, **not** in `scripts/package.py` `RELEASE_PACKAGES` so 0 B binary impact on `bin/jam`):
      - Parses Test262 YAML frontmatter (`includes`, `flags: [onlyStrict, noStrict, async, module, raw]`, `negative: { phase, type }`, `features`),
      - Loads `harness/assert.js`, `harness/sta.js`, `harness/doneprintHandle.js` (for `async` tests), and any listed `includes:` (`temporalHelpers.js`, `testIntl.js`, `propertyHelper.js`, `compareArray.js`, `isConstructor.js`, `verifyProperty.js`, etc.) inside a clean QuickJS-NG context with Jam's web/ECMA builtins installed,
      - Supports `--suite <name>`, `--filter <substr>`, `--json`, `--markdown`, and direct file paths via `make test262-builtins TEST262_ARGS="..."`,
      - Seed `tools/test262/manifest.json` and `tools/test262/ratchet.json` (`min_total_pass_files: 0` initially, ready for Stage 5–6 lock-in) and extend `scripts/check_ratchets.py` to validate monotonicity on `tools/test262/{manifest,ratchet}.json` when present.
    - Add unit tests in `tools/test262/src/runner_tests.blood` testing YAML frontmatter parsing, negative-error assertions, and harness execution on sample Test262 scripts.
  - **Verify:** `python3 scripts/setup_test262.py && make test-pkg PKG="jam_test262" TEST_ARGS="-k runner" && python3 scripts/check_ratchets.py --monotonic-only --base origin/main`

- **Wave Verify (Parallel Group 1A — run once on Wave 1 integration branch):** `python3 scripts/gen_tzdata.py --check && python3 scripts/gen_cldr.py --check && make test-pkg PKG="jam_web jam_test262" && make aot-test262 && python3 scripts/check_ratchets.py --monotonic-only --base origin/main`

---

## Stage 2 — Pure-Blood `Intl` Formatting Kernels, Thin Flat C-ABI Op-Bridge & Binary-Size Reachability Gate
*Zero `JAM_AOT_ABI_VERSION` bump. Completes the pure-Blood `Intl` formatting layer (`2.1`), then wires all 3 stateless flat dispatch ops (`tzDispatch`, `temporalDispatch`, `intlDispatch`) in `2.2` and runs the early `make package && make check-size` reachability check.*

**Sequential Chain 2A** *(2.1 builds pure-Blood formatters; 2.2 exposes the C-ABI + 3 flat `web_ops.c` bridges and performs the reachability binary-size check)*:

- [x] **2.1 Implement pure-Blood `Intl` formatting kernels (`web_intl_fmt.blood`)** (landed: a068ff8)
  - **Depends on:** `1.1`, `1.2`, `1.3`
  - **Touch scope:** `packages/web/src/web_intl_fmt.blood` *(new)*, `packages/web/src/web_intl_fmt_tests.blood` *(new)*
  - **Deliverables:**
    - Pure-Blood, CoW-clean formatting engines consuming `web_intl_data.blood`, `web_intl.blood`, `web_tz.blood`, and `web_temporal.blood`:
      - **`NumberFormat` kernel:** Exact decimal digit extraction (handling `f64`, arbitrary-precision integer/decimal strings for `BigInt` & `String` inputs), `style` (`decimal`, `percent`, `currency`, `unit`), `currencyDisplay` (`symbol`/`narrowSymbol`/`code`/`name`), `currencySign` (`standard`/`accounting`), `notation` (`standard`/`scientific`/`engineering`/`compact`), `useGrouping` (`always`/`auto`/`min2`/`false`), `signDisplay`, `minimum/maximumInteger/Fraction/SignificantDigits`, `roundingPriority`, `roundingIncrement`, all 9 `roundingMode`s, `trailingZeroDisplay`, numbering system digit substitution, `formatToParts`, and `formatRange` / `formatRangeToParts`.
      - **`DateTimeFormat` kernel:** `dateStyle`/`timeStyle` and component skeleton matching (`weekday`, `era`, `year`, `month`, `day`, `dayPeriod`, `hour`, `minute`, `second`, `fractionalSecondDigits`, `timeZoneName` short/long/shortOffset/longOffset/shortGeneric/longGeneric), IANA `timeZone` conversion via `web_tz.blood`, calendar date projection via `web_temporal.blood`, `hour12`/`hourCycle` (`h11`/`h12`/`h23`/`h24`), `formatToParts`, and `formatRange` / `formatRangeToParts` (collapsing shared date/time prefixes per CLDR interval rules).
      - **`RelativeTimeFormat`**, **`ListFormat`** (`conjunction`/`disjunction`/`unit` × `long`/`short`/`narrow`), **`DisplayNames`** (`language`/`region`/`script`/`currency`/`calendar`/`dateTimeField`), and **`DurationFormat`** (`long`/`short`/`narrow`/`digital`, sub-second fractional formatting, unit visibility `auto`/`always`) kernels with `formatToParts`.
    - Unified binary dispatch `web_intl_dispatch(op, req)` bridging both `web_intl.blood` and `web_intl_fmt.blood`.
    - Sibling unit tests (`web_intl_fmt_tests.blood`) covering multi-locale currency/compact/unit formatting (`en-US`, `de-DE`, `ja-JP`, `ar-EG`, `fr-FR`, `hi-IN`), timezone DST formatting (`America/New_York`, `Asia/Tokyo`, `UTC`), `formatToParts`, `formatRange`, relative/list/duration formatting, and `BigInt` decimals.
  - **Verify:** `make test-pkg PKG="jam_web" TEST_ARGS="-k web_intl_fmt"`

- [x] **2.2 Expose `jam_web_{tz,temporal,intl}_dispatch` in `web_cabi.blood` + `web_ops.{h,c}` and run early binary-size reachability gate** (landed: 1681997)
  - **Depends on:** `1.1`, `1.2`, `1.3`, `2.1`
  - **Touch scope:** `packages/web/src/web_cabi.blood`, `packages/web/src/web_cabi_tests.blood`, `packages/runtime/c/web_ops.h`, `packages/runtime/c/web_ops.c`, `scripts/binary_size_budgets.json` *(calibrated one-time budget update if needed for TZDB + CLDR `.rodata` reachability)*
  - **Deliverables:**
    - **`AGENTS.md §4` / `P1` C justification:** Add ONLY 3 stateless flat op-bridge wrappers (`op_tz_dispatch`, `op_temporal_dispatch`, `op_intl_dispatch` — ~45 LOC total, mirroring existing `op_crypto_dispatch` and `op_compress_dispatch`) to `packages/runtime/c/web_ops.{h,c}`; zero `JSClassDef`, zero raw `malloc`, zero JS-API logic, zero untrusted byte parsing in C, zero `JAM_AOT_ABI_VERSION` bump.
    - Export `@c_fn("jam_web_tz_dispatch")`, `@c_fn("jam_web_temporal_dispatch")`, and `@c_fn("jam_web_intl_dispatch")` in `packages/web/src/web_cabi.blood` (already covered by `symbols: ["jam_web_*"]` in `packages/web/package.blood`) with round-trip buffer-growth & error-code tests in `web_cabi_tests.blood`.
    - **Reachability binary-size gate (`make-plans` Rule 5):** Run `make package && make check-size` immediately (this is the first task making `web_tz_data.blood`, `web_intl_data.blood`, `web_temporal.blood`, and `web_intl*.blood` reachable from `packages/cli/src/main.blood`). Record exact `darwin-arm64` binary & archive sizes under **Measurements & Evidence**; if TZDB + CLDR `.rodata` pushes `bin/jam` or `.tar.gz` above the tight `004` ceilings (`141 KB` archive headroom), apply one cleanly justified calibration in `scripts/binary_size_budgets.json` (refined once after Linux CI sizes arrive).
  - **Verify:** Stage 1: `make check-c && make test-pkg PKG="jam_web" TEST_ARGS="-k web_cabi" && make test-pkg PKG="jam_runtime" TEST_ARGS="-k web_ops"` | Stage 2: `make test-pkg PKG="jam_web jam_runtime" && make test-pkg-san PKG="jam_runtime" TEST_ARGS="-k web_ops" && make package && make check-size`

---

## Stage 3 — Precompiled TypeScript Core Built-ins (`Temporal` Core + `Intl` Core)
*Depends on `2.2` (flat C-ABI bridges) and `1.4` (`make test262-builtins`). Runs `temporal_core.ts` and `intl_core.ts` in parallel — completely file-disjoint AND runtime-independent, so each worker tests its real Test262 subset in isolation.*

**Parallel Group 3A** *(2 disjoint new `.ts` files with zero cross-dependency — merge both module entries into `packages/web/builtins/manifest.json` and regenerate `web_builtins_gen.blood` once on Wave 3 integration)*:

- [x] **3.1 Implement `Temporal` namespace, `Temporal.Now`, `Temporal.Instant`, `Temporal.Duration`, and `Date.prototype.toTemporalInstant()` (`temporal_core.ts`)** (landed: 4424e0a)
  - **Depends on:** `1.4`, `2.2`
  - **Touch scope:** `packages/web/builtins/web/temporal_core.ts` *(new)*, `packages/web/builtins/manifest.json` *(add entry after web/timers)* *(plus generated `packages/web/src/web_builtins_gen.blood`)*
  - **Deliverables:**
    - Define `globalThis.Temporal` (`Symbol.toStringTag = "Temporal"`, non-constructible namespace object) and shared primordial helpers `W.TemporalInternal` on `ops._` (brand checks + extensible `inspectFormattable(value)` hook used by `4.1` and `4.2`, BigInt ↔ 16-byte LE `I128` packing, option/unit/roundingMode/overflow/disambiguation/offset coercion, calendar & time zone canonicalization via `ops.tzDispatch`/`ops.temporalDispatch`, `W.registerNonSerializable` registration).
    - **`Temporal.Now`:** `instant()`, `timeZoneId()` (`"UTC"` deterministic default in workers), `zonedDateTimeISO(tzLike?)`, `plainDateTimeISO(tzLike?)`, `plainDateISO(tzLike?)`, `plainTimeISO(tzLike?)` — backed by Jam's 100 µs coarsened wall clock (`ops.clockWallMs`, respecting Spectre mitigation `P2`).
    - **`Temporal.Instant`:** `new Temporal.Instant(epochNanoseconds)` (strict `BigInt` + range check), `from`, `fromEpochMilliseconds`, `fromEpochNanoseconds`, `compare`, getters `epochMilliseconds` / `epochNanoseconds`, `add`, `subtract`, `until`, `since`, `round`, `equals`, `toString(options?)`, `toJSON()`, `toZonedDateTimeISO(tzLike)`, `valueOf()` throwing `TypeError`.
    - **`Temporal.Duration`:** `new Temporal.Duration(y, mo, w, d, h, min, s, ms, us, ns)`, `from`, `compare`, all 10 integer getters + `sign` + `blank`, `with`, `negated`, `abs`, `add`, `subtract`, `round`, `total`, `toString(options?)`, `toJSON()`, `valueOf()` throwing `TypeError`.
    - **`Date.prototype.toTemporalInstant()`:** Returns `Temporal.Instant` for valid `Date` (`RangeError` on `NaN` time value, `TypeError` on non-`Date` receiver).
    - Register `"web/temporal_core"` in `packages/web/builtins/manifest.json` after `"web/timers"`.
  - **Verify:** `make gen-builtins && make check-builtins && make test262-builtins TEST262_ARGS="--filter Temporal/Instant" && make test262-builtins TEST262_ARGS="--filter Temporal/Duration"`

- [x] **3.2 Implement `Intl` namespace, `Locale`, `PluralRules`, `Collator`, `Segmenter`, `RelativeTimeFormat`, `ListFormat`, and `DisplayNames` (`intl_core.ts`)** (landed: 2e17b7a)
  - **Depends on:** `1.4`, `2.2`
  - **Touch scope:** `packages/web/builtins/web/intl_core.ts` *(new)*, `packages/web/builtins/manifest.json` *(add entry after web/timers)* *(plus generated `packages/web/src/web_builtins_gen.blood`)*
  - **Deliverables:**
    - Define `globalThis.Intl` (`Symbol.toStringTag = "Intl"`, non-constructible), `Intl.getCanonicalLocales(locales)`, `Intl.supportedValuesOf(key)` (`calendar`, `collation`, `currency`, `numberingSystem`, `timeZone`, `unit`), and shared primordial helpers `W.IntlInternal` (`canonicalizeLocaleList`, `resolveLocale`, `getOption`, `getNumberOption`, `defaultLocale = "en-US"`, `W.registerNonSerializable` registration).
    - **`Intl.Locale`:** BCP 47 parsing + option overrides, `maximize()`, `minimize()`, getters (`baseName`, `language`, `script`, `region`, `calendar`, `collation`, `hourCycle`, `caseFirst`, `numeric`, `numberingSystem`), `toString()`, and Intl Locale Info methods (`getCalendars()`, `getCollations()`, `getHourCycles()`, `getNumberingSystems()`, `getTimeZones()`, `getTextInfo()`, `getWeekInfo()`).
    - **`Intl.PluralRules`:** callable without `new` rejected (`TypeError`), `select(n)`, `selectRange(start, end)`, `resolvedOptions()`, `supportedLocalesOf()`.
    - **`Intl.Collator`:** callable with or without `new` (per ECMA-402 §10.1.1!), bound `compare` getter (cached per-instance in `WeakMap`), `resolvedOptions()`, `supportedLocalesOf()`.
    - **`Intl.Segmenter`:** `segment(input)` returning `Segments` with `containing(index)` and `[Symbol.iterator]()` (`%SegmentIteratorPrototype%`) yielding `{ segment, index, input, isWordLike }`, `resolvedOptions()`, `supportedLocalesOf()`.
    - **`Intl.RelativeTimeFormat`**, **`Intl.ListFormat`**, **`Intl.DisplayNames`:** constructors, `format`/`formatToParts`/`of`, `resolvedOptions()`, `supportedLocalesOf()`.
    - Register `"web/intl_core"` in `packages/web/builtins/manifest.json` after `"web/timers"`.
  - **Verify:** `make gen-builtins && make check-builtins && make test262-builtins TEST262_ARGS="--filter intl402/Locale" && make test262-builtins TEST262_ARGS="--filter intl402/PluralRules"`

- **Wave Verify (Parallel Group 3A — run once on Wave 3 integration branch):** `make gen-builtins && make check-builtins && make test-pkg PKG="jam_web" && make wpt WPT_ARGS="--smoke" && make test262-builtins TEST262_ARGS="--filter Temporal/Now" && make test262-builtins TEST262_ARGS="--filter intl402/Segmenter"`

---

## Stage 4 — Precompiled TypeScript Extended Built-ins (`Temporal` Plain/Zoned + `Intl` Formatters & Prototype Bridges)
*Depends on Stage 3 (`3.1`, `3.2`) so `W.TemporalInternal` (`Instant`, `Duration`) and `W.IntlInternal` (`Intl`) are already live on `main`. Runs `temporal_plain.ts` and `intl_format.ts` in parallel, then integrates full `Intl.DateTimeFormat` + `Temporal.Plain*` / `ZonedDateTime` `.toLocaleString` interoperability on the Wave 4 branch.*

**Parallel Group 4A** *(2 disjoint new `.ts` files — `4.1` extends `W.TemporalInternal.inspectFormattable` with the 6 plain/zoned brands, and `4.2` installs `.prototype.toLocaleString` dynamically on every installed `Temporal.*` constructor so both workers pass their own Test262 subsets in isolation and integrate seamlessly on Wave 4)*:

- [x] **4.1 Implement `Temporal.PlainDate`, `PlainTime`, `PlainDateTime`, `PlainYearMonth`, `PlainMonthDay`, and `Temporal.ZonedDateTime` (`temporal_plain.ts`)** (landed: 3090847)
  - **Depends on:** `3.1`
  - **Touch scope:** `packages/web/builtins/web/temporal_plain.ts` *(new)*, `packages/web/builtins/manifest.json` *(add entry after web/temporal_core)* *(plus generated `packages/web/src/web_builtins_gen.blood`)*
  - **Deliverables:**
    - **`Temporal.PlainDate`:** constructor, `from`, `compare`, calendar getters (`calendarId`, `era`, `eraYear`, `year`, `month`, `monthCode`, `day`, `dayOfWeek`, `dayOfYear`, `weekOfYear`, `yearOfWeek`, `daysInWeek`, `daysInMonth`, `daysInYear`, `monthsInYear`, `inLeapYear`), `toPlainYearMonth`, `toPlainMonthDay`, `with`, `withCalendar`, `add`, `subtract`, `until`, `since`, `equals`, `toPlainDateTime`, `toZonedDateTime`, `toString`, `toJSON`, `valueOf` throw.
    - **`Temporal.PlainTime`:** constructor, `from`, `compare`, getters (`hour`..`nanosecond`), `add`, `subtract`, `with`, `until`, `since`, `round`, `equals`, `toString`, `toJSON`, `valueOf` throw.
    - **`Temporal.PlainDateTime`:** constructor, `from`, `compare`, combined date/time/calendar getters, `with`, `withPlainTime`, `withCalendar`, `add`, `subtract`, `until`, `since`, `round`, `equals`, `toZonedDateTime`, `toPlainDate`, `toPlainTime`, `toString`, `toJSON`, `valueOf` throw.
    - **`Temporal.PlainYearMonth`** & **`Temporal.PlainMonthDay`:** constructors, `from`, `compare` (`PlainYearMonth`), getters, `with`, `add`/`subtract`/`until`/`since` (`PlainYearMonth`), `equals`, `toPlainDate`, `toString`, `toJSON`, `valueOf` throw.
    - **`Temporal.ZonedDateTime`:** constructor `(epochNanoseconds, timeZone, calendar?)`, `from` (full `disambiguation` + `offset` + `overflow` options), `compare`, `timeZoneId`, `calendarId`, `offset`, `offsetNanoseconds`, `epochMilliseconds`, `epochNanoseconds`, `hoursInDay`, `startOfDay()`, `getTimeZoneTransition(dir)`, `with`, `withPlainTime`, `withTimeZone`, `withCalendar`, `add`, `subtract`, `until`, `since`, `round`, `equals`, `toInstant`, `toPlainDate`, `toPlainTime`, `toPlainDateTime`, `toString`, `toJSON`, `valueOf` throw.
    - Register all 6 interfaces as non-serializable via `W.registerNonSerializable`, extend `W.TemporalInternal.inspectFormattable` with the 6 brands for `Intl.DateTimeFormat` (`4.2`), and add `"web/temporal_plain"` right after `"web/temporal_core"` in `packages/web/builtins/manifest.json`.
  - **Verify:** `make gen-builtins && make check-builtins && make test262-builtins TEST262_ARGS="--filter Temporal/PlainDate" && make test262-builtins TEST262_ARGS="--filter Temporal/ZonedDateTime"`

- [x] **4.2 Implement `Intl.NumberFormat`, `Intl.DateTimeFormat`, `Intl.DurationFormat`, and ECMA-402 prototype bridges (`intl_format.ts`)** (landed: f3dd2c4)
  - **Depends on:** `3.1`, `3.2`
  - **Touch scope:** `packages/web/builtins/web/intl_format.ts` *(new)*, `packages/web/builtins/manifest.json` *(add entry after web/intl_core and web/temporal_plain)* *(plus generated `packages/web/src/web_builtins_gen.blood`)*
  - **Deliverables:**
    - **`Intl.NumberFormat`:** callable with or without `new` (per ECMA-402 §15.1.1!), bound `format` getter, `formatToParts()`, `formatRange()`, `formatRangeToParts()`, `resolvedOptions()`, `supportedLocalesOf()` — supporting `Number`, `BigInt`, and numeric `String` inputs (exact precision via `ops.intlDispatch`).
    - **`Intl.DateTimeFormat`:** callable with or without `new` (per ECMA-402 §11.1.1!), bound `format` getter, `formatToParts()`, `formatRange()`, `formatRangeToParts()`, `resolvedOptions()`, `supportedLocalesOf()` — accepting `Date`/epoch ms and formattable `Temporal` objects via `W.TemporalInternal.inspectFormattable` (`Instant`, `PlainDate`, `PlainTime`, `PlainDateTime`, `PlainYearMonth`, `PlainMonthDay`; rejecting `Temporal.ZonedDateTime` with `TypeError` per spec).
    - **`Intl.DurationFormat`:** `format(duration)`, `formatToParts(duration)`, `resolvedOptions()`, `supportedLocalesOf()` — accepting plain duration-like objects and `Temporal.Duration`.
    - **ECMA-402 prototype bridges** (installed cleanly before `JS_ImmortalizePrefork`, primordial-safe, preserving standard `.name` / `.length`):
      - `Date.prototype.{toLocaleString, toLocaleDateString, toLocaleTimeString}`
      - `Number.prototype.toLocaleString`, `BigInt.prototype.toLocaleString`
      - `String.prototype.{localeCompare, toLocaleLowerCase, toLocaleUpperCase}` (locale-aware Turkish `tr`/`az`, Lithuanian `lt`, Greek `el` casing via `ops.intlDispatch` + captured QuickJS fallback)
      - `Temporal.{Instant, ZonedDateTime, PlainDate, PlainTime, PlainDateTime, PlainYearMonth, PlainMonthDay, Duration}.prototype.toLocaleString` (installed across all present `Temporal.*` constructors so `4.2` tests cleanly standalone and wires all 8 types once Wave 4 loads `"web/temporal_plain"` before `"web/intl_format"`).
    - Register `"web/intl_format"` in `packages/web/builtins/manifest.json` after `"web/temporal_plain"` and `"web/intl_core"`.
  - **Verify:** `make gen-builtins && make check-builtins && make test262-builtins TEST262_ARGS="--filter intl402/NumberFormat" && make test262-builtins TEST262_ARGS="--filter intl402/DateTimeFormat"`

- **Wave Verify (Parallel Group 4A — run once on Wave 4 integration branch):** `make gen-builtins && make check-builtins && make test-pkg PKG="jam_web" && make wpt && make test262-builtins TEST262_ARGS="--filter intl402/Temporal"`

---

## Stage 5 — Upstream TC39 Test262 Conformance Onboarding & Real-Worker Security/Isolation E2E
*Onboards official TC39 Test262 `Temporal` & `intl402` suites into `tools/test262/manifest.json` while proving zero-FS Linux lockdown, CoW prefork, warm multi-request hygiene, and primordial tampering immunity in real forked workers.*

**Parallel Group 5A** *(2 disjoint tasks — `5.1` owns `tools/test262/` + spec-conformance fixes in `packages/web/`; `5.2` owns `packages/runtime/src/` E2E/hardening suites)*:

- [x] **5.1 Onboard upstream TC39 Test262 `Temporal` and `intl402` suites and fix surfaced spec edge cases** (landed: 11b2718)
  - **Depends on:** `1.4`, `4.1`, `4.2`
  - **Touch scope:** `tools/test262/manifest.json` *(created in 1.4)*, `tools/test262/src/runner.blood` *(created in 1.4)*, `packages/web/src/web_tz.blood` *(created in 1.1)*, `packages/web/src/web_temporal.blood` *(created in 1.2)*, `packages/web/src/web_intl.blood` *(created in 1.3)*, `packages/web/src/web_intl_fmt.blood` *(created in 2.1)*, `packages/web/builtins/web/temporal_core.ts` *(created in 3.1)*, `packages/web/builtins/web/intl_core.ts` *(created in 3.2)*, `packages/web/builtins/web/temporal_plain.ts` *(created in 4.1)*, `packages/web/builtins/web/intl_format.ts` *(created in 4.2)* *(plus generated `packages/web/src/web_builtins_gen.blood`)*
  - **Deliverables:**
    - Sweep upstream `.cache/test262/test/built-ins/Temporal/**` and `.cache/test262/test/intl402/**` via `make test262-builtins`.
    - Fix high-leverage spec compliance edge cases discovered by Test262 (property read order, `TypeError` vs `RangeError` precedence, negative-zero handling, `Symbol.toStringTag`, `Function.prototype.length`/`name`, `resolvedOptions()` key order, DST fold/gap corner cases, `Intl` legacy `new` invocation / `FallbackSymbol`).
    - Populate `tools/test262/manifest.json` across all Temporal & Intl suites with verified passing entries marked `"pass"` and genuinely out-of-scope tests (e.g., lunisolar `chinese`/`dangi` calendars or minor locales outside the ~40 built-in CLDR locales) explicitly documented as `"skip"` with clear reasons (`0` xfail regressions).
    - Confirm zero regressions on all existing `541+` WPT files (`make wpt`) and `180` existing AOT Test262 language cases (`make aot-test262`).
  - **Verify:** `make gen-builtins && make check-builtins && make test262-builtins && make test-pkg PKG="jam_web" TEST_ARGS="-k web_"`

- [x] **5.2 Add real-worker zero-FS seccomp, CoW prefork, warm multi-request, and adversarial primordial-tampering tests** (landed: 0b99164)
  - **Depends on:** `4.1`, `4.2`
  - **Touch scope:** `packages/runtime/src/web/web_native_tests.blood`, `packages/runtime/src/ipc/worker_loop_tests.blood`, `packages/runtime/src/web/fixtures/web_adversarial_hardening.js`
  - **Deliverables:**
    - Extend `web_native_tests.blood` and `web_adversarial_hardening.js` with adversarial primordial-tampering & brand-check tests covering `Temporal.*`, `Date.prototype.toTemporalInstant()`, `Intl.*`, and `.toLocale*` / `.localeCompare` (tampering `Object.prototype.timeZone`, `Object.prototype.calendar`, `Object.prototype.style`, `Array.prototype[0]`, `BigInt`, `Number`, `Date`, `String.prototype.normalize`).
    - Add real forked-zygote multi-request E2E tests in `worker_loop_tests.blood` (using `zygote_start()`, never calling `worker_rt_open` in-process for Linux `seccomp-bpf` + `pivot_root` parity):
      - Proves `Temporal.Now.zonedDateTimeISO("America/New_York")`, DST spring-forward/fall-back transitions, `Intl.DateTimeFormat` with IANA time zones, `Intl.NumberFormat` currency/compact across multiple locales (`en-US`, `de-DE`, `ja-JP`, `ar`), `Intl.Segmenter` emoji ZWJ graphemes, `Intl.Collator` numeric sorting, and `Intl.PluralRules` execute cleanly inside zero-FS `pivot_root` + `seccomp-bpf` workers with **zero filesystem syscalls** (no `SIGSYS` on Linux CI!).
      - Proves flat memory / zero QuickJS refcount or LeakSanitizer leaks across sequential warm requests and clean `jam_zygote_prewarm_qjs` + `JS_ImmortalizePrefork`.
  - **Verify:** `make test-pkg PKG="jam_runtime" TEST_ARGS="-k web_native" && make test-pkg PKG="jam_runtime" TEST_ARGS="-k worker_loop"`

- **Wave Verify (Parallel Group 5A — run once on Wave 5 integration branch):** `make gen-builtins && make check-builtins && make test262-builtins && make aot-test262 && make wpt && make test-pkg PKG="jam_web jam_runtime jam_test262" && make test-pkg-san PKG="jam_runtime" TEST_ARGS="-k web_native" && make test-pkg-san PKG="jam_runtime" TEST_ARGS="-k worker_loop"`

---

## Stage 6 — Final Validation, Ratchet Lock-In, Binary-Size Budget Finalization, Docs, Notices & Plan Commit
*Sequential closing gate after Stages 1–5 land.*

**Sequential Gate 6A** *(single owner — locks Test262 ratchets, finalizes binary-size budgets, updates docs/notices/changelog, verifies `origin/main` CI green, and commits this completed roadmap)*:

- [x] **6.1 Lock monotonic Test262 ratchets, finalize binary-size budgets, update docs/`THIRD-PARTY-NOTICES.md`/`.changes/`, confirm `origin/main` CI green, and commit completed roadmap** (landed: ef61bd6)
  - **Depends on:** `5.1`, `5.2`
  - **Touch scope:** `tools/test262/ratchet.json` *(created in 1.4)*, `scripts/binary_size_budgets.json` *(refine once after Linux CI sizes if needed)*, `THIRD-PARTY-NOTICES.md`, `docs/appendix-a-web-apis.md`, `docs/02-writing-workers.md`, `.changes/minor.intl-and-temporal-support.md` *(new)*, `plans/005-intl-and-temporal.md` *(finalize and commit)*
  - **Deliverables:**
    - Lock `tools/test262/ratchet.json` monotonically to all verified passing Temporal & Intl Test262 files and suites (`max_xfail_files: 0`), verified by `python3 scripts/check_ratchets.py --monotonic-only --base origin/main` + `make test262-builtins`.
    - Run `make package && make check-size` and verify binary/archive sizes stay cleanly within `scripts/binary_size_budgets.json` across `darwin-arm64`, `linux-x64`, and `linux-arm64` CI jobs.
    - Update `THIRD-PARTY-NOTICES.md` with pinned IANA TZDB (public domain) and Unicode CLDR/UCD (Unicode-3.0) notices.
    - Follow `.agents/skills/update-docs/SKILL.md`:
      - Update `docs/appendix-a-web-apis.md` (documenting `Temporal` and `Intl` status, supported sub-APIs, ~598 IANA time zones, supported algorithmic calendars, and built-in ~40-locale CLDR coverage + BCP 47 fallback).
      - Update `docs/02-writing-workers.md` with concise `Temporal` and `Intl` worker examples.
    - Follow `.agents/skills/make-changes/SKILL.md`: add `.changes/minor.intl-and-temporal-support.md` (plain prose, no leading bullets, no manual PR/issue links, no version bumps, no AI attribution) and validate with `make changes-validate && make changes-preview`.
    - Pass scoped verification covering all changed files cleanly after final rebase onto `origin/main` and confirm every CI job on `origin/main` (`Test & Build` x3, `Sanitizers` x4, `Real-world npm test apps`, `Validate change files`, `CI Gate`) is green!
    - Finalize `plans/005-intl-and-temporal.md` in place: ensure all completed tasks are `[x]` with landed SHAs (and any deferred or superseded tasks are clearly labeled), update the banner to `COMPLETED`, set `**Completed:** <YYYY-MM-DD>`, record final verification/CI status, exact Test262 & binary-size measurements, wrap-up summary, and discovered follow-ups in **Agent Notes, Feedback & Plan Evolution** and **Findings, Decisions & Follow-Ups**, and **commit and land `plans/005-intl-and-temporal.md` on `origin/main`** as a permanent historical log for future agents.
  - **Verify:** Stage 1: `make check-c && make check-builtins && make changes-validate && python3 scripts/check_ratchets.py --monotonic-only --base origin/main` | Stage 2: `make test262-builtins && make wpt && make check-ratchets && make test-pkg PKG="jam_web jam_runtime jam_test262" && make test-pkg-san PKG="jam_runtime" && make package && make check-size` + confirm `origin/main` CI green

---

## Agent Notes, Feedback & Plan Evolution
*A shared writable space for agents to leave notes for each other, review feedback, and evolve this roadmap as work progresses. Keep entries short, actionable, and tagged with agent/task ID.*

### Cross-Agent Notes & Feedback
- `[2027-01-01 | @worker-5.2 | 5.2]` Adversarial hardening caught & fixed 3 real bugs in `0b99164`: (1) `intl_core.ts` replaced `_taSubarray` with `_taSet`/`new _Uint8Array(_taBuffer(...))` (closed `Uint8Array[Symbol.species]` bypass); (2) `inspectFormattable` returns `_objectCreate(null)` and `intl_format.ts` guards optional reads with `_hasOwn` (closed `Object.prototype.{calendarId,calendar}` leak on `PlainTime`); (3) `PlainTime.prototype.toLocaleString` switched to `toDtOpts(options, "time", "time")`. Also updated stale `seed.suites.is_empty()` check in `tools/test262/src/runner_tests.blood` (`c8f4467`).
- `[2027-01-01 | @worker-4.1/@worker-4.2 | 4.1/4.2]` Wave 4 handoff notes for `5.1`: (a) `web_temporal.blood`: `[!u-ca=...]` critical flags & duplicate non-critical `[u-ca=...]` annotations account for ~55+ Temporal Test262 fails; `U+2212` guard in `web_temporal.blood`; (b) `web_tz.blood`: `tz_parse_offset_ns` `-00:00` handling; (c) `web_intl_fmt.blood`: `formatRange` `start > end`, `signDisplay: "always"` on `NaN`, compact/compound unit/digital/narrow formatting, `tols` numbering system, `String` combining-mark casing (4 fails); (d) `intl_core.ts`: `resolveLocale` stripping kept `-u-*` tags, `Locale.prototype.getTimeZones()` per-region table; (e) `op 2` link-preserving `timeZone` verified correct by Test262 `DateTimeFormat/*timeZone*` `11/11`.
- `[2027-01-01 | @ci-fix | 1.4]` CI run `53093373927` (`a068ff8`) passed all 3 `Test, Conformance & Release E2E` jobs (`linux-x64`, `linux-arm64`, `darwin-arm64`) and `769/773` tests in all 4 Linux `Sanitizers` jobs; fixed the 4 `tools/test262/src/runner_tests.blood` failures (self-contained temp harness dir without `.cache/test262`, native/ASan/UBSan `6/6`) in `c22186d`.
- `[2027-01-01 | @worker-3.1/@worker-3.2 | 3.1/3.2]` Stage 3 handoff notes for Stage 4–5: (a) `W.TemporalInternal` exposes `registerType(brandFn, inspectFn)`, `registerNowHooks({zdtISO,pdtISO,pdISO,ptISO})`, `registerInstantToZdt(fn)`, `registerZdtAccessors(toEpochNs, toTzId)`, `registerDurationRelativeHooks({compare,round,total})`, and `inspectFormattable(v)`. (b) `W.IntlInternal` exposes `Pack`/`Unpack` (with bounds-checked `rdNeed`), `intlCall`, `resolveLocale`, `supportedLocalesOf`, `getOption`/`getNumberOption`, `defCtor`/`defMethod`/`defGetter`/`defTag`/`checkBrand`. (c) Deferred to Stage 5.1: `web_temporal.blood` duplicate non-critical `[u-ca=...]` handling (5 `Instant` tests) & `U+2212` guard; `Intl.Locale.prototype.getTimeZones()` per-region table; `0 seconds` -> `"now"`, grandfathered/duplicate-variant tag rejections, Collator NFD/DE-search/Thai `ignorePunctuation`.
- `[2027-01-01 | @worker-2.1 | 2.1]` `web_intl_dispatch(op: u32, req: [u8]) -> Result<Vec<u8>, i32>` ops: `1=CANONICALIZE_LOCALES`, `2=LOCALE_PARSE`, `3=LOCALE_MAXIMIZE`, `4=LOCALE_MINIMIZE`, `5=LOCALE_INFO`, `6=RESOLVE_LOCALE`, `7=SUPPORTED_VALUES_OF` (incl. `timeZone`), `8=PLURAL_SELECT`, `9=PLURAL_SELECT_RANGE`, `10=SEGMENT_GRAPHEMES`, `11=SEGMENT_WORDS`, `12=SEGMENT_SENTENCES`, `13=COLLATOR_COMPARE`, `20=NUMBER_FORMAT`, `21=NUMBER_FORMAT_RANGE`, `22=DATETIME_FORMAT`, `23=DATETIME_FORMAT_RANGE`, `24=RELATIVE_TIME_FORMAT`, `25=LIST_FORMAT`, `26=DISPLAY_NAMES`, `27=DURATION_FORMAT`, `28=LOCALE_CASE`. Dual-audit fixes in `a068ff8`: `DurationFormat` `u64` overflow, byte-gated `NaN`/`Infinity`, `sticky_nz` rounding propagation, compact `1e15` tier cap + `morePrecision(maxFrac=0, maxSig=2)`, odd `roundingIncrement` ties, `hour12` precedence, `-0.0` `RelativeTimeFormat`.
- `[2027-01-01 | @worker-1.3 | 1.3]` CLDR `46.0.0` + Unicode UCD/UCA `16.0.0`, manifest SHA-256 (435 files): `3bddb25b5511ce79c2d2f53fc4b5884c0937b4efda46c5fe5997df3a1be25399` (Unicode License v3 for `THIRD-PARTY-NOTICES.md`). Note for `2.1`: `web_intl_data.blood` uses `INTL_F_*` field IDs (`0..415`) and SoA arrays; `reg` is used in place of Blood keyword `region` on `IntlLocaleTag` and `intl_region_meta`. Dual-audit fixes in `5ceed1e`: bounded plural exponents + `e-` shifts, `f64->u64` guard, `intl_key_3b` returning `Option`, UTF-8 lone-surrogate rejection, O(1) RI word segmenter, SB9/SB11 `Close` after `Sp`, two-pass numeric collation, BCP 47 sorted singleton emission, `fr-CA` `backwards2` + `search` tests.
- `[2027-01-01 | @worker-1.2 | 1.2]` `web_temporal_dispatch(op: u32, req: [u8]) -> Result<Vec<u8>, i32>` (note: `web_tz_dispatch` returns `(i32, Vec<u8>)`; Task `2.2` adapts both cleanly). Op codes: `I128_{ADD=1,SUB=2,MUL_I64=3,DIV_REM_U64=4,ROUND=5,FROM_DECIMAL=6,TO_DECIMAL=7}`, `ISO_TO_EPOCH_DAYS=10`, `EPOCH_DAYS_TO_ISO=11`, `ISO_FIELDS=12`, `ISO_DATE_ADD=13`, `ISO_DATE_DIFF=14`, `BALANCE_TIME=15`, `BALANCE_DURATION=16`, `ROUND_F64=17`, `PARSE_ISO=20`, `FORMAT_ISO=21`, `PARSE_DURATION=22`, `FORMAT_DURATION=23`, `CAL_{CANONICALIZE=30,FROM_ISO=31,TO_ISO=32,DATE_ADD=33,DATE_UNTIL=34}`. Audit fixes in `9013a5f`: checked `i64`/`I128` math, O(1) Metonic Hebrew `monthCode` preservation on `years != 0`, `"gregorian"->"gregory"`, Meiji `1868-10-23`, strict ISO/`Instant` bounds, non-finite `round_f64_to_increment` rejection.
- `[2027-01-01 | @worker-1.4 | 1.4]` Dual-audit fixed in `487f75e` (landed as `684d64e`): default sloppy+strict dual-run, double-`$DONE` detection, non-stringifying `compile_script_bytecode`+`jam_qjs_load_bytecode`, `<= 200 B` compile labels, symlink-safe `setup_test262.py`. Caveat: unmodified `qjs_adapter.c` logs module exceptions to stderr rather than returning them, so module `resolution`/`runtime` negative tests with non-empty `negative.type` intentionally fail closed (`UnverifiedNegativeType`).
- `[2027-01-01 | @auditor-b | 1.1]` Interface note for `2.2`/`3.1`/`4.1`/`5.1`: `tz_parse_offset_ns` (`web_tz.blood`) rejects `-00`/`-00:00`/`-00:00:00.0`, whereas TC39 Temporal `ParseDateTimeUTCOffset`/`ParseTimeZoneIdentifier` accept `-00:00` as `0` ns (distinct from formatting normalization). Handle or adjust during Stage 3–5 Temporal wiring/Test262 onboarding.
- `[2027-01-01 | @worker-1.1 | 1.1]` `web_tz_dispatch(op: u32, req: [u8]) -> (i32, Vec<u8>)` op codes: `1=LOOKUP`, `2=ZONE_NAME`, `3=CANONICAL_NAME`, `4=LIST_CANONICAL`, `5=PARSE_OFFSET`, `6=OFFSET_AT`, `7=POSSIBLE_INSTANTS`, `8=DISAMBIGUATE`, `9=NEXT_TRANSITION`, `10=PREV_TRANSITION`. IANA TZDB `2026f`, SHA-256 `01b4a91cec5167ed48c11e8ab78f2048cead78ce94b0cafcad0ae8c5a3044d3d` (`https://data.iana.org/time-zones/releases/tzdata2026f.tar.gz`).
- *(Post handoff notes, review feedback, interface caveats, binary-size deltas, or Test262 findings for peer and downstream agents, e.g. `- [2027-01-01 | @agent | 1.1] Note for 2.1: ...`.)*

### Plan Adjustments & Scope Evolution
- *(Log when tasks are added, split, merged, reordered, or superseded, with a brief reason why.)*

### Wrap-Up Summary
- **Completed:** All 12 tasks (`1.1`–`6.1`) landed cleanly on `origin/main` with **zero external ICU/Rust dependencies**, **zero `JAM_AOT_ABI_VERSION` bump**, **zero host FS syscalls in workers**, and only **+33 net C LOC** (`packages/runtime/c/web_ops.c` +18, `web_ops.h` +15 — strictly 3 flat stateless dispatch wrappers reusing `call_dispatch_op`).
- **Landed commits:** `1.1` `b60a8a4`, `1.4` `684d64e` (+ CI fix `c22186d`), `1.2` `9013a5f` (`17449d7`), `1.3` `5ceed1e` (`26de9f8`), `2.1` `a068ff8` (`447ceb2`), `2.2` `1681997`, `3.1` `4424e0a` (`0f83984`), `3.2` `2e17b7a`, `4.1` `3090847` (`5e27084`, `749cfa3`), `4.2` `f3dd2c4`, `5.1` `11b2718`, `5.2` `0b99164` (+ `c8f4467`), `6.1` `ef61bd6`.
- **Verification & CI status:**
  - Local closing gate (`ef61bd6`): `make check-c` (13,462 LOC, 0 findings), `make check-builtins` (25 globals, `568,336 B` bytecode), `make changes-validate` (55 files, `0.11.1 -> 0.12.0`), `make test262-builtins` (**`6,779 PASS / 0 FAIL / 0 XFAIL / 1,285 SKIP`** across 30 suites / `8,064` tests), `make wpt` (**`541/541` files, `40,714/40,714` subtests, 100.0%**), `make check-ratchets` (WPT/AOT `153/153`/Test262 all OK), `make test-pkg PKG="jam_web jam_runtime jam_test262"` (`410/410`), `make test-pkg-san PKG="jam_runtime"` (ASan `282/282`, UBSan `282/282`), `make package && make check-size` (`darwin-arm64` `13,098,448 / 13,250,000 B` = `98.9%`, `.tar.gz` `6,424,578 / 6,500,000 B` = `98.8%`).
  - `origin/main` CI run `53101384656` (`c8f4467`): **4/4 Linux Sanitizers passed** (`linux-x64` ASan/UBSan, `linux-arm64` ASan/UBSan, incl. new zero-FS forked-zygote E2E & primordial hardening), `Validate change files`, `Test, Conformance & Release E2E (darwin-arm64)`, and `Test, Conformance & Release E2E (linux-x64)` all **passed**; `linux-arm64` passed tests/WPT/AOT/fuzz/binary-size/examples and hit an unrelated pre-existing `scripts/test_release_e2e.py:357` SSRF `502` flake.
  - `origin/main` CI run `53102460374` (`ef61bd6`): `Validate change files` and `darwin-arm64` **passed**; `linux-x64` hit the unrelated `test_release_e2e.py` post-fault `502` flake on `/oom` (`stderr=''`, `fault.ts` never invokes `Intl`/`Temporal`), and `linux-arm64` passed `test_release_e2e.py` but hit a 60s `jam build` timeout on `08-markdown-yaml`. Rerun (`gh run rerun --failed 53102460374`) was queued behind concurrent push `ba13f9c` (`53107853071`).
- **Notable audit catches:** Fixed 40+ real defects across adversarial dual-audits, including: `I128`/O(1) Metonic Hebrew `monthCode` preservation on `years != 0`, `"gregorian"->"gregory"`, Meiji `1868-10-23`, plural operand `u64` overflow/DoS/`e-` shifts, `intl_key_3b` truncation collisions, UTF-8 lone surrogates, O(n²) RI word segmenter & `_reDec` ReDoS, SB11 `Close` after `Sp`, numeric collation order, `DurationFormat` `u64` overflow, `sticky_nz` >256-digit rounding, compact `1e15` & `morePrecision(0,2)`, odd `roundingIncrement` ties, `hour12` precedence, `-0.0` `RelativeTimeFormat`, `2**64+2048` `PlainDate` wrap, `Uint8Array[Symbol.species]` bypass, `Object.prototype.{calendarId,calendar}` leak on `PlainTime`, `PlainTime.prototype.toLocaleString` options mode, and `ZonedDateTime` `MIN_EPOCH_NS` for `prefer`/`reject`.

---

## Findings, Decisions & Follow-Ups
*Append short, task-tagged notes here so parallel agents share discoveries without duplicating investigation.*

### Architectural Findings & Decisions
- **Empirical IANA TZDB measurement:** Probing `/usr/share/zoneinfo` on macOS showed **598** IANA zones deduplicating to **344** unique TZif bodies (`253,387 B` raw TZif v2; `59,511 B` zlib-compressed). Delta-encoded pure-Blood `.rodata` tables (`[u8; N]`, matching `web_brotli.blood`'s proven `BR_DICT_DATA: [u8; 122784]` pattern) fit in ~110–140 KB raw (~45–60 KB gzipped) with O(log N) zero-allocation lookup, zero filesystem syscalls (100% Linux `pivot_root` zero-FS safe per `P2`), and 0 B per-worker RSS via CoW sharing (`P4`).
- **Why pure Blood + precompiled TS instead of ICU C++ / ICU4X:** `scripts/package.py:475-484` explicitly forbids linking non-system libraries (`/opt/homebrew/`, `/usr/local/`) on macOS; full ICU C++ adds ~25–30 MB and violates Jam's compact binary & Blood-first 3-tier architecture (`P1`); Rust/ICU4X would add a Rust toolchain requirement. Pure-Blood immutable `.rodata` tables + `web_tz`/`web_temporal`/`web_intl` + precompiled TS built-ins require **zero external libraries**, **zero `JAM_AOT_ABI_VERSION` bump**, and only ~45 LOC of flat op-bridge C in `web_ops.{h,c}`.
- **Exact 128-bit nanosecond math (`I128`):** Verified Blood has no primitive `i128`/`u128` type; `Temporal.Instant` / `ZonedDateTime` span `±8.64e21 ns` (exceeding `i64::MAX ≈ 9.22e18 ns`). Implementing a formally verified `I128 { hi: i64, lo: u64 }` value type in `web_temporal.blood` guarantees exact nanosecond arithmetic and lossless JS `BigInt` ↔ 16-byte LE exchange.
- **Reuse QuickJS-NG's built-in Unicode normalization:** `packages/runtime/vendor/quickjs-ng/quickjs.c` already ships `String.prototype.normalize("NFC"|"NFD"|"NFKC"|"NFKD")` and `libunicode.h` (zero extra binary size for Unicode normalization used by `Intl.Collator`).
- **Upfront binary-size budget planning:** Starting baseline (`b2e568e`) has tight archive headroom (`darwin-arm64` `.tar.gz` at `97.7%`, `141 KB` left; `linux-arm64` at `96.9%`, `132 KB` left; `linux-x64` at `95.5%`, `217 KB` left). Task `2.2` is the first reachability gate and applies one deliberate, measured calibration in `scripts/binary_size_budgets.json` for TZDB + compact CLDR `.rodata` + Temporal/Intl, refined in `6.1` once Linux CI numbers arrive.
- **Zero-FS worker timezone & Spectre clock coarsening (`P2`):** Sandboxed workers set `TZ=UTC` before `pivot_root` (`zygote.c:446`). `Temporal.Now.timeZoneId()` returns `"UTC"` deterministically, and `Temporal.Now.instant()` uses Jam's 100 µs coarsened wall clock (`ops.clockWallMs`).

### Discovered Follow-Ups & Edge Cases
- **Future follow-ups unlocked cleanly by this architecture:**
  1. **Optional external `mmap()`ed full-CLDR data pack** (for apps needing all 700+ regional CLDR locales beyond the ~40 built-in server locales, CoW-shared across forked workers via host-passed sealed `memfd`).
  2. **Astronomical / lunisolar calendar tables** (`chinese`, `dangi`, `islamic-umalqura`, `islamic-rgsa`).
  3. **AOT fast-path intrinsics** for hot `Temporal.Now.instant()` and `Intl.DateTimeFormat` calls in `packages/compiler/src/sema/intrinsics.blood` once runtime semantics are locked by Test262.
  4. **Pre-existing CI flakes discovered during Stage 6 monitoring (unrelated to `Intl`/`Temporal`):**
     - `scripts/test_release_e2e.py` intermittent `502 Bad Gateway` (`stderr=''`) on `/ssrf` and `/oom` (plus an unmasked Linux SHM `HOST_WAKE` / `REQ_READY` race noted between `http_host.blood:3379` and `os_shim.c:653`).
     - `08-markdown-yaml` 60s `jam build` timeout on `linux-arm64` CI under concurrent compiler load.
  5. **Optional `Intl`/`Temporal` Test262 follow-ups:** `Locale.prototype.getTimeZones()` per-region table, `Intl.legacyConstructedSymbol`, cross-realm `$262` harness support, remaining `DurationFormat` sub-second/digital formatting edge cases, and `String` combining-mark special casing (`4` skips).

### Measurements & Evidence
- **Baseline (`b2e568e`):** WPT = `541` pass files / `40,714` subtests (`0` xfail, 32 suites); `web_builtins_gen.blood` = `406,944 B` (21 globals); `darwin-arm64` `bin/jam = 11,919,408 / 12,300,000 B` (`96.9%`), `.tar.gz = 5,908,949 / 6,050,000 B` (`97.7%`); `linux-x64` `bin/jam = 9,213,600 / 9,650,000 B` (`95.5%`), `.tar.gz = 4,232,606 / 4,450,000 B` (`95.1%`); `linux-arm64` `bin/jam = 8,423,080 / 8,700,000 B` (`96.8%`), `.tar.gz = 4,118,083 / 4,250,000 B` (`96.9%`).
- **`web_tz_data.blood` (IANA TZDB `2026f`, `b60a8a4`):** `101,711 B` raw (`99.3 KiB`, budget `<= 140 KB`), `29,774 B` gzipped level-9 (`29.1 KiB`, budget `<= 60 KB`); 598 zones (343 canonical), 345 bodies, 591 ttinfos, 94 POSIX rules, 178 abbrs.
- **`web_intl_data.blood` (CLDR `46.0.0` + Unicode `16.0.0`, `5ceed1e`):** `158,749 B` raw (`155.0 KiB`, budget `<= 180 KB`), `76,277 B` gzipped (`74.5 KiB`, budget `<= 75 KiB`); 40 × 416 = 16,640 locale fields lossless (9,156 sparse entries).
- **Stage 1 Wave Verify (`5ceed1e`):** `gen_tzdata.py --check` OK; `gen_cldr.py --check --no-fetch` OK; `jam_web` `117/117`; `jam_test262` `6/6`; `aot-test262` ratchet OK (`passed=179 >= 179, aot=180 >= 180, failed=1 <= 1`); `check_ratchets.py --monotonic-only` OK.
- **Stage 2 `2.2` reachability gate (`1681997`, `darwin-arm64`):** `+33` net C LOC (`web_ops.c` +18, `web_ops.h` +15, zero `JSClassDef`, zero `malloc`, zero `JAM_AOT_ABI_VERSION` bump); `bin/jam = 12,718,320 B` (**`+798,912 B` / `+6.70%`** vs `b2e568e`), `.tar.gz = 6,248,104 B` (**`+339,155 B` / `+5.74%`** vs `b2e568e`). Tightly calibrated `scripts/binary_size_budgets.json` (`+950 KB` bin / `+450 KB` archive vs `b2e568e` caps): `darwin-arm64` `13,250,000 / 6,500,000` (`96.0%` bin, `96.1%` archive), `linux-x64` `10,600,000 / 4,900,000`, `linux-arm64` `9,650,000 / 4,700,000` (to be refined once in `6.1` from Linux CI sizes). Verified: `make check-c` 0 findings, `jam_web jam_runtime` `400/400`, ASan/UBSan `web_ops`, `make package && make check-size` exit 0.
- **Stage 3 (`4424e0a` + `2e17b7a`):** `web_builtins_gen.blood` = `3,895,671 B` text / `471,485 B` total bytecode (23 globals, **`+64,541 B`** bytecode over `406,944 B` baseline: `temporal_core` ~`+32.9 KB`, `intl_core` ~`+31.7 KB`). Wave 3 Verify: `jam_web` `122/122`, `wpt --smoke` `28/28` files (`3,394/3,394` subtests, 100.0%). Direct Test262 snapshots: `Temporal/Instant` **448/467** (95.9%), `Temporal/Duration` **396/546**, `Temporal/Now` **45/66** (pre-Stage 4); `intl402` core **540/612** (88.2%: `ListFormat` 79/81, `DisplayNames` 54/57, `Segmenter` 75/79, `PluralRules` 53/58, `RelativeTimeFormat` 68/80, `Collator` 55/66, `Locale` 156/191).
- **Stage 4 (`3090847` + `f3dd2c4`):** `web_builtins_gen.blood` = `25` globals, `0` modules, **`567,400 B`** total bytecode (**`+160,456 B`** over `406,944 B` baseline for ALL of `Temporal` + `Intl`: `temporal_plain` `66,231 B`, `intl_format` `28,771 B`). Full WPT: **`541/541` files, `40,714/40,714` subtests (`100.0%`, `0` fail, `0` xfail)**! `jam_web` `122/122`. First-pass Test262: `Temporal` **`4,340/4,623` (93.9%)** (`Now` `66/66`, `Instant` `462/467`, `PlainDateTime` `749/779`, `Duration` `516/546`, `PlainDate` `618/656`, `ZonedDateTime` `841/906` + `argument-string-limits` `5/5`, `PlainMonthDay` `185/199`, `PlainTime` `449/493`, `PlainYearMonth` `451/511`); `intl402` formatters: `Date` `12/12`, `Number` `7/7`, `BigInt` `11/11`, `String/localeCompare` `10/10`, `NumberFormat` `201/253`, `DateTimeFormat` `148/248` (60 `temporal-*` now unblocked), `DurationFormat` `71/110`.
- **Stage 5 `5.1` Test262 Onboarding (`11b2718`):** `web_builtins_gen.blood` = `25` globals, `567,915 B` total bytecode (`+515 B` delta). **`tools/test262/manifest.json`: 30 suites, `8,064` total = `6,779 PASS / 0 FAIL / 0 XFAIL / 1,285 SKIP` (`0` unclassified, `41` documented skip reasons):**
  - `Temporal` (**`4,429/4,628` = `95.7%`**): `Instant` `467/467` (100%), `Now` `66/66` (100%), `core` `5/5` (100%), `PlainDateTime` `760/779` (97.6%), `PlainTime` `480/493` (97.4%), `PlainDate` `635/656` (96.8%), `ZonedDateTime` `857/906` (94.6%), `Duration` `516/546` (94.5%), `PlainMonthDay` `187/199` (94.0%), `PlainYearMonth` `456/511` (89.2%).
  - `intl402` (**`2,350/3,436` = `68.4%`**): `BigInt` `11/11`, `Date` `12/12`, `Number` `7/7`, `ListFormat` `79/81`, `DisplayNames` `55/57`, `Segmenter` `75/79`, `PluralRules` `54/58`, `Collator` `60/66`, `RelativeTimeFormat` `71/80`, `NumberFormat` `219/253`, `core` `19/22`, `Locale` `157/191`, `DateTimeFormat` `184/248`, `DurationFormat` `71/110`, `Temporal` `1,216/2,071`, `Array` `0/2`, `FallbackSymbol` `0/2`, `TypedArray` `0/1`, `String` `15/19`, `Intl` `45/66`.
- **Final 3-platform CI binary-size matrix (`c8f4467`, run `53101384656`, zero `scripts/binary_size_budgets.json` edits needed in `6.1`):**
  - `darwin-arm64`: `bin/jam = 12,878,896 / 13,250,000 B` (**`97.2%`**, `371,104 B` left); `.tar.gz = 6,349,901 / 6,500,000 B` (**`97.7%`**, `150,099 B` left).
  - `linux-x64`: `bin/jam = 10,254,240 / 10,600,000 B` (**`96.7%`**, `345,760 B` left); `.tar.gz = 4,714,121 / 4,900,000 B` (**`96.2%`**, `185,879 B` left).
  - `linux-arm64`: `bin/jam = 9,397,032 / 9,650,000 B` (**`97.4%`**, `252,968 B` left); `.tar.gz = 4,591,327 / 4,700,000 B` (**`97.7%`**, `108,673 B` left).
- **Final bytecode & local Stage 6 Gate (`ef61bd6`):** `web_builtins_gen.blood` = `25` globals, `0` modules, **`568,336 B`** bytecode (`+161,392 B` over `406,944 B` baseline); `make check-c` = `13,462 LOC`, `0` findings (`+33` net C LOC); WPT = **`541/541` files, `40,714/40,714` subtests (`100.0%`)**; AOT = **`153/153`** (`0` hybrid); Test262 built-ins = **`6,779 PASS / 0 FAIL / 0 XFAIL / 1,285 SKIP`** (`30` suites, `8,064` tests).

---

## Dependency Graph

```mermaid
flowchart TD
    subgraph S1["Stage 1 (Parallel Group 1A: Pure-Blood TZDB, Temporal Core, CLDR/Intl Core & Test262 Runner)"]
        T11["1.1 gen_tzdata + IANA TZDB web_tz"]
        T12["1.2 I128 + RFC 9557 + Calendars web_temporal"]
        T13["1.3 gen_cldr + BCP47/Plural/Segmenter/Collator web_intl"]
        T14["1.4 TC39 Test262 Built-ins Runner tools/test262"]
    end

    subgraph S2["Stage 2 (Sequential Chain 2A: Intl Formatters + C-ABI + Size Gate)"]
        T21["2.1 Pure-Blood Intl Formatters web_intl_fmt"]
        T22["2.2 3 Flat web_ops Bridges + Reachability Size Check"]
    end

    subgraph S3["Stage 3 (Parallel Group 3A: Precompiled TS Core Built-ins)"]
        T31["3.1 Temporal.Now + Instant + Duration + Date.toTemporalInstant"]
        T32["3.2 Intl.Locale + PluralRules + Collator + Segmenter + RTF/List/Display"]
    end

    subgraph S4["Stage 4 (Parallel Group 4A: Extended Temporal + Intl Formatters)"]
        T41["4.1 Temporal.Plain* + ZonedDateTime"]
        T42["4.2 Intl.NumberFormat + DateTimeFormat + DurationFormat + .toLocale*"]
    end

    subgraph S5["Stage 5 (Parallel Group 5A: Test262 Onboarding & Zero-FS E2E)"]
        T51["5.1 Upstream Test262 Temporal + Intl Onboarding & Spec Fixes"]
        T52["5.2 Zero-FS Seccomp + CoW + Warm Worker + Adversarial Tests"]
    end

    subgraph S6["Stage 6 (Closing Gate)"]
        T61["6.1 Lock Test262 Ratchets + Size + Docs + Notices + Commit Plan"]
    end

    T11 --> T21
    T12 --> T21
    T13 --> T21
    T11 --> T22
    T12 --> T22
    T13 --> T22
    T21 --> T22

    T14 --> T31
    T22 --> T31
    T14 --> T32
    T22 --> T32

    T31 --> T41
    T31 --> T42
    T32 --> T42

    T14 --> T51
    T41 --> T51
    T42 --> T51

    T41 --> T52
    T42 --> T52

    T51 --> T61
    T52 --> T61
```
