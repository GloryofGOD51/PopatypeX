// PopatypeX1 DLL: entry point.
//
// How it works
//   1. The injector calls LoadLibrary("PopatypeX1_x64.dll") inside the game process.
//   2. DllMain only starts a worker thread (nothing heavy under the loader lock).
//   3. The worker thread (App::start) connects to the game's JVM, rasterizes the font,
//      loads the settings and installs the frame hooks (app/hooks.cpp).
//   4. Right before every frame is presented, App::frame reads the game data through
//      JNI and draws the overlay.
#include <windows.h>

#include "app/app.h"
#include "core/log.h"

namespace {
HMODULE g_module = nullptr;

DWORD WINAPI initThread(LPVOID) {
    App::instance().start(g_module);
    return 0;
}
}  // namespace

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID /*reserved*/) {
    switch (reason) {
        case DLL_PROCESS_ATTACH:
            g_module = hModule;
            pzlog::init();  // a critical section only: legal under the loader lock
            if (HANDLE t = CreateThread(nullptr, 0, initThread, nullptr, 0, nullptr)) CloseHandle(t);
            break;
        case DLL_PROCESS_DETACH:
            // Hooks stay installed on purpose: removing them while a thread is inside
            // our code could crash the game. The process is exiting anyway.
            pzlog::close();
            break;
        default:
            break;
    }
    return TRUE;
}
