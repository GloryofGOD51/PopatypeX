// Реализация моста к Java-машине игры (описание — в javabridge.h).
#include "javabridge.h"

#include "core/jniutil.h"
#include "core/log.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <initializer_list>

#if defined(_WIN32)
#include <windows.h>
#include <tlhelp32.h>
#else
#include <dlfcn.h>
#endif

namespace {
using namespace jniutil;
}

namespace {

// Текущее время в мс (для ограничения частоты повторных поисков класса).
unsigned long long nowMs() {
    using namespace std::chrono;
    return static_cast<unsigned long long>(
        duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

// Прочитать float: сначала напрямую из поля f, иначе через геттер m.
float readFloat(JNIEnv* env, jobject obj, jfieldID f, jmethodID m) {
    float v = 0.0f;
    if (f) {
        v = env->GetFloatField(obj, f);
    } else if (m) {
        v = env->CallFloatMethod(obj, m);
    }
    clearException(env);
    return v;
}

// Прочитать int: сначала напрямую из поля f, иначе через геттер m.
int readInt(JNIEnv* env, jobject obj, jfieldID f, jmethodID m) {
    int v = 0;
    if (f) {
        v = env->GetIntField(obj, f);
    } else if (m) {
        v = env->CallIntMethod(obj, m);
    }
    clearException(env);
    return v;
}

}  // namespace

// ---------------------------------------------------------------------------------------------
// Поиск Java-машины
// ---------------------------------------------------------------------------------------------

#if defined(_WIN32)
// Найти jvm.dll в процессе игры и достать из неё JNI_GetCreatedJavaVMs.
FnGetCreatedJavaVMs JavaBridge::findGetCreatedJavaVMs() {
    HMODULE jvm = GetModuleHandleW(L"jvm.dll");
    if (!jvm) {
        // Запасной путь: просмотр списка модулей (в необычных лаунчерах имя может отличаться).
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
        if (snap != INVALID_HANDLE_VALUE) {
            MODULEENTRY32W me;
            me.dwSize = sizeof(me);
            for (BOOL ok = Module32FirstW(snap, &me); ok; ok = Module32NextW(snap, &me)) {
                if (_wcsicmp(me.szModule, L"jvm.dll") == 0) {
                    jvm = me.hModule;
                    break;
                }
            }
            CloseHandle(snap);
        }
    }
    if (!jvm) return nullptr;
    const void* proc = reinterpret_cast<const void*>(GetProcAddress(jvm, "JNI_GetCreatedJavaVMs"));
    return reinterpret_cast<FnGetCreatedJavaVMs>(const_cast<void*>(proc));
}
#else
// Не-Windows сборки используются только тестами: Java-машина там загружена с RTLD_GLOBAL
// либо подключена через attachWithVM.
FnGetCreatedJavaVMs JavaBridge::findGetCreatedJavaVMs() {
    void* sym = dlsym(RTLD_DEFAULT, "JNI_GetCreatedJavaVMs");
    return reinterpret_cast<FnGetCreatedJavaVMs>(sym);
}
#endif

// Подключиться к Java-машине, которую игра уже создала в этом процессе.
bool JavaBridge::attachToVM() {
    if (vm_) return true;
    FnGetCreatedJavaVMs fn = findGetCreatedJavaVMs();
    if (!fn) return false;
    JavaVM* vm = nullptr;
    jsize count = 0;
    const jint rc = fn(&vm, 1, &count);  // «отдай первую из созданных машин»
    if (rc != JNI_OK || count < 1 || !vm) return false;
    vm_ = vm;
    return true;
}

void JavaBridge::fail(const char* what) {
    snprintf(lastError_, sizeof(lastError_), "%s", what);
}

// ---------------------------------------------------------------------------------------------
// Кэш классов, полей и методов
// ---------------------------------------------------------------------------------------------

// Найти класс IsoPlayer и всё, что нужно из него. Повторяется не чаще раза в 2 секунды,
// пока не получится. Возвращает false, если класс или координаты x/y/z недоступны.
bool JavaBridge::ensureCache(JNIEnv* env) {
    if (cacheOk_) return true;

    // Не чаще одного повтора в 2 секунды: отсутствующий класс не должен грузить игру.
    const unsigned long long now = nowMs();
    if (cacheTried_ && now - cacheRetryMs_ < 2000) return false;
    cacheTried_ = true;
    cacheRetryMs_ = now;
    lastError_[0] = '\0';

    // Сбросить результаты прошлой (неудачной) попытки.
    if (playerCls_) env->DeleteGlobalRef(playerCls_);
    if (squareCls_) env->DeleteGlobalRef(squareCls_);
    playerCls_ = squareCls_ = nullptr;
    midGetInstance_ = nullptr;
    fidInstance_ = fidPlayers_ = nullptr;
    fidX_ = fidY_ = fidZ_ = nullptr;
    midGetX_ = midGetY_ = midGetZ_ = nullptr;
    fidSquare_ = nullptr;
    midGetSquare_ = nullptr;
    fidSqX_ = fidSqY_ = fidSqZ_ = nullptr;
    midSqX_ = midSqY_ = midSqZ_ = nullptr;
    midName_ = nullptr;

    // --- zombie.characters.IsoPlayer -----------------------------------------------------------
    jclass local = env->FindClass("zombie/characters/IsoPlayer");
    if (clearException(env)) {
        // FindClass не видит классы игры (они загружены её собственным загрузчиком) —
        // ищем через системный загрузчик.
        local = loadClassWithSystemLoader(env, "zombie.characters.IsoPlayer");
        if (!local) {
            char why[160] = "";
            jniutil::exceptionText(env, why, sizeof(why));  // например, NoClassDefFoundError
            fail("class zombie.characters.IsoPlayer not found");
            if (!cacheTriedLogged_) {
                cacheTriedLogged_ = true;
                pzlog::printf("jni: IsoPlayer not found (%s) - a game update may have renamed it", why[0] ? why : "no detail");
            }
            return false;
        }
        if (!cacheTriedLogged_) {
            cacheTriedLogged_ = true;
            pzlog::printf("jni: FindClass does not see the game classes, using the system class loader");
        }
    }
    playerCls_ = static_cast<jclass>(env->NewGlobalRef(local));  // глобальная ссылка — класс «живёт» дальше
    if (!playerCls_) {
        clearException(env);
        fail("NewGlobalRef(IsoPlayer) failed");
        return false;
    }

    // Способы получить объект игрока (каждый кадр пробуются в этом порядке).
    midGetInstance_ = env->GetStaticMethodID(playerCls_, "getInstance", "()Lzombie/characters/IsoPlayer;");
    if (clearException(env)) midGetInstance_ = nullptr;
    fidInstance_ = env->GetStaticFieldID(playerCls_, "instance", "Lzombie/characters/IsoPlayer;");
    clearException(env);
    fidPlayers_ = env->GetStaticFieldID(playerCls_, "players", "[Lzombie/characters/IsoPlayer;");
    clearException(env);

    // Координаты (объявлены в родительском классе zombie.iso.IsoMovingObject, IsoPlayer их наследует).
    fidX_ = env->GetFieldID(playerCls_, "x", "F");
    clearException(env);
    fidY_ = env->GetFieldID(playerCls_, "y", "F");
    clearException(env);
    fidZ_ = env->GetFieldID(playerCls_, "z", "F");
    clearException(env);
    midGetX_ = env->GetMethodID(playerCls_, "getX", "()F");
    clearException(env);
    midGetY_ = env->GetMethodID(playerCls_, "getY", "()F");
    clearException(env);
    midGetZ_ = env->GetMethodID(playerCls_, "getZ", "()F");
    clearException(env);

    // Клетка сетки (необязательно).
    fidSquare_ = env->GetFieldID(playerCls_, "square", "Lzombie/iso/IsoGridSquare;");
    clearException(env);
    midGetSquare_ = env->GetMethodID(playerCls_, "getSquare", "()Lzombie/iso/IsoGridSquare;");
    clearException(env);
    if (fidSquare_ || midGetSquare_) {
        jclass sq = env->FindClass("zombie/iso/IsoGridSquare");
        if (clearException(env)) {
            sq = loadClassWithSystemLoader(env, "zombie.iso.IsoGridSquare");
            if (clearException(env)) sq = nullptr;
        }
        if (sq) {
            squareCls_ = static_cast<jclass>(env->NewGlobalRef(sq));
            if (clearException(env)) squareCls_ = nullptr;
        }
        if (squareCls_) {
            fidSqX_ = env->GetFieldID(squareCls_, "x", "I");
            clearException(env);
            fidSqY_ = env->GetFieldID(squareCls_, "y", "I");
            clearException(env);
            fidSqZ_ = env->GetFieldID(squareCls_, "z", "I");
            clearException(env);
            midSqX_ = env->GetMethodID(squareCls_, "getX", "()I");
            clearException(env);
            midSqY_ = env->GetMethodID(squareCls_, "getY", "()I");
            clearException(env);
            midSqZ_ = env->GetMethodID(squareCls_, "getZ", "()I");
            clearException(env);
        }
    }

    // Имя игрока (необязательно): первый из методов, который есть в этой сборке игры.
    for (const char* m : {"getUsername", "getFullName", "getDisplayName"}) {
        midName_ = env->GetMethodID(playerCls_, m, "()Ljava/lang/String;");
        if (!clearException(env)) break;
        midName_ = nullptr;
    }

    const bool haveX = fidX_ || midGetX_;
    const bool haveY = fidY_ || midGetY_;
    const bool haveZ = fidZ_ || midGetZ_;
    cacheOk_ = playerCls_ && haveX && haveY && haveZ;  // без координат мост бесполезен
    if (!cacheOk_) fail("IsoPlayer position fields x/y/z not found");
    return cacheOk_;
}

// ---------------------------------------------------------------------------------------------
// Чтение игрока
// ---------------------------------------------------------------------------------------------

// Прочитать локального игрока в out.
bool JavaBridge::readPlayer(PlayerInfo& out) {
    out = PlayerInfo();
    if (!vm_) {
        fail("Java VM not attached");
        return false;
    }
    lastError_[0] = '\0';  // успешный вызов не должен показывать старую ошибку

    // Получить JNIEnv этого потока. Поток отрисовки игры — Java-поток, поэтому
    // подключение нужно только «чужим» потокам (например, тестам).
    JNIEnv* env = nullptr;
    jint rc = vm_->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
    const bool detachAfter = (rc == JNI_EDETACHED);
    if (detachAfter) {
        rc = vm_->AttachCurrentThreadAsDaemon(reinterpret_cast<void**>(&env), nullptr);
        if (rc != JNI_OK || !env) {
            fail("AttachCurrentThreadAsDaemon failed");
            return false;
        }
    } else if (rc != JNI_OK || !env) {
        fail("GetEnv failed");
        return false;
    }

    bool ok = false;
    if (env->PushLocalFrame(32) == JNI_OK) {
        jobject player = localPlayer(env);
        if (player) {
            ok = readPlayerObject(env, player, out);
        } else {
            fail("no local player (main menu?)");  // по этой строке app.cpp узнаёт «нет игрока»
        }
        env->PopLocalFrame(nullptr);  // освобождает все локальные ссылки, созданные выше
    } else {
        clearException(env);
        fail("PushLocalFrame failed");
    }

    if (detachAfter) vm_->DetachCurrentThread();  // «чужой» поток отключаем обратно
    return ok;
}

// JNIEnv текущего потока (только если поток уже подключён к Java-машине).
JNIEnv* JavaBridge::env() {
    if (!vm_) return nullptr;
    JNIEnv* e = nullptr;
    return (vm_->GetEnv(reinterpret_cast<void**>(&e), JNI_VERSION_1_6) == JNI_OK && e) ? e : nullptr;
}

// Объект локального игрока. Три способа по порядку: getInstance(), поле instance,
// первый элемент массива players. nullptr — в главном меню / при загрузке.
jobject JavaBridge::localPlayer(JNIEnv* env) {
    if (!ensureCache(env)) return nullptr;
    jobject player = nullptr;
    if (midGetInstance_) {
        player = env->CallStaticObjectMethod(playerCls_, midGetInstance_);
        if (clearException(env)) player = nullptr;
    }
    if (!player && fidInstance_) {
        player = env->GetStaticObjectField(playerCls_, fidInstance_);
        if (clearException(env)) player = nullptr;
    }
    if (!player && fidPlayers_) {
        auto players = static_cast<jobjectArray>(env->GetStaticObjectField(playerCls_, fidPlayers_));
        if (!clearException(env) && players && env->GetArrayLength(players) > 0) {
            player = env->GetObjectArrayElement(players, 0);
        }
        clearException(env);
    }
    return player;
}

// Прочитать координаты, клетку и имя из объекта игрока (своего или чужого).
bool JavaBridge::readPlayerObject(JNIEnv* env, jobject player, PlayerInfo& out) {
    if (!ensureCache(env)) return false;
    if (!player) return false;
    out.valid = true;
    out.x = readFloat(env, player, fidX_, midGetX_);
    out.y = readFloat(env, player, fidY_, midGetY_);
    out.z = readFloat(env, player, fidZ_, midGetZ_);

    // --- клетка сетки (необязательно) ------------------------------------------------------------
    if (squareCls_) {
        jobject square = nullptr;
        if (fidSquare_) {
            square = env->GetObjectField(player, fidSquare_);
            if (clearException(env)) square = nullptr;
        }
        if (!square && midGetSquare_) {
            square = env->CallObjectMethod(player, midGetSquare_);
            if (clearException(env)) square = nullptr;
        }
        if (square) {
            out.hasSquare = true;
            out.sqX = readInt(env, square, fidSqX_, midSqX_);
            out.sqY = readInt(env, square, fidSqY_, midSqY_);
            out.sqZ = readInt(env, square, fidSqZ_, midSqZ_);
        }
    }

    // --- имя (необязательно): строка Java (UTF-16) -> массив кодовых символов ---------------------
    if (midName_) {
        auto js = static_cast<jstring>(env->CallObjectMethod(player, midName_));
        if (!clearException(env) && js) {
            const jchar* chars = env->GetStringChars(js, nullptr);
            if (!clearException(env) && chars) {
                const jsize len = env->GetStringLength(js);
                int n = 0;
                for (jsize i = 0; i < len && n < PlayerInfo::kNameMax - 1;) {
                    uint32_t cp = chars[i++];
                    if (cp >= 0xD800 && cp <= 0xDBFF && i < len) {  // UTF-16: редкий символ занимает две ячейки
                        const uint32_t lo = chars[i];
                        if (lo >= 0xDC00 && lo <= 0xDFFF) {
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                            ++i;
                        }
                    }
                    out.name[n++] = cp;
                }
                out.nameLen = n;
            }
            if (chars) env->ReleaseStringChars(js, chars);
        }
    }
    return true;
}
