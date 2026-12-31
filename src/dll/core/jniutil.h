// Небольшие помощники для JNI (Java Native Interface) — через них ВСЕ модули данных
// игры (src/dll/game/*) общаются с Java-кодом Project Zomboid.
//
// ПРАВИЛА, КОТОРЫХ ПРИДЕРЖИВАЕТСЯ ВСЯ DLL ПРИ РАБОТЕ С JAVA-МАШИНОЙ ИГРЫ:
//   * каждый поиск класса или метода необязателен: если класса/метода нет, помощник
//     возвращает nullptr и Java-исключение сбрасывается. Поэтому обновление игры в
//     худшем случае отключает одну функцию, но никогда не роняет игру;
//   * классы, которые не находит FindClass (игра загружает свои классы собственным
//     загрузчиком), разыскиваются через системный загрузчик классов;
//   * когда исключение «проглатывается», его текст можно сохранить для журнала
//     (exceptionText) — это единственный способ узнать изнутри процесса игры, какой
//     именно член класса переименовали в обновлении игры.
//
// КАК ИЗ C++ ВЫЗВАТЬ МЕТОД ИГРЫ (шаблон, по которому написаны все модули game/):
//     1. Один раз при первом обращении (обычно в функции probe()):
//          findClassOrNull(env, "zombie/iso/weather/ClimateManager", cls);   // класс
//          mid = methodOrNull(env, cls, "getDayLightStrength", "()F");        // метод
//     2. Затем в любом кадре:
//          const float v = callFloat(env, climate, mid, 0.0f);  // 0.0f — значение, если не удалось
//     3. Статический метод (без объекта): staticMethodOrNull(...) + CallStaticObjectMethod,
//        поле: fieldOrNull / staticFieldOrNull.
// Строка вида "()F" — это JNI-сигнатура: в скобках типы аргументов, затем тип результата.
//     Z boolean, B byte, C char, S short, I int, J long, F float, D double, V «ничего»,
//     L<класс>; — объект (например, Ljava/lang/String;), [ — массив (например, [I — int[]).
// Сигнатуры сверяй по JavaDoc Build 42: https://albion.codeberg.page/PZ-JavaDocs/
#pragma once
#include <jni.h>

#include <cstdio>
#include <cstddef>

namespace jniutil {

// Сбросить «висящее» Java-исключение. Возвращает true, если исключение было.
// ВАЖНО: после любого JNI-вызова, который мог бросить исключение, его нужно сбросить,
// иначе следующий вызов JNI упадёт.
inline bool clearException(JNIEnv* env) {
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return true;
    }
    return false;
}

// java.lang.String -> буфер в UTF-8 (никогда не бросает исключений наружу).
inline void stringToUtf8(JNIEnv* env, jstring js, char* out, size_t cap) {
    if (out == nullptr || cap == 0) return;
    out[0] = '\0';
    if (js == nullptr) return;
    const char* s = env->GetStringUTFChars(js, nullptr);
    if (clearException(env) || s == nullptr) return;
    snprintf(out, cap, "%s", s);
    env->ReleaseStringUTFChars(js, s);  // освободить память, выделенную JVM
}

// Если «висит» исключение — записывает в out текст «КлассИсключения: сообщение»,
// сбрасывает его и возвращает true. out может быть nullptr (тогда только сбрасывает).
inline bool exceptionText(JNIEnv* env, char* out, size_t cap) {
    if (!env->ExceptionCheck()) return false;
    if (out != nullptr && cap > 0) out[0] = '\0';
    jthrowable exc = env->ExceptionOccurred();
    env->ExceptionClear();
    if (exc != nullptr && out != nullptr && cap > 0) {
        // exc.toString() даёт «КлассИсключения: сообщение»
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

// ClassLoader.getSystemClassLoader().loadClass("a.b.C") — запасной путь для FindClass.
inline jclass loadClassWithSystemLoader(JNIEnv* env, const char* slashName) {
    char dotted[160];
    snprintf(dotted, sizeof(dotted), "%s", slashName);
    for (char* p = dotted; *p != '\0'; ++p)
        if (*p == '/') *p = '.';  // JNI пишет классы через «/», loadClass ждёт через «.»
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

// Находит класс, держит его «живым» глобальной ссылкой и запоминает в out.
// Если out уже заполнен — ничего не делает (класс ищут только один раз).
inline bool findClassOrNull(JNIEnv* env, const char* name, jclass& out) {
    if (out != nullptr) return true;
    jclass local = env->FindClass(name);
    if (clearException(env) || local == nullptr) {
        local = loadClassWithSystemLoader(env, name);  // пробуем через системный загрузчик
        if (clearException(env) || local == nullptr) return false;
    }
    out = static_cast<jclass>(env->NewGlobalRef(local));
    return out != nullptr;
}

// Поиск метода объекта (экземпляра) по имени и сигнатуре. Нет метода — nullptr.
inline jmethodID methodOrNull(JNIEnv* env, jclass cls, const char* name, const char* sig) {
    if (cls == nullptr) return nullptr;
    const jmethodID id = env->GetMethodID(cls, name, sig);
    if (clearException(env)) return nullptr;
    return id;
}

// Поиск статического метода (вызывается у класса, а не у объекта).
inline jmethodID staticMethodOrNull(JNIEnv* env, jclass cls, const char* name, const char* sig) {
    if (cls == nullptr) return nullptr;
    const jmethodID id = env->GetStaticMethodID(cls, name, sig);
    if (clearException(env)) return nullptr;
    return id;
}

// Поиск поля объекта.
inline jfieldID fieldOrNull(JNIEnv* env, jclass cls, const char* name, const char* sig) {
    if (cls == nullptr) return nullptr;
    const jfieldID id = env->GetFieldID(cls, name, sig);
    if (clearException(env)) return nullptr;
    return id;
}

// Поиск статического поля класса.
inline jfieldID staticFieldOrNull(JNIEnv* env, jclass cls, const char* name, const char* sig) {
    if (cls == nullptr) return nullptr;
    const jfieldID id = env->GetStaticFieldID(cls, name, sig);
    if (clearException(env)) return nullptr;
    return id;
}

// ---- Вызовы, после которых никогда не остаётся исключения ---------------------------------------
// (если объект/метод равен nullptr или Java бросила исключение, возвращается запасное значение)

// obj.метод() -> объект.
inline jobject callObject(JNIEnv* env, jobject obj, jmethodID mid) {
    if (obj == nullptr || mid == nullptr) return nullptr;
    jobject r = env->CallObjectMethod(obj, mid);
    if (clearException(env)) return nullptr;
    return r;
}

// То же с одним аргументом (для методов, принимающих индекс / enum / строку).
template <class A>
inline jobject callObjectA(JNIEnv* env, jobject obj, jmethodID mid, A arg) {
    if (obj == nullptr || mid == nullptr) return nullptr;
    jobject r = env->CallObjectMethod(obj, mid, arg);
    if (clearException(env)) return nullptr;
    return r;
}

// obj.метод() -> int.
inline jint callInt(JNIEnv* env, jobject obj, jmethodID mid, jint fallback = 0) {
    if (obj == nullptr || mid == nullptr) return fallback;
    const jint v = env->CallIntMethod(obj, mid);
    return clearException(env) ? fallback : v;
}

// obj.метод() -> boolean.
inline bool callBoolean(JNIEnv* env, jobject obj, jmethodID mid, bool fallback = false) {
    if (obj == nullptr || mid == nullptr) return fallback;
    const jboolean v = env->CallBooleanMethod(obj, mid);
    return clearException(env) ? fallback : v != JNI_FALSE;
}

// obj.метод() -> float.
inline float callFloat(JNIEnv* env, jobject obj, jmethodID mid, float fallback = 0.0f) {
    if (obj == nullptr || mid == nullptr) return fallback;
    const jfloat v = env->CallFloatMethod(obj, mid);
    return clearException(env) ? fallback : v;
}

// obj.метод() без результата. Возвращает true, если вызов прошёл без исключения.
inline bool callVoid(JNIEnv* env, jobject obj, jmethodID mid) {
    if (obj == nullptr || mid == nullptr) return false;
    env->CallVoidMethod(obj, mid);
    return !clearException(env);
}

// Класс.статическийМетод() -> объект (например, ClimateManager.getInstance()).
inline jobject staticObject(JNIEnv* env, jclass cls, jmethodID mid) {
    if (cls == nullptr || mid == nullptr) return nullptr;
    jobject r = env->CallStaticObjectMethod(cls, mid);
    if (clearException(env)) return nullptr;
    return r;
}

// Значение статического поля-объекта.
inline jobject staticFieldObject(JNIEnv* env, jclass cls, jfieldID fid) {
    if (cls == nullptr || fid == nullptr) return nullptr;
    jobject r = env->GetStaticObjectField(cls, fid);
    if (clearException(env)) return nullptr;
    return r;
}

// Значение статического int-поля.
inline jint staticInt(JNIEnv* env, jclass cls, jfieldID fid, jint fallback = 0) {
    if (cls == nullptr || fid == nullptr) return fallback;
    const jint v = env->GetStaticIntField(cls, fid);
    return clearException(env) ? fallback : v;
}

// ---- «Упакованные» значения (геттеры интерфейса Build 42 возвращают Double / Boolean) ----------
// В Build 42 геттеры элементов интерфейса возвращают не double/boolean, а объекты
// java.lang.Double / java.lang.Boolean. Эти функции достают число из такого объекта.

inline bool unboxDouble(JNIEnv* env, jobject boxed, double& out) {
    if (boxed == nullptr) return false;
    const jclass cls = env->GetObjectClass(boxed);
    const jfieldID value = env->GetFieldID(cls, "value", "D");  // поле value внутри Double
    if (clearException(env) || value == nullptr) return false;
    out = env->GetDoubleField(boxed, value);
    return !clearException(env);
}

inline bool unboxBoolean(JNIEnv* env, jobject boxed, bool& out) {
    if (boxed == nullptr) return false;
    const jclass cls = env->GetObjectClass(boxed);
    const jfieldID value = env->GetFieldID(cls, "value", "Z");  // поле value внутри Boolean
    if (clearException(env) || value == nullptr) return false;
    out = env->GetBooleanField(boxed, value) != JNI_FALSE;
    return !clearException(env);
}

// obj.getter() возвращает java.lang.Double / java.lang.Boolean — вызвать и распаковать.
inline bool boxedDouble(JNIEnv* env, jobject obj, jmethodID getter, double& out) {
    return unboxDouble(env, callObject(env, obj, getter), out);
}

inline bool boxedBoolean(JNIEnv* env, jobject obj, jmethodID getter, bool& out) {
    return unboxBoolean(env, callObject(env, obj, getter), out);
}

// ---- Списки (java.util.List) ----------------------------------------------------------------------------

// list.size() — длина списка. midSize = метод "size" "()I".
inline int listSize(JNIEnv* env, jobject list, jmethodID midSize) {
    if (list == nullptr || midSize == nullptr) return 0;
    const jint n = env->CallIntMethod(list, midSize);
    if (clearException(env)) return 0;
    return n > 0 ? static_cast<int>(n) : 0;
}

// list.get(index) — элемент списка. midGet = метод "get" "(I)Ljava/lang/Object;".
inline jobject listGet(JNIEnv* env, jobject list, jmethodID midGet, int index) {
    if (list == nullptr || midGet == nullptr) return nullptr;
    const jobject element = env->CallObjectMethod(list, midGet, static_cast<jint>(index));
    if (clearException(env)) return nullptr;
    return element;
}

// java.lang.Class.getName() -> строка (пригодится для журнала: какой класс у объекта).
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
