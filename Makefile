BLOOD ?= $(if $(wildcard .cache/blood),.cache/blood,blood)
export PATH := $(if $(wildcard .cache/go-sdk/go/bin),$(CURDIR)/.cache/go-sdk/go/bin:)$(PATH)

ifeq ($(shell uname -s),Darwin)
export BLOOD_CC := $(CURDIR)/scripts/blood-cc-macos.sh
export BLOOD_LD := $(CURDIR)/scripts/blood-ld-macos.sh
endif

PKGS = jam_web jam_ts jam_compiler jam_runtime jam jam_wpt jam_bench jam_bundle_test jam_ts_conformance
SAN_PKGS = jam_web jam_compiler jam_runtime jam jam_wpt jam_bench jam_bundle_test jam_ts_conformance

.PHONY: test test-san test-apps bundle-test-build build bench-build bench bench-box-test scripts-test check check-c wpt-fixtures wpt-build wpt wpt-report ts-conformance-build ts-scanner ts-corpus ts-transpile ts-upstream lint clean changes-validate changes-preview package

.cache/wpt/resources/testharness.js:
	python3 scripts/setup_wpt.py

wpt-fixtures:
	python3 scripts/setup_wpt.py

wpt-build: check-c
	mkdir -p .cache
	$(BLOOD) build jam_wpt.main -o .cache/jam-wpt

wpt: wpt-build wpt-fixtures
	./.cache/jam-wpt $(WPT_ARGS)

wpt-report: wpt-build wpt-fixtures
	./.cache/jam-wpt --markdown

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

check: check-c
	$(BLOOD) check $(PKGS)

lint: check-c
	$(BLOOD) lint $(PKGS)

test: check wpt-fixtures
	$(BLOOD) lint $(PKGS)
	$(BLOOD) test $(PKGS)

test-san: check wpt-fixtures
	BLOOD_TEST_TIMEOUT_MS=180000 $(BLOOD) test $(SAN_PKGS) --asan
	BLOOD_TEST_TIMEOUT_MS=180000 $(BLOOD) test $(SAN_PKGS) --ubsan

bundle-test-build: check-c
	mkdir -p .cache
	$(BLOOD) build jam_bundle_test.main -o .cache/jam-bundle-test

test-apps: build bundle-test-build
	python3 tests/harness/run_tests.py

check-c:
	python3 scripts/check_c.py

scripts-test:
	python3 -m unittest scripts/test_changes.py scripts/test_check_c.py bench/box/test_benchbox.py bench/box/test_http_ab.py

build: check-c
	$(BLOOD) build jam.main -o ./jam

bench-build: check-c
	mkdir -p .cache
	$(BLOOD) build jam_bench.main -o .cache/jam-bench

bench: bench-build
	./.cache/jam-bench $(BENCH_ARGS)

bench-box-test:
	python3 -m unittest bench/box/test_benchbox.py bench/box/test_http_ab.py

changes-validate:
	python3 scripts/changes_validate.py

changes-preview:
	python3 scripts/changes_preview.py

package: check-c
	BLOOD="$(BLOOD)" python3 scripts/package.py

clean:
	rm -f ./jam .cache/jam-wpt .cache/jam-bench .cache/jam-bundle-test .cache/jam-ts-conformance
