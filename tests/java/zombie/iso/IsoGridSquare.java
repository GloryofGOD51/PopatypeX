package zombie.iso;

/** Mock with the same public members as Project Zomboid's zombie.iso.IsoGridSquare, plus the
 *  Build 42.23 lighting readback: getLightLevel(playerIndex) and getLightInfo(playerNumber).
 *  A square's light is the brightest lamppost of its cell in range, otherwise - when the
 *  climate reaches the lighting - the climate's ambient / daylight. */
public final class IsoGridSquare {
    /** Test switch: false models a build where the climate values do NOT reach the square
     *  lighting (the climate says "day", the square stays dark). FullBright must notice that
     *  and add its personal light source. */
    public static boolean climateAffectsLight = true;

    public int x; public int y; public int z;
    public IsoCell cell;  // the cell the square belongs to: its lampposts light the square
    public IsoGridSquare(int x, int y, int z) { this(x, y, z, null); }
    public IsoGridSquare(int x, int y, int z, IsoCell cell) {
        this.x = x;
        this.y = y;
        this.z = z;
        this.cell = cell;
    }
    public int getX() { return x; }
    public int getY() { return y; }
    public int getZ() { return z; }

    public float getLightLevel(int playerIndex) {
        float lamp = 0f;
        if (cell != null) {
            for (IsoLightSource l : cell.lamps) {
                if (!l.active) continue;
                if (Math.abs(l.x - x) <= l.radius && Math.abs(l.y - y) <= l.radius && l.z == z) lamp = Math.max(lamp, l.r);
            }
        }
        zombie.iso.weather.ClimateManager cm = zombie.iso.weather.ClimateManager.getInstance();
        float climate = climateAffectsLight ? Math.max(cm.getDayLightStrength(), cm.getAmbient()) : 0.1f;
        return Math.max(lamp, climate);
    }
    /** The colour the renderer tints the square with: greyscale of the light level. */
    public zombie.core.textures.ColorInfo getLightInfo(int playerNumber) {
        float v = getLightLevel(playerNumber);
        return new zombie.core.textures.ColorInfo(v, v, v, 1f);
    }
}
