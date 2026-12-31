package zombie.core.textures;

/** Mock of zombie.core.textures.TextureFBO (Build 42.23) as the DLL uses it: a framebuffer
 *  with getWidth() / getHeight(). UIManager.uiFbo is one of these. */
public class TextureFBO {
    public final int width, height;
    public TextureFBO(int width, int height) {
        this.width = width;
        this.height = height;
    }
    public int getWidth() { return width; }
    public int getHeight() { return height; }
}
