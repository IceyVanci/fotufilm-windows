#ifndef RUNNER_DIAG_H_
#define RUNNER_DIAG_H_

// The diagnostics build's log file. With FOTUFILM_DIAGNOSTICS 1 (stamped into diag_build.h by
// build.ps1) the process copies everything it prints into
// %LOCALAPPDATA%\Fotufilm\logs\fotufilm-<date>.log and writes a header naming the build, the
// machine and the switches in force. A release build compiles all of this to nothing.
#include "diag_build.h"

namespace diag {

// Begins the log, once per process. No-op when this build has no diagnostics, or when
// FOTUFILM_DIAG=0 is set for the run.
void Start();

// Flushes and closes it. Safe to call more than once.
void Shutdown();

// One line of the log, if it is open.
void Note(const char* text);
void NoteWide(const wchar_t* text);

// Whether the log is open (so a caller can skip building its line).
bool Enabled();

}  // namespace diag

#endif  // RUNNER_DIAG_H_
