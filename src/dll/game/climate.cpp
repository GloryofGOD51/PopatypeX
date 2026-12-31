// Реализация освещения SAFE (описание и логика путей — в climate.h).
#include "game/climate.h"

#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>

#include "core/jniutil.h"
#include "core/log.h"

using namespace jniutil;

namespace {
// Номера слоёв ClimateFloat и их имена (для сообщений и журнала).
constexpr int kLayerOverride = 0, kLayerModded = 1, kLayerAdmin = 2;
constexpr const char* kLayerNames[3] = {"override", "modded", "admin"};

// Четыре значения климата, которыми управляет полное освещение: имя статического поля
// ClimateManager, в котором лежит номер значения, и цель — куда это значение записывается.
// Порядок — как в описании вверху climate.h (те же четыре).
struct FloatSpec {
    const char* field;
    float target;
};
constexpr FloatSpec kFloats[FullBright::kFloatCount] = {
    {"FLOAT_DAYLIGHT_STRENGTH", 1.0f},          // дневной свет -> максимум
    {"FLOAT_NIGHT_STRENGTH", 0.0f},             // сила ночи -> ноль
    {"FLOAT_AMBIENT", 1.0f},                    // фоновая освещённость -> максимум
    {"FLOAT_GLOBAL_LIGHT_INTENSITY", 1.0f},     // интенсивность общего света -> максимум
};

// Наблюдение за клеткой игрока после включения.
constexpr unsigned long long kObserveEveryMs = 250;   // промежуток между записями в журнале
constexpr unsigned long long kObserveTotalMs = 2500;  // сколько всего следить за клеткой
constexpr float kBrightSquare = 0.7f;   // уровень света клетки, с которым клетка считается светлой
constexpr float kDarkSquare = 0.3f;     // уровень света клетки, с которым клетка считается тёмной
constexpr unsigned kDarkChecks = 3;     // столько проверок подряд в темноте -> нужен источник
constexpr unsigned long long kLightCheckMs = 1000;  // как часто проверять источник и темноту клетки
constexpr unsigned long long kLayerCheckMs = 500;   // как часто проверять, что слой климата на месте
constexpr unsigned kMaxLoggedCreates = 4;           // сколько созданий источника писать в журнал
constexpr unsigned kMaxLoggedFailures = 3;          // сколько неудач создания источника писать в журнал
constexpr unsigned kMaxLoggedReapplies = 3;         // сколько восстановлений слоя писать в журнал

// Текущее время в мс (монотонные часы; нужны только интервалы).
unsigned long long clockMs() {
    using namespace std::chrono;
    return static_cast<unsigned long long>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

// Метод объекта по его классу во время выполнения: работает и тогда, когда FindClass не видит
// классы игры (они загружены её собственным загрузчиком).
jmethodID runtimeMethod(JNIEnv* env, jobject obj, const char* name, const char* sig) {
    if (obj == nullptr) return nullptr;
    const jclass cls = env->GetObjectClass(obj);
    if (clearException(env) || cls == nullptr) return nullptr;
    return methodOrNull(env, cls, name, sig);
}

// Число для строки журнала с двумя знаками; «n/a», если значение неизвестно (-1).
const char* fmtFloat(float v) {
    static char bufs[8][16];  // несколько буферов: в одной строке журнала чисел больше одного
    static int next = 0;
    char* b = bufs[next];
    next = (next + 1) % 8;
    if (v < -0.5f)
        snprintf(b, 16, "n/a");
    else
        snprintf(b, 16, "%.2f", v);
    return b;
}

// Записать текст в строку сообщения меню (если буфер есть).
void setNote(char* note, size_t noteCap, const char* fmt, ...) {
    if (note == nullptr || noteCap == 0) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(note, noteCap, fmt, ap);
    va_end(ap);
}
}  // namespace

// Название пути включения освещения (для журнала).
const char* FullBright::pathNote() const {
    switch (path_) {
        case Path::Override: return "ClimateFloat override";
        case Path::Modded: return "ClimateFloat modded";
        case Path::Admin: return "ClimateFloat admin";
        case Path::AlwaysDayCheat: return "setAlwaysDayCheat";
        case Path::LegacySetter: return "setDayLightStrength (per frame)";
        default: return "none";
    }
}

// Найти класс ClimateManager, ClimateFloat и все нужные методы. Выполняется один раз;
// всё, чего в этой сборке нет, остаётся nullptr, и код ниже просто обходит это.
bool FullBright::probe(JNIEnv* env) {
    if (probed_) return true;
    probed_ = true;
    if (!findClassOrNull(env, "zombie/iso/weather/ClimateManager", climateCls_)) return false;
    getInstance_ = staticMethodOrNull(env, climateCls_, "getInstance", "()Lzombie/iso/weather/ClimateManager;");
    setDayLight_ = methodOrNull(env, climateCls_, "setDayLightStrength", "(F)V");
    getDayLight_ = methodOrNull(env, climateCls_, "getDayLightStrength", "()F");
    setNight_ = methodOrNull(env, climateCls_, "setNightStrength", "(F)V");
    getNight_ = methodOrNull(env, climateCls_, "getNightStrength", "()F");
    setAmbient_ = methodOrNull(env, climateCls_, "setAmbient", "(F)V");
    getAmbient_ = methodOrNull(env, climateCls_, "getAmbient", "()F");
    getGlobalLight_ = methodOrNull(env, climateCls_, "getGlobalLightIntensity", "()F");
    getClimateFloat_ = methodOrNull(env, climateCls_, "getClimateFloat", "(I)Lzombie/iso/weather/ClimateManager$ClimateFloat;");
    if (getClimateFloat_ != nullptr) {
        // Номера значений — статические константы класса; читаем их один раз.
        for (int i = 0; i < kFloatCount; ++i) floatId_[i] = staticFieldOrNull(env, climateCls_, kFloats[i].field, "I");
    }
    if (findClassOrNull(env, "zombie/iso/weather/ClimateManager$ClimateFloat", climateFloatCls_)) {
        setOverride_ = methodOrNull(env, climateFloatCls_, "setOverride", "(FF)V");
        setEnableOverride_ = methodOrNull(env, climateFloatCls_, "setEnableOverride", "(Z)V");
        setModdedValue_ = methodOrNull(env, climateFloatCls_, "setModdedValue", "(F)V");
        setEnableModded_ = methodOrNull(env, climateFloatCls_, "setEnableModded", "(Z)V");
        setAdminValue_ = methodOrNull(env, climateFloatCls_, "setAdminValue", "(F)V");
        setEnableAdmin_ = methodOrNull(env, climateFloatCls_, "setEnableAdmin", "(Z)V");
        getFinalValue_ = methodOrNull(env, climateFloatCls_, "getFinalValue", "()F");
        setFinalValue_ = methodOrNull(env, climateFloatCls_, "setFinalValue", "(F)V");
    }
    pzlog::printf("climate: ClimateManager=%d getClimateFloat=%d daylightId=%d nightId=%d ambientId=%d globalLightId=%d "
                  "ClimateFloat=%d setOverride=%d setModdedValue=%d setAdminValue=%d getFinalValue=%d setFinalValue=%d "
                  "setDayLightStrength=%d setNightStrength=%d setAmbient=%d getAmbient=%d getGlobalLightIntensity=%d",
                  climateCls_ != nullptr, getClimateFloat_ != nullptr, floatId_[0] != nullptr, floatId_[1] != nullptr,
                  floatId_[2] != nullptr, floatId_[3] != nullptr, climateFloatCls_ != nullptr, setOverride_ != nullptr,
                  setModdedValue_ != nullptr, setAdminValue_ != nullptr, getFinalValue_ != nullptr, setFinalValue_ != nullptr,
                  setDayLight_ != nullptr, setNight_ != nullptr, setAmbient_ != nullptr, getAmbient_ != nullptr,
                  getGlobalLight_ != nullptr);
    return climateCls_ != nullptr && getInstance_ != nullptr;
}

// Номер значения климата из таблицы (или -1, если такого статического поля в сборке нет).
int FullBright::floatId(JNIEnv* env, int i) const {
    if (floatId_[i] == nullptr || climateCls_ == nullptr) return -1;
    const jint id = env->GetStaticIntField(climateCls_, floatId_[i]);
    return clearException(env) ? -1 : static_cast<int>(id);
}

// ClimateFloat с номером из таблицы (локальная ссылка; nullptr — значения в сборке нет).
jobject FullBright::climateFloat(JNIEnv* env, jobject climate, int i) {
    if (getClimateFloat_ == nullptr || climate == nullptr) return nullptr;
    const int id = floatId(env, i);
    if (id < 0) return nullptr;
    return callObjectA(env, climate, getClimateFloat_, id);
}

// Номер слоя, которым включён данный путь.
int FullBright::layerOf(Path path) const {
    return path == Path::Override ? kLayerOverride : (path == Path::Modded ? kLayerModded : kLayerAdmin);
}

// Проверка слоя: все доступные значения климата (getFinalValue) достигли своих целей?
bool FullBright::verify(JNIEnv* env, jobject climate) {
    if (getFinalValue_ == nullptr || climate == nullptr) return false;
    bool any = false;
    for (int i = 0; i < kFloatCount; ++i) {
        jobject f = climateFloat(env, climate, i);
        if (f == nullptr) continue;  // этого значения в сборке нет
        const jfloat v = env->CallFloatMethod(f, getFinalValue_);
        if (clearException(env)) continue;
        if (std::fabs(v - kFloats[i].target) > 0.05f) return false;
        any = true;
    }
    return any;
}

// Проверка «плоских» геттеров: они вероятнее всего связаны с тем, что читает РЕНДЕРЕР. Слой
// может пройти проверку getFinalValue(), а геттер — всё ещё возвращать внутреннее (тёмное)
// значение; тогда мир осветлит только покадровый повтор. У общего света есть только геттер
// (сеттера у него нет), поэтому он проверяется и здесь, и в verify().
bool FullBright::rendererBright(JNIEnv* env, jobject climate) {
    if (climate == nullptr) return false;
    // (геттер, цель): дневной свет, ambient и общий свет -> 1, сила ночи -> 0.
    const jmethodID getters[4] = {getDayLight_, getNight_, getAmbient_, getGlobalLight_};
    const float targets[4] = {1.0f, 0.0f, 1.0f, 1.0f};
    bool any = false;
    for (int i = 0; i < 4; ++i) {
        if (getters[i] == nullptr) continue;
        const jfloat v = env->CallFloatMethod(climate, getters[i]);
        if (clearException(env)) continue;
        if (std::fabs(v - targets[i]) > 0.05f) return false;
        any = true;
    }
    return any;
}

// Записать значения в один слой (override / modded / admin) и включить или выключить его.
bool FullBright::writeLayer(JNIEnv* env, jobject climate, int layer, bool on, float inter) {
    if (climate == nullptr) return false;
    const jmethodID enable = layer == kLayerOverride ? setEnableOverride_ : (layer == kLayerModded ? setEnableModded_ : setEnableAdmin_);
    if (enable == nullptr) return false;
    const jmethodID setter = layer == kLayerOverride ? setOverride_ : (layer == kLayerModded ? setModdedValue_ : setAdminValue_);
    if (setter == nullptr) return false;
    for (int i = 0; i < kFloatCount; ++i) {
        if (jobject f = climateFloat(env, climate, i); f != nullptr) {  // сначала значения...
            if (layer == kLayerOverride)
                env->CallVoidMethod(f, setter, kFloats[i].target, inter);
            else
                env->CallVoidMethod(f, setter, kFloats[i].target);
            clearException(env);
        }
    }
    for (int i = 0; i < kFloatCount; ++i) {
        if (jobject f = climateFloat(env, climate, i); f != nullptr) {
            env->CallVoidMethod(f, enable, on ? JNI_TRUE : JNI_FALSE);  // ...затем включение слоя
            clearException(env);
        }
    }
    return true;
}

// Покадровый повтор: какое из этих значений ни читал бы рендерер этой сборки, после этого
// прохода все они говорят «полный дневной свет». Тик игры сможет вернуть их обратно только
// до следующего кадра.
void FullBright::hammer(JNIEnv* env, jobject climate) {
    if (setDayLight_ != nullptr) {
        env->CallVoidMethod(climate, setDayLight_, kFloats[0].target);
        clearException(env);
    }
    if (setNight_ != nullptr) {
        env->CallVoidMethod(climate, setNight_, kFloats[1].target);
        clearException(env);
    }
    if (setAmbient_ != nullptr) {
        env->CallVoidMethod(climate, setAmbient_, kFloats[2].target);
        clearException(env);
    }
    if (setFinalValue_ != nullptr) {
        for (int i = 0; i < kFloatCount; ++i) {
            if (jobject f = climateFloat(env, climate, i); f != nullptr) {
                env->CallVoidMethod(f, setFinalValue_, kFloats[i].target);
                clearException(env);
            }
        }
    }
}

// ---- Диагностика: свет клетки под игроком и значения «до / после» ---------------------------------

// Свет клетки под игроком: уровень (0..1) через IsoGridSquare.getLightLevel(playerIndex) и
// цвет света клетки (то, чем рендерер подкрашивает клетку) через getLightInfo(playerIndex).
// При LightRead::Ok заполняет level и rgb; в остальных случаях они равны -1:
//   NoPlayer — персонажа нет; NoSquare — у персонажа нет клетки (загрузка);
//   NoApi    — метода нет в этой сборке (тогда lightApiMissing_ = true) или вызов бросил исключение.
// Методы и поля ищутся один раз, при первом обращении.
FullBright::LightRead FullBright::readSquareLight(JavaBridge& bridge, JNIEnv* env, jobject player, float& level,
                                                   float rgb[3]) {
    level = -1.0f;
    rgb[0] = rgb[1] = rgb[2] = -1.0f;
    if (player == nullptr) return LightRead::NoPlayer;
    if (lightApiMissing_) return LightRead::NoApi;
    const jclass playerCls = bridge.playerClass();
    if (!lightProbed_) {
        lightProbed_ = true;
        if (playerCls != nullptr) {
            getPlayerIndex_ = staticMethodOrNull(env, playerCls, "getPlayerIndex", "()I");
            getSquare_ = methodOrNull(env, playerCls, "getSquare", "()Lzombie/iso/IsoGridSquare;");
            squareField_ = fieldOrNull(env, playerCls, "square", "Lzombie/iso/IsoGridSquare;");
        }
    }
    jobject square = nullptr;
    if (squareField_ != nullptr && playerCls != nullptr) {  // сначала поле, затем геттер
        square = env->GetObjectField(player, squareField_);
        if (clearException(env)) square = nullptr;
    }
    if (square == nullptr) square = callObject(env, player, getSquare_);
    if (square == nullptr) return LightRead::NoSquare;  // персонаж ещё «между клетками» (загрузка)

    if (getLightLevel_ == nullptr) {
        getLightLevel_ = runtimeMethod(env, square, "getLightLevel", "(I)F");
        getLightInfo_ = runtimeMethod(env, square, "getLightInfo", "(I)Lzombie/core/textures/ColorInfo;");
        if (getLightLevel_ == nullptr) {
            lightApiMissing_ = true;
            return LightRead::NoApi;
        }
    }
    jint idx = 0;  // индекс локального игрока (в одиночной игре и на клиенте это 0)
    if (getPlayerIndex_ != nullptr && playerCls != nullptr) {
        idx = env->CallStaticIntMethod(playerCls, getPlayerIndex_);
        if (clearException(env) || idx < 0) idx = 0;
    }
    const jfloat v = env->CallFloatMethod(square, getLightLevel_, idx);
    if (clearException(env)) return LightRead::NoApi;
    level = v;
    if (getLightInfo_ != nullptr) {
        jobject color = env->CallObjectMethod(square, getLightInfo_, idx);
        if (!clearException(env) && color != nullptr) {
            if (colorGetR_ == nullptr) {
                colorGetR_ = runtimeMethod(env, color, "getR", "()F");
                colorGetG_ = runtimeMethod(env, color, "getG", "()F");
                colorGetB_ = runtimeMethod(env, color, "getB", "()F");
            }
            rgb[0] = callFloat(env, color, colorGetR_, -1.0f);
            rgb[1] = callFloat(env, color, colorGetG_, -1.0f);
            rgb[2] = callFloat(env, color, colorGetB_, -1.0f);
        }
    }
    return LightRead::Ok;
}

// Клетка персонажа: целые координаты x, y, z (координаты персонажа — float, в клетках).
bool FullBright::playerTile(JavaBridge& bridge, JNIEnv* env, jobject player, int& x, int& y, int& z) {
    if (player == nullptr) return false;
    const jclass playerCls = bridge.playerClass();
    if (playerCls == nullptr) return false;
    if (playerX_ == nullptr) {
        playerX_ = fieldOrNull(env, playerCls, "x", "F");
        playerY_ = fieldOrNull(env, playerCls, "y", "F");
        playerZ_ = fieldOrNull(env, playerCls, "z", "F");
        playerGetX_ = methodOrNull(env, playerCls, "getX", "()F");
        playerGetY_ = methodOrNull(env, playerCls, "getY", "()F");
        playerGetZ_ = methodOrNull(env, playerCls, "getZ", "()F");
    }
    // Сначала поля (они объявлены в родительском классе IsoMovingObject), иначе геттеры.
    float fx = 0.0f, fy = 0.0f, fz = 0.0f;
    bool ok = false;
    if (playerX_ != nullptr && playerY_ != nullptr && playerZ_ != nullptr) {
        fx = env->GetFloatField(player, playerX_);
        fy = env->GetFloatField(player, playerY_);
        fz = env->GetFloatField(player, playerZ_);
        ok = !clearException(env);
    }
    if (!ok && playerGetX_ != nullptr && playerGetY_ != nullptr && playerGetZ_ != nullptr) {
        fx = env->CallFloatMethod(player, playerGetX_);
        fy = env->CallFloatMethod(player, playerGetY_);
        fz = env->CallFloatMethod(player, playerGetZ_);
        ok = !clearException(env);
    }
    if (!ok) return false;
    x = static_cast<int>(std::floor(fx));
    y = static_cast<int>(std::floor(fy));
    z = static_cast<int>(fz + 0.5f);  // этаж — целое число в float
    return true;
}

// Значения для журнала «до / после».
void FullBright::readSnapshot(JavaBridge& bridge, JNIEnv* env, jobject climate, jobject player, Snapshot& s) {
    s = Snapshot();
    if (climate != nullptr) {
        s.daylight = callFloat(env, climate, getDayLight_, -1.0f);
        s.night = callFloat(env, climate, getNight_, -1.0f);
        s.ambient = callFloat(env, climate, getAmbient_, -1.0f);
        s.globalLight = callFloat(env, climate, getGlobalLight_, -1.0f);
    }
    float rgb[3];
    if (readSquareLight(bridge, env, player, s.squareLight, rgb) == LightRead::Ok) {
        s.r = rgb[0];
        s.g = rgb[1];
        s.b = rgb[2];
    }
}

// Одна строка журнала со всеми значениями (отсутствующие выводятся как «n/a»).
void FullBright::logSnapshot(const char* when, const Snapshot& s) {
    char line[320];
    int n = snprintf(line, sizeof(line), "climate: %s:", when);
    const auto add = [&](const char* name, const char* value) {
        if (n > 0 && n < static_cast<int>(sizeof(line)))
            n += snprintf(line + n, sizeof(line) - static_cast<size_t>(n), " %s=%s", name, value);
    };
    add("ambient", fmtFloat(s.ambient));
    add("globalLight", fmtFloat(s.globalLight));
    add("daylight", fmtFloat(s.daylight));
    add("night", fmtFloat(s.night));
    add("squareLight", fmtFloat(s.squareLight));
    char rgb[48];
    if (s.r < -0.5f)
        snprintf(rgb, sizeof(rgb), "n/a");
    else
        snprintf(rgb, sizeof(rgb), "%.2f/%.2f/%.2f", s.r, s.g, s.b);
    add("lightRGB", rgb);
    pzlog::printf("%s", line);
}

// ---- Личный источник света (запасной путь) -----------------------------------------------------------

// Наблюдение после включения: если клетка под игроком за kObserveTotalMs так и не посветлела,
// климат эту сборку не осветляет — нужно добавить личный источник света.
void FullBright::observe(JavaBridge& bridge, JNIEnv* env, jobject player, unsigned long long now) {
    float level = 0.0f;
    float rgb[3];
    const LightRead r = readSquareLight(bridge, env, player, level, rgb);
    if (r == LightRead::NoPlayer || r == LightRead::NoSquare) return;  // персонажа ещё нет в мире — ждём его
    if (observeStartMs_ == 0) {  // наблюдение начинается с первого кадра, где есть персонаж и его клетка
        observeStartMs_ = now;
        observeLastMs_ = now - kObserveEveryMs;  // первый замер сразу попадает в журнал
    }
    if (r == LightRead::NoApi) {
        const unsigned long long since = now - observeStartMs_;
        if (lightApiMissing_) {  // метода нет в сборке: проверить нельзя, включаем не проверяя
            decided_ = true;
            lightWanted_ = true;
            pzlog::printf("climate: IsoGridSquare.getLightLevel not found in this build -> personal light source without checking");
            return;
        }
        // Чтение бросило исключение (например, клетка ещё не готова): ждём до конца срока наблюдения.
        if (since < kObserveTotalMs) return;
        decided_ = true;
        lightWanted_ = true;
        pzlog::printf("climate: the square light could not be read for %llu ms -> personal light source wanted", since);
        return;
    }
    if (level > maxSquareLight_) maxSquareLight_ = level;
    const unsigned long long since = now - observeStartMs_;
    if (now - observeLastMs_ >= kObserveEveryMs) {
        observeLastMs_ = now;
        pzlog::printf("climate: watch %llu ms: squareLight=%s lightRGB=%s/%s/%s", since, fmtFloat(level), fmtFloat(rgb[0]),
                      fmtFloat(rgb[1]), fmtFloat(rgb[2]));
    }
    if (level >= kBrightSquare) {
        decided_ = true;
        lightWanted_ = false;
        pzlog::printf("climate: the square under the player is bright -> the climate route is enough, no personal light source");
        return;
    }
    if (since >= kObserveTotalMs) {
        decided_ = true;
        lightWanted_ = true;
        pzlog::printf("climate: the square under the player is still dark %llu ms after on (max squareLight=%s) -> personal light "
                      "source wanted",
                      since, fmtFloat(maxSquareLight_));
    }
}

// Снять личный источник света (reason — почему; nullptr — в журнал не писать).
void FullBright::dropLight(JNIEnv* env, const char* reason) {
    if (light_ == nullptr) {
        if (lightCell_ != nullptr) env->DeleteGlobalRef(lightCell_);
        lightCell_ = nullptr;
        return;
    }
    bool removed = false;
    if (lightCell_ != nullptr && removeLamppost_ != nullptr) {
        env->CallVoidMethod(lightCell_, removeLamppost_, light_);
        removed = !clearException(env);
    }
    env->DeleteGlobalRef(light_);
    light_ = nullptr;
    if (lightCell_ != nullptr) env->DeleteGlobalRef(lightCell_);
    lightCell_ = nullptr;
    if (reason != nullptr)
        pzlog::printf("climate: personal light source removed (%s)%s", reason, removed ? "" : " - removeLamppost FAILED");
}

// Личный источник света: создать (если его нет или персонаж сменил клетку) и передвинуть за
// персонажем, когда тот переходит на другую клетку.
// Источник берётся в клетку только если его будет чем снять (removeLamppost): иначе при
// выключении он остался бы в игре навсегда. False — источника нет (персонажа нет, метода нет
// или игра отказалась его добавить).
bool FullBright::ensureLight(JavaBridge& bridge, JNIEnv* env, jobject player, unsigned long long now) {
    if (player == nullptr) return false;
    if (!lampProbed_) {  // всё нужное ищется один раз
        lampProbed_ = true;
        const jclass collection = env->FindClass("java/util/Collection");
        if (!clearException(env) && collection != nullptr)
            contains_ = methodOrNull(env, collection, "contains", "(Ljava/lang/Object;)Z");
        clearException(env);
        // Запасной способ создать источник — конструктором IsoLightSource и addLamppost(IsoLightSource).
        if (findClassOrNull(env, "zombie/iso/IsoLightSource", lightCls_))
            lightCtor_ = methodOrNull(env, lightCls_, "<init>", "(IIIFFFI)V");
    }
    const jclass playerCls = bridge.playerClass();
    if (getCell_ == nullptr && playerCls != nullptr)
        getCell_ = methodOrNull(env, playerCls, "getCell", "()Lzombie/iso/IsoCell;");
    jobject cell = callObject(env, player, getCell_);
    if (cell == nullptr) return false;
    if (addLamppost_ == nullptr) {  // методы клетки — по классу первой попавшейся клетки
        addLamppost_ = runtimeMethod(env, cell, "addLamppost", "(IIIFFFI)Lzombie/iso/IsoLightSource;");
        addLamppostObj_ = runtimeMethod(env, cell, "addLamppost", "(Lzombie/iso/IsoLightSource;)V");
        removeLamppost_ = runtimeMethod(env, cell, "removeLamppost", "(Lzombie/iso/IsoLightSource;)V");
        getLampposts_ = runtimeMethod(env, cell, "getLamppostPositions", "()Ljava/util/Stack;");
        // Брать источник можно, только если его будет чем снять.
        lampAvailable_ = removeLamppost_ != nullptr && (addLamppost_ != nullptr || (lightCtor_ != nullptr && addLamppostObj_ != nullptr));
        if (!lampAvailable_ && !lampUnavailableLogged_) {
            lampUnavailableLogged_ = true;
            pzlog::printf("climate: IsoCell.addLamppost / removeLamppost not found in this build -> no personal light source");
        }
    }
    if (!lampAvailable_) return false;

    // Источник нужно (пере)создать, если его нет или персонаж в другой клетке.
    bool fresh = light_ == nullptr || lightCell_ == nullptr || !env->IsSameObject(cell, lightCell_);
    const char* why = fresh ? (light_ == nullptr ? "" : "player moved to another cell") : "";
    if (!fresh && now - lightCheckMs_ >= kLightCheckMs) {  // раз в секунду: источник всё ещё в списке клетки?
        lightCheckMs_ = now;
        if (getLampposts_ != nullptr && contains_ != nullptr) {
            if (jobject list = callObject(env, lightCell_, getLampposts_); list != nullptr) {
                const jboolean in = env->CallBooleanMethod(list, contains_, light_);
                if (!clearException(env) && in == JNI_FALSE) {
                    fresh = true;
                    why = "light source is gone from the cell (chunk reloaded?)";
                }
            }
        }
    }
    if (fresh) {
        if (lightFailures_ > 0 && now - lightTryMs_ < kLightCheckMs) return false;  // после неудачи не чаще раза в секунду
        dropLight(env, nullptr);  // старый — из старой клетки
        int x = 0, y = 0, z = 0;
        if (!playerTile(bridge, env, player, x, y, z)) return false;
        // addLamppost(int x, int y, int z, float r, float g, float b, int radius) -> IsoLightSource
        jobject light = nullptr;
        if (addLamppost_ != nullptr) {
            light = env->CallObjectMethod(cell, addLamppost_, static_cast<jint>(x), static_cast<jint>(y), static_cast<jint>(z),
                                          1.0f, 1.0f, 1.0f, static_cast<jint>(kLightRadius));
            if (clearException(env)) light = nullptr;
        }
        if (light == nullptr && lightCtor_ != nullptr && addLamppostObj_ != nullptr) {  // запасной способ
            light = env->NewObject(lightCls_, lightCtor_, static_cast<jint>(x), static_cast<jint>(y), static_cast<jint>(z), 1.0f,
                                   1.0f, 1.0f, static_cast<jint>(kLightRadius));
            if (clearException(env))
                light = nullptr;
            else {
                env->CallVoidMethod(cell, addLamppostObj_, light);
                if (clearException(env)) light = nullptr;
            }
        }
        if (light == nullptr) {
            ++lightFailures_;
            lightTryMs_ = now;
            if (lightFailures_ <= kMaxLoggedFailures)
                pzlog::printf("climate: IsoCell.addLamppost returned nothing -> no personal light source (try %u)", lightFailures_);
            return false;
        }
        jobject cellRef = env->NewGlobalRef(cell);  // глобальные ссылки переживают кадр
        if (clearException(env)) cellRef = nullptr;
        jobject lightRef = light != nullptr && cellRef != nullptr ? env->NewGlobalRef(light) : nullptr;
        if (clearException(env)) lightRef = nullptr;
        if (cellRef == nullptr || lightRef == nullptr) {
            if (cellRef != nullptr) env->DeleteGlobalRef(cellRef);
            if (lightRef != nullptr) env->DeleteGlobalRef(lightRef);
            return false;
        }
        lightCell_ = cellRef;
        light_ = lightRef;
        lightX_ = x;
        lightY_ = y;
        lightZ_ = z;
        if (lightSetX_ == nullptr) {
            lightSetX_ = runtimeMethod(env, light, "setX", "(I)V");
            lightSetY_ = runtimeMethod(env, light, "setY", "(I)V");
            lightSetZ_ = runtimeMethod(env, light, "setZ", "(I)V");
        }
        ++lightCreates_;
        lightFailures_ = 0;
        if (lightCreates_ <= kMaxLoggedCreates)
            pzlog::printf("climate: personal light source created (radius %d) at %d,%d,%d%s%s", kLightRadius, x, y, z, why[0] ? " - " : "",
                          why);
        return true;
    }

    // Источник на месте: передвинуть, если персонаж перешёл на другую клетку (каждый кадр
    // этого делать не нужно — свет считается по клеткам, а не по пикселям).
    int x = 0, y = 0, z = 0;
    if (!playerTile(bridge, env, player, x, y, z)) return false;
    if (x == lightX_ && y == lightY_ && z == lightZ_) return true;
    if (lightSetX_ != nullptr) env->CallVoidMethod(light_, lightSetX_, static_cast<jint>(x));
    if (lightSetY_ != nullptr) env->CallVoidMethod(light_, lightSetY_, static_cast<jint>(y));
    if (lightSetZ_ != nullptr) env->CallVoidMethod(light_, lightSetZ_, static_cast<jint>(z));
    clearException(env);
    lightX_ = x;
    lightY_ = y;
    lightZ_ = z;
    return true;
}

// ---- Включение / выключение и кадровая работа ---------------------------------------------------------

// Включить (on = true) или выключить (on = false) полный свет. Возвращает результат,
// а в note — короткое сообщение для строки внизу меню.
ClimateResult FullBright::setEnabled(JavaBridge& bridge, bool on, char* note, size_t noteCap) {
    setNote(note, noteCap, "%s", "");
    JNIEnv* env = bridge.env();
    if (env == nullptr) {
        setNote(note, noteCap, "%s", u8"нет JNI");
        return ClimateResult::Unavailable;
    }
    if (env->PushLocalFrame(32) != JNI_OK) {  // локальный кадр: все ссылки освободятся разом
        clearException(env);
        return ClimateResult::Unavailable;
    }
    probe(env);
    ClimateResult result = ClimateResult::Unavailable;
    jobject climate = staticObject(env, climateCls_, getInstance_);  // ClimateManager.getInstance()
    jobject player = bridge.localPlayer(env);

    // Шаг 1 (диагностика): значения ДО изменения.
    Snapshot snap;
    readSnapshot(bridge, env, climate, player, snap);
    logSnapshot(on ? "on, before" : "off, before", snap);

    if (!on) {
        // ВЫКЛ: отменить ровно то, чем включили. Личный источник света — первым.
        dropLight(env, "switched off");
        if (path_ == Path::Override || path_ == Path::Modded || path_ == Path::Admin) {
            writeLayer(env, climate, layerOf(path_), false, 0.0f);  // выключить слой
        } else if (path_ == Path::AlwaysDayCheat) {
            if (player != nullptr) {
                const jclass cls = env->GetObjectClass(player);
                if (setAlwaysDay_ == nullptr) setAlwaysDay_ = methodOrNull(env, cls, "setAlwaysDayCheat", "(Z)V");
                env->CallVoidMethod(player, setAlwaysDay_, JNI_FALSE);
                clearException(env);
            }
        }
        // LegacySetter: симуляция игры сама вернёт своё значение, как только мы перестанем повторять.
        on_ = false;
        perFrame_ = false;
        path_ = Path::None;
        decided_ = lightWanted_ = false;
        setNote(note, noteCap, "%s", u8"Освещение: обычное");
        readSnapshot(bridge, env, climate, player, snap);
        logSnapshot("off, after", snap);
        pzlog::printf("climate: full bright off");
        env->PopLocalFrame(nullptr);
        return ClimateResult::Ok;
    }

    // ВКЛ: новое наблюдение за клеткой игрока.
    decided_ = lightWanted_ = false;
    maxSquareLight_ = -1.0f;
    observeStartMs_ = observeLastMs_ = 0;
    layerCheckMs_ = darkCheckMs_ = 0;
    layerReapplies_ = 0;
    darkChecks_ = 0;

    // Путь 1: слоистые значения климата с проверкой через getFinalValue().
    if (getClimateFloat_ != nullptr && climate != nullptr) {
        // setOverride(target, inter): смысл `inter` в JavaDoc не описан, поэтому слой
        // override пробуется с 0 и с 1, затем переходят к другим слоям.
        struct Try {
            int layer;
            float inter;
        };
        static const Try kTryOrder[4] = {{kLayerOverride, 0.0f}, {kLayerOverride, 1.0f}, {kLayerModded, 0.0f}, {kLayerAdmin, 0.0f}};
        for (int attempt = 0; attempt < 4 && path_ == Path::None; ++attempt) {
            const Try& t = kTryOrder[attempt];
            writeLayer(env, climate, t.layer, true, t.inter);
            if (verify(env, climate)) {
                path_ = t.layer == kLayerOverride ? Path::Override : (t.layer == kLayerModded ? Path::Modded : Path::Admin);
                layerInter_ = t.inter;
                break;
            }
            writeLayer(env, climate, t.layer, false, 0.0f);  // не сработало: отменить перед следующей попыткой
        }
    }
    if (path_ != Path::None) {
        // Слой прошёл проверку getFinalValue(). Дополнительно проверяются «плоские» геттеры:
        // если хоть один остаётся тёмным, значения повторяются каждый кадр — это закрывает
        // сборки, где рендер читает внутренний слой.
        const int layerIndex = path_ == Path::Override ? 0 : (path_ == Path::Modded ? 1 : 2);
        if (rendererBright(env, climate)) {
            perFrame_ = false;
            setNote(note, noteCap, u8"Освещение: полный свет (%s)", kLayerNames[layerIndex]);
        } else {
            perFrame_ = true;
            setNote(note, noteCap, u8"Освещение: полный свет (%s + каждый кадр)", kLayerNames[layerIndex]);
            pzlog::printf("climate: renderer still dark (a plain getter is not at its target) -> per-frame re-apply active");
        }
        on_ = true;
        pzlog::printf("climate: full bright on via %s", pathNote());
        result = ClimateResult::Ok;
    } else if (player != nullptr) {
        // Путь 2: собственный чит игры ALWAYS_DAY (это настоящий чит: нужно право на читы).
        const jclass cls = env->GetObjectClass(player);
        if (setAlwaysDay_ == nullptr) setAlwaysDay_ = methodOrNull(env, cls, "setAlwaysDayCheat", "(Z)V");
        if (isAlwaysDay_ == nullptr) isAlwaysDay_ = methodOrNull(env, cls, "isAlwaysDayCheat", "()Z");
        if (setAlwaysDay_ != nullptr) {
            env->CallVoidMethod(player, setAlwaysDay_, JNI_TRUE);
            const bool threw = clearException(env);
            bool kept = true;
            if (isAlwaysDay_ != nullptr) {
                const jboolean v = env->CallBooleanMethod(player, isAlwaysDay_);
                kept = !clearException(env) && v != JNI_FALSE;
            }
            if (!threw && kept) {
                on_ = true;
                perFrame_ = false;  // этот чит игра поддерживает сама
                path_ = Path::AlwaysDayCheat;
                setNote(note, noteCap, "%s", u8"Освещение: полный свет (чит AlwaysDay)");
                pzlog::printf("climate: full bright on via setAlwaysDayCheat");
                result = ClimateResult::Ok;
            } else {
                pzlog::printf("climate: setAlwaysDayCheat not accepted by the game (no cheat capability)");
            }
        }
    } else {
        setNote(note, noteCap, "%s", u8"Персонаж не найден");
        result = ClimateResult::NoPlayer;
    }

    // Путь 3: слоёв в этой сборке нет — писать «плоское» значение через setDayLightStrength
    // (этот метод есть и в 42.23), а maintain() повторяет его каждый кадр.
    if (path_ == Path::None && result != ClimateResult::NoPlayer) {
        if (setDayLight_ != nullptr && climate != nullptr) {
            env->CallVoidMethod(climate, setDayLight_, kFloats[0].target);
            if (!clearException(env)) {
                on_ = true;
                perFrame_ = true;
                path_ = Path::LegacySetter;
                setNote(note, noteCap, "%s", u8"Освещение: 1.0 (устаревший API, каждый кадр)");
                pzlog::printf("climate: full bright via legacy setDayLightStrength, re-applied every frame");
                result = ClimateResult::Ok;
            }
        } else {
            setNote(note, noteCap, "%s", u8"ClimateManager недоступен в этой сборке");
            pzlog::printf("climate: no lighting API found");
        }
    }

    // Значения ПОСЛЕ включения (клетка под игроком пересчитывает свет с запозданием —
    // дальнейшие замеры пишет observe()).
    readSnapshot(bridge, env, climate, player, snap);
    logSnapshot("on, after", snap);
    env->PopLocalFrame(nullptr);
    return result;
}

// Кадровая работа (пока needsPerFrame()): повтор значений, проверка слоя, наблюдение за
// клеткой игрока и личный источник света.
void FullBright::maintain(JavaBridge& bridge, unsigned long long nowMs) {
    if (!on_) return;
    JNIEnv* env = bridge.env();
    if (env == nullptr) return;
    const unsigned long long now = nowMs != 0 ? nowMs : clockMs();
    if (env->PushLocalFrame(32) != JNI_OK) {  // выполняется каждый кадр: ссылки не должны копиться
        clearException(env);
        return;
    }
    const jobject climate = staticObject(env, climateCls_, getInstance_);
    const jobject player = bridge.localPlayer(env);

    // 1. Повтор значений каждый кадр (если рендер не видит слоёв).
    if (perFrame_ && climate != nullptr) hammer(env, climate);

    // 2. Слой климата на месте? Игра может сбросить его (загрузка мира, сброс настроек климата).
    if (climate != nullptr && (path_ == Path::Override || path_ == Path::Modded || path_ == Path::Admin)) {
        if (layerCheckMs_ == 0) layerCheckMs_ = now;
        if (now - layerCheckMs_ >= kLayerCheckMs) {
            layerCheckMs_ = now;
            if (!verify(env, climate)) {
                writeLayer(env, climate, layerOf(path_), true, layerInter_);
                ++layerReapplies_;
                if (layerReapplies_ <= kMaxLoggedReapplies)
                    pzlog::printf("climate: the game reset the climate layer -> re-applied (%u)", layerReapplies_);
            }
        }
    }

    // 3. Наблюдение после включения: решает, нужен ли личный источник света.
    if (!decided_)
        observe(bridge, env, player, now);
    else if (!lightWanted_ && player != nullptr) {
        // Решение «источник не нужен» не окончательное: если клетка под игроком снова
        // потемнеет (настала ночь, игрок зашёл в тёмное помещение), источник добавляется.
        if (darkCheckMs_ == 0) darkCheckMs_ = now;
        if (now - darkCheckMs_ >= kLightCheckMs) {
            darkCheckMs_ = now;
            float level = 0.0f;
            float rgb[3];
            if (readSquareLight(bridge, env, player, level, rgb) == LightRead::Ok) {
                darkChecks_ = level < kDarkSquare ? darkChecks_ + 1 : 0;
                if (darkChecks_ >= kDarkChecks) {
                    lightWanted_ = true;
                    pzlog::printf("climate: the square under the player got dark again (squareLight=%s) -> personal light source wanted",
                                  fmtFloat(level));
                }
            } else {
                darkChecks_ = 0;
            }
        }
    }

    // 4. Личный источник света: создать при необходимости и держать на клетке игрока.
    if (lightWanted_) ensureLight(bridge, env, player, now);

    env->PopLocalFrame(nullptr);
}
