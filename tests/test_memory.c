/*
 * Tests: memory.h - malloc wrappers, arena, pool and tracking allocator,
 * including alignment, invalid input, out-of-memory paths, leak and overrun
 * detection, composition and multi-threaded use of the tracker.
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#  define _POSIX_C_SOURCE 200809L /* pthreads under -std=c11 */
#endif
#include "nova_test.h"

#include <stdint.h>

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#else
#  include <pthread.h>
#endif

#define NT_ALIGNED(p, a) ((((uintptr_t)(p)) & ((uintptr_t)(a) - 1)) == 0)

/* ---------------------------------------------------------------- wrappers */

NOVA_TEST(wrappers_basic_and_overflow)
{
    unsigned char *p;
    void *q;
    size_t i;
    NT_CHECK(nova_memory_alloc(0) == NULL);
    NT_CHECK(nova_memory_calloc(0, 8) == NULL);
    NT_CHECK(nova_memory_calloc(SIZE_MAX / 2, 3) == NULL);
    NT_CHECK(nova_memory_alloc_array(SIZE_MAX / 4, 8) == NULL);

    p = (unsigned char *)nova_memory_calloc(16, 4);
    NT_REQUIRE(p != NULL);
    for (i = 0; i < 64; i++) NT_CHECK(p[i] == 0);
    memset(p, 0xAB, 64);
    /* Overflowing realloc fails and leaves the block untouched. */
    q = nova_memory_realloc_array(p, SIZE_MAX / 2, 4);
    NT_CHECK(q == NULL);
    NT_CHECK(p[63] == 0xAB);
    p = (unsigned char *)nova_memory_realloc_array(p, 32, 4);
    NT_REQUIRE(p != NULL);
    NT_CHECK(p[0] == 0xAB && p[63] == 0xAB);
    /* realloc to 0 frees and returns NULL. */
    NT_CHECK(nova_memory_realloc(p, 0) == NULL);

    p = (unsigned char *)nova_memory_alloc_array(10, 10);
    NT_REQUIRE(p != NULL);
    free(p); /* malloc-compatible */
    nova_memory_free(NULL);
}

NOVA_TEST(wrappers_dup_and_secure_zero)
{
    const char src[] = "secret material";
    char *d = (char *)nova_memory_dup(src, sizeof src);
    size_t i;
    NT_REQUIRE(d != NULL);
    NT_CHECK_STR(d, src);
    nova_memory_secure_zero(d, sizeof src);
    for (i = 0; i < sizeof src; i++) NT_CHECK(d[i] == 0);
    nova_memory_secure_zero(NULL, 10);
    nova_memory_secure_zero(d, 0);
    nova_memory_free(d);
    NT_CHECK(nova_memory_dup(NULL, 4) == NULL);
    NT_CHECK(nova_memory_dup(src, 0) == NULL);
}

/* ------------------------------------------------------------------- arena */

NOVA_TEST(arena_arguments)
{
    nova_arena *a = NULL;
    nova_allocator bad = {NULL, NULL, NULL, NULL};
    NT_CHECK_STATUS(nova_arena_create(NULL, 0, NULL), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STATUS(nova_arena_create(&a, 0, &bad), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STATUS(nova_arena_create(&a, SIZE_MAX, NULL), NOVA_ERR_INVALID_ARGUMENT);
    NT_REQUIRE_OK(nova_arena_create(&a, 0, NULL));
    NT_CHECK(nova_arena_alloc(a, 0, 0) == NULL);
    NT_CHECK_INT(nova_error_last_status(), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK(nova_arena_alloc(a, 8, 3) == NULL);
    NT_CHECK(nova_arena_alloc(NULL, 8, 0) == NULL);
    NT_CHECK(nova_arena_alloc(a, SIZE_MAX - 8, 0) == NULL);
    NT_CHECK_INT(nova_error_last_status(), NOVA_ERR_OUT_OF_MEMORY);
    NT_CHECK(nova_arena_calloc(a, SIZE_MAX / 2, 4, 0) == NULL);
    NT_CHECK(nova_arena_strdup(a, NULL) == NULL);
    NT_CHECK(nova_arena_memdup(a, NULL, 4) == NULL);
    NT_CHECK_STATUS(nova_arena_restore(NULL, nova_arena_save(a)), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK(nova_arena_allocator(NULL) == NULL);
    nova_arena_reset(NULL);
    nova_arena_destroy(a);
    nova_arena_destroy(NULL);
}

NOVA_TEST(arena_alignment_and_blocks)
{
    nova_arena *a = NULL;
    nova_memory_stats st;
    size_t align;
    char *big;
    NT_REQUIRE_OK(nova_arena_create(&a, 1024, NULL));
    for (align = 1; align <= 4096; align *= 2) {
        char *p = (char *)nova_arena_alloc(a, 3, align);
        NT_REQUIRE(p != NULL);
        NT_CHECK(NT_ALIGNED(p, align));
        memset(p, 0x5A, 3);
    }
    NT_CHECK(NT_ALIGNED(nova_arena_alloc(a, 1, 0), NOVA_DEFAULT_ALIGNMENT));
    /* Larger than a block: gets a dedicated block. */
    big = (char *)nova_arena_alloc(a, 100000, 64);
    NT_REQUIRE(big != NULL);
    NT_CHECK(NT_ALIGNED(big, 64));
    memset(big, 1, 100000);
    nova_arena_stats(a, &st);
    NT_CHECK(st.bytes_reserved >= 100000 + 1024);
    NT_CHECK_INT(st.total_allocations, 15);
    NT_CHECK_INT(st.blocks_in_use, 15);
    NT_CHECK(st.bytes_in_use == 13 * 3 + 1 + 100000);
    nova_arena_destroy(a);
}

NOVA_TEST(arena_strings_and_calloc)
{
    nova_arena *a = NULL;
    char *s;
    int *z;
    int i;
    NT_REQUIRE_OK(nova_arena_create(&a, 64, NULL));
    s = nova_arena_strdup(a, "hello arena");
    NT_REQUIRE(s != NULL);
    NT_CHECK_STR(s, "hello arena");
    s = nova_arena_strndup(a, "truncate me", 8);
    NT_CHECK_STR(s, "truncate");
    s = nova_arena_strndup(a, "ab", 100);
    NT_CHECK_STR(s, "ab");
    s = nova_arena_strdup(a, "");
    NT_CHECK_STR(s, "");
    s = (char *)nova_arena_memdup(a, "xyz", 3);
    NT_CHECK(s != NULL && memcmp(s, "xyz", 3) == 0);
    z = (int *)nova_arena_calloc(a, 100, sizeof(int), 0);
    NT_REQUIRE(z != NULL);
    for (i = 0; i < 100; i++) NT_CHECK(z[i] == 0);
    nova_arena_destroy(a);
}

NOVA_TEST(arena_realloc)
{
    nova_arena *a = NULL;
    nova_memory_stats st;
    char *p, *q, *r;
    NT_REQUIRE_OK(nova_arena_create(&a, 256, NULL));
    p = (char *)nova_arena_alloc(a, 16, 0);
    NT_REQUIRE(p != NULL);
    memcpy(p, "0123456789abcdef", 16);
    /* Last allocation grows in place. */
    q = (char *)nova_arena_realloc(a, p, 16, 64, 0);
    NT_CHECK(q == p);
    NT_CHECK(memcmp(q, "0123456789abcdef", 16) == 0);
    /* Shrinks in place. */
    q = (char *)nova_arena_realloc(a, q, 64, 8, 0);
    NT_CHECK(q == p);
    /* Not the last allocation any more: moves. */
    r = (char *)nova_arena_alloc(a, 4, 0);
    NT_REQUIRE(r != NULL);
    q = (char *)nova_arena_realloc(a, p, 8, 32, 0);
    NT_REQUIRE(q != NULL);
    NT_CHECK(q != p);
    NT_CHECK(memcmp(q, "01234567", 8) == 0);
    /* Growing beyond the block moves to a new block. */
    p = (char *)nova_arena_realloc(a, q, 32, 1000, 0);
    NT_REQUIRE(p != NULL);
    NT_CHECK(memcmp(p, "01234567", 8) == 0);
    nova_arena_stats(a, &st);
    NT_CHECK_INT(st.blocks_in_use, 2);
    NT_CHECK(st.bytes_in_use == 1000 + 4);
    NT_CHECK(nova_arena_realloc(a, p, 1000, 0, 0) == NULL);
    q = (char *)nova_arena_realloc(a, NULL, 0, 10, 0);
    NT_CHECK(q != NULL);
    nova_arena_destroy(a);
}

NOVA_TEST(arena_save_restore_reset)
{
    nova_arena *a = NULL;
    nova_arena_mark m0, m1;
    nova_memory_stats st;
    char *p, *q;
    int i;
    NT_REQUIRE_OK(nova_arena_create(&a, 128, NULL));
    m0 = nova_arena_save(a); /* empty arena */
    p = (char *)nova_arena_alloc(a, 32, 0);
    NT_REQUIRE(p != NULL);
    m1 = nova_arena_save(a);
    for (i = 0; i < 50; i++) NT_REQUIRE(nova_arena_alloc(a, 40, 0) != NULL);
    nova_arena_stats(a, &st);
    NT_CHECK(st.bytes_reserved > 128 * 10);
    NT_REQUIRE_OK(nova_arena_restore(a, m1));
    nova_arena_stats(a, &st);
    NT_CHECK(st.bytes_in_use == 32);
    NT_CHECK(st.blocks_in_use == 1);
    NT_CHECK(st.bytes_reserved < 128 * 3);
    /* Space after the mark is reused. */
    q = (char *)nova_arena_alloc(a, 8, 0);
    NT_CHECK(q != NULL && q > p);
    /* A mark from another arena is rejected. */
    {
        nova_arena *b = NULL;
        NT_REQUIRE_OK(nova_arena_create(&b, 128, NULL));
        NT_REQUIRE(nova_arena_alloc(b, 8, 0) != NULL);
        NT_CHECK_STATUS(nova_arena_restore(a, nova_arena_save(b)), NOVA_ERR_INVALID_ARGUMENT);
        nova_arena_destroy(b);
    }
    NT_REQUIRE_OK(nova_arena_restore(a, m0));
    nova_arena_stats(a, &st);
    NT_CHECK(st.bytes_in_use == 0);
    /* Reset keeps one block. */
    for (i = 0; i < 20; i++) NT_REQUIRE(nova_arena_alloc(a, 100, 0) != NULL);
    nova_arena_reset(a);
    nova_arena_stats(a, &st);
    NT_CHECK(st.bytes_in_use == 0 && st.blocks_in_use == 0);
    NT_CHECK(st.bytes_reserved > 0 && st.bytes_reserved < 1024);
    NT_CHECK(st.peak_bytes_in_use >= 2000);
    nova_arena_destroy(a);
}

NOVA_TEST(arena_as_allocator)
{
    nova_arena *a = NULL;
    const nova_allocator *al;
    nova_config *cfg = NULL;
    nova_memory_stats st;
    void *p, *q;
    const char *v = NULL;
    NT_REQUIRE_OK(nova_arena_create(&a, 0, NULL));
    al = nova_arena_allocator(a);
    NT_REQUIRE(al != NULL);
    /* Freeing the most recent allocation rolls it back. */
    p = nova_allocator_alloc(al, 100, 0);
    nova_allocator_free(al, p, 100, 0);
    q = nova_allocator_alloc(al, 100, 0);
    NT_CHECK(p == q);
    nova_allocator_free(al, q, 100, 0);
    /* Any library object can live in an arena. */
    NT_REQUIRE_OK(nova_config_create(&cfg, al));
    NT_REQUIRE_OK(nova_config_set(cfg, "k", "v"));
    NT_REQUIRE_OK(nova_config_set_int(cfg, "n", 42));
    NT_CHECK_OK(nova_config_get(cfg, "k", &v));
    NT_CHECK_STR(v, "v");
    nova_config_destroy(cfg);
    nova_arena_stats(a, &st);
    NT_CHECK(st.total_frees > 0);
    nova_arena_destroy(a);
}

NOVA_TEST(arena_out_of_memory)
{
    nt_fail_alloc fa;
    nova_allocator al = nt_fail_allocator(&fa, 0);
    nova_arena *a = NULL;
    nova_memory_stats st;
    long n;
    NT_CHECK_STATUS(nova_arena_create(&a, 0, &al), NOVA_ERR_OUT_OF_MEMORY);
    for (n = 1; n < 4; n++) {
        int i;
        al = nt_fail_allocator(&fa, n);
        NT_REQUIRE_OK(nova_arena_create(&a, 64, &al));
        for (i = 0; i < 10; i++) {
            if (nova_arena_alloc(a, 48, 0) == NULL) {
                NT_CHECK_INT(nova_error_last_status(), NOVA_ERR_OUT_OF_MEMORY);
                break;
            }
        }
        NT_CHECK_INT(i, (int)n - 1);
        nova_arena_stats(a, &st);
        NT_CHECK_INT(st.failed_allocations, 1);
        nova_arena_destroy(a);
        NT_CHECK(fa.live_bytes == 0);
        NT_CHECK_INT(fa.allocations, fa.frees);
    }
}

/* -------------------------------------------------------------------- pool */

typedef struct nt_obj {
    double x, y;
    int id;
} nt_obj;

NOVA_TEST(pool_arguments)
{
    nova_pool *p = NULL;
    nova_allocator bad = {NULL, NULL, NULL, NULL};
    NT_CHECK_STATUS(nova_pool_create(NULL, 8, 0, 0, NULL), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STATUS(nova_pool_create(&p, 0, 0, 0, NULL), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STATUS(nova_pool_create(&p, 8, 6, 0, NULL), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STATUS(nova_pool_create(&p, 8, 0, 0, &bad), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STATUS(nova_pool_create(&p, SIZE_MAX - 4, 0, 0, NULL), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STATUS(nova_pool_create(&p, 1024, 0, SIZE_MAX / 512, NULL), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK(p == NULL);
    NT_CHECK(nova_pool_alloc(NULL) == NULL);
    NT_CHECK(!nova_pool_owns(NULL, &p));
    NT_CHECK_INT(nova_pool_object_size(NULL), 0);
    nova_pool_destroy(NULL);
    nova_pool_reset(NULL);
    /* Tiny objects are rounded up to hold the free-list link. */
    NT_REQUIRE_OK(nova_pool_create(&p, 1, 1, 0, NULL));
    NT_CHECK(nova_pool_object_size(p) >= sizeof(void *));
    nova_pool_free(p, NULL);
    nova_pool_destroy(p);
}

NOVA_TEST(pool_alloc_free_reuse)
{
    nova_pool *p = NULL;
    nt_obj *objs[1000];
    nova_memory_stats st;
    nt_obj *a, *b;
    int i;
    NT_REQUIRE_OK(nova_pool_create(&p, sizeof(nt_obj), 0, 64, NULL));
    for (i = 0; i < 1000; i++) {
        objs[i] = (nt_obj *)nova_pool_alloc(p);
        NT_REQUIRE(objs[i] != NULL);
        NT_CHECK(NT_ALIGNED(objs[i], NOVA_ALIGNOF(nt_obj)));
        objs[i]->id = i;
        objs[i]->x = i * 0.5;
    }
    for (i = 0; i < 1000; i++) {
        NT_CHECK(objs[i]->id == i);
        NT_CHECK(nova_pool_owns(p, objs[i]));
    }
    NT_CHECK(!nova_pool_owns(p, (char *)objs[0] + 1));
    NT_CHECK(!nova_pool_owns(p, &st));
    nova_pool_stats(p, &st);
    NT_CHECK_INT(st.blocks_in_use, 1000);
    NT_CHECK(st.bytes_reserved >= 1000 * sizeof(nt_obj));
    /* LIFO reuse. */
    a = objs[500];
    nova_pool_free(p, a);
    b = (nt_obj *)nova_pool_alloc(p);
    NT_CHECK(a == b);
    for (i = 0; i < 1000; i++) nova_pool_free(p, objs[i]);
    nova_pool_stats(p, &st);
    NT_CHECK_INT(st.blocks_in_use, 0);
    NT_CHECK_INT(st.peak_blocks_in_use, 1000);
    NT_CHECK_INT(st.total_frees, 1001);
    nova_pool_destroy(p);
}

NOVA_TEST(pool_alignment_and_reset)
{
    nova_pool *p = NULL;
    nova_memory_stats st, st2;
    int i;
    NT_REQUIRE_OK(nova_pool_create(&p, 24, 64, 10, NULL));
    NT_CHECK_INT(nova_pool_object_size(p), 64);
    for (i = 0; i < 35; i++) {
        void *o = nova_pool_alloc(p);
        NT_REQUIRE(o != NULL);
        NT_CHECK(NT_ALIGNED(o, 64));
    }
    nova_pool_stats(p, &st);
    nova_pool_reset(p);
    nova_pool_stats(p, &st2);
    NT_CHECK_INT(st2.blocks_in_use, 0);
    NT_CHECK(st2.bytes_reserved == st.bytes_reserved);
    /* After reset the existing blocks are reused before new ones. */
    for (i = 0; i < 40; i++) NT_REQUIRE(nova_pool_alloc(p) != NULL);
    nova_pool_stats(p, &st2);
    NT_CHECK(st2.bytes_reserved == st.bytes_reserved);
    nova_pool_destroy(p);
}

NOVA_TEST(pool_as_allocator)
{
    nova_pool *p = NULL;
    const nova_allocator *al;
    void *o, *o2;
    NT_REQUIRE_OK(nova_pool_create(&p, 32, 16, 0, NULL));
    al = nova_pool_allocator(p);
    o = nova_allocator_alloc(al, 32, 16);
    NT_REQUIRE(o != NULL);
    NT_CHECK(nova_allocator_alloc(al, 33, 0) == NULL);
    NT_CHECK(nova_allocator_alloc(al, 8, 128) == NULL);
    o2 = nova_allocator_realloc(al, o, 32, 16, 16);
    NT_CHECK(o2 == o);
    NT_CHECK(nova_allocator_realloc(al, o, 16, 64, 16) == NULL);
    nova_allocator_free(al, o, 16, 16);
    nova_pool_destroy(p);
}

NOVA_TEST(pool_out_of_memory)
{
    nt_fail_alloc fa;
    nova_allocator al = nt_fail_allocator(&fa, 0);
    nova_pool *p = NULL;
    nova_memory_stats st;
    int i;
    NT_CHECK_STATUS(nova_pool_create(&p, 16, 0, 4, &al), NOVA_ERR_OUT_OF_MEMORY);
    al = nt_fail_allocator(&fa, 2); /* pool + one block */
    NT_REQUIRE_OK(nova_pool_create(&p, 16, 0, 4, &al));
    for (i = 0; i < 4; i++) NT_REQUIRE(nova_pool_alloc(p) != NULL);
    NT_CHECK(nova_pool_alloc(p) == NULL);
    NT_CHECK_INT(nova_error_last_status(), NOVA_ERR_OUT_OF_MEMORY);
    nova_pool_stats(p, &st);
    NT_CHECK_INT(st.failed_allocations, 1);
    nova_pool_destroy(p);
    NT_CHECK(fa.live_bytes == 0);
}

/* ----------------------------------------------------------------- tracker */

NOVA_TEST(tracker_arguments)
{
    nova_tracker *t = NULL;
    nova_allocator bad = {NULL, NULL, NULL, NULL};
    NT_CHECK_STATUS(nova_tracker_create(NULL, NULL, 0), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STATUS(nova_tracker_create(&t, &bad, 0), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STATUS(nova_tracker_create(&t, NULL, 0x100), NOVA_ERR_INVALID_ARGUMENT);
    NT_REQUIRE_OK(nova_tracker_create(&t, NULL, NOVA_TRACKER_STATS));
    NT_CHECK_STATUS(nova_tracker_check(t), NOVA_ERR_UNSUPPORTED);
    NT_CHECK_INT(nova_tracker_report_leaks(t, NULL), 0);
    NT_CHECK_STATUS(nova_tracker_check(NULL), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK(nova_tracker_allocator(NULL) == NULL);
    nova_tracker_destroy(t);
    nova_tracker_destroy(NULL);
}

NOVA_TEST(tracker_statistics)
{
    nova_tracker *t = NULL;
    const nova_allocator *al;
    nova_memory_stats st;
    void *a, *b;
    NT_REQUIRE_OK(nova_tracker_create(&t, NULL, 0));
    al = nova_tracker_allocator(t);
    a = nova_allocator_alloc(al, 100, 0);
    b = nova_allocator_alloc(al, 50, 0);
    NT_REQUIRE(a != NULL && b != NULL);
    nova_tracker_stats(t, &st);
    NT_CHECK_INT(st.bytes_in_use, 150);
    NT_CHECK_INT(st.blocks_in_use, 2);
    b = nova_allocator_realloc(al, b, 50, 200, 0);
    NT_REQUIRE(b != NULL);
    nova_tracker_stats(t, &st);
    NT_CHECK_INT(st.bytes_in_use, 300);
    NT_CHECK_INT(st.total_reallocations, 1);
    NT_CHECK_INT(st.total_bytes_allocated, 300);
    nova_allocator_free(al, a, 100, 0);
    nova_allocator_free(al, b, 200, 0);
    nova_tracker_stats(t, &st);
    NT_CHECK_INT(st.bytes_in_use, 0);
    NT_CHECK_INT(st.blocks_in_use, 0);
    NT_CHECK_INT(st.peak_bytes_in_use, 300);
    NT_CHECK_INT(st.total_allocations, 2);
    NT_CHECK_INT(st.total_frees, 2);
    NT_CHECK_INT(st.failed_allocations, 0);
    NT_CHECK_STATUS(nova_tracker_foreach(t, NULL, NULL), NOVA_ERR_INVALID_ARGUMENT);
    nova_tracker_destroy(t);
}

typedef struct nt_visit {
    uint64_t last_seq;
    size_t count;
    size_t sizes[8];
    bool ordered;
} nt_visit;

static bool nt_visit_fn(void *ud, const nova_allocation_info *info)
{
    nt_visit *v = (nt_visit *)ud;
    if (info->sequence <= v->last_seq) v->ordered = false;
    v->last_seq = info->sequence;
    if (v->count < 8) v->sizes[v->count] = info->size;
    v->count++;
    return true;
}

static bool nt_visit_stop(void *ud, const nova_allocation_info *info)
{
    NOVA_UNUSED(info);
    ((nt_visit *)ud)->count++;
    return false;
}

NOVA_TEST(tracker_leaks_and_order)
{
    nova_tracker *t = NULL;
    const nova_allocator *al;
    void *blocks[200];
    nt_visit v;
    FILE *f;
    size_t i;
    NT_REQUIRE_OK(nova_tracker_create(&t, NULL, NOVA_TRACKER_LEAKS));
    al = nova_tracker_allocator(t);
    /* Enough to force several table growths. */
    for (i = 0; i < 200; i++) {
        blocks[i] = nova_allocator_alloc(al, i + 1, 0);
        NT_REQUIRE(blocks[i] != NULL);
    }
    /* Free every block except 3, from the middle out (exercises deletion). */
    for (i = 0; i < 200; i++) {
        if (i != 10 && i != 50 && i != 199) nova_allocator_free(al, blocks[i], i + 1, 0);
    }
    memset(&v, 0, sizeof v);
    v.ordered = true;
    NT_CHECK_OK(nova_tracker_foreach(t, nt_visit_fn, &v));
    NT_CHECK_INT(v.count, 3);
    NT_CHECK(v.ordered);
    NT_CHECK_INT(v.sizes[0], 11);
    NT_CHECK_INT(v.sizes[1], 51);
    NT_CHECK_INT(v.sizes[2], 200);
    memset(&v, 0, sizeof v);
    NT_CHECK_OK(nova_tracker_foreach(t, nt_visit_stop, &v));
    NT_CHECK_INT(v.count, 1);

    f = tmpfile();
    if (f != NULL) {
        char buf[512];
        size_t n;
        NT_CHECK_INT(nova_tracker_report_leaks(t, f), 3);
        rewind(f);
        n = fread(buf, 1, sizeof buf - 1, f);
        buf[n] = '\0';
        NT_CHECK(strstr(buf, "leak #1: 11 bytes") != NULL);
        NT_CHECK(strstr(buf, "3 leaked allocation(s), 262 bytes") != NULL);
        fclose(f);
    }
    nova_allocator_free(al, blocks[10], 11, 0);
    nova_allocator_free(al, blocks[50], 51, 0);
    nova_allocator_free(al, blocks[199], 200, 0);
    NT_CHECK_INT(nova_tracker_report_leaks(t, NULL), 0);
    nova_tracker_destroy(t);
}

NOVA_TEST(tracker_invalid_frees)
{
    nova_tracker *t = NULL;
    const nova_allocator *al;
    nova_memory_stats st;
    char local[16];
    void *p;
    NT_REQUIRE_OK(nova_tracker_create(&t, NULL, NOVA_TRACKER_LEAKS));
    al = nova_tracker_allocator(t);
    /* Unknown pointer: reported, never passed to the parent. */
    nova_allocator_free(al, local, sizeof local, 0);
    NT_CHECK_INT(nova_error_last_status(), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK(nova_allocator_realloc(al, local, 16, 32, 0) == NULL);
    /* Wrong size: reported, freed with the recorded size. */
    p = nova_allocator_alloc(al, 40, 0);
    NT_REQUIRE(p != NULL);
    nova_allocator_free(al, p, 41, 0);
    /* Double free is an unknown pointer the second time. */
    p = nova_allocator_alloc(al, 8, 0);
    nova_allocator_free(al, p, 8, 0);
    nova_allocator_free(al, p, 8, 0);
    nova_tracker_stats(t, &st);
    NT_CHECK_INT(st.invalid_frees, 4);
    NT_CHECK_INT(st.blocks_in_use, 0);
    NT_CHECK_INT(st.bytes_in_use, 0);
    nova_tracker_destroy(t);
}

NOVA_TEST(tracker_guards_detect_overrun)
{
    nova_tracker *t = NULL;
    const nova_allocator *al;
    nova_memory_stats st;
    char *p, *q;
    NT_REQUIRE_OK(nova_tracker_create(&t, NULL, NOVA_TRACKER_LEAKS | NOVA_TRACKER_GUARDS));
    al = nova_tracker_allocator(t);
    p = (char *)nova_allocator_alloc(al, 10, 0);
    q = (char *)nova_allocator_alloc(al, 10, 0);
    NT_REQUIRE(p != NULL && q != NULL);
    memset(p, 'x', 10);
    NT_CHECK_OK(nova_tracker_check(t));
    p[10] = 'X'; /* one byte past the end (inside the guard zone) */
    NT_CHECK_STATUS(nova_tracker_check(t), NOVA_ERR_INTEGRITY);
    NT_CHECK(strstr(nova_error_last_message(), "overrun") != NULL);
    /* Realloc keeps contents and re-arms the guard. */
    q = (char *)nova_allocator_realloc(al, q, 10, 1000, 0);
    NT_REQUIRE(q != NULL);
    nova_allocator_free(al, p, 10, 0); /* detected again on free */
    nova_tracker_stats(t, &st);
    NT_CHECK_INT(st.corruptions, 2);
    NT_CHECK_OK(nova_tracker_check(t));
    nova_allocator_free(al, q, 1000, 0);
    nova_tracker_destroy(t);

    /* Guards without leak tracking still check on free (caller-supplied size). */
    NT_REQUIRE_OK(nova_tracker_create(&t, NULL, NOVA_TRACKER_GUARDS));
    al = nova_tracker_allocator(t);
    p = (char *)nova_allocator_alloc(al, 4, 0);
    NT_REQUIRE(p != NULL);
    p[5] = 0;
    nova_allocator_free(al, p, 4, 0);
    nova_tracker_stats(t, &st);
    NT_CHECK_INT(st.corruptions, 1);
    nova_tracker_destroy(t);
}

static bool nt_stack_fn(void *ud, const nova_allocation_info *info)
{
    *(size_t *)ud = info->stack_depth;
    return true;
}

NOVA_TEST(tracker_stacks)
{
    nova_tracker *t = NULL;
    const nova_allocator *al;
    size_t depth = 99;
    void *p, *q;
    NT_REQUIRE_OK(nova_tracker_create(&t, NULL, NOVA_TRACKER_STACKS));
    al = nova_tracker_allocator(t);
    p = nova_allocator_alloc(al, 24, 0);
    NT_REQUIRE(p != NULL);
    NT_CHECK_OK(nova_tracker_foreach(t, nt_stack_fn, &depth));
    if (nova_stacktrace_supported()) {
        NT_CHECK(depth > 0 && depth <= NOVA_TRACKER_STACK_MAX);
    } else {
        NT_CHECK_INT(depth, 0);
    }
    /* The allocation stack survives a moving realloc. */
    q = nova_allocator_alloc(al, 8, 0);
    p = nova_allocator_realloc(al, p, 24, 4096, 0);
    NT_REQUIRE(p != NULL);
    depth = 99;
    nova_allocator_free(al, q, 8, 0);
    NT_CHECK_OK(nova_tracker_foreach(t, nt_stack_fn, &depth));
    if (nova_stacktrace_supported()) NT_CHECK(depth > 0);
    { FILE *f = tmpfile(); if (f != NULL) { NT_CHECK_INT(nova_tracker_report_leaks(t, f), 1); fclose(f); } }
    nova_allocator_free(al, p, 4096, 0);
    nova_tracker_destroy(t);
}

NOVA_TEST(tracker_composition_and_oom)
{
    nt_fail_alloc fa;
    nova_allocator al = nt_fail_allocator(&fa, -1);
    nova_tracker *t = NULL;
    nova_arena *arena = NULL;
    nova_config *cfg = NULL;
    nova_memory_stats st;
    long n;
    /* Arena on top of a tracker: the tracker sees the arena's blocks. */
    NT_REQUIRE_OK(nova_tracker_create(&t, NULL, NOVA_TRACKER_LEAKS | NOVA_TRACKER_GUARDS));
    NT_REQUIRE_OK(nova_arena_create(&arena, 4096, nova_tracker_allocator(t)));
    NT_REQUIRE(nova_arena_alloc(arena, 5000, 0) != NULL);
    nova_tracker_stats(t, &st);
    NT_CHECK_INT(st.blocks_in_use, 2); /* arena struct + one block */
    nova_arena_destroy(arena);
    nova_tracker_stats(t, &st);
    NT_CHECK_INT(st.blocks_in_use, 0);
    NT_CHECK_INT(st.invalid_frees, 0);
    NT_CHECK_INT(st.corruptions, 0);
    nova_tracker_destroy(t);

    /* Config through a tracker: no leaks, sizes agree. */
    NT_REQUIRE_OK(nova_tracker_create(&t, NULL, NOVA_TRACKER_LEAKS | NOVA_TRACKER_GUARDS));
    NT_REQUIRE_OK(nova_config_create(&cfg, nova_tracker_allocator(t)));
    NT_REQUIRE_OK(nova_config_parse(cfg, "[a]\nx = 1\ny = two\n[b]\nz = 3.5\n", 0, NULL));
    NT_CHECK_OK(nova_tracker_check(t));
    nova_config_destroy(cfg);
    NT_CHECK_INT(nova_tracker_report_leaks(t, NULL), 0);
    nova_tracker_stats(t, &st);
    NT_CHECK_INT(st.invalid_frees, 0);
    nova_tracker_destroy(t);

    /* Out of memory in the parent and in the bookkeeping. */
    for (n = 0; n < 6; n++) {
        int i, ok = 0;
        void *ptrs[100];
        al = nt_fail_allocator(&fa, n);
        if (nova_tracker_create(&t, &al, NOVA_TRACKER_LEAKS) != NOVA_OK) {
            NT_CHECK_INT(n, 0);
            continue;
        }
        for (i = 0; i < 100; i++) {
            ptrs[i] = nova_allocator_alloc(nova_tracker_allocator(t), 16, 0);
            if (ptrs[i] == NULL) break;
            ok++;
        }
        NT_CHECK(ok < 100);
        nova_tracker_stats(t, &st);
        NT_CHECK_INT(st.failed_allocations, 1);
        NT_CHECK_INT(st.blocks_in_use, (size_t)ok);
        for (i = 0; i < ok; i++) nova_allocator_free(nova_tracker_allocator(t), ptrs[i], 16, 0);
        nova_tracker_destroy(t);
        NT_CHECK(fa.live_bytes == 0);
    }
}

/* Threads hammering one tracker. */
#define NT_THREADS 8
#define NT_ITERS 5000

static void nt_tracker_worker(nova_tracker *t)
{
    const nova_allocator *al = nova_tracker_allocator(t);
    void *live[16];
    size_t sizes[16];
    int i;
    memset(live, 0, sizeof live);
    for (i = 0; i < NT_ITERS; i++) {
        int k = i % 16;
        if (live[k] != NULL) {
            if (i % 3 == 0) {
                void *r = nova_allocator_realloc(al, live[k], sizes[k], sizes[k] * 2, 0);
                if (r != NULL) {
                    live[k] = r;
                    sizes[k] *= 2;
                }
            }
            nova_allocator_free(al, live[k], sizes[k], 0);
        }
        sizes[k] = (size_t)(i % 97) + 1;
        live[k] = nova_allocator_alloc(al, sizes[k], 0);
    }
    for (i = 0; i < 16; i++) nova_allocator_free(al, live[i], sizes[i], 0);
}

#if defined(_WIN32)
static DWORD WINAPI nt_thread_main(LPVOID arg)
{
    nt_tracker_worker((nova_tracker *)arg);
    return 0;
}
#else
static void *nt_thread_main(void *arg)
{
    nt_tracker_worker((nova_tracker *)arg);
    return NULL;
}
#endif

NOVA_TEST(tracker_threads)
{
    nova_tracker *t = NULL;
    nova_memory_stats st;
    int i;
    NT_REQUIRE_OK(nova_tracker_create(&t, NULL, NOVA_TRACKER_LEAKS | NOVA_TRACKER_GUARDS));
    {
#if defined(_WIN32)
        HANDLE threads[NT_THREADS];
        for (i = 0; i < NT_THREADS; i++) {
            threads[i] = CreateThread(NULL, 0, nt_thread_main, t, 0, NULL);
            NT_REQUIRE(threads[i] != NULL);
        }
        WaitForMultipleObjects(NT_THREADS, threads, TRUE, INFINITE);
        for (i = 0; i < NT_THREADS; i++) CloseHandle(threads[i]);
#else
        pthread_t threads[NT_THREADS];
        for (i = 0; i < NT_THREADS; i++) {
            NT_REQUIRE(pthread_create(&threads[i], NULL, nt_thread_main, t) == 0);
        }
        for (i = 0; i < NT_THREADS; i++) pthread_join(threads[i], NULL);
#endif
    }
    nova_tracker_stats(t, &st);
    NT_CHECK_INT(st.blocks_in_use, 0);
    NT_CHECK_INT(st.bytes_in_use, 0);
    NT_CHECK_INT(st.invalid_frees, 0);
    NT_CHECK_INT(st.corruptions, 0);
    NT_CHECK_INT(st.total_allocations, (uint64_t)NT_THREADS * NT_ITERS);
    NT_CHECK_INT(st.total_frees, st.total_allocations);
    nova_tracker_destroy(t);
}

NOVA_TEST_MAIN(
    NT_ENTRY(wrappers_basic_and_overflow),
    NT_ENTRY(wrappers_dup_and_secure_zero),
    NT_ENTRY(arena_arguments),
    NT_ENTRY(arena_alignment_and_blocks),
    NT_ENTRY(arena_strings_and_calloc),
    NT_ENTRY(arena_realloc),
    NT_ENTRY(arena_save_restore_reset),
    NT_ENTRY(arena_as_allocator),
    NT_ENTRY(arena_out_of_memory),
    NT_ENTRY(pool_arguments),
    NT_ENTRY(pool_alloc_free_reuse),
    NT_ENTRY(pool_alignment_and_reset),
    NT_ENTRY(pool_as_allocator),
    NT_ENTRY(pool_out_of_memory),
    NT_ENTRY(tracker_arguments),
    NT_ENTRY(tracker_statistics),
    NT_ENTRY(tracker_leaks_and_order),
    NT_ENTRY(tracker_invalid_frees),
    NT_ENTRY(tracker_guards_detect_overrun),
    NT_ENTRY(tracker_stacks),
    NT_ENTRY(tracker_composition_and_oom),
    NT_ENTRY(tracker_threads))
