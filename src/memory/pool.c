/*
 * libNovaDev - fixed-size object pool.
 *
 * Blocks are kept in a list (oldest first). Each block holds a header, a
 * bitmap of free slots (maintained only in debug builds, for double-free
 * detection) and `per_block` slots of `stride` bytes. Slots are handed out
 * from an intrusive free list first, then by bumping through the blocks.
 *
 * SPDX-License-Identifier: MIT
 */
#include "../internal/nova_internal.h"

#include "novadev/errors.h"
#include "novadev/memory.h"

#include <string.h>

#if !defined(NDEBUG)
#define NOVA_POOL_DEBUG 1
#else
#define NOVA_POOL_DEBUG 0
#endif

#define NOVA_POOL_POISON 0xDD

typedef struct nova_pool_block {
    struct nova_pool_block *next;
} nova_pool_block;

typedef struct nova_pool_node {
    struct nova_pool_node *next;
} nova_pool_node;

struct nova_pool {
    nova_allocator iface;
    const nova_allocator *parent;
    size_t object_size; /* requested size */
    size_t stride;      /* slot size (rounded) */
    size_t align;       /* slot alignment */
    size_t block_align; /* alignment of block allocations */
    size_t per_block;
    size_t bitmap_bytes;
    size_t data_offset; /* from block start to first slot */
    size_t block_bytes; /* total block allocation size */
    nova_pool_block *first, *last;
    nova_pool_block *bump_block; /* block being bumped through (NULL = need new) */
    size_t bump_index;
    nova_pool_node *free_list;
    size_t nblocks;
    /* Statistics. */
    size_t live, peak_live;
    uint64_t total_allocs, total_frees, failed;
};

static unsigned char *nova_pool_slots(const nova_pool *p, nova_pool_block *b)
{
    return (unsigned char *)b + p->data_offset;
}

static unsigned char *nova_pool_bitmap(nova_pool_block *b)
{
    return (unsigned char *)b + sizeof(nova_pool_block);
}

/* Block containing ptr at a slot boundary, or NULL. */
static nova_pool_block *nova_pool_find(const nova_pool *p, const void *ptr, size_t *index)
{
    nova_pool_block *b;
    uintptr_t u = (uintptr_t)ptr;
    for (b = p->first; b != NULL; b = b->next) {
        uintptr_t start = (uintptr_t)nova_pool_slots(p, b);
        if (u >= start && u < start + p->per_block * p->stride) {
            size_t off = (size_t)(u - start);
            if (off % p->stride != 0) {
                return NULL;
            }
            if (index != NULL) {
                *index = off / p->stride;
            }
            return b;
        }
    }
    return NULL;
}

static void nova_pool_mark(nova_pool *p, const void *obj, bool is_free)
{
#if NOVA_POOL_DEBUG
    size_t i = 0;
    nova_pool_block *b = nova_pool_find(p, obj, &i);
    if (b != NULL) {
        unsigned char *bm = nova_pool_bitmap(b);
        if (is_free) {
            bm[i / 8] = (unsigned char)(bm[i / 8] | (1u << (i % 8)));
        } else {
            bm[i / 8] = (unsigned char)(bm[i / 8] & ~(1u << (i % 8)));
        }
    }
#else
    NOVA_UNUSED(p);
    NOVA_UNUSED(obj);
    NOVA_UNUSED(is_free);
#endif
}

static void *nova_pool_iface_alloc(void *ctx, size_t size, size_t align)
{
    nova_pool *p = (nova_pool *)ctx;
    if (size > p->object_size || align > p->align) {
        p->failed++;
        return NULL;
    }
    return nova_pool_alloc(p);
}

static void *nova_pool_iface_realloc(void *ctx, void *ptr, size_t old_size, size_t new_size, size_t align)
{
    nova_pool *p = (nova_pool *)ctx;
    NOVA_UNUSED(old_size);
    if (new_size > p->object_size || align > p->align) {
        p->failed++;
        return NULL;
    }
    return ptr; /* every slot already has object_size bytes */
}

static void nova_pool_iface_free(void *ctx, void *ptr, size_t size, size_t align)
{
    NOVA_UNUSED(size);
    NOVA_UNUSED(align);
    nova_pool_free((nova_pool *)ctx, ptr);
}

nova_status nova_pool_create(nova_pool **out, size_t object_size, size_t align, size_t objects_per_block,
                             const nova_allocator *parent)
{
    nova_pool *p;
    size_t stride, bitmap, data_off, total, slots;
    if (out == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "out must not be NULL");
    }
    *out = NULL;
    if (object_size == 0) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "object_size must be > 0");
    }
    if (align == 0) {
        align = NOVA_DEFAULT_ALIGNMENT;
    }
    if (!nova_is_power_of_two(align)) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "alignment %zu is not a power of two", align);
    }
    if (align < NOVA_ALIGNOF(nova_pool_node)) {
        align = NOVA_ALIGNOF(nova_pool_node);
    }
    if (parent == NULL) {
        parent = nova_allocator_system();
    }
    if (parent->alloc == NULL || parent->free == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "parent allocator must provide alloc and free");
    }
    stride = NOVA_MAX(object_size, sizeof(nova_pool_node));
    if (nova_size_align_up(stride, align, &stride)) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "object size too large");
    }
    if (objects_per_block == 0) {
        objects_per_block = NOVA_MAX((size_t)8, ((size_t)16 * 1024) / stride);
    }
    bitmap = (objects_per_block + 7) / 8;
    if (nova_size_add_overflow(sizeof(nova_pool_block), bitmap, &data_off) ||
        nova_size_align_up(data_off, align, &data_off) ||
        nova_size_mul_overflow(objects_per_block, stride, &slots) ||
        nova_size_add_overflow(data_off, slots, &total)) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "pool block size overflows");
    }
    p = (nova_pool *)nova_allocator_alloc(parent, sizeof(*p), NOVA_ALIGNOF(nova_pool));
    if (p == NULL) {
        return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "allocating pool");
    }
    memset(p, 0, sizeof(*p));
    p->parent = parent;
    p->object_size = object_size;
    p->stride = stride;
    p->align = align;
    p->block_align = NOVA_MAX(align, (size_t)NOVA_ALIGNOF(nova_pool_block));
    p->per_block = objects_per_block;
    p->bitmap_bytes = bitmap;
    p->data_offset = data_off;
    p->block_bytes = total;
    p->iface.alloc = nova_pool_iface_alloc;
    p->iface.realloc = nova_pool_iface_realloc;
    p->iface.free = nova_pool_iface_free;
    p->iface.ctx = p;
    *out = p;
    return NOVA_OK;
}

void nova_pool_destroy(nova_pool *pool)
{
    nova_pool_block *b;
    if (pool == NULL) {
        return;
    }
    b = pool->first;
    while (b != NULL) {
        nova_pool_block *next = b->next;
        nova_allocator_free(pool->parent, b, pool->block_bytes, pool->block_align);
        b = next;
    }
    nova_allocator_free(pool->parent, pool, sizeof(*pool), NOVA_ALIGNOF(nova_pool));
}

void *nova_pool_alloc(nova_pool *pool)
{
    void *obj;
    if (pool == NULL) {
        NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "pool must not be NULL");
        return NULL;
    }
    if (pool->free_list != NULL) {
        obj = pool->free_list;
        pool->free_list = pool->free_list->next;
    } else {
        if (pool->bump_block != NULL && pool->bump_index == pool->per_block) {
            pool->bump_block = pool->bump_block->next;
            pool->bump_index = 0;
        }
        if (pool->bump_block == NULL) {
            nova_pool_block *b =
                (nova_pool_block *)nova_allocator_alloc(pool->parent, pool->block_bytes, pool->block_align);
            if (b == NULL) {
                pool->failed++;
                NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "pool: cannot allocate a block of %zu bytes",
                           pool->block_bytes);
                return NULL;
            }
            b->next = NULL;
            memset(nova_pool_bitmap(b), 0, pool->bitmap_bytes);
            if (pool->last != NULL) {
                pool->last->next = b;
            } else {
                pool->first = b;
            }
            pool->last = b;
            pool->nblocks++;
            pool->bump_block = b;
            pool->bump_index = 0;
        }
        obj = nova_pool_slots(pool, pool->bump_block) + pool->bump_index * pool->stride;
        pool->bump_index++;
    }
    nova_pool_mark(pool, obj, false);
    pool->live++;
    pool->total_allocs++;
    if (pool->live > pool->peak_live) {
        pool->peak_live = pool->live;
    }
    return obj;
}

void nova_pool_free(nova_pool *pool, void *object)
{
    nova_pool_node *node;
    if (object == NULL) {
        return;
    }
    if (pool == NULL) {
        nova_panic(__FILE__, NOVA_LINE_, NOVA_FUNC, "nova_pool_free: pool is NULL for object %p", object);
    }
#if NOVA_POOL_DEBUG
    {
        size_t i = 0;
        nova_pool_block *b = nova_pool_find(pool, object, &i);
        if (b == NULL) {
            nova_panic(__FILE__, NOVA_LINE_, NOVA_FUNC, "nova_pool_free: %p does not belong to pool %p",
                       object, (void *)pool);
        }
        if (((unsigned)nova_pool_bitmap(b)[i / 8] >> (i % 8)) & 1u) {
            nova_panic(__FILE__, NOVA_LINE_, NOVA_FUNC, "nova_pool_free: double free of %p", object);
        }
        memset(object, NOVA_POOL_POISON, pool->stride);
    }
#endif
    nova_pool_mark(pool, object, true);
    node = (nova_pool_node *)object;
    node->next = pool->free_list;
    pool->free_list = node;
    pool->live--;
    pool->total_frees++;
}

void nova_pool_reset(nova_pool *pool)
{
#if NOVA_POOL_DEBUG
    nova_pool_block *b;
#endif
    if (pool == NULL) {
        return;
    }
#if NOVA_POOL_DEBUG
    for (b = pool->first; b != NULL; b = b->next) {
        memset(nova_pool_bitmap(b), 0, pool->bitmap_bytes);
        memset(nova_pool_slots(pool, b), NOVA_POOL_POISON, pool->per_block * pool->stride);
    }
#endif
    pool->free_list = NULL;
    pool->bump_block = pool->first;
    pool->bump_index = 0;
    pool->total_frees += pool->live;
    pool->live = 0;
}

bool nova_pool_owns(const nova_pool *pool, const void *ptr)
{
    return pool != NULL && ptr != NULL && nova_pool_find(pool, ptr, NULL) != NULL;
}

size_t nova_pool_object_size(const nova_pool *pool)
{
    return pool != NULL ? pool->stride : 0;
}

void nova_pool_stats(const nova_pool *pool, nova_memory_stats *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    if (pool == NULL) {
        return;
    }
    out->blocks_in_use = pool->live;
    out->peak_blocks_in_use = pool->peak_live;
    out->bytes_in_use = pool->live * pool->stride;
    out->peak_bytes_in_use = pool->peak_live * pool->stride;
    out->bytes_reserved = sizeof(*pool) + pool->nblocks * pool->block_bytes;
    out->total_allocations = pool->total_allocs;
    out->total_frees = pool->total_frees;
    out->failed_allocations = pool->failed;
    out->total_bytes_allocated = pool->total_allocs * (uint64_t)pool->stride;
}

const nova_allocator *nova_pool_allocator(nova_pool *pool)
{
    return pool != NULL ? &pool->iface : NULL;
}
