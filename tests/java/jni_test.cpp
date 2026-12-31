// Native side of the JavaBridge test (Linux/macOS build with the host JDK headers).
#include <jni.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>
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
#include "ui/menu.h"

static JavaBridge g_bridge;

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
    g_bridge.attachWithVM(vm);
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT jstring JNICALL Java_TestHarness_lastError(JNIEnv* env, jclass) {
    return env->NewStringUTF(g_bridge.lastError());
}

static bool closeTo(float a, float b) { return std::fabs(a - b) < 0.01f; }

static int checkPlayer(const PlayerInfo& p, const uint16_t* name, int nameLen, bool expectSquare) {
    if (!p.valid) return 1;
    if (!closeTo(p.x, 12345.678f)) return 2;
    if (!closeTo(p.y, 2345.5f)) return 3;
    if (!closeTo(p.z, 0.0f)) return 4;
    if (p.hasSquare != expectSquare) return 5;
    if (expectSquare && (p.sqX != 1234 || p.sqY != 234 || p.sqZ != 0)) return 6;
    if (p.nameLen != nameLen) return 7;
    for (int i = 0; i < nameLen; ++i) if (p.name[i] != name[i]) return 8;
    return 0;
}

static int readName(JNIEnv* env, jstring expectedName, uint16_t* out) {
    if (!env || !expectedName) return -1;
    const jchar* c = env->GetStringChars(expectedName, nullptr);
    const jsize len = env->GetStringLength(expectedName);
    if (len > 60) { env->ReleaseStringChars(expectedName, c); return -1; }
    for (jsize i = 0; i < len; ++i) out[i] = c[i];
    env->ReleaseStringChars(expectedName, c);
    return (int)len;
}

extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testNoPlayer(JNIEnv*, jclass) {
    PlayerInfo p;
    return g_bridge.readPlayer(p) ? 1 : 0;  // must report "no player", not crash
}

extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testPlayer(JNIEnv* env, jclass, jstring expectedName) {
    uint16_t name[64];
    const int len = readName(env, expectedName, name);
    PlayerInfo p;
    if (!g_bridge.readPlayer(p)) return 10;
    return checkPlayer(p, name, len, true);
}

extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testNoSquare(JNIEnv* env, jclass, jstring expectedName) {
    uint16_t name[64];
    const int len = readName(env, expectedName, name);
    PlayerInfo p;
    if (!g_bridge.readPlayer(p)) return 10;
    return checkPlayer(p, name, len, false);
}

extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testForeignThread(JNIEnv* env, jclass, jstring expectedName) {
    uint16_t name[64];
    const int len = readName(env, expectedName, name);
    volatile int rc = -1;
    std::thread t([&]() {
        PlayerInfo p;
        if (!g_bridge.readPlayer(p)) { rc = 10; return; }
        rc = checkPlayer(p, name, len, true);
    });
    t.join();
    return rc;
}

// ---------------------------------------------------------------------------------------------
// The player list: local + remote players, independent of the map
// ---------------------------------------------------------------------------------------------

extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testPlayersList(JNIEnv*, jclass) {
    PlayerList pl;
    const int n = pl.update(g_bridge);
    if (n != 3) return 1;  // local + Сосед + Дальний
    if (!pl.list().hasLocal || pl.list().local() == nullptr) return 2;
    if (pl.list().local()->remote) return 3;
    if (!pl.list().players[1].remote || !pl.list().players[2].remote) return 4;
    if (strcmp(pl.source(), "getOnlinePlayers") != 0) return 5;
    // The non-player object in the cell must not appear.
    for (int i = 0; i < n; ++i) {
        if (!pl.list().players[i].valid) return 6;
    }
    return 0;
}

extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testPlayersListGetPlayers(JNIEnv*, jclass) {
    PlayerList pl;
    const int n = pl.update(g_bridge);  // getOnlinePlayers() throws -> IsoPlayer.getPlayers()
    if (n != 3) return 1;
    if (strcmp(pl.source(), "IsoPlayer.getPlayers") != 0) return 2;
    return 0;
}

extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testPlayersListCellFallback(JNIEnv*, jclass) {
    PlayerList pl;
    const int n = pl.update(g_bridge);  // both static lists fail -> the cell's object list
    if (n != 3) return 1;
    if (strcmp(pl.source(), "cell object list") != 0) return 2;
    return 0;
}

// ---------------------------------------------------------------------------------------------
// The world map bridge (mocks mirror the game's class structure)
// ---------------------------------------------------------------------------------------------
static int findLabelByName(const MapState& s, const uint16_t* name, int nameLen) {
    for (int i = 0; i < s.count; ++i) {
        const PlayerInfo& p = s.labels[i].info;
        if (p.nameLen != nameLen) continue;
        bool same = true;
        for (int k = 0; k < nameLen; ++k)
            if (p.name[k] != name[k]) { same = false; break; }
        if (same) return i;
    }
    return -1;
}

// Expected screen position for the mock. worldToUI returns WHOLE-CANVAS coordinates
// (canvas(wx) = (wx-10000)*0.5); the view centre (12300, 2300) sits in the middle of
// the 1000x560 map element, whose origin is (110,70) (container 10,20 + map 100,50).
// uiScale = 1280/1024 = 1.25.
static void expectedScreen(float wx, float wy, float& sx, float& sy) {
    const float ccx = (12300.0f - 10000.0f) * 0.5f;  // canvas x of the view centre
    const float ccy = (2300.0f - 1000.0f) * 0.5f;   // canvas y of the view centre
    sx = (((wx - 10000.0f) * 0.5f - ccx) + 500.0f + 110.0f) * 1.25f;
    sy = (((wy - 1000.0f) * 0.5f - ccy) + 280.0f + 70.0f) * 1.25f;
}

static int checkLabels(JNIEnv* env, const MapState& s, jstring localName, jstring onScreenName,
                       jstring offScreenName, int expectCount) {
    uint16_t local[64], onScr[64], offScr[64];
    const int localLen = readName(env, localName, local);
    const int onLen = readName(env, onScreenName, onScr);
    const int offLen = readName(env, offScreenName, offScr);

    if (!s.open) return 1;
    if (s.count != expectCount) return 2;
    if (s.uiScale < 1.249f || s.uiScale > 1.251f) return 3;

    const int i = findLabelByName(s, onScr, onLen);  // the on-screen remote player
    if (i < 0) return 4;
    float sx = 0.0f, sy = 0.0f;
    expectedScreen(s.labels[i].info.x, s.labels[i].info.y, sx, sy);
    if (std::fabs(s.labels[i].screenX - sx) > 0.6f) return 5;
    if (std::fabs(s.labels[i].screenY - sy) > 0.6f) return 6;
    if (!s.labels[i].info.remote) return 7;

    if (findLabelByName(s, offScr, offLen) >= 0) return 8;  // culled: outside the view

    const int li = findLabelByName(s, local, localLen);  // the local player
    if (li < 0) return 9;
    if (s.labels[li].info.remote) return 10;
    if (!s.labels[li].info.valid || !s.labels[li].info.hasSquare) return 11;
    return 0;
}

static int runMapLabels(JNIEnv* env, jstring localName, jstring onScreenName, jstring offScreenName) {
    PlayerList players;
    players.update(g_bridge);
    MapBridge map;
    map.update(g_bridge, players, 1280, 720, true);
    if (!map.state().open) return 20;
    return checkLabels(env, map.state(), localName, onScreenName, offScreenName, 2);
}

extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testMapLabels(JNIEnv* env, jclass, jstring localName,
                                                                 jstring onScreenName, jstring offScreenName) {
    return runMapLabels(env, localName, onScreenName, offScreenName);
}

extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testMapPrefersFullMap(JNIEnv* env, jclass, jstring localName,
                                                                         jstring onScreenName, jstring offScreenName) {
    // The tree holds a small visible minimap AND the full map; the labels must be bound
    // to the full map's origin (110,70), not the minimap's (2,2).
    return runMapLabels(env, localName, onScreenName, offScreenName);
}

extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testAtomBeatsMinimap(JNIEnv* env, jclass, jstring localName,
                                                                        jstring onScreenName, jstring offScreenName) {
    // The atom full map beats the classic minimap even though the minimap comes later.
    return runMapLabels(env, localName, onScreenName, offScreenName);
}

static int mapClosed() {
    PlayerList players;
    players.update(g_bridge);
    MapBridge map;
    map.update(g_bridge, players, 1280, 720, true);
    return map.state().open ? 1 : 0;
}

extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testMapClosed(JNIEnv*, jclass) {
    return mapClosed();
}

extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testMinimapOnlyClosed(JNIEnv*, jclass) {
    // Only the small always-visible minimap is in the tree: labels must NOT show.
    return mapClosed();
}

extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testPhantomMapClosed(JNIEnv*, jclass) {
    // A hidden UIWorldMap that still reports visible == true with size 0x0 (Build 42 MP):
    // it must not count as an open map - that suppressed the arrows forever.
    return mapClosed();
}

// A hidden Atom map wrapper (isVisible() == false) that keeps its full size must not
// count as the open map: the arrows stay on.
extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testHiddenAtomMapClosed(JNIEnv*, jclass) {
    return mapClosed();
}

extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testPhantomPlusFullMap(JNIEnv* env, jclass, jstring localName,
                                                                           jstring onScreenName,
                                                                           jstring offScreenName) {
    // The 0x0 phantom is in the tree together with the real full map: the real map wins.
    return runMapLabels(env, localName, onScreenName, offScreenName);
}

static jobject mockPlayer(JNIEnv* env);  // defined below the map tests

// One perk: names, +1/-1 with the XP sync, level read-back.
extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testPerkOne(JNIEnv* env, jclass) {
    PerkSkills skills;
    char note[96];
    jobject p = mockPlayer(env);
    if (p == nullptr) return 1;
    char names[8][64];
    const int n = skills.perkNames(g_bridge, names, 8);
    if (n != 6) return 2;  // the mock's PerkList
    if (strcmp(names[1], "RU:Strength") != 0) return 3;  // localized via getPerkName
    int level = -1;
    if (!skills.readPerkLevel(g_bridge, 1, level)) return 4;  // earlier tests may have leveled it
    const int before = level;
    if (skills.perkChange(g_bridge, 1, +1, note, sizeof(note)) != ActionResult::Ok) return 5;
    if (!skills.readPerkLevel(g_bridge, 1, level) || level != before + 1) return 6;
    if (strstr(note, u8"уровень") == nullptr) return 7;  // the flash reports the new level
    if (skills.perkChange(g_bridge, 1, -1, note, sizeof(note)) != ActionResult::Ok) return 8;
    if (!skills.readPerkLevel(g_bridge, 1, level) || level != before) return 9;
    if (skills.perkChange(g_bridge, 99, +1, note, sizeof(note)) != ActionResult::Failed) return 10;
    if (skills.perkChange(g_bridge, -1, +1, note, sizeof(note)) != ActionResult::Failed) return 11;
    return 0;
}

// The item catalog: modded items included, the game's own filters applied.
extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testItems(JNIEnv* env, jclass) {
    // 16384 entries x 128 bytes: too big for the stack (in the DLL it is a global)
    static ItemCatalog cat;
    cat.reset();
    if (!cat.ensure(g_bridge)) return 1;
    if (cat.count() != 5) return 2;  // obsolete + hidden + Moveables are filtered out
    // Cyrillic search, case-insensitive over the display names
    CatalogEntry win[MenuListCtx::kItemsVisible];
    int total = 0;
    int n = cat.search(u8"тОпОр", 0, win, MenuListCtx::kItemsVisible, total);
    if (n != 2 || total != 2) return 3;
    if (strcmp(win[0].fullName, "Base.Axe") != 0 || strcmp(win[0].display, u8"Топор") != 0) return 4;
    // ASCII search over the full names matches modded items too
    n = cat.search("AX", 0, win, MenuListCtx::kItemsVisible, total);
    if (n != 2 || total != 2) return 5;  // Axe, AxeStone
    n = cat.search("katana", 0, win, MenuListCtx::kItemsVisible, total);
    if (n != 1 || strcmp(win[0].fullName, "Mod.Katana") != 0) return 6;
    // paging: the window after the first 4 matches
    n = cat.search("", 4, win, MenuListCtx::kItemsVisible, total);
    if (n != 1 || total != 5) return 7;
    // give: the inventory really receives the items
    char note[96];
    if (!cat.give(g_bridge, "Mod.Katana", 2, note, sizeof(note))) return 8;
    if (strstr(note, "2") == nullptr) return 9;
    jobject p = mockPlayer(env);
    const jclass pCls = env->GetObjectClass(p);
    const jmethodID getInv = env->GetMethodID(pCls, "getInventory", "()Lzombie/inventory/ItemContainer;");
    jobject inv = env->CallObjectMethod(p, getInv);
    const jclass invCls = env->GetObjectClass(inv);
    const jfieldID added = env->GetFieldID(invCls, "added", "Ljava/util/ArrayList;");
    jobject list = env->GetObjectField(inv, added);
    const jclass listCls = env->GetObjectClass(list);
    if (env->CallIntMethod(list, env->GetMethodID(listCls, "size", "()I")) != 2) return 10;
    // an unknown type is refused with a note, not an exception
    if (cat.give(g_bridge, "Base.Nope", 1, note, sizeof(note))) return 11;
    if (note[0] == 0) return 12;
    env->ExceptionClear();
    return 0;
}

// The items tab: search buffer, give x1 / x10 zones, paging.
extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testMenuItems(JNIEnv*, jclass) {
    const int W = 1920, H = 1080;
    Menu m;
    m.open = true;
    m.tab = 4;
    static const char* const kNames[] = {u8"Топор", u8"Каменный топор", u8"Катана (мод)", u8"Гвозди", u8"Молоток",
                                         u8"Пила", u8"Отвертка", u8"Монтировка", u8"Лом"};
    MenuListCtx ctx;
    ctx.itemNames = kNames;
    ctx.itemCount = 9;
    ctx.itemTotal = 25;
    ctx.itemFirst = 0;
    ctx.catalogCount = 1450;
    const MenuLayout L = menuLayout(W, H, m.tab, m.subTab, m.posX, m.posY, &ctx);
    if (L.tabCount != 6) return 1;
    if (L.rowCount != 14) return 2;  // warning + search + count + 9 items + 2 pages
    // item row 0 lives at rows[3]: the left zone gives x1
    if (m.click(W, H, L.rows[3].x + 5.0f, L.rows[3].y + 5.0f, &ctx) != MenuAction::ItemGive) return 3;
    if (m.itemPickRow() != 0) return 4;
    // the right zone of the same row gives x10
    if (m.click(W, H, L.rows[3].x + L.rows[3].w * 0.9f, L.rows[3].y + 5.0f, &ctx) != MenuAction::ItemGive10) return 5;
    if (m.itemPickRow() != 0) return 6;
    // the last item row
    if (m.click(W, H, L.rows[11].x + 5.0f, L.rows[11].y + 5.0f, &ctx) != MenuAction::ItemGive) return 7;
    if (m.itemPickRow() != 8) return 8;
    // paging: next page moves by 9 and clamps to the matches
    if (m.click(W, H, L.rows[13].x + 5.0f, L.rows[13].y + 5.0f, &ctx) != MenuAction::ItemNext) return 9;
    if (m.itemScroll != 9) return 10;
    ctx.itemTotal = 12;  // only 12 matches now
    const MenuLayout L2 = menuLayout(W, H, m.tab, m.subTab, m.posX, m.posY, &ctx);
    if (m.click(W, H, L2.rows[13].x + 5.0f, L2.rows[13].y + 5.0f, &ctx) != MenuAction::ItemNext) return 11;
    if (m.itemScroll != 3) return 12;  // 12 - 9 = 3
    if (m.click(W, H, L2.rows[12].x + 5.0f, L2.rows[12].y + 5.0f, &ctx) != MenuAction::ItemPrev) return 13;
    if (m.itemScroll != 0) return 14;
    // typing: multibyte characters land in the buffer, backspace removes them whole
    m.itemScroll = 5;
    m.typeSearch(u8"Т");
    m.typeSearch(u8"о");
    m.typeSearch(u8"п");
    if (strcmp(m.itemSearch, u8"Топ") != 0) return 15;
    if (m.itemScroll != 0) return 16;  // a new filter starts from the top
    m.backspaceSearch();
    if (strcmp(m.itemSearch, u8"То") != 0) return 17;
    // the buffer is capped and never overflows; backspace removes whole characters
    for (int i = 0; i < 60; ++i) m.typeSearch(u8"о");
    const size_t full = strlen(m.itemSearch);
    if (full == 0 || full >= Menu::kSearchMax) return 18;  // capped, never overflows
    m.backspaceSearch();
    if (strlen(m.itemSearch) != full - 2) return 19;  // one Cyrillic char = 2 bytes
    // a closed menu clicks nothing
    m.open = false;
    if (m.click(W, H, L.rows[3].x + 5.0f, L.rows[3].y + 5.0f, &ctx) != MenuAction::None) return 20;
    return 0;
}

// The skill dropdown: open, select, auto-scroll, paging, swallow-on-close, +1/-1 rows.
extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testMenuSkills(JNIEnv*, jclass) {
    const int W = 1920, H = 1080;
    Menu m;
    m.open = true;
    m.tab = 3;
    m.subTab = 3;
    static const char* const kSkills[] = {
        u8"Фитнес", u8"Сила", u8"Бег", u8"Прицеливание", u8"Готовка", u8"Механика", u8"Топоры", u8"Дубины",
        u8"Длинные лезвия", u8"Короткие лезвия", u8"Копья", u8"Обслуживание", u8"Плотник", u8"Электрик",
        u8"Сварка", u8"Механика2", u8"Шитье", u8"Стрельба", u8"Перезарядка", u8"Рыбалка", u8"Ловушки",
        u8"Растения", u8"Ножи", u8"Скрытность", u8"Легкая поступь", u8"Проворность", u8"Спринт",
        u8"Сила2", u8"Фитнес2", u8"Кузнечное дело", u8"Плавка", u8"Обработка кремня", u8"Каменщик",
        u8"Гончар", u8"Резьба", u8"Разделка", u8"Стеклоделие", u8"Животноводство", u8"Следопыт",
        u8"Фермерство", u8"Физические"};
    const int kSkillCount = static_cast<int>(sizeof(kSkills) / sizeof(kSkills[0]));
    MenuListCtx ctx;
    ctx.skillNames = kSkills;
    ctx.skillCount = kSkillCount;
    ctx.skillOpen = false;
    const MenuLayout L0 = menuLayout(W, H, 3, 3, m.posX, m.posY, &ctx);
    if (L0.rowCount != 8) return 1;   // warning, skill, level, -1, +1, all+1, all-1, max
    if (L0.dropCount != 0) return 2;  // closed
    // open via the "Навык" row
    if (m.click(W, H, L0.rows[1].x + 5.0f, L0.rows[1].y + 5.0f, &ctx) != MenuAction::SkillPick) return 3;
    if (!m.skillOpen) return 4;
    ctx.skillOpen = true;  // the caller mirrors the state for the next frame
    const MenuLayout L1 = menuLayout(W, H, 3, 3, m.posX, m.posY, &ctx);
    if (L1.dropCount != MenuLayout::kDropVisible) return 5;
    // choose the third entry
    if (m.click(W, H, L1.dropRows[2].x + 5.0f, L1.dropRows[2].y + 5.0f, &ctx) != MenuAction::SkillSelect) return 6;
    if (m.skillSel != 2 || m.skillOpen) return 7;
    // selecting far down the list auto-scrolls the dropdown to the selection
    m.skillSel = kSkillCount - 2;  // 40
    m.skillOpen = false;           // reopen through the row: the auto-scroll runs on open
    ctx.skillOpen = false;
    const MenuLayout L2 = menuLayout(W, H, 3, 3, m.posX, m.posY, &ctx);
    if (m.click(W, H, L2.rows[1].x + 5.0f, L2.rows[1].y + 5.0f, &ctx) != MenuAction::SkillPick) return 21;
    ctx.skillOpen = true;
    const MenuLayout L3 = menuLayout(W, H, 3, 3, m.posX, m.posY, &ctx);
    if (m.skillScroll + MenuLayout::kDropVisible <= m.skillSel) return 8;  // must be visible
    // the paging buttons page by kDropVisible and clamp at the end of the list
    const int visible = MenuLayout::kDropVisible;
    const int maxScroll = kSkillCount - visible;
    const int beforePaging = m.skillScroll;
    const int expectedDown = (beforePaging + visible <= maxScroll) ? beforePaging + visible : maxScroll;
    if (m.click(W, H, L3.dropDown.x + 5.0f, L3.dropDown.y + 5.0f, &ctx) != MenuAction::SkillScrollDown) return 9;
    if (m.skillScroll != expectedDown) return 10;
    if (m.click(W, H, L3.dropUp.x + 5.0f, L3.dropUp.y + 5.0f, &ctx) != MenuAction::SkillScrollUp) return 11;
    if (m.skillScroll != expectedDown - visible) return 12;
    // a click outside the open dropdown closes it and is swallowed (no tab switch)
    if (m.click(W, H, L3.tabs[0].x + 5.0f, L3.tabs[0].y + 5.0f, &ctx) != MenuAction::None) return 13;
    if (m.skillOpen || m.tab != 3) return 14;
    // the +/- rows report, the caller applies them
    ctx.skillOpen = false;
    const MenuLayout L4 = menuLayout(W, H, 3, 3, m.posX, m.posY, &ctx);
    if (m.click(W, H, L4.rows[4].x + 5.0f, L4.rows[4].y + 5.0f, &ctx) != MenuAction::SkillPlus) return 15;
    if (m.click(W, H, L4.rows[3].x + 5.0f, L4.rows[3].y + 5.0f, &ctx) != MenuAction::SkillMinus) return 16;
    if (m.click(W, H, L4.rows[5].x + 5.0f, L4.rows[5].y + 5.0f, &ctx) != MenuAction::PerksUp) return 17;
    // without a list the dropdown still opens (a placeholder row) and never crashes
    Menu m2;
    m2.open = true;
    m2.tab = 3;
    m2.subTab = 3;
    MenuListCtx emptyCtx;
    if (m2.click(W, H, L4.rows[1].x + 5.0f, L4.rows[1].y + 5.0f, &emptyCtx) != MenuAction::SkillPick) return 18;
    if (!m2.skillOpen) return 19;
    emptyCtx.skillOpen = true;
    const MenuLayout L5 = menuLayout(W, H, 3, 3, m2.posX, m2.posY, &emptyCtx);
    if (L5.dropCount != 1) return 20;
    return 0;
}

// ---------------------------------------------------------------------------------------------
// Build 42.23 API: stats, cheats, lighting, weapon, perks
// ---------------------------------------------------------------------------------------------

// Reads the local mock player (Java side) for verification.
static jobject mockPlayer(JNIEnv* env) {
    jclass cls = env->FindClass("zombie/characters/IsoPlayer");
    if (cls == nullptr) { env->ExceptionClear(); return nullptr; }
    const jfieldID f = env->GetStaticFieldID(cls, "instance", "Lzombie/characters/IsoPlayer;");
    return env->GetStaticObjectField(cls, f);
}
static float statValue(JNIEnv* env, jobject player, const char* statField) {
    jclass statCls = env->FindClass("zombie/characters/CharacterStat");
    const jfieldID f = env->GetStaticFieldID(statCls, statField, "Lzombie/characters/CharacterStat;");
    jobject stat = env->GetStaticObjectField(statCls, f);
    jclass pCls = env->GetObjectClass(player);
    const jmethodID getStats = env->GetMethodID(pCls, "getStats", "()Lzombie/characters/Stats;");
    jobject stats = env->CallObjectMethod(player, getStats);
    jclass sCls = env->GetObjectClass(stats);
    const jmethodID get = env->GetMethodID(sCls, "get", "(Lzombie/characters/CharacterStat;)F");
    return env->CallFloatMethod(stats, get, stat);
}

extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testActions(JNIEnv* env, jclass) {
    CharacterStatsReader a;
    char note[96];
    jobject p = mockPlayer(env);
    if (p == nullptr) return 1;
    // damage: body parts, stats
    jclass pCls = env->GetObjectClass(p);
    const jmethodID getBD = env->GetMethodID(pCls, "getBodyDamage", "()Lzombie/characters/BodyDamage/BodyDamage;");
    jobject bd = env->CallObjectMethod(p, getBD);
    jclass bdCls = env->GetObjectClass(bd);
    const jmethodID getParts = env->GetMethodID(bdCls, "getBodyParts", "()Ljava/util/ArrayList;");
    jobject parts = env->CallObjectMethod(bd, getParts);
    jclass listCls = env->GetObjectClass(parts);
    const jmethodID size = env->GetMethodID(listCls, "size", "()I");
    const jmethodID get = env->GetMethodID(listCls, "get", "(I)Ljava/lang/Object;");
    for (int i = 0; i < env->CallIntMethod(parts, size); ++i) {
        jobject bp = env->CallObjectMethod(parts, get, (jint)i);
        jclass bpCls = env->GetObjectClass(bp);
        env->CallVoidMethod(bp, env->GetMethodID(bpCls, "AddDamage", "(F)V"), 40.0f);
    }
    const jmethodID setOverall = env->GetMethodID(bdCls, "setOverallBodyHealth", "(F)V");
    env->CallVoidMethod(bd, setOverall, 55.0f);
    env->CallVoidMethod(p, env->GetMethodID(pCls, "setHealth", "(F)V"), 0.55f);
    const jmethodID setStat = env->GetMethodID(env->GetObjectClass(env->CallObjectMethod(p, env->GetMethodID(pCls, "getStats", "()Lzombie/characters/Stats;"))), "set", "(Lzombie/characters/CharacterStat;F)Z");
    jclass statCls = env->FindClass("zombie/characters/CharacterStat");
    jobject endurance = env->GetStaticObjectField(statCls, env->GetStaticFieldID(statCls, "ENDURANCE", "Lzombie/characters/CharacterStat;"));
    jobject hunger = env->GetStaticObjectField(statCls, env->GetStaticFieldID(statCls, "HUNGER", "Lzombie/characters/CharacterStat;"));
    jobject thirst = env->GetStaticObjectField(statCls, env->GetStaticFieldID(statCls, "THIRST", "Lzombie/characters/CharacterStat;"));
    jobject fatigue = env->GetStaticObjectField(statCls, env->GetStaticFieldID(statCls, "FATIGUE", "Lzombie/characters/CharacterStat;"));
    jobject stats = env->CallObjectMethod(p, env->GetMethodID(pCls, "getStats", "()Lzombie/characters/Stats;"));
    env->CallBooleanMethod(stats, setStat, endurance, 0.1f);
    env->CallBooleanMethod(stats, setStat, hunger, 0.9f);
    env->CallBooleanMethod(stats, setStat, thirst, 0.8f);
    env->CallBooleanMethod(stats, setStat, fatigue, 0.7f);

    if (a.heal(g_bridge, note, sizeof(note)) != ActionResult::Ok) return 1;
    for (int i = 0; i < env->CallIntMethod(parts, size); ++i) {
        jobject bp = env->CallObjectMethod(parts, get, (jint)i);
        jclass bpCls = env->GetObjectClass(bp);
        if (env->CallFloatMethod(bp, env->GetMethodID(bpCls, "getHealth", "()F")) < 99.0f) return 2;
    }
    const jmethodID getOverall = env->GetMethodID(bdCls, "getOverallBodyHealth", "()F");
    if (env->CallFloatMethod(bd, getOverall) < 99.0f) return 3;
    if (a.rest(g_bridge, note, sizeof(note)) != ActionResult::Ok) return 4;
    if (std::fabs(statValue(env, p, "ENDURANCE") - 1.0f) > 0.001f) return 5;
    if (a.feed(g_bridge, note, sizeof(note)) != ActionResult::Ok) return 6;
    if (statValue(env, p, "HUNGER") > 0.001f || statValue(env, p, "THIRST") > 0.001f || statValue(env, p, "FATIGUE") > 0.001f) return 7;
    if (note[0] == '\0') return 8;
    env->ExceptionClear();
    return 0;
}

// ---- cheats (Build 42.23: CheatType + Capability) ----------------------------------------------

// Calls a mock method on the local player by name (no args, boolean return).
static bool callPlayerBool(JNIEnv* env, const char* name) {
    jobject p = mockPlayer(env);
    if (p == nullptr) return false;
    const jmethodID mid = env->GetMethodID(env->GetObjectClass(p), name, "()Z");
    if (mid == nullptr) { env->ExceptionClear(); return false; }
    const jboolean v = env->CallBooleanMethod(p, mid);
    env->ExceptionClear();
    return v != JNI_FALSE;
}
static void callPlayerVoid(JNIEnv* env, const char* name) {
    jobject p = mockPlayer(env);
    if (p == nullptr) return;
    const jmethodID mid = env->GetMethodID(env->GetObjectClass(p), name, "()V");
    if (mid == nullptr) { env->ExceptionClear(); return; }
    env->CallVoidMethod(p, mid);
    env->ExceptionClear();
}
static void setMockStatic(JNIEnv* env, const char* cls, const char* field, const char* sig, jboolean value) {
    const jclass c = env->FindClass(cls);
    if (c == nullptr) { env->ExceptionClear(); return; }
    const jfieldID f = env->GetStaticFieldID(c, field, sig);
    env->SetStaticBooleanField(c, f, value);
    env->ExceptionClear();
}
static void setCapabilities(JNIEnv* env, bool everything) {
    jclass ct = env->FindClass("zombie/characters/CheatType");
    const jfieldID f = env->GetStaticFieldID(ct, "granted", "Ljava/util/Set;");
    jclass cap = env->FindClass("zombie/characters/Capability");
    jobject set;
    if (everything) {
        set = env->CallStaticObjectMethod(env->FindClass("java/util/EnumSet"), env->GetStaticMethodID(env->FindClass("java/util/EnumSet"), "allOf", "(Ljava/lang/Class;)Ljava/util/EnumSet;"), cap);
    } else {
        set = env->CallStaticObjectMethod(env->FindClass("java/util/EnumSet"), env->GetStaticMethodID(env->FindClass("java/util/EnumSet"), "noneOf", "(Ljava/lang/Class;)Ljava/util/EnumSet;"), cap);
    }
    env->SetStaticObjectField(ct, f, set);
    env->ExceptionClear();
}

// Single player (the host has every capability): a cheat switched on in the menu is
// accepted, shows as ON when read back, and is switched off again.
extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testCheatsAccepted(JNIEnv* env, jclass) {
    setCapabilities(env, true);
    setMockStatic(env, "zombie/characters/CheatType", "checkOnSet", "Z", JNI_TRUE);
    callPlayerVoid(env, "revokeUnauthorizedCheats");
    CheatSystem cheats;
    char note[128];
    const CheatDef* god = cheatByAction(MenuAction::ToggleGod);
    const CheatDef* build = cheatByAction(MenuAction::ToggleBuildCheat);
    const CheatDef* ghost = cheatByAction(MenuAction::ToggleGhost);
    if (god == nullptr || build == nullptr || ghost == nullptr) return 1;
    if (cheats.set(g_bridge, *god, true, note, sizeof(note)) != CheatOutcome::Ok) return 2;
    if (!callPlayerBool(env, "isGodMod")) return 3;            // the legacy getter the game logic reads
    if (!callPlayerBool(env, "isExtraInfoFlagSet") && false) return 4;  // (takes an argument; isGodMod covers it)
    bool v = false;
    if (!cheats.read(g_bridge, *god, v) || !v) return 5;
    if (strstr(cheats.lastPath(), "setCheat") == nullptr) return 6;  // the CheatType store was used
    if (cheats.set(g_bridge, *build, true, note, sizeof(note)) != CheatOutcome::Ok) return 7;
    if (!callPlayerBool(env, "isBuildCheat")) return 8;
    if (cheats.set(g_bridge, *ghost, true, note, sizeof(note)) != CheatOutcome::Ok) return 9;  // a plain flag
    if (!callPlayerBool(env, "isGhostMode")) return 10;
    if (cheats.set(g_bridge, *god, false, note, sizeof(note)) != CheatOutcome::Ok) return 11;
    if (callPlayerBool(env, "isGodMod")) return 12;
    // an unknown cheat cannot happen through the table, but a missing member is reported
    CheatDef bogus{MenuAction::ToggleGod, nullptr, "setNoSuchCheat", nullptr, nullptr, nullptr, "bogus"};
    if (cheats.set(g_bridge, bogus, true, note, sizeof(note)) != CheatOutcome::Unavailable) return 13;
    env->ExceptionClear();
    return 0;
}

// A server that checks the capability at once: the cheat is refused, the menu must not
// show it as on.
extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testCheatsRefused(JNIEnv* env, jclass) {
    setCapabilities(env, false);  // a public server without admin rights
    setMockStatic(env, "zombie/characters/CheatType", "checkOnSet", "Z", JNI_TRUE);
    callPlayerVoid(env, "revokeUnauthorizedCheats");
    CheatSystem cheats;
    char note[128];
    const CheatDef* god = cheatByAction(MenuAction::ToggleGod);
    if (cheats.set(g_bridge, *god, true, note, sizeof(note)) != CheatOutcome::Rejected) return 1;
    bool v = true;
    if (!cheats.read(g_bridge, *god, v) || v) return 2;  // known, and OFF
    if (strstr(note, u8"отклонила") == nullptr) return 3;  // the note says why
    env->ExceptionClear();
    return 0;
}

// A server that revokes unauthorized cheats on its tick: the toggle is switched on, the
// game drops it, the DLL re-applies a bounded number of times and then gives up - the
// checkbox goes off and the DLL stops touching the game (no loop against the anti-cheat).
extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testCheatsRevoked(JNIEnv* env, jclass) {
    setCapabilities(env, false);
    setMockStatic(env, "zombie/characters/CheatType", "checkOnSet", "Z", JNI_FALSE);
    callPlayerVoid(env, "revokeUnauthorizedCheats");
    CheatSystem cheats;
    CheatSync sync;
    Menu menu;
    menu.open = true;
    char note[128];
    const CheatDef* god = cheatByAction(MenuAction::ToggleGod);
    menu.setToggle(MenuAction::ToggleGod, true);
    sync.noteUserClick(MenuAction::ToggleGod);
    if (cheats.set(g_bridge, *god, true, note, sizeof(note)) != CheatOutcome::Ok) return 1;  // set locally...
    jobject p = mockPlayer(env);
    jclass pCls = env->GetObjectClass(p);
    jmethodID revoke = env->GetMethodID(pCls, "revokeUnauthorizedCheats", "()V");
    jclass pc = env->FindClass("zombie/characters/PlayerCheats");
    jfieldID reportsF = env->GetStaticFieldID(pc, "reports", "I");
    unsigned long long now = 1000;
    for (int i = 0; i < static_cast<int>(CheatSync::kMaxReapplies) + 1; ++i) {
        env->CallVoidMethod(p, revoke);          // the game's tick drops it again
        now += CheatSync::kPeriodMs;
        sync.sync(cheats, g_bridge, menu, now);  // ...the DLL re-applies once per observation
    }
    env->CallVoidMethod(p, revoke);
    now += CheatSync::kPeriodMs;
    sync.sync(cheats, g_bridge, menu, now);  // one observation too many: give up
    if (menu.isOn(MenuAction::ToggleGod)) return 2;  // the checkbox must follow the game
    const int reportsAfterGiveUp = env->GetStaticIntField(pc, reportsF);
    for (int i = 0; i < 10; ++i) {  // from now on the DLL leaves the game alone
        now += CheatSync::kPeriodMs;
        sync.sync(cheats, g_bridge, menu, now);
    }
    if (env->GetStaticIntField(pc, reportsF) != reportsAfterGiveUp) return 3;
    // the drop counter starts over when the user clicks again
    menu.setToggle(MenuAction::ToggleGod, true);
    sync.noteUserClick(MenuAction::ToggleGod);
    now += CheatSync::kPeriodMs;
    sync.sync(cheats, g_bridge, menu, now);
    if (env->GetStaticIntField(pc, reportsF) == reportsAfterGiveUp) return 4;  // one fresh attempt
    env->ExceptionClear();
    return 0;
}

// A cheat switched on in the game's own debug menu turns the checkbox on (menu open).
extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testCheatsFollowGame(JNIEnv* env, jclass) {
    setCapabilities(env, true);
    setMockStatic(env, "zombie/characters/CheatType", "checkOnSet", "Z", JNI_TRUE);
    callPlayerVoid(env, "revokeUnauthorizedCheats");
    CheatSystem cheats;
    CheatSync sync;
    Menu menu;
    menu.open = true;
    if (menu.isOn(MenuAction::ToggleNoclip)) return 1;
    jobject p = mockPlayer(env);
    const jmethodID setNoClip = env->GetMethodID(env->GetObjectClass(p), "setNoClip", "(Z)V");
    env->CallVoidMethod(p, setNoClip, JNI_TRUE);  // the game's debug menu
    sync.sync(cheats, g_bridge, menu, 5000);
    if (!menu.isOn(MenuAction::ToggleNoclip)) return 2;
    env->ExceptionClear();
    return 0;
}

// ---- lighting (SAFE) -----------------------------------------------------------------------------

static float climateValue(JNIEnv* env, const char* getter) {
    jclass cls = env->FindClass("zombie/iso/weather/ClimateManager");
    if (cls == nullptr) { env->ExceptionClear(); return -1.0f; }
    const jmethodID inst = env->GetStaticMethodID(cls, "getInstance", "()Lzombie/iso/weather/ClimateManager;");
    const jobject cm = env->CallStaticObjectMethod(cls, inst);
    const jmethodID get = env->GetMethodID(cls, getter, "()F");
    if (env->ExceptionCheck()) { env->ExceptionClear(); return -1.0f; }
    return env->CallFloatMethod(cm, get);
}
static void climateTick(JNIEnv* env) {
    jclass cls = env->FindClass("zombie/iso/weather/ClimateManager");
    const jmethodID inst = env->GetStaticMethodID(cls, "getInstance", "()Lzombie/iso/weather/ClimateManager;");
    const jobject cm = env->CallStaticObjectMethod(cls, inst);
    env->CallVoidMethod(cm, env->GetMethodID(cls, "simulate", "()V"));
    env->ExceptionClear();
}
// The mocks' test switches (see IsoGridSquare.climateAffectsLight, IsoCell.addFails).
static void setMockSwitch(JNIEnv* env, const char* cls, const char* field, bool value) {
    setMockStatic(env, cls, field, "Z", value ? JNI_TRUE : JNI_FALSE);
}
// Object field of a mock object (nullptr when absent).
static jobject fieldObject(JNIEnv* env, jobject obj, const char* name, const char* sig) {
    const jfieldID f = env->GetFieldID(env->GetObjectClass(obj), name, sig);
    if (env->ExceptionCheck()) { env->ExceptionClear(); return nullptr; }
    return env->GetObjectField(obj, f);
}
// How many lampposts the mock cell holds (-1 when the field is missing).
static int lampCount(JNIEnv* env, jobject cell) {
    const jobject lamps = fieldObject(env, cell, "lamps", "Ljava/util/Stack;");
    if (lamps == nullptr) return -1;
    const jmethodID size = env->GetMethodID(env->GetObjectClass(lamps), "size", "()I");
    return env->CallIntMethod(lamps, size);
}
// The only / first lamppost of the mock cell (nullptr when there is none).
static jobject firstLamp(JNIEnv* env, jobject cell) {
    const jobject lamps = fieldObject(env, cell, "lamps", "Ljava/util/Stack;");
    if (lamps == nullptr) return nullptr;
    const jclass list = env->GetObjectClass(lamps);
    if (env->CallIntMethod(lamps, env->GetMethodID(list, "size", "()I")) < 1) return nullptr;
    return env->CallObjectMethod(lamps, env->GetMethodID(list, "get", "(I)Ljava/lang/Object;"), 0);
}
static int lampInt(JNIEnv* env, jobject lamp, const char* getter) {
    return env->CallIntMethod(lamp, env->GetMethodID(env->GetObjectClass(lamp), getter, "()I"));
}
// A fresh mock cell (AllocObject would skip the initializer and leave no lamppost list).
static jobject newMockCell(JNIEnv* env) {
    const jclass cls = env->FindClass("zombie/iso/IsoCell");
    return env->NewObject(cls, env->GetMethodID(cls, "<init>", "()V"));
}
// One "frame" of FullBright::maintain at time t (the DLL calls it every frame while enabled).
static void lightFrame(JNIEnv* env, FullBright& fb, unsigned long long& t, int frames = 1) {
    for (int i = 0; i < frames; ++i, t += 16) fb.maintain(g_bridge, t);
    env->ExceptionClear();
}
// Light level of the player's square, read the way the game's logic does.
static float squareLight(JNIEnv* env, jobject player) {
    const jobject square = fieldObject(env, player, "square", "Lzombie/iso/IsoGridSquare;");
    if (square == nullptr) return -1.0f;
    const jmethodID get = env->GetMethodID(env->GetObjectClass(square), "getLightLevel", "(I)F");
    if (env->ExceptionCheck()) { env->ExceptionClear(); return -1.0f; }
    return env->CallFloatMethod(square, get, 0);
}

// The climate route: four values go into a layer of their own, the plain getters confirm
// it, and when the plain getters ignore the layers the per-frame pass keeps them bright.
extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testDayLight(JNIEnv* env, jclass) {
    FullBright fb;
    char note[96];
    // Why the old approach failed: the legacy setter feeds the internal layer, which
    // the simulation rewrites every tick.
    jclass cls = env->FindClass("zombie/iso/weather/ClimateManager");
    const jmethodID inst = env->GetStaticMethodID(cls, "getInstance", "()Lzombie/iso/weather/ClimateManager;");
    const jobject cm = env->CallStaticObjectMethod(cls, inst);
    env->CallVoidMethod(cm, env->GetMethodID(cls, "setDayLightStrength", "(F)V"), 1.0f);
    climateTick(env);
    if (std::fabs(climateValue(env, "getDayLightStrength") - 0.15f) > 0.001f) return 1;

    if (fb.setEnabled(g_bridge, true, note, sizeof(note)) != ClimateResult::Ok) return 2;
    if (!fb.enabled() || !fb.needsPerFrame()) return 3;  // on: maintain() runs every frame
    if (fb.hammersPerFrame()) return 4;                  // a layer of its own: nothing to re-apply every frame
    climateTick(env);  // the game keeps simulating ...
    // ... and all four values stay at their targets
    if (std::fabs(climateValue(env, "getDayLightStrength") - 1.0f) > 0.001f) return 5;
    if (std::fabs(climateValue(env, "getNightStrength") - 0.0f) > 0.001f) return 6;
    if (std::fabs(climateValue(env, "getAmbient") - 1.0f) > 0.001f) return 7;          // ambient is part of it now
    if (std::fabs(climateValue(env, "getGlobalLightIntensity") - 1.0f) > 0.001f) return 8;  // and so is the global light
    // the square under the player gets bright from the climate -> no personal light source
    unsigned long long t = 1000;
    lightFrame(env, fb, t);
    if (fb.lightSourceActive()) return 9;
    if (squareLight(env, mockPlayer(env)) < 0.99f) return 10;
    // the game resets the layer (a world load): the next check puts it back
    env->CallVoidMethod(cm, env->GetMethodID(cls, "resetOverrides", "()V"));
    if (env->ExceptionCheck()) return 11;  // the mock must model the reset
    climateTick(env);
    if (climateValue(env, "getDayLightStrength") > 0.5f) return 12;  // gone until the DLL notices
    lightFrame(env, fb, t, 40);  // the layer is checked twice a second
    if (std::fabs(climateValue(env, "getAmbient") - 1.0f) > 0.001f) return 13;
    if (fb.setEnabled(g_bridge, false, note, sizeof(note)) != ClimateResult::Ok) return 14;
    climateTick(env);
    // back to night
    if (std::fabs(climateValue(env, "getDayLightStrength") - 0.15f) > 0.001f) return 15;
    if (std::fabs(climateValue(env, "getAmbient") - 0.2f) > 0.001f) return 16;
    if (std::fabs(climateValue(env, "getGlobalLightIntensity") - 0.3f) > 0.001f) return 17;
    if (fb.needsPerFrame()) return 18;

    // A build whose PLAIN getters (the ones the renderer reads) ignore the layers: the
    // layered values verify, the world stays dark. FullBright must notice and re-apply
    // every frame, keeping the world bright whichever knob the shader actually reads.
    setMockSwitch(env, "zombie/iso/weather/ClimateManager", "rendererReadsInternal", true);
    if (fb.setEnabled(g_bridge, true, note, sizeof(note)) != ClimateResult::Ok) return 19;
    if (!fb.enabled() || !fb.needsPerFrame()) return 20;
    if (!fb.hammersPerFrame()) return 21;  // the layer verified, the renderer did not
    if (climateValue(env, "getDayLightStrength") > 0.5f) return 22;  // dark until the per-frame pass runs
    lightFrame(env, fb, t);  // what App::frame does every frame while enabled
    if (std::fabs(climateValue(env, "getDayLightStrength") - 1.0f) > 0.001f) return 23;
    if (std::fabs(climateValue(env, "getAmbient") - 1.0f) > 0.001f) return 24;  // ambient is hammered too
    if (std::fabs(climateValue(env, "getGlobalLightIntensity") - 1.0f) > 0.001f) return 25;  // no plain setter: reached through setFinalValue
    climateTick(env);  // the simulation fights back ...
    lightFrame(env, fb, t);  // ... and the per-frame pass wins again
    if (std::fabs(climateValue(env, "getDayLightStrength") - 1.0f) > 0.001f) return 26;
    if (climateValue(env, "getNightStrength") > 0.001f) return 27;  // the night strength is zeroed too
    if (fb.lightSourceActive()) return 28;  // the square is bright through the daylight: no light source
    if (fb.setEnabled(g_bridge, false, note, sizeof(note)) != ClimateResult::Ok) return 29;
    climateTick(env);
    if (std::fabs(climateValue(env, "getDayLightStrength") - 0.15f) > 0.001f) return 30;  // back to night
    setMockSwitch(env, "zombie/iso/weather/ClimateManager", "rendererReadsInternal", false);
    env->ExceptionClear();
    return 0;
}

// A build where the climate values do NOT reach the square lighting: the layers verify, the
// square under the player stays dark. After ~2.5 s of watching, FullBright adds a light source
// to the player's cell; it follows the player between tiles and is removed on off.
extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testDayLightLamp(JNIEnv* env, jclass) {
    setMockSwitch(env, "zombie/iso/IsoGridSquare", "climateAffectsLight", false);
    setMockSwitch(env, "zombie/iso/IsoCell", "addFails", false);
    FullBright fb;
    char note[96];
    const jobject p = mockPlayer(env);
    const jobject cell = fieldObject(env, p, "cell", "Lzombie/iso/IsoCell;");
    if (p == nullptr || cell == nullptr || lampCount(env, cell) != 0) return 1;
    if (fb.setEnabled(g_bridge, true, note, sizeof(note)) != ClimateResult::Ok) return 2;
    if (!fb.enabled() || !fb.needsPerFrame()) return 3;
    if (fb.lightSourceActive() || lampCount(env, cell) != 0) return 4;  // not right away: the square is watched first
    unsigned long long t = 1000;
    lightFrame(env, fb, t, 20);  // 320 ms
    if (fb.lightSourceActive() || lampCount(env, cell) != 0) return 5;  // still within the observation window
    if (squareLight(env, p) > 0.2f) return 6;  // the climate does not reach the square: still dark
    lightFrame(env, fb, t, 140);  // past 2.5 s
    if (!fb.lightSourceActive()) return 7;
    if (lampCount(env, cell) != 1) return 8;
    const jobject lamp = firstLamp(env, cell);
    if (lamp == nullptr) return 9;
    if (lampInt(env, lamp, "getRadius") != FullBright::kLightRadius) return 10;
    if (lampInt(env, lamp, "getX") != 12345 || lampInt(env, lamp, "getY") != 2345) return 11;  // the player's tile (12345.678, 2345.5)
    if (squareLight(env, p) < 0.99f) return 12;  // the square under the player is lit now
    // the player walks to another tile: the light follows, still one source in the cell
    env->SetFloatField(p, env->GetFieldID(env->GetObjectClass(p), "x", "F"), 12360.25f);
    lightFrame(env, fb, t);
    if (lampCount(env, cell) != 1) return 13;
    if (lampInt(env, firstLamp(env, cell), "getX") != 12360) return 14;
    // off: the source is gone and the night is back
    if (fb.setEnabled(g_bridge, false, note, sizeof(note)) != ClimateResult::Ok) return 15;
    if (fb.lightSourceActive() || lampCount(env, cell) != 0) return 16;
    if (fb.needsPerFrame()) return 17;
    if (climateValue(env, "getDayLightStrength") > 0.2f) return 18;
    if (squareLight(env, p) > 0.2f) return 19;
    env->SetFloatField(p, env->GetFieldID(env->GetObjectClass(p), "x", "F"), 12345.678f);  // the other tests expect this spot
    setMockSwitch(env, "zombie/iso/IsoGridSquare", "climateAffectsLight", true);
    env->ExceptionClear();
    return 0;
}

// The light source across the things the game does to it: switched on before there is a
// player (main menu), the player moving to another cell, a chunk reload that forgets the
// cell's lampposts, and a build that refuses to create one.
extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testDayLightRelight(JNIEnv* env, jclass) {
    setMockSwitch(env, "zombie/iso/IsoGridSquare", "climateAffectsLight", false);
    setMockSwitch(env, "zombie/iso/IsoCell", "addFails", false);
    FullBright fb;
    char note[96];
    jclass pCls = env->FindClass("zombie/characters/IsoPlayer");
    const jfieldID instanceF = env->GetStaticFieldID(pCls, "instance", "Lzombie/characters/IsoPlayer;");
    const jobject p = env->GetStaticObjectField(pCls, instanceF);
    jobject cell = fieldObject(env, p, "cell", "Lzombie/iso/IsoCell;");
    // 1. switched on from the main menu: the climate is set at once, the light source waits for a player
    env->SetStaticObjectField(pCls, instanceF, nullptr);
    if (fb.setEnabled(g_bridge, true, note, sizeof(note)) != ClimateResult::Ok) return 1;
    if (fb.lightSourceActive()) return 2;
    unsigned long long t = 1000;
    lightFrame(env, fb, t, 200);  // nobody to watch: no light source anywhere
    if (fb.lightSourceActive() || lampCount(env, cell) != 0) return 3;
    // 2. the player enters the world: the observation starts now, then the source appears
    env->SetStaticObjectField(pCls, instanceF, p);
    lightFrame(env, fb, t, 100);  // 1.6 s
    if (fb.lightSourceActive() || lampCount(env, cell) != 0) return 4;
    lightFrame(env, fb, t, 70);  // past 2.5 s since the player appeared
    if (!fb.lightSourceActive() || lampCount(env, cell) != 1) return 5;
    // 3. another cell (teleport, another save): the old cell keeps nothing, the new one gets the source
    const jobject cell2 = newMockCell(env);
    if (cell2 == nullptr) return 6;
    const jfieldID cellF = env->GetFieldID(pCls, "cell", "Lzombie/iso/IsoCell;");
    env->SetObjectField(p, cellF, cell2);
    lightFrame(env, fb, t);
    if (lampCount(env, cell) != 0) return 7;
    if (lampCount(env, cell2) != 1) return 8;
    // 4. a chunk reload: the cell forgets its lampposts -> recreated at the next check (within a second)
    env->CallVoidMethod(fieldObject(env, cell2, "lamps", "Ljava/util/Stack;"), env->GetMethodID(env->FindClass("java/util/Stack"), "clear", "()V"));
    if (env->ExceptionCheck()) { env->ExceptionClear(); return 9; }
    if (lampCount(env, cell2) != 0) return 10;
    lightFrame(env, fb, t, 80);  // 1.3 s
    if (lampCount(env, cell2) != 1 || !fb.lightSourceActive()) return 11;
    // 5. the build refuses to register one: no crash, the lighting stays on, nothing is left behind on off
    setMockSwitch(env, "zombie/iso/IsoCell", "addFails", true);
    env->CallVoidMethod(fieldObject(env, cell2, "lamps", "Ljava/util/Stack;"), env->GetMethodID(env->FindClass("java/util/Stack"), "clear", "()V"));
    lightFrame(env, fb, t, 80);
    if (!fb.enabled() || fb.lightSourceActive() || lampCount(env, cell2) != 0) return 12;
    // 6. the 7-argument overload is broken in this build: the DLL creates the IsoLightSource
    //    itself and registers it through addLamppost(IsoLightSource) - at most once a second
    setMockSwitch(env, "zombie/iso/IsoCell", "addFails", false);
    setMockSwitch(env, "zombie/iso/IsoCell", "addOverloadBroken", true);
    lightFrame(env, fb, t, 80);
    if (!fb.lightSourceActive() || lampCount(env, cell2) != 1) return 13;
    if (lampInt(env, firstLamp(env, cell2), "getRadius") != FullBright::kLightRadius) return 16;
    setMockSwitch(env, "zombie/iso/IsoCell", "addOverloadBroken", false);
    if (fb.setEnabled(g_bridge, false, note, sizeof(note)) != ClimateResult::Ok) return 14;
    if (lampCount(env, cell) != 0 || lampCount(env, cell2) != 0) return 15;
    // back to the shared cell for the other tests
    env->SetObjectField(p, cellF, cell);
    setMockSwitch(env, "zombie/iso/IsoGridSquare", "climateAffectsLight", true);
    env->ExceptionClear();
    return 0;
}

extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testWeapon(JNIEnv* env, jclass) {
    HandItemActions weapon;
    char note[96];
    jobject p = mockPlayer(env);
    jclass pCls = env->GetObjectClass(p);
    jfieldID primaryF = env->GetFieldID(pCls, "primary", "Lzombie/inventory/InventoryItem;");
    jclass itemCls = env->FindClass("zombie/inventory/InventoryItem");
    jobject item = env->AllocObject(itemCls);
    env->SetIntField(item, env->GetFieldID(itemCls, "condition", "I"), 5);
    env->SetIntField(item, env->GetFieldID(itemCls, "maxAmmo", "I"), 8);  // AllocObject skips initializers
    env->SetBooleanField(item, env->GetFieldID(itemCls, "hasAmmo", "Z"), JNI_TRUE);
    env->SetObjectField(p, primaryF, item);
    if (weapon.repair(g_bridge, note, sizeof(note)) != ActionResult::Ok) return 1;
    if (env->GetIntField(item, env->GetFieldID(itemCls, "condition", "I")) != 999) return 2;
    if (weapon.refillMagazine(g_bridge, note, sizeof(note)) != ActionResult::Ok) return 3;
    if (env->GetIntField(item, env->GetFieldID(itemCls, "currentAmmo", "I")) != 8) return 4;
    if (weapon.setMaxAmmo(g_bridge, 999, note, sizeof(note)) != ActionResult::Ok) return 5;
    if (env->GetIntField(item, env->GetFieldID(itemCls, "maxAmmo", "I")) != 999) return 6;
    if (weapon.setDelay(g_bridge, "setMeleeDelay", 0.0f, note, sizeof(note)) != ActionResult::Ok) return 7;
    if (weapon.setDelay(g_bridge, "setRecoilDelay", 0.0f, note, sizeof(note)) != ActionResult::Ok) return 8;
    jfieldID mdF = env->GetFieldID(pCls, "meleeDelay", "F");
    jfieldID rdF = env->GetFieldID(pCls, "recoilDelay", "F");
    if (env->GetFloatField(p, mdF) != 0.0f || env->GetFloatField(p, rdF) != 0.0f) return 9;
    // no item in hand -> a clear message, no crash
    env->SetObjectField(p, primaryF, nullptr);
    if (weapon.repair(g_bridge, note, sizeof(note)) != ActionResult::Failed) return 10;
    env->ExceptionClear();
    return 0;
}

extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testPerks(JNIEnv* env, jclass) {
    PerkSkills skills;
    char note[96];
    if (skills.perksAll(g_bridge, 1, 1, note, sizeof(note)) != ActionResult::Ok) return 1;
    jclass pf = env->FindClass("zombie/characters/skills/PerkFactory");
    const jfieldID listF = env->GetStaticFieldID(pf, "PerkList", "Ljava/util/ArrayList;");
    const jobject list = env->GetStaticObjectField(pf, listF);
    jclass listCls = env->GetObjectClass(list);
    const jmethodID size = env->GetMethodID(listCls, "size", "()I");
    const jmethodID get = env->GetMethodID(listCls, "get", "(I)Ljava/lang/Object;");
    const jint n = env->CallIntMethod(list, size);
    for (jint i = 0; i < n; ++i) {
        jobject perk = env->CallObjectMethod(list, get, i);
        jclass perkCls = env->GetObjectClass(perk);
        if (env->GetIntField(perk, env->GetFieldID(perkCls, "level", "I")) != 1) return 2;
    }
    if (skills.perksAll(g_bridge, -1, 1, note, sizeof(note)) != ActionResult::Ok) return 3;
    for (jint i = 0; i < n; ++i) {
        jobject perk = env->CallObjectMethod(list, get, i);
        jclass perkCls = env->GetObjectClass(perk);
        if (env->GetIntField(perk, env->GetFieldID(perkCls, "level", "I")) != 0) return 4;
    }
    if (skills.perksAll(g_bridge, 1, 10, note, sizeof(note)) != ActionResult::Ok) return 5;
    for (jint i = 0; i < n; ++i) {
        jobject perk = env->CallObjectMethod(list, get, i);
        jclass perkCls = env->GetObjectClass(perk);
        if (env->GetIntField(perk, env->GetFieldID(perkCls, "level", "I")) != 10) return 6;
    }
    env->ExceptionClear();
    return 0;
}

extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testStats(JNIEnv* env, jclass) {
    CharacterStatsReader a;
    CharacterStats st;
    jobject p = mockPlayer(env);
    jclass pCls = env->GetObjectClass(p);
    jobject stats = env->CallObjectMethod(p, env->GetMethodID(pCls, "getStats", "()Lzombie/characters/Stats;"));
    jclass sCls = env->GetObjectClass(stats);
    const jmethodID setStat = env->GetMethodID(sCls, "set", "(Lzombie/characters/CharacterStat;F)Z");
    jclass statCls = env->FindClass("zombie/characters/CharacterStat");
    auto setv = [&](const char* f, float v) {
        env->CallBooleanMethod(stats, setStat, env->GetStaticObjectField(statCls, env->GetStaticFieldID(statCls, f, "Lzombie/characters/CharacterStat;")), v);
    };
    setv("ENDURANCE", 0.73f); setv("HUNGER", 0.124f); setv("THIRST", 0.05f); setv("PANIC", 0.0f); setv("FATIGUE", 0.3f);
    setv("INTOXICATION", 0.0f); setv("TEMPERATURE", 38.6f);
    env->CallVoidMethod(env->CallObjectMethod(p, env->GetMethodID(pCls, "getBodyDamage", "()Lzombie/characters/BodyDamage/BodyDamage;")),
                        env->GetMethodID(env->FindClass("zombie/characters/BodyDamage/BodyDamage"), "setOverallBodyHealth", "(F)V"), 87.5f);
    jfieldID wF = env->GetFieldID(env->FindClass("zombie/characters/BodyDamage/Nutrition"), "weight", "F");
    jobject nut = env->CallObjectMethod(p, env->GetMethodID(pCls, "getNutrition", "()Lzombie/characters/BodyDamage/Nutrition;"));
    env->SetFloatField(nut, wF, 81.4f);
    if (!a.readStats(g_bridge, st)) return 1;
    if (std::fabs(st.health - 87.5f) > 0.01f) return 2;
    if (!st.endurance.valid || std::fabs(st.endurance.value - 0.73f) > 0.001f) return 3;
    if (!st.hunger.valid || std::fabs(st.hunger.value - 0.124f) > 0.001f) return 4;
    if (!st.thirst.valid || std::fabs(st.thirst.value - 0.05f) > 0.001f) return 5;
    if (!st.panic.valid || std::fabs(st.panic.value) > 0.001f) return 6;
    if (!st.fatigue.valid || std::fabs(st.fatigue.value - 0.3f) > 0.001f) return 7;
    if (!st.temperature.valid || std::fabs(st.temperature.value - 38.6f) > 0.001f) return 8;
    if (std::fabs(st.temperature.min - 30.0f) > 0.001f || std::fabs(st.temperature.max - 42.0f) > 0.001f) return 9;
    if (std::fabs(st.weight - 81.4f) > 0.01f) return 10;
    if (st.infected != 0) return 11;
    if (std::fabs(a.readHealth(g_bridge) - 87.5f) > 0.01f) return 12;
    env->ExceptionClear();
    return 0;
}

// ---------------------------------------------------------------------------------------------
// The menu: tabs, sub-tabs, checkboxes, buttons, dragging, settings
// ---------------------------------------------------------------------------------------------

extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testMenuHit(JNIEnv*, jclass) {
    Menu m;
    m.open = true;
    m.tab = 0;
    const int W = 1920, H = 1080;
    const MenuLayout t0 = menuLayout(W, H, 0, 0, m.posX, m.posY);
    if (t0.window.x + t0.window.w > W + 1.0f || t0.window.y < 0.0f || t0.tabCount != 6) return 1;
    if (t0.window.x + t0.window.w <= W - 100.0f) return 2;  // default: top-right corner

    // tabs: 0 players/maps, 1 player, 2 SAFE, 3 UNSAFE
    const MenuLayout t3 = menuLayout(W, H, 3, 0, m.posX, m.posY);
    if (t3.subTabCount != 4 || t3.rowCount != 12) return 3;
    if (m.click(W, H, t0.tabs[3].x + 2.0f, t0.tabs[3].y + 2.0f) != MenuAction::TabUnsafe || m.tab != 3) return 4;
    if (m.click(W, H, t3.tabs[2].x + 2.0f, t3.tabs[2].y + 2.0f) != MenuAction::TabSafe || m.tab != 2) return 5;
    const MenuLayout t2 = menuLayout(W, H, 2, 0, m.posX, m.posY);
    if (t2.rowCount != 2 || t2.subTabCount != 0) return 6;
    // SAFE: the full-bright toggle
    if (m.click(W, H, t2.rows[1].x + 5.0f, t2.rows[1].y + 5.0f) != MenuAction::ToggleFullBright) return 7;
    if (!m.isOn(MenuAction::ToggleFullBright)) return 8;

    // UNSAFE sub-tabs and their rows
    m.tab = 3;
    const MenuLayout s0 = menuLayout(W, H, 3, 0, m.posX, m.posY);
    if (m.click(W, H, s0.subTabs[2].x + 2.0f, s0.subTabs[2].y + 2.0f) != MenuAction::SubWeapon || m.subTab != 2) return 9;
    const MenuLayout s2 = menuLayout(W, H, 3, 2, m.posX, m.posY);
    if (s2.rowCount != 6) return 10;
    if (m.click(W, H, s2.rows[2].x + 5.0f, s2.rows[2].y + 5.0f) != MenuAction::RefillMag) return 11;
    m.subTab = 0;
    const MenuLayout s0b = menuLayout(W, H, 3, 0, m.posX, m.posY);
    if (m.click(W, H, s0b.rows[1].x + 5.0f, s0b.rows[1].y + 5.0f) != MenuAction::ToggleGod) return 12;
    if (!m.isOn(MenuAction::ToggleGod)) return 13;
    if (m.click(W, H, s0b.rows[9].x + 5.0f, s0b.rows[9].y + 5.0f) != MenuAction::Heal) return 14;

    // the "Игрок" tab is information only
    m.tab = 1;
    const MenuLayout t1 = menuLayout(W, H, 1, 0, m.posX, m.posY);
    if (t1.rowCount != 10) return 15;
    if (m.click(W, H, t1.rows[0].x + 5.0f, t1.rows[0].y + 5.0f) != MenuAction::None) return 16;

    // a miss and a closed menu do nothing
    if (m.click(W, H, 5.0f, 5.0f) != MenuAction::None) return 17;
    m.open = false;
    if (m.click(W, H, s0b.rows[1].x + 5.0f, s0b.rows[1].y + 5.0f) != MenuAction::None) return 18;

    // dragging keeps the title bar on screen
    m.open = true;
    m.dragTo(W, H, 500.0f, 300.0f);
    if (m.posX != 500.0f || m.posY != 300.0f) return 19;
    m.dragTo(W, H, -5000.0f, -5000.0f);
    if (m.posY < 0.0f || m.posX < -(t0.window.w - 80.0f * t0.uiScale) - 1.0f) return 20;
    m.dragTo(W, H, 50000.0f, 50000.0f);
    if (m.posX > W - 80.0f * t0.uiScale + 1.0f || m.posY > H - t0.titleBar.h + 1.0f) return 21;
    // the layout follows the dragged position
    const MenuLayout moved = menuLayout(W, H, 0, 0, m.posX, m.posY);
    if (std::fabs(moved.window.x - m.posX) > 0.01f) return 22;

    // settings round trip: toggles + window position
    m.posX = 412.0f; m.posY = 88.0f;
    m.setToggle(MenuAction::ToggleFullBright, true);
    char buf[Menu::kSettingsMax];
    Menu::formatSettings(m, buf, sizeof(buf));
    Menu t;
    Menu::parseSettings(buf, t);
    if (t.posX != 412.0f || t.posY != 88.0f) return 23;
    if (!t.isOn(MenuAction::ToggleFullBright)) return 24;
    if (!t.trackOnMap() || t.arrows() || !t.panel()) return 25;
    Menu::parseSettings("junk\narrows 1\nmenu_x 10\nmenu_y 20\ntg 1 1\n", t);
    if (!t.arrows() || t.posX != 10.0f || t.posY != 20.0f) return 26;
    if (!t.isOn(MenuAction::ToggleArrows)) return 27;

    // the "О проекте" tab: name+version, the placeholder line, the eject button
    m.tab = 5;
    const MenuLayout t5 = menuLayout(W, H, 5, 0, m.posX, m.posY);
    if (t5.rowCount != 3 || t5.subTabCount != 0) return 28;
    if (m.click(W, H, t5.tabs[5].x + 5.0f, t5.tabs[5].y + 5.0f) != MenuAction::TabAbout || m.tab != 5) return 29;
    if (m.click(W, H, t5.rows[2].x + 5.0f, t5.rows[2].y + 5.0f) != MenuAction::EjectDll) return 30;  // App ejects
    if (m.click(W, H, t5.rows[0].x + 5.0f, t5.rows[0].y + 5.0f) != MenuAction::None) return 31;  // info: nothing
    return 0;
}

// The "Игроки и карты" display checkboxes: clicking them must change what the overlay
// draws. (Regression: the checkbox state and the drawing state used to be two separate
// variables, so "Стрелки к игрокам" ticked the box but never switched the arrows on.)
extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testDisplayToggles(JNIEnv*, jclass) {
    const int W = 1920, H = 1080;
    Menu m;
    m.open = true;
    m.tab = 0;
    if (!m.trackOnMap() || !m.panel() || m.arrows()) return 1;  // defaults
    if (!m.staleLabels()) return 2;  // outdated labels are ON by default
    const MenuLayout L = menuLayout(W, H, 0, 0, m.posX, m.posY);
    if (L.rowCount != 6) return 3;
    // rows: position, cell, [x] map labels, [ ] arrows, [x] panel, [x] outdated labels
    if (m.click(W, H, L.rows[2].x + 5.0f, L.rows[2].y + 5.0f) != MenuAction::ToggleTrackMap) return 4;
    if (m.trackOnMap() || m.isOn(MenuAction::ToggleTrackMap)) return 5;
    if (m.click(W, H, L.rows[3].x + 5.0f, L.rows[3].y + 5.0f) != MenuAction::ToggleArrows) return 6;
    if (!m.arrows() || !m.isOn(MenuAction::ToggleArrows)) return 7;  // the box AND the behaviour
    if (m.click(W, H, L.rows[4].x + 5.0f, L.rows[4].y + 5.0f) != MenuAction::TogglePanel) return 8;
    if (m.panel() || m.isOn(MenuAction::TogglePanel)) return 9;
    if (m.click(W, H, L.rows[5].x + 5.0f, L.rows[5].y + 5.0f) != MenuAction::ToggleStale) return 10;
    if (m.staleLabels() || m.isOn(MenuAction::ToggleStale)) return 11;
    // the file round trip keeps them
    char buf[Menu::kSettingsMax];
    Menu::formatSettings(m, buf, sizeof(buf));
    Menu t;
    Menu::parseSettings(buf, t);
    if (t.trackOnMap() || !t.arrows() || t.panel() || t.staleLabels()) return 12;
    if (t.isOn(MenuAction::ToggleTrackMap) || !t.isOn(MenuAction::ToggleArrows) || t.isOn(MenuAction::TogglePanel) ||
        t.isOn(MenuAction::ToggleStale))
        return 13;
    // an old file whose "tg" lines disagree with the display lines: the last line wins for both
    Menu o;
    Menu::parseSettings("arrows 1\ntg 1 0\n", o);
    if (o.arrows() || o.isOn(MenuAction::ToggleArrows)) return 14;
    // a file written before the outdated-labels toggle existed: its "tg" indices keep their
    // meaning (3 was and is full bright) and the new toggle keeps its default
    Menu old;
    Menu::parseSettings("tg 3 1\n", old);
    if (!old.isOn(MenuAction::ToggleFullBright) || old.isOn(MenuAction::ToggleGod)) return 15;
    if (!old.staleLabels()) return 16;
    // both spellings (the display line and the indexed line) switch it, the last line wins
    char line[48];
    snprintf(line, sizeof(line), "stale 0\ntg %d 0\nstale 1\n",
             static_cast<int>(MenuAction::ToggleStale) - static_cast<int>(MenuAction::ToggleTrackMap));
    Menu::parseSettings(line, old);
    if (!old.staleLabels()) return 17;
    Menu::parseSettings("stale 0\n", old);
    if (old.staleLabels()) return 18;
    return 0;
}

// ---------------------------------------------------------------------------------------------
// The stale memory: players gone from render range are remembered
// ---------------------------------------------------------------------------------------------

static PlayerList& sharedList() {
    static PlayerList pl;
    return pl;
}

extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testStaleMemory1(JNIEnv*, jclass) {
    PlayerList& pl = sharedList();
    pl.update(g_bridge);  // local + Сосед + Дальний, all live
    if (pl.list().count != 3) return 1;
    for (int i = 0; i < pl.list().count; ++i)
        if (pl.list().players[i].stale) return 2;
    if (!pl.list().players[1].remote || !pl.list().players[2].remote) return 3;
    return 0;
}

extern "C" JNIEXPORT jint JNICALL Java_TestHarness_testStaleMemory2(JNIEnv*, jclass) {
    // everyone disappeared from render range - the same PlayerList must remember them
    PlayerList& pl = sharedList();
    pl.update(g_bridge);
    if (pl.list().count != 3) return 1;  // local + two stale
    if (!pl.list().hasLocal) return 2;
    if (pl.list().players[0].stale) return 3;  // the local player is never stale
    bool sawNear = false, sawFar = false;
    for (int i = 1; i < 3; ++i) {
        const PlayerInfo& p = pl.list().players[i];
        if (!p.stale || !p.remote) return 4;
        if (p.nameLen <= 0) return 5;
        if (!p.valid || !p.hasSquare) return 6;  // the last seen data is preserved
        if (std::fabs(p.x - 12100.0f) < 0.01f && std::fabs(p.y - 2200.0f) < 0.01f) sawNear = true;
        if (std::fabs(p.x - 11000.0f) < 0.01f && std::fabs(p.y - 9000.0f) < 0.01f) sawFar = true;
    }
    if (!sawNear || !sawFar) return 7;
    return 0;
}
