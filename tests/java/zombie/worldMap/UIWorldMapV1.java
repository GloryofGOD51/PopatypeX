package zombie.worldMap;
/** Mock of zombie.worldMap.UIWorldMapV1. worldToUI returns coordinates of the
 *  WHOLE-WORLD map canvas (like the real game - that is why absolute positions get
 *  culled), and the view is described by its centre (getCenterWorldX/Y). */
public class UIWorldMapV1 {
    public float centerWX = 12300f, centerWY = 2300f;
    public static boolean centerFail = false;
    public float worldToUIX(float wx, float wy) { return (wx - 10000f) * 0.5f; }  // canvas px
    public float worldToUIY(float wx, float wy) { return (wy - 1000f) * 0.5f; }
    public float getCenterWorldX() {
        if (centerFail) throw new RuntimeException("mock centre failure");
        return centerWX;
    }
    public float getCenterWorldY() {
        if (centerFail) throw new RuntimeException("mock centre failure");
        return centerWY;
    }
}
