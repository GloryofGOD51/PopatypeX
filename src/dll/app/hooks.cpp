#include "app/hooks.h"

#include "MinHook.h"

#include "core/log.h"

namespace hooks {

namespace {

BeforeSwap g_beforeSwap = nullptr;
volatile LONG g_inSwap = 0;  // guards against nested SwapBuffers / wglSwapBuffers calls
bool g_installed = false;

typedef BOOL(WINAPI* PfnSwapBuffers)(HDC);
PfnSwapBuffers g_origSwapBuffers = nullptr;
PfnSwapBuffers g_origWglSwapBuffers = nullptr;

BOOL WINAPI hookSwapBuffers(HDC hdc) {
    if (InterlockedCompareExchange(&g_inSwap, 1, 0) != 0) return g_origSwapBuffers(hdc);
    if (g_beforeSwap != nullptr) g_beforeSwap(hdc);
    const BOOL result = g_origSwapBuffers(hdc);
    InterlockedExchange(&g_inSwap, 0);
    return result;
}

BOOL WINAPI hookWglSwapBuffers(HDC hdc) {
    if (InterlockedCompareExchange(&g_inSwap, 1, 0) != 0) return g_origWglSwapBuffers(hdc);
    if (g_beforeSwap != nullptr) g_beforeSwap(hdc);
    const BOOL result = g_origWglSwapBuffers(hdc);
    InterlockedExchange(&g_inSwap, 0);
    return result;
}

}  // namespace

bool installSwapHooks(BeforeSwap beforeSwap) {
    g_beforeSwap = beforeSwap;
    MH_STATUS st = MH_Initialize();
    if (st != MH_OK && st != MH_ERROR_ALREADY_INITIALIZED) {
        pzlog::printf("ERROR: MH_Initialize failed: %s", MH_StatusToString(st));
        return false;
    }
    st = MH_CreateHookApi(L"gdi32", "SwapBuffers", reinterpret_cast<LPVOID>(hookSwapBuffers),
                          reinterpret_cast<LPVOID*>(&g_origSwapBuffers));
    pzlog::printf("hook gdi32!SwapBuffers: %s", MH_StatusToString(st));
    st = MH_CreateHookApi(L"opengl32", "wglSwapBuffers", reinterpret_cast<LPVOID>(hookWglSwapBuffers),
                          reinterpret_cast<LPVOID*>(&g_origWglSwapBuffers));
    pzlog::printf("hook opengl32!wglSwapBuffers: %s", MH_StatusToString(st));
    st = MH_EnableHook(MH_ALL_HOOKS);
    pzlog::printf("enable hooks: %s", MH_StatusToString(st));
    g_installed = (g_origSwapBuffers != nullptr || g_origWglSwapBuffers != nullptr);
    return g_installed;
}

}  // namespace hooks
