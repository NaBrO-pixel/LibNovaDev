# Changelog

All notable changes to this project are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/); the project uses
[Semantic Versioning](https://semver.org/) (before 1.0, minor versions may
break the API/ABI).

## [Unreleased]

## [0.1.0] - 2026-12-08

Phase 1: core architecture, build systems, types and errors.

### Added
- `core.h`: version macros and runtime checks (`nova_version`,
  `nova_version_string`, `nova_version_compatible`); OS / compiler /
  architecture / byte-order detection; common macros (`NOVA_API`,
  `NOVA_NODISCARD`, `NOVA_PRINTF`, `NOVA_STATIC_ASSERT`, `NOVA_ARRAY_SIZE`,
  `NOVA_CONTAINER_OF`, ...); overflow-checked size arithmetic.
- Stable `nova_status` codes with names, descriptions, validity and
  retryability queries, and errno / Win32 / WSA mappings.
- `nova_platform_query`: OS, architecture, compiler, CPU count, page size,
  build features.
- Allocator interface (`nova_allocator`) with size- and alignment-aware
  free, the system allocator, and alloc/calloc/realloc/free helpers.
- `nova_config`: ordered, hash-indexed configuration store with strictly
  validated typed accessors (int64 with hex/octal/binary and separators,
  bool, locale-independent shortest round-trip double), INI parsing with
  sections, quoting, escapes and precise error locations, file loading
  (UTF-8 paths on all platforms) and environment-variable import.
- `errors.h`: allocation-free thread-local error records with message,
  origin, OS error code, propagation trace and optional native stack trace;
  `NOVA_ERROR`, `NOVA_ERROR_ERRNO`, `NOVA_ERROR_WIN32`, `NOVA_TRY`,
  `NOVA_TRY_CTX`, `NOVA_CHECK_ARG`, `NOVA_ASSERT`; formatting with snprintf
  semantics; `nova_panic`.
- CMake build (shared + static, symbol visibility, sanitizers, module
  registry, install, CMake package `NovaDev::novadev|shared|static`,
  relocatable pkg-config files) and an equivalent Meson build.
- Test suite run against both library variants: unit, edge-case,
  invalid-input, out-of-memory-injection, thread-isolation, locale, death,
  C++ compatibility and header self-containment tests; install/consumer test.
- GitHub Actions CI: Linux GCC/Clang, sanitizers, Valgrind, macOS, Windows
  MSVC (x64/Win32, ASan) and MinGW, FreeBSD, Meson on three OSes.
- Documentation, examples and Phase 1 benchmarks.
