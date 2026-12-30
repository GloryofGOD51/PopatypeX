#include "game/playerlist.h"

#include <cstdio>

#include "core/jniutil.h"

using namespace jniutil;

void PlayerList::probe(JNIEnv* env) {
    probed_ = true;
    findClassOrNull(env, "zombie/Lua/LuaManager$GlobalObject", globalObjectCls_);
    findClassOrNull(env, "java/util/List", listCls_);
    if (listCls_ != nullptr) {
        listSize_ = methodOrNull(env, listCls_, "size", "()I");
        listGet_ = methodOrNull(env, listCls_, "get", "(I)Ljava/lang/Object;");
    }
    if (globalObjectCls_ != nullptr) {
        getOnlinePlayers_ =
            staticMethodOrNull(env, globalObjectCls_, "getOnlinePlayers", "()Ljava/util/ArrayList;");
        if (getOnlinePlayers_ == nullptr)
            getOnlinePlayers_ =
                staticMethodOrNull(env, globalObjectCls_, "getOnlinePlayers", "()Ljava/util/List;");
    }
    // getCell_/getObjectList_ are resolved lazily in update(): they are looked up on
    // the actual player/cell objects, which exist only once a game is running.
}

// Fills memory_[] from the live entries of list_ (the local player is not remembered:
// it is always live while it exists).
void PlayerList::rememberLive() {
    for (int i = 0; i < list_.count; ++i) {
        const PlayerInfo& p = list_.players[i];
        if (!p.remote || p.nameLen <= 0) continue;  // only named remote players
        int slot = -1;
        for (int m = 0; m < memoryCount_; ++m) {
            if (memory_[m].info.nameLen == p.nameLen) {
                bool same = true;
                for (int k = 0; k < p.nameLen; ++k)
                    if (memory_[m].info.name[k] != p.name[k]) { same = false; break; }
                if (same) { slot = m; break; }
            }
        }
        if (slot < 0 && memoryCount_ < NearbyPlayers::kMax) slot = memoryCount_++;
        if (slot >= 0) {
            memory_[slot].info = p;
            memory_[slot].info.stale = false;
            memory_[slot].info.ageMs = 0;
            memory_[slot].lastSeenMs = playerListNowMs();
        }
    }
}

// Appends remembered players that are gone from the live list, marked stale.
void PlayerList::addStale(unsigned long long nowMs) {
    for (int m = 0; m < memoryCount_ && list_.count < NearbyPlayers::kMax; ++m) {
        const Memory& mem = memory_[m];
        if (mem.info.nameLen <= 0) continue;
        if (nowMs - mem.lastSeenMs > kStaleKeepMs) continue;  // too old - forget it
        bool stillLive = false;
        for (int i = 0; i < list_.count; ++i) {
            const PlayerInfo& p = list_.players[i];
            if (p.nameLen == mem.info.nameLen) {
                bool same = true;
                for (int k = 0; k < p.nameLen; ++k)
                    if (p.name[k] != mem.info.name[k]) { same = false; break; }
                if (same) { stillLive = true; break; }
            }
        }
        if (stillLive) continue;
        PlayerInfo& out = list_.players[list_.count++];
        out = mem.info;
        out.stale = true;
        out.remote = true;
        out.ageMs = static_cast<unsigned>(nowMs - mem.lastSeenMs);
    }
}

int PlayerList::update(JavaBridge& bridge) {
    list_ = NearbyPlayers();
    JNIEnv* env = bridge.env();
    if (env == nullptr) {
        snprintf(source_, sizeof(source_), "no JNIEnv");
        return 0;
    }
    if (env->PushLocalFrame(96) != JNI_OK) {
        clearException(env);
        snprintf(source_, sizeof(source_), "local frame");
        return 0;
    }

    // 1. the local player first
    jobject local = bridge.localPlayer(env);
    if (local != nullptr) {
        if (bridge.readPlayerObject(env, local, list_.players[list_.count])) {
            list_.hasLocal = true;
            ++list_.count;
        }
    }

    // 2. remote players: the online list, then IsoPlayer.getPlayers(), then the cell
    jobject list = nullptr;
    const char* source = "unavailable";
    if (!probed_) probe(env);
    if (getOnlinePlayers_ != nullptr && globalObjectCls_ != nullptr) {
        list = staticObject(env, globalObjectCls_, getOnlinePlayers_);
        if (list != nullptr) source = "getOnlinePlayers";
    }
    if (list == nullptr) {
        if (playerCls_ == nullptr) playerCls_ = bridge.playerClass();
        if (playerCls_ != nullptr && getPlayers_ == nullptr)
            getPlayers_ = staticMethodOrNull(env, playerCls_, "getPlayers", "()Ljava/util/List;");
        if (getPlayers_ != nullptr) {
            list = staticObject(env, playerCls_, getPlayers_);
            if (list != nullptr) source = "IsoPlayer.getPlayers";
        }
    }
    if (list == nullptr && local != nullptr) {
        // Fallback: every IsoPlayer in the world cell's object list - exactly the
        // players the client receives (its render range).
        if (playerCls_ == nullptr) playerCls_ = bridge.playerClass();
        if (playerCls_ != nullptr && getCell_ == nullptr)
            getCell_ = methodOrNull(env, playerCls_, "getCell", "()Lzombie/iso/IsoCell;");
        if (getCell_ != nullptr) {
            jobject cell = callObject(env, local, getCell_);
            if (cell != nullptr) {
                if (getObjectList_ == nullptr) {
                    const jclass cellCls = env->GetObjectClass(cell);
                    getObjectList_ = methodOrNull(env, cellCls, "getObjectList", "()Ljava/util/ArrayList;");
                    if (getObjectList_ == nullptr)
                        getObjectList_ = methodOrNull(env, cellCls, "getObjectList", "()Ljava/util/List;");
                }
                if (getObjectList_ != nullptr) {
                    list = callObject(env, cell, getObjectList_);
                    if (list != nullptr) source = "cell object list";
                }
            }
        }
    }

    if (list != nullptr && listSize_ != nullptr && listGet_ != nullptr) {
        const int n = listSize(env, list, listSize_);
        const jclass playerCls = bridge.playerClass();
        for (int i = 0; i < n && list_.count < NearbyPlayers::kMax; ++i) {
            jobject element = listGet(env, list, listGet_, i);
            if (element == nullptr) continue;
            if (playerCls == nullptr || !env->IsInstanceOf(element, playerCls)) continue;  // zombies, animals, ...
            if (local != nullptr && env->IsSameObject(element, local)) continue;           // already added
            if (!bridge.readPlayerObject(env, element, list_.players[list_.count])) continue;
            list_.players[list_.count].remote = true;
            ++list_.count;
        }
    }

    snprintf(source_, sizeof(source_), "%s", list != nullptr ? source : (local != nullptr ? "local only" : "none"));

    // 3. remember the live positions and add gone players as stale entries
    const unsigned long long nowMs = playerListNowMs();
    rememberLive();
    addStale(nowMs);

    env->PopLocalFrame(nullptr);
    return list_.count;
}
