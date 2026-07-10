/*
 * Throughput micro-benchmark: miniheap vs the system allocator, for two
 * workloads (fixed-size churn, and mixed-size churn). Not a rigorous
 * benchmark -- just enough to sanity check that miniheap is in the same
 * ballpark as glibc malloc rather than pathologically slow.
 *
 * Build separately from the shim (this links the real glibc malloc AND
 * calls mm_malloc directly by name, which would conflict with the
 * LD_PRELOAD shim's redefinition of malloc/free).
 */
#define _POSIX_C_SOURCE 199309L
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "mini_alloc.h"

#define N 200000

static double now_seconds(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static void bench_fixed_size(const char *label, void *(*alloc_fn)(size_t), void (*free_fn)(void *)) {
    void *ptrs[1024];
    double start = now_seconds();
    for (int i = 0; i < N; i++) {
        if (i >= 1024) free_fn(ptrs[i % 1024]);
        ptrs[i % 1024] = alloc_fn(64);
    }
    for (int i = 0; i < 1024; i++) free_fn(ptrs[i]);
    double elapsed = now_seconds() - start;
    printf("%-28s fixed-64B   %8d ops in %6.3fs  (%8.0f ops/sec)\n",
           label, N, elapsed, N / elapsed);
}

static void bench_mixed_size(const char *label, void *(*alloc_fn)(size_t), void (*free_fn)(void *)) {
    void *ptrs[1024];
    double start = now_seconds();
    for (int i = 0; i < N; i++) {
        size_t size = (size_t)(16 + (i * 97) % 2000);
        if (i >= 1024) free_fn(ptrs[i % 1024]);
        ptrs[i % 1024] = alloc_fn(size);
    }
    for (int i = 0; i < 1024; i++) free_fn(ptrs[i]);
    double elapsed = now_seconds() - start;
    printf("%-28s mixed 16-2016B %5d ops in %6.3fs  (%8.0f ops/sec)\n",
           label, N, elapsed, N / elapsed);
}

static void *mm_malloc_adapter(size_t size) { return mm_malloc(size); }

int main(void) {
    printf("miniheap vs system malloc, %d ops per run\n\n", N);

    bench_fixed_size("system malloc/free", malloc, free);
    bench_fixed_size("miniheap mm_malloc/mm_free", mm_malloc_adapter, mm_free);
    printf("\n");
    bench_mixed_size("system malloc/free", malloc, free);
    bench_mixed_size("miniheap mm_malloc/mm_free", mm_malloc_adapter, mm_free);

    return 0;
}
