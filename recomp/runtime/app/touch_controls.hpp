// The cabinet's controls drawn on the screen of a phone or tablet: where each
// is, which finger is on what, and what they make of it. No window and no
// drawing here: the menu (menu.cpp) passes the fingers in, gives the state to
// Input::set_touch and draws what this says.
//
// APB's wheel turns freely and the game counts how far, so the wheel here is
// turned as a real one is: a finger anywhere on its side of the screen carries
// it round its middle, lets go and takes hold again. Under the other thumb the
// gas (further, the higher the thumb), with the siren and the gun beside it so
// that a thumb between two holds both. The coin and the settings are small.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <string>
#include <vector>

#include "touch_places.hpp"

namespace qilin::app {

enum class TouchMode : std::uint8_t { automatic, always, off };

// The controls on the screen (the menu's Controls page). `wheel`: how far the game's wheel goes for a turn of
// the one on the screen, in percent of the cabinet's.
struct TouchSettings {
    static constexpr int size_least = 50, size_most = 150, opacity_least = 10, wheel_least = 50, wheel_most = 300;
    TouchMode mode = TouchMode::automatic;
    int size = 100, opacity = 60, wheel = 100;
    bool left_handed = false;
    std::string places;   // where the player moved them to (touch_places.hpp)
    bool feel = false;    // Android: the phone's motor answers each press
    bool operator==(const TouchSettings&) const = default;
};

enum class TouchKey : std::uint8_t { gas, siren, fire, coin, settings, count };
inline constexpr std::size_t touch_keys = static_cast<std::size_t>(TouchKey::count);

struct TouchArea {
    float x = 0, y = 0, w = 0, h = 0;
};
// A control's middle and half its size.
struct TouchSpot {
    float x = 0, y = 0, w = 0, h = 0;
    bool operator==(const TouchSpot&) const = default;
};

struct TouchLayout {
    std::array<TouchSpot, touch_keys> spots{};
    TouchSpot wheel;
    float unit = 1;       // a 160th of an inch, at 100%, in the window's units
    float middle = 0;     // the wheel's side of the window ends here
    bool left_handed = false;
    bool wheel_moved = false;   // put somewhere by the player: taken hold of there, no longer anywhere on its side
    [[nodiscard]] const TouchSpot& at(TouchKey k) const { return spots[static_cast<std::size_t>(k)]; }
    bool operator==(const TouchLayout&) const = default;
};

// What the fingers hold: for Input.
struct TouchState {
    bool siren = false, fire = false, coin = false;
    double gas = 0;   // 0 to 1
    bool operator==(const TouchState&) const = default;
};

// The layout in `safe` (the window less its cut-out, rounded corners and the edges the system's gestures start
// from), upright or on its side. `unit`: a 160th of an inch in the window's units (Android's dp, iOS's point).
// `size`: the settings' percentage, as far as the whole still fits.
inline TouchLayout touch_layout(const TouchArea& safe, float unit, int size, bool left_handed) {
    TouchLayout l;
    l.left_handed = left_handed;
    // What the controls take at 1: 372 across, 258 down.
    const float most = std::min(safe.w / 372.0f, safe.h / 258.0f);
    const float u = std::max(0.05f, std::min(unit * static_cast<float>(std::clamp(size, TouchSettings::size_least, TouchSettings::size_most)) / 100.0f, most));
    l.unit = u;
    l.middle = safe.x + safe.w / 2;
    // A tablet is held further up its sides than its corners; on an upright phone the room is under the picture.
    const bool upright_phone = safe.h > safe.w && safe.w < 600 * unit;
    const float lift = upright_phone ? 0.0f : std::clamp((safe.h / u - 420.0f) * 0.25f, 0.0f, 120.0f);
    const float bottom = safe.y + safe.h - lift * u;
    // From the wheel's side (the left) or the other, and from the bottom, in u.
    const auto put = [&](bool steering, float in, float up, float w, float h) {
        const bool left = steering != left_handed;
        return TouchSpot{left ? safe.x + in * u : safe.x + safe.w - in * u, bottom - up * u, w * u, h * u};
    };
    const auto set = [&](TouchKey k, const TouchSpot& s) { l.spots[static_cast<std::size_t>(k)] = s; };
    l.wheel = put(true, 94, 98, 82, 82);
    set(TouchKey::gas, put(false, 52, 88, 42, 74));
    set(TouchKey::siren, put(false, 134, 56, 34, 34));
    set(TouchKey::fire, put(false, 134, 130, 34, 34));
    // At the top, on the wheel's side: the picture is upright and has the middle. No smaller than at 100%.
    const float v = std::max(u, std::min(unit, most)), y = safe.y + 24 * v;
    const auto top = [&](float in, float w, float h) {
        return TouchSpot{left_handed ? safe.x + safe.w - in * v : safe.x + in * v, y, w * v, h * v};
    };
    set(TouchKey::settings, top(28, 18, 18));
    set(TouchKey::coin, top(88, 30, 16));
    return l;
}

// The middle and half the size of one of kTouchParts.
inline TouchSpot touch_part(const TouchLayout& l, unsigned part) {
    static constexpr TouchKey keys[] = {TouchKey::count, TouchKey::gas, TouchKey::siren, TouchKey::fire, TouchKey::coin, TouchKey::settings};
    static_assert(std::size(keys) == kTouchPartCount);
    return part == 0 ? l.wheel : l.at(keys[part]);
}
// The part under a point, kTouchPartCount for none (the small ones first: the wheel's corners are nobody's).
inline unsigned touch_part_at(const TouchLayout& l, float x, float y) {
    for (unsigned p = kTouchPartCount; p-- > 0;)
        if (const TouchSpot s = touch_part(l, p); std::fabs(x - s.x) <= s.w && std::fabs(y - s.y) <= s.h) return p;
    return kTouchPartCount;
}
// The parts the player moved, put where they are to be; none past the edge of what is free.
inline void move_touch_parts(TouchLayout& l, const TouchArea& safe, std::string_view places) {
    const auto inside = [](float at, float from, float length, float half) {
        return length < 2 * half ? from + length / 2 : std::clamp(at, from + half, from + length - half);
    };
    TouchSpot* const spots[] = {&l.wheel, &l.spots[0], &l.spots[1], &l.spots[2], &l.spots[3], &l.spots[4]};
    static_assert(std::size(spots) == kTouchPartCount && static_cast<unsigned>(TouchKey::settings) == 4);
    for (unsigned p = 0; p < kTouchPartCount; ++p) {
        float x = 0, y = 0;
        if (!touch_place_of(places, kTouchParts[p], x, y)) continue;
        TouchSpot& s = *spots[p];
        s.x = inside(safe.x + x * safe.w, safe.x, safe.w, s.w), s.y = inside(safe.y + y * safe.h, safe.y, safe.h, s.h);
        if (p == 0) l.wheel_moved = true;
    }
}

class TouchControls {
public:
    enum class Show : std::uint8_t { none, settings_only, all };
    static constexpr std::uint64_t settings_shown_ms = 4000;
    static constexpr std::uint64_t tap_ms = 80;   // a tap presses at least this long: the game sees it for a few pictures

    void place(const TouchLayout& layout) { layout_ = layout; }
    [[nodiscard]] const TouchLayout& layout() const { return layout_; }

    // Once a picture. `touch_device`: a phone or tablet; elsewhere they are there only with "always".
    // `controller`: one is connected.
    void update(TouchMode mode, bool touch_device, bool controller, std::uint64_t now) {
        mode_ = mode, touch_device_ = touch_device, controller_ = controller;
        if (mode != TouchMode::automatic || controller || !touch_device) touched_ = false;
        std::erase_if(taps_, [&](const Tap& t) { return now >= t.until; });
        const Show was = show_;
        if (mode == TouchMode::always || touched_) show_ = Show::all;
        else show_ = touch_device && now < settings_until_ ? Show::settings_only : Show::none;
        if (was == Show::all && show_ != Show::all) release();
    }
    [[nodiscard]] Show show() const { return show_; }

    // A finger, in the window's units. The one that brings the controls up presses none of them: nobody has
    // seen yet where they are. With a controller connected, or the controls off, a touch brings up the settings
    // button alone for a moment, so the menu is never out of reach (some phones list a controller that isn't one).
    void down(std::uint64_t id, float x, float y, std::uint64_t now) {
        up(id, false, now);
        if (show_ != Show::all) {
            const bool on_settings = show_ == Show::settings_only && within(TouchKey::settings, x, y, 14);
            if (!touch_device_) return;
            if (mode_ == TouchMode::automatic && !controller_) touched_ = true, show_ = Show::all;
            else settings_until_ = now + settings_shown_ms, show_ = Show::settings_only;
            if (!on_settings) return;
        }
        Finger f{id, Use::none, TouchKey::count, false, 0, x, y, now};
        for (const TouchKey k : {TouchKey::settings, TouchKey::coin})
            if (within(k, x, y, 8) && (show_ == Show::all || k == TouchKey::settings)) f.use = Use::alone, f.key = k;
        if (f.use == Use::none && show_ == Show::all) {
            if (within(TouchKey::gas, x, y, 3) || buttons_under(x, y)) {
                f.use = Use::buttons;
                press_gas(f);
            } else if (on_wheel_side(x, y) &&
                       std::none_of(fingers_.begin(), fingers_.end(), [](const Finger& o) { return o.use == Use::wheel; })) {
                f.use = Use::wheel;   // (one finger: a second on that side is nobody's)
            }
        }
        fingers_.push_back(f);
    }
    void move(std::uint64_t id, float x, float y) {
        for (Finger& f : fingers_) {
            if (f.id != id) continue;
            if (f.use == Use::wheel) turn_to(f, x, y);
            f.x = x, f.y = y;
            if (f.use == Use::buttons) press_gas(f);
        }
    }
    // `lifted`: by the player. Not lifted, it was cancelled (the system took it for a gesture of its own): the
    // settings button isn't pressed.
    void up(std::uint64_t id, bool lifted, std::uint64_t now) {
        for (const Finger& f : fingers_) {
            if (f.id != id || !lifted) continue;
            if (f.key == TouchKey::settings && within(f.key, f.x, f.y, 14)) settings_ = true;
            if (now < f.since + tap_ms)
                if (const std::uint32_t keys = held(f) & ~(bit(TouchKey::gas) | bit(TouchKey::settings))) taps_.push_back({f.since + tap_ms, keys});
        }
        std::erase_if(fingers_, [&](const Finger& f) { return f.id == id; });
    }
    // Everything let go: the app left, the menu open. A finger still down is nobody's until it comes down again.
    void release() { fingers_.clear(), taps_.clear(), turned_ = 0; }
    // The settings button was pressed since the last call.
    bool take_settings() { return std::exchange(settings_, false); }
    // How far the wheel was turned since the last call, in turns (right is positive).
    double take_turn() { return std::exchange(turned_, 0.0); }

    // Bit k: TouchKey k is pressed.
    [[nodiscard]] std::uint32_t pressed() const {
        std::uint32_t bits = 0;
        for (const Finger& f : fingers_) bits |= held(f);
        for (const Tap& t : taps_) bits |= t.keys;
        return bits;
    }
    [[nodiscard]] bool steering() const {
        return std::any_of(fingers_.begin(), fingers_.end(), [](const Finger& f) { return f.use == Use::wheel; });
    }
    [[nodiscard]] double angle() const { return angle_; }   // the wheel's, in turns, 0 to 1, as it is drawn
    [[nodiscard]] TouchState state() const {
        TouchState s;
        const std::uint32_t keys = pressed();
        s.siren = (keys & bit(TouchKey::siren)) != 0, s.fire = (keys & bit(TouchKey::fire)) != 0, s.coin = (keys & bit(TouchKey::coin)) != 0;
        for (const Finger& f : fingers_)
            if (f.gas) s.gas = std::max(s.gas, static_cast<double>(f.pressure));
        return s;
    }

private:
    enum class Use : std::uint8_t { none, wheel, buttons, alone };   // alone: the coin, the settings: never slid onto
    struct Finger {
        std::uint64_t id;
        Use use;
        TouchKey key;     // alone's
        bool gas;         // it holds the pedal, also once it has slid off it onto a button
        float pressure;
        float x, y;
        std::uint64_t since;   // when it landed
    };
    struct Tap {   // a short one, pressed for a little after its finger has gone
        std::uint64_t until;
        std::uint32_t keys;
    };

    static constexpr std::uint32_t bit(TouchKey k) { return 1u << static_cast<unsigned>(k); }
    [[nodiscard]] bool within(TouchKey k, float x, float y, float slack) const {
        const TouchSpot& s = layout_.at(k);
        return std::fabs(x - s.x) <= s.w + slack * layout_.unit && std::fabs(y - s.y) <= s.h + slack * layout_.unit;
    }
    [[nodiscard]] bool on_wheel_side(float x, float y) const {
        const TouchSpot& w = layout_.wheel;
        if (layout_.wheel_moved) return std::hypot(x - w.x, y - w.y) <= w.w * 1.4f;
        return (x < layout_.middle) != layout_.left_handed;
    }
    // Pressed as far as the thumb is up the pedal: a quarter at its foot, all the way from two thirds up.
    void press_gas(Finger& f) const {
        if (within(TouchKey::gas, f.x, f.y, 3)) f.gas = true;
        if (!f.gas) return;
        const TouchSpot& s = layout_.at(TouchKey::gas);
        f.pressure = std::clamp(0.25f + (s.y + s.h - f.y) / (2 * s.h) * 1.125f, 0.25f, 1.0f);
    }
    // The siren and the gun under a finger; each reaches a little past its edge, so a thumb between them presses both.
    [[nodiscard]] std::uint32_t buttons_under(float x, float y) const {
        std::uint32_t bits = 0;
        if (within(TouchKey::gas, x, y, 0)) return 0;
        for (const TouchKey k : {TouchKey::siren, TouchKey::fire}) {
            const TouchSpot& s = layout_.at(k);
            if (std::hypot(x - s.x, y - s.y) <= s.w + 12 * layout_.unit) bits |= bit(k);
        }
        return bits;
    }
    [[nodiscard]] std::uint32_t held(const Finger& f) const {
        if (f.use == Use::buttons) return buttons_under(f.x, f.y) | (f.gas ? bit(TouchKey::gas) : 0u);
        if (f.use == Use::alone && within(f.key, f.x, f.y, 14)) return bit(f.key);
        return 0;
    }
    // The way the finger went round the wheel's middle, the shorter one. Close to the middle a hair's breadth is
    // half a turn: there it carries nothing.
    void turn_to(const Finger& f, float x, float y) {
        const TouchSpot& w = layout_.wheel;
        const float near_middle = w.w * 0.2f;
        const float ax = f.x - w.x, ay = f.y - w.y, bx = x - w.x, by = y - w.y;
        if (std::hypot(ax, ay) < near_middle || std::hypot(bx, by) < near_middle) return;
        const double turn = std::atan2(static_cast<double>(ax * by - ay * bx), static_cast<double>(ax * bx + ay * by)) / 6.283185307179586;
        turned_ += turn;
        angle_ += turn;
        angle_ -= std::floor(angle_);
    }

    TouchLayout layout_;
    std::vector<Finger> fingers_;
    std::vector<Tap> taps_;
    TouchMode mode_ = TouchMode::automatic;
    Show show_ = Show::none;
    bool touch_device_ = false, controller_ = false, touched_ = false, settings_ = false;
    double turned_ = 0, angle_ = 0;
    std::uint64_t settings_until_ = 0;
};

} // namespace qilin::app
