#include "menu.hpp"
#include "whole_screen.hpp"
#include "audio_output.hpp"
#include "capture.hpp"
#include "crash.hpp"
#include "device_lost.hpp"
#include "menu_language.hpp"
#include "menu_widgets.hpp"
#include "pad_words.hpp"
#include "path.hpp"
#include "persistence.hpp"
#include <utility>
#include <filesystem>
#include "text.hpp"

#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_vulkan.h"
#include "imgui_internal.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <functional>
#include <memory>
#include <mutex>
#include <system_error>

#ifndef QILIN_APP_VERSION
#define QILIN_APP_VERSION "?"
#endif

namespace qilin::app {
namespace ImGui = qilin::widgets;   // (each text shown is said in the menu's language)

namespace {

#if defined(QILIN_IOS)
constexpr const char* keys_text = "Controller: Back + Start (keyboard: F1 or Esc): this menu. LB / RB: its pages.";
#elif defined(QILIN_MENU_HANDHELD)
constexpr const char* keys_text = "Back (controller: Back + Start): this menu. Controller LB / RB: its pages.";
#else
constexpr const char* hint_text = "F1 or Esc (controller: Back + Start): settings";
constexpr const char* keys_text = "F1 or Esc (controller: Back + Start): this menu. Page Up / Page Down (controller: LB / RB): its pages. F2: the self-test switch. F3: frame times. F9: capture frames for a report. F11 or Alt+Enter: full screen.";
#endif
#if defined(QILIN_MENU_HANDHELD)
constexpr const char* hint_text = "Touch the screen for the controls; the cog at the top opens the settings (controller: Back + Start)";
constexpr const char* close_label = "Close";
#else
constexpr const char* close_label = "Close (Esc)";
#endif
constexpr std::uint64_t banner_ms = 6000;   // how long a capture's file name shows
constexpr unsigned capture_frames = 4;      // F9: this many pictures in a row

#if defined(__ANDROID__)
// A touch of the phone's own motor, for a finger that pressed a control drawn on the screen.
void tap() {
    static SDL_Haptic* const motor = [] {   // (for as long as the program runs)
        SDL_Haptic* found = nullptr;
        int count = 0;
        SDL_HapticID* const ids = SDL_InitSubSystem(SDL_INIT_HAPTIC) ? SDL_GetHaptics(&count) : nullptr;
        for (int i = 0; ids && i < count && !found; ++i) {
            found = SDL_OpenHaptic(ids[i]);
            if (found && !SDL_InitHapticRumble(found)) SDL_CloseHaptic(found), found = nullptr;
        }
        SDL_free(ids);
        return found;
    }();
    if (motor) SDL_PlayHapticRumble(motor, 0.5f, 20);
}
#else
void tap() {}
#endif

// The window's format, which ImGui's pipeline info points at for as long as it lives.
VkFormat window_format = VK_FORMAT_UNDEFINED;

void check_vk(VkResult r) {
    if (r == VK_SUCCESS) return;
    app::log("apb: Vulkan error %d in the menu", static_cast<int>(r));
    if (r < 0) gfx::overlay_failed(static_cast<int>(r));
}

// A widget's label: beside it, as ImGui puts it, where the page is wide
// enough; in a narrow window (APB's own is upright) on a line of its own
// above the widget, wrapped, with the widget across the page, so that it
// isn't cut off. Returns the label to give the widget (hidden, after "##",
// when it has been written above).
const char* labelled(const char* text) {
    static std::array<std::string, 8> hidden;
    static std::size_t next = 0;
    const ImGuiStyle& st = ImGui::GetStyle();
    if (ImGui::CalcItemWidth() + st.ItemInnerSpacing.x + ImGui::CalcTextSize(text).x <= ImGui::GetContentRegionAvail().x) return text;
    ImGui::TextUnformatted(text);
    ImGui::SetNextItemWidth(-FLT_MIN);
    std::string& out = hidden[next++ % hidden.size()];
    out = std::string("##") + text;
    return out.c_str();
}

// The next item, this wide, beside the last one if the page has the room
// there, else below it: rows of choices wrap in a narrow window.
void beside(float width) {
    ImGui::SameLine();
    if (ImGui::GetContentRegionAvail().x < width) ImGui::NewLine();
}
float radio_width(const char* text) { return ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize(text).x; }

// A bar from -1 to 1 (or 0 to 1), with a label.
void meter(const char* label, double value, bool centred) {
    const float fraction = centred ? static_cast<float>((std::clamp(value, -1.0, 1.0) + 1) / 2) : static_cast<float>(std::clamp(value, 0.0, 1.0));
    ImGui::ProgressBar(fraction, ImVec2(-1, 0), (qilin::text::say(label) + strf(" %+.3f", value)).c_str());
}

#if !defined(QILIN_MENU_HANDHELD)
// A folder as the system's file manager is asked for it.
std::string folder_url(const std::filesystem::path& folder) {
    std::error_code ec;
    const std::filesystem::path whole = std::filesystem::absolute(folder, ec);
    const std::u8string path = qilin::usual_name(ec ? folder : whole).generic_u8string();
    std::string url = path.starts_with(u8'/') ? "file://" : "file:///";
    for (const char8_t ch : path) {
        const auto c = static_cast<unsigned char>(ch);
        if ((c < 128 && std::isalnum(c)) || std::string_view("/:._-~").find(static_cast<char>(c)) != std::string_view::npos) url += static_cast<char>(c);
        else url += strf("%%%02X", static_cast<unsigned>(c));
    }
    return url;
}
#endif

// Where the menu, the hint and the frame times draw: the window less what the system covers on a
// phone or tablet (rounded corners, a camera, the home indicator's strip: SDL's safe area), in ImGui's
// coordinates (the window's). A computer's is the whole window.
struct Area {
    ImVec2 WorkPos, WorkSize;
};
Area safe_area(SDL_Window* window) {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    Area a{vp->WorkPos, vp->WorkSize};
#if defined(QILIN_MENU_HANDHELD)
    SDL_Rect safe{};
    if (!window || !SDL_GetWindowSafeArea(window, &safe) || safe.w <= 0 || safe.h <= 0) return a;
    const float x0 = std::max(a.WorkPos.x, vp->Pos.x + static_cast<float>(safe.x));
    const float y0 = std::max(a.WorkPos.y, vp->Pos.y + static_cast<float>(safe.y));
    const float x1 = std::min(a.WorkPos.x + a.WorkSize.x, vp->Pos.x + static_cast<float>(safe.x + safe.w));
    const float y1 = std::min(a.WorkPos.y + a.WorkSize.y, vp->Pos.y + static_cast<float>(safe.y + safe.h));
    if (x1 > x0 && y1 > y0) a = {ImVec2(x0, y0), ImVec2(x1 - x0, y1 - y0)};
#else
    (void)window;
#endif
    return a;
}

// A question over the menu, its words no wider than what is free (after it, end_question).
bool begin_question(SDL_Window* window, const char* name) {
    const Area free = safe_area(window);
    return ImGui::begin_question(name, free.WorkPos, free.WorkSize, ImGuiWindowFlags_NoMove);
}

}  // namespace

SDL_DisplayID display_named(const std::string& name) {
    if (name.empty()) return 0;
    int count = 0;
    SDL_DisplayID* displays = SDL_GetDisplays(&count);
    SDL_DisplayID found = 0;
    for (int i = 0; i < count && displays && !found; ++i) {
        const char* n = SDL_GetDisplayName(displays[i]);
        if (n && name == n) found = displays[i];
    }
    SDL_free(displays);
    return found;
}

// The menu's style before scaling (there is one menu).
// Rows a finger can hit.
static void room_for_fingers(ImGuiStyle& style) {
    style.FramePadding = ImVec2(8, 9);
    style.ItemSpacing = ImVec2(8, 10);
    style.TouchExtraPadding = ImVec2(4, 4);
    style.GrabMinSize = 24;
    style.ScrollbarSize = 18;
}

static ImGuiStyle& base_style() {
    static ImGuiStyle style;
    return style;
}

int repeats_for(double refresh_hz) {
    if (!(refresh_hz > 0)) return 0;
    const auto k = static_cast<int>(std::lround(refresh_hz / game_hz));
    if (k < 1 || k > 4) return 0;
    return std::abs(refresh_hz / k - game_hz) / game_hz <= 0.01 ? k : 0;
}

int display_repeats(SDL_Window* window, const DisplaySettings& d, double* refresh, bool vsync_allowed) {
    const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
    const double hz = mode ? static_cast<double>(mode->refresh_rate) : 0.0;
    if (refresh) *refresh = hz;
    return vsync_allowed && d.vsync && d.match_display && !d.variable_refresh ? repeats_for(hz) : 0;
}

Menu::Menu(SDL_Window* window, gfx::Renderer& renderer, Input& input, std::string settings_path)
    : window_(window), renderer_(renderer), input_(input), path_(std::move(settings_path)) {
    gfx::Overlay o;
    if (!renderer_.overlay(o)) return;
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;   // the menu keeps no layout file; the settings file is apb's
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    ImGui::StyleColorsDark();
    base_style() = ImGui::GetStyle();
    qilin::text::choose_language(static_cast<unsigned>(input_.settings.display.menu_language));
    apply_scale();
    if (!ImGui_ImplSDL3_InitForVulkan(window_)) return;
    sdl_backend_ = true;
    // Every controller works the menu, not only the first one SDL lists
    // (which can be a virtual pad, or a wheel's base).
    ImGui_ImplSDL3_SetGamepadMode(ImGui_ImplSDL3_GamepadMode_AutoAll);

    if (!start_drawing(o)) return;
    ok_ = true;
#if defined(__ANDROID__)
    // The phone's Back opens and closes the menu, as Escape does, and doesn't also leave the game.
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
#endif
    // At the first start (no settings yet), and while there is something to look at there: it lay
    // over the picture for eight seconds at every start.
    if (input_.settings.first_start || input_.settings.keep_file || input_.devices().empty()) hint_until_ = SDL_GetTicks() + 8000;
    app::log("apb: %s", hint_text);
    // Steering by mouse or spinner: it's captured while playing.
    SDL_SetWindowRelativeMouseMode(window_, input_.settings.steering == Steering::mouse);
}

bool Menu::start_drawing(const gfx::Overlay& o) {
    window_format = static_cast<VkFormat>(o.format);
    ImGui_ImplVulkan_InitInfo info{};
    info.ApiVersion = VK_API_VERSION_1_3;
    info.Instance = static_cast<VkInstance>(o.instance);
    info.PhysicalDevice = static_cast<VkPhysicalDevice>(o.physical_device);
    info.Device = static_cast<VkDevice>(o.device);
    info.QueueFamily = o.queue_family;
    info.Queue = static_cast<VkQueue>(o.queue);
    info.DescriptorPoolSize = IMGUI_IMPL_VULKAN_MINIMUM_SAMPLED_IMAGE_POOL_SIZE;
    info.MinImageCount = std::max<std::uint32_t>(2, o.min_images);
    info.ImageCount = std::max(info.MinImageCount, o.images);
    info.UseDynamicRendering = true;
    info.PipelineInfoMain.PipelineRenderingCreateInfo = VkPipelineRenderingCreateInfo{};
    info.PipelineInfoMain.PipelineRenderingCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    info.PipelineInfoMain.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
    info.PipelineInfoMain.PipelineRenderingCreateInfo.pColorAttachmentFormats = &window_format;
    info.CheckVkResultFn = check_vk;
    vulkan_backend_ = ImGui_ImplVulkan_Init(&info);
    return vulkan_backend_;
}

// ImGui's textures are made again from its own copy of their texels: its
// backend marks them as wanted as it lets them go.
void Menu::let_go() {
    renderer_.set_overlay({});
    drawing_ = false;
    if (vulkan_backend_) ImGui_ImplVulkan_Shutdown();
    vulkan_backend_ = false;
}

bool Menu::take_up() {
    gfx::Overlay o;
    return !ok_ || vulkan_backend_ || (renderer_.overlay(o) && start_drawing(o));
}

// 1.25x, times the display's content scale: the display scale less the
// pixel density the backend already applies (a Retina Mac's 2x is both).
// Rebuilt from the unscaled style, so a move to another display rescales it.
float Menu::touch_unit() const {
    const float shown = SDL_GetWindowDisplayScale(window_), density = SDL_GetWindowPixelDensity(window_);
    return shown > 0 && density > 0 ? shown / density : 1.0f;
}

void Menu::apply_scale() {
    float scale = SDL_GetWindowDisplayScale(window_);
    const float density = SDL_GetWindowPixelDensity(window_);
    if (density > 0.0f) scale /= density;
#if defined(QILIN_IOS)
    // UIKit's window is in points already: what's left of the display's
    // scale is at most a little; never smaller than the desktops' menu.
    if (scale < 1.0f) scale = 1.0f;
#endif
    if (!(scale > 0.0f)) scale = 1.0f;
    scale *= static_cast<float>(std::clamp(input_.settings.display.menu_size, 75, 200)) / 100.0f;   // the player's own
    const bool fingers = open_ && finger_menu_;
    if (scale == scale_ && fingers == finger_scaled_) return;
    scale_ = scale, finger_scaled_ = fingers;
    ImGuiStyle& style = ImGui::GetStyle();
    style = base_style();
    if (fingers) room_for_fingers(style);
    style.ScaleAllSizes(1.25f * scale);
    style.FontScaleMain = 1.25f;
    style.FontScaleDpi = scale;
}

Menu::~Menu() {
    renderer_.set_overlay({});
    if (vulkan_backend_) ImGui_ImplVulkan_Shutdown();
    if (sdl_backend_) ImGui_ImplSDL3_Shutdown();
    if (ImGui::GetCurrentContext()) ImGui::DestroyContext();
}

void Menu::set_open(bool open) {
    if (open == open_) return;
    open_ = open;
    if (open) finger_menu_ = touch_last_ || (touch_device_ && input_.devices().empty());
    touch_.release();
    input_.set_touch({}, 0);
    menu_touch_.cancel();
    touch_try_until_ = 0;
    focus_next_ = open;  // (see draw: the window is focused at each visit's first frame)
    if (open && ok_) {
        // Keys and buttons released while the menu was shut never reached ImGui.
        ImGui::GetIO().ClearEventsQueue();
        ImGui::GetIO().ClearInputKeys();
        ImGui::GetIO().ClearInputMouse();
    } else if (ok_) {
        ImGui::SetWindowFocus(nullptr);
    }
    input_.set_playing(!open);
    input_.end_wheel_measurement();
    input_.stop_listening();
    listening_button_ = -1;
    finding_wheel_ = false;
    measuring_ = false;
    peek_ = close_asked_ = arranging_ = testing_ = false;
    active_ms_ = SDL_GetTicks();
    paused_why_.clear();
    about_note_.clear();
    preview_input_.clear();
    SDL_SetWindowRelativeMouseMode(window_, !open && input_.settings.steering == Steering::mouse);
    if (!open) {
        input_.settings.remember_controls();   // the wheel in use keeps its whole setup
        save();                                // closing the menu keeps what was set
    }
}

void Menu::pause_for(std::string why) {
    if (!ok_ || open_) return;
    app::log("apb: %s", why.c_str());
    set_open(true);
    paused_why_ = std::move(why);
}

bool Menu::key_bound(int scancode) const {
    const auto is = [&](const Binding& b) { return b.kind == Binding::Kind::key && b.index == scancode; };
    return std::ranges::any_of(input_.settings.buttons, is) || std::ranges::any_of(input_.settings.drive, is) || is(input_.settings.mute);
}

// "APB 2026-12-24 18-04-05.png", with " (2)" and on for more in one second. The game's own pixels
// (before the window's scaling and look), upright.
void Menu::screenshot() {
    auto rgba = std::make_shared<std::vector<std::uint8_t>>();
    std::uint32_t w = 0, h = 0;
    if (!frame_source_ || !frame_source_(*rgba, w, h)) {
        notify("No picture to take a screenshot of yet.");
        return;
    }
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#if defined(_WIN32)
    const bool converted = localtime_s(&local, &now) == 0;
#else
    const bool converted = localtime_r(&now, &local) != nullptr;
#endif
    char stamp[32] = "unknown time";
    if (converted) std::strftime(stamp, sizeof stamp, "%Y-%m-%d %H-%M-%S", &local);
    files_.post([this, rgba, w, h, dir = qilin::native_path(path_).parent_path() / "screenshots", base = std::string("APB ") + stamp] {
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        std::string said = "The screenshot couldn't be written: too many in one second.";
        for (int n = 1; n <= 99; ++n) {
            const auto file = dir / qilin::native_path(base + (n > 1 ? strf(" (%d)", n) : std::string()) + ".png");
            if (std::filesystem::exists(file, ec)) continue;
            std::string error;
            said = persist::replace(qilin::utf8_path(file), host::png_rgb(*rgba, w, h), &error) ? "Screenshot: " + qilin::utf8_path(qilin::usual_name(file))
                                                                                              : "The screenshot couldn't be written: " + error;
            break;
        }
        const std::lock_guard hold(written_mutex_);
        written_notices_.push_back(std::move(said));
    });
}

std::string Menu::details() const {
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(window_, &w, &h);
    double hz = 0;
    (void)display_repeats(window_, input_.settings.display, &hz, !no_vsync);
    std::string text = std::string(build_line()) + "\nSystem: " + SDL_GetPlatform() +
                       strf(", %d threads, %d MB of memory", SDL_GetNumLogicalCPUCores(), SDL_GetSystemRAM()) +
                       "\nGraphics: " + renderer_.device_name() + (renderer_.driver().empty() ? "" : ", driver " + renderer_.driver());
    if (!renderer_.refused_devices().empty()) text += "\nNot used: " + renderer_.refused_devices();
    text += strf("\nWindow: %dx%d%s, %.0f Hz\nControllers: ", w, h, input_.settings.display.fullscreen ? ", full screen" : "", hz);
    if (input_.devices().empty()) text += "none";
    for (std::size_t i = 0; i < input_.devices().size(); ++i) text += (i ? ", " : "") + input_.devices()[i].name;
    return text + "\nSettings not at their defaults:\n  " + input_.settings.changed_from_defaults("\n  ") + "\n";
}

void Menu::save() {
    // On screen as well as in apb.log (notify): a full disk, or apb.ini held by a sync client or a virus
    // scanner, and the player thought the changes kept.
    const std::string failed = "The settings couldn't be saved to " + path_ + ": they last until APB closes";
    if (input_.settings.keep_file) {   // (Settings::save's refusal: a file there that couldn't be read is left as it is)
        notify(failed);
        return;
    }
    // Written on the file thread: F3 and F11 save in play, and apb.ini's write (synced to the disk, and on
    // Windows retried for up to half a second while a scanner holds it) held the game's frame for it. The
    // settings as they are now go; saves are written in turn, so the newest is the last.
    files_.post([this, path = path_, text = input_.settings.text(), failed] {
        if (save_settings_text(path, text)) return;
        const std::lock_guard hold(written_mutex_);
        written_notices_.push_back(failed);
    });
}

void Menu::take_written() {
    std::vector<std::string> notices;
    std::string banner;
    {
        const std::lock_guard hold(written_mutex_);
        notices.swap(written_notices_);
        banner.swap(written_banner_);
    }
    for (auto& text : notices) notify(std::move(text));
    if (!banner.empty()) {
        banner_ = std::move(banner);
        banner_until_ = SDL_GetTicks() + banner_ms;
    }
}

void Menu::toggle_mute() {
    SoundSettings& sound = input_.settings.sound;
    sound.muted = !sound.muted;
    save();
    notify(sound.muted ? "Sound off" : "Sound on");
}

bool Menu::resting() const {
    if (!open_ || SDL_GetTicks() - active_ms_ < rest_after_ms) return false;
    if (peek_ || arranging_ || testing_ || measuring_ || quit_ || close_asked_ || frames_wanted_ || listening_button_ >= 0 ||
        input_.listening() != Input::Listen::none || SDL_GetTicks() < touch_try_until_) return false;
    return !menu_step_.pointer && !menu_step_.scrolls && !::ImGui::IsAnyMouseDown() && !input_.anything_held();
}

void Menu::handle(const SDL_Event& e) {
    idle_cursor_.event(e);
    // (A stick or wheel that trembles where it rests isn't somebody at the menu.)
    if (open_ && !(e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && std::abs(static_cast<int>(e.gaxis.value)) <= 8000) &&
        !(e.type == SDL_EVENT_JOYSTICK_AXIS_MOTION && std::abs(static_cast<int>(e.jaxis.value)) <= 8000) && e.type != SDL_EVENT_JOYSTICK_UPDATE_COMPLETE &&
        e.type != SDL_EVENT_GAMEPAD_UPDATE_COMPLETE)
        active_ms_ = SDL_GetTicks();
    if (e.type == SDL_EVENT_LOCALE_CHANGED && input_.settings.display.menu_language == 0) qilin::text::choose_language(0);
    switch (e.type) {
    case SDL_EVENT_FINGER_DOWN:
    case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_CANCELED: finger(e); return;
    // (SDL gives a finger as the mouse too: it would press everything twice.)
    case SDL_EVENT_MOUSE_MOTION:
        if (e.motion.which == SDL_TOUCH_MOUSEID) return;
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (e.button.which == SDL_TOUCH_MOUSEID) return;
        break;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_JOYSTICK_BUTTON_DOWN: touch_last_ = false; break;
    default: break;
    }
    const bool lost_focus = e.type == SDL_EVENT_WINDOW_FOCUS_LOST || e.type == SDL_EVENT_WILL_ENTER_BACKGROUND ||
                            e.type == SDL_EVENT_DID_ENTER_BACKGROUND;
    if (lost_focus) {
        menu_shortcut_.clear();
        preview_input_.clear();
        touch_.release();
        menu_touch_.cancel();
        input_.set_touch({}, 0);
    }
    const bool sync_backend = e.type == SDL_EVENT_MOUSE_BUTTON_UP || e.type == SDL_EVENT_WINDOW_MOUSE_ENTER ||
                              e.type == SDL_EVENT_WINDOW_MOUSE_LEAVE || e.type == SDL_EVENT_WINDOW_FOCUS_GAINED ||
                              e.type == SDL_EVENT_WINDOW_FOCUS_LOST;
    if (ok_ && sync_backend) ImGui_ImplSDL3_ProcessEvent(&e);
    if (ok_ && (e.type == SDL_EVENT_WILL_ENTER_BACKGROUND || e.type == SDL_EVENT_DID_ENTER_BACKGROUND))
        ImGui::GetIO().AddFocusEvent(false);
    if (e.type == SDL_EVENT_GAMEPAD_REMOVED || e.type == SDL_EVENT_GAMEPAD_REMAPPED)
        menu_shortcut_.remove(e.gdevice.which);

    bool pad_shortcut = false;
    if ((e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_GAMEPAD_BUTTON_UP) &&
        (e.gbutton.button == SDL_GAMEPAD_BUTTON_BACK || e.gbutton.button == SDL_GAMEPAD_BUTTON_START)) {
        pad_shortcut = menu_shortcut_.button(e.gbutton.which, e.gbutton.button == SDL_GAMEPAD_BUTTON_START,
                                             e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN, open_,
                                             ok_ && !peek_ && !(open_ && testing_) && !preview_input_.waiting() && input_.focused() &&
                                          (!open_ || (listening_button_ < 0 && input_.listening() != Input::Listen::button)));
    }
    if (ok_) {
        const auto preview_event = preview_input_.update(e, peek_);
        if (preview_event.reveal) {
            peek_ = false;
            auto& io = ImGui::GetIO();
            io.ClearEventsQueue();
            io.ClearInputKeys();
            io.ClearInputMouse();
        }
        if (preview_event.consume) return;
    }
    const bool gamepads_changed = e.type == SDL_EVENT_GAMEPAD_ADDED || e.type == SDL_EVENT_GAMEPAD_REMOVED;
    // (A key held since before the menu or a question came up only repeats: ImGui would take that for a new press, and
    // answer. It makes its own repeats of the keys it has seen pressed.)
    const bool repeated = e.type == SDL_EVENT_KEY_DOWN && e.key.repeat;
    // (Alt+Enter is the window's: ImGui would take it for Enter too, and press the highlighted button with it.)
    const bool alt_enter = e.type == SDL_EVENT_KEY_DOWN && (e.key.key == SDLK_RETURN || e.key.key == SDLK_KP_ENTER) && (e.key.mod & SDL_KMOD_ALT);
    if (!repeated && !alt_enter && ok_ && !sync_backend && (open_ || gamepads_changed || SDL_GetTicks() < hint_until_ || !notices_.empty()))
        ImGui_ImplSDL3_ProcessEvent(&e);
    switch (e.type) {
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        if (ok_) apply_scale();
        break;
    case SDL_EVENT_AUDIO_DEVICE_ADDED:
    case SDL_EVENT_AUDIO_DEVICE_REMOVED:
        if (!e.adevice.recording) sound_devices_loaded_ = false;   // the Game page's list, made again: a headset plugged in shows
        break;
#if !defined(QILIN_IOS)
    case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
        // Moved to another display (dragged there, say), not only by the
        // Display page's list: the next start opens there too.
        if (const char* name = SDL_GetDisplayName(static_cast<SDL_DisplayID>(e.window.data1)); name && *name)
            input_.settings.display.monitor = name;
        break;
#endif
    case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
        if (!whole_screen_always()) input_.settings.display.fullscreen = true;
        break;
    case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
        if (!whole_screen_always()) input_.settings.display.fullscreen = false;
        break;
    case SDL_EVENT_KEY_DOWN:
        if (e.key.repeat) break;
        if (e.key.key == SDLK_F3) {   // the frame-time readout, kept in the settings
            input_.settings.display.performance_overlay = !input_.settings.display.performance_overlay;
            save();
        }
        if (e.key.key == SDLK_F9 && ok_ && !frames_wanted_) {   // a capture of the next frames, for a report
            frames_wanted_ = capture_frames, frames_.clear();
            capture_last_frame_ms_ = capture_last_picture_ms_ = SDL_GetTicks();
        }
        // (Unless the player has F12 as a control.)
        if (e.key.key == SDLK_F12 && ok_ && listening_button_ < 0 && input_.listening() == Input::Listen::none && !key_bound(SDL_SCANCODE_F12)) screenshot();
        if (e.key.key == SDLK_F1) toggle();
        if (open_ && ok_ && (e.key.key == SDLK_PAGEUP || e.key.key == SDLK_PAGEDOWN) && listening_button_ < 0 && !ImGui::GetIO().WantTextInput)
            select_page_ = (page_ + (e.key.key == SDLK_PAGEDOWN ? 1 : 2)) % 3;
#if !defined(QILIN_IOS)   // iPadOS: the whole screen, always
        if (!whole_screen_always() &&
            (e.key.key == SDLK_F11 || ((e.key.key == SDLK_RETURN || e.key.key == SDLK_KP_ENTER) && (e.key.mod & SDL_KMOD_ALT)))) {
            set_fullscreen(!input_.settings.display.fullscreen);
            save();
        }
#endif
        // Escape (or Back: menu_escape_key) opens the menu, or closes it (unless a
        // control is being set: then it gives up waiting for one).
        if (menu_escape_key(e.key.key)) {
            // A drop-down or a text box open: Escape is ImGui's, to close that.
            if (open_ && ok_ && (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) || ImGui::GetIO().WantTextInput)) break;
            if (open_ && (input_.listening() != Input::Listen::none || measuring_)) {
                input_.stop_listening();
                listening_button_ = -1;
                finding_wheel_ = false;
                measuring_ = false;
                input_.end_wheel_measurement();
            } else {
                toggle();
            }
        }
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: {
        // Back and Start together, as in the other recomps (alone, Back is
        // coin 1 and Start is siren/start; Input holds each back while the
        // other is pressed with it); with the menu open, Start alone closes
        // it too. Not while a control is being set: the press is that control.
        if (!input_.focused()) break;   // a pad used in another window isn't APB's
        if (open_ && !testing_ && listening_button_ < 0 && input_.listening() != Input::Listen::button &&
            (e.gbutton.button == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER || e.gbutton.button == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER)) {
            select_page_ = (page_ + (e.gbutton.button == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER ? 1 : 2)) % 3;
            break;
        }
        if (e.gbutton.button != SDL_GAMEPAD_BUTTON_BACK && e.gbutton.button != SDL_GAMEPAD_BUTTON_START) break;
        if (open_ && (input_.listening() == Input::Listen::button || listening_button_ >= 0)) break;
        if (pad_shortcut) toggle();
        break;
    }
    default: break;
    }
}

TouchArea Menu::touch_area() const {
    int width = 0, height = 0;
    if (!SDL_GetWindowSize(window_, &width, &height) || width <= 0 || height <= 0) return {};
    SDL_Rect safe{};
    if (!SDL_GetWindowSafeArea(window_, &safe) || safe.w <= 0 || safe.h <= 0) safe = {0, 0, width, height};
    return {static_cast<float>(safe.x), static_cast<float>(safe.y), static_cast<float>(safe.w), static_cast<float>(safe.h)};
}

void Menu::place_touch() {
    const TouchArea safe = touch_area();
    if (safe.w <= 0 || safe.h <= 0) return;
    const TouchSettings& s = input_.settings.touch;
    TouchLayout layout = touch_layout(safe, touch_unit(), s.size, s.left_handed);
    move_touch_parts(layout, safe, s.places);
    touch_.place(layout);
}

void Menu::move_part(float x, float y) {
    const TouchArea safe = touch_area();
    if (moving_ >= kTouchPartCount || safe.w <= 0 || safe.h <= 0) return;
    std::string& places = input_.settings.touch.places;
    places = touch_places_with(places, kTouchParts[moving_], (x + grab_x_ - safe.x) / safe.w, (y + grab_y_ - safe.y) / safe.h);
}

void Menu::draw_arranging() {
    place_touch();
    draw_touch(ImGui::GetBackgroundDrawList(), touch_.layout(), true);
    const Area at = safe_area(window_);
    ImGui::SetNextWindowPos(ImVec2(at.WorkPos.x + at.WorkSize.x / 2, at.WorkPos.y + at.WorkSize.y * 0.42f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowBgAlpha(0.75f);
    ImGui::Begin("##arranging", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 14.0f);
    ImGui::TextUnformatted("Drag each control to where your thumb is.");
    ImGui::PopTextWrapPos();
    if (ImGui::Button("Done")) arranging_ = false;
    ImGui::SetItemDefaultFocus();
    if (ImGui::Button("All back to their places")) input_.settings.touch.places.clear();
    const ImVec2 from = ImGui::GetWindowPos(), wide = ImGui::GetWindowSize();
    arranging_window_ = {from.x, from.y, wide.x, wide.y};
    ImGui::End();
    // The mouse; a finger is taken where it lands (finger()).
    if (moving_by_ != 0) return;
    const ImGuiIO& io = ImGui::GetIO();
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) moving_ = kTouchPartCount;
    else if (moving_ < kTouchPartCount) move_part(io.MousePos.x, io.MousePos.y);
    if (!io.WantCaptureMouse && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        moving_ = touch_part_at(touch_.layout(), io.MousePos.x, io.MousePos.y);
        if (moving_ < kTouchPartCount) {
            const TouchSpot part = touch_part(touch_.layout(), moving_);
            grab_x_ = part.x - io.MousePos.x, grab_y_ = part.y - io.MousePos.y;
        }
    }
}

void Menu::finger(const SDL_Event& e) {
    // (A mouse as a finger, which SDL makes on phones; a laptop's touchpad; a pen, which is the mouse too.)
    if (!ok_ || e.tfinger.touchID == SDL_MOUSE_TOUCHID || e.tfinger.touchID == SDL_PEN_TOUCHID) return;
    if (const SDL_TouchDeviceType kind = SDL_GetTouchDeviceType(e.tfinger.touchID);
        kind == SDL_TOUCH_DEVICE_INDIRECT_ABSOLUTE || kind == SDL_TOUCH_DEVICE_INDIRECT_RELATIVE) return;
    int width = 0, height = 0;
    if (!SDL_GetWindowSize(window_, &width, &height)) return;
    const std::uint64_t id = e.tfinger.fingerID, now = SDL_GetTicks();
    const float x = e.tfinger.x * static_cast<float>(width), y = e.tfinger.y * static_cast<float>(height);
    const bool down = e.type == SDL_EVENT_FINGER_DOWN;
    if (down) touch_last_ = true;
    if (open_) {
        if (peek_) {   // a touch comes back from looking at the picture, and presses nothing in the menu
            if (down) peek_ = false;
            return;
        }
        if (arranging_) {   // the controls being moved: the finger holds the one it lands on
            if (id == moving_by_ && !down) {
                if (e.type == SDL_EVENT_FINGER_MOTION) move_part(x, y);
                else moving_ = kTouchPartCount, moving_by_ = 0;
                return;
            }
            const TouchArea& w = arranging_window_;
            if (down && moving_by_ == 0 && !(x >= w.x && x < w.x + w.w && y >= w.y && y < w.y + w.h)) {
                moving_ = touch_part_at(touch_.layout(), x, y);
                if (moving_ == kTouchPartCount) return;
                const TouchSpot part = touch_part(touch_.layout(), moving_);
                moving_by_ = id, grab_x_ = part.x - x, grab_y_ = part.y - y;
                return;
            }
        }
        if (down && listening_button_ >= 0) {   // a control waits for a key or a button: a finger gives it up
            input_.stop_listening();
            listening_button_ = -1;
            return;
        }
        if (down) menu_touch_.down(id, x, y, 10 * touch_unit(), now);
        else if (e.type == SDL_EVENT_FINGER_MOTION) menu_touch_.move(id, x, y);
        else if (e.type == SDL_EVENT_FINGER_UP) menu_touch_.up(id);
        else menu_touch_.cancel();
        return;
    }
    if (down) {
        place_touch();
        touch_.down(id, x, y, now);
    } else if (e.type == SDL_EVENT_FINGER_MOTION) {
        touch_.move(id, x, y);
    } else {
        touch_.up(id, e.type == SDL_EVENT_FINGER_UP, now);
    }
    if (const std::uint32_t pressed = touch_.pressed(); input_.settings.touch.feel && (pressed & ~std::exchange(felt_, pressed))) tap();
    if (touch_.take_settings()) toggle();
    else input_.set_touch(touch_.state(), touch_.take_turn());
}

void Menu::menu_finger_input() {
    menu_step_ = menu_touch_.step(SDL_GetTicks());
    if (!menu_step_.pointer && !menu_step_.leave) return;
    // (After the backend's own frame, which gives the mouse's place: the finger's is the one that counts.)
    ImGuiIO& io = ImGui::GetIO();
    io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
    if (menu_step_.leave) {
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        return;
    }
    io.AddMousePosEvent(menu_step_.x, menu_step_.y);
    io.AddMouseButtonEvent(ImGuiMouseButton_Left, menu_step_.button);
}

void Menu::menu_finger_scroll() {
    if (!menu_step_.scrolls) {
        scroll_window_ = 0;
        return;
    }
    if (!scroll_window_) {
        // The window the finger began on, or the one around it that scrolls (a list is one of its own).
        ImGuiWindow* on = nullptr;
        ImGui::FindHoveredWindowEx(ImVec2(menu_step_.from_x, menu_step_.from_y), false, &on, nullptr);
        while (on && on->ScrollMax.y <= 0 && (on->Flags & ImGuiWindowFlags_ChildWindow)) on = on->ParentWindow;
        if (!on) return;
        scroll_window_ = on->ID;
    }
    if (ImGuiWindow* on = ImGui::FindWindowByID(scroll_window_); on && menu_step_.scroll != 0)
        ImGui::SetScrollY(on, std::clamp(on->Scroll.y - menu_step_.scroll, 0.0f, on->ScrollMax.y));
}

bool Menu::small_button(const char* label) const { return finger_menu_ ? ImGui::Button(label) : ImGui::SmallButton(label); }

// White, on a darker edge so they show over a bright picture; what is held is lit.
void Menu::draw_touch(ImDrawList* to, const TouchLayout& l, bool whole) const {
    const float u = l.unit, solid = static_cast<float>(input_.settings.touch.opacity) / 100.0f;
    const std::uint32_t pressed = touch_.pressed();
    const auto ink = [&](float grey, float alpha) { return ImGui::GetColorU32(ImVec4(grey, grey, grey, alpha * solid)); };
    const float words = std::min(1.0f, solid * 1.6f);   // (a good deal more solid than their buttons)
    const auto held = [&](TouchKey k) { return ((pressed >> static_cast<unsigned>(k)) & 1u) != 0; };
    // A word in the menu's language, no wider than its button.
    const auto label = [&](const TouchSpot& s, const char* english, float size, ImVec4 colour) {
        const std::string text = qilin::text::say(english);
        ImFont* const font = touch_font_ ? touch_font_ : ImGui::GetFont();
        ImVec2 box = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str());
        if (const float room = 2 * s.w - 8 * u; box.x > room) size *= room / box.x, box = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str());
        const ImVec2 from(std::round(s.x - box.x / 2), std::round(s.y - box.y / 2));
        to->AddText(font, size, ImVec2(from.x + u, from.y + u), ImGui::GetColorU32(ImVec4(0, 0, 0, 0.7f * words)), text.c_str());
        colour.w = words;
        to->AddText(font, size, from, ImGui::GetColorU32(colour), text.c_str());
    };
    // Round, or a bar with round ends.
    const auto plate = [&](const TouchSpot& s, ImVec4 fill, bool lit, float corner) {
        const ImVec2 a(s.x - s.w, s.y - s.h), b(s.x + s.w, s.y + s.h);
        fill.w *= solid;
        to->AddRectFilled(a, b, ImGui::GetColorU32(fill), corner);
        to->AddRect(a, b, ink(0, 0.55f), corner, 4.0f * u);
        to->AddRect(a, b, ink(1, lit ? 1.0f : 0.85f), corner, 2.0f * u);
    };
    {   // the settings' cog
        const auto& s = l.at(TouchKey::settings);
        const float v = s.w / 18;   // (it doesn't shrink with the rest)
        const bool lit = held(TouchKey::settings);
        plate(s, lit ? ImVec4(1, 1, 1, 0.5f) : ImVec4(0, 0, 0, 0.35f), lit, s.w);
        for (int k = 0; k < 8; ++k) {
            const float angle = static_cast<float>(k) * 0.7853982f, c = std::cos(angle), n = std::sin(angle);
            to->AddLine(ImVec2(s.x + c * 6 * v, s.y + n * 6 * v), ImVec2(s.x + c * 11 * v, s.y + n * 11 * v), ink(1, 1), 3.6f * v);
        }
        to->AddCircle(ImVec2(s.x, s.y), 6 * v, ink(1, 1), 0, 3.4f * v);
    }
    if (!whole) return;
    struct Key {
        TouchKey key;
        const char* name;
        ImVec4 colour;
        float text;   // its height, where the button is `half` high
        float half;
    };
    static const Key keys[] = {{TouchKey::siren, "Siren", ImVec4(0.45f, 0.68f, 1.0f, 1), 17, 34},
                               {TouchKey::fire, "Fire", ImVec4(1.0f, 0.38f, 0.33f, 1), 17, 34},
                               {TouchKey::coin, "Coin", ImVec4(1.0f, 0.85f, 0.3f, 1), 14, 16}};
    for (const Key& k : keys) {
        const auto& s = l.at(k.key);
        const bool lit = held(k.key);
        plate(s, lit ? ImVec4(k.colour.x, k.colour.y, k.colour.z, 0.75f) : ImVec4(0, 0, 0, 0.35f), lit, std::min(s.w, s.h));
        label(s, k.name, k.text * s.h / k.half, lit ? ImVec4(1, 1, 1, 1) : k.colour);
    }
    {   // the pedal fills from the foot as far as it is pressed
        const auto& s = l.at(TouchKey::gas);
        const float corner = 14 * u, far = static_cast<float>(touch_.state().gas);
        plate(s, ImVec4(0, 0, 0, 0.35f), far > 0, corner);
        if (far > 0) to->AddRectFilled(ImVec2(s.x - s.w, s.y + s.h - 2 * s.h * far), ImVec2(s.x + s.w, s.y + s.h), ink(1, 0.5f), corner);
        label(s, "Gas", 24 * u, ImVec4(1, 1, 1, 1));
    }
    // The wheel, turned as far as the finger has carried it: its rim, three spokes and a mark at its top.
    const auto& w = l.wheel;
    const float faint = touch_.steering() ? 1.0f : 0.7f, rim = w.w - 9 * u;
    const ImVec2 middle(w.x, w.y);
    to->AddCircleFilled(middle, w.w, ink(0, 0.3f * faint));
    const double turn = touch_.angle() * 6.283185307179586;
    const auto way = [&](double angle, float far) {   // (from the top, clockwise)
        return ImVec2(w.x + static_cast<float>(std::sin(turn + angle)) * far, w.y - static_cast<float>(std::cos(turn + angle)) * far);
    };
    for (const double spoke : {1.5707963267948966, 3.141592653589793, 4.71238898038469}) {
        to->AddLine(way(spoke, 16 * u), way(spoke, rim - 15 * u), ink(0, 0.55f * faint), 11 * u);
        to->AddLine(way(spoke, 16 * u), way(spoke, rim - 15 * u), ink(1, 0.75f * faint), 8 * u);
    }
    to->AddCircle(middle, rim, ink(0, 0.55f * faint), 0, 18 * u);
    to->AddCircle(middle, rim, ink(1, 0.75f * faint), 0, 14 * u);
    to->AddCircleFilled(middle, 16 * u, ink(1, 0.75f * faint));
    to->AddLine(way(0, rim - 7 * u), way(0, rim + 7 * u), ImGui::GetColorU32(ImVec4(1.0f, 0.38f, 0.33f, faint * words)), 9 * u);
}

void Menu::touch_section() {
    TouchSettings& s = input_.settings.touch;
    ImGui::SeparatorText("Controls on the screen");
    static constexpr const char* shown[] = {"On phones and tablets, when touched", "Always", "Off"};
    int show = static_cast<int>(s.mode);
    if (ImGui::Combo(labelled("Show them"), &show, shown, 3)) s.mode = static_cast<TouchMode>(show);
    if (touch_device_ && s.mode != TouchMode::always)
        ImGui::TextDisabled("%s", s.mode == TouchMode::off ? "(touch the screen for the settings button alone)" : "(gone while a controller is connected)");
    if (s.mode == TouchMode::off || (!touch_device_ && s.mode != TouchMode::always)) return;
    ImGui::TextWrapped("Turn the wheel with your thumb and take hold again, as often as you like: it has no end. The higher your other thumb is on "
                       "the gas, the further it is pressed. Slide from it onto Siren or Fire to hold both.");
    bool trying = false;
    const auto slider = [&](const char* label, int* value, int least, int most) {
        ImGui::SliderInt(labelled(label), value, least, most, "%d%%", ImGuiSliderFlags_AlwaysClamp);
        trying |= ImGui::IsItemActive();
    };
    slider("Their size", &s.size, TouchSettings::size_least, TouchSettings::size_most);
    slider("How solid they are", &s.opacity, TouchSettings::opacity_least, 100);
    ImGui::SliderInt(labelled("How quickly the wheel turns"), &s.wheel, TouchSettings::wheel_least, TouchSettings::wheel_most, "%d%%", ImGuiSliderFlags_AlwaysClamp);
    trying |= ImGui::Checkbox("Left-handed (steer on the right)", &s.left_handed);
#if defined(__ANDROID__)
    if (ImGui::Checkbox("Feel each press (the phone's motor)", &s.feel) && s.feel) tap();
#endif
    if (ImGui::Button("Move the controls...")) arranging_ = true, moving_ = kTouchPartCount, moving_by_ = 0;
    // Shown over the menu while they change.
    const std::uint64_t now = SDL_GetTicks();
    if (trying) touch_try_until_ = now + 1200;
    if (now < touch_try_until_) {
        place_touch();
        draw_touch(ImGui::GetForegroundDrawList(), touch_.layout(), true);
    } else {
        touch_try_until_ = 0;
    }
}

void Menu::notify(std::string text) {
    // Gone from the window in five seconds, a long one after the time to read it; kept in the log (apb.log) for
    // a bug report: a recovered EEPROM, an audio outage, a controller lost.
    app::log("apb: %s", text.c_str());
    const std::uint64_t until = SDL_GetTicks() + std::max<std::uint64_t>(5000, text.size() * 60);
    notices_.push_back({std::move(text), until});
    if (notices_.size() > 4) notices_.erase(notices_.begin());
}

void Menu::frame(bool away) {
    if (ok_) idle_cursor_.update(window_);
    take_written();
    if (input_.take_mute() && ok_ && !open_) toggle_mute();
    const std::uint64_t now = SDL_GetTicks();
    std::erase_if(notices_, [&](const Notice& n) { return n.until <= now; });
    // Finish partial reports if the game pauses or no readable frame arrives for a second.
    if (ok_ && frames_wanted_) {
        if (open_ || now - capture_last_picture_ms_ >= 1000) {
            capture_stuck_ = !open_ && now - capture_last_frame_ms_ >= 1000;
            if (!open_) {
                if (capture_stuck_) app::log("apb: F9: no new frame for a second: finishing the capture");
                else app::log("apb: F9: no readable frame for a second: finishing the capture");
            }
            if (frames_.empty()) take_capture_frame();
            finish_capture();
            capture_stuck_ = false;
        }
    }
    away = away && !open_;
    // The controls on the screen: by themselves on a phone or tablet while no controller is connected, elsewhere
    // only where the settings ask for them.
    if (ok_ && (touch_device_ || input_.settings.touch.mode == TouchMode::always || touch_.show() != TouchControls::Show::none)) {
        place_touch();
        touch_.update(input_.settings.touch.mode, touch_device_, !input_.devices().empty(), now);
        if (!open_) input_.set_touch(touch_.state(), touch_.take_turn());
    }
    const bool touch = touch_.show() != TouchControls::Show::none && (!open_ || peek_) && !away;
    if (touch_.show() == TouchControls::Show::all) hint_until_ = 0;   // (it has done its work, and lay over the buttons)
    const bool banner = now < banner_until_;
    const bool hint = !open_ && (now < hint_until_ || !notices_.empty() || banner);
    const bool times = !open_ && !away && input_.settings.display.performance_overlay;
    if (!vulkan_backend_ || renderer_.lost()) return;   // (its device is gone: nothing to draw with until another is there)
    if (!ok_ || (!open_ && !hint && !times && !away && !touch) || (open_ && peek_ && !touch)) {
        if (drawing_) {
            renderer_.set_overlay({});
            drawing_ = false;
        }
        return;
    }
    if (!drawing_) {
        renderer_.set_overlay([](void* cmd) {
            if (ImDrawData* data = ImGui::GetDrawData()) ImGui_ImplVulkan_RenderDrawData(data, static_cast<VkCommandBuffer>(cmd));
        });
        drawing_ = true;
    }
    // The controls alone, and nothing about them changed: what was drawn last is drawn again.
    TouchPicture picture;
    if (touch && !open_ && !hint && !times)
        picture = {touch_.layout(), touch_.show(), touch_.pressed(), touch_.state().gas, touch_.angle(), touch_.steering(), input_.settings.touch.opacity};
    if (picture.show != TouchControls::Show::none && picture == touch_drawn_) return;
    touch_drawn_ = picture;
    if ((touch || touch_try_until_ || arranging_) && !touch_font_) {
        auto* const fonts = ImGui::GetIO().Fonts;
        if (fonts->Fonts.empty()) fonts->AddFontDefault();   // (the menu's stays the first)
        touch_font_ = fonts->AddFontDefaultVector();
    }
    // While a control is being set, the press is that control and not the
    // menu's own (Space or a controller's A would press "Set" again, and the
    // d-pad would move away from it).
    {
        ImGuiIO& io = ImGui::GetIO();
        const bool setting = open_ && (input_.listening() == Input::Listen::button || listening_button_ >= 0);
        const ImGuiConfigFlags nav = ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
        io.ConfigFlags = setting ? (io.ConfigFlags & ~nav) : (io.ConfigFlags | nav);
        // Nor while another window has the pad, or the controllers' test shows what is pressed.
        if (!input_.focused() || (open_ && testing_)) io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableGamepad;
    }
    if (!menu_size_shown_) apply_scale();   // (its size set in the menu; between frames, once the slider is let go)
    qilin::text::name_buttons();
    ImGui_ImplVulkan_NewFrame();
    // SDL's ImGui backend shows the cursor again at every NewFrame: not while it is hidden for resting.
    if (idle_cursor_.hidden()) ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    else ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
    ImGui_ImplSDL3_NewFrame();
    menu_finger_input();
    if (peek_ || preview_input_.waiting())
        ImGui::GetIO().BackendFlags &= ~ImGuiBackendFlags_HasGamepad;
    ImGui::NewFrame();
    menu_finger_scroll();
    if (touch) draw_touch(ImGui::GetBackgroundDrawList(), touch_.layout(), touch_.show() == TouchControls::Show::all);
    was_testing_ = std::exchange(testing_, false);   // (live_input says so again: not once another page is shown)
    if (open_ && !peek_ && arranging_) draw_arranging();
    else if (!open_ || !peek_) draw(away, hint, times);
    ImGui::Render();
    if (close_asked_) {
        close_asked_ = false;
        set_open(false);   // saves; the frame already built is still drawn
    }
}

// What frame() shows, between ImGui's NewFrame and Render: the menu, or over the game what of these is on.
void Menu::draw(bool away, bool hint, bool times) {
    const std::uint64_t now = SDL_GetTicks();
    const bool banner = now < banner_until_;
    const Area safe = safe_area(window_);
    const Area* view = &safe;
    if (!open_) {
        if (away) {
            ImGui::SetNextWindowPos(ImVec2(view->WorkPos.x + view->WorkSize.x / 2, view->WorkPos.y + view->WorkSize.y / 2), ImGuiCond_Always,
                                    ImVec2(0.5f, 0.5f));
            // Opaque, with the word itself larger and lit: at 94% the game's
            // own text showed through it, and a player test took the still
            // picture, paused from the first second (started behind another
            // window), for a hang.
            ImGui::SetNextWindowBgAlpha(1.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ImGui::GetFontSize() * 1.5f, ImGui::GetFontSize()));
            ImGui::Begin("##away", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs |
                                                ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings);
            ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.6f);
            ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.2f, 1.0f), "Paused");
            ImGui::PopFont();
#if defined(QILIN_MENU_HANDHELD)
            ImGui::TextUnformatted("Another app is in front");
            ImGui::TextUnformatted("Tap the picture to carry on");
#else
            ImGui::TextUnformatted("Another window is in front");
            ImGui::TextUnformatted("Click the window to carry on");
#endif
            ImGui::End();
            ImGui::PopStyleVar();
        }
        if (hint) {
            ImGui::SetNextWindowPos(ImVec2(view->WorkPos.x + 12, view->WorkPos.y + view->WorkSize.y - 12), ImGuiCond_Always, ImVec2(0, 1));
            ImGui::SetNextWindowBgAlpha(0.6f);
            ImGui::Begin("##hint", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs |
                                                ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings);
            // (A long notice, or a capture's path, is wider than the upright window.)
            ImGui::PushTextWrapPos(std::max(ImGui::GetFontSize() * 8, view->WorkSize.x - 48));
            for (const auto& n : notices_) ImGui::TextUnformatted(n.text.c_str());
            if (banner) ImGui::TextUnformatted(banner_.c_str());   // where F9's capture went, in the hint's place
            else if (now < hint_until_) ImGui::TextUnformatted(hint_text);
            ImGui::PopTextWrapPos();
            ImGui::End();
        }
        if (times) draw_frame_times();
    } else {
        ImGui::SetNextWindowPos(view->WorkPos);
        ImGui::SetNextWindowSize(view->WorkSize);
        ImGui::SetNextWindowBgAlpha(0.88f);
        // set_open(false) clears ImGui's focus, and ImGui focuses a window by itself only when it is new or missed
        // a frame: with no frames between visits the window would open unfocused, and a controller or the keyboard
        // can't move in it (ToyCommander issue 11). So it is focused at the first frame of every visit.
        if (std::exchange(focus_next_, false)) {
            ImGui::SetNextWindowFocus();
            ImGui::SetNavCursorVisible(true);  // (the first press of a controller's A or Enter counts: a hidden highlight takes none)
        }
        ImGui::Begin("Settings", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
        constexpr const char* title = "APB - settings (the game is paused)";
        ImGui::TextUnformatted(title);
        // Close and Quit, top right on every page, as in the other recomps
        // (on a line of their own when the window is too narrow for both:
        // APB's own window is upright, 384 pixels wide at 1x).
        const ImGuiStyle& st = ImGui::GetStyle();
        const float buttons = ImGui::CalcTextSize(close_label).x + ImGui::CalcTextSize("Quit the game").x +
                              4 * st.FramePadding.x + st.ItemSpacing.x;
        const float available = ImGui::GetContentRegionAvail().x;
        const float offset = available - buttons;
        if (offset >= ImGui::GetItemRectMax().x - ImGui::GetCursorScreenPos().x + st.ItemSpacing.x)
            ImGui::SameLine(ImGui::GetCursorPosX() + offset);
        if (ImGui::Button(close_label)) close_asked_ = true;   // closed once the frame is built
        if (available >= buttons) ImGui::SameLine();
        // Asked first: the button sits beside Close, where a controller's press or a slip of the mouse lands, and
        // quitting at once lost what the game hadn't saved (as Captain Toad's).
        if (ImGui::Button("Quit the game")) ImGui::OpenPopup("Quit the game?");
        if (begin_question(window_, "Quit the game?")) {
            ImGui::TextUnformatted("Quit APB? The game in progress ends (high scores are kept).");
            if (ImGui::Button("Keep playing") || ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
                ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false))
                ImGui::CloseCurrentPopup();
            ImGui::SetItemDefaultFocus();  // (the controller's first press keeps playing)
            ImGui::SameLine();
            if (ImGui::Button("Quit")) {
                quit_ = true;
                ImGui::CloseCurrentPopup();
            }
            ImGui::end_question();
        }
        if (!paused_why_.empty()) {
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.2f, 1.0f), "%s", paused_why_.c_str());
            ImGui::PopTextWrapPos();
        }
        ImGui::Separator();
        ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.45f);   // sliders take half; their labels the rest
        ImGui::PushTextWrapPos(0.0f);   // APB's window is upright and narrow: text wraps
        if (ImGui::BeginTabBar("pages")) {
            // Page Up and Page Down, or a controller's shoulder buttons, change page.
            const auto page = [&](int index, const char* name) {
                const bool open = ImGui::BeginTabItem(name, nullptr, select_page_ == index ? ImGuiTabItemFlags_SetSelected : 0);
                if (open) page_ = index;
                return open;
            };
            if (page(0, "Controls")) {
                controls_tab();
                ImGui::EndTabItem();
            }
            if (page(1, "Display")) {
                display_tab();
                ImGui::EndTabItem();
            }
            if (page(2, "Game")) {
                game_tab();
                ImGui::EndTabItem();
            }
            select_page_ = -1;
            ImGui::EndTabBar();
        }
        ImGui::PopTextWrapPos();
        ImGui::PopItemWidth();
        if (banner) ImGui::TextWrapped("%s", banner_.c_str());
        ImGui::End();
    }
}

void Menu::frame_shown(std::uint64_t presented_ns) {
    ++frames_shown_;
    if (last_frame_ns_ && presented_ns > last_frame_ns_)
        frame_times_.add(static_cast<double>(presented_ns - last_frame_ns_) / 1e6);
    last_frame_ns_ = presented_ns;
    if (!ok_ || !frames_wanted_) return;
    capture_last_frame_ms_ = SDL_GetTicks();
    if (!take_capture_frame()) return;
    capture_last_picture_ms_ = SDL_GetTicks();
    if (--frames_wanted_ == 0) finish_capture();
}

bool Menu::take_capture_frame() {
    std::vector<std::uint8_t> rgba;
    std::uint32_t w = 0, h = 0;
    if (!frame_source_ || !frame_source_(rgba, w, h)) return false;
    auto png = host::png_rgb(rgba, w, h);
    if (png.empty()) return false;
    frames_.push_back(std::move(png));
    return true;
}

// captures/capture-<date>-<time>.tar in the data folder: the pictures, the
// log so far, the settings, and what the program knows of the machine (from
// Mario Kart: Double Dash!!'s and Ridge Racer 7's, as Toy Commander has it).
void Menu::finish_pending_capture() {
    if (!frames_wanted_) return;
    finish_capture(true);
}

void Menu::finish_capture(bool exiting) {
    frames_wanted_ = 0;
    std::fflush(nullptr);   // the log, as far as it has got
    // What the capture holds is taken now, on the game's thread; the archive (megabytes, synced to the disk)
    // is written on the file thread, where it held the game's frame for tens of milliseconds and more.
    struct Capture {
        std::filesystem::path folder;
        std::string name;
        std::vector<std::vector<std::uint8_t>> frames;
        std::string settings, controllers, info;
    };
    auto capture = std::make_shared<Capture>();
    capture->folder = qilin::native_path(path_).parent_path();
    capture->name = qilin::host::capture_archive_name();
    capture->frames = std::move(frames_);
    frames_.clear();
    capture->settings = input_.settings.text();
    // The controllers as they are now (each axis's travel, the wheel's and pedal's setup, force feedback): a
    // report about steering or the pedal had only the settings, and needed a second round for these.
    capture->controllers = input_.diagnostics();
    std::string info = std::string(build_line()) + "\n";
    info += "graphics device: " + renderer_.device_name() + (renderer_.driver().empty() ? "" : ", driver " + renderer_.driver()) + "\n";
    const gfx::Config& c = renderer_.config();
    info += strf("internal resolution: 1x (%u x %u, the board's own)\n", static_cast<unsigned>(c.width), static_cast<unsigned>(c.height));
    const auto ft = frame_times_.summary();
    info += strf("frame times: %.1f fps (%.2f ms), 1%% low %.1f, 0.1%% low %.1f, worst %.1f ms over %u frames\n", ft.fps, ft.average_ms,
                 ft.low1_fps, ft.low01_fps, ft.worst_ms, static_cast<unsigned>(ft.frames));
    info += "frames captured: " + std::to_string(capture->frames.size()) +
            (exiting ? " (capture ended when the game closed)\n"
             : open_ ?  " (capture ended while settings paused the game)\n"
             : capture_stuck_ ? " (the game stopped drawing before capture completed)\n"
                              : "\n");
    info += "frames shown so far: " + std::to_string(frames_shown_) + "\n";
    capture->info = std::move(info);
    files_.post([this, capture] {
        const Capture& k = *capture;
        const std::filesystem::path dir = k.folder / "captures";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        const std::filesystem::path file = dir / (k.name + ".tar");
        host::TarWriter tar(file);
        for (std::size_t i = 0; i < k.frames.size(); ++i)
            tar.add(k.name + "/frame_" + std::to_string(i + 1) + ".png", k.frames[i].data(), k.frames[i].size());
        tar.add_text(k.name + "/apb.ini", k.settings);
        tar.add_text(k.name + "/controllers.txt", k.controllers);
#if defined(QILIN_IOS)
        tar.add_text_file(k.name + "/log.txt", k.folder / "log.txt");   // (stderr, there: ios.cpp)
#else
        tar.add_text_file(k.name + "/apb.log", k.folder / "apb.log");   // (crash.hpp's open_log)
#endif
        tar.add_text(k.name + "/info.txt", k.info);
        const bool ok = tar.close();
        std::string banner = ok ? "Captured for a report: " + qilin::utf8_path(file) : "The capture couldn't be written to " + qilin::utf8_path(file);
        app::log("apb: %s", banner.c_str());
        const std::lock_guard hold(written_mutex_);
        written_banner_ = std::move(banner);
    });
}

// The game's own speed (and nothing is missing), the display, or the graphics card or the processor, told apart by how much
// of its time the game worked on the frames. Looked at once a second.
const char* Menu::held_back() {
    const std::uint64_t now = SDL_GetTicks();
    if (looked_ms_ && now - looked_ms_ < 1000) return held_back_;
    looked_ms_ = now;
    const std::uint64_t frames = std::exchange(worked_frames_, 0), worked = std::exchange(worked_ns_, 0);
    std::array<float, 60> samples;
    const auto recent = frame_times_.recent(samples);
    float sum = 0;
    for (const float ms : recent) sum += ms;
    if (open_ || frames < 10 || recent.size() < samples.size() || sum <= 0) return held_back_ = nullptr;
    const double fps = 1000.0 * static_cast<double>(recent.size()) / static_cast<double>(sum);
    double hz = 0;
    (void)display_repeats(window_, input_.settings.display, &hz, !no_vsync);
    if (fps >= game_hz * 0.97) held_back_ = "full speed";
    else if (input_.settings.display.vsync && !no_vsync && hz > 0 && hz < game_hz * 0.97 && fps >= hz * 0.97) held_back_ = "held by the display";
    else held_back_ = static_cast<double>(worked) / 1e6 / static_cast<double>(frames) * fps > 500.0 ? "held by the processor" : "held by the graphics card";
    return held_back_;
}

// F3: how evenly frames reach the screen, at the top left.
void Menu::draw_frame_times() {
    const Area safe = safe_area(window_);
    const Area* view = &safe;
    ImGui::SetNextWindowPos(ImVec2(view->WorkPos.x + 8.0f, view->WorkPos.y + 8.0f), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.55f);
    ImGui::Begin("##frame times", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs |
                                               ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings);
    const auto ft = frame_times_.summary();
    if (ft.frames == 0) {
        ImGui::TextUnformatted("frame times: waiting for frames");
    } else {
        ::ImGui::Text("%.1f fps  %.2f ms", ft.fps, ft.average_ms);
        ImGui::Text("1%% low %.1f  0.1%% low %.1f", ft.low1_fps, ft.low01_fps);
        ImGui::Text("worst %.1f ms", ft.worst_ms);
        if (const char* const by = held_back()) ImGui::TextUnformatted(by);
        // The game makes 60.1 frames a second, as the cabinet did; "match the
        // display" shows each one a whole number of times.
        double hz = 0;
        const int repeats = display_repeats(window_, input_.settings.display, &hz, !no_vsync);
        if (repeats > 1) ImGui::Text("display %.0f Hz: each frame shown %d times", hz, repeats);
        else if (repeats == 1) ImGui::Text("display %.0f Hz: locked", hz);
        else if (hz > 0) ImGui::Text("display %.0f Hz", hz);
        std::array<float, 240> samples;
        const auto recent = frame_times_.recent(samples);
        const float em = ImGui::GetFontSize();   // (sized with the text: the menu's scale, the display's too)
        ImGui::PlotLines("##ft", recent.data(), static_cast<int>(recent.size()), 0, nullptr, 0.0f, 50.0f, ImVec2(em * 15.0f, em * 3.0f));
    }
    ImGui::End();
}

// A question over the page, opened by ImGui::OpenPopup(title): true once, when `yes` is pressed.
bool Menu::asked_first(const char* title, const char* question, const char* keep, const char* yes) {
    bool agreed = false;
    if (!begin_question(window_, title)) return false;
    ImGui::PushTextWrapPos(std::min(ImGui::GetFontSize() * 24.0f, safe_area(window_).WorkSize.x - 2 * ImGui::GetStyle().WindowPadding.x));
    ImGui::TextUnformatted(question);
    ImGui::PopTextWrapPos();
    if (ImGui::Button(keep) || ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false))
        ImGui::CloseCurrentPopup();
    ImGui::SetItemDefaultFocus();   // (the controller's first press changes nothing)
    if (ImGui::Button(yes)) {
        agreed = true;
        ImGui::CloseCurrentPopup();
    }
    ImGui::end_question();
    return agreed;
}

// A gamepad's button as the player knows it: the face buttons as they are marked, the others as on an Xbox pad.
static std::string pad_button_name(SDL_Gamepad* pad, SDL_GamepadButton button) {
    switch (SDL_GetGamepadButtonLabel(pad, button)) {
    case SDL_GAMEPAD_BUTTON_LABEL_A: return "A";
    case SDL_GAMEPAD_BUTTON_LABEL_B: return "B";
    case SDL_GAMEPAD_BUTTON_LABEL_X: return "X";
    case SDL_GAMEPAD_BUTTON_LABEL_Y: return "Y";
    case SDL_GAMEPAD_BUTTON_LABEL_CROSS: return qilin::text::say("Cross");
    case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE: return qilin::text::say("Circle");
    case SDL_GAMEPAD_BUTTON_LABEL_SQUARE: return qilin::text::say("Square");
    case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE: return qilin::text::say("Triangle");
    default: break;
    }
    switch (button) {
    case SDL_GAMEPAD_BUTTON_SOUTH: return "A";
    case SDL_GAMEPAD_BUTTON_EAST: return "B";
    case SDL_GAMEPAD_BUTTON_WEST: return "X";
    case SDL_GAMEPAD_BUTTON_NORTH: return "Y";
    case SDL_GAMEPAD_BUTTON_BACK: return "Back";
    case SDL_GAMEPAD_BUTTON_GUIDE: return "Guide";
    case SDL_GAMEPAD_BUTTON_START: return "Start";
    case SDL_GAMEPAD_BUTTON_LEFT_STICK: return "L3";
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return "R3";
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return "LB";
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return "RB";
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return qilin::text::say("D-pad up");
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return qilin::text::say("D-pad down");
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return qilin::text::say("D-pad left");
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return qilin::text::say("D-pad right");
    default: return std::to_string(static_cast<int>(button) + 1);   // (paddles, a touchpad's press: by number)
    }
}

// The button marked B or Circle, which ends the controllers' test: a Nintendo pad has its B where an Xbox pad has A.
static bool end_button_held(SDL_Gamepad* pad) {
    for (const SDL_GamepadButton button : {SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH}) {
        const SDL_GamepadButtonLabel label = SDL_GetGamepadButtonLabel(pad, button);
        if (label == SDL_GAMEPAD_BUTTON_LABEL_B || label == SDL_GAMEPAD_BUTTON_LABEL_CIRCLE) return SDL_GetGamepadButton(pad, button);
    }
    return SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_EAST);
}

// What the controllers do now: which of the cabinet's controls the player's own bindings press, and each one's sticks,
// triggers, buttons and battery.
void Menu::live_input() {
    // (Shut when it wasn't on show a moment ago, or B was held: found open by the menu's next opening or a return to this
    // page, it would have the controller at once.)
    if (!was_testing_ || test_over_) ::ImGui::SetNextItemOpen(false);
    testing_ = ImGui::TreeNode("Test the controllers");
    if (!testing_ || !was_testing_) ending_ms_ = 0, test_over_ = false;
    if (!testing_) return;
    ImGui::TextDisabled("Hold B (Circle) for a second to end the test. Until then the controller doesn't move the menu.");
    bool ending = false;
    const float r = ImGui::GetFontSize() * 2.0f;
    for (const auto& d : input_.devices()) {
        ::ImGui::TextUnformatted(d.name.c_str());
        int charge = -1;
        if (const SDL_PowerState power = SDL_GetJoystickPowerInfo(d.joystick, &charge); charge >= 0 && power != SDL_POWERSTATE_NO_BATTERY)
            ImGui::TextDisabled(power == SDL_POWERSTATE_CHARGING ? "battery %d%%, charging" : "battery %d%%", charge);
        // The buttons held, by name on a gamepad and by number elsewhere.
        std::string held;
        const auto add = [&](const std::string& name) { held += (held.empty() ? "" : ", ") + name; };
        if (d.gamepad) {
            for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; ++b)
                if (const auto button = static_cast<SDL_GamepadButton>(b); SDL_GetGamepadButton(d.gamepad, button))
                    add(pad_button_name(d.gamepad, button));
            ending = ending || end_button_held(d.gamepad);
        } else {
            for (int b = 0; b < SDL_GetNumJoystickButtons(d.joystick); ++b)
                if (SDL_GetJoystickButton(d.joystick, b)) add(std::to_string(b + 1));
        }
        ::ImGui::TextUnformatted(held.empty() ? "-" : held.c_str());
        ImDrawList* const list = ImGui::GetWindowDrawList();
        const ImU32 rim = ImGui::GetColorU32(ImGuiCol_TextDisabled), mark = ImGui::GetColorU32(ImGuiCol_CheckMark);
        const ImVec2 at = ImGui::GetCursorScreenPos();
        if (d.gamepad) {
            const auto axis = [&](SDL_GamepadAxis a) { return static_cast<float>(SDL_GetGamepadAxis(d.gamepad, a)) / 32767.0f; };
            const float xs[] = {axis(SDL_GAMEPAD_AXIS_LEFTX), axis(SDL_GAMEPAD_AXIS_RIGHTX)}, ys[] = {axis(SDL_GAMEPAD_AXIS_LEFTY), axis(SDL_GAMEPAD_AXIS_RIGHTY)},
                        ts[] = {axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER), axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)};
            for (int k = 0; k < 2; ++k) {
                const ImVec2 centre(at.x + r + static_cast<float>(k) * r * 2.5f, at.y + r);
                list->AddCircle(centre, r, rim);
                list->AddCircle(centre, r * static_cast<float>(controls::Rate{}.deadzone), rim);
                list->AddCircleFilled(ImVec2(centre.x + xs[k] * r, centre.y + ys[k] * r), r * 0.12f, mark);
                const ImVec2 low(at.x + r * 5.2f + static_cast<float>(k) * r * 0.7f, at.y + 2 * r);
                list->AddRectFilled(ImVec2(low.x, low.y - 2 * r * ts[k]), ImVec2(low.x + r * 0.45f, low.y), mark);
                list->AddRect(ImVec2(low.x, at.y), ImVec2(low.x + r * 0.45f, low.y), rim);
            }
            ImGui::Dummy(ImVec2(r * 7.0f, 2 * r));
        } else {
            // A wheel's or pedals' axes, each a line with a mark on it.
            const int axes = std::min(SDL_GetNumJoystickAxes(d.joystick), 8);
            for (int a = 0; a < axes; ++a) {
                const float y = at.y + r * (0.25f + 0.5f * static_cast<float>(a)), x = at.x + r * 3.5f * (1 + static_cast<float>(SDL_GetJoystickAxis(d.joystick, a)) / 32768.0f);
                list->AddLine(ImVec2(at.x, y), ImVec2(at.x + r * 7.0f, y), rim);
                list->AddCircleFilled(ImVec2(x, y), r * 0.12f, mark);
            }
            ImGui::Dummy(ImVec2(r * 7.0f, r * 0.5f * static_cast<float>(axes)));
        }
    }
    if (!ending) ending_ms_ = 0;
    else if (ending_ms_ == 0) ending_ms_ = SDL_GetTicks();
    else if (SDL_GetTicks() - ending_ms_ >= 1000) test_over_ = true;
    ImGui::TextDisabled("A stick resting outside the inner ring drifts.");
    ImGui::TreePop();
}

void Menu::controls_tab() {
    ImGui::SeparatorText("Controllers");
    if (input_.devices().empty()) ImGui::TextDisabled("%s", touch_device_ ? "None connected: touch the screen in the game to play with the controls drawn on it."
                                                                             : "None connected: the keyboard plays the cabinet.");
    for (const std::string& name : input_.refused_pads())
        ImGui::TextWrapped("%s is connected, but this account may not read it: the steam-devices package has the rules that allow it.", name.c_str());
    ImGui::Checkbox("Pause when a controller is disconnected", &input_.settings.pause_controller_lost);
    for (const auto& d : input_.devices()) {
        const int axes = SDL_GetNumJoystickAxes(d.joystick), buttons = SDL_GetNumJoystickButtons(d.joystick);
        if (SDL_IsJoystickHaptic(d.joystick)) ImGui::BulletText("%s (%s; %d axes, %d buttons; force feedback)", d.name.c_str(), Input::type_name(d.type), axes, buttons);
        else ImGui::BulletText("%s (%s; %d axes, %d buttons)", d.name.c_str(), Input::type_name(d.type), axes, buttons);
    }
    if (!input_.devices().empty()) live_input();
    else testing_ = false;
    if (ImGui::Button("Save controller diagnostics")) {
        auto path = qilin::native_path(path_).parent_path() / "controllers.txt";
        const auto utf8 = path.u8string();
        const std::string output(utf8.begin(), utf8.end());
        std::string error;
        if (persist::replace(output, input_.diagnostics(), &error)) notify("Controller report saved: " + output);
        else notify(error);
    }
    touch_section();
    steering_section();
    pedal_section();
    buttons_section();
    ImGui::Separator();
    // Asked first: one press put every control back, with no way to undo it.
    if (ImGui::Button("Back to the defaults")) ImGui::OpenPopup("Controls back to the defaults?");
    if (asked_first("Controls back to the defaults?", "Put every control back to its default? What you set, the wheel's and pedals' setup too, is lost.", "Keep mine",
                    "Back to the defaults##yes")) {
        input_.settings.reset_controls();
        input_.stop_listening();
        input_.end_wheel_measurement();
        measuring_ = finding_wheel_ = false;
        listening_button_ = -1;
        input_.configure();
    }
#if !defined(QILIN_MENU_HANDHELD)
    ImGui::TextDisabled("Escape, F1, F2, F3, F9 and F11 are kept for the program.");
#endif
    ImGui::TextDisabled("%s", keys_text);
}

void Menu::steering_section() {
    ImGui::SeparatorText("Steering");
    auto& s = input_.settings;
    ImGui::TextWrapped("APB's wheel spins freely: the game counts how far it turns, not where it is. The arrow keys and a "
                       "gamepad's left stick and d-pad always steer too.");
    int mode = static_cast<int>(s.steering);
    ImGui::RadioButton("Keys and gamepad only", &mode, 0);
    beside(radio_width("Wheel"));
    ImGui::RadioButton("Wheel", &mode, 1);
    beside(radio_width("Mouse or spinner"));
    ImGui::RadioButton("Mouse or spinner", &mode, 2);
    if (mode != static_cast<int>(s.steering)) {
        measuring_ = false;
        input_.end_wheel_measurement();
        s.steering = static_cast<Steering>(mode);
        input_.configure();
    }

    if (s.steering == Steering::wheel) {
        if (!s.profiles.empty() && ImGui::BeginCombo(labelled("Saved wheel setup"), s.wheel_axis.name.empty() ? "Choose wheel" : s.wheel_axis.name.c_str())) {
            std::string chosen;
            for (const auto& [guid, profile] : s.profiles) {
                const std::string label = (profile.wheel_axis.name.empty() ? qilin::text::say("Wheel " + guid.substr(0, 8)) : profile.wheel_axis.name) + "##" + guid;
                if (::ImGui::Selectable(label.c_str(), guid == s.wheel_axis.device)) chosen = guid;
            }
            ImGui::EndCombo();
            if (!chosen.empty()) {
                s.remember_controls();
                s.select_profile(chosen);
                input_.configure();
            }
        }
        ImGui::TextWrapped("Each bound wheel remembers its calibration, pedals, buttons and friction. Display settings stay shared.");
        ImGui::TextWrapped("A direct-drive wheel that turns freely, with no stop, as the cabinet's does. Wheels that stop at a lock "
                           "(belt or gear driven, such as a Logitech G920) can't drive APB's wheel.");
#if !defined(QILIN_MENU_HANDHELD)   // (MOZA's own angle is Windows' alone)
        int source = s.moza_angle ? 0 : 1;
        ImGui::TextUnformatted("Wheel input");   // above it: the choices are long
        ImGui::SetNextItemWidth(-FLT_MIN);
        static constexpr const char* sources[] = {"MOZA physical angle (Windows SDK)", "Wrapping joystick axis"};
        if (ImGui::Combo("##Wheel input", &source, sources, 2)) {
            s.moza_angle = source == 0;
            measuring_ = false;
            input_.end_wheel_measurement();
            input_.configure();
        }
#endif
        if (s.moza_angle && ImGui::BeginCombo(labelled("Wheel device"), s.wheel_axis.name.empty() ? "Choose the MOZA base" : s.wheel_axis.name.c_str())) {
            for (const auto& d : input_.devices()) {
                if (SDL_GetNumJoystickAxes(d.joystick) == 0) continue;
                ImGui::PushID(static_cast<int>(d.id));
                if (::ImGui::Selectable(d.name.c_str(), s.wheel_axis.device == d.guid)) {
                    s.remember_controls();   // the wheel bound until now keeps its setup
                    s.wheel_axis = Binding{Binding::Kind::axis, d.guid, d.name, 0, 0};
                    input_.configure();
                }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        ImGui::Text("Wheel: %s", s.wheel_axis.describe().c_str());
        beside(ImGui::CalcTextSize("Turn the wheel...").x);
        if (input_.listening() == Input::Listen::wheel) {
            ImGui::TextColored(ImVec4(1, 0.8f, 0.2f, 1), "Turn the wheel...");
        } else if (ImGui::Button("Find it")) {
            measuring_ = false;
            input_.end_wheel_measurement();
            listening_button_ = -1;
            finding_wheel_ = true;
            input_.listen(Input::Listen::wheel);
        }
        if (!s.wheel_axis.empty()) {
            meter("position", input_.read(s.wheel_axis), true);
            ImGui::Text("Dial counts this frame: %+d", input_.last_counts);
        }
        bool changed = false;
        float rotation = static_cast<float>(s.wheel.rotation);
        if (s.moza_angle) {
            ImGui::TextWrapped("%s", input_.moza_status().c_str());
            if (const auto angle = input_.moza_degrees()) ImGui::Text("Physical angle: %.2f degrees", *angle);
        }
        float counts = static_cast<float>(s.wheel.counts_per_turn);
        changed |= ImGui::SliderFloat(labelled("Sensitivity (dial counts per turn)"), &counts, 32, 512, "%.0f", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::Checkbox("Reverse the wheel", &s.wheel.invert);
        if (ImGui::CollapsingHeader("Advanced wheel input", measuring_ ? ImGuiTreeNodeFlags_DefaultOpen : 0)) {
            if (s.moza_angle) {
                ImGui::TextWrapped("Use MOZA SDK 1.0.1.8's MSVC2022-64 MOZA_SDK.dll beside apb.exe, with SDK-enabled Pit House running. "
                                   "This reads physical degrees independently of the joystick axis, which the driver clips.");
                if (ImGui::Button("Retry MOZA connection")) input_.retry_moza();
            } else {
                changed |= ImGui::SliderFloat(labelled("Degrees per reported axis cycle"), &rotation, 90, 10000, "%.0f", ImGuiSliderFlags_AlwaysClamp);
                ImGui::TextWrapped("This calibrates the input scale; it does not limit rotation. The axis must roll from one end to the "
                                   "other as you keep turning. An axis that stops at an end needs a physical-angle source.");
                if (!s.wheel_axis.empty()) {
                    if (!measuring_) {
                        if (ImGui::Button("Measure: turn the wheel one full turn")) {
                            measuring_ = true;
                            input_.begin_wheel_measurement();
                        }
                    } else {
                        const double moved = input_.measured_wheel_travel();
                        ImGui::TextWrapped("Turn the wheel exactly one full turn (360 degrees), then press Done. Moved so far: %.3f", moved);
                        // (Done only once the wheel has moved: a click before did nothing.)
                        ImGui::BeginDisabled(std::abs(moved) <= 0.05);
                        if (ImGui::Button("Done##measure") && std::abs(moved) > 0.05) {
                            rotation = static_cast<float>(std::clamp(720.0 / std::abs(moved), 90.0, 10000.0));
                            changed = true;
                            measuring_ = false;
                            input_.end_wheel_measurement();
                        }
                        ImGui::EndDisabled();
                        ImGui::SameLine();
                        if (ImGui::Button("Cancel##measure")) { measuring_ = false; input_.end_wheel_measurement(); }
                    }
                }
            }
        }
        if (changed) {
            s.wheel.rotation = rotation;
            s.wheel.counts_per_turn = counts;
            input_.configure();
        }
        if (ImGui::SliderInt(labelled("Force feedback: friction (%)"), &s.friction, 0, 100, "%d", ImGuiSliderFlags_AlwaysClamp)) input_.configure();
        for (const auto& d : input_.devices())
            if (d.guid == s.wheel_axis.device && !d.force_status.empty()) ImGui::TextWrapped("%s", d.force_status.c_str());
        ImGui::TextWrapped("The game requests no centring spring and passive friction. Settings in the wheel's own driver can still add a spring or a stop.");
    } else if (s.steering == Steering::mouse) {
        float m = static_cast<float>(s.mouse_counts);
        if (ImGui::SliderFloat(labelled("Dial counts per mouse step"), &m, 0.02f, 4.0f, "%.2f", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp)) s.mouse_counts = m;
        ImGui::TextDisabled("While playing, the mouse is captured; the menu frees it.");
    }
    ImGui::SeparatorText("Gamepad stick, d-pad and arrow keys");
    float stick = static_cast<float>(s.stick_speed);
    if (ImGui::SliderFloat(labelled("Turning speed (dial counts a frame, stick fully over)"), &stick, 0.5f, 8, "%.1f", ImGuiSliderFlags_AlwaysClamp)) {
        s.stick_speed = stick;
        input_.configure();
    }
    float curve = static_cast<float>(s.stick_curve);
    if (ImGui::SliderFloat(labelled("Stick response (1 straight; higher: finer near the centre)"), &curve, 1, 4, "%.1f", ImGuiSliderFlags_AlwaysClamp)) {
        s.stick_curve = curve;
        input_.configure();
    }
    ImGui::TextDisabled("%s", strf("Half way over turns at %.0f%% of full speed. The cabinet's wheel is 160 counts a turn: full speed is %.1f turns a second.",
                                   100 * std::pow((0.5 - 0.15) / 0.85, s.stick_curve), s.stick_speed * 60.1 / 160).c_str());

    // What listening for the wheel found (only when it was the wheel being looked for).
    if (finding_wheel_ && input_.listening() == Input::Listen::none) {
        finding_wheel_ = false;
        if (auto heard = input_.heard(); heard && heard->kind == Binding::Kind::axis) {
            s.remember_controls();   // the wheel bound until now keeps its setup
            s.wheel_axis = *heard;
            s.wheel_axis.value = 0;
            input_.configure();
        }
    }
}

void Menu::pedal_section() {
    ImGui::SeparatorText("Gas pedal");
    auto& s = input_.settings;
    ImGui::TextWrapped("The Up key and a gamepad's right trigger or d-pad up always work. A pedal (or any axis) can be added:");
    ImGui::Text("Pedal: %s", s.pedal_axis.describe().c_str());
    if (input_.listening() == Input::Listen::pedal) {
        const Binding& found = input_.pedal_candidate();
        const auto [rest, far] = input_.pedal_range();
        ImGui::TextColored(ImVec4(1, 0.8f, 0.2f, 1), "Press the pedal all the way down and let it go, then press Done.");
        if (!found.empty()) ImGui::Text("Found %s: released %.3f, floored %.3f", found.describe().c_str(), rest, far);
        ImGui::BeginDisabled(found.empty());   // (until a pedal has moved: a click before did nothing)
        if (ImGui::Button("Done##pedal") && !found.empty()) {
            s.pedal_axis = found;
            s.pedal.released = rest;
            s.pedal.floored = far;
            input_.stop_listening();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Cancel##pedal")) input_.stop_listening();
    } else {
        if (ImGui::Button("Set up a pedal")) {
            listening_button_ = -1;
            finding_wheel_ = false;
            measuring_ = false;
            input_.end_wheel_measurement();
            input_.listen(Input::Listen::pedal);
        }
        if (!s.pedal_axis.empty()) {
            ImGui::SameLine();
            if (ImGui::Button("Remove it")) s.pedal_axis = {};
        }
    }
    if (!s.pedal_axis.empty()) {
        float released = static_cast<float>(s.pedal.released), floored = static_cast<float>(s.pedal.floored);
        float dead = static_cast<float>(s.pedal.deadzone);
        if (ImGui::SliderFloat(labelled("Reading released"), &released, -1, 1, "%.3f", ImGuiSliderFlags_AlwaysClamp)) s.pedal.released = released;
        if (ImGui::SliderFloat(labelled("Reading floored"), &floored, -1, 1, "%.3f", ImGuiSliderFlags_AlwaysClamp)) s.pedal.floored = floored;
        if (ImGui::SliderFloat(labelled("Dead zone at each end"), &dead, 0, 0.2f, "%.2f", ImGuiSliderFlags_AlwaysClamp)) s.pedal.deadzone = dead;
        meter("axis", input_.read(s.pedal_axis), true);
    }
    meter("gas", input_.last_pedal, false);
}

void Menu::buttons_section() {
    ImGui::SeparatorText("Buttons and coins");
    auto& s = input_.settings;
    // The built-in keys by where they sit, named as the keyboard's layout names them (an AZERTY
    // keyboard's key in the US Z key's place is its W).
    const auto key = [](SDL_Scancode sc) { return key_label(sc); };
    const std::string defaults[] = {key(SDL_SCANCODE_LCTRL) + ", " + key(SDL_SCANCODE_Z) + ", gamepad A or Start",
                                    key(SDL_SCANCODE_LALT) + ", " + key(SDL_SCANCODE_X) + ", gamepad B",
                                    key(SDL_SCANCODE_SPACE) + ", " + key(SDL_SCANCODE_C) + ", gamepad X",
                                    key(SDL_SCANCODE_5) + ", gamepad Back", key(SDL_SCANCODE_6), key(SDL_SCANCODE_9),
                                    key(SDL_SCANCODE_LEFT) + ", gamepad stick or d-pad left",
                                    key(SDL_SCANCODE_RIGHT) + ", gamepad stick or d-pad right",
                                    key(SDL_SCANCODE_UP) + ", gamepad right trigger or d-pad up", "(none)"};
    // (The last row isn't the cabinet's: the player's own key or button for the sound.)
    constexpr int buttons = static_cast<int>(Button::count), mute = buttons + static_cast<int>(Drive::count), rows = mute + 1;
    // A row's binding: the buttons and coins, then the driving controls (a raw joystick's stick or buttons).
    const auto row = [&](int i) -> Binding& {
        return i == mute ? s.mute : i < buttons ? s.buttons[static_cast<std::size_t>(i)] : s.drive[static_cast<std::size_t>(i - buttons)];
    };
    if (ImGui::BeginTable("buttons", 4, ImGuiTableFlags_RowBg)) {
        // Set widths: with the page's text wrapping, a column sized by what's
        // in it would shrink to a letter's width.
        const ImGuiStyle& st = ImGui::GetStyle();
        ::ImGui::TableSetupColumn("control", ImGuiTableColumnFlags_WidthStretch, 0.9f);
        ::ImGui::TableSetupColumn("built in", ImGuiTableColumnFlags_WidthStretch, 1.8f);
        ::ImGui::TableSetupColumn("yours", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        // (The two buttons beside each other, or one under the other where they'd take too much of the page.)
        const float set = ImGui::CalcTextSize("Set").x + 2 * st.FramePadding.x, clear = ImGui::CalcTextSize("Clear").x + 2 * st.FramePadding.x;
        const float both = set + st.ItemSpacing.x + clear;
        ::ImGui::TableSetupColumn("set", ImGuiTableColumnFlags_WidthFixed, both <= 0.3f * ImGui::GetContentRegionAvail().x ? both : std::max(set, clear));
        for (int i = 0; i < rows; ++i) {
            ImGui::PushID(i);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(i == mute ? "Mute the sound" : i < buttons ? button_names[static_cast<std::size_t>(i)] : drive_names[static_cast<std::size_t>(i - buttons)]);
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", defaults[i].c_str());
            ImGui::TableNextColumn();
            if (listening_button_ == i) ImGui::TextColored(ImVec4(1, 0.8f, 0.2f, 1), "Press it... (Esc: cancel)");
            else if (!row(i).empty()) ImGui::TextUnformatted(row(i).describe().c_str());
            ImGui::TableNextColumn();
            if (small_button("Set")) {
                listening_button_ = i;
                finding_wheel_ = false;
                input_.listen(Input::Listen::button);
            }
            ImGui::SameLine();
            if (small_button("Clear")) row(i) = {};
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (listening_button_ >= 0 && input_.listening() == Input::Listen::none) {
        if (auto heard = input_.heard(); heard && listening_button_ < rows) row(listening_button_) = *heard;
        listening_button_ = -1;
    }
}

void Menu::set_fullscreen(bool fullscreen) {
    if (whole_screen_always()) {   // (the desktop's choice alone: a smaller window would be shown enlarged, blurred)
        input_.settings.display.fullscreen = fullscreen;
        return;
    }
    // Kept only once the system takes it: a switch refused (no display mode, a window
    // manager that won't) left the settings saying full screen, and the next start tried again.
    if (!SDL_SetWindowFullscreen(window_, fullscreen)) {
        app::log("apb: full screen: %s", SDL_GetError());
        return;
    }
    input_.settings.display.fullscreen = fullscreen;
}

void Menu::move_to_display(SDL_DisplayID display) {
    const bool fullscreen = input_.settings.display.fullscreen && !whole_screen_always();
    if (fullscreen) SDL_SetWindowFullscreen(window_, false);
    SDL_SetWindowPosition(window_, static_cast<int>(SDL_WINDOWPOS_CENTERED_DISPLAY(display)),
                          static_cast<int>(SDL_WINDOWPOS_CENTERED_DISPLAY(display)));
    if (fullscreen) SDL_SetWindowFullscreen(window_, true);
    const char* name = SDL_GetDisplayName(display);
    input_.settings.display.monitor = name ? name : "";
}

void Menu::display_tab() {
    DisplaySettings& d = input_.settings.display;
    const auto apply = [&] {
        renderer_.set_scaling(original_display_ ? gfx::Scaling::integer : d.scaling, !original_display_ && d.smooth);
        renderer_.set_effect(original_display_ ? gfx::Effect::none : d.effect, d.scanlines, d.mask);
        renderer_.set_colours(d.colours(original_display_));
        renderer_.set_vsync(d.vsync && !no_vsync);
        renderer_.set_present(d.low_latency, d.variable_refresh);
    };
#if !defined(QILIN_MENU_HANDHELD)   // a phone or tablet: the whole screen, always
    ImGui::SeparatorText("Window");
    bool fullscreen = d.fullscreen;
    if (ImGui::Checkbox("Full screen (F11 or Alt+Enter)", &fullscreen)) set_fullscreen(fullscreen);

    int count = 0;
    SDL_DisplayID* displays = SDL_GetDisplays(&count);
    const SDL_DisplayID current = SDL_GetDisplayForWindow(window_);
    const char* current_name = current ? SDL_GetDisplayName(current) : nullptr;
    if (ImGui::BeginCombo(labelled("Display"), current_name ? current_name : "?")) {
        for (int i = 0; i < count && displays; ++i) {
            const char* name = SDL_GetDisplayName(displays[i]);
            if (::ImGui::Selectable(strf("%s##%u", name ? name : "?", static_cast<unsigned>(displays[i])).c_str(), displays[i] == current))
                move_to_display(displays[i]);
        }
        ImGui::EndCombo();
    }
    SDL_free(displays);
#endif

    ImGui::SeparatorText("Picture");
    bool changed = false;
    if (ImGui::Checkbox("Original", &original_display_)) apply();
    // Original only stands in for the picture's size and look: the rest of
    // the page (vsync, the refresh rate, "Look at the picture", the device)
    // stays available while comparing.
    if (original_display_) {
        ImGui::TextWrapped("Untick Original to use your display settings.");
    } else {
        int scaling = static_cast<int>(d.scaling);
        bool scaling_changed = ImGui::RadioButton("Whole multiples (sharpest)", &scaling, static_cast<int>(gfx::Scaling::integer));
        beside(radio_width("Fit"));
        scaling_changed |= ImGui::RadioButton("Fit", &scaling, static_cast<int>(gfx::Scaling::fit));
        beside(radio_width("Fill the window"));
        scaling_changed |= ImGui::RadioButton("Fill the window", &scaling, static_cast<int>(gfx::Scaling::stretch));
        if (scaling_changed) d.scaling = static_cast<gfx::Scaling>(scaling);
        changed |= scaling_changed;
        {
            // The cabinet's raster, upright: 384 x 512, a 3:4 picture. Wider
            // screens show it pillarboxed: the game keeps its map current only 8 to
            // 16 pixels past the screen's edges, so there is no more to show.
            ImGui::BeginDisabled();
            if (ImGui::BeginCombo(labelled("Aspect ratio"), "3:4 upright (the cabinet's)")) ImGui::EndCombo();
            ImGui::EndDisabled();
            beside(ImGui::CalcTextSize("(an arcade raster: black at the sides on a wide screen)").x);
            ImGui::TextDisabled("(an arcade raster: black at the sides on a wide screen)");
        }
        int effect = static_cast<int>(d.effect);
        bool effect_changed = ImGui::RadioButton("Plain", &effect, static_cast<int>(gfx::Effect::none));
        beside(radio_width("Smoothed pixel art"));
        effect_changed |= ImGui::RadioButton("Smoothed pixel art", &effect, static_cast<int>(gfx::Effect::pixel_art));
        beside(radio_width("CRT television"));
        effect_changed |= ImGui::RadioButton("CRT television", &effect, static_cast<int>(gfx::Effect::crt));
        if (effect_changed) d.effect = static_cast<gfx::Effect>(effect);
        changed |= effect_changed;
        if (d.effect == gfx::Effect::none) {
            // Sharp bilinear takes the place the sister recomps give FSR and SMAA:
            // made for pixel art, it keeps every pixel square and crisp at any scale.
            changed |= ImGui::Checkbox("Sharp bilinear", &d.smooth);
            const char* note = d.scaling == gfx::Scaling::integer ? "(whole multiples are already exact)"
                               : d.smooth                          ? "(even, crisp pixels at any size: only their edges are blended)"
                                                                   : "(off: nearest pixel; some columns come out wider than others)";
            beside(ImGui::CalcTextSize(note).x);
            ImGui::TextDisabled("%s", note);
        } else if (d.effect == gfx::Effect::pixel_art) {
            ImGui::TextDisabled("Edges between colours are drawn as lines instead of steps. Sharpest at Whole multiples.");
        } else {
            int scan = static_cast<int>(std::lround(d.scanlines * 100)), mask = static_cast<int>(std::lround(d.mask * 100));
            if (ImGui::SliderInt(labelled("Scanlines"), &scan, 0, 100, "%d%%", ImGuiSliderFlags_AlwaysClamp)) {
                d.scanlines = static_cast<float>(scan) / 100.0f;
                changed = true;
            }
            if (ImGui::SliderInt(labelled("Phosphor stripes"), &mask, 0, 100, "%d%%", ImGuiSliderFlags_AlwaysClamp)) {
                d.mask = static_cast<float>(mask) / 100.0f;
                changed = true;
            }
            ImGui::TextDisabled("APB's monitor stood upright, so its scanlines run down the screen. They show best at Whole "
                                "multiples, or a large window: they fade out below about two screen pixels per line.");
        }
        if (ImGui::TreeNode("Colours")) {
            const auto percent = [&](const char* label, int& value, int least, int most) {
                changed |= ImGui::SliderInt(labelled(label), &value, least, most, "%d%%", ImGuiSliderFlags_AlwaysClamp);
            };
            percent("Brightness", d.brightness, DisplaySettings::brightness_least, DisplaySettings::brightness_most);
            percent("Contrast", d.contrast, DisplaySettings::brightness_least, DisplaySettings::brightness_most);
            percent("Gamma (higher: lighter shadows)", d.gamma, DisplaySettings::gamma_least, DisplaySettings::gamma_most);
            percent("Saturation", d.saturation, 0, DisplaySettings::saturation_most);
            static constexpr const char* aids[] = {"Off", "Red looks weak", "Green looks weak", "Blue looks weak"};
            int aid = static_cast<int>(d.colour_aid);
            if (ImGui::Combo(labelled("Aid for colour blindness"), &aid, aids, 4)) d.colour_aid = static_cast<gfx::ColourAid>(aid), changed = true;
            if (ImGui::Button("The game's own colours")) {
                d.brightness = d.contrast = d.gamma = d.saturation = 100, d.colour_aid = gfx::ColourAid::off;
                changed = true;
            }
            ImGui::TreePop();
        }
    }
    if (ImGui::Button("Least delay")) {
        d.vsync = false, d.low_latency = true;
        input_.settings.sound.latency_ms = 0;
        changed = true;
    }
    ImGui::TextDisabled("No vsync (the picture may tear) and no extra sound latency.");
    changed |= ImGui::Checkbox("Vsync (off: the lowest latency, may tear)", &d.vsync);
    if (no_vsync) ImGui::TextDisabled("Off for this run: apb was started with --no-vsync.");
    ImGui::BeginDisabled(!d.vsync);
    changed |= ImGui::Checkbox("Low latency (with vsync: at most one frame waiting)", &d.low_latency);
    ImGui::EndDisabled();
#if defined(QILIN_MENU_HANDHELD)
    constexpr const char* latency_note = "(when matched to the display; off: one frame more, steadier on a busy device)";
#else
    constexpr const char* latency_note = "(when matched to the display; off: one frame more, steadier on a busy PC)";
#endif
    beside(ImGui::CalcTextSize(latency_note).x);
    ImGui::TextDisabled("%s", latency_note);
#if defined(QILIN_MENU_HANDHELD)
    ImGui::Checkbox("Frame times", &d.performance_overlay);
#else
    ImGui::Checkbox("Frame times (F3)", &d.performance_overlay);
#endif
    {
        // (Applied once the slider is let go: it would move under the mouse.)
        int size = menu_size_shown_ ? menu_size_shown_ : d.menu_size;
        if (ImGui::SliderInt(labelled("Menu size"), &size, 75, 200, "%d%%", ImGuiSliderFlags_AlwaysClamp)) menu_size_shown_ = size;
        if (menu_size_shown_ && !ImGui::IsItemActive()) d.menu_size = std::exchange(menu_size_shown_, 0);
    }
    if (changed) apply();

    ImGui::SeparatorText("Refresh rate");
#if !defined(QILIN_MENU_HANDHELD)
    if (ImGui::Checkbox("Variable refresh (G-Sync, FreeSync: on in the driver too)", &d.variable_refresh)) apply();
#endif
    const bool vsync_active = d.vsync && !no_vsync;
    if (vsync_active && d.variable_refresh) {
        ImGui::TextDisabled("Each frame is presented as the game makes it, at the cabinet's exact 60.1 Hz: the display follows.");
    } else if (vsync_active) {
        int speed = d.match_display ? 1 : 0;
        bool speed_changed = ImGui::RadioButton("Exact (the cabinet's 60.1 Hz)", &speed, 0);
        beside(radio_width("Match the display (smoothest)"));
        speed_changed |= ImGui::RadioButton("Match the display (smoothest)", &speed, 1);
        if (speed_changed) d.match_display = speed == 1;
        double hz = 0;
        const int repeats = display_repeats(window_, d, &hz, !no_vsync);
        if (d.match_display && !speed_note.empty()) {
            ImGui::TextColored(ImVec4(1, 0.8f, 0.3f, 1), "%s", speed_note.c_str());
        } else if (!d.match_display) {
#if defined(QILIN_MENU_HANDHELD)
            ImGui::TextDisabled("The newest frame is shown at each refresh. On a 60 Hz display one frame in about 600 is skipped, "
                                "as 60.1 doesn't divide into 60.");
#else
            ImGui::TextDisabled("The newest frame is shown at each refresh. On a 60 Hz display one frame in about 600 is skipped, "
                                "as 60.1 doesn't divide into 60; a variable-refresh (FreeSync, G-Sync) display shows every one.");
#endif
        } else if (repeats) {
            const double game_rate = hz / repeats;
            const double off = std::abs(game_rate / game_hz - 1) * 100;
            std::string locked = game_rate < game_hz ? strf("Locked to this display's %.2f Hz: every frame is shown in turn, and the game runs %.2f%% slow.", hz, off)
                                                     : strf("Locked to this display's %.2f Hz: every frame is shown in turn, and the game runs %.2f%% fast.", hz, off);
            if (repeats > 1) locked += strf(" Each frame is shown %d times.", repeats);
            ImGui::TextDisabled("%s", locked.c_str());
        } else {
            ImGui::TextDisabled("%s", strf(hz > 0 ? "This display runs at %.2f Hz, not within 1%% of 60 or a multiple: the exact speed is used."
                                                  : "This display's refresh rate isn't known: the exact speed is used.", hz).c_str());
        }
    } else {
        ImGui::TextDisabled("Without vsync the game always runs at the cabinet's 60.1 frames a second.");
    }
    if (ImGui::Button("Look at the picture")) peek_ = true;
    beside(ImGui::CalcTextSize("(any key or button comes back)").x);
    ImGui::TextDisabled("(any key or button comes back)");
    if (ImGui::Button("Picture back to the defaults")) ImGui::OpenPopup("Picture back to the defaults?");
#if defined(QILIN_MENU_HANDHELD)
    constexpr const char* picture_question = "Put the picture's settings back to their defaults? The graphics device stays as it is.";
#else
    constexpr const char* picture_question = "Put the picture's settings back to their defaults? The window, the display and the graphics device stay as they are.";
#endif
    if (asked_first("Picture back to the defaults?", picture_question,
                    "Keep mine", "Back to the defaults##yes")) {
        const DisplaySettings usual;
        d.scaling = usual.scaling, d.smooth = usual.smooth, d.effect = usual.effect, d.scanlines = usual.scanlines, d.mask = usual.mask;
        d.brightness = usual.brightness, d.contrast = usual.contrast, d.gamma = usual.gamma, d.saturation = usual.saturation, d.colour_aid = usual.colour_aid;
        d.vsync = usual.vsync, d.match_display = usual.match_display, d.low_latency = usual.low_latency, d.variable_refresh = usual.variable_refresh;
        d.performance_overlay = usual.performance_overlay, d.menu_size = usual.menu_size;
        original_display_ = false;
        apply();
    }

    ImGui::SeparatorText("Graphics device");
    const auto& devices = renderer_.devices();
    const std::string chosen = d.gpu.empty() ? "The best one" : d.gpu;
    if (ImGui::BeginCombo(labelled("Device"), chosen.c_str())) {
        if (ImGui::Selectable("The best one", d.gpu.empty())) d.gpu.clear();
        for (const auto& name : devices)
            if (::ImGui::Selectable(name.c_str(), d.gpu == name)) d.gpu = name;
        ImGui::EndCombo();
    }
    ImGui::TextDisabled("In use: %s. A change takes effect the next time the game starts.", renderer_.device_label().c_str());
    if (!d.gpu.empty() && !renderer_.not_chosen().empty()) ImGui::TextWrapped("The one chosen at the start isn't in use: %s.", renderer_.not_chosen().c_str());
    if (!renderer_.refused_devices().empty()) ImGui::TextDisabled("Can't be used: %s", renderer_.refused_devices().c_str());
}

void Menu::game_tab() {
    ImGui::SeparatorText("Sound");
    SoundSettings& sound = input_.settings.sound;
    ImGui::SliderInt(labelled("Volume"), &sound.volume, 0, 100, "%d%%", ImGuiSliderFlags_AlwaysClamp);
    ImGui::Checkbox("Mute (the volume stays as it is)", &sound.muted);
#if !defined(QILIN_MENU_HANDHELD)
    // Off: the game and its sound go on behind another window (attract mode on a second
    // display, say); its controls rest until the window is in front again.
    ImGui::Checkbox("Pause while another window is in front", &input_.settings.pause_unfocused);
    if (!input_.settings.pause_unfocused)
        ImGui::TextDisabled("The game and its sound go on behind other windows; the controls work when it's in front.");
#elif !defined(QILIN_IOS)   // (iPadOS holds an app out of the front by itself)
    ImGui::Checkbox("Pause when another app is in front", &input_.settings.pause_unfocused);
#endif
#if !defined(QILIN_MENU_HANDHELD)
    ImGui::Checkbox("Pause when the computer sleeps or its screen turns off", &input_.settings.pause_asleep);
#endif
    // The playback device: the system's default (followed when it changes), or one by name.
    if (!sound_devices_loaded_) sound_devices_ = AudioOutput::playback_devices(), sound_devices_loaded_ = true;
    const bool unplugged = !sound.device.empty() && std::ranges::find(sound_devices_, sound.device) == sound_devices_.end();
    const std::string shown = sound.device.empty() ? "The system's default" : unplugged ? sound.device + " " + qilin::text::say("(not there: the default plays)") : sound.device;
    if (ImGui::BeginCombo(labelled("Sound device"), shown.c_str())) {
        if (ImGui::Selectable("The system's default", sound.device.empty())) sound.device.clear();
        for (const std::string& name : sound_devices_)
            if (::ImGui::Selectable(name.c_str(), sound.device == name)) sound.device = name;
        ImGui::EndCombo();
    }
    ImGui::TextDisabled("A device that isn't there (unplugged) plays on the system's default.");
    ImGui::SliderInt(labelled("Extra sound latency"), &sound.latency_ms, 0, 200, "%d ms", ImGuiSliderFlags_AlwaysClamp);
#if defined(QILIN_MENU_HANDHELD)
    ImGui::TextDisabled("0 is the quickest. More if the sound crackles (a Bluetooth headset, a busy device); the game adds some by itself for a while when it does.");
#else
    ImGui::TextDisabled("0 is the quickest. More if the sound crackles (a Bluetooth headset, a busy PC); the game adds some by itself for a while when it does.");
#endif
    ImGui::Checkbox("Mono (both sides the same)", &sound.mono);
    ImGui::Checkbox("Night mode", &sound.night);
    ImGui::TextDisabled("(loud moments quieter, quiet ones louder)");
    ImGui::SliderInt(labelled("Balance (left, right)"), &sound.balance, -100, 100, "%d", ImGuiSliderFlags_AlwaysClamp);

    auto language = static_cast<unsigned>(input_.settings.display.menu_language);
    qilin::text::language_list(language);
    input_.settings.display.menu_language = static_cast<int>(language);

    ImGui::SeparatorText("The cabinet");
#if defined(QILIN_MENU_HANDHELD)
    ImGui::Checkbox("Self-test switch", &input_.test_switch);
#else
    ImGui::Checkbox("Self-test switch (F2)", &input_.test_switch);
#endif
    ImGui::TextDisabled("The cabinet's test mode: its own checks and settings. Off again to play.");
    if (ImGui::CollapsingHeader("DIP switches (the operator's coin and game settings)")) {
        // The board's two banks of switches, as an operator set them inside the cabinet. Some are read
        // only as a game starts: they apply from the next game.
        for (const DipSetting& dip : dip_settings) {
            std::uint8_t& bank = dip.bank == 0 ? input_.settings.dsw0 : input_.settings.dsw1;
            const std::uint8_t now = bank & dip.mask;
            const DipChoice* current = nullptr;
            for (int c = 0; c < dip.count; ++c)
                if (dip.choices[static_cast<std::size_t>(c)].value == now) current = &dip.choices[static_cast<std::size_t>(c)];
            if (ImGui::BeginCombo(labelled(dip.name), current ? current->name : strf("0x%02x", static_cast<unsigned>(now)).c_str())) {
                for (int c = 0; c < dip.count; ++c) {
                    const DipChoice& choice = dip.choices[static_cast<std::size_t>(c)];
                    if (ImGui::Selectable(choice.name, &choice == current))
                        bank = static_cast<std::uint8_t>((bank & ~dip.mask) | choice.value);
                }
                ImGui::EndCombo();
            }
        }
        if (ImGui::Button("DIP switches back to the defaults")) input_.settings.dsw0 = input_.settings.dsw1 = 0;
        ImGui::TextDisabled("Some switches are read only as a game starts: a change applies from the next game.");
    }

    if (!eeprom_path.empty()) {
        // The EEPROM as earlier runs found it (persistence.hpp): one chosen
        // here is put back when APB next starts, before the board reads it.
        ImGui::SeparatorText("Earlier high scores");
        if (!copies_loaded_ || ImGui::Button("Refresh the list")) {
            copies_ = persist::eeprom_copies(eeprom_path);
            copies_loaded_ = true;
        }
        if (copies_.empty()) ImGui::TextDisabled("None yet: a copy is kept when APB starts and the high scores have changed since the last one.");
        else ImGui::TextDisabled("The high scores, audits and cabinet settings as APB found them at these starts (the five latest).");
        for (std::size_t i = 0; i < copies_.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::Button("Put back")) {
                std::string error;
                restore_note_ = persist::request_eeprom_restore(eeprom_path, copies_[i].file, &error)
                                    ? "The high scores of " + copies_[i].label + " will be put back the next time APB starts; the present ones join this list."
                                    : error;
                pending_restore_checked_ = false;
            }
            ImGui::SameLine();
            ImGui::TextUnformatted(copies_[i].label.c_str());
            ImGui::PopID();
        }
        if (!restore_note_.empty()) ImGui::TextWrapped("%s", restore_note_.c_str());
        // A copy chosen by mistake can be taken back before the next start puts it back.
        if (!pending_restore_checked_) pending_restore_ = persist::pending_eeprom_restore(eeprom_path), pending_restore_checked_ = true;
        if (!pending_restore_.empty() && ImGui::Button("Don't put them back")) {
            std::string error;
            restore_note_ = persist::cancel_eeprom_restore(eeprom_path, &error) ? "Nothing will be put back: the present high scores stay." : error;
            pending_restore_checked_ = false;
        }
    }

    ImGui::SeparatorText("About");
#if defined(QILIN_MENU_HANDHELD)
    ImGui::TextWrapped("APB QilinRecomp %s: a static recompilation, the game's own code compiled for this device.", QILIN_APP_VERSION);
#else
    ImGui::TextWrapped("APB QilinRecomp %s: a static recompilation, the game's own code compiled for this computer.", QILIN_APP_VERSION);
#endif
    ImGui::TextWrapped("APB: Atari Games, 1987. Graphics: Vulkan. Window, sound and input: SDL3 (zlib). Menu: Dear ImGui (MIT).");
    ImGui::TextWrapped("Settings file: %s", qilin::utf8_path(qilin::usual_name(qilin::native_path(path_))).c_str());
    const auto folder = qilin::usual_name(qilin::native_path(path_).parent_path()).u8string();
    ImGui::TextWrapped("Saves (high scores and audits): %s", std::string(folder.begin(), folder.end()).c_str());
#if !defined(QILIN_MENU_HANDHELD)
    if (ImGui::Button("Open the data folder")) {
        const bool opened = SDL_OpenURL(folder_url(qilin::native_path(path_).parent_path()).c_str());
        about_note_ = opened ? std::string() : "The system couldn't open the folder.";
    }
    beside(ImGui::CalcTextSize("Copy details for a report").x + 2 * ImGui::GetStyle().FramePadding.x);
#endif
    if (ImGui::Button("Copy details for a report"))
        about_note_ = SDL_SetClipboardText(details().c_str()) ? "Copied: paste it into your report." : "The system refused the copy.";
#if defined(QILIN_MENU_HANDHELD)
    constexpr const char* take = "Take a screenshot";
#else
    constexpr const char* take = "Take a screenshot (F12)";
#endif
    beside(ImGui::CalcTextSize(take).x + 2 * ImGui::GetStyle().FramePadding.x);
    if (ImGui::Button(take)) {
        screenshot();
        about_note_ = "The picture goes to the screenshots folder in the data folder.";
    }
    if (!about_note_.empty()) ImGui::TextWrapped("%s", about_note_.c_str());
}

}  // namespace qilin::app
