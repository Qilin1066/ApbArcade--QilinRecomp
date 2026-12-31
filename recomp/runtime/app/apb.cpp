// apb: the game, recompiled. A window (SDL3), the board's frames drawn by the
// reference renderer and shown through Vulkan, and the cabinet's controls.
//
//   apb [rom-dir] [--scale N] [--no-vsync] [--gpu N] [--frames N] [--mute]
//
// With no rom-dir, the folder used last time (kept in apb.ini); if there's
// none, or it no longer holds a verified set, apb asks with a folder picker.
//
// Controls (keyboard; gamepads, wheels, pedals and mice too):
//   Left / Right       steering wheel          (left stick or d-pad; a wheel; a mouse or spinner)
//   Up                 gas pedal               (right trigger or d-pad up; a pedal)
//   Left Ctrl or Z     siren / start           (A / south, or Start)
//   Left Alt or X      fire                    (B / east)
//   Space or C         siren (alternate)       (X / west)
//   5, 6               coin slots 1 and 2      (Back)
//   9                  service coin
//   F2                 the self-test switch (on/off)
//   F1 or Escape       the settings menu       (Back + Start; Start alone closes it)
//   F3                 frame times (on/off)
//   F9                 captures the next frames for a bug report (menu.hpp)
//   F11 or Alt+Enter   full screen (on/off)
// iPadOS and iOS (QILIN_IOS; docs/platforms.md): no command line, the ROM
// folder found in the app's Documents, the whole screen always, and a
// controller or a keyboard to play with (main, at the end of this file).
// The menu sets up wheels (any: a direct-drive wheel that spins freely, as
// the cabinet's did, or one that stops at a lock), pedals and extra button
// bindings, and the display: full screen, which display, the picture's size
// (whole multiples, fit or fill; sharp or smooth), its look (plain, smoothed
// pixel art, or a CRT), presets, vsync, the speed (the cabinet's exact 60.1
// Hz, the newest frame shown at each refresh; or locked to a display near
// 60 Hz or a multiple, every frame shown in turn) and the graphics device.
// They're kept in apb.ini next to the EEPROM; --no-vsync and --gpu N
// override the saved ones for one run.
//
// The EEPROM (high scores, audits, settings) is kept in the game's data
// folder, <per-user data>/qilin/apb, as the other Qilin recomps keep theirs
// (data_folder below). Everything else follows the board:
// one game frame per VBLANK, 166,400 main-CPU cycles (60.1 Hz), paced to
// the clock; a frame is drawn as MAME draws it and shown on the next present.
// Sound (the YM2151, the POKEYs and the TMS5220's speech) is made as the 6502
// writes it and queued to SDL at 55,930 Hz, SDL resampling for the device.
// The queue is kept between one and four frames ahead.
//
// The game stops with a message when it can't go on: control reaching code
// the lifter never saw (which would be a bug). A crash in native code or an
// exception nobody caught leaves a line on stderr first (crash.hpp).
// What apb says goes to stderr (the launcher's run.log) and, on the
// desktops, to its own log in the data folder: apb.log, and apb.old.log for
// the run before (crash.hpp). Its first line says which build it is
// (crash.hpp's build_line), and so does every stop and crash report. F9
// captures the next pictures with that log and the settings for a bug
// report (menu.hpp).

#include "command_line.hpp"
#include "crash.hpp"
#include "device_lost.hpp"
#include "game.hpp"
#include "gfx.hpp"
#include "input.hpp"
#include "text.hpp"
#include "host_quit.hpp"
#include "menu.hpp"
#include "picture_rate.hpp"
#include "start_began.hpp"
#include "persistence.hpp"
#include "screen_rest.hpp"
#include "sleep_watch.hpp"
#include "writes_under_way.hpp"
#include "identify.hpp"
#include "input_movie.hpp"
#include "romset.hpp"
#include "audio_worker.hpp"
#include "audio_output.hpp"
#include "late_frames.hpp"
#include "whole_screen.hpp"
#include "system2_machine.hpp"
#include "system2_video.hpp"
#include "qilin/host/thread_priority.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#if defined(__ANDROID__)
#include <SDL3/SDL_main.h>
#include <jni.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

#if defined(QILIN_IOS)
#include "ios.hpp"
#endif

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <mutex>
#include <optional>
#include <sstream>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {

using namespace qilin;

// The system's word on the app itself (Android, iPadOS): the home screen, another app, a call. SDL puts none of these
// events in the queue, it only tells its event watches, as the system may stop the app the moment they return. (The
// events' loop waited for them there in vain: the game went on behind the home screen.) Called on the thread that
// takes SDL's events, which is the game's: nothing is being drawn then, and every submit was waited for (renderer.cpp).
struct AppWatch {
    bool background = false;   // from "will enter the background" to "did enter the foreground": the game stands still
    bool returned = false;     // in front again, for the events' loop: the window's images are made anew
    std::function<void()> keep;   // what is only in memory is written: the app may be ended there without another word

    AppWatch() = default;
    AppWatch(const AppWatch&) = delete;
    AppWatch& operator=(const AppWatch&) = delete;
    ~AppWatch() { stop(); }
    void start() {
#if defined(QILIN_IOS) || defined(__ANDROID__)
        watching_ = SDL_AddEventWatch(told, this);
        if (!watching_) app::log("apb: the app's going to the background won't be noticed: %s", SDL_GetError());
#endif
    }
    void stop() {
        if (std::exchange(watching_, false)) SDL_RemoveEventWatch(told, this);
    }

private:
    static bool SDLCALL told(void* user, SDL_Event* event) {
        AppWatch& w = *static_cast<AppWatch*>(user);
        switch (event->type) {
        case SDL_EVENT_WILL_ENTER_BACKGROUND:
        case SDL_EVENT_DID_ENTER_BACKGROUND:
        case SDL_EVENT_TERMINATING:
            if (!std::exchange(w.background, true)) {
                app::log("apb: the app is in the background: the game is paused");
                if (w.keep) w.keep();
            }
            break;
        case SDL_EVENT_DID_ENTER_FOREGROUND:
            if (std::exchange(w.background, false)) {
                app::log("apb: the app is in front again: the game goes on");
                w.returned = true;
            }
            break;
        default: return true;
        }
        // Into the queue, for the controls and the menu, in its place among the others. (Not SDL_PushEvent, which would come back here.)
        if (!event->common.timestamp) event->common.timestamp = SDL_GetTicksNS();
        (void)SDL_PeepEvents(event, 1, SDL_ADDEVENT, 0, 0);
        return true;
    }
    bool watching_ = false;
};

#if defined(__ANDROID__)
// The window has another surface to draw on: from GameActivity's surfaceCreated, on Android's own thread. (SDL's
// events don't say it for sure: a pause and its end within one of the game's frames cancel each other out.)
std::atomic<bool> g_surface_replaced{false};
#endif

struct Options {
    const char* rom_dir = nullptr;
    int scale = 0;   // 0: the largest whole number that fits the display
    int gpu = -1;
    bool vsync = true;
    bool mute = false;
    std::string record, replay, profile, controller_report;
    std::uint64_t frames = 0;   // 0: until closed
    bool help = false, version = false;   // --help / --version: say so and stop
    std::string bad;            // what parse didn't take, for the usage line
};

bool help_flag(std::string_view flag) { return flag == "--help" || flag == "-h" || flag == "-?" || flag == "/?"; }

bool parse(int argc, char** argv, Options& o) {
    int i = 1;
    // (A ROM folder never starts with "-": "-h" asks for help, not for a folder of that name.)
    if (argc > 1 && argv[1][0] != '-' && !help_flag(argv[1])) o.rom_dir = argv[i++];   // else the saved folder, or ask
    for (; i < argc; ++i) {
        const std::string_view flag = argv[i];
        if (help_flag(flag)) { o.help = true; continue; }
        if (flag == "--version") { o.version = true; continue; }
        auto number = [&](auto& out) {
            if (i + 1 >= argc) return false;
            const std::string_view v = argv[++i];
            // The whole of it: "--frames 10k" isn't 10 frames.
            const auto [end, ec] = std::from_chars(v.data(), v.data() + v.size(), out);
            return ec == std::errc{} && end == v.data() + v.size();
        };
        o.bad = std::string(flag) + ": an unknown option, or its value missing or not a whole number";
        if (flag == "--no-vsync") o.vsync = false;
        else if (flag == "--mute") o.mute = true;
        else if (flag == "--record" || flag == "--replay" || flag == "--profile" || flag == "--controller-report") {
            if (i + 1 >= argc) return false;
            (flag == "--record" ? o.record : flag == "--replay" ? o.replay : flag == "--profile" ? o.profile : o.controller_report) = argv[++i];
        }
        else if (flag == "--scale") { if (!number(o.scale)) return false; }
        else if (flag == "--gpu") { if (!number(o.gpu)) return false; }
        else if (flag == "--frames") { if (!number(o.frames)) return false; }
        else return false;
    }
    o.bad = "--record with --replay, or one file for two of --record, --replay, --profile and --controller-report";
    if (!((o.record.empty() || o.replay.empty()) && (o.profile.empty() || (o.profile != o.record && o.profile != o.replay)) &&
          (o.controller_report.empty() || (o.controller_report != o.profile && o.controller_report != o.record && o.controller_report != o.replay))))
        return false;
    o.bad.clear();
    return true;
}

// A start that hasn't shown the game's first picture yet leaves this file in the data folder. The
// start after one that never did leaves other programs' Vulkan overlays out of the game (as
// QILIN_VULKAN_LAYERS=off always does; =on: never): one that misbehaves can end the game or keep
// its window black with nothing said. Taken away at the first picture, and by an end that had
// nothing to do with graphics.
std::filesystem::path starting_file;   // empty: none is there
void start_over() {
    if (starting_file.empty()) return;
    std::error_code ec;
    std::filesystem::remove(starting_file, ec);
    starting_file.clear();
}
void mark_start(const std::filesystem::path& folder) {
    const char* asked = SDL_getenv("QILIN_VULKAN_LAYERS");
    const std::string_view word = asked ? asked : "";
    const auto file = folder / "apb.starting";
    std::error_code ec;
    if (word == "off") {
        gfx::leave_out_overlays();
        app::log("apb: other programs' Vulkan overlays are left out (QILIN_VULKAN_LAYERS=off)");
    } else if (word != "on" && std::filesystem::exists(file, ec)) {
        gfx::leave_out_overlays();
        app::log("apb: the last start didn't get as far as the first picture: other programs' Vulkan overlays are left out this time");
    }
    std::string error;
    if (persist::replace(qilin::utf8_path(file), "APB started and hasn't shown its first picture yet (or it never did: then the next start leaves other "
                                                 "programs' Vulkan overlays out of the game). The game deletes this file at its first picture.\n", &error))
        starting_file = file;
}

// The community's gamecontrollerdb.txt, in the data folder or beside the program: layouts for
// controllers SDL doesn't know. Before the controllers are opened.
void add_controller_layouts(const std::string& folder) {
    std::vector<std::string> places{folder};
    if (const char* base = SDL_GetBasePath()) places.emplace_back(base);
    for (const std::string& place : places) {
        const std::string file = place + "gamecontrollerdb.txt";
        if (place.empty() || !SDL_GetPathInfo(file.c_str(), nullptr)) continue;
        // Read here, as the settings are: saved by Notepad as "Unicode" (UTF-16) SDL finds no layout in it, and
        // a UTF-8 mark at its beginning loses the first one.
        size_t size = 0;
        void* const bytes = SDL_LoadFile(file.c_str(), &size);
        const std::string text = bytes ? app::text_as_utf8({static_cast<const char*>(bytes), size}) : std::string();
        SDL_free(bytes);
        const int count = !bytes ? -1 : text.empty() ? 0 : SDL_AddGamepadMappingsFromIO(SDL_IOFromConstMem(text.data(), text.size()), true);
        if (count < 0) app::log("apb: %s can't be read (SDL: %s)", file.c_str(), SDL_GetError());
        else app::log("apb: %s: %d controller layouts for this system", file.c_str(), count);
    }
}

[[noreturn]] void fail(const std::string& message, bool graphics = false) {
    if (!graphics) start_over();   // (the next start is as usual)
    app::log("%s\napb: %s", app::build_line(), message.c_str());
    const std::string text = message + "\n\n" + app::build_line();   // (a report pasted on its own says which build)
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "APB", text.c_str(), nullptr);
    SDL_Quit();
    std::exit(1);
}

// Windows: the process at above-normal priority (QILIN_PRIORITY=normal
// leaves it normal), so the other programs of a busy machine (a build, say)
// don't keep the game's threads waiting for their turn: a frame's work is
// under a millisecond, but at normal priority the game's thread, woken from
// its pacing sleep, or the audio worker can wait behind them for tens of
// milliseconds. From GBTGhoulies--QilinRecomp. Elsewhere the calling thread
// alone, which runs the game (thread_priority.hpp).
void run_above_background() {
#if defined(_WIN32)
    if (!host::priorities_raised()) return;
    if (!SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS))
        app::log("apb: the process's priority stays normal (error %lu)", static_cast<unsigned long>(GetLastError()));
#else
    host::raise_through_desktop();  // (Linux: where the player has no right to one)
    host::raise_this_thread(host::ThreadRole::game);
#endif
}

// A ROM set's error for a message box: the first lines, and how many more.
std::string short_error(const std::string& error) {
    std::string out;
    std::size_t lines = 0, at = 0;
    while (at < error.size()) {
        const std::size_t end = std::min(error.find('\n', at), error.size());
        if (++lines <= 4) out += (lines > 1 ? "\n" : "") + error.substr(at, end - at);
        at = end + 1;
    }
    if (lines > 4) out += app::strf("\n  (and %zu more)", lines - 4);
    return out;
}

// What's wrong with a ROM folder, for the player: `qilin identify`'s
// sentence, the launcher's too (identify.hpp: a zip still to unpack, another
// revision or game, the apb folder inside the one chosen, the files missing
// or damaged), else the loader's own list.
std::string rom_problem(const std::string& dir, const std::string& load_error) {
    const rom::Identity id = rom::identify(qilin::native_path(dir.empty() ? "." : dir));
    return id.ok || id.message.empty() ? short_error(load_error) : id.message;
}

// Asks for the ROM folder with the system's folder picker, saying why.
// Nothing if the player cancels (or no picker can be shown: the error says so).
std::optional<std::string> pick_rom_folder(const std::string& why, const std::string& start) {
    SDL_MessageBoxButtonData buttons[2]{};
    buttons[0] = {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Choose the folder"};
    buttons[1] = {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Quit"};
    const std::string text = why + "\n\nChoose the folder holding all 36 files of your APB ROM set.";
    SDL_MessageBoxData box{};
    box.flags = SDL_MESSAGEBOX_INFORMATION;
    box.title = "APB: the ROMs";
    box.message = text.c_str();
    box.numbuttons = 2;
    box.buttons = buttons;
    int chosen = 0;
    if (!SDL_ShowMessageBox(&box, &chosen) || chosen != 1) return std::nullopt;
    struct Pick {
        std::atomic<bool> done{false};
        std::optional<std::string> folder;
        std::string error;
    } pick;
    SDL_ShowOpenFolderDialog(
        [](void* user, const char* const* list, int) {
            auto* p = static_cast<Pick*>(user);
            if (!list) p->error = SDL_GetError();
            else if (list[0]) p->folder = list[0];
            p->done.store(true, std::memory_order_release);
        },
        &pick, nullptr, start.empty() ? nullptr : start.c_str(), false);
    while (!pick.done.load(std::memory_order_acquire)) {   // the dialog may answer on another thread, or need events pumped
        SDL_PumpEvents();
        SDL_Delay(10);
    }
    if (!pick.error.empty()) {
        app::log("apb: no folder picker: %s", pick.error.c_str());
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "APB", ("No folder picker could be shown (" + pick.error +
                                 "). Give the ROM folder on the command line: apb <rom-dir>").c_str(), nullptr);
    }
    return pick.folder;
}

// The game's data folder with its separator: <per-user data>/qilin/apb, as
// the other Qilin recomps keep theirs (%LOCALAPPDATA% on Windows,
// ~/Library/Application Support on macOS, $XDG_DATA_HOME or ~/.local/share
// elsewhere). Up to v0.21.0 it was SDL's preferences folder for "Qilin/apb"
// (%APPDATA%\Qilin\apb on Windows): what's there is brought across on the
// first run, and if that can't be done the old folder goes on being used.
int files_moved = 0;   // by that first run, for a note in the window
const std::string& data_folder() {
    static const std::string folder = [] {
        const auto env = [](const char* name) {
            const char* value = SDL_getenv(name);   // UTF-8 on every platform
            return std::string(value ? value : "");
        };
        if (std::string managed = env("QILIN_SAVE_DIR"); !managed.empty()) {
            // Made if it isn't there yet (set by hand, or a new download's data folder): else
            // nothing, the settings and high scores included, could be saved in it.
            while (managed.size() > 1 && (managed.back() == '/' || managed.back() == '\\')) managed.pop_back();
            std::error_code ec;
#if defined(_WIN32)
            // (A long one in the form without Windows' limit, which takes no "/": high scores saved deep in folders
            // couldn't be read at the next start, and were begun anew.)
            if (const auto whole = std::filesystem::absolute(qilin::native_path(managed), ec); !ec) managed = qilin::utf8_path(qilin::long_folder(whole));
            const char* const end = "\\";
#else
            const char* const end = "/";
#endif
            std::filesystem::create_directories(qilin::native_path(managed), ec);
            if (ec) app::log("apb: can't create QILIN_SAVE_DIR %s (%s)", managed.c_str(), ec.message().c_str());
            return managed + end;
        }
        const auto sdl_folder = [] {   // SDL's own choice, when there's nothing better
            char* pref = SDL_GetPrefPath("Qilin", "apb");
            std::string path = pref ? pref : "";
            SDL_free(pref);
            return path;
        };
#if defined(_WIN32)
        const char sep = '\\';
        // (A program that starts the game with an environment of its own may leave LOCALAPPDATA out:
        // the profile's own AppData\Local is the same folder. Without it, the old Roaming folder was
        // used. From BillyHatcher--QilinRecomp.)
        const std::string profile = env("USERPROFILE");
        const std::string local = env("LOCALAPPDATA");
        const std::string base = !local.empty() ? local : profile.empty() ? std::string() : profile + "\\AppData\\Local";
        const std::string old_base = env("APPDATA");
#elif defined(QILIN_IOS)
        // iPadOS: the app's Documents, which the Files app shows (On My
        // iPad, APB) and backups keep; there was never an older folder.
        const char sep = '/';
        const std::string home = env("HOME");
        const std::string base = home.empty() ? std::string() : home + "/Documents", old_base;
#elif defined(__APPLE__)
        const char sep = '/';
        const std::string home = env("HOME");
        const std::string base = home.empty() ? std::string() : home + "/Library/Application Support", old_base = base;
#else
        const char sep = '/';
        const std::string home = env("HOME"), xdg = env("XDG_DATA_HOME");
        const std::string base = !xdg.empty() ? xdg : home.empty() ? std::string() : home + "/.local/share", old_base = base;
#endif
        if (base.empty()) return sdl_folder();
        const std::string current = base + sep + "qilin" + sep + "apb";
        std::error_code ec;
        std::filesystem::create_directories(qilin::native_path(current), ec);
        if (ec) {
            app::log("apb: can't create %s (%s)", current.c_str(), ec.message().c_str());
            return sdl_folder();
        }
        if (!old_base.empty()) {
            const std::string old = old_base + sep + "Qilin" + sep + "apb";
            std::string error;
            if (!persist::adopt_folder(old, current, &files_moved, &error)) {
                app::log("apb: %s; the settings and high scores stay in %s", error.c_str(), old.c_str());
                return old + sep;
            }
            if (files_moved) app::log("apb: moved the settings and high scores from %s to %s", old.c_str(), current.c_str());
        }
        return current + sep;
    }();
    return folder;
}

// A file in the game's data folder.
std::string pref_path(const char* file) { return data_folder() + file; }

} // namespace

#if defined(QILIN_IOS)
// iPadOS: started by main at the end, with the ROM folder found in Documents.
static int run(int argc, char** argv) {
#else
int main(int argc, char** argv) {
#endif
    qilin::start_began();
    const CommandLine command_line(argc, argv);
    argc = command_line.count(); argv = command_line.values();
#if !defined(_WIN32) && !defined(QILIN_IOS)
    // A log or a sound server's connection whose other end is gone (the launcher closed) is an
    // error to its writer, not the end of the game.
    std::signal(SIGPIPE, SIG_IGN);
#endif
    app::report_crashes();   // a fault or an uncaught exception says what it was (crash.hpp)
    Options options;
    const bool parsed = parse(argc, argv, options);
    constexpr const char* usage = "usage: apb [rom-dir] [--scale N] [--no-vsync] [--gpu N] [--frames N] [--mute]\n"
                                  "           [--record FILE.qir | --replay FILE.qir] [--profile FILE]\n"
                                  "           [--controller-report FILE] [--help] [--version]\n"
                                  "  (no rom-dir: the folder used last time, else apb asks for it)\n";
    // Asked for help or the version: answered before anything else, even with the game running.
    if (parsed && (options.help || options.version)) {
        if (options.version) std::printf("%s\n", app::build_line());
        if (options.help) std::printf("%s", usage);
        return 0;
    }
#if !defined(QILIN_IOS)   // (iPadOS: stderr is the data folder's log.txt already, ios.cpp, and main below has said this)
    std::fprintf(stderr, "%s\n", app::build_line());   // which build this is, before anything else
    // One copy of APB at a time on the data folder (a second double-click, a
    // shortcut while the launcher's copy runs): checked before the log, which
    // the second would otherwise move aside under the first.
    std::string lock_note;
    if (!persist::lock_folder(data_folder(), "apb.lock", 3000, &lock_note)) {
        const std::string text = "APB is already running, with the data folder " + data_folder() +
                                 ". Close it first: two copies would write over each other's high scores and settings.";
        std::fprintf(stderr, "apb: %s\n", text.c_str());
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "APB", text.c_str(), nullptr);
        return 4;
    }
    app::open_log(qilin::native_path(data_folder()));   // apb.log, and apb.old.log the run before
    if (!lock_note.empty()) app::log("apb: %s", lock_note.c_str());
    // What a save cut short (a crash, a power cut) left: an F9 capture's partial .tar can be megabytes.
    if (const int stale = persist::remove_stale_temporaries(data_folder()))
        app::log("apb: removed %d unfinished save file%s left by an earlier run", stale, stale == 1 ? "" : "s");
#endif
    app::watch_host_quit();   // Ctrl+C, the console or the session closing: ended as at the window's close
    gfx::set_log_handler([](const std::string& line) { app::log("%s", line.c_str()); });
    run_above_background();
    if (!parsed) {
        if (!options.bad.empty()) app::log("apb: %s", options.bad.c_str());
        std::fprintf(stderr, "%s", usage);
        return 2;
    }
    // Controllers count when the window isn't the active one too: started
    // from a terminal, the focus can stay there, and SDL would otherwise
    // ignore every controller until the window is clicked.
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
#if defined(__ANDROID__)
    // Any way up, as on the iPad: APB's picture is upright, and largest with the phone upright too.
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight Portrait PortraitUpsideDown");
    // SDL would hold this thread inside SDL_PollEvent while the app is in the background, the sound's and the
    // writers' running on: the game stands still by itself there (AppWatch, below).
    SDL_SetHint(SDL_HINT_ANDROID_BLOCK_ON_PAUSE, "0");
#endif
    SDL_SetHint(SDL_HINT_APP_NAME, "APB");   // what the system's sound mixer and the like call it
    // (Said in a message box too: started by a double-click, there's no terminal to read.)
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) fail(std::string("the window system couldn't start (SDL: ") + SDL_GetError() + ")");
    if (!options.mute && !SDL_InitSubSystem(SDL_INIT_AUDIO))
        app::log("apb: audio unavailable, will retry: %s", SDL_GetError());
    // The player's settings: the controls (for the input below), the display and the ROM folder.
    const std::string settings_path = pref_path("apb.ini");
    app::Settings saved;
    if (!saved.load(settings_path) && saved.keep_file)
        app::log("apb: can't read the settings in %s: the defaults are used, and the file is left as it is "
                 "(changes made in the menu last until APB closes)", settings_path.c_str());
    if (saved.recovered) app::log("apb: %s was damaged: the settings of the last good start are used", settings_path.c_str());
    else if (!saved.keep_file && !saved.first_start) app::keep_good_settings(settings_path);
    // What a report needs of the run, without its having to ask (no folder's or device's name).
    app::log("apb: %s, %d threads, %d MB of memory", SDL_GetPlatform(), SDL_GetNumLogicalCPUCores(), SDL_GetSystemRAM());
    app::log("apb: settings changed from the defaults: %s", saved.changed_from_defaults().c_str());
    add_controller_layouts(data_folder());

    // The ROMs: the folder given, else the one used last time, else ask (and
    // ask again while the folder chosen doesn't hold a verified set).
    // One given on the command line is kept as a whole path: apb.ini's must
    // still name it when apb is started from another folder (the launcher,
    // a shortcut, build-apb's -Run).
    std::string rom_dir = options.rom_dir ? options.rom_dir : saved.rom_dir;
    if (options.rom_dir && !rom_dir.empty()) {
        std::error_code ec;
        const auto whole = std::filesystem::absolute(qilin::native_path(rom_dir), ec);
        if (!ec) rom_dir = qilin::utf8_path(qilin::normal_path(whole));
    }
    auto set = rom::RomSet::load(qilin::native_path(rom_dir.empty() ? "." : rom_dir));
    if (!set && options.rom_dir) {   // given on the command line: say what's wrong with it (every file in the log)
        app::log("apb: %s", set.error().c_str());
        fail(rom_dir + ": " + rom_problem(rom_dir, set.error()));
    }
    std::string why;
    if (!set) why = rom_dir.empty() ? "Where are your APB ROMs?" : rom_dir + "\n\n" + rom_problem(rom_dir, set.error());
    while (!set) {
        const auto folder = pick_rom_folder(why, rom_dir);
        if (!folder) {
            SDL_Quit();
            return 0;
        }
        rom_dir = *folder;
        set = rom::RomSet::load(qilin::native_path(rom_dir));
        if (!set) why = rom_dir + "\n\n" + rom_problem(rom_dir, set.error());
    }
    if (!set->matches_lifted_programs(rom::lifted_main_sha1, rom::lifted_sound_sha1))
        fail("These ROM programs differ from the ones used to build this executable. Build APB again with this ROM folder.");
    app::log("apb: using MAME's %.*s ROM set", int(set->name().size()), set->name().data());
    if (rom_dir != saved.rom_dir) {
        saved.rom_dir = rom_dir;
        if (!saved.save(settings_path)) app::log("apb: couldn't write the settings to %s", settings_path.c_str());
    }

    qilin::start_step("the window system, the settings and the game's ROMs");
    mark_start(qilin::native_path(data_folder()));   // (before anything of Vulkan is loaded)
    gfx::load_driver_ahead();
    // The window: the cabinet's monitor turned upright, scaled by a whole
    // number, on the display it was last on; or full screen there.
    constexpr int width = sys2::Frame::height, height = sys2::Frame::width;   // 384 x 512 after ROT270
    AppWatch app_watch;
#if defined(QILIN_IOS)
    // iPadOS: the whole screen, always, with a Metal view (ios.cpp).
    SDL_Window* window = app::ios::open_window("APB");
    if (!window) fail(std::string("can't open a window: ") + SDL_GetError());
    app_watch.start();
#else
    SDL_DisplayID display = app::display_named(saved.display.monitor);
    if (!display) display = SDL_GetPrimaryDisplay();
    SDL_Rect usable{};
    const bool have_usable = SDL_GetDisplayUsableBounds(display, &usable) && usable.w > 0 && usable.h > 0;
    // The largest whole multiple that fits the display (a title bar's room left); a
    // --scale larger than that would open a window past the screen's edges, or none.
    const int fits = have_usable ? std::max(1, std::min(usable.w / width, (usable.h - 64) / height)) : 1;
    int scale = options.scale;
    if (scale <= 0) {
        scale = fits;
    } else if (scale > (have_usable ? fits : 16)) {
        app::log("apb: --scale %d is too large for the display: %d", scale, have_usable ? fits : 16);
        scale = have_usable ? fits : 16;
    }
    int window_width = width * scale, window_height = height * scale;
    // Without --scale, the size the window was last closed at, if the display still has the room.
    if (options.scale <= 0 && saved.display.window_width > 0 && saved.display.window_height > 0 &&
        (!have_usable || (saved.display.window_width <= usable.w && saved.display.window_height <= usable.h))) {
        window_width = std::max(saved.display.window_width, width / 2);
        window_height = std::max(saved.display.window_height, height / 2);
    }
    SDL_Window* window = SDL_CreateWindow("APB", window_width, window_height,
                                          SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
    if (!window) fail(std::string("can't open a window: ") + SDL_GetError());
    app_watch.start();
    // No smaller than half the picture: the settings menu stays usable.
    SDL_SetWindowMinimumSize(window, width / 2, height / 2);
    // Where it was last left, if a display still shows that corner (and its title bar) and the
    // window's middle, and it is the display chosen; else centred there.
    bool placed = false;
    if (const auto& place = saved.display.window_place; options.scale <= 0 && place) {
        const SDL_Point corner{place->first, place->second};
        const SDL_Point middle{place->first + window_width / 2, place->second + window_height / 2};
        const SDL_DisplayID at = SDL_GetDisplayForPoint(&corner);
        SDL_Rect room{}, whole{};
        placed = at != 0 && at == SDL_GetDisplayForPoint(&middle) && (saved.display.monitor.empty() || at == display) &&
                 SDL_GetDisplayBounds(at, &whole) && SDL_PointInRect(&corner, &whole) && SDL_PointInRect(&middle, &whole) &&
                 SDL_GetDisplayUsableBounds(at, &room) && corner.y >= room.y;
    }
    if (placed) SDL_SetWindowPosition(window, saved.display.window_place->first, saved.display.window_place->second);
    else SDL_SetWindowPosition(window, static_cast<int>(SDL_WINDOWPOS_CENTERED_DISPLAY(display)), static_cast<int>(SDL_WINDOWPOS_CENTERED_DISPLAY(display)));
    if (app::whole_screen_always()) {   // (the settings' own choice stays as it is)
        if (!SDL_SetWindowFullscreen(window, true)) app::log("apb: full screen: %s", SDL_GetError());
    } else if (saved.display.fullscreen && !SDL_SetWindowFullscreen(window, true)) {
        app::log("apb: full screen: %s", SDL_GetError());
        saved.display.fullscreen = false;   // (as the window is: the menu's box and the next start say so)
    }
    if (saved.display.window_maximized && !app::whole_screen_always() && !saved.display.fullscreen && options.scale <= 0) SDL_MaximizeWindow(window);
    SDL_ShowWindow(window);
    SDL_SyncWindow(window);
    // Started minimised (a shortcut set to Run: Minimized): the renderer and the menu need a window with a size.
    if (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) {
        SDL_RestoreWindow(window);
        SDL_SyncWindow(window);
    }
#endif

    gfx::Config config;
    config.width = width;
    config.height = height;
    config.gpu = options.gpu;                     // --gpu N wins over the saved device
    if (options.gpu < 0) config.gpu_name = saved.display.gpu;
    config.vsync = options.vsync && saved.display.vsync;
    config.lock_to_display = app::display_repeats(window, saved.display, nullptr, options.vsync) > 0;
    config.scaling = saved.display.scaling;
    config.smooth = saved.display.smooth;
    config.effect = saved.display.effect;
    config.scanlines = saved.display.scanlines;
    config.mask = saved.display.mask;
    config.colours = saved.display.colours();
    config.upright_tube = true;   // the cabinet's monitor is turned upright (ROT270)
    config.low_latency = saved.display.low_latency;
    config.variable_refresh = saved.display.variable_refresh;
#if defined(QILIN_IOS)
    app::ios::use_metal_surface(window, config);   // MoltenVK is linked in: SDL's Vulkan isn't used
#else
    Uint32 count = 0;
    const char* const* extensions = SDL_Vulkan_GetInstanceExtensions(&count);
    if (!extensions) fail(std::string("SDL has no Vulkan: ") + SDL_GetError());
    for (Uint32 i = 0; i < count; ++i) config.instance_extensions.emplace_back(extensions[i]);
    config.create_surface = [window](void* instance) -> std::uint64_t {
        VkSurfaceKHR surface{};
#if defined(__ANDROID__)
        g_surface_replaced.store(false);   // (the one it is made on)
#endif
        if (!SDL_Vulkan_CreateSurface(window, static_cast<VkInstance>(instance), nullptr, &surface)) return 0;
        return reinterpret_cast<std::uint64_t>(surface);
    };
#endif
#if defined(__ANDROID__)
    config.surface_replaced = [] { return g_surface_replaced.exchange(false); };
#endif
    int pw = 0, ph = 0;
    SDL_GetWindowSizeInPixels(window, &pw, &ph);
    config.window_width = static_cast<std::uint32_t>(pw);
    config.window_height = static_cast<std::uint32_t>(ph);
    std::string error;
    app::watch_session_end();   // signing out of Windows: ended as at the window's close
    qilin::start_step("the window");
    auto renderer = gfx::make_renewable(gfx::Renderer::create(config, &error));
    qilin::start_step("the graphics card");
    if (!renderer) fail(error, true);

    auto profiler = options.profile.empty() ? nullptr : std::make_unique<profile::Profiler>();

    // The board, its saved EEPROM, the video and the scheduler.
    sys2::Machine machine(set->region(rom::Region::main_cpu), set->region(rom::Region::sound_cpu));
    std::string nv = pref_path("eeprom.bin");
    if (set->name() != rom::rev7_set) {
        const auto folder = qilin::native_path(data_folder()) / set->name();
        std::error_code save_error;
        std::filesystem::create_directories(folder, save_error);
        if (save_error) fail(qilin::utf8_path(folder) + ": " + save_error.message());
        nv = qilin::utf8_path(folder / "eeprom.bin");
    }
    // Earlier high scores chosen in the menu's Game page are put back first;
    // then a copy of the EEPROM as this run finds it joins that list
    // (persistence.hpp). A replay has its own EEPROM and touches neither.
    std::string restore_error;
    const auto restored = options.replay.empty() ? persist::apply_eeprom_restore(nv, &restore_error) : persist::Restore::none;
    persist::Eeprom eeprom(nv);
    const auto loaded_eeprom = options.replay.empty() ? eeprom.load(machine.eeprom()) : persist::Eeprom::Loaded::fresh;
    // (Just put back, it is a copy the list had: only what it replaced was new.)
    if (restored != persist::Restore::done && (loaded_eeprom == persist::Eeprom::Loaded::primary || loaded_eeprom == persist::Eeprom::Loaded::backup)) {
        std::string history_error;
        if (!persist::keep_eeprom_copy(nv, machine.eeprom(), &history_error)) app::log("apb: %s", history_error.c_str());
    }
    // The DIP switches from power-on: the game reads some of them as it starts, before the first vblank's inputs.
    machine.inputs.dsw0 = saved.dsw0;
    machine.inputs.dsw1 = saved.dsw1;
    movie::Reader replay;
    movie::Writer recording;
    if (!options.replay.empty()) {
        if (!replay.load(options.replay)) fail(replay.error());
        // Timing fixes between versions can make a replay play out
        // differently: a recording from another one says so.
        if (replay.version() != movie::build_version())
            app::log("apb: %s was recorded by version %s, this is %s: it may play out differently", options.replay.c_str(),
                     replay.version().empty() ? "(unknown)" : replay.version().c_str(), std::string(movie::build_version()).c_str());
        machine.eeprom() = replay.eeprom();
        replay.apply(0, machine.inputs);
    }
    if (!options.record.empty() && !recording.open(options.record, machine.eeprom(), machine.inputs)) fail(recording.error());
    if (loaded_eeprom == persist::Eeprom::Loaded::backup) app::log("apb: recovered EEPROM from backup");
    const sys2::Graphics graphics(*set);
    sys2::Video video(graphics);
    video.profiler = profiler.get();
    machine.video_sink = &video;
    std::vector<std::uint32_t> pixels(static_cast<std::size_t>(width) * height);   // the frame shown last (or about to be)

    // Sound: the board's chips, queued to the chosen playback device (or the default). No
    // device is not an error; the game runs silent, with a note.
    qilin::start_step("the board and its saved scores");
    auto first_shown = [seen = false](bool shown) mutable {
        if (shown && !std::exchange(seen, true)) qilin::start_step("the first picture handed over");
    };
    std::unique_ptr<app::AudioOutput> sound;
    std::unique_ptr<sys2::AudioWorker> audio;
    if (!options.mute) {
        sound = std::make_unique<app::AudioOutput>(saved.sound.device);
        sound->set_volume(saved.sound.muted ? 0 : saved.sound.volume);
        sound->set_latency(saved.sound.latency_ms);
        sound->set_mono(saved.sound.mono);
        sound->set_shape(saved.sound.night, saved.sound.balance);
        audio = std::make_unique<sys2::AudioWorker>([&](std::span<const std::int16_t> pcm) {
            // (On the worker's thread: its crashes and uncaught exceptions are reported too.)
            thread_local const bool reporting = (app::report_crashes_on_this_thread(), true);
            (void)reporting;
            // The mixer above the game's own threads: it runs the sound chips a frame at a time, and the device
            // plays what it has made. At the game's priority it waited its turn with the game thread and the
            // drivers' threads, and a late batch ran the device's queue dry (a click, then a refill).
#if defined(__ANDROID__)   // (SDL leaves the priority alone here)
            thread_local const bool raised = host::priorities_raised() && setpriority(PRIO_PROCESS, static_cast<id_t>(syscall(SYS_gettid)), -16) == 0;
#else
            thread_local const bool raised = SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_HIGH);
#endif
            (void)raised;
            return sound->push(pcm);
        }, profiler.get());
        machine.sound_sink = audio.get();
    }

    // The controls and the settings menu, with the player's saved settings.
    // (Pointers, so they go before the renderer and SDL do.)
    auto input_owner = std::make_unique<app::Input>();
    app::Input& input = *input_owner;
    input.profiler = profiler.get();
    input.settings = saved;
    input.configure();
    input.set_focused((SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0);
    auto menu_owner = std::make_unique<app::Menu>(window, *renderer, input, settings_path);
    app::Menu& menu = *menu_owner;
    menu.no_vsync = !options.vsync;
    if (options.replay.empty()) menu.eeprom_path = nv;
    if (!menu.ok()) fail("the settings menu couldn't start on this window's Vulkan device", true);
    // F9's pictures: the frame as it was given to the renderer, upright as
    // shown (before the window's scaling and effect), B, G, R, A to RGBA.
    menu.set_frame_source([&](std::vector<std::uint8_t>& rgba, std::uint32_t& w, std::uint32_t& h) {
        w = width, h = height;
        rgba.resize(pixels.size() * 4);
        const auto* bgra = reinterpret_cast<const std::uint8_t*>(pixels.data());
        for (std::size_t i = 0; i < pixels.size(); ++i) {
            rgba[i * 4 + 0] = bgra[i * 4 + 2];
            rgba[i * 4 + 1] = bgra[i * 4 + 1];
            rgba[i * 4 + 2] = bgra[i * 4 + 0];
            rgba[i * 4 + 3] = bgra[i * 4 + 3];
        }
        return true;
    });
    for (const auto& d : input.devices()) menu.notify("Controller: " + d.name);
#if !defined(QILIN_MENU_HANDHELD)   // (a phone or tablet has the controls on its screen: the menu's hint says so)
    if (input.devices().empty()) menu.notify("No controller found yet (the keyboard works)");
    for (const std::string& name : input.refused_pads())
        menu.notify(name + " is connected, but this account may not read it: the steam-devices package has the rules that allow it");
#endif
    // (The reason can already be cleared again by a device opening on the
    // worker as the notice is made: then none.)
    auto audio_unavailable = [&] {
        const std::string reason = sound ? sound->unavailable_reason() : std::string();
        return "Audio device unavailable" + (reason.empty() ? std::string() : " (" + reason + ")") + "; retrying automatically";
    };
    if (sound && !sound->ok()) menu.notify(audio_unavailable());
    if (saved.recovered) menu.notify("The settings file was damaged: the settings of the last good start are used");
#if !defined(QILIN_IOS)
    if (!app::last_crash().empty())
        menu.notify("APB crashed the last time. For a report: apb.old.log in the data folder (Game page) says where.");
#endif
    if (files_moved) menu.notify("Settings and high scores moved to the qilin/apb folder (Game page)");
    if (loaded_eeprom == persist::Eeprom::Loaded::backup)
        menu.notify(eeprom.error().empty() ? "Recovered high scores and audits from the EEPROM backup" : eeprom.error());
    if (loaded_eeprom == persist::Eeprom::Loaded::invalid || loaded_eeprom == persist::Eeprom::Loaded::history) menu.notify(eeprom.error());
    if (restored == persist::Restore::done) menu.notify("The earlier high scores were put back (the ones they replaced are in the Game page's list)");
    if (restored == persist::Restore::failed || (restored == persist::Restore::done && !restore_error.empty())) menu.notify(restore_error);
    if (!options.replay.empty()) menu.notify(replay.interrupted() ? "Replaying validated inputs from an interrupted recording" : "Playing recorded inputs; controller input is ignored");
    if (!options.replay.empty() && replay.version() != movie::build_version())
        menu.notify("This recording was made by another version (" + (replay.version().empty() ? std::string("unknown") : replay.version()) +
                    "); it may play out differently");
    if (recording.active()) menu.notify("Recording this input session");
    auto record_frame = [&](std::uint64_t frame) {
        if (recording.active()) {
            profile::Scope measured(profiler.get(), profile::Stage::recording);
            if (!recording.frame(frame, machine.inputs)) menu.notify(recording.error());
        }
    };
    std::string save_notice;
    auto report_save_failure = [&] {
        if (save_notice != eeprom.error()) {
            save_notice = eeprom.error();
            menu.notify("High scores could not be saved: " + save_notice);
        }
    };

    // The graphics device or the window's surface lost: keep the high scores
    // and the recording, and say so, before the program ends.
    gfx::set_fatal_handler([&](const std::string& message) {
        app::log("%s\napb: %s", app::build_line(), message.c_str());   // (the renderer's own line is on stderr only)
        // (A replay never writes the player's EEPROM, and a save can fail:
        // say only what was done.)
        std::string saved_note;
        if (options.replay.empty())
            saved_note = eeprom.save(machine.eeprom()) ? "High scores were saved. " : "High scores could not be saved: " + eeprom.error() + ". ";
        if (recording.active()) (void)recording.finish(machine.frames());
        const std::string text = message + "\n\n" + saved_note + "Start APB again; if it keeps happening, update the graphics driver.\n\n" +
                                 app::build_line();
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "APB stopped", text.c_str(), window);
        // The settings or a capture still being written finish before the program ends (std::exit doesn't wait).
        if (menu_owner) menu_owner->wait_for_files();
    });

    game::Scheduler scheduler(machine);
    const double frame_ns = 166400.0 / 10e6 * 1e9;
    std::uint64_t start = SDL_GetTicksNS(), paced_from = 0;
    // Locked to the display ("match the display"): how many times each frame
    // is shown, at what refresh, and a check that the display really paces it.
    int lock_repeats = 0, lock_frames = 0;
    double lock_refresh = 0;
    std::uint64_t lock_since = 0;
    app::LateFrames late_frames;   // (not locked) pictures left out to keep the game's speed
    bool lock_failed = false;
    bool quit = false;
    // iPadOS and Android: the app isn't in front (the home screen, Control
    // Centre, a call). It's paused as when a desktop window loses the focus
    // (the EEPROM saved, the sound paused), and nothing is drawn: iOS allows no
    // GPU work in the background, and Android has taken the window's surface
    // away. Always false on a desktop.
    const bool& background = app_watch.background;
    app_watch.keep = [&] {
        if (options.replay.empty() && !eeprom.save(machine.eeprom())) report_save_failure();
        (void)persist::settle_writes();   // (the settings or a capture under way)
    };
    // Starting the sound system again when it couldn't start (no sound server, a machine without audio):
    // on the game's thread, and it can take a good part of a frame or more, so after a second, then twice
    // as long after each failure, to a minute; it was every second for the whole run.
    Uint64 audio_retry_at = 0, audio_retry_ms = 1000;
#if !defined(QILIN_IOS) && !defined(__ANDROID__)   // (a phone or tablet: the app is told to pause, and the game with it)
    app::SleepWatch sleep_watch;
    app::watch_screen_dark();
#endif
    auto audio_state = sound ? sound->state() : app::AudioOutput::State::unavailable;
    // The window's events, a frame at a time: the controls', the menu's, apb's own.
    auto events = [&] {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            // Controllers coming and going, shown in the window for a few seconds.
            std::string leaving;
            bool was_playing = false;
            if (e.type == SDL_EVENT_JOYSTICK_REMOVED)
                for (const auto& d : input.devices())
                    if (d.id == e.jdevice.which) leaving = d.name, was_playing = input.was_playing(d.id);
            input.handle(e);
            menu.handle(e);
            if (!leaving.empty()) menu.notify("Controller disconnected: " + leaving);
            if (was_playing && input.settings.pause_controller_lost && options.replay.empty())
                menu.pause_for("Paused: a controller was disconnected.");
            if (e.type == SDL_EVENT_JOYSTICK_ADDED) {
                bool opened = false;
                for (const auto& d : input.devices())
                    if (d.id == e.jdevice.which) {
                        menu.notify("Controller connected: " + d.name);
                        opened = true;
                    }
                if (!opened) {
                    const char* name = SDL_GetJoystickNameForID(e.jdevice.which);
                    menu.notify(std::string("Controller found but couldn't be opened: ") + (name ? name : "(no name)"));
                }
            }
            switch (e.type) {
            case SDL_EVENT_QUIT: quit = true; break;
            case SDL_EVENT_AUDIO_DEVICE_ADDED:
            case SDL_EVENT_AUDIO_DEVICE_REMOVED: {
                // (Added: also the chosen device back, while the default stands in for it.)
                const bool chosen_back = e.type == SDL_EVENT_AUDIO_DEVICE_ADDED && !e.adevice.recording && sound && sound->standing_in() &&
                                         app::AudioOutput::find_device(input.settings.sound.device) == e.adevice.which;
                if (sound && !e.adevice.recording && (e.type == SDL_EVENT_AUDIO_DEVICE_REMOVED || !sound->ok() || chosen_back))
                    sound->request_reopen();
                break;
            }
            case SDL_EVENT_KEY_DOWN:
                if (e.key.key == SDLK_F2 && !e.key.repeat) input.test_switch = !input.test_switch;
                break;
            case SDL_EVENT_WINDOW_RESTORED:
                input.set_focused((SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0);
                [[fallthrough]];
            // Back from minimised, on another display, or the display's mode
            // changed under it: a new swapchain, as for a new size.
            case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
            case SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED: {
                int w = 0, h = 0;
                if (SDL_GetWindowSizeInPixels(window, &w, &h) && w > 0 && h > 0)
                    renderer->resize_window(static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h));
                break;
            }
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                renderer->resize_window(static_cast<std::uint32_t>(e.window.data1), static_cast<std::uint32_t>(e.window.data2));
                break;
            default: break;
            }
        }
        if (std::exchange(app_watch.returned, false)) {
            // The window's images made again at the next present (they may be out of date, or another size).
            int w = 0, h = 0;
            if (SDL_GetWindowSizeInPixels(window, &w, &h) && w > 0 && h > 0)
                renderer->resize_window(static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h));
            input.set_focused((SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0);
        }
#if defined(QILIN_IOS)
        // The app's only window has the controls whenever the app is in
        // front, whatever SDL's window focus says.
        if (input.focused() == background) input.set_focused(!background);
#endif
        if (sound) {
            sound->set_volume(input.settings.sound.muted ? 0 : input.settings.sound.volume);   // the menu's slider
            sound->set_latency(input.settings.sound.latency_ms);
            sound->set_mono(input.settings.sound.mono);
            sound->set_shape(input.settings.sound.night, input.settings.sound.balance);
            sound->set_device(input.settings.sound.device);   // and its device (reopened with the next sound)
            if (SDL_GetTicks() >= audio_retry_at && !(SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO)) {
                if (audio) audio->drain();
                // (Not while a device is being opened aside; then a second later.)
                const std::unique_lock opening(app::AudioOutput::subsystem_mutex(), std::try_to_lock);
                if (opening && SDL_InitSubSystem(SDL_INIT_AUDIO)) {
                    sound->request_reopen();
                    audio_retry_ms = 1000;
                } else {
                    audio_retry_ms = std::min<Uint64>(audio_retry_ms * 2, 60000);
                }
                audio_retry_at = SDL_GetTicks() + audio_retry_ms;
            }
            const auto state = sound->state();
            if (state != audio_state) {
                if (state == app::AudioOutput::State::unavailable)
                    menu.notify(audio_unavailable());
                else if (audio_state == app::AudioOutput::State::unavailable) menu.notify("Audio device reconnected");
                audio_state = state;
            }
        }
#if !defined(QILIN_IOS) && !defined(__ANDROID__)
        if (sleep_watch.slept(app::asleep_ms()) && input.settings.pause_asleep && options.replay.empty())
            menu.pause_for("Paused: the computer slept.");
        if (app::screen_went_dark() && input.settings.pause_asleep && options.replay.empty())
            menu.pause_for("Paused: the screen was turned off.");
#endif
        if (menu.quit_requested()) quit = true;
        if (!quit && app::host_quit_asked()) {
            app::log("apb: the system asks the game to end: the high scores and settings are saved");
            quit = true;
        }
    };
    // The graphics device was lost (its driver updated or reset, a card pulled out). The game stands
    // still at this frame while another renderer is made, on the same card at first and after ten
    // tries on any: the picture is made from the board's own memory, so nothing of it is lost.
    gfx::LossWatch losses;
    auto graphics_anew = [&](std::uint64_t frame) {
        const std::string reason = renderer->lost_why(), card = renderer->device_label();
        app::log("apb: %s: starting the graphics again", reason.c_str());
        if (options.replay.empty() && !eeprom.save(machine.eeprom())) report_save_failure();
        if (audio) {
            audio->drain();
            if (!sound->pause()) app::log("apb: audio pause: %s", SDL_GetError());
        }
        menu.let_go();
        if (!losses.goes_on(std::chrono::steady_clock::now())) gfx::stop_run(reason + " It was the third time in ten minutes.");
        std::string refused;
        for (int tries = 0; !quit;) {
            if (!background) {   // (no GPU work there)
                if (renderer->renew(tries >= 10, &refused)) break;
                if (++tries == 1) app::log("apb: not yet: %s", refused.c_str());
                if (tries >= 90) gfx::stop_run(reason + " No graphics card could be started again: " + refused);
            }
            for (int k = 0; k < 10 && !quit; ++k) {   // a second, the window answering
                SDL_Delay(100);
                events();
            }
        }
        if (quit) return;
        if (!menu.take_up()) gfx::stop_run(reason + " The settings menu couldn't start again on the new device.");
        app::log("apb: the graphics are back, on %s", renderer->device_name().c_str());
        const std::string said = renderer->device_label() == card
                                     ? "The graphics card's driver stopped and was started again. The game goes on where it was."
                                     : "The graphics card stopped or is gone. Another one draws now, and the game goes on where it was.";
        if (options.replay.empty() && !menu.is_open()) menu.pause_for(said);
        else menu.notify(said);
        menu.pause_frame_times();
        lock_frames = -30;
        paced_from = frame;
        start = SDL_GetTicksNS();
    };
    // The controls change at vblank, live or replayed, and are recorded
    // there: a replay then gives every event of the frame (the ADC's
    // conversion, say) the inputs the recorded run gave it, as qilin_run's does.
    machine.on_vblank = [&](std::uint64_t frame) {
        if (!options.replay.empty()) replay.apply(frame, machine.inputs);
        else input.apply(machine.inputs);
        record_frame(frame);
    };
    std::uint64_t worked_from = SDL_GetTicksNS();   // since when the game has worked on this frame (F3)
    scheduler.on_frame = [&](std::uint64_t frame) {
        profile::FrameMark frame_profile(profiler.get(), frame);
        events();
        if (options.replay.empty() && !eeprom.poll_in_background(machine.eeprom(), SDL_GetTicks())) report_save_failure();
        if (quit) throw game::Stop{game::Stop::frames, "closed"};
        if (audio && machine.sound_sink) {
            profile::Scope measured(profiler.get(), profile::Stage::audio_submit);
            machine.advance_speech(machine.sound_time);
            if (!audio->submit(machine.sound_time)) {
                machine.sound_sink = nullptr;
                app::log("apb: audio stopped: %s", audio->error().c_str());
                menu.notify("Audio mixer failed; restart APB");
            }
        }
        { profile::Scope measured(profiler.get(), profile::Stage::color); sys2::to_bgra(video.frame(), machine.palette(), pixels.data()); }
        // Locked to the display ("match the display"), presenting paces the
        // game; otherwise the board's clock does.
        double refresh = 0;
        const int possible = app::display_repeats(window, input.settings.display, &refresh, options.vsync);
        if (lock_failed && (!input.settings.display.match_display || refresh != lock_refresh)) {   // turned off, or another display: try again
            lock_failed = false;
            menu.speed_note.clear();
        }
        const int repeats = lock_failed ? 0 : possible;
        if (repeats != lock_repeats || refresh != lock_refresh) {
            lock_repeats = repeats;
            lock_refresh = refresh;
            lock_frames = -30;   // measuring starts half a second in, once the swapchain is rebuilt
        }
        renderer->set_lock_to_display(repeats > 0);
        app::ask_picture_rate(60);  // (the board's 60.1)
        // The menu pauses the game: the same frame, the menu over it, until it closes.
        // Paused too while another window is in front, unless the player turned that off
        // (the Game page; always with the app in the background).
        const auto away = [&] {
#if defined(QILIN_IOS)
            return !input.focused();
#else
            // (Not before the first picture: it would stand on a black screen.)
            return background || (!input.focused() && input.settings.pause_unfocused && renderer->frames_presented() > 0);
#endif
        };
        if (options.replay.empty() && (menu.is_open() || away()) && !eeprom.save(machine.eeprom())) report_save_failure();
        if ((menu.is_open() || away()) && audio) {
            audio->drain();
            if (!sound->pause()) app::log("apb: audio pause: %s", SDL_GetError());
        }
        const bool paused = menu.is_open() || away();
        std::uint64_t menu_drawn = 0;
        while ((menu.is_open() || away()) && !quit) {
            // An open menu nobody touches is drawn four times a second: its page stays as it is.
            const bool still = !away() && menu.resting() && SDL_GetTicks() - menu_drawn < app::Menu::resting_ms;
            // Away from the window, the picture stays with a note that the
            // game is paused (nothing is drawn while it's minimised).
            if (!still && !background && !(SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED)) {
                menu_drawn = SDL_GetTicks();
                renderer->write_back_buffer(pixels.data());
                menu.frame(away());
                if (renderer->present()) start_over();
                if (renderer->lost()) graphics_anew(frame);
            }
            if (away()) SDL_Delay(50);
            else if (still || !renderer->config().lock_to_display || !renderer->config().vsync) SDL_Delay(16);   // only a locked FIFO waits by itself
            events();
            app::rest_screen(true);
            // Keeps the menu's meters live. Into a copy: the board's inputs
            // change only at vblank (on_vblank), where a recording takes
            // them, so the frame that resumes runs with the inputs recorded
            // for it, not with the resting controls this would give.
            if (options.replay.empty()) {
                sys2::Inputs resting = machine.inputs;
                input.apply(resting);
            }
            paced_from = frame;
            start = SDL_GetTicksNS();
        }
        if (paused) {
            app::rest_screen(false);
            menu.pause_frame_times();
            lock_frames = -30;
            worked_from = SDL_GetTicksNS();
            if (profiler) profiler->reset_interval();
        }
        if (quit) throw game::Stop{game::Stop::frames, "closed"};
        // Not locked: a picture that comes a frame late, the one before having taken too long to show, is left
        // out. (A replay shows every frame, and the first picture is never left out.)
        const bool locked = repeats > 0 && renderer->config().lock_to_display && renderer->config().vsync;
        if (!locked && options.replay.empty() && renderer->frames_presented() > 0) {
            const auto due = static_cast<std::int64_t>(start) + static_cast<std::int64_t>(static_cast<double>(frame - paced_from) * frame_ns);
            if (late_frames.leave_out(static_cast<std::int64_t>(SDL_GetTicksNS()) - due, static_cast<std::int64_t>(frame_ns))) {
                worked_from = SDL_GetTicksNS();
                return;
            }
        }
        { profile::Scope measured(profiler.get(), profile::Stage::upload); renderer->write_back_buffer(pixels.data()); }
        { profile::Scope measured(profiler.get(), profile::Stage::ui); menu.frame(); }
        menu.frame_work(SDL_GetTicksNS() - worked_from);
        // (The next frame's work is counted from this one's end, however it is left.)
        struct Ended {
            std::uint64_t& at;
            ~Ended() { at = SDL_GetTicksNS(); }
        } const ended{worked_from};
        host::report_game_work(static_cast<std::int64_t>(frame_ns));   // (Android: what this frame took of its time)
        // Pace to the board's clock: frame n is due n frame-times after the
        // start. Falling more than a few frames behind restarts the count,
        // rather than racing to catch up.
        if (locked) {
            std::uint64_t presented_at = 0;
            const auto presenting_from = SDL_GetTicksNS();
            {
                profile::Scope measured(profiler.get(), profile::Stage::present);
                if (renderer->present()) presented_at = SDL_GetTicksNS();
                first_shown(presented_at != 0);
                for (int i = 1; i < repeats; ++i)
                    if (renderer->present_again() && !presented_at) presented_at = SDL_GetTicksNS();
            }
            if (presented_at) start_over(), menu.frame_shown(presented_at);
            if (renderer->lost()) {
                graphics_anew(frame);
                return;
            }
            const auto now = SDL_GetTicksNS();
            start = now;   // so the clock takes over smoothly if the lock ends
            paced_from = frame + 1;
            if (!presented_at) {
                // Nothing reached the display (a swapchain being rebuilt, an
                // image not released in time, a zero-sized window), so nothing
                // waited for it either: hold this frame to the board's clock
                // rather than letting the game race until presenting recovers.
                lock_frames = -30;
                const auto due = presenting_from + static_cast<std::uint64_t>(frame_ns);
                if (now < due) {
                    profile::Scope measured(profiler.get(), profile::Stage::pacing);
                    SDL_DelayPrecise(due - now);
                }
                start = SDL_GetTicksNS();
                return;
            }
            // The display must be what paces the game: if presenting doesn't wait
            // for it (a remote or virtual display, a driver ignoring vsync), the
            // game would race. Two seconds more than 2% off its rate ends the lock.
            if (++lock_frames == 0) lock_since = now;
            if (lock_frames == 120) {
                const double measured = 120.0 * 1e9 / static_cast<double>(now - lock_since);
                const double expected = lock_refresh / repeats;
                if (std::abs(measured / expected - 1) > 0.02) {
                    lock_failed = true;
                    menu.speed_note = app::strf("Locking didn't hold: this display took %.1f frames a second, not %.2f. The exact speed is used.",
                                                measured, expected);
                    app::log("apb: %s", menu.speed_note.c_str());
                }
                lock_frames = 0;
                lock_since = now;
            }
            return;
        }
        const auto due = start + static_cast<std::uint64_t>(static_cast<double>(frame - paced_from) * frame_ns);
        const auto now = SDL_GetTicksNS();
        if (now < due) { profile::Scope measured(profiler.get(), profile::Stage::pacing); SDL_DelayPrecise(due - now); }
        else if (now - due > app::LateFrames::most_late * static_cast<std::uint64_t>(frame_ns)) {
            start = now;
            paced_from = frame;
        }
        bool shown;
        {
            profile::Scope measured(profiler.get(), profile::Stage::present);
            shown = renderer->present();
        }
        first_shown(shown);
        if (shown) start_over(), menu.frame_shown(SDL_GetTicksNS());
        if (renderer->lost()) graphics_anew(frame);
    };
    const auto limit = options.frames ? options.frames : ~0ull;
    const auto frames_to_run = options.replay.empty() ? limit : std::min<std::uint64_t>(limit, replay.duration());
    auto stop = scheduler.run(frames_to_run);
    if (quit) start_over();   // (closed before a picture, minimised say: nothing was wrong)
    // The watchdog ran out (the game stuck): the board resets, as the
    // cabinet's does, and the game starts again; the EEPROM is kept.
    while (stop.reason == game::Stop::watchdog && !quit) {
        app::log("apb: %s: the board resets", stop.detail.c_str());
        menu.notify("The game stopped responding; the board was reset, as the cabinet's watchdog does");
        machine.reset();
        menu.pause_frame_times();
        lock_frames = -30;
        stop = scheduler.run(frames_to_run);
    }
    if (recording.active() && !recording.finish(machine.frames())) {
        // Said on screen too: the recording asked for (a bug report's, say) is incomplete or missing.
        app::log("apb: %s", recording.error().c_str());
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "APB: the recording couldn't be finished", recording.error().c_str(), window);
    }

    if (options.replay.empty() && !eeprom.save(machine.eeprom())) {
        report_save_failure();
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "APB: save failed", eeprom.error().c_str(), window);
    }
#if !defined(QILIN_IOS)
    // The window's size, for the next start (not a full-screen, maximised or minimised one's).
    if (!(SDL_GetWindowFlags(window) & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED))) {
        int window_w = 0, window_h = 0;
        if (SDL_GetWindowSize(window, &window_w, &window_h) && window_w > 0 && window_h > 0) {
            input.settings.display.window_width = window_w;
            input.settings.display.window_height = window_h;
        }
        // Its place too. (Wayland doesn't tell programs where their windows are.)
        const char* driver = SDL_GetCurrentVideoDriver();
        int window_x = 0, window_y = 0;
        if (!(driver && std::string_view(driver) == "wayland") && SDL_GetWindowPosition(window, &window_x, &window_y))
            input.settings.display.window_place = {window_x, window_y};
        input.settings.display.window_maximized = false;
    } else if (!(SDL_GetWindowFlags(window) & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MINIMIZED))) {
        input.settings.display.window_maximized = true;   // (the size and place kept are the window's from before)
    }
    // Gone at once: what is still to be written is written behind it.
    SDL_HideWindow(window);
#endif
    app_watch.keep = nullptr;   // (saved just now)
    machine.sound_sink = nullptr;
    audio.reset();   // join before destroying the playback stream
    std::ostringstream context;
    const auto active_display = SDL_GetDisplayForWindow(window);
    const char* monitor = SDL_GetDisplayName(active_display);
    const auto mode = SDL_GetCurrentDisplayMode(active_display);
    int final_width = 0, final_height = 0;
    SDL_GetWindowSizeInPixels(window, &final_width, &final_height);
    const auto& actual = renderer->config();
    context << "GPU: " << renderer->device_name() << "\nGPU driver: " << renderer->driver() << "\nPlatform: " << SDL_GetPlatform()
            << "\nLogical CPUs / RAM MiB: " << SDL_GetNumLogicalCPUCores() << " / " << SDL_GetSystemRAM()
            << "\nDisplay: " << (monitor ? monitor : "unknown") << "\nRefresh Hz: " << (mode ? mode->refresh_rate : 0)
            << "\nWindow pixels: " << final_width << 'x' << final_height
            << "\nVsync / display lock / repeats: " << actual.vsync << " / " << actual.lock_to_display << " / " << lock_repeats
            << "\nEffect / scaling: " << static_cast<int>(actual.effect) << " / " << static_cast<int>(actual.scaling)
            << "\nGame frames / presents: " << machine.frames() << " / " << renderer->frames_presented()
            << "\nFrames the window didn't take (no image free): " << renderer->frames_dropped()
            << "\nPictures left out to keep the game's speed: " << late_frames.left_out()
            << "\nVulkan validation errors: " << renderer->validation_errors()
            << "\nRecording enabled: " << !options.record.empty() << "\n";
    if (sound) context << sound->diagnostics();
    else context << "Audio: disabled\n";
    if (profiler) {
        std::string profile_error;
        if (!profiler->save(options.profile, context.str(), &profile_error))
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "APB: profile save failed", profile_error.c_str(), window);
    }
    if (!options.controller_report.empty()) {
        std::string report_error;
        if (!persist::replace(options.controller_report, input.diagnostics() + "\n" + context.str(), &report_error))
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "APB: controller report save failed", report_error.c_str(), window);
    }
    sound.reset();
    machine.on_vblank = nullptr;
    menu.finish_pending_capture();
    menu_owner.reset();
    if (!input.settings.save(settings_path)) app::log("apb: couldn't write the settings to %s", settings_path.c_str());
    app::host_quit_done();   // (all is written: Windows signing out needn't wait for the rest)
    input_owner.reset();
    renderer.reset();
#if defined(QILIN_IOS)
    app::ios::close_window_view();
#endif
    app_watch.stop();
    SDL_DestroyWindow(window);
    if (!quit && stop.reason != game::Stop::frames) {
        const char* reasons[] = {"the frame count", "the watchdog", "unlifted main-CPU code", "unlifted sound-CPU code"};
        fail(app::strf("the game stopped at frame %llu: %s%s%s", static_cast<unsigned long long>(machine.frames()), reasons[stop.reason], stop.detail.empty() ? "" : ": ", stop.detail.c_str()));
    }
    SDL_Quit();
    return 0;
}

#if defined(QILIN_IOS)
// iPadOS and iOS: SDL's own main starts UIKit and calls this file's main
// (renamed SDL_main) on the main thread, which then runs the game as on a
// desktop (docs/platforms.md, the iPad).
#include <SDL3/SDL_main.h>

namespace {

// The ROM folder: iPadOS has no command line, so it's the one folder in the
// app's Documents that holds a verified APB set, where the Mac app's "Play
// on iPad" copies the player's (Documents/<the folder's name>) and the Files
// app shows it (On My iPad, APB); the 36 files loose in Documents count too.
// None, or more than one: a message saying what to do, and "Check again".
// Empty in the self test. (apb.ini's folder isn't used: an app's container
// moves when it is installed again.)
std::string rom_folder_in_documents() {
    namespace fs = std::filesystem;
    const fs::path documents = app::ios::documents();
    for (;;) {
        std::vector<fs::path> folders{documents}, good;
        std::error_code ec;
        for (fs::directory_iterator it(documents, ec), end; !ec && it != end; it.increment(ec)) {
            const std::string name = qilin::utf8_path(it->path().filename());
            // Not the data folder, nor hidden ones (the Mac's "._" files, the Files app's .Trash).
            if (!name.empty() && name[0] != '.' && name != "qilin" && it->is_directory(ec)) folders.push_back(it->path());
        }
        std::sort(folders.begin() + 1, folders.end());
        std::string incomplete;
        for (const fs::path& folder : folders) {
            auto set = rom::RomSet::load(folder);
            if (set && set->matches_lifted_programs(rom::lifted_main_sha1, rom::lifted_sound_sha1)) {
                good.push_back(folder);
            } else if (set) {
                incomplete += "\n\n" + qilin::utf8_path(folder.filename()) + ": this app was built from a different ROM set";
            } else if (folder != documents) {
                const std::string& error = set.error();
                incomplete += "\n\n" + qilin::utf8_path(folder.filename()) + ": " + error.substr(0, error.find('\n'));
            }
        }
        if (good.size() == 1) {
            app::log("apb: the ROMs: %s", qilin::utf8_path(good[0]).c_str());
            return qilin::utf8_path(good[0]);
        }
        std::string text;
        if (good.empty()) {
            text = "No APB ROMs here yet. APB is built from your own complete set of 36 files, unzipped into a folder. "
                   "The Mac app's \"Play on iPad\" copies that folder to this iPad; or put it here with the Files app (On My iPad, APB). "
                   "Then press Check again.";
            if (!incomplete.empty()) text += "\n\nOther folders checked:" + incomplete;
        } else {
            text = "There's more than one ROM set in this app's folder:";
            for (const auto& f : good) text += "\n" + (f == documents ? std::string("(the files beside the folders)") : qilin::utf8_path(f.filename()));
            text += "\n\nLeave only one there (the Files app: On My iPad, APB), then press Check again.";
        }
        if (app::ios::self_test()) {
            std::fprintf(stderr, "QILIN_IOS_SELFTEST: no ROMs: %s\n", text.c_str());
            return {};
        }
        if (!app::ios::ask(good.empty() ? "APB: no ROMs" : "APB: more than one ROM set", text.c_str(), "Check again", "Quit")) {
            SDL_Quit();
            std::exit(0);
        }
    }
}

std::string g_program, g_roms;
char* g_args[3];

} // namespace

int main(int argc, char** argv) {
    app::ios::start();
    std::fprintf(stderr, "%s\n", app::build_line());   // log.txt's first line: which build this is
    g_roms = rom_folder_in_documents();
    if (app::ios::self_test()) app::ios::self_test_display();
    g_program = argc > 0 && argv[0] ? argv[0] : "apb";
    g_args[0] = g_program.data();
    g_args[1] = g_roms.data();
    g_args[2] = nullptr;
    // On a stack of 16 MB (iOS gives the main thread 1 MB).
    return app::ios::run_on_big_stack([](void*) -> int {
        try {
            return run(2, g_args);
        } catch (const std::exception& e) {   // nothing may be thrown past the stack's switch
            fail(e.what());
        } catch (...) {
            fail("an exception nobody caught");
        }
    }, nullptr, 16u << 20);
}
#endif

#if defined(__ANDROID__)
extern "C" JNIEXPORT void JNICALL Java_io_github_qilin1066_apb_GameActivity_nativeSurface(JNIEnv*, jclass) { g_surface_replaced.store(true); }
#endif
