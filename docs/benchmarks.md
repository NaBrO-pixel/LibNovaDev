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

Benchmarks for memory pools/arenas, strings, hash maps, arrays, JSON, files,
logging and thread pools are added with their modules in later phases, with
comparisons against established alternatives where meaningful (e.g. glibc
malloc, cJSON/yyjson, `uthash`/`khash`).
