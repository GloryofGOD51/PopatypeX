package zombie.ui;

/** Mock of zombie.ui.AtomUI (Build 42 UI framework). Like the real class it has NO
 *  public x/y/width/height/visible fields: everything is exposed through the
 *  UIElementInterface getters as boxed Double / Boolean values. An earlier version of
 *  this mock had a `visible` field, which hid the bug that made hidden maps look open
 *  (and switched the player arrows off). */
public class AtomUI implements UIElementInterface {
    public final java.util.ArrayList nodes = new java.util.ArrayList();
    public AtomUI parentNode = null;
    private boolean visibleFlag = true;
    private double x = 0, y = 0;
    private double width = 0, height = 0;
    public void setVisible(boolean v) { visibleFlag = v; }
    public void setRect(double x, double y, double w, double h) { this.x = x; this.y = y; this.width = w; this.height = h; }
    public java.util.ArrayList getNodes() { return nodes; }
    public AtomUI getParentNode() { return parentNode; }
    public Boolean isVisible() { return visibleFlag; }
    public Double getX() { return x; }
    public Double getY() { return y; }
    public Double getWidth() { return width; }
    public Double getHeight() { return height; }
    public UIElementInterface getParent() { return parentNode; }
}
