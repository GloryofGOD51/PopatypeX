// Переключатели UNSAFE: собственные отладочные читы игры, включаемые так же,
// как их включает отладочное меню самой игры.
//
// В Build 42.23 каждый чит хранится в zombie.characters.CheatType (GOD_MODE, NO_CLIP,
// UNLIMITED_CARRY, ...) прямо на персонаже: IsoGameCharacter.setCheat(CheatType, boolean)
// / isCheatSet(CheatType) и IsoPlayer.setExtraInfoFlag(CheatType, boolean) /
// isExtraInfoFlagSet(CheatType). Старые отдельные методы (setGodMod, setBuildCheat ...)
// тоже остались и используются как запасной путь для ранних сборок. Несколько
// переключателей (режим призрака, чтение, тег администратора, пол, пустое оружие) —
// просто отдельные флаги.
//
// Читы РАЗРЕШАЮТСЯ, а не просто ставятся: включать ли чит, решает игра, исходя из прав
// игрока (zombie.characters.Capability — выдаётся сервером; в одиночной игре у ведущего
// есть все права). Этот модуль НИКОГДА не пытается обойти это: он применяет чит один
// раз, считывает состояние обратно и сообщает Rejected, если игра его не сохранила,
// чтобы меню показывало правду, а не галочку, которая воюет с античитом игры.
//
// КАК ДОБАВИТЬ СВОЙ ЧЕКБОКС СЮДА:
//   1. MenuAction::Toggle... (ui/menu.h) и строка в таблице menu.cpp (kRowsUnsafe...);
//   2. новая строка в массиве kCheats ниже (cheats.cpp) с именами методов из JavaDoc;
//   3. всё остальное (применение, проверка, сверка) уже сделано за тебя.
#pragma once
#include <jni.h>

#include "ui/menu.h"  // MenuAction

#include "game/javabridge.h"

// Один переключатель UNSAFE и методы игры за ним. `cheatType` — имя константы в
// CheatType; setter/getter — старые отдельные методы; setter2/getter2 — второй вариант
// написания (setInvincible / setInvulnerable). Все поля необязательны (nullptr).
struct CheatDef {
    MenuAction action;      // какой чекбокс меню включает этот чит
    const char* cheatType;  // "GOD_MODE" (zombie.characters.CheatType) или nullptr
    const char* setter;     // "setGodMod" или nullptr
    const char* getter;     // "isGodMod" или nullptr
    const char* setter2;    // запасное имя или nullptr
    const char* getter2;    // запасное имя или nullptr
    const char* label;      // подпись для журнала и строки результата
};

// Определение чита по действию меню (nullptr — это не чит).
const CheatDef* cheatByAction(MenuAction action);
// Все читы в порядке меню; count получает их количество.
const CheatDef* cheatList(int& count);

// Исход включения чита: Ok — получилось; NoPlayer — персонажа нет (загрузка);
// Unavailable — в этой сборке игры нет нужных методов; Rejected — игра не сохранила чит.
enum class CheatOutcome { Ok, NoPlayer, Unavailable, Rejected };

class CheatSystem {
public:
    // Применяет `value` к локальному игроку через все известные API этой сборки, затем
    // считывает состояние обратно. Rejected = игра не сохранила флаг (нет прав на этом
    // сервере); Unavailable = нет ни одного известного способа.
    CheatOutcome set(JavaBridge& bridge, const CheatDef& def, bool value, char* note, size_t noteCap);
    // Читает реальное состояние чита. false — в этой сборке нет метода, чтобы его узнать.
    bool read(JavaBridge& bridge, const CheatDef& def, bool& out);
    // Какими методами пользовался последний успешный set()/read() (для журнала).
    const char* lastPath() const { return lastPath_; }

private:
    bool resolve(JNIEnv* env, jclass playerCls);   // найти методы (один раз)
    void notePath(const char* what, bool used);    // дописать имя метода в lastPath_

    bool resolved_ = false;
    jclass cheatTypeCls_ = nullptr;  // zombie.characters.CheatType
    jmethodID setCheat_ = nullptr;   // IsoGameCharacter.setCheat(CheatType, boolean)
    jmethodID isCheatSet_ = nullptr; // IsoGameCharacter.isCheatSet(CheatType)
    jmethodID setFlag_ = nullptr;    // IsoPlayer.setExtraInfoFlag(CheatType, boolean)
    jmethodID isFlagSet_ = nullptr;  // IsoPlayer.isExtraInfoFlagSet(CheatType)
    char lastPath_[96] = {};         // например, "setCheat+setExtraInfoFlag+setGodMod"
};
