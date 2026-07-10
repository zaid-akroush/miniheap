#include "mini_alloc.h"
#include "test_framework.h"

#include <stdint.h>
#include <string.h>

static void reset(void) {
    mm_reset_for_testing();
}

TEST(test_basic_alloc_and_free) {
    reset();
    void *p = mm_malloc(64);
    ASSERT_TRUE(p != NULL);
    mm_free(p);
}

TEST(test_data_integrity_across_allocations) {
    reset();
    unsigned char *a = mm_malloc(100);
    unsigned char *b = mm_malloc(200);
    unsigned char *c = mm_malloc(50);
    ASSERT_TRUE(a && b && c);

    memset(a, 0xAA, 100);
    memset(b, 0xBB, 200);
    memset(c, 0xCC, 50);

    for (int i = 0; i < 100; i++) ASSERT_TRUE(a[i] == 0xAA);
    for (int i = 0; i < 200; i++) ASSERT_TRUE(b[i] == 0xBB);
    for (int i = 0; i < 50; i++) ASSERT_TRUE(c[i] == 0xCC);

    mm_free(a);
    mm_free(b);
    mm_free(c);
}

TEST(test_freed_space_is_reused) {
    reset();
    void *a = mm_malloc(128);
    mm_free(a);

    mm_stats_t before;
    mm_heap_stats(&before);

    void *b = mm_malloc(64); /* should fit inside a's freed block, no heap growth */
    ASSERT_TRUE(b != NULL);

    mm_stats_t after;
    mm_heap_stats(&after);
    ASSERT_EQ_SIZE(after.heap_size, before.heap_size);

    mm_free(b);
}

TEST(test_adjacent_free_blocks_coalesce) {
    reset();
    void *a = mm_malloc(64);
    void *b = mm_malloc(64);
    void *c = mm_malloc(64);
    (void)a; (void)c;

    mm_free(b);
    mm_stats_t s1;
    mm_heap_stats(&s1);
    size_t free_blocks_after_one_free = s1.free_block_count;

    mm_free(a);
    mm_stats_t s2;
    mm_heap_stats(&s2);
    /* freeing 'a' (adjacent to the now-free 'b') should coalesce into b's
     * block rather than adding a second free block */
    ASSERT_EQ_SIZE(s2.free_block_count, free_blocks_after_one_free);

    mm_free(c);
}

TEST(test_full_heap_coalesces_back_to_one_block) {
    reset();
    void *a = mm_malloc(64);
    void *b = mm_malloc(128);
    void *c = mm_malloc(32);
    mm_free(b);
    mm_free(a);
    mm_free(c);

    mm_stats_t s;
    mm_heap_stats(&s);
    ASSERT_EQ_SIZE(s.free_block_count, 1);
    ASSERT_EQ_SIZE(s.allocated_bytes, 0);
}

TEST(test_large_free_block_splits) {
    reset();
    void *big = mm_malloc(4096);
    mm_free(big);

    mm_stats_t before;
    mm_heap_stats(&before);
    ASSERT_EQ_SIZE(before.free_block_count, 1);

    void *small = mm_malloc(16);
    ASSERT_TRUE(small != NULL);

    mm_stats_t after;
    mm_heap_stats(&after);
    /* the big free block should have split: still exactly one free block
     * (the leftover remainder), plus the new small allocation */
    ASSERT_EQ_SIZE(after.free_block_count, 1);
    ASSERT_TRUE(after.free_bytes > 0);
    ASSERT_TRUE(after.free_bytes < before.free_bytes);

    mm_free(small);
}

TEST(test_realloc_grow_preserves_contents) {
    reset();
    char *p = mm_malloc(6);
    memcpy(p, "hello", 6);
    p = mm_realloc(p, 1000);
    ASSERT_TRUE(p != NULL);
    ASSERT_TRUE(memcmp(p, "hello", 6) == 0);
    mm_free(p);
}

TEST(test_realloc_shrink_preserves_contents) {
    reset();
    char *p = mm_malloc(1000);
    memcpy(p, "hello", 6);
    p = mm_realloc(p, 6);
    ASSERT_TRUE(p != NULL);
    ASSERT_TRUE(memcmp(p, "hello", 6) == 0);
    mm_free(p);
}

TEST(test_realloc_null_behaves_like_malloc) {
    reset();
    void *p = mm_realloc(NULL, 32);
    ASSERT_TRUE(p != NULL);
    mm_free(p);
}

TEST(test_realloc_zero_behaves_like_free) {
    reset();
    void *p = mm_malloc(32);
    void *result = mm_realloc(p, 0);
    ASSERT_TRUE(result == NULL);
}

TEST(test_calloc_zeroes_memory) {
    reset();
    int *arr = mm_calloc(10, sizeof(int));
    ASSERT_TRUE(arr != NULL);
    for (int i = 0; i < 10; i++) ASSERT_TRUE(arr[i] == 0);
    mm_free(arr);
}

TEST(test_calloc_overflow_returns_null) {
    reset();
    void *p = mm_calloc(SIZE_MAX, SIZE_MAX);
    ASSERT_TRUE(p == NULL);
}

TEST(test_allocations_are_16_byte_aligned) {
    reset();
    for (size_t size = 1; size <= 200; size += 7) {
        void *p = mm_malloc(size);
        ASSERT_TRUE(((uintptr_t)p % 16) == 0);
        mm_free(p);
    }
}

TEST(test_malloc_zero_returns_null) {
    reset();
    void *p = mm_malloc(0);
    ASSERT_TRUE(p == NULL);
}

TEST(test_free_null_is_a_no_op) {
    reset();
    mm_free(NULL); /* must not crash */
    ASSERT_TRUE(1);
}

TEST(test_many_allocations_stress) {
    reset();
    enum { N = 500 };
    static void *ptrs[N];

    for (int i = 0; i < N; i++) {
        size_t size = (size_t)(1 + (i * 37) % 512);
        ptrs[i] = mm_malloc(size);
        ASSERT_TRUE(ptrs[i] != NULL);
        memset(ptrs[i], (int)(i & 0xFF), size);
    }

    /* free every other allocation, then reallocate that many again */
    for (int i = 0; i < N; i += 2) {
        mm_free(ptrs[i]);
        ptrs[i] = NULL;
    }
    for (int i = 0; i < N; i += 2) {
        size_t size = (size_t)(1 + (i * 13) % 512);
        ptrs[i] = mm_malloc(size);
        ASSERT_TRUE(ptrs[i] != NULL);
        memset(ptrs[i], (int)(i & 0xFF), size);
    }

    for (int i = 0; i < N; i++) {
        mm_free(ptrs[i]);
    }

    mm_stats_t s;
    mm_heap_stats(&s);
    ASSERT_EQ_SIZE(s.allocated_bytes, 0);
}

int main(void) {
    RUN_TEST(test_basic_alloc_and_free);
    RUN_TEST(test_data_integrity_across_allocations);
    RUN_TEST(test_freed_space_is_reused);
    RUN_TEST(test_adjacent_free_blocks_coalesce);
    RUN_TEST(test_full_heap_coalesces_back_to_one_block);
    RUN_TEST(test_large_free_block_splits);
    RUN_TEST(test_realloc_grow_preserves_contents);
    RUN_TEST(test_realloc_shrink_preserves_contents);
    RUN_TEST(test_realloc_null_behaves_like_malloc);
    RUN_TEST(test_realloc_zero_behaves_like_free);
    RUN_TEST(test_calloc_zeroes_memory);
    RUN_TEST(test_calloc_overflow_returns_null);
    RUN_TEST(test_allocations_are_16_byte_aligned);
    RUN_TEST(test_malloc_zero_returns_null);
    RUN_TEST(test_free_null_is_a_no_op);
    RUN_TEST(test_many_allocations_stress);

    printf("\n%d/%d tests passed\n", tests_run - tests_failed, tests_run);
    return tests_failed > 0 ? 1 : 0;
}
