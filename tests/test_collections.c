/*
 * Tests: collections.h - array, deque, intrusive list and hash map,
 * including aliasing, invalid input, OOM injection, collision-heavy hashing
 * and a randomized differential test of the hash map.
 */
#include "nova_test.h"

#include <stdint.h>

static int nt_cmp_int(const void *a, const void *b)
{
    int x = *(const int *)a, y = *(const int *)b;
    return (x > y) - (x < y);
}

/* Small deterministic PRNG (xorshift64*). */
static uint64_t nt_rng_state = 0x9E3779B97F4A7C15ull;
static uint64_t nt_rand(void)
{
    nt_rng_state ^= nt_rng_state >> 12;
    nt_rng_state ^= nt_rng_state << 25;
    nt_rng_state ^= nt_rng_state >> 27;
    return nt_rng_state * 2685821657736338717ull;
}

/* ------------------------------------------------------------------- array */

NOVA_TEST(array_basics)
{
    nova_array a;
    int v, i, *slot = NULL;
    NT_CHECK_STATUS(nova_array_init(&a, 0, NULL), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STATUS(nova_array_init(NULL, 4, NULL), NOVA_ERR_INVALID_ARGUMENT);
    NT_REQUIRE_OK(nova_array_init(&a, sizeof(int), NULL));
    NT_CHECK(nova_array_get(&a, 0) == NULL);
    NT_CHECK_STATUS(nova_array_pop(&a, &v), NOVA_ERR_OUT_OF_RANGE);
    for (i = 0; i < 1000; i++) NT_REQUIRE_OK(nova_array_push(&a, &i));
    NT_CHECK_INT(a.length, 1000);
    NT_CHECK_INT(NOVA_ARRAY_AT(&a, int, 999), 999);
    NT_CHECK_INT(*(int *)nova_array_get(&a, 500), 500);
    NT_CHECK(nova_array_get(&a, 1000) == NULL);
    NT_REQUIRE_OK(nova_array_pop(&a, &v));
    NT_CHECK_INT(v, 999);
    v = -1;
    NT_REQUIRE_OK(nova_array_set(&a, 0, &v));
    NT_CHECK_INT(NOVA_ARRAY_AT(&a, int, 0), -1);
    NT_CHECK_STATUS(nova_array_set(&a, 999, &v), NOVA_ERR_OUT_OF_RANGE);
    NT_REQUIRE_OK(nova_array_set(&a, 1, NULL));
    NT_CHECK_INT(NOVA_ARRAY_AT(&a, int, 1), 0);
    NT_REQUIRE_OK(nova_array_push(&a, NULL));
    NT_CHECK_INT(NOVA_ARRAY_AT(&a, int, 999), 0);
    NT_REQUIRE_OK(nova_array_push_slot(&a, (void **)&slot));
    *slot = 77;
    NT_CHECK_INT(NOVA_ARRAY_AT(&a, int, 1000), 77);
    NT_CHECK_STATUS(nova_array_push_slot(&a, NULL), NOVA_ERR_INVALID_ARGUMENT);
    nova_array_clear(&a);
    NT_CHECK_INT(a.length, 0);
    NT_CHECK(a.capacity >= 1001);
    NT_REQUIRE_OK(nova_array_shrink_to_fit(&a));
    NT_CHECK(a.data == NULL && a.capacity == 0);
    NT_REQUIRE_OK(nova_array_resize(&a, 10));
    for (i = 0; i < 10; i++) NT_CHECK_INT(NOVA_ARRAY_AT(&a, int, i), 0);
    NT_REQUIRE_OK(nova_array_reserve(&a, 100));
    NT_CHECK(a.capacity >= 100);
    NT_REQUIRE_OK(nova_array_resize(&a, 3));
    NT_CHECK_INT(a.length, 3);
    nova_array_deinit(&a);
    nova_array_deinit(&a);
    nova_array_deinit(NULL);
}

NOVA_TEST(array_insert_remove)
{
    nova_array a;
    int vals[] = {1, 2, 3, 4, 5}, v = 0;
    int expect1[] = {1, 2, 9, 9, 3, 4, 5};
    NT_REQUIRE_OK(nova_array_init(&a, sizeof(int), NULL));
    NT_REQUIRE_OK(nova_array_push_n(&a, vals, 5));
    {
        int nines[] = {9, 9};
        NT_REQUIRE_OK(nova_array_insert_n(&a, 2, nines, 2));
    }
    NT_CHECK(memcmp(a.data, expect1, sizeof expect1) == 0);
    NT_CHECK_STATUS(nova_array_insert(&a, 100, &v), NOVA_ERR_OUT_OF_RANGE);
    NT_REQUIRE_OK(nova_array_remove(&a, 2, &v));
    NT_CHECK_INT(v, 9);
    NT_REQUIRE_OK(nova_array_remove_range(&a, 2, 1));
    NT_CHECK(memcmp(a.data, vals, sizeof vals) == 0);
    NT_REQUIRE_OK(nova_array_swap_remove(&a, 0, &v));
    NT_CHECK_INT(v, 1);
    NT_CHECK_INT(NOVA_ARRAY_AT(&a, int, 0), 5);
    NT_CHECK_INT(a.length, 4);
    NT_REQUIRE_OK(nova_array_swap_remove(&a, 3, NULL)); /* last element */
    NT_CHECK_INT(a.length, 3);
    NT_CHECK_STATUS(nova_array_remove(&a, 3, NULL), NOVA_ERR_OUT_OF_RANGE);
    NT_CHECK_STATUS(nova_array_swap_remove(&a, 3, NULL), NOVA_ERR_OUT_OF_RANGE);
    NT_REQUIRE_OK(nova_array_remove_range(&a, 1, 100));
    NT_CHECK_INT(a.length, 1);
    NT_REQUIRE_OK(nova_array_insert(&a, 0, NULL));
    NT_CHECK_INT(NOVA_ARRAY_AT(&a, int, 0), 0);
    nova_array_deinit(&a);
}

NOVA_TEST(array_aliasing)
{
    nova_array a;
    int vals[] = {1, 2, 3, 4};
    int expect[] = {1, 2, 2, 3, 3, 4};
    int i;
    NT_REQUIRE_OK(nova_array_init(&a, sizeof(int), NULL));
    NT_REQUIRE_OK(nova_array_push_n(&a, vals, 4));
    NT_REQUIRE_OK(nova_array_shrink_to_fit(&a));
    /* Insert a range of the array into itself, straddling the gap, while growing. */
    NT_REQUIRE_OK(nova_array_insert_n(&a, 2, nova_array_get(&a, 1), 2));
    NT_CHECK(memcmp(a.data, expect, sizeof expect) == 0);
    NT_REQUIRE_OK(nova_array_shrink_to_fit(&a));
    /* Push an element of the array while it must grow. */
    NT_REQUIRE_OK(nova_array_push(&a, nova_array_get(&a, 0)));
    NT_CHECK_INT(NOVA_ARRAY_AT(&a, int, 6), 1);
    /* Append the whole array to itself repeatedly. */
    for (i = 0; i < 5; i++) NT_REQUIRE_OK(nova_array_push_n(&a, a.data, a.length));
    NT_CHECK_INT(a.length, 7 * 32);
    NT_CHECK_INT(NOVA_ARRAY_AT(&a, int, 7 * 31 + 5), 4);
    nova_array_deinit(&a);
}

NOVA_TEST(array_sort_search)
{
    nova_array a;
    int i, key;
    NT_REQUIRE_OK(nova_array_init(&a, sizeof(int), NULL));
    for (i = 0; i < 500; i++) {
        int v = (int)(nt_rand() % 1000);
        NT_REQUIRE_OK(nova_array_push(&a, &v));
    }
    nova_array_sort(&a, nt_cmp_int);
    for (i = 1; i < 500; i++) NT_CHECK(NOVA_ARRAY_AT(&a, int, i - 1) <= NOVA_ARRAY_AT(&a, int, i));
    key = NOVA_ARRAY_AT(&a, int, 250);
    i = (int)nova_array_bsearch(&a, &key, nt_cmp_int);
    NT_REQUIRE(i >= 0 && i < 500);
    NT_CHECK_INT(NOVA_ARRAY_AT(&a, int, i), key);
    key = 5000;
    NT_CHECK(nova_array_bsearch(&a, &key, nt_cmp_int) == NOVA_NPOS);
    NT_CHECK(nova_array_find(&a, &key, nt_cmp_int) == NOVA_NPOS);
    key = NOVA_ARRAY_AT(&a, int, 0);
    NT_CHECK_INT(nova_array_find(&a, &key, nt_cmp_int), 0);
    nova_array_deinit(&a);
}

NOVA_TEST(array_out_of_memory)
{
    nt_fail_alloc fa;
    nova_allocator al = nt_fail_allocator(&fa, 2);
    nova_array a;
    int i;
    NT_REQUIRE_OK(nova_array_init(&a, sizeof(int), &al));
    for (i = 0; i < 1000; i++) {
        nova_status st = nova_array_push(&a, &i);
        if (st != NOVA_OK) {
            NT_CHECK_INT(st, NOVA_ERR_OUT_OF_MEMORY);
            break;
        }
    }
    NT_CHECK(i < 1000);
    NT_CHECK_INT(a.length, (size_t)i); /* unchanged by the failed push */
    NT_CHECK_INT(NOVA_ARRAY_AT(&a, int, i - 1), i - 1);
    NT_CHECK_STATUS(nova_array_resize(&a, SIZE_MAX / 2), NOVA_ERR_OUT_OF_MEMORY);
    NT_CHECK_STATUS(nova_array_reserve(&a, SIZE_MAX), NOVA_ERR_OUT_OF_MEMORY);
    nova_array_deinit(&a);
    NT_CHECK(fa.live_bytes == 0);
}

/* ------------------------------------------------------------------- deque */

NOVA_TEST(deque_queue_and_stack)
{
    nova_deque d;
    int i, v;
    NT_CHECK_STATUS(nova_deque_init(&d, 0, NULL), NOVA_ERR_INVALID_ARGUMENT);
    NT_REQUIRE_OK(nova_deque_init(&d, sizeof(int), NULL));
    NT_CHECK(nova_deque_front(&d) == NULL && nova_deque_back(&d) == NULL);
    NT_CHECK_STATUS(nova_deque_pop_front(&d, &v), NOVA_ERR_OUT_OF_RANGE);
    /* FIFO with wraparound: keep the deque small while cycling many elements. */
    for (i = 0; i < 1000; i++) {
        NT_REQUIRE_OK(nova_deque_push_back(&d, &i));
        if (i >= 5) {
            NT_REQUIRE_OK(nova_deque_pop_front(&d, &v));
            NT_CHECK_INT(v, i - 5);
        }
    }
    NT_CHECK_INT(d.length, 5);
    NT_CHECK_INT(d.capacity, 8);
    NT_CHECK_INT(*(int *)nova_deque_front(&d), 995);
    NT_CHECK_INT(*(int *)nova_deque_back(&d), 999);
    NT_CHECK_INT(*(int *)nova_deque_get(&d, 2), 997);
    NT_CHECK(nova_deque_get(&d, 5) == NULL);
    /* Grow while wrapped: order must survive. */
    for (i = 0; i < 20; i++) {
        int x = -i;
        NT_REQUIRE_OK(nova_deque_push_front(&d, &x));
    }
    NT_CHECK_INT(d.length, 25);
    NT_CHECK_INT(*(int *)nova_deque_front(&d), -19);
    NT_CHECK_INT(*(int *)nova_deque_get(&d, 19), 0);
    NT_CHECK_INT(*(int *)nova_deque_get(&d, 20), 995);
    NT_REQUIRE_OK(nova_deque_pop_back(&d, &v));
    NT_CHECK_INT(v, 999);
    /* Push an element of the deque while full (aliasing + growth). */
    while (d.length < d.capacity) NT_REQUIRE_OK(nova_deque_push_back(&d, NULL));
    NT_REQUIRE_OK(nova_deque_push_back(&d, nova_deque_front(&d)));
    NT_CHECK_INT(*(int *)nova_deque_back(&d), -19);
    nova_deque_clear(&d);
    NT_CHECK_INT(d.length, 0);
    NT_REQUIRE_OK(nova_deque_reserve(&d, 100));
    NT_CHECK_INT(d.capacity, 128);
    nova_deque_deinit(&d);
    nova_deque_deinit(NULL);
}

NOVA_TEST(deque_large_elements_and_oom)
{
    typedef struct big {
        char bytes[200];
    } big;
    nova_deque d;
    big b;
    int i;
    nt_fail_alloc fa;
    nova_allocator al = nt_fail_allocator(&fa, -1);
    NT_REQUIRE_OK(nova_deque_init(&d, sizeof(big), &al));
    for (i = 0; i < 8; i++) {
        memset(&b, i, sizeof b);
        NT_REQUIRE_OK(nova_deque_push_back(&d, &b));
    }
    /* Full; push a large aliased element (heap temporary path). */
    NT_REQUIRE_OK(nova_deque_push_front(&d, nova_deque_get(&d, 3)));
    NT_CHECK(((big *)nova_deque_front(&d))->bytes[199] == 3);
    /* Fail the next growth: the deque must be unchanged. */
    while (d.length < d.capacity) NT_REQUIRE_OK(nova_deque_push_back(&d, NULL));
    fa.remaining = 0;
    NT_CHECK_STATUS(nova_deque_push_back(&d, &b), NOVA_ERR_OUT_OF_MEMORY);
    NT_CHECK_INT(d.length, d.capacity);
    NT_CHECK(((big *)nova_deque_front(&d))->bytes[0] == 3);
    nova_deque_deinit(&d);
    NT_CHECK(fa.live_bytes == 0);
}

/* -------------------------------------------------------------------- list */

typedef struct nt_item {
    int key;
    int order;
    nova_list_node node;
} nt_item;

static int nt_item_cmp(const nova_list_node *a, const nova_list_node *b)
{
    int x = NOVA_CONTAINER_OF(a, nt_item, node)->key, y = NOVA_CONTAINER_OF(b, nt_item, node)->key;
    return (x > y) - (x < y);
}

NOVA_TEST(list_operations)
{
    nova_list l, other;
    nt_item items[6];
    nova_list_node *n, *tmp;
    int i, sum = 0;
    nova_list_init(&l);
    nova_list_init(&other);
    NT_CHECK(nova_list_is_empty(&l));
    NT_CHECK(nova_list_front(&l) == NULL && nova_list_pop_back(&l) == NULL);
    for (i = 0; i < 6; i++) items[i].key = i;
    nova_list_push_back(&l, &items[1].node);
    nova_list_push_back(&l, &items[3].node);
    nova_list_push_front(&l, &items[0].node);
    nova_list_insert_before(&l, &items[3].node, &items[2].node);
    nova_list_insert_after(&l, &items[3].node, &items[4].node);
    NT_CHECK_INT(nova_list_length(&l), 5);
    i = 0;
    NOVA_LIST_FOREACH(n, &l) {
        NT_CHECK_INT(NOVA_CONTAINER_OF(n, nt_item, node)->key, i);
        i++;
    }
    NT_CHECK(nova_list_next(&l, &items[4].node) == NULL);
    NT_CHECK(nova_list_prev(&l, &items[0].node) == NULL);
    NT_CHECK(nova_list_next(&l, &items[0].node) == &items[1].node);
    NT_CHECK(nova_list_prev(&l, &items[2].node) == &items[1].node);
    nova_list_remove(&l, &items[2].node);
    NT_CHECK(items[2].node.next == NULL);
    NT_CHECK(nova_list_pop_front(&l) == &items[0].node);
    NT_CHECK(nova_list_pop_back(&l) == &items[4].node);
    NT_CHECK_INT(nova_list_length(&l), 2);
    nova_list_push_back(&other, &items[5].node);
    nova_list_append_list(&l, &other);
    NT_CHECK(nova_list_is_empty(&other));
    NT_CHECK(nova_list_back(&l) == &items[5].node);
    NT_CHECK_INT(nova_list_length(&l), 3);
    nova_list_append_list(&l, &other); /* empty: no-op */
    /* Safe iteration with removal. */
    NOVA_LIST_FOREACH_SAFE(n, tmp, &l) {
        sum += NOVA_CONTAINER_OF(n, nt_item, node)->key;
        nova_list_remove(&l, n);
    }
    NT_CHECK_INT(sum, 1 + 3 + 5);
    NT_CHECK(nova_list_is_empty(&l));
    nova_list_push_back(&l, &items[0].node);
    nova_list_clear(&l);
    NT_CHECK(nova_list_is_empty(&l));
}

NOVA_TEST(list_sort_is_stable)
{
    enum { N = 1000 };
    static nt_item items[N];
    nova_list l;
    nova_list_node *n;
    int i, prev_key = -1, prev_order = -1;
    size_t count = 0;
    nova_list_init(&l);
    nova_list_sort(&l, nt_item_cmp); /* empty */
    for (i = 0; i < N; i++) {
        items[i].key = (int)(nt_rand() % 50);
        items[i].order = i;
        nova_list_push_back(&l, &items[i].node);
    }
    nova_list_sort(&l, nt_item_cmp);
    NT_CHECK_INT(nova_list_length(&l), N);
    NOVA_LIST_FOREACH(n, &l) {
        nt_item *it = NOVA_CONTAINER_OF(n, nt_item, node);
        NT_CHECK(it->key >= prev_key);
        if (it->key == prev_key) NT_CHECK(it->order > prev_order);
        prev_key = it->key;
        prev_order = it->order;
        count++;
        /* prev links are consistent */
        NT_CHECK(n->next->prev == n);
    }
    NT_CHECK_INT(count, N);
    NT_CHECK(l.head.prev->next == &l.head);
}

/* ----------------------------------------------------------------- hashmap */

static nova_hashmap *nt_map(size_t ks, size_t vs, unsigned flags)
{
    nova_hashmap *m = NULL;
    nova_hashmap_options o;
    memset(&o, 0, sizeof o);
    o.key_size = ks;
    o.value_size = vs;
    o.flags = flags;
    if (nova_hashmap_create(&m, &o) != NOVA_OK) abort();
    return m;
}

NOVA_TEST(hashmap_arguments)
{
    nova_hashmap *m = NULL;
    nova_hashmap_options o;
    nova_allocator bad = {NULL, NULL, NULL, NULL};
    int k = 1;
    memset(&o, 0, sizeof o);
    NT_CHECK_STATUS(nova_hashmap_create(NULL, &o), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STATUS(nova_hashmap_create(&m, NULL), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STATUS(nova_hashmap_create(&m, &o), NOVA_ERR_INVALID_ARGUMENT); /* key_size 0 */
    o.key_size = 4;
    o.flags = 0x80;
    NT_CHECK_STATUS(nova_hashmap_create(&m, &o), NOVA_ERR_INVALID_ARGUMENT);
    o.flags = 0;
    o.allocator = &bad;
    NT_CHECK_STATUS(nova_hashmap_create(&m, &o), NOVA_ERR_INVALID_ARGUMENT);
    o.allocator = NULL;
    o.value_size = (size_t)1 << 30;
    NT_CHECK_STATUS(nova_hashmap_create(&m, &o), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK(m == NULL);
    m = nt_map(sizeof(int), sizeof(int), 0);
    NT_CHECK_STATUS(nova_hashmap_put(m, NULL, &k, NULL), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_STATUS(nova_hashmap_put(NULL, &k, &k, NULL), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK(nova_hashmap_get(m, NULL) == NULL);
    NT_CHECK(!nova_hashmap_contains(NULL, &k));
    NT_CHECK_STATUS(nova_hashmap_remove(m, &k, NULL), NOVA_ERR_NOT_FOUND);
    NT_CHECK_INT(nova_hashmap_count(NULL), 0);
    nova_hashmap_destroy(m);
    nova_hashmap_destroy(NULL);
}

NOVA_TEST(hashmap_int_keys)
{
    nova_hashmap *m = nt_map(sizeof(int), sizeof(double), 0);
    int i;
    bool replaced = true;
    double d = 0, *pd;
    for (i = 0; i < 10000; i++) {
        d = i * 0.5;
        NT_REQUIRE_OK(nova_hashmap_put(m, &i, &d, &replaced));
        NT_CHECK(!replaced);
    }
    NT_CHECK_INT(nova_hashmap_count(m), 10000);
    for (i = 0; i < 10000; i++) {
        pd = (double *)nova_hashmap_get(m, &i);
        NT_REQUIRE(pd != NULL);
        NT_CHECK(*pd == i * 0.5);
        NT_CHECK(((uintptr_t)pd & (NOVA_ALIGNOF(double) - 1)) == 0);
    }
    i = 10000;
    NT_CHECK(nova_hashmap_get(m, &i) == NULL);
    i = 5;
    d = 99.0;
    NT_REQUIRE_OK(nova_hashmap_put(m, &i, &d, &replaced));
    NT_CHECK(replaced);
    NT_CHECK(*(double *)nova_hashmap_get(m, &i) == 99.0);
    NT_CHECK_STATUS(nova_hashmap_insert(m, &i, &d), NOVA_ERR_ALREADY_EXISTS);
    for (i = 0; i < 10000; i += 2) {
        NT_REQUIRE_OK(nova_hashmap_remove(m, &i, i == 0 ? &d : NULL));
    }
    NT_CHECK(d == 0.0);
    NT_CHECK_INT(nova_hashmap_count(m), 5000);
    for (i = 0; i < 10000; i++) NT_CHECK(nova_hashmap_contains(m, &i) == (i % 2 == 1));
    nova_hashmap_clear(m);
    NT_CHECK_INT(nova_hashmap_count(m), 0);
    i = 1;
    NT_CHECK(!nova_hashmap_contains(m, &i));
    NT_REQUIRE_OK(nova_hashmap_insert(m, &i, NULL));
    NT_CHECK(*(double *)nova_hashmap_get(m, &i) == 0.0);
    nova_hashmap_destroy(m);
}

NOVA_TEST(hashmap_string_keys)
{
    nova_hashmap *m = nt_map(0, sizeof(int), NOVA_HASHMAP_STRING_KEYS);
    char key[32];
    int i, *v = NULL, visited = 0;
    bool inserted = false;
    nova_hashmap_iter it;
    const void *k;
    void *val;
    for (i = 0; i < 300; i++) {
        snprintf(key, sizeof key, "key-%d", i);
        NT_REQUIRE_OK(nova_hashmap_put(m, key, &i, NULL));
    }
    strcpy(key, "key-42"); /* the map holds its own copies */
    NT_CHECK_INT(*(int *)nova_hashmap_get(m, "key-42"), 42);
    NT_CHECK(nova_hashmap_get(m, "key-300") == NULL);
    NT_CHECK(nova_hashmap_get(m, "") == NULL);
    NT_REQUIRE_OK(nova_hashmap_get_or_insert(m, "counter", (void **)&v, &inserted));
    NT_CHECK(inserted);
    NT_CHECK_INT(*v, 0);
    *v += 5;
    NT_REQUIRE_OK(nova_hashmap_get_or_insert(m, "counter", (void **)&v, &inserted));
    NT_CHECK(!inserted);
    NT_CHECK_INT(*v, 5);
    NT_REQUIRE_OK(nova_hashmap_remove(m, "key-7", NULL));
    it = nova_hashmap_iter_init(m);
    while (nova_hashmap_next(&it, &k, &val)) {
        const char *s = (const char *)k;
        if (strcmp(s, "counter") != 0) {
            NT_CHECK_INT(atoi(s + 4), *(int *)val);
        }
        visited++;
    }
    NT_CHECK_INT(visited, 300);
    NT_CHECK(!nova_hashmap_next(&it, &k, &val));
    nova_hashmap_destroy(m);
}

NOVA_TEST(hashmap_set_and_struct_keys)
{
    typedef struct point {
        int x, y;
    } point;
    nova_hashmap *set = nt_map(sizeof(point), 0, NOVA_HASHMAP_DETERMINISTIC);
    point p;
    void *slot = (void *)1;
    int x;
    memset(&p, 0, sizeof p);
    for (x = 0; x < 100; x++) {
        p.x = x;
        p.y = x * x;
        NT_REQUIRE_OK(nova_hashmap_put(set, &p, NULL, NULL));
    }
    NT_REQUIRE_OK(nova_hashmap_put(set, &p, NULL, NULL)); /* duplicate */
    NT_CHECK_INT(nova_hashmap_count(set), 100);
    p.x = 7;
    p.y = 49;
    NT_CHECK(nova_hashmap_contains(set, &p));
    NT_CHECK(nova_hashmap_get(set, &p) != NULL);
    p.y = 50;
    NT_CHECK(!nova_hashmap_contains(set, &p));
    NT_REQUIRE_OK(nova_hashmap_get_or_insert(set, &p, &slot, NULL));
    NT_CHECK(slot == NULL);
    NT_CHECK_INT(nova_hashmap_count(set), 101);
    nova_hashmap_destroy(set);
}

/* Every key collides: exercises long probe chains and backward shifts. */
static uint64_t nt_const_hash(const void *k, size_t n, uint64_t seed)
{
    NOVA_UNUSED(k);
    NOVA_UNUSED(n);
    NOVA_UNUSED(seed);
    return 42;
}

NOVA_TEST(hashmap_full_collisions)
{
    nova_hashmap *m = NULL;
    nova_hashmap_options o;
    nova_hashmap_stats st;
    int i;
    memset(&o, 0, sizeof o);
    o.key_size = sizeof(int);
    o.value_size = sizeof(int);
    o.hash = nt_const_hash;
    NT_REQUIRE_OK(nova_hashmap_create(&m, &o));
    for (i = 0; i < 200; i++) NT_REQUIRE_OK(nova_hashmap_put(m, &i, &i, NULL));
    nova_hashmap_stats_get(m, &st);
    NT_CHECK_INT(st.max_probe, 199);
    for (i = 0; i < 200; i += 3) NT_REQUIRE_OK(nova_hashmap_remove(m, &i, NULL));
    for (i = 0; i < 200; i++) {
        int *v = (int *)nova_hashmap_get(m, &i);
        if (i % 3 == 0) {
            NT_CHECK(v == NULL);
        } else {
            NT_REQUIRE(v != NULL);
            NT_CHECK_INT(*v, i);
        }
    }
    nova_hashmap_destroy(m);
}

NOVA_TEST(hashmap_randomized_differential)
{
    enum { KEYS = 512, OPS = 200000 };
    static int ref_val[KEYS];
    static bool ref_has[KEYS];
    nova_hashmap *m = nt_map(sizeof(uint32_t), sizeof(int), 0);
    nova_hashmap_stats st;
    size_t ref_count = 0;
    int op;
    memset(ref_has, 0, sizeof ref_has);
    for (op = 0; op < OPS; op++) {
        uint32_t k = (uint32_t)(nt_rand() % KEYS);
        int action = (int)(nt_rand() % 10);
        if (action < 5) {
            int v = (int)nt_rand();
            bool replaced = false;
            NT_REQUIRE_OK(nova_hashmap_put(m, &k, &v, &replaced));
            NT_CHECK(replaced == ref_has[k]);
            if (!ref_has[k]) ref_count++;
            ref_has[k] = true;
            ref_val[k] = v;
        } else if (action < 8) {
            nova_status s = nova_hashmap_remove(m, &k, NULL);
            NT_CHECK_INT(s, ref_has[k] ? NOVA_OK : NOVA_ERR_NOT_FOUND);
            if (ref_has[k]) ref_count--;
            ref_has[k] = false;
        } else {
            int *v = (int *)nova_hashmap_get(m, &k);
            NT_CHECK((v != NULL) == ref_has[k]);
            if (v != NULL) NT_CHECK_INT(*v, ref_val[k]);
        }
        if (nt_failures_current > 0) break;
    }
    NT_CHECK_INT(nova_hashmap_count(m), ref_count);
    {
        nova_hashmap_iter it = nova_hashmap_iter_init(m);
        const void *key;
        void *val;
        size_t seen = 0;
        while (nova_hashmap_next(&it, &key, &val)) {
            uint32_t k;
            memcpy(&k, key, sizeof k);
            NT_CHECK(ref_has[k]);
            NT_CHECK_INT(*(int *)val, ref_val[k]);
            seen++;
        }
        NT_CHECK_INT(seen, ref_count);
    }
    nova_hashmap_stats_get(m, &st);
    NT_CHECK(st.capacity >= st.count);
    NT_CHECK(st.average_probe < 4.0);
    nova_hashmap_destroy(m);
}

NOVA_TEST(hashmap_aliasing_and_reserve)
{
    nova_hashmap *m = nt_map(sizeof(int), sizeof(int), 0);
    nova_hashmap_stats st;
    nova_hashmap_iter it;
    const void *k;
    void *v;
    int i, n;
    NT_REQUIRE_OK(nova_hashmap_reserve(m, 1000));
    nova_hashmap_stats_get(m, &st);
    n = (int)st.capacity;
    for (i = 0; i < 1000; i++) NT_REQUIRE_OK(nova_hashmap_put(m, &i, &i, NULL));
    nova_hashmap_stats_get(m, &st);
    NT_CHECK_INT(st.capacity, n); /* no rehash */
    /* Fill to the brink, then insert using a key and value that live in the map. */
    while (nova_hashmap_count(m) * 8 < st.capacity * 7) {
        NT_REQUIRE_OK(nova_hashmap_put(m, &i, &i, NULL));
        i++;
    }
    it = nova_hashmap_iter_init(m);
    NT_REQUIRE(nova_hashmap_next(&it, &k, &v));
    {
        int newkey = -1;
        int expected = *(const int *)v;
        NT_REQUIRE_OK(nova_hashmap_put(m, &newkey, v, NULL)); /* value aliases; triggers growth */
        NT_CHECK_INT(*(int *)nova_hashmap_get(m, &newkey), expected);
    }
    nova_hashmap_destroy(m);
}

NOVA_TEST(hashmap_out_of_memory)
{
    nt_fail_alloc fa;
    nova_allocator al;
    long n;
    for (n = 0; n < 12; n++) {
        nova_hashmap *m = NULL;
        nova_hashmap_options o;
        int i, ok = 0;
        char key[16];
        al = nt_fail_allocator(&fa, n);
        memset(&o, 0, sizeof o);
        o.value_size = sizeof(int);
        o.flags = NOVA_HASHMAP_STRING_KEYS;
        o.allocator = &al;
        if (nova_hashmap_create(&m, &o) != NOVA_OK) {
            NT_CHECK(n < 2);
            NT_CHECK(fa.live_bytes == 0);
            continue;
        }
        for (i = 0; i < 100; i++) {
            nova_status st;
            snprintf(key, sizeof key, "k%d", i);
            st = nova_hashmap_put(m, key, &i, NULL);
            if (st != NOVA_OK) {
                NT_CHECK_INT(st, NOVA_ERR_OUT_OF_MEMORY);
                break;
            }
            ok++;
        }
        NT_CHECK_INT(nova_hashmap_count(m), (size_t)ok);
        for (i = 0; i < ok; i++) {
            snprintf(key, sizeof key, "k%d", i);
            NT_CHECK(nova_hashmap_get(m, key) != NULL && *(int *)nova_hashmap_get(m, key) == i);
        }
        nova_hashmap_destroy(m);
        NT_CHECK(fa.live_bytes == 0);
    }
}

NOVA_TEST(hashmap_with_tracker)
{
    nova_tracker *t = NULL;
    nova_hashmap *m = NULL;
    nova_hashmap_options o;
    nova_memory_stats st;
    char key[16];
    int i;
    NT_REQUIRE_OK(nova_tracker_create(&t, NULL, NOVA_TRACKER_LEAKS | NOVA_TRACKER_GUARDS));
    memset(&o, 0, sizeof o);
    o.value_size = sizeof(int);
    o.flags = NOVA_HASHMAP_STRING_KEYS;
    o.allocator = nova_tracker_allocator(t);
    NT_REQUIRE_OK(nova_hashmap_create(&m, &o));
    for (i = 0; i < 2000; i++) {
        snprintf(key, sizeof key, "%d", i);
        NT_REQUIRE_OK(nova_hashmap_put(m, key, &i, NULL));
        if (i % 3 == 0) NT_REQUIRE_OK(nova_hashmap_remove(m, key, NULL));
    }
    NT_CHECK_OK(nova_tracker_check(t));
    nova_hashmap_destroy(m);
    nova_tracker_stats(t, &st);
    NT_CHECK_INT(st.blocks_in_use, 0);
    NT_CHECK_INT(st.invalid_frees, 0);
    nova_tracker_destroy(t);
}

NOVA_TEST_MAIN(
    NT_ENTRY(array_basics),
    NT_ENTRY(array_insert_remove),
    NT_ENTRY(array_aliasing),
    NT_ENTRY(array_sort_search),
    NT_ENTRY(array_out_of_memory),
    NT_ENTRY(deque_queue_and_stack),
    NT_ENTRY(deque_large_elements_and_oom),
    NT_ENTRY(list_operations),
    NT_ENTRY(list_sort_is_stable),
    NT_ENTRY(hashmap_arguments),
    NT_ENTRY(hashmap_int_keys),
    NT_ENTRY(hashmap_string_keys),
    NT_ENTRY(hashmap_set_and_struct_keys),
    NT_ENTRY(hashmap_full_collisions),
    NT_ENTRY(hashmap_randomized_differential),
    NT_ENTRY(hashmap_aliasing_and_reserve),
    NT_ENTRY(hashmap_out_of_memory),
    NT_ENTRY(hashmap_with_tracker))
