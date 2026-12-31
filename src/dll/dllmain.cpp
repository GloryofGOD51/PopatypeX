// PopatypeX1 DLL: точка входа.
//
// Как всё работает, по шагам:
//   1. Инжектор (src/injector/injector.cpp) вызывает LoadLibrary("PopatypeX1_x64.dll")
//      внутри процесса игры — так наш код оказывается в игре.
//   2. DllMain лишь запускает рабочий поток: при загрузке DLL действует «блокировка
//      загрузчика», и делать в DllMain что-то тяжёлое нельзя.
//   3. Рабочий поток (App::start, app/app.cpp) подключается к виртуальной машине Java
//      игры, растрирует шрифт, загружает настройки и ставит хуки кадров (app/hooks.cpp).
//   4. Непосредственно перед показом каждого кадра App::frame читает данные игры через
//      JNI и рисует оверлей.
#include <windows.h>

#include "app/app.h"
#include "core/log.h"

namespace {
HMODULE g_module = nullptr;  // дескриптор нашей DLL (пригодится для пути к настройкам и выгрузке)

// Рабочий поток: вся настоящая инициализация происходит здесь, а не в DllMain.
DWORD WINAPI initThread(LPVOID) {
    App::instance().start(g_module);
    return 0;
}
}  // namespace

// Вызывается Windows при загрузке и выгрузке DLL.
BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID /*reserved*/) {
    switch (reason) {
        case DLL_PROCESS_ATTACH:  // DLL загрузили
            g_module = hModule;
            pzlog::init();  // создаётся только критическая секция: это допустимо под блокировкой загрузчика
            if (HANDLE t = CreateThread(nullptr, 0, initThread, nullptr, 0, nullptr)) CloseHandle(t);
            break;
        case DLL_PROCESS_DETACH:  // DLL выгружается (выход из игры или кнопка «деинжект»)
            // При выходе из игры хуки намеренно остаются: снимать их, когда какой-то поток
            // выполняет наш код, опасно. Процесс всё равно завершается. При деинжекте
            // кнопкой хуки снимаются заранее — см. hooks::uninstallSwapHooks (app/hooks.cpp).
            pzlog::close();
            break;
        default:
            break;
    }
    return TRUE;
}
