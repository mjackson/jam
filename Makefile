BLOOD ?= $(if $(wildcard ../tsb/.cache/blood),../tsb/.cache/blood,blood)

.PHONY: test test-san build preflight check check-c lint clean

check-c:
	bash scripts/check_c.sh

check: check-c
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
