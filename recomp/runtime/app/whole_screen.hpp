// Where the window is over the whole screen whatever the settings say: Android, and Steam's game mode (gamescope shows
// every window so: a smaller one was drawn small and enlarged, blurred). What the settings say is left as it is there:
// it is the desktop's, which opened full screen after a game in game mode.
#pragma once

#if defined(__linux__) && !defined(__ANDROID__)
#include <cstdlib>
#include <string_view>
#endif

namespace qilin::app {

inline bool whole_screen_always() {
#if defined(__ANDROID__)
    return true;
#elif defined(__linux__)
    const char* const desktop = std::getenv("XDG_CURRENT_DESKTOP");
    const char* const gamescope = std::getenv("GAMESCOPE_WAYLAND_DISPLAY");
    return (desktop && std::string_view(desktop) == "gamescope") || (gamescope && *gamescope);
#else
    return false;
#endif
}

}  // namespace qilin::app
