// The players this client currently has in memory: the local IsoPlayer plus every
// remote player in render range. Used by both the map labels and the in-world
// arrows, independent of whether a map is open.
//
// Sources, tried in this order every frame:
//   1. LuaManager$GlobalObject.getOnlinePlayers()  (static in Build 42.23)
//   2. IsoPlayer.getPlayers()                      (static, Build 42.23)
//   3. every IsoPlayer in the world cell's object list (the slow, always-available fallback)
//
// When a player disappears from render range their last position is REMEMBERED (per
// player name) and reported as "stale" with its age, so the map can show it as
// outdated information instead of dropping the card.
#pragma once
#include <jni.h>

#include <chrono>

#include "game/javabridge.h"

struct NearbyPlayers {
    static constexpr int kMax = 48;

    PlayerInfo players[kMax];
    int count = 0;  // valid entries: live first, then stale ones
    bool hasLocal = false;

    const PlayerInfo* local() const { return (hasLocal && count > 0) ? &players[0] : nullptr; }
    // Number of remote players whose position is live right now (what the arrows draw).
    int liveRemote() const {
        int n = 0;
        for (int i = 0; i < count; ++i)
            if (players[i].remote && !players[i].stale) ++n;
        return n;
    }
};

inline unsigned long long playerListNowMs() {
    using namespace std::chrono;
    return static_cast<unsigned long long>(
        duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

class PlayerList {
public:
    static constexpr unsigned long long kStaleKeepMs = 10 * 60 * 1000;  // remember 10 minutes

    // Refreshes the list. Call once per frame from the render thread; one short JNI
    // array walk. Returns the number of entries (live + stale, 0 in the main menu).
    int update(JavaBridge& bridge);

    const NearbyPlayers& list() const { return list_; }
    // How the remote players were obtained (for the log).
    const char* source() const { return source_; }

private:
    void probe(JNIEnv* env);
    void rememberLive();
    void addStale(unsigned long long nowMs);

    NearbyPlayers list_;
    char source_[32] = {};
    bool probed_ = false;

    // The memory of players that are gone from render range.
    struct Memory {
        PlayerInfo info;                     // last actually seen position (stale=false)
        unsigned long long lastSeenMs = 0;
    };
    Memory memory_[NearbyPlayers::kMax];
    int memoryCount_ = 0;

    jclass globalObjectCls_ = nullptr;  // zombie.Lua.LuaManager$GlobalObject
    jclass playerCls_ = nullptr;        // zombie.characters.IsoPlayer (for getPlayers())
    jclass listCls_ = nullptr;          // java.util.List
    jmethodID getOnlinePlayers_ = nullptr;
    jmethodID getPlayers_ = nullptr;    // IsoPlayer.getPlayers() -> List
    jmethodID listSize_ = nullptr, listGet_ = nullptr;
    jmethodID getCell_ = nullptr;        // IsoPlayer.getCell()
    jmethodID getObjectList_ = nullptr;  // IsoCell.getObjectList()
};
