// SAFE tab: "night vision" - the local client renders the world as in daylight.
//
// Build 42.23 keeps every climate value as a layered ClimateManager.ClimateFloat:
//     internal (the simulation) < admin < modded < override  ->  getFinalValue()
// What sticks is a layer of its own:
//     ClimateFloat f = ClimateManager.getInstance().getClimateFloat(ClimateManager.FLOAT_DAYLIGHT_STRENGTH);
//     f.setOverride(1.0f, 0.0f); f.setEnableOverride(true);
// and the same for FLOAT_NIGHT_STRENGTH -> 0. The layers are tried in order (override,
// modded, admin) and each one is VERIFIED through getFinalValue(), so an unknown
// semantics of setOverride on some build simply falls through to the next layer.
//
// Since 4.3 a layer that verifies is not trusted blindly anymore: the plain getter
// ClimateManager.getDayLightStrength() - the value the RENDERER most plausibly reads -
// is checked as well. When it stays dark (the getter computes from the internal layer
// on that build, or something resets the layers), the per-frame re-application kicks
// in: maintain() re-writes EVERY knob (the legacy setters, setNightStrength and the
// float's setFinalValue) once per frame, so whichever of them the renderer reads, all
// of them say "full daylight".
//
// Fallbacks: the game's own ALWAYS_DAY cheat (setAlwaysDayCheat, needs the cheat
// capability like every cheat), then the legacy per-frame setDayLightStrength.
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
    // True when maintain() must run every frame (the renderer does not see the layers,
    // or the build only has the legacy setter).
    bool needsPerFrame() const { return on_ && perFrame_; }
    // Re-applies the daylight value once per frame (see the class comment); harmless
    // otherwise.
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
    // True when the RENDERER-visible getter (getDayLightStrength) reports ~1.0.
    bool rendererBright(JNIEnv* env, jobject climate);

    bool probed_ = false;
    bool on_ = false;
    bool perFrame_ = false;  // maintain() runs every frame while this is set
    Path path_ = Path::None;

    jclass climateCls_ = nullptr;        // zombie.iso.weather.ClimateManager
    jclass climateFloatCls_ = nullptr;   // ClimateManager$ClimateFloat
    jmethodID getInstance_ = nullptr, getClimateFloat_ = nullptr;
    jfieldID floatDaylight_ = nullptr, floatNight_ = nullptr;  // FLOAT_DAYLIGHT_STRENGTH / FLOAT_NIGHT_STRENGTH
    jmethodID setOverride_ = nullptr, setEnableOverride_ = nullptr;
    jmethodID setModdedValue_ = nullptr, setEnableModded_ = nullptr;
    jmethodID setAdminValue_ = nullptr, setEnableAdmin_ = nullptr;
    jmethodID getFinalValue_ = nullptr;
    jmethodID setFinalValue_ = nullptr;                    // ClimateFloat.setFinalValue (the hammer)
    jmethodID setDayLight_ = nullptr, getDayLight_ = nullptr;  // legacy
    jmethodID setNight_ = nullptr;                        // ClimateManager.setNightStrength
    jmethodID setAlwaysDay_ = nullptr, isAlwaysDay_ = nullptr; // IsoGameCharacter.setAlwaysDayCheat
};
