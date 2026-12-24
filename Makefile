BLOOD ?= $(if $(wildcard ../tsb/.cache/blood),../tsb/.cache/blood,blood)

.PHONY: test build preflight check lint clean

check:
	$(BLOOD) check jam

lint:
	$(BLOOD) lint jam

test:
	$(BLOOD) check jam
	$(BLOOD) lint jam
	$(BLOOD) test jam

build:
	$(BLOOD) build jam.main -o ./jam

preflight: build
	./jam preflight

clean:
	rm -f ./jam
