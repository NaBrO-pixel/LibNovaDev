# Building and installing

libNovaDev has **no mandatory third-party dependencies**. You need a C11
compiler and either CMake ≥ 3.16 or Meson ≥ 0.63. A C++ compiler is optional
(used for the C++ compatibility tests).

| Toolchain | Minimum | Notes |
|---|---|---|
| GCC | 7 | |
| Clang / Apple Clang | 6 / Xcode 11 | |
| MSVC | Visual Studio 2019 16.8 | C11 mode (`/std:c11`) requires CMake ≥ 3.21 |
| MinGW-w64 | GCC 8 | |

## CMake

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
```

```bash
cmake --build build --parallel
```

```bash
ctest --test-dir build --output-on-failure
```

```bash
sudo cmake --install build
```

### Options

| Option | Default | Description |
|---|---|---|
| `NOVA_BUILD_SHARED` | `ON` | Build the shared library (`libnovadev.so` / `.dylib` / `novadev.dll`). |
| `NOVA_BUILD_STATIC` | `ON` | Build the static library (`libnovadev.a`; `novadev_static.lib` on MSVC). |
| `NOVA_BUILD_TESTS` | `ON` when top-level | Test suite (every test runs against each built variant). |
| `NOVA_BUILD_EXAMPLES` | `ON` when top-level | Examples (also smoke-tested). |
| `NOVA_BUILD_BENCHMARKS` | `OFF` | Benchmarks. |
| `NOVA_ENABLE_STACKTRACE` | `ON` | Native stack traces in error records. |
| `NOVA_WARNINGS_AS_ERRORS` | `OFF` | `-Werror` / `/WX` (CI uses `ON`). |
| `NOVA_SANITIZE` | empty | e.g. `address,undefined` or `thread` (GCC/Clang); `address` on MSVC. |
| `NOVA_INSTALL` | `ON` when top-level | Generate install rules. |
| `NOVA_MODULE_<NAME>` | `ON` | Per-module selection: `NOVA_MODULE_MEMORY`, `NOVA_MODULE_STRINGS`, `NOVA_MODULE_COLLECTIONS`. `core` and `errors` are always built. Disabling a module that an enabled module depends on is a configure error. The generated `<novadev/novadev.h>` includes only the enabled modules and defines `NOVA_HAVE_MODULE_<NAME>` for each. The Meson build always builds every module. |

Installed files (GNUInstallDirs layout):

```
include/novadev/*.h
lib/libnovadev.so.0.1.0, libnovadev.so.0.1, libnovadev.so, libnovadev.a
lib/cmake/NovaDev/NovaDevConfig*.cmake, NovaDevTargets*.cmake
lib/pkgconfig/novadev.pc, novadev-static.pc
share/doc/NovaDev/{README.md,CHANGELOG.md,LICENSE}
```

Staged installs work as usual: `DESTDIR=/tmp/stage cmake --install build`
or `cmake --install build --prefix /opt/novadev`. The `.pc` files are
relocatable (`prefix=${pcfiledir}/../..`).

### Using as a subproject

```cmake
add_subdirectory(third_party/libNovaDev)      # or FetchContent
target_link_libraries(myapp PRIVATE NovaDev::novadev)   # or NovaDev::static
```

Tests, examples and install rules default to off when libNovaDev is not the
top-level project.

## Meson

```bash
meson setup build -Ddefault_library=both
```

```bash
meson compile -C build
```

```bash
meson test -C build
```

```bash
sudo meson install -C build
```

Options: `-Dtests=true|false`, `-Dexamples=true|false`,
`-Dbenchmarks=true|false`, `-Dstacktrace=auto|enabled|disabled`,
`-Dwarnings_as_errors=true|false`, plus the standard `default_library`
(`shared`, `static`, `both`) and `b_sanitize`. As a Meson subproject the
library is available as `dependency('novadev')`.

## Consuming the installed library

### CMake

```cmake
find_package(NovaDev 0.1 REQUIRED)
target_link_libraries(myapp PRIVATE NovaDev::novadev)
```

Targets: `NovaDev::novadev` (shared if installed, else static),
`NovaDev::shared`, `NovaDev::static`. Set `NovaDev_USE_STATIC=ON` before
`find_package` to make `NovaDev::novadev` the static library.

### pkg-config

```bash
cc main.c $(pkg-config --cflags --libs novadev)
```

```bash
cc main.c $(pkg-config --static --cflags --libs novadev-static)
```

`novadev-static.pc` adds `-DNOVA_STATIC`, which is **required on Windows**
when linking the static library (it disables `__declspec(dllimport)`) and
harmless elsewhere.

### Manually

Add `include/` to the include path and link `-lnovadev` (plus `-lpthread`
where needed, `-ldl` on glibc < 2.34, `-lexecinfo` on BSDs for static
linking). On Windows define `NOVA_STATIC` when linking `novadev_static.lib`.

## Linux distribution instructions

Install a compiler and CMake, then build as above.

Debian / Ubuntu:

```bash
sudo apt-get install -y build-essential cmake ninja-build pkg-config
```

Fedora / RHEL / CentOS Stream:

```bash
sudo dnf install -y gcc gcc-c++ cmake ninja-build pkgconf-pkg-config
```

Arch Linux:

```bash
sudo pacman -S --needed base-devel cmake ninja pkgconf
```

openSUSE:

```bash
sudo zypper install -y gcc gcc-c++ cmake ninja pkg-config
```

Alpine (musl; stack traces need `libexecinfo-dev` where available):

```bash
sudo apk add build-base cmake ninja pkgconf
```

Then:

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
```

```bash
cmake --build build && ctest --test-dir build && sudo cmake --install build
```

On multiarch systems (Debian/Ubuntu) `CMAKE_INSTALL_LIBDIR` defaults to
`lib/<triplet>` when the prefix is `/usr`. After installing to a non-default
prefix, run `sudo ldconfig` (or set `LD_LIBRARY_PATH`) for the shared library.

FreeBSD:

```bash
pkg install cmake ninja pkgconf
```

macOS (Homebrew):

```bash
brew install cmake ninja pkg-config
```

## Sanitizers and checking tools

```bash
cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=Debug -DNOVA_SANITIZE=address,undefined
```

```bash
cmake -S . -B build-tsan -DCMAKE_BUILD_TYPE=Debug -DNOVA_SANITIZE=thread
```

The test environment sets `ASAN_OPTIONS=allocator_may_return_null=1` because
some tests deliberately request impossible allocation sizes.

Valgrind:

```bash
valgrind --leak-check=full --error-exitcode=9 build/tests/test_config-shared
```

Install verification (what CI runs):

```bash
sh scripts/test_install.sh build
```
