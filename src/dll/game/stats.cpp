// Реализация характеристик персонажа (описание — в stats.h).
#include "game/stats.h"

#include <cstdio>
#include <cstring>

#include "core/jniutil.h"
#include "core/log.h"

using namespace jniutil;

namespace {

// Девять характеристик вкладки «Игрок»: для каждой — статическое поле CharacterStat в Build 42
// (ENDURANCE, HUNGER, ...). Отдельных методов getEndurance/setEndurance и т. п. в 42.23 нет
// (это API Build 41), поэтому читаются и меняются все характеристики одинаково — через
// Stats.get/set(CharacterStat, float).
struct StatDef {
    const char* b42Field;
};
const StatDef kStats[9] = {
    {"ENDURANCE"}, {"HUNGER"}, {"THIRST"},          {"PANIC"},
    {"FATIGUE"},   {"INTOXICATION"},                {"TEMPERATURE"}, {"STRESS"},
    {"PAIN"},
};

// Вызвать obj.метод(arg) и получить float. ok = false, если что-то пошло не так.
float callFloatObj(JNIEnv* env, jobject obj, jmethodID mid, jobject arg, bool& ok) {
    ok = false;
    if (obj == nullptr || mid == nullptr || arg == nullptr) return 0.0f;
    const jfloat v = env->CallFloatMethod(obj, mid, arg);
    ok = !clearException(env);
    return ok ? v : 0.0f;
}

}  // namespace

// Объект Stats игрока (player.getStats()).
jobject CharacterStatsReader::stats(JNIEnv* env, jobject playerObj) {
    if (playerObj == nullptr) return nullptr;
    if (getStats_ == nullptr) {
        const jclass cls = env->GetObjectClass(playerObj);
        getStats_ = methodOrNull(env, cls, "getStats", "()Lzombie/characters/Stats;");
        if (getStats_ == nullptr) return nullptr;
    }
    return callObject(env, playerObj, getStats_);
}

// Прочитать одну характеристику через CharacterStat (Build 42): Stats.get(CharacterStat).
// Методы и объекты характеристик находятся один раз и кэшируются. false — такой
// характеристики нет в этой сборке (или вызов не удался).
bool CharacterStatsReader::readStat(JNIEnv* env, jobject statsObj, int index, StatValue& out) {
    out = StatValue();
    if (statsObj == nullptr || index < 0 || index >= 9) return false;
    const jclass statsCls = env->GetObjectClass(statsObj);  // класс объекта Stats: на нём ищутся get/set

    // --- Stats.get(CharacterStat) ---------------------------------------------------------------
    if (statCls_ == nullptr) findClassOrNull(env, "zombie/characters/CharacterStat", statCls_);
    if (statCls_ != nullptr && statGet_ == nullptr) {
        statGet_ = methodOrNull(env, statsCls, "get", "(Lzombie/characters/CharacterStat;)F");
        statSet_ = methodOrNull(env, statsCls, "set", "(Lzombie/characters/CharacterStat;F)Z");
        statMin_ = methodOrNull(env, statCls_, "getMinimumValue", "()F");
        statMax_ = methodOrNull(env, statCls_, "getMaximumValue", "()F");
    }
    if (statGet_ != nullptr) {
        // Сам объект характеристики — статическое поле CharacterStat; держим глобальной ссылкой.
        if (statObjects_[index] == nullptr) {
            const jfieldID f = staticFieldOrNull(env, statCls_, kStats[index].b42Field, "Lzombie/characters/CharacterStat;");
            if (jobject o = staticFieldObject(env, statCls_, f); o != nullptr) statObjects_[index] = env->NewGlobalRef(o);
        }
        jobject stat = statObjects_[index];
        if (stat == nullptr) return false;  // такой характеристики нет в этой сборке
        bool ok = false;
        out.value = callFloatObj(env, statsObj, statGet_, stat, ok);
        if (!ok) return false;
        out.min = callFloat(env, stat, statMin_, 0.0f);
        out.max = callFloat(env, stat, statMax_, 0.0f);
        if (out.max <= out.min) out.max = out.min + 1.0f;  // защита от деления на ноль при показе процентов
        out.valid = true;
        return true;
    }
    return false;  // Stats.get(CharacterStat) в этой сборке нет (путь Build 41 убран в 4.4)
}

// Выставить характеристику номер index в максимум (toMax = true) или в минимум.
// applied увеличивается, если получилось.
void CharacterStatsReader::applyStat(JNIEnv* env, jobject statsObj, int index, bool toMax, int& applied) {
    if (statsObj == nullptr || index < 0 || index >= 9) return;
    StatValue v;
    // readStat заодно находит методы и объект характеристики, затем Stats.set(CharacterStat, float).
    if (readStat(env, statsObj, index, v) && statSet_ != nullptr) {
        const float target = toMax ? v.max : v.min;
        env->CallBooleanMethod(statsObj, statSet_, statObjects_[index], target);
        if (clearException(env)) return;
        ++applied;
    }
}

// ---------------------------------------------------------------------------------------------
// Лечение / отдых / еда
// ---------------------------------------------------------------------------------------------

// «Вылечить персонажа»: все части тела, раны и общее здоровье.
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
        // Объект повреждений тела: zombie.characters.BodyDamage.BodyDamage.
        if (getBodyDamage_ == nullptr)
            getBodyDamage_ = methodOrNull(env, pCls, "getBodyDamage", "()Lzombie/characters/BodyDamage/BodyDamage;");
        jobject bd = callObject(env, p, getBodyDamage_);
        bool restored = false;  // сработал ли один общий метод RestoreToFullHealth
        if (bd != nullptr) {
            const jclass bdCls = env->GetObjectClass(bd);
            // Один вызов делает всё: части тела, раны, здоровье. (Перебор частей тела по одной —
            // путь Build 41 — убран в 4.4: в 42.23 RestoreToFullHealth есть.)
            if (restoreHealth_ == nullptr) restoreHealth_ = methodOrNull(env, bdCls, "RestoreToFullHealth", "()V");
            if (restoreHealth_ != nullptr) restored = callVoid(env, bd, restoreHealth_);
            // Общее здоровье тела -> 100.
            if (setOverall_ == nullptr) setOverall_ = methodOrNull(env, bdCls, "setOverallBodyHealth", "(F)V");
            if (setOverall_ != nullptr) {
                env->CallVoidMethod(bd, setOverall_, 100.0f);
                clearException(env);
            }
        }
        // Здоровье персонажа -> 1.0 (полное).
        if (setHealth_ == nullptr) setHealth_ = methodOrNull(env, pCls, "setHealth", "(F)V");
        if (setHealth_ != nullptr) {
            env->CallVoidMethod(p, setHealth_, 1.0f);
            clearException(env);
        }
        if (restored) {
            snprintf(note, noteCap, "%s", u8"Вылечен (RestoreToFullHealth)");
            result = ActionResult::Ok;
        } else {
            snprintf(note, noteCap, "%s", u8"лечение недоступно в этой сборке");
        }
        pzlog::printf("menu: heal: restored=%d setHealth=%d", (int)restored, setHealth_ != nullptr);
    }
    env->PopLocalFrame(nullptr);
    return result;
}

// «Отдохнуть»: выносливость -> максимум (характеристика номер 0 = ENDURANCE).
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

// «Утолить голод и жажду»: голод, жажда и усталость -> минимум.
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
        applyStat(env, s, 1, false, applied);  // голод -> минимум
        applyStat(env, s, 2, false, applied);  // жажда -> минимум
        applyStat(env, s, 4, false, applied);  // усталость -> минимум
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
// Вкладка «Игрок»
// ---------------------------------------------------------------------------------------------

// Прочитать все характеристики для вкладки «Игрок».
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
        // Куда записывать девять характеристик (порядок как в kStats).
        StatValue* const targets[9] = {&out.endurance, &out.hunger, &out.thirst, &out.panic,     &out.fatigue,
                                       &out.intoxication, &out.temperature, &out.stress, &out.pain};
        jobject s = stats(env, p);
        for (int i = 0; i < 9; ++i)
            if (readStat(env, s, i, *targets[i])) out.valid = true;

        // Здоровье: общее здоровье тела (0..100); если его нет — getHealth()*100.
        if (getBodyDamage_ == nullptr)
            getBodyDamage_ = methodOrNull(env, pCls, "getBodyDamage", "()Lzombie/characters/BodyDamage/BodyDamage;");
        jobject bd = callObject(env, p, getBodyDamage_);
        if (bd != nullptr) {
            const jclass bdCls = env->GetObjectClass(bd);
            if (getOverall_ == nullptr) getOverall_ = methodOrNull(env, bdCls, "getOverallBodyHealth", "()F");
            if (getOverall_ != nullptr) {
                const jfloat h = env->CallFloatMethod(bd, getOverall_);
                if (!clearException(env)) out.health = h;
            }
            // Инфицирован ли персонаж.
            if (infected_ == nullptr) {
                infected_ = methodOrNull(env, bdCls, "IsInfected", "()Z");
                if (infected_ == nullptr) infected_ = methodOrNull(env, bdCls, "isInfected", "()Z");
            }
            if (infected_ != nullptr && !env->ExceptionCheck()) {
                const jboolean v = env->CallBooleanMethod(bd, infected_);
                if (!clearException(env)) out.infected = v != JNI_FALSE ? 1 : 0;
            }
        }
        if (out.health < 0.0f) {  // общее здоровье не прочиталось — берём getHealth()
            if (getHealth_ == nullptr) getHealth_ = methodOrNull(env, pCls, "getHealth", "()F");
            if (getHealth_ != nullptr) {
                const jfloat h = env->CallFloatMethod(p, getHealth_);
                if (!clearException(env)) out.health = h * 100.0f;
            }
        }

        // Вес и калории: zombie.characters.BodyDamage.Nutrition (так в Build 42.23; в Build 41
        // класс лежал в zombie.characters.Nutrition — этот запасной путь убран в 4.4).
        if (getNutrition_ == nullptr)
            getNutrition_ = methodOrNull(env, pCls, "getNutrition", "()Lzombie/characters/BodyDamage/Nutrition;");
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
