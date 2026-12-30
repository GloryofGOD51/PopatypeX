// Reading and restoring the local character's live stats - the "Игрок" tab and the
// Heal / Rest / Feed buttons.
//
// Build 42 (the target): stats live in Stats.get/set(CharacterStat, float) with the
// stat objects in the static fields of zombie.characters.CharacterStat; body damage
// is zombie.characters.BodyDamage.BodyDamage (RestoreToFullHealth). Build 41 accessors
// (getEndurance/setEndurance, the bodyDamage package) are the fallback.
#pragma once
#include <jni.h>

#include "game/javabridge.h"

#include "game/result.h"

// One character stat. value/min/max are the game's own numbers; the UI shows the
// percentage between min and max.
struct StatValue {
    bool valid = false;
    float value = 0.0f, min = 0.0f, max = 1.0f;
};

struct CharacterStats {
    bool valid = false;              // a player exists and at least one value was read
    float health = -1.0f;            // 0..100 (BodyDamage.getOverallBodyHealth, fallback getHealth*100)
    StatValue endurance, hunger, thirst, panic, fatigue, intoxication, temperature, stress, pain;
    int infected = -1;               // -1 unknown, 0 no, 1 yes
    float weight = -1.0f;            // kg
    float calories = -1.0f;
};

class CharacterStatsReader {
public:
    // The "Игрок" tab. False when nothing could be read.
    bool readStats(JavaBridge& bridge, CharacterStats& out);
    float readHealth(JavaBridge& bridge);

    // Full heal: BodyDamage.RestoreToFullHealth() + overall health + setHealth (B42);
    // body-part loop + setHealth (B41).
    ActionResult heal(JavaBridge& bridge, char* note, size_t noteCap);
    // Endurance -> maximum.
    ActionResult rest(JavaBridge& bridge, char* note, size_t noteCap);
    // Hunger, thirst, fatigue -> minimum.
    ActionResult feed(JavaBridge& bridge, char* note, size_t noteCap);

private:
    jobject stats(JNIEnv* env, jobject player);
    void applyStat(JNIEnv* env, jobject statsObj, int statIndex, bool toMax, int& applied);
    bool readStat(JNIEnv* env, jobject statsObj, int statIndex, StatValue& out);

    // Resolved lazily on the actual player/stats classes (inherited methods resolve fine).
    jmethodID getBodyDamage_ = nullptr, restoreHealth_ = nullptr, setOverall_ = nullptr, getOverall_ = nullptr;
    jmethodID getBodyParts_ = nullptr, partRestore_ = nullptr, partSetHealth_ = nullptr;
    jmethodID getBodyPartInt_ = nullptr, infected_ = nullptr;
    jmethodID setHealth_ = nullptr, getHealth_ = nullptr, getStats_ = nullptr, getNutrition_ = nullptr;
    jmethodID statGet_ = nullptr, statSet_ = nullptr;          // B42: Stats.get/set(CharacterStat[, float])
    jmethodID statMin_ = nullptr, statMax_ = nullptr;          // CharacterStat.getMinimumValue/getMaximumValue
    jclass statCls_ = nullptr;                                  // zombie.characters.CharacterStat
    jobject statObjects_[9] = {};                               // ENDURANCE..PAIN (global refs)
    jmethodID b41Get_[9] = {}, b41Set_[9] = {};                 // Build 41 getters/setters
};
