package zombie.characters;
/** Mock of Build 42 zombie.characters.CharacterStat: a registered stat with its own
 *  value range (minimum/maximum), exactly like the real Build 42 class. */
public class CharacterStat {
    private static final java.util.Map<String, CharacterStat> REGISTRY = new java.util.HashMap<>();
    public final String id; public final float min, max, def;
    private CharacterStat(String id, float min, float max, float def) { this.id = id; this.min = min; this.max = max; this.def = def; }
    public static CharacterStat register(String id, float min, float max, float def) {
        CharacterStat s = new CharacterStat(id, min, max, def); REGISTRY.put(id, s); return s;
    }
    public static CharacterStat getById(String id) { return REGISTRY.get(id); }
    public String getId() { return id; }
    public float getMinimumValue() { return min; }
    public float getMaximumValue() { return max; }
    public float getDefaultValue() { return def; }
    public float clamp(float v) { return v < min ? min : (v > max ? max : v); }

    public static final CharacterStat ENDURANCE = register("ENDURANCE", 0f, 1f, 1f);
    public static final CharacterStat HUNGER = register("HUNGER", 0f, 1f, 0f);
    public static final CharacterStat THIRST = register("THIRST", 0f, 1f, 0f);
    public static final CharacterStat PANIC = register("PANIC", 0f, 1f, 0f);
    public static final CharacterStat FATIGUE = register("FATIGUE", 0f, 1f, 0f);
    public static final CharacterStat INTOXICATION = register("INTOXICATION", 0f, 1f, 0f);
    public static final CharacterStat TEMPERATURE = register("TEMPERATURE", 30f, 42f, 37f);
    public static final CharacterStat STRESS = register("STRESS", 0f, 1f, 0f);
    public static final CharacterStat PAIN = register("PAIN", 0f, 1f, 0f);
    public static final CharacterStat ANGER = register("ANGER", 0f, 1f, 0f);
    public static final CharacterStat FITNESS = register("FITNESS", 0f, 1f, 0f);
}
