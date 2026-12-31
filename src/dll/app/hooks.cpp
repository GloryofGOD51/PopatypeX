// Реализация хуков кадров (описание — в hooks.h). Используется библиотека MinHook
// (third_party/minhook): она переписывает начало функций SwapBuffers так, что вызов
// сначала попадает к нам (hookSwapBuffers), а оттуда — в оригинал.
#include "app/hooks.h"

#include "MinHook.h"

#include "core/log.h"

namespace hooks {

namespace {

BeforeSwap g_beforeSwap = nullptr;    // что вызывать перед кадром (App::frame)
volatile LONG g_inSwap = 0;           // защита от вложенных вызовов SwapBuffers / wglSwapBuffers
bool g_installed = false;             // хуки установлены

// Тип функций, которые мы подменяем, и указатели на ОРИГИНАЛЬНЫЕ функции
// (MinHook заполняет их при создании хука — через них мы вызываем настоящие SwapBuffers).
typedef BOOL(WINAPI* PfnSwapBuffers)(HDC);
PfnSwapBuffers g_origSwapBuffers = nullptr;
PfnSwapBuffers g_origWglSwapBuffers = nullptr;

// Подмена gdi32!SwapBuffers. Если мы уже внутри другого хука (вложенный вызов),
// просто отдаём кадр оригиналу — второй раз рисовать не нужно.
BOOL WINAPI hookSwapBuffers(HDC hdc) {
    if (InterlockedCompareExchange(&g_inSwap, 1, 0) != 0) return g_origSwapBuffers(hdc);
    if (g_beforeSwap != nullptr) g_beforeSwap(hdc);   // здесь рисуется оверлей
    const BOOL result = g_origSwapBuffers(hdc);       // показать кадр как обычно
    InterlockedExchange(&g_inSwap, 0);
    return result;
}

// Подмена opengl32!wglSwapBuffers — то же самое для второго пути.
BOOL WINAPI hookWglSwapBuffers(HDC hdc) {
    if (InterlockedCompareExchange(&g_inSwap, 1, 0) != 0) return g_origWglSwapBuffers(hdc);
    if (g_beforeSwap != nullptr) g_beforeSwap(hdc);
    const BOOL result = g_origWglSwapBuffers(hdc);
    InterlockedExchange(&g_inSwap, 0);
    return result;
}

}  // namespace

// Установить хуки. Вызывается один раз при запуске (App::start).
bool installSwapHooks(BeforeSwap beforeSwap) {
    g_beforeSwap = beforeSwap;
    MH_STATUS st = MH_Initialize();
    if (st != MH_OK && st != MH_ERROR_ALREADY_INITIALIZED) {
        pzlog::printf("ERROR: MH_Initialize failed: %s", MH_StatusToString(st));
        return false;
    }
    // MH_CreateHookApi находит функцию в системной DLL, ставит туда переход на нашу
    // функцию и сохраняет адрес оригинала в последний аргумент.
    st = MH_CreateHookApi(L"gdi32", "SwapBuffers", reinterpret_cast<LPVOID>(hookSwapBuffers),
                          reinterpret_cast<LPVOID*>(&g_origSwapBuffers));
    pzlog::printf("hook gdi32!SwapBuffers: %s", MH_StatusToString(st));
    st = MH_CreateHookApi(L"opengl32", "wglSwapBuffers", reinterpret_cast<LPVOID>(hookWglSwapBuffers),
                          reinterpret_cast<LPVOID*>(&g_origWglSwapBuffers));
    pzlog::printf("hook opengl32!wglSwapBuffers: %s", MH_StatusToString(st));
    st = MH_EnableHook(MH_ALL_HOOKS);  // включить все созданные хуки
    pzlog::printf("enable hooks: %s", MH_StatusToString(st));
    g_installed = (g_origSwapBuffers != nullptr || g_origWglSwapBuffers != nullptr);
    return g_installed;
}

// Снять хуки (кнопка «Выгрузить DLL»). Работает в три шага — порядок важен, иначе
// игра может упасть, когда хук исчезнет в тот момент, пока какой-то поток в нём находится.
bool uninstallSwapHooks() {
    if (!g_installed) return true;
    // Шаг 1. Выключить: каждый НОВЫЙ вызов SwapBuffers снова идёт сразу в оригинал.
    const MH_STATUS st = MH_DisableHook(MH_ALL_HOOKS);
    pzlog::printf("disable hooks: %s", MH_StatusToString(st));
    // Шаг 2. Дождаться кадра, который прямо сейчас находится внутри нашей обёртки
    // (g_inSwap установлен с первой до последней инструкции обёртки; когда он читается
    // как 0, ни один поток не выполняет наш код — кроме потока, который только что вошёл
    // и ещё не успел сделать запись в g_inSwap; это перекрывается паузой Sleep ниже).
    for (int i = 0; i < 10000 && g_inSwap != 0; ++i) Sleep(1);  // не дольше 10 секунд
    Sleep(100);
    // Шаг 3. Теперь «трамплины» (переходники на оригинальные функции) можно освобождать.
    const MH_STATUS st2 = MH_Uninitialize();
    pzlog::printf("uninstall hooks: %s", MH_StatusToString(st2));
    g_installed = false;
    g_origSwapBuffers = nullptr;
    g_origWglSwapBuffers = nullptr;
    g_beforeSwap = nullptr;
    return true;
}

}  // namespace hooks
