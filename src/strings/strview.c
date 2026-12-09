/*
 * libNovaDev - string views.
 *
 * SPDX-License-Identifier: MIT
 */
#include "../internal/nova_internal.h"

#include "novadev/errors.h"
#include "novadev/strings.h"

#include <string.h>

nova_strview nova_sv(const char *cstr)
{
    nova_strview v;
    v.data = cstr;
    v.length = cstr != NULL ? strlen(cstr) : 0;
    return v;
}

nova_strview nova_sv_n(const char *data, size_t n)
{
    nova_strview v;
    v.data = data;
    v.length = data != NULL ? n : 0;
    return v;
}

bool nova_sv_is_empty(nova_strview v)
{
    return v.length == 0;
}

bool nova_sv_equals(nova_strview a, nova_strview b)
{
    return a.length == b.length && (a.length == 0 || memcmp(a.data, b.data, a.length) == 0);
}

bool nova_sv_equals_icase(nova_strview a, nova_strview b)
{
    return a.length == b.length && nova_sv_compare_icase(a, b) == 0;
}

int nova_sv_compare(nova_strview a, nova_strview b)
{
    size_t n = NOVA_MIN(a.length, b.length);
    int c = n != 0 ? memcmp(a.data, b.data, n) : 0;
    if (c != 0) {
        return c < 0 ? -1 : 1;
    }
    return (a.length > b.length) - (a.length < b.length);
}

int nova_sv_compare_icase(nova_strview a, nova_strview b)
{
    size_t n = NOVA_MIN(a.length, b.length), i;
    for (i = 0; i < n; i++) {
        unsigned char x = (unsigned char)nova__ascii_lower(a.data[i]);
        unsigned char y = (unsigned char)nova__ascii_lower(b.data[i]);
        if (x != y) {
            return x < y ? -1 : 1;
        }
    }
    return (a.length > b.length) - (a.length < b.length);
}

bool nova_sv_starts_with(nova_strview v, nova_strview prefix)
{
    return prefix.length <= v.length && (prefix.length == 0 || memcmp(v.data, prefix.data, prefix.length) == 0);
}

bool nova_sv_ends_with(nova_strview v, nova_strview suffix)
{
    return suffix.length <= v.length &&
           (suffix.length == 0 || memcmp(v.data + (v.length - suffix.length), suffix.data, suffix.length) == 0);
}

size_t nova_sv_find_char(nova_strview v, char c, size_t from)
{
    const char *p;
    if (from >= v.length) {
        return NOVA_NPOS;
    }
    p = (const char *)memchr(v.data + from, c, v.length - from);
    return p != NULL ? (size_t)(p - v.data) : NOVA_NPOS;
}

size_t nova_sv_rfind_char(nova_strview v, char c)
{
    size_t i = v.length;
    while (i > 0) {
        if (v.data[--i] == c) {
            return i;
        }
    }
    return NOVA_NPOS;
}

size_t nova_sv_find(nova_strview v, nova_strview needle, size_t from)
{
    size_t last;
    if (from > v.length) {
        return NOVA_NPOS;
    }
    if (needle.length == 0) {
        return from;
    }
    if (needle.length > v.length - from) {
        return NOVA_NPOS;
    }
    last = v.length - needle.length;
    /* memchr for the first byte, then memcmp: fast in practice, O(n*m) worst case. */
    while (from <= last) {
        const char *p = (const char *)memchr(v.data + from, needle.data[0], last - from + 1);
        size_t at;
        if (p == NULL) {
            return NOVA_NPOS;
        }
        at = (size_t)(p - v.data);
        if (memcmp(p + 1, needle.data + 1, needle.length - 1) == 0) {
            return at;
        }
        from = at + 1;
    }
    return NOVA_NPOS;
}

size_t nova_sv_rfind(nova_strview v, nova_strview needle)
{
    size_t i;
    if (needle.length > v.length) {
        return NOVA_NPOS;
    }
    if (needle.length == 0) {
        return v.length;
    }
    i = v.length - needle.length + 1;
    while (i > 0) {
        i--;
        if (v.data[i] == needle.data[0] && memcmp(v.data + i, needle.data, needle.length) == 0) {
            return i;
        }
    }
    return NOVA_NPOS;
}

size_t nova_sv_find_any(nova_strview v, nova_strview set, size_t from)
{
    bool table[256];
    size_t i;
    if (from >= v.length || set.length == 0) {
        return NOVA_NPOS;
    }
    memset(table, 0, sizeof(table));
    for (i = 0; i < set.length; i++) {
        table[(unsigned char)set.data[i]] = true;
    }
    for (i = from; i < v.length; i++) {
        if (table[(unsigned char)v.data[i]]) {
            return i;
        }
    }
    return NOVA_NPOS;
}

bool nova_sv_contains(nova_strview v, nova_strview needle)
{
    return nova_sv_find(v, needle, 0) != NOVA_NPOS;
}

nova_strview nova_sv_substr(nova_strview v, size_t pos, size_t len)
{
    nova_strview r;
    if (pos > v.length) {
        pos = v.length;
    }
    if (len > v.length - pos) {
        len = v.length - pos;
    }
    r.data = v.data != NULL ? v.data + pos : NULL;
    r.length = len;
    return r;
}

nova_strview nova_sv_trim_left(nova_strview v)
{
    while (v.length > 0 && nova__ascii_isspace(v.data[0])) {
        v.data++;
        v.length--;
    }
    return v;
}

nova_strview nova_sv_trim_right(nova_strview v)
{
    while (v.length > 0 && nova__ascii_isspace(v.data[v.length - 1])) {
        v.length--;
    }
    return v;
}

nova_strview nova_sv_trim(nova_strview v)
{
    return nova_sv_trim_right(nova_sv_trim_left(v));
}

nova_strview nova_sv_strip_prefix(nova_strview v, nova_strview prefix)
{
    return nova_sv_starts_with(v, prefix) ? nova_sv_substr(v, prefix.length, NOVA_NPOS) : v;
}

nova_strview nova_sv_strip_suffix(nova_strview v, nova_strview suffix)
{
    if (nova_sv_ends_with(v, suffix)) {
        v.length -= suffix.length;
    }
    return v;
}

bool nova_sv_split_next(nova_strview *rest, nova_strview delim, nova_strview *token)
{
    size_t at;
    nova_strview tok;
    if (rest == NULL || rest->data == NULL) {
        return false;
    }
    at = delim.length != 0 ? nova_sv_find(*rest, delim, 0) : NOVA_NPOS;
    if (at == NOVA_NPOS) {
        tok = *rest;
        rest->data = NULL;
        rest->length = 0;
    } else {
        tok.data = rest->data;
        tok.length = at;
        rest->data += at + delim.length;
        rest->length -= at + delim.length;
    }
    if (token != NULL) {
        *token = tok;
    }
    return true;
}

bool nova_sv_split_char_next(nova_strview *rest, char delim, nova_strview *token)
{
    nova_strview d;
    d.data = &delim;
    d.length = 1;
    return nova_sv_split_next(rest, d, token);
}

static nova_status nova_sv_parse_fail(nova_status st, nova_strview v, const char *what)
{
    if (v.length > 64) {
        return NOVA_ERROR(st, "cannot parse %.64s... as %s%s", v.data, what,
                          st == NOVA_ERR_OUT_OF_RANGE ? ": out of range" : "");
    }
    return NOVA_ERROR(st, "cannot parse '%.*s' as %s%s", NOVA_SV_ARG(v), what,
                      st == NOVA_ERR_OUT_OF_RANGE ? ": out of range" : "");
}

nova_status nova_sv_parse_int64(nova_strview v, int64_t *out)
{
    int64_t x = 0;
    nova_status st;
    if (out == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "out must not be NULL");
    }
    st = nova__parse_int64(v.data != NULL ? v.data : "", v.length, &x);
    if (st != NOVA_OK) {
        return nova_sv_parse_fail(st, v, "a 64-bit integer");
    }
    *out = x;
    return NOVA_OK;
}

nova_status nova_sv_parse_uint64(nova_strview v, uint64_t *out)
{
    uint64_t x = 0;
    nova_status st;
    if (out == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "out must not be NULL");
    }
    st = nova__parse_uint64(v.data != NULL ? v.data : "", v.length, &x);
    if (st != NOVA_OK) {
        return nova_sv_parse_fail(st, v, "an unsigned 64-bit integer");
    }
    *out = x;
    return NOVA_OK;
}

nova_status nova_sv_parse_double(nova_strview v, double *out)
{
    double x = 0.0;
    nova_status st;
    if (out == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "out must not be NULL");
    }
    st = nova__parse_double(v.data != NULL ? v.data : "", v.length, &x);
    if (st == NOVA_ERR_OUT_OF_MEMORY) {
        return NOVA_ERROR(st, "cannot create the C locale for number parsing");
    }
    if (st != NOVA_OK) {
        return nova_sv_parse_fail(st, v, "a number");
    }
    *out = x;
    return NOVA_OK;
}

nova_status nova_sv_parse_bool(nova_strview v, bool *out)
{
    static const char *const truthy[] = {"true", "yes", "on", "1"};
    static const char *const falsy[] = {"false", "no", "off", "0"};
    size_t i;
    if (out == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "out must not be NULL");
    }
    for (i = 0; i < NOVA_ARRAY_SIZE(truthy); i++) {
        if (nova__ascii_ieq(v.data != NULL ? v.data : "", v.length, truthy[i])) {
            *out = true;
            return NOVA_OK;
        }
        if (nova__ascii_ieq(v.data != NULL ? v.data : "", v.length, falsy[i])) {
            *out = false;
            return NOVA_OK;
        }
    }
    return nova_sv_parse_fail(NOVA_ERR_PARSE, v, "a boolean");
}

uint64_t nova_sv_hash(nova_strview v, uint64_t seed)
{
    return nova__hash64(v.data, v.length, seed);
}
