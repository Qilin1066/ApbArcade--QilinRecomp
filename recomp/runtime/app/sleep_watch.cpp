#include "sleep_watch.hpp"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <time.h>
#endif

namespace qilin::app {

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
