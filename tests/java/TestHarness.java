import zombie.characters.IsoPlayer;
import zombie.iso.IsoGridSquare;

/** Drives the native game-data modules through the same code paths the DLL uses,
 *  against mock classes mirroring the Build 42.23 class layout: CheatType / Capability /
 *  PlayerCheats, the layered ClimateFloat, UIElementInterface (classic + Atom UI) and
 *  the small always-visible minimap UIWorldMap. */
public class TestHarness {
    static {
        System.loadLibrary("PopatypeX1jni");
    }

    public static native int testNoPlayer();
    public static native int testPlayer(String expectedName);
    public static native int testNoSquare(String expectedName);
    public static native int testForeignThread(String expectedName);

    // --- the player list (local + online/cell) ------------------------------------------------
    public static native int testPlayersList();
    public static native int testPlayersListGetPlayers();
    public static native int testPlayersListCellFallback();
    public static native int testStaleMemory1();  // live list through a shared PlayerList
    public static native int testStaleMemory2();  // same list after everyone disappeared

    // --- the world map -------------------------------------------------------------------------
    public static native int testMapLabels(String localName, String remoteOnScreen, String remoteOffScreen);
    public static native int testMapClosed();
    public static native int testMapPrefersFullMap(String localName, String remoteOnScreen, String remoteOffScreen);
    public static native int testMinimapOnlyClosed();
    public static native int testPhantomMapClosed();
    public static native int testPhantomPlusFullMap(String localName, String onScreenName, String offScreenName);
    public static native int testHiddenAtomMapClosed();
    public static native int testAtomBeatsMinimap(String localName, String remoteOnScreen, String remoteOffScreen);

    // --- the "Фичи" tabs (Build 42 API) ----------------------------------------------------------
    public static native int testActions();
    public static native int testCheatsAccepted();
    public static native int testCheatsRefused();
    public static native int testCheatsRevoked();
    public static native int testCheatsFollowGame();
    public static native int testDayLight();
    public static native int testDayLightLamp();    // climate does not reach the squares -> a light source follows the player
    public static native int testDayLightRelight(); // light source: no player yet, another cell, chunk reload, creation refused
    public static native int testWeapon();
    public static native int testPerks();
    public static native int testStats();

    // --- the menu (hit-testing + settings persistence format) -----------------------------------
    public static native int testMenuHit();
    public static native int testDisplayToggles();  // the "Игроки и карты" checkboxes drive the drawing
    public static native int testMenuItems();
    public static native int testMenuSkills();
    public static native int testPerkOne();
    public static native int testItems();

    public static native String lastError();

    static zombie.ui.AtomUIMap atomMapRef = null;
    static zombie.worldMap.UIWorldMap classicMapRef = null;
    static zombie.worldMap.UIWorldMap minimapRef = null;

    static void hideMap(boolean hide) {
        if (atomMapRef != null) atomMapRef.setVisible(!hide);  // AtomUI.isVisible(), not a field
        if (classicMapRef != null) classicMapRef.visible = !hide;
        // the minimap stays visible: Build 42 keeps it in the tree while playing
    }

    static IsoPlayer makePlayer(String name, float x, float y, zombie.iso.IsoCell cell) {
        IsoPlayer p = new IsoPlayer();
        p.username = name;
        p.x = x;
        p.y = y;
        p.z = 0.0f;
        p.square = new IsoGridSquare((int) x, (int) y, 0, cell);  // the square is lit by the cell's lampposts
        p.cell = cell;  // one shared world cell, like the game
        cell.objects.add(p);
        return p;
    }

    static void buildPlayers() {
        zombie.iso.IsoCell cell = new zombie.iso.IsoCell();
        IsoPlayer local = makePlayer("Локальный", 12345.678f, 2345.5f, cell);
        IsoPlayer near = makePlayer("Сосед", 12100.0f, 2200.0f, cell);
        IsoPlayer far = makePlayer("Дальний", 11000.0f, 9000.0f, cell);
        IsoPlayer.instance = local;
        cell.objects.add(new Object());  // not a player -> must be skipped
        zombie.Lua.LuaManager.GlobalObject.online.clear();
        zombie.Lua.LuaManager.GlobalObject.online.add(far);
        zombie.Lua.LuaManager.GlobalObject.online.add(near);
        zombie.Lua.LuaManager.GlobalObject.fail = false;
    }

    // The item catalog: vanilla, modded, and the ones the game's pickers hide.
    static void buildItems() {
        zombie.scripting.ScriptManager.items.clear();
        zombie.scripting.ScriptManager.items.add(
            new zombie.scripting.objects.Item("Base.Axe", "Топор", "Base", false, false));
        zombie.scripting.ScriptManager.items.add(
            new zombie.scripting.objects.Item("Base.AxeStone", "Каменный топор", "Base", false, false));
        zombie.scripting.ScriptManager.items.add(
            new zombie.scripting.objects.Item("Mod.Katana", "Катана (мод)", "Mod", false, false));
        zombie.scripting.ScriptManager.items.add(  // obsolete -> filtered
            new zombie.scripting.objects.Item("Base.OldAxe", "старый топор", "Base", true, false));
        zombie.scripting.ScriptManager.items.add(  // hidden -> filtered
            new zombie.scripting.objects.Item("Base.SecretAxe", "секрет", "Base", false, true));
        zombie.scripting.ScriptManager.items.add(  // the Moveables module -> filtered
            new zombie.scripting.objects.Item("Moveables.Chair", "стул", "Moveables", false, false));
        zombie.scripting.ScriptManager.items.add(
            new zombie.scripting.objects.Item("Base.Nails", "Гвозди", "Base", false, false));
        zombie.scripting.ScriptManager.items.add(
            new zombie.scripting.objects.Item("Base.Hammer", "Молоток", "Base", false, false));
    }

    // The Build 42 minimap: small, always visible while playing.
    static zombie.worldMap.UIWorldMap makeMinimap() {
        zombie.worldMap.UIWorldMap mini = new zombie.worldMap.UIWorldMap(null, 2, 2);
        mini.width = 220;
        mini.height = 160;
        return mini;
    }

    // The full world map (M): near full-screen.
    static zombie.worldMap.UIWorldMap makeFullMap() {
        zombie.worldMap.UIWorldMap full = new zombie.worldMap.UIWorldMap(null, 100, 50);
        full.width = 1000;
        full.height = 560;
        return full;
    }

    // Build 42 layout: UIManager.UI -> AtomUI root -> AtomUIMap (x=110,y=70) -> UIWorldMap(0,0).
    static void buildAtomMap() {
        buildPlayers();
        classicMapRef = new zombie.worldMap.UIWorldMap(null, 0, 0);
        atomMapRef = new zombie.ui.AtomUIMap(classicMapRef);
        atomMapRef.setRect(110, 70, 1000, 560);  // readable only through the boxed interface getters
        zombie.ui.AtomUI root = new zombie.ui.AtomUI();
        root.nodes.add(atomMapRef);
        atomMapRef.parentNode = root;
        minimapRef = null;
        zombie.ui.UIManager.UI.clear();
        zombie.ui.UIManager.UI.add(root);
    }

    // Build 41 layout: UIManager.UI -> UIElement container (10,20) -> UIWorldMap (100,50).
    // (This scenario stays although the Build 41 support is gone: the classic UIElement tree
    //  exists in Build 42.23 too - it implements UIElementInterface - e.g. for the minimap
    //  and old-style panels, so the DLL still has to read it.)
    static void buildClassicMap() {
        buildPlayers();
        classicMapRef = makeFullMap();
        atomMapRef = null;
        minimapRef = null;
        zombie.ui.UIElement container = new zombie.ui.UIElement(null, 10, 20);
        container.Controls.add(classicMapRef);
        classicMapRef.Parent = container;  // AddChild sets Parent in the real game
        zombie.ui.UIManager.UI.clear();
        zombie.ui.UIManager.UI.add(container);
    }

    // Build 42 reality: a small always-visible minimap AND the full map in the tree.
    // The labels must bind to the FULL map, not the minimap.
    static void buildMinimapAndFullMap() {
        buildPlayers();
        minimapRef = makeMinimap();
        classicMapRef = makeFullMap();
        atomMapRef = null;
        zombie.ui.UIElement container = new zombie.ui.UIElement(null, 10, 20);
        container.Controls.add(classicMapRef);
        classicMapRef.Parent = container;
        zombie.ui.UIManager.UI.clear();
        zombie.ui.UIManager.UI.add(minimapRef);
        zombie.ui.UIManager.UI.add(container);
    }

    // Build 42 MP reality: a hidden UIWorldMap keeps visible == true but is collapsed to
    // 0x0. A zero-sized map must never count as the open full map (it would suppress the
    // arrows and draw labels over the world view).
    static void buildPhantomMap() {
        buildPlayers();
        classicMapRef = new zombie.worldMap.UIWorldMap(null, 0, 0);  // visible, 0x0
        atomMapRef = null;
        minimapRef = null;
        zombie.ui.UIManager.UI.clear();
        zombie.ui.UIManager.UI.add(classicMapRef);
    }

    // The 0x0 phantom next to a real full map: the real map must win.
    static void buildPhantomPlusFullMap() {
        buildPlayers();
        classicMapRef = makeFullMap();
        zombie.worldMap.UIWorldMap phantom = new zombie.worldMap.UIWorldMap(null, 0, 0);
        atomMapRef = null;
        minimapRef = null;
        zombie.ui.UIElement container = new zombie.ui.UIElement(null, 10, 20);
        container.Controls.add(classicMapRef);
        classicMapRef.Parent = container;
        zombie.ui.UIManager.UI.clear();
        zombie.ui.UIManager.UI.add(phantom);
        zombie.ui.UIManager.UI.add(container);
    }

    // Build 42 MP reality #2: the Atom map wrapper keeps its full size while being hidden
    // (isVisible() == false). A field-only reader did not see that and treated the map as
    // open - which switched the player arrows off for the whole session.
    static void buildHiddenAtomMap() {
        buildAtomMap();
        atomMapRef.setVisible(false);
    }

    // Build 42 while playing: only the minimap is visible -> no labels.
    static void buildMinimapOnly() {
        buildPlayers();
        minimapRef = makeMinimap();
        classicMapRef = null;
        atomMapRef = null;
        zombie.ui.UIManager.UI.clear();
        zombie.ui.UIManager.UI.add(minimapRef);
    }

    // Build 42 with the map open: the atom full map AND the classic minimap together.
    static void buildAtomFullPlusMinimap() {
        buildPlayers();
        minimapRef = makeMinimap();
        classicMapRef = new zombie.worldMap.UIWorldMap(null, 0, 0);
        atomMapRef = new zombie.ui.AtomUIMap(classicMapRef);
        atomMapRef.setRect(110, 70, 1000, 560);
        zombie.ui.AtomUI root = new zombie.ui.AtomUI();
        root.nodes.add(atomMapRef);
        atomMapRef.parentNode = root;
        zombie.ui.UIManager.UI.clear();
        zombie.ui.UIManager.UI.add(root);
        zombie.ui.UIManager.UI.add(minimapRef);
    }

    public static void main(String[] args) {
        int failures = 0;
        IsoPlayer p = makePlayer("ТестовыйВыживший", 12345.678f, 2345.5f, new zombie.iso.IsoCell());
        p.square = new IsoGridSquare(1234, 234, 0);  // the early tests expect this cell
        String name = p.username;

        // 1. main menu: no player at all
        IsoPlayer.instance = null;
        failures += report("no player (instance == null)", testNoPlayer());

        // 2. normal in-game case through getInstance()
        IsoPlayer.instance = p;
        failures += report("player via getInstance()", testPlayer(name));

        // 3. fallback to players[0]
        IsoPlayer.instance = null;
        IsoPlayer.players[0] = p;
        failures += report("player via players[0]", testPlayer(name));
        IsoPlayer.players[0] = null;

        // 4. player without a grid square
        IsoPlayer.instance = p;
        IsoGridSquare saved = p.square;
        p.square = null;
        failures += report("player without square", testNoSquare(name));
        p.square = saved;

        // 5. called from a non-Java thread (attach/detach path)
        failures += report("read from foreign thread", testForeignThread(name));

        // 6..13. the world map: labels at every player the client sees
        buildAtomMap();
        // (local, on-screen remote, off-screen remote)
        failures += report("map labels via Atom (Build 42)", testMapLabels("Локальный", "Сосед", "Дальний"));
        hideMap(true);
        failures += report("map hidden -> no labels", testMapClosed());
        hideMap(false);
        zombie.Lua.LuaManager.GlobalObject.fail = true;  // getOnlinePlayers() throws -> IsoPlayer.getPlayers()
        failures += report("map labels via Atom + IsoPlayer.getPlayers()", testMapLabels("Локальный", "Сосед", "Дальний"));
        IsoPlayer.getPlayersFail = true;                 // ... and that fails too -> the cell's object list
        failures += report("map labels via Atom + cell fallback", testMapLabels("Локальный", "Сосед", "Дальний"));
        IsoPlayer.getPlayersFail = false;
        zombie.Lua.LuaManager.GlobalObject.fail = false;

        buildClassicMap();
        failures += report("map labels via classic UIElement tree", testMapLabels("Локальный", "Сосед", "Дальний"));
        hideMap(true);
        failures += report("classic map hidden -> no labels", testMapClosed());
        hideMap(false);

        // 14..16. the full map vs. the minimap (the Build 42 fix)
        buildMinimapAndFullMap();
        failures += report("full map wins over the minimap", testMapPrefersFullMap("Локальный", "Сосед", "Дальний"));
        buildMinimapOnly();
        failures += report("minimap only -> no labels", testMinimapOnlyClosed());
        buildPhantomMap();
        failures += report("zero-sized phantom map is not the full map (arrows stay on)", testPhantomMapClosed());
        buildPhantomPlusFullMap();
        failures += report("real map beats the 0x0 phantom", testPhantomPlusFullMap("Локальный", "Сосед", "Дальний"));
        buildAtomFullPlusMinimap();
        failures += report("atom map wins over the minimap", testAtomBeatsMinimap("Локальный", "Сосед", "Дальний"));
        hideMap(true);
        failures += report("atom hidden, minimap visible -> no labels", testMapClosed());
        hideMap(false);
        buildHiddenAtomMap();
        failures += report("hidden atom map keeps its size - not open, arrows stay on", testHiddenAtomMapClosed());

        // 17..18. the player list (arrows + labels data source)
        buildPlayers();
        failures += report("player list (local + online)", testPlayersList());
        zombie.Lua.LuaManager.GlobalObject.fail = true;  // -> IsoPlayer.getPlayers()
        failures += report("player list via IsoPlayer.getPlayers()", testPlayersListGetPlayers());
        IsoPlayer.getPlayersFail = true;                 // -> the cell's object list
        failures += report("player list via cell fallback", testPlayersListCellFallback());
        IsoPlayer.getPlayersFail = false;
        zombie.Lua.LuaManager.GlobalObject.fail = false;

        // 19. the stale memory: gone players are remembered as outdated information
        buildPlayers();
        failures += report("stale memory: live list", testStaleMemory1());
        zombie.Lua.LuaManager.GlobalObject.online.clear();  // everyone left render range
        failures += report("stale memory: remembered as stale", testStaleMemory2());

        // 19..24. the features, through the Build 42 API (CharacterStat,
        // RestoreToFullHealth, PerkList, ClimateManager, the debug flags)
        buildPlayers();
        failures += report("heal / rest / feed (B42 CharacterStat + RestoreToFullHealth)", testActions());
        failures += report("cheats accepted in single player (CheatType via setCheat)", testCheatsAccepted());
        failures += report("cheat refused by the server -> Rejected, not shown as on", testCheatsRefused());
        failures += report("cheat revoked on tick -> bounded re-apply, then the checkbox follows", testCheatsRevoked());
        failures += report("cheat switched on in the game -> checkbox follows", testCheatsFollowGame());
        failures += report("full bright via ClimateFloat layers (daylight, night, ambient, global light)", testDayLight());
        failures += report("full bright: personal light source when the climate does not reach the squares", testDayLightLamp());
        failures += report("full bright: light source survives no player, another cell, chunk reload, refused creation", testDayLightRelight());
        failures += report("weapon: repair, refill, max ammo, delays", testWeapon());
        failures += report("perks: all +1 / -1 / +10", testPerks());
        failures += report("stats tab: health, stamina, hunger, thirst, panic, ...", testStats());

        // 25. the menu: tabs, sub-tabs, checkboxes, buttons, dragging, settings
        failures += report("menu: layout, hit-tests, drag, settings", testMenuHit());
        failures += report("menu: map labels / arrows / panel checkboxes switch the drawing", testDisplayToggles());
        failures += report("menu: items tab - search, give x1/x10, paging", testMenuItems());
        failures += report("menu: skill dropdown - open, select, scroll, +1/-1", testMenuSkills());
        failures += report("one perk: names, +1/-1 with the XP sync", testPerkOne());
        buildItems();
        failures += report("items: catalog (incl. mods), search, give", testItems());

        System.out.println(failures == 0 ? "JNI TESTS PASSED" : ("JNI TESTS FAILED: " + failures));
        System.exit(failures == 0 ? 0 : 1);
    }

    static int report(String what, int rc) {
        System.out.println((rc == 0 ? "  ok   " : "  FAIL ") + what + (rc == 0 ? "" : (" (code " + rc + ") " + lastError())));
        return rc == 0 ? 0 : 1;
    }
}
