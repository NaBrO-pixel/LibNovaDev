# Module: memory (`<novadev/memory.h>`)

Memory management on top of the `nova_allocator` interface from
[core](core.md). Optional (`-DNOVA_MODULE_MEMORY=OFF` removes it); depends on
core and errors.

| Component | Use it for | Thread-safe |
|---|---|---|
| `nova_memory_*` wrappers | `malloc`-compatible calls with overflow checks | yes (libc) |
| `nova_memory_secure_zero` | erasing secrets the compiler must not optimise away | yes |
| `nova_arena` | many allocations that die together (requests, frames, parse trees) | no |
| `nova_pool` | many objects of one size with frequent alloc/free | no |
| `nova_tracker` | statistics, leak reports and overrun detection in tests and debug builds | yes |

Each of arena, pool and tracker exposes itself as a `const nova_allocator *`,
so they compose with each other and with every libNovaDev object that takes
an allocator:

```c
nova_tracker *t;
nova_arena *arena;
nova_config *cfg;

NOVA_TRY(nova_tracker_create(&t, NULL, NOVA_TRACKER_LEAKS | NOVA_TRACKER_GUARDS));
NOVA_TRY(nova_arena_create(&arena, 0, nova_tracker_allocator(t)));   /* arena blocks are tracked */
NOVA_TRY(nova_config_create(&cfg, nova_arena_allocator(arena)));     /* config lives in the arena */
...
nova_config_destroy(cfg);
nova_arena_destroy(arena);
if (nova_tracker_report_leaks(t, stderr) != 0) { /* leaks were printed */ }
nova_tracker_destroy(t);
```

## Wrappers

`nova_memory_alloc/calloc/alloc_array/realloc/realloc_array/free/dup` are
interchangeable with the libc functions (memory from one may be released by
the other). Differences from libc: size 0 always yields `NULL` (no
"unique pointer" ambiguity), every `count * size` product is overflow-checked,
and `nova_memory_realloc(p, 0)` frees `p` and returns `NULL` explicitly
(C23 makes `realloc(p, 0)` undefined). They never record errors.

`nova_memory_secure_zero` uses `SecureZeroMemory` on Windows and a call
through a `volatile` function pointer elsewhere, so the stores cannot be
removed as dead.

## Arena

```c
nova_arena *a;
NOVA_TRY(nova_arena_create(&a, 0, NULL));          /* 64 KiB blocks, system allocator */
char *name = nova_arena_strdup(a, "example");
int *nums = nova_arena_calloc(a, 100, sizeof(int), 0);

nova_arena_mark m = nova_arena_save(a);
scratch_work(a);                                   /* temporary allocations */
NOVA_TRY(nova_arena_restore(a, m));                /* ...released in O(blocks) */

nova_arena_reset(a);                               /* everything; keeps one block */
nova_arena_destroy(a);
```

* Allocation is a pointer bump; alignment is any power of two (0 = default).
* Requests larger than the block size get a dedicated block.
* `nova_arena_realloc` grows or shrinks the most recent allocation in place
  when it fits; otherwise it copies (old space is reclaimed at reset).
* Through `nova_arena_allocator()`, `free` of the most recent allocation
  rolls it back; other frees are no-ops (memory returns at reset/destroy).
* `nova_arena_restore` validates that the mark's block is still part of the
  arena and returns `NOVA_ERR_INVALID_ARGUMENT` for marks from another arena
  or marks invalidated by an earlier restore to an older point (when
  detectable).

## Pool

```c
nova_pool *p;
NOVA_TRY(nova_pool_create(&p, sizeof(struct node), 0, 0, NULL));
struct node *n = nova_pool_alloc(p);
nova_pool_free(p, n);
nova_pool_destroy(p);
```

* O(1) alloc and free through an intrusive free list; no per-object header.
* Objects are rounded up to the alignment (`nova_pool_object_size`) and to
  at least `sizeof(void *)`.
* Blocks are kept until `nova_pool_reset` (marks all objects free, reuses
  blocks) or `nova_pool_destroy`.
* **Debug builds of the library** (`NDEBUG` not defined) verify on every
  free that the pointer is an object slot of this pool and not already free,
  and abort with a diagnostic (`nova_panic`) otherwise. Freed objects are
  filled with `0xDD` to expose use-after-free. Release builds skip these
  checks for speed.
* As an allocator, the pool serves requests up to the object size and
  alignment and fails (`NULL`) for anything larger.

## Tracker

A thread-safe wrapper that forwards to a parent allocator:

| Flag | Adds | Cost (bench) |
|---|---|---|
| `NOVA_TRACKER_STATS` (0) | counters: bytes/blocks in use and peaks, totals, failures | ~47 ns per alloc+free |
| `NOVA_TRACKER_LEAKS` | a table of every live block: `nova_tracker_foreach`, `nova_tracker_report_leaks`, detection of frees of unknown pointers, double frees and wrong sizes | |
| `NOVA_TRACKER_STACKS` | allocation stack trace per block (implies LEAKS) | + stack capture |
| `NOVA_TRACKER_GUARDS` | 16 guard bytes after each block, verified on free/realloc and by `nova_tracker_check` | ~320 ns with LEAKS |

* An invalid free (unknown pointer, double free) is counted in
  `invalid_frees`, recorded as an error, and **not** forwarded to the parent,
  so it cannot corrupt the parent heap. A free with the wrong size is
  counted and the block is released with its recorded size.
* Guard violations are counted in `corruptions` and recorded as
  `NOVA_ERR_INTEGRITY` with the block address.
* `nova_tracker_destroy` does not free blocks that are still live (their
  owners may still use them); report them first.
* The tracker locks one mutex per operation; it is meant for tests,
  debugging and diagnostics rather than hot production paths.

Shape of a leak report with `NOVA_TRACKER_STACKS` on Linux (addresses and
symbols are illustrative):

```
leak #1: 24 bytes at 0x5581c6f0 (allocation 1)
    #0 nova_allocator_alloc+0x4c (libnovadev.so.0.2)
    #1 load_settings+0x31 (myapp)
    #2 main+0x12 (myapp)
1 leaked allocation(s), 24 bytes
```

## Statistics

`nova_memory_stats` is shared by arena, pool and tracker; fields that do not
apply are 0. `bytes_reserved` is memory obtained from the parent (arena
blocks, pool blocks, or tracker bookkeeping plus guarded user blocks).

## Limitations

* Arena and pool are not thread-safe; use one per thread or protect them.
  The tracker is thread-safe.
* Over-aligned requests are supported by the arena (any power of two) and by
  the pool's `align` parameter; the tracker forwards alignment to the parent.
* The tracker's leak table uses memory proportional to the number of live
  blocks: about 80 bytes each (40-byte records, table at most half full),
  plus 256 bytes each with `NOVA_TRACKER_STACKS`.
