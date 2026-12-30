#include "app/input.h"

#include "core/log.h"
#include "ui/menu.h"

namespace {

// Edge detector for one virtual key.
struct KeyEdge {
    int vk;
    bool prevDown = false;
    // Returns true on the press transition.
    bool pressed() {
        const bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
        const bool edge = down && !prevDown;
        prevDown = down;
        return edge;
    }
};

KeyEdge g_insert{VK_INSERT};
KeyEdge g_f9{VK_F9};
KeyEdge g_lmb{VK_LBUTTON};

}  // namespace

bool isSearchKey(int vk) {
    return vk == VK_BACK || vk == VK_SPACE || (vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z') ||
           (vk >= 0xBA && vk <= 0xC0) || (vk >= 0xDB && vk <= 0xDE);
}

// VK_BACK deletes the last character; every other key goes through ToUnicodeEx, so the
// typed text follows the active keyboard layout (Russian included).
static void typeSearchKey(int vk, Menu& menu) {
    if (vk == VK_BACK) {
        menu.backspaceSearch();
        return;
    }
    BYTE kbd[256];
    for (int i = 0; i < 256; ++i) kbd[i] = (GetAsyncKeyState(i) & 0x8000) ? 0x80 : 0x00;
    wchar_t wch[4] = {};
    const HWND fg = GetForegroundWindow();
    const DWORD tid = (fg != nullptr) ? GetWindowThreadProcessId(fg, nullptr) : GetCurrentThreadId();
    const int n = ToUnicodeEx(vk, 0, kbd, wch, 4, 0, GetKeyboardLayout(tid));
    if (n != 1 || wch[0] < 0x20) return;
    char utf8[5];
    int len = 0;
    const unsigned int c = static_cast<unsigned int>(wch[0]);
    if (c < 0x80) {
        utf8[len++] = static_cast<char>(c);
    } else if (c < 0x800) {
        utf8[len++] = static_cast<char>(0xC0 | (c >> 6));
        utf8[len++] = static_cast<char>(0x80 | (c & 0x3F));
    } else {
        utf8[len++] = static_cast<char>(0xE0 | (c >> 12));
        utf8[len++] = static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        utf8[len++] = static_cast<char>(0x80 | (c & 0x3F));
    }
    utf8[len] = '\0';
    menu.typeSearch(utf8);
}

// Key auto-repeat for the search: a held key types once, then - after an initial delay -
// repeats at a steady rate, like it does in any text field. (Before, only the press
// edge was typed, so deleting a long word meant pressing Backspace once per character.)
constexpr unsigned long long kRepeatDelayMs = 450;
constexpr unsigned long long kRepeatRateMs = 45;

struct KeyRepeat {
    bool down = false;
    unsigned long long pressedAt = 0;
    unsigned long long lastRepeat = 0;
};
KeyRepeat g_searchKeys[256] = {};

void typeMenuSearch(Menu& menu) {
    const unsigned long long now = GetTickCount64();
    for (int vk = 0x08; vk < 256; ++vk) {
        if (!isSearchKey(vk)) continue;
        KeyRepeat& k = g_searchKeys[vk];
        const bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
        if (down && !k.down) {  // the press
            k.down = true;
            k.pressedAt = now;
            k.lastRepeat = now;
            typeSearchKey(vk, menu);
        } else if (down) {      // held
            if (now - k.pressedAt >= kRepeatDelayMs && now - k.lastRepeat >= kRepeatRateMs) {
                k.lastRepeat = now;
                typeSearchKey(vk, menu);
            }
        } else {
            k.down = false;
        }
    }
}

InputState pollInput(HDC hdc) {
    InputState in;
    in.window = WindowFromDC(hdc);
    in.gameFocused = in.window != nullptr && in.window == GetForegroundWindow();

    // Insert opens/closes the menu, but only while the game window is in the foreground
    // (so the key is not "eaten" while the user types in another application).
    in.insertPressed = g_insert.pressed() && in.gameFocused;
    in.f9Pressed = g_f9.pressed() && in.gameFocused;

    in.lmbDown = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    in.lmbPressed = in.lmbDown && !g_lmb.prevDown;
    g_lmb.prevDown = in.lmbDown;

    // The cursor is read in WINDOW CLIENT pixels and the overlay draws over exactly
    // the same client area (it sets its own GL viewport), so clicks and hover need no
    // mapping.
    in.hasGlContext = wglGetCurrentContext() != nullptr;  // SwapBuffers on a non-GL DC
    if (in.gameFocused && in.window != nullptr && in.hasGlContext) {
        RECT rc;
        if (GetClientRect(in.window, &rc) && rc.right > 0 && rc.bottom > 0) {
            in.clientW = static_cast<int>(rc.right);
            in.clientH = static_cast<int>(rc.bottom);
            POINT pt;
            if (GetCursorPos(&pt) && ScreenToClient(in.window, &pt)) {
                in.mouseX = static_cast<float>(pt.x);
                in.mouseY = static_cast<float>(pt.y);
            }
        }
    }
    return in;
}
