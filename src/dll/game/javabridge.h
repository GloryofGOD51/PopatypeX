// Читает координаты локального игрока из работающей Java-машины Project Zomboid через JNI.
//
// Project Zomboid (Build 41/42) — это Java-приложение: ProjectZomboid64.exe создаёт
// Java-машину (JVM) внутри своего процесса (jvm.dll). Каждый кадр мы спрашиваем машину о
// текущем IsoPlayer и читаем его открытые поля — ровно то же, что сделал бы мод на
// Lua/Java:
//
//   zombie.characters.IsoPlayer.getInstance()      -> IsoPlayer   (null в главном меню)
//   zombie.iso.IsoMovingObject.x / y / z           -> float       (мировые координаты)
//   zombie.iso.IsoObject.square                    -> IsoGridSquare
//   zombie.iso.IsoGridSquare.x / y / z             -> int         (клетка сетки)
//
// Каждый поиск необязателен и имеет запасной вариант, каждое Java-исключение
// сбрасывается, поэтому другая сборка игры в худшем случае спрячет одну строку
// оверлея, но никогда не уронит игру.
#pragma once
#include <jni.h>

#include <cstddef>
#include <cstdint>

// Что известно об игроке (своём или другом).
struct PlayerInfo {
    static constexpr int kNameMax = 64;  // максимум символов в имени

    bool valid = false;                  // объект IsoPlayer существует (в игре, а не в главном меню)
    bool remote = false;                // это другой (сетевой) игрок, а не локальный
    float x = 0.0f, y = 0.0f, z = 0.0f;  // мировые координаты (в клетках)
    bool hasSquare = false;              // клетка игрока (IsoGridSquare) доступна
    int sqX = 0, sqY = 0, sqZ = 0;       // целочисленная клетка сетки
    uint32_t name[kNameMax] = {};        // имя игрока как набор кодовых символов UTF-32
    int nameLen = 0;
    bool stale = false;                  // запомненная позиция: игрок уже вышел из зоны видимости
    unsigned ageMs = 0;                  // сколько миллисекунд назад позицию видели на самом деле
};

// Тип функции JNI_GetCreatedJavaVMs из jvm.dll (она отдаёт уже созданную Java-машину).
typedef jint(JNICALL* FnGetCreatedJavaVMs)(JavaVM**, jsize, jsize*);

// Мост к Java-машине игры. Вся DLL получает JNIEnv и объект игрока только через него.
class JavaBridge {
public:
    // Находит jvm.dll внутри текущего процесса и возвращает адрес функции
    // JNI_GetCreatedJavaVMs (nullptr, если Java-машина ещё не загружена).
    static FnGetCreatedJavaVMs findGetCreatedJavaVMs();

    // Подключается к уже работающей Java-машине процесса. Можно вызывать повторно.
    bool attachToVM();

    // Для тестов: использовать указатель JavaVM, полученный другим способом
    // (например, из JNI_OnLoad).
    void attachWithVM(JavaVM* vm) { vm_ = vm; }

    bool ready() const { return vm_ != nullptr; }
    const char* lastError() const { return lastError_; }  // текст последней ошибки

    // JNIEnv вызывающего потока либо nullptr, если поток не подключён к Java-машине.
    JNIEnv* env();

    // Читает локального игрока. Можно вызывать из любого потока: поток, не являющийся
    // Java-потоком, на время подключается как поток-«демон».
    // Возвращает false, когда игрока нет (главное меню) или данные не прочитались.
    bool readPlayer(PlayerInfo& out);

    // --- Части, которыми пользуется MapBridge -------------------------------------------------
    // Возвращает объект локального игрока (или nullptr в главном меню); локальная ссылка.
    jobject localPlayer(JNIEnv* env);
    // Читает координаты и имя из конкретного объекта игрока (своего или чужого IsoPlayer).
    bool readPlayerObject(JNIEnv* env, jobject player, PlayerInfo& out);
    // Кэшированный класс zombie.characters.IsoPlayer (нужен для IsInstanceOf).
    jclass playerClass() const { return playerCls_; }

private:
    bool ensureCache(JNIEnv* env);  // найти классы, поля и методы (один раз)
    void fail(const char* what);    // запомнить текст ошибки

    JavaVM* vm_ = nullptr;

    // Кэш найденного (глобальные ссылки держат классы «живыми»; идентификаторы не меняются).
    bool cacheOk_ = false;           // кэш готов
    bool cacheTried_ = false;        // поиск уже пытались выполнить
    bool cacheTriedLogged_ = false;  // строка «класс не найден» пишется в журнал один раз
    unsigned long long cacheRetryMs_ = 0;  // когда была последняя попытка (повтор — раз в 2 секунды)

    jclass playerCls_ = nullptr;  // zombie.characters.IsoPlayer
    jclass squareCls_ = nullptr;  // zombie.iso.IsoGridSquare
    jmethodID midGetInstance_ = nullptr;   // IsoPlayer.getInstance()
    jfieldID fidInstance_ = nullptr;       // IsoPlayer.instance
    jfieldID fidPlayers_ = nullptr;        // IsoPlayer.players (массив)
    jfieldID fidX_ = nullptr, fidY_ = nullptr, fidZ_ = nullptr;          // поля-координаты (float)
    jmethodID midGetX_ = nullptr, midGetY_ = nullptr, midGetZ_ = nullptr;  // геттеры координат (запасной путь)
    jfieldID fidSquare_ = nullptr;         // поле square
    jmethodID midGetSquare_ = nullptr;     // getSquare()
    jfieldID fidSqX_ = nullptr, fidSqY_ = nullptr, fidSqZ_ = nullptr;     // поля клетки (int)
    jmethodID midSqX_ = nullptr, midSqY_ = nullptr, midSqZ_ = nullptr;    // геттеры клетки (запасной путь)
    jmethodID midName_ = nullptr;          // метод, возвращающий имя игрока

    char lastError_[160] = {};
};
