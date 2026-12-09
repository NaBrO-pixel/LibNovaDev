# libNovaDev

A portable, high-performance C11 infrastructure library for C and C++
projects: error handling, configuration, memory, strings, collections,
filesystem, time, logging, JSON, threading, async, networking, hashing and
compression — the code every project otherwise rewrites.

* **Portable**: Linux, Windows, macOS, FreeBSD; GCC, Clang, MSVC, MinGW.
* **No mandatory dependencies**; optional ones (zlib, TLS) only where a
  standard demands it.
* **Stable ABI**: opaque objects, explicitly numbered status codes,
  hidden-by-default symbols, versioned shared library.
* **Explicit ownership** and pluggable allocators throughout.
* **Verified**: strict warnings as errors, ASan/UBSan/TSan, Valgrind,
  out-of-memory injection, static *and* shared builds tested in CI.

> **Status: 0.2.0 — Phase 2 of 8.** The core, errors, memory, strings and
> collections modules are complete and tested. Other modules are not yet
> implemented; see the [roadmap](docs/architecture.md#phases). Pre-1.0 releases may change the
> API/ABI between minor versions.

## Modules

| Module | Header | Status |
|---|---|---|
| Core: version, platform detection, macros, status codes, allocators, configuration | `novadev/core.h` | ✅ 0.1 |
| Errors: context, propagation, diagnostics, stack traces, assertions | `novadev/errors.h` | ✅ 0.1 |
| Memory: wrappers, secure zero, arenas, pools, tracking allocator (statistics, leaks, overruns) | `novadev/memory.h` | ✅ 0.2 |
| Strings: views, growable strings, bounded C-string helpers, UTF-8/UTF-16 | `novadev/strings.h` | ✅ 0.2 |
| Collections: dynamic array, deque, intrusive list, hash map/set | `novadev/collections.h` | ✅ 0.2 |
| Filesystem, time, logging | — | Phase 3 |
| JSON | — | Phase 4 |
| Threading, async | — | Phase 5 |
| Networking | — | Phase 6 |
| Crypto/hashing, compression | — | Phase 7 |
| Testing framework | — | Phase 8 |

## Example

```c
#include <novadev/novadev.h>
#include <stdio.h>

static nova_status load(nova_config *cfg)
{
    NOVA_TRY_CTX(nova_config_load_file(cfg, "app.ini", NULL), "loading settings");
    NOVA_TRY(nova_config_load_env(cfg, "MYAPP_", NULL));   /* MYAPP_SERVER__PORT -> server.port */
    return NOVA_OK;
}

int main(void)
{
    nova_config *cfg = NULL;
    int64_t port = 0;
    if (nova_config_create(&cfg, NULL) != NOVA_OK || load(cfg) != NOVA_OK ||
        nova_config_get_int(cfg, "server.port", &port) != NOVA_OK) {
        /* e.g. "NOVA_ERR_PARSE: loading settings: app.ini: line 3, column 7: expected '=' after key" */
        nova_error_print(stderr, NOVA_ERROR_FORMAT_ALL);
        nova_config_destroy(cfg);
        return 1;
    }
    printf("port %lld\n", (long long)port);
    nova_config_destroy(cfg);
    return 0;
}
```

## Building

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
```

```bash
cmake --build build && ctest --test-dir build --output-on-failure
```

```bash
sudo cmake --install build
```

or with Meson: `meson setup build && meson test -C build`. Consume with
`find_package(NovaDev)` → `NovaDev::novadev`, or `pkg-config novadev`.
Full instructions, options and per-distribution commands:
[docs/building.md](docs/building.md).

## Documentation

* [Quick start](docs/quickstart.md)
* [Building and installing](docs/building.md)
* [API conventions: naming, errors, ownership, thread safety, ABI](docs/api-conventions.md)
* Module reference: [core](docs/modules/core.md), [errors](docs/modules/errors.md),
  [memory](docs/modules/memory.md), [strings](docs/modules/strings.md),
  [collections](docs/modules/collections.md)
* [Platform compatibility](docs/platforms.md)
* [Benchmarks](docs/benchmarks.md)
* [Architecture and roadmap](docs/architecture.md)
* [Contributing](CONTRIBUTING.md) · [Changelog](CHANGELOG.md)

## License

MIT — see [LICENSE](LICENSE).
