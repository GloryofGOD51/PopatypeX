// UNSAFE -> Оружие: operations on the item in the primary hand (Prototype 5 set):
// repair, refill the magazine, raise the ammo maximum, remove the recoil / melee delay.
// The delays are properties of the CHARACTER (IsoGameCharacter.setRecoilDelay /
// setMeleeDelay, Build 41 and 42.23), everything else of the item.
#pragma once
#include <jni.h>

#include "game/javabridge.h"

#include "game/result.h"

class HandItemActions {
public:
    ActionResult repair(JavaBridge& bridge, char* note, size_t noteCap);
    ActionResult refillMagazine(JavaBridge& bridge, char* note, size_t noteCap);
    ActionResult setMaxAmmo(JavaBridge& bridge, int amount, char* note, size_t noteCap);
    // setMeleeDelay / setRecoilDelay on the character.
    ActionResult setDelay(JavaBridge& bridge, const char* setter, float value, char* note, size_t noteCap);

private:
    // The item in the primary hand; havePlayer tells "no player" from "no item".
    jobject primaryHandItem(JNIEnv* env, JavaBridge& bridge, bool& havePlayer);
    jmethodID getPrimary_ = nullptr;
};
