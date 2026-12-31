package zombie.worldMap;
/** Mock of zombie.worldMap.UIWorldMap. */
public class UIWorldMap extends zombie.ui.UIElement {
    public final UIWorldMapV1 api = new UIWorldMapV1();
    public UIWorldMap(zombie.ui.UIElement parent, double x, double y) { super(parent, x, y); }
    public UIWorldMapV1 getAPIv1() { return api; }
    public UIWorldMapV1 getAPI() { return api; }
}
