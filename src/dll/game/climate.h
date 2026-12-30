// SAFE tab: "night vision" - the local client renders the world as in daylight.
//
// Build 42.23 keeps every climate value as a layered ClimateManager.ClimateFloat:
//     internal (the simulation) < admin < modded < override  ->  getFinalValue()
// and the lighting is drawn from the FINAL value. ClimateManager.setDayLightStrength()
// only feeds the internal layer, which the simulation recomputes every tick - so
// writing it from the swap hook (after the frame is already rendered) changed nothing
// visible. What sticks is a layer of its own:
//     ClimateFloat f = ClimateManager.getInstance().getClimateFloat(ClimateManager.FLOAT_DAYLIGHT_STRENGTH);
//     f.setOverride(1.0f, 0.0f); f.setEnableOverride(true);
// and the same for FLOAT_NIGHT_STRENGTH -> 0. The layers are tried in order (override,
// modded, admin) and each one is VERIFIED through getFinalValue(), so an unknown
// semantics of setOverride on some build simply falls through to the next layer.
//
// Fallbacks for other builds: the game's own ALWAYS_DAY cheat (setAlwaysDayCheat, needs
// the cheat capability like every cheat), then the legacy per-frame setDayLightStrength.
//
// This changes rendering on the local client only; it does not touch the character.
#pragma once
#include <jni.h>

#include "game/javabridge.h"

enum class ClimateResult { Ok, NoPlayer, Unavailable, Failed };

class FullBright {
public:
    // Switches "always daylight" on or off. The note says which path was used.
    ClimateResult setEnabled(JavaBridge& bridge, bool on, char* note, size_t noteCap);
    bool enabled() const { return on_; }
    // True when the legacy per-frame re-application is needed (old builds only).
    bool needsPerFrame() const { return path_ == Path::LegacySetter; }
    // Re-applies the daylight value (legacy builds); harmless otherwise.
    void maintain(JavaBridge& bridge);
    // The path chosen by the last successful setEnabled() (for the log).
    const char* pathNote() const;

private:
    enum class Path { None, Override, Modded, Admin, AlwaysDayCheat, LegacySetter };

    bool probe(JNIEnv* env);
    // Writes (daylight -> 1, night -> 0) into one layer: the values first, then the
    // layer's enable flag. `inter` is the second argument of setOverride.
    bool writeLayer(JNIEnv* env, jobject climate, int layer, bool on, float inter);
    // True when the final daylight value is ~1.0.
    bool verify(JNIEnv* env, jobject climate);

    bool probed_ = false;
    bool on_ = false;
    Path path_ = Path::None;

    jclass climateCls_ = nullptr;        // zombie.iso.weather.ClimateManager
    jclass climateFloatCls_ = nullptr;   // ClimateManager$ClimateFloat
    jmethodID getInstance_ = nullptr, getClimateFloat_ = nullptr;
    jfieldID floatDaylight_ = nullptr, floatNight_ = nullptr;  // FLOAT_DAYLIGHT_STRENGTH / FLOAT_NIGHT_STRENGTH
    jmethodID setOverride_ = nullptr, setEnableOverride_ = nullptr;
    jmethodID setModdedValue_ = nullptr, setEnableModded_ = nullptr;
    jmethodID setAdminValue_ = nullptr, setEnableAdmin_ = nullptr;
    jmethodID getFinalValue_ = nullptr;
    jmethodID setDayLight_ = nullptr, getDayLight_ = nullptr;  // legacy
    jmethodID setAlwaysDay_ = nullptr, isAlwaysDay_ = nullptr; // IsoGameCharacter.setAlwaysDayCheat
};
