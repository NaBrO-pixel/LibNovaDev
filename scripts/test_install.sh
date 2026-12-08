#!/bin/sh
# Install a CMake build tree into a temporary prefix and verify that
# downstream projects can consume it via find_package() and pkg-config,
# for both the shared and the static library.
#
# Usage: scripts/test_install.sh <build-dir> [work-dir]
set -eu
build=$1
work=${2:-"$(mktemp -d)"}
src=$(cd "$(dirname "$0")/.." && pwd)
prefix="$work/prefix"

rm -rf "$prefix"
cmake --install "$build" --prefix "$prefix"
libdir=$(ls -d "$prefix"/lib* | head -n1)

echo "== CMake find_package (default variant)"
cmake -S "$src/tests/consumer" -B "$work/consumer" -DCMAKE_PREFIX_PATH="$prefix" >/dev/null
cmake --build "$work/consumer"
for exe in consumer consumer_shared consumer_static; do
  if [ -x "$work/consumer/$exe" ]; then
    LD_LIBRARY_PATH="$libdir" DYLD_LIBRARY_PATH="$libdir" "$work/consumer/$exe"
  fi
done

echo "== CMake find_package (NovaDev_USE_STATIC=ON)"
cmake -S "$src/tests/consumer" -B "$work/consumer-static" -DCMAKE_PREFIX_PATH="$prefix" -DNovaDev_USE_STATIC=ON >/dev/null
cmake --build "$work/consumer-static"
"$work/consumer-static/consumer"

if command -v pkg-config >/dev/null 2>&1; then
  export PKG_CONFIG_PATH="$libdir/pkgconfig"
  cc=${CC:-cc}
  echo "== pkg-config novadev ($(pkg-config --modversion novadev))"
  # shellcheck disable=SC2046
  $cc "$src/tests/consumer/main.c" -o "$work/pc_shared" $(pkg-config --cflags --libs novadev)
  LD_LIBRARY_PATH="$libdir" DYLD_LIBRARY_PATH="$libdir" "$work/pc_shared"
  if pkg-config --exists novadev-static; then
    echo "== pkg-config --static novadev-static"
    # Link the archive explicitly so the shared library cannot be picked.
    # shellcheck disable=SC2046
    $cc "$src/tests/consumer/main.c" -o "$work/pc_static" $(pkg-config --cflags novadev-static) \
      "$libdir/libnovadev.a" $(pkg-config --static --libs-only-l novadev-static | sed 's/-lnovadev//') -lpthread
    "$work/pc_static"
  fi
fi
echo "install test passed"
