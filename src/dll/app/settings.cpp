// Чтение и запись файла настроек (описание — в settings.h).
#include "app/settings.h"

#include <cstdio>
#include <cstring>

#include "core/log.h"
#include "ui/menu.h"

namespace settings {

// Путь к файлу настроек: берём полный путь к нашей DLL, отрезаем имя файла и
// подставляем «PopatypeX1_settings.cfg».
void buildPath(HMODULE module, wchar_t* out, size_t cap) {
    if (out == nullptr || cap == 0) return;
    out[0] = L'\0';
    wchar_t dllPath[MAX_PATH];
    const DWORD n = GetModuleFileNameW(module, dllPath, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return;         // не удалось узнать путь
    wchar_t* slash = wcsrchr(dllPath, L'\\');    // последний разделитель папок
    if (slash == nullptr) return;
    slash[1] = L'\0';                            // оставляем только папку
    if (wcslen(dllPath) + 24 >= cap) return;     // не поместится в буфер
    wcscat(dllPath, L"PopatypeX1_settings.cfg");
    wcscpy(out, dllPath);
}

// Загрузка: читаем весь файл как текст и отдаём его Menu::parseSettings.
void load(Menu& menu, const wchar_t* path) {
    if (path == nullptr || path[0] == L'\0') return;
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                          FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;  // файла нет — первый запуск, остаются настройки по умолчанию
    char text[Menu::kSettingsMax] = {};
    DWORD read = 0;
    const BOOL ok = ReadFile(f, text, sizeof(text) - 1, &read, nullptr);
    CloseHandle(f);
    if (!ok || read == 0) return;
    text[read] = '\0';
    Menu::parseSettings(text, menu);
    pzlog::printf("settings: track_on_map=%d arrows=%d panel=%d fullbright=%d menu=(%.0f,%.0f)",
                  menu.trackOnMap() ? 1 : 0, menu.arrows() ? 1 : 0, menu.panel() ? 1 : 0,
                  menu.isOn(MenuAction::ToggleFullBright) ? 1 : 0, menu.posX, menu.posY);
}

// Сохранение: Menu::formatSettings составляет текст, здесь он записывается в файл.
void save(const Menu& menu, const wchar_t* path) {
    if (path == nullptr || path[0] == L'\0') return;
    char text[Menu::kSettingsMax];
    Menu::formatSettings(menu, text, sizeof(text));
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    WriteFile(f, text, static_cast<DWORD>(strlen(text)), &written, nullptr);
    CloseHandle(f);
}

}  // namespace settings
