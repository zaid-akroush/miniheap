/*
 * miniheap -- explicit free-list heap allocator with boundary-tag
 * coalescing, backed by a simulated heap (a large static arena) rather
 * than raw sbrk(). Using a private arena instead of the OS heap keeps
 * this allocator from colliding with glibc's own malloc bookkeeping
 * (which also uses brk/sbrk under the hood) -- a real allocator meant
 * to replace malloc process-wide would talk to the OS directly, but for
 * an allocator you can safely run *alongside* the standard library
 * (as tests, benchmarks, and the LD_PRELOAD shim in this repo all do),
 * a private arena is the safer design.
 *
 * Block layout (WSIZE = 8 on a 64-bit machine, all sizes 16-byte aligned):
 *
 *   allocated block:  [header][ ... payload ... ][footer]
 *   free block:       [header][prev*][next*][ ... unused ... ][footer]
 *
 * Header/footer are both a single size_t word: (size | allocated-bit).
 * Keeping a footer on every block (not just free ones) trades a little
 * space for a much simpler, easier-to-verify coalesce() implementation.
 *
 * Free blocks form an explicit doubly-linked list (LIFO insertion) so
 * find_fit() only has to walk free blocks, not the whole heap.
 */

#include "mini_alloc.h"

#include <string.h>

#define ARENA_SIZE (16 * 1024 * 1024) /* 16 MiB simulated heap */

#define WSIZE 8u
#define DSIZE 16u
#define ALIGNMENT 16u
#define CHUNKSIZE (1u << 12) /* grow the heap by 4 KiB at a time when out of space */
#define MIN_BLOCK_SIZE (DSIZE + DSIZE) /* header + footer + 2 free-list pointers */

typedef struct free_node {
    struct free_node *prev;
    struct free_node *next;
} free_node_t;

static unsigned char arena[ARENA_SIZE];
static unsigned char *arena_break; /* one past the last byte claimed from the arena */
static unsigned char *heap_start;  /* start of the block region (after alignment padding) */
static free_node_t *free_list_head;
static int initialized = 0;

/* ---- low-level word access ------------------------------------------------- */

static size_t align_up(size_t n, size_t align) {
    return (n + align - 1) & ~(align - 1);
}

static size_t get_word(void *p) {
    size_t v;
    memcpy(&v, p, sizeof(v));
    return v;
}

static void put_word(void *p, size_t val) {
    memcpy(p, &val, sizeof(val));
}

static size_t pack(size_t size, unsigned alloc) {
    return size | (alloc ? 1u : 0u);
}

static size_t block_size(void *header_or_footer) {
    return get_word(header_or_footer) & ~(size_t)0xF;
}

static unsigned block_alloc(void *header_or_footer) {
    return (unsigned)(get_word(header_or_footer) & 0x1);
}

static unsigned char *header_of(void *bp) {
    return (unsigned char *)bp - WSIZE;
}

static unsigned char *footer_of(void *bp) {
    return (unsigned char *)bp + block_size(header_of(bp)) - DSIZE;
}

static unsigned char *next_block(void *bp) {
    return (unsigned char *)bp + block_size(header_of(bp));
}

static unsigned char *prev_block(void *bp) {
    unsigned char *prev_footer = (unsigned char *)bp - DSIZE;
    return (unsigned char *)bp - block_size(prev_footer);
}

/* ---- arena bump allocator (stands in for sbrk) ---------------------------- */

static unsigned char *arena_extend(size_t incr) {
    if (arena_break + incr > arena + ARENA_SIZE) {
        return NULL; /* simulated out-of-memory */
    }
    unsigned char *old_break = arena_break;
    arena_break += incr;
    return old_break;
}

/* ---- free list management --------------------------------------------------- */

static void free_list_insert(void *bp) {
    free_node_t *node = (free_node_t *)bp;
    node->prev = NULL;
    node->next = (free_node_t *)free_list_head;
    if (free_list_head != NULL) {
        free_list_head->prev = node;
    }
    free_list_head = node;
}

static void free_list_remove(void *bp) {
    free_node_t *node = (free_node_t *)bp;
    if (node->prev != NULL) {
        node->prev->next = node->next;
    } else {
        free_list_head = node->next;
    }
    if (node->next != NULL) {
        node->next->prev = node->prev;
    }
}

/* ---- core allocator --------------------------------------------------------- */

static void set_block(void *bp, size_t size, unsigned alloc) {
    put_word(header_of(bp), pack(size, alloc));
    put_word(footer_of(bp), pack(size, alloc));
}

static void *coalesce(void *bp) {
    unsigned prev_alloc = block_alloc((unsigned char *)bp - DSIZE);
    unsigned next_alloc = block_alloc(header_of(next_block(bp)));
    size_t size = block_size(header_of(bp));

    if (prev_alloc && next_alloc) {
        free_list_insert(bp);
        return bp;
    }
    if (prev_alloc && !next_alloc) {
        void *next = next_block(bp);
        free_list_remove(next);
        size += block_size(header_of(next));
        set_block(bp, size, 0);
        free_list_insert(bp);
        return bp;
    }
    if (!prev_alloc && next_alloc) {
        void *prev = prev_block(bp);
        free_list_remove(prev);
        size += block_size(header_of(prev));
        set_block(prev, size, 0);
        free_list_insert(prev);
        return prev;
    }
    /* both neighbors free */
    void *prev = prev_block(bp);
    void *next = next_block(bp);
    free_list_remove(prev);
    free_list_remove(next);
    size += block_size(header_of(prev)) + block_size(header_of(next));
    set_block(prev, size, 0);
    free_list_insert(prev);
    return prev;
}

static void *extend_heap(size_t words) {
    size_t size = align_up(words * WSIZE, ALIGNMENT);
    if (size < MIN_BLOCK_SIZE) size = MIN_BLOCK_SIZE;

    unsigned char *old_break = arena_extend(size);
    if (old_break == NULL) return NULL;

    /* old_break is exactly where the old epilogue header word lived
     * (HDRP(bp) == old_break - WSIZE), so reusing bp == old_break turns
     * that epilogue slot into the header of the new free block. */
    void *bp = old_break;
    set_block(bp, size, 0);

    /* write the new epilogue header right after the new block */
    put_word(header_of(next_block(bp)), pack(0, 1));

    return coalesce(bp);
}

static void init_heap(void) {
    arena_break = arena;

    /* alignment padding + prologue header/footer + epilogue header */
    unsigned char *base = arena_extend(4 * WSIZE);
    heap_start = base;

    put_word(base, 0);                              /* alignment padding */
    put_word(base + WSIZE, pack(DSIZE, 1));          /* prologue header */
    put_word(base + 2 * WSIZE, pack(DSIZE, 1));      /* prologue footer */
    put_word(base + 3 * WSIZE, pack(0, 1));          /* epilogue header */

    free_list_head = NULL;
    initialized = 1;

    extend_heap(CHUNKSIZE / WSIZE);
}

static size_t adjust_request_size(size_t size) {
    size_t asize = align_up(size + DSIZE, ALIGNMENT); /* + header/footer */
    if (asize < MIN_BLOCK_SIZE) asize = MIN_BLOCK_SIZE;
    return asize;
}

static void *find_fit(size_t asize) {
    for (free_node_t *node = free_list_head; node != NULL; node = node->next) {
        if (block_size(header_of(node)) >= asize) {
            return node;
        }
    }
    return NULL;
}

static void place(void *bp, size_t asize) {
    size_t csize = block_size(header_of(bp));
    free_list_remove(bp);

    if (csize - asize >= MIN_BLOCK_SIZE) {
        set_block(bp, asize, 1);
        void *remainder = next_block(bp);
        set_block(remainder, csize - asize, 0);
        free_list_insert(remainder);
    } else {
        set_block(bp, csize, 1);
    }
}

void *mm_malloc(size_t size) {
    if (!initialized) init_heap();
    if (size == 0) return NULL;

    size_t asize = adjust_request_size(size);

    void *bp = find_fit(asize);
    if (bp != NULL) {
        place(bp, asize);
        return bp;
    }

    size_t extend_words = asize / WSIZE;
    if (extend_words < CHUNKSIZE / WSIZE) extend_words = CHUNKSIZE / WSIZE;

    bp = extend_heap(extend_words);
    if (bp == NULL) return NULL; /* out of (simulated) memory */

    place(bp, asize);
    return bp;
}

void mm_free(void *ptr) {
    if (ptr == NULL) return;
    size_t size = block_size(header_of(ptr));
    set_block(ptr, size, 0);
    coalesce(ptr);
}

void *mm_realloc(void *ptr, size_t size) {
    if (ptr == NULL) return mm_malloc(size);
    if (size == 0) {
        mm_free(ptr);
        return NULL;
    }

    size_t old_payload = block_size(header_of(ptr)) - DSIZE;
    size_t asize = adjust_request_size(size);
    size_t old_block_size = block_size(header_of(ptr));

    if (asize <= old_block_size) {
        /* shrinking (or same size): could split, but keep it simple and correct */
        return ptr;
    }

    void *new_ptr = mm_malloc(size);
    if (new_ptr == NULL) return NULL;
    memcpy(new_ptr, ptr, old_payload < size ? old_payload : size);
    mm_free(ptr);
    return new_ptr;
}

void *mm_calloc(size_t nmemb, size_t size) {
    size_t total = nmemb * size;
    if (nmemb != 0 && total / nmemb != size) return NULL; /* overflow check */
    void *bp = mm_malloc(total);
    if (bp != NULL) memset(bp, 0, total);
    return bp;
}

void mm_heap_stats(mm_stats_t *stats) {
    memset(stats, 0, sizeof(*stats));
    if (!initialized) return;

    stats->heap_size = (size_t)(arena_break - heap_start);

    unsigned char *bp = heap_start + 4 * WSIZE; /* first real block, skipping the prologue */
    while (block_size(header_of(bp)) > 0) {
        size_t payload = block_size(header_of(bp)) - DSIZE;
        if (block_alloc(header_of(bp))) {
            stats->allocated_bytes += payload;
        } else {
            stats->free_bytes += payload;
            stats->free_block_count++;
        }
        bp = next_block(bp);
    }
}

void mm_reset_for_testing(void) {
    initialized = 0;
    free_list_head = NULL;
    arena_break = arena;
}
