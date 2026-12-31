// Реализация операций с оружием (описание — в weapon.h).
#include "game/weapon.h"

#include <cstdio>

#include "core/jniutil.h"
#include "core/log.h"

using namespace jniutil;

// Предмет в основной руке игрока (nullptr, если руки пусты или персонажа нет).
jobject HandItemActions::primaryHandItem(JNIEnv* env, JavaBridge& bridge, bool& havePlayer) {
    havePlayer = false;
    jobject p = bridge.localPlayer(env);
    if (p == nullptr) return nullptr;
    havePlayer = true;
    if (getPrimary_ == nullptr) {
        const jclass cls = env->GetObjectClass(p);
        getPrimary_ = methodOrNull(env, cls, "getPrimaryHandItem", "()Lzombie/inventory/InventoryItem;");
    }
    return callObject(env, p, getPrimary_);
}

// «Починить предмет в руке»: прочность (condition) предмета становится 999.
ActionResult HandItemActions::repair(JavaBridge& bridge, char* note, size_t noteCap) {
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
    bool havePlayer = false;
    jobject item = primaryHandItem(env, bridge, havePlayer);
    if (!havePlayer) {
        snprintf(note, noteCap, "%s", u8"Персонаж не найден");
        result = ActionResult::NoPlayer;
    } else if (item == nullptr) {
        snprintf(note, noteCap, "%s", u8"В руке нет предмета");
    } else {
        const jclass cls = env->GetObjectClass(item);
        const jmethodID setCond = methodOrNull(env, cls, "setCondition", "(I)V");
        if (setCond == nullptr) {
            snprintf(note, noteCap, "%s", u8"У предмета нет прочности");
        } else {
            env->CallVoidMethod(item, setCond, static_cast<jint>(999));
            if (clearException(env)) {
                snprintf(note, noteCap, "%s", u8"Ошибка setCondition");
            } else {
                snprintf(note, noteCap, "%s", u8"Прочность предмета: 999");
                result = ActionResult::Ok;
            }
        }
    }
    env->PopLocalFrame(nullptr);
    return result;
}

// «Заправить магазин»: текущее число патронов становится равным максимуму.
ActionResult HandItemActions::refillMagazine(JavaBridge& bridge, char* note, size_t noteCap) {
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
    bool havePlayer = false;
    jobject item = primaryHandItem(env, bridge, havePlayer);
    if (!havePlayer) {
        snprintf(note, noteCap, "%s", u8"Персонаж не найден");
        result = ActionResult::NoPlayer;
    } else if (item == nullptr) {
        snprintf(note, noteCap, "%s", u8"В руке нет предмета");
    } else {
        const jclass cls = env->GetObjectClass(item);
        const jmethodID getMax = methodOrNull(env, cls, "getMaxAmmo", "()I");
        const jmethodID setCur = methodOrNull(env, cls, "setCurrentAmmoCount", "(I)V");
        if (getMax == nullptr || setCur == nullptr) {
            snprintf(note, noteCap, "%s", u8"Это не магазин с патронами");
        } else {
            const jint max = env->CallIntMethod(item, getMax);
            if (clearException(env)) {
                snprintf(note, noteCap, "%s", u8"Ошибка getMaxAmmo");
            } else {
                env->CallVoidMethod(item, setCur, max);
                if (clearException(env)) {
                    snprintf(note, noteCap, "%s", u8"Ошибка setCurrentAmmoCount");
                } else {
                    snprintf(note, noteCap, u8"Магазин заправлен: %d", static_cast<int>(max));
                    result = ActionResult::Ok;
                }
            }
        }
    }
    env->PopLocalFrame(nullptr);
    return result;
}

// «Максимум патронов»: и максимум, и текущее число патронов становятся amount.
ActionResult HandItemActions::setMaxAmmo(JavaBridge& bridge, int amount, char* note, size_t noteCap) {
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
    bool havePlayer = false;
    jobject item = primaryHandItem(env, bridge, havePlayer);
    if (!havePlayer) {
        snprintf(note, noteCap, "%s", u8"Персонаж не найден");
        result = ActionResult::NoPlayer;
    } else if (item == nullptr) {
        snprintf(note, noteCap, "%s", u8"В руке нет предмета");
    } else {
        const jclass cls = env->GetObjectClass(item);
        const jmethodID setMax = methodOrNull(env, cls, "setMaxAmmo", "(I)V");
        const jmethodID setCur = methodOrNull(env, cls, "setCurrentAmmoCount", "(I)V");
        if (setMax == nullptr || setCur == nullptr) {
            snprintf(note, noteCap, "%s", u8"Это не магазин с патронами");
        } else {
            env->CallVoidMethod(item, setMax, static_cast<jint>(amount));
            bool bad = clearException(env);
            if (!bad) {
                env->CallVoidMethod(item, setCur, static_cast<jint>(amount));
                bad = clearException(env);
            }
            if (bad) {
                snprintf(note, noteCap, "%s", u8"Ошибка setMaxAmmo");
            } else {
                snprintf(note, noteCap, u8"Максимум патронов: %d", amount);
                result = ActionResult::Ok;
            }
        }
    }
    env->PopLocalFrame(nullptr);
    return result;
}

// Установить задержку персонажа: setter — «setMeleeDelay» или «setRecoilDelay».
ActionResult HandItemActions::setDelay(JavaBridge& bridge, const char* setter, float value, char* note, size_t noteCap) {
    JNIEnv* env = bridge.env();
    if (env == nullptr) {
        snprintf(note, noteCap, "%s", u8"нет JNI");
        return ActionResult::Failed;
    }
    if (env->PushLocalFrame(8) != JNI_OK) {
        clearException(env);
        return ActionResult::Failed;
    }
    ActionResult result = ActionResult::Failed;
    if (jobject p = bridge.localPlayer(env); p == nullptr) {
        snprintf(note, noteCap, "%s", u8"Персонаж не найден");
        result = ActionResult::NoPlayer;
    } else {
        const jclass cls = env->GetObjectClass(p);
        const jmethodID mid = methodOrNull(env, cls, setter, "(F)V");
        if (mid == nullptr) {
            snprintf(note, noteCap, u8"Нет в этой сборке: %s", setter);
        } else {
            env->CallVoidMethod(p, mid, value);
            if (clearException(env)) {
                snprintf(note, noteCap, "%s", u8"Ошибка вызова");
            } else {
                snprintf(note, noteCap, "%s = %.2f", setter, static_cast<double>(value));
                result = ActionResult::Ok;
            }
        }
    }
    env->PopLocalFrame(nullptr);
    return result;
}
