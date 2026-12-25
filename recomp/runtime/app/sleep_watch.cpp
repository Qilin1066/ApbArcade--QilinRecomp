#include "sleep_watch.hpp"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <atomic>
#include <cstring>
#include <utility>
#else
#include <time.h>
#endif

namespace qilin::app {

#if defined(_WIN32)
namespace {
std::atomic<bool> g_dark{false};
ULONG CALLBACK on_power(void*, ULONG type, void* setting) {
    const auto* const now = static_cast<const POWERBROADCAST_SETTING*>(setting);
    if (type == PBT_POWERSETTINGCHANGE && now && now->DataLength >= sizeof(DWORD)) {
        DWORD state = 1;   // 0: off, 1: on, 2: dimmed
        std::memcpy(&state, now->Data, sizeof state);
        // (How it is now comes at once: dark from the start, it isn't one gone dark.)
        static std::atomic<bool> lit{false};
        const bool was = lit.exchange(state != 0);
        g_dark.store(state == 0 && was);
    }
    return 0;
}
}  // namespace
void watch_screen_dark() {
    static bool asked = false;
    if (std::exchange(asked, true)) return;
    // GUID_SESSION_DISPLAY_STATUS, and what powrprof.h has (not linked: it is there on every Windows).
    static constexpr GUID display{0x2B84C20E, 0xAD23, 0x4DDF, {0x93, 0xDB, 0x05, 0xFF, 0xBD, 0x7E, 0xFC, 0xA5}};
    struct Subscribe {
        ULONG(CALLBACK* callback)(void*, ULONG, void*);
        void* context;
    };
    static Subscribe subscribe{on_power, nullptr};
    const HMODULE lib = LoadLibraryExA("powrprof.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!lib) return;
    using Register = DWORD(WINAPI*)(const GUID*, DWORD, HANDLE, void**);
    const auto ask = reinterpret_cast<Register>(reinterpret_cast<void*>(GetProcAddress(lib, "PowerSettingRegisterNotification")));
    void* registered = nullptr;       // (for as long as the program runs)
    constexpr DWORD callback = 2;     // DEVICE_NOTIFY_CALLBACK
    if (ask) (void)ask(&display, callback, &subscribe, &registered);
}
bool screen_went_dark() { return g_dark.exchange(false); }
#else
void watch_screen_dark() {}
bool screen_went_dark() { return false; }
#endif

std::int64_t asleep_ms() {
#if defined(_WIN32)
    ULONGLONG awake = 0;   // 100 ns
    if (!QueryUnbiasedInterruptTime(&awake)) return 0;
    return static_cast<std::int64_t>(GetTickCount64()) - static_cast<std::int64_t>(awake / 10000);
#else
#if defined(__APPLE__)
    constexpr clockid_t through = CLOCK_MONOTONIC_RAW, awake = CLOCK_UPTIME_RAW;
#elif defined(__linux__)
    constexpr clockid_t through = CLOCK_BOOTTIME, awake = CLOCK_MONOTONIC;
#else
    constexpr clockid_t through = CLOCK_MONOTONIC, awake = CLOCK_MONOTONIC;
#endif
    timespec a{}, b{};
    if (clock_gettime(through, &a) != 0 || clock_gettime(awake, &b) != 0) return 0;
    return (static_cast<std::int64_t>(a.tv_sec) - b.tv_sec) * 1000 + (static_cast<std::int64_t>(a.tv_nsec) - b.tv_nsec) / 1000000;
#endif
}

}  // namespace qilin::app
