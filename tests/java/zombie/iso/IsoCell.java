package zombie.iso;

import java.util.ArrayList;
import java.util.Stack;

/** Mock of zombie.iso.IsoCell: the world cell with its object list and its lampposts
 *  (light sources), as in Build 42.23:
 *      IsoLightSource addLamppost(int x, int y, int z, float r, float g, float b, int rad)
 *      void addLamppost(IsoLightSource light)
 *      void removeLamppost(IsoLightSource light)
 *      Stack<IsoLightSource> getLamppostPositions() */
public class IsoCell {
    public final java.util.ArrayList objects = new java.util.ArrayList();
    public final Stack<IsoLightSource> lamps = new Stack<>();
    /** Test switch: the build cannot register light sources (addLamppost yields nothing / throws). */
    public static boolean addFails = false;
    /** Test switch: the 7-argument addLamppost overload is broken in this build -> the DLL must
     *  fall back to creating an IsoLightSource itself and registering it with addLamppost(IsoLightSource). */
    public static boolean addOverloadBroken = false;
    public java.util.ArrayList getObjectList() { return objects; }

    public IsoLightSource addLamppost(int x, int y, int z, float r, float g, float b, int rad) {
        if (addFails) return null;
        if (addOverloadBroken) throw new IllegalStateException("mock: overload broken");
        IsoLightSource light = new IsoLightSource(x, y, z, r, g, b, rad);
        lamps.add(light);
        return light;
    }
    public void addLamppost(IsoLightSource light) {
        if (addFails) throw new IllegalStateException("mock: light sources refused");
        lamps.add(light);
    }
    public void removeLamppost(IsoLightSource light) { lamps.remove(light); }
    public void removeLamppost(int x, int y, int z) {
        for (int i = lamps.size() - 1; i >= 0; --i) {
            IsoLightSource l = lamps.get(i);
            if (l.x == x && l.y == y && l.z == z) lamps.remove(i);
        }
    }
    public Stack<IsoLightSource> getLamppostPositions() { return lamps; }
}
