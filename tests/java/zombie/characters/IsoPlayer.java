package zombie.characters;

import zombie.iso.IsoCell;
import zombie.iso.IsoMovingObject;
import zombie.inventory.InventoryItem;
import java.util.EnumSet;
import java.util.HashMap;

/** Mock with the Build 42.23 members the DLL uses. Cheats go through the real
 *  mechanism: setCheat / setExtraInfoFlag (CheatType) backed by PlayerCheats, with the
 *  legacy per-cheat setters delegating to them. Flags without a CheatType (ghost mode,
 *  reading, admin tag, female, empty ranged weapon) stay plain fields. */
public final class IsoPlayer extends IsoMovingObject {
    public static IsoPlayer instance;
    public static final IsoPlayer[] players = new IsoPlayer[4];
    public String username = "ТестовыйВыживший";
    public IsoCell cell = new IsoCell();
    public float health = 1.0f;
    public final Stats stats = new Stats();
    public final zombie.characters.BodyDamage.BodyDamage bodyDamage = new zombie.characters.BodyDamage.BodyDamage();
    public final zombie.characters.BodyDamage.Nutrition nutrition = new zombie.characters.BodyDamage.Nutrition();
    public final PlayerCheats cheats = new PlayerCheats();
    public final HashMap<String, Boolean> flags = new HashMap<>();
    public float meleeDelay = 0.3f, recoilDelay = 0.4f;
    public InventoryItem primary = null;
    public static IsoPlayer getInstance() { return instance; }
    public static boolean getPlayersFail = false;  // test switch: force the cell fallback
    /** Every player this client knows (the local one and the online list). */
    public static java.util.List<IsoPlayer> getPlayers() {
        if (getPlayersFail) throw new RuntimeException("mock failure");
        java.util.List<IsoPlayer> out = new java.util.ArrayList<>();
        if (instance != null) out.add(instance);
        for (int i = 1; i < 4; ++i) if (players[i] != null) out.add(players[i]);
        out.addAll(zombie.Lua.LuaManager.GlobalObject.online);
        return out;
    }
    public String getUsername() { return username; }
    public IsoCell getCell() { return cell; }
    /** IsoPlayer.getPlayerIndex(): the index of the local player (0 in single player and on a client). */
    public static int getPlayerIndex() { return 0; }
    public float getHealth() { return health; }
    public void setHealth(float v) { health = v; }
    public Stats getStats() { return stats; }
    public zombie.characters.BodyDamage.BodyDamage getBodyDamage() { return bodyDamage; }
    public zombie.characters.BodyDamage.Nutrition getNutrition() { return nutrition; }
    public float getTemperatureBody() { return 37f; }
    public void setMeleeDelay(float v) { meleeDelay = v; }
    public void setRecoilDelay(float v) { recoilDelay = v; }
    public zombie.inventory.InventoryItem getPrimaryHandItem() { return primary; }
    public void LevelPerk(zombie.characters.skills.PerkFactory.Perk perk) { ++perk.level; }
    public void LoseLevel(zombie.characters.skills.PerkFactory.Perk perk) { perk.level = Math.max(0, perk.level - 1); }
    public int getPerkLevel(zombie.characters.skills.PerkFactory.Perk perk) { return perk.level; }
    public final zombie.inventory.ItemContainer inventory = new zombie.inventory.ItemContainer();
    public zombie.inventory.ItemContainer getInventory() { return inventory; }
    public final XP xp = new XP();
    public XP getXp() { return xp; }
    public static class XP {
        public java.util.HashMap<zombie.characters.skills.PerkFactory.Perk, Integer> levels = new java.util.HashMap<>();
        public void setXPToLevel(zombie.characters.skills.PerkFactory.Perk perk, int level) { levels.put(perk, level); }
    }

    // ---- plain flags ------------------------------------------------------------------------------
    private void flag(String name, boolean v) { flags.put(name, v); }
    private boolean flag(String name) { Boolean b = flags.get(name); return b != null && b; }

    // ---- the cheat store (Build 42.23) -----------------------------------------------------------
    // IsoGameCharacter.setCheat / isCheatSet
    public void setCheat(CheatType type, boolean value) { setExtraInfoFlag(type, value); }
    public boolean isCheatSet(CheatType type) { return cheats.isSet(type); }
    // IsoPlayer.setExtraInfoFlag / isExtraInfoFlagSet: the capability is checked either
    // here (checkOnSet) or by the game's tick (revokeUnauthorizedCheats).
    public void setExtraInfoFlag(CheatType type, boolean value) {
        if (value && CheatType.checkOnSet && !CheatType.granted.contains(type.getRequiredSelfCapability())) return;
        cheats.set(type, value);
        PlayerCheats.reportCheatChange(this, type, value);
    }
    public boolean isExtraInfoFlagSet(CheatType type) { return cheats.isSet(type); }
    // What the game's tick does: cheats the player is not authorized for are revoked.
    public void revokeUnauthorizedCheats() {
        for (CheatType t : CheatType.values())
            if (cheats.isSet(t) && !CheatType.granted.contains(t.getRequiredSelfCapability())) cheats.set(t, false);
    }
    public PlayerCheats getExtraInfoFlags() { return cheats; }

    // ---- legacy per-cheat accessors, delegating to the store (as in 42.23) --------------------
    public void setGodMod(boolean v) { setCheat(CheatType.GOD_MODE, v); }
    public boolean isGodMod() { return isCheatSet(CheatType.GOD_MODE); }
    public void setNoClip(boolean v) { setCheat(CheatType.NO_CLIP, v); }
    public boolean isNoClip() { return isCheatSet(CheatType.NO_CLIP); }
    public void setInvincible(boolean v) { flag("inv", v); }
    public boolean isInvincible() { return flag("inv"); }
    public void setInvulnerable(boolean v) { flag("inv", v); }
    public boolean isInvulnerable() { return flag("inv"); }
    public void setInvisible(boolean v) { setCheat(CheatType.INVISIBLE, v); }
    public boolean isInvisible() { return isCheatSet(CheatType.INVISIBLE); }
    public void setZombiesDontAttack(boolean v) { setCheat(CheatType.ZOMBIES_DONT_ATTACK, v); }
    public boolean isZombiesDontAttack() { return isCheatSet(CheatType.ZOMBIES_DONT_ATTACK); }
    public void setGhostMode(boolean v) { flag("ghost", v); }
    public boolean isGhostMode() { return flag("ghost"); }
    public void setUnlimitedCarry(boolean v) { setCheat(CheatType.UNLIMITED_CARRY, v); }
    public boolean isUnlimitedCarry() { return isCheatSet(CheatType.UNLIMITED_CARRY); }
    public void setUnlimitedEndurance(boolean v) { setCheat(CheatType.UNLIMITED_ENDURANCE, v); }
    public boolean isUnlimitedEndurance() { return isCheatSet(CheatType.UNLIMITED_ENDURANCE); }
    public void setTimedActionInstantCheat(boolean v) { setCheat(CheatType.TIMED_ACTION_INSTANT, v); }
    public boolean isTimedActionInstantCheat() { return isCheatSet(CheatType.TIMED_ACTION_INSTANT); }
    public void setBuildCheat(boolean v) { setCheat(CheatType.BUILD, v); }
    public boolean isBuildCheat() { return isCheatSet(CheatType.BUILD); }
    public void setFarmingCheat(boolean v) { setCheat(CheatType.FARMING, v); }
    public boolean isFarmingCheat() { return isCheatSet(CheatType.FARMING); }
    public void setHealthCheat(boolean v) { setCheat(CheatType.HEALTH, v); }
    public boolean isHealthCheat() { return isCheatSet(CheatType.HEALTH); }
    public void setMechanicsCheat(boolean v) { setCheat(CheatType.MECHANICS, v); }
    public boolean isMechanicsCheat() { return isCheatSet(CheatType.MECHANICS); }
    public void setMovablesCheat(boolean v) { setCheat(CheatType.MOVABLES, v); }
    public boolean isMovablesCheat() { return isCheatSet(CheatType.MOVABLES); }
    public void setAlwaysDayCheat(boolean v) { setCheat(CheatType.ALWAYS_DAY, v); }
    public boolean isAlwaysDayCheat() { return isCheatSet(CheatType.ALWAYS_DAY); }
    public void setReading(boolean v) { flag("read", v); }
    public boolean isReading() { return flag("read"); }
    public void setShowAdminTag(boolean v) { flag("admin", v); }
    public boolean isShowAdminTag() { return flag("admin"); }
    public void setRangedWeaponEmpty(boolean v) { flag("empty", v); }
    public boolean isRangedWeaponEmpty() { return flag("empty"); }
    public void setFemale(boolean v) { flag("female", v); }
    public boolean isFemale() { return flag("female"); }
}
