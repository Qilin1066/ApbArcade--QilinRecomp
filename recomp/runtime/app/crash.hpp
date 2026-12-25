// A crash in native code, or an exception nobody caught, leaves a line on
// stderr (the launcher's run.log) saying what it was and where, before the
// system ends the program as it would have. Toy Commander's, whose Windows
// half is Metropolis Street Racer's.
//
// The game's own log (the desktops): apb.log in the data folder for this run
// and apb.old.log for the run before, so that starting APB again after a
// crash keeps what the crash said, and a game started without the launcher
// leaves one too. log() writes a line to it as well as to stderr, and so do
// the crash lines (from Toy Commander's, after Punch-Out's and Ridge Racer
// 7's). The iPad keeps its log.txt (ios.cpp), where stderr goes there.
//
// Which build wrote it: the log's first line, and the line before every
// crash or stop report, is build_line(), in the form every Qilin recomp's
// log starts with: "APB QilinRecomp 0.26.6 (Windows x86-64)".
#pragma once

#include <cstdio>
#include <filesystem>
#include <string>

namespace qilin::app {
// Once, at the start of main: Windows' unhandled-exception filter and the C library's abort,
// invalid-argument and pure-call handlers; elsewhere handlers for SIGSEGV, SIGBUS, SIGILL, SIGFPE,
// SIGABRT and SIGTRAP; std::terminate's; and `new`'s, which asks again for up to two seconds for
// memory the system refuses. One report at a time: a second thread that fails waits for the first.
// On Windows a message box shows the reason too when nobody would see stderr (a double-click).
void report_crashes();
// The same for another thread (the audio worker): its std::terminate handler, and the
// room its crash handler needs after a stack overflow. Once on that thread.
void report_crashes_on_this_thread();

// "APB QilinRecomp <version> (<OS> <arch>)": the CMake project's VERSION,
// compiled into this library (the player kit's too), and the platform.
const char* build_line();

// Opens <folder>/apb.log, unbuffered and until the process ends (a crash
// loses none of it), build_line() its first line; the one there before
// becomes apb.old.log. False, with a line on stderr, if it can't be
// written: the log is then stderr alone.
bool open_log(const std::filesystem::path& folder);
// The line the run before ended with in its log, where that was a crash ("exception C0000005 (...");
// "" otherwise. From open_log on.
const std::string& last_crash();
// The log file, or null (not opened; the iPad).
std::FILE* log_file();
// A line, its newline added, to stderr and the log file.
#if defined(__GNUC__) || defined(__clang__)
__attribute__((format(printf, 1, 2)))
#endif
void log(const char* format, ...);
} // namespace qilin::app
