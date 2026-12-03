# Platforms beyond the desktops: the iPad

APB runs on Windows, Linux and macOS from each system's download (the README). This page is the iPad (and iPhone): how a player gets the game there, what the Mac download carries for it, and how the runtime differs on iPadOS. It follows ToyCommander--QilinRecomp's port, whose `docs/platforms.md` has the reasoning behind the route (why a Mac with Xcode is the only sanctioned one) and the Mac launcher's side in full; what differs for APB is said here.

**Status: untested on a real iPad.** CI builds the kit for a device and for the Simulator, links the app from each and runs it in an iPad Simulator without ROMs (below). "What only a real iPad can show" at the end lists what nobody has confirmed.

## The route

1. The player builds the game on a Mac with the macOS download (`APB.app`), from their own ROM folder.
2. **Play on iPad**, on the launcher's Ready screen, compiles the same lifted C++ (`work/gen`, both CPUs') for iPadOS, links it with the iOS kit the app carries, signs it with the player's Apple ID through Xcode, installs it with `devicectl`, and copies the ROM folder into the app's Documents as `Documents/<the folder's name>/`. It needs the full Xcode, an Apple ID added in Xcode, and the iPad connected, trusted and in Developer Mode; the launcher checks each and says what is missing. The launcher is the shared one (`tools/player-kit/launcher/`, `ios_install.cpp`), unchanged: APB's `kit/game.txt` says its input is a folder.
3. With a free Apple ID the app stops opening after 7 days; **Reinstall on iPad** signs and installs it again without rebuilding.

Nothing made from the ROMs is ever distributed: the iPad app exists only on the player's Mac and iPad.

## What a player uses on an iPad

The cabinet has a free-spinning steering wheel, a gas pedal and buttons. On an iPad they are **a controller's**, exactly as on the desktops, or a keyboard's:

| Cabinet | Controller | Keyboard |
|---|---|---|
| Steering wheel | left stick, or d-pad left / right | Left / Right |
| Gas pedal | right trigger, or d-pad up | Up |
| Siren / start | A or Start; X also works | Left Ctrl or Z; Space or C |
| Fire | B | Left Alt or X |
| Coin | Back (Share, View, Create) | 5 |
| Settings menu | Back + Start | Esc or F1 |

- The controller must have both a Back and a Start button (Xbox, PlayStation and current MFi pads do): Back is the coin, and Back + Start opens the menu. A pad with one menu button only can't put a coin in.
- **Nothing on the touch screen plays the game.** A touch is SDL's mouse: it works the settings menu like a click, but the menu is opened from a controller or a keyboard. With neither connected, the game shows its attract mode and a note asking for a controller. Touch controls are later work.
- Steering wheels are not supported on the iPad (SDL sees only what Apple's GameController framework offers there), and wheels that stop at a lock are not supported anywhere. The menu's wheel, pedal and mouse settings are the desktops' and are still shown.
- The picture is upright, as the cabinet's monitor is; the app turns any way up, and the picture is largest with the iPad upright.
- The Files app shows the app's folder (On My iPad, APB): the ROM folder, and `qilin/apb` with `apb.ini` (settings), `eeprom.bin` (high scores, audits, the cabinet's settings) and its history, and `log.txt`, the log of the last start.

## The iOS kit: the contract with the Mac app

The Mac download's app carries it as `Contents/Resources/ios-kit/` (`tools/player-kit/package-ios-kit.sh <version> <out> device`, called by `package-macos.sh` or given to it built as `IOS_KIT`). Without it the launcher shows no "Play on iPad". Its `README-ios.txt` states the same for the launcher.

| Path | What |
|---|---|
| `lib/libapb_ios_kit.a` | One static archive, arm64 devices (`iphoneos` SDK), iOS 16.3 or newer: everything but the lifted code (apb's main program and scheduler, the board, sound with ymfm and MAME's TMS5220, video, the controls and menu, the ROM check, the renderer, SDL3, Dear ImGui, volk, and MoltenVK). Merged by Apple's `libtool` (`tools/player-kit/ios.cmake`). |
| `include/` | The headers the lifted code includes, as the desktop kit's. |
| `build-flags.txt` | `sdk = iphoneos` and `cxxflags = -target arm64-apple-ios16.3 -O2 -DNDEBUG -std=c++23 -w -I$kit/include` (`$kit`: the ios-kit folder; the launcher adds `-Igen`). No `native` line: the code runs on every arm64 device the iOS version runs on. |
| `xcode/` | Toy Commander's project: `QilinGame.xcodeproj` (one target and a shared scheme), `Info.plist` (all four orientations here), `Game.xcconfig` (APB's defaults), `QilinGame.xcconfig`, `app.c`, `Assets.xcassets` (the icon). It takes `QILIN_LIFTED_LIB`, `QILIN_KIT_LIB` and `QILIN_IOS_KIT`. |
| `README-ios.txt`, `VERSION` | The build's steps; the release. |

**iOS 16.3** is the minimum, where Toy Commander's is 16.0: the ROM check (`recomp/src`, part of the app) uses `std::format`, which Apple's libc++ has from iOS 16.3 (as from macOS 13.3, which the desktop tools are built for).

**MoltenVK** is the macOS download's release (v1.4.2): its `MoltenVK-ios.tar`, pinned by SHA-256 in the workflow, the static library from `MoltenVK.xcframework/ios-arm64`, unchanged. Its licences are the macOS download's `LICENSES/MoltenVK`, whose `ABOUT.txt` names the iOS library too. On iOS volk and the Vulkan headers are fetched at the Vulkan SDK 1.4.363.0 tag (the vendored volk predates `VOLK_NAMESPACE`); the desktops keep the vendored ones.

## The game on iPadOS

The same runtime with `QILIN_IOS` (CMake: `-DCMAKE_SYSTEM_NAME=iOS`, `-DCMAKE_OSX_SYSROOT=iphoneos` or `iphonesimulator`, arm64; only the kit's target, `apb_ios_kit`, is built there). Every difference is behind that definition; the desktop builds are unchanged.

- **Start-up.** SDL3's own `main` (`SDL_main.h`, included at the end of `recomp/runtime/app/apb.cpp` on iOS) starts UIKit and calls apb's `main` on the main thread. iOS gives that thread a 1 MB stack, so the game runs on a 16 MB stack of its own on the same thread (`recomp/runtime/app/ios.cpp`, `run_on_big_stack`: a few instructions of assembly switch the stack pointer and back; nothing is thrown across it).
- **The ROMs.** No command line: the one folder in the app's Documents that holds a verified rev 7 set (the 36 files loose in Documents count too; names starting with a dot and the data folder `qilin` are skipped). None, or more than one: a message saying what to do, with "Check again" and "Quit". The folder `apb.ini` remembers isn't used: an app's container moves when it is installed again.
- **Vulkan.** MoltenVK is linked in (an app can't load a library of its own), and it defines every Vulkan function under its own name, which volk's pointers share: on iOS volk is compiled as C++ with `VOLK_NAMESPACE` and given MoltenVK's `vkGetInstanceProcAddr` (`recomp/runtime/gfx/moltenvk.cpp`, `volkInitializeCustom` in `renderer.cpp`). The window's surface is made from SDL's Metal view's layer with `VK_EXT_metal_surface` (`ios.cpp`, `use_metal_surface`), again when the renderer has to make a lost surface anew; SDL's own Vulkan loading is never used.
- **Storage.** `Documents/qilin/apb` is the data folder; the Files app shows Documents (`UIFileSharingEnabled`, `LSSupportsOpeningDocumentsInPlace`) and backups include it. Nobody sees an app's stderr, so stderr and stdout go to `log.txt` there (`QILIN_LOG=console` in the launch environment keeps them on the console). A failure that ends the game is shown in a message first, as on the desktops.
- **Lifecycle.** From SDL's "will enter background" the game is paused as when a desktop window loses the focus (the EEPROM saved, the sound paused) and nothing is drawn: iOS allows no GPU work in the background. Back in front, the swapchain is made again and the game goes on.
- **Display.** The whole screen, any way up, the status bar and the home indicator hidden (a first swipe from an edge is the game's, SDL's hint "2"). The settings menu, the hint and the frame times keep to SDL's safe area; the menu's Window settings (full screen, which display) are hidden, and F11 does nothing.

## CI

`.github/workflows/player-kit-macos.yml`, job `ios-kit` (`macos-15`): MoltenVK's iOS and all-platforms releases fetched and checked; the kit built for a device and for the Simulator; then `tools/player-kit/check-ios-kit.sh`: each kit's layout and archive (arm64 only, MoltenVK and `main` in it), `link_check.cpp` (empty dispatch tables for both CPUs) compiled with `build-flags.txt` and archived as the lifted library, and the app built by the kit's Xcode project, unsigned, for a device and for the Simulator. The Simulator's app is installed on an iPad Simulator and started with `QILIN_IOS_SELFTEST=1`: with no ROMs it must log the no-ROMs message, make MoltenVK's device, present frames and draw the settings menu, then end. The check reads `log.txt` from the Simulator's app container; a fatal signal or `exit()` in the self test logs a backtrace. In the Simulator only, `ios.cpp` sets `MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=0` (Toy Commander's finding: the Simulator's Metal aborts in MoltenVK's argument-buffer descriptors). The `package` job puts the device kit into the app, and `check-macos.sh` checks it there and in `files.txt`.

## What only a real iPad can show

- "Play on iPad" end to end for APB: signing with a player's team, the install, and the ROM folder (36 files in a folder) copied into Documents and found by the game.
- The game itself: both CPUs' lifted code under the 16 MB stack and UIKit, the renderer on an Apple GPU through MoltenVK, the speed (60.1 Hz on a 60 Hz and on a 120 Hz screen, and "Match the display"), sound and speech.
- Controllers: an Xbox, a PlayStation and an MFi pad; that Back and Start both reach the game (iPadOS keeps some presses of the Share and Home buttons for itself) and that Back + Start opens the menu; a keyboard.
- Turning the iPad, the safe area and home indicator, the picture's size each way up.
- The background and foreground cycle (the home screen, Control Centre, a call, the screen locked), and that the high scores are there after the app is closed from the app switcher.
- The Files app showing the app's folder, and a ROM folder put there by hand.
- An iPhone: nothing forbids it, nobody has looked.
