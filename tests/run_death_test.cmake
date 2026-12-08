# Runs a program that is expected to terminate abnormally (abort) and checks
# that its combined output matches EXPECT.
#   cmake -DPROGRAM=<exe> -DEXPECT=<regex> -P run_death_test.cmake
execute_process(COMMAND "${PROGRAM}" RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
set(all "${out}${err}")
if(rc EQUAL 0)
  message(FATAL_ERROR "expected abnormal termination, got exit code 0\n${all}")
endif()
if(NOT all MATCHES "${EXPECT}")
  message(FATAL_ERROR "output does not match '${EXPECT}':\n${all}")
endif()
if(all MATCHES "NOT REACHED")
  message(FATAL_ERROR "execution continued after the failed assertion")
endif()
message(STATUS "death test ok (exit: ${rc})")
