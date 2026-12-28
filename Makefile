BLOOD ?= $(if $(wildcard .cache/blood),.cache/blood,blood)
export PATH := $(if $(wildcard .cache/go-sdk/go/bin),$(CURDIR)/.cache/go-sdk/go/bin:)$(PATH)

ifeq ($(shell uname -s),Darwin)
export BLOOD_CC := $(CURDIR)/scripts/blood-cc-macos.sh
export BLOOD_LD := $(CURDIR)/scripts/blood-ld-macos.sh
endif

PKGS = jam_web jam_ts jam_compiler jam_runtime jam jam_wpt jam_bench jam_ts_conformance
SAN_PKGS = jam_web jam_compiler jam_runtime jam jam_wpt jam_bench jam_ts_conformance

.PHONY: test test-san build bench-build bench check check-c wpt-fixtures wpt-build wpt wpt-report ts-conformance-build ts-scanner ts-corpus ts-transpile ts-upstream lint clean changes-validate changes-preview package

.cache/wpt/resources/testharness.js:
	bash scripts/setup_wpt.sh

wpt-fixtures:
	bash scripts/setup_wpt.sh

wpt-build: check-c
	mkdir -p .cache
	$(BLOOD) build jam_wpt.main -o .cache/jam-wpt

wpt: wpt-build .cache/wpt/resources/testharness.js
	./.cache/jam-wpt $(WPT_ARGS)

wpt-report: wpt-build .cache/wpt/resources/testharness.js
	./.cache/jam-wpt --markdown

ts-conformance-build:
	mkdir -p .cache
	$(BLOOD) build --release jam_ts_conformance.main -o .cache/jam-ts-conformance

ts-scanner:
	BLOOD=$(BLOOD) node --test tools/ts_conformance/harness/scanner.mjs

ts-corpus:
	BLOOD=$(BLOOD) node tools/ts_conformance/harness/corpus.mjs

ts-transpile:
	BLOOD=$(BLOOD) node tools/ts_conformance/harness/transpile.mjs

ts-upstream: ts-scanner ts-corpus ts-transpile

check: check-c
	$(BLOOD) check $(PKGS)

lint: check-c
	$(BLOOD) lint $(PKGS)

test: check .cache/wpt/resources/testharness.js
	$(BLOOD) lint $(PKGS)
	$(BLOOD) test $(PKGS)

test-san: check .cache/wpt/resources/testharness.js
	BLOOD_TEST_TIMEOUT_MS=180000 $(BLOOD) test $(SAN_PKGS) --asan
	BLOOD_TEST_TIMEOUT_MS=180000 $(BLOOD) test $(SAN_PKGS) --ubsan

check-c:
	bash scripts/check_c.sh

build: check-c
	$(BLOOD) build jam.main -o ./jam

bench-build: check-c
	mkdir -p .cache
	$(BLOOD) build jam_bench.main -o .cache/jam-bench

bench: bench-build
	./.cache/jam-bench $(BENCH_ARGS)

changes-validate:
	node scripts/changes-validate.mjs

changes-preview:
	node scripts/changes-preview.mjs

package: check-c
	BLOOD="$(BLOOD)" node tools/package.mjs

clean:
	rm -f ./jam .cache/jam-wpt .cache/jam-bench .cache/jam-ts-conformance
