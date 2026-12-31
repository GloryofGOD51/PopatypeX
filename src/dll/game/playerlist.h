// Игроки, которых клиент держит в памяти сейчас: локальный IsoPlayer плюс каждый
// удалённый игрок в зоне отрисовки. Используется и ярлыками на карте, и стрелками в
// мире, независимо от того, открыта ли карта.
//
// Источники, каждый кадр пробуются по порядку:
//   1. LuaManager$GlobalObject.getOnlinePlayers()  (статический, Build 42.23)
//   2. IsoPlayer.getPlayers()                      (статический, Build 42.23)
//   3. все IsoPlayer из списка объектов клетки мира (медленный, но всегда доступный запасной путь)
//
// Когда игрок исчезает из зоны отрисовки, его последняя позиция ЗАПОМИНАЕТСЯ (по имени
// игрока) и выдаётся как «устаревшая» с указанием возраста, чтобы карта могла показать
// её как устаревшую информацию, а не убирать ярлык совсем.
#pragma once
#include <jni.h>

#include <chrono>

#include "game/javabridge.h"

// Список игроков на текущий кадр.
struct NearbyPlayers {
    static constexpr int kMax = 48;  // максимум записей

    PlayerInfo players[kMax];
    int count = 0;  // действительные записи: сначала «живые», затем устаревшие
    bool hasLocal = false;  // players[0] — локальный игрок

    const PlayerInfo* local() const { return (hasLocal && count > 0) ? &players[0] : nullptr; }
    // Сколько удалённых игроков сейчас видны «вживую» (их рисуют стрелки).
    int liveRemote() const {
        int n = 0;
        for (int i = 0; i < count; ++i)
            if (players[i].remote && !players[i].stale) ++n;
        return n;
    }
};

// Текущее время в мс (нужно для возраста устаревших позиций).
inline unsigned long long playerListNowMs() {
    using namespace std::chrono;
    return static_cast<unsigned long long>(
        duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

class PlayerList {
public:
    static constexpr unsigned long long kStaleKeepMs = 10 * 60 * 1000;  // помнить позицию 10 минут

    // Обновляет список. Вызывается раз в кадр из потока отрисовки; один короткий проход
    // по JNI-массиву. Возвращает количество записей (живые + устаревшие; 0 в главном меню).
    int update(JavaBridge& bridge);

    const NearbyPlayers& list() const { return list_; }
    // Каким способом получены удалённые игроки (для журнала).
    const char* source() const { return source_; }

private:
    void probe(JNIEnv* env);       // найти классы и методы (один раз)
    void rememberLive();           // запомнить позиции живых игроков
    void addStale(unsigned long long nowMs);  // добавить ушедших игроков как устаревшие

    NearbyPlayers list_;
    char source_[32] = {};
    bool probed_ = false;

    // Память об игроках, вышедших из зоны отрисовки.
    struct Memory {
        PlayerInfo info;                     // последняя реально виденная позиция (stale=false)
        unsigned long long lastSeenMs = 0;  // когда её видели в последний раз
    };
    Memory memory_[NearbyPlayers::kMax];
    int memoryCount_ = 0;

    jclass globalObjectCls_ = nullptr;  // zombie.Lua.LuaManager$GlobalObject
    jclass playerCls_ = nullptr;        // zombie.characters.IsoPlayer (для getPlayers())
    jclass listCls_ = nullptr;          // java.util.List
    jmethodID getOnlinePlayers_ = nullptr;
    jmethodID getPlayers_ = nullptr;    // IsoPlayer.getPlayers() -> List
    jmethodID listSize_ = nullptr, listGet_ = nullptr;
    jmethodID getCell_ = nullptr;        // IsoPlayer.getCell()
    jmethodID getObjectList_ = nullptr;  // IsoCell.getObjectList()
};
