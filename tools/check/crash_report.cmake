# The crash reports (recomp/runtime/app/crash.hpp): qilin_crash_test ends
# badly on purpose, and the line it must leave on stderr is checked here (a
# program ended by a fault is a failed test to CTest whatever it printed).
#   cmake -DPROGRAM=<qilin_crash_test> -DMODE=exception|fault -DEXPECT=<regex> -DBUILD=<text> [-DLOG_DIR=<folder>] -P crash_report.cmake
# BUILD, the start of the build's line ("APB QilinRecomp <version> ("), must
# be on stderr too. With LOG_DIR the program keeps its log there (apb.log),
# which must have the line too and start with BUILD, and the one there
# before must have become apb.old.log.
set(log_arg "")
if(LOG_DIR)
    file(MAKE_DIRECTORY "${LOG_DIR}")
    file(REMOVE "${LOG_DIR}/apb.old.log")
    file(WRITE "${LOG_DIR}/apb.log" "the run before\n")
    set(log_arg "${LOG_DIR}")
endif()
execute_process(COMMAND "${PROGRAM}" "${MODE}" ${log_arg} RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
message(STATUS "ended with: ${result}")
message(STATUS "stderr: ${err}")
if(result STREQUAL "0")
    message(FATAL_ERROR "qilin_crash_test ${MODE} ended as if nothing had happened")
endif()
if(NOT err MATCHES "${EXPECT}")
    message(FATAL_ERROR "qilin_crash_test ${MODE} left no report matching: ${EXPECT}")
endif()
string(FIND "${err}" "${BUILD}" at)
if(at EQUAL -1)
    message(FATAL_ERROR "qilin_crash_test ${MODE}: the report doesn't say which build: ${BUILD}")
endif()
if(LOG_DIR)
    file(READ "${LOG_DIR}/apb.log" logged)
    if(NOT logged MATCHES "${EXPECT}")
        message(FATAL_ERROR "qilin_crash_test ${MODE}: apb.log has no line matching: ${EXPECT} (it has: ${logged})")
    endif()
    string(FIND "${logged}" "${BUILD}" at)
    if(NOT at EQUAL 0)
        message(FATAL_ERROR "qilin_crash_test ${MODE}: apb.log doesn't start with the build's line: ${BUILD} (it has: ${logged})")
    endif()
    file(READ "${LOG_DIR}/apb.old.log" before)
    if(NOT before STREQUAL "the run before\n")
        message(FATAL_ERROR "qilin_crash_test ${MODE}: the log before wasn't kept as apb.old.log")
    endif()
endif()
