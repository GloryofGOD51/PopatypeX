package zombie.characters.skills;
import java.util.ArrayList;
/** Mock of Build 42 PerkFactory: no static per-skill fields, a PerkList instead. */
public class PerkFactory {
    public static class Perk {
        public final String name; public int level = 0;
        Perk(String n) { name = n; }
        public String getName() { return name; }
        public int getLevel() { return level; }
    }
    public static final ArrayList<Perk> PerkList = new ArrayList<>();
    static { for (String n : new String[]{"Fitness", "Strength", "Sprinting", "Aiming", "Cooking", "Mechanics"}) PerkList.add(new Perk(n)); }
    public static Perk getPerkFromName(String name) { for (Perk p : PerkList) if (p.name.equals(name)) return p; return null; }
    public static String getPerkName(Perk perk) { return perk == null ? null : "RU:" + perk.name; }
}
