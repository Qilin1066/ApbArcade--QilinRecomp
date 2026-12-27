// The controls drawn on the screen (touch_controls.hpp) and the menu under a finger (menu_touch.hpp).
#include "touch_controls.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>

#include "menu_touch.hpp"

namespace {

int g_failures = 0;

void check(bool ok, const char* what, int line) {
    if (ok) return;
    std::printf("FAIL line %d: %s\n", line, what);
    ++g_failures;
}
#define CHECK(...) check((__VA_ARGS__), #__VA_ARGS__, __LINE__)

bool close_to(double a, double b) { return std::fabs(a - b) < 0.01; }

using namespace qilin::app;
using Show = TouchControls::Show;

// All of them inside the safe area and none over another, on phones, tablets and small windows, upright and on
// their side, at every size, for either hand.
void layouts() {
    struct Screen {
        float w, h, unit;
    };
    const Screen screens[] = {{360, 640, 1}, {411, 915, 1}, {915, 411, 1}, {1080, 2400, 2.625f}, {2400, 1080, 2.625f}, {1024, 1366, 1}, {1366, 1024, 1}, {320, 480, 1}, {300, 200, 1}};
    for (const Screen& s : screens)
        for (const int size : {50, 100, 150})
            for (const bool left : {false, true}) {
                const TouchArea safe{10, 20, s.w - 20, s.h - 40};
                const TouchLayout l = touch_layout(safe, s.unit, size, left);
                TouchSpot all[touch_keys + 1];
                for (std::size_t k = 0; k < touch_keys; ++k) all[k] = l.spots[k];
                all[touch_keys] = l.wheel;
                for (std::size_t a = 0; a <= touch_keys; ++a) {
                    const TouchSpot& p = all[a];
                    CHECK(p.x - p.w >= safe.x - 0.1f && p.x + p.w <= safe.x + safe.w + 0.1f && p.y - p.h >= safe.y - 0.1f && p.y + p.h <= safe.y + safe.h + 0.1f);
                    for (std::size_t b = a + 1; b <= touch_keys; ++b)
                        CHECK(std::fabs(p.x - all[b].x) >= p.w + all[b].w - 0.1f || std::fabs(p.y - all[b].y) >= p.h + all[b].h - 0.1f);
                }
                CHECK((l.wheel.x < l.middle) != left && (l.at(TouchKey::gas).x > l.middle) != left);
            }
}

void ready(TouchControls& t) {
    t.place(touch_layout({0, 0, 411, 915}, 1, 100, false));
    t.update(TouchMode::always, true, false, 0);
}
void on(TouchControls& t, std::uint64_t id, TouchKey k, std::uint64_t now = 0) { t.down(id, t.layout().at(k).x, t.layout().at(k).y, now); }

void fingers() {
    {   // The wheel: a quarter turn to the right is a quarter, whatever it began at; it goes on and on.
        TouchControls t;
        ready(t);
        const TouchSpot& w = t.layout().wheel;
        t.down(1, w.x, w.y - 60, 0);
        CHECK(t.steering() && t.take_turn() == 0);
        t.move(1, w.x + 60, w.y);
        CHECK(close_to(t.take_turn(), 0.25) && t.take_turn() == 0 && close_to(t.angle(), 0.25));
        double turns = 0;
        for (int k = 1; k <= 48; ++k) {   // three times round
            const double a = 1.5707963 + k * 0.39269908;
            t.move(1, w.x + float(60 * std::sin(a)), w.y - float(60 * std::cos(a)));
            turns += t.take_turn();
        }
        CHECK(close_to(turns, 3));
        t.move(1, w.x + 60, w.y - 60);
        CHECK(t.take_turn() < 0);
        // Let go it stays, and landing elsewhere on it turns nothing.
        t.up(1, true, 10);
        t.down(1, w.x - 60, w.y, 20);
        CHECK(t.take_turn() == 0);
        // Over its middle: nothing.
        t.move(1, w.x + 2, w.y);
        t.move(1, w.x, w.y + 2);
        CHECK(t.take_turn() == 0);
        // A second finger on that side doesn't take it.
        t.down(2, w.x, w.y - 60, 30);
        t.move(2, w.x + 60, w.y);
        CHECK(t.take_turn() == 0);
    }
    {   // The gas: further the higher; held as the thumb slides onto the siren; between the two, both buttons.
        TouchControls t;
        ready(t);
        const TouchSpot &g = t.layout().at(TouchKey::gas), &siren = t.layout().at(TouchKey::siren), &fire = t.layout().at(TouchKey::fire);
        t.down(1, g.x, g.y + g.h, 0);
        CHECK(close_to(t.state().gas, 0.25));
        t.move(1, g.x, g.y - g.h);
        CHECK(t.state().gas == 1 && !t.state().siren);
        t.move(1, siren.x, siren.y);
        CHECK(t.state().gas > 0.25 && t.state().siren && !t.state().fire);
        t.move(1, siren.x, (siren.y + fire.y) / 2);
        CHECK(t.state().siren && t.state().fire);
        t.up(1, true, 1000);
        CHECK(t.state() == TouchState{});
        on(t, 2, TouchKey::fire, 2000);
        CHECK(t.state().fire && t.state().gas == 0);
        t.release();
        CHECK(t.state() == TouchState{});
        t.move(2, fire.x, fire.y);   // still down: nobody's until it lands again
        CHECK(t.state() == TouchState{});
    }
    {   // A tap is held long enough for the game to read; a cancelled one isn't.
        TouchControls t;
        ready(t);
        on(t, 1, TouchKey::coin, 1000);
        t.up(1, true, 1005);
        t.update(TouchMode::always, true, false, 1000 + TouchControls::tap_ms - 1);
        CHECK(t.state().coin);
        t.update(TouchMode::always, true, false, 1000 + TouchControls::tap_ms);
        CHECK(!t.state().coin);
        on(t, 1, TouchKey::coin, 2000);
        t.up(1, false, 2005);
        CHECK(!t.state().coin);
    }
    {   // By themselves: none until a phone is touched, by a touch that presses nothing; gone with a controller.
        TouchControls t;
        t.place(touch_layout({0, 0, 411, 915}, 1, 100, false));
        t.update(TouchMode::automatic, true, false, 0);
        CHECK(t.show() == Show::none);
        on(t, 1, TouchKey::fire);
        CHECK(t.show() == Show::all && t.state() == TouchState{});
        t.up(1, true, 500);
        on(t, 1, TouchKey::fire, 600);
        CHECK(t.state().fire);
        t.update(TouchMode::automatic, true, true, 700);
        CHECK(t.show() == Show::none && t.state() == TouchState{});
        // With one connected, or off: the settings button alone, for a while.
        t.down(2, 200, 400, 1000);
        t.update(TouchMode::off, true, true, 1016);
        CHECK(t.show() == Show::settings_only);
        on(t, 3, TouchKey::fire, 1100);
        CHECK(t.state() == TouchState{});
        on(t, 4, TouchKey::settings, 1200);
        CHECK(!t.take_settings());
        t.up(4, true, 1300);
        CHECK(t.take_settings() && !t.take_settings());
        t.update(TouchMode::off, true, true, 9000);
        CHECK(t.show() == Show::none);
    }
    {   // On a desktop only with "always".
        TouchControls t;
        t.place(touch_layout({0, 0, 1280, 720}, 1, 100, false));
        t.update(TouchMode::automatic, false, false, 0);
        on(t, 1, TouchKey::fire);
        CHECK(t.show() == Show::none);
        t.update(TouchMode::always, false, true, 10);
        CHECK(t.show() == Show::all);
    }
}

// The menu under a finger: taps press, drags up and down scroll and press
// nothing, drags sideways and long presses move sliders.
void menu_touch() {
    using qilin::app::MenuTouch;
    {
        MenuTouch t;
        t.down(1, 100, 100, 10, 1000);
        CHECK(!t.step(1000).pointer);
        t.move(1, 103, 104);
        t.up(1);
        auto s = t.step(1016);
        CHECK(s.pointer && s.button && close_to(s.x, 100) && close_to(s.y, 100));
        s = t.step(1032);
        CHECK(s.pointer && !s.button && close_to(s.x, 100) && close_to(s.y, 100));
        CHECK(t.step(1048).leave);
        s = t.step(1064);
        CHECK(!s.pointer && !s.leave && !s.scrolls);
    }
    {  // Scrolled, and running on after; another touch stops it and presses nothing.
        MenuTouch t;
        t.down(1, 100, 300, 10, 1000);
        std::uint64_t now = 1000;
        float moved = 0;
        for (int k = 1; k <= 10; ++k) {
            t.move(1, 100, 300 - 12.0f * float(k));
            const auto s = t.step(now += 16);
            CHECK(!s.pointer);
            moved += s.scroll;
        }
        CHECK(close_to(moved, -120));
        t.up(1);
        const auto s = t.step(now += 16);
        CHECK(s.scrolls && s.scroll < -3);
        t.down(2, 50, 50, 10, now);
        t.up(2);
        for (int k = 0; k < 4; ++k) {
            const auto after = t.step(now += 16);
            CHECK(!after.pointer && close_to(after.scroll, 0));
        }
        // Left alone, it ends by itself.
        t.down(1, 100, 300, 10, now);
        t.move(1, 100, 200);
        t.step(now += 16);
        t.up(1);
        for (int k = 0; k < 400; ++k) t.step(now += 16);
        CHECK(!t.step(now).scrolls);
    }
    {  // A slider: pressed where the finger landed, then dragged.
        MenuTouch t;
        t.down(1, 100, 100, 10, 1000);
        t.move(1, 130, 105);
        auto s = t.step(1016);
        CHECK(s.pointer && s.button && close_to(s.x, 100));
        s = t.step(1032);
        CHECK(s.button && close_to(s.x, 130));
        t.down(2, 500, 500, 10, 1040);  // a second finger does nothing
        t.move(2, 600, 500);
        CHECK(close_to(t.step(1048).x, 130));
        t.cancel();
        s = t.step(1064);  // taken by the system: let go where nothing is
        CHECK(s.pointer && !s.button && s.x < -1000);
        CHECK(t.step(1080).leave);
    }
    {  // Held still: pressed too.
        MenuTouch t;
        t.down(1, 100, 100, 10, 1000);
        CHECK(!t.step(1000 + MenuTouch::kHoldMs - 1).pointer && t.step(1000 + MenuTouch::kHoldMs).button);
    }
}

// The controls the player moved.
void moved() {
    const TouchArea safe{40, 0, 800, 400};
    const TouchLayout usual = touch_layout(safe, 1, 100, false);
    TouchLayout l = usual;
    move_touch_parts(l, safe, "");
    CHECK(l == usual);
    CHECK(touch_part_at(l, l.at(TouchKey::gas).x, l.at(TouchKey::gas).y) == 1 && touch_part_at(l, l.wheel.x, l.wheel.y) == 0);
    std::string places = touch_places_with("", "Wheel", 0.5f, 0.5f);
    places = touch_places_with(places, "Gas", 0.25f, 0.5f);
    places = touch_places_with(places, "Wheel", 0.7f, 0.5f);   // (moved again: one place each)
    CHECK(places == "Gas=0.2500,0.5000;Wheel=0.7000,0.5000;" && good_touch_places(places) && !good_touch_places("Gas=0.5"));
    move_touch_parts(l, safe, places);
    CHECK(close_to(l.at(TouchKey::gas).x, 40 + 200) && close_to(l.at(TouchKey::gas).y, 200) && l.at(TouchKey::fire) == usual.at(TouchKey::fire));
    CHECK(close_to(l.wheel.x, 40 + 560) && l.wheel_moved && !usual.wheel_moved);
    // The wheel is taken hold of where it is now, and no longer anywhere on the side it was on.
    TouchControls t;
    t.place(l);
    t.update(TouchMode::always, true, false, 1000);
    t.down(1, 60, 390, 1000);
    CHECK(!t.steering());
    t.down(2, l.wheel.x, l.wheel.y - l.wheel.h * 0.8f, 1000);
    t.move(2, l.wheel.x + l.wheel.w * 0.8f, l.wheel.y);
    CHECK(t.steering() && close_to(static_cast<float>(t.take_turn()), 0.25f));
    // None past the edge.
    l = usual;
    move_touch_parts(l, safe, "Coin=0,1;");
    const TouchSpot& coin = l.at(TouchKey::coin);
    CHECK(close_to(coin.x, 40 + coin.w) && close_to(coin.y, 400 - coin.h));
}

}  // namespace

int main() {
    layouts();
    moved();
    fingers();
    menu_touch();
    if (g_failures) std::printf("%d failed\n", g_failures);
    else std::printf("all passed\n");
    return g_failures ? 1 : 0;
}
