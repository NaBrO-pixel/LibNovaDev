# Meson build for libNovaDev. Mirrors CMakeLists.txt; see docs/building.md.
#
#   meson setup build -Ddefault_library=both
#   meson compile -C build && meson test -C build
#
# The version must match include/novadev/core.h (checked by
# scripts/check_version.py in CI).
project('novadev', 'c',
  version: '0.1.0',
  license: 'MIT',
  meson_version: '>= 0.63.0',
  default_options: [
    'c_std=c11',
    'warning_level=3',
    'default_library=both',
    'buildtype=debugoptimized',
    'b_ndebug=if-release',
  ])

cc = meson.get_compiler('c')
host = host_machine.system()
version_parts = meson.project_version().split('.')

# ---------------------------------------------------------------------------
# Probes
# ---------------------------------------------------------------------------
threads_dep = dependency('threads')
lib_deps = [threads_dep]
private_args = []

if host != 'windows'
  m_dep = cc.find_library('m', required: false)
  if m_dep.found()
    lib_deps += m_dep
  endif
endif

stack_opt = get_option('stacktrace')
if stack_opt.disabled()
  private_args += '-DNOVA_DISABLE_STACKTRACE=1'
elif host != 'windows'
  if cc.has_header('execinfo.h')
    if cc.has_function('backtrace', prefix: '#include <execinfo.h>')
      private_args += '-DNOVA_HAVE_EXECINFO=1'
    else
      execinfo_dep = cc.find_library('execinfo', required: false)
      if execinfo_dep.found() and cc.has_function('backtrace', prefix: '#include <execinfo.h>',
                                                   dependencies: execinfo_dep)
        lib_deps += execinfo_dep
        private_args += '-DNOVA_HAVE_EXECINFO=1'
      endif
    endif
  elif stack_opt.enabled()
    error('stacktrace=enabled but <execinfo.h> is not available')
  endif
  dl_dep = dependency('dl', required: false)
  if cc.has_function('dladdr', prefix: '#define _GNU_SOURCE\n#include <dlfcn.h>', dependencies: dl_dep)
    private_args += '-DNOVA_HAVE_DLADDR=1'
    if dl_dep.found()
      lib_deps += dl_dep
    endif
  endif
endif

# Warnings beyond warning_level=3 (-Wall -Wextra -Wpedantic).
extra_warnings = cc.get_supported_arguments([
  '-Wshadow', '-Wconversion', '-Wsign-conversion', '-Wstrict-prototypes',
  '-Wmissing-prototypes', '-Wpointer-arith', '-Wcast-qual', '-Wwrite-strings',
  '-Wformat=2', '-Wundef', '-Wvla', '-Wnull-dereference', '-Wdouble-promotion',
])
if cc.get_id() == 'msvc'
  extra_warnings += ['/utf-8', '-D_CRT_SECURE_NO_WARNINGS']
endif
if get_option('warnings_as_errors')
  extra_warnings += cc.get_supported_arguments(['-Werror', '/WX'])
endif

# ---------------------------------------------------------------------------
# Modules (see CMakeLists.txt for the authoritative list)
# ---------------------------------------------------------------------------
modules = {
  'core': files(
    'src/internal/internal.c',
    'src/core/status.c',
    'src/core/version.c',
    'src/core/platform.c',
    'src/core/allocator.c',
    'src/core/config.c',
  ),
  'errors': files(
    'src/errors/error.c',
    'src/errors/stacktrace.c',
  ),
  'memory': files(
    'src/memory/heap.c',
    'src/memory/arena.c',
    'src/memory/pool.c',
    'src/memory/tracker.c',
  ),
  'strings': files(
    'src/strings/strview.c',
    'src/strings/string.c',
    'src/strings/cstr.c',
    'src/strings/utf8.c',
  ),
  'collections': files(
    'src/collections/array.c',
    'src/collections/deque.c',
    'src/collections/list.c',
    'src/collections/hashmap.c',
  ),
}
# Public header of each module (in dependency order).
module_headers = {
  'core': 'core.h',
  'errors': 'errors.h',
  'memory': 'memory.h',
  'strings': 'strings.h',
  'collections': 'collections.h',
}
lib_sources = []
foreach name, srcs : modules
  lib_sources += srcs
  private_args += '-DNOVA_HAVE_MODULE_@0@=1'.format(name.to_upper())
endforeach

public_headers = []
umbrella = ''
foreach name, h : module_headers
  public_headers += files('include/novadev/' + h)
  umbrella += '#define NOVA_HAVE_MODULE_@0@ 1\n'.format(name.to_upper())
endforeach
umbrella += '\n'
foreach name, h : module_headers
  umbrella += '#include <novadev/@0@>\n'.format(h)
endforeach
# Generated umbrella header (include/novadev/novadev.h in the build tree).
subdir('include/novadev')
inc = include_directories('include')
src_inc = include_directories('src')

# ---------------------------------------------------------------------------
# Libraries. Shared and static objects are compiled separately because the
# export macro differs (NOVA_BUILDING_SHARED vs NOVA_BUILDING_STATIC).
# ---------------------------------------------------------------------------
default_library = get_option('default_library')
build_shared = default_library in ['shared', 'both']
build_static = default_library in ['static', 'both']

# Pre-1.0 every minor release may break the ABI, so the soname carries
# MAJOR.MINOR (libnovadev.so.0.1); from 1.0 on it is MAJOR only.
if version_parts[0] == '0'
  soversion = '@0@.@1@'.format(version_parts[0], version_parts[1])
else
  soversion = version_parts[0]
endif

lib_c_args = private_args + extra_warnings

novadev_shared = disabler()
novadev_static = disabler()
if build_shared
  novadev_shared = shared_library('novadev', lib_sources,
    c_args: lib_c_args + ['-DNOVA_BUILDING_SHARED'],
    include_directories: [inc, src_inc],
    dependencies: lib_deps,
    gnu_symbol_visibility: 'hidden',
    version: meson.project_version(),
    soversion: soversion,
    install: true)
  novadev_shared_dep = declare_dependency(link_with: novadev_shared, include_directories: inc)
endif
if build_static
  novadev_static = static_library(cc.get_argument_syntax() == 'msvc' ? 'novadev_static' : 'novadev',
    lib_sources,
    c_args: lib_c_args + ['-DNOVA_BUILDING_STATIC'],
    include_directories: [inc, src_inc],
    dependencies: lib_deps,
    gnu_symbol_visibility: 'hidden',
    pic: true,
    install: true)
  novadev_static_dep = declare_dependency(link_with: novadev_static, include_directories: inc,
    compile_args: ['-DNOVA_STATIC'], dependencies: lib_deps)
endif

if build_shared
  novadev_dep = novadev_shared_dep
else
  novadev_dep = novadev_static_dep
endif
meson.override_dependency('novadev', novadev_dep)

install_headers(public_headers, umbrella_h, subdir: 'novadev')

pkg = import('pkgconfig')
if build_shared
  pkg.generate(novadev_shared,
    name: 'libNovaDev',
    filebase: 'novadev',
    description: 'libNovaDev: cross-platform developer infrastructure library for C and C++',
    url: 'https://github.com/NaBrO-pixel/LibNovaDev')
endif
if build_static
  # novadev-static.pc always describes the static library; when no shared
  # library is built, novadev.pc does too (as with the CMake build).
  foreach base : build_shared ? ['novadev-static'] : ['novadev', 'novadev-static']
    pkg.generate(novadev_static,
      name: base == 'novadev' ? 'libNovaDev' : 'libNovaDev (static)',
      filebase: base,
      description: 'libNovaDev: cross-platform developer infrastructure library for C and C++',
      url: 'https://github.com/NaBrO-pixel/LibNovaDev',
      extra_cflags: ['-DNOVA_STATIC'])
  endforeach
endif

# ---------------------------------------------------------------------------
# Tests and examples
# ---------------------------------------------------------------------------
if get_option('tests')
  subdir('tests')
endif
if get_option('examples')
  subdir('examples')
endif
if get_option('benchmarks')
  subdir('benchmarks')
endif

summary({
  'shared': build_shared,
  'static': build_static,
  'modules': ' '.join(modules.keys()),
  'stack traces': not stack_opt.disabled(),
}, section: 'libNovaDev')
