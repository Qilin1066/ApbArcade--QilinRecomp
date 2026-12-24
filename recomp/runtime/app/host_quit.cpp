#include "host_quit.hpp"

#include <atomic>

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

bool host_quit_asked() { return g_asked.load(std::memory_order_relaxed) > 0; }

}  // namespace qilin::app
