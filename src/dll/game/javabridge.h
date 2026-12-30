// Reads the local player's coordinates from the running Project Zomboid JVM through JNI.
//
// Project Zomboid (Build 41/42) is a Java application: ProjectZomboid64.exe creates the
// JVM in-process (jvm.dll). Every frame we ask the VM for the current IsoPlayer and
// read its public fields - exactly what a Lua/Java mod would do:
//
//   zombie.characters.IsoPlayer.getInstance()      -> IsoPlayer   (null in the main menu)
//   zombie.iso.IsoMovingObject.x / y / z           -> float       (world coordinates)
//   zombie.iso.IsoObject.square                    -> IsoGridSquare
//   zombie.iso.IsoGridSquare.x / y / z             -> int         (grid cell)
//
// Every lookup is optional with a fallback, every Java exception is cleared, so a
// different game build can at worst hide a line of the overlay but never crash the game.
#pragma once
#include <jni.h>

#include <cstddef>
#include <cstdint>

struct PlayerInfo {
    static constexpr int kNameMax = 64;

    bool valid = false;                  // the IsoPlayer object exists (in game, not main menu)
    bool remote = false;                // a remote (online) player rather than the local one
    float x = 0.0f, y = 0.0f, z = 0.0f;  // world coordinates (tiles)
    bool hasSquare = false;              // the player's IsoGridSquare is available
    int sqX = 0, sqY = 0, sqZ = 0;       // integer grid cell
    uint32_t name[kNameMax] = {};        // player name as UTF-32 code points
    int nameLen = 0;
    bool stale = false;                  // remembered position: the player is gone from range
    unsigned ageMs = 0;                  // how long ago the position was actually seen
};

typedef jint(JNICALL* FnGetCreatedJavaVMs)(JavaVM**, jsize, jsize*);

class JavaBridge {
public:
    // Finds jvm.dll inside the current process and returns the
    // JNI_GetCreatedJavaVMs entry point (nullptr when the JVM is not loaded yet).
    static FnGetCreatedJavaVMs findGetCreatedJavaVMs();

    // Connects to the already running VM of this process. Safe to call repeatedly.
    bool attachToVM();

    // Test hook: use a JavaVM pointer obtained elsewhere (e.g. from JNI_OnLoad).
    void attachWithVM(JavaVM* vm) { vm_ = vm; }

    bool ready() const { return vm_ != nullptr; }
    const char* lastError() const { return lastError_; }

    // JNIEnv of the calling thread, or null when the thread is not attached to the VM.
    JNIEnv* env();

    // Reads the local player. Can be called from any thread: a thread that is not a
    // Java thread is temporarily attached as a daemon thread.
    // Returns false when there is no player (main menu) or the data could not be read.
    bool readPlayer(PlayerInfo& out);

    // --- pieces used by MapBridge (assignment 2) -------------------------------------------
    // Returns the local player object (or null in the main menu); a local reference.
    jobject localPlayer(JNIEnv* env);
    // Reads coordinates/name from a specific player object (local or remote IsoPlayer).
    bool readPlayerObject(JNIEnv* env, jobject player, PlayerInfo& out);
    // The cached zombie.characters.IsoPlayer class (for IsInstanceOf).
    jclass playerClass() const { return playerCls_; }

private:
    bool ensureCache(JNIEnv* env);
    void fail(const char* what);

    JavaVM* vm_ = nullptr;

    // Cached lookups (global references keep the classes alive; IDs never change).
    bool cacheOk_ = false;
    bool cacheTried_ = false;
    bool cacheTriedLogged_ = false;  // the "class not found" line goes to the log once
    unsigned long long cacheRetryMs_ = 0;

    jclass playerCls_ = nullptr;  // zombie.characters.IsoPlayer
    jclass squareCls_ = nullptr;  // zombie.iso.IsoGridSquare
    jmethodID midGetInstance_ = nullptr;
    jfieldID fidInstance_ = nullptr;
    jfieldID fidPlayers_ = nullptr;
    jfieldID fidX_ = nullptr, fidY_ = nullptr, fidZ_ = nullptr;          // float fields
    jmethodID midGetX_ = nullptr, midGetY_ = nullptr, midGetZ_ = nullptr;  // float getters (fallback)
    jfieldID fidSquare_ = nullptr;
    jmethodID midGetSquare_ = nullptr;
    jfieldID fidSqX_ = nullptr, fidSqY_ = nullptr, fidSqZ_ = nullptr;     // int fields
    jmethodID midSqX_ = nullptr, midSqY_ = nullptr, midSqZ_ = nullptr;    // int getters (fallback)
    jmethodID midName_ = nullptr;

    char lastError_[160] = {};
};
