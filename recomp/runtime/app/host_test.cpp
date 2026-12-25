// What the computer tells the game (host_quit.hpp, crash.hpp): Windows' session ending, played to
// the hidden window as the system does it, and the crash the run before left in its log.
//   qilin_host_test <folder for the log>
#include "crash.hpp"
#include "host_quit.hpp"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <atomic>
#include <thread>
#endif

using namespace qilin;

namespace {
int failures = 0;
void check(bool good, const char* what) {
    if (good) return;
    std::fprintf(stderr, "failed: %s\n", what);
    ++failures;
}

void session_end() {
    using std::chrono::milliseconds;
#if defined(_WIN32)
    using Clock = std::chrono::steady_clock;
    const auto ms_since = [](Clock::time_point start) { return static_cast<long long>(std::chrono::duration_cast<milliseconds>(Clock::now() - start).count()); };
    const auto window_there = [] {
        for (int k = 0; k < 400 && !app::session_window(); ++k) Sleep(5);
        return static_cast<HWND>(app::session_window());
    };
    app::watch_session_end(milliseconds(300));
    HWND window = window_there();
    DWORD process = 0;
    const DWORD thread = window ? GetWindowThreadProcessId(window, &process) : 0;
    check(window && process == GetCurrentProcessId() && thread != GetCurrentThreadId(), "the hidden window is there, on a thread of its own");
    if (!window || process != GetCurrentProcessId()) return;
    check(!IsWindowVisible(window) && GetAncestor(window, GA_PARENT) == GetDesktopWindow(), "not shown, and top-level");
    check(SendMessageW(window, WM_QUERYENDSESSION, 0, 0) == TRUE && !app::host_quit_asked(), "asked whether the session may end: yes, and the game goes on");
    SendMessageW(window, WM_ENDSESSION, FALSE, 0);
    SendMessageW(window, WM_CLOSE, 0, 0);
    check(!app::host_quit_asked() && IsWindow(window), "a cancelled sign-out leaves the game running");
    auto start = Clock::now();
    SendMessageW(window, WM_ENDSESSION, TRUE, 0);
    const long long waited = ms_since(start);
    check(app::host_quit_asked(), "the session ends: the game is asked to end");
    check(waited >= 280 && waited < 3000, "a game that doesn't answer is waited for no longer than the limit");
    app::host_quit_done();
    check(!IsWindow(window) && !app::session_window(), "the window goes at the end");

    app::watch_session_end(milliseconds(20000));
    window = window_there();
    if (!window) return check(false, "a second window");
    start = Clock::now();
    std::atomic<long long> let_go{-1};
    std::thread system([&] {
        SendMessageW(window, WM_ENDSESSION, TRUE, 0);
        let_go = ms_since(start);
    });
    std::this_thread::sleep_for(milliseconds(300));
    check(let_go < 0, "the system is held while the game saves");
    app::host_quit_done();
    system.join();
    check(let_go >= 280 && let_go < 10000, "and let go once all is written");
    app::host_quit_done();   // (twice: nothing)
#else
    app::watch_session_end(milliseconds(1));
    app::host_quit_done();
    check(!app::session_window() && !app::host_quit_asked(), "no such window outside Windows");
#endif
}

// (One log a process: the last of these is opened.)
void crash_before(const std::filesystem::path& folder) {
    std::filesystem::create_directories(folder);
    const auto write = [&](const char* text) { std::ofstream(folder / "apb.log", std::ios::binary) << text; };
    check(app::last_crash().empty(), "no crash known before the log is opened");
    write("APB QilinRecomp 0.1\napb: crashed: exception C0000005 at apb.exe+0x10\n  called from:\n    apb.exe+0x20\n");
    check(app::open_log(folder) && app::last_crash() == "exception C0000005 at apb.exe+0x10", "the run before crashed");
    check(std::filesystem::exists(folder / "apb.old.log"), "its log is kept");
}
}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    session_end();
    crash_before(argv[1]);
    if (!failures) std::printf("ok\n");
    return failures != 0;
}
