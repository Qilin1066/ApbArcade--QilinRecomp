# The crash reports (recomp/runtime/app/crash.hpp): qilin_crash_test ends
# badly on purpose, and the line it must leave on stderr is checked here (a
# program ended by a fault is a failed test to CTest whatever it printed).
#   cmake -DPROGRAM=<qilin_crash_test> -DMODE=exception|fault -DEXPECT=<regex> -P crash_report.cmake
execute_process(COMMAND "${PROGRAM}" "${MODE}" RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
message(STATUS "ended with: ${result}")
message(STATUS "stderr: ${err}")
if(result STREQUAL "0")
    message(FATAL_ERROR "qilin_crash_test ${MODE} ended as if nothing had happened")
endif()
if(NOT err MATCHES "${EXPECT}")
    message(FATAL_ERROR "qilin_crash_test ${MODE} left no report matching: ${EXPECT}")
endif()
