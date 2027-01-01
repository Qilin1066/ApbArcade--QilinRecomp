# Changelog

All notable changes to this project are recorded here, newest first. Past entries are never rewritten.

The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and versions follow [Semantic Versioning](https://semver.org/spec/v2.0.0.html), as in GBTGhoulies-Qilincomp:

- **0.x.y** while the recompiler is being built. A **minor** bump (0.**x**) is a milestone, a **patch** bump (0.x.**y**) a fix.
- **1.0.0** will be the first build that plays the game end to end at original settings.

Each release is a git tag (`vX.Y.Z`). The version is set once, in `project(... VERSION ...)` in `CMakeLists.txt`, and `qilin --version` prints it. Entries before 0.12.0 predate this format and are kept as written.

## [Unreleased]

- This update builds the whole game once more, as at the first start; your saves and settings stay as they are.
- The launcher says where the compiled files go as you choose your ROM set, and lets you pick another folder there.
- Linux and Steam Deck: the downloads read Nintendo's Switch 2 controllers by USB cable (they need the system's libusb, and leave to open the controller, which the `steam-devices` rules give).
- Setting the game up with `--setup` says at once that Vulkan 1.3 or room on the drive is missing. It built the game all the same. A folder with too long a path is named as the reason when a build fails.
- Linux: started by a program that is an AppImage, the launcher no longer takes that program's libraries for a missing graphics driver.
- Reports leave out your account name in Windows' short form (`ALICES~1`), where the home folder is reached by a link, and where the name has accents, too.
- When the game froze and Windows closed it, the launcher says so.
- "This download is incomplete" is said only when a file is gone. A file that an antivirus holds for a moment is waited for.
- The launcher starts faster from FAT and exFAT drives (many USB sticks and cards): the ROM files are no longer read whole each time.
- Files that Finder or Explorer leave in the download's folder no longer have the game built again.
- Linux: the game is compiled for one C library version (2.35) instead of your system's own. It keeps starting after Bazzite, Silverblue or SteamOS go back to an earlier image, and inside a Flatpak's or Steam's container.
- Linux on ARM: the game is compiled for every 64-bit ARM processor, no longer for what the compiler takes yours to be. On some, such as the Snapdragon 8 Gen 2, that could end a game with "illegal instruction".
- Windows: in a data folder with a very long path, high scores are saved, and found again at the next start; so are the earlier ones on the Game page, and screenshots are written.
- High scores on a drive that was away when the game started are kept among the earlier ones once it is back.
- A settings file cut short by a power failure is taken from the last good copy, instead of leaving the missing settings at their defaults.
- A short lack of graphics memory, as when another program starts, no longer ends the game while it starts or its graphics are made again.
- Android: changing the text size or the system's language no longer ends the game, and Android offers to keep your scores when the app is uninstalled.
- Android: when another app's window (a floating panel, a chat bubble, the other half of a split screen) keeps the focus, a touch on the picture goes on with the game.
- Android: after a quick switch to another app and back, the picture goes to the new surface the system gives the game.
- A display that is unplugged or a graphics driver being changed, so that the window can't be drawn into for a moment, no longer ends the game.
- When the graphics card stops answering, the log says why where the driver tells.
- Sound and speed: on a display of 50, 48 or 30 Hz whose graphics driver makes the game wait for it, the game keeps its own speed and the sound no longer breaks up all the time. Pictures that come a frame late are left out instead.
- Sound: on a computer too slow for the game, the sound plays as slowly as the game runs, without the gaps.
- Sound: when the system changes to another playback device (a Bluetooth headset connecting), the game no longer stands still until that one is open.
- Colours on the Display page: brightness, contrast, gamma and saturation, and an aid for eyes that see red, green or blue weakly.
- Sound: mute, which keeps your volume, also on a key or controller button of your choice; the balance between left and right; and a night mode that makes loud moments quieter and quiet ones louder.
- "Test the controllers" on the Controls page shows each controller's sticks, triggers, buttons, axes and battery as you move them; their buttons don't move the menu meanwhile, and B held for a second ends it.
- "Least delay" on the Display page sets everything for the shortest delay with one click.
- The frame times (F3) say what holds the frame rate back: the graphics card, the processor or the display.
- Phones and tablets: the controls drawn on the screen can be moved to where your thumbs are, and on Android the phone's motor can answer each press.
- A controller without triggers, such as a single Joy-Con held sideways, has the gas on its right shoulder button; one without a Back button has the coin on its left one. Set those controls yourself, and your own hold.
- The settings menu, open and left alone, is drawn only a few times a second.
- The window closes at once when you quit; what is still to be saved is saved behind it.
- Screenshots are written faster.
- A page for when something is wrong: `docs/troubleshooting.md`.
- Steam Deck: in game mode F11 leaves the game over the whole screen. The menu's full screen box is the desktop's setting only, and playing in game mode no longer switches it on.
- The first press of Enter, or of a controller's A, does what the menu's highlighted button says, in its questions too, and a key held since the game answers nothing. It did nothing where a mouse or the program itself had opened the question. The same goes for the launcher.
- Launcher 48: moving the files folder, or unpacked discs, to another place no longer loses the rest of a file the drive couldn't read to its end. Such a file stays where it is, and the launcher names it.

## [0.29.0] - 2026-12-27

- The settings menu and the hint at the start call Back and Start by the names on your controller: View and Menu, or Create and Options, instead of an Xbox 360 controller's.
- Android: the app speaks German, French, Spanish and Italian as well as English: your phone's language, or the one chosen for the app in Android's settings.
- Phones and tablets: play without a controller. Touch the screen and the cabinet's wheel, gas, siren, gun and coin are drawn on it: turn the wheel with one thumb, press the gas with the other. Their size, how solid they are, a left-handed layout and turning them off are in the settings menu, which a finger now scrolls and presses.
- The settings menu, its notices and its questions speak German, French, Spanish and Italian as well as English: your system's language, or the one you choose under "The menu's language" on the Game page. If a wording reads wrong in your language, tell us and it is corrected.
- Long texts and buttons in the settings menu stay inside the window, on small screens too.
- Phones and tablets: the settings menu leaves out what only a computer has (full screen, the choice of display, variable refresh, function keys, MOZA's Windows software).
- Phones and tablets: the hint at the start and the list of keys name what a phone has (Back, a controller's Back + Start) instead of F1 and F11. Back opens the menu and no longer also leaves the game.
- Steam Deck: in game mode the game starts full screen. Its small window was enlarged and blurred.
- When the game stops with an error, the launcher offers "Save crash report": one file with the logs and your newest F9 capture, to send with a report. Nothing is sent by itself.
- Android: "Remove the game from this device" frees the space of the ROM set's copy and the build. Your saves stay.
- Sound: on a Bluetooth headset whose microphone is in use, and other devices of a low sample rate, music and voices no longer have a harsh hiss or ringing over them. Every other device sounds exactly as before.
- After later updates the game is built again only when its code has changed. This update builds it once more.
- The launcher's download line and building time are wholly in German, French, Spanish and Italian. The time left was in English.
- The launcher calls a disc image damaged only when it is. A full drive or a folder that can't be written to is named for what it is.
- Windows: a download or update in the launcher that breaks off goes on where it stopped. It began again from the start.
- The launcher finishes an update that was cut off (a power cut, say) the next time you start it, and its leftover folder of over 1 GB is removed. A "Play ..." file to start is always there.
- The launcher waits longer for an antivirus that is still reading the game it has just built, and tries once more when one is in the way, where the build used to fail.
- The launcher says so when its folder is on a drive that was taken out during a build, or when the drive with the temporary files is the full one.
- Linux, Steam Deck, Mac and Android: on a device busy with other programs the game's work goes first, as it already did on Windows. On Android the system is also told how much time the game's pictures need, so that it gives them fast enough processor cores.
- Building leaves less on the disk: the recompiled code goes once the game is built (not on a Mac), and on Linux no second copy of it stays in your home folder.
- "Room on the disk" in the launcher also shows the download itself and what updates that didn't finish left beside it, which can be removed there.
- The launcher's line on which file to choose is in German, French, Spanish and Italian too.
- Windows: the game starts a little sooner.
- Windows: when another program has several files of your scores in use, the message names them. Of more than three it names two and says how many more there are. One in a very deep folder is waited for too.
- Windows: the game starts from a ROM folder very deep inside others (paths of more than 260 characters), and finds the parent set beside a clone's there.
- Windows: a file with half a character in its name (rare) no longer ends the program when it lies among the ROM sets.
- Linux: building the game takes less time and much less room.
- Android: a phone that goes off or restarts just after the game was built or copied no longer leaves half a game that counts as ready. The app sees that it isn't whole and offers to build it.
- Android: when memory is short and Android ends a part of the build, that part is started again, up to twice, instead of the whole build stopping. After that the app says that memory ran out.
- Android: a copy or a build that was cut off is told of when you next open the app, with what to do. So is what went wrong with a build while the screen was closed.
- Android: Play pressed right after leaving the game, or twice, works. The new game could be closed together with the last one.
- Android: plain messages, with what to do, when the game has to be built first, when an SD card or USB drive is taken out during a copy, and when the phone doesn't give the app its storage. In that case the app asked for the game again; it now says that your game is still there.
- Android: after later updates of the app only what they changed is compiled again, not all of the game. The compiled files stay on the phone for this.
- Android: more of the game's files are compiled at once where the phone's memory allows, with two of its cores left free. Many phones compiled only one or two at a time.
- RecompLauncher's save backups and cloud saves take in the high scores of the other ROM sets too (revisions 1 to 6, German and French).
- A `gamecontrollerdb.txt` saved in Windows' Notepad is read in full. One saved as "Unicode" gave no layouts, one saved as "UTF-8 with BOM" lost its first.
- The screen may turn off, as in other programs, once the game has been paused and untouched for a minute: its menu is open or it waits behind another window. The game kept it lit, on a phone until the battery was empty. The game and its sound wait where they were.
- Android: the phone's screen is asked for the rate of the game's pictures. A 90 Hz screen can then show each for the same time, and one at 120 Hz needn't refresh twice for each.
- The launcher's Update button finishes (launcher 43): the new version was put in place, but the launcher then stayed at "Unpacking and installing..." for good. 0.28.0 still does that when it updates to this version: end it (on Windows with Task Manager; restarting the computer does it too), then start the launcher again, and the new version is there.
- Windows: high scores no longer go missing when another program (a virus scanner, a cloud folder, a backup) has their file open as APB starts. APB waits up to two seconds for it. If the file stays in use, the scores from the save before are used, a message says so, and the newest scores are kept: close the other program and start APB again to have them back.
- Android and iPad: leaving the app (the home screen, another app, a call) pauses the game and its sound at once and saves your high scores. The game goes on when you come back.
- Android: the game starts in the direction you hold the phone and turns with it, as on the iPad. APB's picture is upright, so it is largest with the phone upright.
- Android: when the game is closed it gets up to five seconds to finish what it is writing. After one second a save or the settings still being written could be cut off.
- Linux: the launcher builds the game properly where it was started from another program's AppImage or in a shell with a developer's compiler settings (NixOS, say), and says plainly when the system's security rules (SELinux, AppArmor) refuse a program. On Bazzite and Silverblue its advice on Vulkan drivers names the right command.

## [0.28.0] - 2026-12-25

- Graphics: when the graphics driver is updated or stops, or a graphics card is pulled out, the game starts the graphics again and goes on where it was; it ended before. Another card is used if the first doesn't come back. The third time in ten minutes still ends the game, with a message.
- Graphics: a window that is refused its images for a moment (its size or the screen's mode changing, memory short) is tried again for up to half a minute, and a frame the card had no memory for up to three seconds; both ended the game.
- Graphics: with vsync and **Low latency**, a driver that keeps three images or more no longer has two frames waiting, where the card can say when a frame is shown (`QILIN_NO_PRESENT_WAIT=1` turns this off).
- Windows: signing out or shutting down with the game open saves the high scores and settings also when the game was started by a double-click.
- Windows: high scores and settings are saved over a file marked read-only (copied from a disc or an archive); every save failed.
- The pause for a sleeping computer also comes when Windows turns the screen off: many laptops go on running with it dark.
- Settings: if `apb.ini` was ruined (the power went as it was written), the settings of the last good start are used, and the ruined file is kept as `apb.ini.damaged`.
- Settings: a second ruined `apb.ini` is kept beside the first (`apb.ini.damaged.1` and on), where it replaced it.
- A crash waits up to two seconds for the high scores and settings that are being written.
- After a crash, the next start says so and names the log to send. On Windows the log also lists the calls that led to it.
- Controls page: **Back to the defaults** asks first.
- Display page: **Menu size** (75 to 200%), **Picture back to the defaults** (asked first; the window, the display and the graphics device stay), and the reason when the graphics card you chose isn't the one in use.
- Game page: **Extra sound latency**, for a device that crackles, and **Mono**.
- Android: the app has an icon.
- F12 saves a screenshot (a PNG of the game's own picture) in `screenshots` in the data folder; on a phone or iPad the Game page has a button for it. A control bound to F12 keeps it.
- Game page: **Open the data folder** and **Copy details for a report** (version, system, graphics card and driver, the settings you changed; no folder names).
- Controls page: **Pause when a controller is disconnected**, and Game page: **Pause when the computer sleeps**. The first is off until you turn it on, the second is on.
- The window opens where it was last left, maximized if it was, as long as a display still shows that place.
- A button or key tapped so briefly that it was down and up within one frame reaches the game; it went unseen.
- `gamecontrollerdb.txt` in the data folder or beside the program adds the layouts of gamepads the game doesn't know.
- Linux: a controller that is connected but that your account may not read is named, with what to install, at the start and on the Controls page.
- Alt+Enter works with the number pad's Enter too.
- The hint about the settings menu shows at the first start, or with no controller connected, no longer over the picture at every start.
- Sound: opening a playback device (a Bluetooth headset waking up, one just plugged in) no longer stops the game; the sound goes on from the old one until the new one is ready.
- Sound: moving the volume no longer clicks.
- Sound: two playback devices of the same name are listed apart, and the one you chose is the one used when it comes back.
- Graphics: a window whose surface is lost (a display driver restarting, a monitor waking, an Android app coming back) is given a new one for up to half a minute; the game ended before.
- Graphics: a graphics driver that stops answering ends the game with a message after 30 seconds, not a window frozen for good.
- Graphics: with a graphics card that can't be started, the next one is tried.
- Graphics: when a start ended before the first picture, the next one leaves other programs' overlays (Steam, RivaTuner, OBS and the like) out of the game; `QILIN_VULKAN_LAYERS=off` always does, `=on` never.
- Graphics: two cards of the same make are told apart on the Display page, which also says why one can't be used.
- Graphics: a phone or tablet turned over no longer makes the window's images again and again.
- Graphics: a window that shows nothing for three seconds is noted in the log with the reason, and its images are made again.
- Windows: a game closed within seconds of its start no longer ends as a crash on NVIDIA cards.
- Closing the console, Ctrl+C, signing out or (Linux and macOS) closing the terminal ends the game as closing its window does: the high scores and settings are saved. The launcher going away no longer ends it.
- When the computer runs out of memory for a moment the game waits two seconds for some before it gives up, and then says so.
- A system that has no thread to spare no longer ends the game: sound is mixed and high scores are saved without one.
- Crash reports say more: the kind of fault and the module and place it happened in, also for a library's own check failing; on Windows a message box says that the game has stopped and where its log is.
- The log names the computer, the graphics driver and the settings that aren't at their defaults (no folder or device names).
- Settings: a file that hasn't changed isn't written again, and one you edited while the game ran is kept as `apb.ini.edited`.
- High scores: a save that failed is reported by the next check every time (which of two checks said it was chance).
- The launcher is new (40): the big files can go to another folder or drive, the window speaks German, French, Spanish and Italian, and a stopped download goes on where it was. The first start after this update compiles the game once in full; later updates reuse what didn't change.
- Windows: a game or data folder deeper than 260 characters works where Windows allows long paths.
- The downloads' READMEs say how to set the game up on a Steam Deck, and what to do about FAT-formatted sticks and Windows 11's Smart App Control.
- RecompLauncher lists more of the settings: vsync, the picture's look and the three pauses.
- Android: the game is compiled several files at once, as many as the device has memory for, and a build that was stopped goes on where it was. A **Stop** button ends a copy or a build.
- Android: a copy or a build goes on with the screen off or another app in front, and a notification says when it is done.
- Android: a compiler that Android ended for want of memory is started again by itself, then the app says what to do; too little free storage is said before the build.
- Android: a ROM folder in cloud storage is waited for until its list of files is whole.
- Android: the app says why the game stopped, which Vulkan version the device has, and that there is no file picker, where it crashed or said nothing; it keeps clear of Android 15's status bar and cut-out.
- `tools/build-apb.sh` compiles no more files at once than the computer has processors and memory for.
- Android: **Back up saves** and **Restore saves** keep the high scores in a zip of your own; removing the app or changing phones lost them.
- The mouse cursor hides after three seconds without the mouse over the game's window, and comes back when it moves, clicks or scrolls, or leaves the window.
- Settings changed by a key in play (F3's frame times, F11's full screen) and F9's capture archive are written on a thread of their own: the game stopped for the synced write (apb.ini, or a capture of megabytes) each time.
- Sound: the mixer thread runs at high priority, ahead of the game's own threads, so a busy machine doesn't make it late and run the device dry.
- With no sound system to be had (no sound server, a machine without audio), starting it again is tried after 2, 4, 8 seconds and so on to once a minute, not every second for the whole run (each try held the game's frame).
- High scores and audits are written to the disk on a thread of their own while the game plays: the game no longer stops for the two synced writes (10 to 150 ms on a hard disk, up to half a second while a virus scanner holds the file) every five seconds that its EEPROM changes.
- Game page: the cabinet's DIP switches (coinage, the left and right coin multipliers, bonus coins, attract lights, the most continues, the difficulty, the coins to start and continue), as MAME's apb ports give them, kept in apb.ini as `dsw0`/`dsw1` and set from power-on. They were held at the defaults with no way to change them. `qilin_run`, `qilin_refrun` and `qilin_handoff` take `--dsw0` and `--dsw1`.
- Controls page: Steer left, Steer right and Gas can be bound to any key, button, hat or axis, so a raw joystick (an arcade stick, a button box) can drive; only gamepads and wheels could steer before.
- Steering: a mouse, spinner or MOZA base moved more than 127 dial counts in one frame steered the other way (the cabinet's 8-bit counter wrapped); the turn is held at the fastest the counter can show.
- Saves: apb.ini or eeprom.bin kept as a symbolic link is saved through the link, not replaced by a plain file. With both the EEPROM and its backup damaged, the newest copy in the high scores' history is put back (the damaged files are kept as `.damaged`), where saving had stopped until the files were repaired by hand.
- An F9 capture cut short by a crash or power cut is removed at the next start (its staging file was missed), and each capture holds the controller report too.
- Sound fades in over 5 ms when it starts again (the menu closed, a device opened, a refill after running dry), instead of clicking.
- Graphics: a window whose surface lists an sRGB format before a plain one gets the plain one: the picture was washed out.
- Linux and macOS: an abort (a library's own check failing) leaves its line in apb.log, as a crash does.
- Android: a folder far bigger than a ROM set (Downloads, a whole collection) is refused at 256 MB instead of copied until the phone is full; a file a cloud provider sends short is caught at the copy; a full phone, a ROM folder that doesn't check out and a log that can't be saved are each said in plain words.

## [0.27.4] - 2026-12-21

- Recognize additional APB ROM layouts and launcher inputs.
- Improve the memory use of sanitizer builds.
- Redact local profile paths in crash reports and GPU captures.

## [0.27.3] - 2026-12-18

- Treat a directory at apb.ini as unreadable on macOS and preserve it, including when reached through a symlink.

## [0.27.2] - 2026-12-18

- Start with defaults when apb.ini cannot be read on Linux, and leave the path intact.

## [0.27.1] - 2026-12-18

- Scripts: the packaging scripts and the shader script clear `CDPATH`, so with it set a relative `cd` no longer goes to a folder of that name elsewhere or prints the folder into a path (`$(cd ... && pwd)` held it twice); a new test, `qilin_shell_syntax_test`, parses every shell script with sh and bash (bash alone for bash scripts)
- Settings: apb.ini saved by an editor as UTF-16 (Notepad's "Unicode") or with old Mac line ends is read as it is, not as nothing or as one line; a settings file that is there but can't be read (held by a sync client, a cloud copy not downloaded) is no longer replaced with the defaults at start, at the end or when the menu closes; settings a newer version wrote are kept when this one saves.
- Game page: **Pause while another window is in front** can be turned off, so the game and its sound go on behind other windows (the controls work again when it's in front).
- Keys are named as your keyboard's layout names them on the Controls page (an AZERTY keyboard's Z key no longer shows as "W"), in the built-in column too.
- A trigger or pedal bound to a button presses past half its travel and lets go only below a third, so one resting near half no longer fires, coins or starts over and over.
- With two identical controllers plugged in, a button bound on them works on either (the second one's presses went unread).
- A full-screen switch the system refuses is no longer saved as full screen.
- Unfinished save files left by a crash or power cut (an F9 capture's can be megabytes) are removed at the next start.
- `Play APB.bat` and `Update APB.bat` work from a network share (`\\server\share`); `tools/build-apb.ps1` starts the game from a folder with `[` or `]` in its path, passes over a CMake older than 3.25 found first on the PATH for Visual Studio's own, and says APB is running instead of failing at the link after the whole compile; `tools/build-apb.sh` says when CMake is older than 3.25.
- `qilin --help` succeeds and a misspelt command is named; `qilin_run`, `qilin_refrun` and `qilin_handoff` answer `--help`, refuse an option where the ROM folder goes, and tell a game that stopped early (or an analysis that misses code) by exit code 3 from an error (1); `qilin_run` and `qilin_refrun` refuse two outputs on one file, `--frame-out` pictures included; `qilin_difftest` and `qilin_sound_difftest` refuse unknown options and values that aren't whole numbers (`--trials x` ran nothing and passed) and take ROM folders with any characters on Windows.
- README: Android is among the systems it plays on.
- `apb --help` and `apb --version` answer and stop (also while the game runs); `-h` is no longer taken for a ROM folder's name.
- Say in a message box, not only on the console, when the window system can't start (a double-click showed nothing).
- Make the `QILIN_SAVE_DIR` folder when it isn't there yet: nothing, the high scores included, could be saved in it.
- Windows: a save of the high scores or settings that a virus scanner, the search indexer or OneDrive holds for a moment is tried again for half a second before it is given up, and a save that fails says why (a full disk, the file in use, no permission).
- A high-score restore chosen in the Game page whose request file can't be removed is no longer put back again at every start, over the scores made since; and a restore can be taken back before the next start ("Don't put them back").
- Say in a message box when an input recording (`--record`) couldn't be finished; end a recording at its ten-hour limit as a whole recording instead of cutting it off; and remove a recording that couldn't be started, so the same `--record` can be tried again.
- Replay a recording whose end was left as zeros by a power cut or a crash: the frames before it play, as for one cut short.
- Crash reports reach `apb.log` after a stack overflow too (the handler has a stack of its own), and from the sound thread as well.
- With no sound device, or one that stops taking sound, the game tries again less often (up to every 16 seconds, at once when a device is plugged in) instead of stalling for a reopen every second.
- `qilin identify` names another revision of APB (rev 6 and the rest) when its files are in upper case, as some tools unpack them; a ROM file that is there but can't be read (no permission, a cloud file not downloaded) is said to be so, not "missing" or "a bad dump"; and the JSON stays valid for a folder name that isn't UTF-8.
- `qilin` ends with a message (and identify with its JSON) instead of aborting, whatever goes wrong; `qilin verify` on a path that isn't a folder says so once instead of listing 36 files missing.
- `qilin lift` writes each file whole (beside it, then renamed), reports a folder it can't create and files it can't remove, and removes only the names a lift writes.
- `qilin cfg` and `qilin lift` refuse options for the other CPU instead of ignoring them (`--from-where` without `--cpu sound`, `--seeds` or `--why` with it); `qilin insns` refuses `--to` below `--from`; `qilin coverage --check-seeds` checks its file before the analysis.
- `qilin_run` refuses any output (a trace, the log, the frame hashes) on the input recording or on another output, by where the file really is, and stops with the reason when a trace can't be written; `qilin_refrun` seeds code run through bank window 1 at its own address, adds up several `--seeds`, and never writes over earlier results it can't read; `--press` takes a `0x` mask; both list all their options.
- `tools/build-apb.sh`: `--help`, an unknown option or two ROM folders are said as such (not taken for the folder), a ROM folder that doesn't verify says what is needed, `rom_dir` in apb.ini is read as the game reads it (spaces after it, a byte-order mark, the last of two), and a `CDPATH` set in the shell no longer breaks it.
- `Update APB.bat` and `tools/build-apb.ps1 -Pull`: a folder that isn't a git clone, or a branch that follows nothing, is said as such; an update that changes the build script is built by the new one; and the batch file is no longer misread when the update rewrites it. A ROM folder given with a backslash at the end no longer breaks the build.
- README: what the build from source needs on Linux (the packages SDL3 builds against) and macOS (MoltenVK); the Mac download's minimum is macOS 14.5, as its app now says too.

## [0.27.0] - 2026-12-17

- README: a "Your ROM set" section says which set works (rev 7, MAME's `apb`, 36 files), what to choose (the unzipped folder; not a .zip or another revision), how it's checked (size and SHA-1) and what `qilin identify` says when it's right.
- The Windows download no longer holds `Check controls and performance.bat`, the maintainer's wheel and performance checklist (MOZA R5, Pit House, firmware): it stays in the repository (`tools/player-kit/`) for hardware checks.
- Say on screen when the settings menu can't write apb.ini (a full disk, the file held by a sync client or a virus scanner), not only in apb.log, so the player knows the changes last only until APB closes.
- Ask before "Quit the game" in the settings menu ends the game in progress ("Keep playing" is focused; Esc or the controller's cancel button keeps playing): the button sits beside Close, where a slip of the mouse or a controller press lands.
- Say that APB is already running when a second copy is started on the same data folder, instead of letting both write over each other's high scores, settings and log.
- Open the window at the size it was last closed at (not full screen or maximised), and no smaller than half the picture, so the settings menu stays usable.
- Open on the display the window was last moved to, not only one chosen on the Display page.
- Keep `--scale N` to what fits the display: a larger one opened a window past the screen's edges, or none.
- Stop a key bound on the Controls page to another control from also doing its built-in job (Left Ctrl bound to Fire no longer sounds the siren too; Up bound to a coin no longer presses the gas).
- Go back to the chosen sound device when it is plugged in again; it stayed on the system's default until APB was restarted.
- Show sound devices plugged in or out while APB runs in the Game page's list, and say when the chosen one isn't there.
- Read `apb.ini` whatever the case of its names and choices (`VSync`, `Scaling = Fit`), and take `on`/`off`, `true`/`false` and `yes`/`no` as well as `1` and `0`; a hand edit's `fullscreen = true` was read as off.
- Refuse a command-line number with something after it (`--frames 10k`), and say which option couldn't be used.
- List every Vulkan device on stderr (the launcher's `run.log`; its `--gpu` number, kind and Vulkan version) and which one draws; a wrong `--gpu` number lists the ones there are, and a driver older than Vulkan 1.3 gets a hint to update it.
- Size the frame-time graph (F3) with the menu's text, so it isn't tiny on a high-DPI display.
- Enable the wheel measurement's and pedal setup's Done buttons only once the wheel or pedal has moved; a click before did nothing.
- Find a ROM folder with accented letters in `apb.ini` in `tools/build-apb.ps1` (it was read in the system's code page), and read `rom_dir` with any spacing or case in both build scripts.
- Show the picture to window capture on Windows (OBS's window capture, PrintWindow, screenshot tools), which got a black window on NVIDIA. With vsync's exact speed (and with vsync off), the newest frame is still shown at each refresh, now on a FIFO swapchain of two images that drops a frame rather than waiting, in place of Vulkan's mailbox mode, which the NVIDIA driver shows past the desktop's copy of the window. The performance report (`--profile`) counts the frames dropped that way.
- Make the "Paused" note shown while another window is in front easier to see: an opaque box, "Paused" larger and in yellow, and why ("Another window is in front"). The game's own text showed through the old one, and a game paused from its first second looked hung.
- Drop the Display page's presets, which no longer exist, from the downloads' READMEs.
- The launcher: a build that fails because the drive filled up says so, naming the drive and its free space (it said only "failed (exit code 1)", with "No space left on device" in build.log), and its text wraps only between words (a file type such as `.wbfs` was split as "(." and "wbfs").
- Windows: the data folder's `.lock` file is no longer left behind after the game closes. It is deleted when it is let go, by the game or by Windows however the game ends, as in Billy Hatcher; a player took the one left there for a sign the game hadn't closed properly.
- Android: every release now has an APK (`-android.apk`) that builds the game on the phone from your own ROM set, with no PC needed. It's signed with the same key every release, so updates install over it; the earlier preview APK must be uninstalled first. The game is now linked without OpenGL ES (it draws with Vulkan), which the phone's build was missing and couldn't finish without. CI builds the APK and runs its on-device toolchain (the recompiler, zig's compiler and the link with the runtime) in an Android emulator before each release.

## [0.26.7] - 2026-12-16

- Take controller and keyboard input in the settings menu every time it is opened, not only the first time.
- Put the build's version and platform on the first line of every log and crash report.
- Keep input recordings in step when the game pauses for the menu or loses focus, report a recording made by another version when it is replayed, and name the file and the problem when a recording can't be loaded.
- Remember a ROM folder given as a relative path when the game is started from another folder, and start `-Run` with a relative `-RomDir` from the right folder.
- Find ROM files with upper-case names on Linux, and explain what is wrong with the ROM folder at the prompt and in command-line errors.
- Keep high-score saves when a write is interrupted, flush them to the drive on macOS, and stop the graphics-failure dialog saying high scores were saved when none were.
- Write every on-screen notice to `apb.log`, and show why audio is unavailable.
- Decode the graphics ROMs faster, a whole byte at a time.
- Give the right Linux save folder in the README when `XDG_DATA_HOME` is set.

## [0.26.6] - 2026-12-15

- Include the runtime and player-kit fixes integrated on main since the last release candidate.

## [0.26.3] - 2026-12-14

- Fix Windows launchers reporting a complete player kit as incomplete
- Fix a compiler error in the desktop launcher build
- Handle long Windows launcher input and tool paths
- Fix Windows launcher reopening player kit files
- Keep the active Android game intact until its replacement is ready
- Recover Android on-device builds and serialize game imports
- Preserve pending F9 reports on exit and track accepted presents
- Finish F9 reports with the readable frames collected
- Keep settings navigation in focus and consume picture preview presses
- Route Escape to active settings widgets and reset menu state between visits
- Track settings shortcuts in event order and honor binding deadlines
- Keep settings menus usable after resizing, reopening and controller changes
- Allocate enough sampled-image descriptors for the Vulkan settings menu
- Preserve captures when optional logs or output paths are unusable
- Keep update backups private and preserve files if rollback fails
- Make update verification cancellable and retain unpack errors
- Align CUE and GDI launcher checks with Dreamcast readers
- Invalidate iPad transfer receipts before repairing device files
- Check game file contents before reusing iOS transfer receipts
- Keep frame timing history over a fixed playing duration
- Keep capture reports when PNG encoding runs out of memory
- Keep capture archives when an optional source stream is interrupted
- Read saved disc paths consistently across launcher modes
- Validate RecompLauncher options and route disc inputs
- Preserve current launcher files during legacy cleanup

## [0.26.2] - 2026-12-14

### Fixed

- Fixed Windows launchers reporting a complete player kit as incomplete when opening the icon object or another file with an extended-length path.

## [0.26.1] - 2026-12-13

## [0.26.0] - 2026-12-10

### Added

- The settings menu lines up with the other QilinRecomp games' where an arcade raster allows. Display: sharp bilinear, which takes the place the sister recomps give AMD FSR and SMAA (the owner, 2026-12-08: a permanent replacement for both here): at a scale that isn't whole, every source pixel stays square, flat and crisp, and only the one window pixel across each edge is blended, so pixels come out even in size with no blur and no uneven columns (`shaders/sharp_bilinear.frag`, written for this project; the "Sharp bilinear" box replaces "Smooth", whose plain bilinear blit it supersedes, same `smooth` key); low latency (with vsync and matched to the display, the shortest swapchain queue; off, one image more); variable refresh (G-Sync, FreeSync: every frame presented in turn at the cabinet's 60.1 Hz). Game: the sound's playback device by name (the system's default, followed as it changes, otherwise). The menu says why an aspect-ratio choice and mute-when-unfocused aren't offered: the upright 3:4 raster has no more to show at the sides (the board's map is current only 8-16 pixels past the edges), and the game already pauses, silent, whenever another window is in front. Settings file keys: `low_latency`, `variable_refresh`, `sound_device`. `qilin_gfx_tests` checks sharp bilinear's output against nearest pixel.

### Changed

- Launcher 16 (`tools/player-kit/launcher/`): the same launcher folder as every sister project, the union of their copies (Toy Commander's several games per download, Wii Play's Dolphin disc images, Road Rage's image extraction, shader preparation, disc library scan and crash report, Metropolis Street Racer's bounded file reads and safer program swaps, and the shared JSON, version and command parser tests). Each game-specific feature is a `game.txt` key, off by default, so nothing changes for this game's players beyond the shared fixes; ADOPTING.md lists the keys.
- The game runs at above-normal priority on Windows (`QILIN_PRIORITY=normal` keeps it normal), as GBTGhoulies--QilinRecomp does: a frame's work is under a millisecond, but with other programs busy (a build) the game's thread could wait for its turn after the pacing sleep. With builds running beside it, in two 1,800-frame runs each way, the slowest frame's simulation was 1.3 and 1.7 ms against 118 and 1.4 ms at normal priority; too few runs on a noisy machine to promise more than that.
- The CPU renderer widens eight playfield pens at a time with SSE2 or AArch64 Neon. It clips partial tiles at the screen edges.
- The CPU renderer decodes a playfield cell once for all visible scanlines in its tile row.
- The CPU renderer reads each alphanumeric cell once per tile row and draws only its visible character rows within the current raster band.

## [0.25.4] - 2026-12-08

### Fixed

- Keep compiler cache entries separate when source paths, compiler arguments, or environment overrides differ.
- Preserve complete launcher records during concurrent writes. Keep both streams when child output and errors share a log.
- Validate update names and sizes, honor cancellation before unpacking, and preserve files when a new launcher name is already in use.
- Stream PNG frame captures with bounded memory. A failed setup preserves the current video sink, and finishing a capture restores it.
- Fix a GCC 14 build error in the PNG writer. Packaging for tag 0.25.3 was stopped before publication.

## [0.25.2] - 2026-12-07

### Changed

- Updated the project code and documentation notices to all rights reserved.

## [0.25.1] - 2026-12-05

### Fixed
- **The sound no longer breaks up where the playback device takes it in long periods** (macOS, the iPad, Linux with PipeWire, PulseAudio or ALSA, the Raspberry Pi). SDL gives a device opened at the board's 55,930 Hz periods of 2048 frames (37 ms), but playback started, and the rate correction aimed, at two game frames (33 ms) queued: less than one period, so the device found it short. The queue now keeps a game frame more than the device's own period (never under two game frames), and APB asks for 1024-frame periods, what SDL gives a 48 kHz device (`SDL_AUDIO_DEVICE_SAMPLE_FRAMES` still chooses). `recomp/runtime/app/audio_output.*`, `AudioPacer`.
- **The rate correction settles on its level instead of below it.** It corrected only in proportion to the level's distance from the target, so a game running slower than the device (locked to a 60 Hz display, 0.16%; a machine that can't keep up) held the queue under the target, and anything over 0.6% slower emptied it. It now also learns the steady clock difference, within 2% either way, and keeps it over a pause.
- **A queue the device ran dry is noticed.** SDL keeps a few frames back for its resampler, so the queue never read empty and the refill after starving never happened: playback carried on a frame at a time with gaps, and the reports counted no starvations. Below 16 frames now counts; playback refills, to a game frame more each time (four at most, one given back after a minute without), and the reports give the device's period, the target and how much it was raised.

## [0.25.0] - 2026-12-04

### Added
- **F9 captures the next frames for a bug report**: the next four pictures shown as PNG (upright, as the game draws them; with the settings menu open, the paused one; with the game showing no new picture for a second after F9, the picture as it is, marked as stuck), the log so far (`apb.log`), the settings (`apb.ini`) and what the program knows of the machine (`info.txt`: the version, the graphics device, the frame times, the frames captured and shown), in one `.tar` in `captures` in the data folder; where it went is shown on screen for six seconds and logged. F9 can no longer be bound to a cabinet button. From Mario Kart: Double Dash!!'s and Ridge Racer 7's, as Toy Commander has it, with their writers' test (`qilin_capture_test`; `capture.cpp` is theirs, in `recomp/runtime/app`).
- **The game keeps a log of its own**: `apb.log` in the data folder for this run and `apb.old.log` for the run before, so starting APB again after a crash keeps what the crash said, and a game started without the launcher leaves one too. It holds what apb says on stderr (the settings, the EEPROM, sound, the watchdog's resets, a graphics failure, the message that ends the game) and the crash lines (`crash.hpp`'s `open_log` and `log`; from Toy Commander's, after Punch-Out's and Ridge Racer 7's). The renderer's own Vulkan lines stay on stderr alone; the message a graphics failure ends with is in both. The crash tests check the log has their line and the one before was kept. The iPad keeps its `log.txt`.
- **The iPad (and iPhone), from the Mac** (`docs/platforms.md`), as Toy Commander--QilinRecomp's: the macOS download's app now carries an iOS kit (`Contents/Resources/ios-kit`), so its launcher shows **Play on iPad**: it compiles the code lifted from your ROMs for iPadOS with Xcode, signs it with your Apple ID, installs it on your iPad and copies your ROM folder into the app's folder there, where the game finds it (the one folder in its Documents holding a verified rev 7 set; none or several, and it says what to do). On the iPad the game is played with **a controller or a keyboard** (the cabinet's wheel, pedal and buttons as on the desktops; nothing on the touch screen plays it, though a finger works the settings menu), any way up, the picture upright as on the cabinet. The runtime builds for iPadOS and iOS 16.3 or newer with `QILIN_IOS` (the desktops are unchanged): SDL3 for UIKit, MoltenVK linked in statically with volk given its loader, a Metal layer's Vulkan surface, the game on a 16 MB stack of its own, the data folder and `log.txt` in the app's Documents, the game paused and nothing drawn in the background, the settings menu inside the safe area without its window settings. `tools/player-kit/package-ios-kit.sh`, `ios.cmake` and the Xcode project in `tools/player-kit/ios/` (Toy Commander's) make the kit; the macOS workflow's `ios-kit` job builds it for a device and the Simulator, links the app from each, and runs it in an iPad Simulator in its self test (`QILIN_IOS_SELFTEST=1`: the no-ROMs message, MoltenVK's device, frames drawn, the settings menu open).
- **A crash says what happened**: a fault in native code leaves a line with what it was and where (the exception code and address on Windows; the signal and address on Linux and macOS), and an error nobody handled leaves its message, on stderr, which the launcher keeps as `work/run.log`. Before, the window just closed. `recomp/runtime/app/crash.cpp`, from Toy Commander (whose Windows half is Metropolis Street Racer's); on Windows the C runtime's own filter is still called after ours, since that is what turns an uncaught C++ exception into `std::terminate` (theirs ends the program before it). Tests `qilin_crash_report_exception` and `qilin_crash_report_fault` end badly on purpose and check the line (`tools/check/crash_report.cmake`).
- **Earlier high scores can be put back**: each time APB starts, the EEPROM as it finds it (high scores, audits, the cabinet's settings) is kept in `eeprom.bin.history` beside it when it differs from the newest copy there, the five latest. The menu's Game page lists them by time; "Put back" restores one at the next start, and what it replaces joins the list. A request that can't be carried out is set aside (`restore-save.failed.txt`) with a note, and the EEPROM stays as it was. Adapted from Mario Kart: Double Dash!!'s save history: a copy a run rather than a copy a write, since the board saves every few seconds. The `eeprom.bin.bak` written beside every save is unchanged.
- Test `qilin_powershell_syntax_test`: `tools/build-apb.ps1` and `tools/player-kit/check-windows.ps1` are parsed on every machine with PowerShell (Mario Kart: Double Dash!!'s).
- CI job `linux-x64-asan-ubsan`: every test with AddressSanitizer, LeakSanitizer and UndefinedBehaviorSanitizer (`-DQILIN_SANITIZE=address,undefined`, our own code; the first report fails the run), the renderer test on Mesa's lavapipe (as Mario Kart: Double Dash!!'s job, with its `tools/check/lsan.supp`).

### Changed
- **The players' launcher is launcher 6** (copied from Toy Commander's): Play on iPad builds an app that asks for entitlements again without them when a free team can't sign them, and says what that may cost; this game's iPad app asks for none, so nothing changes for it.
- A graphics failure names the Vulkan result (`VK_ERROR_DEVICE_LOST`, not only `-4`) on stderr and in the message box (Mario Kart: Double Dash!!'s list).
- The Visual Studio build (`tools/build-apb.ps1`, `Play APB.bat`) compiles at most six lifted files at once (`QILIN_MSVC_MP`), where a bare `/MP` started a compiler for every logical processor (as The Simpsons: Road Rage's and Mario Kart: Double Dash!!'s builds).
- `CMAKE_CXX_SCAN_FOR_MODULES` is off: a Ninja build with zig's Clang no longer needs it given by hand (Toy Commander's).
- CI: every job has a time limit; a newer push to a branch or pull request cancels the run before it (a run on `main` or of a tag has a group of its own, so none is cancelled or dropped while waiting); the downloads of LLVM-MinGW, zig, MoltenVK and the licence texts are retried; a check that no file `.gitignore` names is tracked (Billy Hatcher's).

### Fixed
- **The window survives what used to stop it or freeze it** (from Mario Kart: Double Dash!!'s host). A lost window surface (the display driver restarted, the window moved to a display another graphics adapter drives) is made again; only five losses in a row end APB with the message it had. Getting the next picture from the system waits a quarter of a second at most, so a compositor that stops handing pictures out (a covered window on some Wayland ones, a display asleep) drops a picture instead of freezing the game and the window. A swapchain the system keeps calling suboptimal is rebuilt three times, then used as it is, not rebuilt every frame. A change of display, or of the display's mode, rebuilds it as a new size does.

## [0.24.2] - 2026-11-29

### Added

- The launcher supports controller navigation. Use the D-pad or left stick to move and A/Cross to select Play, build options, or updates.

### Fixed
- **Every path given as text is UTF-8 on Windows too**: `qilin`'s output file for its listings (`-o`) and the PNG writer of the development tools opened their files through the ANSI code page, so a name outside it (Japanese, many accents on a Western system) failed. The conversion now lives in one place, `recomp/runtime/path.hpp` (`native_path`, `utf8_path`: Toy Commander's), in place of `rom::utf8_path`/`utf8_text` and the runtime's own copies in the input recording, saving, settings, menu and `apb`; `command_line.hpp` includes it, as Toy Commander's does.

### Added
- Test `qilin_identify_unicode` (`tools/check/identify_unicode.cmake`): the real `qilin identify` on a folder and a `.zip` named with Japanese and accented letters, on every system; the folder must be found and read and the names come back intact in the JSON. It fails when `qilin` reads its arguments through the ANSI code page.

## [0.24.1] - 2026-11-28

### Fixed
- **The launcher's build cache works when your data folder's path is very long**: past Windows' 260-character limit it used to fail without a word, so every build compiled everything again; a file it can't cache is now noted in build.log (launcher 4).

## [0.24.0] - 2026-11-28

### Added
- **Downloads for Linux and macOS, and a launcher for all three.** Each release gets `-windows-x64.zip`, `-linux-x86_64.tar.gz`, `-linux-arm64.tar.gz` (a Raspberry Pi 4 or 5 with the 64-bit Raspberry Pi OS) and a universal `-macos.dmg` (Apple silicon and Intel, with MoltenVK). In each, **Play APB** (`Play APB.exe`, `APB.app`) asks for the ROM folder (or takes it dropped onto its window), checks it, builds the game from it with the compiler the download brings (LLVM-MinGW on Windows, zig on Linux, Apple's clang on a Mac, whose installer it offers), and starts it; it remembers the folder, checks for updates, adds a desktop shortcut or menu entry and rebuilds only what changed. The launcher is the QilinRecomp projects' shared one (`tools/player-kit/launcher/`, copied unchanged from ToyCommander--QilinRecomp at launcher version 2); `tools/player-kit/games.sh` writes its `kit/game.txt`: a folder input, both CPUs' lifts (the sound CPU's into `gen/sound`), 1.2 GB per compiler, the ROM folder as `apb`'s argument.
- `qilin identify <rom-dir> --json`: what a ROM folder is, as the launcher's contract has it (one JSON object; exit 0 for the rev 7 set, 3 for another set, 2 for a folder that can't be used), in words for the player: the right set; which files are missing or damaged; MAME's other APB sets (revisions 1 to 6, the German and French versions) by the program ROMs only each has; another game's ROMs; an empty folder, a folder with `apb.zip` still zipped, or a file. Unit tests on a made-up set, and the launcher's own build test on the real one.
- CI builds the three downloads on every push and attaches them to the release of a `vX.Y.Z` tag once checked: the Windows one on Windows (`tools/player-kit/check-windows.ps1`: unpacked into a folder whose name has spaces, brackets and letters outside the ANSI code page, its own `qilin.exe` reads a ROM folder named that way and answers `identify`, its own compiler builds the game as the launcher does with `link_check.cpp` for the lifted ROMs, and the game starts), the Linux ones on each processor (`smoke-linux.sh`: the layout, the bundled zig compiling, the game linked and started, glibc 2.35 at most; the launcher's and the unit tests built with that zig), the Mac one on Apple silicon and on Intel (`check-macos.sh`: universal, signed, the game built with Apple's clang and started). CI's Windows build runs the launcher's build test.
- The settings menu's pages change with Page Up and Page Down, or a controller's LB and RB.

### Changed
- **The Windows download** starts with `Play APB.exe` (the launcher) where it had `Play APB.bat` and `kit\play.ps1`; Ninja is no longer bundled. Unpacked over an older download, the launcher removes what that left (`Play APB.bat`, the top-level `APB.exe`, `kit\play.ps1`, Ninja and its files, the old `work\gen-sound` and objects: game.txt's `old_files`); the ROM folder is asked for once more, as the old download kept it only in `apb.ini`. The game is built in `work\` (`work\APB.exe`). `Check controls and performance.bat` now starts that built game with the recording, timings and controller report, without building; the Linux and macOS READMEs give it as a command line. The download's flags (`kit/build-flags.txt`, was `kit.ninja`) are unchanged: `-O3`, plus the player's own processor (`-march=native`; `-mcpu=native` on ARM).
- Dear ImGui's SDL_Renderer backend (`imgui_impl_sdlrenderer3.*`, the launcher's) is vendored beside the others, unmodified, from the same commit (v1.93.0).
- README rewritten to the layout shared by the QilinRecomp projects: what works and how to build and play it, without the development history.
- The watchdog running out resets the board and the game starts again, as the cabinet's does, with a note in the window; it no longer ends APB. The board's reset also resets the Slapstic, the sound latches and the interrupt lines, as MAME's does.
- A sound command or sound reset written by the main CPU reaches the 6502 when it is written: the sound CPU runs up to that moment first, as MAME synchronises these writes, rather than seeing it from the start of the main CPU's slice (up to 11 sound cycles early). The MAME-core reference run does the same, and the two still give identical frames.
- Speech is interpolated to the end of every frame's sound: each frame's mix stops one speech period short and the next frame's carries on, where the last few output samples of a frame held the previous speech sample (a small 60 Hz artefact while speech played).
- The picture's colour conversion works in 32 x 32 blocks: 0.08 ms a frame, from 0.45 ms (the largest per-frame cost in the player). Tile, sprite and character lookups wrap with a mask rather than a division: the CPU-side picture 12% faster. Pictures are identical.

### Fixed
- **Settings menu (F1).** A controller alone can finish or cancel "Set up a pedal": the menu's navigation stays on while a pedal or wheel is being found, and Start closes it. Typed slider values are clamped to each slider's range, so no setting can make the steering dead or reversed, or overflow the friction force. A wheel's saved setup keeps every change made to it when another wheel is plugged in, found or chosen. "Back to the defaults" resets the controls in use and keeps the other wheels' setups and the MOZA SDK's place. The pedal meter and "Dial counts this frame" show live readings while the menu is open. Closing the menu with A, Space or Enter doesn't press that button in the game: every button held when play resumes is ignored until it is let go. Keys released while the menu was shut no longer leave it scrolling by itself, and the press that ends "Look at the picture" no longer opens it again. Escape closes an open drop-down first. A controller used in another window doesn't open or work the menu. The menu is sized by the display's content scale (no longer twice the size on a Retina Mac) and resizes when the window moves to a display with another scale. Escape, F1, F2, F3 and F11 can't be bound to a game control, even by editing apb.ini.
- `--no-vsync` with "Match the display" saved no longer runs the game unlocked and too fast for two seconds at the start (with a false "Locking didn't hold" note); the Display page says vsync is off for the run, and changing a picture setting doesn't turn it back on.
- A lost graphics device (a driver reset or crash, a GPU removed) or a lost window surface saves the high scores and an input recording, then says what happened in a message box, instead of closing the window with no explanation.
- Without a mailbox present mode, vsync uses the shortest queue, so frames don't wait behind each other (up to two frames of lag at 60 Hz). Starting minimised no longer stops APB with "the settings menu couldn't start". The swapchain's composite alpha is always one the surface supports.
- An input recording made in the player replays exactly: the controls are applied and recorded at vblank, where replays apply them, so an ADC conversion ending between vblank and the end of the frame can't see different inputs.
- Sound board: a reset pulse shorter than one main-CPU slice still resets the 6502. A command written just after the reset is released still interrupts it. The 244 Hz interrupt starts again from the release, as in MAME.
- Moving the data folder copies each file as saves are written (flushed, then renamed into place) before removing the original, so a power cut can't lose the high scores.
- The launcher and the build script work from folders with `[` or `]` in their names, and from a ROM folder at the root of a drive. Play opened from inside the zip says to unpack it instead of flashing shut, and a failed run always waits for a key. A second Play while one is building says so instead of building over it. A ROM folder holding a zip says to unpack it, and the verification's summary line is always shown. Replacing APB.exe is retried while an antivirus scan holds it, then says what to do. `-Rebuild` compiles everything again. A missing Vulkan driver is reported before building. The folder picker opens in front of the console.
- `qilin` reads its command line as UTF-8 on Windows when built with MSVC (the build from source), so ROM folders with characters outside the ANSI code page work there as they already did with the download's own build.
- `build-apb.ps1` finds Visual Studio 2022 17.10 or later with the C++ tools (2026 too) rather than any Visual Studio, and suggests `-RomDir` when the saved ROM folder doesn't verify.
- Recompiler, none of which changes APB's lifted code: the T-11 analysis works each location out again from its latest bank state (a jump or call into a ROM window could keep a target from a visit with another bank). A byte instruction writing PC replaces only its low byte, as MAME does. `RTS SP` leaves SP as MAME does. MTPS takes an interrupt it unmasks even with no successor in its function. The value-range pass doesn't read a byte instruction's flags as the whole register's, and a trap's handler may change any register. Labels are worked out once a function rather than once a label.
- `qilin_difftest` builds with libc++ (a missing `<algorithm>`). The launcher test runs under Windows PowerShell 5.1, the shell `Play APB.bat` uses, with the execution policy bypassed, from a folder with brackets in its name.
- The player kit's launcher hashes files with .NET rather than `Get-FileHash`, which is missing when Windows PowerShell inherits a PowerShell 7 module path (started from pwsh, for example), and stopped the launcher. The hashes are the same, so existing builds aren't redone.

### Removed
- **Wheels that stop at a lock** (belt or gear driven, such as the Logitech G920, or a direct-drive base with a software stop). APB's cabinet wheel spins freely and never stops; only a direct-drive wheel turning freely can drive it, through the MOZA physical angle or a wrapping joystick axis, besides the keyboard, gamepads and a mouse or spinner. Gone: the *Limited rotation* wheel behaviour, its maximum angle and presets, the G920 setup and the held-at-stop steering (`wheel_edge`, `wheel_edge_rate`, `wheel_wrap` are no longer written). A settings file from an older version with a wheel set up for limited rotation loads with steering back on the keys and gamepad; one set up as a wrapping axis keeps its wheel. A wrapping axis's degrees per cycle now defaults to 360.
## [0.23.0] - 2026-11-22

### Fixed
- Data-folder migration retains conflicting old files for manual recovery. Previously an old high-score/settings file could be deleted just because a current file had the same name, even though it was never copied. Unreadable source folders now report failure rather than appearing empty.
- If neither EEPROM copy is readable, autosave and exit-save preserve the original files instead of replacing them with factory state. The error explains how to repair or move them aside before restarting; valid backup recovery remains automatic.
- Settings accept a UTF-8 BOM from Windows editors and reject incomplete reads before applying configuration.
- The Windows kit checks archive, lifter, build flags and launcher content hashes as well as the version. Replacing kit files under the same version now rebuilds the executable. Installation stages a complete executable and retains `APB.exe.previous`; a failed replacement leaves the existing executable and build stamp intact.

### Changed
- Ordinary SDL-enabled builds compile and link the complete player, scheduler and app against empty dispatch fixtures, without requiring ROMs. This covers player code on all six CI platforms rather than only the Windows kit build. The fixture is a build check, not a playable game.
- Linux CI requires a working Vulkan renderer test rather than silently skipping when Mesa fails to initialise. Local machines without Vulkan can still skip it.
- Regression checks cover migration conflicts, unreadable EEPROM protection, backup write failure and BOM settings. The Windows launcher fixture checks content-based rebuilds and locked-executable failures. [Validation and remaining hardware checks](docs/reliability-0.23.md).

### Removed
- **The in-between frames prototype (`qilin_tween`).** Drawing frames between the game's for high-refresh displays needs the next frame first, which adds a frame (about 17 ms) of delay: too much for a driving game, the owner decided. It was never in the game; the roadmap now lists it as ruled out.

## [0.22.0] - 2026-11-21

A pass over the game as a player meets it: the controls, the menu, the window and where it keeps its files.

### Added
- **A gamepad's Start is siren/start**, with A: Back drops a coin in, Start starts the game. Back + Start is still the menu's: neither counts while the other is held with it, in either order of letting go, and a Start that closed the menu doesn't start a game until it's let go.
- **A gamepad's d-pad is the arrow keys**: left and right steer (at the keys' 60% of full speed), up is the gas.
- **Volume** on the menu's Game page (0 to 100% of the board's own level), kept in `apb.ini` (`volume`).
- **"Paused: click the window to carry on"** over the picture while the game waits because its window isn't the active one. Before, the picture simply stopped (and a window that opened behind another one stayed blank).

### Changed
- **The Windows download is now `ApbArcade--QilinRecomp-<version>-windows-x64.zip`**, and unpacks to a folder of that name, as Ghoulies' and Punch-Out's are named after their repositories (it was `APB-QilinRecomp-…`). Its contents, and the game's data folder, are unchanged.
- **The repository is now Qilin1066/ApbArcade--QilinRecomp** (renamed by the owner, as were the sister projects: GBTGhoulies--QilinRecomp, PunchOutWii--QilinRecomp, and Beat the Beat's, now RhythmHeavenFever--QilinRecomp; GitHub redirects the old names). Links and docs follow. The download keeps its name, `APB-QilinRecomp-X.Y.Z-windows-x64.zip`, and the data folder is unchanged.
- `docs/naming.md` records the window's title, the data folder and the menu's keys, as the sister projects' do.
- **The game's files are in `qilin/apb`, as the other QilinRecomp projects keep theirs**: `%LOCALAPPDATA%\qilin\apb` on Windows, `~/Library/Application Support/qilin/apb` on macOS, `$XDG_DATA_HOME` or `~/.local/share/qilin/apb` elsewhere. They were in SDL's preferences folder for `Qilin/apb` (`%APPDATA%\Qilin\apb` on Windows). The first run brings the settings, high scores and their backup across: every file is copied before any old one is removed, nothing is overwritten, and if a copy fails the old folder goes on being used. The build scripts and the Windows download read the ROM folder from either place.
- **A wheel's own buttons work without being set up** where SDL knows the wheel as a gamepad (A, B, X, Start, Back and its d-pad): only its stick and triggers are left out once it's bound as the wheel, since those are the wheel and pedals themselves. A real gamepad with one trigger bound as the pedal keeps its stick and buttons (binding it used to switch the whole pad's defaults off).
- **Every controller works the menu**, not only the first one SDL lists (which can be a virtual pad or a wheel's base).
- **The menu fits APB's narrow upright window**: a slider's or list's label goes on a line of its own above it where it would be cut off, rows of choices wrap, and the buttons table keeps set column widths (a new binding was written one letter to a line).
- The window is titled **APB**, as the other recomps name theirs after the game (the graphics device is on the Display page), and SDL is told the same name for the system's sound mixer.
- The READMEs: the gamepad controls, the data folder, and the standalone-MAME result (it passes with MAME's scheduling).
- **Licence: GPL-3.0** (`LICENSE`), as in all the QilinRecomp projects, in place of MIT: anyone may use, share, change and sell it, but whatever they distribute that is built from it must come with its full source under the same licence. Earlier versions stay under MIT.

### Fixed
- **Setting a control to Space, Enter or a controller's A didn't take** when "Set" had been reached with the keyboard or the controller: the same press pressed "Set" again. While a control is being set, the press is only that control; and a controller's Start no longer closes the menu in the middle of it.
- **Back + Start opened or closed the menu again on any other button** pressed while the two were held.
- **The frame-time readout (F3) counted the time away from the window as one long frame** after coming back.

## [0.21.0] - 2026-11-21

### Changed
- **The settings menu is laid out as in the other QilinRecomp projects** (Punch-Out!!, Beat the Beat, Grabbed by the Ghoulies): "APB - settings (the game is paused)" with Close (Esc) and Quit the game at the top right of every page; Controls, Display and Game pages with Controllers, Steering, Gas pedal and Buttons and coins sections; *Back to the defaults*; a line of the shortcut keys; Window, Picture, Refresh rate and Graphics device sections; a Preset list; "Plain", "Smoothed pixel art" and "CRT television"; the CRT sliders in percent; *Look at the picture*; and an About section with the version, the settings file and the saves folder. The menu scales with the display (1.25x times its scale, as the others). Text wraps in APB's narrow upright window. No setting's meaning changed.
- **Back + Start opens the menu on a controller** (Start alone closes it), as in the other recomps, instead of Start or Guide. Back is still coin 1, but counts as a coin only once it's been held for three frames (50 ms) without Start, so opening the menu doesn't drop a coin in. Checked in `qilin_input_tests`.
- **Project licence: MIT** (`LICENSE`), as Beat the Beat's. The README's new Licence section lists what keeps its own licence (the vendored and fetched code) and that the game is Atari Games'.

### Added
- **Frame times (F3)**, as in the other recomps: frames a second, the 1% and 0.1% lows over the last 20 s, the worst frame, the display's refresh and a graph of the last four seconds, top left. Kept in `apb.ini` (`performance_overlay`); also on the Display page. F3 and F11 can no longer be bound to a cabinet button.
- **MAME-scheduling diagnostic mode** (`qilin_run --mame-scheduling 1`, and `mame_compare.py --mame-scheduling --boot-offset 0`). Port MAME 0.264's device scheduler, time arithmetic and every APB timer into the diagnostic runner only, so the recompiled CPUs take turns exactly as in standalone MAME. The standalone-MAME comparison now **passes** in this mode: all five sampled pictures identical, coin-window audio correlation 0.999919, identical sound commands, identical graphics replays. Scheduler logs match an instrumented MAME 0.264 line for line for 20 s of boot and 26 s of the scenario (`--mame-log`, `--mame-log-until`). `--mame-pixels 1` captures what MAME's Lua `pixels()` returns. The player keeps its own scheduler. See `docs/independent-mame.md`.
- **MAME 0.264 switch in the reference 6502** (`mame0264`, off by default): live interrupt check at the end of prefetch and 0.264's BRK vector choice. The vendored core is from a newer MAME commit; the switch is used only by the diagnostic mode.

### Fixed
- **Graphics replay paired the wrong frame with MAME's picture.** MAME's `pixels()` at the end of frame N is the buffer drawn during frame N−1, in frame N's palette; `mame_video.lua` now captures that pairing.
- **Lifted main-CPU code ignored a cycle-count change made during a bus access.** Reload the counter after each access. Normal play never makes such a change, so results are unchanged; all 16 tests, including the six ROM parity runs, pass.

## [0.20.0] - 2026-11-20

### Fixed
- **Windows player command-line paths used the active legacy code page.** Convert the original UTF-16 command line to the runtime's UTF-8 convention before parsing, so Unicode recording/report paths work. The real-process Windows launcher test uses the same conversion and a folder with spaces and a non-ASCII character.
- **ADC0809 reads bypassed conversion and result holding.** Match the original MAME device's 625 kHz conversion phases: initial `0xFF`, first sample 32 main cycles after the start strobe, a second sample at 1,056 cycles, held data between conversions, restart on a new strobe and disconnected channels 4–7 reading high rather than aliasing pedals. An isolated original-MAME probe confirms the boundaries; unit tests cover those phases, restart and the high byte lane. All four 6,000-frame shared-board CPU parity scenarios still pass. This corrects a board-model gap, not the full independent timing divergence.
- **The Windows download's README overstated independent equivalence and described obsolete button names.** Clarify shared-board CPU parity versus the still-failing standalone-MAME comparison, and document siren/start and fire correctly.

### Added
- **One-click Windows hardware check** (`Check controls and performance.bat`). Reuse the normal first-build/update path, then capture an input movie, timings, an automatic controller report and process logs in a unique session folder. Include an R5/G920, pedal, buttons, pause/focus/reconnection and gameplay checklist with places for actual driver/firmware versions and observations. This prepares real-machine verification; no physical wheel or display test is claimed. Windows CI tests real child-process argument quoting with spaces/Unicode and independent session folders, without ROMs or drivers.
- **`apb --controller-report FILE`** saves wheel diagnostics automatically on exit. Reports and profiles now include the actual GPU, display refresh, window size, vsync/display-lock state, effect/scaling mode, frame/presentation counts, validation errors and audio queue/open/starvation counters. Snapshot audio counters are thread-safe; virtual-audio tests check reconnect and sample totals.
- **Frame-stall records** in performance reports: count intervals above 25/50 ms and keep the 32 longest, including the game frame and intervening simulation time. Exclude paused intervals and retain exact aggregate counts even when percentile sampling is bounded. Synthetic timings test both recorded stalls and pause exclusion.
- **Explicit scheduler isolation experiment** in the independent MAME harness: `--interleave-probe N` inserts timer boundaries every N main cycles in MAME, and `--native-quantum N` sets the diagnostic native quantum. Defaults retain original MAME scheduling and 64 native cycles; reports clearly label the experimental boundaries. At 64 cycles the first observed main-CPU lead falls from 13,443 to 45 cycles and the first differing command is postponed from index 7 to 37; at 16/16 it is postponed to 79. Residual full-game differences remain. Fresh default baseline pixel counts are 0, 0, 3,038, 52,846, 25 and coin correlation is 0.769452, below the unchanged threshold. All five same-state graphics replays still match exactly, and isolated chip replay remains above 0.999 on its long window.

## [0.19.0] - 2026-11-20

### Added
- **Input recording and replay** in the player and headless runner (`--record FILE.qir`, `--replay FILE.qir`). Store initial EEPROM and every cabinet input, with version metadata, ordered frames and CRC32 checks. Recover only complete validated records after an interrupted recording; refuse to overwrite an existing recording. Playback leaves personal high-score EEPROM untouched. A seeded 6,000-frame regression requires identical frame hashes and byte-identical synchronous/worker WAVs. See `docs/input-movies.md`.
- **Controller diagnostic export** from Controls. Save device identities, observed axis ranges, pedal calibration, wheel mode, actual haptic status and optional MOZA physical-angle range to `controllers.txt` beside the settings file. Virtual-device tests cover observed endpoints. Real R5/G920 verification remains pending; an endpoint is not proof of unlimited rotation.
- **Optional performance reports** (`--profile FILE`) for simulation, video CPU work, sound-worker work, input, recording, upload, UI, presentation and pacing. Exact aggregate mean/max and bounded sampled percentiles; reports save atomically after the worker joins. A 6,000-frame development-runner benchmark measured about 0.56 ms simulation per frame with drawing and threaded audio; physical GPU/USB and presentation still require measurement. See `docs/profiling.md`.
- **Independent graphics replay** (`qilin_video_trace` and `mame_video.lua`). Capture original MAME's read-only per-band video state at partial-update boundaries, then render it without running either native CPU. All five sampled original-MAME pictures replay with zero differing RGB pixels. Reject truncated captures, gaps, overlaps and inconsistent end counts. The original full-game comparison remains strict and still fails; this isolates sampled renderer fidelity from execution timing.
- **Original-MAME startup scheduling probe** in the comparison report. Record early command writes/reads and the main CPU's saved local clock to make CPU interleave differences observable without modifying MAME's memory or scheduling.

### Fixed
- **Initial raster phase started in the visible area.** Start at vblank line 384, schedule visible line zero 12,800 main cycles later and complete the first frame at 166,400 cycles, matching original MAME's initial screen phase. Shared-board CPU parity still matches all 24,000 checked frames. Full-game coin correlation improves to about 0.786 but is still below the independent comparison threshold; this is not a full equivalence claim.
- **Live controls were sampled before pumping the latest SDL events.** Sample after the event pump at the same frame boundary, before either CPU resumes. Replay retains its vblank timing, and paused controls still rebase on resume.
- **Video pointer arithmetic could form out-of-bounds pointers** for sprites clipped at the left edge and after the final rotated BGRA pixel. Use bounded row/index addressing; clipped and flipped sprite tests cover the renderer change.
- **Main-to-sound clock conversion could overflow after roughly 18 hours.** Split large timestamps into quotient and remainder while retaining the normal fast path; tests cover positive and negative long-duration values.

## [0.18.1] - 2026-11-20

### Fixed
- **Fractional sound clock was labelled as an integer rate.** The chips emit 14,318,181 / 256 = 55,930.39453125 stereo frames per second, but WAV files labelled those samples as 55,930 Hz. This accumulated about 26 samples of timing error by 65 seconds. WAV export now converts from the exact rational source clock with a 32-tap, 1,024-phase windowed-sinc filter and exact output-frame counts; playback's initial frequency ratio also accounts for the fractional chip rate before device drift correction. The chip model itself is unchanged. Tests verify duration, an analytic tone, independent stereo/DC gain and invalid parameters; synchronous/worker WAV parity remains required.

### Added
- **Independent audio-chip replay** (`qilin_audio_trace`, no ROMs required). Feed original MAME's timestamped sound-bus writes through the native chips/mixer while excluding CPU scheduling and controls. The MAME comparison now requires a byte-identical native-trace replay as a positive control and reports separate MAME coin/long-window replay correlations. Trace end markers prevent incomplete captures from becoming successful comparisons; ROM-free tests cover truncated, unordered, malformed and out-of-range traces. The new capture gives a byte-identical native positive control and MAME replay correlations above 0.999 over 14.5–74 seconds, with levels within 0.003 dB on that long window. The overall comparison still requires the original full-game picture/audio checks and remains failing, so isolated chip results do not hide remaining scheduling differences.
- **Diagnostic scheduler quantum** (`qilin_run --quantum CYCLES`), with positive 32-bit validation, for investigating CPU interleave differences. The player and default regression runs retain their original 64-cycle quantum; large values change CPU interaction and are not a gameplay recommendation.

## [0.18.0] - 2026-11-20

### Added
- **Versioned Windows downloads** now derive their version from CMake; main builds add a development suffix, and a release tag must match the compiled version.
- **Independent wheel profiles.** Calibration, free/limited rotation, maximum angle, MOZA SDK preference, pedals, buttons and friction are remembered per wheel GUID. Select a saved setup in Controls; a different connected, previously configured wheel is restored automatically when the selected one is absent. Display and ROM settings remain shared. Existing settings files are read unchanged. Virtual-wheel tests cover profile persistence, selection, disconnect fallback and shared settings.
- **Automatic audio-device recovery.** A missing audio subsystem or playback device no longer prevents startup. The mixer keeps chip state current during outages; playback retries once a second and on device events, then prebuffers current audio instead of replaying stale sound. Dummy-device tests cover an initial outage, reopening, pause and restart. Unexpected mixer exceptions are still reported separately.
- **Independent bus traces.** The MAME comparison now captures sound-chip/latch traffic, main-CPU control/ADC reads, coin edges and timing, with a compact first-divergence summary. `qilin_run --input-trace FILE` complements `--io-trace FILE`. The first different sound-command value in the baseline is command index 7 during startup, before coin insertion; POKEY RANDOM is first read much later. The picture/audio comparison still fails its original strict criteria, and this release does not claim full standalone-MAME equivalence.

- **Crash-resistant settings and high-score saves.** Flush unique sibling temporary files before atomically replacing the destination (including Unicode Windows paths). Changed EEPROM saves every five seconds, on pause and exit; retain the previous complete 512-byte save in `.bak`, recover an incomplete primary without partially overwriting factory state, and notify on recovery or storage failures. Recovery, failure cleanup and throttling are tested without ROMs.
- **Audio mixing on its own worker.** Preserve timestamped chip writes and speech in ordered, bounded frame batches; apply backpressure instead of dropping PCM. Playback prebuffers, refills after starvation, clears stale sound on pause, and gently corrects clock drift within 2%. Worker failure shuts sound down with a notice; the game continues. Unit tests exercise exact PCM, queue reuse and failure; SDL dummy playback covers pause/restart. Optional `qilin_audio_parity` requires byte-identical synchronous/worker WAVs over a 6,000-frame credited game.
- **Repeatable independent MAME comparison** (`tools/check/mame_compare.py`, documented in `docs/independent-mame.md`). Capture original MAME 0.264 pictures and coin audio with local ROMs, use an explicit startup offset, report exact pixel differences, stereo correlation, lag and band levels, and retain mismatch masks. This new baseline does **not** pass: three of five pictures match exactly; two differ, and coin waveform correlation is about 0.746 despite nearly identical RMS levels. These remain investigation items; the older equivalence claims are not a current independent pass.

- **Simpler wheel settings:** choose *Free rotation / direct drive* or *Limited rotation / belt or gear driven*. Limited rotation has a numeric maximum-angle field and presets, expressed as total travel (900° means 450° each way). Free rotation has no maximum-angle field; its source and any axis-period calibration sit under *Advanced wheel input*. Existing saved input settings determine the selected behaviour, with no migration or reset. The R5/G920 quick setups remain available.
- **Wheel input for continuous rotation, and explicit R5/G920 setups.** Continuous wrapping SDL axes are unwrapped per motion event, so turns between game frames are not lost; the axis-period measurement accumulates that same signed travel. The G920 setup uses a 900-degree limited axis with held-at-lock steering. The optional MOZA R5 physical-angle setup reads degrees from the user's Windows x64 MOZA SDK 1.0.1.8 DLL and bypasses a clipped joystick axis; the DLL is not bundled and no Pit House settings or motor motion commands are issued. Errors and angle discontinuities rebase instead of replaying old movement. The page shows the physical-angle connection and actual friction/damping status. See `docs/wheels.md` for setup, SDK requirements and pending hardware verification. Virtual-wheel and arithmetic tests cover seam crossings, multiple complete turns within a frame, reversed input, pause/calibration and reconnection; a Windows test DLL exercises the SDK ABI without proprietary files.
- **Optional gameplay regression tests using local ROMs** (`QILIN_ROM_DIR`, `ctest -L parity`): compare all 6,000 frame-colour hashes of attract mode, a credited game, a seeded random player and self-test between the lifted CPUs and MAME's reference cores on the shared board/video models. The credited game inserts two coins after startup, presses the real siren input and acknowledges the briefing. Missing or truncated output, runner failures and the first different frame fail the test; logs and hashes stay in the build directory. No game data is distributed, and the default tests still need no ROMs.

### Fixed
- **The POKEY RANDOM register used a cycle-count hash.** It now returns the real 9-bit or 17-bit polynomial sequence, advances at the chip clock, observes AUDCTL mode selection and SKCTL reset/hold, and preserves per-chip phase when copying board state. Tests cover both full periods, resets, large time jumps and independent chips. This fixes an accuracy gap; it does not remove the independently measured startup divergence.
- **Alt-Tab/minimising left gameplay and wheel effects running.** Losing focus releases game controls, suspends game haptics, clears audio playback and pauses game time; returning rebases steering and resumes pacing. An already open menu stays open, and menus cannot reactivate controls while unfocused. Virtual-controller tests cover focus loss, menu interaction and steering rebasing.
- **Scripted negative steering silently became zero.** All four headless tools now accept signed steering counts (-128..127), reject malformed/overflowing script values, out-of-range pedals or switches, invalid button specifications and missing option values before ROM loading. Regression tests cover left steering and malformed scripts.

- **Force feedback was requested without initialising SDL haptics.** Input now owns a matched haptics subsystem reference, releases effects on disconnect, and reports unsupported/failed friction, damping or autocentre requests in the menu. Steering still works without a haptics driver.
- **Paused or reconnected wheel motion could enter the game.** Pausing/resuming and hot-plugging discard pending movement and establish a new position; reports already queued during a pause are not replayed. Stick/mouse fractions and the smoothed keyboard/gamepad pedal are cleared too.
- **The ROM-folder picker shared an ordinary bool and strings across its callback and the main thread.** SDL permits that callback on another thread. Completion now publishes the result through an atomic release/acquire handshake.
- **The primary button did nothing** (gamepad A, Z / Left Ctrl and the first saved button binding). It used Paperboy's IN0 bit 7 (`0x80`), which APB marks unused. It now drives APB's siren/start on bit 3 (`0x08`); fire stays on bit 1 (`0x02`), and X / Space / C remain an alternate siren. The menu and README name the actions. The random player now uses the same corrected mapping. The virtual-controller regression fails on the old mapping; a ROM run confirms the siren starts a credited game and dismisses its briefing.
- **Malformed saved controls could cause invalid memory reads or broken steering.** Bindings now require whole integer indices, valid scancodes and supported axis/hat directions; keyboard reads also check SDL's array bounds. Numeric settings reject non-finite, overflowing and partially parsed values and keep their defaults instead. Regression tests cover damaged settings alongside the existing settings round-trip and virtual-controller tests.

## [0.17.0] - 2026-11-20
The first release with a Windows download that needs nothing installed, and the first with CI green on every platform since 0.15.0 (Windows had failed unseen). Also: the looks, presets and speed options; controllers found in the background; the ROM folder remembered and asked for; one-step build scripts; stick steering with a curve; and cars no longer vanishing in play. The project is now ApbArcade-QilinRecomp.

A soak test after all of the below: 24 random-player games of an hour each (216,000 frames, 24 hours of game time in all) run natively with no stop of any kind (watchdog, unlifted code, crash), and 4 of them identical to MAME's cores on every frame for the whole hour.

### Added
- **A Windows download that needs nothing installed** (`tools/player-kit/`, built by `.github/workflows/player-kit.yml`: on every push to main as an artifact, and attached to the GitHub Release of each `vX.Y.Z` tag). About 80 MB zipped, 320 MB unpacked:
  - everything but the game's own code, prebuilt: `qilin.exe`, and `libapb_kit.a` (apb's main program, the scheduler, the board, video, sound, SDL3, Dear ImGui, merged; CMake's `QILIN_PLAYER_KIT`), with the headers the lifted code needs and its flags (`kit.ninja`);
  - a compiler: LLVM-MinGW 20261104 (Clang 23, Apache-2.0 with LLVM exceptions; the mingw-w64 runtime's permissive licences), trimmed to x86_64 (`trim-toolchain.sh`), and Ninja 1.13.2 (Apache-2.0); pinned by SHA-256 in the workflow;
  - `Play APB.bat`: the first time (and after an update) it finds or asks for the ROM folder, lifts both CPUs, compiles the 18 files with the bundled compiler and links `APB.exe`; then, and every time after, starts it;
  - every licence, in `LICENSES/`.
  Visual Studio isn't used: its licence doesn't allow bundling it. Cross-built on Linux. Checked here under Wine: the unit and controls tests pass; a credited game's 20,000 frames from the Windows build are identical to the Linux build's; the download, unpacked into a folder with spaces in its name, built the game with its own script and compiler in about 2 minutes and played attract mode; a second Play started it in a second. `qilin_kit_link_check` links the kit with stand-ins for the lifted code, so CI shows it's complete without ROMs.
- **`Play APB.bat` and `Update APB.bat`** (Windows, double-click): play (building first if it isn't built), or pull the latest code, rebuild what changed and play. `tools/build-apb.ps1` now finds Visual Studio's CMake and Git itself (vswhere), so it runs from any window; asks for the ROM folder with a folder picker; takes `-Pull`; and ends any failure with one red line and an error code. Not yet run on Windows itself (the script's logic is tested under PowerShell 7 on Linux).
- **One-step build scripts:** `tools/build-apb.ps1` (Windows PowerShell 5.1 and PowerShell 7) and `tools/build-apb.sh` (Linux, macOS) configure, build the recompiler, verify the ROMs, lift both CPUs and build `apb`, saying which step failed if one does; `-Run`/`--run` starts the game. With no ROM folder given they use the one `apb` saved. Both run end to end here (the PowerShell one under PowerShell 7.4 on Linux).
- **`qilin lift` leaves files that wouldn't change alone**, so rebuilding after a lift recompiles only what changed (the generated code takes Visual Studio 10-30 minutes from scratch), and removes files an earlier lift wrote that this one doesn't (the build compiles every `.cpp` in the folder).
- **`apb` remembers the ROM folder** (`rom_dir` in `apb.ini`) and starts with no arguments. With none saved, or a folder that no longer holds a verified set, it explains what's needed and asks with the system's folder picker (SDL's: the native one on Windows and macOS, zenity or the desktop portal on Linux), and asks again, saying what's missing, while the folder chosen doesn't verify. Cancel quits. A folder given on the command line that doesn't verify is still an error. Tested under a virtual X display with zenity: the folder chosen, verified, saved and the game started; a saved folder without the ROMs reported and asked for again.
- **Controller notices in the window:** each controller found at start-up, connected or disconnected (or found but not openable) is shown for five seconds in the corner, with the settings hint; "No controller found yet" when there's none.
 (with vsync): exact or matched to the display.**
  - *Exact* (the default) keeps the cabinet's 60.1 Hz, and the window now shows the newest finished frame at each refresh (Vulkan's mailbox mode, still tear-free, where the driver offers it).
  - *Match the display* locks the game to a display within 1% of 60 Hz, or of 120, 180 or 240 Hz, where each frame is shown 2 to 4 times (`present_again`). Every frame is shown in turn, with a two-image swapchain so at most one waits; at 60.00 Hz the game runs 0.16% slow. On other rates (50, 75, 144 Hz) and variable-refresh displays the exact speed is kept, which a variable-refresh display shows perfectly anyway.
  - Locked, `apb` checks that the display really paces it. Over two seconds (after the first half second) it must run within 2% of the display's rate; else locking ends and the page says why, so a display that doesn't wait (remote, virtual, a driver ignoring vsync) can't make the game race. Checked on an Xorg dummy display reporting 60.02 Hz with no real refresh: the lock was dropped after a second, and the run went on at 60.1 Hz.
  - The page says what's happening ("Locked to this display's 60.00 Hz: the game runs 0.16% slow").
- **Presets on the Display page**: *Original* (whole multiples, plain pixels: the arcade's picture, and the default), *Arcade monitor* (as big as fits, the CRT look) and *Smooth* (as big as fits, smoothed pixel art). One click sets the picture's size and look (the CRT's sliders back to their defaults); full screen, the display, vsync and the device are left alone. The preset the settings match is highlighted, else "(set by hand)". Checked in `qilin_input_tests`.
- **Looks for the picture** (the settings menu's Display page): plain pixels (a blit, as before), smoothed pixel art, or a CRT. Saved in `apb.ini` (`effect`, `crt_scanlines`, `crt_mask`).
  - *Smoothed pixel art:* an edge-directed upscaler written for this project after the idea of Hyllian's xBR. Where the colours around a pixel's corner say an edge crosses it (at 45 degrees, or shallow or steep at 1:2), the part of the pixel beyond the edge's line takes the neighbour's colour, anti-aliased to one window pixel. Flat areas and straight edges stay exactly as drawn.
  - *CRT:* each raster line is a beam whose height grows with its brightness, with darker gaps between lines, and an aperture grille's phosphor stripes, added up in linear light. APB's monitor stood upright, so the scanlines run down the screen (`Config::upright_tube`). The gaps fade out below about two window pixels a line, where they'd only make moiré. Scanline and stripe strength are sliders.
  - The renderer draws an effect with a fragment shader over the picture's rectangle, in a dynamic-rendering pass the menu shares. The shaders are GLSL in `recomp/runtime/gfx/shaders/`, compiled by `compile.sh` (glslc, checked by spirv-val) to SPIR-V kept beside them, so a build needs no shader compiler. No effect is still a blit.
- **The window's picture without a window** (`Config::output_width`/`output_height`, `read_output()`): `present` also draws what a window that size would show, scaled and through the effect. `qilin_run --look EFFECT:WxH` saves `--frame-out` frames that way. The renderer tests check it plain, smoothed and CRT on llvmpipe with validation.
- **In-between frames, a prototype** (`qilin_tween`, needs ffmpeg): records each band of each frame (scroll, tile banks, video RAM, the resolved motion objects), then draws frames between the game's at in-between scroll and sprite positions, at a raised resolution so fractions of a pixel show. Each sprite is matched to the next frame's (the same sprite within 32 pixels, or one of the same colour and size within 16, as when a car turns), and the text layer and palette come from the nearer frame. It checks itself first: each recorded frame drawn at t = 0 is the reference renderer's, pixel for pixel (601 of 601). In a random game, 1,797 of 1,800 in-between frames could be interpolated and 95% of sprites were matched. It writes a video with the game as it is beside the in-between version.

### Changed
- **The project is now ApbArcade-QilinRecomp** (the owner renamed the GitHub repo to `Qilin1066/ApbArcade-QilinRecomp`; GitHub redirects the old names). The download is `APB-QilinRecomp-X.Y.Z-windows-x64.zip`, unpacking to `APB-QilinRecomp`; the CMake project, README, docs, menu's About line and the download's README and build script follow. Entries below keep the names they were written with; the code and docs now use the new ones, as do references to the sister projects, renamed alike (GBTGhoulies-QilinRecomp, BeatTheBeat-QilinRecomp). Settings stay in `Qilin/apb`, so nothing saved is lost.

### Fixed
- **CI's Windows (MSVC) build had failed since 0.15.0**, unseen: three loops over a braced list of plain numbers (in `cfg.cpp`, the pedal test in `input_tests.cpp`, a `cfg` test in `tests.cpp`) took them as `int` and narrowed them to 16 bits, and the reference 6502's `dec_SP`/`inc_SP` passed an `int` as a byte; MSVC warns about both (C4244), and `/WX` makes that an error. GCC, Clang and MinGW don't warn, so local checks passed. The lists now have their 16-bit type and the stack pointer an explicit cast (noted in `m6502_reference.h`'s list of differences from MAME). Clang 19 with `-Wimplicit-int-conversion -Wshorten-64-to-32` finds a superset of these, for checking locally. Then MSVC reached the tests and reported a possible divide by zero (C4723) in the wheel's edge zone, where a test sets the zone's start to 1: the division only runs when it is below 1, and its divisor now has a floor, so the compiler can see that too.
- **Cars, the player's and the traffic, vanished and came back during play** (the owner: "unplayable"). APB uses two motion-object lists a frame, linking object 0 to the top half's list at line ~392 (in vblank) and to the bottom half's at ~194, and each link write asks for the picture to be drawn up to that line first, as MAME's `spriteram_w` does. Our renderer clamped the vblank request to line 383, so it drew the whole of the next frame there and then, with the bottom half's list from the frame before: the line-194 split never happened, and anything only in the top half's list was missing (in a monkey game, the cop car and its aiming reticle for 28 frames running). MAME's screen clips a request outside the visible area to nothing and starts each frame's drawing at line 0; ours now does the same (`Video::draw_through`, and `qilin_tween`'s recorder). Also added MAME's other forced update, which we lacked: atarimo's every 64 lines (`force_update`: drawn through lines 63, 127 ... 319), so each band shows the list and playfield of its time. Found by logging the link writes' lines in real MAME 0.264 (debugger watchpoint) and in ours: the same lines, 194 and 391-394, in both. Gameplay frames now keep a steady count of motion-object pixels where they dropped to none; attract-mode frames compared with real MAME's still match (all but two, where a table drawing in a row at a time meets the beam a fraction of a frame differently, our boot being that much ahead). A unit test draws through a vblank request and checks nothing was drawn and the list at line 0 is the one used; it fails on the old renderer. Lockstep with MAME's cores is unchanged (two monkey games, 6,000 frames each, every frame identical).
- **Steering with a gamepad's stick was far too quick and twitchy** (the owner, on an Xbox controller). The stick was straight (a small push already turned hard) and its full speed was 6 dial counts a frame, over two turns a second of the cabinet's wheel. It now has a response curve, the deflection past the dead zone squared, so half way over turns at 17% of full speed and small pushes make fine corrections; and full speed is 3 counts a frame. Both are sliders on the Controls page (with what they mean in the cabinet's turns a second), saved as `stick_speed` and `stick_curve`; the old `stick_counts` in a saved `apb.ini` is left behind, so everyone gets the new defaults. The arrow keys turn at 60% of full speed, unaffected by the curve. Tested in `qilin_input_tests`: fully over, half way and inside the dead zone.
- **`cfg.cpp` used standard algorithms without `<algorithm>`**: GCC's library includes it anyway; LLVM's libc++ (MinGW, and stricter macOS versions) didn't build it.
- **Three routines nothing reaches weren't lifted** (found by an audit that tried every ROM word outside code and tables as a code entry). The gap pass tested only a gap's first word, so code after data in the same gap was missed: a routine at 9398 and two `JMP @#f` stubs at 998A and 998E. Every word of a gap is now tried, lowest first. A word inside a gap must also read like a routine laid down beside code: two or more instructions (or a lone `JMP @#f`) that run into known code, or end exactly where known code or another such routine begins, with no `RTS` through a register other than PC, no PC as a plain source and nothing that traps. Without that, tables decode as code (powers of two are `RTS R0`, `BR`, `BNE`...): tried on its own, the wider scan took 27 pieces of data as code. No run has reached the three; they're lifted so that one would. The same audit of the 6502's ROM found nothing.
- **Two data words read as code inside real instructions** (D152 and D182, the operand words of the `MOV`s at D150 and D180). They were guessed from data words holding those values before the jump table at D146 was sized, and the overlap then cut that table short (its other targets were still found, as gaps). A guessed entry that turns out to lie inside an instruction the code's own flow reaches is now dropped, and the analysis runs again: the table has its four targets, and no instruction overlaps another anywhere.
- After both: 27,947 instructions in 805 functions; 0 seeds needed by the five reference runs; both differential tests 0 mismatches; the native run identical to MAME's cores frame for frame on all five.
- **Controllers were ignored while `apb`'s window wasn't the active one** (SDL's default). Started from a terminal on Windows, the focus can stay there; controllers now count either way. `apb` also prints each controller it connects to (or can't open), and `qilin_input_tests` now drives a hot-plugged virtual gamepad (A, Back, the right trigger, the left stick) through the default bindings.
- **With vsync, a queue of old frames could build up.** The game makes 60.1 frames a second and a 60 Hz display takes 60.0, so the swapchain filled until each frame shown was about two frames old: input lag. The newest frame is now shown at each refresh (mailbox), or, matched to the display, the queue holds one at most.
- **The paused menu ran unpaced with a present mode that doesn't wait** (mailbox, or vsync off): it now waits a frame's time unless the display paces it.
- **The black borders around the picture were cleared transparent** (alpha 0). They're opaque now, so a compositor that honours a window's alpha can't show through them.

## [0.16.0] - 2026-11-19
The whole game, natively, the same as MAME's cores frame for frame: both CPUs' lifted code on the board model, the video, the sound and the speech, and `apb`, the game in a window with a settings menu for any wheel, pedal, gamepad or spinner and for the display. Attract mode, a credited game, self-test and random games of up to 60,000 frames give the same picture on every frame as MAME's own T-11 and 6502 cores (`--frame-hashes`), on x86-64 and on ARM64. Rev 7 now needs no seeds: the analysis alone finds everything the game runs. Checked against MAME 0.264 itself: the same pictures, and the same sound (correlation 0.9985, every band that carries it within 0.4 dB).

### Added
- **The settings menu's Display page** (`apb`): full screen (also Alt+Enter or F11, menu open or not), which display the game is on, the picture's size (whole multiples, the sharpest; fit, keeping its shape; or filling the window), smooth or sharp scaling at sizes that aren't whole multiples, vsync, and the graphics device (from the next start). Saved in `apb.ini`; `apb` opens on the display it was last on, full screen if it was. `--no-vsync` and `--gpu N` override the saved choices for one run. The renderer takes them as `Config::scaling`, `smooth` and `gpu_name`, and `set_scaling` and `set_vsync` change them live; it lists the devices that can run it (`devices()`), and scales smoothly only where the device can blit with a linear filter from the frame's format (`smooth_supported()`). Still blits, no shaders; the black borders are cleared only when there are any. Checked under a virtual X display with a window manager and validation: full screen at 1280 × 800 fills (smooth), fits (smooth) and, at 1280 × 1100, doubles exactly; F11 and the page's checkbox agree.
- **Checked against MAME itself** (0.264, run headless with Lua scripts for the coins and snapshots):
  - *Pictures:* MAME's snapshots and ours are the same pixels, frame for frame, once the start is lined up. Our boot finishes 4 frames sooner. That isn't the board: MAME runs each CPU for up to a frame before switching unless something asks it to synchronise, so at start-up each reply from the sound CPU reaches the main CPU later than on the real board; ours switch every 64 cycles. Run with MAME-sized slices (`qilin_refrun --quantum 100000000`), the reference run reads the sound CPU's first reply within 2,000 cycles of MAME.
  - *Sound:* a coined-up game recorded in both (MAME at 48 kHz, ours at the chips' 55,930 Hz, resampled and aligned): correlation 0.9985 on both channels, and the same level within 0.4 dB in every band between 50 Hz and 2 kHz, where the sound is. The one visible difference, the first tenth of a second of the coin sound peaking higher in ours, depends on where the chips' free-running counters are when the sound starts: coining up one frame later in our own run gives MAME's peak.
- **Checked on ARM64.** Cross-built with GCC 14 for the Raspberry Pi 4's Cortex-A72 (`-mcpu=cortex-a72`) and run under qemu: the unit tests pass, and a credited game's 20,000 frames are identical to x86-64's (`--frame-hashes`). The compilers emit about as many instructions for the lifted code on both (ARM64: 0.88 times x86-64's for the T-11, 1.07 times for the 6502), so a Pi 4 should need roughly 125 million instructions a second for the two CPUs, around a tenth of one core, plus the video and sound. That's an estimate: `qilin_run` on a Pi gives the real figure.
- **`qilin_run --io-trace FILE`**: every access the 6502 makes to its chips and latches, with the main-CPU cycle it happened on, for comparing with a MAME Lua tap.
- **`apb`'s display tests**: settings for the display survive a save and load (`qilin_input_tests`).
- **Frame-for-frame agreement with MAME's cores, and the tools to check it.** `--frame-hashes FILE` for `qilin_run` and `qilin_refrun` writes a hash of every frame's colours, one line a frame; the two files of a run are identical. The controls are scripted in one place (`tools/common/script.hpp`, shared by `qilin_run`, `qilin_refrun` and `qilin_handoff`) and change on the exact cycle of each vblank (`Machine::on_vblank`), so both runs see them change at the same moment.
- **`apb` built and run.** Against SDL3 3.4.20, fetched by CMake (`QILIN_FETCH_SDL3`), on Linux with the X11, Wayland and audio development packages SDL lists; run in a virtual X display through Mesa's software Vulkan, it shows attract mode in its window and saves the EEPROM on exit. Its controls now change at the start of each vblank (`Machine::on_vblank`), as the tools' do.
- **The settings menu, and any wheel, pedal, gamepad or spinner** (`apb`). F1 or Escape (Start or Guide on a gamepad) pauses the game under a menu (Dear ImGui, MIT, vendored at v1.93.0 in `third_party/imgui` with its SDL3 and Vulkan backends; the renderer draws it in a dynamic-rendering pass over the window's image, after the game's picture). Its first page is the controls:
  - every connected controller, read as a raw SDL joystick (a wheel and its pedals are often two devices, and few are known to SDL's gamepad mappings), with its type, axes, buttons and whether it has force feedback;
  - steering by keys and gamepad (always), a wheel, or a mouse or spinner. A wheel is found by turning it; its rotation is set to match its driver (presets, or measured by turning it one full turn); its sensitivity is in dial counts per turn; wheels that stop at a lock can keep the dial turning while held there (`controls.hpp`); it can be reversed. The bound wheel gets no centring spring and an adjustable friction (or damper) through SDL's haptics, so it feels like the cabinet's free wheel;
  - a pedal, found and calibrated by pressing it to the floor and letting go (resting at either end of its axis);
  - any button, key, hat or axis added to each of the cabinet's buttons and coins;
  - meters for the wheel, the dial counts and the gas.
  Settings are saved to `apb.ini` next to the EEPROM when the menu closes and on exit. The Game page has the self-test switch and Quit.
- **`qilin_input_tests`**: the controls on SDL's virtual joysticks, a wheel and pedals as two devices: finding the wheel, a quarter turn moving the dial 40 counts, holding at the lock, finding and calibrating a reversed pedal, binding a wheel button, the settings file, and the controls resting while the menu is open.
- **`controls.hpp`** (`recomp/runtime/app/`), the arithmetic for playing with what the player has, unit-tested: a PC wheel's absolute angle turned into APB's free-spinning dial (the distance it moves each frame, in counts per turn of the wheel), with an edge near each lock where holding the wheel keeps the dial turning, for wheels that stop; a rate for sticks and keys; pedals calibrated by their released and floored readings, reversed ones included.
- **The System 2 board as both CPUs see it** (`recomp/runtime/system2_machine.*`, library `qilin_board`), after MAME's `atarisy2.cpp`: the main map (RAM, palette, ROM banks, the Slapstic video view, CP0-CP3 latched from the interrupt enable, which applies at the next synchronisation as MAME's `synchronize` does, IN0 with the two latches' pending bits, the watchdog, the ADC) and the sound map with all of MAME's mirrors (RAM, EEPROM, two POKEYs, the YM2151's busy flag, the TMS5220, IN1, the LETA dial, the latches, the IRQ acknowledge). Events in main-CPU cycles, all whole numbers: the 32V interrupt every 64 lines, VBLANK at line 384 (166,400 cycles a frame), the 244 Hz sound IRQ (40,960 cycles, never while the 6502 is held in reset) and the watchdog (1,048,576). Unit-tested against MAME's definitions.
- **`qilin_refrun`** (`tools/refrun/`, needs your ROMs): the game on MAME's own T-11 and 6502 cores and that board, in 64-cycle slices, with every executed address recorded; coins, buttons, the pedal and the steering dial can be scripted. On rev 7 it runs the power-on tests, releases the sound CPU, completes the start-up handshake and runs attract mode and a credited game with no watchdog reset, two minutes of game time in 7 s. It compares what ran with both analyses and turns what the analysis missed into seeds (`--seeds-out`), re-analysing until everything executed is covered: 36 seeds over three runs, all of them entries reached only through RAM handler tables, pointers in data records or far-call trampolines. Every 6502 address executed was already found.
- **`--seeds FILE`** for `qilin cfg` and `qilin lift`.
- **The game's scheduler** (`recomp/runtime/game/`): both CPUs' lifted code on the board model. The T-11 leads; at each of its service points the machine's clock advances, the 6502's lifted code catches up in a slice it ends by yielding, the board's events run, and a pending T-11 interrupt is taken, its handler running natively, as MAME takes them at the start of a timeslice. Interrupt sequences make MAME's bus accesses and charge its cycles (T-11 114, 6502 7, 6502 reset 8). Stops (frame count, watchdog, unlifted code) end the run with the reason.
- **`qilin_run`** (`tools/run/`, needs your ROMs and both lifts): runs the game natively with the reference run's scripted inputs. On rev 7, attract mode and a credited game each run 20,000 frames (5.5 minutes of game time) in under 6 s, about 60 times real time on one core, with no unlifted code and no watchdog reset: 112,918 sound commands, 155,215 main-CPU interrupts. `--log` and `qilin_refrun --log` write the latch, IRQ and reset traffic of a run for comparing the two.
- **Video, the CPU reference** (`recomp/runtime/system2_video.*`, library `qilin_video`), after MAME's `atarisy2_v.cpp` and `atarimo.cpp`: the graphics ROMs decoded with MAME's layouts; the 128 × 64 playfield with its tile banks and priority categories, scrolled as MAME scrolls it (X from the register, Y less the scanline it was written on or loaded at line 0); the linked motion-object list from entry 0 with neighbor placement and MAME's wrap against its 640 × 416 bitmap; MAME's merge (a motion object loses only to playfield pens 8-15 of a high-priority category); the alphanumerics on top; the palette; the cabinet's ROT270. Frames are drawn in bands, as MAME's partial updates draw them: the machine tells its video sink before a changed scroll register or a write to motion object 0's link, and at the start of vblank. APB rebuilds its sprite list mid-frame, so this is needed for the player's car to appear where it is. Unit-tested on synthetic ROMs.
- **The renderer shows frames in a window** (`gfx.hpp`): `write_back_buffer` replaces the back buffer with CPU pixels (a staging copy), and with a surface from the windowing library (`Config::create_surface` and its instance extensions) each `present` also blits the frame to the window's swapchain, scaled by the largest whole number that fits (below 1×, the largest fit, filtered), centred on black. No shaders. The swapchain takes the frame's own format where offered, else any a blit can write; FIFO, or mailbox or immediate without vsync; rebuilt when the window resizes or reports out of date. Unit-tested on llvmpipe with validation (the upload); the window path was run on an Xlib window under Xvfb with validation, 0 errors, and the captured window checked.
- **`apb`, the game in a window** (`recomp/runtime/app/apb.cpp`, built with both lifts and SDL3): the board, both lifted CPUs, the reference renderer every frame and the Vulkan window; keyboard and gamepad mapped to MAME's APB inputs (the dial wheel, the inverted gas pedal, buttons 1-3, coins, service, the self-test switch); frames paced to the board's 60.1 Hz clock, never racing to catch up; the EEPROM loaded from and saved to SDL's per-user folder; a stop the game can't recover from (the watchdog, unlifted code) shown in a message box. SDL3 is used if installed, else fetched at release 3.4.20 and linked statically (`QILIN_FETCH_SDL3`). Written and compiled against SDL3's declarations, but not yet built against SDL3 itself or played: fetching it wasn't possible where this was written.
- **Sound** (`recomp/runtime/system2_audio.*`, library `qilin_audio`), after MAME's `atarisy2.cpp`:
  - The YM2151 is ymfm, the code MAME runs, vendored unmodified (`third_party/ymfm`), at 3.58 MHz: a sample every 32 sound cycles, 55,930.4 Hz.
  - The two POKEYs are a port of the sound side of MAME's `pokey.cpp`: polynomial counters, 64 and 15 kHz clocks, fast-clocked and joined channels, the high-pass filters, two-tone, and its linear output.
  - MAME's mixer: the YM2151 at 0.60 into both sides, POKEY 1 left and POKEY 2 right at 1.35, each scaled by the volume latch's resistors. Its reset line and MAME's `mixer_w(0)` on release are modelled.
  - The board tells its sound sink of every chip write with the 6502 cycle it happens on, and the sound is made up to that cycle first.
  - The POKEYs skip what can't change the output: stretches between clock ticks and counter wraps are counted in one go (checked against one step at a time on random registers), and a POKEY with every channel silent isn't run, so its channels keep their phase until it's heard. APB leaves both POKEYs silent all game, with two 16-bit channels borrowing every 7 cycles; running them cost four times as much as everything else together.
  - Sound costs about 0.8% of a desktop core.
  - `qilin_run --wav FILE` records it. `apb` queues it to SDL3, keeping one to four frames queued (`--mute` turns it off).
- **The speech chip** (`recomp/runtime/system2_speech.*`): a TMS5220C, MAME's `tms5220.cpp` adapted to run outside its device framework (`third_party/mame-tms5220`, every line of the chip's logic MAME's, the differences listed in its header), on the board.
  - It's part of the board, not only of the sound. The 6502 holds /WS low and waits on /READY (IN1 bit 2), which comes back 16 chip clocks later once the chip has taken the byte. With the FIFO full, the write waits until enough has been spoken. Before this the board always reported it ready.
  - It runs in main-CPU cycles: 16 or 12 a chip clock as `switch_6502_w` sets 625 or 833 kHz, a sample every 80 clocks. It's brought up to date before every access and at each 32V event, as MAME updates its stream first.
  - It's reset with the board and when the sound reset is released (MAME's `sndrst_6502_w`).
  - Its samples are interpolated into the mix at 0.75 into both sides, scaled by the volume latch's bits 5-7.
  - APB sends the speak-external command at start-up and then streams silence frames, about 500 bytes a second. The reference run and the native run both go through attract mode and a credited game, 20,000 frames each, with every executed location covered and no watchdog reset.
  - Unit-tested: the /READY timing, the FIFO filling, speech starting at nine bytes, and voiced frames making sound.
  - `qilin_run` reports the bytes written, the samples made, and how many are louder than idle. In a credited game with the pedal down, the chip speaks: about 5 s of 66 s of play.
- **`qilin coverage`**: every ROM byte of both CPUs accounted for as code, jump table, data (from an address code refers to, up to the next code), fill or unknown, per area (the fixed ROM, each code bank, the data banks, the 6502 ROM). It lists the unknown stretches that decode like code: candidates the analysis may have missed. `--check-seeds FILE` places a reference run's seeds against the analysis. On rev 7, with the code nothing reaches lifted too (below): 97.7% of the T-11's code areas explained, 100% of the 6502's ROM.
- **Code pointers in ROM data are entries** (`cfg`): records and call tables the program calls through (APB's self-test menus are records of text, a count and a handler in bank 14; the game keeps handler pointers in bank 5's records). A data word whose value is in the fixed ROM, or in its own bank's window, that isn't known code is taken as an entry if it decodes strictly like code and explores cleanly: no traps, halts, RTI, odd PC modes, leaving ROM, or computed jumps other than ROM jump tables. Pointers are tried lowest first, so one into the middle of an instruction loses to the instruction's start. Bank entry tables count as tables, not code. With this the self-test code needs no seeds: 38 seeds went to 16.
- **Exploring the game**: `--monkey SEED` for `qilin_refrun` and `qilin_run`, a repeatable random player (coins, buttons held for random stretches, the pedal, the wheel at varying rates), and `--test-switch 1` to hold the self-test switch from power-on. `qilin_refrun --executed-out FILE` adds every executed location to a file across runs. Five reference runs (attract mode, a credited game, two random games of 60,000 frames, the self-test menus) find the 16 seeds rev 7 needs. The native run then goes through all of those and more random games and test-menu sessions with no unlifted code.
- **`qilin_refrun` also seeds the targets of computed jumps into the middle of analysed code** that aren't already functions or return sites (APB's `ADD @2(SP),PC` into a ladder of shifts at 8408). Before, a location the analysis had decoded never became a seed, even when lifted code couldn't be dispatched to it.
- **A stop on unlifted T-11 code reports the registers and the top of the stack.**
- **`qilin_handoff`** (`tools/handoff/`, built with both lifts): runs the game natively to a frame, then hands the board and both CPUs' state to MAME's cores and carries on with the same inputs, reporting each frame's lowest T-11 stack pointer and any T-11 execution outside ROM. It tells whether a native fault comes from the state the game was in or from the native code.
- **Code nothing reaches is lifted too** (the last pass of both analyses):
  - **T-11:** a gap left after everything else (neither code nor tables) whose first word decodes strictly like code and explores cleanly becomes an entry.
  - **6502:** a stretch outside every instruction that starts straight-line code of documented opcodes ending in RTS, RTI or JMP becomes an entry. Its six unused routines (a dispatcher at 436E and handlers no command in any run sent) are now lifted.
  - **Coverage:** with the reference runs' seeds, 100% of the T-11's code areas and of the 6502's ROM are explained, with no unknown byte left (see below).
- **Every ROM byte explained** (`qilin coverage`, T-11 100%, 6502 100%, with the reference runs' seeds). Data is now also: every slot an index with a proven value range can reach (`X(Rn)`, `@X(Rn)`); what data and tables point to, to a fixed point; a table's first entries before the slot code refers to, where they carry on its doubling or constant step (the bit table at 9726); and, with `--reads FILE`, what reference runs read as data.
- **`qilin_refrun --reads-out FILE`**: the ROM words the T-11 read as data, by the instruction that read them, added to the file across runs; readers that sweep a whole ROM (the power-on checksums at F2D4-F2FE) are left out.
- **`qilin cfg --why FILE`**: for each location, the nearest function entries control reaches it from and how each was found (seed, prologue, bank table, pointer immediate, code pointer in data, gap). `qilin cfg` lists the code-pointer and gap entries; `--all` adds the prologue and pointer-immediate ones.
- **Jumps and calls through a ROM pointer in a known bank are followed** (`JMP @x(PC)` after a bank select: APB's far-call trampolines at 9A4E-9B2A). The lifted code still reads the pointer at run time; its target is now an entry. Computed jumps left in the analysis: 13 → 1 (`ADD @2(SP),PC` below is a table now).
- **`ADD #T,X(SP)` then `ADD @X(SP),PC` is a jump table** of offsets at T, read up to the first that doesn't land between the dispatch and T, and checked at run time (APB's shift ladder at 8408, 33 entries).
- **`qilin_game`**: the lifted code and the scheduler as one library, shared by `apb` and `qilin_run` (compiled once).
- **`qilin_run --draw 1`**: draws every frame, as `apb` does, and reports the bands drawn.
- **`--frame-out FRAME:FILE`** for `qilin_run` and `qilin_refrun`: saves a frame as a PNG (384 × 512, as the cabinet shows it). Only the frames asked for are drawn, so runs keep their speed. The native and reference runs give identical frames until their inputs are read at different moments (the steering dial, by frame 2,900 of a credited game).

### Changed
- **Rev 7 needs no seeds.** The analysis alone now finds every location the five reference runs execute (attract mode, a credited game, two random games of 60,000 frames, the self-test menus): 0 seeds, where 16 were needed. `qilin coverage` explains 100% of the T-11's code areas and the 6502's ROM without seeds or a run's reads, and the build no longer starts with reference runs. The lift is 804 functions (30,254 instructions); its differential test against MAME's T-11: 6,432 trials, 5,012 matching runs, 0 mismatches; and the native run agrees with MAME's cores frame for frame in attract mode, a credited game, self-test and 10 random games of 30,000 to 60,000 frames (`--frame-hashes`). Two fixes under Fixed did it.
- **The board's memory is read without a call.** RAM and ROM reads of both CPUs are inline in the lifted code (`QILIN_ALWAYS_INLINE`); only I/O goes through a function. The Slapstic's watcher returns at once while it's idle and the address isn't its trigger. The 6502's dispatch looks a ROM address up in a table instead of searching. This pays back what checking the slice before every instruction cost: a credited game runs at 62 times real time on one desktop core, where it ran at 34 (measured on a two-core machine busy building, so if anything low), and 34 times while also drawing every frame. 1,500 frames take 3.14 billion x86 instructions: 2.1 million a frame.
- **SDL3, the settings menu and the controls test are built without your ROMs too**, so CI compiles them on every platform (Linux CI installs the packages SDL builds against) and runs `qilin_input_tests`; only `apb` itself needs the lifted code.
- **The runtime's app code uses no `std::format` or `std::print`** (`text.hpp`'s `strf`), as Apple's libc++ has them only from macOS 13.3 and the runtime is built for 10.15.
- **The video renderer is six times faster** (1.34 ms to 0.22 ms a frame on a desktop core; about what the game's own code takes): playfield tiles a span at a time, alphanumeric rows with nothing visible skipped, and the motion-object bitmap merged and cleared only where objects were drawn, with the priority category read from the tile under the pixel. Checked against the straightforward version on every band of 10,000 frames (attract mode and a credited game): 0 differing pixels.

### Fixed
- **A jump table proven by value ranges could lose to a guess.** A code pointer guessed from a data word (D5D4, decoded as `NEG 1003(R0)`) had taken the third word of a `CMP @#a,@#b` that a proven table jumps to, so the table's first target (D5D0) looked like it ran into another instruction, and the table was dropped: four of its targets needed seeds. A proven table now outranks a guessed entry. When a guessed entry's first instruction covers a word a proven table's target runs through, the analysis drops that guess and runs again.
- **Value ranges didn't narrow a comparison on values that wrap past zero.** A byte less a constant (`SUB #24,R0`: -20 to 235) was left unknown after `CMP R0,#27 / BHI`. The two runs (the high end and the low end) are now narrowed apart and joined, which proves the 24-entry table at 5618 in bank 8.
- **The window's picture was scaled with a linear filter without asking the device whether it can.** It's now asked; a device that can't gets sharp scaling.
- **A WAIT ended by an interrupt whose handler switched tasks kept idling.** The scheduler waited for the handler to come back to the WAIT; one that went elsewhere left the T-11 idling on. Any interrupt taken now ends the WAIT. WAIT also gives `on_frame` its turn at each new frame.
- **Settings menu and controls, found in review before anyone played with them:**
  - setting a button could lose what was pressed: the steering section, drawn first, took any heard control. Each section now takes only what it asked for;
  - unticking and ticking *Keep turning while the wheel is held at its lock* left it unticked;
  - steering by mouse wasn't captured until the menu had been opened once;
  - a wheel SDL also knows as a gamepad (its wheel the left stick, its pedals the triggers) steered twice. Devices bound as the wheel or the pedal no longer give the gamepad defaults;
  - a wheel unplugged and plugged back in jumped the dial by where it had moved meanwhile; its first reading back now only says where it is;
  - a pending 6502 interrupt decision survived the sound CPU being reset;
  - F2 (the self-test switch) could be bound to a cabinet button;
  - the menu opened on a gamepad with Back and Start, and Back is the gamepad's coin; it's Start (or Guide) now;
  - ImGui's SDL3 backend wasn't shut down if its Vulkan backend never started.
- **Interrupts and slices land on the same instruction as on MAME's cores.**
  - Lifted code checks its slice before every instruction (`--service-interval 0`, now the default for both CPUs), as MAME's cores run whole instructions until the slice is used up. The old way (at loop back edges and after straight runs of 128 or 64 cycles) let a slice overrun by up to that, so events and interrupts landed late. It costs about half the speed: a credited game runs at 34 times real time on a desktop core instead of 68 (`--service-interval 128` gives the old way).
  - The board sees MAME's local time at every access to its chips, latches and video: the slice's start plus the cycles the instruction has charged (T-11: all of an instruction's, before its accesses; 6502: the bus cycles before this one). It used to see the slice's start, so a scroll write drew its band at the wrong scanline and the speech chip's /READY came at the wrong cycle. The reference run had the same error (the instruction's start): fixed there too.
  - **T-11:** an interrupt taken at a slice's start runs the handler's first instruction in that slice, as MAME's step does; after RTI, RTT or MTPS it is taken in the same step, without the board getting its turn first (`check_interrupts`). A handler that returns having used up its slice gives the board its turn at once. Events due at power-on run before the first instruction. WAIT idles a slice at a time, not to the next event, so a line the sound CPU raises is seen at the same slice boundary.
  - **6502:** MAME decides on an interrupt at the end of each instruction, from the lines it sampled during it and the I flag as it was before CLI, PLP or SEI changed it (after RTI, as RTI left it). The native scheduler did it at slice starts on the current flag. It now does it MAME's way (the lifted code tells the board around CLI, PLP, SEI and RTI), and the sequence picks its vector as it runs, so an NMI that arrives in time wins over the IRQ that started it.
- **Guessed entries are held to what code looks like** (pointer immediates, code pointers in data, gaps). Data had been lifted as code: a menu record in bank 14 (577A), text decoded as `CMP R0,-(R0)` (575A), the bit table's neighbours, and `BIC R5,PC` "computed jumps" at 4F14/b15 and 5AB8/b14. A guessed entry is now rejected if it starts with a branch or a JMP other than `JMP @#f` into the fixed ROM (a stub), if its new code has four instructions in a row whose opcode words are printable ASCII (the game's own code never has more than two), if it returns with words still pushed or pops below its return address (a pushed pointer, `MOV #a,-(SP)`, may pop what its pusher left: a continuation), or if it reaches RTI (a pointer immediate may: a handler) or a JMP/JSR to `-(Rn)`. A pointer immediate to a bank entry table's slot is the address of a function pointer, not code (`MOV #4022,-(SP)` passes slot 4022 of bank 15's table), and pointer immediates are seeded only once the bank tables are known. Every location the reference runs executed is still covered.
- **The T-11 takes a pending interrupt at once after MTPS, RTI and RTT**, as MAME's core does (it checks its lines after those instructions, not only at the start of the next timeslice). Lifted code checked after MTPS only when its cycles had run out, and not at all after an RTI that didn't return into the scheduler (APB's task switches). So an interrupt the game had just unmasked was taken later and deeper in the code: in one random game (`--monkey 2`, 3 minutes in) a task's stack, which grows down from 0x0100 towards the vectors, went 14 bytes deeper than on MAME's cores, overwrote a vector, and the game stopped. `qilin_handoff` found it: from the native state a frame earlier MAME's cores stayed 8 bytes clear. The board now has `interrupt_due()`, and lifted code services at once when it's true after those instructions. With it, the native run gets through attract mode, a credited game, 16 random games of 60,000 frames and 11 self-test sessions with no stop.
- **A T-11 interrupt handler always runs an instruction before the next interrupt is taken**, as MAME's T-11 does (its execute loop is a do-while). Natively a handler could reach a service point at its entry, before any instruction, and be interrupted again there.
- **A sound command could lose its NMI.** The scheduler looked at the latch's line only between 6502 slices, so a command read and the next one written in between left it high both times and no edge was seen; the 6502 then waited forever for a byte. The machine now counts the line's rising edges (a command written to an empty latch, as MAME's latch asserts it), and every one is taken.
- **The T-11 lifter left `JMP @X(Rn)` tables through dispatch**, where their targets have no entry; they now go to their targets' labels, as `ADD X(Rn),PC` tables do. Both kinds of table jump also service the board when cycles run out, since a loop can run through one.
- **Lifted T-11 code can be re-entered wherever it may have been interrupted:** at service points and table targets as well as function starts and return sites. APB's interrupt handler switches tasks, returning to code interrupted earlier, elsewhere.
- **`JMP @X(Rn)` jump tables were sized but never applied**: exploration only used resolved tables for `ADD X(Rn),PC`. The reference run found the one at `8820` by executing it.
- **Value ranges narrow on `BIT #mask,Rn`** where the mask is a run of high bits (`BIT #177740,R1 / BEQ`: R1 < 32), which proves that table.
- **An entry in a window is explored with its own bank known.** Seeds and pointer entries in banked code used to advance one instruction per analysis round.
- **Pointer immediates into the code's own window** (`MOV #4D34,52A(R0)` in bank 12) are entries in that bank. Guessed pointers must now look like ordinary code: no traps or `RTT` and no repeated identical branch, which rejects two data tables in bank 2 that had been decoded as code.
## [0.15.0] - 2026-11-18
The sound CPU. The 6502 program gets everything the T-11's has: MAME's core as the reference, a decoder verified on every opcode, control-flow analysis that resolves every jump table exactly, and a lifter whose instruction bodies are MAME's own microcode, checked against MAME's core on the game's functions (3,312 trials) and on every instruction form (23,520 trials). 0 mismatches.

### Added
- **MAME's 6502 core as the reference sound CPU** (`third_party/mame-m6502`, BSD-3-Clause): MAME's opcode microcode (`om6502.lst`), its generator and the generated, cycle-exact `m6502.hxx`, unmodified, behind a bus interface that sees every bus cycle (opcode fetches, operand fetches, dummy reads, writes). `qilin_mame_m6502_generated` (CI, where Python is found) regenerates the sources and checks the vendored copies match.
- **A full 6502 decoder** (`recomp/src/m6502_decoder.*`): all 256 NMOS opcodes, the undocumented ones marked as such, MAME's cycle counts and page-crossing penalties, control flow, MAME-format disassembly.
- **`qilin_m6502_decoder_check`** (CI): disassembly, length and step flags of all 256 opcodes against MAME's disassembler; cycles (with and without a page crossing; branches not taken, taken, and taken into the next page), one bus access per cycle, and where the PC goes against MAME's core; IRQ, NMI and reset sequences. All agree.
- **Control flow of the sound program** (`recomp/src/m6502_cfg.*`, `qilin cfg <rom-dir> --cpu sound`): recursive descent from the reset, NMI and IRQ vectors driven by an abstract interpretation of A, X, Y, the flags and the bytes each function pushes. Values are exact byte sets that remember which other value they were computed from, so a branch narrows the command byte through the table that was indexed with it. That prunes always-taken branches in front of data and lists every target of APB's "RTS trick" dispatchers exactly, the main loop's command dispatcher (196 commands through 15 handlers, then a second table) and the NMI's included. Callers' registers flow into their callees; an `RTS` that returns on one path and jumps on another is kept apart by stack depth. From the vectors: 4,618 instructions, nothing undocumented, no overlaps, every table slot code. One finding: an `RTS` at `42D9` with a byte still pushed, a latent bug in the game.
- **`qilin insns <rom-dir> --cpu sound`** lists 6502 code in MAME's syntax.
- **The 6502 lifter** (`recomp/src/m6502_lifter.*`, `qilin lift <rom-dir> --cpu sound --out DIR`): one C++ function per sound-program function, `snd_XXXX`. Each instruction's body is MAME's own microcode for its opcode, read from the vendored `om6502.lst` (built into `qilin`) and translated token by token, so the bus sees MAME's cycles in MAME's order, dummy and page-crossing reads included, one cycle each. The PC after each instruction folds to a constant; an RTS through a table goes straight to its targets; calls are native with checked returns. All 66 functions lift (5,911 instructions, shared code counted per function).
- **Yielding:** lifted 6502 code checks for board service at back edges, table dispatches and long straight runs; the board can end the CPU's time slice there, and the code unwinds and later resumes through `rt6502::dispatch`, which enters at function starts, return sites and service points. This is how the sound CPU will interleave with the T-11 without threads or fibers.
- **`recomp/runtime/m6502_rt.hpp`:** the contract between lifted 6502 code and its board, with MAME's flag and decimal-arithmetic helpers.
- **`qilin_sound_difftest`** (`tools/difftest6502/`, needs your ROMs; build with `-DQILIN_SOUND_GEN_DIR`): every lifted sound function against MAME's 6502 core from random states (decimal mode included), in time slices of random length so the lifted code also yields mid-function. 4,224 trials: 3,312 match, 0 mismatch, 62 of 66 functions exercised, 238,378 yields and resumes. Planted bugs in decimal `ADC` and in `PLA`'s dummy read both fail it.
- **`qilin_sound_lifter_check`** (CI, no game files): a synthetic sound ROM with one function per instruction form (every documented opcode in every mode, operands in RAM and ROM, page crossings, branches both ways and across a page, a counted loop, `JMP` absolute and indirect with the NMOS page wrap, `JSR`/`RTS`, the stack instructions, RTS through constant pushes and through an indexed table, NMI and IRQ handlers), lifted by the real lifter and run against MAME's core from edge values, decimal mode included, in time slices of 1-24 cycles. 245 of 245 forms complete; 23,520 trials, 0 mismatches, 14,957 yields and resumes. A compare that sets carry wrongly on equality, and page crossings never detected, both fail it.

## [0.14.0] - 2026-11-18
The lifter. All 659 functions the analysis finds lift to C++, and every one is checked against MAME's T-11 core: 32,698 trials on the game's own functions and 145,606 on every instruction form, with registers, flags, cycles and the whole bus trace in order compared. 0 mismatches.

### Added
- **`qilin lift <rom-dir> --out DIR`** (`recomp/src/lifter.*`): one C++ function per guest function, `fn_8288` or `fn_4012_b1`, its body every location reachable without crossing a call, as labels and gotos. R0-R6 and the flags are locals; PC is a constant. Each instruction makes its bus calls in the order MAME's core does, fetches included (the dummy read before `MOV`/`CLR`/`SXT` writes, a destination `(PC)+` read as data, `JMP`/`JSR @#a` reading its address word), charges MAME's cycle count, and computes its flags with MAME's own expressions. 25,554 instructions in 0.6 s; code shared by several functions is copied into each (5% more).
- **Calls and returns as native C++**, each caller checking the address (and, in a window, the bank) its callee returned to, and returning too when it differs. APB's register-save helpers, which jump back into their caller with `JSR PC,@(SP)+`, run this way with no special case. A dispatcher (`rt::dispatch`) enters lifted code at any function start or return site under the current banks, for computed calls and jumps.
- **Board service points:** cycles are counted in a local; when they run out at a loop's back edge or after a straight run (at most 128 cycles), the state is written back and `Board::service()` runs device events and interrupts. Also after `MTPS` and traps, where MAME checks interrupts.
- **`recomp/runtime/t11_rt.hpp`:** the contract between lifted code and the board that runs it (memory, fetches, banks, service, dispatch).
- **`qilin_difftest`** (`tools/difftest/`, needs your ROMs; build with `-DQILIN_GEN_DIR`): every lifted function against MAME's core from random states (registers, flags, 16 KiB of RAM, banks), whole call trees included. 42,176 trials: 32,698 match, 0 mismatch, 592 functions exercised; the rest are set aside (they wait on hardware the test doesn't model, or leave the lifted set).
- **`qilin_lifter_check`** (CI, no game files): a synthetic program with one function per instruction form (every two-operand operation with every source and destination mode, the R7 forms on each side, every one-operand operation and mode, branches both ways, `SOB`, `JMP` and `JSR` forms, the coroutine call, traps), lifted by the real lifter and run against MAME's core from edge values (0, 1, 0x7F, 0x80, 0xFF, 0x7FFF, 0x8000, 0xFFFF ...). 2,302 of 2,322 forms complete; 145,606 trials, 0 mismatches. A planted off-by-one in `DEC`'s overflow flag, which random game states never catch, fails it.

### Fixed
- **Jump tables:** a proof now counts only if every slot in the proven range holds plausible code. A byte index read from RAM is provably 0-255 but its table is shorter; such tables are sized by reading entries, and one whose entry turns out to land inside an instruction is cut there and the analysis re-run.
- **Bank-window inference** counted `MOV #a,@#x` pointer stores under a mask that could never match (found by Clang 19).

## [0.13.0] - 2026-11-18
Control-flow analysis keyed by physical ROM address. From reset it reaches 24,063 T-11 instructions in 659 functions, in the fixed ROM and all 12 code banks, with every jump table sized by analysis; nothing is declared by hand.

### Added
- **`qilin cfg <rom-dir> [--all]`** (`recomp/src/cfg.*`): recursive descent from reset. A location is a CPU address plus the bank of its own window; the bank registers are tracked as known constants or unknown, never multiplied into the code. Everything it can't follow is listed with its address and banks: computed jumps and calls, transfers into a window whose bank isn't known, traps, unusual PC modes.
- **Value-range analysis** (`recomp/src/vrange.*`): R0-R5 as intervals modulo 65,536, through moves, arithmetic, shifts, BIC and BIS, narrowed on both edges of every conditional branch (signed and unsigned). It sizes `ADD X(Rn),PC` and `JMP @X(Rn)` tables: 25 proven, among them the start-up table at `0xF15E` that the old map file declared. Tables are re-proved as the program grows, so one proven on part of the code is withdrawn if more code widens its index.
- **Function discovery from the code's own structure:** the register-save helpers (found structurally: a `JSR Rn,@#H` target that continues its caller with `JSR PC,@(SP)+`) and the 208 prologues that call them; the entry table each code bank starts with (98 entries); pointer immediates (`MOV #addr`), each validated by decoding before it counts; interrupt vectors installed by immediate stores.
- **Bank windows inferred from the ROM:** each bank's absolute references to itself say which window it runs in. Banks 0-2, 4-6, 8, 10 and 12-15 run in window 0; the rest are data.
- **Heuristic jump tables** where the index comes from memory: entries read until the first implausible one, marked as such; the lifted code will check every index at run time.
- **Unit tests for the analysis** on synthetic ROMs: a loop-indexed table proven to its exact size, prologue seeding, bank-window inference, and an unknown-bank entry reported.

### Fixed
- A table proven before a loop's back edge was explored kept its first, too-small size. Tables are now re-proved every round.

## [0.12.0] - 2026-11-18
The project is rebuilt to GBTGhoulies-Qilincomp's requirements and layout. The T-11 decoder is complete and verified against MAME on every opcode word. The earlier translator is retired; `docs/recompiler-core.md` says why.

### Added
- **`qilin`**, the recompiler CLI: `qilin verify <rom-dir>` checks all 36 rev 7 files (size and SHA-1, in C++ instead of a CMake script); `qilin insns <rom-dir>` lists T-11 code at CPU addresses under chosen banks, in MAME's syntax with cycle counts.
- **The ROM set loader** (`recomp/src/romset.*`): MAME's complete `apb` layout for all five regions (byte lanes, `ROM_CONTINUE` pieces, the inverted sprite region, zero fill), with every problem named.
- **A full T-11 decoder** (`recomp/src/t11_decoder.*`): every instruction the chip executes, EIS and `MARK` decoded as traps, MAME's cycle counts, MAME-format disassembly.
- **MAME's T-11 core as the reference CPU** (`third_party/mame-t11`, BSD-3-Clause): MAME's opcode files unmodified, behind a bus interface that traces every cycle and counts cycles as MAME does.
- **`qilin_t11_decoder_check`** (CI): disassembly, length, cycles and traps of all 65,536 opcode words against MAME's disassembler and core. All agree.
- **Board model tests against MAME's definitions:** the bank table, the palette formula on every value, and the Slapstic 110 on random bus traffic against a transcription of MAME's state machine (0 mismatches).
- **The System 2 memory map** as code (`sys2::area`), from MAME's `main_map`, mirrors included.
- **Design documents:** `docs/roadmap-and-design-targets.md` (the Ghoulies requirements as they apply to System 2), `docs/system2.md` (the board, from MAME), `docs/recompiler-core.md`, `docs/naming.md`.

### Changed
- **Layout and naming follow GBTGhoulies-Qilincomp:** `recomp/src`, `recomp/runtime`, `recomp/tests`, `tools/check`, `third_party`; `qilin` and `QILIN_*` in place of `apb-t11-aot` and `APB_*`.
- **The renderer is GBTGhoulies-Qilincomp's** Vulkan 1.3 renderer (dynamic rendering, synchronization2, volk loading, validation-checked in CI), without depth and stencil, which 2D System 2 video doesn't use.
- **Vulkan headers and volk are vendored**, so a clone builds offline; configure no longer downloads anything.
- **CI** runs on every push, with the same six configurations as GBTGhoulies-Qilincomp.

### Removed
- **The PC-and-bank translator** (`apb-t11-aot`), its ROM and jump-table map files, and the CMake ROM verifier. Code generation is being rebuilt around physical ROM addresses (`docs/roadmap-and-design-targets.md`).

## 0.11.0

- Compile MOVB, BISB, indexed byte clears, and word predecrement for the banked CPU. Read mapped ROM data using the active banks for register-based byte and word operands.
- Model the main CPU's sound-reset output and command and reply ports, including latch status and interrupt acknowledgements.
- Compile direct absolute and PC-relative subroutine calls with PC or R0–R5 as the link register. Test nested calls, stack writes, and register restoration across all 64 bank selections.
- Advance the verified rev 7 reset scan to the indirect call at 0x81EA after 209 PC and bank combinations.

## 0.10.0

- Compile System 2 ROM bank selector writes with runtime operands and dispatch to precompiled bank contexts.
- Verify all 64 hardware selector values, instruction fetch across a bank change, and missing-ROM diagnostics.
- Advance the read-only rev 7 scan past the bank selector at PC 0xF2C4 to MOVB at PC 0xF2D4.

## 0.9.0

- Resolve declared indexed ROM jump tables into native branches and diagnose out-of-range table accesses.
- Compile word BIT, BIC, and BIS and test the result and condition flags in a synthetic native program.
- Resolve four rev 7 targets at 0xF15E and advance the read-only scan to the register-sourced bank selector write at 0xF2C4.

## 0.8.0

- Compile indexed-deferred T‑11 word operands with aligned pointer and data bus accesses.
- Distinguish an unsupported pointer fetch from an unsupported final access.
- Test native indexed-deferred reads and writes and advance the read-only rev 7 scan to the computed transfer at PC 0xF15E.

## 0.7.0

- Map the 256-word System 2 palette and its mirror in the native bus.
- Decode palette RGB and shared intensity, and test mirrored reads, word writes, and byte clears.
- Compile register negate and arithmetic shift left.
- Advance the read-only rev 7 scan to the indexed-deferred operand at 0xF156.

## 0.6.0

- Track Slapstic 110 selection and route the System 2 video window to separate pages.
- Feed instruction fetches and supported data accesses to the board’s video selector in bus order.
- Compile indexed word operands and register-based word clears.
- Verify native video-memory access and advance the read-only rev 7 scan to the palette write at PC 0xF07E.

## 0.5.0

- Support register-deferred and autoincrement word operands in low RAM and a literal destination for comparisons.
- Preserve source-before-destination evaluation and align T‑11 word data accesses.
- Report out-of-range dynamic reads and writes before committing the current instruction.
- Advance the read-only rev 7 scan to the Slapstic read at PC 0xF062.

## 0.4.0

- Model the System 2 interrupt mask, control-pin latches, and mirrored acknowledgement writes.
- Accept eligible T‑11 interrupts in native code, save the return frame, and report the vector and handler PC.
- Test mask and latch semantics, acknowledgement mirrors, IRQ priority, and stack validation.
- Advance the read-only rev 7 scan to the autoincrement operand at PC 0xF03C.

## 0.3.0

- Lower System 2 watchdog strobes from native byte and word clears and word moves.
- Count host-supplied board ticks, latch expiry, and stop native entry for a pending reset.
- Verify the watchdog mirrors and reset behavior with synthetic native code.
- Advance the read-only rev 7 scan to the interrupt-enable write at 0xF034.

## 0.2.0

- Load System 2 T‑11 ROM maps from split byte lanes and diagnose missing or overlapping regions.
- Compile direct jumps and immediate bank selections ahead of time, including switches that fetch an operand from the other ROM window.
- Lower absolute RAM and ROM word operands, plus byte clears in low RAM.
- Inspect the verified rev 7 reset path and report its first unsupported watchdog access at 0xF030.
- Test banked execution and map diagnostics with hand-authored fixtures.

## 0.1.1

- Configure Vulkan headers without the upstream C++ module target so GCC 14 can build with Unix Makefiles.

## 0.1.0

- Establish the 64-bit C++23 and Vulkan 1.3 project and its build matrix.
- Verify all 36 ROMs in Atari's arcade rev 7 set against published sizes and digests.
- Translate a bounded subset of T‑11 code ahead of time and test native execution using a synthetic program.
- Clear and read back an offscreen Vulkan image through the runtime loader.
