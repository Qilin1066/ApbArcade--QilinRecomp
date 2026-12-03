// crash.hpp's reports, by ending badly on purpose (CMake checks the line on stderr):
//   qilin_crash_test exception    an exception nobody catches
//   qilin_crash_test fault        an access violation (raised, so no sanitizer or optimiser has a say)
// With a folder after it, the log is opened there first (open_log), and
// CMake checks apb.log there has the line too.
#include "crash.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <signal.h>
#endif

int main(int argc, char** argv) {
#if defined(_WIN32)
    // No dialog and no error report for these two ends: the test must not wait for anyone.
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#if defined(_MSC_VER)
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
#endif
    qilin::app::report_crashes();
    if (argc > 2 && !qilin::app::open_log(argv[2])) return 4;
    if (argc > 1 && std::strcmp(argv[1], "exception") == 0) throw std::runtime_error("the test's own exception");
    if (argc > 1 && std::strcmp(argv[1], "fault") == 0) {
#if defined(_WIN32)
        RaiseException(EXCEPTION_ACCESS_VIOLATION, EXCEPTION_NONCONTINUABLE, 0, nullptr);
#else
        raise(SIGSEGV);   // the handler is one-shot and a raised signal isn't repeated: it returns here
        return 3;
#endif
    }
    std::fprintf(stderr, "usage: qilin_crash_test exception|fault [log folder]\n");
    return 2;
}
