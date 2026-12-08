/*
 * Tests: core.h - version, platform detection, macros, checked arithmetic,
 * status codes and the allocator interface.
 */
#include "nova_test.h"

#include <errno.h>
#include <stdint.h>

/* A size no allocator can satisfy, without values valgrind flags as negative. */
#define NT_IMPOSSIBLE_SIZE (sizeof(size_t) >= 8 ? (SIZE_MAX >> 2) : (SIZE_MAX - 4096))

/* ---------------------------------------------------------------- version */

NOVA_TEST(version_matches_headers)
{
    char expect[32];
    NT_CHECK_INT(nova_version(), NOVA_VERSION);
    snprintf(expect, sizeof expect, "%d.%d.%d", NOVA_VERSION_MAJOR, NOVA_VERSION_MINOR, NOVA_VERSION_PATCH);
    NT_CHECK_STR(nova_version_string(), expect);
    NT_CHECK_STR(NOVA_VERSION_STRING, expect);
}

NOVA_TEST(version_encoding)
{
    NT_CHECK_INT(NOVA_VERSION_ENCODE(1, 2, 3), 0x01020003);
    NT_CHECK(NOVA_VERSION_ENCODE(1, 2, 3) < NOVA_VERSION_ENCODE(1, 3, 0));
    NT_CHECK(NOVA_VERSION_ENCODE(1, 255, 65535) < NOVA_VERSION_ENCODE(2, 0, 0));
}

NOVA_TEST(version_compatibility)
{
    NT_CHECK(nova_version_compatible(NOVA_VERSION));
    NT_CHECK(!nova_version_compatible(NOVA_VERSION_ENCODE(NOVA_VERSION_MAJOR + 1, 0, 0)));
    NT_CHECK(!nova_version_compatible(NOVA_VERSION_ENCODE(NOVA_VERSION_MAJOR, NOVA_VERSION_MINOR, NOVA_VERSION_PATCH + 1)));
#if NOVA_VERSION_MAJOR == 0
    /* Pre-1.0: a different minor version is incompatible in both directions. */
    NT_CHECK(!nova_version_compatible(NOVA_VERSION_ENCODE(0, NOVA_VERSION_MINOR + 1, 0)));
#  if NOVA_VERSION_MINOR > 0
    NT_CHECK(!nova_version_compatible(NOVA_VERSION_ENCODE(0, NOVA_VERSION_MINOR - 1, 0)));
#  endif
#endif
}

/* --------------------------------------------------------------- platform */

NOVA_TEST(platform_detection_consistent)
{
    int families = 0;
    nova_platform_info info;
#ifdef NOVA_OS_WINDOWS
    families++;
#endif
#ifdef NOVA_OS_DARWIN
    families++;
#endif
#ifdef NOVA_OS_LINUX
    families++;
#endif
#ifdef NOVA_OS_FREEBSD
    families++;
#endif
#ifdef NOVA_OS_NETBSD
    families++;
#endif
#ifdef NOVA_OS_OPENBSD
    families++;
#endif
#ifdef NOVA_OS_UNIX_OTHER
    families++;
#endif
    NT_CHECK_INT(families, 1);
#if defined(NOVA_OS_WINDOWS) && defined(NOVA_OS_POSIX)
    NT_CHECK(!"windows and posix both defined");
#endif
    NT_CHECK_INT(NOVA_POINTER_BITS, sizeof(void *) * 8);

    NT_CHECK_STATUS(nova_platform_query(NULL), NOVA_ERR_INVALID_ARGUMENT);
    NT_REQUIRE_OK(nova_platform_query(&info));
    NT_CHECK_STR(info.os_name, NOVA_OS_NAME);
    NT_CHECK_STR(info.arch_name, NOVA_ARCH_NAME);
    NT_CHECK(info.compiler_name != NULL && info.compiler_name[0] != '\0');
    NT_CHECK_INT(info.pointer_bits, NOVA_POINTER_BITS);
    NT_CHECK(info.cpu_count >= 1);
    NT_CHECK(info.page_size >= 512 && nova_is_power_of_two(info.page_size));
    NT_CHECK((info.features & NOVA_FEATURE_THREADS) != 0);
    NT_CHECK(((info.features & NOVA_FEATURE_STACKTRACE) != 0) == nova_stacktrace_supported());
    {
        /* Runtime byte order must match the compile-time macro. */
        uint32_t probe = 1;
        unsigned char first;
        memcpy(&first, &probe, 1);
        NT_CHECK(info.little_endian == (first == 1));
    }
}

/* ----------------------------------------------------------------- macros */

struct nt_outer {
    int a;
    double member;
};

NOVA_TEST(utility_macros)
{
    int arr[7];
    struct nt_outer o;
    double *m = &o.member;
    NT_CHECK_INT(NOVA_ARRAY_SIZE(arr), 7);
    NT_CHECK_INT(NOVA_MIN(3, 5), 3);
    NT_CHECK_INT(NOVA_MAX(3, 5), 5);
    NT_CHECK_INT(NOVA_CLAMP(10, 0, 5), 5);
    NT_CHECK_INT(NOVA_CLAMP(-1, 0, 5), 0);
    NT_CHECK_INT(NOVA_CLAMP(3, 0, 5), 3);
    NT_CHECK(NOVA_CONTAINER_OF(m, struct nt_outer, member) == &o);
    NT_CHECK_STR(NOVA_STRINGIFY(NOVA_VERSION_MAJOR), "0");
    NOVA_STATIC_ASSERT(sizeof(uint32_t) == 4, "uint32_t must be 4 bytes");
    NT_CHECK(NOVA_LIKELY(1));
    NT_CHECK(!NOVA_UNLIKELY(0));
    NT_CHECK(NOVA_DEFAULT_ALIGNMENT >= sizeof(void *));
    NT_CHECK(nova_is_power_of_two(NOVA_DEFAULT_ALIGNMENT));
}

NOVA_TEST(checked_arithmetic)
{
    size_t r = 0;
    NT_CHECK(!nova_size_add_overflow(1, 2, &r) && r == 3);
    NT_CHECK(nova_size_add_overflow(SIZE_MAX, 1, &r));
    NT_CHECK(!nova_size_add_overflow(SIZE_MAX - 1, 1, &r) && r == SIZE_MAX);
    NT_CHECK(!nova_size_mul_overflow(0, SIZE_MAX, &r) && r == 0);
    NT_CHECK(!nova_size_mul_overflow(SIZE_MAX, 1, &r) && r == SIZE_MAX);
    NT_CHECK(nova_size_mul_overflow(SIZE_MAX / 2 + 1, 2, &r));
    NT_CHECK(!nova_size_mul_overflow(1u << 10, 1u << 10, &r) && r == (1u << 20));

    NT_CHECK(!nova_is_power_of_two(0));
    NT_CHECK(nova_is_power_of_two(1));
    NT_CHECK(nova_is_power_of_two(64));
    NT_CHECK(!nova_is_power_of_two(65));
    NT_CHECK(nova_is_power_of_two((size_t)1 << (sizeof(size_t) * 8 - 1)));

    NT_CHECK(!nova_size_align_up(0, 16, &r) && r == 0);
    NT_CHECK(!nova_size_align_up(1, 16, &r) && r == 16);
    NT_CHECK(!nova_size_align_up(16, 16, &r) && r == 16);
    NT_CHECK(!nova_size_align_up(17, 16, &r) && r == 32);
    NT_CHECK(nova_size_align_up(SIZE_MAX, 16, &r));
    NT_CHECK(nova_size_align_up(SIZE_MAX - 14, 16, &r));
    NT_CHECK(!nova_size_align_up(SIZE_MAX - 15, 16, &r) && r == SIZE_MAX - 15);
}

/* ----------------------------------------------------------------- status */

NOVA_TEST(status_names_and_descriptions)
{
    int v, valid = 0;
    NT_CHECK_STR(nova_status_name(NOVA_OK), "NOVA_OK");
    NT_CHECK_STR(nova_status_name(NOVA_ERR_OUT_OF_MEMORY), "NOVA_ERR_OUT_OF_MEMORY");
    NT_CHECK_STR(nova_status_name(NOVA_ERR_CRYPTO), "NOVA_ERR_CRYPTO");
    NT_CHECK_STR(nova_status_describe(NOVA_ERR_NOT_FOUND), "not found");
    NT_CHECK_STR(nova_status_name((nova_status)9999), "NOVA_ERR_UNRECOGNIZED");
    NT_CHECK_STR(nova_status_name((nova_status)-1), "NOVA_ERR_UNRECOGNIZED");
    NT_CHECK(nova_status_describe((nova_status)9999) != NULL);
    NT_CHECK(!nova_status_is_valid((nova_status)9999));
    NT_CHECK(!nova_status_is_valid((nova_status)16)); /* gap in numbering */

    /* Every valid code has a distinct, well-formed name and a description. */
    for (v = -10; v < 200; v++) {
        nova_status s = (nova_status)v;
        if (!nova_status_is_valid(s)) {
            NT_CHECK_STR(nova_status_name(s), "NOVA_ERR_UNRECOGNIZED");
            continue;
        }
        valid++;
        NT_CHECK(strncmp(nova_status_name(s), "NOVA_", 5) == 0);
        NT_CHECK(strlen(nova_status_describe(s)) > 0);
    }
    NT_CHECK_INT(valid, 45);
}

NOVA_TEST(status_values_are_stable)
{
    /* ABI: these numbers must never change. */
    NT_CHECK_INT(NOVA_OK, 0);
    NT_CHECK_INT(NOVA_ERR_UNKNOWN, 1);
    NT_CHECK_INT(NOVA_ERR_INVALID_ARGUMENT, 2);
    NT_CHECK_INT(NOVA_ERR_OUT_OF_MEMORY, 3);
    NT_CHECK_INT(NOVA_ERR_INTEGRITY, 15);
    NT_CHECK_INT(NOVA_ERR_END_OF_STREAM, 20);
    NT_CHECK_INT(NOVA_ERR_DEADLOCK, 26);
    NT_CHECK_INT(NOVA_ERR_IO, 40);
    NT_CHECK_INT(NOVA_ERR_BROKEN_PIPE, 49);
    NT_CHECK_INT(NOVA_ERR_CONNECTION_REFUSED, 60);
    NT_CHECK_INT(NOVA_ERR_TLS, 70);
    NT_CHECK_INT(NOVA_ERR_CRYPTO, 80);
}

NOVA_TEST(status_retryable)
{
    NT_CHECK(nova_status_is_retryable(NOVA_ERR_TIMEOUT));
    NT_CHECK(nova_status_is_retryable(NOVA_ERR_WOULD_BLOCK));
    NT_CHECK(nova_status_is_retryable(NOVA_ERR_INTERRUPTED));
    NT_CHECK(nova_status_is_retryable(NOVA_ERR_BUSY));
    NT_CHECK(!nova_status_is_retryable(NOVA_OK));
    NT_CHECK(!nova_status_is_retryable(NOVA_ERR_OUT_OF_MEMORY));
    NT_CHECK(!nova_status_is_retryable((nova_status)9999));
}

NOVA_TEST(status_from_errno)
{
    NT_CHECK_INT(nova_status_from_errno(0), NOVA_OK);
    NT_CHECK_INT(nova_status_from_errno(ENOMEM), NOVA_ERR_OUT_OF_MEMORY);
    NT_CHECK_INT(nova_status_from_errno(EINVAL), NOVA_ERR_INVALID_ARGUMENT);
    NT_CHECK_INT(nova_status_from_errno(ENOENT), NOVA_ERR_NOT_FOUND);
    NT_CHECK_INT(nova_status_from_errno(EEXIST), NOVA_ERR_ALREADY_EXISTS);
    NT_CHECK_INT(nova_status_from_errno(EACCES), NOVA_ERR_PERMISSION_DENIED);
    NT_CHECK_INT(nova_status_from_errno(EPERM), NOVA_ERR_PERMISSION_DENIED);
    NT_CHECK_INT(nova_status_from_errno(ERANGE), NOVA_ERR_OUT_OF_RANGE);
    NT_CHECK_INT(nova_status_from_errno(EINTR), NOVA_ERR_INTERRUPTED);
    NT_CHECK_INT(nova_status_from_errno(EAGAIN), NOVA_ERR_WOULD_BLOCK);
    NT_CHECK_INT(nova_status_from_errno(EISDIR), NOVA_ERR_IS_DIRECTORY);
    NT_CHECK_INT(nova_status_from_errno(ENOTDIR), NOVA_ERR_NOT_DIRECTORY);
    NT_CHECK_INT(nova_status_from_errno(ENOSPC), NOVA_ERR_NO_SPACE);
    NT_CHECK_INT(nova_status_from_errno(EPIPE), NOVA_ERR_BROKEN_PIPE);
    NT_CHECK_INT(nova_status_from_errno(EILSEQ), NOVA_ERR_ENCODING);
#ifdef ETIMEDOUT
    NT_CHECK_INT(nova_status_from_errno(ETIMEDOUT), NOVA_ERR_TIMEOUT);
#endif
#ifdef ECONNREFUSED
    NT_CHECK_INT(nova_status_from_errno(ECONNREFUSED), NOVA_ERR_CONNECTION_REFUSED);
#endif
#ifdef ECONNRESET
    NT_CHECK_INT(nova_status_from_errno(ECONNRESET), NOVA_ERR_CONNECTION_RESET);
#endif
#ifdef EWOULDBLOCK
    NT_CHECK_INT(nova_status_from_errno(EWOULDBLOCK), NOVA_ERR_WOULD_BLOCK);
#endif
    NT_CHECK_INT(nova_status_from_errno(-12345), NOVA_ERR_UNKNOWN);
    NT_CHECK_INT(nova_status_from_errno(987654), NOVA_ERR_UNKNOWN);
}

NOVA_TEST(status_from_win32)
{
    NT_CHECK_INT(nova_status_from_win32(0), NOVA_OK);
    NT_CHECK_INT(nova_status_from_win32(2), NOVA_ERR_NOT_FOUND);       /* FILE_NOT_FOUND */
    NT_CHECK_INT(nova_status_from_win32(5), NOVA_ERR_PERMISSION_DENIED);
    NT_CHECK_INT(nova_status_from_win32(8), NOVA_ERR_OUT_OF_MEMORY);
    NT_CHECK_INT(nova_status_from_win32(38), NOVA_ERR_END_OF_STREAM);
    NT_CHECK_INT(nova_status_from_win32(109), NOVA_ERR_BROKEN_PIPE);
    NT_CHECK_INT(nova_status_from_win32(183), NOVA_ERR_ALREADY_EXISTS);
    NT_CHECK_INT(nova_status_from_win32(10035), NOVA_ERR_WOULD_BLOCK); /* WSAEWOULDBLOCK */
    NT_CHECK_INT(nova_status_from_win32(10061), NOVA_ERR_CONNECTION_REFUSED);
    NT_CHECK_INT(nova_status_from_win32(11001), NOVA_ERR_HOST_NOT_FOUND);
    NT_CHECK_INT(nova_status_from_win32(0xFFFFFFFFu), NOVA_ERR_UNKNOWN);
}

/* -------------------------------------------------------------- allocator */

NOVA_TEST(system_allocator_basic)
{
    const nova_allocator *sys = nova_allocator_system();
    unsigned char *p;
    size_t i;
    NT_REQUIRE(sys != NULL && sys->alloc != NULL && sys->free != NULL);
    NT_CHECK(nova_allocator_system() == sys);

    p = (unsigned char *)nova_allocator_alloc(NULL, 100, 0);
    NT_REQUIRE(p != NULL);
    NT_CHECK(((uintptr_t)p % NOVA_DEFAULT_ALIGNMENT) == 0);
    for (i = 0; i < 100; i++) p[i] = (unsigned char)i;
    p = (unsigned char *)nova_allocator_realloc(NULL, p, 100, 10000, 0);
    NT_REQUIRE(p != NULL);
    for (i = 0; i < 100; i++) NT_CHECK(p[i] == (unsigned char)i);
    p = (unsigned char *)nova_allocator_realloc(sys, p, 10000, 50, 0);
    NT_REQUIRE(p != NULL);
    for (i = 0; i < 50; i++) NT_CHECK(p[i] == (unsigned char)i);
    nova_allocator_free(sys, p, 50, 0);
    nova_allocator_free(sys, NULL, 0, 0); /* no-op */
}

NOVA_TEST(system_allocator_invalid_requests)
{
    void *p;
    size_t huge = SIZE_MAX / 2 + 1;
    NT_CHECK(nova_allocator_alloc(NULL, 0, 0) == NULL);
    NT_CHECK(nova_allocator_alloc(NULL, 16, 3) == NULL);   /* not a power of two */
    NT_CHECK(nova_allocator_alloc(NULL, 16, 48) == NULL);
    NT_CHECK(nova_allocator_calloc(NULL, 0, 8, 0) == NULL);
    NT_CHECK(nova_allocator_calloc(NULL, huge, 4, 0) == NULL); /* overflow */
    NT_CHECK(nova_allocator_calloc(NULL, 4, 4, 5) == NULL);
    NT_CHECK(nova_allocator_alloc(NULL, NT_IMPOSSIBLE_SIZE, 0) == NULL); /* cannot be satisfied */
    /* realloc to 0 frees and returns NULL. */
    p = nova_allocator_alloc(NULL, 32, 0);
    NT_REQUIRE(p != NULL);
    NT_CHECK(nova_allocator_realloc(NULL, p, 32, 0, 0) == NULL);
    /* realloc of NULL behaves like alloc. */
    p = nova_allocator_realloc(NULL, NULL, 0, 24, 0);
    NT_REQUIRE(p != NULL);
    /* failed realloc leaves the block valid. */
    NT_CHECK(nova_allocator_realloc(NULL, p, 24, NT_IMPOSSIBLE_SIZE, 0) == NULL);
    memset(p, 0xAB, 24);
    nova_allocator_free(NULL, p, 24, 0);
}

NOVA_TEST(system_allocator_alignment)
{
    size_t align;
    for (align = 1; align <= 8192; align *= 2) {
        unsigned char *p = (unsigned char *)nova_allocator_alloc(NULL, 33, align);
        unsigned char *z;
        size_t i;
        NT_REQUIRE(p != NULL);
        NT_CHECK(((uintptr_t)p % align) == 0);
        memset(p, 0x5A, 33);
        p = (unsigned char *)nova_allocator_realloc(NULL, p, 33, 5000, align);
        NT_REQUIRE(p != NULL);
        NT_CHECK(((uintptr_t)p % align) == 0);
        for (i = 0; i < 33; i++) NT_CHECK(p[i] == 0x5A);
        nova_allocator_free(NULL, p, 5000, align);

        z = (unsigned char *)nova_allocator_calloc(NULL, 10, 7, align);
        NT_REQUIRE(z != NULL);
        NT_CHECK(((uintptr_t)z % align) == 0);
        for (i = 0; i < 70; i++) NT_CHECK(z[i] == 0);
        nova_allocator_free(NULL, z, 70, align);
    }
}

/* A counting allocator with a realloc callback. */
typedef struct nt_counting {
    int allocs, reallocs, frees;
    size_t last_free_size, last_free_align;
} nt_counting;

static void *nt_c_alloc(void *ctx, size_t size, size_t align)
{
    ((nt_counting *)ctx)->allocs++;
    return nova_allocator_alloc(NULL, size, align);
}
static void *nt_c_realloc(void *ctx, void *ptr, size_t old_size, size_t new_size, size_t align)
{
    ((nt_counting *)ctx)->reallocs++;
    return nova_allocator_realloc(NULL, ptr, old_size, new_size, align);
}
static void nt_c_free(void *ctx, void *ptr, size_t size, size_t align)
{
    nt_counting *c = (nt_counting *)ctx;
    c->frees++;
    c->last_free_size = size;
    c->last_free_align = align;
    nova_allocator_free(NULL, ptr, size, align);
}

NOVA_TEST(custom_allocator_dispatch)
{
    nt_counting c;
    nova_allocator a;
    void *p;
    memset(&c, 0, sizeof c);
    a.alloc = nt_c_alloc;
    a.realloc = nt_c_realloc;
    a.free = nt_c_free;
    a.ctx = &c;

    p = nova_allocator_alloc(&a, 10, 0);
    NT_REQUIRE(p != NULL);
    p = nova_allocator_realloc(&a, p, 10, 20, 0);
    NT_REQUIRE(p != NULL);
    nova_allocator_free(&a, p, 20, 0);
    NT_CHECK_INT(c.allocs, 1);
    NT_CHECK_INT(c.reallocs, 1);
    NT_CHECK_INT(c.frees, 1);
    NT_CHECK_INT(c.last_free_size, 20);
    NT_CHECK_INT(c.last_free_align, NOVA_DEFAULT_ALIGNMENT); /* 0 normalised */

    /* calloc through a custom allocator zeroes memory. */
    {
        unsigned char *z = (unsigned char *)nova_allocator_calloc(&a, 4, 4, 64);
        int i, nonzero = 0;
        NT_REQUIRE(z != NULL);
        for (i = 0; i < 16; i++) nonzero |= z[i];
        NT_CHECK_INT(nonzero, 0);
        nova_allocator_free(&a, z, 16, 64);
        NT_CHECK_INT(c.last_free_align, 64);
    }
}

NOVA_TEST(custom_allocator_without_realloc)
{
    nt_fail_alloc fa;
    nova_allocator a = nt_fail_allocator(&fa, -1);
    char *p = (char *)nova_allocator_alloc(&a, 8, 0);
    NT_REQUIRE(p != NULL);
    memcpy(p, "abcdefg", 8);
    p = (char *)nova_allocator_realloc(&a, p, 8, 64, 0);
    NT_REQUIRE(p != NULL);
    NT_CHECK_STR(p, "abcdefg");
    p = (char *)nova_allocator_realloc(&a, p, 64, 4, 0); /* shrink copies prefix */
    NT_REQUIRE(p != NULL);
    NT_CHECK(memcmp(p, "abcd", 4) == 0);
    nova_allocator_free(&a, p, 4, 0);
    NT_CHECK_INT(fa.allocations, 3);
    NT_CHECK_INT(fa.frees, 3);
    NT_CHECK_INT(fa.live_bytes, 0);

    /* Failure during fallback realloc keeps the original block. */
    a = nt_fail_allocator(&fa, 1);
    p = (char *)nova_allocator_alloc(&a, 8, 0);
    NT_REQUIRE(p != NULL);
    memcpy(p, "keepme!", 8);
    NT_CHECK(nova_allocator_realloc(&a, p, 8, 128, 0) == NULL);
    NT_CHECK_STR(p, "keepme!");
    nova_allocator_free(&a, p, 8, 0);
    NT_CHECK_INT(fa.live_bytes, 0);
}

NOVA_TEST_MAIN(
    NT_ENTRY(version_matches_headers),
    NT_ENTRY(version_encoding),
    NT_ENTRY(version_compatibility),
    NT_ENTRY(platform_detection_consistent),
    NT_ENTRY(utility_macros),
    NT_ENTRY(checked_arithmetic),
    NT_ENTRY(status_names_and_descriptions),
    NT_ENTRY(status_values_are_stable),
    NT_ENTRY(status_retryable),
    NT_ENTRY(status_from_errno),
    NT_ENTRY(status_from_win32),
    NT_ENTRY(system_allocator_basic),
    NT_ENTRY(system_allocator_invalid_requests),
    NT_ENTRY(system_allocator_alignment),
    NT_ENTRY(custom_allocator_dispatch),
    NT_ENTRY(custom_allocator_without_realloc))
