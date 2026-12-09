/*
 * libNovaDev - internal helpers shared between modules.
 *
 * NOT part of the public API: nothing declared here is exported from the
 * shared library (no NOVA_API) and names use the reserved "nova__" prefix.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef NOVADEV_INTERNAL_H
#define NOVADEV_INTERNAL_H

/*
 * Feature-test macros. Every library source file includes this header FIRST,
 * before any system header, so that these take effect consistently. The
 * library is compiled as strict ISO C11 (no compiler extensions), so POSIX
 * and platform interfaces must be requested explicitly.
 */
#if defined(__linux__) || defined(__CYGWIN__) || defined(__GNU__)
#  ifndef _GNU_SOURCE
#    define _GNU_SOURCE 1
#  endif
#elif defined(__NetBSD__)
#  ifndef _NETBSD_SOURCE
#    define _NETBSD_SOURCE 1
#  endif
#elif defined(__APPLE__)
#  ifndef _DARWIN_C_SOURCE
#    define _DARWIN_C_SOURCE 1
#  endif
#elif defined(_WIN32)
#  if defined(__MINGW32__) && !defined(__USE_MINGW_ANSI_STDIO)
     /* C99-conforming printf family (%zu, %lld) with the legacy msvcrt. */
#    define __USE_MINGW_ANSI_STDIO 1
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN 1
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX 1
#  endif
#  ifndef _WIN32_WINNT
#    define _WIN32_WINNT 0x0601 /* Windows 7: minimum supported version */
#  endif
#endif

#include "novadev/core.h"
#include "novadev/errors.h"

#include <stdio.h>

#if defined(NOVA_OS_WINDOWS)
#  include <wchar.h>
#endif

/* -------------------------------------------------------------------------- */
/* Thread-local storage                                                       */
/* -------------------------------------------------------------------------- */

#if defined(_MSC_VER) && !defined(__clang__)
#  define NOVA_THREAD_LOCAL __declspec(thread)
#elif defined(__cplusplus)
#  define NOVA_THREAD_LOCAL thread_local
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L && !defined(__STDC_NO_THREADS__)
#  define NOVA_THREAD_LOCAL _Thread_local
#elif defined(NOVA_COMPILER_GNUC_COMPATIBLE) || defined(_MSC_VER)
#  define NOVA_THREAD_LOCAL __thread
#else
#  error "libNovaDev: no thread-local storage support"
#endif

/* -------------------------------------------------------------------------- */
/* One-time initialisation                                                    */
/* -------------------------------------------------------------------------- */

#if defined(NOVA_OS_WINDOWS)
#  include <windows.h>
typedef INIT_ONCE nova__once_flag;
#  define NOVA__ONCE_INIT INIT_ONCE_STATIC_INIT
#else
#  include <pthread.h>
typedef pthread_once_t nova__once_flag;
#  define NOVA__ONCE_INIT PTHREAD_ONCE_INIT
#endif

/** Run fn exactly once across all threads; concurrent callers wait for completion. */
void nova__call_once(nova__once_flag *flag, void (*fn)(void));

/* -------------------------------------------------------------------------- */
/* Strings                                                                    */
/* -------------------------------------------------------------------------- */

/** Allocate a NUL-terminated copy of n bytes of s. Returns NULL on OOM. Free with size n+1. */
char *nova__strndup(const nova_allocator *a, const char *s, size_t n);

/** ASCII-only lowercase conversion (locale-independent). */
static inline char nova__ascii_lower(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

static inline bool nova__ascii_isspace(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

/** Case-insensitive ASCII comparison of s[0..n) against NUL-terminated lit. */
bool nova__ascii_ieq(const char *s, size_t n, const char *lit);

/**
 * Validate UTF-8 (RFC 3629: no overlongs, no surrogates, <= U+10FFFF).
 * @return true if valid; otherwise *bad_offset (optional) receives the offset
 *         of the first invalid byte.
 */
bool nova__utf8_validate(const char *s, size_t n, size_t *bad_offset);

/** Encode a code point as UTF-8 into out (>= 4 bytes). Returns bytes written, 0 if invalid. */
size_t nova__utf8_encode(uint32_t cp, char *out);

/**
 * Parse exactly s[0..n) as int64: optional sign, decimal or 0x/0o/0b prefix,
 * '_' separators between digits. No whitespace.
 * @return NOVA_OK, NOVA_ERR_PARSE or NOVA_ERR_OUT_OF_RANGE (no error recorded).
 */
nova_status nova__parse_int64(const char *s, size_t n, int64_t *out);

/** Like nova__parse_int64 for unsigned values (a '-' sign is rejected). */
nova_status nova__parse_uint64(const char *s, size_t n, uint64_t *out);

/* -------------------------------------------------------------------------- */
/* Hashing                                                                    */
/* -------------------------------------------------------------------------- */

/**
 * Fast non-cryptographic 64-bit hash of n bytes with a seed. Processes 8
 * bytes per step with multiply/xor-shift mixing and a splitmix64
 * finaliser. Not suitable for security purposes.
 */
uint64_t nova__hash64(const void *data, size_t n, uint64_t seed);

/** Final mixing of a 64-bit value (splitmix64 finaliser). */
static inline uint64_t nova__mix64(uint64_t x)
{
    x ^= x >> 30;
    x *= 0xbf58476d1ce4e5b9ull;
    x ^= x >> 27;
    x *= 0x94d049bb133111ebull;
    x ^= x >> 31;
    return x;
}

/**
 * A per-call varying seed for hash tables (mixes a global counter, the
 * address of a stack variable and a clock reading). Hinders accidental
 * worst cases and casual collision attacks; it is NOT a secure random
 * source.
 */
uint64_t nova__hash_seed(void);

/* -------------------------------------------------------------------------- */
/* Mutex (internal; the public threading module arrives in Phase 5)           */
/* -------------------------------------------------------------------------- */

#if defined(NOVA_OS_WINDOWS)
typedef SRWLOCK nova__mutex;
#else
typedef pthread_mutex_t nova__mutex;
#endif

/** Initialise a non-recursive mutex. Returns false on failure. */
bool nova__mutex_init(nova__mutex *m);
void nova__mutex_destroy(nova__mutex *m);
void nova__mutex_lock(nova__mutex *m);
void nova__mutex_unlock(nova__mutex *m);

/* -------------------------------------------------------------------------- */
/* Locale-independent number conversion                                       */
/* -------------------------------------------------------------------------- */

/**
 * Parse exactly s[0..n) as a double using the "C" locale. The whole range
 * must be consumed. Rejects empty input, leading whitespace, "nan"/"inf".
 * @return NOVA_OK, NOVA_ERR_PARSE, NOVA_ERR_OUT_OF_RANGE (overflow) or
 *         NOVA_ERR_OUT_OF_MEMORY (could not create the C locale).
 */
nova_status nova__parse_double(const char *s, size_t n, double *out);

/**
 * Format a finite double with the shortest "%.*g" precision (15..17) that
 * round-trips, using the "C" locale. Returns snprintf-style length, or a
 * negative value on failure. buf should be at least 32 bytes.
 */
int nova__format_double(char *buf, size_t size, double value);

/* -------------------------------------------------------------------------- */
/* Files and platform text                                                    */
/* -------------------------------------------------------------------------- */

/** fopen() taking a UTF-8 path on every platform. Sets errno on failure. */
FILE *nova__fopen(const char *path, const char *mode);

/**
 * Read an entire file into memory allocated from a (NUL-terminated for
 * convenience; *len excludes the NUL). Free with size *len + 1.
 * Records an error on failure.
 */
nova_status nova__read_file(const nova_allocator *a, const char *path, char **data, size_t *len);

#if defined(NOVA_OS_WINDOWS)
/** UTF-8 -> UTF-16. Returns malloc'd string (free with free()), NULL on error. */
wchar_t *nova__utf8_to_wide(const char *s);
/** UTF-16 (len wide chars, or -1 for NUL-terminated) -> UTF-8. malloc'd, NULL on error. */
char *nova__wide_to_utf8(const wchar_t *w, int len, size_t *out_len);
#endif

/* -------------------------------------------------------------------------- */
/* Misc                                                                       */
/* -------------------------------------------------------------------------- */

/** Thread-safe strerror into buf; always NUL-terminates. */
void nova__strerror(int errnum, char *buf, size_t size);

#endif /* NOVADEV_INTERNAL_H */
