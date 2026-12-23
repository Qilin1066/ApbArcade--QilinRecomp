#include "crash.hpp"
#include "path.hpp"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <initializer_list>
#include <memory>
#include <system_error>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif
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

#ifndef QILIN_APP_VERSION
#define QILIN_APP_VERSION "?"
#endif

// The platform, for build_line().
#if defined(_WIN32)
#define QILIN_BUILD_OS "Windows"
#elif defined(__ANDROID__)
#define QILIN_BUILD_OS "Android"
#elif defined(__APPLE__)
#if TARGET_OS_IPHONE
#define QILIN_BUILD_OS "iOS"
#else
#define QILIN_BUILD_OS "macOS"
#endif
#elif defined(__linux__)
#define QILIN_BUILD_OS "Linux"
#else
#define QILIN_BUILD_OS "unknown OS"
#endif
#if defined(__x86_64__) || defined(_M_X64)
#define QILIN_BUILD_ARCH "x86-64"
#elif defined(__aarch64__) || defined(_M_ARM64)
#define QILIN_BUILD_ARCH "ARM64"
#else
#define QILIN_BUILD_ARCH "unknown CPU"
#endif

namespace qilin::app {
namespace {

// A constant, so the signal handler below can write it too.
constexpr char build[] = "APB QilinRecomp " QILIN_APP_VERSION " (" QILIN_BUILD_OS " " QILIN_BUILD_ARCH ")";

// The log file (open_log), and on Linux and macOS its descriptor, for the
// signal handler.
std::atomic<std::FILE*> g_log_file{nullptr};
#if !defined(_WIN32)
std::atomic<int> g_log_fd{-1};   // (lock-free: the signal handler reads it)
#endif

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
        for (std::FILE* out : {stderr, log_file()}) {   // (and into the log file)
            if (!out) continue;
            std::fprintf(out, "%s\napb: crashed: exception %08lX at host %p\n", build, static_cast<unsigned long>(code), e->ExceptionRecord->ExceptionAddress);
            std::fflush(out);
        }
    }
    return runtime_filter ? runtime_filter(e) : EXCEPTION_CONTINUE_SEARCH;
}
#else
// Only what a signal handler may call: the line is put together by hand and
// written with write(). The handler is taken off as it's entered
// (SA_RESETHAND), so returning runs the instruction again and the system
// ends the program as it would have (with its core dump or crash report).
void crashed(int sig, siginfo_t* info, void*) {
    char line[256];
    std::size_t n = 0;
    const auto text = [&](const char* t) {
        while (*t && n < sizeof line - 1) line[n++] = *t++;
    };
    const auto hex = [&](unsigned long long v, int digits) {
        for (int k = digits - 1; k >= 0 && n < sizeof line - 1; --k) line[n++] = "0123456789ABCDEF"[(v >> (4 * k)) & 15u];
    };
    text(build);
    text("\napb: crashed: signal ");
    hex(static_cast<unsigned>(sig), 2);
    text(" (hex) at host address ");
    hex(reinterpret_cast<unsigned long long>(info ? info->si_addr : nullptr), 16);
    text("\n");
    (void)!write(2, line, n);
    if (const int fd = g_log_fd.load(std::memory_order_relaxed); fd >= 0) (void)!write(fd, line, n);   // (the log file is unbuffered: nothing of it is waiting)
}
#endif

// An exception nobody caught (a std::filesystem error, no memory): what it
// says, before the program ends as it would have. The high scores are safe:
// the EEPROM is written within five seconds of every change.
[[noreturn]] void terminated() {
    log("%s", build);
    if (const std::exception_ptr e = std::current_exception()) {
        try {
            std::rethrow_exception(e);
        } catch (const std::exception& x) {
            log("apb: stopped by an exception nobody caught: %s", x.what());
        } catch (...) {
            log("apb: stopped by an exception nobody caught");
        }
    } else {
        log("apb: std::terminate was called");
    }
    std::fflush(nullptr);
#if !defined(_WIN32)
    signal(SIGABRT, SIG_DFL);   // (said already: not again as a crash by the abort below)
#endif
    std::abort();
}

} // namespace

const char* build_line() { return build; }

bool open_log(const std::filesystem::path& folder) {
    const std::filesystem::path file = folder / "apb.log";
    std::error_code ec;
    std::filesystem::rename(file, folder / "apb.old.log", ec);
#if defined(_WIN32)
    std::FILE* f = _wfopen(file.c_str(), L"w");   // (by its wide name: a user's folder may be outside the code page)
#else
    std::FILE* f = std::fopen(file.c_str(), "w");
#endif
    if (!f) {
        std::fprintf(stderr, "apb: the log %s can't be written: only here\n", qilin::utf8_path(file).c_str());
        return false;
    }
    std::setvbuf(f, nullptr, _IONBF, 0);
    std::fprintf(f, "%s\n", build);   // which build wrote it, first
#if !defined(_WIN32)
    g_log_fd.store(fileno(f), std::memory_order_relaxed);
#endif
    g_log_file.store(f, std::memory_order_release);   // open until the process ends
    return true;
}

std::FILE* log_file() { return g_log_file.load(std::memory_order_acquire); }

void log(const char* format, ...) {
    va_list args;
    va_start(args, format);
    if (std::FILE* f = log_file()) {
        va_list again;
        va_copy(again, args);
        std::vfprintf(f, format, again);
        std::fputc('\n', f);
        va_end(again);
    }
    std::vfprintf(stderr, format, args);
    std::fputc('\n', stderr);
    va_end(args);
}

void report_crashes_on_this_thread() {
    // std::terminate's handler is the thread's own in Microsoft's C runtime: each thread sets it.
    std::set_terminate(terminated);
#if defined(_WIN32)
    // A stack overflow's filter runs on what's left of the stack: kept large enough for its line.
    ULONG guarantee = 64 * 1024;
    (void)SetThreadStackGuarantee(&guarantee);
#else
    // The handler runs on a stack of its own, the thread's: a stack overflow (deep native
    // recursion) leaves none on the thread's own, and it would die without its line.
    thread_local std::unique_ptr<std::byte[]> alternate;
    if (!alternate) {
        constexpr std::size_t size = 64 * 1024;
        alternate = std::make_unique<std::byte[]>(size);
        stack_t stack{};
        stack.ss_sp = alternate.get();
        stack.ss_size = size;
        if (sigaltstack(&stack, nullptr) != 0) alternate.reset();
    }
#endif
}

void report_crashes() {
#if defined(_WIN32)
    const LPTOP_LEVEL_EXCEPTION_FILTER before = SetUnhandledExceptionFilter(crashed);
    if (before != crashed) runtime_filter = before;
#else
    struct sigaction action {};
    action.sa_sigaction = crashed;
    action.sa_flags = SA_SIGINFO | SA_RESETHAND | SA_ONSTACK;   // (the thread's own stack where it has no other)
    sigemptyset(&action.sa_mask);
    // SIGABRT too: abort() from a library's own check (a hardened standard library's assertion, say)
    // ended the game with nothing in apb.log. (Returning lets abort end the program as before.)
    for (const int sig : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT}) sigaction(sig, &action, nullptr);
#endif
    report_crashes_on_this_thread();
}

} // namespace qilin::app
