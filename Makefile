BLOOD ?= $(if $(wildcard .cache/blood),.cache/blood,blood)
export PATH := $(if $(wildcard .cache/go-sdk/go/bin),$(CURDIR)/.cache/go-sdk/go/bin:)$(PATH)

ifeq ($(shell uname -s),Darwin)
export BLOOD_CC := $(CURDIR)/scripts/blood-cc-macos.sh
export BLOOD_LD := $(CURDIR)/scripts/blood-ld-macos.sh
endif

PKGS = jam_web jam_ts jam_compiler jam_runtime jam jam_wpt jam_node_compat jam_gen_builtins jam_bench jam_bundle_test jam_ts_conformance jam_aot_conformance
SAN_PKGS = jam_web jam_compiler jam_runtime jam jam_wpt jam_node_compat jam_gen_builtins jam_bench jam_bundle_test jam_ts_conformance jam_aot_conformance

.PHONY: test test-san test-apps bundle-test-build build bench-build bench check check-c check-size gen-builtins-build gen-builtins check-builtins wpt-fixtures wpt-build wpt wpt-report node-tests-fixtures node-compat-build node-compat node-compat-report node-compat-update ts-conformance-build ts-scanner ts-corpus ts-transpile ts-upstream aot-conformance-build aot-conformance aot-conformance-report lint clean changes-validate changes-preview package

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

node-tests-fixtures:
	python3 scripts/setup_node_tests.py

node-compat-build: check-c
	mkdir -p .cache
	$(BLOOD) build jam_node_compat.main -o .cache/jam-node-compat

node-compat: node-compat-build node-tests-fixtures
	./.cache/jam-node-compat $(NODE_COMPAT_ARGS)

node-compat-report: node-compat-build node-tests-fixtures
	./.cache/jam-node-compat --markdown

node-compat-update:
	python3 scripts/update_node_pin.py --apply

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

aot-conformance-build: check-c
	mkdir -p .cache
	$(BLOOD) build jam_aot_conformance.main -o .cache/jam-aot-conformance

aot-conformance: aot-conformance-build
	./.cache/jam-aot-conformance $(AOT_CONFORMANCE_ARGS)

aot-conformance-report: aot-conformance-build
	./.cache/jam-aot-conformance --markdown

gen-builtins-build: check-c
	mkdir -p .cache
	$(BLOOD) build jam_gen_builtins.main -o .cache/jam-gen-builtins

gen-builtins: gen-builtins-build
	./.cache/jam-gen-builtins

check-builtins: gen-builtins-build
	./.cache/jam-gen-builtins --check

check: check-c
	$(BLOOD) check $(PKGS)

lint: check-c
	$(BLOOD) lint $(PKGS)

test: check wpt-fixtures node-tests-fixtures
	$(BLOOD) lint $(PKGS)
	$(BLOOD) test $(PKGS) --all-reaching

test-san: check wpt-fixtures node-tests-fixtures
	BLOOD_TEST_TIMEOUT_MS=180000 $(BLOOD) test $(SAN_PKGS) --all-reaching --asan
	BLOOD_TEST_TIMEOUT_MS=180000 $(BLOOD) test $(SAN_PKGS) --all-reaching --ubsan

bundle-test-build: check-c
	mkdir -p .cache
	$(BLOOD) build jam_bundle_test.main -o .cache/jam-bundle-test

test-apps: build bundle-test-build
	python3 tests/harness/run_tests.py

check-c:
	python3 scripts/check_c.py

build: check-c
	$(BLOOD) build jam.main -o ./jam

bench-build: check-c
	mkdir -p .cache
	$(BLOOD) build jam_bench.main -o .cache/jam-bench

bench: bench-build
	./.cache/jam-bench $(BENCH_ARGS)

changes-validate:
	python3 scripts/changes.py validate

changes-preview:
	python3 scripts/changes.py preview

package: check-c
	BLOOD="$(BLOOD)" python3 scripts/package.py

check-size:
	python3 scripts/check_binary_size.py

clean:
	rm -f ./jam .cache/jam-wpt .cache/jam-node-compat .cache/jam-gen-builtins .cache/jam-bench .cache/jam-bundle-test .cache/jam-ts-conformance .cache/jam-aot-conformance
