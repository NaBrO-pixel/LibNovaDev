/*
 * libNovaDev - deque (growable ring buffer, power-of-two capacity).
 *
 * SPDX-License-Identifier: MIT
 */
#include "../internal/nova_internal.h"

#include "novadev/collections.h"
#include "novadev/errors.h"

#include <string.h>

static char *nova_deque_slot(const nova_deque *d, size_t i)
{
    return (char *)d->data + ((d->head + i) & (d->capacity - 1)) * d->elem_size;
}

nova_status nova_deque_init(nova_deque *d, size_t elem_size, const nova_allocator *alloc)
{
    if (d == NULL || elem_size == 0) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "deque must not be NULL and elem_size must be > 0");
    }
    memset(d, 0, sizeof(*d));
    d->elem_size = elem_size;
    d->allocator = alloc;
    return NOVA_OK;
}

void nova_deque_deinit(nova_deque *d)
{
    if (d == NULL) return;
    if (d->data != NULL) {
        nova_allocator_free(d->allocator, d->data, d->capacity * d->elem_size, 0);
    }
    d->data = NULL;
    d->head = 0;
    d->length = 0;
    d->capacity = 0;
}

void nova_deque_clear(nova_deque *d)
{
    if (d != NULL) {
        d->head = 0;
        d->length = 0;
    }
}

/* Reallocate to new_cap (power of two >= length), unwrapping the contents. */
static nova_status nova_deque_realloc(nova_deque *d, size_t new_cap)
{
    size_t bytes, first;
    char *p;
    if (nova_size_mul_overflow(new_cap, d->elem_size, &bytes)) {
        return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "deque capacity %zu overflows", new_cap);
    }
    p = (char *)nova_allocator_alloc(d->allocator, bytes, 0);
    if (p == NULL) {
        return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "growing deque to %zu elements", new_cap);
    }
    if (d->length != 0) {
        first = NOVA_MIN(d->length, d->capacity - d->head);
        memcpy(p, (char *)d->data + d->head * d->elem_size, first * d->elem_size);
        memcpy(p + first * d->elem_size, d->data, (d->length - first) * d->elem_size);
    }
    if (d->data != NULL) {
        nova_allocator_free(d->allocator, d->data, d->capacity * d->elem_size, 0);
    }
    d->data = p;
    d->capacity = new_cap;
    d->head = 0;
    return NOVA_OK;
}

nova_status nova_deque_reserve(nova_deque *d, size_t min_capacity)
{
    size_t cap;
    if (d == NULL || d->elem_size == 0) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "deque is NULL or not initialised");
    }
    if (min_capacity <= d->capacity) {
        return NOVA_OK;
    }
    if (min_capacity > (SIZE_MAX >> 1) + 1) {
        return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "deque capacity %zu too large", min_capacity);
    }
    cap = 8;
    while (cap < min_capacity) cap <<= 1;
    return nova_deque_realloc(d, cap);
}

static nova_status nova_deque_make_room(nova_deque *d)
{
    if (d == NULL || d->elem_size == 0) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "deque is NULL or not initialised");
    }
    if (d->length < d->capacity) {
        return NOVA_OK;
    }
    if (d->capacity > (SIZE_MAX >> 2)) {
        return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "deque too large");
    }
    return nova_deque_realloc(d, d->capacity == 0 ? 8 : d->capacity * 2);
}

static void nova_deque_store(nova_deque *d, char *slot, const void *elem)
{
    if (elem != NULL) {
        memmove(slot, elem, d->elem_size);
    } else {
        memset(slot, 0, d->elem_size);
    }
}

/* True if elem points into the deque's storage (a grow would free it). */
static bool nova_deque_aliases(const nova_deque *d, const void *elem)
{
    uintptr_t b = (uintptr_t)d->data, p = (uintptr_t)elem;
    return d->data != NULL && elem != NULL && p >= b && p < b + d->capacity * d->elem_size;
}

static nova_status nova_deque_push(nova_deque *d, const void *elem, bool front)
{
    char small[64];
    void *tmp = NULL;
    nova_status st;
    if (d == NULL || d->elem_size == 0) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "deque is NULL or not initialised");
    }
    if (d->length == d->capacity && nova_deque_aliases(d, elem)) {
        tmp = d->elem_size <= sizeof(small) ? small : nova_allocator_alloc(d->allocator, d->elem_size, 0);
        if (tmp == NULL) {
            return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "copying aliased deque element");
        }
        memcpy(tmp, elem, d->elem_size);
        elem = tmp;
    }
    st = nova_deque_make_room(d);
    if (st == NOVA_OK) {
        if (front) {
            d->head = (d->head + d->capacity - 1) & (d->capacity - 1);
            nova_deque_store(d, nova_deque_slot(d, 0), elem);
        } else {
            nova_deque_store(d, nova_deque_slot(d, d->length), elem);
        }
        d->length++;
    }
    if (tmp != NULL && tmp != (void *)small) {
        nova_allocator_free(d->allocator, tmp, d->elem_size, 0);
    }
    return st;
}

nova_status nova_deque_push_back(nova_deque *d, const void *elem)
{
    return nova_deque_push(d, elem, false);
}

nova_status nova_deque_push_front(nova_deque *d, const void *elem)
{
    return nova_deque_push(d, elem, true);
}

nova_status nova_deque_pop_back(nova_deque *d, void *out)
{
    if (d == NULL || d->length == 0) {
        return NOVA_ERR_OUT_OF_RANGE;
    }
    d->length--;
    if (out != NULL) {
        memcpy(out, nova_deque_slot(d, d->length), d->elem_size);
    }
    return NOVA_OK;
}

nova_status nova_deque_pop_front(nova_deque *d, void *out)
{
    if (d == NULL || d->length == 0) {
        return NOVA_ERR_OUT_OF_RANGE;
    }
    if (out != NULL) {
        memcpy(out, nova_deque_slot(d, 0), d->elem_size);
    }
    d->head = (d->head + 1) & (d->capacity - 1);
    d->length--;
    return NOVA_OK;
}

void *nova_deque_get(const nova_deque *d, size_t i)
{
    return (d != NULL && i < d->length) ? nova_deque_slot(d, i) : NULL;
}

void *nova_deque_front(const nova_deque *d)
{
    return nova_deque_get(d, 0);
}

void *nova_deque_back(const nova_deque *d)
{
    return (d != NULL && d->length > 0) ? nova_deque_slot(d, d->length - 1) : NULL;
}
