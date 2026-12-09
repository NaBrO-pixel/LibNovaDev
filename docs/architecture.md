# Architecture and implementation plan

This document describes how libNovaDev is organised, the design decisions
behind it, and the phased plan for completing it.

## Goals in one paragraph

A portable C11 library (usable from C and C++) that provides the
infrastructure most projects reimplement: error handling, memory management,
strings, collections, filesystem, time, logging, JSON, threading, async,
networking, hashing/crypto wrappers, compression and a test framework. It must
build with GCC, Clang and MSVC on Linux, Windows, macOS and FreeBSD, have no
mandatory third-party dependencies, keep a stable ABI, and be verified by
tests, sanitizers and benchmarks rather than by assertion.

## Repository layout

```
include/novadev/     public headers, one per module, plus novadev.h (umbrella)
src/<module>/        implementation of each module
src/internal/        shared private helpers (never installed, never exported)
tests/               test suite (+ tests/consumer: out-of-tree package test)
examples/            small, runnable programs (built and smoke-tested)
benchmarks/          micro-benchmarks
docs/                documentation (this directory)
cmake/               CMake modules, package config and pkg-config templates
scripts/             maintenance scripts used by CI
```

Deviation from the originally proposed layout: `src/internal/` was added.
Some helpers (UTF-8 validation, locale-independent number conversion, UTF-8
file opening on Windows, one-time initialisation) are needed by several
modules *before* the module that will eventually expose them publicly exists.
Keeping them in one private place avoids duplication and keeps them out of the
ABI. Each is promoted to a public API only when its module is implemented
(e.g. UTF-8 utilities in Phase 2's strings module).

## Module dependency graph

```
core <-> errors          (Phase 1, always built; mutually dependent by design)
memory      -> core, errors                           (Phase 2, optional)
strings     -> core, errors                           (Phase 2, optional)
collections -> core, errors                           (Phase 2, optional)
time        -> core                                   (Phase 3)
filesystem  -> core, memory, strings                  (Phase 3)
logging     -> core, time, filesystem, threading*     (Phase 3)
json        -> core, memory, strings, collections     (Phase 4)
threading   -> core, memory, time                     (Phase 5)
async       -> threading, time, collections           (Phase 5)
networking  -> core, memory, strings, time, async     (Phase 6)
crypto      -> core (+ optional system backend)       (Phase 7)
compression -> core (+ optional zlib)                 (Phase 7)
testing     -> core, time, strings                    (Phase 8)
```

`*` logging needs a mutex in Phase 3; it uses a minimal internal lock until
the threading module exists, then switches to it.

`core` and `errors` are a single unit: core functions record error details,
and the error module uses core's status codes. Both are always built. Every
other module will be optional (`NOVA_MODULE_<NAME>` in CMake), and the
build verifies that dependencies of enabled modules are also enabled
(`cmake/NovaModules.cmake`).

## Key design decisions

### Status codes, not exceptions or errno
Every fallible function returns `nova_status` (`NOVA_OK == 0`, errors > 0).
Values are explicitly numbered, never reused, and only appended, so they are
ABI-stable and safe to persist or transmit. Results come back through
out-parameters that are untouched on failure.

### Rich errors without allocation
Details (message, origin, propagation trace, OS error code, optional native
stack) live in a fixed-size **thread-local** record. Recording an error never
allocates and never takes a lock, so it works in out-of-memory situations and
has no cross-thread interference. This is the one piece of per-thread state in
the library and it is documented as such; there is no process-wide mutable
state.

### No global initialisation
There is no `nova_init()`. The only lazily-initialised process-wide object is
an immutable "C" numeric locale handle, created once via
`pthread_once`/`InitOnceExecuteOnce`.

### Explicit allocators
Every allocating object accepts a `const nova_allocator *` (NULL = system).
The `free` callback receives the block's size and alignment, which allows
arena and pool allocators (Phase 2) to work without per-block headers.

### Opaque objects
Objects with internal invariants (`nova_config` today, and later strings,
maps, files, sockets, ...) are opaque pointers with create/destroy functions,
so their layout can change without breaking the ABI. Plain data structures
returned *by* the library (`nova_error_info`) are always allocated by the
library, so fields can be appended.

### Strict, portable C
Library sources compile as ISO C11 with extensions disabled and an extensive
warning set (`-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion
-Wshadow ...`, `/W4` on MSVC); CI builds with warnings as errors. Platform
interfaces are requested through feature-test macros in exactly one place
(`src/internal/nova_internal.h`).

### Locale independence
Numeric parsing and formatting never depend on the process's `LC_NUMERIC`.
Verified by a test that switches to `de_DE.UTF-8` (comma decimal separator).

### Symbol visibility
Builds use `-fvisibility=hidden`; only functions marked `NOVA_API` are
exported. Internal helpers use the reserved `nova__` prefix.

## Phases

| Phase | Scope | Status |
|-------|-------|--------|
| 1 | Core architecture, build systems, types, status codes, errors, configuration | **Complete** (0.1.0) |
| 2 | Memory (tracking, statistics, leak detection, arenas, pools), strings, collections | **Complete** (0.2.0) |
| 3 | Filesystem, time, logging | Planned |
| 4 | JSON (RFC 8259 parser, writer, DOM, streaming) | Planned |
| 5 | Threading and async | Planned |
| 6 | Networking (TCP/UDP, DNS, URL, HTTP/1.1 client) | Planned |
| 7 | Cryptography (backed by system/audited libraries), compression (optional zlib) | Planned |
| 8 | Public testing framework, performance work, final documentation | Planned |

Each phase must build and pass its tests (including sanitizers) on every
supported platform before the next begins.

### Notes for later phases

* **Crypto (Phase 7):** no home-grown cryptography. SHA-2/SHA-3/HMAC/random
  will wrap platform providers (BCrypt on Windows, CommonCrypto on macOS,
  `getrandom`/`arc4random` for randomness) and optionally OpenSSL/libsodium,
  or vendor a small, well-known audited implementation where no system
  provider exists. CRC32 is not cryptographic and will be implemented
  directly. Security limitations will be documented per function.
* **Compression (Phase 7):** gzip/zlib through an optional zlib dependency;
  the module reports `NOVA_ERR_UNSUPPORTED` when built without it.
* **Networking (Phase 6):** HTTPS requires a TLS backend; the plan is an
  optional OpenSSL/Schannel/SecureTransport adapter with certificate
  verification on by default. Plain HTTP works without dependencies.
* **Testing (Phase 8):** the internal harness in `tests/nova_test.h` will be
  replaced by the public `testing` module and the test suite migrated.
