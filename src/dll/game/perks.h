// Навыки: список навыков для выпадающего списка и операции «+1 / -1 / все навыки».
//
// Build 42: каждый навык лежит в PerkFactory.PerkList (ArrayList из PerkFactory.Perk);
// уровни меняются через IsoGameCharacter.LevelPerk(Perk) / LoseLevel(Perk). Оба метода
// меняют только уровень, но не опыт — на следующем тике опыта игра пересчитает уровень
// из опыта, поэтому сразу после изменения вызывается XP.setXPToLevel(perk, level),
// чтобы уровень «не уплыл» обратно.
// Поддерживается только Build 42.23. Запасной путь Build 41 для «все навыки» (по одному
// статическому полю Perk на навык: PerkFactory.Fitness, Strength, ...) убран в версии 4.4:
// в 42.23 таких полей нет (есть только PerkList), поэтому ветка никогда не выполнялась.
#pragma once
#include <jni.h>

#include "game/javabridge.h"

#include "game/result.h"

class PerkSkills {
public:
    // Заполняет names локализованными названиями (PerkFactory.getPerkName, запасной
    // путь — Perk.getName) в порядке PerkList. Возвращает их количество.
    int perkNames(JavaBridge& bridge, char (*names)[64], int max);
    // +1 (direction > 0) или -1 выбранному навыку; в note пишется новый уровень.
    ActionResult perkChange(JavaBridge& bridge, int perkIndex, int direction, char* note, size_t noteCap);
    bool readPerkLevel(JavaBridge& bridge, int perkIndex, int& level);  // уровень навыка (для списка)
    // Все навыки сразу: direction +1 = LevelPerk, -1 = LoseLevel, повторить `times` раз.
    ActionResult perksAll(JavaBridge& bridge, int direction, int times, char* note, size_t noteCap);

private:
    bool perkAt(JNIEnv* env, int perkIndex, jobject& perk, jobject& list);  // достать навык по номеру

    jclass perkFactoryCls_ = nullptr;
    jfieldID perkList_ = nullptr;                               // PerkFactory.PerkList (статическое поле)
    jmethodID getPerkName_ = nullptr;    // PerkFactory.getPerkName(Perk) -> String
    jmethodID perkGetName_ = nullptr;    // Perk.getName() -> String (идентификатор, запасной путь)
    jmethodID getPerkLevel_ = nullptr;   // IsoGameCharacter.getPerkLevel(Perk) -> int
    jmethodID getXp_ = nullptr;          // IsoGameCharacter.getXp() -> IsoGameCharacter$XP
    jmethodID setXpToLevel_ = nullptr;   // XP.setXPToLevel(Perk, int) — не даёт уровню сброситься обратно
};
