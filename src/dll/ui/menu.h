// Меню по клавише Insert: вкладки, строки (чекбоксы / кнопки / инфо-строки), состояние
// переключателей, перетаскиваемое окно, выпадающий список навыков, поиск предметов,
// сохранение настроек и всплывающая строка результата («flash»).
//
// Здесь ТОЛЬКО логика: ни Windows, ни OpenGL — поэтому этот файл компилируется и
// проверяется тестами на любой платформе (tests/java, tests/gl).
//
// ГЛАВНАЯ ИДЕЯ: таблицы строк в menu.cpp (kRowsPlayers и т.д.) — это и есть определение
// меню. По одним и тем же строкам идёт и отрисовка (render/overlay_widgets.cpp), и
// проверка кликов (Menu::hitTest), поэтому «картинка» и «зоны нажатия» не могут
// разойтись. Динамические строки (навыки, предметы) приходят через MenuListCtx, который
// на каждый кадр заполняет app/app.cpp.
//
// КАК ДОБАВИТЬ НОВУЮ КНОПКУ ИЛИ ЧЕКБОКС:
//   1. добавь значение в enum class MenuAction (чекбоксы — строго ДО kToggleCount,
//      кнопки — после него);
//   2. добавь строку MENU_ROW_CHECK / MENU_ROW_BUTTON в нужную таблицу в menu.cpp;
//   3. кнопка: добавь обработку в App::applyMenuAction (app/app.cpp);
//      чекбокс: читай состояние через menu_.isOn(...) там, где он должен действовать;
//   4. если чекбокс должен влиять на отрисовку — передай его значение в OverlayFrame
//      (render/overlay.h), как это сделано для frame.drawPanel.
#pragma once
#include <cstddef>
#include <cstdint>

// Всё, чем может «ответить» меню на клик: какая вкладка, какой переключатель, какая кнопка.
// Порядок значений важен: вкладки и подвкладки идут подряд, переключатели — подряд
// (они хранятся в Menu::toggles_ по индексу), кнопки — после kToggleCount.
enum class MenuAction {
    None = 0,
    // Вкладки (6 штук) и подвкладки (только у UNSAFE).
    TabPlayersMaps, TabPlayer, TabSafe, TabUnsafe, TabItems, TabAbout,
    SubCharacter, SubCheats, SubWeapon, SubSkills,
    // ---- ЧЕКБОКСЫ (идут подряд: состояние хранится в Menu::toggles_) ----------------------
    ToggleTrackMap,   // ярлыки игроков на карте мира (M)
    ToggleArrows,     // стрелки на других игроков во время игры
    TogglePanel,      // панель координат внизу экрана
    ToggleFullBright, // SAFE: полное освещение — климат игры + личный источник света (только отрисовка на клиенте)
    // UNSAFE: собственные отладочные флаги игры (Prototype 5, раздел «Player»)
    ToggleGod, ToggleNoclip, ToggleInvincible, ToggleInvisible, ToggleZombiesNoAttack, ToggleGhost,
    ToggleCarry, ToggleEndurance,
    // UNSAFE: Prototype 5 «Cheat options» и прочие флаги
    ToggleTimedActions, ToggleBuildCheat, ToggleFarmingCheat, ToggleHealthCheat, ToggleMechanicsCheat,
    ToggleMovablesCheat, ToggleReading, ToggleAdminTag, ToggleRangedEmpty, ToggleFemale,
    // «Устаревшие метки»: запомненные позиции игроков, вышедших из зоны видимости.
    // Намеренно стоит ПОСЛЕДНИМ: файл настроек хранит чекбоксы по номеру («tg <n>»), и
    // если вставить новый чекбокс в середину, у старых файлов включатся не те пункты.
    ToggleStale,
    kToggleCount,  // граница: всё, что выше — чекбоксы; новые чекбоксы добавлять ДО неё
    // ---- КНОПКИ (меню лишь сообщает о нажатии, выполняет их app/app.cpp) ------------------
    Heal = kToggleCount, Rest, Feed,                       // действия с персонажем
    RepairHand, RefillMag, MaxAmmo, NoRecoil, NoMelee,     // оружие (Prototype 5)
    PerksUp, PerksDown, PerksMax,                          // все навыки сразу (Prototype 5)
    SkillPick, SkillSelect, SkillScrollUp, SkillScrollDown,  // список навыков: открыть / выбрать / листать
    SkillMinus, SkillPlus,                                 // выбранный навык -1 / +1
    ItemPrev, ItemNext,                                    // листание списка предметов
    ItemGive, ItemGive10,                                  // выдать предмет из строки x1 / x10
    EjectDll,                                              // «О проекте»: выгрузить DLL из игры
};

// Информационные строки «только для чтения»: сам текст на каждый кадр составляет
// оверлей из живых данных игры (render/overlay_widgets.cpp, InfoId).
enum class InfoId {
    None = 0,
    PosXY, Cell,                 // вкладка «Игроки и карты»
    StatHealth, StatEndurance, StatHunger, StatThirst, StatPanic, StatFatigue, StatDrunkenness, StatTemp,
    StatWeight, StatInfection,  // вкладка «Игрок»
    WarnSafe, WarnUnsafe, WarnItems,  // заголовки-предупреждения разделов
    SearchLine,                        // «Предметы»: текущий поисковый запрос
    ItemCount,                   // «Предметы»: «найдено N из M»
    SkillCurrent,                // UNSAFE / Навыки: уровень выбранного навыка
    AboutTitle,                  // «О проекте»: название DLL + версия (из OverlayFrame)
    AboutText,                   // «О проекте»: строка-заглушка («text»)
};

// Тип строки меню: чекбокс (вкл/выкл), кнопка (нажать) или просто текстовая строка.
enum class RowKind { Check, Button, Info };

// Одна строка меню. Заполняется макросами MENU_ROW_CHECK / MENU_ROW_BUTTON / MENU_ROW_INFO.
struct MenuRow {
    RowKind kind;
    MenuAction action;  // для Check / Button: что делает эта строка
    InfoId info;        // для Info: какой текст показать
    const char* label;  // текст Check / Button (nullptr — текст динамический, его соберёт оверлей)
};

// Макросы для таблиц строк: MENU_ROW_CHECK(MenuAction::ToggleX, u8"Подпись") и т.п.
#define MENU_ROW_CHECK(act, text) {RowKind::Check, act, InfoId::None, text}
#define MENU_ROW_BUTTON(act, text) {RowKind::Button, act, InfoId::None, text}
#define MENU_ROW_INFO(id) {RowKind::Info, MenuAction::None, id, nullptr}

// Прямоугольник в пикселях экрана (клиентской области окна игры), ось Y направлена вниз.
struct MenuRect {
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
};

// Попадает ли точка (mx, my) в прямоугольник r.
inline bool menuRectHit(const MenuRect& r, float mx, float my) {
    return mx >= r.x && mx < r.x + r.w && my >= r.y && my < r.y + r.h;
}

// Масштаб элементов интерфейса оверлея (та же формула, что у нижней панели):
// 1.0 при высоте экрана 1080, ограничен диапазоном 0.8..2.5.
float menuUiScale(int screenH);

// Таблица строк: указатель на массив строк и их количество.
struct MenuTable {
    const MenuRow* rows;
    int count;
};

// Строки заданной вкладки (вкладка 3 = UNSAFE меняется по подвкладке; вкладка 4 =
// «Предметы» строится динамически; вкладка 5 = «О проекте»).
MenuTable menuRows(int tab, int subTab);
int menuTabCount();
int menuSubTabCount(int tab);
const char* menuTabLabel(int tab);
const char* menuSubTabLabel(int subTab);

// Динамическое содержимое одного кадра: список навыков и окно списка предметов.
// Все указатели должны оставаться действительными, пока кадр рисуется; заполняет
// их слой данных игры (App::buildMenuCtx в app/app.cpp).
struct MenuListCtx {
    static constexpr int kItemsVisible = 9;  // сколько строк предметов видно одновременно

    // UNSAFE -> Навыки: выпадающий список навыков (порядок PerkFactory.PerkList)
    const char* skillLabel = nullptr;         // текст строки «Навык: <имя>»
    const char* const* skillNames = nullptr;  // локализованные названия навыков, skillCount штук
    int skillCount = 0;
    bool skillOpen = false;  // повторяет Menu::skillOpen этого кадра (геометрия списка)
    // «Предметы»: видимое окно отфильтрованного списка предметов
    const char* const* itemNames = nullptr;  // отображаемые имена (UTF-8), itemCount штук
    int itemCount = 0;                        // не больше kItemsVisible
    int itemTotal = 0;                        // сколько всего предметов прошло фильтр
    int itemFirst = 0;                        // абсолютный индекс itemNames[0] в списке
    int catalogCount = 0;                      // сколько всего предметов загружено («Найдено: N из M»)
};

// Геометрия меню для текущего кадра: где какая вкладка, строка и кнопка нарисованы.
// Считается функцией menuLayout() и используется и отрисовкой, и проверкой кликов.
struct MenuLayout {
    static constexpr int kMaxRows = 16;      // максимум строк в одной вкладке
    static constexpr int kMaxTabs = 6;       // максимум вкладок
    static constexpr int kDropVisible = 8;   // сколько строк списка навыков видно сразу

    MenuRect window, titleBar;      // окно целиком и его заголовок (за который таскают)
    MenuRect tabs[kMaxTabs];        // кнопки вкладок
    int tabCount = 0;
    MenuRect subTabs[4];            // подвкладки (только у UNSAFE)
    int subTabCount = 0;
    MenuRect rows[kMaxRows];        // строки текущей вкладки
    int rowCount = 0;
    MenuRect dropList;              // открытый список навыков (вкладка 3 / подвкладка 3)
    MenuRect dropRows[kDropVisible];
    int dropCount = 0;
    MenuRect dropUp, dropDown;      // кнопки листания под списком
    MenuRect flashLine, hintLine;   // строка результата действия и подсказка внизу
    float uiScale = 1.0f;
};

// Геометрия окна меню для текущего кадра. (posX, posY) — левый верхний угол окна в
// пикселях экрана либо (-1, -1) — «позиция по умолчанию» (правый верхний угол).
// Через ctx приходят динамические строки (список навыков, предметы); если ctx нет,
// на их месте рисуются заглушки.
MenuLayout menuLayout(int screenW, int screenH, int tab, int subTab, float posX, float posY,
                      const MenuListCtx* ctx = nullptr);

// Строки этого кадра ровно в том виде, в каком их видят menuLayout и hitTest (включая
// динамические; label может указывать в ctx). Возвращает количество строк, out вмещает
// не больше cap штук. Отрисовка берёт строки отсюда, чтобы картинка и «зоны нажатия»
// всегда совпадали.
int menuBuildRows(int tab, int subTab, const MenuListCtx* ctx, MenuRow* out, int cap);

// Само меню: открыто/закрыто, текущая вкладка, положение окна, состояние чекбоксов,
// буфер поиска, список навыков и строка результата последнего действия.
class Menu {
public:
    static constexpr int kSettingsMax = 1024;  // максимальный размер файла настроек, байт
    static constexpr int kSearchMax = 40;      // длина буфера поиска, байт (UTF-8)

    Menu();  // значения по умолчанию: ярлыки на карте вкл, панель вкл, устаревшие метки вкл, стрелки выкл

    bool open = false;  // меню открыто (Insert переключает)
    int tab = 0;     // вкладка: 0 игроки/карты, 1 игрок, 2 SAFE, 3 UNSAFE, 4 предметы, 5 о проекте
    int subTab = 0;  // подвкладка (только для вкладки 3)
    float posX = -1.0f, posY = -1.0f;  // левый верхний угол окна (-1 = по умолчанию)

    // UNSAFE -> Навыки: состояние выпадающего списка.
    int skillSel = 0;        // индекс выбранного навыка в PerkFactory.PerkList
    bool skillOpen = false;  // список раскрыт
    int skillScroll = 0;     // на сколько строк прокручен список
    // «Предметы»: живой буфер поиска и индекс первого видимого совпадения.
    char itemSearch[kSearchMax] = {};
    int itemScroll = 0;  // абсолютный индекс первого видимого совпадения

    // Состояние чекбоксов (ToggleTrackMap .. ToggleStale). Это ЕДИНСТВЕННЫЙ источник
    // правды: и чекбоксы вкладки «Игроки и карты», и то, что рисует оверлей, читают
    // отсюда. (В ранней версии они хранились отдельно, из-за чего клик по «Стрелки к
    // игрокам» ставил галочку, но стрелки не включал.)
    bool isOn(MenuAction toggle) const;
    void setToggle(MenuAction toggle, bool value);

    // То, что рисует оверлей, — отображающие чекбоксы вкладки «Игроки и карты».
    bool trackOnMap() const { return isOn(MenuAction::ToggleTrackMap); }
    bool arrows() const { return isOn(MenuAction::ToggleArrows); }
    bool panel() const { return isOn(MenuAction::TogglePanel); }
    bool staleLabels() const { return isOn(MenuAction::ToggleStale); }  // запомненные позиции

    // Какое действие находится под точкой (пиксели экрана, Y вниз); None — вне окна.
    MenuAction hitTest(int screenW, int screenH, float mx, float my, const MenuListCtx* ctx = nullptr) const;
    // Обрабатывает клик: переключает вкладку, ставит/снимает галочку под точкой и
    // возвращает то, по чему кликнули. Кнопки только СООБЩАЮТСЯ — выполняет их вызывающий
    // код (App::applyMenuAction). Если кликнули по строке предмета, itemPickRow() скажет,
    // по какой именно видимой строке.
    MenuAction click(int screenW, int screenH, float mx, float my, const MenuListCtx* ctx = nullptr);
    int itemPickRow() const { return itemPickRow_; }

    // Ввод в поле поиска предметов (utf8 может быть одним символом; буфер ограничен).
    void typeSearch(const char* utf8);
    void backspaceSearch();

    // Перетаскивание: передвигает окно так, чтобы его левый верхний угол был в (x, y);
    // заголовок всегда остаётся на экране.
    void dragTo(int screenW, int screenH, float x, float y);

    // Всплывающая строка результата последней кнопки (исчезает примерно через 2,5 с).
    void flash(bool ok, const char* text);
    bool flashText(char* out, size_t cap) const;
    bool flashOk() const { return flashOk_; }

    // Формат файла настроек (саму работу с файлом делает Windows-код в app/settings.cpp):
    //   track_on_map 1 / arrows 0 / panel 1 / stale 1 / menu_x -1 / menu_y -1 / tg <n> <0|1>
    // Последние строки «tg <номер> <0|1>» — все чекбоксы по порядку. Строки
    // track_on_map/arrows/panel/stale и строки «tg» задают одни и те же чекбоксы
    // (при чтении применяются и те и другие).
    static void formatSettings(const Menu& m, char* out, size_t cap);
    static void parseSettings(const char* text, Menu& out);

private:
    unsigned long long flashUntilMs_ = 0;  // до какого момента (мс) показывать строку результата
    bool flashOk_ = false;                 // результат был успешным (зелёным) или нет (красным)
    char flashText_[96] = {};
    int itemPickRow_ = -1;  // заполняется в click() для ItemGive / ItemGive10
    // Массив состояний чекбоксов; индекс = номер в MenuAction минус номер первого чекбокса.
    bool toggles_[static_cast<int>(MenuAction::kToggleCount) - static_cast<int>(MenuAction::ToggleTrackMap)] = {};
};

// Текущее время в миллисекундах (steady clock). Отдельная функция — чтобы тесты могли
// подставить своё значение.
unsigned long long menuNowMs();
