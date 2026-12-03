// iPadOS and iOS (ios.hpp): QILIN_IOS builds only. After Toy Commander's
// host/src/ios.cpp, with APB's renderer, settings menu and controls.
#include "ios.hpp"

#include "input.hpp"
#include "menu.hpp"
#include "volk.h"

#include <TargetConditionals.h>
#include <execinfo.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <system_error>
#include <vector>

// Vulkan structures are zero-initialised by naming only their sType, as in the renderer.
#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif

// Calls fn(arg) with the stack pointer at `top` (rounded down to 16 bytes),
// and puts the caller's back after it. The frame pointer chain runs on into
// the caller's frame, so backtraces cross over. fn must not throw.
extern "C" int qilin_call_on_stack(void* arg, int (*fn)(void*), void* top);
#if defined(__aarch64__)
asm(R"(
	.text
	.globl _qilin_call_on_stack
	.p2align 2
_qilin_call_on_stack:
	stp x29, x30, [sp, #-16]!
	mov x29, sp
	and x2, x2, #0xfffffffffffffff0
	mov sp, x2
	blr x1
	mov sp, x29
	ldp x29, x30, [sp], #16
	ret
)");
#elif defined(__x86_64__)
asm(R"(
	.text
	.globl _qilin_call_on_stack
	.p2align 4
_qilin_call_on_stack:
	pushq %rbp
	movq %rsp, %rbp
	andq $-16, %rdx
	movq %rdx, %rsp
	callq *%rsi
	movq %rbp, %rsp
	popq %rbp
	retq
)");
#else
#error "no stack switch for this processor (recomp/runtime/app/ios.cpp)"
#endif

namespace qilin::app::ios {

namespace {

SDL_MetalView g_view = nullptr;   // the window's, while the renderer draws on it

// The data folder, as apb.cpp's data_folder() has it on iPadOS.
std::filesystem::path data_folder() { return documents() / "qilin" / "apb"; }

}  // namespace

bool self_test() {
    static const bool on = [] {
        const char* v = std::getenv("QILIN_IOS_SELFTEST");
        return v && *v && *v != '0';
    }();
    return on;
}

std::filesystem::path documents() {
    // An app's HOME is its own container; Documents is made with it.
    const char* home = std::getenv("HOME");
    return std::filesystem::path(home && *home ? home : ".") / "Documents";
}

void start() {
    // The home indicator hidden, and a swipe from any edge kept for the game
    // first (a second swipe goes to the system): SDL's "2". Any way up: APB's
    // picture is upright, and largest with the iPad upright too.
    SDL_SetHint(SDL_HINT_IOS_HIDE_HOME_INDICATOR, "2");
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight Portrait PortraitUpsideDown");
#if TARGET_OS_SIMULATOR
    // The Simulator's Metal (GPU family Apple 2, argument buffers tier 1)
    // aborts in MoltenVK's argument-buffer descriptors at the first
    // vkUpdateDescriptorSets (Toy Commander's finding): MoltenVK binds
    // resources directly there instead. A real iPad keeps MoltenVK's default.
    setenv("MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS", "0", 0);
#endif
    if (!SDL_Init(SDL_INIT_VIDEO)) std::fprintf(stderr, "apb: SDL: %s\n", SDL_GetError());
    std::error_code ec;
    const std::filesystem::path data = data_folder();
    std::filesystem::create_directories(data, ec);
    const char* log = std::getenv("QILIN_LOG");
    if (ec || (log && std::strcmp(log, "console") == 0)) return;
    // Nobody sees an app's stderr or stdout: they go to the data folder, which
    // the Files app shows, for a report. (The self test's too: CI reads it
    // from the Simulator's app container.)
    // (Not freopen: failing, it would close the stream all the same, and
    // every later message would be written to a closed one. The file is
    // opened first, then put under both descriptors; if that can't be done
    // they stay as they were. Billy Hatcher's fix, as Toy Commander's has it.)
    const std::string file = (data / "log.txt").string();
    const int fd = open(file.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_APPEND, 0644);
    if (fd < 0) return;
    std::fflush(stderr);
    std::fflush(stdout);
    if (dup2(fd, STDERR_FILENO) >= 0) std::setvbuf(stderr, nullptr, _IONBF, 0);
    if (dup2(fd, STDOUT_FILENO) >= 0) std::setvbuf(stdout, nullptr, _IOLBF, 0);
    close(fd);
}

bool ask(const char* title, const char* text, const char* yes, const char* no) {
    std::fprintf(stderr, "apb: %s: %s\n", title, text);
    if (self_test()) return false;
    const SDL_MessageBoxButtonData buttons[] = {
        {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, yes},
        {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, no},
    };
    SDL_MessageBoxData box{};
    box.flags = SDL_MESSAGEBOX_INFORMATION;
    box.title = title;
    box.message = text;
    box.numbuttons = 2;
    box.buttons = buttons;
    int pressed = 0;
    if (!SDL_ShowMessageBox(&box, &pressed)) {
        std::fprintf(stderr, "apb: can't show the message: %s\n", SDL_GetError());
        return false;
    }
    return pressed == 1;
}

SDL_Window* open_window(const char* title) {
    // The whole screen (the status bar hidden with it), at the screen's own
    // pixels; its size is the screen's whatever is asked.
    return SDL_CreateWindow(title, 384, 512, SDL_WINDOW_METAL | SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY);
}

void use_metal_surface(SDL_Window* window, gfx::Config& config) {
    config.instance_extensions = {VK_KHR_SURFACE_EXTENSION_NAME, VK_EXT_METAL_SURFACE_EXTENSION_NAME};
    config.create_surface = [window](void* instance) -> std::uint64_t {
        if (!g_view) g_view = SDL_Metal_CreateView(window);
        if (!g_view) {
            std::fprintf(stderr, "apb: can't make a Metal view for the window: %s\n", SDL_GetError());
            return 0;
        }
        VkMetalSurfaceCreateInfoEXT info{VK_STRUCTURE_TYPE_METAL_SURFACE_CREATE_INFO_EXT};
        info.pLayer = static_cast<const CAMetalLayer*>(SDL_Metal_GetLayer(g_view));
        if (!info.pLayer) {
            std::fprintf(stderr, "apb: the window's Metal view has no layer: %s\n", SDL_GetError());
            return 0;
        }
        VkSurfaceKHR surface = VK_NULL_HANDLE;
        if (const VkResult r = vkCreateMetalSurfaceEXT(static_cast<VkInstance>(instance), &info, nullptr, &surface); r != VK_SUCCESS) {
            std::fprintf(stderr, "apb: vkCreateMetalSurfaceEXT failed (VkResult %d)\n", static_cast<int>(r));
            return 0;
        }
        return reinterpret_cast<std::uint64_t>(surface);
    };
}

void close_window_view() {
    if (g_view) SDL_Metal_DestroyView(g_view);
    g_view = nullptr;
}

int run_on_big_stack(int (*body)(void*), void* arg, std::size_t bytes) {
    // A guard region below it: running off the end faults at once.
    constexpr std::size_t kGuard = 64 * 1024;
    bytes = (bytes + kGuard - 1) & ~(kGuard - 1);
    void* p = mmap(nullptr, bytes + kGuard, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (p == MAP_FAILED || mprotect(p, kGuard, PROT_NONE) != 0) {
        std::fprintf(stderr, "apb: can't make the game's stack (%zu MB); running on the main thread's\n", bytes >> 20);
        return body(arg);
    }
    return qilin_call_on_stack(arg, body, static_cast<char*>(p) + kGuard + bytes);
}

namespace {
// The self test's diagnosis (CI's Simulator keeps no crash report): what
// ended the program, with a backtrace.
void say_where(const char* what) {
    std::fprintf(stderr, "QILIN_IOS_SELFTEST: ended by %s\n", what);
    void* frames[64];
    const int n = backtrace(frames, 64);
    backtrace_symbols_fd(frames, n, 2);
}
void on_signal(int sig) {
    say_where(sig == SIGSEGV ? "SIGSEGV" : sig == SIGBUS ? "SIGBUS" : sig == SIGABRT ? "SIGABRT" : sig == SIGILL ? "SIGILL" : sig == SIGTRAP ? "SIGTRAP" : "a signal");
    std::signal(sig, SIG_DFL);
    std::raise(sig);
}
[[noreturn]] void end_self_test(int code) {
    std::fflush(nullptr);
    std::_Exit(code);   // what a quit does: no teardown
}
}  // namespace

void self_test_display() {
    for (int sig : {SIGSEGV, SIGBUS, SIGABRT, SIGILL, SIGTRAP, SIGPIPE}) std::signal(sig, on_signal);
    std::atexit([] { say_where("exit()"); });
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) std::fprintf(stderr, "QILIN_IOS_SELFTEST: no gamepads: %s\n", SDL_GetError());
    SDL_Window* window = open_window("APB");
    if (!window) {
        std::fprintf(stderr, "QILIN_IOS_SELFTEST: no window: %s\n", SDL_GetError());
        end_self_test(1);
    }
    // The renderer as the game makes it (apb.cpp): the board's upright frame.
    gfx::Config config;
    config.width = 384;
    config.height = 512;
    config.upright_tube = true;
    use_metal_surface(window, config);
    int pw = 0, ph = 0;
    SDL_GetWindowSizeInPixels(window, &pw, &ph);
    config.window_width = static_cast<std::uint32_t>(pw);
    config.window_height = static_cast<std::uint32_t>(ph);
    std::fprintf(stderr, "QILIN_IOS_SELFTEST: window %d x %d pixels\n", pw, ph);
    std::string error;
    auto renderer = gfx::Renderer::create(config, &error);
    if (!renderer) {
        std::fprintf(stderr, "QILIN_IOS_SELFTEST: no renderer: %s\n", error.c_str());
        end_self_test(1);
    }
    std::fprintf(stderr, "QILIN_IOS_SELFTEST: drawing with %s\n", renderer->device_name().c_str());
    {
        // The controls and the settings menu (Dear ImGui on MoltenVK): its
        // hint, then the menu itself open for a second.
        auto input = std::make_unique<Input>();
        auto menu = std::make_unique<Menu>(window, *renderer, *input, (data_folder() / "apb.ini").string());
        if (!menu->ok()) {
            std::fprintf(stderr, "QILIN_IOS_SELFTEST: the settings menu couldn't start\n");
            end_self_test(1);
        }
        std::vector<std::uint32_t> grey(static_cast<std::size_t>(config.width) * config.height, 0xff303030u);
        for (int frame = 0; frame < 120; ++frame) {
            SDL_Event e;
            while (SDL_PollEvent(&e)) {
                input->handle(e);
                menu->handle(e);
                if (e.type == SDL_EVENT_QUIT) {
                    std::fprintf(stderr, "QILIN_IOS_SELFTEST: closed at frame %d\n", frame);
                    end_self_test(1);
                }
                if (e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED)
                    renderer->resize_window(static_cast<std::uint32_t>(e.window.data1), static_cast<std::uint32_t>(e.window.data2));
            }
            if (frame == 40) menu->set_open(true);
            if (frame == 100) menu->set_open(false);
            if (frame < 3 || frame % 20 == 0) std::fprintf(stderr, "QILIN_IOS_SELFTEST: frame %d%s\n", frame, menu->is_open() ? " (the menu open)" : "");
            renderer->write_back_buffer(grey.data());
            menu->frame();
            renderer->present();
        }
        std::fprintf(stderr, "QILIN_IOS_SELFTEST: presented %llu frames, %u Vulkan validation errors\n",
                     static_cast<unsigned long long>(renderer->frames_presented()), renderer->validation_errors());
    }
    std::fprintf(stderr, "QILIN_IOS_SELFTEST: passed\n");
    end_self_test(0);
}

}  // namespace qilin::app::ios
