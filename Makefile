.PHONY: all build-16 build-32 fixtures test-16 test-32 bench clean

all: build-16 build-32

build-16:
	$(MAKE) -C rgx16

build-32:
	$(MAKE) -C rgx32

fixtures:
	python3 tests/gen_fixtures.py

test-16: build-16 fixtures
	python3 tests/test_rgx16.py

test-32: build-32 fixtures
	python3 tests/test_rgx32.py

bench: build-16 build-32
	$(MAKE) -C bench
	python3 bench/gen_corpus.py
	python3 bench/run_bench.py

clean:
	$(MAKE) -C rgx16 clean
	$(MAKE) -C rgx32 clean
	$(MAKE) -C bench clean
