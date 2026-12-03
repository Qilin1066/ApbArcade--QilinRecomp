#include "crash.hpp"

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <initializer_list>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <signal.h>
#include <unistd.h>
#include <cstddef>
#endif

namespace qilin::app {
namespace {

#if defined(_WIN32)
// The filter this one replaced: the C runtime's own. A C++ exception nobody
// caught reaches the filter first, as a Windows exception (Microsoft's code,
// or GCC's and Clang's "GCC" ones), and it is the runtime's filter that turns
// it into std::terminate, where terminated() below has its message. So that
// one is always called on, and a C++ exception is left to it without a line
// here (Toy Commander's and Metropolis Street Racer's filter, which returned
// without it, ended the program before std::terminate was reached).
LPTOP_LEVEL_EXCEPTION_FILTER runtime_filter = nullptr;

LONG WINAPI crashed(EXCEPTION_POINTERS* e) {
    const DWORD code = e->ExceptionRecord->ExceptionCode;
    const bool cpp_exception = code == 0xE06D7363 || (code & 0x20FFFFFF) == 0x20474343;
    if (!cpp_exception) {
        std::fprintf(stderr, "apb: crashed: exception %08lX at host %p\n", static_cast<unsigned long>(code), e->ExceptionRecord->ExceptionAddress);
        std::fflush(stderr);
    }
    return runtime_filter ? runtime_filter(e) : EXCEPTION_CONTINUE_SEARCH;
}
#else
// Only what a signal handler may call: the line is put together by hand and
// written with write(). The handler is taken off as it's entered
// (SA_RESETHAND), so returning runs the instruction again and the system
// ends the program as it would have (with its core dump or crash report).
void crashed(int sig, siginfo_t* info, void*) {
    char line[160];
    std::size_t n = 0;
    const auto text = [&](const char* t) {
        while (*t && n < sizeof line - 1) line[n++] = *t++;
    };
    const auto hex = [&](unsigned long long v, int digits) {
        for (int k = digits - 1; k >= 0 && n < sizeof line - 1; --k) line[n++] = "0123456789ABCDEF"[(v >> (4 * k)) & 15u];
    };
    text("apb: crashed: signal ");
    hex(static_cast<unsigned>(sig), 2);
    text(" (hex) at host address ");
    hex(reinterpret_cast<unsigned long long>(info ? info->si_addr : nullptr), 16);
    text("\n");
    (void)!write(2, line, n);
}
#endif

// An exception nobody caught (a std::filesystem error, no memory): what it
// says, before the program ends as it would have. The high scores are safe:
// the EEPROM is written within five seconds of every change.
[[noreturn]] void terminated() {
    if (const std::exception_ptr e = std::current_exception()) {
        try {
            std::rethrow_exception(e);
        } catch (const std::exception& x) {
            std::fprintf(stderr, "apb: stopped by an exception nobody caught: %s\n", x.what());
        } catch (...) {
            std::fprintf(stderr, "apb: stopped by an exception nobody caught\n");
        }
    } else {
        std::fprintf(stderr, "apb: std::terminate was called\n");
    }
    std::fflush(stderr);
    std::abort();
}

} // namespace

void report_crashes() {
    std::set_terminate(terminated);
#if defined(_WIN32)
    const LPTOP_LEVEL_EXCEPTION_FILTER before = SetUnhandledExceptionFilter(crashed);
    if (before != crashed) runtime_filter = before;
#else
    struct sigaction action {};
    action.sa_sigaction = crashed;
    action.sa_flags = SA_SIGINFO | SA_RESETHAND;
    sigemptyset(&action.sa_mask);
    for (const int sig : {SIGSEGV, SIGBUS, SIGILL, SIGFPE}) sigaction(sig, &action, nullptr);
#endif
}

} // namespace qilin::app
