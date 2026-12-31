package zombie.characters;
import java.util.EnumMap;
import java.util.HashMap;
import java.util.Map;
/** Mock of Build 42 zombie.characters.Stats: generic access through CharacterStat
 *  (get/set/add), no per-stat getters any more. set() clamps to the stat's range. */
public class Stats {
    private final Map<CharacterStat, Float> values = new HashMap<>();
    public Stats() { for (CharacterStat s : new CharacterStat[]{CharacterStat.ENDURANCE, CharacterStat.HUNGER, CharacterStat.THIRST,
            CharacterStat.PANIC, CharacterStat.FATIGUE, CharacterStat.INTOXICATION, CharacterStat.TEMPERATURE, CharacterStat.STRESS, CharacterStat.PAIN})
        values.put(s, s.def); }
    public float get(CharacterStat stat) { Float v = values.get(stat); return v == null ? stat.def : v; }
    public boolean set(CharacterStat stat, float value) { values.put(stat, stat.clamp(value)); return true; }
    public boolean add(CharacterStat stat, float amount) { return set(stat, get(stat) + amount); }
    public boolean remove(CharacterStat stat, float amount) { return set(stat, get(stat) - amount); }
}
