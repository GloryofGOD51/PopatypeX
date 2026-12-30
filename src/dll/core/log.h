// Thread-safe diagnostic log of the DLL.
//
// Windows (the real DLL): the messages go to a file next to the DLL
// (PopatypeX1_x64.dll -> PopatypeX1_x64.log). Other platforms (the Linux test
// harness): the same messages go to stderr, so every module can log through one
// API without a per-file "#ifdef _WIN32" macro.
//
// The header deliberately does not include <windows.h>: the module handle is
// passed as void*.
#pragma once

namespace pzlog {

// Windows: initializes the critical section (legal while holding the loader
// lock, so it may be called from DllMain). Other platforms: no-op.
void init();

// Windows: opens (appends) the log file next to the module. Call from a worker
// thread, not from DllMain. `module` is the DLL's HMODULE.
void open(void* module);

void close();

// printf-style logging. Never throws, never blocks for long, silently discards
// messages when no file could be opened.
void printf(const char* fmt, ...);

}  // namespace pzlog
