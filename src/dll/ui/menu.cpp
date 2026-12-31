// Реализация меню (логика без Windows и OpenGL; описание — в menu.h).
//
// ЧТО ЗДЕСЬ ЕСТЬ:
//   1. Таблицы строк kRows... — это и есть содержимое вкладок. Хочешь добавить пункт —
//      добавь строку в нужную таблицу (и значение в MenuAction, если его ещё нет).
//   2. menuLayout() — считает геометрию: где находится окно, вкладки, строки, список
//      навыков. Одни и те же прямоугольники используются и для рисования, и для кликов.
//   3. Menu::click() / hitTest() — превращают координату клика в MenuAction.
//   4. Поиск предметов, перетаскивание окна, всплывающая строка, файл настроек.
#include "menu.h"

#include <chrono>
#include <cstdio>
#include <cstring>

namespace {

constexpr int kFirstToggle = static_cast<int>(MenuAction::ToggleTrackMap);  // номер первого чекбокса
constexpr int kToggleCount = static_cast<int>(MenuAction::kToggleCount) - kFirstToggle;  // сколько всего чекбоксов

// --- ТАБЛИЦЫ СТРОК: содержимое меню ------------------------------------------------------------
// Каждая строка — MENU_ROW_INFO (просто текст), MENU_ROW_CHECK (галочка) или
// MENU_ROW_BUTTON (кнопка). Порядок строк = порядок на экране.
// ВАЖНО про размер окна: в одной вкладке не может быть больше MenuLayout::kMaxRows строк,
// а высота вкладки «Предметы» (kItemTabRows) рассчитана на 9 строк предметов.
const MenuRow kRowsPlayers[] = {  // вкладка 0 «Игроки и карты»
    MENU_ROW_INFO(InfoId::PosXY),  // координаты игрока
    MENU_ROW_INFO(InfoId::Cell),   // клетка на карте
    MENU_ROW_CHECK(MenuAction::ToggleTrackMap, u8"Ярлыки игроков на карте (M)"),
    MENU_ROW_CHECK(MenuAction::ToggleArrows, u8"Стрелки к игрокам (в игре)"),
    MENU_ROW_CHECK(MenuAction::TogglePanel, u8"Панель координат снизу"),
    MENU_ROW_CHECK(MenuAction::ToggleStale, u8"Устаревшие метки (кто вышел из зоны видимости)"),
};
const MenuRow kRowsPlayer[] = {  // вкладка 1 «Игрок»: только информационные строки
    MENU_ROW_INFO(InfoId::StatHealth),    MENU_ROW_INFO(InfoId::StatEndurance),
    MENU_ROW_INFO(InfoId::StatHunger),    MENU_ROW_INFO(InfoId::StatThirst),
    MENU_ROW_INFO(InfoId::StatPanic),     MENU_ROW_INFO(InfoId::StatFatigue),
    MENU_ROW_INFO(InfoId::StatDrunkenness), MENU_ROW_INFO(InfoId::StatTemp),
    MENU_ROW_INFO(InfoId::StatWeight),    MENU_ROW_INFO(InfoId::StatInfection),
};
const MenuRow kRowsSafe[] = {  // вкладка 2 «SAFE»
    MENU_ROW_INFO(InfoId::WarnSafe),  // предупреждение раздела
    MENU_ROW_CHECK(MenuAction::ToggleFullBright, u8"Видимость ночью (полное освещение)"),
};
// UNSAFE / Персонаж: собственные отладочные флаги игры (Prototype 5, «Player»)
const MenuRow kRowsUnsafeCharacter[] = {
    MENU_ROW_INFO(InfoId::WarnUnsafe),
    MENU_ROW_CHECK(MenuAction::ToggleGod, u8"Режим бога (setGodMod)"),
    MENU_ROW_CHECK(MenuAction::ToggleNoclip, u8"Сквозь стены (setNoClip)"),
    MENU_ROW_CHECK(MenuAction::ToggleInvincible, u8"Неуязвимость (setInvincible)"),
    MENU_ROW_CHECK(MenuAction::ToggleInvisible, u8"Невидимость (setInvisible)"),
    MENU_ROW_CHECK(MenuAction::ToggleZombiesNoAttack, u8"Зомби не атакуют (setZombiesDontAttack)"),
    MENU_ROW_CHECK(MenuAction::ToggleGhost, u8"Режим призрака (setGhostMode)"),
    MENU_ROW_CHECK(MenuAction::ToggleCarry, u8"Безлимитный перенос (setUnlimitedCarry)"),
    MENU_ROW_CHECK(MenuAction::ToggleEndurance, u8"Безлимитная выносливость (setUnlimitedEndurance)"),
    MENU_ROW_BUTTON(MenuAction::Heal, u8"Вылечить персонажа"),
    MENU_ROW_BUTTON(MenuAction::Rest, u8"Отдохнуть (выносливость)"),
    MENU_ROW_BUTTON(MenuAction::Feed, u8"Утолить голод и жажду"),
};
// UNSAFE / Читы: Prototype 5 «Cheat options» + «Misc»
const MenuRow kRowsUnsafeCheats[] = {
    MENU_ROW_INFO(InfoId::WarnUnsafe),
    MENU_ROW_CHECK(MenuAction::ToggleTimedActions, u8"Мгновенные действия (setTimedActionInstantCheat)"),
    MENU_ROW_CHECK(MenuAction::ToggleBuildCheat, u8"Чит строительства (setBuildCheat)"),
    MENU_ROW_CHECK(MenuAction::ToggleFarmingCheat, u8"Чит фермерства (setFarmingCheat)"),
    MENU_ROW_CHECK(MenuAction::ToggleHealthCheat, u8"Чит здоровья (setHealthCheat)"),
    MENU_ROW_CHECK(MenuAction::ToggleMechanicsCheat, u8"Чит механики (setMechanicsCheat)"),
    MENU_ROW_CHECK(MenuAction::ToggleMovablesCheat, u8"Чит перемещения предметов (setMovablesCheat)"),
    MENU_ROW_CHECK(MenuAction::ToggleReading, u8"Чтение (setReading)"),
    MENU_ROW_CHECK(MenuAction::ToggleAdminTag, u8"Тег администратора (setShowAdminTag)"),
    MENU_ROW_CHECK(MenuAction::ToggleRangedEmpty, u8"Пустое стрелковое оружие (setRangedWeaponEmpty)"),
    MENU_ROW_CHECK(MenuAction::ToggleFemale, u8"Сменить пол модели (setFemale)"),
};
const MenuRow kRowsUnsafeWeapon[] = {  // UNSAFE / Оружие: только кнопки
    MENU_ROW_INFO(InfoId::WarnUnsafe),
    MENU_ROW_BUTTON(MenuAction::RepairHand, u8"Починить предмет в руке"),
    MENU_ROW_BUTTON(MenuAction::RefillMag, u8"Заправить магазин (макс. патронов)"),
    MENU_ROW_BUTTON(MenuAction::MaxAmmo, u8"Максимум патронов (999)"),
    MENU_ROW_BUTTON(MenuAction::NoRecoil, u8"Убрать задержку отдачи"),
    MENU_ROW_BUTTON(MenuAction::NoMelee, u8"Убрать задержку удара"),
};
// UNSAFE / Навыки: выбранный навык -1/+1 через выпадающий список, затем кнопки «все навыки».
const MenuRow kRowsUnsafeSkills[] = {
    MENU_ROW_INFO(InfoId::WarnUnsafe),
    MENU_ROW_BUTTON(MenuAction::SkillPick, nullptr),  // «Навык: <имя>» (текст динамический)
    MENU_ROW_INFO(InfoId::SkillCurrent),               // текущий уровень выбранного навыка
    MENU_ROW_BUTTON(MenuAction::SkillMinus, u8"-1 к выбранному навыку"),
    MENU_ROW_BUTTON(MenuAction::SkillPlus, u8"+1 к выбранному навыку"),
    MENU_ROW_BUTTON(MenuAction::PerksUp, u8"Все навыки +1"),
    MENU_ROW_BUTTON(MenuAction::PerksDown, u8"Все навыки -1"),
    MENU_ROW_BUTTON(MenuAction::PerksMax, u8"Все навыки до максимума"),
};
// «О проекте»: название + версия, строка-заглушка, кнопка деинжекта.
const MenuRow kRowsAbout[] = {
    MENU_ROW_INFO(InfoId::AboutTitle),
    MENU_ROW_INFO(InfoId::AboutText),
    MENU_ROW_BUTTON(MenuAction::EjectDll, u8"Выгрузить DLL (деинжект)"),
};

// Подвкладки UNSAFE: таблица строк каждой из четырёх (число — количество строк в ней;
// если добавляешь строку в kRowsUnsafe..., поправь число и здесь).
const MenuTable kUnsafeSubs[4] = {
    {kRowsUnsafeCharacter, 12}, {kRowsUnsafeCheats, 11}, {kRowsUnsafeWeapon, 6}, {kRowsUnsafeSkills, 8},
};
// Названия вкладок и подвкладок (порядок = номера в MenuAction) и их ширина в пикселях
// при масштабе 1.0. Ширина окна (winW в menuLayout) подобрана так, чтобы все шесть
// вкладок поместились в один ряд.
const char* const kTabLabels[6] = {u8"Игроки и карты", u8"Игрок", u8"SAFE", u8"UNSAFE", u8"Предметы",
                                   u8"О проекте"};
const char* const kUnsafeSubLabels[4] = {u8"Персонаж", u8"Читы", u8"Оружие", u8"Навыки"};
const float kTabWidths[6] = {150.0f, 80.0f, 70.0f, 95.0f, 95.0f, 110.0f};
const float kSubTabWidths[4] = {120.0f, 90.0f, 100.0f, 110.0f};

// Вкладка 4 «Предметы» строится не таблицей, а кодом (buildRows), потому что строки
// предметов приходят из игры. Раскладка: предупреждение, строка поиска, счётчик
// совпадений, девять строк предметов, две кнопки листания.
constexpr int kItemRowBase = 3;                                        // rows[3..11] — строки предметов
constexpr int kItemRows = MenuListCtx::kItemsVisible;                  // сколько строк предметов видно
constexpr int kItemTabRows = kItemRowBase + kItemRows + 2;             // всего строк во вкладке

float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

// Статическая таблица строк вместе с её длиной, которую компилятор выводит сам
// (не нужно вручную писать количество элементов).
template <int N>
MenuTable table(const MenuRow (&rows)[N]) {
    return {rows, N};
}

// Таблица строк заданной вкладки. Вкладка 3 (UNSAFE) выбирается по подвкладке; вкладка
// 4 («Предметы») строится динамически в buildRows() ниже.
MenuTable rowsFor(int tab, int subTab) {
    switch (tab) {
        case 0: return table(kRowsPlayers);
        case 1: return table(kRowsPlayer);
        case 2: return table(kRowsSafe);
        case 3: return kUnsafeSubs[subTab < 0 ? 0 : (subTab > 3 ? 3 : subTab)];
        case 4: return {nullptr, kItemTabRows};  // строится динамически
        case 5: return table(kRowsAbout);
        default: return {nullptr, 0};
    }
}

// Строки кадра: статические таблицы для вкладок 0–3 и 5, браузер предметов для вкладки 4.
// `out` должен вмещать MenuLayout::kMaxRows строк; подписи предметов указывают в `ctx`,
// который должен жить, пока рисуется кадр (рисование и проверка кликов идут с одним ctx).
int buildRows(int tab, int subTab, const MenuListCtx* ctx, MenuRow* out, int cap) {
    if (tab != 4) {
        const MenuTable t = rowsFor(tab, subTab);
        const int n = t.count < cap ? t.count : cap;
        if (t.rows != nullptr) memcpy(out, t.rows, static_cast<size_t>(n) * sizeof(MenuRow));
        return n;
    }
    if (cap < kItemTabRows) return 0;
    int i = 0;
    out[i++] = MenuRow{RowKind::Info, MenuAction::None, InfoId::WarnItems, nullptr};
    out[i++] = MenuRow{RowKind::Info, MenuAction::None, InfoId::SearchLine, nullptr};
    out[i++] = MenuRow{RowKind::Info, MenuAction::None, InfoId::ItemCount, nullptr};
    for (int k = 0; k < kItemRows; ++k) {
        // строка предмета — кнопка ItemGive; если совпадений в этом окне меньше, строка пустая
        const char* label = nullptr;
        if (ctx != nullptr && ctx->itemNames != nullptr && k < ctx->itemCount && ctx->itemNames[k] != nullptr)
            label = ctx->itemNames[k];
        out[i++] = MenuRow{RowKind::Button, MenuAction::ItemGive, InfoId::None, label};
    }
    out[i++] = MenuRow{RowKind::Button, MenuAction::ItemPrev, InfoId::None, u8"Выше (страница)"};
    out[i++] = MenuRow{RowKind::Button, MenuAction::ItemNext, InfoId::None, u8"Ниже (страница)"};
    return i;
}

}  // namespace

// Текущее время в мс — нужно только для таймера всплывающей строки.
unsigned long long menuNowMs() {
    using namespace std::chrono;
    return static_cast<unsigned long long>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

// Масштаб интерфейса: экран 1080p -> 1.0; ограничен 0.8..2.5.
float menuUiScale(int screenH) {
    return clampf(static_cast<float>(screenH) / 1080.0f, 0.8f, 2.5f);
}

MenuTable menuRows(int tab, int subTab) { return rowsFor(tab, subTab); }
int menuBuildRows(int tab, int subTab, const MenuListCtx* ctx, MenuRow* out, int cap) {
    return buildRows(tab, subTab, ctx, out, cap);
}
int menuTabCount() { return 6; }
int menuSubTabCount(int tab) { return tab == 3 ? 4 : 0; }  // подвкладки есть только у UNSAFE
const char* menuTabLabel(int tab) { return (tab >= 0 && tab < 6) ? kTabLabels[tab] : ""; }
const char* menuSubTabLabel(int subTab) { return (subTab >= 0 && subTab < 4) ? kUnsafeSubLabels[subTab] : ""; }

// Геометрия меню для кадра. Все размеры умножаются на масштаб s, поэтому на экранах
// разного разрешения меню выглядит одинаково. Схема окна (сверху вниз):
//   заголовок (titleH, за него таскают окно) -> ряд вкладок -> ряд подвкладок (если есть)
//   -> строки (rowH каждая) -> строка результата (flash) -> строка подсказки.
MenuLayout menuLayout(int screenW, int screenH, int tab, int subTab, float posX, float posY,
                      const MenuListCtx* ctx) {
    MenuLayout L;
    const float s = menuUiScale(screenH);
    L.uiScale = s;
    if (tab < 0 || tab > 5) tab = 0;                  // защита от неверного номера вкладки
    if (tab == 3 && (subTab < 0 || subTab > 3)) subTab = 0;

    // Базовые размеры (в пикселях при масштабе 1.0)
    const float padX = 12.0f * s;   // поля слева/справа
    const float padY = 8.0f * s;    // поля сверху/снизу
    const float titleH = 30.0f * s; // заголовок
    const float tabH = 30.0f * s;   // ряд вкладок
    const float subTabH = 30.0f * s;
    const float rowH = 26.0f * s;   // строка таблицы
    const float hintH = 22.0f * s;  // строка подсказки
    const float winW = 680.0f * s;  // ширина окна: все шесть вкладок помещаются в один ряд

    MenuRow rows[MenuLayout::kMaxRows];
    L.rowCount = buildRows(tab, subTab, ctx, rows, MenuLayout::kMaxRows);
    L.tabCount = 6;
    L.subTabCount = (tab == 3) ? 4 : 0;

    // Высота окна подстраивается под количество строк текущей вкладки.
    const float winH = padY + titleH + tabH + static_cast<float>(L.subTabCount > 0 ? subTabH : 0.0f) +
                       static_cast<float>(L.rowCount) * rowH + rowH /* flash */ + hintH + padY;

    // Позиция: сохранённый левый верхний угол или по умолчанию — правый верхний угол.
    if (posX < 0.0f || posY < 0.0f) {
        posX = static_cast<float>(screenW) - winW - 24.0f * s;
        posY = 24.0f * s;
    }
    // Окно нельзя увести за экран целиком: всегда остаётся видно минимум 80 пикселей ширины и заголовок.
    posX = clampf(posX, -(winW - 80.0f * s), static_cast<float>(screenW) - 80.0f * s);
    posY = clampf(posY, 0.0f, static_cast<float>(screenH) - titleH);
    L.window = {posX, posY, winW, winH};
    L.titleBar = {posX + 1.0f, posY + 1.0f, winW - 2.0f, titleH};

    // Ряд вкладок слева направо.
    float x = posX + padX;
    const float tabY = posY + padY + titleH;
    for (int i = 0; i < L.tabCount; ++i) {
        L.tabs[i] = {x, tabY, kTabWidths[i] * s, tabH};
        x += kTabWidths[i] * s + 6.0f * s;
    }

    // Ряд подвкладок (только у UNSAFE), затем строки друг под другом.
    float y = tabY + tabH + 4.0f * s;
    if (L.subTabCount > 0) {
        x = posX + padX;
        for (int i = 0; i < L.subTabCount; ++i) {
            L.subTabs[i] = {x, y, kSubTabWidths[i] * s, subTabH};
            x += kSubTabWidths[i] * s + 6.0f * s;
        }
        y += subTabH + 4.0f * s;
    }
    const float rowW = winW - 2.0f * padX;
    for (int i = 0; i < L.rowCount; ++i) {
        L.rows[i] = {posX + padX, y, rowW, rowH};
        y += rowH;
    }
    L.flashLine = {posX + padX, y, rowW, rowH};  // строка результата под таблицей
    y += rowH;
    L.hintLine = {posX + padX, y, rowW, hintH};  // подсказка в самом низу

    // Раскрытый список навыков рисуется ПОВЕРХ строк, расположенных под строкой «Навык: ...».
    if (tab == 3 && subTab == 3 && ctx != nullptr && ctx->skillOpen) {
        const int skillCount = (ctx->skillNames != nullptr) ? ctx->skillCount : 0;
        L.dropCount = skillCount < MenuLayout::kDropVisible ? skillCount : MenuLayout::kDropVisible;
        if (L.dropCount <= 0) L.dropCount = 1;  // если данных нет — одна строка-заглушка «нет данных»
        const MenuRect& anchor = L.rows[1];  // строка SkillPick («Навык: ...»)
        const float upDownH = 24.0f * s;     // высота кнопок листания
        const float dy = anchor.y + anchor.h + 2.0f * s;
        L.dropList = {anchor.x, dy, anchor.w, static_cast<float>(L.dropCount) * rowH + upDownH};
        for (int i = 0; i < L.dropCount; ++i)
            L.dropRows[i] = {anchor.x, dy + static_cast<float>(i) * rowH, anchor.w, rowH};
        const float by = dy + static_cast<float>(L.dropCount) * rowH + 2.0f * s;
        const float bw = (anchor.w - 6.0f * s) * 0.5f;  // две кнопки одинаковой ширины
        L.dropUp = {anchor.x, by, bw, upDownH};
        L.dropDown = {anchor.x + bw + 6.0f * s, by, bw, upDownH};
    }
    return L;
}

// Значения по умолчанию: ярлыки на карте, панель координат и устаревшие метки включены,
// всё остальное (включая стрелки) выключено.
Menu::Menu() {
    toggles_[static_cast<int>(MenuAction::ToggleTrackMap) - kFirstToggle] = true;  // ярлыки на карте — вкл
    toggles_[static_cast<int>(MenuAction::TogglePanel) - kFirstToggle] = true;     // панель — вкл
    toggles_[static_cast<int>(MenuAction::ToggleStale) - kFirstToggle] = true;     // устаревшие метки — вкл
}

// Включён ли чекбокс. Для не-чекбокса (кнопка, вкладка) всегда false.
bool Menu::isOn(MenuAction toggle) const {
    const int i = static_cast<int>(toggle) - kFirstToggle;
    return (i >= 0 && i < kToggleCount) ? toggles_[i] : false;
}

// Программно включить/выключить чекбокс (например, снять галочку, если игра отвергла чит).
void Menu::setToggle(MenuAction toggle, bool value) {
    const int i = static_cast<int>(toggle) - kFirstToggle;
    if (i >= 0 && i < kToggleCount) toggles_[i] = value;
}

// Какое действие находится под точкой (mx, my). Ничего не меняет — только смотрит.
MenuAction Menu::hitTest(int screenW, int screenH, float mx, float my, const MenuListCtx* ctx) const {
    if (!open) return MenuAction::None;
    const MenuLayout L = menuLayout(screenW, screenH, tab, subTab, posX, posY, ctx);
    // Раскрытый список может выходить за нижний край окна — по нему всё равно можно кликать.
    const bool inDropdown = L.dropCount > 0 && (menuRectHit(L.dropList, mx, my) || menuRectHit(L.dropUp, mx, my) ||
                                                menuRectHit(L.dropDown, mx, my));
    if (!menuRectHit(L.window, mx, my) && !inDropdown) return MenuAction::None;

    if (L.dropCount > 0) {  // раскрытый список «перехватывает» всё, что накрывает
        if (menuRectHit(L.dropUp, mx, my)) return MenuAction::SkillScrollUp;
        if (menuRectHit(L.dropDown, mx, my)) return MenuAction::SkillScrollDown;
        if (menuRectHit(L.dropList, mx, my)) {
            for (int i = 0; i < L.dropCount; ++i)
                if (menuRectHit(L.dropRows[i], mx, my)) return MenuAction::SkillSelect;
            return MenuAction::None;  // поля внутри списка
        }
        // Клик вне раскрытого списка закрывает его (применяется в click()).
    }

    // Вкладки и подвкладки: номер действия = номер первой вкладки + индекс.
    for (int i = 0; i < L.tabCount; ++i)
        if (menuRectHit(L.tabs[i], mx, my)) return static_cast<MenuAction>(static_cast<int>(MenuAction::TabPlayersMaps) + i);
    for (int i = 0; i < L.subTabCount; ++i)
        if (menuRectHit(L.subTabs[i], mx, my)) return static_cast<MenuAction>(static_cast<int>(MenuAction::SubCharacter) + i);

    // Строки таблицы. Инфо-строки не реагируют на клики.
    MenuRow rows[MenuLayout::kMaxRows];
    const int n = buildRows(tab, subTab, ctx, rows, MenuLayout::kMaxRows);
    for (int i = 0; i < L.rowCount && i < n; ++i) {
        if (!menuRectHit(L.rows[i], mx, my)) continue;
        const MenuRow& row = rows[i];
        if (row.kind == RowKind::Info) return MenuAction::None;
        if (row.action == MenuAction::ItemGive)
            // у строки предмета две зоны: правые 22% — «выдать x10», остальное — «выдать x1»
            return (mx >= L.rows[i].x + L.rows[i].w * 0.78f) ? MenuAction::ItemGive10 : MenuAction::ItemGive;
        return row.action;
    }
    return MenuAction::None;
}

// Обработать клик по координате (mx, my): переключить вкладку/чекбокс, пролистать список,
// выбрать навык — и вернуть действие, которое должен выполнить вызывающий код
// (App::applyMenuAction). Кнопки (Heal, Rest, ...) меню выполняет не само.
MenuAction Menu::click(int screenW, int screenH, float mx, float my, const MenuListCtx* ctx) {
    itemPickRow_ = -1;  // сброс: клик не по предмету
    if (!open) return MenuAction::None;
    const MenuLayout L = menuLayout(screenW, screenH, tab, subTab, posX, posY, ctx);
    const bool inDropdown = L.dropCount > 0 && (menuRectHit(L.dropList, mx, my) || menuRectHit(L.dropUp, mx, my) ||
                                                menuRectHit(L.dropDown, mx, my));
    if (!menuRectHit(L.window, mx, my) && !inDropdown) return MenuAction::None;

    // Раскрытый список навыков: выбор строки / листание / закрытие. Клик «поглощается».
    if (L.dropCount > 0) {
        const int count = (ctx != nullptr && ctx->skillNames != nullptr) ? ctx->skillCount : 0;
        const int visible = MenuLayout::kDropVisible;
        bool scrolled = false;
        if (menuRectHit(L.dropUp, mx, my)) {
            skillScroll -= visible;  // на страницу вверх
            scrolled = true;
        } else if (menuRectHit(L.dropDown, mx, my)) {
            skillScroll += visible;  // на страницу вниз
            scrolled = true;
        } else if (menuRectHit(L.dropList, mx, my)) {
            for (int i = 0; i < L.dropCount; ++i) {
                if (menuRectHit(L.dropRows[i], mx, my)) {
                    skillSel = skillScroll + i;  // выбрали навык
                    skillOpen = false;
                    return MenuAction::SkillSelect;
                }
            }
            return MenuAction::None;  // поля внутри списка
        } else {
            skillOpen = false;  // первый клик мимо списка только закрывает его
            return MenuAction::None;
        }
        // Ограничиваем прокрутку: список нельзя увести за пределы навыков.
        if (count > visible) {
            if (skillScroll > count - visible) skillScroll = count - visible;
            if (skillScroll < 0) skillScroll = 0;
        } else {
            skillScroll = 0;
        }
        return scrolled ? (menuRectHit(L.dropUp, mx, my) ? MenuAction::SkillScrollUp : MenuAction::SkillScrollDown)
                        : MenuAction::None;
    }

    const MenuAction a = hitTest(screenW, screenH, mx, my, ctx);
    const int ai = static_cast<int>(a);
    if (ai >= static_cast<int>(MenuAction::TabPlayersMaps) && ai <= static_cast<int>(MenuAction::TabAbout)) {
        // переключение вкладки; у всех, кроме UNSAFE, подвкладок нет
        tab = ai - static_cast<int>(MenuAction::TabPlayersMaps);
        if (tab != 3) subTab = 0;
        if (tab != 3) skillOpen = false;
    } else if (ai >= static_cast<int>(MenuAction::SubCharacter) && ai <= static_cast<int>(MenuAction::SubSkills)) {
        subTab = ai - static_cast<int>(MenuAction::SubCharacter);
        skillOpen = false;
    } else if (ai >= kFirstToggle && ai < static_cast<int>(MenuAction::kToggleCount)) {
        toggles_[ai - kFirstToggle] = !toggles_[ai - kFirstToggle];  // чекбокс: переключить галочку
    } else if (a == MenuAction::ItemPrev || a == MenuAction::ItemNext) {
        // Прокрутка предметов целиком принадлежит меню: листаем на видимую страницу,
        // не выходя за пределы совпадений.
        const int visible = MenuListCtx::kItemsVisible;
        const int total = (ctx != nullptr) ? ctx->itemTotal : 0;
        itemScroll += (a == MenuAction::ItemNext) ? visible : -visible;
        int maxScroll = total > visible ? total - visible : 0;
        if (itemScroll > maxScroll) itemScroll = maxScroll;
        if (itemScroll < 0) itemScroll = 0;
    } else if (a == MenuAction::SkillPick) {
        // Строка «Навык: ...»: раскрыть/закрыть список; при раскрытии выбранная строка
        // остаётся видимой.
        skillOpen = !skillOpen;
        if (skillOpen) {  // держать выбранное в поле зрения
            const int count = (ctx != nullptr && ctx->skillNames != nullptr) ? ctx->skillCount : 0;
            const int visible = MenuLayout::kDropVisible;
            if (count > visible && skillSel >= skillScroll + visible) skillScroll = skillSel - visible + 1;
            if (skillSel < skillScroll) skillScroll = skillSel;
            if (skillScroll > count - visible) skillScroll = count - visible;
            if (skillScroll < 0) skillScroll = 0;
        }
    } else if (a == MenuAction::ItemGive || a == MenuAction::ItemGive10) {
        // Запомнить, по какой видимой строке предмета кликнули (нужно в App::applyMenuAction).
        MenuRow rows[MenuLayout::kMaxRows];
        const int n = buildRows(tab, subTab, ctx, rows, MenuLayout::kMaxRows);
        for (int i = 0; i < L.rowCount && i < n; ++i) {
            if (menuRectHit(L.rows[i], mx, my) && rows[i].action == MenuAction::ItemGive) {
                itemPickRow_ = i - kItemRowBase;  // индекс внутри видимого окна
                break;
            }
        }
    }
    return a;  // Heal/Rest/Feed/...: действие выполнит вызывающий код; None: мимо
}

// Дописать текст в поле поиска (обычно один символ).
void Menu::typeSearch(const char* utf8) {
    if (utf8 == nullptr || utf8[0] == '\0') return;
    const size_t len = strlen(itemSearch);
    const size_t add = strlen(utf8);
    if (len + add >= kSearchMax) return;  // буфер полон — символ пропускаем
    memcpy(itemSearch + len, utf8, add + 1);
    itemScroll = 0;  // новый фильтр всегда начинается с начала списка
}

// Стереть последний символ в поле поиска (Backspace).
void Menu::backspaceSearch() {
    size_t len = strlen(itemSearch);
    if (len == 0) return;
    // Стираем последний символ в UTF-8 (его могут образовывать до 4 байт; байты-продолжения имеют вид 10xxxxxx)
    do { --len; } while (len > 0 && (itemSearch[len] & 0xC0) == 0x80);
    itemSearch[len] = '\0';
    itemScroll = 0;
}

// Переместить окно: левый верхний угол в (x, y), но так, чтобы окно не ушло с экрана.
void Menu::dragTo(int screenW, int screenH, float x, float y) {
    const MenuLayout L = menuLayout(screenW, screenH, tab, subTab, 0.0f, 0.0f);  // нужны только размеры
    posX = x;
    posY = y;
    posX = clampf(posX, -(L.window.w - 80.0f * L.uiScale), static_cast<float>(screenW) - 80.0f * L.uiScale);
    posY = clampf(posY, 0.0f, static_cast<float>(screenH) - L.titleBar.h);
}

// Показать всплывающую строку результата (внизу меню, исчезает через 2,5 с).
// ok = true — зелёная (успех), false — красная (не удалось).
void Menu::flash(bool ok, const char* text) {
    flashOk_ = ok;
    snprintf(flashText_, sizeof(flashText_), "%s", text != nullptr ? text : "");
    flashUntilMs_ = menuNowMs() + 2500;
}

// Достать текст всплывающей строки, если её время ещё не вышло. false — показывать нечего.
bool Menu::flashText(char* out, size_t cap) const {
    if (menuNowMs() >= flashUntilMs_ || flashText_[0] == '\0') {
        if (cap > 0) out[0] = '\0';
        return false;
    }
    snprintf(out, cap, "%s", flashText_);
    return true;
}

// Сериализовать настройки в текст (формат — в menu.h). Используется в settings::save
// (app/settings.cpp), которая вызывается после каждого изменения в меню.
void Menu::formatSettings(const Menu& m, char* out, size_t cap) {
    int n = snprintf(out, cap, "track_on_map %d\narrows %d\npanel %d\nstale %d\nmenu_x %.0f\nmenu_y %.0f\n",
                     m.trackOnMap() ? 1 : 0, m.arrows() ? 1 : 0, m.panel() ? 1 : 0, m.staleLabels() ? 1 : 0,
                     m.posX, m.posY);
    for (int i = 0; i < kToggleCount && n > 0 && static_cast<size_t>(n) < cap; ++i)
        n += snprintf(out + n, cap - static_cast<size_t>(n), "tg %d %d\n", i, m.toggles_[i] ? 1 : 0);
}

// Прочитать настройки из текста. Незнакомые строки молча пропускаются, поэтому файл
// можно дополнять новыми полями, не ломая старые.
void Menu::parseSettings(const char* text, Menu& out) {
    const char* p = text;
    while (p != nullptr && *p != '\0') {
        const char* eol = strchr(p, '\n');
        size_t len = (eol != nullptr) ? static_cast<size_t>(eol - p) : strlen(p);
        char line[64];
        if (len >= sizeof(line)) len = sizeof(line) - 1;
        memcpy(line, p, len);
        line[len] = '\0';
        int value = 0, index = 0;
        float fx = 0.0f, fy = 0.0f;
        // Четыре строки отображения и строки «tg» пишут одни и те же чекбоксы.
        if (sscanf(line, " track_on_map %d", &value) == 1) {
            out.setToggle(MenuAction::ToggleTrackMap, value != 0);
        } else if (sscanf(line, " arrows %d", &value) == 1) {
            out.setToggle(MenuAction::ToggleArrows, value != 0);
        } else if (sscanf(line, " panel %d", &value) == 1) {
            out.setToggle(MenuAction::TogglePanel, value != 0);
        } else if (sscanf(line, " stale %d", &value) == 1) {
            out.setToggle(MenuAction::ToggleStale, value != 0);
        } else if (sscanf(line, " menu_x %f", &fx) == 1) {
            out.posX = fx;
        } else if (sscanf(line, " menu_y %f", &fy) == 1) {
            out.posY = fy;
        } else if (sscanf(line, " tg %d %d", &index, &value) == 2) {
            if (index >= 0 && index < kToggleCount) out.toggles_[index] = value != 0;
        }
        p = (eol != nullptr) ? eol + 1 : nullptr;
    }
}
