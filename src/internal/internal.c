/*
 * libNovaDev - internal helpers (see nova_internal.h).
 *
 * SPDX-License-Identifier: MIT
 */
#include "nova_internal.h"

#include <errno.h>
#include <float.h>
#include <limits.h>
#include <locale.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if defined(NOVA_OS_DARWIN) || defined(NOVA_OS_FREEBSD)
#  include <xlocale.h>
#endif

/* ========================================================================== */
/* Once                                                                       */
/* ========================================================================== */

#if defined(NOVA_OS_WINDOWS)
static BOOL CALLBACK nova__once_trampoline(PINIT_ONCE once, PVOID param, PVOID *ctx)
{
    void (*fn)(void);
    NOVA_UNUSED(once);
    NOVA_UNUSED(ctx);
    /* Function pointers cannot portably be stored in void*; the caller passes
     * the address of a function-pointer variable instead. */
    memcpy(&fn, param, sizeof(fn));
    fn();
    return TRUE;
}

void nova__call_once(nova__once_flag *flag, void (*fn)(void))
{
    InitOnceExecuteOnce(flag, nova__once_trampoline, (PVOID)&fn, NULL);
}
#else
void nova__call_once(nova__once_flag *flag, void (*fn)(void))
{
    /* pthread_once only fails for invalid arguments, which cannot happen here. */
    (void)pthread_once(flag, fn);
}
#endif

/* ========================================================================== */
/* Strings                                                                    */
/* ========================================================================== */

char *nova__strndup(const nova_allocator *a, const char *s, size_t n)
{
    size_t total;
    char *p;
    if (nova_size_add_overflow(n, 1, &total)) {
        return NULL;
    }
    p = (char *)nova_allocator_alloc(a, total, 1);
    if (p == NULL) {
        return NULL;
    }
    if (n > 0) {
        memcpy(p, s, n);
    }
    p[n] = '\0';
    return p;
}

bool nova__ascii_ieq(const char *s, size_t n, const char *lit)
{
    size_t i;
    for (i = 0; i < n; i++) {
        if (lit[i] == '\0' || nova__ascii_lower(s[i]) != nova__ascii_lower(lit[i])) {
            return false;
        }
    }
    return lit[n] == '\0';
}

bool nova__utf8_validate(const char *str, size_t n, size_t *bad_offset)
{
    const unsigned char *s = (const unsigned char *)str;
    size_t i = 0;
    while (i < n) {
        unsigned c = s[i];
        size_t need;
        uint32_t cp, min;
        size_t k;
        if (c < 0x80) {
            i++;
            continue;
        }
        if (c >= 0xC2 && c <= 0xDF) {
            need = 1;
            cp = c & 0x1F;
            min = 0x80;
        } else if (c >= 0xE0 && c <= 0xEF) {
            need = 2;
            cp = c & 0x0F;
            min = 0x800;
        } else if (c >= 0xF0 && c <= 0xF4) {
            need = 3;
            cp = c & 0x07;
            min = 0x10000;
        } else {
            goto bad; /* continuation byte, 0xC0/0xC1 overlong lead, or > 0xF4 */
        }
        if (n - i <= need) {
            goto bad; /* truncated sequence */
        }
        for (k = 1; k <= need; k++) {
            unsigned cc = s[i + k];
            if ((cc & 0xC0) != 0x80) {
                goto bad;
            }
            cp = (cp << 6) | (cc & 0x3F);
        }
        if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
            goto bad;
        }
        i += need + 1;
        continue;
    bad:
        if (bad_offset != NULL) {
            *bad_offset = i;
        }
        return false;
    }
    return true;
}

size_t nova__utf8_encode(uint32_t cp, char *out)
{
    unsigned char *o = (unsigned char *)out;
    if (cp < 0x80) {
        o[0] = (unsigned char)cp;
        return 1;
    }
    if (cp < 0x800) {
        o[0] = (unsigned char)(0xC0 | (cp >> 6));
        o[1] = (unsigned char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp >= 0xD800 && cp <= 0xDFFF) {
        return 0;
    }
    if (cp < 0x10000) {
        o[0] = (unsigned char)(0xE0 | (cp >> 12));
        o[1] = (unsigned char)(0x80 | ((cp >> 6) & 0x3F));
        o[2] = (unsigned char)(0x80 | (cp & 0x3F));
        return 3;
    }
    if (cp <= 0x10FFFF) {
        o[0] = (unsigned char)(0xF0 | (cp >> 18));
        o[1] = (unsigned char)(0x80 | ((cp >> 12) & 0x3F));
        o[2] = (unsigned char)(0x80 | ((cp >> 6) & 0x3F));
        o[3] = (unsigned char)(0x80 | (cp & 0x3F));
        return 4;
    }
    return 0;
}

/* ========================================================================== */
/* Integer parsing                                                            */
/* ========================================================================== */

static int nova__digit_value(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'z') return c - 'a' + 10;
    if (c >= 'A' && c <= 'Z') return c - 'A' + 10;
    return 99;
}

/* Parse the magnitude after an optional sign has been consumed. */
static nova_status nova__parse_magnitude(const char *s, size_t n, size_t i, uint64_t limit, uint64_t *out)
{
    unsigned base = 10;
    uint64_t acc = 0;
    bool any = false, last_was_digit = false, overflow = false;
    uint64_t cutoff;
    unsigned cutlim;

    if (n - i >= 2 && s[i] == '0') {
        char p = nova__ascii_lower(s[i + 1]);
        if (p == 'x') base = 16;
        else if (p == 'o') base = 8;
        else if (p == 'b') base = 2;
        if (base != 10) {
            i += 2;
        }
    }
    /* acc * base + d <= limit  <=>  acc < cutoff || (acc == cutoff && d <= cutlim) */
    cutoff = limit / base;
    cutlim = (unsigned)(limit % base);
    for (; i < n; i++) {
        int d;
        if (s[i] == '_') {
            /* Separators only between digits. */
            if (!last_was_digit || i + 1 >= n) {
                return NOVA_ERR_PARSE;
            }
            last_was_digit = false;
            continue;
        }
        d = nova__digit_value(s[i]);
        if (d >= (int)base) {
            return NOVA_ERR_PARSE;
        }
        /* Keep scanning after an overflow so that syntax errors win. */
        if (overflow || acc > cutoff || (acc == cutoff && (unsigned)d > cutlim)) {
            overflow = true;
        } else {
            acc = acc * base + (uint64_t)d;
        }
        any = true;
        last_was_digit = true;
    }
    if (!any || !last_was_digit) {
        return NOVA_ERR_PARSE;
    }
    if (overflow) {
        return NOVA_ERR_OUT_OF_RANGE;
    }
    *out = acc;
    return NOVA_OK;
}

nova_status nova__parse_int64(const char *s, size_t n, int64_t *out)
{
    size_t i = 0;
    bool neg = false;
    uint64_t acc = 0;
    nova_status st;

    if (i < n && (s[i] == '+' || s[i] == '-')) {
        neg = s[i] == '-';
        i++;
    }
    st = nova__parse_magnitude(s, n, i, neg ? (uint64_t)INT64_MAX + 1u : (uint64_t)INT64_MAX, &acc);
    if (st != NOVA_OK) {
        return st;
    }
    if (neg) {
        /* acc <= 2^63; compute -acc without signed overflow. */
        *out = acc == (uint64_t)INT64_MAX + 1u ? INT64_MIN : -(int64_t)acc;
    } else {
        *out = (int64_t)acc;
    }
    return NOVA_OK;
}

nova_status nova__parse_uint64(const char *s, size_t n, uint64_t *out)
{
    size_t i = 0;
    if (i < n && s[i] == '+') {
        i++;
    }
    return nova__parse_magnitude(s, n, i, UINT64_MAX, out);
}

/* ========================================================================== */
/* Hashing                                                                    */
/* ========================================================================== */

static uint64_t nova__load64(const unsigned char *p)
{
    uint64_t v;
    memcpy(&v, p, 8); /* native byte order: hashes are not portable across endianness */
    return v;
}

#if defined(_MSC_VER) && defined(_M_X64) && !defined(__clang__)
#  include <intrin.h>
#  pragma intrinsic(_umul128)
#endif

/* 64x64 -> 128-bit multiply, folded with xor. The native and portable
 * versions compute identical results. */
static uint64_t nova__mum(uint64_t a, uint64_t b)
{
#if defined(__SIZEOF_INT128__)
    __extension__ typedef unsigned __int128 nova__u128;
    nova__u128 r = (nova__u128)a * b;
    return (uint64_t)r ^ (uint64_t)(r >> 64);
#elif defined(_MSC_VER) && defined(_M_X64) && !defined(__clang__)
    uint64_t hi, lo = _umul128(a, b, &hi);
    return lo ^ hi;
#else
    uint64_t a_lo = a & 0xFFFFFFFFu, a_hi = a >> 32;
    uint64_t b_lo = b & 0xFFFFFFFFu, b_hi = b >> 32;
    uint64_t p0 = a_lo * b_lo, p1 = a_lo * b_hi, p2 = a_hi * b_lo, p3 = a_hi * b_hi;
    uint64_t mid = (p0 >> 32) + (p1 & 0xFFFFFFFFu) + (p2 & 0xFFFFFFFFu);
    uint64_t lo = (p0 & 0xFFFFFFFFu) | (mid << 32);
    uint64_t hi = p3 + (p1 >> 32) + (p2 >> 32) + (mid >> 32);
    return lo ^ hi;
#endif
}

uint64_t nova__hash64(const void *data, size_t n, uint64_t seed)
{
    static const uint64_t k0 = 0xa0761d6478bd642full, k1 = 0xe7037ed1a0b428dbull, k2 = 0x8ebc6af09c88c6e3ull;
    const unsigned char *p = (const unsigned char *)data;
    uint64_t h = seed ^ nova__mum(seed ^ k0, (uint64_t)n ^ k1);
    size_t left = n;

    while (left >= 16) {
        h = nova__mum(nova__load64(p) ^ k1 ^ h, nova__load64(p + 8) ^ k2);
        p += 16;
        left -= 16;
    }
    if (left >= 8) {
        h = nova__mum(nova__load64(p) ^ k1 ^ h, k2 ^ (uint64_t)left);
        p += 8;
        left -= 8;
    }
    if (left > 0) {
        uint64_t tail = 0;
        size_t k;
        for (k = 0; k < left; k++) {
            tail |= (uint64_t)p[k] << (8 * k);
        }
        h = nova__mum(tail ^ k2 ^ h, k0 ^ (uint64_t)left);
    }
    return nova__mix64(h ^ (uint64_t)n);
}

static nova__once_flag nova__seed_once = NOVA__ONCE_INIT;
static nova__mutex nova__seed_lock;
static uint64_t nova__seed_counter;

static void nova__seed_init(void)
{
    (void)nova__mutex_init(&nova__seed_lock);
}

uint64_t nova__hash_seed(void)
{
    int local = 0;
    uint64_t c, t;
    nova__call_once(&nova__seed_once, nova__seed_init);
    nova__mutex_lock(&nova__seed_lock);
    c = ++nova__seed_counter;
    nova__mutex_unlock(&nova__seed_lock);
    t = (uint64_t)clock() ^ ((uint64_t)time(NULL) << 20);
    return nova__mix64(c * 0x9E3779B97F4A7C15ull ^ (uint64_t)(uintptr_t)&local ^ nova__mix64(t));
}

/* ========================================================================== */
/* Mutex                                                                      */
/* ========================================================================== */

#if defined(NOVA_OS_WINDOWS)
bool nova__mutex_init(nova__mutex *m)
{
    InitializeSRWLock(m);
    return true;
}
void nova__mutex_destroy(nova__mutex *m)
{
    NOVA_UNUSED(m); /* SRW locks need no destruction */
}
void nova__mutex_lock(nova__mutex *m)
{
    AcquireSRWLockExclusive(m);
}
void nova__mutex_unlock(nova__mutex *m)
{
    ReleaseSRWLockExclusive(m);
}
#else
bool nova__mutex_init(nova__mutex *m)
{
    return pthread_mutex_init(m, NULL) == 0;
}
void nova__mutex_destroy(nova__mutex *m)
{
    (void)pthread_mutex_destroy(m);
}
void nova__mutex_lock(nova__mutex *m)
{
    /* Fails only on misuse (EDEADLK/EINVAL); that is a library bug. */
    if (pthread_mutex_lock(m) != 0) {
        abort();
    }
}
void nova__mutex_unlock(nova__mutex *m)
{
    if (pthread_mutex_unlock(m) != 0) {
        abort();
    }
}
#endif

/* ========================================================================== */
/* Locale-independent numbers                                                 */
/* ========================================================================== */

#if defined(NOVA_OS_WINDOWS)
static _locale_t nova__c_locale;
#else
static locale_t nova__c_locale;
#endif
static nova__once_flag nova__c_locale_once = NOVA__ONCE_INIT;

/* The "C" locale object is created once and never modified afterwards; it is
 * intentionally never freed (it lives for the whole process). */
static void nova__c_locale_init(void)
{
#if defined(NOVA_OS_WINDOWS)
    nova__c_locale = _create_locale(LC_NUMERIC, "C");
#else
    nova__c_locale = newlocale(LC_NUMERIC_MASK, "C", (locale_t)0);
#endif
}

static bool nova__c_locale_get(void)
{
    nova__call_once(&nova__c_locale_once, nova__c_locale_init);
    return nova__c_locale != 0;
}

nova_status nova__parse_double(const char *s, size_t n, double *out)
{
    char stack_buf[64];
    char *buf = stack_buf;
    char *end = NULL;
    double v;
    size_t i;
    int saved_errno;
    nova_status st = NOVA_OK;

    if (n == 0) {
        return NOVA_ERR_PARSE;
    }
    /* Restrict the accepted syntax to plain decimal / exponent notation:
     * strtod would also accept hex floats, "inf", "nan" and leading space. */
    for (i = 0; i < n; i++) {
        char c = s[i];
        if (!((c >= '0' && c <= '9') || c == '.' || c == 'e' || c == 'E' || c == '+' || c == '-')) {
            return NOVA_ERR_PARSE;
        }
    }
    if (!nova__c_locale_get()) {
        return NOVA_ERR_OUT_OF_MEMORY;
    }
    if (n >= sizeof(stack_buf)) {
        buf = (char *)malloc(n + 1);
        if (buf == NULL) {
            return NOVA_ERR_OUT_OF_MEMORY;
        }
    }
    memcpy(buf, s, n);
    buf[n] = '\0';

    saved_errno = errno;
    errno = 0;
#if defined(NOVA_OS_WINDOWS)
    v = _strtod_l(buf, &end, nova__c_locale);
#else
    {
        locale_t old = uselocale(nova__c_locale);
        v = strtod(buf, &end);
        (void)uselocale(old);
    }
#endif
    if (end != buf + n) {
        st = NOVA_ERR_PARSE;
    } else if (errno == ERANGE && (v == HUGE_VAL || v == -HUGE_VAL)) {
        st = NOVA_ERR_OUT_OF_RANGE;
    } else {
        /* Underflow to a subnormal/zero is accepted: the closest value is returned. */
        *out = v;
    }
    errno = saved_errno;
    if (buf != stack_buf) {
        free(buf);
    }
    return st;
}

static int nova__snprintf_c(char *buf, size_t size, int precision, double value)
{
#if defined(NOVA_OS_WINDOWS)
    return _snprintf_l(buf, size, "%.*g", nova__c_locale, precision, value);
#else
    int r;
    locale_t old = uselocale(nova__c_locale);
    r = snprintf(buf, size, "%.*g", precision, value);
    (void)uselocale(old);
    return r;
#endif
}

int nova__format_double(char *buf, size_t size, double value)
{
    int precision;
    int r = -1;
    char tmp[40];

    /* Finite check without isfinite(): some C libraries implement it via
     * float conversions that trigger -Wfloat-conversion. NaN fails both. */
    if (!(value >= -DBL_MAX && value <= DBL_MAX) || !nova__c_locale_get()) {
        return -1;
    }
    for (precision = 15; precision <= 17; precision++) {
        double back = 0.0;
        r = nova__snprintf_c(tmp, sizeof(tmp), precision, value);
        if (r < 0 || (size_t)r >= sizeof(tmp)) {
            return -1;
        }
        if (nova__parse_double(tmp, (size_t)r, &back) == NOVA_OK && back == value) {
            break;
        }
    }
    if (precision > 17) {
        precision = 17;
        r = nova__snprintf_c(tmp, sizeof(tmp), precision, value);
    }
    if (size > 0) {
        size_t copy = (size_t)r < size ? (size_t)r : size - 1;
        memcpy(buf, tmp, copy);
        buf[copy] = '\0';
    }
    return r;
}

/* ========================================================================== */
/* Files and platform text                                                    */
/* ========================================================================== */

#if defined(NOVA_OS_WINDOWS)
wchar_t *nova__utf8_to_wide(const char *s)
{
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    wchar_t *w;
    if (n <= 0) {
        return NULL;
    }
    w = (wchar_t *)malloc((size_t)n * sizeof(wchar_t));
    if (w == NULL) {
        return NULL;
    }
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, n) != n) {
        free(w);
        return NULL;
    }
    return w;
}

char *nova__wide_to_utf8(const wchar_t *w, int len, size_t *out_len)
{
    int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, w, len, NULL, 0, NULL, NULL);
    char *s;
    size_t alloc_n;
    if (n < 0 || (n == 0 && len != 0)) {
        return NULL;
    }
    /* With len == -1 the result includes the NUL; otherwise add room for one. */
    alloc_n = (size_t)n + (len == -1 ? 0u : 1u);
    if (alloc_n == 0) {
        alloc_n = 1;
    }
    s = (char *)malloc(alloc_n);
    if (s == NULL) {
        return NULL;
    }
    if (n > 0 && WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, w, len, s, n, NULL, NULL) != n) {
        free(s);
        return NULL;
    }
    s[alloc_n - 1] = '\0';
    if (out_len != NULL) {
        *out_len = alloc_n - 1;
    }
    return s;
}
#endif

FILE *nova__fopen(const char *path, const char *mode)
{
#if defined(NOVA_OS_WINDOWS)
    wchar_t *wpath = nova__utf8_to_wide(path);
    wchar_t *wmode = nova__utf8_to_wide(mode);
    FILE *f = NULL;
    if (wpath == NULL || wmode == NULL) {
        free(wpath);
        free(wmode);
        errno = EINVAL;
        return NULL;
    }
    {
        errno_t e = _wfopen_s(&f, wpath, wmode);
        if (e != 0) {
            f = NULL;
            errno = e;
        }
    }
    free(wpath);
    free(wmode);
    return f;
#else
    return fopen(path, mode);
#endif
}

nova_status nova__read_file(const nova_allocator *a, const char *path, char **data, size_t *len)
{
    FILE *f;
    char *buf = NULL;
    size_t cap = 0, used = 0;
    int err;

    f = nova__fopen(path, "rb");
    if (f == NULL) {
        return NOVA_ERROR_ERRNO(errno, "cannot open '%s'", path);
    }
    for (;;) {
        size_t got;
        if (cap - used < 4096 + 1) {
            /* Grow geometrically; +1 keeps room for the terminating NUL. */
            size_t new_cap = cap == 0 ? 8192 : cap;
            char *nb;
            if (cap != 0 && nova_size_mul_overflow(cap, 2, &new_cap)) {
                nova_allocator_free(a, buf, cap, 1);
                fclose(f);
                return NOVA_ERROR(NOVA_ERR_OVERFLOW, "file '%s' too large", path);
            }
            nb = (char *)nova_allocator_realloc(a, buf, cap, new_cap, 1);
            if (nb == NULL) {
                nova_allocator_free(a, buf, cap, 1);
                fclose(f);
                return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "reading '%s'", path);
            }
            buf = nb;
            cap = new_cap;
        }
        got = fread(buf + used, 1, cap - used - 1, f);
        used += got;
        if (got == 0) {
            break;
        }
    }
    err = ferror(f) ? errno : 0;
    if (ferror(f)) {
        nova_allocator_free(a, buf, cap, 1);
        fclose(f);
        return NOVA_ERROR_ERRNO(err != 0 ? err : EIO, "cannot read '%s'", path);
    }
    fclose(f);
    /* Shrink to the exact size so callers can free with *len + 1. */
    {
        char *exact = (char *)nova_allocator_realloc(a, buf, cap, used + 1, 1);
        if (exact == NULL) {
            nova_allocator_free(a, buf, cap, 1);
            return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "reading '%s'", path);
        }
        buf = exact;
    }
    buf[used] = '\0';
    *data = buf;
    *len = used;
    return NOVA_OK;
}

/* ========================================================================== */
/* strerror                                                                   */
/* ========================================================================== */

#if !defined(NOVA_OS_WINDOWS)
/* glibc with _GNU_SOURCE provides the GNU strerror_r returning char*; every
 * other libc provides the XSI variant returning int. Select at compile time. */
static void nova__strerror_from_int(int rc, char *buf, size_t size, int errnum)
{
    if (rc != 0) {
        (void)snprintf(buf, size, "error %d", errnum);
    }
}
static void nova__strerror_from_ptr(const char *p, char *buf, size_t size, int errnum)
{
    if (p == NULL) {
        (void)snprintf(buf, size, "error %d", errnum);
    } else if (p != buf) {
        (void)snprintf(buf, size, "%s", p);
    }
}
#endif

void nova__strerror(int errnum, char *buf, size_t size)
{
    if (size == 0) {
        return;
    }
    buf[0] = '\0';
#if defined(NOVA_OS_WINDOWS)
    if (strerror_s(buf, size, errnum) != 0) {
        (void)snprintf(buf, size, "error %d", errnum);
    }
#else
#  define NOVA__STRERROR_DISPATCH(r)                                                      \
      _Generic((r), char *: nova__strerror_from_ptr, const char *: nova__strerror_from_ptr, \
               default: nova__strerror_from_int)
    NOVA__STRERROR_DISPATCH(strerror_r(errnum, buf, size))(strerror_r(errnum, buf, size), buf, size, errnum);
#  undef NOVA__STRERROR_DISPATCH
#endif
}
