// Реализация хуков кадров (описание — в hooks.h). Используется библиотека MinHook
// (third_party/minhook): она переписывает начало функций SwapBuffers так, что вызов
// сначала попадает к нам (hookSwapBuffers), а оттуда — в оригинал.
#include "app/hooks.h"

#include "MinHook.h"

#include "core/log.h"

namespace hooks {

namespace {

BeforeSwap g_beforeSwap = nullptr;    // что вызывать перед кадром (App::frame)
volatile LONG g_inSwap = 0;           // признак «поток отрисовки сейчас внутри нашего хука»
bool g_installed = false;             // хук установлен

// Тип функции, которую мы подменяем, и указатель на ОРИГИНАЛЬНУЮ функцию
// (MinHook заполняет его при создании хука — через него мы вызываем настоящую SwapBuffers).
typedef BOOL(WINAPI* PfnSwapBuffers)(HDC);
PfnSwapBuffers g_origSwapBuffers = nullptr;

// Подмена gdi32!SwapBuffers. Если мы уже внутри нашего хука (вложенный вызов с другого
// потока), просто отдаём кадр оригиналу — второй раз рисовать не нужно.
BOOL WINAPI hookSwapBuffers(HDC hdc) {
    if (InterlockedCompareExchange(&g_inSwap, 1, 0) != 0) return g_origSwapBuffers(hdc);
    if (g_beforeSwap != nullptr) g_beforeSwap(hdc);   // здесь рисуется оверлей
    const BOOL result = g_origSwapBuffers(hdc);       // показать кадр как обычно
    InterlockedExchange(&g_inSwap, 0);
    return result;
}

// Подмена opengl32!wglSwapBuffers (путь LWJGL 2 / Build 41) убрана в версии 4.4: проект
// поддерживает только Build 42, где кадр показывается через gdi32!SwapBuffers.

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
    st = MH_EnableHook(MH_ALL_HOOKS);  // включить созданный хук
    pzlog::printf("enable hooks: %s", MH_StatusToString(st));
    g_installed = (g_origSwapBuffers != nullptr);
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
    g_beforeSwap = nullptr;
    return true;
}

}  // namespace hooks
