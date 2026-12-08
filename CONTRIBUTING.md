# Contributing

1. Follow [docs/api-conventions.md](docs/api-conventions.md); new public
   functions use the `nova_<module>_` prefix, return `nova_status` when they
   can fail, record an error message on failure, and document ownership.
2. Every change needs tests: normal behaviour, edge cases, invalid input
   (including NULL), and out-of-memory paths for allocating code
   (`nt_fail_allocator` in `tests/nova_test.h`).
3. Before submitting, run at least:

   ```bash
   cmake -S . -B build -DNOVA_WARNINGS_AS_ERRORS=ON && cmake --build build && ctest --test-dir build
   ```

   ```bash
   cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=Debug -DNOVA_SANITIZE=address,undefined && cmake --build build-asan && ctest --test-dir build-asan
   ```

4. Library code must compile warning-free as strict C11 on GCC, Clang and
   MSVC. Never silence a warning without a comment explaining why it is a
   false positive; never disable a failing test.
5. Add new source files to both `CMakeLists.txt` and `meson.build`.
6. Update `CHANGELOG.md` under *Unreleased*. When bumping the version, change
   `include/novadev/core.h`, `meson.build` and `CHANGELOG.md` together
   (`python3 scripts/check_version.py` verifies them).
7. Style: `.clang-format` (4-space indent, 120 columns, Linux braces).
