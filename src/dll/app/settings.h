// Файл настроек меню: PopatypeX1_settings.cfg рядом с DLL.
//   track_on_map 1 / arrows 0 / panel 1 / stale 1 / menu_x -1 / menu_y -1 / tg <n> <0|1>
// (сам формат текста описан в Menu::formatSettings / Menu::parseSettings — ui/menu.h;
// здесь только чтение и запись файла средствами Windows).
#pragma once
#include <windows.h>

#include <cstddef>

class Menu;

namespace settings {

// Составляет путь «<папка DLL>\PopatypeX1_settings.cfg» в out (широкие символы).
// Если путь не помещается в буфер — out остаётся пустой строкой.
void buildPath(HMODULE module, wchar_t* out, size_t cap);

// Читает файл в меню. Если файла нет (первый запуск) — остаются значения по умолчанию.
// Пишет в лог, что прочитано.
void load(Menu& menu, const wchar_t* path);
// Записывает файл (поверх существующего).
void save(const Menu& menu, const wchar_t* path);

}  // namespace settings
