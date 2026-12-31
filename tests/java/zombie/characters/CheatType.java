package zombie.characters;

import java.util.EnumSet;
import java.util.Set;

/** Mock of zombie.characters.CheatType (Build 42.23): every cheat the game knows, each
 *  requiring a Capability of the player. */
public enum CheatType {
    GOD_MODE(Capability.ToggleGodModHimself),
    INVISIBLE(Capability.ToggleInvisibleHimself),
    UNLIMITED_ENDURANCE(Capability.ToggleUnlimitedEndurance),
    UNLIMITED_AMMO(Capability.ToggleUnlimitedAmmo),
    KNOW_ALL_RECIPES(Capability.ToggleKnowAllRecipes),
    UNLIMITED_CARRY(Capability.ToggleUnlimitedCarry),
    BUILD(Capability.GeneralCheats),
    FARMING(Capability.GeneralCheats),
    FISHING(Capability.GeneralCheats),
    HEALTH(Capability.CanMedicalCheat),
    MECHANICS(Capability.GeneralCheats),
    FAST_MOVE(Capability.GeneralCheats),
    MOVABLES(Capability.GeneralCheats),
    TIMED_ACTION_INSTANT(Capability.GeneralCheats),
    BRUSH_TOOL(Capability.GeneralCheats),
    NO_CLIP(Capability.ToggleNoclipHimself),
    CAN_SEE_EVERYONE(Capability.CanSeeAll),
    CAN_HEAR_EVERYONE(Capability.CanHearAll),
    ZOMBIES_DONT_ATTACK(Capability.GeneralCheats),
    LOOT_ZED(Capability.GeneralCheats),
    LOOT_LOG(Capability.GeneralCheats),
    DEBUG_CONTEXT_MENU(Capability.GeneralCheats),
    ALWAYS_DAY(Capability.ClimateManager),
    ANIMAL(Capability.AnimalCheats),
    ANIMAL_EXTRA_VALUES(Capability.AnimalCheats);

    private final Capability required;
    CheatType(Capability required) { this.required = required; }
    public Capability getRequiredSelfCapability() { return required; }

    // How the mock enforces the capability (both exist in the wild):
    //   checkOnSet  = true : setExtraInfoFlag refuses immediately
    //   checkOnSet  = false: the flag is set and the game's tick (revokeUnauthorizedCheats) clears it
    public static boolean checkOnSet = false;
    public static Set<Capability> granted = EnumSet.allOf(Capability.class);  // single player: everything
}
