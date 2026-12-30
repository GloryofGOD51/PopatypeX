// Skills: the perk list for the dropdown and the +1 / -1 / "all" operations.
//
// Build 42: every perk is in PerkFactory.PerkList (an ArrayList of PerkFactory.Perk);
// levels change through IsoGameCharacter.LevelPerk(Perk) / LoseLevel(Perk). Those two
// change only the level, not the XP - the game recomputes the level from XP on its next
// XP tick - so right after a change XP.setXPToLevel(perk, level) keeps it in place.
// Build 41 (one static Perk field per skill) is the fallback for "all skills".
#pragma once
#include <jni.h>

#include "game/javabridge.h"

#include "game/result.h"

class PerkSkills {
public:
    // Fills the localized names (PerkFactory.getPerkName, fallback Perk.getName) in
    // PerkList order and returns their count.
    int perkNames(JavaBridge& bridge, char (*names)[64], int max);
    // +1 (direction > 0) / -1 on the selected perk; the note reports the new level.
    ActionResult perkChange(JavaBridge& bridge, int perkIndex, int direction, char* note, size_t noteCap);
    bool readPerkLevel(JavaBridge& bridge, int perkIndex, int& level);
    // Every perk: direction +1 = LevelPerk, -1 = LoseLevel, repeated `times`.
    ActionResult perksAll(JavaBridge& bridge, int direction, int times, char* note, size_t noteCap);

private:
    bool perkAt(JNIEnv* env, int perkIndex, jobject& perk, jobject& list);

    jclass perkFactoryCls_ = nullptr;
    jfieldID perkList_ = nullptr;                               // PerkFactory.PerkList (static)
    jmethodID getPerkName_ = nullptr;    // PerkFactory.getPerkName(Perk) -> String
    jmethodID perkGetName_ = nullptr;    // Perk.getName() -> String (id, fallback)
    jmethodID getPerkLevel_ = nullptr;   // IsoGameCharacter.getPerkLevel(Perk) -> int
    jmethodID getXp_ = nullptr;          // IsoGameCharacter.getXp() -> IsoGameCharacter$XP
    jmethodID setXpToLevel_ = nullptr;   // XP.setXPToLevel(Perk, int) - keeps the level from drifting back
};
