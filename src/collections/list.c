/*
 * libNovaDev - intrusive doubly linked list.
 *
 * SPDX-License-Identifier: MIT
 */
#include "../internal/nova_internal.h"

#include "novadev/collections.h"

void nova_list_init(nova_list *l)
{
    l->head.prev = &l->head;
    l->head.next = &l->head;
    l->length = 0;
}

bool nova_list_is_empty(const nova_list *l)
{
    return l->length == 0;
}

size_t nova_list_length(const nova_list *l)
{
    return l->length;
}

static void nova_list_link(nova_list *l, nova_list_node *prev, nova_list_node *next, nova_list_node *node)
{
    node->prev = prev;
    node->next = next;
    prev->next = node;
    next->prev = node;
    l->length++;
}

void nova_list_push_front(nova_list *l, nova_list_node *node)
{
    nova_list_link(l, &l->head, l->head.next, node);
}

void nova_list_push_back(nova_list *l, nova_list_node *node)
{
    nova_list_link(l, l->head.prev, &l->head, node);
}

void nova_list_insert_before(nova_list *l, nova_list_node *pos, nova_list_node *node)
{
    nova_list_link(l, pos->prev, pos, node);
}

void nova_list_insert_after(nova_list *l, nova_list_node *pos, nova_list_node *node)
{
    nova_list_link(l, pos, pos->next, node);
}

void nova_list_remove(nova_list *l, nova_list_node *node)
{
    node->prev->next = node->next;
    node->next->prev = node->prev;
    node->prev = NULL;
    node->next = NULL;
    l->length--;
}

nova_list_node *nova_list_front(const nova_list *l)
{
    return l->length != 0 ? l->head.next : NULL;
}

nova_list_node *nova_list_back(const nova_list *l)
{
    return l->length != 0 ? l->head.prev : NULL;
}

nova_list_node *nova_list_pop_front(nova_list *l)
{
    nova_list_node *n = nova_list_front(l);
    if (n != NULL) nova_list_remove(l, n);
    return n;
}

nova_list_node *nova_list_pop_back(nova_list *l)
{
    nova_list_node *n = nova_list_back(l);
    if (n != NULL) nova_list_remove(l, n);
    return n;
}

nova_list_node *nova_list_next(const nova_list *l, const nova_list_node *node)
{
    return node->next != &l->head ? node->next : NULL;
}

nova_list_node *nova_list_prev(const nova_list *l, const nova_list_node *node)
{
    return node->prev != &l->head ? node->prev : NULL;
}

void nova_list_append_list(nova_list *dst, nova_list *src)
{
    if (dst == src || src->length == 0) {
        return;
    }
    src->head.next->prev = dst->head.prev;
    dst->head.prev->next = src->head.next;
    src->head.prev->next = &dst->head;
    dst->head.prev = src->head.prev;
    dst->length += src->length;
    nova_list_init(src);
}

void nova_list_clear(nova_list *l)
{
    nova_list_init(l);
}

/* Bottom-up merge sort on a NULL-terminated singly linked chain (via next). */
static nova_list_node *nova_list_merge(nova_list_node *a, nova_list_node *b, nova_list_compare_fn cmp)
{
    nova_list_node head, *tail = &head;
    while (a != NULL && b != NULL) {
        if (cmp(b, a) < 0) { /* take from a on ties: stable */
            tail->next = b;
            b = b->next;
        } else {
            tail->next = a;
            a = a->next;
        }
        tail = tail->next;
    }
    tail->next = a != NULL ? a : b;
    return head.next;
}

void nova_list_sort(nova_list *l, nova_list_compare_fn cmp)
{
    /* bins[i] holds a sorted run of 2^i nodes (or NULL). */
    nova_list_node *bins[sizeof(size_t) * 8 + 1];
    nova_list_node *chain, *result = NULL, *prev, *n;
    size_t i, maxbin = 0;
    if (l->length < 2 || cmp == NULL) {
        return;
    }
    for (i = 0; i < NOVA_ARRAY_SIZE(bins); i++) bins[i] = NULL;
    l->head.prev->next = NULL; /* break the circle */
    chain = l->head.next;
    while (chain != NULL) {
        nova_list_node *run = chain;
        chain = chain->next;
        run->next = NULL;
        for (i = 0; bins[i] != NULL; i++) {
            run = nova_list_merge(bins[i], run, cmp);
            bins[i] = NULL;
        }
        bins[i] = run;
        if (i > maxbin) maxbin = i;
    }
    /* Older (lower-index) bins hold later elements: merge them as the right side. */
    for (i = 0; i <= maxbin; i++) {
        if (bins[i] != NULL) {
            result = result == NULL ? bins[i] : nova_list_merge(bins[i], result, cmp);
        }
    }
    /* Restore prev links and the sentinel. */
    prev = &l->head;
    for (n = result; n != NULL; n = n->next) {
        n->prev = prev;
        prev->next = n;
        prev = n;
    }
    prev->next = &l->head;
    l->head.prev = prev;
}
