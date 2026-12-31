cmake_minimum_required(VERSION 3.25)
# macOS: what players run (the runtime) is built for macOS 10.15, the oldest
# macOS a Vulkan 1.3 MoltenVK runs on, so it avoids std::format, which Apple's
# libc++ only has from 13.3. The developer tools (qilin, the tests) need 13.3
# and are built for it.
# iPadOS and iOS (-DCMAKE_SYSTEM_NAME=iOS, tools/player-kit/ios.cmake): iOS
# 16.3, the first with Apple's std::format, which the ROM check (qilin_core,
# built for macOS 13.3, its twin) uses.
if(CMAKE_SYSTEM_NAME STREQUAL "iOS" AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET 16.3 CACHE STRING "oldest iOS the runtime runs on")
endif()
if(APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET 10.15 CACHE STRING "oldest macOS the runtime runs on")
endif()
# The single source of the version number (see CHANGELOG.md for the scheme).
project(ApbArcadeQilinRecomp VERSION 0.29.0 LANGUAGES C CXX)

# ---- Language: C++23 everywhere (recompiler, runtime, generated code) ----
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# No C++ modules anywhere: without this, Ninja builds scan every C++ source
# for them with clang-scan-deps, which zig's Clang (building on a Windows PC
# without LLVM) doesn't have, and the build stops at the first one. As Toy
# Commander's.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "A 64-bit toolchain is required: 32-bit hosts are out of scope")
endif()

# Minimum compilers for the C++23 language and library features we use:
# GCC 14, Clang 19, Xcode 16 (AppleClang 16), Visual Studio 2022 17.10
# (std::expected, std::print, std::ranges::to, std::string::contains).
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 14)
    message(FATAL_ERROR "GCC ${CMAKE_CXX_COMPILER_VERSION} is too old: C++23 <print> needs GCC 14 or newer")
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 19)
    # Clang 18 lacks the C++20 concepts level libstdc++ requires for std::expected.
    message(FATAL_ERROR "Clang ${CMAKE_CXX_COMPILER_VERSION} is too old: needs Clang 19 or newer")
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "AppleClang" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 16)
    message(FATAL_ERROR "AppleClang ${CMAKE_CXX_COMPILER_VERSION} is too old: needs Xcode 16 or newer")
elseif(MSVC AND MSVC_VERSION LESS 1940)
    message(FATAL_ERROR "MSVC ${MSVC_VERSION} is too old: needs Visual Studio 2022 17.10 or newer")
endif()

option(QILIN_WERROR "Treat warnings in our own code as errors" OFF)
# iPadOS and iOS: the player only (the iOS kit, apb_ios_kit), for a device or
# the Simulator, as Toy Commander's. QILIN_IOS is defined for every compile:
# the app's iOS side (recomp/runtime/app/ios.cpp), MoltenVK linked in
# (recomp/runtime/gfx/moltenvk.cpp), the ROMs from the app's Documents (apb.cpp).
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(QILIN_IOS ON)
    add_compile_definitions(QILIN_IOS=1)
else()
    set(QILIN_IOS OFF)
endif()

# ---- Warnings for our own targets ----
add_library(qilin_warnings INTERFACE)
if(MSVC)
    target_compile_options(qilin_warnings INTERFACE /W4 /permissive- /utf-8 /Zc:__cplusplus /Zc:preprocessor)
    # fopen/strerror etc. are standard C++; MSVC's "use the _s variants" advice is not.
    target_compile_definitions(qilin_warnings INTERFACE _CRT_SECURE_NO_WARNINGS)
    if(QILIN_WERROR)
        target_compile_options(qilin_warnings INTERFACE /WX)
    endif()
else()
    target_compile_options(qilin_warnings INTERFACE -Wall -Wextra -Wpedantic -Wshadow)
    if(QILIN_WERROR)
        target_compile_options(qilin_warnings INTERFACE -Werror)
    endif()
endif()

# Sanitizers (GCC and Clang) for our own targets, e.g.
# -DQILIN_SANITIZE=address,undefined: the first report stops the program
# (CI's linux-x64-asan-ubsan job). The vendored libraries (SDL3, Dear ImGui,
# MAME's cores, ymfm) are built without them. As Toy Commander's option, with
# Mario Kart: Double Dash!!'s no-recover.
set(QILIN_SANITIZE "" CACHE STRING "Sanitizers for our code, e.g. address,undefined (GCC, Clang)")
if(QILIN_SANITIZE)
    if(MSVC)
        message(FATAL_ERROR "QILIN_SANITIZE is for GCC and Clang")
    endif()
    target_compile_options(qilin_warnings INTERFACE -fsanitize=${QILIN_SANITIZE} -fno-sanitize-recover=all -fno-omit-frame-pointer -g)
    target_link_options(qilin_warnings INTERFACE -fsanitize=${QILIN_SANITIZE})
endif()

# Developer tools on macOS: macOS 13.3 or later (std::format).
function(qilin_tool target)
    if(APPLE AND NOT QILIN_IOS)   # (iOS: 16.3 for everything, above)
        target_compile_options(${target} PRIVATE -mmacosx-version-min=13.3)
        target_link_options(${target} PRIVATE -mmacosx-version-min=13.3)
    endif()
endfunction()

# ---- Runtime headers the generated code includes (board devices, CPU state) ----
add_library(qilin_runtime INTERFACE)
target_include_directories(qilin_runtime INTERFACE recomp/runtime)
add_library(qilin_persistence STATIC recomp/runtime/persistence.cpp recomp/runtime/writes_under_way.cpp)
target_link_libraries(qilin_persistence PUBLIC qilin_runtime PRIVATE qilin_warnings)

# The System 2 board as both CPUs see it: run by the reference run now, by the game later.
# MAME's TMS5220, adapted to run outside its device framework (built with its own warnings).
add_library(qilin_tms5220 STATIC third_party/mame-tms5220/tms5220_core.cpp)
target_include_directories(qilin_tms5220 SYSTEM PUBLIC third_party/mame-tms5220)
target_compile_features(qilin_tms5220 PUBLIC cxx_std_17)
add_library(qilin_board STATIC recomp/runtime/system2_machine.cpp recomp/runtime/system2_speech.cpp)
target_link_libraries(qilin_board PUBLIC qilin_runtime qilin_tms5220 PRIVATE qilin_warnings)
# Sound as MAME makes it: ymfm's YM2151 (vendored, unmodified), the POKEYs, the mixer.
add_library(qilin_input_movie STATIC recomp/runtime/input_movie.cpp)
target_link_libraries(qilin_input_movie PUBLIC qilin_board PRIVATE qilin_warnings)
target_compile_definitions(qilin_input_movie PRIVATE QILIN_MOVIE_VERSION="${PROJECT_VERSION}")

add_library(qilin_ymfm STATIC third_party/ymfm/ymfm_opm.cpp)
target_include_directories(qilin_ymfm SYSTEM PUBLIC third_party/ymfm)
target_compile_features(qilin_ymfm PUBLIC cxx_std_14)
find_package(Threads REQUIRED)
add_library(qilin_profile STATIC recomp/runtime/profile.cpp)
target_link_libraries(qilin_profile PUBLIC qilin_runtime qilin_persistence Threads::Threads PRIVATE qilin_warnings)
add_library(qilin_audio STATIC recomp/runtime/system2_audio.cpp recomp/runtime/audio_worker.cpp)
target_link_libraries(qilin_audio PUBLIC qilin_board qilin_profile Threads::Threads PRIVATE qilin_ymfm qilin_warnings)
# Video as MAME draws it, from the board's RAM: the CPU reference renderer.
add_library(qilin_video STATIC recomp/runtime/system2_video.cpp)
target_link_libraries(qilin_video PUBLIC qilin_board qilin_core qilin_profile PRIVATE qilin_warnings)

# ---- Recompiler core ----
# The 6502 lifter's instruction bodies are MAME's microcode: om6502.lst is
# built into qilin as bytes (rewritten only when it changes).
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS third_party/mame-m6502/om6502.lst)
file(READ third_party/mame-m6502/om6502.lst QILIN_OM6502_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," QILIN_OM6502_HEX "${QILIN_OM6502_HEX}")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/generated/om6502_lst.inc.tmp" "${QILIN_OM6502_HEX}\n")
configure_file("${CMAKE_CURRENT_BINARY_DIR}/generated/om6502_lst.inc.tmp" "${CMAKE_CURRENT_BINARY_DIR}/generated/om6502_lst.inc" COPYONLY)

add_library(qilin_core STATIC
    recomp/src/cfg.cpp
    recomp/src/coverage.cpp
    recomp/src/identify.cpp
    recomp/src/lifter.cpp
    recomp/src/m6502_cfg.cpp
    recomp/src/m6502_decoder.cpp
    recomp/src/m6502_lifter.cpp
    recomp/src/romset.cpp
    recomp/src/t11_decoder.cpp
    recomp/src/vrange.cpp
)
target_include_directories(qilin_core PUBLIC recomp/src PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(qilin_core PUBLIC qilin_runtime PRIVATE qilin_warnings)
qilin_tool(qilin_core)

add_executable(qilin recomp/src/main.cpp)
target_link_libraries(qilin PRIVATE qilin_core qilin_warnings)
if(WIN32)
    target_link_libraries(qilin PRIVATE shell32)   # CommandLineToArgvW: the UTF-16 command line
endif()
target_compile_definitions(qilin PRIVATE QILIN_VERSION="${PROJECT_VERSION}")
qilin_tool(qilin)

# ---- Tests (no game files needed) ----
enable_testing()
add_executable(qilin_tests recomp/tests/tests.cpp)
add_executable(qilin_range_regression_test recomp/tests/range_regression_test.cpp)
target_link_libraries(qilin_range_regression_test PRIVATE qilin_core qilin_warnings)
qilin_tool(qilin_range_regression_test)
add_test(NAME qilin_range_regression_test COMMAND qilin_range_regression_test)
add_executable(qilin_system2_regression_test recomp/tests/system2_regression_test.cpp recomp/runtime/game/game.cpp)
target_include_directories(qilin_system2_regression_test PRIVATE recomp/runtime/game)
target_link_libraries(qilin_system2_regression_test PRIVATE qilin_audio qilin_video qilin_warnings)
qilin_tool(qilin_system2_regression_test)
add_test(NAME qilin_system2_regression_test COMMAND qilin_system2_regression_test)
target_link_libraries(qilin_tests PRIVATE qilin_core qilin_video qilin_audio qilin_persistence qilin_input_movie qilin_warnings)
target_include_directories(qilin_tests PRIVATE recomp/runtime/app tools/common)
qilin_tool(qilin_tests)
add_test(NAME qilin_tests COMMAND qilin_tests)
# The real `qilin identify` on Japanese and accented folder and file names (the UTF-16 command line on Windows).
add_test(NAME qilin_identify_unicode COMMAND "${CMAKE_COMMAND}"
    "-DQILIN=$<TARGET_FILE:qilin>"
    "-DOUT=${CMAKE_CURRENT_BINARY_DIR}/identify-unicode/$<CONFIG>"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/tools/check/identify_unicode.cmake")
# `qilin lift --service-interval` takes a whole number or nothing: "64x" is
# the usage, before any ROM is looked for (it was read as 64).
# Each of these checks the exit status as well as the text (tools/check/expect_output.cmake):
# PASS_REGULAR_EXPRESSION alone ignores it, so a usage error that went on to exit 0, or a crash
# after the message, passed.
function(qilin_expect name status expect)
    add_test(NAME ${name} COMMAND "${CMAKE_COMMAND}" "-DEXPECT=${expect}" "-DSTATUS=${status}"
             -P "${CMAKE_CURRENT_SOURCE_DIR}/tools/check/expect_output.cmake" -- ${ARGN})
endfunction()
qilin_expect(qilin_lift_service_interval_whole 2 "usage: qilin --version"
             $<TARGET_FILE:qilin> lift no-such-roms --service-interval 64x --out no-such-out)
# `qilin --help` succeeds with the usage (it was the usage error, exit 2); a misspelt command is named.
qilin_expect(qilin_help 0 "usage: qilin --version" $<TARGET_FILE:qilin> --help)
qilin_expect(qilin_unknown_command 2 "unknown command veryfy" $<TARGET_FILE:qilin> veryfy no-such-roms)

# The build script parses, on every machine with PowerShell: a syntax error
# in it would otherwise be found by whoever double-clicks Play APB.bat. As
# Mario Kart: Double Dash!!'s test.
# Windows PowerShell 5.1 first, as players run the scripts (pwsh 7 takes syntax 5.1 doesn't: ?? and &&).
find_program(QILIN_POWERSHELL NAMES powershell pwsh NAMES_PER_DIR)
if(QILIN_POWERSHELL)
    add_test(NAME qilin_powershell_syntax_test COMMAND ${QILIN_POWERSHELL} -NoProfile -ExecutionPolicy Bypass
             -File ${CMAKE_CURRENT_SOURCE_DIR}/tools/check/powershell_syntax_test.ps1)
endif()
find_package(Python3 COMPONENTS Interpreter QUIET)
# The shell scripts (the build script, the packaging and checks) parsed by sh and bash: bash once
# failed to parse a quote inside ${...} that sh took (Simpsons Road Rage's build script).
if(Python3_Interpreter_FOUND)
    # The headers a kit gives the player's compiler: every one the lifted code reads, and no other.
    # The Android app's texts: every one has a phrase in each language (tools/player-kit/android, Say.java).
    add_test(NAME qilin_android_text_test COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tools/tests/android_text_test.py)
    add_test(NAME qilin_kit_headers_test COMMAND Python3::Interpreter -B ${CMAKE_CURRENT_SOURCE_DIR}/tools/player-kit/check-kit-includes.py)
    add_test(NAME qilin_shell_syntax_test COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tools/check/shell_syntax_test.py)
    set_tests_properties(qilin_shell_syntax_test PROPERTIES SKIP_RETURN_CODE 77)
endif()

# ---- The players' launcher (tools/player-kit/launcher) ----
# `Play APB`, the downloads' launcher: copied unchanged from
# ToyCommander--QilinRecomp, where it is kept (its ADOPTING.md says how, and
# LAUNCHER_VERSION how far behind this copy is). Its core and tests here, its
# program below (qilin_launcher_program, where SDL3 and Dear ImGui are
# known). Its build test runs the real build with stand-in children, and
# qilin's identify.
option(QILIN_REQUIRE_LAUNCHER_TESTS "Require the launcher's build test (CI): a native build, not a cross-compile" OFF)
if(QILIN_REQUIRE_LAUNCHER_TESTS AND CMAKE_CROSSCOMPILING)
    message(FATAL_ERROR "the launcher's build test needs a native build")
endif()
set(QILIN_LAUNCHER_QILIN qilin)
include(tools/player-kit/launcher/launcher.cmake)

# ---- Reference: MAME's T-11 core and disassembler (BSD-3-Clause), for checks only ----
add_library(qilin_mame_t11 STATIC third_party/mame-t11/t11_reference.cpp third_party/mame-t11/t11dasm.cpp)
target_include_directories(qilin_mame_t11 PUBLIC third_party/mame-t11 tools/check/mame_shim)
if(MSVC)
    target_compile_options(qilin_mame_t11 PRIVATE /W0)
else()
    target_compile_options(qilin_mame_t11 PRIVATE -w)
endif()
qilin_tool(qilin_mame_t11)

# The decoder against MAME on all 65,536 opcode words.
add_executable(qilin_t11_decoder_check tools/check/t11_decoder_check.cpp)
target_link_libraries(qilin_t11_decoder_check PRIVATE qilin_core qilin_mame_t11 qilin_warnings)
qilin_tool(qilin_t11_decoder_check)
add_test(NAME qilin_t11_decoder_check COMMAND qilin_t11_decoder_check)

# ---- Reference: MAME's 6502 core and disassembler (BSD-3-Clause), for checks only ----
# cpu/m6502/*.hxx are generated by MAME's m6502make.py and vendored, so the
# build needs no Python; qilin_mame_m6502_generated checks they are current.
add_library(qilin_mame_m6502 STATIC third_party/mame-m6502/m6502_reference.cpp third_party/mame-m6502/m6502d.cpp)
target_include_directories(qilin_mame_m6502 PUBLIC third_party/mame-m6502 tools/check/mame_shim)
if(MSVC)
    target_compile_options(qilin_mame_m6502 PRIVATE /W0 /bigobj)
else()
    target_compile_options(qilin_mame_m6502 PRIVATE -w)
endif()
qilin_tool(qilin_mame_m6502)

# The decoder against MAME on all 256 opcodes.
add_executable(qilin_m6502_decoder_check tools/check/m6502_decoder_check.cpp)
target_link_libraries(qilin_m6502_decoder_check PRIVATE qilin_core qilin_mame_m6502 qilin_warnings)
qilin_tool(qilin_m6502_decoder_check)
add_test(NAME qilin_m6502_decoder_check COMMAND qilin_m6502_decoder_check)

find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_test(NAME qilin_mame_m6502_generated
        COMMAND ${CMAKE_COMMAND} -DPYTHON=${Python3_EXECUTABLE}
                -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/third_party/mame-m6502
                -DOUT=${CMAKE_CURRENT_BINARY_DIR}/mame_m6502_generated
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/check/m6502_generated.cmake)
endif()

# ---- Renderer: Vulkan 1.3, loaded at run time through volk (no SDK or link-time Vulkan needed) ----
if(NOT QILIN_IOS)
    add_library(qilin_volk STATIC third_party/volk/volk.c)
    target_include_directories(qilin_volk PUBLIC third_party/volk third_party/vulkan-headers/include)
    target_link_libraries(qilin_volk PUBLIC ${CMAKE_DL_LIBS})
else()
    # iPadOS and iOS, as Toy Commander's: MoltenVK is linked in statically
    # (an app can't load a library of its own there), and its library defines
    # every Vulkan function under its own name, which volk's pointers share.
    # So volk's pointers go into namespace volk (VOLK_NAMESPACE, which compiles
    # volk.c as C++), and volk is given MoltenVK's vkGetInstanceProcAddr
    # (recomp/runtime/gfx/moltenvk.cpp). The vendored volk predates
    # VOLK_NAMESPACE: here volk and the Vulkan headers are Toy Commander's,
    # fetched at the same pinned SDK tag. The window's surface is a Metal
    # layer's (VK_EXT_metal_surface).
    include(FetchContent)
    FetchContent_Declare(VulkanHeaders GIT_REPOSITORY https://github.com/KhronosGroup/Vulkan-Headers
                         GIT_TAG vulkan-sdk-1.4.363.0 GIT_SHALLOW ON)
    # volk is one C file: fetched without its own CMake project (SOURCE_SUBDIR points nowhere).
    FetchContent_Declare(volk GIT_REPOSITORY https://github.com/zeux/volk GIT_TAG vulkan-sdk-1.4.363.0 GIT_SHALLOW ON
                         SOURCE_SUBDIR no-cmake)
    FetchContent_MakeAvailable(VulkanHeaders volk)
    add_library(qilin_volk STATIC ${volk_SOURCE_DIR}/volk.c)
    set_source_files_properties(${volk_SOURCE_DIR}/volk.c PROPERTIES LANGUAGE CXX)
    target_include_directories(qilin_volk PUBLIC ${volk_SOURCE_DIR})
    target_link_libraries(qilin_volk PUBLIC Vulkan::Headers)
    target_compile_definitions(qilin_volk PUBLIC VK_NO_PROTOTYPES VOLK_NAMESPACE VK_USE_PLATFORM_METAL_EXT)
endif()
add_library(qilin_gfx STATIC recomp/runtime/gfx/renderer.cpp recomp/runtime/gfx/renewable.cpp recomp/runtime/gfx/png.cpp)
target_include_directories(qilin_gfx PUBLIC recomp/runtime/gfx)
target_link_libraries(qilin_gfx PUBLIC qilin_volk PRIVATE qilin_persistence qilin_warnings)
if(QILIN_IOS)
    target_sources(qilin_gfx PRIVATE recomp/runtime/gfx/moltenvk.cpp)
endif()
# Mono, balance and night mode on the finished mix.
add_executable(qilin_audio_shape_test recomp/runtime/app/audio_shape_test.cpp)
target_link_libraries(qilin_audio_shape_test PRIVATE qilin_warnings)
add_test(NAME qilin_audio_shape_test COMMAND qilin_audio_shape_test)
add_executable(qilin_gfx_tests recomp/runtime/gfx/gfx_tests.cpp)
target_link_libraries(qilin_gfx_tests PRIVATE qilin_gfx qilin_warnings)
add_test(NAME qilin_gfx_tests COMMAND qilin_gfx_tests)
set_tests_properties(qilin_gfx_tests PROPERTIES SKIP_RETURN_CODE 77)
# CI's sanitizer job preloads the Vulkan driver for this test (ci.yml says why).
set(QILIN_GRAPHICS_TEST_ENV "" CACHE STRING "Extra environment for the tests that draw (VAR=value;...)")
if(QILIN_GRAPHICS_TEST_ENV)
    set_property(TEST qilin_gfx_tests APPEND PROPERTY ENVIRONMENT ${QILIN_GRAPHICS_TEST_ENV})
endif()
# F9's capture: its files, the PNG and tar writers (recomp/runtime/app/capture.cpp), read
# back by an independent reading of each format (Ridge Racer 7's and Mario Kart: Double Dash!!'s).
add_executable(qilin_capture_test recomp/runtime/app/capture_test.cpp recomp/runtime/app/capture.cpp)
target_link_libraries(qilin_capture_test PRIVATE qilin_warnings)
add_test(NAME qilin_capture_test COMMAND qilin_capture_test)

# Independent chip/mixer checks from MAME's timestamped bus traffic; no ROMs.
add_executable(qilin_audio_trace tools/audio_trace/audio_trace.cpp)
target_include_directories(qilin_audio_trace PRIVATE tools/common)
target_link_libraries(qilin_audio_trace PRIVATE qilin_audio qilin_persistence qilin_warnings)
qilin_tool(qilin_audio_trace)
add_test(NAME qilin_audio_trace_check COMMAND "${CMAKE_COMMAND}"
    "-DPROGRAM=$<TARGET_FILE:qilin_audio_trace>"
    "-DOUT=${CMAKE_CURRENT_BINARY_DIR}/audio-trace-check/$<CONFIG>"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/tools/check/audio_trace.cmake")

add_executable(qilin_video_trace tools/video_trace/video_trace.cpp)
target_link_libraries(qilin_video_trace PRIVATE qilin_video qilin_gfx qilin_warnings)
qilin_tool(qilin_video_trace)

# ---- Reference run: the game on MAME's CPU cores and the board model (needs your ROMs) ----
add_executable(qilin_refrun tools/refrun/refrun.cpp)
target_include_directories(qilin_refrun PRIVATE tools/common)
target_link_libraries(qilin_refrun PRIVATE qilin_core qilin_video qilin_gfx qilin_board qilin_mame_t11 qilin_mame_m6502 qilin_warnings)
qilin_tool(qilin_refrun)

# ---- Differential test: lifted code against MAME's T-11 core (needs your ROMs) ----
#   qilin lift <rom-dir> --out gen && cmake -B build -DQILIN_GEN_DIR=$PWD/gen
#   build/qilin_difftest <rom-dir>
set(QILIN_GEN_DIR "" CACHE PATH "qilin lift output directory, for the differential test")
if(QILIN_GEN_DIR)
    file(GLOB QILIN_GEN_SOURCES CONFIGURE_DEPENDS "${QILIN_GEN_DIR}/*.cpp")
    add_executable(qilin_difftest tools/difftest/difftest.cpp ${QILIN_GEN_SOURCES})
    target_include_directories(qilin_difftest PRIVATE tools/difftest "${QILIN_GEN_DIR}")
    target_link_libraries(qilin_difftest PRIVATE qilin_core qilin_mame_t11 qilin_runtime qilin_warnings)
    qilin_tool(qilin_difftest)
endif()

# ---- Differential test: lifted sound code against MAME's 6502 core (needs your ROMs) ----
#   qilin lift <rom-dir> --cpu sound --out gen-sound && cmake -B build -DQILIN_SOUND_GEN_DIR=$PWD/gen-sound
#   build/qilin_sound_difftest <rom-dir>
set(QILIN_SOUND_GEN_DIR "" CACHE PATH "qilin lift --cpu sound output directory, for the sound differential test")
if(QILIN_SOUND_GEN_DIR)
    file(GLOB QILIN_SOUND_GEN_SOURCES CONFIGURE_DEPENDS "${QILIN_SOUND_GEN_DIR}/*.cpp")
    add_executable(qilin_sound_difftest tools/difftest6502/sound_difftest.cpp ${QILIN_SOUND_GEN_SOURCES})
    target_include_directories(qilin_sound_difftest PRIVATE tools/difftest6502 "${QILIN_SOUND_GEN_DIR}")
    target_link_libraries(qilin_sound_difftest PRIVATE qilin_core qilin_mame_m6502 qilin_runtime qilin_warnings)
    qilin_tool(qilin_sound_difftest)
endif()

# ---- The lifter against MAME's core, every instruction form (no game files; in CI) ----
add_executable(qilin_lifter_fixture tools/check/lifter_fixture.cpp)
target_link_libraries(qilin_lifter_fixture PRIVATE qilin_core qilin_warnings)
qilin_tool(qilin_lifter_fixture)
set(QILIN_FIXTURE_DIR "${CMAKE_CURRENT_BINARY_DIR}/lifter_fixture")
set(QILIN_FIXTURE_SOURCES "${QILIN_FIXTURE_DIR}/lifted_dispatch.cpp")
foreach(k RANGE 0 7)
    list(APPEND QILIN_FIXTURE_SOURCES "${QILIN_FIXTURE_DIR}/lifted_${k}.cpp")
endforeach()
add_custom_command(
    OUTPUT ${QILIN_FIXTURE_SOURCES} "${QILIN_FIXTURE_DIR}/lifted.hpp" "${QILIN_FIXTURE_DIR}/program.bin"
    COMMAND qilin_lifter_fixture "${QILIN_FIXTURE_DIR}"
    DEPENDS qilin_lifter_fixture
    VERBATIM
)
add_executable(qilin_lifter_check tools/check/lifter_check.cpp ${QILIN_FIXTURE_SOURCES})
target_include_directories(qilin_lifter_check PRIVATE tools/difftest "${QILIN_FIXTURE_DIR}")
target_link_libraries(qilin_lifter_check PRIVATE qilin_core qilin_mame_t11 qilin_runtime qilin_warnings)
qilin_tool(qilin_lifter_check)
add_test(NAME qilin_lifter_check COMMAND qilin_lifter_check "${QILIN_FIXTURE_DIR}")

# ---- The 6502 lifter against MAME's 6502 core, every instruction form (no game files; in CI) ----
add_executable(qilin_sound_lifter_fixture tools/check/sound_lifter_fixture.cpp)
target_link_libraries(qilin_sound_lifter_fixture PRIVATE qilin_core qilin_warnings)
qilin_tool(qilin_sound_lifter_fixture)
set(QILIN_SOUND_FIXTURE_DIR "${CMAKE_CURRENT_BINARY_DIR}/sound_lifter_fixture")
set(QILIN_SOUND_FIXTURE_SOURCES "${QILIN_SOUND_FIXTURE_DIR}/sound_dispatch.cpp")
foreach(k RANGE 0 7)
    list(APPEND QILIN_SOUND_FIXTURE_SOURCES "${QILIN_SOUND_FIXTURE_DIR}/sound_${k}.cpp")
endforeach()
add_custom_command(
    OUTPUT ${QILIN_SOUND_FIXTURE_SOURCES} "${QILIN_SOUND_FIXTURE_DIR}/sound_lifted.hpp" "${QILIN_SOUND_FIXTURE_DIR}/program.bin"
    COMMAND qilin_sound_lifter_fixture "${QILIN_SOUND_FIXTURE_DIR}"
    DEPENDS qilin_sound_lifter_fixture
    VERBATIM
)
add_executable(qilin_sound_lifter_check tools/check/sound_lifter_check.cpp ${QILIN_SOUND_FIXTURE_SOURCES})
target_include_directories(qilin_sound_lifter_check PRIVATE tools/difftest6502 "${QILIN_SOUND_FIXTURE_DIR}")
target_link_libraries(qilin_sound_lifter_check PRIVATE qilin_core qilin_mame_m6502 qilin_runtime qilin_warnings)
qilin_tool(qilin_sound_lifter_check)
add_test(NAME qilin_sound_lifter_check COMMAND qilin_sound_lifter_check "${QILIN_SOUND_FIXTURE_DIR}")

# ---- The game: both CPUs' lifted code on the board model (needs your ROMs and both lifts) ----
#   qilin lift <rom-dir> --seeds S --out gen && qilin lift <rom-dir> --cpu sound --out gen-sound
#   cmake -B build -DQILIN_GEN_DIR=$PWD/gen -DQILIN_SOUND_GEN_DIR=$PWD/gen-sound
#   build/apb <rom-dir>          the game, in a window
#   build/qilin_run <rom-dir>    headless, with scripted inputs
option(QILIN_FETCH_SDL3 "Fetch SDL3 (pinned release, linked statically) when no installed SDL3 is found" ON)

# ---- The player's side: window, input, the settings menu (SDL3, Dear ImGui) ----
# SDL3 (zlib licence): an installed one, else fetched at a pinned release and
# linked statically, else no apb (with a message). The controls layer and the
# menu are built without your ROMs too, so CI compiles them and tests the
# controls on SDL's virtual joysticks.
if(NOT QILIN_IOS)   # iOS: always the fetched one (never a Mac's own SDL3)
    find_package(SDL3 CONFIG QUIET)
endif()
if(NOT SDL3_FOUND AND QILIN_FETCH_SDL3)
    include(FetchContent)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(SDL_TESTS OFF CACHE BOOL "" FORCE)
    if(QILIN_IOS)
        # Not used on iPadOS, as Toy Commander's: OpenGL ES (no OpenGL
        # anywhere), the camera, and HIDAPI, whose Bluetooth controllers would
        # need a Bluetooth permission; controllers come through Apple's
        # GameController framework.
        set(SDL_OPENGLES OFF CACHE BOOL "" FORCE)
        set(SDL_CAMERA OFF CACHE BOOL "" FORCE)
        set(SDL_HIDAPI OFF CACHE BOOL "" FORCE)
    elseif(ANDROID)
        # The game draws with Vulkan. SDL's OpenGL ES renderer would need
        # libGLESv2 and libEGL in the link the phone makes of the game
        # (DeviceBuild.java), which the APK's kit doesn't carry.
        set(SDL_OPENGLES OFF CACHE BOOL "" FORCE)
    endif()
    FetchContent_Declare(SDL3 GIT_REPOSITORY https://github.com/libsdl-org/SDL.git GIT_TAG release-3.4.20 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(SDL3)
    set(SDL3_FOUND TRUE)
    # SDL's Wayland protocol headers, made from its own XML, before the
    # system's (as Toy Commander's): SDL adds them as a system folder, and
    # zig's compiler (the Linux download's) searches the system's
    # /usr/include first, whose older wayland-client-protocol.h lacks what SDL
    # uses. SDL includes them in quotes, and -iquote folders come first.
    if(TARGET SDL3-static AND EXISTS "${sdl3_BINARY_DIR}/wayland-generated-protocols" AND NOT MSVC)
        target_compile_options(SDL3-static BEFORE PRIVATE "-iquote${sdl3_BINARY_DIR}/wayland-generated-protocols")
    endif()
endif()
if(SDL3_FOUND)
    # Dear ImGui (MIT) for the settings menu: its core and its SDL3 and
    # Vulkan backends, the latter loading Vulkan through volk as the renderer does.
    add_library(qilin_imgui STATIC
        third_party/imgui/imgui.cpp third_party/imgui/imgui_draw.cpp third_party/imgui/imgui_tables.cpp
        third_party/imgui/imgui_widgets.cpp third_party/imgui/backends/imgui_impl_sdl3.cpp
        third_party/imgui/backends/imgui_impl_vulkan.cpp)
    target_include_directories(qilin_imgui PUBLIC third_party/imgui third_party/imgui/backends)
    target_compile_definitions(qilin_imgui PUBLIC IMGUI_IMPL_VULKAN_USE_VOLK IMGUI_DISABLE_OBSOLETE_FUNCTIONS)
    target_link_libraries(qilin_imgui PUBLIC qilin_volk SDL3::SDL3)
    if(MSVC)
        target_compile_options(qilin_imgui PRIVATE /W0)
    else()
        target_compile_options(qilin_imgui PRIVATE -w)
    endif()
    # The downloads' launcher, `Play APB` (Windows: .exe; macOS: the app's
    # program): Dear ImGui over SDL_Renderer (launcher.cmake). Its icon is the
    # game's too, linked in on the player's PC (the player kit's icon.o).
    qilin_launcher_program(IMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui
                           LIBRARIES qilin_imgui qilin_volk SDL3::SDL3 Threads::Threads)
    # The controls (any wheel, pedals, gamepads, mice) and the settings menu.
    add_library(qilin_app STATIC host/src/thread_priority.cpp host/src/thread_priority_desktop.cpp recomp/runtime/app/audio_output.cpp recomp/runtime/app/capture.cpp recomp/runtime/app/crash.cpp recomp/runtime/app/host_quit.cpp recomp/runtime/app/input.cpp recomp/runtime/app/sleep_watch.cpp recomp/runtime/app/menu.cpp recomp/runtime/app/moza.cpp)
    if(QILIN_IOS)
        target_sources(qilin_app PRIVATE recomp/runtime/app/ios.cpp)   # iPadOS: start-up, the window, the self test
    endif()
    target_include_directories(qilin_app PUBLIC recomp/runtime/app host/include)
    target_compile_definitions(qilin_app PRIVATE QILIN_APP_VERSION="${PROJECT_VERSION}")
    target_link_libraries(qilin_app PUBLIC qilin_board qilin_gfx qilin_imgui qilin_persistence qilin_input_movie qilin_profile SDL3::SDL3 PRIVATE qilin_warnings ${CMAKE_DL_LIBS})
    # Compile and link the entire player on every platform without ROMs.
    # Empty dispatch tables are link fixtures, never a playable game.
    add_executable(qilin_player_link_check recomp/runtime/app/apb.cpp
        recomp/runtime/game/game.cpp tools/player-kit/link_check.cpp)
    target_include_directories(qilin_player_link_check PRIVATE recomp/runtime/game)
    target_link_libraries(qilin_player_link_check PRIVATE qilin_app qilin_core qilin_video
        qilin_audio qilin_gfx qilin_board SDL3::SDL3 qilin_warnings)
    # The crash reports (crash.hpp): an uncaught exception and a fault each leave their line,
    # on stderr and in the log file (apb.log, the one before kept as apb.old.log), with
    # the build's line (build_line) before it, as the log's first line too.
    add_executable(qilin_crash_test recomp/runtime/app/crash_test.cpp)
    target_link_libraries(qilin_crash_test PRIVATE qilin_app qilin_warnings Threads::Threads)
    add_test(NAME qilin_crash_report_exception COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:qilin_crash_test>" -DMODE=exception "-DBUILD=APB QilinRecomp ${PROJECT_VERSION} ("
        "-DEXPECT=nobody caught: the test's own exception" "-DLOG_DIR=${CMAKE_CURRENT_BINARY_DIR}/crash_log_exception"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tools/check/crash_report.cmake")
    # The audio worker's thread: an exception it doesn't catch is reported as the main thread's.
    add_test(NAME qilin_crash_report_thread COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:qilin_crash_test>" -DMODE=thread "-DBUILD=APB QilinRecomp ${PROJECT_VERSION} ("
        "-DEXPECT=nobody caught: the worker's own exception" "-DLOG_DIR=${CMAKE_CURRENT_BINARY_DIR}/crash_log_thread"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tools/check/crash_report.cmake")
    add_test(NAME qilin_crash_report_fault COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:qilin_crash_test>" -DMODE=fault "-DBUILD=APB QilinRecomp ${PROJECT_VERSION} ("
        "-DEXPECT=apb: crashed: (exception C0000005|signal 0B)" "-DLOG_DIR=${CMAKE_CURRENT_BINARY_DIR}/crash_log_fault"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tools/check/crash_report.cmake")
    # A check that failed in a library, and memory refused for two seconds.
    add_test(NAME qilin_crash_report_abort COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:qilin_crash_test>" -DMODE=abort "-DBUILD=APB QilinRecomp ${PROJECT_VERSION} ("
        "-DEXPECT=apb: crashed: .*an abort" "-DLOG_DIR=${CMAKE_CURRENT_BINARY_DIR}/crash_log_abort"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tools/check/crash_report.cmake")
    add_test(NAME qilin_crash_report_memory COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:qilin_crash_test>" -DMODE=memory "-DBUILD=APB QilinRecomp ${PROJECT_VERSION} ("
        "-DEXPECT=nobody caught: .*refused memory" "-DLOG_DIR=${CMAKE_CURRENT_BINARY_DIR}/crash_log_memory"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tools/check/crash_report.cmake")
    # The computer signing out (played to the hidden window that hears of it), and the last run's crash told.
    add_executable(qilin_host_test recomp/runtime/app/host_test.cpp)
    target_link_libraries(qilin_host_test PRIVATE qilin_app qilin_warnings Threads::Threads)
    add_test(NAME qilin_host_test COMMAND qilin_host_test "${CMAKE_CURRENT_BINARY_DIR}/host_test_log")
    set_tests_properties(qilin_host_test PROPERTIES TIMEOUT 60)
    # The settings menu in its languages: every text has its phrase (menu_text.hpp), and every page fits a
    # computer's window and, drawn as a phone or tablet has it, theirs. No window and no graphics card.
    if(NOT QILIN_IOS AND NOT ANDROID)
        add_executable(qilin_menu_text_test recomp/runtime/app/menu_text_test.cpp)
        target_link_libraries(qilin_menu_text_test PRIVATE qilin_imgui qilin_warnings)
        qilin_tool(qilin_menu_text_test)
        add_test(NAME qilin_menu_text_test COMMAND qilin_menu_text_test "${CMAKE_CURRENT_SOURCE_DIR}/recomp/runtime/app" "${CMAKE_CURRENT_SOURCE_DIR}/recomp/runtime")
        set_tests_properties(qilin_menu_text_test PROPERTIES TIMEOUT 60)
        foreach(test qilin_menu_layout_test qilin_menu_layout_phone_test)
            add_executable(${test} recomp/runtime/app/menu_layout_test.cpp)
            target_compile_definitions(${test} PRIVATE QILIN_APP_VERSION="${PROJECT_VERSION}")
            target_link_libraries(${test} PRIVATE qilin_app qilin_warnings)
            qilin_tool(${test})
            add_test(NAME ${test} COMMAND ${test})
            set_tests_properties(${test} PROPERTIES TIMEOUT 60)
        endforeach()
        target_compile_definitions(qilin_menu_layout_phone_test PRIVATE QILIN_MENU_HANDHELD=1)
    endif()
    # The controls on a phone's screen and the menu under a finger: no window needed.
    add_executable(qilin_touch_test recomp/runtime/app/touch_test.cpp)
    target_link_libraries(qilin_touch_test PRIVATE qilin_warnings)
    add_test(NAME qilin_touch_test COMMAND qilin_touch_test)
    # The controls on SDL's virtual joysticks: a wheel and pedals (no window or device needed).
    add_executable(qilin_input_tests recomp/runtime/app/input_tests.cpp)
    target_link_libraries(qilin_input_tests PRIVATE qilin_app qilin_warnings)
    qilin_tool(qilin_input_tests)
    if(WIN32)
        target_link_libraries(qilin_app PUBLIC shell32)
        # Exercise the optional SDK's real DLL loader without MOZA hardware
        # or proprietary binaries. Both MSVC and the player kit use this ABI.
        add_library(qilin_mock_moza SHARED recomp/runtime/app/mock_moza.cpp recomp/runtime/app/mock_moza.def)
        add_dependencies(qilin_input_tests qilin_mock_moza)
        add_test(NAME qilin_input_tests COMMAND qilin_input_tests "$<TARGET_FILE:qilin_mock_moza>")
        set_tests_properties(qilin_input_tests PROPERTIES ENVIRONMENT
            "SDL_JOYSTICK_HIDAPI=0;SDL_JOYSTICK_RAWINPUT=0;SDL_JOYSTICK_WGI=0;SDL_XINPUT_ENABLED=0;SDL_JOYSTICK_DIRECTINPUT=0;SDL_JOYSTICK_GAMEINPUT=0")
    else()
        add_test(NAME qilin_input_tests COMMAND qilin_input_tests)
    endif()
endif()

# ---- The player kit: everything apb needs but the code lifted from the ROMs ----
# For the downloads (tools/player-kit): apb's main program and every library
# it links, merged into one archive (libapb_kit.a), with the headers the
# lifted code includes, qilin, and build-flags.txt, how the launcher
# compiles and links the code it lifts from the player's own ROMs. Windows:
# cross-compiled on Linux with llvm-mingw (package.sh). Linux: built with the
# zig the download bundles, so the archive's libc++ is the one the player's
# link uses (package-linux.sh). macOS: universal, merged by Apple's libtool
# (macos.cmake, package-macos.sh). Needs SDL3 linked statically (the fetched one).
option(QILIN_PLAYER_KIT "Build the player kit (tools/player-kit)" OFF)
# The iOS kit (iPadOS and iOS, a device or the Simulator) is the Mac
# download's too, but built for iOS: tools/player-kit/ios.cmake.
if(QILIN_IOS)
    include(tools/player-kit/ios.cmake)
elseif(APPLE)
    include(tools/player-kit/macos.cmake)
endif()
if(QILIN_PLAYER_KIT AND QILIN_IOS)
    if(NOT TARGET SDL3-static OR NOT TARGET qilin_app)
        message(FATAL_ERROR "the iOS kit needs SDL3 linked statically: configure with QILIN_FETCH_SDL3=ON")
    endif()
    add_library(qilin_kit_main OBJECT recomp/runtime/app/apb.cpp recomp/runtime/game/game.cpp)
    target_include_directories(qilin_kit_main PRIVATE recomp/runtime/game)
    target_link_libraries(qilin_kit_main PRIVATE qilin_app qilin_core qilin_video qilin_audio qilin_gfx qilin_board SDL3::SDL3 qilin_warnings)
    qilin_player_kit_ios()   # tools/player-kit/ios.cmake; the app is linked by its Xcode project (tools/player-kit/ios)
elseif(QILIN_PLAYER_KIT)
    if(NOT TARGET SDL3-static OR NOT TARGET qilin_app)
        message(FATAL_ERROR "the player kit needs SDL3 linked statically: configure with QILIN_FETCH_SDL3=ON and no installed SDL3")
    endif()
    add_library(qilin_kit_main OBJECT recomp/runtime/app/apb.cpp recomp/runtime/game/game.cpp)
    target_include_directories(qilin_kit_main PRIVATE recomp/runtime/game)
    target_link_libraries(qilin_kit_main PRIVATE qilin_app qilin_core qilin_video qilin_audio qilin_gfx qilin_board SDL3::SDL3 qilin_warnings)
    set(kit_libraries qilin_app qilin_core qilin_video qilin_audio qilin_persistence qilin_input_movie qilin_profile qilin_gfx qilin_imgui qilin_volk qilin_board qilin_tms5220 qilin_ymfm SDL3-static)
    set(kit_dir "${CMAKE_BINARY_DIR}/kit")
    set(kit_archive "${kit_dir}/libapb_kit.a")
    # What the lifted code is compiled with on the player's computer (the
    # flags the downloads have always used), then the launcher's -Igen and
    # this processor's own flag (build-flags.txt's `native`).
    set(kit_cxxflags "-O3 -DNDEBUG -std=c++23 -w -I$kit/include")
    if(APPLE)
        qilin_player_kit_macos()   # tools/player-kit/macos.cmake
    else()
        set(mri "CREATE ${kit_archive}\n")
        foreach(library IN LISTS kit_libraries)
            string(APPEND mri "ADDLIB $<TARGET_FILE:${library}>\n")
        endforeach()
        string(APPEND mri "ADDMOD $<JOIN:$<TARGET_OBJECTS:qilin_kit_main>,\nADDMOD >\nSAVE\nEND\n")
        file(GENERATE OUTPUT "${kit_dir}/apb_kit.mri" CONTENT "${mri}")
        add_custom_command(OUTPUT "${kit_archive}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${kit_dir}"
            COMMAND "${CMAKE_COMMAND}" "-DAR=${CMAKE_AR}" "-DMRI=${kit_dir}/apb_kit.mri" "-DOUT=${kit_archive}"
                    -P "${CMAKE_SOURCE_DIR}/tools/player-kit/merge.cmake"
            DEPENDS qilin_kit_main ${kit_libraries} $<TARGET_OBJECTS:qilin_kit_main> "${kit_dir}/apb_kit.mri"
            COMMENT "Merging the player kit's libraries" VERBATIM)
        add_custom_target(apb_kit ALL DEPENDS "${kit_archive}")
        if(WIN32)
            # The system libraries SDL3 and the renderer need (MinGW names),
            # and the game's icon (the launcher's).
            set(kit_system_libraries -lm -lkernel32 -luser32 -lgdi32 -lwinmm -limm32 -lole32 -loleaut32 -lversion -luuid -ladvapi32
                -lsetupapi -lshell32 -ldinput8 -lwinspool -lcomdlg32)
            set(kit_ldflags "-static -O3")
            set(kit_icon " $kit/lib/icon.o")
            set(kit_native "")   # the launcher's default, -march=native
            if(NOT QILIN_WINDOWS_RESOURCES)
                message(FATAL_ERROR "the player kit needs QILIN_WINDOWS_RESOURCES=ON (the game's icon)")
            endif()
            add_library(qilin_game_icon OBJECT tools/player-kit/game_icon.rc)
            add_dependencies(apb_kit qilin_game_icon)
            install(FILES $<TARGET_OBJECTS:qilin_game_icon> DESTINATION kit/lib RENAME icon.o COMPONENT apb)
        elseif(ANDROID)
            set(kit_system_libraries android log OpenSLES dl m)
            set(kit_ldflags "")
            set(kit_icon "")
            set(kit_native "")
        elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            # SDL3 loads X11, Wayland, the sound servers and Vulkan at run
            # time: the game links only glibc's own libraries (and zig's libc++).
            set(kit_system_libraries -lm -ldl -lpthread -lrt)
            set(kit_ldflags "-O3")
            # -g0: zig c++ writes debug information of its own accord. It took 27 to 35 % of a compile's
            # time and made its object 7 to 14 times as large (measured on lifted code, zig 0.17.1).
            string(PREPEND kit_cxxflags "-g0 ")
            set(kit_icon "")
            # x86-64: for the player's processor. ARM64: for any.
            # Portable, as the packaged runtime is: -mcpu=native can turn on SVE on ARM cores (Snapdragon's) whose
            # firmware or kernel doesn't provide it. zig builds its C++ libraries at link time, so the link gets the
            # same target (MetropolisStreetRacer--QilinRecomp#4).
            if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$")
                set(kit_native "native = -mcpu=generic\n")
                string(APPEND kit_ldflags " -mcpu=generic")
            else()
                set(kit_native "native = -march=native\n")
            endif()
            # The system the game is compiled for, named: the C library this kit was built on, not the player's. Left
            # out, zig looks at the player's system (/usr/bin/env, its libc, /usr/include) at each call, and the game
            # asks for that C library's newest parts: it then stops starting where another one is in place (a Flatpak's
            # or Steam's container, Bazzite and Silverblue gone back to an earlier image).
            if(CMAKE_CXX_COMPILER MATCHES "zig")
                execute_process(COMMAND getconf GNU_LIBC_VERSION OUTPUT_VARIABLE kit_glibc ERROR_QUIET)
                if(NOT kit_glibc MATCHES "^glibc ([0-9]+\\.[0-9]+)")
                    message(FATAL_ERROR "getconf names no glibc version (${kit_glibc}): the player kit's compiler needs it")
                endif()
                string(REPLACE arm64 aarch64 kit_target "-target ${CMAKE_SYSTEM_PROCESSOR}-linux-gnu.${CMAKE_MATCH_1}")
                string(PREPEND kit_cxxflags "${kit_target} ")
                string(PREPEND kit_ldflags "${kit_target} ")
            endif()
        else()
            message(FATAL_ERROR "no player kit for ${CMAKE_SYSTEM_NAME}")
        endif()
        string(JOIN " " kit_system_text ${kit_system_libraries})
        # Read by the launcher (tools/player-kit/launcher/build.cpp): `name =
        # value` lines, $kit the kit's folder.
        file(WRITE "${kit_dir}/build-flags.txt"
            "# Written by CMake for the player kit (QILIN_PLAYER_KIT).\n"
            "cxxflags = ${kit_cxxflags}\n"
            "${kit_native}"
            "ldflags = ${kit_ldflags}\n"
            "libs = $kit/lib/libapb_kit.a${kit_icon} ${kit_system_text}\n")
    endif()
    # Linked with stand-ins for the lifted code: the kit is complete.
    if(ANDROID)
        add_library(apb_kit_link_check SHARED tools/player-kit/link_check.cpp)
        target_link_libraries(apb_kit_link_check PRIVATE "-Wl,--whole-archive" "${kit_archive}"
                              "-Wl,--no-whole-archive" ${kit_system_libraries})
        target_link_options(apb_kit_link_check PRIVATE -Wl,--no-undefined -Wl,-z,max-page-size=16384)
    else()
        add_executable(apb_kit_link_check tools/player-kit/link_check.cpp)
        target_link_libraries(apb_kit_link_check PRIVATE "${kit_archive}" ${kit_system_libraries})
    endif()
    target_include_directories(apb_kit_link_check PRIVATE recomp/runtime recomp/runtime/game third_party/mame-tms5220)
    add_dependencies(apb_kit_link_check apb_kit)

    install(TARGETS qilin RUNTIME DESTINATION kit COMPONENT apb)
    install(FILES "${kit_archive}" DESTINATION kit/lib COMPONENT apb)
    install(FILES "${kit_dir}/build-flags.txt" DESTINATION kit COMPONENT apb)
    include(${CMAKE_SOURCE_DIR}/tools/player-kit/kit-headers.cmake)
    qilin_install_kit_headers(apb)
endif()

if(QILIN_GEN_DIR AND QILIN_SOUND_GEN_DIR)
    add_library(qilin_game STATIC recomp/runtime/game/game.cpp ${QILIN_GEN_SOURCES} ${QILIN_SOUND_GEN_SOURCES})
    target_include_directories(qilin_game PUBLIC recomp/runtime/game "${QILIN_GEN_DIR}" "${QILIN_SOUND_GEN_DIR}")
    target_link_libraries(qilin_game PUBLIC qilin_board qilin_runtime PRIVATE qilin_warnings)
    if(MSVC)
        # The lifted files are large (over a megabyte of source each): more
        # sections than an object file holds without /bigobj; and the labels
        # and locals every function declares, used or not, aren't worth a
        # warning each.
        target_compile_options(qilin_game PRIVATE /bigobj /wd4102 /wd4189 /wd4101)
        # Under Visual Studio's own generator, compiled in parallel, at most
        # QILIN_MSVC_MP at once (as The Simpsons: Road Rage's and Mario Kart:
        # Double Dash!!'s builds: a bare /MP starts a compiler for every
        # logical processor, each taking memory by the size of its file, on
        # top of whatever else the PC is building).
        set(QILIN_MSVC_MP 6 CACHE STRING "Lifted files MSVC compiles at once (/MP<n>)")
        if(CMAKE_GENERATOR MATCHES "Visual Studio")
            target_compile_options(qilin_game PRIVATE /MP${QILIN_MSVC_MP})
        endif()
    endif()

    # The diagnostic MAME-scheduling mode (qilin_run --mame-scheduling): never in the player.
    add_library(qilin_mame_mode STATIC recomp/runtime/mame/scheduler.cpp recomp/runtime/game/mame_mode.cpp)
    target_include_directories(qilin_mame_mode PUBLIC recomp/runtime)
    target_link_libraries(qilin_mame_mode PUBLIC qilin_game qilin_mame_m6502 PRIVATE qilin_warnings)

    add_executable(qilin_run tools/run/run.cpp)
    target_include_directories(qilin_run PRIVATE tools/common)
    target_link_libraries(qilin_run PRIVATE qilin_game qilin_mame_mode qilin_core qilin_video qilin_audio qilin_input_movie qilin_gfx qilin_warnings)
    qilin_tool(qilin_run)

    # The native run handed over to MAME's cores at a frame, to tell native faults from the game's own.
    add_executable(qilin_handoff tools/handoff/handoff.cpp)
    target_include_directories(qilin_handoff PRIVATE tools/common)
    target_link_libraries(qilin_handoff PRIVATE qilin_game qilin_core qilin_mame_t11 qilin_mame_m6502 qilin_warnings)
    qilin_tool(qilin_handoff)

    if(TARGET qilin_app)
        add_executable(apb recomp/runtime/app/apb.cpp)
        target_link_libraries(apb PRIVATE qilin_app qilin_game qilin_core qilin_video qilin_audio qilin_gfx SDL3::SDL3 qilin_warnings)
    else()
        message(STATUS "apb: not built (no SDL3 found and QILIN_FETCH_SDL3 is OFF)")
    endif()
endif()

# Optional end-to-end checks using the player's local ROMs. No game data,
# lifted code or expected frames are stored in the source tree or CI.
set(QILIN_ROM_DIR "" CACHE PATH "Local rev 7 ROM directory for native/reference gameplay tests")
if(QILIN_ROM_DIR)
    if(NOT TARGET qilin_run)
        message(FATAL_ERROR "QILIN_ROM_DIR requires both QILIN_GEN_DIR and QILIN_SOUND_GEN_DIR; lift both CPUs first")
    endif()
    get_filename_component(QILIN_ROM_DIR_ABSOLUTE "${QILIN_ROM_DIR}" ABSOLUTE)
    if(NOT IS_DIRECTORY "${QILIN_ROM_DIR_ABSOLUTE}")
        message(FATAL_ERROR "QILIN_ROM_DIR is not a directory: ${QILIN_ROM_DIR_ABSOLUTE}")
    endif()
    add_test(NAME qilin_movie_parity COMMAND "${CMAKE_COMMAND}"
        "-DNATIVE=$<TARGET_FILE:qilin_run>" "-DROM_DIR=${QILIN_ROM_DIR_ABSOLUTE}"
        "-DOUT=${CMAKE_CURRENT_BINARY_DIR}/movie-parity/$<CONFIG>"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tools/check/movie_parity.cmake")
    set_tests_properties(qilin_movie_parity PROPERTIES LABELS "rom;parity" TIMEOUT 600)
    if(Python3_Interpreter_FOUND)
        add_test(NAME qilin_video_trace_check COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/check/video_trace_check.py" "$<TARGET_FILE:qilin_video_trace>"
            "${QILIN_ROM_DIR_ABSOLUTE}" "${CMAKE_CURRENT_BINARY_DIR}/video-trace-check/$<CONFIG>")
        set_tests_properties(qilin_video_trace_check PROPERTIES LABELS "rom" TIMEOUT 120)
    endif()
    add_test(NAME qilin_audio_parity
        COMMAND "${CMAKE_COMMAND}"
            "-DNATIVE=$<TARGET_FILE:qilin_run>"
            "-DROM_DIR=${QILIN_ROM_DIR_ABSOLUTE}"
            "-DOUT=${CMAKE_CURRENT_BINARY_DIR}/audio-parity/$<CONFIG>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tools/check/audio_parity.cmake")
    set_tests_properties(qilin_audio_parity PROPERTIES LABELS "rom;parity" TIMEOUT 600)
    foreach(scenario attract credited monkey selftest)
        add_test(NAME qilin_game_parity_${scenario}
            COMMAND "${CMAKE_COMMAND}"
                "-DNATIVE=$<TARGET_FILE:qilin_run>"
                "-DREFERENCE=$<TARGET_FILE:qilin_refrun>"
                "-DROM_DIR=${QILIN_ROM_DIR_ABSOLUTE}"
                "-DOUT=${CMAKE_CURRENT_BINARY_DIR}/game-parity/$<CONFIG>/${scenario}"
                "-DSCENARIO=${scenario}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tools/check/game_parity.cmake")
        set_tests_properties(qilin_game_parity_${scenario} PROPERTIES LABELS "rom;parity" TIMEOUT 600)
    endforeach()
endif()

# Input recording owns a stream exclusively; exercise playback after each writer closes.
add_executable(qilin_movie_ownership_test recomp/tests/movie_ownership_test.cpp)
target_link_libraries(qilin_movie_ownership_test PRIVATE qilin_input_movie qilin_warnings)
qilin_tool(qilin_movie_ownership_test)
add_test(NAME qilin_movie_ownership_test COMMAND qilin_movie_ownership_test)

# Capture option syntax is checked before opening files or creating Vulkan resources.
add_executable(qilin_capture_options_test recomp/tests/capture_options_test.cpp)
target_include_directories(qilin_capture_options_test PRIVATE tools/common recomp/runtime/gfx)
target_link_libraries(qilin_capture_options_test PRIVATE qilin_warnings)
qilin_tool(qilin_capture_options_test)
add_test(NAME qilin_capture_options_test COMMAND qilin_capture_options_test)

if(Python3_Interpreter_FOUND)
    add_test(NAME qilin_lifter_arguments_test COMMAND "${Python3_EXECUTABLE}"
             "${CMAKE_CURRENT_SOURCE_DIR}/tools/check/lifter_arguments_test.py"
             "$<TARGET_FILE:qilin_lifter_check>" "$<TARGET_FILE:qilin_sound_lifter_check>")
endif()

add_executable(qilin_png_safety_test recomp/tests/png_safety_test.cpp recomp/runtime/gfx/png.cpp)
target_link_libraries(qilin_png_safety_test PRIVATE qilin_persistence)
target_include_directories(qilin_png_safety_test PRIVATE recomp/runtime/gfx)
target_link_libraries(qilin_png_safety_test PRIVATE qilin_warnings Threads::Threads)
qilin_tool(qilin_png_safety_test)
add_test(NAME qilin_png_safety_test COMMAND qilin_png_safety_test "${CMAKE_CURRENT_BINARY_DIR}/png-safety-check-$<CONFIG>")
set_tests_properties(qilin_png_safety_test PROPERTIES TIMEOUT 60)

# Exercise FrameCapture itself; intercept device creation so bad options need no GPU.
add_executable(qilin_capture_integration_test recomp/tests/capture_integration_test.cpp)
target_include_directories(qilin_capture_integration_test PRIVATE tools/common)
target_link_libraries(qilin_capture_integration_test PRIVATE qilin_video qilin_gfx qilin_warnings)
qilin_tool(qilin_capture_integration_test)
add_test(NAME qilin_capture_integration_test COMMAND qilin_capture_integration_test)

if(Python3_Interpreter_FOUND)
    set(QILIN_QUANTUM_CHECK_TOOLS "$<TARGET_FILE:qilin_refrun>")
    foreach(tool IN ITEMS qilin_handoff qilin_run)
        if(TARGET ${tool})
            list(APPEND QILIN_QUANTUM_CHECK_TOOLS "$<TARGET_FILE:${tool}>")
        endif()
    endforeach()
    add_test(NAME qilin_quantum_arguments_test COMMAND "${Python3_EXECUTABLE}"
             "${CMAKE_CURRENT_SOURCE_DIR}/tools/check/quantum_arguments_test.py" ${QILIN_QUANTUM_CHECK_TOOLS})
endif()

# These tools decode the native Windows command line before handling UTF-8 paths.
if(WIN32)
    foreach(tool IN ITEMS qilin_refrun qilin_run qilin_handoff qilin_difftest qilin_sound_difftest)
        if(TARGET ${tool})
            target_link_libraries(${tool} PRIVATE shell32)
        endif()
    endforeach()
endif()

add_executable(qilin_tool_files_test recomp/tests/tool_files_test.cpp)
target_include_directories(qilin_tool_files_test PRIVATE tools/common)
target_link_libraries(qilin_tool_files_test PRIVATE qilin_runtime qilin_persistence qilin_warnings)
qilin_tool(qilin_tool_files_test)
add_test(NAME qilin_tool_files_test COMMAND qilin_tool_files_test "${CMAKE_CURRENT_BINARY_DIR}/tool-files-check-$<CONFIG>")

# The threads a picture waits for, ahead of the rest (host/include/qilin/host/thread_priority.hpp).
add_executable(qilin_thread_priority_test host/tests/thread_priority_test.cpp host/src/thread_priority.cpp)
target_include_directories(qilin_thread_priority_test PRIVATE host/include)
target_link_libraries(qilin_thread_priority_test PRIVATE qilin_warnings Threads::Threads ${CMAKE_DL_LIBS})
add_test(NAME qilin_thread_priority_test COMMAND qilin_thread_priority_test)
add_test(NAME qilin_thread_priority_off_test COMMAND qilin_thread_priority_test off)
set_tests_properties(qilin_thread_priority_off_test PROPERTIES ENVIRONMENT "QILIN_PRIORITY=normal")
