package zombie.ui;

/** Mock of zombie.ui.UIElementInterface (Build 42.23): the interface BOTH UI frameworks
 *  implement. Its getters return BOXED values - that is the whole point of the mock:
 *  the bridge must read them through the interface, not through fields. */
public interface UIElementInterface {
    Boolean isVisible();
    Double getX();
    Double getY();
    Double getWidth();
    Double getHeight();
    UIElementInterface getParent();
}
