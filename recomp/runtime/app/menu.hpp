#pragma once

#include "menu_shortcut.hpp"
#include "menu_preview_input.hpp"
// The recomp's own settings menu, over the game (F1 or Escape, or a
// controller's Back + Start, as in the other recomps): the controls and the
// display. F11 or Alt+Enter switches full screen whether it's open or not;
// F3 shows frame times. F12 saves a screenshot. F9 captures the next frames shown for a report: the
// pictures as PNG, the log and the settings, in one tar in the data folder's
// captures/ (from Mario Kart: Double Dash!!'s and Ridge Racer 7's, as Toy
// Commander has it).
// Dear ImGui (third_party/imgui, MIT) drawn by its Vulkan backend in the
// renderer's overlay pass, with its SDL3 backend for mouse, keys and pads.
// While it's open the game is paused.

#include "frame_times.hpp"
#include "gfx.hpp"
#include "idle_cursor.hpp"
#include "input.hpp"
#include "menu_touch.hpp"
#include "persistence.hpp"

#include <SDL3/SDL.h>

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

// A phone or tablet: the menu without what only a computer has (a window, screens to choose, F keys).
// Defined by hand too, to draw that menu in a test (menu_layout_test.cpp).
#if (defined(QILIN_IOS) || defined(__ANDROID__)) && !defined(QILIN_MENU_HANDHELD)
#define QILIN_MENU_HANDHELD 1
#endif

struct ImDrawList;
struct ImFont;

namespace qilin::app {

// The connected display with this name, or 0.
[[nodiscard]] SDL_DisplayID display_named(const std::string& name);

// The board's frame rate: 10 MHz / 166,400 cycles a frame.
inline constexpr double game_hz = 10e6 / 166400.0;
// With "match the display" (and vsync): how many times each game frame is
// shown when the game is locked to the window's display (1 at about 60 Hz,
// 2 at 120, up to 4 at 240), or 0 when it isn't (not asked for, or the
// display's rate isn't within 1% of a whole multiple of the game's: the
// game keeps its exact speed). *refresh gets the display's rate (0 unknown).
// 'vsync_allowed' false (--no-vsync): never locked, whatever is saved.
[[nodiscard]] int display_repeats(SDL_Window* window, const DisplaySettings& d, double* refresh = nullptr, bool vsync_allowed = true);
// The same arithmetic for a known refresh rate (tested).
[[nodiscard]] int repeats_for(double refresh_hz);

class Menu {
public:
    // Fails loudly (returns with ok() false) if the renderer has no window.
    Menu(SDL_Window* window, gfx::Renderer& renderer, Input& input, std::string settings_path);
    ~Menu();
    Menu(const Menu&) = delete;
    Menu& operator=(const Menu&) = delete;

    [[nodiscard]] bool ok() const noexcept { return ok_; }
    [[nodiscard]] bool is_open() const noexcept { return open_; }
    void set_open(bool open);
    void toggle() { set_open(!open_); }

    // Every SDL event: the menu's own, and its shortcut keys and buttons.
    void handle(const SDL_Event& e);
    // Before each present: builds the menu (or the start-up hint), if either
    // is showing. 'away': the game is paused because the window isn't the
    // active one; a note in the middle of the picture says so.
    void frame(bool away = false);
    [[nodiscard]] bool quit_requested() const noexcept { return quit_; }
    // Set by apb when locking to the display didn't hold (shown on the Display page).
    std::string speed_note;
    // --no-vsync: vsync is off for this run, whatever the saved setting says.
    bool no_vsync = false;
    // The EEPROM's file, for the Game page's list of earlier high scores
    // (persistence.hpp); empty (a replay): no list.
    std::string eeprom_path;
    // A line shown in the window's corner for a few seconds (a controller coming or going), and in the log.
    void notify(std::string text);

    // The menu opened over the paused game for the player, saying why: the computer slept, a
    // controller went (Settings::pause_asleep, pause_controller_lost). Nothing if it is open.
    void pause_for(std::string why);

    // The window to full screen (borderless, on its display) or back.
    void set_fullscreen(bool fullscreen);

    // F9's capture for a report (captures/capture-<date>-<time>.tar in the
    // data folder: the next frames as PNG, the log so far, the settings and
    // what the program knows of the machine). The source gives the game's
    // last picture as RGBA8, or false when there is none yet; the main loop
    // calls frame_shown() after each new one is shown.
    void set_frame_source(std::function<bool(std::vector<std::uint8_t>& rgba, std::uint32_t& width, std::uint32_t& height)> source) {
        frame_source_ = std::move(source);
    }
    void frame_shown(std::uint64_t presented_ns);
    void pause_frame_times() { last_frame_ns_ = 0, worked_ns_ = 0, worked_frames_ = 0; }
    // How long the game worked on the frame about to be presented: F3 says what holds the frame rate back.
    void frame_work(std::uint64_t ns) { worked_ns_ += ns, ++worked_frames_; }
    // The menu is open and nobody has touched it for a moment: drawn every resting_ms.
    [[nodiscard]] bool resting() const;
    static constexpr std::uint64_t rest_after_ms = 700, resting_ms = 250;

    // The renderer's device was lost (gfx.hpp, Renderer::lost): what the menu has on it let go
    // before another is made, and made again on that one (false: it can't be).
    void let_go();
    [[nodiscard]] bool take_up();

    void finish_pending_capture();
    // Waits for the settings and captures still being written (the files are written on a thread
    // of their own: a key in play, F3 or F11, or F9's capture no longer holds the game's frame for the disk).
    void wait_for_files() { files_.wait(); }

private:
    friend struct MenuLayoutTest;
    qilin::MenuShortcut menu_shortcut_;
    qilin::MenuPreviewInput preview_input_;
    bool original_display_ = false;
    void controls_tab();
    void display_tab();
    void move_to_display(SDL_DisplayID display);
    void steering_section();
    void pedal_section();
    void buttons_section();
    void game_tab();
    // Fingers: the controls drawn on the screen (touch_controls.hpp), and the menu itself (menu_touch.hpp).
    void finger(const SDL_Event& e);
    void place_touch();             // the layout for the window as it is now
    [[nodiscard]] float touch_unit() const;   // a 160th of an inch, in the window's units
    void menu_finger_input();       // the menu's finger to ImGui, before its frame
    void menu_finger_scroll();      // and what it scrolls, in it
    void draw_touch(ImDrawList* to, const TouchLayout& l, bool whole) const;
    void touch_section();
    bool small_button(const char* label) const;
    // The controls on the screen moved by a finger or the mouse, over the paused game.
    [[nodiscard]] TouchArea touch_area() const;
    void draw_arranging();
    void move_part(float x, float y);
    bool arranging_ = false;
    unsigned moving_ = kTouchPartCount;   // the part held, and by which finger (0: the mouse)
    std::uint64_t moving_by_ = 0;
    float grab_x_ = 0, grab_y_ = 0;
    TouchArea arranging_window_;
    std::uint32_t felt_ = 0;              // the presses on the screen the phone's motor has answered
    void live_input();
    bool testing_ = false;                // its part of the Controls page is open: drawn all the time
    bool was_testing_ = false;   // and was when the menu was last drawn: the controller is the test's, and moves nothing here
    bool test_over_ = false;     // B held for a second: ended
    std::uint64_t ending_ms_ = 0;     // since when B is held
    std::uint64_t active_ms_ = 0;         // somebody was last at the open menu
    void toggle_mute();
    // F3: what holds the frame rate back, looked at once a second; null until there is one to tell.
    const char* held_back();
    std::uint64_t worked_ns_ = 0, worked_frames_ = 0, looked_ms_ = 0;
    const char* held_back_ = nullptr;
    // What was last drawn while nothing but the controls was: the same again isn't.
    struct TouchPicture {
        TouchLayout layout;
        TouchControls::Show show = TouchControls::Show::none;
        std::uint32_t pressed = 0;
        double gas = 0, angle = 0;
        bool steering = false;
        int opacity = 0;
        bool operator==(const TouchPicture&) const = default;
    };
    TouchControls touch_;
    ImFont* touch_font_ = nullptr;   // one that is sharp at any size
    TouchPicture touch_drawn_;
    MenuTouch menu_touch_;
    MenuTouch::Step menu_step_;
    unsigned scroll_window_ = 0;     // the ImGui window the finger scrolls (its id; 0: none yet)
#if defined(QILIN_MENU_HANDHELD)
    const bool touch_device_ = true;
#else
    const bool touch_device_ = false;
#endif
    bool touch_last_ = false;        // the player's last input was a finger's, not a controller's
    bool finger_menu_ = false;       // the menu was opened by one: laid out for fingers until it closes
    bool finger_scaled_ = false;     // the style is
    std::uint64_t touch_try_until_ = 0;   // the controls shown over the menu while their settings change
    void save();
    void draw(bool away, bool hint, bool times);
    void draw_frame_times();
    void apply_scale();
    bool start_drawing(const gfx::Overlay& o);   // ImGui's Vulkan backend, on the renderer's device
    [[nodiscard]] bool asked_first(const char* title, const char* question, const char* keep, const char* yes);
    bool take_capture_frame();
    void screenshot();                      // F12: the last picture as a PNG in the data folder's screenshots/
    [[nodiscard]] bool key_bound(int scancode) const;
    [[nodiscard]] std::string details() const;   // for a report: the program, the computer, the settings changed
    void finish_capture(bool exiting = false);
    host::FrameTimes frame_times_;
    std::uint64_t last_frame_ns_ = 0;
    int page_ = 0;                          // the page showing: Controls, Display, Game
    int select_page_ = -1;                  // a page asked for by Page Up/Down or a shoulder button
    bool peek_ = false;                     // "Look at the picture": the menu hidden until any key or button
    bool close_asked_ = false;              // the Close button (acted on after the frame is built)

    SDL_Window* window_;
    IdleCursor idle_cursor_;
    gfx::Renderer& renderer_;
    Input& input_;
    std::string path_;
    bool ok_ = false, open_ = false, quit_ = false, drawing_ = false;
    bool focus_next_ = false;  // focus the settings window at the next draw (each visit's first)
    std::uint64_t hint_until_ = 0;          // SDL ticks (ms): the "F1: settings" hint shows until then
    struct Notice {
        std::string text;
        std::uint64_t until;                // SDL ticks (ms)
    };
    std::vector<Notice> notices_;
    int listening_button_ = -1;             // which cabinet button is waiting for a press
    bool finding_wheel_ = false;            // or the wheel is being looked for
    bool measuring_ = false;                // measuring the wheel's rotation...
    float scale_ = 0.0f;                    // the content scale the style is sized for
    int menu_size_shown_ = 0;               // the size slider while it is held (0: not)
    bool vulkan_backend_ = false;           // ImGui's Vulkan backend is up (not between let_go and take_up)
    bool sdl_backend_ = false;              // ImGui's SDL3 backend is up (shut down even if Vulkan's never was)
    std::vector<persist::EepromCopy> copies_;   // the Game page's list, read when the page first shows
    bool copies_loaded_ = false;
    std::vector<std::string> sound_devices_;   // the playback devices, listed when the Game page first shows
    bool sound_devices_loaded_ = false;
    std::string paused_why_;                // pause_for's, shown until the menu closes
    std::string about_note_;                // what the About section's buttons did
    std::string restore_note_;              // what choosing a copy did
    std::string pending_restore_;           // the copy a request will put back at the next start, if any
    bool pending_restore_checked_ = false;
    // F9: the frames still to take, those taken (PNG), and where the capture
    // went (shown in the hint's place, and in the open menu, until banner_until_).
    std::function<bool(std::vector<std::uint8_t>&, std::uint32_t&, std::uint32_t&)> frame_source_;
    unsigned frames_wanted_ = 0;
    std::vector<std::vector<std::uint8_t>> frames_;
    std::string banner_;
    std::uint64_t banner_until_ = 0;
    std::uint64_t capture_last_frame_ms_ = 0, capture_last_picture_ms_ = 0, frames_shown_ = 0;
    bool capture_stuck_ = false;
    // What the file thread has to say, taken up by the next frame(): a capture's banner, a failed save's notice.
    std::mutex written_mutex_;
    std::vector<std::string> written_notices_;   // (written_mutex_)
    std::string written_banner_;                 // (written_mutex_) empty: none new
    void take_written();
    // Last, so it is gone (its jobs run and joined) before what they report into.
    persist::Worker files_;
};

} // namespace qilin::app
