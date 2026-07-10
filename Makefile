CC ?= gcc
CFLAGS ?= -std=c11 -Wall -Wextra -Werror -O2 -Iinclude
SAN_FLAGS = -fsanitize=address,undefined -g -O0

.PHONY: all test test-asan bench shim clean

all: test

# Default test run (fast, optimized build).
test: build/test_mini_alloc
	./build/test_mini_alloc

# Same test suite, built with AddressSanitizer + UBSan for memory-safety
# verification. This is the target CI actually runs.
test-asan: build/test_mini_alloc_asan
	./build/test_mini_alloc_asan

bench: build/bench
	./build/bench

# Shared library for `LD_PRELOAD=./build/libminiheap.so <program>`.
shim: build/libminiheap.so

build:
	mkdir -p build

build/test_mini_alloc: src/mini_alloc.c tests/test_mini_alloc.c tests/test_framework.h include/mini_alloc.h | build
	$(CC) $(CFLAGS) src/mini_alloc.c tests/test_mini_alloc.c -o $@

build/test_mini_alloc_asan: src/mini_alloc.c tests/test_mini_alloc.c tests/test_framework.h include/mini_alloc.h | build
	$(CC) -std=c11 -Wall -Wextra -Werror $(SAN_FLAGS) -Iinclude src/mini_alloc.c tests/test_mini_alloc.c -o $@

build/bench: src/mini_alloc.c bench/bench.c include/mini_alloc.h | build
	$(CC) $(CFLAGS) src/mini_alloc.c bench/bench.c -o $@

build/libminiheap.so: src/mini_alloc.c src/shim.c include/mini_alloc.h | build
	$(CC) -std=c11 -Wall -Wextra -Werror -O2 -fPIC -shared -Iinclude src/mini_alloc.c src/shim.c -o $@

clean:
	rm -rf build
