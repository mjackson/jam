BLOOD ?= $(if $(wildcard .cache/blood),.cache/blood,blood)
BASE_REF ?= origin/main
export PATH := $(if $(wildcard .cache/go-sdk/go/bin),$(CURDIR)/.cache/go-sdk/go/bin:)$(PATH)

ifeq ($(shell uname -s),Darwin)
# Only use the BLOOD_CC/BLOOD_LD wrapper fallback when OpenSSL 3 is not linked
# into Homebrew's standard prefix (/opt/homebrew or /usr/local). Leaving
# BLOOD_CC unset lets Blood use its parallel in-process libLLVM backend and
# avoids per-shard shell wrapper overhead.
ifeq ($(wildcard /opt/homebrew/include/openssl/evp.h /usr/local/include/openssl/evp.h),)
export BLOOD_CC := $(CURDIR)/scripts/blood-cc-macos.sh
export BLOOD_LD := $(CURDIR)/scripts/blood-ld-macos.sh
endif
endif

PKGS = jam_web jam_ts jam_compiler jam_runtime jam jam_wpt jam_gen_builtins jam_bench jam_bundle_test jam_ts_conformance jam_aot_conformance jam_test262
SAN_PKGS = jam_web jam_compiler jam_runtime jam jam_wpt jam_gen_builtins jam_bench jam_bundle_test jam_ts_conformance jam_aot_conformance jam_test262

# Map workspace package names (mirroring workspace.blood) to package directories
# so `make test-pkg` / `make test-pkg-san` run only depth-0 Direct tests in the
# requested package(s) instead of `blood test <pkg>`'s transitive `scope=reaching`
# downstream fan-out (which otherwise drags in jam_runtime and all 23 WPT shards).
PKG_DIR_jam_web             = packages/web
PKG_DIR_jam_ts              = packages/ts
PKG_DIR_jam_compiler        = packages/compiler
PKG_DIR_jam_runtime         = packages/runtime
PKG_DIR_jam                 = packages/cli
PKG_DIR_jam_wpt             = tools/wpt
PKG_DIR_jam_gen_builtins    = tools/gen_builtins
PKG_DIR_jam_bench           = tools/bench
PKG_DIR_jam_bundle_test     = tools/bundle_test
PKG_DIR_jam_ts_conformance  = tools/ts_conformance
PKG_DIR_jam_aot_conformance = tools/aot_conformance
PKG_DIR_jam_test262         = tools/test262
PKG_TEST_TARGETS            = $(foreach p,$(PKG),$(or $(PKG_DIR_$(p)),$(p)))

.PHONY: test test-unit test-san test-asan test-ubsan test-pkg test-pkg-san verify verify-full test-apps test-release-e2e bundle-test-build build bench-build bench check check-c check-ratchets check-test262-ratchet check-size gen-builtins-build gen-builtins check-builtins wpt-fixtures wpt-build wpt wpt-report test262-fixtures test262-builtins-build test262-builtins ts-conformance-build ts-scanner ts-corpus ts-transpile ts-upstream aot-conformance-build aot-conformance aot-conformance-report aot-scorecard aot-fuzz aot-test262 aot-test262-extended lint clean changes-validate changes-preview package

.cache/wpt/resources/testharness.js:
	python3 scripts/setup_wpt.py

wpt-fixtures:
	python3 scripts/setup_wpt.py

wpt-build:
	mkdir -p .cache
	$(BLOOD) build jam_wpt.main -o .cache/jam-wpt

wpt: wpt-build wpt-fixtures
	./.cache/jam-wpt $(WPT_ARGS)

wpt-report: wpt-build wpt-fixtures
	./.cache/jam-wpt --markdown

check-ratchets: wpt-build wpt-fixtures aot-conformance-build
	python3 scripts/check_ratchets.py

check-test262-ratchet: aot-conformance-build test262-fixtures
	python3 scripts/check_ratchets.py --test262-only

ts-conformance-build:
	mkdir -p .cache
	$(BLOOD) build --release jam_ts_conformance.main -o .cache/jam-ts-conformance

ts-scanner:
	BLOOD=$(BLOOD) python3 -m unittest tools/ts_conformance/harness/scanner.py

ts-corpus:
	BLOOD=$(BLOOD) python3 tools/ts_conformance/harness/corpus.py

ts-transpile:
	BLOOD=$(BLOOD) python3 tools/ts_conformance/harness/transpile.py

ts-upstream: ts-scanner ts-corpus ts-transpile

aot-conformance-build:
	mkdir -p .cache
	$(BLOOD) build jam_aot_conformance.main -o .cache/jam-aot-conformance

aot-conformance: aot-conformance-build
	./.cache/jam-aot-conformance $(AOT_CONFORMANCE_ARGS)

aot-conformance-report: aot-conformance-build
	./.cache/jam-aot-conformance --markdown

aot-scorecard: aot-conformance-build
	./.cache/jam-aot-conformance --scorecard $(AOT_SCORECARD_ARGS)

AOT_FUZZ_TRIALS ?= 12
AOT_FUZZ_SEED ?= 1

aot-fuzz: aot-conformance-build
	./.cache/jam-aot-conformance --fuzz-trials $(AOT_FUZZ_TRIALS) --seed $(AOT_FUZZ_SEED) $(AOT_FUZZ_ARGS)

test262-fixtures:
	python3 scripts/setup_test262.py

test262-builtins-build:
	mkdir -p .cache
	$(BLOOD) build jam_test262.main -o .cache/jam-test262

test262-builtins: test262-builtins-build test262-fixtures
	./.cache/jam-test262 $(TEST262_ARGS)

aot-test262: aot-conformance-build test262-fixtures
	./.cache/jam-aot-conformance --manifest tools/aot_conformance/test262_manifest.json --no-drift $(AOT_TEST262_ARGS)

aot-test262-extended: aot-conformance-build test262-fixtures
	./.cache/jam-aot-conformance --manifest tools/aot_conformance/test262_extended_manifest.json --no-drift $(AOT_TEST262_ARGS)

gen-builtins-build:
	mkdir -p .cache
	$(BLOOD) build jam_gen_builtins.main -o .cache/jam-gen-builtins

gen-builtins: gen-builtins-build
	./.cache/jam-gen-builtins

check-builtins: gen-builtins-build
	./.cache/jam-gen-builtins --check

check: check-c check-builtins
	$(BLOOD) check $(PKGS)

lint:
	$(BLOOD) lint $(PKGS)

test: check wpt-fixtures
	$(BLOOD) lint $(PKGS)
	$(BLOOD) test $(PKGS) --all-reaching

test-unit: check wpt-fixtures
	$(BLOOD) lint $(PKGS)
	$(BLOOD) test $(PKGS) --all-reaching --skip-tag wpt-suite

test-asan: wpt-fixtures
	BLOOD_TEST_TIMEOUT_MS=180000 $(BLOOD) test $(SAN_PKGS) --all-reaching --asan

test-ubsan: wpt-fixtures
	BLOOD_TEST_TIMEOUT_MS=180000 $(BLOOD) test $(SAN_PKGS) --all-reaching --ubsan

test-san: check test-asan test-ubsan

test-pkg:
	@test -n "$(PKG)" || { echo "Usage: make test-pkg PKG='jam_compiler ...' [TEST_ARGS='-k ...']" >&2; exit 1; }
	$(BLOOD) check $(PKG)
	$(BLOOD) lint $(PKG)
	$(BLOOD) test $(PKG_TEST_TARGETS) $(TEST_ARGS)

test-pkg-san:
	@test -n "$(PKG)" || { echo "Usage: make test-pkg-san PKG='jam_runtime ...' [TEST_ARGS='-k ...']" >&2; exit 1; }
	BLOOD_TEST_TIMEOUT_MS=180000 $(BLOOD) test $(PKG_TEST_TARGETS) --asan $(TEST_ARGS)
	BLOOD_TEST_TIMEOUT_MS=180000 $(BLOOD) test $(PKG_TEST_TARGETS) --ubsan $(TEST_ARGS)

verify:
	python3 scripts/check_ratchets.py --monotonic-only --base "$(BASE_REF)"
	$(MAKE) changes-validate
	$(MAKE) test
	$(MAKE) check-ratchets

verify-full:
	python3 tests/harness/run_tests.py --preflight
	$(MAKE) verify
	$(MAKE) test-san
	$(MAKE) check-test262-ratchet
	$(MAKE) test-apps
	$(MAKE) package
	$(MAKE) check-size
	$(MAKE) test-release-e2e

bundle-test-build:
	mkdir -p .cache
	$(BLOOD) build jam_bundle_test.main -o .cache/jam-bundle-test

test-apps: build bundle-test-build
	python3 tests/harness/run_tests.py $(TEST_APPS_ARGS)

test-release-e2e:
	python3 scripts/test_release_e2e.py $(RELEASE_E2E_ARGS)

check-c:
	python3 scripts/check_c.py

build:
	$(BLOOD) build jam.main -o ./jam

bench-build:
	mkdir -p .cache
	$(BLOOD) build jam_bench.main -o .cache/jam-bench

bench: bench-build
	./.cache/jam-bench $(BENCH_ARGS)

changes-validate:
	python3 scripts/changes.py validate

changes-preview:
	python3 scripts/changes.py preview

package:
	BLOOD="$(BLOOD)" python3 scripts/package.py

check-size:
	python3 scripts/check_binary_size.py

clean:
	rm -f ./jam .cache/jam-dev .cache/jam-dev.stamp .cache/jam-dev.lock .cache/jam-release .cache/jam-release.stamp .cache/jam-release.lock .cache/jam-builtins.stamp .cache/jam-wpt .cache/jam-gen-builtins .cache/jam-gen-builtins.stamp .cache/jam-gen-builtins.lock .cache/jam-bench .cache/jam-bundle-test .cache/jam-ts-conformance .cache/jam-aot-conformance .cache/jam-test262 .cache/.jam-*.tmp
