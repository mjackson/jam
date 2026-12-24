BLOOD ?= $(if $(wildcard ../tsb/.cache/blood),../tsb/.cache/blood,blood)

.PHONY: test test-san build preflight check check-c check-web-js gen-web-js wpt-fixtures wpt-build wpt wpt-report lint clean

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

gen-web-js:
	python3 scripts/gen_web_globals.py

check-web-js:
	python3 scripts/gen_web_globals.py --check

check-c:
	bash scripts/check_c.sh

check: check-c check-web-js
	$(BLOOD) check jam jam_wpt

lint: check-c
	$(BLOOD) lint jam jam_wpt

test: check .cache/wpt/resources/testharness.js
	$(BLOOD) lint jam jam_wpt
	$(BLOOD) test jam jam_wpt

test-san: check .cache/wpt/resources/testharness.js
	BLOOD_TEST_TIMEOUT_MS=180000 $(BLOOD) test jam jam_wpt --asan
	BLOOD_TEST_TIMEOUT_MS=180000 $(BLOOD) test jam jam_wpt --ubsan

build: check-c
	$(BLOOD) build jam.main -o ./jam

preflight: build
	./jam preflight

clean:
	rm -f ./jam .cache/jam-wpt
