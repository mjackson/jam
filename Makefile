BLOOD ?= $(if $(wildcard .cache/blood),.cache/blood,blood)
export PATH := $(if $(wildcard .cache/go-sdk/go/bin),$(CURDIR)/.cache/go-sdk/go/bin:)$(PATH)

PKGS = jam_web jam_ts jam_compiler jam_runtime jam jam_wpt jam_ts_conformance
SAN_PKGS = jam_web jam_compiler jam_runtime jam jam_wpt jam_ts_conformance

.PHONY: test test-san build preflight check check-c check-web-js gen-web-js wpt-fixtures wpt-build wpt wpt-report ts-conformance-build ts-scanner ts-corpus ts-transpile ts-upstream lint clean

.cache/wpt/resources/testharness.js:
	bash scripts/setup_wpt.sh

wpt-fixtures:
	bash scripts/setup_wpt.sh

wpt-build: check-c check-web-js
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

gen-web-js:
	python3 scripts/gen_web_globals.py

check-web-js:
	python3 scripts/gen_web_globals.py --check

check-c:
	bash scripts/check_c.sh

check: check-c check-web-js
	$(BLOOD) check $(PKGS)

lint: check-c check-web-js
	$(BLOOD) lint $(PKGS)

test: check .cache/wpt/resources/testharness.js
	$(BLOOD) lint $(PKGS)
	$(BLOOD) test $(PKGS)

test-san: check .cache/wpt/resources/testharness.js
	BLOOD_TEST_TIMEOUT_MS=180000 $(BLOOD) test $(SAN_PKGS) --asan
	BLOOD_TEST_TIMEOUT_MS=180000 $(BLOOD) test $(SAN_PKGS) --ubsan

build: check-c check-web-js
	$(BLOOD) build jam.main -o ./jam

preflight: build
	./jam preflight

clean:
	rm -f ./jam .cache/jam-wpt .cache/jam-ts-conformance
