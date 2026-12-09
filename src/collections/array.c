/*
 * libNovaDev - dynamic array.
 *
 * SPDX-License-Identifier: MIT
 */
#include "../internal/nova_internal.h"

#include "novadev/collections.h"
#include "novadev/errors.h"

#include <stdlib.h>
#include <string.h>

static char *nova_array_ptr(const nova_array *a, size_t i)
{
    return (char *)a->data + i * a->elem_size;
}

static nova_status nova_array_check(const nova_array *a)
{
    if (a == NULL || a->elem_size == 0) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "array is NULL or not initialised");
    }
    return NOVA_OK;
}

nova_status nova_array_init(nova_array *a, size_t elem_size, const nova_allocator *alloc)
{
    if (a == NULL || elem_size == 0) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "array must not be NULL and elem_size must be > 0");
    }
    a->data = NULL;
    a->length = 0;
    a->capacity = 0;
    a->elem_size = elem_size;
    a->allocator = alloc;
    return NOVA_OK;
}

void nova_array_deinit(nova_array *a)
{
    if (a == NULL) {
        return;
    }
    if (a->data != NULL) {
        nova_allocator_free(a->allocator, a->data, a->capacity * a->elem_size, 0);
    }
    a->data = NULL;
    a->length = 0;
    a->capacity = 0;
}

void nova_array_clear(nova_array *a)
{
    if (a != NULL) {
        a->length = 0;
    }
}

/* Set capacity exactly to cap (>= length). */
static nova_status nova_array_set_capacity(nova_array *a, size_t cap)
{
    size_t old_bytes = a->capacity * a->elem_size, new_bytes;
    void *p;
    if (nova_size_mul_overflow(cap, a->elem_size, &new_bytes)) {
        return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "array capacity %zu overflows", cap);
    }
    if (new_bytes == 0) {
        nova_array_deinit(a);
        return NOVA_OK;
    }
    p = nova_allocator_realloc(a->allocator, a->data, old_bytes, new_bytes, 0);
    if (p == NULL) {
        return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "growing array to %zu elements", cap);
    }
    a->data = p;
    a->capacity = cap;
    return NOVA_OK;
}

/* Grow (amortised doubling) to hold at least need elements. */
static nova_status nova_array_grow(nova_array *a, size_t need)
{
    size_t cap;
    if (need <= a->capacity) {
        return NOVA_OK;
    }
    cap = a->capacity < 4 ? 4 : a->capacity;
    while (cap < need) {
        cap = cap > SIZE_MAX / 2 ? need : cap * 2;
    }
    return nova_array_set_capacity(a, cap);
}

nova_status nova_array_reserve(nova_array *a, size_t min_capacity)
{
    nova_status st = nova_array_check(a);
    if (st != NOVA_OK) return st;
    return min_capacity <= a->capacity ? NOVA_OK : nova_array_set_capacity(a, min_capacity);
}

nova_status nova_array_resize(nova_array *a, size_t new_length)
{
    nova_status st = nova_array_check(a);
    if (st != NOVA_OK) return st;
    if (new_length > a->length) {
        st = nova_array_grow(a, new_length);
        if (st != NOVA_OK) return st;
        memset(nova_array_ptr(a, a->length), 0, (new_length - a->length) * a->elem_size);
    }
    a->length = new_length;
    return NOVA_OK;
}

nova_status nova_array_shrink_to_fit(nova_array *a)
{
    nova_status st = nova_array_check(a);
    if (st != NOVA_OK) return st;
    return a->capacity == a->length ? NOVA_OK : nova_array_set_capacity(a, a->length);
}

void *nova_array_get(const nova_array *a, size_t i)
{
    return (a != NULL && i < a->length) ? nova_array_ptr(a, i) : NULL;
}

nova_status nova_array_set(nova_array *a, size_t i, const void *elem)
{
    nova_status st = nova_array_check(a);
    if (st != NOVA_OK) return st;
    if (i >= a->length) {
        return NOVA_ERROR(NOVA_ERR_OUT_OF_RANGE, "index %zu out of range (length %zu)", i, a->length);
    }
    if (elem != NULL) {
        memmove(nova_array_ptr(a, i), elem, a->elem_size);
    } else {
        memset(nova_array_ptr(a, i), 0, a->elem_size);
    }
    return NOVA_OK;
}

nova_status nova_array_insert_n(nova_array *a, size_t i, const void *elems, size_t n)
{
    size_t need, src_index = 0;
    bool aliased = false;
    nova_status st = nova_array_check(a);
    if (st != NOVA_OK) return st;
    if (i > a->length) {
        return NOVA_ERROR(NOVA_ERR_OUT_OF_RANGE, "index %zu out of range (length %zu)", i, a->length);
    }
    if (n == 0) {
        return NOVA_OK;
    }
    if (nova_size_add_overflow(a->length, n, &need)) {
        return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "array length overflows");
    }
    /* elems may point into the array: remember it as an index. */
    if (elems != NULL && a->data != NULL) {
        uintptr_t b = (uintptr_t)a->data, p = (uintptr_t)elems;
        if (p >= b && p < b + a->length * a->elem_size) {
            aliased = true;
            src_index = (size_t)(p - b) / a->elem_size;
        }
    }
    st = nova_array_grow(a, need);
    if (st != NOVA_OK) return st;
    memmove(nova_array_ptr(a, i + n), nova_array_ptr(a, i), (a->length - i) * a->elem_size);
    if (elems == NULL) {
        memset(nova_array_ptr(a, i), 0, n * a->elem_size);
    } else if (!aliased) {
        memcpy(nova_array_ptr(a, i), elems, n * a->elem_size);
    } else {
        /* Source range [src_index, src_index + n) may straddle the gap. */
        size_t k;
        for (k = 0; k < n; k++) {
            size_t s = src_index + k;
            if (s >= i) s += n; /* shifted by the insertion */
            memcpy(nova_array_ptr(a, i + k), nova_array_ptr(a, s), a->elem_size);
        }
    }
    a->length = need;
    return NOVA_OK;
}

nova_status nova_array_insert(nova_array *a, size_t i, const void *elem)
{
    return nova_array_insert_n(a, i, elem, 1);
}

nova_status nova_array_push_n(nova_array *a, const void *elems, size_t n)
{
    return nova_array_insert_n(a, a != NULL ? a->length : 0, elems, n);
}

nova_status nova_array_push(nova_array *a, const void *elem)
{
    nova_status st = nova_array_check(a);
    if (st != NOVA_OK) return st;
    if (a->length == a->capacity) {
        return nova_array_insert_n(a, a->length, elem, 1); /* handles aliasing on growth */
    }
    if (elem != NULL) {
        memmove(nova_array_ptr(a, a->length), elem, a->elem_size);
    } else {
        memset(nova_array_ptr(a, a->length), 0, a->elem_size);
    }
    a->length++;
    return NOVA_OK;
}

nova_status nova_array_push_slot(nova_array *a, void **slot)
{
    nova_status st;
    if (slot == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "slot must not be NULL");
    }
    st = nova_array_push(a, NULL);
    if (st != NOVA_OK) return st;
    *slot = nova_array_ptr(a, a->length - 1);
    return NOVA_OK;
}

nova_status nova_array_pop(nova_array *a, void *out)
{
    if (a == NULL || a->length == 0) {
        return NOVA_ERR_OUT_OF_RANGE;
    }
    a->length--;
    if (out != NULL) {
        memcpy(out, nova_array_ptr(a, a->length), a->elem_size);
    }
    return NOVA_OK;
}

nova_status nova_array_remove_range(nova_array *a, size_t i, size_t n)
{
    nova_status st = nova_array_check(a);
    if (st != NOVA_OK) return st;
    if (i > a->length) {
        return NOVA_ERROR(NOVA_ERR_OUT_OF_RANGE, "index %zu out of range (length %zu)", i, a->length);
    }
    n = NOVA_MIN(n, a->length - i);
    memmove(nova_array_ptr(a, i), nova_array_ptr(a, i + n), (a->length - i - n) * a->elem_size);
    a->length -= n;
    return NOVA_OK;
}

nova_status nova_array_remove(nova_array *a, size_t i, void *out)
{
    if (a == NULL || i >= a->length) {
        return NOVA_ERROR(NOVA_ERR_OUT_OF_RANGE, "index %zu out of range", i);
    }
    if (out != NULL) {
        memcpy(out, nova_array_ptr(a, i), a->elem_size);
    }
    return nova_array_remove_range(a, i, 1);
}

nova_status nova_array_swap_remove(nova_array *a, size_t i, void *out)
{
    if (a == NULL || i >= a->length) {
        return NOVA_ERROR(NOVA_ERR_OUT_OF_RANGE, "index %zu out of range", i);
    }
    if (out != NULL) {
        memcpy(out, nova_array_ptr(a, i), a->elem_size);
    }
    a->length--;
    if (i != a->length) {
        memcpy(nova_array_ptr(a, i), nova_array_ptr(a, a->length), a->elem_size);
    }
    return NOVA_OK;
}

void nova_array_sort(nova_array *a, nova_compare_fn cmp)
{
    if (a != NULL && cmp != NULL && a->length > 1) {
        qsort(a->data, a->length, a->elem_size, cmp);
    }
}

size_t nova_array_bsearch(const nova_array *a, const void *key, nova_compare_fn cmp)
{
    size_t lo = 0, hi;
    if (a == NULL || cmp == NULL || a->length == 0) {
        return NOVA_NPOS;
    }
    hi = a->length;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int c = cmp(key, nova_array_ptr(a, mid));
        if (c == 0) return mid;
        if (c < 0) hi = mid;
        else lo = mid + 1;
    }
    return NOVA_NPOS;
}

size_t nova_array_find(const nova_array *a, const void *key, nova_compare_fn cmp)
{
    size_t i;
    if (a == NULL || cmp == NULL) {
        return NOVA_NPOS;
    }
    for (i = 0; i < a->length; i++) {
        if (cmp(key, nova_array_ptr(a, i)) == 0) return i;
    }
    return NOVA_NPOS;
}
