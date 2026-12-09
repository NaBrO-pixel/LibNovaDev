# Benchmarks

Benchmarks live in `benchmarks/` and are built with
`-DNOVA_BUILD_BENCHMARKS=ON` (CMake) or `-Dbenchmarks=true` (Meson). Each
measurement is the median of 7 runs.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DNOVA_BUILD_BENCHMARKS=ON
```

```bash
cmake --build build && ./build/benchmarks/bench_core
```

## Phase 1 results

Environment: Linux x86_64 cloud VM (4 vCPUs), GCC 13.3, `-O2`, shared
library, glibc malloc. Numbers vary between machines; compare relative values.

| Operation | ns/op |
|---|---:|
| Status-code success path through 3 call frames (`NOVA_TRY`) | 2.5 |
| Raise error + 2 trace frames + context prefix | 163 |
| Raise error with constant message | 46 |
| Raise error with native stack capture | 1 759 |
| `malloc` + `free`, 64 B (libc baseline) | 15.3 |
| `nova_allocator_alloc` + `free`, 64 B, system allocator | 14.9 |
| `nova_allocator_alloc` + `free`, 64 B, 64-byte aligned | 20.7 |
| Config string lookup, hit (1000 keys) | 17.4 |
| Config integer lookup + parse, hit (1000 keys) | 25.7 |
| Config lookup, miss (1000 keys) | 16.9 |
| Config replace existing value | 100 |

Observations:

* The success path of `NOVA_TRY` is free in practice; the error machinery
  only costs time when an error actually occurs.
* Formatting dominates error cost; stack capture adds ~1.6 µs, which is why it
  is off by default.
* The allocator indirection adds no measurable overhead over calling `malloc`
  directly (the difference is within noise).
* Configuration lookups are hash-indexed: cost is dominated by hashing the key
  and does not grow with the number of entries.

## Phase 2 results

Same environment, GCC 13.3 `-O3`, shared library, glibc 2.39, libstdc++.
Programs: `bench_memory`, `bench_strings`, `bench_collections` and
`bench_cxx_baseline` (identical workloads using the C++ standard library,
built when a C++ compiler is available).

### Memory: 1M allocations of 32 bytes, then release

| Strategy | ns/op |
|---|---:|
| `malloc` + `free` each (glibc baseline) | 14.9 |
| `nova_arena_alloc`, then `nova_arena_reset` | 6.5 |
| `nova_pool_alloc` + `nova_pool_free` each | 9.6 |
| `nova_pool_alloc`, then `nova_pool_reset` | 4.0 |
| `nova_tracker`, statistics only | 47.4 |
| `nova_tracker`, leaks + guards | 319 |

### Strings

| Operation | libNovaDev | C++ std | ns/op |
|---|---:|---:|---|
| Append 3 bytes, 1M times | 9.9 | 7.3 | per append |
| Append `"%d,"`, 1M times | 56.9 | 58.8 (`snprintf` + `append`) | per append |
| Find 18-byte needle at end of 1 MiB | 0.4 | 0.3 | per byte |
| UTF-8 validate, ASCII | 0.7 | — | per byte |
| UTF-8 validate, 3-byte sequences | 0.9 | — | per byte |
| Parse `"-1234567890"` as int64 | 26.0 | — | per parse |

### Collections

| Operation | libNovaDev | C++ std |
|---|---:|---:|
| Array push 1M ints | 7.0 | 2.3 (`vector`) |
| Array sum 1M ints | 0.3 | — |
| Deque push_back + pop_front (queue of 1k) | 13.8 | 1.0 (`deque`)¹ |
| Hash map insert 1M random u64 (from empty) | 254 | 263 (`unordered_map`) |
| Hash map lookup, hit (1M keys) | 28.6 | 25.3 |
| Hash map lookup, miss (1M keys) | 34.4 | 40.8 |
| Hash map insert 1M + remove all (per op) | 65.8 | 120.4 |
| Hash map insert 200k string keys | 227 | 218 |
| Hash map lookup 200k string keys | 59.0 | 47.6 |

¹ The C++ loop pops and pushes the same value; the compiler inlines it into
a few instructions. The C deque pays two library calls and two `memcpy`
calls per iteration.

Observations:

* Arenas and pools are 2–4x faster than `malloc`/`free` for small objects
  and release everything in O(blocks).
* The tracker is a diagnostic tool: statistics cost ~3x `malloc`, full leak
  and overrun checking ~20x (a global lock plus table maintenance).
* The hash map matches `std::unordered_map` on integer lookups and is ~2x
  faster under insert/remove churn (no per-node allocation). String-key
  lookups are ~25% slower (the key is hashed with `strlen` + a 64-bit hash
  and compared with `strcmp`; `std::string` caches the length).
* Generic C containers that copy elements through `memcpy` cannot match
  inlined C++ templates for primitive element types (array push 7 vs 2 ns);
  hot loops can index `data` directly.

Benchmarks for JSON, files, logging and thread pools are added with their
modules in later phases.
