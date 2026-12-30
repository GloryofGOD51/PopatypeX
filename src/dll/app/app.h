// The application: owns every subsystem and runs once per frame on the game's render
// thread (right before the frame is presented).
//
//   frame():   input -> menu (clicks, dragging, typing) -> game data (player, players,
//              map, stats, cheats) -> overlay
//   applyMenuAction(): the button / toggle the user clicked
//   CheatSync (game/cheatsync.h) keeps the UNSAFE checkboxes in step with the game
//
// This is the only place that knows both the game-data modules and the overlay; the
// modules themselves are independent of each other and of Windows.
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
    static App& instance() { return g_app; }

    // The worker thread started by DllMain: log file, JVM, font, settings, hooks.
    void start(HMODULE module);
    bool ready() const { return ready_.load(); }

    // Render thread, before every frame: handles the input of this frame and draws.
    void frame(HDC hdc);

private:
    void toggleMenu();
    void handleMenuInput(const InputState& in);
    void applyMenuAction(MenuAction action);
    void refreshItems();
    void buildMenuCtx(OverlayStatus status);
    void frameImpl(const InputState& in);
    void saveSettings();
    // The eject button ("О проекте"). Cannot run on the render thread (it is inside our
    // code right now), so a fresh thread waits it out, removes the hooks and frees us.
    void startEject();
    static DWORD WINAPI ejectProc(LPVOID param);

    // Subsystems (order = construction order; all trivially destructible).
    JavaBridge bridge_;
    PlayerList players_;
    MapBridge map_;
    CharacterStatsReader stats_;
    CheatSystem cheats_;
    CheatSync cheatSync_;
    FullBright fullBright_;
    PerkSkills perks_;
    HandItemActions weapon_;
    ItemCatalog catalog_;
    Menu menu_;
    Overlay overlay_;

    // Runtime state of the render thread.
    std::atomic<bool> ready_{false};  // set on the worker thread, read on the render thread
    HMODULE module_ = nullptr;       // our DLL, freed by the eject button
    HANDLE ejectThread_ = nullptr;   // the eject is running (guards a double click)
    bool dragging_ = false;
    float dragOffX_ = 0.0f, dragOffY_ = 0.0f;
    bool logMenuGeometry_ = false;
    bool loggedGeometry_ = false;
    CharacterStats statsBuf_;
    MenuListCtx menuCtx_;
    char perkNames_[64][64] = {};
    const char* perkNamePtrs_[64] = {};
    int perkCount_ = 0;
    CatalogEntry itemWindow_[MenuListCtx::kItemsVisible] = {};
    const char* itemNamePtrs_[MenuListCtx::kItemsVisible] = {};
    int itemWindowCount_ = 0;
    int itemTotal_ = 0;
    char lastItemQuery_[Menu::kSearchMax] = {1};  // != itemSearch -> the filter is dirty
    int lastItemScroll_ = -1;
    wchar_t cfgPath_[MAX_PATH] = {};

    static App g_app;
};
