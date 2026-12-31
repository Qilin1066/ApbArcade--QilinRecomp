# ApbArcade--QilinRecomp

**Plays on Windows, macOS, Linux, Android and iPad / iPhone (iOS).** The Android app builds the game on the phone itself; the Mac download installs it on your iPad or iPhone.

A static recompilation of **APB — All Points Bulletin** (Atari Games, Atari System 2 arcade hardware, 1987) into portable C++23 with a Vulkan 1.3 renderer, for 64-bit Windows, Linux and macOS on x86-64 or ARM64. Any GPU with a Vulkan 1.3 driver is in scope, down to the Raspberry Pi 4 (Mesa 24.3+). Macs run it through MoltenVK (the game itself runs on macOS 10.15 or later; the download, which builds it with Xcode 16's tools, needs macOS 14.5).

> **No game data is included, and none ever will be.** You need your own complete APB ROM set. The tools read it from a directory you give them.

## Your ROM set

**Expanded ROM support.** Revision 7 (`apb`) is verified. Complete sets for revisions 1–6 (`apb1`–`apb6`), Germany (`apbg`), and France (`apbf`) can be built experimentally. Choose the set you want to play.

**Supported release:** APB — All Points Bulletin **rev 7** (Atari Games, 1987), MAME's `apb` set: 36 files, `136051-1101.5t` and the rest.

**Experimental sets:** the recompiler also accepts complete sets for revisions 1?6 (`apb1` through `apb6`), German (`apbg`) and French (`apbf`). Build from the set you want to play. The runtime checks both CPU programs against that build and stores each alternate set's EEPROM and backups in a subfolder named for the set.

**What to choose:** the folder holding all 36 files for one set, unzipped. For a split set on desktop, extract the parent `apb` and the alternate set into separate folders beside each other, then choose the alternate folder. If a merged extraction puts that folder inside `apb`, you can select it there too. On mobile, copy the shared files into the alternate folder before importing it. A folder containing several complete sets including revision 7 selects revision 7.

**Make one from your own board:** read the cabinet's ROM chips into files named as MAME's set for your revision names them; this repository has no dumping guide of its own.

**Check your ROM set:** `qilin verify <folder>` checks the files against MAME's catalogue. `qilin identify <folder> --json` names the set and reports missing or damaged files. The launcher runs it when you choose the folder.

## Features

### Picture

- **Arcade-exact** — every frame the same as MAME's CPU cores give, at a small fraction of a desktop core
- **A CRT look** — scanlines running down the screen as on the cabinet's upright monitor, with phosphor stripes; or pixel art smoothed into lines
- **Sharp scaling** — whole multiples, fit or fill, in a window or full screen on any display; sharp bilinear at sizes between whole multiples, so every pixel stays square and crisp (made for pixel art, in place of FSR and SMAA)
- **Smooth pacing** — the cabinet's exact 60.1 Hz, or matched to a display near 60 Hz so every frame is shown; variable refresh (G-Sync, FreeSync) and low-latency presenting

### Play

- **Direct-drive wheels** — the cabinet's free-spinning wheel from a MOZA base's physical angle or any wrapping wheel axis, with force-feedback friction and a saved setup for each wheel
- **Any controls** — keyboard and gamepads with no setting up; pedals, spinners, mice, and any button, key or axis on any device
- **Settings menu in the game** — F1, Esc or Back + Start, with Controls, Display and Game pages; the game pauses when you switch away (or goes on behind other windows, a Game page setting)
- **High scores kept safe** — the cabinet's EEPROM saved atomically with a backup, and the last five starts' copies kept for the menu to put one back
- **The cabinet's own switches** — coins, the self-test switch for the game's audits and settings, and the operator's DIP switches (coinage, difficulty, continues) on the Game page
- **Windows, Linux and macOS** — on x86-64 and ARM64 (a Raspberry Pi 4 or 5 included), with a launcher that builds the game from your ROMs; Android phones and tablets (ARM64), with an app that builds it there; and the iPad or iPhone, built and installed from the Mac
- **Your eyes and ears** — brightness, contrast, gamma, saturation and an aid for colour blindness; mute on a key of your choice, mono, balance and a night mode
- **Bug reports in one key** — F9 captures the next pictures, the log and the settings into one file

In F1, tick **Original** to compare the original picture with your current display settings. Untick it to restore your settings.

**Something wrong?** [docs/troubleshooting.md](docs/troubleshooting.md) lists what the launcher and the game say, and what helps.

## Status

The recompiled game runs from attract mode through credited games, with music, speech, saved high scores and a settings menu, and matches MAME's CPU cores frame for frame. It is finished; small improvements may still come.

| Part | State |
|---|---|
| ROM set (36 rev 7 files) | ✅ size and SHA-1 checked (`qilin verify`) |
| T-11 decoder | ✅ agrees with MAME on all 65,536 opcode words: text, length, cycles, traps |
| Board models (memory map, ROM banks, Slapstic 110, palette, interrupts, watchdog, sound latches) | ✅ checked against MAME's definitions |
| Main CPU control flow (`qilin cfg`) | ✅ 27,947 instructions in 805 functions, no seeds; 78% of the fixed ROM and 66% of the 12 code banks are code |
| Main CPU lifter (`qilin lift`) | ✅ all 805 functions; differential test 0 mismatches |
| 6502 sound CPU: decoder, control flow, lifter | ✅ decoder agrees with MAME on all 256 opcodes; 4,742 instructions in 73 functions, all lifted; 0 mismatches |
| ROM coverage (`qilin coverage`) | ✅ T-11 code areas and the 6502 ROM 100% explained, no unknown byte |
| Native game against MAME's cores (`--frame-hashes`) | ✅ every frame identical in attract mode, credited games, self-test and random games of up to an hour |
| Long runs | ✅ 24 random games of an hour each with no unlifted code; about 62× real time on a desktop core; same frames on ARM64 under qemu |
| Video (CPU renderer, shown through Vulkan) | ✅ boot screens, high scores and gameplay; tested on Mesa's software driver with validation |
| Sound: YM2151 (ymfm), two POKEYs, MAME's mixer | ✅ music on coin-up and in the game |
| Speech: TMS5220C | 🔨 the chip speaks in a credited game |
| `apb` player (SDL3 window, input, audio, EEPROM, Dear ImGui menu) | ✅ runs on Windows, Linux and macOS |
| Controls: direct-drive wheels, pedals, gamepads, mice, spinners | 🔨 tested on SDL's virtual wheel and pedals (`qilin_input_tests`, in CI) |

The latest validation record is [`docs/reliability-0.23.md`](docs/reliability-0.23.md).

## Playing

### The downloads: Windows, Linux, macOS

Each release on the [Releases page](https://github.com/Qilin1066/ApbArcade--QilinRecomp/releases) has a download for each system, built and checked by GitHub (`.github/workflows/player-kit*.yml`):

| System | Download | Then |
|---|---|---|
| Windows 10 or 11, 64-bit | `ApbArcade--QilinRecomp-<version>-windows-x64.zip` | unzip it, double-click **`Play APB.exe`** |
| Linux on x86-64 | `ApbArcade--QilinRecomp-<version>-linux-x86_64.tar.gz` | unpack it, double-click **`Play APB`** |
| Linux on ARM64: a Raspberry Pi 4 or 5 with the 64-bit Raspberry Pi OS | `ApbArcade--QilinRecomp-<version>-linux-arm64.tar.gz` | the same |
| macOS 14.5 or newer, Apple silicon or Intel | `ApbArcade--QilinRecomp-<version>-macos.dmg` | drag **APB.app** onto Applications and open it; the first time, allow it with *Open Anyway* in System Settings, Privacy & Security |
| Android 13 or newer, ARM64, Vulkan 1.3 | `ApbArcade--QilinRecomp-<version>-android.apk` | install it, choose your ROM set folder, tap **Build game** (**On Android**, below) |
| iPad or iPhone, iOS 16.3 or newer | through the Mac download | build the game on the Mac, then **Play on iPad** (below) |

`Play APB` asks for your extracted ROM set. It identifies the revision and reports missing or damaged chips (`qilin identify`). The first start builds the game from your ROMs in a few minutes, with the compiler the download brings (LLVM-MinGW on Windows, zig on Linux; on a Mac, Apple's own, which the app offers to install). Then **Play** starts it, and later starts it straight away. The launcher also checks for updates, keeps a desktop shortcut or menu entry, and rebuilds only what changed after an update.

Each download holds everything prebuilt except the game's own code, which is made on your computer from your own ROMs and never distributed; that is why there is no ready-made `apb`. Each README.txt says what the download holds. The launcher (`tools/player-kit/launcher/`) is the one the QilinRecomp projects share, based on the ToyCommander--QilinRecomp launcher, with APB split-set handling (its `LAUNCHER_VERSION` says which); this project gives it `kit/game.txt` (written by `tools/player-kit/games.sh`) and `qilin identify`.

### On an iPad, from the Mac

Once the Mac app has built the game, **Play on iPad** builds it for an iPad (or iPhone) too and installs it there with a copy of your ROM folder. It needs the full Xcode (free from the App Store), your Apple ID added in Xcode's Settings, Accounts (a free one works), and the iPad connected, trusted and in Developer Mode; the app says what is missing. With a free Apple ID the game stops opening after 7 days, and **Reinstall on iPad** signs it again without rebuilding.

On a phone or tablet the game is played **by touch**, with a controller (Xbox, PlayStation or MFi) or with a keyboard. Touch the screen for the cabinet's controls: turn the wheel round and round with one thumb, press the gas with the other (the higher, the further) and slide from it onto Siren or Fire to hold both; the coin and the settings' cog are at the top. Their size, strength, how quickly the wheel turns and a left-handed layout are in the settings menu. A controller takes them away and has the cabinet's wheel, pedal and buttons as in the table below; its Back + Start opens the menu too. The picture is upright as on the cabinet, so it is largest with the iPad upright. Settings, high scores and `log.txt` are in the Files app under On My iPad, APB, `qilin`, `apb`; the ROM folder is beside `qilin`. Steering wheels aren't supported there. [`docs/platforms.md`](docs/platforms.md) has the design.

### On Android

Each release has an Android app, `ApbArcade--QilinRecomp-<version>-android.apk`, that builds the game on the phone or tablet itself from your own ROM set: no PC is needed. It needs Android 13 or newer on ARM64 with a Vulkan 1.3 driver; it is played by touch or with a game controller. Copy the APK to the device and open it to install it (Android asks you to allow installs from the app you opened it with). In the app (APB Arcade), choose the folder holding your unzipped rev 7 ROM set (the 36 files of MAME's `apb`); it is copied into the app and checked. Then **Build game** recompiles and compiles it there, which takes a while on a phone, and **Play** starts it. The game turns with the phone, and its picture is largest held upright. The app is signed with the project's own key, the same for every release, so each new version installs over the last and keeps your build's files. The earlier preview APK (`android-on-device-preview`) was signed differently: uninstall it before installing this one. CI builds the APK and runs its on-device toolchain in an Android emulator before each release (`.github/workflows/android-apk.yml`); like the other downloads it holds none of the game's code.

### From the source on Windows

With Visual Studio 2022 (17.10 or newer, with "Desktop development with C++") and Git installed, in the project's folder:

- **`Play APB.bat`** starts the game. The first time it builds it (15 to 40 minutes), asking for your ROM folder with a folder picker.
- **`Update APB.bat`** gets the latest code, rebuilds only what changed, and starts the game.

Both find Visual Studio's CMake and Git themselves. If something stops, the window stays open with the reason in red. They run `tools/build-apb.ps1 [-RomDir <folder>] [-Run] [-Pull]`.

### From the source on Linux and macOS

```sh
tools/build-apb.sh "/path/to/APB ROMs" --run
```

It needs CMake 3.25 or newer, git (CMake fetches SDL3 with it when the system has none) and a compiler from the table under **Building**. On Debian, Ubuntu or Raspberry Pi OS, SDL3's build needs these too:

```sh
sudo apt install g++-14 cmake git libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxss-dev \
  libxtst-dev libxfixes-dev libxkbcommon-dev libwayland-dev libdecor-0-dev libegl-dev libdrm-dev libgbm-dev \
  libasound2-dev libpulse-dev libudev-dev libdbus-1-dev libusb-1.0-0-dev libvulkan1
```

On a Mac the game draws through MoltenVK, which the build doesn't bring: install it first (`brew install molten-vk`), or the game builds and then can't start.

`apb` remembers the ROM folder, so after the first run it starts with no arguments (on Windows, `build-apb\Release\apb.exe`). Without a verified folder it asks with a folder picker.

### Controls

| Cabinet | Keyboard | Gamepad |
|---|---|---|
| Steering wheel | Left / Right | left stick, or d-pad left / right |
| Gas pedal | Up | right trigger, or d-pad up |
| Siren / start | Left Ctrl or Z; Space or C also work | A or Start; X also works |
| Fire | Left Alt or X | B |
| Coin 1 / coin 2 / service coin | 5 / 6 / 9 | Back (coin 1) |
| Self-test switch | F2 (toggles) | |
| Settings menu (pauses the game) | F1 or Escape | Back + Start (Start alone closes it) |
| Menu pages | Page Up / Page Down | LB / RB |
| Frame times (on/off) | F3 | |
| Capture the next pictures for a bug report | F9 | |
| Full screen (on/off) | F11 or Alt+Enter | |
| Screenshot | F12 | |

F12 saves the picture as a PNG in `screenshots` in the data folder (unless F12 is bound to a control). F9 captures the next four pictures shown, with the log and the settings, in one `.tar` in `captures` in the data folder (below): send it with a bug report. The settings menu has Controls, Display and Game pages. Back counts as a coin only once held for 50 ms without Start, so Back + Start doesn't drop a coin in. Switching away from the window pauses the game and its sound; with **Pause while another window is in front** off (the Game page) they go on, and the controls work again when the window is back in front. **Pause when the computer sleeps** (the Game page) is on; **Pause when a controller is disconnected** (the Controls page) is off until you turn it on. The Game page also opens the data folder and copies the details a bug report needs.

### Wheels, pedals and spinners

The keyboard and gamepads need no setting up; the settings menu sets up everything else. APB's cabinet wheel spins freely, so a PC wheel drives it by how far its angle moves each frame, and it must turn freely too: a direct-drive wheel with no stop. Wheels that stop at a lock (belt or gear driven, such as the Logitech G920) aren't supported. A wheel's input is the **MOZA physical angle** (the R5: physical degrees through your own copy of the optional MOZA SDK 1.0.1.8 DLL on Windows x64; none is bundled) or a **wrapping joystick axis**; plus pedals, any button, key, hat or axis on any device, and a mouse or spinner. Each wheel keeps its own saved profile. See [wheel setup and verification](docs/wheels.md).

A gamepad the game doesn't know: put the community's `gamecontrollerdb.txt` in the data folder (below) or beside the program. On Linux, a controller your account may not read is named on the Controls page; the `steam-devices` package has the rules that allow it.

### Display

The Display page has full screen, the picture's size (whole multiples, fit or fill; between whole multiples, sharp bilinear or nearest pixel), its look (plain, smoothed pixel art, or a CRT with scanlines running down the screen as on the cabinet's upright monitor), vsync, the graphics device, and the speed: exact (the cabinet's 60.1 Hz) or matched to a display near 60 Hz (every frame shown, a fraction of a percent slow). `--no-vsync` and `--gpu N` override the saved choices for one run. The window opens on the display and at the place and size it was last left at (`--scale N`, a whole multiple of the picture, overrides them).

If a start ends before the first picture, the next one leaves other programs' Vulkan overlays (Steam's, RivaTuner's, OBS's and the like) out of the game. The environment variable `QILIN_VULKAN_LAYERS=off` always leaves them out, `=on` never does.

A graphics device that is lost (its driver updated or stopped, a card pulled out) is started again, and the game goes on at the frame it was at. `QILIN_LOSE_DEVICE=FRAME[,FRAME...]` pretends a loss as these frames are presented, to try it.

### Settings and saves

Settings go in `apb.ini` and the EEPROM (high scores, audits, the game's own settings) in `eeprom.bin`, in `%LOCALAPPDATA%\qilin\apb` on Windows, `~/Library/Application Support/qilin/apb` on macOS, and `$XDG_DATA_HOME/qilin/apb` (with no `XDG_DATA_HOME`, `~/.local/share/qilin/apb`) on Linux (on an iPad, the app's own folder in the Files app: `qilin/apb`). Files in the older `%APPDATA%\Qilin\apb` are moved across on the first run. Only one copy of APB runs on the data folder at a time: a second one started on it says so and stops. Settings edited while the game ran are kept as `apb.ini.edited` when the game writes its own. Saves are atomic; the EEPROM is saved every five seconds, on opening the menu and on exit, with the previous save kept as `eeprom.bin.bak` and used if the primary is incomplete. The EEPROM as each of the last five starts found it is kept in `eeprom.bin.history`; the menu's Game page lists them and puts one back at the next start. The game's log is there too (not on an iPad, which keeps `log.txt`): `apb.log` for the last run and `apb.old.log` for the one before.

### Checking real hardware

The maintainer's **`tools/player-kit/Check controls and performance.bat`** (kept out of the downloads), copied into a Windows download folder once `Play APB.exe` has built the game, records a session and collects controller and performance reports and a checklist in a `Hardware checks` folder ([actual-machine capture](docs/profiling.md#actual-machine-capture)). The Linux and macOS READMEs give the same as a command line. From the source, `apb --controller-report FILE` writes the report at exit.

## Building

The whole project (recompiler, runtime and generated code) is C++23. You need CMake 3.25 or newer and one of:

| Compiler | Minimum | Notes |
|---|---|---|
| GCC | 14 | Debian 13 / Raspberry Pi OS (Trixie) and Ubuntu 24.04 (`g++-14`) have it |
| Clang | 19 | Older Clang can't use libstdc++'s `std::expected` |
| Apple Clang | Xcode 16 | |
| MSVC | Visual Studio 2022 17.10 | |

CMake stops with a clear message if the compiler is older. The Vulkan headers and volk are vendored, and Vulkan is loaded at run time. `apb` needs SDL3: CMake uses an installed one, or else fetches release 3.4.20 and links it statically (`-DQILIN_FETCH_SDL3=OFF` never fetches).

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Without lifted code this builds the recompiler, the tests, and the player linked against empty fixtures (a build check, not a playable game). To build the game by hand, lift both CPUs and point CMake at the output:

```sh
build/qilin lift /path/to/roms --out gen
build/qilin lift /path/to/roms --cpu sound --out gen-sound
cmake -S . -B build -DQILIN_GEN_DIR="$PWD/gen" -DQILIN_SOUND_GEN_DIR="$PWD/gen-sound" -DCMAKE_BUILD_TYPE=Release
cmake --build build --target apb qilin_run
build/apb [/path/to/roms] [--scale N] [--no-vsync] [--gpu N] [--mute]
```

`gen/` and `gen-sound/` are gitignored: never commit them. Rev 7 needs no seeds. `--seeds FILE` is still read, for a ROM the analysis doesn't fully cover, with entries from `qilin_refrun --seeds-out`.

CI builds and tests with warnings as errors on Linux x64 (GCC 14 and Clang 19), Linux ARM64 (GCC 14), macOS ARM64 and x64 (the runtime built for macOS 10.15) and Windows x64 (MSVC). The macOS download's workflow also builds the iOS kit for a device and for the Simulator, links the iPad app from each and runs it in an iPad Simulator (`tools/player-kit/check-ios-kit.sh`). The renderer test skips (exit 77) on a machine without Vulkan, but Linux CI requires it to run.

## Using it

```sh
build/qilin --version
build/qilin verify   /path/to/roms                                   # all 36 files, size and SHA-1
build/qilin insns    /path/to/roms --from 8000 --to 8100             # T-11 listing (MAME syntax, cycles)
build/qilin insns    /path/to/roms --banks 3,12 --from 4000 --to 4100
build/qilin cfg      /path/to/roms [--all]                           # control flow from reset, and what it can't follow
build/qilin coverage /path/to/roms [--seeds S] [--reads R] [--list] [--check-seeds F]   # every ROM byte: code, table, data, fill or unknown
build/qilin lift     /path/to/roms --out gen                         # lift to C++
build/qilin insns    /path/to/roms --cpu sound --from 4000 --to 4100 # 6502 listing
build/qilin cfg      /path/to/roms --cpu sound [--all]               # the sound program's control flow
build/qilin lift     /path/to/roms --cpu sound --out gen-sound
```

`qilin_run` runs the game headless with scripted inputs (`--coin`, `--press`, `--pedal`, `--steer`, `--monkey`, `--test-switch`). `--frame-out FRAME:FILE` saves a frame as a PNG (`--look crt:1152x1536` renders it as a window that size would show it, through a look), `--draw 1` draws every frame to measure what video costs, `--wav FILE` records the sound, and `--frame-hashes FILE` writes a hash per frame. Both `qilin_run` and `apb` take `--record FILE` and `--replay FILE` for repeatable inputs ([input recordings](docs/input-movies.md)) and `--profile FILE` to measure frame pacing ([profiling](docs/profiling.md)).

### Differential test

Each lifted function is run against MAME's core from random states, and the registers, flags, cycles and every bus access must match in order.

```sh
build/qilin lift /path/to/roms --out gen
cmake -S . -B build -DQILIN_GEN_DIR="$PWD/gen"
cmake --build build --target qilin_difftest
build/qilin_difftest /path/to/roms [--trials N] [--seed S] [--only 8288]
```

The sound program the same way:

```sh
build/qilin lift /path/to/roms --cpu sound --out gen-sound
cmake -S . -B build -DQILIN_SOUND_GEN_DIR="$PWD/gen-sound"
cmake --build build --target qilin_sound_difftest
build/qilin_sound_difftest /path/to/roms [--trials N] [--seed S] [--only 5066]
```

Current results: T-11 6,440 trials, 5,018 matching runs, 0 mismatches; 6502 4,672 trials, 3,589 matching runs, 0 mismatches. The remaining trials are inconclusive (they don't return, or reach unlifted code or RAM). Without ROMs, `qilin_lifter_check` and `qilin_sound_lifter_check` run both lifters on every instruction form in CI: 148,992 trials (146,125 matching runs) and 23,712 trials, 0 mismatches.

### Gameplay parity checks

With both CPUs lifted, give CMake your ROM folder to enable the ROM tests:

```sh
cmake -S . -B build -DQILIN_GEN_DIR="$PWD/gen" -DQILIN_SOUND_GEN_DIR="$PWD/gen-sound" -DQILIN_ROM_DIR="/path/to/APB ROMs"
cmake --build build --target qilin_run qilin_refrun --config Release --parallel
ctest --test-dir build -C Release -L parity --output-on-failure
```

- Four picture tests (attract mode, a credited game with the pedal and steering held, a repeatable random player, the self-test menus) each compare 6,000 frames, about 100 seconds, between the lifted game and MAME's CPU cores. Each fails on a runner error, missing output or the first differing frame; logs and hashes are in `build/game-parity/`. Both sides use this project's board and video models, so this proves the CPU recompilation and scheduling, not the board, sound or Vulkan output.
- The audio test records a 6,000-frame credited game with synchronous and threaded mixing and requires byte-identical WAVs, speech included (`build/audio-parity/`).
- The recording test records a 6,000-frame random game and replays it, requiring identical frame hashes and WAVs.

No window or Vulkan driver is needed. Leave `QILIN_ROM_DIR` empty for the tests without ROMs.

### Standalone MAME comparison

[`docs/independent-mame.md`](docs/independent-mame.md) compares independently captured pictures and coin audio with MAME 0.264. With MAME's scheduling of the two CPUs (`qilin_run --mame-scheduling`) the pictures and sound commands are identical and audio correlation is 0.9999. With the finer scheduling `apb` uses, the runs drift apart in timing, as two real boards would.

## Layout

| Path | What |
|---|---|
| `recomp/src/` | Recompiler core: `romset` (the rev 7 set), `identify` (what a ROM folder is, for the launcher), `t11_decoder`, `cfg` (control flow), `vrange` (value ranges), `coverage`, `lifter` (T-11 → C++); `m6502_decoder`, `m6502_cfg`, `m6502_lifter` (the sound CPU); `main` (the `qilin` CLI) |
| `recomp/runtime/` | Runtime: `t11_rt.hpp` and `m6502_rt.hpp` (CPU state, dispatch), `system2*` (the board, video, sound and speech), the audio worker, persistence, input recordings, profiling |
| `recomp/runtime/app/` | The `apb` player: input, audio output, the settings menu, MOZA support |
| `recomp/runtime/gfx/` | The renderer: Vulkan 1.3, loaded at run time |
| `recomp/runtime/mame/` | Port of MAME's scheduler, for the reference runs |
| `recomp/tests/` | Unit tests; they need no game files |
| `tools/run/`, `tools/refrun/` | `qilin_run` (the game, headless) and `qilin_refrun` (the same on MAME's cores) |
| `tools/difftest/`, `tools/difftest6502/` | Differential tests: lifted game functions against MAME's T-11 and 6502 cores |
| `tools/check/` | Checks against MAME: both decoders on every opcode, both lifters on every instruction form, the parity tests |
| `tools/handoff/`, `tools/audio_trace/`, `tools/video_trace/` | Diagnostics: hand a native run over to MAME's cores; trace audio and video state |
| `tools/player-kit/` | The downloads: the launcher (`launcher/`, shared with the other QilinRecomp projects), packaging for Windows, Linux and macOS, their checks, the README templates, the hardware check |
| `tools/build-apb.sh`, `tools/build-apb.ps1` | One-step build of the game from your ROMs |
| `third_party/` | Vendored: the Vulkan headers, volk, Dear ImGui, ymfm, and MAME's T-11, 6502 and TMS5220 cores. See `third_party/README.md` |
| `docs/` | Design targets and roadmap, the board, the recompiler, wheels, profiling, validation records, naming |

Before changing anything, read [docs/shared-lessons.md](docs/shared-lessons.md): how faults are found, how improvements are judged, and what each fault taught, for all 18 sister ports.

## Versions and changes

Releases are tagged `vX.Y.Z` on GitHub, and every release is recorded in [`CHANGELOG.md`](CHANGELOG.md). The version lives in one place, `project(... VERSION ...)` in `CMakeLists.txt`, and `qilin --version` prints it. A minor bump (0.**x**) marks a milestone and a patch bump (0.x.**y**) a fix. 1.0.0 will be the first build that plays the whole game.

## Licence

All rights reserved. No licence is granted for this project's own code or documentation: nobody may use, copy, change or distribute it without the owner's explicit written permission ([LICENSE](LICENSE)). Previously released versions remain subject to the licenses under which they were distributed. Versions before 2026-11-21 were released under MIT, and those copies stay under MIT.

The vendored code in `third_party/` keeps its own licences: MAME's T-11, 6502 and TMS5220 cores and ymfm (BSD-3-Clause), Dear ImGui (MIT), volk (MIT) and the Vulkan headers (Apache-2.0 or MIT). The MAME scheduler port in `recomp/runtime/mame/` follows MAME's BSD-3-Clause. SDL3 (zlib), fetched at build time, and what the downloads bundle keep theirs: LLVM-MinGW on Windows, zig on Linux, and MoltenVK on macOS (Apache-2.0 or MIT, with what they contain). Each download carries every licence in `LICENSES/`. See `third_party/README.md`.

The game itself is Atari Games' and is not covered by anything here: you need your own ROMs, and nothing built from them may be shared.

## Design targets

- **Efficiency and reliability come first.** Every choice is judged by whether it makes the game cheaper to run on low-end hardware, and whether it fails loudly instead of misbehaving quietly.
- **Static recompilation, T-11 and 6502 → C++, compiled ahead of time.** No interpreter and no JIT. Hand-written C++ can override any lifted function.
- **Code is identified by its physical ROM address**, so banked code exists once per bank, and bank registers are runtime state.
- **Vulkan 1.3 only**, with the feature set of the Pi 4's v3dv driver, so one render path runs on everything ([Mesa 24.3](https://docs.mesa3d.org/relnotes/24.3.0.html), and [MoltenVK](https://github.com/KhronosGroup/MoltenVK) on macOS).
- **Ground truth is MAME** running the original ROMs: its Atari System 2 driver ([atarisy2.cpp](https://github.com/mamedev/mame/blob/master/src/mame/atari/atarisy2.cpp), [slapstic.cpp](https://github.com/mamedev/mame/blob/master/src/mame/atari/slapstic.cpp)) for the board, and its [T-11 core](https://github.com/mamedev/mame/tree/master/src/devices/cpu/t11), with DEC's [DCT11 User's Guide](https://www.bitsavers.org/pdf/dec/pdp11/t11/T11_UsersMan.pdf), for the CPU every check runs against.

See [`docs/roadmap-and-design-targets.md`](docs/roadmap-and-design-targets.md) for the full design and roadmap, and [`docs/system2.md`](docs/system2.md) for the hardware.
