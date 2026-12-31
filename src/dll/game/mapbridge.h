// Находит открытую Полную карту мира (клавиша M) и размещает на ней ярлык каждого
// игрока в точке, где этот игрок находится.
//
// В Build 42 в дереве интерфейса живут и маленькие карты-виджеты (миникарта — это тоже
// UIWorldMap), и скрытые объекты карт, поэтому «карта существует» ещё не значит «карта
// открыта». Открытой полной картой считается кандидат, который ВИДИМ (isVisible() и у
// обёртки Atom, и у самой карты) и занимает не меньше половины холста интерфейса по обеим
// сторонам. Всё остальное — миникарта, свёрнутая или скрытая карта — игнорируется; именно
// это не даёт «фантомной» карте гасить стрелки в мире.
//
// Мир -> экран: UIWorldMap.getAPIv1() -> UIWorldMapV1.worldToUIX/Y(worldX, worldY) даёт
// координаты на ВСЕМ холсте карты, поэтому позиция ярлыка считается относительно центра
// вида (getCenterWorldX/Y), который лежит в середине элемента карты; результат
// пересчитывается из пикселей интерфейса в пиксели окна (uiScale).
#pragma once
#include <jni.h>

#include "game/javabridge.h"
#include "game/playerlist.h"
#include "game/uitree.h"

// Ярлык одного игрока на карте.
struct MapLabel {
    PlayerInfo info;
    float screenX = 0.0f;  // точка игрока на карте, в пикселях экрана
    float screenY = 0.0f;
};

// Состояние карты на текущий кадр (заполняется MapBridge::update).
struct MapState {
    static constexpr int kMaxLabels = 48;  // максимум ярлыков

    bool open = false;     // полная карта мира сейчас показана
    float uiScale = 1.0f;  // пиксели интерфейса -> пиксели экрана (настройка «масштаб интерфейса»)
    int playersFound = 0;  // сколько ярлыков размещено
    MapLabel labels[kMaxLabels];
    int count = 0;
};

class MapBridge {
public:
    // Видимая карта меньше этой доли холста интерфейса (по обеим сторонам) — это
    // виджет (миникарта), а не полноэкранная карта.
    static constexpr double kFullMapFraction = 0.5;

    // Один объект карты, найденный в дереве интерфейса (используется и в отчёте по F9).
    struct Found {
        jobject mapUI = nullptr;   // zombie.worldMap.UIWorldMap
        jobject wrapper = nullptr; // zombie.ui.AtomUIMap (B42) или null
        bool viaAtom = false;      // карта найдена через обёртку Atom
        double originX = 0.0, originY = 0.0;  // позиция на холсте интерфейса
        bool visible = false;                 // видны И обёртка, И карта
        double width = -1.0, height = -1.0;   // -1, если размер не прочитался
    };

    // Обновляет состояние; вызывается раз в кадр из потока отрисовки. viewportW/H —
    // размер КЛИЕНТСКОЙ области окна игры. `players` — список, который вызывающий код
    // обновил в этом кадре; `enabled` повторяет чекбокс меню (когда он выключен, ничего
    // не читается и карта считается закрытой).
    void update(JavaBridge& bridge, const PlayerList& players, int viewportW, int viewportH, bool enabled);
    const MapState& state() const { return state_; }

    // F9: записывает всё дерево интерфейса (обоих фреймворков) в файл журнала.
    void dumpUIReport(JavaBridge& bridge, int viewportW, int viewportH);

private:
    static bool collectVisitor(void* ctx, jobject element, int depth);  // посетитель дерева
    int findMapCandidates(JNIEnv* env, Found* out, int maxOut);         // собрать карты
    // Выбирает полную карту среди кандидатов; `widgetOnly` =true, когда кандидаты есть,
    // но все слишком малы или скрыты (тогда стрелки должны остаться включёнными).
    bool pickFullMap(const Found* cands, int n, double uiW, double uiH, Found& best, bool& widgetOnly) const;
    jobject getMapApi(JNIEnv* env, jobject mapUI);
    float computeUiScale(JNIEnv* env, int viewportW, int viewportH, int& screenW, int& screenH, int& uiW, int& uiH);
    bool worldToUI(JNIEnv* env, jobject api, float wx, float wy, float& uiX, float& uiY);
    void addLabel(JNIEnv* env, const PlayerInfo& info, jobject api, const Found& found, float uiScale);
    void logCandidates(int n, bool picked, const Found& best, bool widgetOnly, double uiW, double uiH) const;

    UiTree ui_;          // доступ к дереву интерфейса игры
    MapState state_;     // результат для оверлея
    int viewportW_ = 0, viewportH_ = 0;  // размер клиентской области окна

    // Кэш найденного (классы держатся глобальными ссылками).
    jclass coreCls_ = nullptr;         // zombie.core.Core
    jclass textureFboCls_ = nullptr;   // zombie.core.textures.TextureFBO
    jclass uiManagerCls_ = nullptr;    // zombie.ui.UIManager (для uiFbo)
    jfieldID uiFboField_ = nullptr;    // UIManager.uiFbo (статическое поле, B42)
    jmethodID fboGetWidth_ = nullptr, fboGetHeight_ = nullptr;
    jmethodID getApi_ = nullptr;          // UIWorldMap.getAPIv1()/getAPI()
    jmethodID worldToUiX_ = nullptr, worldToUiY_ = nullptr;   // мир -> пиксели холста
    jmethodID centerWX_ = nullptr, centerWY_ = nullptr;  // UIWorldMapV1.getCenterWorldX/Y()
    bool worldToUiDouble_ = false;        // методы worldToUI принимают double (а не float)
    bool centerView_ = false;             // ярлыки размещаются относительно центра вида
    jmethodID coreGetInstance_ = nullptr, getScreenWidth_ = nullptr, getScreenHeight_ = nullptr;
    jmethodID getOffscreenWidth_ = nullptr, getOffscreenHeight_ = nullptr;

    bool complainedTransform_ = false;   // жалоба уже записана (чтобы не повторять в журнале)
    bool complainedApi_ = false;
    bool complainedCentre_ = false;

    // Состояние вида для размещения ярлыков относительно центра.
    bool viewOk_ = false;
    float viewCanvasX_ = 0.0f, viewCanvasY_ = 0.0f;  // координаты центра вида на холсте
    double elemW_ = 0.0, elemH_ = 0.0;               // размер элемента карты
    int lastLoggedCount_ = -1;                       // сколько ярлыков было в прошлой записи журнала

    // Что сработало — для журнала.
    char transformNote_[64] = {};
    char playersNote_[64] = {};
    char mapNote_[96] = {};
};
