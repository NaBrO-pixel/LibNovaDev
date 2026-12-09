/*
 * libNovaDev - bounded C-string helpers.
 *
 * SPDX-License-Identifier: MIT
 */
#include "../internal/nova_internal.h"

#include "novadev/strings.h"

#include <stdio.h>
#include <string.h>

nova_status nova_str_copy(char *dst, size_t size, const char *src)
{
    size_t n;
    if (dst == NULL || size == 0) {
        return NOVA_ERR_INVALID_ARGUMENT;
    }
    if (src == NULL) {
        dst[0] = '\0';
        return NOVA_ERR_INVALID_ARGUMENT;
    }
    n = strlen(src);
    if (n < size) {
        memcpy(dst, src, n + 1);
        return NOVA_OK;
    }
    memcpy(dst, src, size - 1);
    dst[size - 1] = '\0';
    return NOVA_ERR_BUFFER_TOO_SMALL;
}

nova_status nova_str_concat(char *dst, size_t size, const char *src)
{
    const char *end;
    size_t used;
    if (dst == NULL || size == 0) {
        return NOVA_ERR_INVALID_ARGUMENT;
    }
    end = (const char *)memchr(dst, '\0', size);
    if (end == NULL) {
        /* dst is not terminated within size: treat as full and terminate. */
        dst[size - 1] = '\0';
        return NOVA_ERR_BUFFER_TOO_SMALL;
    }
    used = (size_t)(end - dst);
    if (src == NULL) {
        return NOVA_ERR_INVALID_ARGUMENT;
    }
    return nova_str_copy(dst + used, size - used, src);
}

nova_status nova_str_vformat(char *dst, size_t size, const char *fmt, va_list ap)
{
    int n;
    if (dst == NULL || size == 0) {
        return NOVA_ERR_INVALID_ARGUMENT;
    }
    if (fmt == NULL) {
        dst[0] = '\0';
        return NOVA_ERR_INVALID_ARGUMENT;
    }
    n = vsnprintf(dst, size, fmt, ap);
    if (n < 0) {
        dst[0] = '\0';
        return NOVA_ERR_INVALID_ARGUMENT;
    }
    return (size_t)n < size ? NOVA_OK : NOVA_ERR_BUFFER_TOO_SMALL;
}

nova_status nova_str_format(char *dst, size_t size, const char *fmt, ...)
{
    va_list ap;
    nova_status st;
    va_start(ap, fmt);
    st = nova_str_vformat(dst, size, fmt, ap);
    va_end(ap);
    return st;
}

char *nova_str_dup(const nova_allocator *alloc, const char *s)
{
    if (s == NULL) {
        return NULL;
    }
    return nova__strndup(alloc, s, strlen(s));
}
