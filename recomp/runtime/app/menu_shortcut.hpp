// Back and Start belong to the same controller and trigger once per press.
#pragma once

#include <SDL3/SDL_keycode.h>

#include <cstdint>
#include <map>

namespace qilin {

// The keys that open the menu, or close it, as Escape does: Escape, and Back. On Android, SDL
// 3.4's surface takes the phone's Back (the edge swipe, the navigation bar's button) as a key of
// its own, AC_BACK (SDLActivity.handleKeyEvent), so the activity's onBackPressed never comes:
// without this Back did nothing, and a touch-screen player had no way to the menu and its Quit.
// A keyboard's Back key, on the desktops, does the same.
inline bool menu_escape_key(SDL_Keycode key) { return key == SDLK_ESCAPE || key == SDLK_AC_BACK; }

class MenuShortcut {
public:
    bool button(uint32_t id, bool start, bool down, bool menu_open, bool allowed) {
        const unsigned bit = start ? kStart : kBack;
        if (!down) {
            const auto at = held_.find(id);
            // Focus loss can clear the chord before SDL delivers the release.
            // Only a release paired with a tracked press can rearm it.
            if (at != held_.end() && (at->second & bit)) {
                at->second &= ~(bit | kHandled);
                if (at->second == 0) held_.erase(at);
            }
            return false;
        }

        auto& held = held_[id];
        if (held & bit) return false;
        held |= bit;
        if (held & kHandled) return false;
        if (!allowed) {
            held |= kHandled;
            return false;
        }
        if (held != (kBack | kStart) && !(menu_open && start)) return false;
        held |= kHandled;
        return true;
    }

    void remove(uint32_t id) { held_.erase(id); }
    void clear() { held_.clear(); }

private:
    static constexpr unsigned kBack = 1;
    static constexpr unsigned kStart = 2;
    static constexpr unsigned kHandled = 4;
    std::map<uint32_t, unsigned> held_;
};

}  // namespace qilin
