/*
 * libNovaDev - memory.h
 *
 * Memory management on top of the nova_allocator interface (core.h):
 *
 *   - malloc-compatible convenience wrappers with overflow checking;
 *   - secure zeroing;
 *   - nova_arena:   region (bump) allocator with save/restore points;
 *   - nova_pool:    fixed-size object pool with O(1) alloc/free;
 *   - nova_tracker: thread-safe allocator wrapper collecting statistics,
 *                   with optional leak detection (including allocation stack
 *                   traces) and guard bytes that detect buffer overruns.
 *
 * Every component exposes itself as a `const nova_allocator *`, so they
 * compose: a tracker can wrap an arena, a pool can draw its blocks from a
 * tracker, and any libNovaDev object can allocate from any of them.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef NOVADEV_MEMORY_H
#define NOVADEV_MEMORY_H

#include <stdio.h>

#include "core.h"

NOVA_BEGIN_DECLS

/* ========================================================================== */
/* malloc-compatible wrappers                                                 */
/* ========================================================================== */

/*
 * These use the C library heap and are interchangeable with malloc/free:
 * memory from nova_memory_alloc() may be released with free() and vice
 * versa. They never record errors (they behave exactly like their libc
 * counterparts, plus overflow checks), and return NULL for size 0 so that a
 * NULL result always means "no memory was allocated".
 */

/** malloc(size); NULL if size is 0 or on failure. */
NOVA_NODISCARD NOVA_API void *nova_memory_alloc(size_t size);

/** calloc(count, size) with overflow check; NULL if the product is 0 or on failure. */
NOVA_NODISCARD NOVA_API void *nova_memory_calloc(size_t count, size_t size);

/** malloc(count * size) with overflow check (uninitialised). */
NOVA_NODISCARD NOVA_API void *nova_memory_alloc_array(size_t count, size_t size);

/**
 * realloc(ptr, size). size 0 frees ptr and returns NULL. On failure returns
 * NULL and ptr remains valid and unchanged.
 */
NOVA_NODISCARD NOVA_API void *nova_memory_realloc(void *ptr, size_t size);

/** realloc(ptr, count * size) with overflow check (overflow = failure, ptr kept). */
NOVA_NODISCARD NOVA_API void *nova_memory_realloc_array(void *ptr, size_t count, size_t size);

/** free(ptr). NULL is a no-op. */
NOVA_API void nova_memory_free(void *ptr);

/** Allocate a copy of size bytes at src (malloc-compatible). NULL if size is 0 or on failure. */
NOVA_NODISCARD NOVA_API void *nova_memory_dup(const void *src, size_t size);

/**
 * Fill n bytes with zero in a way the compiler may not optimise away, for
 * erasing secrets (keys, passwords) before memory is released.
 */
NOVA_API void nova_memory_secure_zero(void *ptr, size_t n);

/* ========================================================================== */
/* Statistics                                                                 */
/* ========================================================================== */

/** Statistics reported by trackers, arenas and pools. Fields that do not
 *  apply to a component are 0. */
typedef struct nova_memory_stats {
    size_t bytes_in_use;            /**< Bytes currently handed out to callers. */
    size_t peak_bytes_in_use;       /**< Maximum of bytes_in_use. */
    size_t blocks_in_use;           /**< Live allocations (objects for pools). */
    size_t peak_blocks_in_use;      /**< Maximum of blocks_in_use. */
    size_t bytes_reserved;          /**< Bytes obtained from the parent allocator (arena/pool/tracker overhead included). */
    uint64_t total_allocations;     /**< Successful allocations (realloc of NULL counts here). */
    uint64_t total_frees;           /**< Frees (realloc to 0 counts here). */
    uint64_t total_reallocations;   /**< Successful resizes. */
    uint64_t failed_allocations;    /**< Allocation or resize requests that failed. */
    uint64_t total_bytes_allocated; /**< Sum of all sizes ever handed out. */
    uint64_t invalid_frees;         /**< Frees of unknown pointers or with a wrong size (tracker with leak detection). */
    uint64_t corruptions;           /**< Guard-byte violations detected (tracker with guards). */
} nova_memory_stats;

/* ========================================================================== */
/* Arena                                                                      */
/* ========================================================================== */

/**
 * Region allocator: allocation is a pointer bump inside large blocks, and
 * memory is released all at once (reset/destroy) or back to a saved point.
 * Ideal for request- or frame-scoped data and for building complex
 * structures that die together.
 *
 * Individual frees are not supported, except that freeing or resizing the
 * most recent allocation through nova_arena_allocator() reuses its space.
 * Not thread-safe.
 */
typedef struct nova_arena nova_arena;

/** Default size of each block requested from the parent allocator. */
#define NOVA_ARENA_DEFAULT_BLOCK_SIZE ((size_t)64 * 1024)

/**
 * Create an arena.
 * @param block_size Size of blocks requested from @p parent (0 = default).
 *                   Allocations larger than a block get a dedicated block.
 * @param parent     Allocator for blocks; NULL = system allocator.
 */
NOVA_NODISCARD NOVA_API nova_status nova_arena_create(nova_arena **out, size_t block_size,
                                                      const nova_allocator *parent);

/** Release every block and the arena itself. NULL is a no-op. */
NOVA_API void nova_arena_destroy(nova_arena *arena);

/**
 * Allocate size bytes aligned to align (power of two, 0 = NOVA_DEFAULT_ALIGNMENT).
 * @return NULL (with an error recorded) if size is 0, align is invalid or
 *         memory is exhausted.
 */
NOVA_NODISCARD NOVA_API void *nova_arena_alloc(nova_arena *arena, size_t size, size_t align);

/** Zero-filled, overflow-checked allocation of count * size bytes. */
NOVA_NODISCARD NOVA_API void *nova_arena_calloc(nova_arena *arena, size_t count, size_t size, size_t align);

/**
 * Resize a block from this arena. The most recent allocation grows or shrinks
 * in place when it fits; otherwise a new block is allocated and the contents
 * copied (the old space is not reclaimed until reset). ptr NULL behaves like
 * alloc.
 */
NOVA_NODISCARD NOVA_API void *nova_arena_realloc(nova_arena *arena, void *ptr, size_t old_size, size_t new_size,
                                                 size_t align);

/** Copy size bytes into the arena. */
NOVA_NODISCARD NOVA_API void *nova_arena_memdup(nova_arena *arena, const void *src, size_t size);

/** NUL-terminated copy of s (or of its first n bytes) in the arena. */
NOVA_NODISCARD NOVA_API char *nova_arena_strdup(nova_arena *arena, const char *s);
NOVA_NODISCARD NOVA_API char *nova_arena_strndup(nova_arena *arena, const char *s, size_t n);

/** A saved arena position. Treat the fields as opaque. */
typedef struct nova_arena_mark {
    void *block;
    size_t offset;
    size_t bytes_in_use;
    size_t count;
} nova_arena_mark;

/** Remember the current position. */
NOVA_API nova_arena_mark nova_arena_save(const nova_arena *arena);

/**
 * Release everything allocated after @p mark was saved (blocks acquired
 * since then are returned to the parent). Marks saved after @p mark become
 * invalid. Restoring a mark from another arena or an invalidated mark is a
 * programming error (detected with NOVA_ERR_INVALID_ARGUMENT where possible).
 */
NOVA_API nova_status nova_arena_restore(nova_arena *arena, nova_arena_mark mark);

/** Release all allocations; keeps the first block for reuse. */
NOVA_API void nova_arena_reset(nova_arena *arena);

/** Statistics (bytes_in_use = bytes handed out, bytes_reserved = block memory). */
NOVA_API void nova_arena_stats(const nova_arena *arena, nova_memory_stats *out);

/**
 * The arena as a nova_allocator (valid for the arena's lifetime). free is a
 * no-op except for the most recent allocation; realloc follows
 * nova_arena_realloc().
 */
NOVA_API const nova_allocator *nova_arena_allocator(nova_arena *arena);

/* ========================================================================== */
/* Pool                                                                       */
/* ========================================================================== */

/**
 * Fixed-size object pool: O(1) allocation and release of equally sized
 * objects, no per-object header, memory obtained from the parent in blocks
 * and kept until reset/destroy. Not thread-safe.
 */
typedef struct nova_pool nova_pool;

/**
 * Create a pool.
 * @param object_size        Size of each object (> 0).
 * @param align              Object alignment (power of two, 0 = default).
 * @param objects_per_block  Objects per block (0 = enough for ~16 KiB, at least 8).
 */
NOVA_NODISCARD NOVA_API nova_status nova_pool_create(nova_pool **out, size_t object_size, size_t align,
                                                     size_t objects_per_block, const nova_allocator *parent);

/** Release all memory and the pool. NULL is a no-op. */
NOVA_API void nova_pool_destroy(nova_pool *pool);

/** Allocate one (uninitialised) object; NULL with an error recorded on failure. */
NOVA_NODISCARD NOVA_API void *nova_pool_alloc(nova_pool *pool);

/**
 * Return an object to the pool. NULL is a no-op. The pointer must come from
 * this pool and must not already be free; in debug builds of the library
 * this is verified (abort with a diagnostic otherwise) and freed objects are
 * filled with 0xDD to expose use-after-free.
 */
NOVA_API void nova_pool_free(nova_pool *pool, void *object);

/** Mark every object free; blocks are kept for reuse. */
NOVA_API void nova_pool_reset(nova_pool *pool);

/** @return true if @p ptr points to an object slot of this pool (O(blocks)). */
NOVA_API bool nova_pool_owns(const nova_pool *pool, const void *ptr);

/** Object size after rounding to the alignment. */
NOVA_API size_t nova_pool_object_size(const nova_pool *pool);

NOVA_API void nova_pool_stats(const nova_pool *pool, nova_memory_stats *out);

/**
 * The pool as a nova_allocator: requests with size <= the object size and
 * align <= the pool alignment are served from the pool; others fail (NULL).
 */
NOVA_API const nova_allocator *nova_pool_allocator(nova_pool *pool);

/* ========================================================================== */
/* Tracker                                                                    */
/* ========================================================================== */

/** Tracker options (bit flags). */
typedef enum nova_tracker_flags {
    NOVA_TRACKER_STATS = 0,       /**< Statistics only (always collected). */
    NOVA_TRACKER_LEAKS = 1u << 0, /**< Record every live allocation: leak reports, invalid-free detection. */
    NOVA_TRACKER_STACKS = 1u << 1,/**< Also capture an allocation stack trace (implies LEAKS). */
    NOVA_TRACKER_GUARDS = 1u << 2 /**< Guard bytes after each block, verified on free/realloc and by nova_tracker_check(). */
} nova_tracker_flags;

/**
 * Allocator wrapper that forwards to a parent allocator and records what
 * happens. All operations are internally synchronised, so one tracker may be
 * shared by every thread.
 */
typedef struct nova_tracker nova_tracker;

/** Maximum frames stored per allocation with NOVA_TRACKER_STACKS. */
#define NOVA_TRACKER_STACK_MAX 16

/** Create a tracker forwarding to @p parent (NULL = system). */
NOVA_NODISCARD NOVA_API nova_status nova_tracker_create(nova_tracker **out, const nova_allocator *parent,
                                                        unsigned flags);

/**
 * Destroy the tracker's bookkeeping. Blocks still allocated are NOT freed
 * (callers may still own them); report them first with
 * nova_tracker_report_leaks(). NULL is a no-op.
 */
NOVA_API void nova_tracker_destroy(nova_tracker *tracker);

/** The tracking allocator (valid for the tracker's lifetime). */
NOVA_API const nova_allocator *nova_tracker_allocator(nova_tracker *tracker);

/** Consistent snapshot of the statistics. */
NOVA_API void nova_tracker_stats(const nova_tracker *tracker, nova_memory_stats *out);

/** Description of one live allocation (valid during the visit only). */
typedef struct nova_allocation_info {
    const void *ptr;
    size_t size;
    size_t align;
    uint64_t sequence;    /**< 1 for the first allocation through this tracker, then increasing. */
    size_t stack_depth;   /**< 0 unless NOVA_TRACKER_STACKS. */
    void *const *stack;   /**< Allocation stack (see nova_stacktrace_describe in errors.h). */
} nova_allocation_info;

typedef bool (*nova_tracker_visit_fn)(void *user_data, const nova_allocation_info *info);

/**
 * Visit live allocations in allocation order (oldest first). The tracker is
 * locked during the visit: the callback must not allocate through it.
 * @return NOVA_ERR_UNSUPPORTED unless created with NOVA_TRACKER_LEAKS.
 */
NOVA_API nova_status nova_tracker_foreach(nova_tracker *tracker, nova_tracker_visit_fn fn, void *user_data);

/**
 * Print every live allocation (address, size, sequence and, if captured,
 * the stack) to @p stream (NULL = stderr).
 * @return The number of live allocations (0 also when leak detection is off).
 */
NOVA_API size_t nova_tracker_report_leaks(nova_tracker *tracker, FILE *stream);

/**
 * Verify the guard bytes of every live allocation.
 * @return NOVA_OK, NOVA_ERR_INTEGRITY (message names the first corrupted
 *         block) or NOVA_ERR_UNSUPPORTED without both LEAKS and GUARDS.
 */
NOVA_API nova_status nova_tracker_check(nova_tracker *tracker);

NOVA_END_DECLS

#endif /* NOVADEV_MEMORY_H */
