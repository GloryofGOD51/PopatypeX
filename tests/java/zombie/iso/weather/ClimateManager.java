package zombie.iso.weather;

import java.util.ArrayList;

/** Mock of zombie.iso.weather.ClimateManager as of Build 42.23: every value is a
 *  layered ClimateFloat whose FINAL value is what the renderer reads.
 *      final = override (if enabled) else modded (if enabled) else admin (if enabled) else internal
 *  The simulation rewrites the INTERNAL layer every tick - so a value written through the
 *  legacy setter does not survive it, while a layer of its own does. */
public class ClimateManager {
    private static final ClimateManager instance = new ClimateManager();

    /** Flip to true to model a build whose PLAIN getters - the ones the renderer reads -
     *  compute from the INTERNAL layer and ignore the override/modded/admin layers.
     *  FullBright must notice that (its layered values verify, the world stays dark)
     *  and re-apply every frame then. */
    public static boolean rendererReadsInternal = false;

    public static final int FLOAT_DAYLIGHT_STRENGTH = 0, FLOAT_NIGHT_STRENGTH = 1, FLOAT_AMBIENT = 2,
            FLOAT_GLOBAL_LIGHT_INTENSITY = 3, FLOAT_MAX = 4;

    public static final class ClimateFloat {
        private final int id;
        private final String name;
        private float internal = 0f, admin = 0f, modded = 0f, overrideValue = 0f;
        private boolean enableAdmin = false, enableModded = false, enableOverride = false;
        ClimateFloat(int id, String name) { this.id = id; this.name = name; }
        public ClimateFloat init(int id, String name) { return this; }
        public int getID() { return id; }
        public String getName() { return name; }
        public float getInternalValue() { return internal; }
        public float getAdminValue() { return admin; }
        public float getModdedValue() { return modded; }
        public float getOverride() { return overrideValue; }
        public boolean isEnableAdmin() { return enableAdmin; }
        public boolean isEnableModded() { return enableModded; }
        public boolean isEnableOverride() { return enableOverride; }
        public void setAdminValue(float f) { admin = f; }
        public void setEnableAdmin(boolean b) { enableAdmin = b; }
        public void setEnableModded(boolean b) { enableModded = b; }
        public void setModdedValue(float f) { modded = f; }
        public void setModdedInterpolate(float f) { modded = f; }
        public void setOverride(float target, float interpolate) { overrideValue = target; }
        public void setEnableOverride(boolean b) { enableOverride = b; }
        public void setOverrideValue(boolean b) { enableOverride = b; }
        public void setFinalValue(float f) { internal = f; }
        void setInternal(float f) { internal = f; }
        public float getFinalValue() {
            if (enableOverride) return overrideValue;
            if (enableModded) return modded;
            if (enableAdmin) return admin;
            return internal;
        }
    }

    private final ArrayList<ClimateFloat> floats = new ArrayList<>();
    private ClimateManager() {
        floats.add(new ClimateFloat(FLOAT_DAYLIGHT_STRENGTH, "daylight"));
        floats.add(new ClimateFloat(FLOAT_NIGHT_STRENGTH, "night"));
        floats.add(new ClimateFloat(FLOAT_AMBIENT, "ambient"));
        floats.add(new ClimateFloat(FLOAT_GLOBAL_LIGHT_INTENSITY, "globalLight"));
        simulate();
    }
    public static ClimateManager getInstance() { return instance; }
    public ClimateFloat getClimateFloat(int id) { return floats.get(id); }

    /** The game tick: the simulation rewrites the internal layer from the time of day. */
    public void simulate() {
        floats.get(FLOAT_DAYLIGHT_STRENGTH).setInternal(0.15f);  // night
        floats.get(FLOAT_NIGHT_STRENGTH).setInternal(0.8f);
        floats.get(FLOAT_AMBIENT).setInternal(0.2f);
        floats.get(FLOAT_GLOBAL_LIGHT_INTENSITY).setInternal(0.3f);
    }

    /** ClimateManager.resetOverrides(): the game drops every override layer (world load, admin reset). */
    public void resetOverrides() { for (ClimateFloat f : floats) f.setEnableOverride(false); }

    // Plain accessors: the setters only reach the INTERNAL layer; the getters return the
    // final layered value, or - when rendererReadsInternal is set - what the renderer of
    // that other build would see: the internal value, no matter which layer is enabled.
    private float plain(int id) {
        ClimateFloat f = floats.get(id);
        return rendererReadsInternal ? f.getInternalValue() : f.getFinalValue();
    }
    public float getDayLightStrength() { return plain(FLOAT_DAYLIGHT_STRENGTH); }
    public void setDayLightStrength(float f) { floats.get(FLOAT_DAYLIGHT_STRENGTH).setInternal(f); }
    public float getNightStrength() { return plain(FLOAT_NIGHT_STRENGTH); }
    public void setNightStrength(float f) { floats.get(FLOAT_NIGHT_STRENGTH).setInternal(f); }
    public float getAmbient() { return plain(FLOAT_AMBIENT); }
    public void setAmbient(float f) { floats.get(FLOAT_AMBIENT).setInternal(f); }
    /** Build 42.23 has a getter only: the global light intensity is set through its ClimateFloat. */
    public float getGlobalLightIntensity() { return plain(FLOAT_GLOBAL_LIGHT_INTENSITY); }
    public float getTemperature() { return 12.0f; }
}
