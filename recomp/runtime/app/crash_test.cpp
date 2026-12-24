// crash.hpp's reports, by ending badly on purpose (CMake checks the line on stderr):
//   qilin_crash_test exception    an exception nobody catches
//   qilin_crash_test fault        an access violation (raised, so no sanitizer or optimiser has a say)
//   qilin_crash_test thread       an exception nobody catches on another thread, set up as the
//                                 audio worker is (report_crashes_on_this_thread: MSVC's
//                                 std::terminate handler is the thread's own)
//   qilin_crash_test abort        std::abort
//   qilin_crash_test memory       memory refused again and again: asked for two seconds, then the report
// With a folder after it, the log is opened there first (open_log), and
// CMake checks apb.log there has the line too.
#include "crash.hpp"

#include <cstdio>
#include <cstdlib>
#include <chrono>
#include <cstring>
#include <new>
#include <stdexcept>
#include <thread>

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
    if (argc > 1 && std::strcmp(argv[1], "thread") == 0) {
        std::thread worker([] {
            qilin::app::report_crashes_on_this_thread();
            throw std::runtime_error("the worker's own exception");
        });
        worker.join();
        return 3;   // (not reached: the exception ends the program)
    }
    if (argc > 1 && std::strcmp(argv[1], "abort") == 0) std::abort();
    if (argc > 1 && std::strcmp(argv[1], "memory") == 0) {
        // As operator new does it: the handler again and again until it throws.
        const auto start = std::chrono::steady_clock::now();
        const auto refused = [] {
            try {
                for (;;) std::get_new_handler()();
            } catch (const std::bad_alloc&) {
            }
            return std::chrono::steady_clock::now();
        };
        const auto first = refused(), second = refused();
        // (The second request, straight after the first was refused, doesn't wait again.)
        if (first - start < std::chrono::milliseconds(1900) || second - first > std::chrono::milliseconds(1000)) {
            std::fprintf(stderr, "the waits for memory aren't as meant\n");
            return 0;
        }
        throw std::bad_alloc();
    }
    if (argc > 1 && std::strcmp(argv[1], "fault") == 0) {
#if defined(_WIN32)
        RaiseException(EXCEPTION_ACCESS_VIOLATION, EXCEPTION_NONCONTINUABLE, 0, nullptr);
#else
        raise(SIGSEGV);   // the handler puts the default back and a raised signal isn't repeated: it returns here
        return 3;
#endif
    }
    std::fprintf(stderr, "usage: qilin_crash_test exception|fault|thread|abort|memory [log folder]\n");
    return 2;
}
