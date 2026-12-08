/*
 * libNovaDev - allocator interface and the system allocator.
 *
 * SPDX-License-Identifier: MIT
 */
#include "../internal/nova_internal.h"

#include <stdlib.h>
#include <string.h>

#if defined(NOVA_OS_WINDOWS)
#  include <malloc.h>
#endif

/* Blocks with alignment <= NOVA_DEFAULT_ALIGNMENT come straight from the
 * malloc family; stricter alignments use the platform's aligned allocator.
 * The decision is a pure function of `align`, which the allocator contract
 * guarantees is passed identically to free/realloc. */

static void *nova_sys_alloc(void *ctx, size_t size, size_t align)
{
    NOVA_UNUSED(ctx);
    if (align <= NOVA_DEFAULT_ALIGNMENT) {
        return malloc(size);
    }
#if defined(NOVA_OS_WINDOWS)
    return _aligned_malloc(size, align);
#else
    {
        void *p = NULL;
        /* align is a power of two > alignof(max_align_t) >= sizeof(void *),
         * so it satisfies posix_memalign's requirements. */
        if (posix_memalign(&p, align, size) != 0) {
            return NULL;
        }
        return p;
    }
#endif
}

static void *nova_sys_realloc(void *ctx, void *ptr, size_t old_size, size_t new_size, size_t align)
{
    NOVA_UNUSED(ctx);
    if (align <= NOVA_DEFAULT_ALIGNMENT) {
        NOVA_UNUSED(old_size);
        return realloc(ptr, new_size);
    }
#if defined(NOVA_OS_WINDOWS)
    NOVA_UNUSED(old_size);
    return _aligned_realloc(ptr, new_size, align);
#else
    {
        void *p = nova_sys_alloc(NULL, new_size, align);
        if (p == NULL) {
            return NULL;
        }
        memcpy(p, ptr, old_size < new_size ? old_size : new_size);
        free(ptr);
        return p;
    }
#endif
}

static void nova_sys_free(void *ctx, void *ptr, size_t size, size_t align)
{
    NOVA_UNUSED(ctx);
    NOVA_UNUSED(size);
#if defined(NOVA_OS_WINDOWS)
    if (align > NOVA_DEFAULT_ALIGNMENT) {
        _aligned_free(ptr);
        return;
    }
#else
    NOVA_UNUSED(align);
#endif
    free(ptr);
}

static const nova_allocator nova_system_allocator = {nova_sys_alloc, nova_sys_realloc, nova_sys_free, NULL};

const nova_allocator *nova_allocator_system(void)
{
    return &nova_system_allocator;
}

static size_t nova_normalize_align(size_t align)
{
    return align == 0 ? NOVA_DEFAULT_ALIGNMENT : align;
}

void *nova_allocator_alloc(const nova_allocator *a, size_t size, size_t align)
{
    align = nova_normalize_align(align);
    if (size == 0 || !nova_is_power_of_two(align)) {
        return NULL;
    }
    if (a == NULL) {
        a = &nova_system_allocator;
    }
    return a->alloc(a->ctx, size, align);
}

void *nova_allocator_calloc(const nova_allocator *a, size_t count, size_t size, size_t align)
{
    size_t total;
    void *p;
    align = nova_normalize_align(align);
    if (nova_size_mul_overflow(count, size, &total) || total == 0 || !nova_is_power_of_two(align)) {
        return NULL;
    }
    if ((a == NULL || a == &nova_system_allocator) && align <= NOVA_DEFAULT_ALIGNMENT) {
        return calloc(count, size);
    }
    p = nova_allocator_alloc(a, total, align);
    if (p != NULL) {
        memset(p, 0, total);
    }
    return p;
}

void *nova_allocator_realloc(const nova_allocator *a, void *ptr, size_t old_size, size_t new_size, size_t align)
{
    void *p;
    align = nova_normalize_align(align);
    if (!nova_is_power_of_two(align)) {
        return NULL;
    }
    if (a == NULL) {
        a = &nova_system_allocator;
    }
    if (ptr == NULL) {
        return nova_allocator_alloc(a, new_size, align);
    }
    if (new_size == 0) {
        a->free(a->ctx, ptr, old_size, align);
        return NULL;
    }
    if (a->realloc != NULL) {
        return a->realloc(a->ctx, ptr, old_size, new_size, align);
    }
    p = a->alloc(a->ctx, new_size, align);
    if (p == NULL) {
        return NULL;
    }
    memcpy(p, ptr, old_size < new_size ? old_size : new_size);
    a->free(a->ctx, ptr, old_size, align);
    return p;
}

void nova_allocator_free(const nova_allocator *a, void *ptr, size_t size, size_t align)
{
    if (ptr == NULL) {
        return;
    }
    align = nova_normalize_align(align);
    if (a == NULL) {
        a = &nova_system_allocator;
    }
    a->free(a->ctx, ptr, size, align);
}
