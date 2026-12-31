// Ввод для оверлея: чтение клавиш и мыши (описание — в input.h).
//
// Как это работает: игра рисует кадр и вызывает SwapBuffers; наш хук (app/hooks.cpp)
// вызывается прямо перед этим и первым делом спрашивает у Windows состояние клавиш и
// курсора. Ничего не «проглатывается»: игра получает те же нажатия, что и без оверлея.
#include "app/input.h"

#include "core/log.h"
#include "ui/menu.h"

namespace {

// Детектор «фронта» для одной клавиши: знает, держали ли её в прошлом кадре, и
// возвращает true только в момент нажатия.
struct KeyEdge {
    int vk;                 // виртуальный код клавиши (VK_...)
    bool prevDown = false;  // была ли клавиша нажата в прошлом кадре
    // Возвращает true в момент нажатия (была отпущена -> стала нажата).
    bool pressed() {
        const bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
        const bool edge = down && !prevDown;
        prevDown = down;
        return edge;
    }
};

KeyEdge g_insert{VK_INSERT};  // Insert — открыть/закрыть меню
KeyEdge g_f9{VK_F9};          // F9 — отчёт по дереву интерфейса игры в лог
KeyEdge g_lmb{VK_LBUTTON};    // левая кнопка мыши

}  // namespace

// Клавиши, которые могут попасть в поле поиска: Backspace, пробел, цифры, латинские
// буквы и блоки знаков (0xBA..0xC0 и 0xDB..0xDE — точка, запятая, дефис, скобки и т.п.).
bool isSearchKey(int vk) {
    return vk == VK_BACK || vk == VK_SPACE || (vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z') ||
           (vk >= 0xBA && vk <= 0xC0) || (vk >= 0xDB && vk <= 0xDE);
}

// Ввести одну клавишу в поиск. VK_BACK стирает последний символ; остальные проходят
// через ToUnicodeEx, так что текст следует активной раскладке (русская тоже работает).
static void typeSearchKey(int vk, Menu& menu) {
    if (vk == VK_BACK) {
        menu.backspaceSearch();
        return;
    }
    // Снимок состояния всех клавиш (для ToUnicodeEx: чтобы учесть Shift и т.п.).
    BYTE kbd[256];
    for (int i = 0; i < 256; ++i) kbd[i] = (GetAsyncKeyState(i) & 0x8000) ? 0x80 : 0x00;
    wchar_t wch[4] = {};
    // Раскладка берётся у потока окна на переднем плане — как это делала бы игра.
    const HWND fg = GetForegroundWindow();
    const DWORD tid = (fg != nullptr) ? GetWindowThreadProcessId(fg, nullptr) : GetCurrentThreadId();
    const int n = ToUnicodeEx(vk, 0, kbd, wch, 4, 0, GetKeyboardLayout(tid));
    if (n != 1 || wch[0] < 0x20) return;  // не печатный символ — пропускаем
    // Кодируем символ в UTF-8 (1..3 байта), потому что буфер поиска хранит UTF-8.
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

// Автоповтор для поиска: удерживаемая клавиша срабатывает один раз, а затем — после
// начальной задержки — повторяется с постоянным темпом, как в любом текстовом поле.
// (Раньше вводился только «фронт» нажатия, и чтобы стереть длинное слово, приходилось
// нажимать Backspace по одному разу на каждый символ.)
constexpr unsigned long long kRepeatDelayMs = 450;  // пауза перед началом повтора, мс
constexpr unsigned long long kRepeatRateMs = 45;    // интервал между повторами, мс

// Состояние автоповтора одной клавиши.
struct KeyRepeat {
    bool down = false;                     // клавиша была нажата в прошлом кадре
    unsigned long long pressedAt = 0;      // когда нажали
    unsigned long long lastRepeat = 0;     // когда последний раз сработал повтор
};
KeyRepeat g_searchKeys[256] = {};

// Вызывается каждый кадр, пока открыта вкладка «Предметы» и окно игры в фокусе.
void typeMenuSearch(Menu& menu) {
    const unsigned long long now = GetTickCount64();
    for (int vk = 0x08; vk < 256; ++vk) {
        if (!isSearchKey(vk)) continue;  // клавиша не для поиска — не трогаем
        KeyRepeat& k = g_searchKeys[vk];
        const bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
        if (down && !k.down) {  // нажали
            k.down = true;
            k.pressedAt = now;
            k.lastRepeat = now;
            typeSearchKey(vk, menu);
        } else if (down) {      // держат
            if (now - k.pressedAt >= kRepeatDelayMs && now - k.lastRepeat >= kRepeatRateMs) {
                k.lastRepeat = now;
                typeSearchKey(vk, menu);
            }
        } else {
            k.down = false;     // отпустили
        }
    }
}

// Снимок ввода за кадр: фокус окна, нажатия Insert / F9 / ЛКМ, размер клиентской области
// и курсор.
InputState pollInput(HDC hdc) {
    InputState in;
    in.window = WindowFromDC(hdc);  // окно, в котором игра рисует этот кадр
    in.gameFocused = in.window != nullptr && in.window == GetForegroundWindow();

    // Insert открывает/закрывает меню, но только пока окно игры на переднем плане
    // (чтобы клавиша не «съедалась», пока пользователь печатает в другом приложении).
    in.insertPressed = g_insert.pressed() && in.gameFocused;
    in.f9Pressed = g_f9.pressed() && in.gameFocused;

    // Левая кнопка: уровень (держится) и фронт (только что нажата).
    in.lmbDown = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    in.lmbPressed = in.lmbDown && !g_lmb.prevDown;
    g_lmb.prevDown = in.lmbDown;

    // Курсор читается в пикселях КЛИЕНТСКОЙ области окна, и оверлей рисует ровно по ней
    // же (сам устанавливает GL viewport), поэтому клики и наведение не нужно пересчитывать.
    in.hasGlContext = wglGetCurrentContext() != nullptr;  // SwapBuffers не для GL-контекста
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
