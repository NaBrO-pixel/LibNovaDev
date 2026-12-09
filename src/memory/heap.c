/*
 * libNovaDev - malloc-compatible wrappers and secure zeroing.
 *
 * SPDX-License-Identifier: MIT
 */
#include "../internal/nova_internal.h"

#include "novadev/memory.h"

#include <stdlib.h>
#include <string.h>

void *nova_memory_alloc(size_t size)
{
    return size == 0 ? NULL : malloc(size);
}

void *nova_memory_calloc(size_t count, size_t size)
{
    size_t total;
    if (nova_size_mul_overflow(count, size, &total) || total == 0) {
        return NULL;
    }
    return calloc(count, size);
}

void *nova_memory_alloc_array(size_t count, size_t size)
{
    size_t total;
    if (nova_size_mul_overflow(count, size, &total) || total == 0) {
        return NULL;
    }
    return malloc(total);
}

void *nova_memory_realloc(void *ptr, size_t size)
{
    if (size == 0) {
        /* realloc(p, 0) is implementation-defined (and obsolescent in C23);
         * make the behaviour explicit. */
        free(ptr);
        return NULL;
    }
    return realloc(ptr, size);
}

void *nova_memory_realloc_array(void *ptr, size_t count, size_t size)
{
    size_t total;
    if (nova_size_mul_overflow(count, size, &total)) {
        return NULL;
    }
    return nova_memory_realloc(ptr, total);
}

void nova_memory_free(void *ptr)
{
    free(ptr);
}

void *nova_memory_dup(const void *src, size_t size)
{
    void *p;
    if (src == NULL || size == 0) {
        return NULL;
    }
    p = malloc(size);
    if (p != NULL) {
        memcpy(p, src, size);
    }
    return p;
}

#if !defined(NOVA_OS_WINDOWS)
/* Calling memset through a volatile function pointer prevents the compiler
 * from proving the stores dead and eliding them. */
static void *(*const volatile nova_memset_noelide)(void *, int, size_t) = memset;
#endif

void nova_memory_secure_zero(void *ptr, size_t n)
{
    if (ptr == NULL || n == 0) {
        return;
    }
#if defined(NOVA_OS_WINDOWS)
    SecureZeroMemory(ptr, n);
#else
    (void)nova_memset_noelide(ptr, 0, n);
#endif
}
