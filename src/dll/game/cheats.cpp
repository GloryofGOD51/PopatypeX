// Реализация читов UNSAFE (описание — в cheats.h).
#include "game/cheats.h"

#include <cstdio>
#include <cstring>
#include <initializer_list>

#include "core/jniutil.h"
#include "core/log.h"

using namespace jniutil;

namespace {

// Действие меню -> методы игры. Имена сверены по JavaDoc Build 42.23
// (zombie.characters.CheatType, IsoGameCharacter, IsoPlayer). Поля по порядку:
//   действие, константа CheatType, старый сеттер, старый геттер, запасной сеттер,
//   запасной геттер, подпись.
const CheatDef kCheats[] = {
    {MenuAction::ToggleGod, "GOD_MODE", "setGodMod", "isGodMod", nullptr, nullptr, "god mode"},
    {MenuAction::ToggleNoclip, "NO_CLIP", "setNoClip", "isNoClip", nullptr, nullptr, "noclip"},
    {MenuAction::ToggleInvincible, nullptr, "setInvincible", "isInvincible", "setInvulnerable", "isInvulnerable",
     "invincible"},
    {MenuAction::ToggleInvisible, "INVISIBLE", "setInvisible", "isInvisible", nullptr, nullptr, "invisible"},
    {MenuAction::ToggleZombiesNoAttack, "ZOMBIES_DONT_ATTACK", "setZombiesDontAttack", "isZombiesDontAttack", nullptr,
     nullptr, "zombies don't attack"},
    {MenuAction::ToggleGhost, nullptr, "setGhostMode", "isGhostMode", nullptr, nullptr, "ghost mode"},
    {MenuAction::ToggleCarry, "UNLIMITED_CARRY", "setUnlimitedCarry", "isUnlimitedCarry", nullptr, nullptr,
     "unlimited carry"},
    {MenuAction::ToggleEndurance, "UNLIMITED_ENDURANCE", "setUnlimitedEndurance", "isUnlimitedEndurance", nullptr,
     nullptr, "unlimited endurance"},
    {MenuAction::ToggleTimedActions, "TIMED_ACTION_INSTANT", "setTimedActionInstantCheat", "isTimedActionInstantCheat",
     nullptr, nullptr, "instant actions"},
    {MenuAction::ToggleBuildCheat, "BUILD", "setBuildCheat", "isBuildCheat", nullptr, nullptr, "build cheat"},
    {MenuAction::ToggleFarmingCheat, "FARMING", "setFarmingCheat", "isFarmingCheat", nullptr, nullptr, "farming cheat"},
    {MenuAction::ToggleHealthCheat, "HEALTH", "setHealthCheat", "isHealthCheat", nullptr, nullptr, "health cheat"},
    {MenuAction::ToggleMechanicsCheat, "MECHANICS", "setMechanicsCheat", "isMechanicsCheat", nullptr, nullptr,
     "mechanics cheat"},
    {MenuAction::ToggleMovablesCheat, "MOVABLES", "setMovablesCheat", "isMovablesCheat", nullptr, nullptr,
     "movables cheat"},
    {MenuAction::ToggleReading, nullptr, "setReading", "isReading", nullptr, nullptr, "reading"},
    {MenuAction::ToggleAdminTag, nullptr, "setShowAdminTag", "isShowAdminTag", nullptr, nullptr, "admin tag"},
    {MenuAction::ToggleRangedEmpty, nullptr, "setRangedWeaponEmpty", "isRangedWeaponEmpty", nullptr, nullptr,
     "empty ranged weapon"},
    {MenuAction::ToggleFemale, nullptr, "setFemale", "isFemale", nullptr, nullptr, "female"},
};
constexpr int kCheatCount = static_cast<int>(sizeof(kCheats) / sizeof(kCheats[0]));

}  // namespace

// Найти описание чита по действию меню.
const CheatDef* cheatByAction(MenuAction action) {
    for (const CheatDef& c : kCheats)
        if (c.action == action) return &c;
    return nullptr;
}

const CheatDef* cheatList(int& count) {
    count = kCheatCount;
    return kCheats;
}

// Найти класс CheatType и методы персонажа. Выполняется один раз, результат кэшируется.
bool CheatSystem::resolve(JNIEnv* env, jclass playerCls) {
    if (resolved_) return true;
    resolved_ = true;
    findClassOrNull(env, "zombie/characters/CheatType", cheatTypeCls_);
    setCheat_ = methodOrNull(env, playerCls, "setCheat", "(Lzombie/characters/CheatType;Z)V");
    isCheatSet_ = methodOrNull(env, playerCls, "isCheatSet", "(Lzombie/characters/CheatType;)Z");
    setFlag_ = methodOrNull(env, playerCls, "setExtraInfoFlag", "(Lzombie/characters/CheatType;Z)V");
    isFlagSet_ = methodOrNull(env, playerCls, "isExtraInfoFlagSet", "(Lzombie/characters/CheatType;)Z");
    pzlog::printf("cheats: CheatType class=%d setCheat=%d isCheatSet=%d setExtraInfoFlag=%d isExtraInfoFlagSet=%d",
                  cheatTypeCls_ != nullptr, setCheat_ != nullptr, isCheatSet_ != nullptr, setFlag_ != nullptr,
                  isFlagSet_ != nullptr);
    return cheatTypeCls_ != nullptr;
}

// Дописать в lastPath_ имя метода, который сработал (для журнала).
void CheatSystem::notePath(const char* what, bool used) {
    if (!used) return;
    const size_t len = strlen(lastPath_);
    if (len + strlen(what) + 2 >= sizeof(lastPath_)) return;  // не помещается — пропускаем
    if (len > 0) strcat(lastPath_, "+");
    strcat(lastPath_, what);
}

// Включить или выключить чит. Порядок: применить через все известные API, затем
// прочитать состояние обратно и посмотреть, сохранила ли его игра.
CheatOutcome CheatSystem::set(JavaBridge& bridge, const CheatDef& def, bool value, char* note, size_t noteCap) {
    if (note != nullptr && noteCap > 0) note[0] = '\0';
    lastPath_[0] = '\0';
    JNIEnv* env = bridge.env();
    if (env == nullptr) {
        snprintf(note, noteCap, "%s", u8"нет JNI");
        return CheatOutcome::Unavailable;
    }
    // Локальный кадр JNI: все ссылки, созданные ниже, освобождаются одним PopLocalFrame.
    if (env->PushLocalFrame(16) != JNI_OK) {
        clearException(env);
        return CheatOutcome::Unavailable;
    }
    CheatOutcome result = CheatOutcome::Unavailable;
    jobject p = bridge.localPlayer(env);
    if (p == nullptr) {
        snprintf(note, noteCap, "%s", u8"Персонаж не найден");
        result = CheatOutcome::NoPlayer;
    } else {
        const jclass cls = env->GetObjectClass(p);
        resolve(env, cls);
        bool applied = false;
        char why[160] = "";  // текст последнего Java-исключения (если было)

        // Шаг 1. Хранилище читов: setCheat(CheatType, v) и/или setExtraInfoFlag(CheatType, v).
        if (cheatTypeCls_ != nullptr && def.cheatType != nullptr) {
            const jfieldID f = staticFieldOrNull(env, cheatTypeCls_, def.cheatType, "Lzombie/characters/CheatType;");
            jobject type = staticFieldObject(env, cheatTypeCls_, f);  // сама константа CheatType
            if (type != nullptr) {
                for (jmethodID mid : {setCheat_, setFlag_}) {
                    if (mid == nullptr) continue;
                    env->CallVoidMethod(p, mid, type, value ? JNI_TRUE : JNI_FALSE);
                    if (exceptionText(env, why, sizeof(why))) continue;  // игра бросила исключение — запомнить что
                    notePath(mid == setCheat_ ? "setCheat" : "setExtraInfoFlag", true);
                    applied = true;
                }
            }
        }
        // Шаг 2. Старые отдельные методы (в ранних сборках есть только они).
        for (const char* name : {def.setter, def.setter2}) {
            if (name == nullptr) continue;
            const jmethodID mid = methodOrNull(env, cls, name, "(Z)V");
            if (mid == nullptr) continue;
            env->CallVoidMethod(p, mid, value ? JNI_TRUE : JNI_FALSE);
            if (exceptionText(env, why, sizeof(why))) continue;
            notePath(name, true);
            applied = true;
        }

        if (!applied) {
            // Ни один способ не подошёл этой сборке игры.
            snprintf(note, noteCap, u8"нет в этой сборке: %s", def.setter ? def.setter : def.cheatType);
            if (why[0] != '\0') pzlog::printf("cheats: %s: %s", def.label, why);
        } else {
            // Шаг 3. Правда: сохранила ли игра чит?
            bool now = !value;
            if (read(bridge, def, now) && now != value) {
                snprintf(note, noteCap, u8"Игра отклонила «%s» (нет прав на этом сервере)", def.label);
                pzlog::printf("cheats: %s: applied via %s but the game did not keep it (no capability)", def.label, lastPath_);
                result = CheatOutcome::Rejected;
            } else {
                snprintf(note, noteCap, "%s %s", def.label, value ? u8"включено" : u8"выключено");
                pzlog::printf("cheats: %s -> %s via %s", def.label, value ? "on" : "off", lastPath_);
                result = CheatOutcome::Ok;
            }
        }
    }
    env->PopLocalFrame(nullptr);
    return result;
}

// Прочитать реальное состояние чита. Сначала старыми геттерами (их читает сама логика
// игры), затем — из хранилища читов.
bool CheatSystem::read(JavaBridge& bridge, const CheatDef& def, bool& out) {
    out = false;
    JNIEnv* env = bridge.env();
    if (env == nullptr) return false;
    if (env->PushLocalFrame(8) != JNI_OK) {
        clearException(env);
        return false;
    }
    bool known = false;  // удалось ли узнать состояние
    if (jobject p = bridge.localPlayer(env); p != nullptr) {
        const jclass cls = env->GetObjectClass(p);
        resolve(env, cls);
        // Шаг 1. Старые геттеры: то, что читает сама логика игры.
        for (const char* name : {def.getter, def.getter2}) {
            if (name == nullptr) continue;
            const jmethodID mid = methodOrNull(env, cls, name, "()Z");
            if (mid == nullptr) continue;
            const jboolean v = env->CallBooleanMethod(p, mid);
            if (clearException(env)) continue;
            out = v != JNI_FALSE;
            known = true;
            break;
        }
        // Шаг 2. Хранилище читов.
        if (!known && cheatTypeCls_ != nullptr && def.cheatType != nullptr) {
            const jfieldID f = staticFieldOrNull(env, cheatTypeCls_, def.cheatType, "Lzombie/characters/CheatType;");
            jobject type = staticFieldObject(env, cheatTypeCls_, f);
            for (jmethodID mid : {isCheatSet_, isFlagSet_}) {
                if (mid == nullptr || type == nullptr) continue;
                const jboolean v = env->CallBooleanMethod(p, mid, type);
                if (clearException(env)) continue;
                out = v != JNI_FALSE;
                known = true;
                break;
            }
        }
    }
    env->PopLocalFrame(nullptr);
    return known;
}
