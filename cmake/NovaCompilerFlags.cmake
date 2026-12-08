# Warning and sanitizer configuration shared by the library, tests and examples.

function(nova_apply_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
    # C4996: "unsafe" CRT function deprecation; the library uses the _s
    # variants where they matter, but tests use standard C freely.
    target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
    if(NOVA_WARNINGS_AS_ERRORS)
      target_compile_options(${target} PRIVATE /WX)
    endif()
  elseif(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${target} PRIVATE
      -Wall -Wextra -Wpedantic
      -Wshadow -Wconversion -Wsign-conversion
      $<$<COMPILE_LANGUAGE:C>:-Wstrict-prototypes -Wmissing-prototypes>
      -Wpointer-arith -Wcast-qual -Wwrite-strings
      -Wformat=2 -Wundef -Wvla
      -Wnull-dereference
      -Wdouble-promotion)
    if(NOVA_WARNINGS_AS_ERRORS)
      target_compile_options(${target} PRIVATE -Werror)
    endif()
  endif()
endfunction()

# Relaxed warnings for test and example code (still -Wall -Wextra).
function(nova_apply_test_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /utf-8)
    target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
    if(NOVA_WARNINGS_AS_ERRORS)
      target_compile_options(${target} PRIVATE /WX)
    endif()
  elseif(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
    if(NOVA_WARNINGS_AS_ERRORS)
      target_compile_options(${target} PRIVATE -Werror)
    endif()
  endif()
endfunction()

function(nova_apply_sanitizers target)
  if(NOVA_SANITIZE STREQUAL "")
    return()
  endif()
  if(MSVC)
    if(NOVA_SANITIZE MATCHES "address")
      target_compile_options(${target} PRIVATE /fsanitize=address)
    else()
      message(WARNING "MSVC only supports NOVA_SANITIZE=address")
    endif()
    return()
  endif()
  set(flags -fsanitize=${NOVA_SANITIZE} -fno-omit-frame-pointer -fno-sanitize-recover=all)
  target_compile_options(${target} PRIVATE ${flags})
  target_link_options(${target} PUBLIC -fsanitize=${NOVA_SANITIZE})
endfunction()
