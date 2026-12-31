// UNSAFE -> Оружие: операции с предметом в основной руке (набор из Prototype 5):
// починить, заправить магазин, поднять максимум патронов, убрать задержку отдачи/удара.
// Задержки — это свойства ПЕРСОНАЖА (IsoGameCharacter.setRecoilDelay / setMeleeDelay,
// Build 41 и 42.23), всё остальное — свойства предмета.
#pragma once
#include <jni.h>

#include "game/javabridge.h"

#include "game/result.h"

class HandItemActions {
public:
    ActionResult repair(JavaBridge& bridge, char* note, size_t noteCap);                         // прочность -> 999
    ActionResult refillMagazine(JavaBridge& bridge, char* note, size_t noteCap);                 // текущие патроны = максимум
    ActionResult setMaxAmmo(JavaBridge& bridge, int amount, char* note, size_t noteCap);         // максимум патронов = amount
    // setMeleeDelay / setRecoilDelay у персонажа (setter — имя метода, value — новое значение).
    ActionResult setDelay(JavaBridge& bridge, const char* setter, float value, char* note, size_t noteCap);

private:
    // Предмет в основной руке; havePlayer отличает «нет персонажа» от «нет предмета».
    jobject primaryHandItem(JNIEnv* env, JavaBridge& bridge, bool& havePlayer);
    jmethodID getPrimary_ = nullptr;  // getPrimaryHandItem()
};
