// Реализация журнала (описание — в log.h). Две версии: для Windows (файл) и для
// остальных платформ (stderr, нужно только тестам).
#include "log.h"

#include <cstdarg>
#include <cstdio>
#include <ctime>

#if defined(_WIN32)
#include <windows.h>

namespace pzlog {

static CRITICAL_SECTION g_cs;              // защита от одновременной записи из разных потоков
static bool g_csReady = false;             // критическая секция создана (вызван init)
static HANDLE g_file = INVALID_HANDLE_VALUE;  // открытый файл журнала

// Создаётся в DllMain (при загрузке DLL).
void init() {
    InitializeCriticalSection(&g_cs);
    g_csReady = true;
}

// Открывает файл «<имя DLL>.log» рядом с DLL, в режиме добавления записей.
void open(void* module) {
    wchar_t path[MAX_PATH];
    const DWORD n = GetModuleFileNameW(static_cast<HMODULE>(module), path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return;

    // Заменяем расширение «.dll» на «.log».
    wchar_t* dot = wcsrchr(path, L'.');
    wchar_t* slash = wcsrchr(path, L'\\');
    if (dot && (slash == nullptr || dot > slash)) *dot = L'\0';  // точка именно в имени файла, а не в пути
    if (wcslen(path) + 5 >= MAX_PATH) return;
    wcscat(path, L".log");

    const HANDLE f = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                 OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f != INVALID_HANDLE_VALUE) {
        EnterCriticalSection(&g_cs);
        if (g_file != INVALID_HANDLE_VALUE) CloseHandle(g_file);  // был открыт старый — заменяем
        g_file = f;
        LeaveCriticalSection(&g_cs);
    }
}

void close() {
    if (!g_csReady) return;
    EnterCriticalSection(&g_cs);
    if (g_file != INVALID_HANDLE_VALUE) {
        CloseHandle(g_file);
        g_file = INVALID_HANDLE_VALUE;
    }
    LeaveCriticalSection(&g_cs);
}

// Запись: «[ЧЧ:ММ:СС.мсс] <сообщение>» и перевод строки. Строка ограничена 1024 байтами.
void printf(const char* fmt, ...) {
    if (!g_csReady) return;

    char buf[1024];
    SYSTEMTIME st;
    GetLocalTime(&st);
    const int prefix = snprintf(buf, sizeof(buf), "[%02u:%02u:%02u.%03u] ", st.wHour, st.wMinute, st.wSecond,
                                st.wMilliseconds);
    if (prefix < 0 || prefix >= (int)sizeof(buf)) return;

    va_list ap;
    va_start(ap, fmt);
    int body = vsnprintf(buf + prefix, sizeof(buf) - (size_t)prefix, fmt, ap);
    va_end(ap);
    if (body < 0) body = 0;
    if (body >= (int)sizeof(buf) - prefix) body = (int)sizeof(buf) - prefix - 2;

    size_t len = (size_t)(prefix + body);
    buf[len++] = '\n';
    buf[len] = '\0';

    EnterCriticalSection(&g_cs);
    if (g_file != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        WriteFile(g_file, buf, (DWORD)len, &written, nullptr);
        FlushFileBuffers(g_file);  // сразу на диск: журнал полезен и после падения игры
    }
    LeaveCriticalSection(&g_cs);
}

}  // namespace pzlog

#else  // !_WIN32: тесты пишут в stderr

namespace pzlog {

void init() {}
void open(void*) {}
void close() {}

void printf(const char* fmt, ...) {
    char buf[1024];
    const time_t now = time(nullptr);
    struct tm tmv = {};
    localtime_r(&now, &tmv);
    const int prefix = snprintf(buf, sizeof(buf), "[%02d:%02d:%02d] ", tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
    if (prefix < 0 || prefix >= (int)sizeof(buf)) return;

    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf + prefix, sizeof(buf) - (size_t)prefix, fmt, ap);
    va_end(ap);

    fputs(buf, stderr);
    fputc('\n', stderr);
}

}  // namespace pzlog

#endif
