// Чтение и восстановление характеристик локального персонажа — вкладка «Игрок» и
// кнопки «Вылечить» / «Отдохнуть» / «Утолить голод и жажду».
//
// Build 42 (целевая версия): характеристики хранятся в Stats.get/set(CharacterStat, float),
// а сами объекты характеристик — в статических полях zombie.characters.CharacterStat;
// повреждения тела — zombie.characters.BodyDamage.BodyDamage (RestoreToFullHealth).
// Методы Build 41 (getEndurance/setEndurance, пакет bodyDamage) — запасной путь.
#pragma once
#include <jni.h>

#include "game/javabridge.h"

#include "game/result.h"

// Одна характеристика. value/min/max — числа самой игры; интерфейс показывает процент
// между min и max.
struct StatValue {
    bool valid = false;
    float value = 0.0f, min = 0.0f, max = 1.0f;
};

// Все характеристики персонажа (заполняется readStats).
struct CharacterStats {
    bool valid = false;              // игрок есть и прочитана хотя бы одна величина
    float health = -1.0f;            // 0..100 (BodyDamage.getOverallBodyHealth; запасной путь — getHealth*100)
    StatValue endurance, hunger, thirst, panic, fatigue, intoxication, temperature, stress, pain;
    int infected = -1;               // -1 неизвестно, 0 нет, 1 да
    float weight = -1.0f;            // вес, кг
    float calories = -1.0f;          // калории
};

class CharacterStatsReader {
public:
    // Вкладка «Игрок». false, если не прочиталось ничего.
    bool readStats(JavaBridge& bridge, CharacterStats& out);
    float readHealth(JavaBridge& bridge);  // только здоровье (-1, если неизвестно)

    // Полное лечение: BodyDamage.RestoreToFullHealth() + общее здоровье + setHealth (B42);
    // перебор частей тела + setHealth (B41).
    ActionResult heal(JavaBridge& bridge, char* note, size_t noteCap);
    // Выносливость -> максимум.
    ActionResult rest(JavaBridge& bridge, char* note, size_t noteCap);
    // Голод, жажда, усталость -> минимум.
    ActionResult feed(JavaBridge& bridge, char* note, size_t noteCap);

private:
    jobject stats(JNIEnv* env, jobject player);  // объект Stats игрока
    void applyStat(JNIEnv* env, jobject statsObj, int statIndex, bool toMax, int& applied);  // выставить характеристику
    bool readStat(JNIEnv* env, jobject statsObj, int statIndex, StatValue& out);              // прочитать характеристику

    // Методы ищутся лениво на реальных классах игрока/характеристик (унаследованные
    // методы тоже находятся).
    jmethodID getBodyDamage_ = nullptr, restoreHealth_ = nullptr, setOverall_ = nullptr, getOverall_ = nullptr;
    jmethodID getBodyParts_ = nullptr, partRestore_ = nullptr, partSetHealth_ = nullptr;
    jmethodID getBodyPartInt_ = nullptr, infected_ = nullptr;
    jmethodID setHealth_ = nullptr, getHealth_ = nullptr, getStats_ = nullptr, getNutrition_ = nullptr;
    jmethodID statGet_ = nullptr, statSet_ = nullptr;          // B42: Stats.get/set(CharacterStat[, float])
    jmethodID statMin_ = nullptr, statMax_ = nullptr;          // CharacterStat.getMinimumValue/getMaximumValue
    jclass statCls_ = nullptr;                                  // zombie.characters.CharacterStat
    jobject statObjects_[9] = {};                               // ENDURANCE..PAIN (глобальные ссылки)
    jmethodID b41Get_[9] = {}, b41Set_[9] = {};                 // геттеры/сеттеры Build 41
};
