# libNovaDev documentation

| Document | Contents |
|---|---|
| [quickstart.md](quickstart.md) | Build, install, first program |
| [building.md](building.md) | CMake and Meson options, installation, distributions, consuming the library, sanitizers |
| [api-conventions.md](api-conventions.md) | Naming, return values, error handling, memory ownership, thread safety, ABI policy |
| [modules/core.md](modules/core.md) | API reference: version, platform, macros, status codes, allocators, configuration |
| [modules/errors.md](modules/errors.md) | API reference: error records, propagation, diagnostics, stack traces |
| [modules/memory.md](modules/memory.md) | API reference: wrappers, arenas, pools, tracking allocator |
| [modules/strings.md](modules/strings.md) | API reference: string views, owning strings, C-string helpers, Unicode |
| [modules/collections.md](modules/collections.md) | API reference: array, deque, intrusive list, hash map |
| [platforms.md](platforms.md) | Supported platforms, what is verified where, platform-specific behaviour |
| [benchmarks.md](benchmarks.md) | How to run benchmarks; current results |
| [architecture.md](architecture.md) | Layout, module graph, design decisions, phased roadmap |

The public headers in `include/novadev/` carry complete reference comments
for every function and are the authoritative specification.
