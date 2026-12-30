package zombie.characters;

import java.util.EnumSet;
import java.util.Set;

/** Mock of zombie.characters.PlayerCheats (Build 42.23): the cheat flag store every
 *  IsoPlayer carries. reportCheatChange is what the real game does when a cheat
 *  changes (it informs the server / the anti-cheat), so the mock COUNTS the calls:
 *  a trainer that kept re-setting a refused cheat would show up here. */
public final class PlayerCheats {
    private final Set<CheatType> set = EnumSet.noneOf(CheatType.class);
    public static int reports = 0;  // reportCheatChange() calls (the "fighting the game" meter)

    public boolean isSet(CheatType flag) { return set.contains(flag); }
    public void clear() { set.clear(); }

    public void set(CheatType flag, boolean value) {
        if (isSet(flag) == value) return;  // no change -> no report
        if (value) set.add(flag); else set.remove(flag);
        ++reports;
    }

    public static void reportCheatChange(IsoPlayer player, CheatType type, boolean enabled) { ++reports; }
}
