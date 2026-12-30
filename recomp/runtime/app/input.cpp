#include "input.hpp"
#include "crash.hpp"
#include "path.hpp"
#include "persistence.hpp"
#include "profile.hpp"

#include <cstdio>
#include "linux_pads.hpp"
#include "text.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#if defined(__APPLE__)
#include <cstdlib>
#include <locale.h>
#endif
#include <fstream>
#include <filesystem>
#include <iomanip>
#include <limits>
#include <locale>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#if defined(__linux__) && !defined(__ANDROID__)
#include <cerrno>
#include <unistd.h>
#endif

#include "../../../tools/player-kit/launcher/profile_redaction.hpp"

namespace qilin::app {

namespace {

// APB overrides Paperboy's button pins: bit 7 is unused, bit 3 is
// siren/start, bit 1 is fire. Keep the third slot as a siren alternative
// so existing Space/C, gamepad X and saved bindings still work.
constexpr std::array<std::uint16_t, 3> in0_bits{0x0008, 0x0002, 0x0008};
constexpr std::array<std::uint8_t, 3> in1_bits{0x40, 0x80, 0x20};          // left coin, right coin, service coin on IN1

double axis_of(SDL_Joystick* j, int axis) {
    const Sint16 v = SDL_GetJoystickAxis(j, axis);
    return v < 0 ? v / 32768.0 : v / 32767.0;
}

std::string guid_of(SDL_JoystickID id) {
    char text[64] = {};
    SDL_GUIDToString(SDL_GetJoystickGUIDForID(id), text, sizeof text);
    return text;
}

double number(std::string_view text, double fallback) {
    std::string localized;
    if (const auto comma = text.find(','); comma != std::string_view::npos) {
        localized = text;
        localized[comma] = '.';
        text = localized;
    }
    if (text.starts_with('+')) {
        text.remove_prefix(1);
        if (text.starts_with('-')) return fallback;
    }
    if (text.empty()) return fallback;
#if defined(__APPLE__)
    // Older Apple libc++ provides integer from_chars only.
    if (text.find_first_of(" \t\n\r\f\v") != std::string_view::npos || text.starts_with('+')) return fallback;
    const std::string number_text(text);
    const auto locale = newlocale(LC_NUMERIC_MASK, "C", nullptr);
    if (!locale) return fallback;
    char* end = nullptr;
    const auto value = strtod_l(number_text.c_str(), &end, locale);
    freelocale(locale);
    if (end != number_text.c_str() + number_text.size() || !std::isfinite(value)) return fallback;
    if (value == 0) {
        // A nonzero significand rounding to zero is outside from_chars' range.
        auto significand = text.starts_with('-') ? text.substr(1) : text;
        const bool hex = significand.starts_with("0x") || significand.starts_with("0X");
        if (hex) significand.remove_prefix(2);
        significand = significand.substr(0, significand.find_first_of(hex ? "pP" : "eE"));
        if (significand.find_first_of(hex ? "123456789abcdefABCDEF" : "123456789") != std::string_view::npos)
            return fallback;
    }
    return value;
#else
    const bool negative = text.starts_with('-');
    auto magnitude = negative ? text.substr(1) : text;
    auto format = std::chars_format::general;
    if (magnitude.starts_with("0x") || magnitude.starts_with("0X")) {
        magnitude.remove_prefix(2);
        format = std::chars_format::hex;
        if (magnitude.empty() || magnitude.starts_with('-')) return fallback;
    } else {
        magnitude = text;
    }
    double value = 0;
    const auto result = std::from_chars(magnitude.data(), magnitude.data() + magnitude.size(), value, format);
    if (result.ec != std::errc{} || result.ptr != magnitude.data() + magnitude.size() || !std::isfinite(value)) return fallback;
    return format == std::chars_format::hex && negative ? -value : value;
#endif
}

// Text with a UTF-16 byte-order mark (FF FE little-endian, FE FF big) as
// UTF-8, a lone surrogate as U+FFFD; anything else as it is.
std::string from_utf16(const std::string& text) {
    if (text.size() < 2) return text;
    const auto byte = [&](std::size_t i) { return static_cast<std::uint32_t>(static_cast<unsigned char>(text[i])); };
    const bool little = byte(0) == 0xFF && byte(1) == 0xFE, big = byte(0) == 0xFE && byte(1) == 0xFF;
    if (!little && !big) return text;
    const auto unit = [&](std::size_t i) { return little ? byte(i) | byte(i + 1) << 8 : byte(i) << 8 | byte(i + 1); };
    std::string out;
    for (std::size_t i = 2; i + 1 < text.size(); i += 2) {
        std::uint32_t c = unit(i);
        if (c >= 0xD800 && c <= 0xDBFF && i + 3 < text.size() && unit(i + 2) >= 0xDC00 && unit(i + 2) <= 0xDFFF) {
            c = 0x10000 + ((c - 0xD800) << 10) + (unit(i + 2) - 0xDC00);
            i += 2;
        } else if (c >= 0xD800 && c <= 0xDFFF) {
            c = 0xFFFD;
        }
        if (c < 0x80) {
            out += static_cast<char>(c);
        } else if (c < 0x800) {
            out += static_cast<char>(0xC0 | c >> 6);
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            out += static_cast<char>(0xE0 | c >> 12);
            out += static_cast<char>(0x80 | (c >> 6 & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | c >> 18);
            out += static_cast<char>(0x80 | (c >> 12 & 0x3F));
            out += static_cast<char>(0x80 | (c >> 6 & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        }
    }
    return out;
}

// The settings file's names and words in any case, as a hand edit may
// write them (`VSync = On`): ASCII only, so a path or a device's name, which
// are kept as written, never goes through here.
std::string lower(std::string_view text) {
    std::string out(text);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return out;
}

bool is_guid(std::string_view device) {
    return device.size() == 32 && device.find_first_not_of("0123456789abcdefABCDEF") == std::string_view::npos;
}

std::string normalized_device(std::string_view device) {
    std::string result(device);
    if (is_guid(device))
        for (char& c : result)
            if (c >= 'A' && c <= 'F') c = static_cast<char>(c - 'A' + 'a');
    return result;
}

bool bindable_key(int key) {
    if (key <= SDL_SCANCODE_UNKNOWN || key >= SDL_SCANCODE_COUNT) return false;
    switch (key) {
    case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_F1: case SDL_SCANCODE_F2: case SDL_SCANCODE_F3:
    case SDL_SCANCODE_F9: case SDL_SCANCODE_F11: case SDL_SCANCODE_AC_BACK: return false;   // (Back: menu_escape_key)
    default: return true;
    }
}

}  // namespace

std::string text_as_utf8(std::string text) {
    if (text.starts_with("\xef\xbb\xbf")) return text.erase(0, 3);
    return from_utf16(text);
}

// ---- Bindings ---------------------------------------------------------------

std::string Binding::text() const {
    switch (kind) {
    case Kind::key: return strf("key:%d", index);
    case Kind::button: return strf("button:%s:%d", device.c_str(), index);
    case Kind::axis: return strf("axis:%s:%d:%d", device.c_str(), index, value);
    case Kind::hat: return strf("hat:%s:%d:%d", device.c_str(), index, value);
    default: return "none";
    }
}

Binding Binding::parse(std::string_view text) {
    Binding b;
    std::array<std::string_view, 4> parts;
    std::size_t count = 0;
    for (std::size_t at = 0;;) {
        if (count == parts.size()) return {};
        const auto colon = text.find(':', at);
        parts[count++] = text.substr(at, colon == std::string_view::npos ? std::string_view::npos : colon - at);
        if (colon == std::string_view::npos) break;
        at = colon + 1;
    }
    auto num = [&](std::size_t i) -> std::optional<int> {
        int value = 0;
        const auto part = parts[i];
        if (part.empty()) return std::nullopt;
        const auto result = std::from_chars(part.data(), part.data() + part.size(), value);
        if (result.ec != std::errc{} || result.ptr != part.data() + part.size()) return std::nullopt;
        return value;
    };
    if (parts[0] == "key" && count == 2) {
        const auto index = num(1);
        if (!index || !bindable_key(*index)) return {};
        b.kind = Kind::key;
        b.index = *index;
    } else if (parts[0] == "button" && count == 3) {
        const auto index = num(2);
        if (parts[1].empty() || !index || *index < 0) return {};
        b.kind = Kind::button;
        b.device = normalized_device(parts[1]);
        b.index = *index;
    } else if ((parts[0] == "axis" || parts[0] == "hat") && count == 4) {
        const auto index = num(2), value = num(3);
        if (parts[1].empty() || !index || *index < 0 || !value) return {};
        if (parts[0] == "axis") {
            if (*value < -1 || *value > 1) return {};
        } else if (*value != SDL_HAT_UP && *value != SDL_HAT_DOWN && *value != SDL_HAT_LEFT && *value != SDL_HAT_RIGHT) return {};
        b.kind = parts[0] == "axis" ? Kind::axis : Kind::hat;
        b.device = normalized_device(parts[1]);
        b.index = *index;
        b.value = *value;
    }
    return b;
}

std::string Binding::describe() const {
    const std::string on = name.empty() ? std::string() : " on " + name;
    const auto ordinal = static_cast<long long>(index) + 1;
    switch (kind) {
    case Kind::key: return "Key " + key_label(index);
    case Kind::button: return strf("Button %lld%s", ordinal, on.c_str());
    case Kind::axis:
        return value == 0 ? strf("Axis %lld%s", ordinal, on.c_str()) : strf("Axis %lld %s%s", ordinal, value > 0 ? "+" : "-", on.c_str());
    case Kind::hat: return strf("Hat %lld %s%s", ordinal,
                                value == SDL_HAT_UP ? "up" : value == SDL_HAT_DOWN ? "down" : value == SDL_HAT_LEFT ? "left" : "right", on.c_str());
    default: return "(none)";
    }
}

// ---- Settings ---------------------------------------------------------------

// Each settings file as it was last read or written here, byte for byte (save_settings_text).
static std::mutex seen_mutex;
static std::map<std::string, std::string>& last_seen() {
    static std::map<std::string, std::string> files;
    return files;
}

bool damaged_settings(std::string_view text) {
    if (text.starts_with("\xff\xfe") || text.starts_with("\xfe\xff")) return false;   // (UTF-16, which has zeros)
    return text.find_first_not_of(" \t\r\n") == std::string_view::npos || text.find(std::string_view("\0\0\0\0", 4)) != std::string_view::npos;
}

bool settings_cut_short(std::string_view text, std::string_view last) {
    constexpr std::string_view ending = "\ndsw1 = ";   // (what every version of this file has at its end)
    return text.starts_with("# apb settings, written") && !text.contains(ending) && last.contains(ending);
}

void keep_good_settings(const std::string& path) {
    std::string text, kept;
    {
        const std::lock_guard lock(seen_mutex);
        if (const auto at = last_seen().find(path); at != last_seen().end()) text = at->second;
    }
    if (damaged_settings(text)) return;
    if (std::ifstream in(qilin::native_path(path + ".last"), std::ios::binary); in) kept.assign(std::istreambuf_iterator<char>(in), {});
    if (kept != text) (void)persist::replace(path + ".last", text);
}

// The ruined file beside the settings: <name>.damaged, .damaged.1 and on. None that is there is written over (a second one
// took the first one's place, with what could still be read in it), and the same one isn't kept twice.
static void keep_damaged(const std::string& path, const std::string& text) {
    for (int n = 0; n < 1000; ++n) {
        const std::string aside = path + ".damaged" + (n ? "." + std::to_string(n) : std::string());
        std::error_code ec;
        if (std::filesystem::symlink_status(qilin::native_path(aside), ec).type() == std::filesystem::file_type::not_found) {
            (void)persist::replace(aside, text);
            return;
        }
        std::string there;
        if (std::ifstream in(qilin::native_path(aside), std::ios::binary); in) there.assign(std::istreambuf_iterator<char>(in), {});
        if (there == text) return;
    }
}

bool Settings::load(const std::string& path) {
    keep_file = first_start = false;
    const auto native = qilin::native_path(path);
    // A file that is there but can't be read (another user's, held open by a
    // sync client, a cloud placeholder not downloaded) is never replaced by
    // this run's defaults: that would lose every setting in it (save refuses).
    const auto there = [&] {
        std::error_code ec;
        return std::filesystem::symlink_status(native, ec).type() != std::filesystem::file_type::not_found;
    };
    // Some standard libraries read a directory as EOF. Check the type before opening it.
    std::error_code ec;
    if (!std::filesystem::is_regular_file(native, ec)) {
        keep_file = there();
        first_start = !keep_file;
        return false;
    }
    std::ifstream in(native, std::ios::binary);
    if (!in) {
        keep_file = there();
        return false;
    }
    std::string text;
    std::array<char, 4096> buffer;
    while (in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()))) text.append(buffer.data(), buffer.size());
    if (in.bad() || !in.eof()) {
        keep_file = true;
        return false;
    }
    text.append(buffer.data(), static_cast<std::size_t>(in.gcount()));
    {
        const std::lock_guard lock(seen_mutex);
        last_seen()[path] = text;
    }
    // Damaged (the power went as it was written, a disk that lost it: nothing, or zeros), every
    // setting was at its default, the controls and the ROM folder too: the file as the last good
    // start found it instead, the damaged one kept beside it. (After The Simpsons: Road Rage's.)
    recovered = false;
    {
        std::string last;
        if (std::ifstream good(qilin::native_path(path + ".last"), std::ios::binary); good) last.assign(std::istreambuf_iterator<char>(good), {});
        if (!damaged_settings(last) && (damaged_settings(text) || settings_cut_short(text, last))) {
            if (!text.empty()) keep_damaged(path, text);
            text = std::move(last);
            recovered = true;
        }
    }
    // An editor's byte-order mark; a file saved as UTF-16 (Notepad's
    // "Unicode"), read as the UTF-8 it stands for; old Mac line ends (CR
    // alone) as lines, where they were one line with only its first setting.
    text = text_as_utf8(std::move(text));
    for (std::size_t at = 0; (at = text.find('\r', at)) != std::string::npos; ++at)
        if (at + 1 >= text.size() || text[at + 1] != '\n') text[at] = '\n';
    std::istringstream lines(text);
    std::map<std::string, std::string, std::less<>> kv;
    for (std::string line; std::getline(lines, line);) {
        if (line.empty() || line[0] == '#') continue;
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        auto trim = [](std::string s) {
            s.erase(0, s.find_first_not_of(" \t\r"));
            s.erase(s.find_last_not_of(" \t\r") + 1);
            return s;
        };
        auto key = lower(trim(line.substr(0, eq)));
        if (key.starts_with("profile.") && key.size() > 41 && key[40] == '.')
            key.replace(8, 32, normalized_device(std::string_view(key).substr(8, 32)));
        kv[std::move(key)] = trim(line.substr(eq + 1));
    }
    std::string prefix;
    std::set<std::string, std::less<>> asked;   // every name this version reads
    auto get = [&](std::string_view key) -> std::string_view {
        auto name = prefix + std::string(key);
        const auto it = kv.find(name);
        asked.insert(std::move(name));
        return it == kv.end() ? std::string_view() : std::string_view(it->second);
    };
    auto num = [&](std::string_view key, double fallback) { return get(key).empty() ? fallback : number(get(key), fallback); };
    // On or off: 1 or 0 as written, or a word a hand edit may use instead.
    auto flag = [&](std::string_view key, bool fallback) {
        const std::string word = lower(get(key));
        if (word == "true" || word == "yes" || word == "on") return true;
        if (word == "false" || word == "no" || word == "off") return false;
        return num(key, fallback ? 1 : 0) != 0;
    };
    auto word = [&](std::string_view key) { return lower(get(key)); };
    auto binding = [&](std::string_view key) {
        Binding b = Binding::parse(get(key));
        b.name = std::string(get(std::string(key) + "_name"));
        return b;
    };
    auto controls = [&](ControlSettings& c) {
        for (std::size_t i = 0; i < c.buttons.size(); ++i) c.buttons[i] = binding(button_keys[i]);
        for (std::size_t i = 0; i < c.drive.size(); ++i) c.drive[i] = binding(drive_keys[i]);
        c.mute = binding("mute_sound");
        const auto steer = word("steering");
        c.steering = steer == "wheel" ? Steering::wheel : steer == "mouse" ? Steering::mouse : Steering::keys_and_pad;
        c.wheel_axis = binding("wheel_axis");
        if (c.wheel_axis.kind != Binding::Kind::axis || c.wheel_axis.value != 0) c.wheel_axis = {};
        c.wheel.rotation = std::clamp(num("wheel_rotation", c.wheel.rotation), 90.0, 10000.0);
        c.wheel.counts_per_turn = std::clamp(num("wheel_counts_per_turn", c.wheel.counts_per_turn), 8.0, 2048.0);
        c.wheel.invert = flag("wheel_invert", false);
        c.moza_angle = flag("moza_angle", false);
        // A wheel set up for limited rotation by an older version (it wrote wheel_edge, and
        // wheel_wrap = 1 only for a wrapping axis): a G920 or the like, no longer supported. Its
        // axis read as a wrapping one would steer wrongly, so steering goes back to the keys and
        // gamepad, and its lock-to-lock angle isn't kept as a wrapping axis's.
        if (!get("wheel_edge").empty() && !flag("wheel_wrap", false) && !c.moza_angle) {
            if (c.steering == Steering::wheel) c.steering = Steering::keys_and_pad;
            c.wheel.rotation = controls::WheelSettings{}.rotation;
        }
        c.moza_sdk = std::string(get("moza_sdk"));
        c.pedal_axis = binding("pedal_axis");
        if (c.pedal_axis.kind != Binding::Kind::axis || c.pedal_axis.value != 0) c.pedal_axis = {};
        c.pedal.released = std::clamp(num("pedal_released", c.pedal.released), -1.0, 1.0);
        c.pedal.floored = std::clamp(num("pedal_floored", c.pedal.floored), -1.0, 1.0);
        c.pedal.deadzone = std::clamp(num("pedal_deadzone", c.pedal.deadzone), 0.0, 0.3);
        c.mouse_counts = std::clamp(num("mouse_counts", c.mouse_counts), 0.01, 8.0);
        c.stick_speed = std::clamp(num("stick_speed", c.stick_speed), 0.5, 16.0);
        c.stick_curve = std::clamp(num("stick_curve", c.stick_curve), 1.0, 4.0);
        c.friction = static_cast<int>(std::clamp(num("friction", c.friction), 0.0, 100.0));
    };
    controls(*this);
    const auto scaling = word("scaling");
    display.scaling = scaling == "fit" ? gfx::Scaling::fit : scaling == "stretch" ? gfx::Scaling::stretch : gfx::Scaling::integer;
    display.smooth = flag("smooth", true);
    const auto effect = word("effect");
    display.effect = effect == "pixel_art" ? gfx::Effect::pixel_art : effect == "crt" ? gfx::Effect::crt : gfx::Effect::none;
    display.scanlines = static_cast<float>(std::clamp(num("crt_scanlines", display.scanlines), 0.0, 1.0));
    display.mask = static_cast<float>(std::clamp(num("crt_mask", display.mask), 0.0, 1.0));
    const auto percent = [&](std::string_view key, int least, int most) { return static_cast<int>(std::clamp(num(key, 100), double(least), double(most))); };
    display.brightness = percent("brightness", DisplaySettings::brightness_least, DisplaySettings::brightness_most);
    display.contrast = percent("contrast", DisplaySettings::brightness_least, DisplaySettings::brightness_most);
    display.gamma = percent("gamma", DisplaySettings::gamma_least, DisplaySettings::gamma_most);
    display.saturation = percent("saturation", 0, DisplaySettings::saturation_most);
    const auto aid = word("colour_aid");
    display.colour_aid = aid == "red" ? gfx::ColourAid::red : aid == "green" ? gfx::ColourAid::green : aid == "blue" ? gfx::ColourAid::blue : gfx::ColourAid::off;
    display.vsync = flag("vsync", true);
    display.low_latency = flag("low_latency", true);
    display.match_display = flag("match_display", false);
    display.variable_refresh = flag("variable_refresh", false);
    display.fullscreen = flag("fullscreen", false);
    display.monitor = std::string(get("monitor"));
    display.gpu = std::string(get("gpu"));
    display.performance_overlay = flag("performance_overlay", false);
    display.window_width = static_cast<int>(std::clamp(num("window_width", 0), 0.0, 16384.0));
    display.window_height = static_cast<int>(std::clamp(num("window_height", 0), 0.0, 16384.0));
    if (display.window_width == 0 || display.window_height == 0) display.window_width = display.window_height = 0;
    display.window_maximized = flag("window_maximized", false);
    display.menu_size = static_cast<int>(std::clamp(num("menu_size", 100), 75.0, 200.0));
    display.menu_language = 0;   // ("system", or a language it doesn't have)
    for (std::size_t i = 0; i < menu_languages.size(); ++i)
        if (get("menu_language") == menu_languages[i]) display.menu_language = static_cast<int>(i) + 1;
    display.window_place.reset();
    // (Both or none, and within what a desktop of many displays has: anything else is "centred".)
    if (const double x = num("window_x", 1e9), y = num("window_y", 1e9); std::abs(x) <= 65536 && std::abs(y) <= 65536)
        display.window_place = {static_cast<int>(x), static_cast<int>(y)};
    sound.volume = static_cast<int>(std::clamp(num("volume", 100), 0.0, 100.0));
    sound.device = std::string(get("sound_device"));
    sound.latency_ms = static_cast<int>(std::clamp(num("sound_latency", 0), 0.0, 200.0));
    sound.mono = flag("mono", false);
    sound.muted = flag("muted", false);
    sound.night = flag("night_mode", false);
    sound.balance = static_cast<int>(std::clamp(num("balance", 0), -100.0, 100.0));
    rom_dir = std::string(get("rom_dir"));
    const auto shown = word("touch_controls");
    touch.mode = shown == "always" ? TouchMode::always : shown == "off" ? TouchMode::off : TouchMode::automatic;
    touch.size = static_cast<int>(std::clamp(num("touch_size", 100), double(TouchSettings::size_least), double(TouchSettings::size_most)));
    touch.opacity = static_cast<int>(std::clamp(num("touch_opacity", 60), double(TouchSettings::opacity_least), 100.0));
    touch.wheel = static_cast<int>(std::clamp(num("touch_wheel", 100), double(TouchSettings::wheel_least), double(TouchSettings::wheel_most)));
    touch.left_handed = flag("touch_left_handed", false);
    touch.places = std::string(get("touch_places"));
    if (!good_touch_places(touch.places)) touch.places.clear();
    touch.feel = flag("touch_feel", false);
    pause_unfocused = flag("pause_unfocused", true);
    pause_asleep = flag("pause_asleep", true);
    pause_controller_lost = flag("pause_controller_lost", false);
    // The DIP switches as the bank's byte (0x2c, or 44); anything else is MAME's default, 0.
    const auto bank = [&](std::string_view key) {
        const double v = num(key, 0);
        return static_cast<std::uint8_t>(v >= 0 && v <= 255 && v == std::floor(v) ? v : 0);
    };
    dsw0 = bank("dsw0");
    dsw1 = bank("dsw1");
    profiles.clear();
    for (const auto& [key, value] : kv) {
        (void)value;
        if (key.starts_with("profile.") && key.size() > 41 && key[40] == '.') {
            const std::string guid = key.substr(8, 32);
            if (is_guid(guid)) profiles.try_emplace(guid);
        }
    }
    for (auto& [guid, profile] : profiles) {
        prefix = "profile." + guid + ".";
        controls(profile);
    }
    std::erase_if(profiles, [](const auto& item) {
        return item.second.steering != Steering::wheel || item.second.wheel_axis.device != item.first;
    });
    // What this version doesn't read (a newer version's settings, a hand edit's note) is kept
    // and written back by save: going back a version, or forward again, lost it. Not the
    // names older versions wrote and this one leaves behind, nor any wheel's profile.
    other_lines.clear();
    for (const auto& [key, value] : kv)
        if (!asked.contains(key) && !key.starts_with("profile.") && key != "stick_counts" && key != "wheel_edge_rate")
            other_lines.emplace_back(key, value);
    return true;
}

namespace {
void write_controls(std::ostream& destination, const ControlSettings& c, const std::string& prefix) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(9);
    auto binding = [&](std::string_view key, const Binding& b) {
        out << key << " = " << b.text() << '\n';
        if (!b.name.empty()) out << key << "_name = " << b.name << '\n';
    };
    for (std::size_t i = 0; i < c.buttons.size(); ++i) binding(button_keys[i], c.buttons[i]);
    for (std::size_t i = 0; i < c.drive.size(); ++i) binding(drive_keys[i], c.drive[i]);
    binding("mute_sound", c.mute);
    out << "steering = " << (c.steering == Steering::wheel ? "wheel" : c.steering == Steering::mouse ? "mouse" : "keys") << '\n';
    binding("wheel_axis", c.wheel_axis);
    out << "wheel_rotation = " << c.wheel.rotation << "\nwheel_counts_per_turn = " << c.wheel.counts_per_turn
        << "\nwheel_invert = " << c.wheel.invert << '\n';
    out << "moza_angle = " << (c.moza_angle ? 1 : 0) << "\nmoza_sdk = " << c.moza_sdk << '\n';
    binding("pedal_axis", c.pedal_axis);
    out << "pedal_released = " << c.pedal.released << "\npedal_floored = " << c.pedal.floored
        << "\npedal_deadzone = " << c.pedal.deadzone << "\nmouse_counts = " << c.mouse_counts
        << "\nstick_speed = " << c.stick_speed << "\nstick_curve = " << c.stick_curve << "\nfriction = " << c.friction << '\n';
    std::istringstream lines(out.str());
    for (std::string line; std::getline(lines, line);) destination << prefix << line << '\n';
}
}
void Settings::reset_controls() {
    profiles.erase(wheel_axis.device);
    ControlSettings defaults;
    defaults.moza_sdk = std::move(moza_sdk);
    static_cast<ControlSettings&>(*this) = std::move(defaults);
    touch = {};
}

void Settings::remember_controls() {
    if (steering == Steering::wheel && is_guid(wheel_axis.device))
        profiles[wheel_axis.device] = static_cast<const ControlSettings&>(*this);
}
bool Settings::select_profile(const std::string& guid) {
    const auto it = profiles.find(guid);
    if (it == profiles.end()) return false;
    static_cast<ControlSettings&>(*this) = it->second;
    return true;
}
std::string key_label(int scancode) {
    if (scancode <= SDL_SCANCODE_UNKNOWN || scancode >= SDL_SCANCODE_COUNT) return strf("scancode %d", scancode);
    const auto sc = static_cast<SDL_Scancode>(scancode);
    if (const char* name = SDL_GetKeyName(SDL_GetKeyFromScancode(sc, SDL_KMOD_NONE, false)); name && *name) return name;
    const char* fallback = SDL_GetScancodeName(sc);
    return fallback && *fallback ? std::string(fallback) : strf("scancode %d", scancode);
}
bool built_in_key(const ControlSettings& c, int scancode, int button) {
    for (std::size_t i = 0; i < c.buttons.size(); ++i)
        if (static_cast<int>(i) != button && c.buttons[i].kind == Binding::Kind::key && c.buttons[i].index == scancode) return false;
    // A key bound to steer or accelerate is that control's alone too (Z bound to steer left no longer sounds the siren).
    for (const Binding& b : c.drive)
        if (b.kind == Binding::Kind::key && b.index == scancode) return false;
    return !(c.mute.kind == Binding::Kind::key && c.mute.index == scancode);
}

bool Settings::save(const std::string& path) const {
    if (keep_file) return false;   // (load: a file there that couldn't be read is left as it is)
    return save_settings_text(path, text());
}

bool save_settings_text(const std::string& path, const std::string& text, std::string* error) {
    const std::lock_guard lock(seen_mutex);   // (saves in turn too)
    auto& seen = last_seen();
    std::string there;
    if (std::ifstream in(qilin::native_path(path), std::ios::binary); in) {
        there.assign(std::istreambuf_iterator<char>(in), {});
        if (in.bad()) there.clear();
    }
    if (!there.empty()) {
        if (there == text) {
            seen[path] = text;
            return true;
        }
        if (const auto at = seen.find(path); at != seen.end() && at->second != there && persist::replace(path + ".edited", there))
            app::log("apb: %s was changed while the game ran; that copy is kept as %s.edited", path.c_str(), path.c_str());
    }
    if (!persist::replace(path, text, error)) return false;
    seen[path] = text;
    return true;
}

std::string Settings::changed_from_defaults(std::string_view between) const {
    const auto lines = [](const Settings& s) {
        std::istringstream in(s.text());
        std::vector<std::pair<std::string, std::string>> out;
        for (std::string line; std::getline(in, line);)
            if (const auto eq = line.find(" = "); eq != std::string::npos && line[0] != '#') out.emplace_back(line.substr(0, eq), line.substr(eq + 3));
        return out;
    };
    Settings mine = *this;
    mine.profiles.clear();      // (the wheel in use is in the lines before them)
    mine.other_lines.clear();
    std::map<std::string, std::string, std::less<>> usual;
    for (auto& [key, value] : lines(Settings{})) usual.emplace(std::move(key), std::move(value));
    std::string changed;
    for (const auto& [key, value] : lines(mine)) {
        if (key.starts_with("profile.") || key.ends_with("_name") || key == "window_x" || key == "window_y") continue;
        const auto it = usual.find(key);
        if (it != usual.end() ? it->second == value : value.empty()) continue;
        // (Names of the player's own things: which kind of binding, and that the rest are set.)
        const bool named = key == "sound_device" || key == "rom_dir" || key == "moza_sdk" || key == "monitor";
        const auto colon = value.find(':');
        const bool device = value.starts_with("button:") || value.starts_with("axis:") || value.starts_with("hat:");
        changed += (changed.empty() ? "" : std::string(between)) + key + " = " + (named ? "(set)" : device ? value.substr(0, colon) : value);
    }
    return changed.empty() ? "none" : changed;
}

std::string Settings::text() const {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(9);
    out << "# apb settings, written by the game's settings menu (F1).\n";
    write_controls(out, *this, "");
    const char* scaling = display.scaling == gfx::Scaling::fit ? "fit" : display.scaling == gfx::Scaling::stretch ? "stretch" : "integer";
    out << strf("scaling = %s\nsmooth = %d\nvsync = %d\nmatch_display = %d\nfullscreen = %d\n", scaling, display.smooth ? 1 : 0,
                display.vsync ? 1 : 0, display.match_display ? 1 : 0, display.fullscreen ? 1 : 0);
    const char* effect = display.effect == gfx::Effect::pixel_art ? "pixel_art" : display.effect == gfx::Effect::crt ? "crt" : "none";
    out << "effect = " << effect << "\ncrt_scanlines = " << display.scanlines << "\ncrt_mask = " << display.mask << '\n';
    const char* aid = display.colour_aid == gfx::ColourAid::red ? "red" : display.colour_aid == gfx::ColourAid::green ? "green"
                      : display.colour_aid == gfx::ColourAid::blue ? "blue" : "off";
    out << strf("brightness = %d\ncontrast = %d\ngamma = %d\nsaturation = %d\ncolour_aid = %s\n", display.brightness, display.contrast,
                display.gamma, display.saturation, aid);
    out << "monitor = " << display.monitor << "\ngpu = " << display.gpu << '\n';
    out << strf("low_latency = %d\nvariable_refresh = %d\n", display.low_latency ? 1 : 0, display.variable_refresh ? 1 : 0);
    out << "performance_overlay = " << (display.performance_overlay ? 1 : 0) << '\n';
    if (display.window_width > 0 && display.window_height > 0)
        out << "window_width = " << display.window_width << "\nwindow_height = " << display.window_height << '\n';
    if (display.window_place) out << "window_x = " << display.window_place->first << "\nwindow_y = " << display.window_place->second << '\n';
    if (display.window_maximized) out << "window_maximized = 1\n";
    out << "menu_size = " << display.menu_size << '\n';
    out << "menu_language = "
        << (display.menu_language >= 1 && display.menu_language <= static_cast<int>(menu_languages.size())
                ? menu_languages[static_cast<std::size_t>(display.menu_language - 1)] : "system") << '\n';
    out << "volume = " << sound.volume << "\nsound_device = " << sound.device << "\nsound_latency = " << sound.latency_ms
        << "\nmono = " << (sound.mono ? 1 : 0) << '\n';
    out << strf("muted = %d\nnight_mode = %d\nbalance = %d\n", sound.muted ? 1 : 0, sound.night ? 1 : 0, sound.balance);
    out << "rom_dir = " << rom_dir << '\n';
    out << "touch_controls = " << (touch.mode == TouchMode::always ? "always" : touch.mode == TouchMode::off ? "off" : "auto") << '\n';
    out << strf("touch_size = %d\ntouch_opacity = %d\ntouch_wheel = %d\ntouch_left_handed = %d\n", touch.size, touch.opacity, touch.wheel,
                touch.left_handed ? 1 : 0);
    out << "touch_places = " << touch.places << "\ntouch_feel = " << (touch.feel ? 1 : 0) << '\n';
    out << "pause_unfocused = " << (pause_unfocused ? 1 : 0) << '\n';
    out << strf("pause_asleep = %d\npause_controller_lost = %d\n", pause_asleep ? 1 : 0, pause_controller_lost ? 1 : 0);
    out << strf("dsw0 = 0x%02x\ndsw1 = 0x%02x\n", static_cast<unsigned>(dsw0), static_cast<unsigned>(dsw1));
    auto saved_profiles = profiles;
    if (steering == Steering::wheel && is_guid(wheel_axis.device))
        saved_profiles[wheel_axis.device] = static_cast<const ControlSettings&>(*this);
    for (const auto& [guid, profile] : saved_profiles) write_controls(out, profile, "profile." + guid + ".");
    if (!other_lines.empty()) {
        out << "# Not read by this version, kept as they were:\n";
        for (const auto& [key, value] : other_lines) out << key << " = " << value << '\n';
    }
    return out.str();
}

// ---- Devices ----------------------------------------------------------------

Input::Input() {
    // SDL_INIT_GAMEPAD does not initialise force feedback. A wheel can
    // steer without haptics, so a haptic driver failure is non-fatal.
    haptics_ready_ = SDL_InitSubSystem(SDL_INIT_HAPTIC);
    int count = 0;
    if (SDL_JoystickID* ids = SDL_GetJoysticks(&count)) {
        for (int i = 0; i < count; ++i) add(ids[i]);
        SDL_free(ids);
    }
}

Input::~Input() {
    for (auto& d : devices_) {
        if (d.haptic) {
            SDL_StopHapticEffects(d.haptic);
            SDL_CloseHaptic(d.haptic);
        }
        if (d.gamepad) SDL_CloseGamepad(d.gamepad);
        if (d.joystick) SDL_CloseJoystick(d.joystick);
    }
    if (haptics_ready_) SDL_QuitSubSystem(SDL_INIT_HAPTIC);
}

const char* Input::type_name(SDL_JoystickType type) {
    switch (type) {
    case SDL_JOYSTICK_TYPE_GAMEPAD: return "gamepad";
    case SDL_JOYSTICK_TYPE_WHEEL: return "wheel";
    case SDL_JOYSTICK_TYPE_ARCADE_STICK: return "arcade stick";
    case SDL_JOYSTICK_TYPE_FLIGHT_STICK: return "flight stick";
    case SDL_JOYSTICK_TYPE_DANCE_PAD: return "dance pad";
    case SDL_JOYSTICK_TYPE_GUITAR: return "guitar";
    case SDL_JOYSTICK_TYPE_DRUM_KIT: return "drum kit";
    case SDL_JOYSTICK_TYPE_ARCADE_PAD: return "arcade pad";
    case SDL_JOYSTICK_TYPE_THROTTLE: return "throttle or pedals";
    default: return "controller";
    }
}

Input::Device* Input::find(const std::string& guid) {
    for (auto& d : devices_)
        if (d.guid == guid) return &d;
    return nullptr;
}
const Input::Device* Input::find(const std::string& guid) const {
    for (const auto& d : devices_)
        if (d.guid == guid) return &d;
    return nullptr;
}

const Input::Device* Input::find(SDL_JoystickID id) const {
    for (const auto& d : devices_)
        if (d.id == id) return &d;
    return nullptr;
}

const Input::Device* Input::axis_device(const Binding& binding) const {
    if (binding.kind != Binding::Kind::axis || binding.index < 0) return nullptr;
    const Device* device = find(binding.device);
    return device && static_cast<std::size_t>(binding.index) < device->axis_min.size() ? device : nullptr;
}

void Input::add(SDL_JoystickID id) {
    if (std::ranges::any_of(devices_, [&](const Device& d) { return d.id == id; })) return;
    Device d;
    d.id = id;
    d.joystick = SDL_OpenJoystick(id);
    if (!d.joystick) {
        const char* name = SDL_GetJoystickNameForID(id);
        app::log("apb: couldn't open the controller %s: %s", name ? name : "(no name)", SDL_GetError());
        return;
    }
    if (SDL_IsGamepad(id)) d.gamepad = SDL_OpenGamepad(id);
    d.guid = guid_of(id);
    const char* name = SDL_GetJoystickName(d.joystick);
    d.name = name ? name : "controller";
    d.type = SDL_GetJoystickType(d.joystick);
    const int axes = SDL_GetNumJoystickAxes(d.joystick);
    for (int axis = 0; axis < axes; ++axis) {
        const int value = SDL_GetJoystickAxis(d.joystick, axis);
        d.axis_min.push_back(value); d.axis_max.push_back(value);
    }
    std::printf("apb: controller connected: %s (%s%s)\n", d.name.c_str(), type_name(d.type),
                d.gamepad ? "; buttons and sticks as a gamepad" : "; raw axes and buttons only");
    std::fflush(stdout);
    devices_.push_back(std::move(d));
    if (find(settings.wheel_axis.device) == &devices_.back()) reset_motion();
    if (!active_profile_.empty() && !find(settings.wheel_axis.device) && settings.profiles.contains(devices_.back().guid)) configure();
    else start_force(devices_.back());
}

void Input::remove(SDL_JoystickID id) {
    const auto it = std::ranges::find_if(devices_, [&](const Device& d) { return d.id == id; });
    if (it == devices_.end()) return;
    const bool wheel_removed = &*it == find(settings.wheel_axis.device);
    if (it->haptic) {
        SDL_StopHapticEffects(it->haptic);
        SDL_CloseHaptic(it->haptic);
    }
    if (it->gamepad) SDL_CloseGamepad(it->gamepad);
    SDL_CloseJoystick(it->joystick);
    std::printf("apb: controller disconnected: %s\n", it->name.c_str());
    std::fflush(stdout);
    devices_.erase(it);
    if (wheel_removed) {
        if (!find(settings.wheel_axis.device)) configure();
        else {
            reset_motion();
            for (auto& d : devices_) start_force(d);
        }
    }
}

// The wheel the steering is bound to gets the cabinet's feel: no centring
// spring (APB's wheel spins freely) and, if set, some friction (or damping,
// where the wheel has no friction effect), so it doesn't spin on its own.
void Input::start_force(Device& d) {
    const bool bound = settings.steering == Steering::wheel &&
                      (settings.moza_angle ? find(settings.wheel_axis.device) : axis_device(settings.wheel_axis)) == &d;
    if (!bound || !playing) {
        if (d.haptic) {
            SDL_StopHapticEffects(d.haptic);
            SDL_CloseHaptic(d.haptic);
            d.haptic = nullptr;
            d.effect = -1;
        }
        if (!bound) d.force_status.clear();
        return;
    }
    if (!haptics_ready_) { d.force_status = "Force feedback unavailable: SDL haptics could not start"; return; }
    if (!d.haptic) d.haptic = SDL_OpenHapticFromJoystick(d.joystick);
    if (!d.haptic) { d.force_status = std::string("Force feedback unavailable: ") + SDL_GetError(); return; }
    const Uint32 features = SDL_GetHapticFeatures(d.haptic);
    const bool no_centre = !(features & SDL_HAPTIC_AUTOCENTER) || SDL_SetHapticAutocenter(d.haptic, 0);
    if (features & SDL_HAPTIC_GAIN) SDL_SetHapticGain(d.haptic, 100);
    const Uint16 type = (features & SDL_HAPTIC_FRICTION) ? SDL_HAPTIC_FRICTION : (features & SDL_HAPTIC_DAMPER) ? SDL_HAPTIC_DAMPER : 0;
    if (d.effect >= 0) {
        SDL_DestroyHapticEffect(d.haptic, d.effect);
        d.effect = -1;
    }
    if (!type || settings.friction <= 0) {
        d.force_status = settings.friction <= 0 ? "Game friction is off" : "This driver offers neither friction nor damping";
        if (!no_centre) d.force_status += "; could not turn off driver centring";
        return;
    }
    SDL_HapticEffect effect{};
    effect.condition.type = type;
    effect.condition.direction.type = SDL_HAPTIC_CARTESIAN;
    effect.condition.direction.dir[0] = 1;
    effect.condition.length = SDL_HAPTIC_INFINITY;
    const auto level = static_cast<Uint16>(0xffff * settings.friction / 100);
    const auto coeff = static_cast<Sint16>(0x7fff * settings.friction / 100);
    for (int i = 0; i < 3; ++i) {
        effect.condition.right_sat[i] = effect.condition.left_sat[i] = level;
        effect.condition.right_coeff[i] = effect.condition.left_coeff[i] = coeff;
    }
    d.effect = SDL_CreateHapticEffect(d.haptic, &effect);
    if (d.effect >= 0 && SDL_RunHapticEffect(d.haptic, d.effect, 1)) {
        d.force_status = type == SDL_HAPTIC_FRICTION ? "Friction active" : "Damping active (driver has no friction effect)";
    } else {
        d.force_status = std::string("Force effect could not start: ") + SDL_GetError();
    }
    if (!no_centre) d.force_status += "; could not turn off driver centring";
}

void Input::configure() {
    // The wheel in use until now keeps every change made to its setup
    // (buttons, pedal, mouse) before another one's is restored.
    if (active_profile_ == settings.wheel_axis.device) settings.remember_controls();
    // Known wheel selected in the menu, or a different known wheel connected
    // while the selected one is absent: restore that wheel's whole setup.
    std::string selected = settings.wheel_axis.device;
    if (settings.steering == Steering::wheel && !find(selected))
        for (const auto& d : devices_) if (settings.profiles.contains(d.guid)) { selected = d.guid; break; }
    if (settings.steering == Steering::wheel && selected != active_profile_ && settings.profiles.contains(selected)) settings.select_profile(selected);
    active_profile_ = settings.wheel_axis.device;
    settings.remember_controls();
    wheel_.configure(settings.wheel);
    stick_.counts_at_full = settings.stick_speed;
    stick_.curve = settings.stick_curve;
    const bool want_moza = settings.steering == Steering::wheel && settings.moza_angle;
    const char* base = SDL_GetBasePath();
    const std::string path = settings.moza_sdk.empty() ? std::string(base ? base : "") + "MOZA_SDK.dll" : settings.moza_sdk;
    if (want_moza && (path != moza_path_ || !moza_.is_open())) {
        moza_.open(path);
        moza_path_ = path;
    } else if (!want_moza) {
        moza_.close();
        moza_path_.clear();
    }
    reset_motion();
    for (auto& d : devices_) start_force(d);
}

void Input::reset_motion() {
    wheel_.reset();
    stick_.reset();
    mouse_dx_ = mouse_carry_ = 0;
    pedal_ = 0;
    moza_degrees_.reset();
    if (settings.steering == Steering::wheel && !settings.moza_angle)
        if (const Device* d = axis_device(settings.wheel_axis)) wheel_.observe(axis_of(d->joystick, settings.wheel_axis.index));
}

bool Input::was_playing(SDL_JoystickID id) const { return std::ranges::find(played_, id) != played_.end(); }
void Input::note_played(SDL_JoystickID id) {
    if (playing && !was_playing(id)) played_.push_back(id);
}

const std::vector<std::string>& Input::refused_pads() {
#if defined(__linux__) && !defined(__ANDROID__)
    const Uint64 now = SDL_GetTicks();
    if (refused_at_ && now - refused_at_ < 3000) return refused_;
    refused_at_ = std::max<Uint64>(now, 1);
    refused_.clear();
    std::ifstream in("/proc/bus/input/devices");
    std::stringstream list;
    list << in.rdbuf();
    for (const ListedPad& pad : listed_pads(list.str()))
        if (access(("/dev/input/" + pad.event).c_str(), R_OK) != 0 && errno == EACCES && std::ranges::find(refused_, pad.name) == refused_.end())
            refused_.push_back(pad.name);
    // (One SDL reads another way, through its hidraw device, is there all the same.)
    if (!devices_.empty()) refused_.clear();
#endif
    return refused_;
}

void Input::set_playing(bool value) {
    requested_playing_ = value;
    const bool effective = value && focused_;
    if (effective == was_playing_) return;
    resuming_ = effective && !was_playing_;
    playing = effective;
    was_playing_ = effective;
    clear_quick();   // (a press in the menu or another window isn't the game's)
    mute_held_ = true;
    mute_pressed_ = false;
    if (effective) played_.clear();
    reset_motion();
    for (auto& d : devices_) start_force(d);
}
void Input::set_focused(bool value) {
    focused_ = value;
    set_playing(requested_playing_);
}

void Input::begin_wheel_measurement() {
    measurement_.reset();
    if (const Device* d = axis_device(settings.wheel_axis)) measurement_.observe(axis_of(d->joystick, settings.wheel_axis.index));
    measuring_wheel_ = true;
}

// ---- Reading ----------------------------------------------------------------

double Input::read(const Binding& b) const {
    switch (b.kind) {
    case Binding::Kind::key: {
        int count = 0;
        const bool* keys = SDL_GetKeyboardState(&count);
        return (keys && b.index >= 0 && b.index < count && keys[b.index]) || std::ranges::find(quick_keys_, b.index) != quick_keys_.end() ? 1 : 0;
    }
    // A button or hat on any controller of the binding's kind: two identical controllers share
    // one GUID, and the second one's press went unread (find gives the first).
    case Binding::Kind::button:
        for (const Device& d : devices_)
            if (d.guid == b.device && b.index >= 0 && b.index < SDL_GetNumJoystickButtons(d.joystick) &&
                (SDL_GetJoystickButton(d.joystick, b.index) ||
                 std::ranges::find(quick_buttons_, std::pair{d.id, b.index}) != quick_buttons_.end()))
                return 1;
        return 0;
    case Binding::Kind::axis:
        if (const Device* d = axis_device(b)) {
            const double v = axis_of(d->joystick, b.index);
            return b.value == 0 ? v : std::max(0.0, v * b.value);
        }
        return 0;
    case Binding::Kind::hat:
        for (const Device& d : devices_)
            if (d.guid == b.device && b.index >= 0 && b.index < SDL_GetNumJoystickHats(d.joystick) &&
                ((SDL_GetJoystickHat(d.joystick, b.index) & b.value) || std::ranges::any_of(quick_hats_, [&](const QuickHat& q) {
                    return q.id == d.id && q.hat == b.index && (q.value & b.value) != 0;
                })))
                return 1;
        return 0;
    default: return 0;
    }
}

bool Input::anything_held() const {
    int count = 0;
    const bool* const keys = SDL_GetKeyboardState(&count);
    if (keys && std::any_of(keys, keys + count, [](bool down) { return down; })) return true;
    return std::ranges::any_of(devices_, [](const Device& d) {
        for (int b = 0; b < SDL_GetNumJoystickButtons(d.joystick); ++b)
            if (SDL_GetJoystickButton(d.joystick, b)) return true;
        for (int h = 0; h < SDL_GetNumJoystickHats(d.joystick); ++h)
            if (SDL_GetJoystickHat(d.joystick, h) != SDL_HAT_CENTERED) return true;
        return d.gamepad && (std::abs(int(SDL_GetGamepadAxis(d.gamepad, SDL_GAMEPAD_AXIS_LEFTX))) > 8000 ||
                             std::abs(int(SDL_GetGamepadAxis(d.gamepad, SDL_GAMEPAD_AXIS_LEFTY))) > 8000);
    });
}

void Input::handle(const SDL_Event& e) {
    switch (e.type) {
    case SDL_EVENT_WINDOW_FOCUS_LOST:
    case SDL_EVENT_WINDOW_MINIMIZED: set_focused(false); break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED: set_focused(true); break;
    case SDL_EVENT_JOYSTICK_ADDED: add(e.jdevice.which); break;
    case SDL_EVENT_JOYSTICK_REMOVED: remove(e.jdevice.which); break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        if (playing) quick_pad_.emplace_back(e.gbutton.which, e.gbutton.button);
        break;
    case SDL_EVENT_JOYSTICK_AXIS_MOTION:
        if (e.jaxis.value > 16384 || e.jaxis.value < -16384) note_played(e.jaxis.which);
        for (auto& d : devices_) if (d.id == e.jaxis.which && e.jaxis.axis < d.axis_min.size()) {
            d.axis_min[e.jaxis.axis] = std::min(d.axis_min[e.jaxis.axis], static_cast<int>(e.jaxis.value));
            d.axis_max[e.jaxis.axis] = std::max(d.axis_max[e.jaxis.axis], static_cast<int>(e.jaxis.value));
        }
        if (settings.steering == Steering::wheel && e.jaxis.axis == settings.wheel_axis.index) {
            const Device* d = axis_device(settings.wheel_axis);
            if (d && d->id == e.jaxis.which) {
                const double axis = e.jaxis.value < 0 ? e.jaxis.value / 32768.0 : e.jaxis.value / 32767.0;
                if (playing && !resuming_ && !settings.moza_angle) wheel_.observe(axis);
                if (measuring_wheel_) measurement_.observe(axis);
            }
        }
        break;
    case SDL_EVENT_MOUSE_MOTION:
        // (A finger is SDL's mouse too: it has the wheel on the screen.)
        if (playing && e.motion.which != SDL_TOUCH_MOUSEID && std::isfinite(e.motion.xrel)) mouse_dx_ += e.motion.xrel;
        break;
    case SDL_EVENT_KEY_DOWN:
        if (playing && !e.key.repeat) quick_keys_.push_back(static_cast<int>(e.key.scancode));
        // Escape, F1, F2, F3, F9 and F11 are the program's (the menu, the test
        // switch, frame times, a capture for a report, full screen), never a cabinet button.
        if (listen_ == Listen::button && !e.key.repeat && bindable_key(e.key.scancode)) {
            heard_ = Binding{Binding::Kind::key, {}, {}, static_cast<int>(e.key.scancode), 0};
            listen_ = Listen::none;
        }
        break;
    case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
        note_played(e.jbutton.which);
        if (playing) quick_buttons_.emplace_back(e.jbutton.which, e.jbutton.button);
        if (const Device* d = find(e.jbutton.which); listen_ == Listen::button && d &&
            e.jbutton.button < SDL_GetNumJoystickButtons(d->joystick)) {
            heard_ = Binding{Binding::Kind::button, d->guid, d->name, e.jbutton.button, 0};
            listen_ = Listen::none;
        }
        break;
    case SDL_EVENT_JOYSTICK_HAT_MOTION:
        if (e.jhat.value != SDL_HAT_CENTERED) note_played(e.jhat.which);
        if (playing && e.jhat.value != SDL_HAT_CENTERED) quick_hats_.push_back({e.jhat.which, e.jhat.hat, e.jhat.value});
        if (const Device* d = find(e.jhat.which); listen_ == Listen::button && d && e.jhat.hat < SDL_GetNumJoystickHats(d->joystick) &&
            (e.jhat.value == SDL_HAT_UP || e.jhat.value == SDL_HAT_DOWN || e.jhat.value == SDL_HAT_LEFT || e.jhat.value == SDL_HAT_RIGHT)) {
            heard_ = Binding{Binding::Kind::hat, d->guid, d->name, e.jhat.hat, e.jhat.value};
            listen_ = Listen::none;
        }
        break;
    default: break;
    }
}

// Every axis as it is now, so listening hears what moves from here.
void Input::baseline() {
    rest_.clear();
    for (const auto& d : devices_) {
        Rest r{d.id, d.guid, d.name, {}};
        for (std::size_t a = 0; a < d.axis_min.size(); ++a) r.axes.push_back(axis_of(d.joystick, static_cast<int>(a)));
        rest_.push_back(std::move(r));
    }
}

void Input::listen(Listen what) {
    listen_ = what;
    heard_.reset();
    pedal_candidate_ = {};
    pedal_rest_ = pedal_far_ = 0.0;
    baseline();
}

std::optional<Binding> Input::heard() {
    auto h = heard_;
    heard_.reset();
    return h;
}

void Input::apply(sys2::Inputs& in) {
    profile::Scope measured(playing ? profiler : nullptr, profile::Stage::input);
    if (playing != was_playing_) set_playing(playing);
    if (resuming_) {
        reset_motion();
        resuming_ = false;
        start_from_menu_ = true;   // cleared below unless a Start is still down
        back_from_menu_ = true;
        held_from_menu_ = true;    // the buttons too (A or Space on Close, say): each ignored until let go
    }
    if (measuring_wheel_)
        if (const Device* d = axis_device(settings.wheel_axis)) measurement_.observe(axis_of(d->joystick, settings.wheel_axis.index));
    // Listening: the axis that has moved furthest from where it was.
    if (listen_ == Listen::wheel || listen_ == Listen::pedal || listen_ == Listen::button) {
        double best = 0;
        Binding found;
        double rest_value = 0, now_value = 0;
        for (const auto& r : rest_) {
            const Device* d = find(r.id);
            if (!d) continue;
            for (std::size_t a = 0; a < r.axes.size(); ++a) {
                const double now = axis_of(d->joystick, static_cast<int>(a));
                const double moved = std::abs(now - r.axes[a]);
                if (moved > best) {
                    best = moved;
                    found = Binding{Binding::Kind::axis, r.guid, r.name, static_cast<int>(a), 0};
                    rest_value = r.axes[a];
                    now_value = now;
                }
            }
        }
        if (listen_ == Listen::wheel && best > 0.12) {
            heard_ = found;
            listen_ = Listen::none;
        } else if (listen_ == Listen::button && best > 0.6) {
            // An axis pressed like a button (a trigger, a pedal): that way round.
            found.value = now_value > rest_value ? 1 : -1;
            heard_ = found;
            listen_ = Listen::none;
        } else if (listen_ == Listen::pedal && best > std::max(0.3, std::abs(pedal_far_ - pedal_rest_))) {
            // Keep the greatest excursion of the entire calibration.
            pedal_candidate_ = found;
            pedal_rest_ = rest_value;
            pedal_far_ = now_value;
        }
    }

    const bool* key = SDL_GetKeyboardState(nullptr);
    // A built-in key, unless the menu has bound it to another control (built_in_key).
    auto key_down = [&](SDL_Scancode k, int button = -1) {
        return (key[k] || std::ranges::find(quick_keys_, static_cast<int>(k)) != quick_keys_.end()) && built_in_key(settings, k, button);
    };
    // The gamepad defaults. Buttons (A/B/X, Start, Back, the d-pad) come
    // from every device SDL knows as a gamepad, a wheel's own buttons too.
    // The stick and the trigger don't come from a device bound as the wheel
    // or the pedal: SDL knows some wheels as gamepads (their wheel as the
    // left stick, their pedals as triggers), and that would steer twice, or
    // hold the gas down where the mapping has a pedal the wrong way round.
    // (A real gamepad with one trigger bound as the pedal keeps its stick.)
    const Device* wheel_device = settings.steering != Steering::wheel ? nullptr :
        settings.moza_angle ? find(settings.wheel_axis.device) : axis_device(settings.wheel_axis);
    const Device* pedal_device = axis_device(settings.pedal_axis);
    auto is_wheel = [&](const Device& d) { return wheel_device == &d; };
    auto is_pedal = [&](const Device& d) { return pedal_device == &d; };
    auto stick_from = [&](const Device& d) {
        return d.gamepad && !is_wheel(d) && (!is_pedal(d) || d.type == SDL_JOYSTICK_TYPE_GAMEPAD);
    };
    auto trigger_from = [&](const Device& d) { return d.gamepad && !is_wheel(d) && !is_pedal(d); };
    auto pad = [&](SDL_GamepadButton b) {
        return std::ranges::any_of(devices_, [&](const Device& d) {
            return d.gamepad && (SDL_GetGamepadButton(d.gamepad, b) ||
                                 std::ranges::find(quick_pad_, std::pair{d.id, static_cast<int>(b)}) != quick_pad_.end());
        });
    };
    // The bound buttons, each read every frame: an axis bound as one (a trigger, a pedal) presses
    // past half its travel and lets go only below a third of it, so one resting near half
    // travel doesn't chatter (a burst of shots, coins or starts).
    unsigned bound_now = 0;
    for (int i = 0; i < static_cast<int>(Button::count); ++i) {
        const unsigned bit = 1u << i;
        const Binding& binding = settings.buttons[static_cast<std::size_t>(i)];
        if (playing && binding.kind != Binding::Kind::none && read(binding) > ((bound_held_ & bit) ? 0.35 : 0.5)) bound_now |= bit;
    }
    bound_held_ = bound_now;
    const bool mute = !playing || (settings.mute.kind != Binding::Kind::none && read(settings.mute) > (mute_held_ ? 0.35 : 0.5));
    if (playing && mute && !mute_held_) mute_pressed_ = true;
    mute_held_ = mute;
    auto bound = [&](Button b) { return (bound_now & (1u << static_cast<int>(b))) != 0; };
    const bool live = playing;   // while the menu is open, the cabinet's controls rest
    const bool reading = live || focused_;   // the menu's meters: read while it's open, not while another window has the controls

    // A pad without triggers (a single Joy-Con held sideways, a SNES-style pad) has the gas on its right shoulder
    // button, and one without Back the coin on its left one, unless the player has set these controls: the button may
    // be another's by now. (A wheel's paddles are its shoulder buttons: no gas on them.)
    auto shoulder_for = [&](SDL_GamepadButton shoulder, const auto& lacks) {
        return std::ranges::any_of(devices_, [&](const Device& d) {
            return d.gamepad && lacks(d) && (SDL_GetGamepadButton(d.gamepad, shoulder) ||
                                 std::ranges::find(quick_pad_, std::pair{d.id, static_cast<int>(shoulder)}) != quick_pad_.end());
        });
    };
    const bool own_gas = !settings.drive[static_cast<std::size_t>(Drive::gas)].empty();
    const bool own_coin = !settings.buttons[static_cast<std::size_t>(Button::coin_left)].empty();
    const bool shoulder_gas = !own_gas && shoulder_for(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, [&](const Device& d) { return trigger_from(d) && d.type != SDL_JOYSTICK_TYPE_WHEEL && !SDL_GamepadHasAxis(d.gamepad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER); });
    const bool shoulder_coin = !own_coin && shoulder_for(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, [](const Device& d) { return d.type != SDL_JOYSTICK_TYPE_WHEEL && !SDL_GamepadHasButton(d.gamepad, SDL_GAMEPAD_BUTTON_BACK); });

    // Back (coin 1) and Start (siren/start), which together are the menu's.
    const bool back = pad(SDL_GAMEPAD_BUTTON_BACK), start = pad(SDL_GAMEPAD_BUTTON_START);
    if (back && start && std::ranges::any_of(devices_, [](const Device& d) {
        return d.gamepad && SDL_GetGamepadButton(d.gamepad, SDL_GAMEPAD_BUTTON_BACK) && SDL_GetGamepadButton(d.gamepad, SDL_GAMEPAD_BUTTON_START);
    })) menu_combo_ = true;
    else if (!back && !start) menu_combo_ = false;
    if (!start) start_from_menu_ = false;
    if (!back) back_from_menu_ = false;
    back_frames_ = back ? std::min(back_frames_ + 1, 1000) : 0;
    start_frames_ = start ? std::min(start_frames_ + 1, 1000) : 0;
    // 3 frames: 50 ms, shorter than any press, longer than two thumbs landing apart.
    const bool back_coin = back_frames_ >= 3 && !menu_combo_ && !back_from_menu_;
    const bool start_press = start_frames_ >= 3 && !menu_combo_ && !start_from_menu_;

    // IN0, active low: siren/start, fire and the self-test switch.
    unsigned in0 = 0xffff;
    const bool b1_raw = key_down(SDL_SCANCODE_LCTRL, 0) || key_down(SDL_SCANCODE_Z, 0) || pad(SDL_GAMEPAD_BUTTON_SOUTH) || bound(Button::one) || touch_.siren;
    const bool b2 = key_down(SDL_SCANCODE_LALT, 1) || key_down(SDL_SCANCODE_X, 1) || pad(SDL_GAMEPAD_BUTTON_EAST) || bound(Button::two) || touch_.fire;
    const bool b3 = key_down(SDL_SCANCODE_SPACE, 2) || key_down(SDL_SCANCODE_C, 2) || pad(SDL_GAMEPAD_BUTTON_WEST) || bound(Button::three);
    const bool c1 = key_down(SDL_SCANCODE_5, 3) || bound(Button::coin_left) || touch_.coin || shoulder_coin;
    const bool c2 = key_down(SDL_SCANCODE_6, 4) || bound(Button::coin_right);
    const bool c3 = key_down(SDL_SCANCODE_9, 5) || bound(Button::service);
    // Held when play resumed: ignored until released (bit per control).
    const unsigned held = (b1_raw ? 1u : 0u) | (b2 ? 2u : 0u) | (b3 ? 4u : 0u) | (c1 ? 8u : 0u) | (c2 ? 16u : 0u) | (c3 ? 32u : 0u);
    if (held_from_menu_) {
        held_mask_ = held;
        held_from_menu_ = false;
    }
    held_mask_ &= held;
    const unsigned down = held & ~held_mask_;
    const bool b1 = (down & 1u) || start_press;
    if (live && b1) in0 &= ~unsigned(in0_bits[0]);
    if (live && (down & 2u)) in0 &= ~unsigned(in0_bits[1]);
    if (live && (down & 4u)) in0 &= ~unsigned(in0_bits[2]);
    if (test_switch) in0 &= ~0x8000u;
    in.in0 = static_cast<std::uint16_t>(in0);
    // IN1, active low: the coins and the service coin (the low bits are the board's own).
    unsigned in1 = 0xf0;
    if (live && ((down & 8u) || back_coin)) in1 &= ~unsigned(in1_bits[0]);
    if (live && (down & 16u)) in1 &= ~unsigned(in1_bits[1]);
    if (live && (down & 32u)) in1 &= ~unsigned(in1_bits[2]);
    in.in1 = static_cast<std::uint8_t>(in1);

    // The gas pedal, ADC1. A bound pedal axis gives its travel; otherwise the
    // Up key, a d-pad's up and gamepad triggers move a pedal 8 steps a frame,
    // as a foot would.
    double travel = 0;
    if (pedal_device) travel = controls::pedal_travel(axis_of(pedal_device->joystick, settings.pedal_axis.index), settings.pedal);
    int target = key_down(SDL_SCANCODE_UP) || pad(SDL_GAMEPAD_BUTTON_DPAD_UP) || shoulder_gas ? 0x3f : 0;
    // A bound gas control: an axis gives its travel as it is, a key or button floors the pedal as Up does.
    if (const Binding& gas = settings.drive[static_cast<std::size_t>(Drive::gas)]; playing && !gas.empty()) {
        const double v = read(gas);
        if (gas.kind == Binding::Kind::axis) travel = std::max(travel, std::clamp(v, 0.0, 1.0));
        else if (v > 0.5) target = 0x3f;
    }
    for (const auto& d : devices_)
        if (trigger_from(d)) target = std::max(target, SDL_GetGamepadAxis(d.gamepad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) * 0x3f / 32767);
    target = std::max(target, static_cast<int>(std::lround(touch_.gas * 0x3f)));
    pedal_ = target > pedal_ ? std::min(target, pedal_ + 8) : std::max(target, pedal_ - 8);
    travel = std::max(travel, pedal_ / 63.0);
    last_pedal = reading ? travel : 0;   // the menu's meter shows it while the game rests
    if (!live) travel = 0;
    in.adc[1] = controls::pedal_adc(travel);

    // The steering wheel: a free-spinning dial on LETA0, counts a frame.
    // The arrow keys and a d-pad ask for 60% of the full speed; else the stick pushed furthest.
    // Bound steering: keys, buttons and hats as the arrow keys; an axis (a stick's half, say) as a stick.
    bool bound_left = false, bound_right = false;
    double bound_axis = 0;
    for (const Drive side : {Drive::steer_left, Drive::steer_right}) {
        const Binding& b = settings.drive[static_cast<std::size_t>(side)];
        if (!playing || b.empty()) continue;
        const double v = read(b);
        const double sign = side == Drive::steer_right ? 1.0 : -1.0;
        if (b.kind == Binding::Kind::axis) bound_axis += sign * std::clamp(v, 0.0, 1.0);
        else if (v > 0.5) (side == Drive::steer_right ? bound_right : bound_left) = true;
    }
    const double keys = (key_down(SDL_SCANCODE_RIGHT) || pad(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || bound_right ? 0.6 : 0) -
                        (key_down(SDL_SCANCODE_LEFT) || pad(SDL_GAMEPAD_BUTTON_DPAD_LEFT) || bound_left ? 0.6 : 0);
    double stick = std::clamp(bound_axis, -1.0, 1.0);
    for (const auto& d : devices_)
        if (stick_from(d)) {
            const double x = SDL_GetGamepadAxis(d.gamepad, SDL_GAMEPAD_AXIS_LEFTX) / 32767.0;
            if (std::abs(x) > std::abs(stick)) stick = x;
        }
    int64_t counts = keys != 0 ? stick_.update_linear(keys) : stick_.update(stick);
    if (settings.steering == Steering::wheel) {
        if (settings.moza_angle) {
            moza_degrees_ = moza_.read();
            if (moza_degrees_) {
                moza_min_ = moza_min_ ? std::min(*moza_min_, *moza_degrees_) : *moza_degrees_;
                moza_max_ = moza_max_ ? std::max(*moza_max_, *moza_degrees_) : *moza_degrees_;
            }
            if (moza_degrees_ && reading) counts += wheel_.update_degrees(*moza_degrees_);   // in the menu too, for its reading
            else wheel_.reset();
        } else if (!settings.wheel_axis.empty()) {
            if (wheel_device && reading)   // in the menu too, for its reading (resuming rebases it)
                counts += wheel_.update(axis_of(wheel_device->joystick, settings.wheel_axis.index));
            else wheel_.reset();   // unplugged or away: a fresh baseline when it's back
        }
    }
    if (settings.steering == Steering::mouse) {
        if (std::isfinite(settings.mouse_counts) && settings.mouse_counts > 0)
            mouse_carry_ += mouse_dx_ * settings.mouse_counts;
        counts += controls::dial_counts(mouse_carry_);
    }
    // The wheel on the screen: a turn of it is a turn of the cabinet's (160 counts), times the player's own measure.
    if (touch_turned_ != 0) {
        touch_carry_ += touch_turned_ * controls::WheelSettings{}.counts_per_turn * settings.touch.wheel / 100.0;
        counts += controls::dial_counts(touch_carry_);
    }
    touch_turned_ = 0;
    mouse_dx_ = 0;
    last_counts = reading ? static_cast<int>(std::clamp<int64_t>(counts, std::numeric_limits<int>::min(),
                                                                 std::numeric_limits<int>::max())) : 0;
    if (!live) {   // the cabinet's controls rest; resuming rebases the wheel (reset_motion)
        counts = 0;
        stick_.reset();
        mouse_carry_ = touch_carry_ = 0;
        pedal_ = 0;
    }
    in.leta[0] = static_cast<std::uint8_t>(in.leta[0] + controls::dial_step(counts));
    clear_quick();   // (each shown to the game once)
    // The cabinet's DIP switches, as the Game page sets them (read by the game through the POKEYs).
    in.dsw0 = settings.dsw0;
    in.dsw1 = settings.dsw1;
}

std::string Input::diagnostics() const {
    std::ostringstream out;
    out << "APB controller diagnostics " << QILIN_APP_VERSION << "\nPlatform: " << SDL_GetPlatform()
        << "\nSDL version: " << SDL_GetVersion() << "\nFocused: " << focused_ << "  Playing: " << playing
        << "\nSteering source: " << (settings.moza_angle ? "MOZA physical angle" : settings.steering == Steering::wheel ? "SDL wheel axis" : settings.steering == Steering::mouse ? "mouse/spinner" : "keys/gamepad")
        << "\nWheel binding: " << settings.wheel_axis.describe()
        << "\nDegrees per wrapping axis cycle: " << settings.wheel.rotation
        << "\nEncoder counts per turn: " << settings.wheel.counts_per_turn
        << "\nInvert: " << settings.wheel.invert << "  Friction percent: " << settings.friction
        << "\nPedal binding: " << settings.pedal_axis.describe()
        << "\nPedal calibration released/floored/deadzone: " << settings.pedal.released << " / " << settings.pedal.floored << " / " << settings.pedal.deadzone
        << "\nSteer left / steer right / gas bindings: " << settings.drive[0].describe() << " / " << settings.drive[1].describe()
        << " / " << settings.drive[2].describe()
        << "\nMOZA status: " << moza_.status() << "\n";
    if (moza_degrees_) out << "Last physical angle: " << *moza_degrees_ << " degrees\n";
    if (moza_min_ && moza_max_) out << "Observed SDK angle min/max: " << *moza_min_ << " / " << *moza_max_ << " degrees\n";
    out << "Supported MOZA SDK ABI: 1.0.1.8 Windows x64\n";
    out << "Turn each wheel through its intended range and fully press/release pedals before exporting.\n"
        << "A wheel must turn freely: an SDL axis that stops at an endpoint is a steering lock or a clipped axis, which can't drive APB's wheel.\n";
    for (const auto& d : devices_) {
        const char* serial = SDL_GetJoystickSerial(d.joystick);
        const char* path = SDL_GetJoystickPath(d.joystick);
        out << "\nDevice: " << d.name << "\nGUID: " << d.guid << "\nType: " << type_name(d.type)
            << "\nVendor/product: " << SDL_GetJoystickVendor(d.joystick) << " / " << SDL_GetJoystickProduct(d.joystick)
            << "\nSerial: " << (serial ? serial : "unavailable") << "\nPath: " << (path ? path : "unavailable")
            << "\nButtons/hats: " << SDL_GetNumJoystickButtons(d.joystick) << " / " << SDL_GetNumJoystickHats(d.joystick)
            << "\nForce status: " << (d.force_status.empty() ? "not active on this device" : d.force_status) << "\n";
        for (std::size_t axis = 0; axis < d.axis_min.size(); ++axis)
            out << "Axis " << axis << ": current=" << SDL_GetJoystickAxis(d.joystick, static_cast<int>(axis))
                << " observed_min=" << d.axis_min[axis] << " observed_max=" << d.axis_max[axis]
                << " reached_endpoint=" << (d.axis_min[axis] <= -32760 || d.axis_max[axis] >= 32760) << "\n";
    }
    auto report = out.str();
    const qilin::ProfileRedaction privacy;
    privacy.redact(report);
    return report;
}

}  // namespace qilin::app
