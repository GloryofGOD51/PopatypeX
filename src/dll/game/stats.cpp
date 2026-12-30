#include "game/stats.h"

#include <cstdio>
#include <cstring>

#include "core/jniutil.h"
#include "core/log.h"

using namespace jniutil;

namespace {

// The nine stats of the "Игрок" tab: Build 42 CharacterStat field, Build 41 accessor.
struct StatDef {
    const char* b42Field;
    const char* b41Getter;
    const char* b41Setter;
};
const StatDef kStats[9] = {
    {"ENDURANCE", "getEndurance", "setEndurance"}, {"HUNGER", "getHunger", "setHunger"},
    {"THIRST", "getThirst", "setThirst"},          {"PANIC", "getPanic", "setPanic"},
    {"FATIGUE", "getFatigue", "setFatigue"},       {"INTOXICATION", "getDrunkenness", "setDrunkenness"},
    {"TEMPERATURE", nullptr, nullptr},             {"STRESS", "getStress", "setStress"},
    {"PAIN", "getPain", "setPain"},
};

float callFloatObj(JNIEnv* env, jobject obj, jmethodID mid, jobject arg, bool& ok) {
    ok = false;
    if (obj == nullptr || mid == nullptr || arg == nullptr) return 0.0f;
    const jfloat v = env->CallFloatMethod(obj, mid, arg);
    ok = !clearException(env);
    return ok ? v : 0.0f;
}

}  // namespace

jobject CharacterStatsReader::stats(JNIEnv* env, jobject playerObj) {
    if (playerObj == nullptr) return nullptr;
    if (getStats_ == nullptr) {
        const jclass cls = env->GetObjectClass(playerObj);
        getStats_ = methodOrNull(env, cls, "getStats", "()Lzombie/characters/Stats;");
        if (getStats_ == nullptr) return nullptr;
    }
    return callObject(env, playerObj, getStats_);
}

// Resolves the CharacterStat accessors once (Build 42), the Build 41 accessors as fallback.
bool CharacterStatsReader::readStat(JNIEnv* env, jobject statsObj, int index, StatValue& out) {
    out = StatValue();
    if (statsObj == nullptr || index < 0 || index >= 9) return false;
    const jclass statsCls = env->GetObjectClass(statsObj);

    // --- Build 42: Stats.get(CharacterStat) ---------------------------------------------------
    if (statCls_ == nullptr) findClassOrNull(env, "zombie/characters/CharacterStat", statCls_);
    if (statCls_ != nullptr && statGet_ == nullptr) {
        statGet_ = methodOrNull(env, statsCls, "get", "(Lzombie/characters/CharacterStat;)F");
        statSet_ = methodOrNull(env, statsCls, "set", "(Lzombie/characters/CharacterStat;F)Z");
        statMin_ = methodOrNull(env, statCls_, "getMinimumValue", "()F");
        statMax_ = methodOrNull(env, statCls_, "getMaximumValue", "()F");
    }
    if (statGet_ != nullptr) {
        if (statObjects_[index] == nullptr) {
            const jfieldID f = staticFieldOrNull(env, statCls_, kStats[index].b42Field, "Lzombie/characters/CharacterStat;");
            if (jobject o = staticFieldObject(env, statCls_, f); o != nullptr) statObjects_[index] = env->NewGlobalRef(o);
        }
        jobject stat = statObjects_[index];
        if (stat == nullptr) return false;  // this stat does not exist in this build
        bool ok = false;
        out.value = callFloatObj(env, statsObj, statGet_, stat, ok);
        if (!ok) return false;
        out.min = callFloat(env, stat, statMin_, 0.0f);
        out.max = callFloat(env, stat, statMax_, 0.0f);
        if (out.max <= out.min) out.max = out.min + 1.0f;
        out.valid = true;
        return true;
    }

    // --- Build 41: getEndurance(), getHunger(), ... -------------------------------------------
    if (kStats[index].b41Getter == nullptr) return false;
    if (b41Get_[index] == nullptr) b41Get_[index] = methodOrNull(env, statsCls, kStats[index].b41Getter, "()F");
    if (b41Get_[index] == nullptr) return false;
    const jfloat v = env->CallFloatMethod(statsObj, b41Get_[index]);
    if (clearException(env)) return false;
    out.value = v;
    out.min = 0.0f;
    out.max = 1.0f;
    out.valid = true;
    return true;
}

void CharacterStatsReader::applyStat(JNIEnv* env, jobject statsObj, int index, bool toMax, int& applied) {
    if (statsObj == nullptr || index < 0 || index >= 9) return;
    const jclass statsCls = env->GetObjectClass(statsObj);
    StatValue v;
    // Build 42 first: readStat resolves the accessors and the stat object.
    if (readStat(env, statsObj, index, v) && statSet_ != nullptr) {
        const float target = toMax ? v.max : v.min;
        env->CallBooleanMethod(statsObj, statSet_, statObjects_[index], target);
        if (clearException(env)) return;
        ++applied;
        return;
    }
    if (kStats[index].b41Setter != nullptr) {
        if (b41Set_[index] == nullptr) b41Set_[index] = methodOrNull(env, statsCls, kStats[index].b41Setter, "(F)V");
        if (b41Set_[index] != nullptr) {
            env->CallVoidMethod(statsObj, b41Set_[index], toMax ? 1.0f : 0.0f);
            if (!clearException(env)) ++applied;
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Heal / rest / feed
// ---------------------------------------------------------------------------------------------

ActionResult CharacterStatsReader::heal(JavaBridge& bridge, char* note, size_t noteCap) {
    JNIEnv* env = bridge.env();
    if (env == nullptr) {
        snprintf(note, noteCap, "%s", u8"нет JNI");
        return ActionResult::Failed;
    }
    if (env->PushLocalFrame(64) != JNI_OK) {
        clearException(env);
        return ActionResult::Failed;
    }
    ActionResult result = ActionResult::Failed;
    jobject p = bridge.localPlayer(env);
    if (p == nullptr) {
        snprintf(note, noteCap, "%s", u8"Персонаж не найден");
        result = ActionResult::NoPlayer;
    } else {
        const jclass pCls = env->GetObjectClass(p);
        // Build 42: zombie.characters.BodyDamage; Build 41: zombie.characters.bodyDamage
        if (getBodyDamage_ == nullptr) {
            getBodyDamage_ = methodOrNull(env, pCls, "getBodyDamage", "()Lzombie/characters/BodyDamage/BodyDamage;");
            if (getBodyDamage_ == nullptr)
                getBodyDamage_ = methodOrNull(env, pCls, "getBodyDamage", "()Lzombie/characters/bodyDamage/BodyDamage;");
        }
        jobject bd = callObject(env, p, getBodyDamage_);
        bool restored = false;
        int parts = 0;
        if (bd != nullptr) {
            const jclass bdCls = env->GetObjectClass(bd);
            // Build 42: one call does everything (body parts, wounds, health).
            if (restoreHealth_ == nullptr) restoreHealth_ = methodOrNull(env, bdCls, "RestoreToFullHealth", "()V");
            if (restoreHealth_ != nullptr) restored = callVoid(env, bd, restoreHealth_);
            if (!restored) {
                // Build 42 without RestoreToFullHealth / Build 41: loop over the body parts.
                if (getBodyParts_ == nullptr) getBodyParts_ = methodOrNull(env, bdCls, "getBodyParts", "()Ljava/util/ArrayList;");
                if (getBodyPartInt_ == nullptr) {
                    getBodyPartInt_ = methodOrNull(env, bdCls, "getBodyPart", "(I)Lzombie/characters/BodyDamage/BodyPart;");
                    if (getBodyPartInt_ == nullptr)
                        getBodyPartInt_ = methodOrNull(env, bdCls, "getBodyPart", "(I)Lzombie/characters/bodyDamage/BodyPart;");
                }
                jobject partsList = callObject(env, bd, getBodyParts_);
                const jclass listCls = (partsList != nullptr) ? env->GetObjectClass(partsList) : nullptr;
                const jmethodID sizeMid = methodOrNull(env, listCls, "size", "()I");
                const jmethodID getMid = methodOrNull(env, listCls, "get", "(I)Ljava/lang/Object;");
                const int n = listSize(env, partsList, sizeMid);
                for (int i = 0; i < 64; ++i) {
                    jobject bp = nullptr;
                    if (partsList != nullptr && getMid != nullptr && i < n) {
                        bp = listGet(env, partsList, getMid, i);
                    } else if (partsList == nullptr && getBodyPartInt_ != nullptr) {
                        bp = env->CallObjectMethod(bd, getBodyPartInt_, static_cast<jint>(i));
                        if (clearException(env)) break;  // past the last part
                    }
                    if (bp == nullptr) break;
                    const jclass bpCls = env->GetObjectClass(bp);
                    if (partRestore_ == nullptr) partRestore_ = methodOrNull(env, bpCls, "RestoreToFullHealth", "()V");
                    if (partSetHealth_ == nullptr) partSetHealth_ = methodOrNull(env, bpCls, "SetHealth", "(F)V");
                    callVoid(env, bp, partRestore_);
                    if (partSetHealth_ != nullptr) {
                        env->CallVoidMethod(bp, partSetHealth_, 100.0f);
                        clearException(env);
                    }
                    ++parts;
                }
            }
            if (setOverall_ == nullptr) setOverall_ = methodOrNull(env, bdCls, "setOverallBodyHealth", "(F)V");
            if (setOverall_ != nullptr) {
                env->CallVoidMethod(bd, setOverall_, 100.0f);
                clearException(env);
            }
        }
        if (setHealth_ == nullptr) setHealth_ = methodOrNull(env, pCls, "setHealth", "(F)V");
        if (setHealth_ != nullptr) {
            env->CallVoidMethod(p, setHealth_, 1.0f);
            clearException(env);
        }
        if (restored || parts > 0) {
            snprintf(note, noteCap, "%s", restored ? u8"Вылечен (RestoreToFullHealth)" : u8"Вылечен: все части тела");
            result = ActionResult::Ok;
        } else {
            snprintf(note, noteCap, "%s", u8"лечение недоступно в этой сборке");
        }
        pzlog::printf("menu: heal: restored=%d parts=%d setHealth=%d", (int)restored, parts, setHealth_ != nullptr);
    }
    env->PopLocalFrame(nullptr);
    return result;
}

ActionResult CharacterStatsReader::rest(JavaBridge& bridge, char* note, size_t noteCap) {
    JNIEnv* env = bridge.env();
    if (env == nullptr) {
        snprintf(note, noteCap, "%s", u8"нет JNI");
        return ActionResult::Failed;
    }
    if (env->PushLocalFrame(16) != JNI_OK) {
        clearException(env);
        return ActionResult::Failed;
    }
    ActionResult result = ActionResult::Failed;
    if (jobject p = bridge.localPlayer(env); p == nullptr) {
        snprintf(note, noteCap, "%s", u8"Персонаж не найден");
        result = ActionResult::NoPlayer;
    } else {
        jobject s = stats(env, p);
        int applied = 0;
        applyStat(env, s, 0, true, applied);
        if (applied > 0) {
            snprintf(note, noteCap, "%s", u8"Выносливость восстановлена");
            result = ActionResult::Ok;
        } else {
            snprintf(note, noteCap, "%s", u8"выносливость недоступна в этой сборке");
        }
    }
    env->PopLocalFrame(nullptr);
    return result;
}

ActionResult CharacterStatsReader::feed(JavaBridge& bridge, char* note, size_t noteCap) {
    JNIEnv* env = bridge.env();
    if (env == nullptr) {
        snprintf(note, noteCap, "%s", u8"нет JNI");
        return ActionResult::Failed;
    }
    if (env->PushLocalFrame(16) != JNI_OK) {
        clearException(env);
        return ActionResult::Failed;
    }
    ActionResult result = ActionResult::Failed;
    if (jobject p = bridge.localPlayer(env); p == nullptr) {
        snprintf(note, noteCap, "%s", u8"Персонаж не найден");
        result = ActionResult::NoPlayer;
    } else {
        jobject s = stats(env, p);
        int applied = 0;
        applyStat(env, s, 1, false, applied);  // hunger -> min
        applyStat(env, s, 2, false, applied);  // thirst -> min
        applyStat(env, s, 4, false, applied);  // fatigue -> min
        if (applied > 0) {
            snprintf(note, noteCap, "%s", u8"Голод, жажда и усталость сброшены");
            result = ActionResult::Ok;
        } else {
            snprintf(note, noteCap, "%s", u8"статы недоступны в этой сборке");
        }
    }
    env->PopLocalFrame(nullptr);
    return result;
}

// ---------------------------------------------------------------------------------------------
// The "Игрок" tab
// ---------------------------------------------------------------------------------------------

bool CharacterStatsReader::readStats(JavaBridge& bridge, CharacterStats& out) {
    out = CharacterStats();
    JNIEnv* env = bridge.env();
    if (env == nullptr) return false;
    if (env->PushLocalFrame(32) != JNI_OK) {
        clearException(env);
        return false;
    }
    if (jobject p = bridge.localPlayer(env); p != nullptr) {
        const jclass pCls = env->GetObjectClass(p);
        StatValue* const targets[9] = {&out.endurance, &out.hunger, &out.thirst, &out.panic,     &out.fatigue,
                                       &out.intoxication, &out.temperature, &out.stress, &out.pain};
        jobject s = stats(env, p);
        for (int i = 0; i < 9; ++i)
            if (readStat(env, s, i, *targets[i])) out.valid = true;

        // Health: the overall body health (0..100), with getHealth()*100 as fallback.
        if (getBodyDamage_ == nullptr) {
            getBodyDamage_ = methodOrNull(env, pCls, "getBodyDamage", "()Lzombie/characters/BodyDamage/BodyDamage;");
            if (getBodyDamage_ == nullptr)
                getBodyDamage_ = methodOrNull(env, pCls, "getBodyDamage", "()Lzombie/characters/bodyDamage/BodyDamage;");
        }
        jobject bd = callObject(env, p, getBodyDamage_);
        if (bd != nullptr) {
            const jclass bdCls = env->GetObjectClass(bd);
            if (getOverall_ == nullptr) getOverall_ = methodOrNull(env, bdCls, "getOverallBodyHealth", "()F");
            if (getOverall_ != nullptr) {
                const jfloat h = env->CallFloatMethod(bd, getOverall_);
                if (!clearException(env)) out.health = h;
            }
            if (infected_ == nullptr) {
                infected_ = methodOrNull(env, bdCls, "IsInfected", "()Z");
                if (infected_ == nullptr) infected_ = methodOrNull(env, bdCls, "isInfected", "()Z");
            }
            if (infected_ != nullptr && !env->ExceptionCheck()) {
                const jboolean v = env->CallBooleanMethod(bd, infected_);
                if (!clearException(env)) out.infected = v != JNI_FALSE ? 1 : 0;
            }
        }
        if (out.health < 0.0f) {
            if (getHealth_ == nullptr) getHealth_ = methodOrNull(env, pCls, "getHealth", "()F");
            if (getHealth_ != nullptr) {
                const jfloat h = env->CallFloatMethod(p, getHealth_);
                if (!clearException(env)) out.health = h * 100.0f;
            }
        }

        // Weight / calories: Build 42 zombie.characters.BodyDamage.Nutrition.
        if (getNutrition_ == nullptr) {
            getNutrition_ = methodOrNull(env, pCls, "getNutrition", "()Lzombie/characters/BodyDamage/Nutrition;");
            if (getNutrition_ == nullptr)
                getNutrition_ = methodOrNull(env, pCls, "getNutrition", "()Lzombie/characters/Nutrition;");
        }
        if (jobject n = callObject(env, p, getNutrition_); n != nullptr) {
            const jclass nCls = env->GetObjectClass(n);
            const jmethodID getWeight = methodOrNull(env, nCls, "getWeight", "()F");
            const jmethodID getCalories = methodOrNull(env, nCls, "getCalories", "()F");
            if (getWeight != nullptr) {
                const jfloat w = env->CallFloatMethod(n, getWeight);
                if (!clearException(env)) out.weight = w;
            }
            if (getCalories != nullptr) {
                const jfloat c = env->CallFloatMethod(n, getCalories);
                if (!clearException(env)) out.calories = c;
            }
        }
    }
    env->PopLocalFrame(nullptr);
    return out.valid || out.health >= 0.0f;
}

float CharacterStatsReader::readHealth(JavaBridge& bridge) {
    CharacterStats s;
    return readStats(bridge, s) ? s.health : -1.0f;
}
