// The frame hook: MinHook inline hooks on the two functions the game can present a
// frame with, calling the overlay right before every frame:
//     gdi32.dll!SwapBuffers        <- GLFW / LWJGL 3 (Build 42)
//     opengl32.dll!wglSwapBuffers  <- LWJGL 2 (Build 41)
// Some drivers route wglSwapBuffers through gdi32!SwapBuffers: a nesting guard makes
// sure the overlay runs once per frame.
#pragma once
#include <windows.h>

namespace hooks {

// Runs on the game's render thread right before a frame is presented.
using BeforeSwap = void (*)(HDC hdc);

// Creates and enables both hooks. False when neither target could be hooked.
bool installSwapHooks(BeforeSwap beforeSwap);

// The eject button ("О проекте"): disables the hooks, WAITS until the render thread has
// left the wrapper code, then removes them for good (the overlay stops drawing). Safe
// to call from any thread; on return no thread is executing the hooks anymore.
bool uninstallSwapHooks();

}  // namespace hooks
