// Реализация навыков (описание — в perks.h).
#include "game/perks.h"

#include <cstdio>
#include <cstring>

#include "core/jniutil.h"
#include "core/log.h"

using namespace jniutil;

namespace {

// Запасной путь для Build 41: поля навыков, которые использовал Prototype 5
// (в B42 вместо них есть PerkList).
const char* const kPerkFields[] = {"Fitness", "Strength", "Sprinting", "Lightfoot", "Nimble", "Sneak", "Axe", "Blunt",
                                   "SmallBlunt", "LongBlade", "SmallBlade", "Spear", "Maintenance", "Woodwork", "Cooking",
                                   "Farming", "Doctor", "Electricity", "MetalWelding", "Mechanics", "Tailoring", "Aiming",
                                   "Reloading", "Fishing", "Trapping", "PlantScavenging"};

// Сигнатура методов LevelPerk / LoseLevel: принимают Perk, ничего не возвращают.
const char* const kPerkSig = "(Lzombie/characters/skills/PerkFactory$Perk;)V";

// Достать список навыков PerkFactory.PerkList. Класс и поле кэшируются в self.
bool getPerkList(JNIEnv* env, PerkSkills*, jclass& factoryCls, jfieldID& listField, jobject& list) {
    if (!findClassOrNull(env, "zombie/characters/skills/PerkFactory", factoryCls)) return false;
    if (listField == nullptr) listField = staticFieldOrNull(env, factoryCls, "PerkList", "Ljava/util/ArrayList;");
    if (listField == nullptr) return false;
    list = staticFieldObject(env, factoryCls, listField);
    return list != nullptr;
}

}  // namespace

// «Все навыки»: direction +1 = LevelPerk, -1 = LoseLevel, `times` раз на каждый навык.
ActionResult PerkSkills::perksAll(JavaBridge& bridge, int direction, int times, char* note, size_t noteCap) {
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
        // Какой метод вызывать: LevelPerk (повысить) или LoseLevel (понизить).
        const jmethodID op = methodOrNull(env, pCls, direction >= 0 ? "LevelPerk" : "LoseLevel", kPerkSig);
        int touched = 0;  // сколько навыков изменено
        if (times > 0 && times <= 50 && op != nullptr) {  // разумный предел повторов
            // Применить операцию `times` раз к одному навыку.
            const auto applyTo = [&](jobject perk) {
                for (int t = 0; t < times; ++t) {
                    env->CallVoidMethod(p, op, perk);
                    if (clearException(env)) return;
                    if (t == 0) ++touched;
                }
            };
            jobject list = nullptr;
            if (getPerkList(env, this, perkFactoryCls_, perkList_, list)) {  // Build 42: PerkFactory.PerkList
                const jclass listCls = env->GetObjectClass(list);
                const jmethodID size = methodOrNull(env, listCls, "size", "()I");
                const jmethodID get = methodOrNull(env, listCls, "get", "(I)Ljava/lang/Object;");
                const int n = listSize(env, list, size);
                for (int i = 0; i < n && i < 256; ++i) {
                    jobject perk = listGet(env, list, get, i);
                    if (perk != nullptr) applyTo(perk);
                }
            } else if (perkFactoryCls_ != nullptr) {
                // Build 41: по одному статическому полю Perk на навык.
                for (const char* field : kPerkFields) {
                    const jfieldID f = staticFieldOrNull(env, perkFactoryCls_, field, "Lzombie/characters/skills/PerkFactory$Perk;");
                    jobject perk = staticFieldObject(env, perkFactoryCls_, f);
                    if (perk != nullptr) applyTo(perk);
                }
            }
        }
        if (touched > 0) {
            snprintf(note, noteCap, u8"Навыков изменено: %d (%s%d)", touched, direction >= 0 ? "+" : "-", times);
            result = ActionResult::Ok;
        } else {
            snprintf(note, noteCap, "%s", u8"Навыки недоступны в этой сборке");
        }
        pzlog::printf("menu: perks: direction=%d times=%d touched=%d", direction, times, touched);
    }
    env->PopLocalFrame(nullptr);
    return result;
}

// Список навыков для выпадающего меню: локализованные названия в порядке PerkList.
int PerkSkills::perkNames(JavaBridge& bridge, char (*names)[64], int max) {
    JNIEnv* env = bridge.env();
    if (env == nullptr || names == nullptr || max <= 0) return 0;
    if (env->PushLocalFrame(128) != JNI_OK) {
        clearException(env);
        return 0;
    }
    int filled = 0;
    jobject list = nullptr;
    if (getPerkList(env, this, perkFactoryCls_, perkList_, list)) {
        if (getPerkName_ == nullptr)
            getPerkName_ = staticMethodOrNull(env, perkFactoryCls_, "getPerkName",
                                               "(Lzombie/characters/skills/PerkFactory$Perk;)Ljava/lang/String;");
        const jclass listCls = env->GetObjectClass(list);
        const jmethodID size = methodOrNull(env, listCls, "size", "()I");
        const jmethodID get = methodOrNull(env, listCls, "get", "(I)Ljava/lang/Object;");
        const int n = listSize(env, list, size);
        for (int i = 0; i < n && filled < max; ++i) {
            jobject perk = listGet(env, list, get, i);
            if (perk == nullptr) continue;
            if (perkGetName_ == nullptr) {
                const jclass perkCls = env->GetObjectClass(perk);
                perkGetName_ = methodOrNull(env, perkCls, "getName", "()Ljava/lang/String;");
            }
            // Локализованное название; если его нет — идентификатор навыка.
            jstring js = nullptr;
            if (getPerkName_ != nullptr) {  // статический getPerkName(Perk)
                js = static_cast<jstring>(env->CallStaticObjectMethod(perkFactoryCls_, getPerkName_, perk));
                if (clearException(env)) js = nullptr;
            }
            if (js == nullptr && perkGetName_ != nullptr) js = static_cast<jstring>(callObject(env, perk, perkGetName_));
            stringToUtf8(env, js, names[filled], 64);
            ++filled;
        }
    }
    env->PopLocalFrame(nullptr);
    return filled;
}

// Достать навык номер perkIndex из PerkList (заодно возвращает и сам список).
bool PerkSkills::perkAt(JNIEnv* env, int perkIndex, jobject& perk, jobject& list) {
    perk = nullptr;
    list = nullptr;
    if (env == nullptr || perkIndex < 0) return false;
    if (!getPerkList(env, this, perkFactoryCls_, perkList_, list)) return false;
    const jclass listCls = env->GetObjectClass(list);
    const jmethodID size = methodOrNull(env, listCls, "size", "()I");
    const jmethodID get = methodOrNull(env, listCls, "get", "(I)Ljava/lang/Object;");
    if (perkIndex >= listSize(env, list, size)) return false;
    perk = listGet(env, list, get, perkIndex);
    return perk != nullptr;
}

// Прочитать текущий уровень навыка.
bool PerkSkills::readPerkLevel(JavaBridge& bridge, int perkIndex, int& level) {
    level = 0;
    JNIEnv* env = bridge.env();
    if (env == nullptr) return false;
    if (env->PushLocalFrame(16) != JNI_OK) {
        clearException(env);
        return false;
    }
    bool ok = false;
    jobject perk = nullptr, list = nullptr;
    jobject p = bridge.localPlayer(env);
    if (p != nullptr && perkAt(env, perkIndex, perk, list)) {
        const jclass pCls = env->GetObjectClass(p);
        if (getPerkLevel_ == nullptr)
            getPerkLevel_ = methodOrNull(env, pCls, "getPerkLevel", "(Lzombie/characters/skills/PerkFactory$Perk;)I");
        if (getPerkLevel_ != nullptr) {
            const jint v = env->CallIntMethod(p, getPerkLevel_, perk);
            if (!clearException(env)) {
                level = static_cast<int>(v);
                ok = true;
            }
        }
    }
    env->PopLocalFrame(nullptr);
    return ok;
}

// +1 / -1 выбранному навыку; в note пишется новый уровень.
ActionResult PerkSkills::perkChange(JavaBridge& bridge, int perkIndex, int direction, char* note, size_t noteCap) {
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
    jobject p = bridge.localPlayer(env);
    if (p == nullptr) {
        snprintf(note, noteCap, "%s", u8"Персонаж не найден");
        result = ActionResult::NoPlayer;
    } else {
        jobject perk = nullptr, list = nullptr;
        if (!perkAt(env, perkIndex, perk, list)) {
            snprintf(note, noteCap, "%s", u8"Навык не найден");
        } else {
            const jclass pCls = env->GetObjectClass(p);
            const jmethodID op = methodOrNull(env, pCls, direction >= 0 ? "LevelPerk" : "LoseLevel", kPerkSig);
            if (op == nullptr) {
                snprintf(note, noteCap, "%s", u8"Навыки недоступны в этой сборке");
            } else {
                env->CallVoidMethod(p, op, perk);  // повысить или понизить навык
                if (clearException(env)) {
                    snprintf(note, noteCap, "%s", u8"Не удалось изменить навык");
                } else {
                    // Имя навыка для сообщения: getPerkName(Perk), запасной путь — Perk.getName().
                    char name[64] = "?";
                    if (getPerkName_ == nullptr)
                        getPerkName_ = staticMethodOrNull(env, perkFactoryCls_, "getPerkName",
                                                           "(Lzombie/characters/skills/PerkFactory$Perk;)Ljava/lang/String;");
                    jstring js = nullptr;
                    if (getPerkName_ != nullptr) {
                        // getPerkName статический, но принимает навык — вызываем явно.
                        js = static_cast<jstring>(env->CallStaticObjectMethod(perkFactoryCls_, getPerkName_, perk));
                        if (clearException(env)) js = nullptr;
                    }
                    if (js == nullptr && perkGetName_ != nullptr) js = static_cast<jstring>(callObject(env, perk, perkGetName_));
                    stringToUtf8(env, js, name, sizeof(name));
                    int level = -1;
                    if (getPerkLevel_ == nullptr)
                        getPerkLevel_ = methodOrNull(env, pCls, "getPerkLevel", "(Lzombie/characters/skills/PerkFactory$Perk;)I");
                    if (getPerkLevel_ != nullptr) {
                        const jint v = env->CallIntMethod(p, getPerkLevel_, perk);
                        if (!clearException(env)) level = static_cast<int>(v);
                    }
                    // LevelPerk/LoseLevel меняют только уровень, но не опыт — на следующем
                    // тике опыта игра вернула бы уровень обратно. setXPToLevel(perk, level)
                    // фиксирует опыт на новом уровне.
                    if (level >= 0 && level <= 10) {
                        if (getXp_ == nullptr) getXp_ = methodOrNull(env, pCls, "getXp", "()Lzombie/characters/IsoGameCharacter$XP;");
                        jobject xp = callObject(env, p, getXp_);
                        if (xp != nullptr) {
                            const jclass xpCls = env->GetObjectClass(xp);
                            if (setXpToLevel_ == nullptr)
                                setXpToLevel_ = methodOrNull(env, xpCls, "setXPToLevel", "(Lzombie/characters/skills/PerkFactory$Perk;I)V");
                            if (setXpToLevel_ != nullptr) {
                                env->CallVoidMethod(xp, setXpToLevel_, perk, static_cast<jint>(level));
                                clearException(env);
                            }
                        }
                    }
                    if (level >= 0)
                        snprintf(note, noteCap, u8"%s: уровень %d", name, level);
                    else
                        snprintf(note, noteCap, u8"%s: %s1", name, direction >= 0 ? "+" : "-");
                    result = ActionResult::Ok;
                    pzlog::printf("menu: perk %d (%s) %s1 -> level %d", perkIndex, name, direction >= 0 ? "+" : "-", level);
                }
            }
        }
    }
    env->PopLocalFrame(nullptr);
    return result;
}
