/*
 * LD_PRELOAD shim: exposes malloc/free/calloc/realloc symbols backed by
 * miniheap instead of glibc's allocator. Build as a shared library and
 * preload it into any dynamically-linked program to swap allocators
 * with zero code changes to that program:
 *
 *   gcc -shared -fPIC -O2 -Iinclude src/mini_alloc.c src/shim.c -o libminiheap.so
 *   LD_PRELOAD=./libminiheap.so some_program
 *
 * This is a demo, not a production malloc replacement: it doesn't
 * implement posix_memalign/aligned_alloc/malloc_usable_size, isn't
 * thread-safe (miniheap has no locking), and its 16 MiB arena is a hard
 * ceiling. Programs that need those are out of scope -- see README.
 */

#include "mini_alloc.h"

#include <stddef.h>

void *malloc(size_t size) {
    return mm_malloc(size);
}

void free(void *ptr) {
    mm_free(ptr);
}

void *calloc(size_t nmemb, size_t size) {
    return mm_calloc(nmemb, size);
}

void *realloc(void *ptr, size_t size) {
    return mm_realloc(ptr, size);
}
