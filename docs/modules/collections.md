# Module: collections (`<novadev/collections.h>`)

Generic containers for C. Optional (`-DNOVA_MODULE_COLLECTIONS=OFF`);
depends on core and errors.

| Container | Complexity | Notes |
|---|---|---|
| `nova_array` | push amortised O(1), insert/remove O(n), index O(1) | contiguous; `NOVA_ARRAY_AT` for typed access |
| `nova_deque` | push/pop at both ends O(1), index O(1) | power-of-two ring buffer; queue or stack |
| `nova_list` | all link operations O(1), sort O(n log n) | intrusive: never allocates |
| `nova_hashmap` | expected O(1) put/get/remove | Robin Hood open addressing; value_size 0 = set |

## Common rules

* Elements, keys and values are copied **by value** (`elem_size` bytes).
* Containers allocate through a `nova_allocator` (`NULL` = system). On
  failure an operation returns `NOVA_ERR_OUT_OF_MEMORY` (with an error
  recorded) and leaves the container unchanged; nothing aborts.
* Element storage is aligned to `NOVA_DEFAULT_ALIGNMENT`; over-aligned
  element types are not supported.
* Pointers returned by `get`/`front`/`get_or_insert`/iteration are
  invalidated by the next operation that adds or removes elements.
* Inputs may point into the container itself (pushing an element of the
  array onto the array, putting a value obtained from the map): this is
  handled even when the operation reallocates.
* Not thread-safe.

## Array

```c
nova_array a;
NOVA_TRY(nova_array_init(&a, sizeof(int), NULL));
for (int i = 0; i < 10; i++) NOVA_TRY(nova_array_push(&a, &i));
nova_array_sort(&a, cmp_int);
size_t at = nova_array_bsearch(&a, &(int){7}, cmp_int);   /* NOVA_NPOS if absent */
printf("%d\n", NOVA_ARRAY_AT(&a, int, at));
nova_array_deinit(&a);
```

`push_slot` returns a pointer to a new zeroed element for in-place
construction; `swap_remove` removes in O(1) without preserving order.

## Deque

`push_back`/`pop_front` make a FIFO queue, `push_back`/`pop_back` a stack.
Popping an empty deque returns `NOVA_ERR_OUT_OF_RANGE` without recording an
error (it is an expected condition in loops).

## Intrusive list

```c
struct job { int priority; nova_list_node link; };

nova_list queue;
nova_list_init(&queue);                     /* required: the list points to itself */
nova_list_push_back(&queue, &job->link);

nova_list_node *n;
NOVA_LIST_FOREACH(n, &queue) {
    struct job *j = NOVA_CONTAINER_OF(n, struct job, link);
}
```

The list owns nothing: removing a node does not free its struct. Use
`NOVA_LIST_FOREACH_SAFE` to remove nodes while iterating. `nova_list_sort` is
a stable bottom-up merge sort that needs no memory.

## Hash map

```c
nova_hashmap *counts;
nova_hashmap_options o = {0};
o.value_size = sizeof(int);
o.flags = NOVA_HASHMAP_STRING_KEYS;          /* keys are C strings, copied by the map */
NOVA_TRY(nova_hashmap_create(&counts, &o));

int *n;
NOVA_TRY(nova_hashmap_get_or_insert(counts, "apple", (void **)&n, NULL));
(*n)++;

nova_hashmap_iter it = nova_hashmap_iter_init(counts);
const void *key; void *value;
while (nova_hashmap_next(&it, &key, &value))
    printf("%s=%d\n", (const char *)key, *(int *)value);
nova_hashmap_destroy(counts);
```

* Keys are either fixed-size byte blobs (`key_size`, hashed and compared
  byte-wise, or with custom `hash`/`equals`) or NUL-terminated strings
  (`NOVA_HASHMAP_STRING_KEYS`, the map owns copies).
* **Struct keys compared byte-wise must have deterministic padding**: zero
  the struct with `memset` before filling it in, or supply `hash`/`equals`.
* Each map uses a random per-process seed, which makes iteration order vary
  between runs and hinders casual hash-flooding. `NOVA_HASHMAP_DETERMINISTIC`
  fixes the seed for reproducible order (tests, golden files). The hash is
  **not** cryptographic; do not rely on it against determined attackers who
  can observe timing.
* Implementation: one array of slots holding a header (probe distance and
  32-bit hash), the key and the value, so a probe touches one cache line;
  Robin Hood insertion keeps probe lengths short and uniform; deletion uses
  backward shifting (no tombstones), so performance does not degrade under
  churn. Load factor is at most 7/8. Capacity is limited to 2^31 slots.
* Word-sized keys (4 or 8 bytes) with the built-in hash/equality are hashed
  and compared inline.

## Performance (see [benchmarks](../benchmarks.md))

With 1M random 64-bit keys the hash map matches `std::unordered_map` on
lookups (29 vs 25 ns hit, 34 vs 41 ns miss) and is ~2x faster under
insert/remove churn. `nova_array` push and `nova_deque` push/pop pay a
function call and a `memcpy` per element (7 ns and 14 ns per operation)
where C++ templates inline everything; for hot loops over primitive types
access `data` directly or reserve capacity up front.
