set(NOVA_EXAMPLES
  error_handling
  configuration
  platform_info)
if("memory" IN_LIST NOVA_ENABLED_MODULES AND "strings" IN_LIST NOVA_ENABLED_MODULES)
  list(APPEND NOVA_EXAMPLES memory_arena)
endif()
if("strings" IN_LIST NOVA_ENABLED_MODULES AND "collections" IN_LIST NOVA_ENABLED_MODULES)
  list(APPEND NOVA_EXAMPLES word_count)
endif()

foreach(ex IN LISTS NOVA_EXAMPLES)
  add_executable(example_${ex} ${ex}.c)
  target_link_libraries(example_${ex} PRIVATE NovaDev::novadev)
  set_target_properties(example_${ex} PROPERTIES C_STANDARD 11 C_EXTENSIONS OFF)
  nova_apply_test_warnings(example_${ex})
  nova_apply_sanitizers(example_${ex})
endforeach()

# Examples are also smoke-tested when tests are enabled.
if(NOVA_BUILD_TESTS)
  foreach(ex IN LISTS NOVA_EXAMPLES)
    add_test(NAME example_${ex} COMMAND example_${ex} WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
    set_tests_properties(example_${ex} PROPERTIES LABELS example TIMEOUT 120)
  endforeach()
endif()
