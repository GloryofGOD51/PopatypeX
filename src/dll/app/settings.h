// The menu settings file: PopatypeX1_settings.cfg next to the DLL.
//   track_on_map 1 / arrows 0 / panel 1 / menu_x -1 / menu_y -1 / tg <n> <0|1>
// (the format itself lives in Menu::formatSettings / Menu::parseSettings)
#pragma once
#include <windows.h>

#include <cstddef>

class Menu;

namespace settings {

// "<dll dir>\\PopatypeX1_settings.cfg" into out; empty string when it does not fit.
void buildPath(HMODULE module, wchar_t* out, size_t cap);

// Loads the file into the menu (first run: the defaults stay). Logs what was read.
void load(Menu& menu, const wchar_t* path);
// Writes the file (CREATE_ALWAYS).
void save(const Menu& menu, const wchar_t* path);

}  // namespace settings
