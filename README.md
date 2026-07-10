# miniheap

[![CI](https://github.com/zaid-akroush/miniheap/actions/workflows/ci.yml/badge.svg)](https://github.com/zaid-akroush/miniheap/actions/workflows/ci.yml)
![C](https://img.shields.io/badge/C-11-blue)
![License](https://img.shields.io/badge/license-MIT-green)

A `malloc`/`free`/`realloc`/`calloc` replacement written from scratch in
C: an explicit free-list allocator with block splitting and immediate
boundary-tag coalescing. Includes a working `LD_PRELOAD` shim that swaps
the allocator into real, unmodified binaries at runtime.

```c
void *p = mm_malloc(128);
memset(p, 0, 128);
p = mm_realloc(p, 4096);
mm_free(p);
```

## Why this project

My other two projects are Python (an ML/security tool) and Java (a
language interpreter). This one is C, and it's deliberately about the
layer underneath both of those: how memory actually gets carved up and
handed out. Writing an allocator forces you to reason directly about
pointer arithmetic, memory layout, and the space/time tradeoffs in a
data structure (here, an explicit free list with boundary tags) — no
garbage collector or runtime hiding the details.

## How it works

Each block in the heap has a header and footer word (`size | allocated
bit`), and free blocks additionally store `prev`/`next` pointers *inside
their own payload* (a free block isn't holding real data, so its space
does double duty as free-list storage). This gives:

- **O(free blocks) allocation** — `mm_malloc` walks only the free list
  (first-fit), not the whole heap.
- **O(1) coalescing** — `mm_free` checks the header/footer immediately
  to either side of the freed block and merges with any free neighbor,
  so freed memory doesn't fragment into unusably small pieces over time.
- **Splitting** — if a free block is much bigger than a request, only
  the needed piece is carved off; the remainder goes back on the free
  list.

The allocator is backed by a private 16 MiB static arena rather than raw
`sbrk()`. That's a deliberate choice: calling real `sbrk()` directly
would fight with glibc's own allocator (which also manages the process
break), which is exactly the kind of subtle bug that's easy to introduce
and hard to diagnose. A private arena means this allocator can safely
run *next to* the system allocator — which is what the test suite,
benchmark, and shim below all do.

## Build & test

Requires `gcc`/`clang` and `make`. No external dependencies.

```bash
make test        # optimized build, 16 tests
make test-asan    # same tests under AddressSanitizer + UBSan
make bench        # throughput vs. system malloc
```

Sample test output:

```
  ok  test_basic_alloc_and_free
  ok  test_data_integrity_across_allocations
  ok  test_freed_space_is_reused
  ok  test_adjacent_free_blocks_coalesce
  ok  test_full_heap_coalesces_back_to_one_block
  ok  test_large_free_block_splits
  ok  test_realloc_grow_preserves_contents
  ok  test_realloc_shrink_preserves_contents
  ok  test_realloc_null_behaves_like_malloc
  ok  test_realloc_zero_behaves_like_free
  ok  test_calloc_zeroes_memory
  ok  test_calloc_overflow_returns_null
  ok  test_allocations_are_16_byte_aligned
  ok  test_malloc_zero_returns_null
  ok  test_free_null_is_a_no_op
  ok  test_many_allocations_stress

16/16 tests passed
```

Tests cover correctness (data integrity across interleaved allocations),
the two core allocator behaviors (coalescing and splitting, verified via
`mm_heap_stats`), `realloc`/`calloc` edge cases (NULL, zero size,
integer-overflow guard in `calloc`), 16-byte alignment, and a 500-object
stress test with randomized interleaved alloc/free. CI runs the suite
both normally and under ASan/UBSan on every push.

## The LD_PRELOAD shim

`src/shim.c` defines real `malloc`/`free`/`calloc`/`realloc` symbols
backed by this allocator, so it can be preloaded into any dynamically
linked program with zero code changes:

```bash
make shim
LD_PRELOAD=./build/libminiheap.so /bin/ls /tmp
LD_PRELOAD=./build/libminiheap.so /bin/echo "running on miniheap"
```

This works because the shim never calls back into glibc's malloc (no
`dlsym(RTLD_NEXT, "malloc")` trick, which is the usual way these shims
are written but adds a bootstrapping headache) — it's backed entirely by
the private arena, so it's safe to call from the very first allocation
the dynamic linker makes.

It's a demo, not a production `malloc` replacement: no
`posix_memalign`/`aligned_alloc`/`malloc_usable_size`, no thread safety
(no locking anywhere in the allocator), and the 16 MiB arena is a hard
ceiling — a real workload will exhaust it and get `NULL` back.

## Benchmark

`make bench` runs a synthetic single-threaded churn benchmark (fixed
64-byte allocations, and a mixed 16–2016 byte workload) against the
system allocator. In this narrow benchmark miniheap comes out ahead —
but that's mostly because glibc's allocator is paying for things this
one doesn't have to: thread safety, multiple size-class bins, `mmap`
fallback for huge allocations, and security hardening. Treat this as a
correctness-and-ballpark check, not a real performance claim.

## Architecture

```
include/mini_alloc.h   public API: mm_malloc/mm_free/mm_realloc/mm_calloc/mm_heap_stats
src/mini_alloc.c       the allocator: arena, block layout, free list, coalesce/split
src/shim.c             LD_PRELOAD shim exposing malloc/free/calloc/realloc
tests/test_mini_alloc.c  16 tests, using a small header-only test framework
bench/bench.c          throughput benchmark vs. system malloc
```

## Limitations & next steps

- Not thread-safe — a real allocator would need per-thread arenas or a
  lock around the free list.
- Fixed-size arena (16 MiB) rather than a growable one; a next step
  would be falling back to `mmap` for large allocations instead of
  failing outright.
- Single free list rather than segregated free lists by size class,
  which is the standard way production allocators cut `find_fit` time
  further on large heaps.

## License

MIT — see [LICENSE](LICENSE).
