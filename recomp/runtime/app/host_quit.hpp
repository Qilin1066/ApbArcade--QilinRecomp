#pragma once
// The computer asking the game to end other than at the window's close
// button: Ctrl+C, Ctrl+Break, the console closed or the session ending
// (signing out, shutting down) on Windows, SIGHUP (the terminal closed)
// elsewhere; SDL makes SIGINT and SIGTERM its own quit event. They ended the
// process on the spot, without the high scores, the settings or the end of a
// recording being written.
#include <chrono>

namespace qilin::app {
void watch_host_quit();                   // once, at the start; nothing on phones
// Windows' session ending, by a window of its own, never shown, on a thread of its own: a program
// with windows is told of it by a message to them and not by the console's event, and SDL passes that
// message by. The system is held for up to `limit` (it gives 5 s) while the main loop saves. Once, after the
// game's window is made (SDL sets how the program's windows are scaled, which can't be done once one is
// there). Nothing elsewhere.
void watch_session_end(std::chrono::milliseconds limit = std::chrono::milliseconds(4800));
[[nodiscard]] bool host_quit_asked();     // since the start: the main loop ends the game as at the window's close
void host_quit_done();                    // everything is written: the system needn't wait any longer
[[nodiscard]] void* session_window();     // that window (an HWND), or null (for the test)
}  // namespace qilin::app
