#include "crash.hpp"
#include "path.hpp"
#include "writes_under_way.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <initializer_list>
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>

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
#include <stdlib.h>
#else
#include <dlfcn.h>
#include <pthread.h>
#include <signal.h>
#if defined(__linux__)
#include <ucontext.h>
#else
#include <sys/ucontext.h>
#endif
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

// One report at a time. Two threads failing on the same bad data mixed their lines, or the second
// ended the program halfway through the first's. The second waits for the first to end the program;
// a crash inside the report, on its own thread, isn't reported again (report_begins is false).
#if defined(_WIN32)
using ThreadId = DWORD;
ThreadId this_thread_id() { return GetCurrentThreadId(); }
void pause_100ms() { Sleep(100); }
#else
using ThreadId = pthread_t;
ThreadId this_thread_id() { return pthread_self(); }
void pause_100ms() { usleep(100 * 1000); }
#endif
std::atomic<ThreadId> g_reporting{ThreadId{}};
std::atomic<bool> g_box_up{false};   // the stop box is open: its reader decides how long the first report lasts
bool report_begins() {
    ThreadId first{};
    if (g_reporting.compare_exchange_strong(first, this_thread_id())) return true;
    if (first == this_thread_id()) return false;
    for (int k = 0; k < 100 || g_box_up; ++k) pause_100ms();
    return false;
}

// Memory the system refuses is asked for again for up to two seconds before `new` throws: a loaded
// PC often has some again within a moment (Windows refuses while it makes its page file larger, or
// until a compiler beside the game ends). Once the two seconds have passed in vain, the next ten
// don't wait: whoever catches bad_alloc goes on without, and shouldn't stop the game each time.
// Nothing is logged here: the log could need memory of its own. (The other Qilin recomps'.)
constexpr int memory_tries = 40;
std::atomic<std::int64_t> g_memory_refused{INT64_MIN};   // when the last wait ended in vain (ms)
std::atomic<unsigned> g_memory_waits{0};
void wait_for_memory() {
    const auto now_ms = [] {
        return std::int64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    };
    thread_local int tries = 0;
    thread_local std::int64_t last = 0;
    const std::int64_t now = now_ms(), refused = g_memory_refused.load(std::memory_order_relaxed);
    if (refused != INT64_MIN && now - refused < 10'000) throw std::bad_alloc();
    if (now - last > 1000) tries = 0;   // (another request: one request's calls are 50 ms apart)
    if (++tries > memory_tries) {
        tries = 0;
        g_memory_refused.store(now, std::memory_order_relaxed);
        throw std::bad_alloc();
    }
    g_memory_waits.fetch_add(1, std::memory_order_relaxed);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    last = now_ms();
}
// What a stop for want of memory adds: how much the system has left, where that is known.
void describe_memory(char* text, std::size_t room) {
#if defined(_WIN32)
    MEMORYSTATUSEX m{};
    m.dwLength = sizeof m;
    if (GlobalMemoryStatusEx(&m)) {
        std::snprintf(text, room, "; the PC refused memory with %llu MB left of %llu, the page file's among them (asked again %u times)",
                      static_cast<unsigned long long>(m.ullAvailPageFile >> 20), static_cast<unsigned long long>(m.ullTotalPageFile >> 20),
                      g_memory_waits.load(std::memory_order_relaxed));
        return;
    }
#endif
    std::snprintf(text, room, "; the system refused memory (asked again %u times)", g_memory_waits.load(std::memory_order_relaxed));
}

#if defined(_WIN32)
// Whether what goes to stderr reaches anyone: a file, a pipe (the launcher's run.log) or a console
// that was there before the game (one Windows made for it closes with it).
bool stderr_seen() {
    const HANDLE out = GetStdHandle(STD_ERROR_HANDLE);
    if (!out || out == INVALID_HANDLE_VALUE) return false;
    DWORD mode = 0;
    if (!GetConsoleMode(out, &mode)) return true;
    DWORD processes[2] = {};
    return GetConsoleProcessList(processes, 2) > 1;
}
DWORD WINAPI stop_box(void* why) {
    g_box_up = true;
    std::string text = static_cast<const char*>(why);
    text += "\n\nThis version: ";
    text += build;
    if (log_file()) text += "\napb.log, in the game's data folder, has the same: send it with a report.";
    std::wstring wide(std::size_t(text.size()), L'\0');   // (never more UTF-16 units than bytes)
    wide.resize(std::size_t(MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), wide.data(), int(wide.size()))));
    // Not owned by the game's window, whose thread may be the one stopping; above it, as it may fill the screen.
    MessageBoxW(nullptr, wide.c_str(), L"The game has stopped", MB_OK | MB_ICONERROR | MB_TOPMOST | MB_SETFOREGROUND);
    g_box_up = false;
    return 0;
}
// Started by a double-click, the window just vanished and the reason was in a log nobody knew of.
void show_stop_reason(const char* why) {
    if (stderr_seen()) return;
    // On a thread of its own: a box on the window's thread would run the window's messages. (A thread
    // can't start while the failed one holds the system's loader lock: then there's no box.)
    if (const HANDLE box = CreateThread(nullptr, 0, stop_box, const_cast<char*>(why), 0, nullptr)) {
        if (WaitForSingleObject(box, 5000) == WAIT_TIMEOUT && g_box_up) WaitForSingleObject(box, INFINITE);
        CloseHandle(box);
    }
}
void host_place(const void* address, char* out, std::size_t n);
void say_line(const char* line) {
    for (std::FILE* out : {stderr, log_file()}) {   // (and into the log file)
        if (!out) continue;
        std::fputs(line, out);
        std::fflush(out);
    }
}
// The calls that led to a crash, each as module+offset, from the unwind tables every x86-64
// program has: a crash inside a driver or a library names only that, and not which of the game's
// calls it was. (After GBTGhoulies--QilinRecomp's.)
void say_calls([[maybe_unused]] const CONTEXT& from) {
#if defined(_M_X64) || defined(__x86_64__)
    CONTEXT c = from;
    say_line("  called from:\n");
    for (int k = 0; k < 24 && c.Rip; ++k) {
        DWORD64 image = 0;
        if (PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(c.Rip, &image, nullptr)) {
            void* handler = nullptr;
            DWORD64 frame = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, c.Rip, f, &c, &handler, &frame, nullptr);
        } else if (k == 0) {   // a function without a frame, or a call to a bad address: its caller is on the stack
            DWORD64 back = 0;
            SIZE_T got = 0;
            if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(c.Rsp), &back, sizeof back, &got) || got != sizeof back) break;
            c.Rip = back;
            c.Rsp += 8;
        } else {
            break;
        }
        if (!c.Rip) break;
        char where[384], line[400];
        host_place(reinterpret_cast<const void*>(c.Rip), where, sizeof where);
        std::snprintf(line, sizeof line, "    %s\n", where);
        say_line(line);
    }
#endif
}
void say_crash(const char* what, const CONTEXT* from = nullptr) {
    say_line((std::string(build) + "\napb: crashed: " + what + "\n").c_str());
    if (from) say_calls(*from);
    (void)persist::settle_writes();   // the high scores and settings being written: they ended half done with the program
    show_stop_reason((std::string("APB crashed: ") + what).c_str());
}

// A code address as module+offset ("apb.exe+0x1A2B3C"): the modules load at another base each run,
// so the bare address said nothing a map file or debugger could look up.
void host_place(const void* address, char* out, std::size_t n) {
    HMODULE module = nullptr;
    char path[MAX_PATH];
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           static_cast<LPCSTR>(address), &module) &&
        module && GetModuleFileNameA(module, path, sizeof path) > 0) {
        const char* name = path;
        for (const char* p = path; *p; ++p)
            if (*p == '\\' || *p == '/') name = p + 1;
        std::snprintf(out, n, "%s+0x%llX (%p)", name,
                      static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(address) - reinterpret_cast<std::uintptr_t>(module)), address);
    } else {
        std::snprintf(out, n, "%p", address);
    }
}

// The filter this one replaced: the C runtime's own. A C++ exception nobody
// caught reaches the filter first, as a Windows exception (Microsoft's code,
// or GCC's and Clang's "GCC" ones), and it is the runtime's filter that turns
// it into std::terminate, where terminated() below has its message. So that
// one is always called on, and a C++ exception is left to it without a line
// here (Toy Commander's and Metropolis Street Racer's filter, which returned
// without it, ended the program before std::terminate was reached).
LPTOP_LEVEL_EXCEPTION_FILTER runtime_filter = nullptr;

LONG WINAPI crashed(EXCEPTION_POINTERS* e) {
    const EXCEPTION_RECORD& r = *e->ExceptionRecord;
    const DWORD code = r.ExceptionCode;
    const bool cpp_exception = code == 0xE06D7363 || (code & 0x20FFFFFF) == 0x20474343;
    if (!cpp_exception && report_begins()) {
        const char* kind = code == EXCEPTION_ACCESS_VIOLATION       ? "an access violation"
                           : code == EXCEPTION_STACK_OVERFLOW       ? "a stack overflow"
                           : code == EXCEPTION_ILLEGAL_INSTRUCTION  ? "an illegal instruction: a CPU without an instruction set this build uses?"
                           : code == EXCEPTION_INT_DIVIDE_BY_ZERO   ? "an integer division by zero"
                           : code == EXCEPTION_DATATYPE_MISALIGNMENT ? "a misaligned access"
                           : code == EXCEPTION_IN_PAGE_ERROR        ? "a page that couldn't be read in: the program's file on a drive that went away?"
                                                                    : "an exception";
        char where[384], what[640];
        host_place(r.ExceptionAddress, where, sizeof where);
        if ((code == EXCEPTION_ACCESS_VIOLATION || code == EXCEPTION_IN_PAGE_ERROR) && r.NumberParameters >= 2) {
            const ULONG_PTR access = r.ExceptionInformation[0];
            std::snprintf(what, sizeof what, "exception %08lX (%s, %s address %p) at %s", static_cast<unsigned long>(code), kind,
                          access == 1 ? "writing" : access == 8 ? "executing" : "reading", reinterpret_cast<const void*>(r.ExceptionInformation[1]), where);
        } else {
            std::snprintf(what, sizeof what, "exception %08lX (%s) at %s", static_cast<unsigned long>(code), kind, where);
        }
        say_crash(what, code == EXCEPTION_STACK_OVERFLOW ? nullptr : e->ContextRecord);   // (no room for the calls then)
    }
    return runtime_filter ? runtime_filter(e) : EXCEPTION_CONTINUE_SEARCH;
}

// What Microsoft's C library does past the filter above, each of which ended the program with
// nothing said: std::abort (a library's failed check), an invalid argument to it, and a pure
// virtual call (both a fast fail, which no filter sees).
void __cdecl on_abort_signal(int) {
    if (report_begins()) say_crash("an abort (std::abort: a check in the program or a library failed)");
}
[[noreturn]] void end_reported() {
    (void)std::signal(SIGABRT, SIG_DFL);
    std::abort();
}
void __cdecl on_invalid_parameter(const wchar_t*, const wchar_t*, const wchar_t*, unsigned, std::uintptr_t) {
    if (report_begins()) say_crash("an invalid argument to the C library (a closed or null file, a null format, a size past a buffer)");
    end_reported();
}
void __cdecl on_purecall() {
    if (report_begins()) say_crash("a pure virtual function called (an object used while it was being made or destroyed)");
    end_reported();
}
#else
// Where the program was loaded, found at the start (dladdr isn't for a signal handler): a crash's
// address less this is the same every run, for a map file or addr2line.
std::atomic<std::uintptr_t> g_program_base{0};

// What si_code adds to the signal: for a fault on memory, whether nothing was mapped there or the
// mapping refused the access, which tell a stray pointer from a write to read-only data.
const char* signal_detail(int sig, int code) {
    switch (sig) {
        case SIGSEGV:
            return code == SEGV_MAPERR ? "a segmentation fault: nothing mapped there"
                   : code == SEGV_ACCERR ? "a segmentation fault: the mapping refuses that access" : "a segmentation fault";
        case SIGBUS:
            return code == BUS_ADRALN ? "a bus error: a misaligned address"
                   : code == BUS_OBJERR ? "a bus error: the object behind the mapping failed" : "a bus error";
        case SIGILL:
            return code == ILL_ILLOPC || code == ILL_ILLOPN ? "an instruction this CPU hasn't got: a build for a newer CPU?" : "an illegal instruction";
        case SIGFPE: return code == FPE_INTDIV ? "an integer division by zero" : "an arithmetic fault";
        case SIGTRAP: return "a trap instruction: a check compiled into the program failed";
        default: return "an abort: a check in the program or a library failed";
    }
}
// The instruction that faulted, where this platform's context layout is known, else 0.
std::uintptr_t fault_pc(const void* context) {
    if (!context) return 0;
    const auto* uc = static_cast<const ucontext_t*>(context);
#if defined(__linux__) && defined(__x86_64__)
    return static_cast<std::uintptr_t>(uc->uc_mcontext.gregs[REG_RIP]);
#elif defined(__linux__) && defined(__aarch64__)
    return static_cast<std::uintptr_t>(uc->uc_mcontext.pc);
#elif defined(__APPLE__) && defined(__x86_64__)
    return static_cast<std::uintptr_t>(uc->uc_mcontext->__ss.__rip);
#elif defined(__APPLE__) && defined(__aarch64__)
#if defined(__darwin_arm_thread_state64_get_pc)
    return static_cast<std::uintptr_t>(__darwin_arm_thread_state64_get_pc(uc->uc_mcontext->__ss));
#else
    return static_cast<std::uintptr_t>(uc->uc_mcontext->__ss.__pc);
#endif
#else
    (void)uc;
    return 0;
#endif
}

// Only what a signal handler may call: the line is put together by hand and
// written with write(). The signal's own handling is put back before returning,
// which runs the instruction again, and the system ends the program as it would
// have (with its core dump or crash report). Not SA_RESETHAND: a second thread
// crashing meanwhile has to come here and wait, not end the first's report.
void crashed(int sig, siginfo_t* info, void* context) {
    if (report_begins()) {
        char line[512];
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
        text(" (hex; ");
        text(signal_detail(sig, info ? info->si_code : 0));
        text(") at host address ");
        hex(reinterpret_cast<unsigned long long>(info ? info->si_addr : nullptr), 16);
        if (const std::uintptr_t pc = sig == SIGABRT ? 0 : fault_pc(context)) {
            text(", by the instruction at ");
            hex(pc, 16);
            if (const std::uintptr_t base = g_program_base.load(std::memory_order_relaxed); base && pc >= base) {
                text(" (the program's start + ");
                hex(pc - base, 8);
                text(")");
            }
        }
        text("\n");
        (void)!write(2, line, n);
        if (const int fd = g_log_fd.load(std::memory_order_relaxed); fd >= 0) (void)!write(fd, line, n);   // (the log file is unbuffered: nothing of it is waiting)
        (void)persist::settle_writes();   // the high scores and settings being written
    }
    struct sigaction usual {};
    usual.sa_handler = SIG_DFL;
    sigemptyset(&usual.sa_mask);
    sigaction(sig, &usual, nullptr);
}
#endif

// An exception nobody caught (a std::filesystem error, no memory): what it
// says, before the program ends as it would have. The high scores are safe:
// the EEPROM is written within five seconds of every change.
[[noreturn]] void terminated() {
    if (report_begins()) {
        std::string why = "std::terminate was called";
        if (const std::exception_ptr e = std::current_exception()) {
            try {
                std::rethrow_exception(e);
            } catch (const std::bad_alloc& x) {
                char memory[160];
                describe_memory(memory, sizeof memory);
                why = std::string("stopped by an exception nobody caught: ") + x.what() + memory;
            } catch (const std::exception& x) {
                why = std::string("stopped by an exception nobody caught: ") + x.what();
            } catch (...) {
                why = "stopped by an exception nobody caught";
            }
        }
        log("%s", build);
        log("apb: %s", why.c_str());
        (void)persist::settle_writes();   // the high scores and settings being written
#if defined(_WIN32)
        show_stop_reason(("APB " + why).c_str());
#endif
    }
    std::fflush(nullptr);
    (void)std::signal(SIGABRT, SIG_DFL);   // (said already: not again as a crash by the abort below)
    std::abort();
}

} // namespace

const char* build_line() { return build; }

// A log's last crash, from its last 64 KB; "" where it has none.
static std::string crash_in(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return {};
    in.seekg(0, std::ios::end);
    const auto size = static_cast<std::streamoff>(in.tellg());
    in.seekg(std::max<std::streamoff>(0, size - 65536));
    std::string found;
    for (std::string line; std::getline(in, line);) {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
        for (const std::string_view said : {"apb: crashed: ", "apb: stopped by an exception nobody caught"})
            if (line.starts_with(said)) found = line.substr(said.starts_with("apb: crashed") ? said.size() : 5);
    }
    return found;
}
static std::string& last_crash_line() {
    static std::string line;
    return line;
}
const std::string& last_crash() { return last_crash_line(); }

bool open_log(const std::filesystem::path& folder) {
    const std::filesystem::path file = folder / "apb.log";
    std::error_code ec;
    last_crash_line() = crash_in(file);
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
    // recursion) leaves none on the thread's own, and it would die without its line. Taken off
    // before the thread ends: the system went on using it once its memory was given back.
    struct AlternateStack {
        std::unique_ptr<std::byte[]> memory;
        AlternateStack() {
            constexpr std::size_t size = 64 * 1024;
            memory = std::make_unique<std::byte[]>(size);
            stack_t stack{};
            stack.ss_sp = memory.get();
            stack.ss_size = size;
            if (sigaltstack(&stack, nullptr) != 0) memory.reset();
        }
        ~AlternateStack() {
            if (!memory) return;
            stack_t off{};
            off.ss_flags = SS_DISABLE;
            sigaltstack(&off, nullptr);
        }
        AlternateStack(const AlternateStack&) = delete;
        AlternateStack& operator=(const AlternateStack&) = delete;
    };
    thread_local AlternateStack alternate;
    (void)alternate;
#endif
}

void report_crashes() {
#if defined(_WIN32)
    const LPTOP_LEVEL_EXCEPTION_FILTER before = SetUnhandledExceptionFilter(crashed);
    if (before != crashed) runtime_filter = before;
    (void)_set_abort_behavior(0, _WRITE_ABORT_MSG);   // (no box of the C library's own: the line and box above say more)
    (void)std::signal(SIGABRT, on_abort_signal);
    (void)_set_invalid_parameter_handler(on_invalid_parameter);
    (void)_set_purecall_handler(on_purecall);
#else
    if (Dl_info program{}; dladdr(reinterpret_cast<const void*>(&report_crashes), &program) && program.dli_fbase)
        g_program_base.store(reinterpret_cast<std::uintptr_t>(program.dli_fbase), std::memory_order_relaxed);
    struct sigaction action {};
    action.sa_sigaction = crashed;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;   // (the thread's own stack where it has no other)
    sigemptyset(&action.sa_mask);
    // SIGABRT too: abort() from a library's own check (a hardened standard library's assertion, say)
    // ended the game with nothing in apb.log. (Returning lets abort end the program as before.)
    // SIGTRAP: what a compiled-in check's trap raises on ARM64.
    for (const int sig : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGTRAP}) sigaction(sig, &action, nullptr);
#endif
    std::set_new_handler(wait_for_memory);
    report_crashes_on_this_thread();
}

} // namespace qilin::app
