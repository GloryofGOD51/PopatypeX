#include "app/app.h"

#include <cstdio>
#include <cstring>

#include "app/hooks.h"
#include "app/settings.h"
#include "core/jniutil.h"
#include "game/cheatsync.h"
#include "core/log.h"
#include "render/gl_platform.h"  // glGetIntegerv for the viewport diagnostics lines

App App::g_app;

namespace {
<<<<<<< HEAD
constexpr const char* kVersion = "PopatypeX1 4.3 (Build 42.23 API, modular)";
=======
constexpr const char* kVersion = "PopatypeX1 4.2 (Build 42.23 API, modular)";
>>>>>>> 4dab13a7e5849a37afa205ac2c1f77cd7cb1a1cf
}  // namespace

// ---------------------------------------------------------------------------------------------
// Start-up (worker thread)
// ---------------------------------------------------------------------------------------------

void App::start(HMODULE module) {
    module_ = module;  // the eject button frees the DLL through this handle
    pzlog::open(module);
    pzlog::printf("%s loaded (PID %lu)", kVersion, GetCurrentProcessId());

    // opengl32.dll is loaded when the game creates its window (may be slightly after
    // the injection when using --wait).
    for (int i = 0; i < 300 && GetModuleHandleW(L"opengl32.dll") == nullptr; ++i) Sleep(100);

    // The JVM exists from the very first moment of the process, but be defensive.
    for (int i = 0; i < 300 && !bridge_.attachToVM(); ++i) Sleep(100);
    if (bridge_.ready()) {
        pzlog::printf("connected to Java VM (%s)", bridge_.findGetCreatedJavaVMs() ? "JNI_GetCreatedJavaVMs" : "?");
    } else {
        pzlog::printf("WARNING: Java VM (jvm.dll) not found - the panel will show status only");
    }

    if (!overlay_.buildFont()) pzlog::printf("ERROR: font atlas creation failed - nothing will be drawn");

    settings::buildPath(module, cfgPath_, MAX_PATH);
    settings::load(menu_, cfgPath_);

    ready_.store(false);
    if (hooks::installSwapHooks([](HDC hdc) { App::instance().frame(hdc); }) && overlay_.fontReady()) {
        ready_.store(true);
        pzlog::printf("ready: %s (Insert opens the menu)", kVersion);
    } else {
        pzlog::printf("ERROR: initialization incomplete, overlay disabled");
    }
}

void App::saveSettings() { settings::save(menu_, cfgPath_); }

// The eject button: the render thread is inside our menu code right now, so the actual
// unloading happens on a fresh thread - it waits for the render thread to leave the
// hook, removes the hooks and then frees the DLL with FreeLibraryAndExitThread (the
// supported way to unload yourself; the injector can then load us again).
void App::startEject() {
    if (module_ == nullptr || ejectThread_ != nullptr) return;  // nothing to unload / already busy
    saveSettings();  // the DLL is about to disappear
    menu_.flash(true, u8"Выгружаю DLL...");
    pzlog::printf("menu: eject requested (hooks are being removed)");
    ready_.store(false);  // frame() returns immediately from now on, nothing is drawn
    ejectThread_ = CreateThread(nullptr, 0, ejectProc, this, 0, nullptr);
    if (ejectThread_ == nullptr) {
        ready_.store(true);  // could not start the thread: keep running
        pzlog::printf("ERROR: eject thread did not start (code %lu), staying loaded", GetLastError());
    }
}

DWORD WINAPI App::ejectProc(LPVOID param) {
    auto* app = static_cast<App*>(param);
    hooks::uninstallSwapHooks();  // waits until no thread is executing our hook code
    pzlog::printf("unloaded: hooks removed, the DLL frees itself now");
    pzlog::close();
    FreeLibraryAndExitThread(app->module_, 0);  // does not return
    return 0;
}

// ---------------------------------------------------------------------------------------------
// Menu actions (render thread)
// ---------------------------------------------------------------------------------------------

void App::applyMenuAction(MenuAction action) {
    char note[128];
    switch (action) {
        case MenuAction::ToggleTrackMap:
        case MenuAction::ToggleArrows:
        case MenuAction::TogglePanel:
        case MenuAction::ToggleStale:
            saveSettings();
            return;
        case MenuAction::EjectDll:  // О проекте: unload the DLL
            startEject();
            return;
        case MenuAction::ToggleFullBright: {
            const bool on = menu_.isOn(MenuAction::ToggleFullBright);
            const ClimateResult r = fullBright_.setEnabled(bridge_, on, note, sizeof(note));
            menu_.flash(r == ClimateResult::Ok, note);
            if (r != ClimateResult::Ok) menu_.setToggle(MenuAction::ToggleFullBright, false);
            pzlog::printf("menu: full bright %s -> %s (%s)", on ? "on" : "off", r == ClimateResult::Ok ? "ok" : "failed",
                          fullBright_.pathNote());
            saveSettings();
            return;
        }
        default:
            break;
    }
    // The UNSAFE toggles: apply once, then let the game decide.
    if (const CheatDef* def = cheatByAction(action); def != nullptr) {
        const bool on = menu_.isOn(action);
        cheatSync_.noteUserClick(action);
        const CheatOutcome r = cheats_.set(bridge_, *def, on, note, sizeof(note));
        if (r == CheatOutcome::Rejected || r == CheatOutcome::Unavailable) menu_.setToggle(action, false);
        menu_.flash(r == CheatOutcome::Ok, note);
        saveSettings();
        return;
    }
    auto run = [&](ActionResult r, const char* what) {
        menu_.flash(r == ActionResult::Ok, note);
        pzlog::printf("menu: %s -> %s (%s)", what, r == ActionResult::Ok ? "ok" : "failed", note);
    };
    switch (action) {
        case MenuAction::SkillSelect:      // the dropdown state is already applied
        case MenuAction::SkillScrollUp:
        case MenuAction::SkillScrollDown:
        case MenuAction::ItemPrev:         // the menu applied its own scroll already
        case MenuAction::ItemNext:
            return;
        case MenuAction::SkillMinus:
            run(perks_.perkChange(bridge_, menu_.skillSel, -1, note, sizeof(note)), "skill-");
            return;
        case MenuAction::SkillPlus:
            run(perks_.perkChange(bridge_, menu_.skillSel, +1, note, sizeof(note)), "skill+");
            return;
        case MenuAction::ItemGive:
        case MenuAction::ItemGive10: {
            const int row = menu_.itemPickRow();
            if (row < 0 || row >= itemWindowCount_) return;
            const int count = action == MenuAction::ItemGive10 ? 10 : 1;
            const bool ok = catalog_.give(bridge_, itemWindow_[row].fullName, count, note, sizeof(note));
            menu_.flash(ok, note);
            pzlog::printf("menu: give %s -> %s", itemWindow_[row].fullName, ok ? "ok" : "failed");
            return;
        }
        case MenuAction::Heal: run(stats_.heal(bridge_, note, sizeof(note)), "heal"); return;
        case MenuAction::Rest: run(stats_.rest(bridge_, note, sizeof(note)), "rest"); return;
        case MenuAction::Feed: run(stats_.feed(bridge_, note, sizeof(note)), "feed"); return;
        case MenuAction::RepairHand: run(weapon_.repair(bridge_, note, sizeof(note)), "repair"); return;
        case MenuAction::RefillMag: run(weapon_.refillMagazine(bridge_, note, sizeof(note)), "refill"); return;
        case MenuAction::MaxAmmo: run(weapon_.setMaxAmmo(bridge_, 999, note, sizeof(note)), "maxammo"); return;
        case MenuAction::NoRecoil: run(weapon_.setDelay(bridge_, "setRecoilDelay", 0.0f, note, sizeof(note)), "recoil"); return;
        case MenuAction::NoMelee: run(weapon_.setDelay(bridge_, "setMeleeDelay", 0.0f, note, sizeof(note)), "melee"); return;
        case MenuAction::PerksUp: run(perks_.perksAll(bridge_, 1, 1, note, sizeof(note)), "perks+"); return;
        case MenuAction::PerksDown: run(perks_.perksAll(bridge_, -1, 1, note, sizeof(note)), "perks-"); return;
        case MenuAction::PerksMax: run(perks_.perksAll(bridge_, 1, 10, note, sizeof(note)), "perks max"); return;
        default: break;
    }
}

// Re-runs the item filter when the query or the scroll changed; fills itemWindow_.
void App::refreshItems() {
    int total = 0;
    int n = catalog_.search(menu_.itemSearch, menu_.itemScroll, itemWindow_, MenuListCtx::kItemsVisible, total);
    itemTotal_ = total;
    const int visible = MenuListCtx::kItemsVisible;
    const int maxScroll = total > visible ? total - visible : 0;
    if (menu_.itemScroll > maxScroll) {  // e.g. the query got shorter
        menu_.itemScroll = maxScroll;
        n = catalog_.search(menu_.itemSearch, menu_.itemScroll, itemWindow_, visible, total);
        itemTotal_ = total;
    }
    snprintf(lastItemQuery_, sizeof(lastItemQuery_), "%s", menu_.itemSearch);
    lastItemScroll_ = menu_.itemScroll;
    itemWindowCount_ = n;
    for (int i = 0; i < n && i < MenuListCtx::kItemsVisible; ++i) itemNamePtrs_[i] = itemWindow_[i].display;
}

// Fills the dynamic menu content of this frame: the perk dropdown names and the item
// browser window.
void App::buildMenuCtx(OverlayStatus status) {
    menuCtx_ = MenuListCtx();
    menuCtx_.itemCount = 0;  // default: no items drawn
    if (menu_.tab == 3 && menu_.subTab == 3) {
        if (perkCount_ == 0 && status == OverlayStatus::Ok) {
            perkCount_ = perks_.perkNames(bridge_, perkNames_, 64);
            for (int i = 0; i < perkCount_; ++i) perkNamePtrs_[i] = perkNames_[i];
            if (perkCount_ > 0) pzlog::printf("menu: %d perks loaded for the dropdown", perkCount_);
        }
        menuCtx_.skillNames = perkNamePtrs_;
        menuCtx_.skillCount = perkCount_;
        menuCtx_.skillOpen = menu_.skillOpen;
        if (perkCount_ > 0 && (menu_.skillSel < 0 || menu_.skillSel >= perkCount_)) menu_.skillSel = 0;
        static char skillLabel[96];
        const char* name = (perkCount_ > 0 && perkNames_[menu_.skillSel][0] != '\0') ? perkNames_[menu_.skillSel] : "?";
        snprintf(skillLabel, sizeof(skillLabel), u8"Навык: %s ▾", name);
        menuCtx_.skillLabel = skillLabel;
    }
    if (menu_.tab == 4 && status == OverlayStatus::Ok) {
        if (!catalog_.ready() && !catalog_.ensure(bridge_)) return;  // retry next frame
        if (strcmp(lastItemQuery_, menu_.itemSearch) != 0 || menu_.itemScroll != lastItemScroll_) refreshItems();
        if (itemWindowCount_ < 0) itemWindowCount_ = 0;
        if (itemWindowCount_ > MenuListCtx::kItemsVisible) itemWindowCount_ = MenuListCtx::kItemsVisible;
        menuCtx_.itemNames = itemNamePtrs_;
        menuCtx_.itemCount = itemWindowCount_;
        menuCtx_.itemTotal = itemTotal_;
        menuCtx_.itemFirst = menu_.itemScroll;
        menuCtx_.catalogCount = catalog_.count();
    }
}

// ---------------------------------------------------------------------------------------------
// The frame (render thread)
// ---------------------------------------------------------------------------------------------

void App::toggleMenu() {
    menu_.open = !menu_.open;
    dragging_ = false;
    pzlog::printf("menu: %s", menu_.open ? "open" : "closed");
    logMenuGeometry_ = true;  // log the game viewport once per open
}

void App::handleMenuInput(const InputState& in) {
    if (!menu_.open) {
        dragging_ = false;
        return;
    }
    // Item search typing: only on the items tab, only while the game window is focused.
    if (menu_.tab == 4 && in.gameFocused) typeMenuSearch(menu_);

    if (in.mouseX < 0.0f || in.clientW <= 0) {
        dragging_ = false;
        return;
    }
    const MenuLayout L = menuLayout(in.clientW, in.clientH, menu_.tab, menu_.subTab, menu_.posX, menu_.posY, &menuCtx_);
    if (in.lmbPressed && menuRectHit(L.titleBar, in.mouseX, in.mouseY)) {
        // The press starts a drag instead of a click.
        dragging_ = true;
        // Offset from where the window is actually drawn (posX/posY may still be the
        // "-1 = default position" marker), so the first drag does not make it jump.
        dragOffX_ = in.mouseX - L.window.x;
        dragOffY_ = in.mouseY - L.window.y;
    } else if (dragging_) {
        if (in.lmbDown) {
            menu_.dragTo(in.clientW, in.clientH, in.mouseX - dragOffX_, in.mouseY - dragOffY_);
        } else {
            dragging_ = false;
            saveSettings();  // remember where the menu was left
        }
    } else if (in.lmbPressed) {
        // The ctx comes from the previous frame - exactly what was drawn and what
        // the user is clicking at (dropdown rows, item rows).
        const MenuAction action = menu_.click(in.clientW, in.clientH, in.mouseX, in.mouseY, &menuCtx_);
        static int clickLogs = 0;
        if (clickLogs < 8 && action != MenuAction::None) {  // the first clicks are the interesting ones
            ++clickLogs;
            pzlog::printf("menu: click at %.0f,%.0f (client %dx%d) = action %d", in.mouseX, in.mouseY, in.clientW,
                          in.clientH, static_cast<int>(action));
        }
        if (action != MenuAction::None) applyMenuAction(action);
    }
}

// MSVC only: an unexpected access violation inside the overlay must never take the
// game down - hide the frame instead. (MinGW has no __try; the code is defensive.)
void App::frame(HDC hdc) {
    if (!ready_) return;
    const InputState in = pollInput(hdc);
#ifdef _MSC_VER
    __try {
        frameImpl(in);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        static volatile LONG reported = 0;
        if (InterlockedCompareExchange(&reported, 1, 0) == 0) {
            pzlog::printf("ERROR: exception 0x%08lX in overlay, overlay hidden", GetExceptionCode());
        }
    }
#else
    frameImpl(in);
#endif
}

void App::frameImpl(const InputState& in) {
    if (in.insertPressed) toggleMenu();

    // F9: dump the whole UI tree into the log file (diagnostics for the map labels).
    if (in.f9Pressed && in.hasGlContext) {
        GLint vp[4] = {0, 0, 0, 0};
        glGetIntegerv(GL_VIEWPORT, vp);
        map_.dumpUIReport(bridge_, vp[2], vp[3]);
    }

    handleMenuInput(in);
    if (!in.hasGlContext || in.clientW <= 0) return;
    const int clientW = in.clientW, clientH = in.clientH;
    if (!loggedGeometry_) {  // one line right after startup: the two sizes
        loggedGeometry_ = true;
        GLint vp[4] = {0, 0, 0, 0};
        glGetIntegerv(GL_VIEWPORT, vp);
        pzlog::printf("screen: window client %dx%d, game GL viewport %d,%d %dx%d", clientW, clientH, vp[0], vp[1], vp[2], vp[3]);
    }
    if (menu_.open && logMenuGeometry_) {
        logMenuGeometry_ = false;
        GLint vp[4] = {0, 0, 0, 0};
        glGetIntegerv(GL_VIEWPORT, vp);
        pzlog::printf("menu: client %dx%d, game viewport %dx%d at %d,%d", clientW, clientH, vp[2], vp[3], vp[0], vp[1]);
    }

    PlayerInfo info;
    OverlayStatus status;
    const char* error = nullptr;
    if (!bridge_.ready()) {
        status = OverlayStatus::WaitingVM;
    } else if (bridge_.readPlayer(info)) {
        status = OverlayStatus::Ok;
    } else if (strstr(bridge_.lastError(), "no local player") != nullptr) {
        status = OverlayStatus::NoPlayer;  // main menu / loading screen
    } else {
        status = OverlayStatus::Error;  // e.g. a class name changed in a game update
        error = bridge_.lastError();
    }

    const bool trackOnMap = menu_.trackOnMap(), arrows = menu_.arrows(), panel = menu_.panel();
    // The player list is needed by the map cards and by the arrows.
    if (trackOnMap || arrows) players_.update(bridge_);
    map_.update(bridge_, players_, clientW, clientH, trackOnMap);

    if (status == OverlayStatus::Ok) {
        cheatSync_.sync(cheats_, bridge_, menu_, GetTickCount64());
        if (fullBright_.needsPerFrame()) fullBright_.maintain(bridge_);  // legacy builds only
    }

    OverlayFrame frame;
    frame.info = &info;
    frame.status = status;
    frame.error = error;
    frame.drawPanel = panel;
    frame.showStale = menu_.staleLabels();  // remembered positions of players out of range
    if (trackOnMap) frame.map = &map_.state();
    if (arrows) {
        // Diagnostics: the arrows need OTHER players in render range. One line whenever
        // that number or its source changes, so "no arrows" is explainable from the log.
        static int lastLive = -1;
        static char lastSource[32] = "";
        const int live = players_.list().liveRemote();
        if (live != lastLive || strcmp(lastSource, players_.source()) != 0) {
            lastLive = live;
            snprintf(lastSource, sizeof(lastSource), "%s", players_.source());
            pzlog::printf("arrows: %d other player(s) in range (players via %s), map %s", live, players_.source(),
                          map_.state().open ? "open - arrows hidden" : "closed - arrows shown");
        }
        if (status == OverlayStatus::Ok && !map_.state().open) frame.players = &players_.list();
    }
    if (menu_.open) {
        frame.menu = &menu_;
        frame.dragging = dragging_;
        buildMenuCtx(status);
        frame.list = &menuCtx_;
        // The "Игрок" tab shows live numbers.
        if (menu_.tab == 1 && status == OverlayStatus::Ok) {
            if (stats_.readStats(bridge_, statsBuf_)) frame.stats = &statsBuf_;
        }
        if (menu_.tab == 3 && menu_.subTab == 3 && status == OverlayStatus::Ok) {
            int level = -1;
            if (perks_.readPerkLevel(bridge_, menu_.skillSel, level)) frame.perkLevel = level;
        }
        frame.aboutVersion = kVersion;  // О проекте: the name + version line
    }
    frame.mouseX = in.mouseX;
    frame.mouseY = in.mouseY;
    overlay_.render(clientW, clientH, frame);
}
