/*
 * libNovaDev - collections.h
 *
 * Generic containers for C:
 *
 *   - nova_array:   contiguous growable array of fixed-size elements;
 *   - nova_deque:   growable ring buffer (O(1) push/pop at both ends),
 *                   usable as a queue or a stack;
 *   - nova_list:    intrusive doubly linked list (no allocation at all);
 *   - nova_hashmap: open-addressing hash map (Robin Hood probing) with
 *                   fixed-size keys and values, or owned C-string keys.
 *                   A map with value_size 0 is a hash set.
 *
 * Elements are copied in and out by value (memcpy of elem_size bytes).
 * Containers allocate through a nova_allocator and never abort on
 * allocation failure: operations return NOVA_ERR_OUT_OF_MEMORY (with an
 * error recorded) and leave the container unchanged. Element storage is
 * aligned to NOVA_DEFAULT_ALIGNMENT; over-aligned element types are not
 * supported. None of the containers is thread-safe.
 *
 * Pointers into a container (from get/at/slot functions) are invalidated by
 * any operation that adds or removes elements.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef NOVADEV_COLLECTIONS_H
#define NOVADEV_COLLECTIONS_H

#include "core.h"

NOVA_BEGIN_DECLS

/** Three-way comparison of two elements: <0, 0 or >0. */
typedef int (*nova_compare_fn)(const void *a, const void *b);

/* ========================================================================== */
/* Dynamic array                                                              */
/* ========================================================================== */

/**
 * Contiguous array. The struct is public so it can be embedded; treat the
 * fields as read-only. data is NULL while capacity is 0.
 */
typedef struct nova_array {
    void *data;
    size_t length;
    size_t capacity; /**< In elements. */
    size_t elem_size;
    const nova_allocator *allocator; /**< NULL = system allocator. */
} nova_array;

/** Unchecked typed element access: NOVA_ARRAY_AT(&a, int, i) = 5; */
#define NOVA_ARRAY_AT(arr, type, i) (((type *)(arr)->data)[i])

/** Initialise an empty array of elem_size-byte elements (elem_size > 0). */
NOVA_NODISCARD NOVA_API nova_status nova_array_init(nova_array *a, size_t elem_size, const nova_allocator *alloc);

/** Release storage; the array becomes empty (elem_size and allocator kept). NULL is a no-op. */
NOVA_API void nova_array_deinit(nova_array *a);

/** Remove all elements, keeping capacity. */
NOVA_API void nova_array_clear(nova_array *a);

/** Ensure capacity for at least min_capacity elements. */
NOVA_NODISCARD NOVA_API nova_status nova_array_reserve(nova_array *a, size_t min_capacity);

/** Set the length; new elements are zero-filled. */
NOVA_NODISCARD NOVA_API nova_status nova_array_resize(nova_array *a, size_t new_length);

/** Reduce capacity to the length (releasing storage when empty). */
NOVA_NODISCARD NOVA_API nova_status nova_array_shrink_to_fit(nova_array *a);

/** Pointer to element i, or NULL if i >= length. */
NOVA_API void *nova_array_get(const nova_array *a, size_t i);

/** Copy elem into position i (i < length, else NOVA_ERR_OUT_OF_RANGE). */
NOVA_NODISCARD NOVA_API nova_status nova_array_set(nova_array *a, size_t i, const void *elem);

/** Append a copy of elem (NULL appends a zeroed element). */
NOVA_NODISCARD NOVA_API nova_status nova_array_push(nova_array *a, const void *elem);

/** Append n elements from elems (NULL appends zeroed elements). elems may point into the array. */
NOVA_NODISCARD NOVA_API nova_status nova_array_push_n(nova_array *a, const void *elems, size_t n);

/** Append one zeroed element and return a pointer to it in *slot. */
NOVA_NODISCARD NOVA_API nova_status nova_array_push_slot(nova_array *a, void **slot);

/** Remove the last element, copying it to out (optional). NOVA_ERR_OUT_OF_RANGE if empty. */
NOVA_API nova_status nova_array_pop(nova_array *a, void *out);

/** Insert n elements before position i (i <= length). elems NULL inserts zeroed elements. */
NOVA_NODISCARD NOVA_API nova_status nova_array_insert_n(nova_array *a, size_t i, const void *elems, size_t n);
NOVA_NODISCARD NOVA_API nova_status nova_array_insert(nova_array *a, size_t i, const void *elem);

/** Remove element i, preserving order; copy it to out (optional). */
NOVA_API nova_status nova_array_remove(nova_array *a, size_t i, void *out);

/** Remove n elements starting at i (clamped to the end), preserving order. */
NOVA_API nova_status nova_array_remove_range(nova_array *a, size_t i, size_t n);

/** Remove element i in O(1) by moving the last element into its place. */
NOVA_API nova_status nova_array_swap_remove(nova_array *a, size_t i, void *out);

/** Sort with cmp (not stable). */
NOVA_API void nova_array_sort(nova_array *a, nova_compare_fn cmp);

/** Binary search a sorted array: index of an element equal to key, or NOVA_NPOS. */
NOVA_API size_t nova_array_bsearch(const nova_array *a, const void *key, nova_compare_fn cmp);

/** Index of the first element at which cmp(key, elem) == 0 (linear search), or NOVA_NPOS. */
NOVA_API size_t nova_array_find(const nova_array *a, const void *key, nova_compare_fn cmp);

/* ========================================================================== */
/* Deque (ring buffer)                                                        */
/* ========================================================================== */

/** Growable ring buffer. Public for embedding; fields are read-only. */
typedef struct nova_deque {
    void *data;
    size_t head;     /**< Index of the front element. */
    size_t length;
    size_t capacity; /**< In elements; 0 or a power of two. */
    size_t elem_size;
    const nova_allocator *allocator;
} nova_deque;

NOVA_NODISCARD NOVA_API nova_status nova_deque_init(nova_deque *d, size_t elem_size, const nova_allocator *alloc);
NOVA_API void nova_deque_deinit(nova_deque *d);
NOVA_API void nova_deque_clear(nova_deque *d);
NOVA_NODISCARD NOVA_API nova_status nova_deque_reserve(nova_deque *d, size_t min_capacity);
/** elem NULL pushes a zeroed element. */
NOVA_NODISCARD NOVA_API nova_status nova_deque_push_back(nova_deque *d, const void *elem);
NOVA_NODISCARD NOVA_API nova_status nova_deque_push_front(nova_deque *d, const void *elem);
/** Remove an element, copying it to out (optional). NOVA_ERR_OUT_OF_RANGE if empty. */
NOVA_API nova_status nova_deque_pop_back(nova_deque *d, void *out);
NOVA_API nova_status nova_deque_pop_front(nova_deque *d, void *out);
/** Pointer to element i counted from the front, or NULL if out of range. */
NOVA_API void *nova_deque_get(const nova_deque *d, size_t i);
NOVA_API void *nova_deque_front(const nova_deque *d);
NOVA_API void *nova_deque_back(const nova_deque *d);

/* ========================================================================== */
/* Intrusive doubly linked list                                               */
/* ========================================================================== */

/** Embed this in your struct; recover the struct with NOVA_CONTAINER_OF. */
typedef struct nova_list_node {
    struct nova_list_node *prev;
    struct nova_list_node *next;
} nova_list_node;

/**
 * Circular list with a sentinel. Must be initialised with nova_list_init()
 * (it points to itself, so it cannot be zero-initialised) and must not be
 * copied by value while non-empty. The list never allocates or frees.
 */
typedef struct nova_list {
    nova_list_node head;
    size_t length;
} nova_list;

NOVA_API void nova_list_init(nova_list *l);
NOVA_API bool nova_list_is_empty(const nova_list *l);
NOVA_API size_t nova_list_length(const nova_list *l);
NOVA_API void nova_list_push_front(nova_list *l, nova_list_node *node);
NOVA_API void nova_list_push_back(nova_list *l, nova_list_node *node);
/** Insert node before/after pos (pos must be in l). */
NOVA_API void nova_list_insert_before(nova_list *l, nova_list_node *pos, nova_list_node *node);
NOVA_API void nova_list_insert_after(nova_list *l, nova_list_node *pos, nova_list_node *node);
/** Unlink node (which must be in l); its links are reset to NULL. */
NOVA_API void nova_list_remove(nova_list *l, nova_list_node *node);
/** Unlink and return the first/last node, or NULL if empty. */
NOVA_API nova_list_node *nova_list_pop_front(nova_list *l);
NOVA_API nova_list_node *nova_list_pop_back(nova_list *l);
/** First/last node, or NULL if empty. */
NOVA_API nova_list_node *nova_list_front(const nova_list *l);
NOVA_API nova_list_node *nova_list_back(const nova_list *l);
/** Next/previous node, or NULL at the end. */
NOVA_API nova_list_node *nova_list_next(const nova_list *l, const nova_list_node *node);
NOVA_API nova_list_node *nova_list_prev(const nova_list *l, const nova_list_node *node);
/** Move every node of src to the end of dst (src becomes empty). O(1). */
NOVA_API void nova_list_append_list(nova_list *dst, nova_list *src);
/** Unlink all nodes (does not touch the nodes' owners). */
NOVA_API void nova_list_clear(nova_list *l);

/** Compare the structs containing two nodes. */
typedef int (*nova_list_compare_fn)(const nova_list_node *a, const nova_list_node *b);
/** Stable merge sort, O(n log n), no allocation. */
NOVA_API void nova_list_sort(nova_list *l, nova_list_compare_fn cmp);

/**
 * Iterate: NOVA_LIST_FOREACH(node, &list) { ... }. The current node must not
 * be removed inside the loop; use NOVA_LIST_FOREACH_SAFE for that.
 */
#define NOVA_LIST_FOREACH(node, list) \
    for ((node) = (list)->head.next; (node) != &(list)->head; (node) = (node)->next)
#define NOVA_LIST_FOREACH_SAFE(node, tmp, list)                                       \
    for ((node) = (list)->head.next, (tmp) = (node)->next; (node) != &(list)->head; \
         (node) = (tmp), (tmp) = (node)->next)

/* ========================================================================== */
/* Hash map                                                                   */
/* ========================================================================== */

typedef struct nova_hashmap nova_hashmap;

/** Hash key_size bytes at key with a seed. */
typedef uint64_t (*nova_hash_fn)(const void *key, size_t key_size, uint64_t seed);
/** Key equality. */
typedef bool (*nova_equals_fn)(const void *a, const void *b, size_t key_size);

/** Hash map flags. */
typedef enum nova_hashmap_flags {
    /**
     * Keys are NUL-terminated strings: the key argument of every function is
     * the `const char *` itself, the map stores its own copy, and iteration
     * yields `const char *` keys. key_size, hash and equals are ignored.
     */
    NOVA_HASHMAP_STRING_KEYS = 1u << 0,
    /**
     * Use a fixed hash seed instead of a per-map random one, giving a
     * reproducible iteration order (for tests and golden files). Only use
     * for trusted keys: a fixed seed makes collision attacks easier.
     */
    NOVA_HASHMAP_DETERMINISTIC = 1u << 1
} nova_hashmap_flags;

typedef struct nova_hashmap_options {
    size_t key_size;          /**< Bytes per key (> 0 unless STRING_KEYS). */
    size_t value_size;        /**< Bytes per value; 0 makes a set. */
    nova_hash_fn hash;        /**< NULL = built-in hash of the key bytes. */
    nova_equals_fn equals;    /**< NULL = memcmp of the key bytes. */
    const nova_allocator *allocator; /**< NULL = system allocator. */
    unsigned flags;           /**< nova_hashmap_flags. */
    size_t initial_capacity;  /**< Expected element count (0 = small default). */
} nova_hashmap_options;

/**
 * Create a map. Keys compared byte-wise must not contain padding bytes with
 * indeterminate values (zero the key struct before filling it in) or must
 * use a custom hash/equals.
 */
NOVA_NODISCARD NOVA_API nova_status nova_hashmap_create(nova_hashmap **out, const nova_hashmap_options *opts);

/** Destroy the map (and its copies of string keys). NULL is a no-op. */
NOVA_API void nova_hashmap_destroy(nova_hashmap *map);

/** Remove all entries, keeping capacity. */
NOVA_API void nova_hashmap_clear(nova_hashmap *map);

NOVA_API size_t nova_hashmap_count(const nova_hashmap *map);

/** Ensure room for count entries without rehashing. */
NOVA_NODISCARD NOVA_API nova_status nova_hashmap_reserve(nova_hashmap *map, size_t count);

/**
 * Insert or overwrite. value NULL stores a zeroed value.
 * @param replaced Optional: set to true if the key was already present.
 */
NOVA_NODISCARD NOVA_API nova_status nova_hashmap_put(nova_hashmap *map, const void *key, const void *value,
                                                     bool *replaced);

/** Insert only if absent; NOVA_ERR_ALREADY_EXISTS otherwise (map unchanged). */
NOVA_NODISCARD NOVA_API nova_status nova_hashmap_insert(nova_hashmap *map, const void *key, const void *value);

/**
 * Find or create the entry for key and return a pointer to its value
 * storage in *value (zero-filled when newly created; NULL for sets).
 * @param inserted Optional: set to true if the entry was created.
 */
NOVA_NODISCARD NOVA_API nova_status nova_hashmap_get_or_insert(nova_hashmap *map, const void *key, void **value,
                                                               bool *inserted);

/** Pointer to the value stored for key, or NULL if absent (for sets: a
 *  non-NULL dummy pointer when present). Valid until the next mutation. */
NOVA_API void *nova_hashmap_get(const nova_hashmap *map, const void *key);

NOVA_API bool nova_hashmap_contains(const nova_hashmap *map, const void *key);

/** Remove key, copying its value to value_out (optional). NOVA_ERR_NOT_FOUND if absent (no error recorded). */
NOVA_API nova_status nova_hashmap_remove(nova_hashmap *map, const void *key, void *value_out);

/**
 * Iteration (unspecified order). The map must not be modified during
 * iteration.
 *
 *     nova_hashmap_iter it = nova_hashmap_iter_init(map);
 *     const void *key; void *value;
 *     while (nova_hashmap_next(&it, &key, &value)) { ... }
 */
typedef struct nova_hashmap_iter {
    const nova_hashmap *map;
    size_t index;
} nova_hashmap_iter;

NOVA_API nova_hashmap_iter nova_hashmap_iter_init(const nova_hashmap *map);

/** Advance; key/value (optional) receive the entry. For string-key maps
 *  *key is the `const char *` itself. Returns false at the end. */
NOVA_API bool nova_hashmap_next(nova_hashmap_iter *it, const void **key, void **value);

/** Built-in hash and equality, usable from custom functions. */
NOVA_API uint64_t nova_hash_bytes(const void *key, size_t key_size, uint64_t seed);
NOVA_API bool nova_equals_bytes(const void *a, const void *b, size_t key_size);

/** Probe statistics for tuning and tests. */
typedef struct nova_hashmap_stats {
    size_t count;
    size_t capacity;      /**< Slots. */
    size_t max_probe;     /**< Longest displacement from the home slot. */
    double average_probe; /**< Mean displacement. */
    size_t bytes;         /**< Memory held by the map. */
} nova_hashmap_stats;

NOVA_API void nova_hashmap_stats_get(const nova_hashmap *map, nova_hashmap_stats *out);

NOVA_END_DECLS

#endif /* NOVADEV_COLLECTIONS_H */
