/*
 * Minimal self-contained test harness used by libNovaDev's own test suite.
 *
 * This is intentionally tiny and header-only so that the earliest phases of
 * the library can be tested without depending on the (later) public testing
 * module. Each test executable is a single translation unit:
 *
 *     #include "nova_test.h"
 *     NOVA_TEST(addition) { NT_CHECK(1 + 1 == 2); }
 *     NOVA_TEST_MAIN(NT_ENTRY(addition))
 *
 * Usage: ./test_x [substring-filter]
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef NOVA_TEST_H
#define NOVA_TEST_H

#if defined(__MINGW32__) && !defined(__USE_MINGW_ANSI_STDIO)
#  define __USE_MINGW_ANSI_STDIO 1
#endif

#include <novadev/novadev.h>

#include "nt_nodialog.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void (*nt_test_fn)(void);
typedef struct nt_entry {
    const char *name;
    nt_test_fn fn;
} nt_entry;

static int nt_failures_current;
static int nt_checks;

#define NOVA_TEST(name) static void nt_test_##name(void)
#define NT_ENTRY(name) {#name, nt_test_##name}

static inline void nt_report(const char *file, int line, const char *expr, const char *detail)
{
    nt_failures_current++;
    fprintf(stderr, "    FAIL %s:%d: %s%s%s\n", file, line, expr, detail[0] ? " -- " : "", detail);
}

#define NT_CHECK(cond)                                         \
    do {                                                       \
        nt_checks++;                                           \
        if (!(cond)) nt_report(__FILE__, __LINE__, #cond, ""); \
    } while (0)

/* Abort the current test function on failure. */
#define NT_REQUIRE(cond)                                     \
    do {                                                     \
        nt_checks++;                                         \
        if (!(cond)) {                                       \
            nt_report(__FILE__, __LINE__, #cond, "(fatal)"); \
            return;                                          \
        }                                                    \
    } while (0)

#define NT_CHECK_INT(a, b)                                                                     \
    do {                                                                                       \
        long long nt_a_ = (long long)(a), nt_b_ = (long long)(b);                              \
        nt_checks++;                                                                           \
        if (nt_a_ != nt_b_) {                                                                  \
            char nt_d_[128];                                                                   \
            snprintf(nt_d_, sizeof nt_d_, "%lld != %lld", nt_a_, nt_b_);                       \
            nt_report(__FILE__, __LINE__, #a " == " #b, nt_d_);                                \
        }                                                                                      \
    } while (0)

#define NT_CHECK_STR(a, b)                                                                      \
    do {                                                                                        \
        const char *nt_a_ = (a), *nt_b_ = (b);                                                  \
        nt_checks++;                                                                            \
        if (nt_a_ == NULL || nt_b_ == NULL || strcmp(nt_a_, nt_b_) != 0) {                      \
            char nt_d_[512];                                                                    \
            snprintf(nt_d_, sizeof nt_d_, "\"%s\" != \"%s\"", nt_a_ ? nt_a_ : "(null)",         \
                     nt_b_ ? nt_b_ : "(null)");                                                 \
            nt_report(__FILE__, __LINE__, #a " == " #b, nt_d_);                                 \
        }                                                                                       \
    } while (0)

#define NT_CHECK_STATUS(expr, expected)                                                         \
    do {                                                                                        \
        nova_status nt_s_ = (expr), nt_e_ = (expected);                                         \
        nt_checks++;                                                                            \
        if (nt_s_ != nt_e_) {                                                                   \
            char nt_d_[640];                                                                    \
            snprintf(nt_d_, sizeof nt_d_, "got %s, expected %s (last error: %s)",               \
                     nova_status_name(nt_s_), nova_status_name(nt_e_), nova_error_last_message()); \
            nt_report(__FILE__, __LINE__, #expr, nt_d_);                                        \
        }                                                                                       \
    } while (0)

#define NT_CHECK_OK(expr) NT_CHECK_STATUS(expr, NOVA_OK)

#define NT_REQUIRE_OK(expr)                                                                \
    do {                                                                                   \
        nova_status nt_s_ = (expr);                                                        \
        nt_checks++;                                                                       \
        if (nt_s_ != NOVA_OK) {                                                            \
            char nt_d_[640];                                                               \
            snprintf(nt_d_, sizeof nt_d_, "got %s (%s) (fatal)", nova_status_name(nt_s_),  \
                     nova_error_last_message());                                           \
            nt_report(__FILE__, __LINE__, #expr, nt_d_);                                   \
            return;                                                                        \
        }                                                                                  \
    } while (0)

static inline int nt_run(const nt_entry *tests, size_t count, int argc, char **argv)
{
    const char *filter = argc > 1 ? argv[1] : NULL;
    size_t i, run = 0, failed = 0;
    nt_disable_crash_dialogs();
    for (i = 0; i < count; i++) {
        if (filter != NULL && strstr(tests[i].name, filter) == NULL) {
            continue;
        }
        nt_failures_current = 0;
        nova_error_clear();
        tests[i].fn();
        run++;
        if (nt_failures_current != 0) {
            failed++;
            fprintf(stderr, "[FAIL] %s\n", tests[i].name);
        } else {
            fprintf(stdout, "[ OK ] %s\n", tests[i].name);
        }
    }
    fprintf(stdout, "%zu test(s), %zu failed, %d check(s)\n", run, failed, nt_checks);
    if (run == 0) {
        fprintf(stderr, "no tests matched the filter\n");
        return 2;
    }
    return failed == 0 ? 0 : 1;
}

#define NOVA_TEST_MAIN(...)                                                          \
    int main(int argc, char **argv)                                                  \
    {                                                                                \
        static const nt_entry nt_tests_[] = {__VA_ARGS__};                           \
        return nt_run(nt_tests_, sizeof(nt_tests_) / sizeof(nt_tests_[0]), argc, argv); \
    }

/* -------------------------------------------------------------------------- */
/* Failure-injecting allocator for out-of-memory path testing.                */
/* -------------------------------------------------------------------------- */

typedef struct nt_fail_alloc {
    long remaining;      /* allocations left before failing; < 0 = never fail */
    long allocations;    /* successful allocations */
    long frees;
    size_t live_bytes;
    size_t peak_bytes;
} nt_fail_alloc;

static inline void *nt_fa_alloc(void *ctx, size_t size, size_t align)
{
    nt_fail_alloc *fa = (nt_fail_alloc *)ctx;
    void *p;
    if (fa->remaining == 0) {
        return NULL;
    }
    p = nova_allocator_alloc(NULL, size, align);
    if (p != NULL) {
        if (fa->remaining > 0) fa->remaining--;
        fa->allocations++;
        fa->live_bytes += size;
        if (fa->live_bytes > fa->peak_bytes) fa->peak_bytes = fa->live_bytes;
    }
    return p;
}

static inline void nt_fa_free(void *ctx, void *ptr, size_t size, size_t align)
{
    nt_fail_alloc *fa = (nt_fail_alloc *)ctx;
    fa->frees++;
    fa->live_bytes -= size;
    nova_allocator_free(NULL, ptr, size, align);
}

/* No realloc: exercises the library's alloc+copy+free fallback. */
static inline nova_allocator nt_fail_allocator(nt_fail_alloc *fa, long fail_after)
{
    nova_allocator a;
    memset(fa, 0, sizeof(*fa));
    fa->remaining = fail_after;
    a.alloc = nt_fa_alloc;
    a.realloc = NULL;
    a.free = nt_fa_free;
    a.ctx = fa;
    return a;
}

#endif /* NOVA_TEST_H */
