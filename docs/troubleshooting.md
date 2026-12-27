# Troubleshooting

What the launcher and the game say when something is wrong, and what helps. The words in quotes are the messages' own, in English; much of the launcher and the menu shows them in your language.

The data folder, with the high scores (`eeprom.bin`), the settings (`apb.ini`) and the game's log (`apb.log`), is `%LOCALAPPDATA%\qilin\apb` on Windows, `~/.local/share/qilin/apb` on Linux and `~/Library/Application Support/qilin/apb` on a Mac. **Open the data folder** on the settings' Game page (F1) opens it.

## Your ROMs aren't accepted

A complete set is 36 files, unzipped together in one folder; the [README](../README.md#your-rom-set) says which sets there are.

| Message | What to do |
|---|---|
| "... is a .zip file", "This folder holds apb.zip" | Unzip it into a folder of its own, then choose that folder. |
| "This folder holds no ROM files, but a folder called apb" | Choose that folder inside it. |
| "This is APB's ROM set, but not all of it" | The files named are missing, damaged or unreadable. Take a complete set for this revision. |
| "This is MAME's ... set, but these shared ROMs are missing" | A split set: unzip the parent set, `apb`, into a folder beside this one. |
| "can't be read" | Another program holds the files, your account may not read them, or they are in a cloud folder and not downloaded yet. |
| "These ROM programs differ from the ones used to build this executable" | The game was built from another set. Build it again with the one you want to play. |

## The game doesn't build

| Message | What to do |
|---|---|
| "the drive is full", "Building the game needs about" | Make room on the drive named, or move the whole download to another. |
| "This download is incomplete" | An antivirus program may have taken a file, or the zip was opened without unpacking all of it. **Repair this download** puts it right; or unpack it again. |
| "Smart App Control" | It refuses programs that nobody has signed, and has no exception for a single one: it can only be turned off as a whole, and that protects the whole PC, so it is for you to decide. |
| "which can be too long for the compiler" | Move the download to a short path, such as `C:\Games`. |
| "This folder is in" (OneDrive and the like) | Move the download somewhere that isn't synchronised. |

Anything else: **Build again from scratch** compiles everything anew.

## The update doesn't finish

| Message | What to do |
|---|---|
| "The download failed" | Nothing was changed, and the version you have still plays. Try again, or get the new version from the release's page and unpack it over the folder. |
| "Can't move the kit folder aside" | A program has a file of the download open: a build, the game, an antivirus scan. Close it and try again. |

Your high scores and settings are in the data folder, which no update touches.

## The game doesn't start

| Message | What to do |
|---|---|
| "no Vulkan library found", "the Vulkan library is older than Vulkan 1.3" | Install the newest driver for the graphics card from its maker. |
| "This account may not use the graphics card" (Linux) | Add your account to the groups `render` and `video` (`sudo usermod -aG render,video $USER`), then log in again. |
| "APB is already running" | Close the other copy: two would write over each other's high scores. |

A setting that makes the game unplayable: close it and rename `apb.ini` in the data folder. It starts with the default settings and asks for the ROM folder again.

## Picture and speed

- **Slow or uneven:** F3 shows the frame times, and what holds the frame rate back. "held by the processor": close other programs. "held by the graphics card": choose Plain instead of a CRT television, or a smaller window. "held by the display": the screen refreshes less often than the game draws.
- **A small jerk every ten seconds or so** on a 60 Hz display: the cabinet ran at 60.1 Hz. Settings, Display, **Match the display** shows every frame.
- **Black at the sides:** the cabinet's screen stood upright. **Fill the window** stretches the picture.
- **Is it a setting?** Tick **Original** on the Display page. If the fault goes, one of the settings there causes it.
- **The wrong graphics card draws** (a laptop with two): settings, Display, **Graphics device**. It changes at the next start.
- **Too dark, or colours hard to tell apart:** settings, Display, **Colours**.
- **The controls feel late:** settings, Display, **Least delay**.

## Sound

- **None at all:** look at **Mute** and the volume on the settings' Game page. "Audio device unavailable" means the system has no sound device now; the game goes on, and plays when there is one.
- **Crackling:** raise **Extra sound latency** on the same page.
- **From one side, or with one earbud:** **Mono** puts both sides on each ear.

## Controllers and wheels

- **A button does nothing:** settings, Controls, **Test the controllers** shows what the controller sends. **Set** beside one of the cabinet's controls gives it a button of your own.
- **The car turns by itself:** the same page shows a stick that doesn't rest in the middle.
- **A wheel stops steering at its end:** the cabinet's wheel had no stop, and the game counts how far it turns. Only a wheel that turns freely can drive it; [wheels.md](wheels.md) has the details.
- **"but this account may not read it" (Linux):** install your distribution's `steam-devices` package, then connect the controller again.

## High scores

**Earlier high scores** on the Game page has the last five starts' copies, and puts one back at the next start. "High scores could not be saved" names the reason: a full drive, or a folder that may not be written to.

## Reporting a problem

**Copy details for a report** on the Game page puts the version, the graphics card and the changed settings on the clipboard; F9 packs the next four pictures, the log and the settings into one file in the data folder's `captures`. If the game stopped, **Save crash report** in the launcher packs the logs into one file.
