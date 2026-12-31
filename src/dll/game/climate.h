// Вкладка SAFE: «Видимость ночью (полное освещение)» — локальный клиент рисует мир как при
// дневном свете. Персонажа и состояние мира это не меняет.
//
// КАК ЭТО РАБОТАЕТ. Пути идут по порядку, каждый — необязательный: если в сборке игры нет
// нужного метода, код просто переходит к следующему, а игра не падает.
//
//   1. КЛИМАТ. В Build 42.23 каждое значение климата — ClimateManager.ClimateFloat из СЛОЁВ:
//         internal (симуляция игры) < admin < modded < override  ->  getFinalValue()
//      Итог берётся из самого верхнего ВКЛЮЧЁННОГО слоя, поэтому чтобы значение держалось,
//      нужен собственный слой:
//         ClimateFloat f = ClimateManager.getInstance().getClimateFloat(ClimateManager.FLOAT_DAYLIGHT_STRENGTH);
//         f.setOverride(1.0f, 0.0f); f.setEnableOverride(true);
//      Слои пробуются по порядку (override, modded, admin), каждый ПРОВЕРЯЕТСЯ через
//      getFinalValue(). Записываются ЧЕТЫРЕ значения:
//         FLOAT_DAYLIGHT_STRENGTH -> 1.0   дневной свет на максимум
//         FLOAT_NIGHT_STRENGTH     -> 0.0   сила ночи в ноль
//         FLOAT_AMBIENT            -> 1.0   фоновая освещённость неосвещённых мест на максимум
//         FLOAT_GLOBAL_LIGHT_INTENSITY -> 1.0
//      Номера значений читаются из статических полей ClimateManager один раз; чего в сборке
//      нет — пропускается.
//
//   2. ПОВТОР КАЖДЫЙ КАДР. Слой, прошедший проверку, не берётся на веру: дополнительно
//      проверяются «плоские» геттеры (getDayLightStrength, getNightStrength, getAmbient,
//      getGlobalLightIntensity) — то, что вероятнее всего читает РЕНДЕРЕР. Если хоть один
//      остаётся тёмным, maintain() раз в кадр заново записывает все ручки (старые сеттеры
//      и setFinalValue у ClimateFloat). Кроме того, раз в полсекунды проверяется, что слой
//      всё ещё на месте: игра может сбросить его (например, при загрузке мира).
//
//   3. ЛИЧНЫЙ ИСТОЧНИК СВЕТА (запасной путь, как в моде Darkvision). Значения климата могут
//      поменяться, а клетка под игроком — остаться тёмной: в Build 42 свет считается по
//      клеткам и кэшируется. Поэтому после включения DLL около 2,5 секунды следит за уровнем
//      света клетки под игроком (IsoGridSquare.getLightLevel). Если он так и не поднялся —
//      в клетку игрока добавляется источник света (IsoCell.addLamppost), который следует за
//      персонажем и виден только на этом клиенте. При выключении источник снимается
//      (IsoCell.removeLamppost); при смене клетки или перезагрузке чанка создаётся заново.
//
//   Прочие запасные пути: собственный чит игры ALWAYS_DAY (setAlwaysDayCheat; требует права
//   на читы), затем старый метод setDayLightStrength с повтором каждый кадр.
//
// ДИАГНОСТИКА. При каждом включении и выключении в журнал пишутся значения: getAmbient(),
// getGlobalLightIntensity(), getDayLightStrength(), сила ночи и уровень света клетки под
// игроком (IsoGridSquare.getLightLevel) — до и после. Затем — несколько замеров во время
// наблюдения. Ищите в журнале строки «climate:»: они показывают, какой путь сработал.
#pragma once
#include <jni.h>

#include "game/javabridge.h"

// Результат переключения освещения: Ok — получилось; NoPlayer — персонажа нет;
// Unavailable — в этой сборке нет API климата; Failed — не вышло по другой причине.
enum class ClimateResult { Ok, NoPlayer, Unavailable, Failed };

class FullBright {
public:
    // Радиус (в клетках) личного источника света: светится круг такого радиуса вокруг персонажа.
    static constexpr int kLightRadius = 10;
    // Сколько значений климата записываем (дневной свет, сила ночи, ambient, общий свет).
    static constexpr int kFloatCount = 4;

    // Включает или выключает «всегда дневной свет». В note пишется, какой путь выбран.
    ClimateResult setEnabled(JavaBridge& bridge, bool on, char* note, size_t noteCap);
    bool enabled() const { return on_; }
    // True, пока освещение включено: maintain() вызывается каждый кадр (проверка слоя климата,
    // наблюдение за клеткой игрока, личный источник света, повтор значений).
    bool needsPerFrame() const { return on_; }
    // True, когда значения климата переписываются каждый кадр (рендер не видит слоёв).
    bool hammersPerFrame() const { return on_ && perFrame_; }
    // True, когда личный источник света добавлен в клетку игрока.
    bool lightSourceActive() const { return light_ != nullptr; }

    // Кадровая работа (вызывать каждый кадр, пока needsPerFrame()).
    // nowMs — текущее время в мс; 0 — взять с системных часов. Тесты передают своё время.
    void maintain(JavaBridge& bridge, unsigned long long nowMs = 0);
    // Путь, выбранный последним успешным setEnabled() (для журнала).
    const char* pathNote() const;

private:
    // Каким способом включено освещение.
    enum class Path { None, Override, Modded, Admin, AlwaysDayCheat, LegacySetter };
    // Результат попытки прочитать свет клетки под игроком.
    enum class LightRead { Ok, NoPlayer, NoSquare, NoApi };
    // Значения для журнала «до / после»; -1 — значения нет в этой сборке.
    struct Snapshot {
        float daylight = -1.0f, night = -1.0f, ambient = -1.0f, globalLight = -1.0f;
        float squareLight = -1.0f, r = -1.0f, g = -1.0f, b = -1.0f;
    };

    bool probe(JNIEnv* env);  // найти классы и методы климата (один раз)
    // Записывает цели всех значений в один слой: сначала значения, затем флаг включения слоя.
    // `inter` — второй аргумент setOverride.
    bool writeLayer(JNIEnv* env, jobject climate, int layer, bool on, float inter);
    // True, когда все доступные значения climate достигли целей (проверка через getFinalValue).
    bool verify(JNIEnv* env, jobject climate);
    // True, когда «плоские» геттеры (их вероятнее всего читает рендерер) показывают цели.
    bool rendererBright(JNIEnv* env, jobject climate);
    // Покадровый повтор: записать цели всеми способами сразу.
    void hammer(JNIEnv* env, jobject climate);
    int floatId(JNIEnv* env, int i) const;                 // номер значения климата (-1 — нет в сборке)
    jobject climateFloat(JNIEnv* env, jobject climate, int i);  // ClimateFloat по номеру из таблицы
    int layerOf(Path path) const;                         // номер слоя для пути Override/Modded/Admin

    // Диагностика: значения «до / после» и свет клетки под игроком (уровень 0..1 и цвет света
    // клетки rgb); -1 — значения нет в этой сборке.
    void readSnapshot(JavaBridge& bridge, JNIEnv* env, jobject climate, jobject player, Snapshot& s);
    void logSnapshot(const char* when, const Snapshot& s);
    LightRead readSquareLight(JavaBridge& bridge, JNIEnv* env, jobject player, float& level, float rgb[3]);
    // Клетка персонажа (целые координаты x, y, z).
    bool playerTile(JavaBridge& bridge, JNIEnv* env, jobject player, int& x, int& y, int& z);

    // Наблюдение после включения: светлеет ли клетка игрока от климата. Решает, нужен ли источник.
    void observe(JavaBridge& bridge, JNIEnv* env, jobject player, unsigned long long now);
    // Личный источник света: создать (если нужно) и подвинуть за игроком. False — не получилось.
    bool ensureLight(JavaBridge& bridge, JNIEnv* env, jobject player, unsigned long long now);
    // Снять источник света. reason — текст для журнала (nullptr — писать в журнал не нужно).
    void dropLight(JNIEnv* env, const char* reason);

    bool probed_ = false;      // probe() уже выполнялся
    bool on_ = false;          // освещение включено
    bool perFrame_ = false;    // пока установлен, значения климата переписываются каждый кадр
    Path path_ = Path::None;   // каким путём включено
    float layerInter_ = 0.0f;  // второй аргумент setOverride у включённого слоя

    jclass climateCls_ = nullptr;        // zombie.iso.weather.ClimateManager
    jclass climateFloatCls_ = nullptr;   // ClimateManager$ClimateFloat
    jmethodID getInstance_ = nullptr, getClimateFloat_ = nullptr;
    jfieldID floatId_[kFloatCount] = {};  // FLOAT_DAYLIGHT_STRENGTH, FLOAT_NIGHT_STRENGTH, FLOAT_AMBIENT, FLOAT_GLOBAL_LIGHT_INTENSITY
    jmethodID setOverride_ = nullptr, setEnableOverride_ = nullptr;       // слой override
    jmethodID setModdedValue_ = nullptr, setEnableModded_ = nullptr;      // слой modded
    jmethodID setAdminValue_ = nullptr, setEnableAdmin_ = nullptr;        // слой admin
    jmethodID getFinalValue_ = nullptr;
    jmethodID setFinalValue_ = nullptr;                    // ClimateFloat.setFinalValue («молоток» покадрового повтора)
    jmethodID setDayLight_ = nullptr, getDayLight_ = nullptr;  // старые методы дневного света
    jmethodID setNight_ = nullptr, getNight_ = nullptr;    // ClimateManager.setNightStrength / getNightStrength
    jmethodID setAmbient_ = nullptr, getAmbient_ = nullptr;       // ClimateManager.setAmbient / getAmbient
    jmethodID getGlobalLight_ = nullptr;                         // ClimateManager.getGlobalLightIntensity
    jmethodID setAlwaysDay_ = nullptr, isAlwaysDay_ = nullptr; // IsoGameCharacter.setAlwaysDayCheat

    // Диагностика: клетка под игроком и её свет (ищутся лениво, при первом обращении).
    bool lightProbed_ = false;
    bool lightApiMissing_ = false;     // в этой сборке нет IsoGridSquare.getLightLevel
    jmethodID getPlayerIndex_ = nullptr, getSquare_ = nullptr;  // IsoPlayer.getPlayerIndex / getSquare
    jfieldID squareField_ = nullptr;
    jmethodID getLightLevel_ = nullptr, getLightInfo_ = nullptr;  // IsoGridSquare.getLightLevel / getLightInfo
    jmethodID colorGetR_ = nullptr, colorGetG_ = nullptr, colorGetB_ = nullptr;  // ColorInfo.getR / getG / getB
    jfieldID playerX_ = nullptr, playerY_ = nullptr, playerZ_ = nullptr;          // координаты персонажа
    jmethodID playerGetX_ = nullptr, playerGetY_ = nullptr, playerGetZ_ = nullptr;

    // Личный источник света (ищется лениво, когда он понадобился).
    bool lampProbed_ = false;
    bool lampAvailable_ = true;        // в этой сборке есть и добавить, и снять источник
    bool lampUnavailableLogged_ = false;
    jclass lightCls_ = nullptr;        // zombie.iso.IsoLightSource (для запасного способа создания)
    jmethodID lightCtor_ = nullptr;
    jmethodID getCell_ = nullptr;      // IsoPlayer.getCell
    jmethodID addLamppost_ = nullptr, addLamppostObj_ = nullptr, removeLamppost_ = nullptr;  // IsoCell.*
    jmethodID getLampposts_ = nullptr; // IsoCell.getLamppostPositions
    jmethodID contains_ = nullptr;     // java.util.Collection.contains
    jmethodID lightSetX_ = nullptr, lightSetY_ = nullptr, lightSetZ_ = nullptr;  // IsoLightSource.setX / setY / setZ
    jobject light_ = nullptr;          // наш IsoLightSource (глобальная ссылка)
    jobject lightCell_ = nullptr;      // клетка, в которую он добавлен (глобальная ссылка)
    int lightX_ = 0, lightY_ = 0, lightZ_ = 0;  // где он сейчас стоит
    unsigned lightCreates_ = 0;        // сколько раз создан (для ограничения записей в журнале)
    unsigned lightFailures_ = 0;       // сколько раз создать не удалось (для ограничения записей)
    unsigned long long lightCheckMs_ = 0;  // когда последний раз проверяли, что он в списке клетки
    unsigned long long lightTryMs_ = 0;    // когда последний раз создать не удалось (повтор — раз в секунду)

    // Наблюдение после включения и проверки слоя.
    bool decided_ = false;             // решение о личном источнике света принято
    bool lightWanted_ = false;         // клетка не посветлела — нужен личный источник света
    float maxSquareLight_ = -1.0f;     // самый высокий уровень света клетки за время наблюдения
    unsigned long long observeStartMs_ = 0, observeLastMs_ = 0;  // начало наблюдения и последний замер в журнале
    unsigned long long layerCheckMs_ = 0;  // когда последний раз проверяли слой
    unsigned layerReapplies_ = 0;      // сколько раз слой пришлось восстановить
    unsigned long long darkCheckMs_ = 0;   // когда последний раз проверяли, не потемнела ли клетка
    unsigned darkChecks_ = 0;          // сколько проверок подряд клетка была тёмной
};
