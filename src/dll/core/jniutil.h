// Small JNI helpers shared by every game-data module.
//
// Rules the whole DLL follows when talking to the game's JVM:
//   * every lookup is optional - a missing class/member yields null and the
//     Java exception is cleared, so a game update can at worst disable one
//     feature but never crash the game;
//   * classes invisible to FindClass (the game loads its classes with its own
//     class loader) are resolved through the system class loader;
//   * when an exception is swallowed, its text can be captured for the log
//     (exceptionText) - that is the only way to learn from inside the game
//     process WHICH member a game update renamed.
#pragma once
#include <jni.h>

#include <cstdio>
#include <cstddef>

namespace jniutil {

// Clears a pending exception. Returns true when there was one.
inline bool clearException(JNIEnv* env) {
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return true;
    }
    return false;
}

// java.lang.String -> a narrow UTF-8 buffer (never throws out of this helper).
inline void stringToUtf8(JNIEnv* env, jstring js, char* out, size_t cap) {
    if (out == nullptr || cap == 0) return;
    out[0] = '\0';
    if (js == nullptr) return;
    const char* s = env->GetStringUTFChars(js, nullptr);
    if (clearException(env) || s == nullptr) return;
    snprintf(out, cap, "%s", s);
    env->ReleaseStringUTFChars(js, s);
}

// If an exception is pending, writes "ExceptionClass: message" into `out`,
// clears it and returns true. Safe to call with a null `out`.
inline bool exceptionText(JNIEnv* env, char* out, size_t cap) {
    if (!env->ExceptionCheck()) return false;
    if (out != nullptr && cap > 0) out[0] = '\0';
    jthrowable exc = env->ExceptionOccurred();
    env->ExceptionClear();
    if (exc != nullptr && out != nullptr && cap > 0) {
        jclass cls = env->GetObjectClass(exc);
        if (!clearException(env) && cls != nullptr) {
            const jmethodID toString = env->GetMethodID(cls, "toString", "()Ljava/lang/String;");
            if (!clearException(env) && toString != nullptr) {
                const jstring js = static_cast<jstring>(env->CallObjectMethod(exc, toString));
                if (!clearException(env) && js != nullptr) stringToUtf8(env, js, out, cap);
            }
        }
        env->DeleteLocalRef(exc);
    }
    env->ExceptionClear();
    return true;
}

// ClassLoader.getSystemClassLoader().loadClass("a.b.C") - the fallback for FindClass.
inline jclass loadClassWithSystemLoader(JNIEnv* env, const char* slashName) {
    char dotted[160];
    snprintf(dotted, sizeof(dotted), "%s", slashName);
    for (char* p = dotted; *p != '\0'; ++p)
        if (*p == '/') *p = '.';
    const jclass loaderCls = env->FindClass("java/lang/ClassLoader");
    if (clearException(env) || loaderCls == nullptr) return nullptr;
    const jmethodID getLoader =
        env->GetStaticMethodID(loaderCls, "getSystemClassLoader", "()Ljava/lang/ClassLoader;");
    if (clearException(env) || getLoader == nullptr) return nullptr;
    const jobject loader = env->CallStaticObjectMethod(loaderCls, getLoader);
    if (clearException(env) || loader == nullptr) return nullptr;
    const jclass loaderObjCls = env->GetObjectClass(loader);
    const jmethodID loadClass = env->GetMethodID(loaderObjCls, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
    if (clearException(env) || loadClass == nullptr) return nullptr;
    const jstring jname = env->NewStringUTF(dotted);
    if (jname == nullptr || clearException(env)) return nullptr;
    const jobject result = env->CallObjectMethod(loader, loadClass, jname);
    if (clearException(env) || result == nullptr) return nullptr;
    return static_cast<jclass>(result);
}

// Finds a class, keeps it alive with a global reference, remembers it in `out`.
inline bool findClassOrNull(JNIEnv* env, const char* name, jclass& out) {
    if (out != nullptr) return true;
    jclass local = env->FindClass(name);
    if (clearException(env) || local == nullptr) {
        local = loadClassWithSystemLoader(env, name);
        if (clearException(env) || local == nullptr) return false;
    }
    out = static_cast<jclass>(env->NewGlobalRef(local));
    return out != nullptr;
}

inline jmethodID methodOrNull(JNIEnv* env, jclass cls, const char* name, const char* sig) {
    if (cls == nullptr) return nullptr;
    const jmethodID id = env->GetMethodID(cls, name, sig);
    if (clearException(env)) return nullptr;
    return id;
}

inline jmethodID staticMethodOrNull(JNIEnv* env, jclass cls, const char* name, const char* sig) {
    if (cls == nullptr) return nullptr;
    const jmethodID id = env->GetStaticMethodID(cls, name, sig);
    if (clearException(env)) return nullptr;
    return id;
}

inline jfieldID fieldOrNull(JNIEnv* env, jclass cls, const char* name, const char* sig) {
    if (cls == nullptr) return nullptr;
    const jfieldID id = env->GetFieldID(cls, name, sig);
    if (clearException(env)) return nullptr;
    return id;
}

inline jfieldID staticFieldOrNull(JNIEnv* env, jclass cls, const char* name, const char* sig) {
    if (cls == nullptr) return nullptr;
    const jfieldID id = env->GetStaticFieldID(cls, name, sig);
    if (clearException(env)) return nullptr;
    return id;
}

// ---- calls that never leave an exception behind ------------------------------------------------

inline jobject callObject(JNIEnv* env, jobject obj, jmethodID mid) {
    if (obj == nullptr || mid == nullptr) return nullptr;
    jobject r = env->CallObjectMethod(obj, mid);
    if (clearException(env)) return nullptr;
    return r;
}

// One-argument variants (for methods that take an index / an enum / a string).
template <class A>
inline jobject callObjectA(JNIEnv* env, jobject obj, jmethodID mid, A arg) {
    if (obj == nullptr || mid == nullptr) return nullptr;
    jobject r = env->CallObjectMethod(obj, mid, arg);
    if (clearException(env)) return nullptr;
    return r;
}

inline jint callInt(JNIEnv* env, jobject obj, jmethodID mid, jint fallback = 0) {
    if (obj == nullptr || mid == nullptr) return fallback;
    const jint v = env->CallIntMethod(obj, mid);
    return clearException(env) ? fallback : v;
}

inline bool callBoolean(JNIEnv* env, jobject obj, jmethodID mid, bool fallback = false) {
    if (obj == nullptr || mid == nullptr) return fallback;
    const jboolean v = env->CallBooleanMethod(obj, mid);
    return clearException(env) ? fallback : v != JNI_FALSE;
}

inline float callFloat(JNIEnv* env, jobject obj, jmethodID mid, float fallback = 0.0f) {
    if (obj == nullptr || mid == nullptr) return fallback;
    const jfloat v = env->CallFloatMethod(obj, mid);
    return clearException(env) ? fallback : v;
}

// Returns true when the call completed without an exception.
inline bool callVoid(JNIEnv* env, jobject obj, jmethodID mid) {
    if (obj == nullptr || mid == nullptr) return false;
    env->CallVoidMethod(obj, mid);
    return !clearException(env);
}

inline jobject staticObject(JNIEnv* env, jclass cls, jmethodID mid) {
    if (cls == nullptr || mid == nullptr) return nullptr;
    jobject r = env->CallStaticObjectMethod(cls, mid);
    if (clearException(env)) return nullptr;
    return r;
}

inline jobject staticFieldObject(JNIEnv* env, jclass cls, jfieldID fid) {
    if (cls == nullptr || fid == nullptr) return nullptr;
    jobject r = env->GetStaticObjectField(cls, fid);
    if (clearException(env)) return nullptr;
    return r;
}

inline jint staticInt(JNIEnv* env, jclass cls, jfieldID fid, jint fallback = 0) {
    if (cls == nullptr || fid == nullptr) return fallback;
    const jint v = env->GetStaticIntField(cls, fid);
    return clearException(env) ? fallback : v;
}

// ---- boxed values (Build 42 UI getters return Double / Boolean objects) ----------------------

inline bool unboxDouble(JNIEnv* env, jobject boxed, double& out) {
    if (boxed == nullptr) return false;
    const jclass cls = env->GetObjectClass(boxed);
    const jfieldID value = env->GetFieldID(cls, "value", "D");
    if (clearException(env) || value == nullptr) return false;
    out = env->GetDoubleField(boxed, value);
    return !clearException(env);
}

inline bool unboxBoolean(JNIEnv* env, jobject boxed, bool& out) {
    if (boxed == nullptr) return false;
    const jclass cls = env->GetObjectClass(boxed);
    const jfieldID value = env->GetFieldID(cls, "value", "Z");
    if (clearException(env) || value == nullptr) return false;
    out = env->GetBooleanField(boxed, value) != JNI_FALSE;
    return !clearException(env);
}

// obj.getter() returning java.lang.Double / java.lang.Boolean, unboxed.
inline bool boxedDouble(JNIEnv* env, jobject obj, jmethodID getter, double& out) {
    return unboxDouble(env, callObject(env, obj, getter), out);
}

inline bool boxedBoolean(JNIEnv* env, jobject obj, jmethodID getter, bool& out) {
    return unboxBoolean(env, callObject(env, obj, getter), out);
}

// ---- lists -----------------------------------------------------------------------------------------

inline int listSize(JNIEnv* env, jobject list, jmethodID midSize) {
    if (list == nullptr || midSize == nullptr) return 0;
    const jint n = env->CallIntMethod(list, midSize);
    if (clearException(env)) return 0;
    return n > 0 ? static_cast<int>(n) : 0;
}

inline jobject listGet(JNIEnv* env, jobject list, jmethodID midGet, int index) {
    if (list == nullptr || midGet == nullptr) return nullptr;
    const jobject element = env->CallObjectMethod(list, midGet, static_cast<jint>(index));
    if (clearException(env)) return nullptr;
    return element;
}

// java.lang.Class.getName() -> a narrow string (fine for logging).
inline void className(JNIEnv* env, jobject obj, char* out, size_t cap) {
    out[0] = '\0';
    if (obj == nullptr) return;
    const jclass cls = env->GetObjectClass(obj);
    const jmethodID getName = env->GetMethodID(cls, "getName", "()Ljava/lang/String;");
    if (clearException(env) || getName == nullptr) return;
    const jstring js = static_cast<jstring>(env->CallObjectMethod(cls, getName));
    if (clearException(env)) return;
    stringToUtf8(env, js, out, cap);
}

}  // namespace jniutil
