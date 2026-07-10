#ifndef MINI_ALLOC_H
#define MINI_ALLOC_H

#include <stddef.h>

/*
 * miniheap: a small explicit-free-list heap allocator.
 *
 * Drop-in-style API mirroring malloc/free/realloc/calloc, backed by a
 * single-threaded allocator that grows the heap with sbrk(), splits
 * oversized free blocks, and immediately coalesces adjacent free blocks
 * on free() using boundary tags. See src/mini_alloc.c for the design
 * writeup.
 */

void *mm_malloc(size_t size);
void mm_free(void *ptr);
void *mm_realloc(void *ptr, size_t size);
void *mm_calloc(size_t nmemb, size_t size);

typedef struct {
    size_t heap_size;        /* total bytes claimed from the OS via sbrk */
    size_t free_bytes;       /* bytes currently sitting in free blocks (payload only) */
    size_t allocated_bytes;  /* bytes currently handed out to callers (payload only) */
    size_t free_block_count; /* number of blocks on the free list */
} mm_stats_t;

void mm_heap_stats(mm_stats_t *stats);

/* Resets allocator global state. Only intended for use between test cases
 * in a single process -- real programs never need this. */
void mm_reset_for_testing(void);

#endif /* MINI_ALLOC_H */
