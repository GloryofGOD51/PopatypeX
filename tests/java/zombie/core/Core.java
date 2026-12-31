package zombie.core;
/** Mock of zombie.core.Core: UI scale = 1280 / 1024 = 1.25. */
public class Core {
    private static final Core instance = new Core();
    public static Core getInstance() { return instance; }
    public int getScreenWidth() { return 1280; }
    public int getScreenHeight() { return 720; }
    public int getOffscreenWidth(int player) { return 1024; }
    public int getOffscreenHeight(int player) { return 576; }
}
