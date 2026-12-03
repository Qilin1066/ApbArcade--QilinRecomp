// A crash in native code, or an exception nobody caught, leaves a line on
// stderr (the launcher's run.log) saying what it was and where, before the
// system ends the program as it would have. Toy Commander's, whose Windows
// half is Metropolis Street Racer's.
#pragma once

namespace qilin::app {
// Once, at the start of main: Windows' unhandled-exception filter; elsewhere
// one-shot handlers for SIGSEGV, SIGBUS, SIGILL and SIGFPE; and std::terminate's.
void report_crashes();
} // namespace qilin::app
