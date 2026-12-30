// The Insert menu: tabs, rows, toggle state, window position (draggable), the skill
// dropdown, the item browser search, settings persistence and the action result flash.
// Pure logic - no Windows and no OpenGL, so it is unit-testable on any platform.
// The row tables below are THE definition of the menu: both the drawing code and the
// mouse hit-testing walk the same rows; dynamic rows (skills, items) come in through a
// MenuListCtx that the game-data layer fills for the frame.
#pragma once
#include <cstddef>
#include <cstdint>

enum class MenuAction {
    None = 0,
    // tabs / sub-tabs
    TabPlayersMaps, TabPlayer, TabSafe, TabUnsafe, TabItems, TabAbout,
    SubCharacter, SubCheats, SubWeapon, SubSkills,
    // ---- toggles (contiguous: stored in Menu::toggles_) -------------------------------------
    ToggleTrackMap,   // player cards on the world map (M)
    ToggleArrows,     // arrows toward other players while playing
    TogglePanel,      // the bottom coordinates panel
    ToggleFullBright, // SAFE: daylight strength -> 1.0 (client-side lighting only)
    // UNSAFE: the game's own debug flags (Prototype 5 "Player")
    ToggleGod, ToggleNoclip, ToggleInvincible, ToggleInvisible, ToggleZombiesNoAttack, ToggleGhost,
    ToggleCarry, ToggleEndurance,
    // UNSAFE: Prototype 5 "Cheat options" + misc flags
    ToggleTimedActions, ToggleBuildCheat, ToggleFarmingCheat, ToggleHealthCheat, ToggleMechanicsCheat,
    ToggleMovablesCheat, ToggleReading, ToggleAdminTag, ToggleRangedEmpty, ToggleFemale,
    // display: remembered ("outdated") positions of players who left render range. Kept
    // LAST on purpose: the settings file stores toggles by index ("tg <n>"), so inserting
    // a toggle in the middle would make existing files switch on the wrong ones.
    ToggleStale,
    kToggleCount,
    // ---- buttons (reported, run by the caller) -------------------------------------------------
    Heal = kToggleCount, Rest, Feed,                       // character actions
    RepairHand, RefillMag, MaxAmmo, NoRecoil, NoMelee,     // weapon (Prototype 5)
    PerksUp, PerksDown, PerksMax,                          // all skills (Prototype 5)
    SkillPick, SkillSelect, SkillScrollUp, SkillScrollDown,  // skill dropdown: open / choose / page
    SkillMinus, SkillPlus,                                 // the selected skill -1 / +1
    ItemPrev, ItemNext,                                    // item browser paging
    ItemGive, ItemGive10,                                  // give the clicked item x1 / x10
    EjectDll,                                              // О проекте: unload the DLL from the game
};

// Read-only information rows (the text is produced by the overlay from live data).
enum class InfoId {
    None = 0,
    PosXY, Cell,                 // tab "Игроки и карты"
    StatHealth, StatEndurance, StatHunger, StatThirst, StatPanic, StatFatigue, StatDrunkenness, StatTemp,
    StatWeight, StatInfection,  // tab "Игрок"
    WarnSafe, WarnUnsafe, WarnItems,  // section headers
    SearchLine,                        // tab "Предметы": the live search query
    ItemCount,                   // tab "Предметы": "found N of M"
    SkillCurrent,                // UNSAFE/Навыки: the selected skill's level
    AboutTitle,                  // О проекте: the DLL name + version (from OverlayFrame)
    AboutText,                   // О проекте: the placeholder line ("text")
};

enum class RowKind { Check, Button, Info };

struct MenuRow {
    RowKind kind;
    MenuAction action;  // for Check/Button
    InfoId info;        // for Info
    const char* label;  // Check/Button text (null: dynamic - composed by the overlay)
};

#define MENU_ROW_CHECK(act, text) {RowKind::Check, act, InfoId::None, text}
#define MENU_ROW_BUTTON(act, text) {RowKind::Button, act, InfoId::None, text}
#define MENU_ROW_INFO(id) {RowKind::Info, MenuAction::None, id, nullptr}

struct MenuRect {
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
};

inline bool menuRectHit(const MenuRect& r, float mx, float my) {
    return mx >= r.x && mx < r.x + r.w && my >= r.y && my < r.y + r.h;
}

// UI scale of the overlay elements (same formula as the bottom panel).
float menuUiScale(int screenH);

struct MenuTable {
    const MenuRow* rows;
    int count;
};

// Rows of a tab (tab 3 = UNSAFE switches by sub-tab; tab 4 = Предметы is dynamic;
// tab 5 = О проекте).
MenuTable menuRows(int tab, int subTab);
int menuTabCount();
int menuSubTabCount(int tab);
const char* menuTabLabel(int tab);
const char* menuSubTabLabel(int subTab);

// Dynamic content of one frame: the perk dropdown and the item browser window. All
// pointers must stay valid while the frame is drawn; filled in by the game-data layer.
struct MenuListCtx {
    static constexpr int kItemsVisible = 9;

    // UNSAFE -> Навыки: the perk dropdown (PerkFactory.PerkList order)
    const char* skillLabel = nullptr;         // "Навык: <name>" row text
    const char* const* skillNames = nullptr;  // localized perk names, skillCount entries
    int skillCount = 0;
    bool skillOpen = false;  // mirrors Menu::skillOpen of this frame (dropdown geometry)
    // Предметы: the visible window of the filtered item list
    const char* const* itemNames = nullptr;  // UTF-8 display names, itemCount entries
    int itemCount = 0;                        // <= kItemsVisible
    int itemTotal = 0;                        // the whole filtered count
    int itemFirst = 0;                        // absolute index of itemNames[0]
    int catalogCount = 0;                      // all items loaded (for "Найдено: N из M")
};

struct MenuLayout {
    static constexpr int kMaxRows = 16;
    static constexpr int kMaxTabs = 6;
    static constexpr int kDropVisible = 8;  // dropdown rows visible at once

    MenuRect window, titleBar;
    MenuRect tabs[kMaxTabs];
    int tabCount = 0;
    MenuRect subTabs[4];
    int subTabCount = 0;
    MenuRect rows[kMaxRows];
    int rowCount = 0;
    MenuRect dropList;                        // the open skill dropdown (tab 3 / sub 3)
    MenuRect dropRows[kDropVisible];
    int dropCount = 0;
    MenuRect dropUp, dropDown;                // dropdown paging buttons under the rows
    MenuRect flashLine, hintLine;
    float uiScale = 1.0f;
};

// Window geometry for the current frame. (posX, posY) = the window's top-left in screen
// pixels, or (-1, -1) for the default top-right corner. `ctx` supplies the dynamic
// rows (skill dropdown, item browser); without it those fall back to placeholders.
MenuLayout menuLayout(int screenW, int screenH, int tab, int subTab, float posX, float posY,
                      const MenuListCtx* ctx = nullptr);

// The rows of this frame, exactly as menuLayout/hitTest see them (dynamic rows included;
// labels may point into `ctx`). Returns the row count. The drawing code uses this so the
// picture and the hit-testing can never diverge.
int menuBuildRows(int tab, int subTab, const MenuListCtx* ctx, MenuRow* out, int cap);

class Menu {
public:
    static constexpr int kSettingsMax = 1024;
    static constexpr int kSearchMax = 40;  // bytes, UTF-8

    Menu();  // the defaults: map labels on, panel on, outdated labels on, arrows off

    bool open = false;
    int tab = 0;     // 0 players/maps, 1 player stats, 2 SAFE, 3 UNSAFE, 4 items, 5 about
    int subTab = 0;  // only for tab 3
    float posX = -1.0f, posY = -1.0f;  // window top-left (-1 = default)

    // UNSAFE -> Навыки: the dropdown state.
    int skillSel = 0;        // index into PerkFactory.PerkList
    bool skillOpen = false;
    int skillScroll = 0;
    // Предметы: the live search buffer and the first visible match.
    char itemSearch[kSearchMax] = {};
    int itemScroll = 0;  // absolute index of the first visible match

    // Toggle state of the checkbox rows (ToggleTrackMap .. ToggleFemale). THIS is the
    // single source of truth: the checkboxes of the "Игроки и карты" tab and what the
    // overlay draws both read it (an earlier version kept them apart, so clicking
    // "Стрелки к игрокам" ticked the box but never switched the arrows on).
    bool isOn(MenuAction toggle) const;
    void setToggle(MenuAction toggle, bool value);

    // What the overlay draws - the display toggles of the "Игроки и карты" tab.
    bool trackOnMap() const { return isOn(MenuAction::ToggleTrackMap); }
    bool arrows() const { return isOn(MenuAction::ToggleArrows); }
    bool panel() const { return isOn(MenuAction::TogglePanel); }
    bool staleLabels() const { return isOn(MenuAction::ToggleStale); }  // remembered positions

    // Action under the given point (screen pixels, y down); None outside the window.
    MenuAction hitTest(int screenW, int screenH, float mx, float my, const MenuListCtx* ctx = nullptr) const;
    // Applies a click: switches tabs, flips the checkbox under the point and returns
    // what was hit. Buttons are only reported - the caller runs them. When an item row
    // is clicked, itemPickRow() tells which of the visible entries it was.
    MenuAction click(int screenW, int screenH, float mx, float my, const MenuListCtx* ctx = nullptr);
    int itemPickRow() const { return itemPickRow_; }

    // Typing into the item search (utf8 may be one character; the buffer is capped).
    void typeSearch(const char* utf8);
    void backspaceSearch();

    // Dragging: moves the window to (x, y) (its top-left), keeping the title bar on screen.
    void dragTo(int screenW, int screenH, float x, float y);

    // Result flash of the last button (auto-expires after ~2.5 s).
    void flash(bool ok, const char* text);
    bool flashText(char* out, size_t cap) const;
    bool flashOk() const { return flashOk_; }

    // Settings file format (the file IO itself lives in the Windows code):
    //   track_on_map 1 / arrows 0 / panel 1 / stale 1 / menu_x -1 / menu_y -1 / tg <n> <0|1>
    static void formatSettings(const Menu& m, char* out, size_t cap);
    static void parseSettings(const char* text, Menu& out);

private:
    unsigned long long flashUntilMs_ = 0;
    bool flashOk_ = false;
    char flashText_[96] = {};
    int itemPickRow_ = -1;  // set by click() for ItemGive / ItemGive10
    bool toggles_[static_cast<int>(MenuAction::kToggleCount) - static_cast<int>(MenuAction::ToggleTrackMap)] = {};
};

// Test seam for the clock.
unsigned long long menuNowMs();
