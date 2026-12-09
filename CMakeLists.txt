cmake_minimum_required(VERSION 3.16)

# The version is defined once, in include/novadev/core.h.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/include/novadev/core.h" _nova_version_lines
     REGEX "^#define NOVA_VERSION_(MAJOR|MINOR|PATCH) [0-9]+$")
foreach(_line IN LISTS _nova_version_lines)
  string(REGEX MATCH "NOVA_VERSION_(MAJOR|MINOR|PATCH) ([0-9]+)" _m "${_line}")
  set(_nova_v_${CMAKE_MATCH_1} "${CMAKE_MATCH_2}")
endforeach()

project(NovaDev
  VERSION "${_nova_v_MAJOR}.${_nova_v_MINOR}.${_nova_v_PATCH}"
  DESCRIPTION "libNovaDev: cross-platform developer infrastructure library for C and C++"
  HOMEPAGE_URL "https://github.com/NaBrO-pixel/LibNovaDev"
  LANGUAGES C)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(CMakeDependentOption)

set(NOVA_IS_TOP_LEVEL OFF)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(NOVA_IS_TOP_LEVEL ON)
endif()

# ---------------------------------------------------------------------------
# Options
# ---------------------------------------------------------------------------
option(NOVA_BUILD_SHARED "Build the shared library" ON)
option(NOVA_BUILD_STATIC "Build the static library" ON)
option(NOVA_BUILD_TESTS "Build the test suite" ${NOVA_IS_TOP_LEVEL})
option(NOVA_BUILD_EXAMPLES "Build the examples" ${NOVA_IS_TOP_LEVEL})
option(NOVA_BUILD_BENCHMARKS "Build the benchmarks" OFF)
option(NOVA_ENABLE_STACKTRACE "Support native stack traces in error records" ON)
option(NOVA_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
option(NOVA_INSTALL "Generate install rules" ${NOVA_IS_TOP_LEVEL})
set(NOVA_SANITIZE "" CACHE STRING
    "Comma-separated sanitizers for GCC/Clang, e.g. 'address,undefined' or 'thread'")

if(NOT NOVA_BUILD_SHARED AND NOT NOVA_BUILD_STATIC)
  message(FATAL_ERROR "At least one of NOVA_BUILD_SHARED and NOVA_BUILD_STATIC must be ON")
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES AND NOVA_IS_TOP_LEVEL)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

# On Windows, executables find DLLs in their own directory: put every
# runtime artifact in one place so tests and examples run against the
# freshly built library without PATH manipulation.
if(WIN32 AND NOVA_IS_TOP_LEVEL AND NOT CMAKE_RUNTIME_OUTPUT_DIRECTORY)
  set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/bin")
endif()

include(NovaCompilerFlags)
include(NovaModules)

# ---------------------------------------------------------------------------
# Platform probes
# ---------------------------------------------------------------------------
find_package(Threads REQUIRED)

include(CheckIncludeFile)
include(CheckSymbolExists)
include(CMakePushCheckState)

set(NOVA_PRIVATE_DEFINITIONS "")
set(NOVA_PRIVATE_LIBS "")
set(NOVA_PKGCONFIG_PRIVATE_LIBS "")

if(NOVA_ENABLE_STACKTRACE AND NOT WIN32)
  check_include_file(execinfo.h NOVA_HAVE_EXECINFO_H)
  if(NOVA_HAVE_EXECINFO_H)
    check_symbol_exists(backtrace execinfo.h NOVA_HAVE_BACKTRACE_LIBC)
    if(NOT NOVA_HAVE_BACKTRACE_LIBC)
      # FreeBSD, NetBSD, OpenBSD and musl+libexecinfo provide it separately.
      find_library(NOVA_EXECINFO_LIBRARY execinfo)
      if(NOVA_EXECINFO_LIBRARY)
        cmake_push_check_state(RESET)
        set(CMAKE_REQUIRED_LIBRARIES "${NOVA_EXECINFO_LIBRARY}")
        check_symbol_exists(backtrace execinfo.h NOVA_HAVE_BACKTRACE_LIBEXECINFO)
        cmake_pop_check_state()
        if(NOVA_HAVE_BACKTRACE_LIBEXECINFO)
          list(APPEND NOVA_PRIVATE_LIBS "${NOVA_EXECINFO_LIBRARY}")
          list(APPEND NOVA_PKGCONFIG_PRIVATE_LIBS "-lexecinfo")
        endif()
      endif()
    endif()
    if(NOVA_HAVE_BACKTRACE_LIBC OR NOVA_HAVE_BACKTRACE_LIBEXECINFO)
      list(APPEND NOVA_PRIVATE_DEFINITIONS NOVA_HAVE_EXECINFO=1)
    endif()
  endif()

  cmake_push_check_state(RESET)
  set(CMAKE_REQUIRED_DEFINITIONS -D_GNU_SOURCE)
  set(CMAKE_REQUIRED_LIBRARIES ${CMAKE_DL_LIBS})
  check_symbol_exists(dladdr dlfcn.h NOVA_HAVE_DLADDR)
  cmake_pop_check_state()
  if(NOVA_HAVE_DLADDR)
    list(APPEND NOVA_PRIVATE_DEFINITIONS NOVA_HAVE_DLADDR=1)
    if(CMAKE_DL_LIBS)
      list(APPEND NOVA_PRIVATE_LIBS ${CMAKE_DL_LIBS})
      list(APPEND NOVA_PKGCONFIG_PRIVATE_LIBS "-l${CMAKE_DL_LIBS}")
    endif()
  endif()
elseif(NOT NOVA_ENABLE_STACKTRACE)
  list(APPEND NOVA_PRIVATE_DEFINITIONS NOVA_DISABLE_STACKTRACE=1)
endif()

if(CMAKE_THREAD_LIBS_INIT)
  list(APPEND NOVA_PKGCONFIG_PRIVATE_LIBS "${CMAKE_THREAD_LIBS_INIT}")
endif()
if(UNIX AND NOT APPLE)
  # isfinite() and friends may need libm.
  find_library(NOVA_LIBM m)
  if(NOVA_LIBM)
    list(APPEND NOVA_PRIVATE_LIBS m)
    list(APPEND NOVA_PKGCONFIG_PRIVATE_LIBS "-lm")
  endif()
endif()

# ---------------------------------------------------------------------------
# Modules
# ---------------------------------------------------------------------------
# Each module lists its sources and the modules it depends on. Modules that
# are not yet implemented are not listed here; they are added phase by phase.
nova_module(core REQUIRED
  SOURCES
    src/internal/internal.c
    src/core/status.c
    src/core/version.c
    src/core/platform.c
    src/core/allocator.c
    src/core/config.c
  HEADERS include/novadev/core.h
  DEPENDS errors)

nova_module(errors REQUIRED
  SOURCES
    src/errors/error.c
    src/errors/stacktrace.c
  HEADERS include/novadev/errors.h
  DEPENDS core)

nova_module(memory
  SOURCES
    src/memory/heap.c
    src/memory/arena.c
    src/memory/pool.c
    src/memory/tracker.c
  HEADERS include/novadev/memory.h
  DEPENDS core errors)

nova_module(strings
  SOURCES
    src/strings/strview.c
    src/strings/string.c
    src/strings/cstr.c
    src/strings/utf8.c
  HEADERS include/novadev/strings.h
  DEPENDS core errors)

nova_module(collections
  SOURCES
    src/collections/array.c
    src/collections/deque.c
    src/collections/list.c
    src/collections/hashmap.c
  HEADERS include/novadev/collections.h
  DEPENDS core errors)

nova_resolve_modules()

# Umbrella header listing exactly the enabled modules.
set(NOVA_UMBRELLA_CONTENT "")
foreach(mod IN LISTS NOVA_ENABLED_MODULES)
  string(TOUPPER "${mod}" upper)
  string(APPEND NOVA_UMBRELLA_CONTENT "#define NOVA_HAVE_MODULE_${upper} 1\n")
endforeach()
string(APPEND NOVA_UMBRELLA_CONTENT "\n")
foreach(header IN LISTS NOVA_ENABLED_HEADERS)
  get_filename_component(hname "${header}" NAME)
  string(APPEND NOVA_UMBRELLA_CONTENT "#include <novadev/${hname}>\n")
endforeach()
set(NOVA_GENERATED_INCLUDE_DIR "${CMAKE_CURRENT_BINARY_DIR}/include")
configure_file(include/novadev/novadev.h.in "${NOVA_GENERATED_INCLUDE_DIR}/novadev/novadev.h" @ONLY)
list(APPEND NOVA_ENABLED_HEADERS "${NOVA_GENERATED_INCLUDE_DIR}/novadev/novadev.h")

# ---------------------------------------------------------------------------
# Library targets
# ---------------------------------------------------------------------------
function(nova_configure_library target kind)
  target_sources(${target} PRIVATE ${NOVA_ENABLED_SOURCES})
  target_include_directories(${target}
    PUBLIC
      $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
      $<BUILD_INTERFACE:${NOVA_GENERATED_INCLUDE_DIR}>
      $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_compile_definitions(${target} PRIVATE ${NOVA_PRIVATE_DEFINITIONS} ${NOVA_MODULE_DEFINITIONS})
  target_link_libraries(${target} PRIVATE Threads::Threads ${NOVA_PRIVATE_LIBS})
  set_target_properties(${target} PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS OFF
    C_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    POSITION_INDEPENDENT_CODE ON
    EXPORT_NAME ${kind})
  nova_apply_warnings(${target})
  nova_apply_sanitizers(${target})
  target_compile_features(${target} PUBLIC c_std_11)
endfunction()

set(NOVA_INSTALL_TARGETS "")

if(NOVA_BUILD_SHARED)
  add_library(novadev_shared SHARED)
  nova_configure_library(novadev_shared shared)
  target_compile_definitions(novadev_shared PRIVATE NOVA_BUILDING_SHARED)
  set_target_properties(novadev_shared PROPERTIES
    OUTPUT_NAME novadev
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
    MACOSX_RPATH ON)
  if(PROJECT_VERSION_MAJOR GREATER 0)
    set_target_properties(novadev_shared PROPERTIES SOVERSION ${PROJECT_VERSION_MAJOR})
  endif()
  if(MSVC)
    # Keep the import library distinct from the static library.
    set_target_properties(novadev_shared PROPERTIES ARCHIVE_OUTPUT_NAME novadev)
  endif()
  add_library(NovaDev::shared ALIAS novadev_shared)
  list(APPEND NOVA_INSTALL_TARGETS novadev_shared)
endif()

if(NOVA_BUILD_STATIC)
  add_library(novadev_static STATIC)
  nova_configure_library(novadev_static static)
  target_compile_definitions(novadev_static PRIVATE NOVA_BUILDING_STATIC INTERFACE NOVA_STATIC)
  if(MSVC)
    set_target_properties(novadev_static PROPERTIES OUTPUT_NAME novadev_static)
  else()
    set_target_properties(novadev_static PROPERTIES OUTPUT_NAME novadev)
  endif()
  add_library(NovaDev::static ALIAS novadev_static)
  list(APPEND NOVA_INSTALL_TARGETS novadev_static)
endif()

# NovaDev::novadev is the preferred variant (shared when built).
if(NOVA_BUILD_SHARED)
  add_library(NovaDev::novadev ALIAS novadev_shared)
  set(NOVA_DEFAULT_TARGET novadev_shared)
else()
  add_library(NovaDev::novadev ALIAS novadev_static)
  set(NOVA_DEFAULT_TARGET novadev_static)
endif()

# ---------------------------------------------------------------------------
# Tests, examples, benchmarks
# ---------------------------------------------------------------------------
if(NOVA_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
if(NOVA_BUILD_EXAMPLES)
  add_subdirectory(examples)
endif()
if(NOVA_BUILD_BENCHMARKS)
  add_subdirectory(benchmarks)
endif()

# ---------------------------------------------------------------------------
# Installation
# ---------------------------------------------------------------------------
if(NOVA_INSTALL)
  set(NOVA_CMAKE_INSTALL_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/NovaDev")

  install(TARGETS ${NOVA_INSTALL_TARGETS}
    EXPORT NovaDevTargets
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
  install(FILES ${NOVA_ENABLED_HEADERS} DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/novadev)
  install(EXPORT NovaDevTargets NAMESPACE NovaDev:: DESTINATION ${NOVA_CMAKE_INSTALL_DIR})

  set(NOVA_CONFIG_DEFAULT_TARGET ${NOVA_DEFAULT_TARGET})
  if(NOVA_DEFAULT_TARGET STREQUAL "novadev_shared")
    set(NOVA_CONFIG_DEFAULT_KIND shared)
  else()
    set(NOVA_CONFIG_DEFAULT_KIND static)
  endif()
  configure_package_config_file(cmake/NovaDevConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/NovaDevConfig.cmake"
    INSTALL_DESTINATION ${NOVA_CMAKE_INSTALL_DIR})
  write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/NovaDevConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMinorVersion)
  install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/NovaDevConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/NovaDevConfigVersion.cmake"
    DESTINATION ${NOVA_CMAKE_INSTALL_DIR})

  # pkg-config. novadev.pc describes the default variant; novadev-static.pc
  # always describes the static library (it adds -DNOVA_STATIC, required on
  # Windows, harmless elsewhere).
  include(NovaPkgConfig)
  nova_write_pkgconfig()

  install(FILES LICENSE README.md CHANGELOG.md DESTINATION ${CMAKE_INSTALL_DOCDIR})
endif()

message(STATUS "libNovaDev ${PROJECT_VERSION}: shared=${NOVA_BUILD_SHARED} static=${NOVA_BUILD_STATIC} "
               "modules=[${NOVA_ENABLED_MODULES}] sanitize='${NOVA_SANITIZE}'")
