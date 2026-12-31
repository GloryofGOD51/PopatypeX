// Реализация списка игроков (описание — в playerlist.h).
#include "game/playerlist.h"

#include <cstdio>

#include "core/jniutil.h"

using namespace jniutil;

// Найти классы и методы для источников 1 и 2.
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
    // getCell_/getObjectList_ ищутся лениво в update(): они ищутся на реальных объектах
    // игрока/клетки, которые появляются только когда игра запущена.
}

// Заполнить memory_[] по живым записям list_ (локальный игрок не запоминается:
// пока он существует, он всегда «живой»). Игрок узнавается по имени.
void PlayerList::rememberLive() {
    for (int i = 0; i < list_.count; ++i) {
        const PlayerInfo& p = list_.players[i];
        if (!p.remote || p.nameLen <= 0) continue;  // запоминаем только именованных удалённых игроков
        int slot = -1;
        for (int m = 0; m < memoryCount_; ++m) {
            if (memory_[m].info.nameLen == p.nameLen) {
                bool same = true;
                for (int k = 0; k < p.nameLen; ++k)
                    if (memory_[m].info.name[k] != p.name[k]) { same = false; break; }
                if (same) { slot = m; break; }
            }
        }
        if (slot < 0 && memoryCount_ < NearbyPlayers::kMax) slot = memoryCount_++;  // новый игрок
        if (slot >= 0) {
            memory_[slot].info = p;
            memory_[slot].info.stale = false;
            memory_[slot].info.ageMs = 0;
            memory_[slot].lastSeenMs = playerListNowMs();
        }
    }
}

// Добавить в конец списка игроков, которых уже нет среди живых, пометив их устаревшими.
void PlayerList::addStale(unsigned long long nowMs) {
    for (int m = 0; m < memoryCount_ && list_.count < NearbyPlayers::kMax; ++m) {
        const Memory& mem = memory_[m];
        if (mem.info.nameLen <= 0) continue;
        if (nowMs - mem.lastSeenMs > kStaleKeepMs) continue;  // слишком старо — забываем
        bool stillLive = false;  // не появился ли снова среди живых?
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

// Обновить список на текущий кадр.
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

    // 1. Сначала локальный игрок (он всегда первый в списке).
    jobject local = bridge.localPlayer(env);
    if (local != nullptr) {
        if (bridge.readPlayerObject(env, local, list_.players[list_.count])) {
            list_.hasLocal = true;
            ++list_.count;
        }
    }

    // 2. Удалённые игроки: сетевой список, затем IsoPlayer.getPlayers(), затем клетка мира.
    jobject list = nullptr;
    const char* source = "unavailable";
    if (!probed_) probe(env);
    if (getOnlinePlayers_ != nullptr && globalObjectCls_ != nullptr) {
        list = staticObject(env, globalObjectCls_, getOnlinePlayers_);  // источник 1
        if (list != nullptr) source = "getOnlinePlayers";
    }
    if (list == nullptr) {
        if (playerCls_ == nullptr) playerCls_ = bridge.playerClass();
        if (playerCls_ != nullptr && getPlayers_ == nullptr)
            getPlayers_ = staticMethodOrNull(env, playerCls_, "getPlayers", "()Ljava/util/List;");
        if (getPlayers_ != nullptr) {
            list = staticObject(env, playerCls_, getPlayers_);  // источник 2
            if (list != nullptr) source = "IsoPlayer.getPlayers";
        }
    }
    if (list == nullptr && local != nullptr) {
        // Запасной путь (источник 3): все IsoPlayer из списка объектов клетки мира —
        // ровно те игроки, которых клиент получает (его зона отрисовки).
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

    // Пройти по списку и добавить каждого игрока (кроме локального).
    if (list != nullptr && listSize_ != nullptr && listGet_ != nullptr) {
        const int n = listSize(env, list, listSize_);
        const jclass playerCls = bridge.playerClass();
        for (int i = 0; i < n && list_.count < NearbyPlayers::kMax; ++i) {
            jobject element = listGet(env, list, listGet_, i);
            if (element == nullptr) continue;
            if (playerCls == nullptr || !env->IsInstanceOf(element, playerCls)) continue;  // зомби, животные и прочее
            if (local != nullptr && env->IsSameObject(element, local)) continue;           // уже добавлен
            if (!bridge.readPlayerObject(env, element, list_.players[list_.count])) continue;
            list_.players[list_.count].remote = true;
            ++list_.count;
        }
    }

    snprintf(source_, sizeof(source_), "%s", list != nullptr ? source : (local != nullptr ? "local only" : "none"));

    // 3. Запомнить живые позиции и добавить ушедших игроков как устаревшие записи.
    const unsigned long long nowMs = playerListNowMs();
    rememberLive();
    addStale(nowMs);

    env->PopLocalFrame(nullptr);
    return list_.count;
}
