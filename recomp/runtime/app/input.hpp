#pragma once
// The cabinet's controls from the player's devices: the keyboard, gamepads,
// wheels, pedals and mice (a spinner is one), with bindings the settings
// menu makes and a settings file keeps.
//
// SDL reads every joystick as raw axes, buttons and hats (a wheel and its
// pedals are often two USB devices, and few are known to SDL's gamepad
// mappings), and gamepads also through SDL's gamepad layer for the defaults.
// A binding names a device by its GUID, so it survives replugging.

#include "controls.hpp"
#include "moza.hpp"
#include "gfx.hpp"
#include "system2_machine.hpp"
#include "touch_controls.hpp"

#include <SDL3/SDL.h>

#include <array>
#include <cstdint>
#include <optional>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace qilin::profile { class Profiler; }
namespace qilin::app {

// A text file of the player's as UTF-8: Notepad's "Unicode" (UTF-16, either order) converted, a UTF-8 mark dropped.
[[nodiscard]] std::string text_as_utf8(std::string text);

// Where a control comes from.
struct Binding {
    enum class Kind { none, key, button, axis, hat };
    Kind kind = Kind::none;
    std::string device;   // the joystick's GUID; empty for the keyboard
    std::string name;     // the device's name when bound, to show
    int index = 0;        // the scancode, or the button, axis or hat number
    int value = 0;        // an axis as a button: +1 or -1; a hat: its SDL_HAT_* direction

    [[nodiscard]] bool empty() const noexcept { return kind == Kind::none; }
    [[nodiscard]] std::string text() const;              // for the settings file
    static Binding parse(std::string_view text);
    [[nodiscard]] std::string describe() const;          // for the menu
};

// Action bindings in menu/save-file order; the first and third both drive
// APB's siren/start, the second drives fire.
enum class Button { one, two, three, coin_left, coin_right, service, count };
inline constexpr std::array<const char*, 6> button_names{"Siren / start", "Fire", "Siren (alternate)",
                                                         "Coin, left slot", "Coin, right slot", "Service coin"};
inline constexpr std::array<const char*, 6> button_keys{"button1", "button2", "button3", "coin_left", "coin_right", "service"};

// The driving controls a binding can add to the built-in keys, stick and
// trigger: a raw joystick (an arcade stick, a button box, a pedal box SDL
// doesn't know as a gamepad) can steer and accelerate with them.
enum class Drive { steer_left, steer_right, gas, count };
inline constexpr std::array<const char*, 3> drive_names{"Steer left", "Steer right", "Gas"};
inline constexpr std::array<const char*, 3> drive_keys{"steer_left", "steer_right", "gas_button"};

enum class Steering { keys_and_pad, wheel, mouse };

// The cabinet's two banks of DIP switches (MAME's DSW0 and DSW1, read
// through the POKEYs' pot inputs). Each setting is a field of one bank:
// its mask and the values it takes, as MAME's apb input ports give them.
struct DipChoice {
    std::uint8_t value;
    const char* name;
};
struct DipSetting {
    int bank;              // 0: DSW0, 1: DSW1
    std::uint8_t mask;
    const char* name;
    std::array<DipChoice, 8> choices;
    int count;
};
inline constexpr std::array<DipSetting, 8> dip_settings{{
    {0, 0x03, "Coinage", {{{0x00, "1 coin 1 credit"}, {0x01, "2 coins 1 credit"}, {0x02, "3 coins 1 credit"}, {0x03, "4 coins 1 credit"}}}, 4},
    {0, 0x0c, "Right coin", {{{0x00, "x1"}, {0x04, "x4"}, {0x08, "x5"}, {0x0c, "x6"}}}, 4},
    {0, 0x10, "Left coin", {{{0x00, "x1"}, {0x10, "x2"}}}, 2},
    {0, 0xe0, "Bonus coins", {{{0x00, "None"}, {0x20, "1 each 1"}, {0x40, "1 each 2"}, {0x60, "1 each 3"}, {0x80, "1 each 4"},
                               {0xa0, "1 each 5"}, {0xc0, "1 each 6 (undocumented)"}, {0xe0, "Free play"}}}, 8},
    {1, 0x01, "Attract lights", {{{0x00, "On"}, {0x01, "Off"}}}, 2},
    {1, 0x06, "Most continues", {{{0x02, "3"}, {0x04, "10"}, {0x00, "25"}, {0x06, "199"}}}, 4},
    {1, 0x38, "Difficulty", {{{0x38, "Easiest (11 demerits)"}, {0x30, "Very easy (10)"}, {0x28, "Easy (9)"}, {0x00, "Medium easy (8)"},
                              {0x20, "Medium hard (7)"}, {0x10, "Hard (6)"}, {0x08, "Very hard (5)"}, {0x18, "Hardest (4)"}}}, 8},
    {1, 0xc0, "Coins needed", {{{0x40, "1 to start, 1 to continue"}, {0x00, "2 to start, 1 to continue"},
                                {0xc0, "3 to start, 1 to continue"}, {0x80, "3 to start, 2 to continue"}}}, 4},
}};

// menu_language's names in the settings file (menu_text.hpp's languages).
inline constexpr std::array<const char*, 5> menu_languages{"english", "german", "french", "spanish", "italian"};

// How the game is shown (the menu's Display tab).
struct DisplaySettings {
    gfx::Scaling scaling = gfx::Scaling::integer;
    bool smooth = true;         // sharp bilinear at scales that aren't whole (with no effect); off: nearest pixel
    gfx::Effect effect = gfx::Effect::none;
    float scanlines = 0.75f;    // the CRT effect's
    float mask = 0.3f;
    bool vsync = true;
    bool match_display = false; // with vsync: the game locked to a display near 60 Hz (or a multiple), not the cabinet's exact 60.1
    bool fullscreen = false;    // borderless, at the display's own mode
    std::string monitor;        // the display's name; empty: the primary display
    std::string gpu;            // the Vulkan device's name; empty: the best one (used at start-up)
    bool performance_overlay = false;  // the frame-time readout (F3), as the other recomps have it
    bool low_latency = true;    // with vsync, locked to the display: at most one frame waiting (off: one more, steadier on a busy PC)
    bool variable_refresh = false;  // a G-Sync/FreeSync display: each frame presented as the game makes it, at its exact 60.1 Hz
    int window_width = 0;       // the window's size when last closed (not full screen), in the display's units;
    int window_height = 0;      // 0: the largest whole multiple of the picture that fits
    std::optional<std::pair<int, int>> window_place{};   // its top left corner then; none: centred on its display
    bool window_maximized = false;
    int menu_size = 100;        // percent: the menu, its notices and the frame times
    int menu_language = 0;      // the menu's own words: 0 the system's language, else 1 + its place in menu_languages
    // The player's own colours, in percent (gfx::PlayerColours), and the aid for eyes that see a colour weakly.
    static constexpr int brightness_least = 50, brightness_most = 150, gamma_least = 50, gamma_most = 200, saturation_most = 200;
    int brightness = 100, contrast = 100, gamma = 100, saturation = 100;
    gfx::ColourAid colour_aid = gfx::ColourAid::off;
    // `original`: the cabinet's own (the aid stays: it is for the player's eyes).
    [[nodiscard]] gfx::PlayerColours colours(bool original = false) const {
        if (original) return {.colour_aid = colour_aid};
        return {static_cast<float>(brightness - 100) / 100.0f, static_cast<float>(contrast) / 100.0f, static_cast<float>(saturation) / 100.0f,
                static_cast<float>(gamma) / 100.0f, colour_aid};
    }
};

// The sound (the menu's Game page).
struct SoundSettings {
    int volume = 100;   // percent of the board's own level
    std::string device; // the playback device by its name; empty: the system's default (followed when it changes)
    int latency_ms = 0; // more sound kept queued than the least that plays (AudioPacer), for a device that crackles
    bool mono = false;  // both sides the same
    bool muted = false; // silent, the volume kept
    bool night = false; // loud moments quieter, quiet ones louder
    int balance = 0;    // -100 (left only) to 100 (right only)
};

struct ControlSettings {
    std::array<Binding, 6> buttons;    // each besides the built-in keys and gamepad buttons
    std::array<Binding, 3> drive;      // steer left, steer right, gas (Drive), besides the built-in ones
    Binding mute;                      // the player's own key or button for the sound (none built in)
    Steering steering = Steering::keys_and_pad;
    Binding wheel_axis;
    controls::WheelSettings wheel;
    bool moza_angle = false;          // physical degrees from the optional Windows MOZA SDK
    std::string moza_sdk;             // empty: MOZA_SDK.dll beside the executable
    Binding pedal_axis;
    controls::PedalSettings pedal;
    double mouse_counts = 0.25;        // dial counts per pixel the mouse (or spinner) moves
    // A gamepad's stick and the arrow keys: dial counts a frame at full, and
    // the stick's response curve (1 straight; higher, finer near the centre).
    // Saved as stick_speed: the old stick_counts (6 at full, straight) was far too
    // quick on a gamepad, so a saved one is left behind.
    double stick_speed = 3;
    double stick_curve = 2;
    int friction = 20;                 // force feedback on the bound wheel, percent; 0 off
};

// A built-in key (Left Ctrl for siren/start, Up for the gas, ...) bound in
// the menu to another control is that control's alone: it no longer also
// does what it does built in. `button` is the control it is built in for
// (-1: the steering or the gas, which no binding has).
[[nodiscard]] bool built_in_key(const ControlSettings& c, int scancode, int button = -1);
// A key (by its scancode, where it sits) as the keyboard's layout names it:
// an AZERTY keyboard's key where a US one has Z is "W". SDL's scancode name
// where the layout has none.
[[nodiscard]] std::string key_label(int scancode);

struct Settings : ControlSettings {
    std::map<std::string, ControlSettings, std::less<>> profiles;
    void remember_controls();
    bool select_profile(const std::string& guid);
    void reset_controls();
    DisplaySettings display;
    SoundSettings sound;
    TouchSettings touch;               // the controls on the screen
    std::string rom_dir;               // where the ROMs were last found (apb with no folder given uses it)
    bool pause_unfocused = true;       // the game pauses while another window is in front (off: it goes on, its controls resting)
    bool pause_asleep = true;          // the menu opens over the paused game after the computer slept
    bool pause_controller_lost = false;   // and when a controller that was playing is disconnected
    std::uint8_t dsw0 = 0x00, dsw1 = 0x00;   // the cabinet's DIP switches (dip_settings); 0: MAME's defaults
    // load found the file there but couldn't read it: save leaves it alone
    // (returns false), so this run's defaults never replace the player's settings.
    bool keep_file = false;
    bool first_start = false;          // load found no file: a new player (the menu's hint shows)
    bool recovered = false;            // the file was damaged: load read the last good start's copy, <file>.last
    // The file's settings this version doesn't read (a newer version's), as name and value:
    // written back after its own, so they aren't lost.
    std::vector<std::pair<std::string, std::string>> other_lines;

    bool load(const std::string& path);
    bool save(const std::string& path) const;
    [[nodiscard]] std::string text() const;   // the file's contents, as save writes them (F9's capture has them too)
    // The lines of the file that aren't the defaults', for the log and a report: no folder and no
    // device's name or GUID in them, only that one is set. "none" when there are none.
    [[nodiscard]] std::string changed_from_defaults(std::string_view between = ", ") const;
};

// Writes the settings' text to their file: not when it holds just that already (a synced folder sent
// it anew each time the menu closed), and one changed by someone else since it was last read or
// written here (edited with the game open) is kept beside it as <file>.edited. Any thread's.
bool save_settings_text(const std::string& path, const std::string& text, std::string* error = nullptr);
// Whether a settings file's bytes are what a cut-short write leaves: nothing, or a run of zeros.
[[nodiscard]] bool damaged_settings(std::string_view text);
// Whether one this program wrote ends early, where the last good start's (`last`) didn't.
[[nodiscard]] bool settings_cut_short(std::string_view text, std::string_view last);
// The file as load just read it, kept as <file>.last: what load falls back on. Once at the start.
void keep_good_settings(const std::string& path);

class Input {
public:
    Input();
    ~Input();
    Input(const Input&) = delete;
    Input& operator=(const Input&) = delete;

    // Every SDL event goes here first (devices coming and going, the mouse, listening).
    void handle(const SDL_Event& e);
    // Once a frame, at vblank: the board's inputs from the devices.
    void apply(sys2::Inputs& in);
    // The controls on the screen, as the fingers have them now (touch_controls.hpp), and how far they turned the
    // wheel since the last call, in turns.
    void set_touch(const TouchState& held, double turned) { touch_ = held, touch_turned_ += turned; }
    // The player's key or button for the sound was pressed in the game since the last call.
    bool take_mute() { return std::exchange(mute_pressed_, false); }
    // Anything held on a controller or the keyboard (an open menu goes on being drawn).
    [[nodiscard]] bool anything_held() const;
    // The settings changed (the menu): rebuilds what depends on them.
    void configure();

    Settings settings;
    profile::Profiler* profiler = nullptr;
    [[nodiscard]] std::string diagnostics() const;
    bool test_switch = false;
    bool playing = true;    // false while the menu is open: the mouse is the menu's then
    void set_playing(bool playing);
    void set_focused(bool focused);
    [[nodiscard]] bool focused() const { return focused_; }

    struct Device {
        SDL_JoystickID id = 0;
        SDL_Joystick* joystick = nullptr;
        SDL_Gamepad* gamepad = nullptr;     // also a gamepad SDL knows
        SDL_Haptic* haptic = nullptr;       // force feedback, if it has it
        int effect = -1;                    // the friction (or damper) effect running on it
        std::string force_status;
        std::string guid, name;
        std::vector<int> axis_min, axis_max;
        SDL_JoystickType type = SDL_JOYSTICK_TYPE_UNKNOWN;
    };
    [[nodiscard]] const std::vector<Device>& devices() const noexcept { return devices_; }
    [[nodiscard]] static const char* type_name(SDL_JoystickType type);
    // Whether a control of this device was used since play last began or went on.
    [[nodiscard]] bool was_playing(SDL_JoystickID id) const;
    // Linux: controllers that are connected and that this account may not read, by name (SDL never
    // mentions them). Looked for again at most every three seconds.
    const std::vector<std::string>& refused_pads();

    // A binding's current reading: an axis -1..1, a button or key 0 or 1.
    [[nodiscard]] double read(const Binding& b) const;
    [[nodiscard]] const std::string& moza_status() const { return moza_.status(); }
    [[nodiscard]] std::optional<double> moza_degrees() const { return moza_degrees_; }
    void retry_moza() { moza_.close(); configure(); }
    void begin_wheel_measurement();
    void end_wheel_measurement() { measuring_wheel_ = false; }
    [[nodiscard]] double measured_wheel_travel() const { return measurement_.travel(); }

    // Listening for the player to show which control they mean.
    enum class Listen { none, button, wheel, pedal };
    void listen(Listen what);
    [[nodiscard]] Listen listening() const noexcept { return listen_; }
    std::optional<Binding> heard();   // once, when it has heard one
    // While listening for a pedal: the axis that has moved most so far, and
    // its released and furthest readings (the menu's Done button takes them).
    [[nodiscard]] const Binding& pedal_candidate() const noexcept { return pedal_candidate_; }
    [[nodiscard]] std::pair<double, double> pedal_range() const noexcept { return {pedal_rest_, pedal_far_}; }
    void stop_listening() { listen_ = Listen::none; }

    // For the menu's meters: the last frame's dial counts and pedal travel.
    int last_counts = 0;
    double last_pedal = 0;

private:
    Device* find(const std::string& guid);
    const Device* find(const std::string& guid) const;
    const Device* find(SDL_JoystickID id) const;
    const Device* axis_device(const Binding& binding) const;
    void add(SDL_JoystickID id);
    void remove(SDL_JoystickID id);
    void start_force(Device& d);
    void reset_motion();
    void baseline();

    std::string active_profile_;
    std::vector<Device> devices_;
    controls::Wheel wheel_;
    controls::Rate stick_;
    MozaAngle moza_;
    std::string moza_path_;
    std::optional<double> moza_degrees_, moza_min_, moza_max_;
    controls::AxisTravel measurement_;
    bool measuring_wheel_ = false;
    bool haptics_ready_ = false;
    bool focused_ = true, requested_playing_ = true;
    bool was_playing_ = true;
    bool resuming_ = false;
    // A gamepad's Back is coin 1 and its Start is siren/start, and Back +
    // Start is the settings menu (as in the other recomps): each counts once
    // it has been held for a few frames without the other, so opening the
    // menu neither drops a coin in nor starts a game; and a Start that closed
    // the menu doesn't count until it's let go.
    int back_frames_ = 0, start_frames_ = 0;
    bool menu_combo_ = false, start_from_menu_ = false, back_from_menu_ = false;
    bool held_from_menu_ = false;   // play resumed: take note of what is held
    unsigned held_mask_ = 0;        // buttons held since play resumed, ignored until released
    unsigned bound_held_ = 0;       // the bound buttons down last frame (an axis's hysteresis), bit per Button
    // Presses since the last frame's look (apply): one let go again before it, within a frame, went
    // unseen, as the look asks what is down now. Only while playing.
    std::vector<int> quick_keys_;
    std::vector<std::pair<SDL_JoystickID, int>> quick_pad_;       // SDL_GamepadButton
    std::vector<std::pair<SDL_JoystickID, int>> quick_buttons_;   // a joystick's raw button
    struct QuickHat { SDL_JoystickID id; int hat, value; };
    std::vector<QuickHat> quick_hats_;
    void clear_quick() { quick_keys_.clear(), quick_pad_.clear(), quick_buttons_.clear(), quick_hats_.clear(); }
    std::vector<SDL_JoystickID> played_;   // was_playing
    void note_played(SDL_JoystickID id);
    std::vector<std::string> refused_;
    [[maybe_unused]] Uint64 refused_at_ = 0;   // (Linux only)
    double mouse_dx_ = 0, mouse_carry_ = 0;
    TouchState touch_;
    double touch_turned_ = 0, touch_carry_ = 0;
    int pedal_ = 0;   // the keys' and trigger's pedal, 0..0x3f, moved 8 a frame

    bool mute_held_ = true, mute_pressed_ = false;   // (held as play began: not pressed)

    Listen listen_ = Listen::none;
    std::optional<Binding> heard_;
    struct Rest {
        SDL_JoystickID id;
        std::string guid, name;
        std::vector<double> axes;
    };
    std::vector<Rest> rest_;   // every axis as it was when listening began
    Binding pedal_candidate_;
    double pedal_rest_ = 0, pedal_far_ = 0;
};

} // namespace qilin::app
