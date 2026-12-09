/*
 * libNovaDev - tracking allocator.
 *
 * Statistics are always collected. With NOVA_TRACKER_LEAKS every live block
 * is recorded in an open-addressing hash table keyed by address (linear
 * probing, backward-shift deletion). With NOVA_TRACKER_GUARDS each block is
 * followed by NOVA_TRACKER_GUARD bytes of a known pattern. Bookkeeping memory
 * comes from the parent allocator and is not counted as user allocations.
 *
 * SPDX-License-Identifier: MIT
 */
#include "../internal/nova_internal.h"

#include "novadev/errors.h"
#include "novadev/memory.h"

#include <stdlib.h>
#include <string.h>

#define NOVA_TRACKER_GUARD 16
#define NOVA_TRACKER_GUARD_BYTE 0xFD

typedef struct nova_tracker_entry {
    void *ptr; /* NULL = empty slot */
    size_t size;
    size_t align;
    uint64_t seq;
    size_t depth;
} nova_tracker_entry;

struct nova_tracker {
    nova_allocator iface;
    const nova_allocator *parent;
    unsigned flags;
    nova__mutex lock;
    /* Live-block table (LEAKS). */
    nova_tracker_entry *entries;
    void **stacks; /* capacity * NOVA_TRACKER_STACK_MAX, STACKS only */
    size_t capacity;
    size_t used;
    uint64_t seq;
    nova_memory_stats st;
};

static size_t nova_tracker_guard(const nova_tracker *t)
{
    return (t->flags & NOVA_TRACKER_GUARDS) ? NOVA_TRACKER_GUARD : 0;
}

static size_t nova_tracker_slot(const nova_tracker *t, const void *ptr)
{
    uintptr_t u = (uintptr_t)ptr;
    return (size_t)nova__mix64((uint64_t)u) & (t->capacity - 1);
}

static nova_tracker_entry *nova_tracker_lookup(const nova_tracker *t, const void *ptr)
{
    size_t i;
    if (t->capacity == 0) {
        return NULL;
    }
    for (i = nova_tracker_slot(t, ptr); t->entries[i].ptr != NULL; i = (i + 1) & (t->capacity - 1)) {
        if (t->entries[i].ptr == ptr) {
            return &t->entries[i];
        }
    }
    return NULL;
}

static void **nova_tracker_stack_of(const nova_tracker *t, const nova_tracker_entry *e)
{
    return t->stacks + (size_t)(e - t->entries) * NOVA_TRACKER_STACK_MAX;
}

/* Insert without growth; capacity must have room. */
static nova_tracker_entry *nova_tracker_place(nova_tracker *t, void *ptr)
{
    size_t i = nova_tracker_slot(t, ptr);
    while (t->entries[i].ptr != NULL) {
        i = (i + 1) & (t->capacity - 1);
    }
    t->entries[i].ptr = ptr;
    t->used++;
    return &t->entries[i];
}

static bool nova_tracker_grow(nova_tracker *t)
{
    size_t old_cap = t->capacity, new_cap = old_cap ? old_cap * 2 : 64, i;
    nova_tracker_entry *old = t->entries, *ne;
    void **old_stacks = t->stacks, **ns = NULL;
    if (new_cap > SIZE_MAX / (sizeof(nova_tracker_entry) + sizeof(void *) * NOVA_TRACKER_STACK_MAX)) {
        return false;
    }
    ne = (nova_tracker_entry *)nova_allocator_calloc(t->parent, new_cap, sizeof(*ne), 0);
    if (ne == NULL) {
        return false;
    }
    if (t->flags & NOVA_TRACKER_STACKS) {
        ns = (void **)nova_allocator_alloc(t->parent, new_cap * NOVA_TRACKER_STACK_MAX * sizeof(void *), 0);
        if (ns == NULL) {
            nova_allocator_free(t->parent, ne, new_cap * sizeof(*ne), 0);
            return false;
        }
    }
    t->entries = ne;
    t->stacks = ns;
    t->capacity = new_cap;
    t->used = 0;
    for (i = 0; i < old_cap; i++) {
        if (old[i].ptr != NULL) {
            nova_tracker_entry *e = nova_tracker_place(t, old[i].ptr);
            *e = old[i];
            if (ns != NULL) {
                memcpy(nova_tracker_stack_of(t, e), old_stacks + i * NOVA_TRACKER_STACK_MAX,
                       sizeof(void *) * NOVA_TRACKER_STACK_MAX);
            }
        }
    }
    if (old != NULL) {
        nova_allocator_free(t->parent, old, old_cap * sizeof(*old), 0);
    }
    if (old_stacks != NULL) {
        nova_allocator_free(t->parent, old_stacks, old_cap * NOVA_TRACKER_STACK_MAX * sizeof(void *), 0);
    }
    return true;
}

/* Remove entry e (backward-shift deletion keeps probe chains intact). */
static void nova_tracker_erase(nova_tracker *t, nova_tracker_entry *e)
{
    size_t mask = t->capacity - 1;
    size_t hole = (size_t)(e - t->entries);
    size_t i = (hole + 1) & mask;
    while (t->entries[i].ptr != NULL) {
        size_t home = nova_tracker_slot(t, t->entries[i].ptr);
        /* Move entry i into the hole if its home is not in (hole, i]. */
        bool move = (hole <= i) ? (home <= hole || home > i) : (home <= hole && home > i);
        if (move) {
            t->entries[hole] = t->entries[i];
            if (t->stacks != NULL) {
                memcpy(t->stacks + hole * NOVA_TRACKER_STACK_MAX, t->stacks + i * NOVA_TRACKER_STACK_MAX,
                       sizeof(void *) * NOVA_TRACKER_STACK_MAX);
            }
            hole = i;
        }
        i = (i + 1) & mask;
    }
    memset(&t->entries[hole], 0, sizeof(t->entries[hole]));
    t->used--;
}

static void nova_tracker_write_guard(void *ptr, size_t size, size_t guard)
{
    if (guard != 0) {
        memset((unsigned char *)ptr + size, NOVA_TRACKER_GUARD_BYTE, guard);
    }
}

static bool nova_tracker_guard_ok(const void *ptr, size_t size, size_t guard)
{
    const unsigned char *g = (const unsigned char *)ptr + size;
    size_t i;
    for (i = 0; i < guard; i++) {
        if (g[i] != NOVA_TRACKER_GUARD_BYTE) {
            return false;
        }
    }
    return true;
}

static void nova_tracker_note_alloc(nova_tracker *t, size_t size)
{
    t->st.bytes_in_use += size;
    t->st.blocks_in_use++;
    t->st.total_allocations++;
    t->st.total_bytes_allocated += size;
    if (t->st.bytes_in_use > t->st.peak_bytes_in_use) t->st.peak_bytes_in_use = t->st.bytes_in_use;
    if (t->st.blocks_in_use > t->st.peak_blocks_in_use) t->st.peak_blocks_in_use = t->st.blocks_in_use;
}

static void nova_tracker_note_free(nova_tracker *t, size_t size)
{
    t->st.bytes_in_use -= NOVA_MIN(size, t->st.bytes_in_use);
    if (t->st.blocks_in_use > 0) t->st.blocks_in_use--;
    t->st.total_frees++;
}

/* Record ptr in the table (LEAKS). Returns false if bookkeeping failed. */
static bool nova_tracker_record(nova_tracker *t, void *ptr, size_t size, size_t align, uint64_t seq,
                                void **stack, size_t depth)
{
    nova_tracker_entry *e;
    if (!(t->flags & NOVA_TRACKER_LEAKS)) {
        return true;
    }
    /* Keep load factor <= 1/2. */
    if ((t->used + 1) * 2 > t->capacity && !nova_tracker_grow(t)) {
        return false;
    }
    e = nova_tracker_place(t, ptr);
    e->size = size;
    e->align = align;
    e->seq = seq;
    e->depth = depth;
    if (t->stacks != NULL) {
        void **dst = nova_tracker_stack_of(t, e);
        memcpy(dst, stack, depth * sizeof(void *));
    }
    return true;
}

static void nova_tracker_corrupt(nova_tracker *t, const void *ptr, size_t size)
{
    t->st.corruptions++;
    NOVA_ERROR(NOVA_ERR_INTEGRITY, "tracker: buffer overrun detected after block %p (%zu bytes)", ptr, size);
}

static void *nova_tracker_alloc_cb(void *ctx, size_t size, size_t align)
{
    nova_tracker *t = (nova_tracker *)ctx;
    size_t guard = nova_tracker_guard(t), total;
    void *stack[NOVA_TRACKER_STACK_MAX];
    size_t depth = 0;
    void *p;
    if (t->flags & NOVA_TRACKER_STACKS) {
        depth = nova_stacktrace_capture(stack, NOVA_TRACKER_STACK_MAX, 1);
    }
    if (nova_size_add_overflow(size, guard, &total)) {
        nova__mutex_lock(&t->lock);
        t->st.failed_allocations++;
        nova__mutex_unlock(&t->lock);
        return NULL;
    }
    p = t->parent->alloc(t->parent->ctx, total, align);
    nova__mutex_lock(&t->lock);
    if (p == NULL) {
        t->st.failed_allocations++;
        nova__mutex_unlock(&t->lock);
        return NULL;
    }
    nova_tracker_write_guard(p, size, guard);
    if (!nova_tracker_record(t, p, size, align, ++t->seq, stack, depth)) {
        t->st.failed_allocations++;
        nova__mutex_unlock(&t->lock);
        t->parent->free(t->parent->ctx, p, total, align);
        return NULL;
    }
    nova_tracker_note_alloc(t, size);
    nova__mutex_unlock(&t->lock);
    return p;
}

/*
 * Validate ptr for free/realloc under the lock. On success *size is the size
 * to use for the parent (the recorded size with LEAKS). Returns false if the
 * pointer is unknown (the caller must not touch it).
 */
static bool nova_tracker_validate(nova_tracker *t, const void *ptr, size_t *size, const char *op)
{
    if (t->flags & NOVA_TRACKER_LEAKS) {
        nova_tracker_entry *e = nova_tracker_lookup(t, ptr);
        if (e == NULL) {
            t->st.invalid_frees++;
            NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "tracker: %s of unknown pointer %p", op, ptr);
            return false;
        }
        if (e->size != *size) {
            t->st.invalid_frees++;
            NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "tracker: %s of %p with size %zu, allocated with %zu", op, ptr,
                       *size, e->size);
            *size = e->size;
        }
    }
    if (!nova_tracker_guard_ok(ptr, *size, nova_tracker_guard(t))) {
        nova_tracker_corrupt(t, ptr, *size);
    }
    return true;
}

static void nova_tracker_free_cb(void *ctx, void *ptr, size_t size, size_t align)
{
    nova_tracker *t = (nova_tracker *)ctx;
    size_t guard = nova_tracker_guard(t);
    nova__mutex_lock(&t->lock);
    if (!nova_tracker_validate(t, ptr, &size, "free")) {
        nova__mutex_unlock(&t->lock);
        return;
    }
    if (t->flags & NOVA_TRACKER_LEAKS) {
        nova_tracker_entry *e = nova_tracker_lookup(t, ptr);
        if (e != NULL) { /* always found here: validated above */
            nova_tracker_erase(t, e);
        }
    }
    nova_tracker_note_free(t, size);
    nova__mutex_unlock(&t->lock);
    t->parent->free(t->parent->ctx, ptr, size + guard, align);
}

static void *nova_tracker_realloc_cb(void *ctx, void *ptr, size_t old_size, size_t new_size, size_t align)
{
    nova_tracker *t = (nova_tracker *)ctx;
    size_t guard = nova_tracker_guard(t), new_total;
    void *p;
    nova_tracker_entry *e;
    uint64_t seq = 0;
    size_t depth = 0;
    void *stack[NOVA_TRACKER_STACK_MAX];

    nova__mutex_lock(&t->lock);
    if (!nova_tracker_validate(t, ptr, &old_size, "realloc")) {
        t->st.failed_allocations++;
        nova__mutex_unlock(&t->lock);
        return NULL;
    }
    if (nova_size_add_overflow(new_size, guard, &new_total)) {
        t->st.failed_allocations++;
        nova__mutex_unlock(&t->lock);
        return NULL;
    }
    /* Remove the record while the block is in flux; restore on failure. */
    e = (t->flags & NOVA_TRACKER_LEAKS) ? nova_tracker_lookup(t, ptr) : NULL;
    if (e != NULL) { /* always found here: validated above */
        seq = e->seq;
        depth = e->depth;
        if (t->stacks != NULL) {
            memcpy(stack, nova_tracker_stack_of(t, e), depth * sizeof(void *));
        }
        nova_tracker_erase(t, e);
    }
    nova__mutex_unlock(&t->lock);

    p = nova_allocator_realloc(t->parent, ptr, old_size + guard, new_total, align);

    nova__mutex_lock(&t->lock);
    if (p == NULL) {
        /* The original block is intact: put its record back (room is guaranteed
         * because we just removed it and the table never shrinks). */
        if (t->flags & NOVA_TRACKER_LEAKS) {
            (void)nova_tracker_record(t, ptr, old_size, align, seq, stack, depth);
        }
        t->st.failed_allocations++;
        nova__mutex_unlock(&t->lock);
        return NULL;
    }
    nova_tracker_write_guard(p, new_size, guard);
    if (!nova_tracker_record(t, p, new_size, align, seq, stack, depth)) {
        /* Cannot happen (see above), but never lose a block silently. */
        t->st.failed_allocations++;
    }
    t->st.bytes_in_use = t->st.bytes_in_use - NOVA_MIN(old_size, t->st.bytes_in_use) + new_size;
    if (new_size > old_size) t->st.total_bytes_allocated += new_size - old_size;
    if (t->st.bytes_in_use > t->st.peak_bytes_in_use) t->st.peak_bytes_in_use = t->st.bytes_in_use;
    t->st.total_reallocations++;
    nova__mutex_unlock(&t->lock);
    return p;
}

nova_status nova_tracker_create(nova_tracker **out, const nova_allocator *parent, unsigned flags)
{
    nova_tracker *t;
    if (out == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "out must not be NULL");
    }
    *out = NULL;
    if ((flags & ~(unsigned)(NOVA_TRACKER_LEAKS | NOVA_TRACKER_STACKS | NOVA_TRACKER_GUARDS)) != 0) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "unknown tracker flags 0x%x", flags);
    }
    if (flags & NOVA_TRACKER_STACKS) {
        flags |= NOVA_TRACKER_LEAKS;
    }
    if (parent == NULL) {
        parent = nova_allocator_system();
    }
    if (parent->alloc == NULL || parent->free == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "parent allocator must provide alloc and free");
    }
    t = (nova_tracker *)nova_allocator_alloc(parent, sizeof(*t), NOVA_ALIGNOF(nova_tracker));
    if (t == NULL) {
        return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "allocating tracker");
    }
    memset(t, 0, sizeof(*t));
    if (!nova__mutex_init(&t->lock)) {
        nova_allocator_free(parent, t, sizeof(*t), NOVA_ALIGNOF(nova_tracker));
        return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "initialising tracker mutex");
    }
    t->parent = parent;
    t->flags = flags;
    t->iface.alloc = nova_tracker_alloc_cb;
    t->iface.realloc = nova_tracker_realloc_cb;
    t->iface.free = nova_tracker_free_cb;
    t->iface.ctx = t;
    *out = t;
    return NOVA_OK;
}

void nova_tracker_destroy(nova_tracker *tracker)
{
    if (tracker == NULL) {
        return;
    }
    if (tracker->entries != NULL) {
        nova_allocator_free(tracker->parent, tracker->entries, tracker->capacity * sizeof(nova_tracker_entry), 0);
    }
    if (tracker->stacks != NULL) {
        nova_allocator_free(tracker->parent, tracker->stacks,
                            tracker->capacity * NOVA_TRACKER_STACK_MAX * sizeof(void *), 0);
    }
    nova__mutex_destroy(&tracker->lock);
    nova_allocator_free(tracker->parent, tracker, sizeof(*tracker), NOVA_ALIGNOF(nova_tracker));
}

const nova_allocator *nova_tracker_allocator(nova_tracker *tracker)
{
    return tracker != NULL ? &tracker->iface : NULL;
}

void nova_tracker_stats(const nova_tracker *tracker, nova_memory_stats *out)
{
    nova_tracker *t = (nova_tracker *)(uintptr_t)tracker; /* the lock is logically mutable */
    if (out == NULL) {
        return;
    }
    if (t == NULL) {
        memset(out, 0, sizeof(*out));
        return;
    }
    nova__mutex_lock(&t->lock);
    *out = t->st;
    out->bytes_reserved = sizeof(*t) + t->capacity * sizeof(nova_tracker_entry) +
                          (t->stacks ? t->capacity * NOVA_TRACKER_STACK_MAX * sizeof(void *) : 0) +
                          t->st.blocks_in_use * nova_tracker_guard(t) + t->st.bytes_in_use;
    nova__mutex_unlock(&t->lock);
}

static int nova_tracker_cmp_seq(const void *a, const void *b)
{
    uint64_t x = (*(const nova_tracker_entry *const *)a)->seq;
    uint64_t y = (*(const nova_tracker_entry *const *)b)->seq;
    return (x > y) - (x < y);
}

/* Collect live entries sorted by sequence. Caller holds the lock. */
static nova_status nova_tracker_sorted(nova_tracker *t, nova_tracker_entry ***out, size_t *n)
{
    nova_tracker_entry **v;
    size_t i, k = 0;
    *out = NULL;
    *n = 0;
    if (t->used == 0) {
        return NOVA_OK;
    }
    v = (nova_tracker_entry **)nova_allocator_alloc(t->parent, t->used * sizeof(*v), 0);
    if (v == NULL) {
        return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "tracker: sorting live allocations");
    }
    for (i = 0; i < t->capacity; i++) {
        if (t->entries[i].ptr != NULL) {
            v[k++] = &t->entries[i];
        }
    }
    qsort(v, k, sizeof(*v), nova_tracker_cmp_seq);
    *out = v;
    *n = k;
    return NOVA_OK;
}

nova_status nova_tracker_foreach(nova_tracker *tracker, nova_tracker_visit_fn fn, void *user_data)
{
    nova_tracker_entry **v;
    size_t n, i;
    nova_status st;
    if (tracker == NULL || fn == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "tracker and fn must not be NULL");
    }
    if (!(tracker->flags & NOVA_TRACKER_LEAKS)) {
        return NOVA_ERROR(NOVA_ERR_UNSUPPORTED, "tracker was created without NOVA_TRACKER_LEAKS");
    }
    nova__mutex_lock(&tracker->lock);
    st = nova_tracker_sorted(tracker, &v, &n);
    if (st == NOVA_OK) {
        for (i = 0; i < n; i++) {
            nova_allocation_info info;
            info.ptr = v[i]->ptr;
            info.size = v[i]->size;
            info.align = v[i]->align;
            info.sequence = v[i]->seq;
            info.stack_depth = v[i]->depth;
            info.stack = tracker->stacks != NULL ? nova_tracker_stack_of(tracker, v[i]) : NULL;
            if (!fn(user_data, &info)) {
                break;
            }
        }
        if (v != NULL) {
            nova_allocator_free(tracker->parent, v, n * sizeof(*v), 0);
        }
    }
    nova__mutex_unlock(&tracker->lock);
    return st;
}

typedef struct nova_leak_report {
    FILE *stream;
    size_t count;
} nova_leak_report;

static bool nova_tracker_print_one(void *ud, const nova_allocation_info *info)
{
    nova_leak_report *r = (nova_leak_report *)ud;
    size_t i;
    r->count++;
    fprintf(r->stream, "leak #%zu: %zu bytes at %p (allocation %llu)\n", r->count, info->size, info->ptr,
            (unsigned long long)info->sequence);
    for (i = 0; i < info->stack_depth; i++) {
        char desc[256];
        if (nova_stacktrace_describe(info->stack[i], desc, sizeof(desc)) == NOVA_OK) {
            fprintf(r->stream, "    #%zu %s\n", i, desc);
        } else {
            fprintf(r->stream, "    #%zu %p\n", i, info->stack[i]);
        }
    }
    return true;
}

size_t nova_tracker_report_leaks(nova_tracker *tracker, FILE *stream)
{
    nova_leak_report r;
    if (tracker == NULL || !(tracker->flags & NOVA_TRACKER_LEAKS)) {
        return 0;
    }
    r.stream = stream != NULL ? stream : stderr;
    r.count = 0;
    if (nova_tracker_foreach(tracker, nova_tracker_print_one, &r) != NOVA_OK) {
        /* Could not sort (out of memory): still report the total. */
        nova_memory_stats st;
        nova_tracker_stats(tracker, &st);
        fprintf(r.stream, "%zu leaked allocation(s), %zu bytes (details unavailable)\n", st.blocks_in_use,
                st.bytes_in_use);
        return st.blocks_in_use;
    }
    if (r.count > 0) {
        nova_memory_stats st;
        nova_tracker_stats(tracker, &st);
        fprintf(r.stream, "%zu leaked allocation(s), %zu bytes\n", r.count, st.bytes_in_use);
    }
    return r.count;
}

nova_status nova_tracker_check(nova_tracker *tracker)
{
    size_t i;
    nova_status st = NOVA_OK;
    if (tracker == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "tracker must not be NULL");
    }
    if ((tracker->flags & (NOVA_TRACKER_LEAKS | NOVA_TRACKER_GUARDS)) != (NOVA_TRACKER_LEAKS | NOVA_TRACKER_GUARDS)) {
        return NOVA_ERROR(NOVA_ERR_UNSUPPORTED, "nova_tracker_check requires NOVA_TRACKER_LEAKS and NOVA_TRACKER_GUARDS");
    }
    nova__mutex_lock(&tracker->lock);
    for (i = 0; i < tracker->capacity; i++) {
        const nova_tracker_entry *e = &tracker->entries[i];
        if (e->ptr != NULL && !nova_tracker_guard_ok(e->ptr, e->size, NOVA_TRACKER_GUARD)) {
            nova_tracker_corrupt(tracker, e->ptr, e->size);
            st = NOVA_ERR_INTEGRITY;
            break;
        }
    }
    nova__mutex_unlock(&tracker->lock);
    return st;
}
