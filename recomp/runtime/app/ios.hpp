// iPadOS and iOS (QILIN_IOS builds only): what the system needs that the
// desktops don't, after Toy Commander's host/include/qilin/host/ios.hpp.
// docs/platforms.md has the design ("The game on iPadOS").
#pragma once

#include <cstddef>
#include <filesystem>

#include <SDL3/SDL.h>

#include "gfx.hpp"

namespace qilin::app::ios {

// First thing in main: SDL's hints for a full-screen game (any way up, the
// home indicator hidden and the screen's edges kept for the game), SDL's
// video (for messages before the window opens), the data folder
// (Documents/qilin/apb) made, and the log (stderr and stdout) moved into it
// as log.txt, unless QILIN_LOG=console.
void start();

// QILIN_IOS_SELFTEST=1 (CI, in the Simulator): the start-up runs as far as
// it can without ROMs, logging instead of showing messages, then opens the
// window and draws with MoltenVK (self_test_display).
bool self_test();

// The app's Documents folder: what the Files app shows as On My iPad, APB.
// The ROM folder goes there.
std::filesystem::path documents();

// A message with two buttons, waited for: true for `yes`. In the self test:
// logged, false.
bool ask(const char* title, const char* text, const char* yes, const char* no);

// The game's window: the whole screen, always, with a Metal view.
SDL_Window* open_window(const char* title);
// The renderer's window surface, made from the window's Metal layer
// (VK_EXT_metal_surface), so SDL never looks for a Vulkan library of its own
// (MoltenVK is linked in). close_window_view after the renderer is gone.
void use_metal_surface(SDL_Window* window, gfx::Config& config);
void close_window_view();

// The main thread's stack is 1 MB on iOS (Linux and macOS give a program 8
// MB), little for the lifted code's large functions, as Toy Commander found
// for its own: runs body(arg) on a stack of
// `bytes` of its own, still on the main thread (UIKit's and SDL's), and
// returns what it returns. body must not throw.
int run_on_big_stack(int (*body)(void*), void* arg, std::size_t bytes);

// The self test's second half: the window, MoltenVK's device, the settings
// menu and a few frames presented. Ends the program: 0 if it passed.
[[noreturn]] void self_test_display();

}  // namespace qilin::app::ios
