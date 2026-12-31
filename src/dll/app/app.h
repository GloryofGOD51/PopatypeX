// Приложение: владеет всеми подсистемами и выполняется один раз за кадр в потоке
// отрисовки игры (сразу перед показом кадра).
//
//   frame():          ввод -> меню (клики, перетаскивание, набор текста) -> данные игры
//                     (игрок, другие игроки, карта, характеристики, читы) -> оверлей
//   applyMenuAction(): кнопка или чекбокс, которые нажал пользователь
//   CheatSync (game/cheatsync.h) сверяет чекбоксы UNSAFE с реальным состоянием игры
//
// Это ЕДИНСТВЕННОЕ место, где встречаются модули данных игры и оверлей; сами модули
// не зависят ни друг от друга, ни от Windows.
//
// ГДЕ ЧТО ИСКАТЬ, КОГДА ХОЧЕШЬ ЧТО-ТО ДОБАВИТЬ:
//   - новая кнопка/чекбокс -> menu.h (MenuAction), menu.cpp (таблица строк),
//     здесь в applyMenuAction() — обработка;
//   - новое обращение к игре -> свой класс в src/dll/game/ (по образцу stats.cpp,
//     perks.cpp и т.п.) и его вызов отсюда;
//   - новая линия на экране -> OverlayFrame (render/overlay.h) + отрисовка в
//     render/overlay*.cpp.
#pragma once
#include <windows.h>

#include <atomic>

#include "app/input.h"
#include "game/cheats.h"
#include "game/cheatsync.h"
#include "game/climate.h"
#include "game/itemcatalog.h"
#include "game/javabridge.h"
#include "game/mapbridge.h"
#include "game/perks.h"
#include "game/playerlist.h"
#include "game/stats.h"
#include "game/weapon.h"
#include "render/overlay.h"
#include "ui/menu.h"

class App {
public:
    // Единственный экземпляр приложения (создаётся статически).
    static App& instance() { return g_app; }

    // Запускается рабочим потоком из DllMain: файл журнала, JVM игры, шрифт,
    // настройки, хуки кадров.
    void start(HMODULE module);
    bool ready() const { return ready_.load(); }  // инициализация закончена, можно рисовать

    // Поток отрисовки игры, перед каждым кадром: обрабатывает ввод этого кадра и рисует.
    void frame(HDC hdc);

private:
    void toggleMenu();                        // Insert: открыть/закрыть меню
    void handleMenuInput(const InputState& in);  // клики, перетаскивание, набор в поиске
    void applyMenuAction(MenuAction action);  // выполнить действие нажатой строки меню
    void refreshItems();                      // заново отфильтровать список предметов
    void buildMenuCtx(OverlayStatus status);  // динамические строки меню (навыки, предметы)
    void frameImpl(const InputState& in);     // содержимое одного кадра
    void saveSettings();                      // записать файл настроек
    // Кнопка «Выгрузить DLL» («О проекте»). Нельзя выполнять в потоке отрисовки (он
    // прямо сейчас выполняет наш код), поэтому отдельный поток дожидается, пока поток
    // отрисовки выйдет из хука, снимает хуки и освобождает DLL.
    void startEject();
    static DWORD WINAPI ejectProc(LPVOID param);

    // Подсистемы (порядок = порядок конструирования; все без деструкторов).
    JavaBridge bridge_;          // подключение к Java-машине игры (JNI)
    PlayerList players_;         // другие игроки для стрелок
    MapBridge map_;              // ярлыки игроков на карте мира
    CharacterStatsReader stats_; // характеристики персонажа
    CheatSystem cheats_;         // читы UNSAFE
    CheatSync cheatSync_;        // сверка чекбоксов UNSAFE с игрой
    FullBright fullBright_;      // SAFE: освещение
    PerkSkills perks_;           // навыки
    HandItemActions weapon_;     // оружие
    ItemCatalog catalog_;        // список всех предметов игры
    Menu menu_;                  // состояние меню
    Overlay overlay_;            // отрисовка поверх игры

    // Состояние потока отрисовки.
    std::atomic<bool> ready_{false};  // ставится рабочим потоком, читается потоком отрисовки
    HMODULE module_ = nullptr;       // наша DLL: кнопка деинжекта освобождает её через этот дескриптор
    HANDLE ejectThread_ = nullptr;   // деинжект уже запущен (защита от двойного нажатия)
    bool dragging_ = false;          // окно меню сейчас перетаскивают
    float dragOffX_ = 0.0f, dragOffY_ = 0.0f;  // смещение курсора от угла окна при перетаскивании
    bool logMenuGeometry_ = false;   // записать геометрию меню в журнал при следующем открытии
    bool loggedGeometry_ = false;    // геометрия экрана уже записана один раз
    bool lightRestored_ = false;     // освещение из сохранённых настроек уже применено (один раз)
    CharacterStats statsBuf_;        // характеристики для вкладки «Игрок»
    MenuListCtx menuCtx_;            // динамические строки меню текущего кадра
    char perkNames_[64][64] = {};    // названия навыков для выпадающего списка
    const char* perkNamePtrs_[64] = {};  // указатели на них (так просит MenuListCtx)
    int perkCount_ = 0;              // сколько навыков загружено
    CatalogEntry itemWindow_[MenuListCtx::kItemsVisible] = {};     // видимое окно списка предметов
    const char* itemNamePtrs_[MenuListCtx::kItemsVisible] = {};    // указатели на их отображаемые имена
    int itemWindowCount_ = 0;        // сколько строк предметов реально есть в окне
    int itemTotal_ = 0;              // сколько всего совпадений прошло фильтр
    char lastItemQuery_[Menu::kSearchMax] = {1};  // запрос, по которому последний раз фильтровали
                                                 // (не совпал с текущим -> фильтр устарел)
    int lastItemScroll_ = -1;        // прокрутка, по которой последний раз фильтровали
    wchar_t cfgPath_[MAX_PATH] = {}; // путь к файлу настроек

    static App g_app;
};
