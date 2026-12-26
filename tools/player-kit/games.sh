# APB's details for the packaging scripts (sourced), as Toy Commander's
# games.sh. Everything game-specific in a download comes from here: the
# README templates' @NAME@ places (fill), kit/game.txt (write_game_txt),
# which is all the launcher knows about the game
# (tools/player-kit/launcher/ADOPTING.md), and the licences
# (copy_licences).
game=apb
REPO="Qilin1066/ApbArcade--QilinRecomp"
TITLE="APB"; PACKAGE="ApbArcade--QilinRecomp"; EXE="APB.exe"
BUILD_TITLE="APB - All Points Bulletin (rev 7)"   # recomp/src/identify.hpp's rev7_title
PRODUCT="MAME's APB ROM sets"
RELEASE="a complete APB set, 36 files (revision 7 verified; earlier, French and German sets experimental)"
STUDIO="Atari Games, arcade, 1987"

# Fills a template's @NAME@ places with the game's details.
fill() (
    export FILL_GAME="$game"
    export FILL_TITLE="$TITLE"
    export FILL_PACKAGE="$PACKAGE"
    export FILL_EXE="$EXE"
    export FILL_BUILD_TITLE="$BUILD_TITLE"
    export FILL_RELEASE="$RELEASE"
    export FILL_STUDIO="$STUDIO"
    awk '
        function subst(line,   out, i, rest, j, name) {
            out = ""
            while ((i = index(line, "@")) > 0) {
                rest = substr(line, i + 1)
                j = index(rest, "@")
                if (j == 0) break
                name = substr(rest, 1, j - 1)
                if (name ~ /^[A-Z][A-Z0-9_]*$/ && ("FILL_" name) in ENVIRON) {
                    out = out substr(line, 1, i - 1) ENVIRON["FILL_" name]
                    line = substr(rest, j + 1)
                } else {
                    out = out substr(line, 1, i)
                    line = rest
                }
            }
            return out line
        }
        { print subst($0) }
    ' "$1"
)

# What the Windows downloads before the launcher (up to 0.22.0: Play APB.bat
# and kit/play.ps1) left that the launcher doesn't remove by itself (it
# knows the .bat, the top-level APB.exe and Ninja's work/build.ninja and
# logs): play.ps1, Ninja and kit.ninja in kit/ (files.txt would catch those
# too), its lock, the sound CPU's lift in work/gen-sound, and the objects
# and dependency files under work/obj/gen and work/obj/gen-sound (the main
# lift has been 13 files and its table; up to 24 are named). Not
# `old_input_file`: play.ps1 kept the ROM folder only as apb.ini's rom_dir,
# the game's own settings file in the data folder, which the key can't
# name (it takes a file's first line, inside the download, and deletes it).
old_files() {
    list="kit/play.ps1;kit/ninja.exe;kit/kit.ninja;work/build.lock"
    for f in sound_0.cpp sound_1.cpp sound_2.cpp sound_3.cpp sound_4.cpp sound_5.cpp sound_dispatch.cpp sound_lifted.hpp; do
        list="$list;work/gen-sound/$f"
    done
    for n in 0 1 2 3 4 5; do list="$list;work/obj/gen-sound/sound_$n.o;work/obj/gen-sound/sound_$n.o.d"; done
    list="$list;work/obj/gen-sound/sound_dispatch.o;work/obj/gen-sound/sound_dispatch.o.d"
    n=0
    while [ "$n" -lt 24 ]; do list="$list;work/obj/gen/lifted_$n.o;work/obj/gen/lifted_$n.o.d"; n=$((n + 1)); done
    list="$list;work/obj/gen/lifted_dispatch.o;work/obj/gen/lifted_dispatch.o.d"
    printf '%s' "$list"
}

# Writes kit/game.txt, one name=value a line:
#   write_game_txt <file> <exe> <compiler> [<compiler_args>]
# with Windows line ends where GAME_TXT_CRLF=1. Every key is written, the
# launcher's defaults too, so the file says the whole story: the game's
# names, the data (a folder: the unzipped MAME set, which `qilin identify`
# checks file by file), how it is recompiled (both CPUs' programs, the sound
# CPU's into gen/sound), what a compile needs (the largest lifted file peaks
# under 900 MB with clang at -O3), how the game starts (apb takes the ROM
# folder as its first argument and remembers it), and where releases are
# published.
write_game_txt() {
    {
        printf 'game=%s\ntitle=%s\nexe=%s\nboot=\n' "$game" "$TITLE" "$2"
        printf 'build=%s\nproduct=%s\ndisc_version=\nrelease=%s\n' "$BUILD_TITLE" "$PRODUCT" "$RELEASE"
        printf 'package=%s\nrepo=%s\nrelease_tag_prefix=v\nrelease_asset_prefix=%s-\n' "$PACKAGE" "$REPO" "$PACKAGE"
        printf 'input=folder\ninput_noun=ROM set\n'
        # A clone set takes the files it lacks from the parent set's folder, apb, beside or around it.
        printf 'input_parent=apb\n'
        printf "input_hint=Choose your extracted APB ROM set. For an alternate set, select its folder beside or inside the extracted apb folder.\n"
        printf 'identify={qilin} identify {input} --json\n'
        printf 'step.1={qilin} lift {input} --out {gen}\n'
        printf 'step.2={qilin} lift {input} --cpu sound --out {gen}/sound\n'
        printf 'compile_memory_mb=1200\nbuild_space_mb=1024\ncache_mb=1024\nrun_args={input}\n'
        # "Save crash report" once the game stopped with an error, with its newest F9 capture (its data folder's).
        printf 'crash_report=1\ncrash_captures=captures\n'
        printf 'old_files=%s\n' "$(old_files)"
        printf 'compiler=%s\n' "$3"
        if [ -n "${4:-}" ]; then printf 'compiler_args=%s\n' "$4"; fi
    } | if [ "${GAME_TXT_CRLF:-0}" = 1 ]; then sed 's/$/\r/'; else cat; fi > "$1"
}

# Copies the licences of what every download holds into <dir>, by component:
#   copy_licences <dir> <build dir> [crlf]
# this project's (LICENSE); SDL3 (zlib), fetched by the build; and everything
# vendored in third_party/, each with its own licence files: Dear ImGui and
# volk (MIT), the Vulkan headers (Apache-2.0 or MIT), ymfm and MAME's
# TMS5220 (BSD-3-Clause), which the game links, and MAME's 6502 and T-11
# (BSD-3-Clause): qilin carries the 6502's microcode (om6502.lst), the T-11
# is in no download but listed with the others. third_party/README.md says
# which file is what. The bundled compiler's are each script's own.
copy_licences() {
    lic=$1
    : "${root:?the packaging script sets root, the repository}"
    conv=cat
    if [ "${3:-}" = crlf ]; then conv="sed s/\$/\r/"; fi
    mkdir -p "$lic/$PACKAGE" "$lic/SDL3"
    $conv "$root/LICENSE" > "$lic/$PACKAGE/LICENSE.txt"
    $conv "$2/_deps/sdl3-src/LICENSE.txt" > "$lic/SDL3/LICENSE.txt"
    for d in "$root"/third_party/*/; do
        name=$(basename "$d")
        for f in "$d"LICENSE* "$d"COPYING*; do
            [ -e "$f" ] || continue
            mkdir -p "$lic/$name"
            cp -R "$f" "$lic/$name/"
        done
        [ -d "$lic/$name" ] || { echo "no licence found in third_party/$name" >&2; exit 1; }
    done
    $conv "$root/third_party/README.md" > "$lic/third-party.md"
}
