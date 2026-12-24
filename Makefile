BLOOD ?= $(if $(wildcard ../tsb/.cache/blood),../tsb/.cache/blood,blood)

.PHONY: test test-san build preflight check check-c check-web-js gen-web-js wpt-fixtures lint clean

wpt-fixtures:
	bash scripts/setup_wpt.sh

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

test: check
	$(BLOOD) lint jam
	$(BLOOD) test jam

test-san: check
	$(BLOOD) test jam --asan
	$(BLOOD) test jam --ubsan

build: check-c
	$(BLOOD) build jam.main -o ./jam

preflight: build
	./jam preflight

clean:
	rm -f ./jam
