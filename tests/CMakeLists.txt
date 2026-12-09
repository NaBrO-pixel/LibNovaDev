# libNovaDev test suite.
#
# Every test is built and run once per library variant that is enabled
# (suffixes -shared / -static), so both builds are verified in one run.

set(NOVA_TEST_VARIANTS "")
if(NOVA_BUILD_SHARED)
  list(APPEND NOVA_TEST_VARIANTS shared)
endif()
if(NOVA_BUILD_STATIC)
  list(APPEND NOVA_TEST_VARIANTS static)
endif()

set(NOVA_TEST_TMPDIR "${CMAKE_CURRENT_BINARY_DIR}/tmp")
file(MAKE_DIRECTORY "${NOVA_TEST_TMPDIR}")

# Sanitizer runtime options: huge-allocation tests expect NULL, not a crash.
# Every test finishes in well under a second; a hang must fail fast.
set(NOVA_TEST_TIMEOUT 120)

set(NOVA_TEST_ENV
  "NOVA_TEST_TMPDIR=${NOVA_TEST_TMPDIR}"
  "ASAN_OPTIONS=allocator_may_return_null=1"
  "UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1"
  "TSAN_OPTIONS=halt_on_error=1:allocator_may_return_null=1")

function(nova_add_test name)
  cmake_parse_arguments(T "" "" "SOURCES;PROPERTIES;MODULES" ${ARGN})
  foreach(mod IN LISTS T_MODULES)
    if(NOT mod IN_LIST NOVA_ENABLED_MODULES)
      return()
    endif()
  endforeach()
  foreach(variant IN LISTS NOVA_TEST_VARIANTS)
    set(exe ${name}-${variant})
    add_executable(${exe} ${T_SOURCES})
    target_link_libraries(${exe} PRIVATE NovaDev::${variant} Threads::Threads)
    set_target_properties(${exe} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    nova_apply_test_warnings(${exe})
    nova_apply_sanitizers(${exe})
    add_test(NAME ${exe} COMMAND ${exe})
    set_tests_properties(${exe} PROPERTIES TIMEOUT ${NOVA_TEST_TIMEOUT} ENVIRONMENT "${NOVA_TEST_ENV}" LABELS "${variant}")
    if(T_PROPERTIES)
      set_tests_properties(${exe} PROPERTIES ${T_PROPERTIES})
    endif()
  endforeach()
endfunction()

nova_add_test(test_core SOURCES test_core.c)
nova_add_test(test_config SOURCES test_config.c)
nova_add_test(test_errors SOURCES test_errors.c)
nova_add_test(test_memory SOURCES test_memory.c MODULES memory)
nova_add_test(test_strings SOURCES test_strings.c MODULES strings memory)
nova_add_test(test_collections SOURCES test_collections.c MODULES collections memory)
# Death test: the program must abort with a diagnostic. Run through a CMake
# script because CTest treats an abort as failure regardless of output.
foreach(variant IN LISTS NOVA_TEST_VARIANTS)
  add_executable(test_panic-${variant} test_panic.c)
  target_link_libraries(test_panic-${variant} PRIVATE NovaDev::${variant})
  set_target_properties(test_panic-${variant} PROPERTIES C_STANDARD 11 C_EXTENSIONS OFF)
  nova_apply_test_warnings(test_panic-${variant})
  nova_apply_sanitizers(test_panic-${variant})
  add_test(NAME test_panic-${variant}
    COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:test_panic-${variant}>
            "-DEXPECT=libnovadev panic: assertion failed: value == 12345"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/run_death_test.cmake)
  set_tests_properties(test_panic-${variant} PROPERTIES TIMEOUT ${NOVA_TEST_TIMEOUT} ENVIRONMENT "${NOVA_TEST_ENV}" LABELS "${variant}")
endforeach()

# C++ consumer test.
include(CheckLanguage)
check_language(CXX)
if(CMAKE_CXX_COMPILER)
  enable_language(CXX)
  foreach(variant IN LISTS NOVA_TEST_VARIANTS)
    add_executable(test_cxx-${variant} test_cxx.cpp)
    target_link_libraries(test_cxx-${variant} PRIVATE NovaDev::${variant})
    set_target_properties(test_cxx-${variant} PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
    if(MSVC)
      target_compile_options(test_cxx-${variant} PRIVATE /W4)
    else()
      target_compile_options(test_cxx-${variant} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    nova_apply_sanitizers(test_cxx-${variant})
    add_test(NAME test_cxx-${variant} COMMAND test_cxx-${variant})
    set_tests_properties(test_cxx-${variant} PROPERTIES TIMEOUT ${NOVA_TEST_TIMEOUT} ENVIRONMENT "${NOVA_TEST_ENV}" LABELS "${variant}")
  endforeach()
endif()

# Header self-containment: every public header must compile on its own, as
# C and (if available) C++, with strict warnings.
set(NOVA_HEADER_CHECK_SOURCES "")
foreach(header IN LISTS NOVA_ENABLED_HEADERS)
  get_filename_component(hname "${header}" NAME_WE)
  set(csrc "${CMAKE_CURRENT_BINARY_DIR}/header_check/${hname}.c")
  file(WRITE "${csrc}.tmp" "#include <novadev/${hname}.h>\n#include <novadev/${hname}.h>\nint nova_header_check_${hname}(void);\nint nova_header_check_${hname}(void) { return 0; }\n")
  configure_file("${csrc}.tmp" "${csrc}" COPYONLY)
  list(APPEND NOVA_HEADER_CHECK_SOURCES "${csrc}")
  if(CMAKE_CXX_COMPILER)
    set(cxxsrc "${CMAKE_CURRENT_BINARY_DIR}/header_check/${hname}_cxx.cpp")
    file(WRITE "${cxxsrc}.tmp" "#include <novadev/${hname}.h>\nint nova_header_check_${hname}_cxx();\nint nova_header_check_${hname}_cxx() { return 0; }\n")
    configure_file("${cxxsrc}.tmp" "${cxxsrc}" COPYONLY)
    list(APPEND NOVA_HEADER_CHECK_SOURCES "${cxxsrc}")
  endif()
endforeach()
add_library(nova_header_check OBJECT ${NOVA_HEADER_CHECK_SOURCES})
target_include_directories(nova_header_check PRIVATE ${PROJECT_SOURCE_DIR}/include ${NOVA_GENERATED_INCLUDE_DIR})
set_target_properties(nova_header_check PROPERTIES C_STANDARD 11 C_EXTENSIONS OFF CXX_STANDARD 11 CXX_EXTENSIONS OFF)
nova_apply_warnings(nova_header_check)
