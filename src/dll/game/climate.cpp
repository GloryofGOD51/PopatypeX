#include "game/climate.h"

#include <cmath>
#include <cstdio>

#include "core/jniutil.h"
#include "core/log.h"

using namespace jniutil;

namespace {
constexpr int kLayerOverride = 0, kLayerModded = 1, kLayerAdmin = 2;
constexpr const char* kLayerNames[3] = {"override", "modded", "admin"};
}  // namespace

const char* FullBright::pathNote() const {
    switch (path_) {
        case Path::Override: return "ClimateFloat override";
        case Path::Modded: return "ClimateFloat modded";
        case Path::Admin: return "ClimateFloat admin";
        case Path::AlwaysDayCheat: return "setAlwaysDayCheat";
        case Path::LegacySetter: return "setDayLightStrength (per frame)";
        default: return "none";
    }
}

bool FullBright::probe(JNIEnv* env) {
    if (probed_) return true;
    probed_ = true;
    if (!findClassOrNull(env, "zombie/iso/weather/ClimateManager", climateCls_)) return false;
    getInstance_ = staticMethodOrNull(env, climateCls_, "getInstance", "()Lzombie/iso/weather/ClimateManager;");
    setDayLight_ = methodOrNull(env, climateCls_, "setDayLightStrength", "(F)V");
    getDayLight_ = methodOrNull(env, climateCls_, "getDayLightStrength", "()F");
    getClimateFloat_ = methodOrNull(env, climateCls_, "getClimateFloat", "(I)Lzombie/iso/weather/ClimateManager$ClimateFloat;");
    if (getClimateFloat_ != nullptr) {
        floatDaylight_ = staticFieldOrNull(env, climateCls_, "FLOAT_DAYLIGHT_STRENGTH", "I");
        floatNight_ = staticFieldOrNull(env, climateCls_, "FLOAT_NIGHT_STRENGTH", "I");
    }
    if (findClassOrNull(env, "zombie/iso/weather/ClimateManager$ClimateFloat", climateFloatCls_)) {
        setOverride_ = methodOrNull(env, climateFloatCls_, "setOverride", "(FF)V");
        setEnableOverride_ = methodOrNull(env, climateFloatCls_, "setEnableOverride", "(Z)V");
        setModdedValue_ = methodOrNull(env, climateFloatCls_, "setModdedValue", "(F)V");
        setEnableModded_ = methodOrNull(env, climateFloatCls_, "setEnableModded", "(Z)V");
        setAdminValue_ = methodOrNull(env, climateFloatCls_, "setAdminValue", "(F)V");
        setEnableAdmin_ = methodOrNull(env, climateFloatCls_, "setEnableAdmin", "(Z)V");
        getFinalValue_ = methodOrNull(env, climateFloatCls_, "getFinalValue", "()F");
    }
    pzlog::printf("climate: ClimateManager=%d getClimateFloat=%d daylightId=%d ClimateFloat=%d setOverride=%d "
                  "setModdedValue=%d setAdminValue=%d getFinalValue=%d setDayLightStrength=%d",
                  climateCls_ != nullptr, getClimateFloat_ != nullptr, floatDaylight_ != nullptr, climateFloatCls_ != nullptr,
                  setOverride_ != nullptr, setModdedValue_ != nullptr, setAdminValue_ != nullptr, getFinalValue_ != nullptr,
                  setDayLight_ != nullptr);
    return climateCls_ != nullptr && getInstance_ != nullptr;
}

bool FullBright::verify(JNIEnv* env, jobject climate) {
    if (getFinalValue_ == nullptr || floatDaylight_ == nullptr || climate == nullptr || getClimateFloat_ == nullptr) return false;
    const jint id = env->GetStaticIntField(climateCls_, floatDaylight_);
    if (clearException(env)) return false;
    if (jobject f = callObjectA(env, climate, getClimateFloat_, id); f != nullptr) {
        const jfloat v = env->CallFloatMethod(f, getFinalValue_);
        if (clearException(env)) return false;
        return std::fabs(v - 1.0f) < 0.05f;
    }
    return false;
}

bool FullBright::writeLayer(JNIEnv* env, jobject climate, int layer, bool on, float inter) {
    if (climate == nullptr) return false;
    const jmethodID enable = layer == kLayerOverride ? setEnableOverride_ : (layer == kLayerModded ? setEnableModded_ : setEnableAdmin_);
    if (enable == nullptr) return false;
    const jint ids[2] = {floatDaylight_ != nullptr ? env->GetStaticIntField(climateCls_, floatDaylight_) : -1,
                         floatNight_ != nullptr ? env->GetStaticIntField(climateCls_, floatNight_) : -1};
    clearException(env);
    const float targets[2] = {1.0f, 0.0f};  // daylight -> full, night strength -> none
    for (int i = 0; i < 2; ++i) {
        if (ids[i] < 0) continue;
        jobject f = env->CallObjectMethod(climate, getClimateFloat_, ids[i]);
        if (clearException(env) || f == nullptr) continue;
        switch (layer) {
            case kLayerOverride:
                env->CallVoidMethod(f, setOverride_, targets[i], inter);
                break;
            case kLayerModded:
                env->CallVoidMethod(f, setModdedValue_, targets[i]);
                break;
            default:
                env->CallVoidMethod(f, setAdminValue_, targets[i]);
                break;
        }
        clearException(env);
    }
    for (int i = 0; i < 2; ++i) {
        if (ids[i] < 0) continue;
        jobject f = env->CallObjectMethod(climate, getClimateFloat_, ids[i]);
        if (clearException(env) || f == nullptr) continue;
        env->CallVoidMethod(f, enable, on ? JNI_TRUE : JNI_FALSE);
        clearException(env);
    }
    return true;
}

ClimateResult FullBright::setEnabled(JavaBridge& bridge, bool on, char* note, size_t noteCap) {
    if (note != nullptr && noteCap > 0) note[0] = '\0';
    JNIEnv* env = bridge.env();
    if (env == nullptr) {
        snprintf(note, noteCap, "%s", u8"нет JNI");
        return ClimateResult::Unavailable;
    }
    if (env->PushLocalFrame(32) != JNI_OK) {
        clearException(env);
        return ClimateResult::Unavailable;
    }
    probe(env);
    ClimateResult result = ClimateResult::Unavailable;
    jobject climate = staticObject(env, climateCls_, getInstance_);

    if (!on) {
        // Off: undo exactly the path that was used.
        if (path_ == Path::Override || path_ == Path::Modded || path_ == Path::Admin) {
            const int layer = path_ == Path::Override ? kLayerOverride : (path_ == Path::Modded ? kLayerModded : kLayerAdmin);
            writeLayer(env, climate, layer, false, 0.0f);
        } else if (path_ == Path::AlwaysDayCheat) {
            if (jobject p = bridge.localPlayer(env); p != nullptr) {
                const jclass cls = env->GetObjectClass(p);
                if (setAlwaysDay_ == nullptr) setAlwaysDay_ = methodOrNull(env, cls, "setAlwaysDayCheat", "(Z)V");
                env->CallVoidMethod(p, setAlwaysDay_, JNI_FALSE);
                clearException(env);
            }
        }
        // LegacySetter: the game's simulation takes over as soon as we stop re-applying.
        on_ = false;
        path_ = Path::None;
        snprintf(note, noteCap, "%s", u8"Освещение: обычное");
        pzlog::printf("climate: full bright off");
        env->PopLocalFrame(nullptr);
        return ClimateResult::Ok;
    }

    // On: 1. the layered climate values, verified through getFinalValue()
    if (getClimateFloat_ != nullptr && climate != nullptr) {
        // setOverride(target, inter): the meaning of `inter` is not documented, so the
        // override layer is tried with both 0 and 1 before moving on to the other layers.
        struct Try {
            int layer;
            float inter;
        };
        static const Try kTryOrder[4] = {{kLayerOverride, 0.0f}, {kLayerOverride, 1.0f}, {kLayerModded, 0.0f}, {kLayerAdmin, 0.0f}};
        for (int attempt = 0; attempt < 4 && path_ == Path::None; ++attempt) {
            const Try& t = kTryOrder[attempt];
            writeLayer(env, climate, t.layer, true, t.inter);
            if (verify(env, climate)) {
                path_ = t.layer == kLayerOverride ? Path::Override : (t.layer == kLayerModded ? Path::Modded : Path::Admin);
                break;
            }
            writeLayer(env, climate, t.layer, false, 0.0f);  // did not take: undo before the next try
        }
    }
    if (path_ != Path::None) {
        on_ = true;
        snprintf(note, noteCap, u8"Освещение: полный свет (%s)", kLayerNames[path_ == Path::Override ? 0 : (path_ == Path::Modded ? 1 : 2)]);
        pzlog::printf("climate: full bright on via %s", pathNote());
        result = ClimateResult::Ok;
    } else if (jobject p = bridge.localPlayer(env); p != nullptr) {
        // 2. the game's own ALWAYS_DAY cheat (a real cheat: needs the capability)
        const jclass cls = env->GetObjectClass(p);
        if (setAlwaysDay_ == nullptr) setAlwaysDay_ = methodOrNull(env, cls, "setAlwaysDayCheat", "(Z)V");
        if (isAlwaysDay_ == nullptr) isAlwaysDay_ = methodOrNull(env, cls, "isAlwaysDayCheat", "()Z");
        if (setAlwaysDay_ != nullptr) {
            env->CallVoidMethod(p, setAlwaysDay_, JNI_TRUE);
            const bool threw = clearException(env);
            bool kept = true;
            if (isAlwaysDay_ != nullptr) {
                const jboolean v = env->CallBooleanMethod(p, isAlwaysDay_);
                kept = !clearException(env) && v != JNI_FALSE;
            }
            if (!threw && kept) {
                on_ = true;
                path_ = Path::AlwaysDayCheat;
                snprintf(note, noteCap, "%s", u8"Освещение: полный свет (чит AlwaysDay)");
                pzlog::printf("climate: full bright on via setAlwaysDayCheat");
                result = ClimateResult::Ok;
            } else {
                pzlog::printf("climate: setAlwaysDayCheat not accepted by the game (no cheat capability)");
            }
        }
    } else {
        snprintf(note, noteCap, "%s", u8"Персонаж не найден");
        result = ClimateResult::NoPlayer;
    }

    // 3. legacy builds: write the plain value; maintain() repeats it every frame
    if (path_ == Path::None && result != ClimateResult::NoPlayer) {
        if (setDayLight_ != nullptr && climate != nullptr) {
            env->CallVoidMethod(climate, setDayLight_, 1.0f);
            if (!clearException(env)) {
                on_ = true;
                path_ = Path::LegacySetter;
                snprintf(note, noteCap, "%s", u8"Освещение: 1.0 (устаревший API, каждый кадр)");
                pzlog::printf("climate: full bright via legacy setDayLightStrength, re-applied every frame");
                result = ClimateResult::Ok;
            }
        } else {
            snprintf(note, noteCap, "%s", u8"ClimateManager недоступен в этой сборке");
            pzlog::printf("climate: no lighting API found");
        }
    }
    env->PopLocalFrame(nullptr);
    return result;
}

void FullBright::maintain(JavaBridge& bridge) {
    if (path_ != Path::LegacySetter || !on_) return;
    JNIEnv* env = bridge.env();
    if (env == nullptr) return;
    if (jobject climate = staticObject(env, climateCls_, getInstance_); climate != nullptr) {
        env->CallVoidMethod(climate, setDayLight_, 1.0f);
        clearException(env);
    }
}
