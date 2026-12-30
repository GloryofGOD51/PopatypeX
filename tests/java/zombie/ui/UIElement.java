package zombie.ui;

/** Mock of zombie.ui.UIElement (classic framework, Build 41 and older-style panels).
 *  Like Build 42.23 it exposes the UIElementInterface getters as boxed values; the
 *  public fields are kept because JNI can read them as the fast path. */
public class UIElement implements UIElementInterface {
    public final java.util.ArrayList Controls = new java.util.ArrayList();
    public UIElement Parent = null;
    public boolean visible = true;
    public double x = 0, y = 0;
    public double width = 0, height = 0;  // Build 42 keeps a small minimap in the tree
    public UIElement(UIElement parent, double x, double y) { this.Parent = parent; this.x = x; this.y = y; }
    public java.util.ArrayList getControls() { return Controls; }
    public Boolean isVisible() { return visible; }
    public Double getX() { return x; }
    public Double getY() { return y; }
    public Double getWidth() { return width; }
    public Double getHeight() { return height; }
    public UIElementInterface getParent() { return Parent; }
}
