#include "menu.h"

#include <chrono>
#include <cstdio>
#include <cstring>

namespace {

constexpr int kFirstToggle = static_cast<int>(MenuAction::ToggleTrackMap);
constexpr int kToggleCount = static_cast<int>(MenuAction::kToggleCount) - kFirstToggle;

// --- the row tables: THE definition of the menu ----------------------------------------------
const MenuRow kRowsPlayers[] = {
    MENU_ROW_INFO(InfoId::PosXY),
    MENU_ROW_INFO(InfoId::Cell),
    MENU_ROW_CHECK(MenuAction::ToggleTrackMap, u8"Ярлыки игроков на карте (M)"),
    MENU_ROW_CHECK(MenuAction::ToggleArrows, u8"Стрелки к игрокам (в игре)"),
    MENU_ROW_CHECK(MenuAction::TogglePanel, u8"Панель координат снизу"),
    MENU_ROW_CHECK(MenuAction::ToggleStale, u8"Устаревшие метки (кто вышел из зоны видимости)"),
};
const MenuRow kRowsPlayer[] = {
    MENU_ROW_INFO(InfoId::StatHealth),    MENU_ROW_INFO(InfoId::StatEndurance),
    MENU_ROW_INFO(InfoId::StatHunger),    MENU_ROW_INFO(InfoId::StatThirst),
    MENU_ROW_INFO(InfoId::StatPanic),     MENU_ROW_INFO(InfoId::StatFatigue),
    MENU_ROW_INFO(InfoId::StatDrunkenness), MENU_ROW_INFO(InfoId::StatTemp),
    MENU_ROW_INFO(InfoId::StatWeight),    MENU_ROW_INFO(InfoId::StatInfection),
};
const MenuRow kRowsSafe[] = {
    MENU_ROW_INFO(InfoId::WarnSafe),
    MENU_ROW_CHECK(MenuAction::ToggleFullBright, u8"Видимость ночью (полное освещение)"),
};
// UNSAFE / Персонаж: the game's own debug flags (Prototype 5, "Player")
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
// UNSAFE / Читы: Prototype 5 "Cheat options" + "Misc"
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
const MenuRow kRowsUnsafeWeapon[] = {
    MENU_ROW_INFO(InfoId::WarnUnsafe),
    MENU_ROW_BUTTON(MenuAction::RepairHand, u8"Починить предмет в руке"),
    MENU_ROW_BUTTON(MenuAction::RefillMag, u8"Заправить магазин (макс. патронов)"),
    MENU_ROW_BUTTON(MenuAction::MaxAmmo, u8"Максимум патронов (999)"),
    MENU_ROW_BUTTON(MenuAction::NoRecoil, u8"Убрать задержку отдачи"),
    MENU_ROW_BUTTON(MenuAction::NoMelee, u8"Убрать задержку удара"),
};
// UNSAFE / Навыки: per-skill +1/-1 with the dropdown, then the Prototype 5 "all" buttons.
const MenuRow kRowsUnsafeSkills[] = {
    MENU_ROW_INFO(InfoId::WarnUnsafe),
    MENU_ROW_BUTTON(MenuAction::SkillPick, nullptr),  // "Навык: <name>" (dynamic)
    MENU_ROW_INFO(InfoId::SkillCurrent),
    MENU_ROW_BUTTON(MenuAction::SkillMinus, u8"-1 к выбранному навыку"),
    MENU_ROW_BUTTON(MenuAction::SkillPlus, u8"+1 к выбранному навыку"),
    MENU_ROW_BUTTON(MenuAction::PerksUp, u8"Все навыки +1"),
    MENU_ROW_BUTTON(MenuAction::PerksDown, u8"Все навыки -1"),
    MENU_ROW_BUTTON(MenuAction::PerksMax, u8"Все навыки до максимума"),
};
// О проекте: name + version, the placeholder line, the eject button.
const MenuRow kRowsAbout[] = {
    MENU_ROW_INFO(InfoId::AboutTitle),
    MENU_ROW_INFO(InfoId::AboutText),
    MENU_ROW_BUTTON(MenuAction::EjectDll, u8"Выгрузить DLL (деинжект)"),
};

const MenuTable kUnsafeSubs[4] = {
    {kRowsUnsafeCharacter, 12}, {kRowsUnsafeCheats, 11}, {kRowsUnsafeWeapon, 6}, {kRowsUnsafeSkills, 8},
};
const char* const kTabLabels[6] = {u8"Игроки и карты", u8"Игрок", u8"SAFE", u8"UNSAFE", u8"Предметы",
                                   u8"О проекте"};
const char* const kUnsafeSubLabels[4] = {u8"Персонаж", u8"Читы", u8"Оружие", u8"Навыки"};
const float kTabWidths[6] = {150.0f, 80.0f, 70.0f, 95.0f, 95.0f, 110.0f};
const float kSubTabWidths[4] = {120.0f, 90.0f, 100.0f, 110.0f};

// Tab 4 "Предметы": warning, search line, match count, nine item rows, two page buttons.
constexpr int kItemRowBase = 3;                                        // rows[3..11] are items
constexpr int kItemRows = MenuListCtx::kItemsVisible;
constexpr int kItemTabRows = kItemRowBase + kItemRows + 2;

float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

// A static row table together with its compile-time length.
template <int N>
MenuTable table(const MenuRow (&rows)[N]) {
    return {rows, N};
}

// THE row table of one tab. Tab 3 (UNSAFE) switches by sub-tab; tab 4 (Предметы) is
// built dynamically in buildRows() below.
MenuTable rowsFor(int tab, int subTab) {
    switch (tab) {
        case 0: return table(kRowsPlayers);
        case 1: return table(kRowsPlayer);
        case 2: return table(kRowsSafe);
        case 3: return kUnsafeSubs[subTab < 0 ? 0 : (subTab > 3 ? 3 : subTab)];
        case 4: return {nullptr, kItemTabRows};  // built dynamically
        case 5: return table(kRowsAbout);
        default: return {nullptr, 0};
    }
}

// The rows of the frame: static tables for tabs 0-3, the item browser for tab 4.
// `out` must hold MenuLayout::kMaxRows entries; item labels point into `ctx`, which must
// stay alive for the frame (the caller draws and hit-tests with the same ctx).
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

unsigned long long menuNowMs() {
    using namespace std::chrono;
    return static_cast<unsigned long long>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

float menuUiScale(int screenH) {
    return clampf(static_cast<float>(screenH) / 1080.0f, 0.8f, 2.5f);
}

MenuTable menuRows(int tab, int subTab) { return rowsFor(tab, subTab); }
int menuBuildRows(int tab, int subTab, const MenuListCtx* ctx, MenuRow* out, int cap) {
    return buildRows(tab, subTab, ctx, out, cap);
}
int menuTabCount() { return 6; }
int menuSubTabCount(int tab) { return tab == 3 ? 4 : 0; }
const char* menuTabLabel(int tab) { return (tab >= 0 && tab < 6) ? kTabLabels[tab] : ""; }
const char* menuSubTabLabel(int subTab) { return (subTab >= 0 && subTab < 4) ? kUnsafeSubLabels[subTab] : ""; }

MenuLayout menuLayout(int screenW, int screenH, int tab, int subTab, float posX, float posY,
                      const MenuListCtx* ctx) {
    MenuLayout L;
    const float s = menuUiScale(screenH);
    L.uiScale = s;
    if (tab < 0 || tab > 5) tab = 0;
    if (tab == 3 && (subTab < 0 || subTab > 3)) subTab = 0;

    const float padX = 12.0f * s;
    const float padY = 8.0f * s;
    const float titleH = 30.0f * s;
    const float tabH = 30.0f * s;
    const float subTabH = 30.0f * s;
    const float rowH = 26.0f * s;
    const float hintH = 22.0f * s;
    const float winW = 680.0f * s;  // fits all six tab buttons in one row

    MenuRow rows[MenuLayout::kMaxRows];
    L.rowCount = buildRows(tab, subTab, ctx, rows, MenuLayout::kMaxRows);
    L.tabCount = 6;
    L.subTabCount = (tab == 3) ? 4 : 0;

    const float winH = padY + titleH + tabH + static_cast<float>(L.subTabCount > 0 ? subTabH : 0.0f) +
                       static_cast<float>(L.rowCount) * rowH + rowH /* flash */ + hintH + padY;

    // Position: the stored top-left, or the default top-right corner.
    if (posX < 0.0f || posY < 0.0f) {
        posX = static_cast<float>(screenW) - winW - 24.0f * s;
        posY = 24.0f * s;
    }
    posX = clampf(posX, -(winW - 80.0f * s), static_cast<float>(screenW) - 80.0f * s);
    posY = clampf(posY, 0.0f, static_cast<float>(screenH) - titleH);
    L.window = {posX, posY, winW, winH};
    L.titleBar = {posX + 1.0f, posY + 1.0f, winW - 2.0f, titleH};

    float x = posX + padX;
    const float tabY = posY + padY + titleH;
    for (int i = 0; i < L.tabCount; ++i) {
        L.tabs[i] = {x, tabY, kTabWidths[i] * s, tabH};
        x += kTabWidths[i] * s + 6.0f * s;
    }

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
    L.flashLine = {posX + padX, y, rowW, rowH};
    y += rowH;
    L.hintLine = {posX + padX, y, rowW, hintH};

    // The open skill dropdown overlays the rows below the "Навык: ..." row.
    if (tab == 3 && subTab == 3 && ctx != nullptr && ctx->skillOpen) {
        const int skillCount = (ctx->skillNames != nullptr) ? ctx->skillCount : 0;
        L.dropCount = skillCount < MenuLayout::kDropVisible ? skillCount : MenuLayout::kDropVisible;
        if (L.dropCount <= 0) L.dropCount = 1;  // the "нет данных" placeholder
        const MenuRect& anchor = L.rows[1];  // the SkillPick row
        const float upDownH = 24.0f * s;
        const float dy = anchor.y + anchor.h + 2.0f * s;
        L.dropList = {anchor.x, dy, anchor.w, static_cast<float>(L.dropCount) * rowH + upDownH};
        for (int i = 0; i < L.dropCount; ++i)
            L.dropRows[i] = {anchor.x, dy + static_cast<float>(i) * rowH, anchor.w, rowH};
        const float by = dy + static_cast<float>(L.dropCount) * rowH + 2.0f * s;
        const float bw = (anchor.w - 6.0f * s) * 0.5f;
        L.dropUp = {anchor.x, by, bw, upDownH};
        L.dropDown = {anchor.x + bw + 6.0f * s, by, bw, upDownH};
    }
    return L;
}

Menu::Menu() {
    toggles_[static_cast<int>(MenuAction::ToggleTrackMap) - kFirstToggle] = true;  // map labels on
    toggles_[static_cast<int>(MenuAction::TogglePanel) - kFirstToggle] = true;     // panel on
    toggles_[static_cast<int>(MenuAction::ToggleStale) - kFirstToggle] = true;     // outdated labels on
}

bool Menu::isOn(MenuAction toggle) const {
    const int i = static_cast<int>(toggle) - kFirstToggle;
    return (i >= 0 && i < kToggleCount) ? toggles_[i] : false;
}

void Menu::setToggle(MenuAction toggle, bool value) {
    const int i = static_cast<int>(toggle) - kFirstToggle;
    if (i >= 0 && i < kToggleCount) toggles_[i] = value;
}

MenuAction Menu::hitTest(int screenW, int screenH, float mx, float my, const MenuListCtx* ctx) const {
    if (!open) return MenuAction::None;
    const MenuLayout L = menuLayout(screenW, screenH, tab, subTab, posX, posY, ctx);
    // The open dropdown may extend past the window's bottom - it is still clickable.
    const bool inDropdown = L.dropCount > 0 && (menuRectHit(L.dropList, mx, my) || menuRectHit(L.dropUp, mx, my) ||
                                                menuRectHit(L.dropDown, mx, my));
    if (!menuRectHit(L.window, mx, my) && !inDropdown) return MenuAction::None;

    if (L.dropCount > 0) {  // the dropdown swallows everything it covers
        if (menuRectHit(L.dropUp, mx, my)) return MenuAction::SkillScrollUp;
        if (menuRectHit(L.dropDown, mx, my)) return MenuAction::SkillScrollDown;
        if (menuRectHit(L.dropList, mx, my)) {
            for (int i = 0; i < L.dropCount; ++i)
                if (menuRectHit(L.dropRows[i], mx, my)) return MenuAction::SkillSelect;
            return MenuAction::None;  // padding inside the list
        }
        // A click outside the open dropdown closes it (applied in click()).
    }

    for (int i = 0; i < L.tabCount; ++i)
        if (menuRectHit(L.tabs[i], mx, my)) return static_cast<MenuAction>(static_cast<int>(MenuAction::TabPlayersMaps) + i);
    for (int i = 0; i < L.subTabCount; ++i)
        if (menuRectHit(L.subTabs[i], mx, my)) return static_cast<MenuAction>(static_cast<int>(MenuAction::SubCharacter) + i);

    MenuRow rows[MenuLayout::kMaxRows];
    const int n = buildRows(tab, subTab, ctx, rows, MenuLayout::kMaxRows);
    for (int i = 0; i < L.rowCount && i < n; ++i) {
        if (!menuRectHit(L.rows[i], mx, my)) continue;
        const MenuRow& row = rows[i];
        if (row.kind == RowKind::Info) return MenuAction::None;
        if (row.action == MenuAction::ItemGive)
            return (mx >= L.rows[i].x + L.rows[i].w * 0.78f) ? MenuAction::ItemGive10 : MenuAction::ItemGive;
        return row.action;
    }
    return MenuAction::None;
}

MenuAction Menu::click(int screenW, int screenH, float mx, float my, const MenuListCtx* ctx) {
    itemPickRow_ = -1;
    if (!open) return MenuAction::None;
    const MenuLayout L = menuLayout(screenW, screenH, tab, subTab, posX, posY, ctx);
    const bool inDropdown = L.dropCount > 0 && (menuRectHit(L.dropList, mx, my) || menuRectHit(L.dropUp, mx, my) ||
                                                menuRectHit(L.dropDown, mx, my));
    if (!menuRectHit(L.window, mx, my) && !inDropdown) return MenuAction::None;

    // The open dropdown: select an entry / page / close, swallowing the click.
    if (L.dropCount > 0) {
        const int count = (ctx != nullptr && ctx->skillNames != nullptr) ? ctx->skillCount : 0;
        const int visible = MenuLayout::kDropVisible;
        bool scrolled = false;
        if (menuRectHit(L.dropUp, mx, my)) {
            skillScroll -= visible;
            scrolled = true;
        } else if (menuRectHit(L.dropDown, mx, my)) {
            skillScroll += visible;
            scrolled = true;
        } else if (menuRectHit(L.dropList, mx, my)) {
            for (int i = 0; i < L.dropCount; ++i) {
                if (menuRectHit(L.dropRows[i], mx, my)) {
                    skillSel = skillScroll + i;
                    skillOpen = false;
                    return MenuAction::SkillSelect;
                }
            }
            return MenuAction::None;  // padding inside the list
        } else {
            skillOpen = false;  // the first click outside just closes the dropdown
            return MenuAction::None;
        }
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
        tab = ai - static_cast<int>(MenuAction::TabPlayersMaps);
        if (tab != 3) subTab = 0;
        if (tab != 3) skillOpen = false;
    } else if (ai >= static_cast<int>(MenuAction::SubCharacter) && ai <= static_cast<int>(MenuAction::SubSkills)) {
        subTab = ai - static_cast<int>(MenuAction::SubCharacter);
        skillOpen = false;
    } else if (ai >= kFirstToggle && ai < static_cast<int>(MenuAction::kToggleCount)) {
        toggles_[ai - kFirstToggle] = !toggles_[ai - kFirstToggle];
    } else if (a == MenuAction::ItemPrev || a == MenuAction::ItemNext) {
        // The menu owns its scroll: page by the visible window, clamped to the matches.
        const int visible = MenuListCtx::kItemsVisible;
        const int total = (ctx != nullptr) ? ctx->itemTotal : 0;
        itemScroll += (a == MenuAction::ItemNext) ? visible : -visible;
        int maxScroll = total > visible ? total - visible : 0;
        if (itemScroll > maxScroll) itemScroll = maxScroll;
        if (itemScroll < 0) itemScroll = 0;
    } else if (a == MenuAction::SkillPick) {
        skillOpen = !skillOpen;
        if (skillOpen) {  // keep the selection visible
            const int count = (ctx != nullptr && ctx->skillNames != nullptr) ? ctx->skillCount : 0;
            const int visible = MenuLayout::kDropVisible;
            if (count > visible && skillSel >= skillScroll + visible) skillScroll = skillSel - visible + 1;
            if (skillSel < skillScroll) skillScroll = skillSel;
            if (skillScroll > count - visible) skillScroll = count - visible;
            if (skillScroll < 0) skillScroll = 0;
        }
    } else if (a == MenuAction::ItemGive || a == MenuAction::ItemGive10) {
        MenuRow rows[MenuLayout::kMaxRows];
        const int n = buildRows(tab, subTab, ctx, rows, MenuLayout::kMaxRows);
        for (int i = 0; i < L.rowCount && i < n; ++i) {
            if (menuRectHit(L.rows[i], mx, my) && rows[i].action == MenuAction::ItemGive) {
                itemPickRow_ = i - kItemRowBase;  // index within the visible window
                break;
            }
        }
    }
    return a;  // Heal/Rest/Feed/...: the caller runs the action; None: nothing
}

void Menu::typeSearch(const char* utf8) {
    if (utf8 == nullptr || utf8[0] == '\0') return;
    const size_t len = strlen(itemSearch);
    const size_t add = strlen(utf8);
    if (len + add >= kSearchMax) return;
    memcpy(itemSearch + len, utf8, add + 1);
    itemScroll = 0;  // a new filter starts from the top
}

void Menu::backspaceSearch() {
    size_t len = strlen(itemSearch);
    if (len == 0) return;
    // strip the last UTF-8 character (up to 3 continuation bytes)
    do { --len; } while (len > 0 && (itemSearch[len] & 0xC0) == 0x80);
    itemSearch[len] = '\0';
    itemScroll = 0;
}

void Menu::dragTo(int screenW, int screenH, float x, float y) {
    const MenuLayout L = menuLayout(screenW, screenH, tab, subTab, 0.0f, 0.0f);  // only for the size
    posX = x;
    posY = y;
    posX = clampf(posX, -(L.window.w - 80.0f * L.uiScale), static_cast<float>(screenW) - 80.0f * L.uiScale);
    posY = clampf(posY, 0.0f, static_cast<float>(screenH) - L.titleBar.h);
}

void Menu::flash(bool ok, const char* text) {
    flashOk_ = ok;
    snprintf(flashText_, sizeof(flashText_), "%s", text != nullptr ? text : "");
    flashUntilMs_ = menuNowMs() + 2500;
}

bool Menu::flashText(char* out, size_t cap) const {
    if (menuNowMs() >= flashUntilMs_ || flashText_[0] == '\0') {
        if (cap > 0) out[0] = '\0';
        return false;
    }
    snprintf(out, cap, "%s", flashText_);
    return true;
}

void Menu::formatSettings(const Menu& m, char* out, size_t cap) {
    int n = snprintf(out, cap, "track_on_map %d\narrows %d\npanel %d\nstale %d\nmenu_x %.0f\nmenu_y %.0f\n",
                     m.trackOnMap() ? 1 : 0, m.arrows() ? 1 : 0, m.panel() ? 1 : 0, m.staleLabels() ? 1 : 0,
                     m.posX, m.posY);
    for (int i = 0; i < kToggleCount && n > 0 && static_cast<size_t>(n) < cap; ++i)
        n += snprintf(out + n, cap - static_cast<size_t>(n), "tg %d %d\n", i, m.toggles_[i] ? 1 : 0);
}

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
        // The four display lines and the "tg" lines write the same toggles.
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
