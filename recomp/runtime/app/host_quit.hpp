#pragma once
// The computer asking the game to end other than at the window's close
// button: Ctrl+C, Ctrl+Break, the console closed or the session ending on
// Windows, SIGHUP (the terminal closed) elsewhere; SDL makes SIGINT and
// SIGTERM its own quit event. They ended the process on the spot, without the
// high scores, the settings or the end of a recording being written.
namespace qilin::app {
void watch_host_quit();                   // once, at the start; nothing on phones
[[nodiscard]] bool host_quit_asked();     // since the start: the main loop ends the game as at the window's close
}  // namespace qilin::app
