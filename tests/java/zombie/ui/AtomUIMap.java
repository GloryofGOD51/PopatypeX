package zombie.ui;

/** Mock of zombie.ui.AtomUIMap: the Build 42 world map wrapper. */
public class AtomUIMap extends AtomUI {
    public final zombie.worldMap.UIWorldMap map;
    public AtomUIMap(zombie.worldMap.UIWorldMap map) { this.map = map; }
    public zombie.worldMap.UIWorldMap getMapUI() { return map; }
}
