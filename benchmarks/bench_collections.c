/*
 * Phase 2 collection benchmarks. Matching C++ standard library workloads are
 * in bench_cxx_baseline.cpp.
 */
#include "nova_bench.h"

#include <novadev/novadev.h>

#include <string.h>

enum { N = 1000000, SN = 200000 };
static uint64_t keys[N];
static char skeys[SN][16];

static uint64_t rng = 88172645463325252ull;
static uint64_t next_rand(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 7;
    rng ^= rng << 17;
    return rng;
}

int main(void)
{
    nova_array arr;
    nova_deque dq;
    nova_hashmap *m = NULL, *sm = NULL;
    nova_hashmap_options o;
    size_t i;

    printf("libNovaDev %s collection benchmarks\n", nova_version_string());
    for (i = 0; i < N; i++) keys[i] = next_rand();
    for (i = 0; i < SN; i++) snprintf(skeys[i], sizeof skeys[i], "key:%zu", i * 7919);

    if (nova_array_init(&arr, sizeof(int), NULL) != NOVA_OK) return 1;
    NB_RUN_BULK("array push 1M ints", N, {
        nova_array_deinit(&arr);
        for (i = 0; i < N; i++) {
            int v = (int)i;
            nb_sink += (uintptr_t)nova_array_push(&arr, &v);
        }
    });
    NB_RUN_BULK("array sum 1M ints (NOVA_ARRAY_AT)", N, {
        long long sum = 0;
        for (i = 0; i < N; i++) sum += NOVA_ARRAY_AT(&arr, int, i);
        nb_sink += (uintptr_t)sum;
    });
    nova_array_deinit(&arr);

    if (nova_deque_init(&dq, sizeof(int), NULL) != NOVA_OK) return 1;
    NB_RUN_BULK("deque push_back + pop_front (queue of 1k)", N, {
        int v = 0;
        for (i = 0; i < 1000; i++) nb_sink += (uintptr_t)nova_deque_push_back(&dq, &v);
        for (i = 0; i < N; i++) {
            nb_sink += (uintptr_t)nova_deque_pop_front(&dq, &v);
            nb_sink += (uintptr_t)nova_deque_push_back(&dq, &v);
        }
        nova_deque_clear(&dq);
    });
    nova_deque_deinit(&dq);

    memset(&o, 0, sizeof o);
    o.key_size = sizeof(uint64_t);
    o.value_size = sizeof(uint64_t);
    NB_RUN_BULK("hashmap insert 1M random u64", N, {
        nova_hashmap_destroy(m);
        m = NULL;
        if (nova_hashmap_create(&m, &o) != NOVA_OK) return 1;
        for (i = 0; i < N; i++) nb_sink += (uintptr_t)nova_hashmap_put(m, &keys[i], &keys[i], NULL);
    });
    NB_RUN_BULK("hashmap lookup hit (1M keys)", N, {
        for (i = 0; i < N; i++) nb_sink += (uintptr_t)nova_hashmap_get(m, &keys[i]);
    });
    NB_RUN_BULK("hashmap lookup miss (1M keys)", N, {
        for (i = 0; i < N; i++) {
            uint64_t k = keys[i] ^ 0x5555555555555555ull;
            nb_sink += (uintptr_t)nova_hashmap_get(m, &k);
        }
    });
    NB_RUN_BULK("hashmap insert 1M + remove all", 2 * (uint64_t)N, {
        nova_hashmap_clear(m);
        for (i = 0; i < N; i++) nb_sink += (uintptr_t)nova_hashmap_put(m, &keys[i], &keys[i], NULL);
        for (i = 0; i < N; i++) nb_sink += (uintptr_t)nova_hashmap_remove(m, &keys[i], NULL);
    });
    nova_hashmap_destroy(m);

    memset(&o, 0, sizeof o);
    o.value_size = sizeof(int);
    o.flags = NOVA_HASHMAP_STRING_KEYS;
    NB_RUN_BULK("hashmap insert 200k string keys", SN, {
        nova_hashmap_destroy(sm);
        sm = NULL;
        if (nova_hashmap_create(&sm, &o) != NOVA_OK) return 1;
        for (i = 0; i < SN; i++) {
            int v = (int)i;
            nb_sink += (uintptr_t)nova_hashmap_put(sm, skeys[i], &v, NULL);
        }
    });
    NB_RUN_BULK("hashmap lookup 200k string keys", SN, {
        for (i = 0; i < SN; i++) nb_sink += (uintptr_t)nova_hashmap_get(sm, skeys[i]);
    });
    nova_hashmap_destroy(sm);
    return 0;
}
