/*
 * Phase 2 memory benchmarks: N small allocations followed by releasing them
 * all, with malloc/free as the baseline.
 */
#include "nova_bench.h"

#include <novadev/novadev.h>

#include <string.h>

enum { N = 1000000, SZ = 32 };
static void *ptrs[N];

int main(void)
{
    nova_arena *arena = NULL;
    nova_pool *pool = NULL;
    nova_tracker *t1 = NULL, *t2 = NULL;
    size_t i;

    printf("libNovaDev %s memory benchmarks (%d allocations of %d bytes, then release)\n",
           nova_version_string(), N, SZ);

    NB_RUN_BULK("malloc + free each (libc, baseline)", N, {
        for (i = 0; i < N; i++) ptrs[i] = malloc(SZ);
        for (i = 0; i < N; i++) free(ptrs[i]);
    });

    if (nova_arena_create(&arena, 0, NULL) != NOVA_OK) return 1;
    NB_RUN_BULK("nova_arena_alloc + reset", N, {
        for (i = 0; i < N; i++) ptrs[i] = nova_arena_alloc(arena, SZ, 0);
        nb_sink += (uintptr_t)ptrs[N - 1];
        nova_arena_reset(arena);
    });
    nova_arena_destroy(arena);

    if (nova_pool_create(&pool, SZ, 0, 0, NULL) != NOVA_OK) return 1;
    NB_RUN_BULK("nova_pool_alloc + nova_pool_free each", N, {
        for (i = 0; i < N; i++) ptrs[i] = nova_pool_alloc(pool);
        for (i = 0; i < N; i++) nova_pool_free(pool, ptrs[i]);
    });
    NB_RUN_BULK("nova_pool_alloc + reset", N, {
        for (i = 0; i < N; i++) ptrs[i] = nova_pool_alloc(pool);
        nb_sink += (uintptr_t)ptrs[N - 1];
        nova_pool_reset(pool);
    });
    nova_pool_destroy(pool);

    if (nova_tracker_create(&t1, NULL, NOVA_TRACKER_STATS) != NOVA_OK) return 1;
    NB_RUN_BULK("nova_tracker (statistics) alloc + free", N, {
        const nova_allocator *a = nova_tracker_allocator(t1);
        for (i = 0; i < N; i++) ptrs[i] = nova_allocator_alloc(a, SZ, 0);
        for (i = 0; i < N; i++) nova_allocator_free(a, ptrs[i], SZ, 0);
    });
    nova_tracker_destroy(t1);

    if (nova_tracker_create(&t2, NULL, NOVA_TRACKER_LEAKS | NOVA_TRACKER_GUARDS) != NOVA_OK) return 1;
    NB_RUN_BULK("nova_tracker (leaks + guards) alloc + free", N, {
        const nova_allocator *a = nova_tracker_allocator(t2);
        for (i = 0; i < N; i++) ptrs[i] = nova_allocator_alloc(a, SZ, 0);
        for (i = 0; i < N; i++) nova_allocator_free(a, ptrs[i], SZ, 0);
    });
    nova_tracker_destroy(t2);
    return 0;
}
