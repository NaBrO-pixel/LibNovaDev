# Platform compatibility

## Support policy

| Platform | Compilers | Status |
|---|---|---|
| Linux x86_64 (glibc) | GCC, Clang | **Verified locally** (GCC 13.3, Clang 18.1; ASan+UBSan, TSan, Valgrind) and in CI |
| Windows x64 / x86 | MSVC 2019 16.8+, MinGW-w64 | **Compile-verified** locally (MinGW-w64 GCC 13 cross-compile, `-Werror`); tests run in CI (MSVC x64/Win32, MSVC ASan, MSYS2 UCRT64) |
| macOS (arm64, x86_64) | Apple Clang | Tests run in CI (including ASan+UBSan) |
| FreeBSD x86_64 | Clang | Tests run in CI (VM) |
| Linux musl, other architectures, NetBSD/OpenBSD | GCC, Clang | Expected to work (code paths exist); not continuously tested |

"Verified locally" means the full test suite was run during development on
that platform. Platforms listed as "tests run in CI" are covered by
`.github/workflows/ci.yml`; check the latest CI run for their current state.
No platform is claimed as supported unless CI exercises it.

## Platform-specific behaviour

| Area | POSIX | Windows |
|---|---|---|
| Thread-local error records | `_Thread_local` | `__declspec(thread)` (MSVC) / `_Thread_local` (MinGW, clang-cl) |
| One-time init | `pthread_once` | `InitOnceExecuteOnce` |
| Aligned allocation (> `NOVA_DEFAULT_ALIGNMENT`) | `posix_memalign` | `_aligned_malloc` / `_aligned_realloc` |
| File paths | UTF-8 passed through | UTF-8 → UTF-16, `_wfopen_s` |
| Environment import | `environ` (`_NSGetEnviron()` on macOS) | `GetEnvironmentStringsW`, names case-insensitive |
| Locale-independent numbers | `newlocale` + `uselocale` | `_create_locale` + `_strtod_l` / `_snprintf_l` |
| Stack capture | `backtrace()` (execinfo) | `RtlCaptureStackBackTrace` |
| Symbolisation | `dladdr` | module + offset |
| `strerror` | `strerror_r` (GNU or XSI variant, detected at compile time) | `strerror_s` |
| OS error text | — | `FormatMessageW` |

Windows: the minimum supported version is Windows 7 (`_WIN32_WINNT=0x0601`).

## Known limitations

* **musl** has no `<execinfo.h>`; stack traces are reported as unsupported
  unless libexecinfo is installed.
* **Windows** stack traces contain module-relative offsets, not function
  names (no DbgHelp dependency).
* The environment import in `nova_config_load_env` must not race with
  `setenv`/`putenv` in other threads (inherent to the C runtime).
