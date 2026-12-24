BLOOD ?= $(if $(wildcard ../tsb/.cache/blood),../tsb/.cache/blood,blood)
# macOS fork() without exec() (used by in-process zygote tests) is unsafe in
# multi-threaded cohorted test binaries; isolate tests per-process on Darwin.
ifeq ($(shell uname -s),Darwin)
BLOOD_TEST_ENV ?= BLOOD_TEST_COHORT=0
else
BLOOD_TEST_ENV ?=
endif

.PHONY: test test-san build preflight check check-c check-web-js gen-web-js wpt-fixtures wpt wpt-report lint clean

.cache/wpt/resources/testharness.js:
	bash scripts/setup_wpt.sh

wpt-fixtures:
	bash scripts/setup_wpt.sh

wpt: build .cache/wpt/resources/testharness.js
	./jam wpt $(WPT_ARGS)

wpt-report: build .cache/wpt/resources/testharness.js
	./jam wpt --markdown

gen-web-js:
	python3 scripts/gen_web_globals.py

check-web-js:
	python3 scripts/gen_web_globals.py --check

check-c:
	bash scripts/check_c.sh

check: check-c check-web-js
	$(BLOOD) check jam

lint: check-c
	$(BLOOD) lint jam

test: check .cache/wpt/resources/testharness.js
	$(BLOOD) lint jam
	$(BLOOD_TEST_ENV) $(BLOOD) test jam

test-san: check .cache/wpt/resources/testharness.js
	$(BLOOD_TEST_ENV) BLOOD_TEST_TIMEOUT_MS=180000 $(BLOOD) test jam --asan
	$(BLOOD_TEST_ENV) BLOOD_TEST_TIMEOUT_MS=180000 $(BLOOD) test jam --ubsan

build: check-c
	$(BLOOD) build jam.main -o ./jam

preflight: build
	./jam preflight

clean:
	rm -f ./jam
