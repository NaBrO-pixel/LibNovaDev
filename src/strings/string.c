/*
 * libNovaDev - owning growable strings.
 *
 * SPDX-License-Identifier: MIT
 */
#include "../internal/nova_internal.h"

#include "novadev/errors.h"
#include "novadev/strings.h"

#include <stdio.h>
#include <string.h>

#define NOVA_STRING_MIN_CAPACITY 16

void nova_string_init(nova_string *s, const nova_allocator *alloc)
{
    if (s == NULL) {
        return;
    }
    s->data = NULL;
    s->length = 0;
    s->capacity = 0;
    s->allocator = alloc;
}

void nova_string_deinit(nova_string *s)
{
    if (s == NULL) {
        return;
    }
    if (s->data != NULL) {
        nova_allocator_free(s->allocator, s->data, s->capacity, 1);
    }
    s->data = NULL;
    s->length = 0;
    s->capacity = 0;
}

void nova_string_clear(nova_string *s)
{
    if (s != NULL && s->data != NULL) {
        s->length = 0;
        s->data[0] = '\0';
    }
}

/* Grow to hold min_length bytes + NUL. Records an error on failure. */
static nova_status nova_string_grow(nova_string *s, size_t min_length)
{
    size_t cap, need;
    char *p;
    if (min_length > NOVA_STRING_MAX_LENGTH) {
        return NOVA_ERROR(NOVA_ERR_LIMIT_EXCEEDED, "string length %zu exceeds the maximum", min_length);
    }
    need = min_length + 1;
    if (need <= s->capacity) {
        return NOVA_OK;
    }
    cap = s->capacity < NOVA_STRING_MIN_CAPACITY ? NOVA_STRING_MIN_CAPACITY : s->capacity;
    while (cap < need) {
        cap = cap > NOVA_STRING_MAX_LENGTH ? need : cap * 2; /* cap * 2 cannot overflow here */
    }
    p = (char *)nova_allocator_realloc(s->allocator, s->data, s->capacity, cap, 1);
    if (p == NULL) {
        return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "growing string to %zu bytes", cap);
    }
    if (s->data == NULL) {
        p[0] = '\0';
    }
    s->data = p;
    s->capacity = cap;
    return NOVA_OK;
}

nova_status nova_string_reserve(nova_string *s, size_t min_length)
{
    if (s == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "string must not be NULL");
    }
    return nova_string_grow(s, min_length);
}

nova_status nova_string_shrink_to_fit(nova_string *s)
{
    char *p;
    if (s == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "string must not be NULL");
    }
    if (s->data == NULL || s->capacity == s->length + 1) {
        return NOVA_OK;
    }
    if (s->length == 0) {
        nova_string_deinit(s);
        return NOVA_OK;
    }
    p = (char *)nova_allocator_realloc(s->allocator, s->data, s->capacity, s->length + 1, 1);
    if (p == NULL) {
        return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "shrinking string");
    }
    s->data = p;
    s->capacity = s->length + 1;
    return NOVA_OK;
}

const char *nova_string_cstr(const nova_string *s)
{
    return (s != NULL && s->data != NULL) ? s->data : "";
}

nova_strview nova_string_view(const nova_string *s)
{
    nova_strview v;
    v.data = nova_string_cstr(s);
    v.length = s != NULL ? s->length : 0;
    return v;
}

/* True if v points into s's buffer (so it moves when the buffer does). */
static bool nova_string_aliases(const nova_string *s, nova_strview v)
{
    uintptr_t b = (uintptr_t)s->data, p = (uintptr_t)v.data;
    return s->data != NULL && v.data != NULL && p >= b && p < b + s->capacity;
}

/*
 * Replace bytes [pos, pos + del) by v. The core of every mutator; handles
 * aliasing of v with the string and leaves s unchanged on failure.
 */
static nova_status nova_string_splice(nova_string *s, size_t pos, size_t del, nova_strview v)
{
    size_t new_len, tail;
    nova_status st;
    if (s == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "string must not be NULL");
    }
    if (v.data == NULL && v.length != 0) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "view data must not be NULL");
    }
    if (pos > s->length || del > s->length - pos) {
        return NOVA_ERROR(NOVA_ERR_OUT_OF_RANGE, "position %zu is past the end of the string (length %zu)", pos,
                          s->length);
    }
    if (v.length > NOVA_STRING_MAX_LENGTH) {
        return NOVA_ERROR(NOVA_ERR_LIMIT_EXCEEDED, "string length exceeds the maximum");
    }
    new_len = s->length - del + v.length;
    if (new_len > NOVA_STRING_MAX_LENGTH) {
        return NOVA_ERROR(NOVA_ERR_LIMIT_EXCEEDED, "string length exceeds the maximum");
    }
    tail = s->length - pos - del;
    if (nova_string_aliases(s, v)) {
        /* Copy the source out first: it may be moved or overwritten. */
        char small[256];
        char *tmp = small;
        nova_strview copy;
        if (v.length > sizeof(small)) {
            tmp = (char *)nova_allocator_alloc(s->allocator, v.length, 1);
            if (tmp == NULL) {
                return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "copying aliased string data");
            }
        }
        memcpy(tmp, v.data, v.length);
        copy.data = tmp;
        copy.length = v.length;
        st = nova_string_splice(s, pos, del, copy);
        if (tmp != small) {
            nova_allocator_free(s->allocator, tmp, v.length, 1);
        }
        return st;
    }
    if (new_len == 0 && s->data == NULL) {
        return NOVA_OK;
    }
    st = nova_string_grow(s, new_len);
    if (st != NOVA_OK) {
        return st;
    }
    if (tail != 0 && v.length != del) {
        memmove(s->data + pos + v.length, s->data + pos + del, tail);
    }
    if (v.length != 0) {
        memcpy(s->data + pos, v.data, v.length);
    }
    s->length = new_len;
    s->data[new_len] = '\0';
    return NOVA_OK;
}

nova_status nova_string_assign(nova_string *s, nova_strview v)
{
    return nova_string_splice(s, 0, s != NULL ? s->length : 0, v);
}

nova_status nova_string_assign_cstr(nova_string *s, const char *cstr)
{
    if (cstr == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "cstr must not be NULL");
    }
    return nova_string_assign(s, nova_sv(cstr));
}

nova_status nova_string_append(nova_string *s, nova_strview v)
{
    return nova_string_splice(s, s != NULL ? s->length : 0, 0, v);
}

nova_status nova_string_append_cstr(nova_string *s, const char *cstr)
{
    if (cstr == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "cstr must not be NULL");
    }
    return nova_string_append(s, nova_sv(cstr));
}

nova_status nova_string_append_char(nova_string *s, char c)
{
    nova_status st;
    if (s == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "string must not be NULL");
    }
    if (s->length + 1 >= s->capacity) {
        st = nova_string_grow(s, s->length + 1);
        if (st != NOVA_OK) {
            return st;
        }
    }
    s->data[s->length++] = c;
    s->data[s->length] = '\0';
    return NOVA_OK;
}

nova_status nova_string_append_repeat(nova_string *s, char c, size_t count)
{
    nova_status st;
    if (s == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "string must not be NULL");
    }
    if (count == 0) {
        return NOVA_OK;
    }
    if (count > NOVA_STRING_MAX_LENGTH - s->length) {
        return NOVA_ERROR(NOVA_ERR_LIMIT_EXCEEDED, "string length exceeds the maximum");
    }
    st = nova_string_grow(s, s->length + count);
    if (st != NOVA_OK) {
        return st;
    }
    memset(s->data + s->length, c, count);
    s->length += count;
    s->data[s->length] = '\0';
    return NOVA_OK;
}

nova_status nova_string_append_codepoint(nova_string *s, uint32_t cp)
{
    char buf[4];
    size_t n = nova__utf8_encode(cp, buf);
    if (n == 0) {
        return NOVA_ERROR(NOVA_ERR_ENCODING, "U+%04lX is not a valid Unicode scalar value", (unsigned long)cp);
    }
    return nova_string_append(s, nova_sv_n(buf, n));
}

nova_status nova_string_vappendf(nova_string *s, const char *fmt, va_list ap)
{
    va_list ap2;
    int n;
    nova_status st;
    if (s == NULL || fmt == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "string and fmt must not be NULL");
    }
    /* First attempt into the spare capacity, then grow once if needed. */
    va_copy(ap2, ap);
    if (s->data != NULL) {
        n = vsnprintf(s->data + s->length, s->capacity - s->length, fmt, ap2);
    } else {
        n = vsnprintf(NULL, 0, fmt, ap2);
    }
    va_end(ap2);
    if (n < 0) {
        if (s->data != NULL) {
            s->data[s->length] = '\0';
        }
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "invalid format string or arguments");
    }
    if (s->data != NULL && (size_t)n < s->capacity - s->length) {
        s->length += (size_t)n;
        return NOVA_OK;
    }
    if (s->data != NULL) {
        s->data[s->length] = '\0'; /* undo the partial write */
    }
    if ((size_t)n > NOVA_STRING_MAX_LENGTH - s->length) {
        return NOVA_ERROR(NOVA_ERR_LIMIT_EXCEEDED, "string length exceeds the maximum");
    }
    st = nova_string_grow(s, s->length + (size_t)n);
    if (st != NOVA_OK) {
        return st;
    }
    va_copy(ap2, ap);
    n = vsnprintf(s->data + s->length, s->capacity - s->length, fmt, ap2);
    va_end(ap2);
    if (n < 0) {
        s->data[s->length] = '\0';
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "invalid format string or arguments");
    }
    s->length += (size_t)n;
    return NOVA_OK;
}

nova_status nova_string_appendf(nova_string *s, const char *fmt, ...)
{
    va_list ap;
    nova_status st;
    va_start(ap, fmt);
    st = nova_string_vappendf(s, fmt, ap);
    va_end(ap);
    return st;
}

nova_status nova_string_insert(nova_string *s, size_t pos, nova_strview v)
{
    return nova_string_splice(s, pos, 0, v);
}

nova_status nova_string_erase(nova_string *s, size_t pos, size_t n)
{
    if (s == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "string must not be NULL");
    }
    if (pos > s->length) {
        return NOVA_ERROR(NOVA_ERR_OUT_OF_RANGE, "position %zu is past the end of the string (length %zu)", pos,
                          s->length);
    }
    return nova_string_splice(s, pos, NOVA_MIN(n, s->length - pos), nova_sv_n(NULL, 0));
}

void nova_string_truncate(nova_string *s, size_t new_length)
{
    if (s != NULL && s->data != NULL && new_length < s->length) {
        s->length = new_length;
        s->data[new_length] = '\0';
    }
}

nova_status nova_string_replace_all(nova_string *s, nova_strview from, nova_strview to, size_t *count)
{
    nova_string out;
    nova_strview src;
    size_t pos = 0, n = 0, at;
    nova_status st = NOVA_OK;
    if (count != NULL) {
        *count = 0;
    }
    if (s == NULL || from.length == 0 || from.data == NULL || (to.data == NULL && to.length != 0)) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "string must not be NULL and 'from' must not be empty");
    }
    src = nova_string_view(s);
    at = nova_sv_find(src, from, 0);
    if (at == NOVA_NPOS) {
        return NOVA_OK;
    }
    /* from/to may alias s: build into a separate string, then swap. */
    nova_string_init(&out, s->allocator);
    st = nova_string_reserve(&out, s->length);
    while (st == NOVA_OK && at != NOVA_NPOS) {
        st = nova_string_append(&out, nova_sv_substr(src, pos, at - pos));
        if (st == NOVA_OK) st = nova_string_append(&out, to);
        pos = at + from.length;
        n++;
        at = nova_sv_find(src, from, pos);
    }
    if (st == NOVA_OK) st = nova_string_append(&out, nova_sv_substr(src, pos, NOVA_NPOS));
    if (st != NOVA_OK) {
        nova_string_deinit(&out);
        return st;
    }
    nova_string_deinit(s);
    *s = out;
    if (count != NULL) {
        *count = n;
    }
    return NOVA_OK;
}

nova_status nova_string_join(nova_string *s, const nova_strview *parts, size_t n, nova_strview sep)
{
    size_t i, total = 0, old_len;
    nova_status st;
    if (s == NULL || (parts == NULL && n != 0)) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "string and parts must not be NULL");
    }
    for (i = 0; i < n; i++) {
        if (nova_size_add_overflow(total, parts[i].length, &total) ||
            (i > 0 && nova_size_add_overflow(total, sep.length, &total))) {
            return NOVA_ERROR(NOVA_ERR_LIMIT_EXCEEDED, "joined string is too long");
        }
    }
    if (total > NOVA_STRING_MAX_LENGTH - s->length) {
        return NOVA_ERROR(NOVA_ERR_LIMIT_EXCEEDED, "joined string is too long");
    }
    old_len = s->length;
    for (i = 0; i < n; i++) {
        st = (i > 0) ? nova_string_append(s, sep) : NOVA_OK;
        if (st == NOVA_OK) {
            st = nova_string_append(s, parts[i]);
        }
        if (st != NOVA_OK) {
            nova_string_truncate(s, old_len);
            return st;
        }
    }
    return NOVA_OK;
}

void nova_string_trim(nova_string *s)
{
    nova_strview v;
    if (s == NULL || s->data == NULL) {
        return;
    }
    v = nova_sv_trim(nova_string_view(s));
    if (v.length != s->length) {
        memmove(s->data, v.data, v.length);
        s->length = v.length;
        s->data[v.length] = '\0';
    }
}

void nova_string_to_lower(nova_string *s)
{
    size_t i;
    if (s == NULL) return;
    for (i = 0; i < s->length; i++) {
        s->data[i] = nova__ascii_lower(s->data[i]);
    }
}

void nova_string_to_upper(nova_string *s)
{
    size_t i;
    if (s == NULL) return;
    for (i = 0; i < s->length; i++) {
        char c = s->data[i];
        s->data[i] = (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
    }
}

nova_status nova_string_copy(nova_string *dst, const nova_string *src)
{
    if (dst == NULL || src == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "dst and src must not be NULL");
    }
    if (dst == src) {
        return NOVA_OK;
    }
    return nova_string_assign(dst, nova_string_view(src));
}

char *nova_string_detach(nova_string *s, size_t *length)
{
    char *p;
    size_t len;
    if (s == NULL) {
        NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "string must not be NULL");
        return NULL;
    }
    len = s->length;
    if (s->data == NULL) {
        p = (char *)nova_allocator_alloc(s->allocator, 1, 1);
        if (p == NULL) {
            NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "detaching string");
            return NULL;
        }
        p[0] = '\0';
    } else {
        if (nova_string_shrink_to_fit(s) != NOVA_OK) {
            return NULL;
        }
        p = s->data;
    }
    s->data = NULL;
    s->length = 0;
    s->capacity = 0;
    if (length != NULL) {
        *length = len;
    }
    return p;
}
