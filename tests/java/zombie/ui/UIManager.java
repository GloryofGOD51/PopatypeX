package zombie.ui;

/** Mock of zombie.ui.UIManager (Build 42.23): the static UI list as a field AND as
 *  a static getter, and the static UI framebuffer uiFbo. The UI is drawn into uiFbo
 *  (1024x576 here) and stretched to the screen (Core 1280x720) -> UI scale 1.25. */
public class UIManager {
    public static final java.util.ArrayList UI = new java.util.ArrayList();
    public static java.util.ArrayList getUI() { return UI; }
    public static zombie.core.textures.TextureFBO uiFbo = new zombie.core.textures.TextureFBO(1024, 576);
}
