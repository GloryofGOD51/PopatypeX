// The UNSAFE toggles: the game's own debug cheats, applied the way the game's debug
// menu applies them.
//
// Build 42.23 keeps every cheat in zombie.characters.CheatType (GOD_MODE, NO_CLIP,
// UNLIMITED_CARRY, ...) on the character: IsoGameCharacter.setCheat(CheatType, boolean)
// / isCheatSet(CheatType) and IsoPlayer.setExtraInfoFlag(CheatType, boolean) /
// isExtraInfoFlagSet(CheatType). The older per-cheat setters (setGodMod, setBuildCheat
// ...) still exist and are used as the fallback for earlier builds. A few toggles
// (ghost mode, reading, admin tag, female, ranged-weapon-empty) are plain flags.
//
// Cheats are PERMITTED, not just set: whether a cheat may be switched on is decided
// by the game from the player's capabilities (zombie.characters.Capability - granted
// by the server, all of them for the host of a single-player game). This module never
// tries to get around that: it applies a cheat once, reads the state back and reports
// Rejected when the game did not keep it, so the menu can show the truth instead of a
// checkbox that fights the game's anti-cheat.
#pragma once
#include <jni.h>

#include "ui/menu.h"  // MenuAction

#include "game/javabridge.h"

// One UNSAFE toggle and the game members behind it. `cheatType` names a
// CheatType constant; setter/getter the legacy per-cheat accessors; setter2/getter2 an
// alternative legacy spelling (setInvincible / setInvulnerable). All optional.
struct CheatDef {
    MenuAction action;
    const char* cheatType;  // "GOD_MODE" (zombie.characters.CheatType) or nullptr
    const char* setter;     // "setGodMod" or nullptr
    const char* getter;     // "isGodMod" or nullptr
    const char* setter2;    // alternative name or nullptr
    const char* getter2;    // alternative name or nullptr
    const char* label;      // for the log / the result note
};

// The UNSAFE -> Персонаж / Читы toggles in menu order.
const CheatDef* cheatByAction(MenuAction action);
const CheatDef* cheatList(int& count);

enum class CheatOutcome { Ok, NoPlayer, Unavailable, Rejected };

class CheatSystem {
public:
    // Applies `value` to the local player through every API this build has, then
    // reads the state back. Rejected = the game did not keep the flag (the player has
    // no permission for this cheat on this server); Unavailable = no known API.
    CheatOutcome set(JavaBridge& bridge, const CheatDef& def, bool value, char* note, size_t noteCap);
    // Reads the real state. False when this build has no getter for the cheat.
    bool read(JavaBridge& bridge, const CheatDef& def, bool& out);
    // Which accessors were used by the last successful set()/read() (for the log).
    const char* lastPath() const { return lastPath_; }

private:
    bool resolve(JNIEnv* env, jclass playerCls);
    void notePath(const char* what, bool used);

    bool resolved_ = false;
    jclass cheatTypeCls_ = nullptr;  // zombie.characters.CheatType
    jmethodID setCheat_ = nullptr;   // IsoGameCharacter.setCheat(CheatType, boolean)
    jmethodID isCheatSet_ = nullptr; // IsoGameCharacter.isCheatSet(CheatType)
    jmethodID setFlag_ = nullptr;    // IsoPlayer.setExtraInfoFlag(CheatType, boolean)
    jmethodID isFlagSet_ = nullptr;  // IsoPlayer.isExtraInfoFlagSet(CheatType)
    char lastPath_[96] = {};
};
