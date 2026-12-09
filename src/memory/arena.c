/*
 * libNovaDev - arena (region) allocator.
 *
 * Blocks form a singly linked list from the newest (current) to the oldest.
 * Allocation bumps `used` inside the current block; when it does not fit, a
 * new block of max(block_size, request + alignment slack) bytes is pushed.
 *
 * SPDX-License-Identifier: MIT
 */
#include "../internal/nova_internal.h"

#include "novadev/errors.h"
#include "novadev/memory.h"

#include <string.h>

typedef struct nova_arena_block {
    struct nova_arena_block *prev; /* older block */
    size_t capacity;               /* usable bytes after the header */
    size_t used;
} nova_arena_block;

/* Header rounded up so that block data starts at the default alignment. */
#define NOVA_ARENA_HDR                                                                         \
    ((sizeof(nova_arena_block) + NOVA_DEFAULT_ALIGNMENT - 1) & ~(NOVA_DEFAULT_ALIGNMENT - 1))

struct nova_arena {
    nova_allocator iface;
    const nova_allocator *parent;
    nova_arena_block *current;
    size_t block_size;
    /* Most recent allocation (for in-place realloc / free through iface). */
    char *last_ptr;
    size_t last_size;
    /* Statistics. */
    size_t bytes_in_use, peak_bytes, count, peak_count, reserved;
    uint64_t total_allocs, total_reallocs, failed, total_bytes, total_frees;
};

static char *nova_arena_data(nova_arena_block *b)
{
    return (char *)b + NOVA_ARENA_HDR;
}

static void nova_arena_note_alloc(nova_arena *a, size_t size)
{
    a->bytes_in_use += size;
    a->count++;
    a->total_allocs++;
    a->total_bytes += size;
    if (a->bytes_in_use > a->peak_bytes) a->peak_bytes = a->bytes_in_use;
    if (a->count > a->peak_count) a->peak_count = a->count;
}

static void nova_arena_free_block(nova_arena *a, nova_arena_block *b)
{
    size_t total = NOVA_ARENA_HDR + b->capacity;
    a->reserved -= total;
    nova_allocator_free(a->parent, b, total, NOVA_DEFAULT_ALIGNMENT);
}

/* Try to carve size bytes at align from block b; NULL if it does not fit. */
static char *nova_arena_carve(nova_arena_block *b, size_t size, size_t align)
{
    char *base = nova_arena_data(b);
    uintptr_t start = (uintptr_t)(base + b->used);
    uintptr_t aligned = (start + (align - 1)) & ~(uintptr_t)(align - 1);
    size_t offset = (size_t)(aligned - (uintptr_t)base);
    if (aligned < start || offset > b->capacity || size > b->capacity - offset) {
        return NULL;
    }
    b->used = offset + size;
    return base + offset;
}

static void *nova_arena_iface_alloc(void *ctx, size_t size, size_t align)
{
    return nova_arena_alloc((nova_arena *)ctx, size, align);
}

static void *nova_arena_iface_realloc(void *ctx, void *ptr, size_t old_size, size_t new_size, size_t align)
{
    return nova_arena_realloc((nova_arena *)ctx, ptr, old_size, new_size, align);
}

static void nova_arena_iface_free(void *ctx, void *ptr, size_t size, size_t align)
{
    nova_arena *a = (nova_arena *)ctx;
    NOVA_UNUSED(align);
    a->total_frees++;
    if ((char *)ptr == a->last_ptr && a->current != NULL) {
        /* Roll back the most recent allocation. */
        a->current->used = (size_t)(a->last_ptr - nova_arena_data(a->current));
        a->bytes_in_use -= a->last_size;
        a->count--;
        a->last_ptr = NULL;
        a->last_size = 0;
        return;
    }
    /* Other blocks are reclaimed at reset/restore/destroy; keep accounting. */
    if (size <= a->bytes_in_use) a->bytes_in_use -= size;
    if (a->count > 0) a->count--;
}

nova_status nova_arena_create(nova_arena **out, size_t block_size, const nova_allocator *parent)
{
    nova_arena *a;
    if (out == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "out must not be NULL");
    }
    if (parent == NULL) {
        parent = nova_allocator_system();
    }
    if (parent->alloc == NULL || parent->free == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "parent allocator must provide alloc and free");
    }
    if (block_size == 0) {
        block_size = NOVA_ARENA_DEFAULT_BLOCK_SIZE;
    }
    if (block_size > SIZE_MAX / 2) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "block size too large");
    }
    a = (nova_arena *)nova_allocator_alloc(parent, sizeof(*a), NOVA_ALIGNOF(nova_arena));
    if (a == NULL) {
        return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "allocating arena");
    }
    memset(a, 0, sizeof(*a));
    a->parent = parent;
    a->block_size = block_size;
    a->iface.alloc = nova_arena_iface_alloc;
    a->iface.realloc = nova_arena_iface_realloc;
    a->iface.free = nova_arena_iface_free;
    a->iface.ctx = a;
    a->reserved = sizeof(*a);
    *out = a;
    return NOVA_OK;
}

void nova_arena_destroy(nova_arena *arena)
{
    nova_arena_block *b;
    if (arena == NULL) {
        return;
    }
    b = arena->current;
    while (b != NULL) {
        nova_arena_block *prev = b->prev;
        nova_arena_free_block(arena, b);
        b = prev;
    }
    nova_allocator_free(arena->parent, arena, sizeof(*arena), NOVA_ALIGNOF(nova_arena));
}

void *nova_arena_alloc(nova_arena *arena, size_t size, size_t align)
{
    char *p = NULL;
    if (arena == NULL || size == 0) {
        NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "arena must not be NULL and size must be > 0");
        return NULL;
    }
    if (align == 0) {
        align = NOVA_DEFAULT_ALIGNMENT;
    }
    if (!nova_is_power_of_two(align)) {
        NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "alignment %zu is not a power of two", align);
        return NULL;
    }
    if (arena->current != NULL) {
        p = nova_arena_carve(arena->current, size, align);
    }
    if (p == NULL) {
        size_t need, cap, total;
        nova_arena_block *b;
        /* Worst-case padding is align - 1 beyond the default-aligned data start. */
        if (nova_size_add_overflow(size, align > NOVA_DEFAULT_ALIGNMENT ? align - 1 : 0, &need) ||
            nova_size_add_overflow(NOVA_MAX(need, arena->block_size), NOVA_ARENA_HDR, &total)) {
            arena->failed++;
            NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "arena allocation of %zu bytes overflows", size);
            return NULL;
        }
        cap = total - NOVA_ARENA_HDR;
        b = (nova_arena_block *)nova_allocator_alloc(arena->parent, total, NOVA_DEFAULT_ALIGNMENT);
        if (b == NULL) {
            arena->failed++;
            NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "arena: cannot allocate a block of %zu bytes", total);
            return NULL;
        }
        b->prev = arena->current;
        b->capacity = cap;
        b->used = 0;
        arena->current = b;
        arena->reserved += total;
        p = nova_arena_carve(b, size, align);
        NOVA_DEBUG_ASSERT(p != NULL);
    }
    arena->last_ptr = p;
    arena->last_size = size;
    nova_arena_note_alloc(arena, size);
    return p;
}

void *nova_arena_calloc(nova_arena *arena, size_t count, size_t size, size_t align)
{
    size_t total;
    void *p;
    if (nova_size_mul_overflow(count, size, &total)) {
        if (arena != NULL) arena->failed++;
        NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "arena calloc %zu x %zu overflows", count, size);
        return NULL;
    }
    p = nova_arena_alloc(arena, total, align);
    if (p != NULL) {
        memset(p, 0, total);
    }
    return p;
}

void *nova_arena_realloc(nova_arena *arena, void *ptr, size_t old_size, size_t new_size, size_t align)
{
    void *p;
    if (ptr == NULL) {
        return nova_arena_alloc(arena, new_size, align);
    }
    if (arena == NULL || new_size == 0) {
        NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "arena must not be NULL and new_size must be > 0");
        return NULL;
    }
    if ((char *)ptr == arena->last_ptr && arena->current != NULL && old_size == arena->last_size) {
        char *base = nova_arena_data(arena->current);
        size_t offset = (size_t)((char *)ptr - base);
        if (new_size <= arena->current->capacity - offset) {
            arena->current->used = offset + new_size;
            arena->bytes_in_use = arena->bytes_in_use - old_size + new_size;
            if (new_size > old_size) arena->total_bytes += new_size - old_size;
            if (arena->bytes_in_use > arena->peak_bytes) arena->peak_bytes = arena->bytes_in_use;
            arena->last_size = new_size;
            arena->total_reallocs++;
            return ptr;
        }
    }
    p = nova_arena_alloc(arena, new_size, align);
    if (p == NULL) {
        return NULL;
    }
    memcpy(p, ptr, NOVA_MIN(old_size, new_size));
    /* The new block replaces the old one in the accounting. */
    arena->count--;
    arena->total_allocs--;
    arena->total_reallocs++;
    arena->bytes_in_use -= NOVA_MIN(old_size, arena->bytes_in_use);
    return p;
}

void *nova_arena_memdup(nova_arena *arena, const void *src, size_t size)
{
    void *p;
    if (src == NULL && size != 0) {
        NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "src must not be NULL");
        return NULL;
    }
    p = nova_arena_alloc(arena, size, 1);
    if (p != NULL) {
        memcpy(p, src, size);
    }
    return p;
}

char *nova_arena_strndup(nova_arena *arena, const char *s, size_t n)
{
    char *p;
    size_t len = 0;
    if (s == NULL) {
        NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "s must not be NULL");
        return NULL;
    }
    while (len < n && s[len] != '\0') {
        len++;
    }
    p = (char *)nova_arena_alloc(arena, len + 1, 1);
    if (p != NULL) {
        memcpy(p, s, len);
        p[len] = '\0';
    }
    return p;
}

char *nova_arena_strdup(nova_arena *arena, const char *s)
{
    return nova_arena_strndup(arena, s, SIZE_MAX);
}

nova_arena_mark nova_arena_save(const nova_arena *arena)
{
    nova_arena_mark m;
    memset(&m, 0, sizeof(m));
    if (arena != NULL) {
        m.block = arena->current;
        m.offset = arena->current != NULL ? arena->current->used : 0;
        m.bytes_in_use = arena->bytes_in_use;
        m.count = arena->count;
    }
    return m;
}

nova_status nova_arena_restore(nova_arena *arena, nova_arena_mark mark)
{
    nova_arena_block *b;
    if (arena == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "arena must not be NULL");
    }
    /* Validate: the mark's block must still be in the chain. */
    if (mark.block != NULL) {
        for (b = arena->current; b != NULL && b != mark.block; b = b->prev) {
        }
        if (b == NULL || mark.offset > b->used) {
            return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "arena mark is not valid for this arena");
        }
    }
    while (arena->current != mark.block) {
        nova_arena_block *prev = arena->current->prev;
        nova_arena_free_block(arena, arena->current);
        arena->current = prev;
    }
    if (arena->current != NULL) {
        arena->current->used = mark.offset;
    }
    arena->bytes_in_use = mark.bytes_in_use;
    arena->count = mark.count;
    arena->last_ptr = NULL;
    arena->last_size = 0;
    return NOVA_OK;
}

void nova_arena_reset(nova_arena *arena)
{
    if (arena == NULL || arena->current == NULL) {
        return;
    }
    while (arena->current->prev != NULL) {
        nova_arena_block *prev = arena->current->prev;
        nova_arena_free_block(arena, arena->current);
        arena->current = prev;
    }
    arena->current->used = 0;
    arena->bytes_in_use = 0;
    arena->count = 0;
    arena->last_ptr = NULL;
    arena->last_size = 0;
}

void nova_arena_stats(const nova_arena *arena, nova_memory_stats *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    if (arena == NULL) {
        return;
    }
    out->bytes_in_use = arena->bytes_in_use;
    out->peak_bytes_in_use = arena->peak_bytes;
    out->blocks_in_use = arena->count;
    out->peak_blocks_in_use = arena->peak_count;
    out->bytes_reserved = arena->reserved;
    out->total_allocations = arena->total_allocs;
    out->total_frees = arena->total_frees;
    out->total_reallocations = arena->total_reallocs;
    out->failed_allocations = arena->failed;
    out->total_bytes_allocated = arena->total_bytes;
}

const nova_allocator *nova_arena_allocator(nova_arena *arena)
{
    return arena != NULL ? &arena->iface : NULL;
}
