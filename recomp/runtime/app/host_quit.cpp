#include "host_quit.hpp"

#include <atomic>
#include <cstdio>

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
#endif

namespace qilin::app {
namespace {
std::atomic<int> g_asked{0};   // (lock-free: a signal handler counts in it)
#if defined(_WIN32)
BOOL WINAPI on_console_event(DWORD event) {
    g_asked.fetch_add(1);
    if (event == CTRL_C_EVENT || event == CTRL_BREAK_EVENT) return TRUE;   // (handled: the main loop ends the program)
    // The console closed, or the session ending: Windows ends the process as soon as this returns.
    // Wait for the main loop to end it (it doesn't return from that), within the 5 s the system gives.
    Sleep(4800);
    return TRUE;
}

// ---- The session's end ---- (after Toy Commander's)
constexpr wchar_t session_class[] = L"QilinSessionEnd";
std::atomic<HWND> g_session_window{nullptr};
std::atomic<HANDLE> g_session_thread{nullptr};
std::atomic<HANDLE> g_let_go{nullptr};   // an event: host_quit_done was called (made once, never closed)
std::atomic<DWORD> g_session_limit{0};

LRESULT CALLBACK session_message(HWND window, UINT message, WPARAM w, LPARAM l) {
    switch (message) {
    case WM_QUERYENDSESSION: return TRUE;   // (another program may still refuse: nothing is done yet)
    case WM_ENDSESSION:
        if (w) {
            g_asked.fetch_add(1);
            // The system may end the process as soon as this returns. The main loop does the
            // saving; this thread holds nothing it could want.
            WaitForSingleObject(g_let_go.load(), g_session_limit.load());
        }
        return 0;
    case WM_CLOSE: return 0;   // (the game's own window gets one too, and answers it)
    default: return DefWindowProcW(window, message, w, l);
    }
}

void no_session_window(const char* what, DWORD error) {
    std::fprintf(stderr, "apb: signing out of Windows won't be noticed: %s (error %lu)\n", what, static_cast<unsigned long>(error));
}

DWORD WINAPI session_thread(void*) {
    const HINSTANCE program = GetModuleHandleW(nullptr);
    WNDCLASSW kind{};
    kind.lpfnWndProc = session_message;
    kind.hInstance = program;
    kind.lpszClassName = session_class;
    if (!RegisterClassW(&kind)) {
        no_session_window("no window class", GetLastError());
        return 0;
    }
    // A top-level window (a message-only one doesn't get these messages), never shown: no place in
    // the taskbar, no focus.
    const HWND window = CreateWindowExW(0, session_class, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, program, nullptr);
    if (!window) {
        no_session_window("no window", GetLastError());
        UnregisterClassW(session_class, program);
        return 0;
    }
    g_session_window = window;
    const HANDLE let_go = g_let_go.load();
    while (MsgWaitForMultipleObjectsEx(1, &let_go, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE) == WAIT_OBJECT_0 + 1) {
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
    }
    g_session_window = nullptr;
    DestroyWindow(window);
    UnregisterClassW(session_class, program);
    return 0;
}
#elif !defined(QILIN_IOS) && !defined(__ANDROID__)
void on_quit_signal(int) {
    if (g_asked.fetch_add(1) >= 2) _exit(130);   // a third: the main loop isn't answering
}
#endif
}  // namespace

void watch_host_quit() {
#if defined(_WIN32)
    SetConsoleCtrlHandler(on_console_event, TRUE);
#elif !defined(QILIN_IOS) && !defined(__ANDROID__)
    struct sigaction before {};
    // (Started under nohup, SIGHUP is ignored on purpose: left so.)
    if (sigaction(SIGHUP, nullptr, &before) == 0 && before.sa_handler == SIG_IGN) return;
    struct sigaction action {};
    action.sa_handler = on_quit_signal;
    sigemptyset(&action.sa_mask);
    sigaction(SIGHUP, &action, nullptr);
#endif
}

#if defined(_WIN32)
void watch_session_end(std::chrono::milliseconds limit) {
    if (g_session_thread.load()) return;
    if (!g_let_go.load()) g_let_go = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!g_let_go.load()) return no_session_window("no event", GetLastError());
    ResetEvent(g_let_go.load());
    g_session_limit = static_cast<DWORD>(limit.count());
    g_session_thread = CreateThread(nullptr, 0, session_thread, nullptr, 0, nullptr);
    if (!g_session_thread.load()) no_session_window("no thread", GetLastError());
}
void host_quit_done() {
    const HANDLE thread = g_session_thread.exchange(nullptr);
    if (!thread) return;
    SetEvent(g_let_go.load());
    if (WaitForSingleObject(thread, 1000) == WAIT_OBJECT_0) CloseHandle(thread);
    else g_session_thread = thread;   // (still there: not a second one beside it)
}
void* session_window() { return g_session_window.load(); }
#else
void watch_session_end(std::chrono::milliseconds) {}
void host_quit_done() {}
void* session_window() { return nullptr; }
#endif

bool host_quit_asked() { return g_asked.load(std::memory_order_relaxed) > 0; }

}  // namespace qilin::app
