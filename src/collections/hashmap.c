/*
 * libNovaDev - hash map: open addressing with Robin Hood probing and
 * backward-shift deletion.
 *
 * Layout: one array of `capacity` slots of `stride` bytes, each holding
 *   uint32_t dist     0 = empty, else 1 + displacement from the home slot
 *   uint32_t hash     low 32 bits of the key's hash (home slot and filter)
 *   key bytes, then value bytes (each naturally aligned)
 * so that a probe touches a single cache line. capacity is a power of two
 * no larger than 2^31, so the home slot (hash & mask) is recoverable from
 * the stored 32 bits and growth never calls the hash function. The load
 * factor is kept at or below 7/8.
 *
 * SPDX-License-Identifier: MIT
 */
#include "../internal/nova_internal.h"

#include "novadev/collections.h"
#include "novadev/errors.h"

#include <string.h>

#define NOVA_HASHMAP_MIN_CAPACITY 8
/* Largest slot count (keeps dist in 32 bits and sizes far from overflow). */
#define NOVA_HASHMAP_MAX_CAPACITY ((size_t)1 << (sizeof(size_t) >= 8 ? 31 : 26))

/* Key handling selected at creation. */
enum { NOVA_HM_GENERIC, NOVA_HM_BYTES4, NOVA_HM_BYTES8, NOVA_HM_STRING };

struct nova_hashmap {
    const nova_allocator *alloc;
    int kind;
    size_t key_size;     /* bytes stored per key (sizeof(char *) for string keys) */
    size_t value_size;
    size_t key_offset;   /* from slot start */
    size_t value_offset; /* from slot start */
    size_t stride;
    nova_hash_fn hash;
    nova_equals_fn equals;
    unsigned flags;
    uint64_t seed;
    void *block;        /* slot array; NULL while capacity == 0 */
    size_t block_bytes;
    char *entries;
    size_t capacity;
    size_t count;
    char *scratch;      /* 2 * stride bytes for swaps */
};

static bool nova_hashmap_strkeys(const nova_hashmap *m)
{
    return (m->flags & NOVA_HASHMAP_STRING_KEYS) != 0;
}

uint64_t nova_hash_bytes(const void *key, size_t key_size, uint64_t seed)
{
    return nova__hash64(key, key_size, seed);
}

bool nova_equals_bytes(const void *a, const void *b, size_t key_size)
{
    return memcmp(a, b, key_size) == 0;
}

/* Largest power of two dividing n, capped at NOVA_DEFAULT_ALIGNMENT. */
static size_t nova_natural_align(size_t n)
{
    size_t a = 1;
    while (a < NOVA_DEFAULT_ALIGNMENT && n % (a * 2) == 0) {
        a *= 2;
    }
    return a;
}

typedef struct nova_hm_header {
    uint32_t dist;
    uint32_t hash;
} nova_hm_header;

static char *nova_hm_slot(const nova_hashmap *m, size_t i)
{
    return m->entries + i * m->stride;
}

static nova_hm_header *nova_hm_hdr(const nova_hashmap *m, size_t i)
{
    return (nova_hm_header *)(void *)nova_hm_slot(m, i);
}

/* Key bytes of slot i. */
static char *nova_hm_entry(const nova_hashmap *m, size_t i)
{
    return nova_hm_slot(m, i) + m->key_offset;
}

static uint32_t nova_hm_hash(const nova_hashmap *m, const void *key)
{
    uint64_t h;
    switch (m->kind) {
    case NOVA_HM_BYTES8: {
        uint64_t k;
        memcpy(&k, key, 8);
        h = nova__mix64(k ^ m->seed);
        break;
    }
    case NOVA_HM_BYTES4: {
        uint32_t k;
        memcpy(&k, key, 4);
        h = nova__mix64((uint64_t)k ^ m->seed);
        break;
    }
    case NOVA_HM_STRING: {
        const char *s = (const char *)key;
        h = nova__hash64(s, strlen(s), m->seed);
        break;
    }
    default:
        h = m->hash(key, m->key_size, m->seed);
        break;
    }
    /* Fold so that user hashes with weak low bits still spread. */
    return (uint32_t)(h ^ (h >> 32));
}

/* Compare the key stored in entry e with the caller's key. */
static bool nova_hm_eq(const nova_hashmap *m, const char *e, const void *key)
{
    switch (m->kind) {
    case NOVA_HM_BYTES8: {
        uint64_t a, b;
        memcpy(&a, e, 8);
        memcpy(&b, key, 8);
        return a == b;
    }
    case NOVA_HM_BYTES4: {
        uint32_t a, b;
        memcpy(&a, e, 4);
        memcpy(&b, key, 4);
        return a == b;
    }
    case NOVA_HM_STRING: {
        const char *stored;
        memcpy(&stored, e, sizeof(stored));
        return strcmp(stored, (const char *)key) == 0;
    }
    default:
        return m->equals(e, key, m->key_size);
    }
}

static size_t nova_hm_find(const nova_hashmap *m, const void *key, uint32_t h)
{
    size_t mask, i;
    uint32_t d = 1;
    if (m->count == 0) {
        return NOVA_NPOS;
    }
    mask = m->capacity - 1;
    i = (size_t)h & mask;
    for (;;) {
        const nova_hm_header *hd = nova_hm_hdr(m, i);
        if (hd->dist == 0 || hd->dist < d) {
            return NOVA_NPOS;
        }
        if (hd->hash == h && nova_hm_eq(m, nova_hm_entry(m, i), key)) {
            return i;
        }
        i = (i + 1) & mask;
        d++;
    }
}

/*
 * Place a slot image (header + key + value in `slot`; its header's hash is
 * set) for a key that is known to be absent. Capacity must have room.
 * Returns the index where it ended up. `slot` is clobbered.
 */
static size_t nova_hm_place(nova_hashmap *m, char *slot)
{
    nova_hm_header *in = (nova_hm_header *)(void *)slot;
    size_t mask = m->capacity - 1, i = (size_t)in->hash & mask, placed = NOVA_NPOS;
    char *tmp = m->scratch + m->stride;
    in->dist = 1;
    for (;;) {
        nova_hm_header *hd = nova_hm_hdr(m, i);
        if (hd->dist == 0) {
            memcpy(nova_hm_slot(m, i), slot, m->stride);
            return placed != NOVA_NPOS ? placed : i;
        }
        if (hd->dist < in->dist) {
            /* Robin Hood: the richer resident yields its slot. */
            memcpy(tmp, nova_hm_slot(m, i), m->stride);
            memcpy(nova_hm_slot(m, i), slot, m->stride);
            memcpy(slot, tmp, m->stride);
            if (placed == NOVA_NPOS) placed = i;
        }
        i = (i + 1) & mask;
        in->dist++;
    }
}

static nova_status nova_hm_resize(nova_hashmap *m, size_t new_cap)
{
    size_t total, i;
    char *old_entries = m->entries;
    void *old_block = m->block;
    size_t old_cap = m->capacity, old_bytes = m->block_bytes;
    void *block;

    if (new_cap > NOVA_HASHMAP_MAX_CAPACITY) {
        return NOVA_ERROR(NOVA_ERR_LIMIT_EXCEEDED, "hash map capacity limit reached");
    }
    if (nova_size_mul_overflow(new_cap, m->stride, &total)) {
        return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "hash map size overflows");
    }
    block = nova_allocator_alloc(m->alloc, total, NOVA_DEFAULT_ALIGNMENT);
    if (block == NULL) {
        return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "growing hash map to %zu slots", new_cap);
    }
    m->block = block;
    m->block_bytes = total;
    m->entries = (char *)block;
    m->capacity = new_cap;
    for (i = 0; i < new_cap; i++) {
        nova_hm_hdr(m, i)->dist = 0;
    }
    for (i = 0; i < old_cap; i++) {
        const char *old = old_entries + i * m->stride;
        if (((const nova_hm_header *)(const void *)old)->dist != 0) {
            memcpy(m->scratch, old, m->stride);
            (void)nova_hm_place(m, m->scratch);
        }
    }
    if (old_block != NULL) {
        nova_allocator_free(m->alloc, old_block, old_bytes, NOVA_DEFAULT_ALIGNMENT);
    }
    return NOVA_OK;
}

/* Make room for `count` entries at load factor <= 7/8. */
static nova_status nova_hm_ensure(nova_hashmap *m, size_t count)
{
    size_t cap = m->capacity < NOVA_HASHMAP_MIN_CAPACITY ? NOVA_HASHMAP_MIN_CAPACITY : m->capacity;
    if (count > NOVA_HASHMAP_MAX_CAPACITY / 8 * 7) {
        return NOVA_ERROR(NOVA_ERR_LIMIT_EXCEEDED, "too many hash map entries (%zu)", count);
    }
    while (count > cap / 8 * 7) {
        cap *= 2;
    }
    return cap == m->capacity ? NOVA_OK : nova_hm_resize(m, cap);
}

nova_status nova_hashmap_create(nova_hashmap **out, const nova_hashmap_options *opts)
{
    nova_hashmap *m;
    size_t key_size, kalign, valign, align, stride;
    const nova_allocator *alloc;
    nova_status st;
    if (out == NULL || opts == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "out and opts must not be NULL");
    }
    *out = NULL;
    if ((opts->flags & ~(unsigned)(NOVA_HASHMAP_STRING_KEYS | NOVA_HASHMAP_DETERMINISTIC)) != 0) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "unknown hash map flags 0x%x", opts->flags);
    }
    key_size = (opts->flags & NOVA_HASHMAP_STRING_KEYS) ? sizeof(char *) : opts->key_size;
    if (key_size == 0) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "key_size must be > 0");
    }
    if (key_size > ((size_t)1 << 24) || opts->value_size > ((size_t)1 << 24)) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "key or value size too large");
    }
    alloc = opts->allocator != NULL ? opts->allocator : nova_allocator_system();
    if (alloc->alloc == NULL || alloc->free == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "allocator must provide alloc and free");
    }
    kalign = nova_natural_align(key_size);
    valign = opts->value_size != 0 ? nova_natural_align(opts->value_size) : 1;
    align = NOVA_MAX(kalign, valign);
    m = (nova_hashmap *)nova_allocator_alloc(alloc, sizeof(*m), NOVA_ALIGNOF(nova_hashmap));
    if (m == NULL) {
        return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "allocating hash map");
    }
    memset(m, 0, sizeof(*m));
    m->alloc = alloc;
    m->key_size = key_size;
    m->value_size = opts->value_size;
    align = NOVA_MAX(align, NOVA_ALIGNOF(nova_hm_header));
    /* Sizes are bounded above (<= 2^24 each), so these cannot overflow. */
    if (nova_size_align_up(sizeof(nova_hm_header), kalign, &m->key_offset) ||
        nova_size_align_up(m->key_offset + key_size, valign, &m->value_offset) ||
        nova_size_align_up(m->value_offset + m->value_size, align, &stride)) {
        nova_allocator_free(alloc, m, sizeof(*m), NOVA_ALIGNOF(nova_hashmap));
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "key or value size too large");
    }
    m->stride = stride;
    m->hash = opts->hash != NULL ? opts->hash : nova_hash_bytes;
    m->equals = opts->equals != NULL ? opts->equals : nova_equals_bytes;
    m->flags = opts->flags;
    if (opts->flags & NOVA_HASHMAP_STRING_KEYS) {
        m->kind = NOVA_HM_STRING;
    } else if (m->hash == nova_hash_bytes && m->equals == nova_equals_bytes && (key_size == 8 || key_size == 4)) {
        /* Built-in behaviour for word-sized keys: hash and compare inline. */
        m->kind = key_size == 8 ? NOVA_HM_BYTES8 : NOVA_HM_BYTES4;
    } else {
        m->kind = NOVA_HM_GENERIC;
    }
    m->seed = (opts->flags & NOVA_HASHMAP_DETERMINISTIC) ? 0x6e6f76616465760aull : nova__hash_seed();
    m->scratch = (char *)nova_allocator_alloc(alloc, 2 * stride, NOVA_DEFAULT_ALIGNMENT);
    if (m->scratch == NULL) {
        nova_allocator_free(alloc, m, sizeof(*m), NOVA_ALIGNOF(nova_hashmap));
        return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "allocating hash map");
    }
    if (opts->initial_capacity != 0) {
        st = nova_hm_ensure(m, opts->initial_capacity);
        if (st != NOVA_OK) {
            nova_hashmap_destroy(m);
            return st;
        }
    }
    *out = m;
    return NOVA_OK;
}

static void nova_hm_free_key(nova_hashmap *m, size_t i)
{
    if (nova_hashmap_strkeys(m)) {
        char *s;
        memcpy(&s, nova_hm_entry(m, i), sizeof(s));
        nova_allocator_free(m->alloc, s, strlen(s) + 1, 1);
    }
}

void nova_hashmap_clear(nova_hashmap *map)
{
    size_t i;
    if (map == NULL || map->capacity == 0) {
        return;
    }
    for (i = 0; i < map->capacity; i++) {
        if (nova_hm_hdr(map, i)->dist != 0) {
            nova_hm_free_key(map, i);
            nova_hm_hdr(map, i)->dist = 0;
        }
    }
    map->count = 0;
}

void nova_hashmap_destroy(nova_hashmap *map)
{
    if (map == NULL) {
        return;
    }
    nova_hashmap_clear(map);
    if (map->block != NULL) {
        nova_allocator_free(map->alloc, map->block, map->block_bytes, NOVA_DEFAULT_ALIGNMENT);
    }
    nova_allocator_free(map->alloc, map->scratch, 2 * map->stride, NOVA_DEFAULT_ALIGNMENT);
    nova_allocator_free(map->alloc, map, sizeof(*map), NOVA_ALIGNOF(nova_hashmap));
}

size_t nova_hashmap_count(const nova_hashmap *map)
{
    return map != NULL ? map->count : 0;
}

nova_status nova_hashmap_reserve(nova_hashmap *map, size_t count)
{
    if (map == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "map must not be NULL");
    }
    return nova_hm_ensure(map, count);
}

static nova_status nova_hm_check(const nova_hashmap *map, const void *key)
{
    if (map == NULL || key == NULL) {
        return NOVA_ERROR(NOVA_ERR_INVALID_ARGUMENT, "map and key must not be NULL");
    }
    return NOVA_OK;
}

/*
 * Find or insert key. On insertion the value is zero-filled. *slot receives
 * the entry index. Leaves the map unchanged on failure.
 */
static nova_status nova_hm_upsert_impl(nova_hashmap *m, const void *key, size_t *slot, bool *inserted)
{
    uint32_t h;
    size_t i;
    nova_status st;
    char *e;
    h = nova_hm_hash(m, key);
    i = nova_hm_find(m, key, h);
    if (i != NOVA_NPOS) {
        *slot = i;
        *inserted = false;
        return NOVA_OK;
    }
    st = nova_hm_ensure(m, m->count + 1);
    if (st != NOVA_OK) {
        return st;
    }
    memset(m->scratch, 0, m->stride);
    ((nova_hm_header *)(void *)m->scratch)->hash = h;
    e = m->scratch + m->key_offset;
    if (nova_hashmap_strkeys(m)) {
        const char *s = (const char *)key;
        char *copy = nova__strndup(m->alloc, s, strlen(s));
        if (copy == NULL) {
            return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "copying hash map key");
        }
        memcpy(e, &copy, sizeof(copy));
    } else {
        memcpy(e, key, m->key_size);
    }
    *slot = nova_hm_place(m, m->scratch);
    m->count++;
    *inserted = true;
    return NOVA_OK;
}

/*
 * Find or insert key; on insertion the value is zero-filled and *slot
 * receives the entry index. Leaves the map unchanged on failure. A key that
 * points into the map's own storage is copied first (growth frees it).
 */
static nova_status nova_hm_upsert(nova_hashmap *m, const void *key, size_t *slot, bool *inserted)
{
    char small[64];
    void *kcopy = NULL;
    nova_status st;
    if (!nova_hashmap_strkeys(m) && m->block != NULL) {
        uintptr_t b = (uintptr_t)m->block, p = (uintptr_t)key;
        if (p >= b && p < b + m->block_bytes) {
            kcopy = m->key_size <= sizeof(small) ? small : nova_allocator_alloc(m->alloc, m->key_size, 0);
            if (kcopy == NULL) {
                return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "copying aliased key");
            }
            memcpy(kcopy, key, m->key_size);
            key = kcopy;
        }
    }
    st = nova_hm_upsert_impl(m, key, slot, inserted);
    if (kcopy != NULL && kcopy != (void *)small) {
        nova_allocator_free(m->alloc, kcopy, m->key_size, 0);
    }
    return st;
}

static void nova_hm_store_value(nova_hashmap *m, size_t i, const void *value)
{
    if (m->value_size == 0) {
        return;
    }
    if (value != NULL) {
        memmove(nova_hm_slot(m, i) + m->value_offset, value, m->value_size);
    } else {
        memset(nova_hm_slot(m, i) + m->value_offset, 0, m->value_size);
    }
}

nova_status nova_hashmap_put(nova_hashmap *map, const void *key, const void *value, bool *replaced)
{
    size_t i = 0;
    bool inserted = false;
    char small[64];
    void *vcopy = NULL;
    nova_status st = nova_hm_check(map, key);
    if (st != NOVA_OK) return st;
    /* value may point into the map (e.g. from nova_hashmap_get), which an
     * insertion can move: copy it aside first. */
    if (value != NULL && map->value_size != 0 && map->block != NULL) {
        uintptr_t b = (uintptr_t)map->block, p = (uintptr_t)value;
        if (p >= b && p < b + map->block_bytes) {
            vcopy = map->value_size <= sizeof(small) ? small
                                                      : nova_allocator_alloc(map->alloc, map->value_size, 0);
            if (vcopy == NULL) {
                return NOVA_ERROR(NOVA_ERR_OUT_OF_MEMORY, "copying aliased value");
            }
            memcpy(vcopy, value, map->value_size);
            value = vcopy;
        }
    }
    st = nova_hm_upsert(map, key, &i, &inserted);
    if (st == NOVA_OK) {
        nova_hm_store_value(map, i, value);
        if (replaced != NULL) *replaced = !inserted;
    }
    if (vcopy != NULL && vcopy != (void *)small) {
        nova_allocator_free(map->alloc, vcopy, map->value_size, 0);
    }
    return st;
}

nova_status nova_hashmap_insert(nova_hashmap *map, const void *key, const void *value)
{
    nova_status st = nova_hm_check(map, key);
    if (st != NOVA_OK) return st;
    if (nova_hm_find(map, key, nova_hm_hash(map, key)) != NOVA_NPOS) {
        return NOVA_ERROR(NOVA_ERR_ALREADY_EXISTS, "key already present in hash map");
    }
    return nova_hashmap_put(map, key, value, NULL);
}

nova_status nova_hashmap_get_or_insert(nova_hashmap *map, const void *key, void **value, bool *inserted)
{
    size_t i = 0;
    bool ins = false;
    nova_status st = nova_hm_check(map, key);
    if (st != NOVA_OK) return st;
    st = nova_hm_upsert(map, key, &i, &ins);
    if (st != NOVA_OK) return st;
    if (value != NULL) {
        *value = map->value_size != 0 ? nova_hm_slot(map, i) + map->value_offset : NULL;
    }
    if (inserted != NULL) *inserted = ins;
    return NOVA_OK;
}

void *nova_hashmap_get(const nova_hashmap *map, const void *key)
{
    size_t i;
    if (map == NULL || key == NULL) {
        return NULL;
    }
    i = nova_hm_find(map, key, nova_hm_hash(map, key));
    if (i == NOVA_NPOS) {
        return NULL;
    }
    return nova_hm_slot(map, i) + map->value_offset;
}

bool nova_hashmap_contains(const nova_hashmap *map, const void *key)
{
    return map != NULL && key != NULL && nova_hm_find(map, key, nova_hm_hash(map, key)) != NOVA_NPOS;
}

nova_status nova_hashmap_remove(nova_hashmap *map, const void *key, void *value_out)
{
    size_t i, j, mask;
    nova_status st = nova_hm_check(map, key);
    if (st != NOVA_OK) return st;
    i = nova_hm_find(map, key, nova_hm_hash(map, key));
    if (i == NOVA_NPOS) {
        return NOVA_ERR_NOT_FOUND;
    }
    if (value_out != NULL && map->value_size != 0) {
        memcpy(value_out, nova_hm_slot(map, i) + map->value_offset, map->value_size);
    }
    nova_hm_free_key(map, i);
    mask = map->capacity - 1;
    /* Backward shift: pull following displaced entries one slot closer to home. */
    for (j = (i + 1) & mask; nova_hm_hdr(map, j)->dist > 1; i = j, j = (j + 1) & mask) {
        memcpy(nova_hm_slot(map, i), nova_hm_slot(map, j), map->stride);
        nova_hm_hdr(map, i)->dist--;
    }
    nova_hm_hdr(map, i)->dist = 0;
    map->count--;
    return NOVA_OK;
}

nova_hashmap_iter nova_hashmap_iter_init(const nova_hashmap *map)
{
    nova_hashmap_iter it;
    it.map = map;
    it.index = 0;
    return it;
}

bool nova_hashmap_next(nova_hashmap_iter *it, const void **key, void **value)
{
    const nova_hashmap *m;
    if (it == NULL || it->map == NULL) {
        return false;
    }
    m = it->map;
    while (it->index < m->capacity) {
        size_t i = it->index++;
        if (nova_hm_hdr(m, i)->dist != 0) {
            char *e = nova_hm_entry(m, i);
            if (key != NULL) {
                if (nova_hashmap_strkeys(m)) {
                    const char *s;
                    memcpy(&s, e, sizeof(s));
                    *key = s;
                } else {
                    *key = e;
                }
            }
            if (value != NULL) {
                *value = m->value_size != 0 ? nova_hm_slot(m, i) + m->value_offset : NULL;
            }
            return true;
        }
    }
    return false;
}

void nova_hashmap_stats_get(const nova_hashmap *map, nova_hashmap_stats *out)
{
    size_t i, total = 0;
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    if (map == NULL) {
        return;
    }
    out->count = map->count;
    out->capacity = map->capacity;
    out->bytes = sizeof(*map) + map->block_bytes + 2 * map->stride;
    for (i = 0; i < map->capacity; i++) {
        if (nova_hm_hdr(map, i)->dist != 0) {
            size_t d = nova_hm_hdr(map, i)->dist - 1;
            total += d;
            if (d > out->max_probe) out->max_probe = d;
            if (nova_hashmap_strkeys(map)) {
                const char *s;
                memcpy(&s, nova_hm_entry(map, i), sizeof(s));
                out->bytes += strlen(s) + 1;
            }
        }
    }
    out->average_probe = map->count != 0 ? (double)total / (double)map->count : 0.0;
}
