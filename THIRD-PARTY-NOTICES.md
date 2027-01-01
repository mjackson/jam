# Third-Party Notices

`jam` incorporates or distributes the following third-party components:

## 1. QuickJS-NG

- **Project:** QuickJS-NG (vendored in `packages/runtime/vendor/quickjs-ng/`)
- **Pinned Commit:** `1be9d97be830a174ac53ff64fa3d819d264c62df`
- **Source:** https://github.com/quickjs-ng/quickjs
- **Licenses:** MIT License (`share/doc/jam/quickjs-ng/LICENSE` in release archives); Unicode character tables in `packages/runtime/vendor/quickjs-ng/libunicode-table.h` are licensed under Unicode License V3 (full text included in `share/doc/jam/blood/UNICODE-LICENSE.txt`).
- **Copyright:**
  - Copyright (c) 2017-2026 Fabrice Bellard
  - Copyright (c) 2017-2024 Charlie Gordon
  - Copyright (c) 2023-2026 Ben Noordhuis
  - Copyright (c) 2023-2026 Saúl Ibarra Corretgé
  - Copyright (c) 1991-2026 Unicode, Inc. (`libunicode-table.h`)
- **Usage:** Compiled directly into the `jam` binary as the hybrid JavaScript bytecode engine for dynamic workers.

## 2. Blood Language Runtime and Standard Library

- **Project:** Blood Programming Language Toolchain (`0.0.22`)
- **Source:** https://github.com/anomalyco/blood
- **Licenses:** MIT License, plus additional incorporated licenses (including Unicode License V3, Apache-2.0, and BSD notices) documented in Blood's `THIRD-PARTY-NOTICES.md`.
- **Usage:** `jam` is compiled with the Blood toolchain and links against Blood's runtime and standard library (`std`). Blood's `LICENSE`, `THIRD-PARTY-NOTICES.md`, and `UNICODE-LICENSE.txt` are bundled in `share/doc/jam/blood/` inside every release archive built by `scripts/package.py`.

## 3. OpenSSL 3

- **Project:** OpenSSL (`libcrypto`)
- **Source:** https://github.com/openssl/openssl
- **License:** Apache License 2.0 (https://www.apache.org/licenses/LICENSE-2.0)
- **Usage:** Linked dynamically on Linux and statically on macOS release archives to back WebCrypto cryptographic primitives via `packages/runtime/c/crypto_shim.{h,c}`.

## 4. IANA Time Zone Database

- **Project:** IANA Time Zone Database (`tzdata2026f`)
- **Source:** https://data.iana.org/time-zones/releases/tzdata2026f.tar.gz
- **SHA-256:** `01b4a91cec5167ed48c11e8ab78f2048cead78ce94b0cafcad0ae8c5a3044d3d`
- **License:** Public Domain (CC0-equivalent public domain dedication by IANA; see `LICENSE` in the upstream tarball)
- **Usage:** Compiled into compact immutable tables in `packages/web/src/web_tz_data.blood` via `scripts/gen_tzdata.py` to back `Temporal` and `Intl.DateTimeFormat` time zone transitions and POSIX tail rules with zero runtime filesystem access.

## 5. Unicode CLDR and Unicode Character Database / Collation Algorithm

- **Project:** Unicode CLDR `46.0.0` and Unicode UCD/UCA `16.0.0` (435 pinned source files)
- **Sources:**
  - https://github.com/unicode-org/cldr-json (`46.0.0`)
  - https://www.unicode.org/Public/16.0.0/ucd/
  - https://www.unicode.org/Public/UCA/16.0.0/
- **Manifest SHA-256:** `3bddb25b5511ce79c2d2f53fc4b5884c0937b4efda46c5fe5997df3a1be25399`
- **License:** Unicode License V3 (`Unicode-3.0`, full text included in `share/doc/jam/blood/UNICODE-LICENSE.txt` in release archives)
- **Copyright:** Copyright (c) 1991-2026 Unicode, Inc.
- **Usage:** Compiled into compact immutable tables in `packages/web/src/web_intl_data.blood` via `scripts/gen_cldr.py` to back built-in `Intl` locale resolution, formatting, plural rules, segmentation, and collation with zero runtime filesystem access.

## 6. Development and Test Fixtures (Not Distributed)

Upstream Web Platform Tests (WPT), Test262, and Microsoft TypeScript 7.1.2 conformance fixtures fetched under `.cache/` are used strictly for development and CI testing. They are not included in release archives or the npm package.
