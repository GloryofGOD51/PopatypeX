package zombie.core;
/** Mock of zombie.core.Core (Build 42.23) as the DLL uses it: the game's notion of the
 *  screen size, Core.getScreenWidth() / Core.getScreenHeight(). (The Build 42 UI buffer
 *  size lives in UIManager.uiFbo; the Build 41 source Core.getOffscreenWidth/Height was
 *  removed together with the Build 41 support.) */
public class Core {
    private static final Core instance = new Core();
    public static Core getInstance() { return instance; }
    public int getScreenWidth() { return 1280; }
    public int getScreenHeight() { return 720; }
}
