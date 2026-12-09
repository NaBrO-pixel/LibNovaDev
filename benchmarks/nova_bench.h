/*
 * Minimal benchmark helpers for libNovaDev's own benchmarks (monotonic clock,
 * repeated timing, median reporting). Replaced by the public testing module's
 * benchmark utilities in Phase 8.
 */
#ifndef NOVA_BENCH_H
#define NOVA_BENCH_H

#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#  define _POSIX_C_SOURCE 200809L
/* Time `body` (which performs `ops` operations, including any per-run
 * setup/teardown it needs) NB_REPEATS times; report median ns per op. */
#define NB_RUN_BULK(name, ops, body)                                                    \
    do {                                                                                \
        uint64_t nb_samples_[NB_REPEATS];                                               \
        int nb_r_;                                                                      \
        for (nb_r_ = 0; nb_r_ < NB_REPEATS; nb_r_++) {                                  \
            uint64_t nb_t0_ = nb_now_ns();                                              \
            body;                                                                       \
            nb_samples_[nb_r_] = nb_now_ns() - nb_t0_;                                  \
        }                                                                               \
        qsort(nb_samples_, NB_REPEATS, sizeof(uint64_t), nb_cmp_u64);                   \
        printf("%-44s %10.1f ns/op  (%llu ops x %d runs, median)\n", name,              \
               (double)nb_samples_[NB_REPEATS / 2] / (double)(ops),                     \
               (unsigned long long)(ops), NB_REPEATS);                                  \
    } while (0)

#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
static inline uint64_t nb_now_ns(void)
{
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (uint64_t)((double)c.QuadPart * 1e9 / (double)f.QuadPart);
}
#else
#  include <time.h>
static inline uint64_t nb_now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
}
/* Time `body` (which performs `ops` operations, including any per-run
 * setup/teardown it needs) NB_REPEATS times; report median ns per op. */
#define NB_RUN_BULK(name, ops, body)                                                    \
    do {                                                                                \
        uint64_t nb_samples_[NB_REPEATS];                                               \
        int nb_r_;                                                                      \
        for (nb_r_ = 0; nb_r_ < NB_REPEATS; nb_r_++) {                                  \
            uint64_t nb_t0_ = nb_now_ns();                                              \
            body;                                                                       \
            nb_samples_[nb_r_] = nb_now_ns() - nb_t0_;                                  \
        }                                                                               \
        qsort(nb_samples_, NB_REPEATS, sizeof(uint64_t), nb_cmp_u64);                   \
        printf("%-44s %10.1f ns/op  (%llu ops x %d runs, median)\n", name,              \
               (double)nb_samples_[NB_REPEATS / 2] / (double)(ops),                     \
               (unsigned long long)(ops), NB_REPEATS);                                  \
    } while (0)

#endif

/* Prevent the optimiser from discarding benchmarked work. */
static volatile uintptr_t nb_sink;

static inline int nb_cmp_u64(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return x < y ? -1 : x > y;
}

#define NB_REPEATS 7

/* Run body `iters` times per repeat, NB_REPEATS repeats; report the median
 * nanoseconds per iteration. */
#define NB_RUN(name, iters, body)                                                       \
    do {                                                                                \
        uint64_t nb_samples_[NB_REPEATS];                                               \
        int nb_r_;                                                                      \
        for (nb_r_ = 0; nb_r_ < NB_REPEATS; nb_r_++) {                                  \
            uint64_t nb_t0_ = nb_now_ns(), nb_i_;                                       \
            for (nb_i_ = 0; nb_i_ < (uint64_t)(iters); nb_i_++) {                       \
                body;                                                                   \
            }                                                                           \
            nb_samples_[nb_r_] = nb_now_ns() - nb_t0_;                                  \
        }                                                                               \
        qsort(nb_samples_, NB_REPEATS, sizeof(uint64_t), nb_cmp_u64);                   \
        printf("%-44s %10.1f ns/op  (%llu ops x %d runs, median)\n", name,              \
               (double)nb_samples_[NB_REPEATS / 2] / (double)(iters),                   \
               (unsigned long long)(iters), NB_REPEATS);                                \
    } while (0)

/* Time `body` (which performs `ops` operations, including any per-run
 * setup/teardown it needs) NB_REPEATS times; report median ns per op. */
#define NB_RUN_BULK(name, ops, body)                                                    \
    do {                                                                                \
        uint64_t nb_samples_[NB_REPEATS];                                               \
        int nb_r_;                                                                      \
        for (nb_r_ = 0; nb_r_ < NB_REPEATS; nb_r_++) {                                  \
            uint64_t nb_t0_ = nb_now_ns();                                              \
            body;                                                                       \
            nb_samples_[nb_r_] = nb_now_ns() - nb_t0_;                                  \
        }                                                                               \
        qsort(nb_samples_, NB_REPEATS, sizeof(uint64_t), nb_cmp_u64);                   \
        printf("%-44s %10.1f ns/op  (%llu ops x %d runs, median)\n", name,              \
               (double)nb_samples_[NB_REPEATS / 2] / (double)(ops),                     \
               (unsigned long long)(ops), NB_REPEATS);                                  \
    } while (0)

#endif
