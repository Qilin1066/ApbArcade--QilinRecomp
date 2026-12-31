// The settings menu's pages drawn (nowhere: no window, no graphics card) in its five languages at a
// phone's, a tablet's and a computer's size: no row wider than the window, no window past the screen's
// edge or under a phone's cutout. A failure names the size, the language and the page. Built twice:
// qilin_menu_layout_phone_test has QILIN_MENU_HANDHELD, a phone's or tablet's pages.
#include "menu.cpp"

#include <cstring>
#include <functional>
#include <memory>

#include <imgui_internal.h>

namespace qilin::app {

// The renderer, as far as the menu asks it: names, and nothing to draw on.
class NoRenderer final : public gfx::Renderer {
public:
    const std::string& device_name() const override { return name_; }
    const gfx::Config& config() const override { return config_; }
    void clear(const gfx::Rect*, uint32_t, const float[4]) override {}
    void write_back_buffer(const uint32_t*) override {}
    bool present() override { return true; }
    void resize_window(uint32_t, uint32_t) override {}
    void set_scaling(gfx::Scaling, bool) override {}
    void set_effect(gfx::Effect, float, float) override {}
    void set_colours(const gfx::PlayerColours&) override {}
    void set_vsync(bool) override {}
    void set_lock_to_display(bool) override {}
    void set_present(bool, bool) override {}
    bool present_again() override { return true; }
    bool smooth_supported() const override { return true; }
    const std::string& device_label() const override { return name_; }
    const std::string& driver() const override { return driver_; }
    const std::string& refused_devices() const override { return refused_; }
    const std::string& not_chosen() const override { return not_chosen_; }
    const std::vector<std::string>& devices() const override { return devices_; }
    uint64_t frames_presented() const override { return 0; }
    uint32_t back_index() const override { return 0; }
    uint32_t front_index() const override { return 1; }
    void flush() override {}
    gfx::Image read_front_buffer() override { return {}; }
    gfx::Image read_back_buffer() override { return {}; }
    gfx::Image read_output() override { return {}; }
    bool overlay(gfx::Overlay&) const override { return false; }
    void set_overlay(std::function<void(void*)>) override {}
    uint32_t validation_errors() const override { return 0; }

private:
    gfx::Config config_;
    std::string name_ = "NVIDIA GeForce RTX 4070 SUPER", driver_ = "NVIDIA 591.44", refused_ = "Intel HD Graphics 4000 (no Vulkan 1.3)",
                not_chosen_ = "it isn't there";
    std::vector<std::string> devices_{name_, "AMD Radeon RX 9070 XT"};
};

struct Screen {
    const char* name;
    float w, h;  // what the system leaves free (a phone's cutout taken off)
    float dpi;
};

struct MenuLayoutTest {
    int failures = 0, drawn = 0;

    void run(const Screen& screen, unsigned language) {
        NoRenderer renderer;
        Input input;
        input.settings.display.menu_language = static_cast<int>(language);
        Menu menu(nullptr, renderer, input, "C:/Users/Player/Saved Games/qilin/apb/apb.ini");
        qilin::text::choose_language(language);  // (without a window the menu doesn't)
        IMGUI_CHECKVERSION();
        ::ImGui::CreateContext();
        ImGuiIO& io = ::ImGui::GetIO();
        io.IniFilename = nullptr, io.LogFilename = nullptr;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
        io.DisplaySize = ImVec2(screen.w, screen.h);
        base_style() = ::ImGui::GetStyle();
        ImGuiStyle& style = ::ImGui::GetStyle();
#if defined(QILIN_MENU_HANDHELD)
        menu.finger_menu_ = true;
        room_for_fingers(style);
#endif
        style.ScaleAllSizes(1.25f * screen.dpi);
        style.FontScaleMain = 1.25f, style.FontScaleDpi = screen.dpi;
        menu.scale_ = screen.dpi;
        menu.sound_devices_loaded_ = menu.copies_loaded_ = menu.pending_restore_checked_ = true;
        menu.sound_devices_ = {"Headphones (WH-1000XM5)"};
        menu.eeprom_path = "C:/Users/Player/Saved Games/qilin/apb/apb.eeprom";
        menu.copies_ = {{"a", "2026-12-24 18:03:22"}, {"b", "2026-12-23 21:15:02"}};
        menu.speed_note = "Locking didn't hold: this display took 59.9 frames a second, not 60.10. The exact speed is used.";

        // A few frames (a window's size settles over two), then every window's.
        const auto page = [&](const char* name, const std::function<void()>& before, bool away = false, bool hint = false, bool times = false) {
            for (int frame = 0; frame < 6; ++frame) {
                io.DeltaTime = 1.0f / 60;
                ::ImGui::NewFrame();
                if (frame == 1 && before) before();
                if (menu.arranging_) menu.draw_arranging();
                else menu.draw(away, hint, times);
                ::ImGui::Render();
                if (auto* textures = ::ImGui::GetDrawData()->Textures)
                    for (ImTextureData* t : *textures)
                        if (t->Status != ImTextureStatus_OK) t->SetTexID(ImTextureID(1)), t->SetStatus(t->Status == ImTextureStatus_WantDestroy ? ImTextureStatus_Destroyed : ImTextureStatus_OK);
            }
            ++drawn;
            const auto fail = [&](const ImGuiWindow& w, const char* what, float is, float room) {
                std::printf("FAIL %s, %s, %s: %s %s (%.0f of %.0f)\n", screen.name, qilin::text::kLanguages[language - 1].name, name, w.Name, what, double(is), double(room));
                ++failures;
            };
            for (const ImGuiWindow* w : ::ImGui::GetCurrentContext()->Windows) {
                if (!w->Active || w->Hidden) continue;
                if (w->ContentSize.x > w->WorkRect.GetWidth() + 1) fail(*w, "has a row wider than it", w->ContentSize.x, w->WorkRect.GetWidth());
                if (w->Flags & ImGuiWindowFlags_ChildWindow || w->Size.x < 60) continue;
                if (w->Pos.x < -0.5f || w->Pos.x + w->Size.x > screen.w + 0.5f) fail(*w, "is past the screen's side", w->Pos.x + w->Size.x, screen.w);
                if (w->Pos.y < -0.5f || w->Pos.y + w->Size.y > screen.h + 0.5f) fail(*w, "is past the screen's top or foot", w->Pos.y + w->Size.y, screen.h);
            }
        };
        const auto tab = [](int index) {
            return [index] {
                auto& bars = ::ImGui::GetCurrentContext()->TabBars;
                for (int b = 0; b < bars.GetMapSize(); ++b)
                    if (auto* bar = bars.TryGetMapData(b); bar && index < bar->Tabs.Size) ::ImGui::TabBarQueueFocus(bar, &bar->Tabs[index]);
            };
        };
        // Pressed as by a click: `label` on the menu, or on page `index`.
        const auto press = [](const char* label) {
            return [label] { ::ImGui::ActivateItemByID(::ImGui::FindWindowByName("Settings")->GetID(qilin::widgets::named(label).c_str())); };
        };
        const auto press_on = [](int index, const char* label) {
            return [index, label] {
                auto& bars = ::ImGui::GetCurrentContext()->TabBars;
                for (int b = 0; b < bars.GetMapSize(); ++b)
                    if (auto* bar = bars.TryGetMapData(b); bar && index < bar->Tabs.Size)
                        ::ImGui::ActivateItemByID(ImHashStr(qilin::widgets::named(label).c_str(), 0, bar->Tabs[index].ID));
            };
        };
        const auto asked = [&](const char* what) {
            if (::ImGui::GetCurrentContext()->OpenPopupStack.Size != 1) std::printf("FAIL the question didn't open: %s\n", what), ++failures;
            else ::ImGui::ClosePopupToLevel(0, false);
        };
        menu.hint_until_ = SDL_GetTicks() + 60000;
        page("the hint", {}, false, true);
        menu.hint_until_ = 0;
        menu.notices_.push_back({"Xbox Wireless Controller is connected, but this account may not read it: the steam-devices package has the rules that allow it", SDL_GetTicks() + 60000});
        page("a notice", {}, false, true);
        page("another window in front", {}, true);
        page("frame times", {}, false, false, true);
        menu.open_ = true;
        menu.paused_why_ = "The graphics card's driver stopped and was started again. The game goes on where it was.";
        ControlSettings& c = input.settings;
        page("Controls", tab(0));
        page("Controls, back to the defaults", press_on(0, "Back to the defaults"));
        asked("the controls");
        input.settings.touch.mode = TouchMode::always;
        page("Controls, on the screen", {});
        const Binding axis{Binding::Kind::axis, "g", "Thrustmaster T818 Direct Drive", 0, 0};
        c.steering = Steering::wheel, c.wheel_axis = c.pedal_axis = axis;
        c.buttons[0] = {Binding::Kind::key, "", "", SDL_SCANCODE_LSHIFT, 0};
        c.buttons[1] = c.buttons[5] = {Binding::Kind::hat, "g", axis.name, 0, SDL_HAT_RIGHT};
        page("Controls, a wheel", {});
        c.moza_angle = menu.measuring_ = true;
        page("Controls, a MOZA wheel measured", {});
        menu.measuring_ = c.moza_angle = false, c.steering = Steering::mouse, menu.listening_button_ = 2;
        page("Controls, a mouse", {});
        page("Display", tab(1));
        page("Display, back to the defaults", press_on(1, "Picture back to the defaults"));
        asked("the picture");
        input.settings.display.gpu = "AMD Radeon RX 9070 XT", input.settings.display.match_display = true;
        input.settings.display.effect = gfx::Effect::crt;
        page("Display, a cabinet's screen", {});
        page("Display, the colours", press_on(1, "Colours"));
        menu.arranging_ = true;
        menu.touch_.place(touch_layout({0, 0, screen.w, screen.h}, screen.dpi, 100, false));   // (without a window the menu can't)
        page("The controls moved", {});
        menu.arranging_ = false;
        page("Game", tab(2));
        menu.pending_restore_ = "a", menu.restore_note_ = "Nothing will be put back: the present high scores stay.";
        input.settings.sound.device = "Speakers (Realtek High Definition Audio)", input.settings.pause_unfocused = false;
        page("Game, all its lists", [&] {
            for (const char* list : {"DIP switches (the operator's coin and game settings)", "Earlier high scores"}) press_on(2, list)();
        });
        page("Quit?", press("Quit the game"));
        asked("quit");
        ::ImGui::DestroyContext();
    }

    // The menu, just opened, and its question answer the first press of a key or of a controller's button, the question
    // with its first answer, whatever opened it and whatever the mouse did before; what was held as the menu came up
    // presses nothing.
    void first_press() {
        NoRenderer renderer;
        Input input;
        input.settings.display.menu_language = 1;
        Menu menu(nullptr, renderer, input, "C:/Users/Player/Saved Games/qilin/apb/apb.ini");
        qilin::text::choose_language(1);  // (without a window the menu doesn't)
        IMGUI_CHECKVERSION();
        ::ImGui::CreateContext();
        ImGuiIO& io = ::ImGui::GetIO();
        io.IniFilename = nullptr, io.LogFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_HasGamepad;
        io.DisplaySize = ImVec2(1280, 800);
        base_style() = ::ImGui::GetStyle();
        ImGuiStyle& style = ::ImGui::GetStyle();
#if defined(QILIN_MENU_HANDHELD)
        menu.finger_menu_ = true;
        room_for_fingers(style);
#endif
        style.ScaleAllSizes(1.25f * 1.0f);
        style.FontScaleMain = 1.25f, style.FontScaleDpi = 1.0f;
        menu.scale_ = 1.0f;
        menu.sound_devices_loaded_ = menu.copies_loaded_ = menu.pending_restore_checked_ = true;
        menu.sound_devices_ = {"Headphones (WH-1000XM5)"};
        menu.eeprom_path = "C:/Users/Player/Saved Games/qilin/apb/apb.eeprom";
        menu.copies_ = {{"a", "2026-12-24 18:03:22"}, {"b", "2026-12-23 21:15:02"}};
        menu.speed_note = "Locking didn't hold: this display took 59.9 frames a second, not 60.10. The exact speed is used.";

        const ImGuiContext& g = *::ImGui::GetCurrentContext();
        const auto frames = [&](int count) {
            for (; count; --count) {
                io.DeltaTime = 1.0f / 60;
                ::ImGui::NewFrame();
                menu.draw(false, false, false);
                ::ImGui::Render();
                if (auto* textures = ::ImGui::GetDrawData()->Textures)
                    for (ImTextureData* t : *textures)
                        if (t->Status != ImTextureStatus_OK) t->SetTexID(ImTextureID(1)), t->SetStatus(t->Status == ImTextureStatus_WantDestroy ? ImTextureStatus_Destroyed : ImTextureStatus_OK);
            }
        };
        const auto tap = [&](ImGuiKey key) {
            io.AddKeyEvent(key, true), frames(2);
            io.AddKeyEvent(key, false), frames(2);
        };
        const auto click = [&](float x, float y) {
            io.AddMousePosEvent(x, y), frames(2);
            io.AddMouseButtonEvent(0, true), frames(2);
            io.AddMouseButtonEvent(0, false), frames(2);
        };
        const auto visit = [&] {  // as tick() and close() begin and end one
            menu.close_asked_ = menu.quit_ = false;
            ::ImGui::SetWindowFocus(nullptr);
            io.ClearInputKeys(), io.ClearInputMouse();
            menu.focus_next_ = menu.open_ = true;
        };
        const char* const kWays[] = {"the mouse", "the mouse, then moved", "the mouse, then clicked beside", "a key"};
        for (const ImGuiKey press : {ImGuiKey_Enter, ImGuiKey_GamepadFaceDown}) {
            const auto fail = [&](const char* where, const char* what) { std::printf("FAIL %s, %s: %s\n", where, ::ImGui::GetKeyName(press), what), ++failures; };
            for (int way = 0; way < 4; ++way) {
                visit(), frames(4);
                const ImGuiID quit = ::ImGui::FindWindowByName("Settings")->GetID(qilin::widgets::named("Quit the game").c_str());
                if (way == 3) {
                    for (int k = 0; k < 6 && g.NavId != quit; ++k) tap(k % 3 == 2 ? ImGuiKey_UpArrow : ImGuiKey_RightArrow);
                    if (g.NavId == quit) tap(ImGuiKey_Enter);
                } else {
                    bool found = false;  // (its place on the page's first lines, from the right)
                    for (float y = 14; y < 120 && !found; y += 14)
                        for (float x = 1270; x > 300 && !found; x -= 24) io.AddMousePosEvent(x, y), frames(1), found = g.HoveredId == quit;
                    click(io.MousePos.x, io.MousePos.y);
                }
                frames(3);
                if (g.OpenPopupStack.Size != 1) {
                    fail(kWays[way], "the question isn't there");
                    continue;
                }
                if (way == 1) io.AddMousePosEvent(300, 500), frames(2), io.AddMousePosEvent(320, 510), frames(2);
                if (way == 2) {
                    const ImGuiWindow& w = *g.OpenPopupStack[0].Window;
                    click(w.Pos.x + w.Size.x / 2, w.Pos.y + 4), click(5, 795);
                }
                if (!g.NavCursorVisible) fail(kWays[way], "no answer is highlighted");
                tap(press);
                if (menu.quit_) fail(kWays[way], "the first press quits");
                if (g.OpenPopupStack.Size) fail(kWays[way], "the first press does nothing"), ::ImGui::ClosePopupToLevel(0, false);
            }
            click(640, 790);  // (no highlight, as a mouse leaves it)
            visit(), io.AddKeyEvent(press, true), frames(30);
            if (menu.close_asked_ || menu.quit_ || g.OpenPopupStack.Size) fail("held as the menu opens", "it presses something");
            io.AddKeyEvent(press, false), frames(2);
            if (!g.NavCursorVisible || !g.NavId) fail("the menu opened", "nothing is highlighted");
        }
        // The same through the window's events: Enter presses the highlighted button; a held key's repeats and Alt+Enter,
        // which changes the full screen, press nothing.
        input.settings.keep_file = true;  // (nothing is written)
        const bool video = SDL_InitSubSystem(SDL_INIT_VIDEO);
        SDL_Window* window = video ? SDL_CreateWindow("menu", 1280, 800, SDL_WINDOW_HIDDEN) : nullptr;
        if (window && ImGui_ImplSDL3_InitForOther(window)) {
            menu.window_ = window, menu.ok_ = true;
            const auto key = [&](bool down, SDL_Keymod mod, bool repeat) {
                SDL_Event e{};
                e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
                e.key.windowID = SDL_GetWindowID(window);
                e.key.key = SDLK_RETURN, e.key.scancode = SDL_SCANCODE_RETURN, e.key.mod = mod, e.key.down = down, e.key.repeat = repeat;
                menu.handle(e), frames(2);
            };
            const auto press = [&](const char* what, bool expected, SDL_Keymod mod, bool repeat) {
                visit(), frames(4);
                key(true, mod, repeat), key(false, mod, false);
                // (The button highlighted is the one last used: Close, or Quit, which asks.)
                const bool pressed = menu.close_asked_ || menu.quit_ || g.OpenPopupStack.Size;
                if (g.OpenPopupStack.Size) ::ImGui::ClosePopupToLevel(0, false);
                if (pressed != expected) std::printf("FAIL %s in the menu just opened: %s\n", what, expected ? "it presses nothing" : "it presses a button"), ++failures;
            };
            const bool whole = input.settings.display.fullscreen;
            press("Alt+Enter", false, SDL_KMOD_LALT, false);
            if (input.settings.display.fullscreen == whole && !whole_screen_always()) std::printf("FAIL Alt+Enter doesn't change the full screen\n"), ++failures;
            press("Enter held since before", false, SDL_KMOD_NONE, true);
            press("Enter", true, SDL_KMOD_NONE, false);
            menu.ok_ = false, menu.window_ = nullptr;
            ImGui_ImplSDL3_Shutdown();
        } else std::printf("FAIL no window to send keys to: %s\n", SDL_GetError()), ++failures;
        if (window) SDL_DestroyWindow(window);
        if (video) SDL_QuitSubSystem(SDL_INIT_VIDEO);
        ++drawn;
    }
};

}  // namespace qilin::app

int main() {
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");  // (no sound device is asked for)
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    using qilin::app::Screen;
#if defined(QILIN_MENU_HANDHELD)
    // A 2400x1080 phone with its cutout at the left, a 4:3 tablet with its bar at the top, a small tablet.
    constexpr Screen kScreens[] = {{"phone", 2280, 1080, 2.75f}, {"tablet", 2048, 1488, 2.0f}, {"small tablet", 1280, 800, 1.33f}};
#else
    // The game's own upright window, a handheld computer, a large monitor at 150%.
    constexpr Screen kScreens[] = {{"768x1024", 768, 1024, 1.0f}, {"1280x800", 1280, 800, 1.0f}, {"4K", 3840, 2160, 1.5f}};
#endif
    qilin::app::MenuLayoutTest test;
    for (const Screen& screen : kScreens)
        for (unsigned language = 1; language <= qilin::text::kLanguages.size(); ++language) test.run(screen, language);
    test.first_press();
    std::printf("%s: %d pages drawn\n", test.failures ? "FAILED" : "ok", test.drawn);
    return test.failures ? 1 : 0;
}
