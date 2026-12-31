// Реализация ярлыков игроков на карте мира (описание — в mapbridge.h).
#include "game/mapbridge.h"

#include <cstdio>
#include <cstring>

#include "core/jniutil.h"
#include "core/log.h"

using namespace jniutil;

namespace {

// Контекст обхода дерева интерфейса для findMapCandidates().
struct CollectCtx {
    JNIEnv* env;
    const UiTree* ui;
    MapBridge::Found* out;  // куда складывать найденные карты
    int maxOut;             // сколько максимум
    int found;              // сколько найдено
};

}  // namespace

// Посетитель дерева: вызывается для каждого элемента интерфейса. true = идти дальше.
bool MapBridge::collectVisitor(void* voidCtx, jobject element, int /*depth*/) {
    CollectCtx& c = *static_cast<CollectCtx*>(voidCtx);
    JNIEnv* env = c.env;
    const UiTree& ui = *c.ui;
    if (c.found >= c.maxOut) return false;

    Found f;
    if (ui.isAtomMap(env, element)) {
        // Обёртка Atom (B42): карта сидит внутри неё.
        jobject mapUI = ui.atomMapUI(env, element);
        if (mapUI == nullptr) return true;
        for (int i = 0; i < c.found; ++i)
            if (env->IsSameObject(c.out[i].mapUI, mapUI)) return true;  // уже собрана
        UiTree::Rect wr, mr;
        ui.rect(env, element, wr);   // рамка обёртки
        ui.rect(env, mapUI, mr);     // рамка самой карты
        f.mapUI = mapUI;
        f.wrapper = element;
        f.viaAtom = true;
        f.visible = wr.visible && mr.visible;
        double wx = 0.0, wy = 0.0, mx = 0.0, my = 0.0;
        ui.absoluteOrigin(env, element, wx, wy);  // цепочка Atom...
        ui.absoluteOrigin(env, mapUI, mx, my);    // ...плюс классическая цепочка самой карты
        f.originX = wx + mx;
        f.originY = wy + my;
        f.width = wr.w > 0.0 ? wr.w : mr.w;
        f.height = wr.h > 0.0 ? wr.h : mr.h;
        c.out[c.found++] = f;
    } else if (ui.isWorldMap(env, element)) {
        // Классическая карта без обёртки.
        for (int i = 0; i < c.found; ++i)
            if (env->IsSameObject(c.out[i].mapUI, element)) return true;
        UiTree::Rect r;
        ui.rect(env, element, r);
        f.mapUI = element;
        f.visible = r.visible;
        ui.absoluteOrigin(env, element, f.originX, f.originY);
        f.width = r.w;
        f.height = r.h;
        c.out[c.found++] = f;
    }
    return true;
}

// Обойти дерево интерфейса и собрать в out не более maxOut карт. Возвращает количество.
int MapBridge::findMapCandidates(JNIEnv* env, Found* out, int maxOut) {
    CollectCtx ctx{env, &ui_, out, maxOut, 0};
    ui_.walk(env, &collectVisitor, &ctx, 1200);
    return ctx.found;
}

// Полная карта = видимая карта, занимающая не меньше половины холста интерфейса по обеим
// сторонам. При равенстве карта в обёртке Atom выигрывает у классической.
bool MapBridge::pickFullMap(const Found* cands, int n, double uiW, double uiH, Found& best, bool& widgetOnly) const {
    widgetOnly = false;
    const double refW = uiW > 0.0 ? uiW : static_cast<double>(viewportW_);  // от чего считать долю
    const double refH = uiH > 0.0 ? uiH : static_cast<double>(viewportH_);
    const double minW = refW > 0.0 ? refW * kFullMapFraction : 0.0;          // минимальная ширина полной карты
    const double minH = refH > 0.0 ? refH * kFullMapFraction : 0.0;

    int pick = -1;
    double bestArea = -1.0;
    for (int i = 0; i < n; ++i) {
        const Found& c = cands[i];
        if (!c.visible || c.width <= 0.0 || c.height <= 0.0) continue;  // скрытая / свёрнутая
        widgetOnly = true;  // на экране есть хотя бы одна настоящая карта
        if (c.width < minW || c.height < minH) continue;                // слишком мала: виджет (миникарта)
        const double area = c.width * c.height * (c.viaAtom ? 1.01 : 1.0);  // Atom чуть предпочтительнее
        if (area > bestArea) {
            bestArea = area;
            pick = i;
        }
    }
    if (pick < 0) return false;
    best = cands[pick];
    return true;
}

// Объект API карты (UIWorldMapV1), через который считаются координаты.
jobject MapBridge::getMapApi(JNIEnv* env, jobject mapUI) {
    if (getApi_ == nullptr || mapUI == nullptr) return nullptr;
    return callObject(env, mapUI, getApi_);
}

// Мир -> холст карты: (wx, wy) превращаются в (uiX, uiY). Методы API могут принимать
// float или double — выбирается то, что есть в этой сборке (worldToUiDouble_).
bool MapBridge::worldToUI(JNIEnv* env, jobject api, float wx, float wy, float& uiX, float& uiY) {
    if (worldToUiX_ == nullptr || worldToUiY_ == nullptr || api == nullptr) return false;
    if (worldToUiDouble_) {
        const jdouble rx = env->CallDoubleMethod(api, worldToUiX_, static_cast<jdouble>(wx), static_cast<jdouble>(wy));
        if (clearException(env)) return false;
        const jdouble ry = env->CallDoubleMethod(api, worldToUiY_, static_cast<jdouble>(wx), static_cast<jdouble>(wy));
        if (clearException(env)) return false;
        uiX = static_cast<float>(rx);
        uiY = static_cast<float>(ry);
    } else {
        const jfloat rx = env->CallFloatMethod(api, worldToUiX_, static_cast<jfloat>(wx), static_cast<jfloat>(wy));
        if (clearException(env)) return false;
        const jfloat ry = env->CallFloatMethod(api, worldToUiY_, static_cast<jfloat>(wx), static_cast<jfloat>(wy));
        if (clearException(env)) return false;
        uiX = rx;
        uiY = ry;
    }
    return true;
}

// ---------------------------------------------------------------------------------------------
// Масштаб интерфейса: игра может рисовать интерфейс в меньший внеэкранный буфер
// (настройка «масштаб интерфейса»)
// ---------------------------------------------------------------------------------------------

// Определяет три пары размеров и масштаб. Возвращает, во сколько раз экран больше буфера
// интерфейса (1.0, если буфер не найден).
float MapBridge::computeUiScale(JNIEnv* env, int viewportW, int viewportH, int& screenW, int& screenH, int& uiW,
                                int& uiH) {
    // Оверлей занимает всю клиентскую область окна — это и есть точка отсчёта для ярлыков.
    // Игра же может считать «экраном» другое разрешение (Core.getScreenWidth), из-за
    // чего ярлыки сдвинулись бы.
    screenW = viewportW;
    screenH = viewportH;
    uiW = viewportW;
    uiH = viewportH;

    if (!coreCls_) findClassOrNull(env, "zombie/core/Core", coreCls_);
    if (coreCls_ != nullptr && coreGetInstance_ == nullptr) {
        coreGetInstance_ = staticMethodOrNull(env, coreCls_, "getInstance", "()Lzombie/core/Core;");
        getScreenWidth_ = methodOrNull(env, coreCls_, "getScreenWidth", "()I");
        getScreenHeight_ = methodOrNull(env, coreCls_, "getScreenHeight", "()I");
        getOffscreenWidth_ = methodOrNull(env, coreCls_, "getOffscreenWidth", "(I)I");
        getOffscreenHeight_ = methodOrNull(env, coreCls_, "getOffscreenHeight", "(I)I");
    }
    if (!textureFboCls_) findClassOrNull(env, "zombie/core/textures/TextureFBO", textureFboCls_);
    if (!uiManagerCls_) findClassOrNull(env, "zombie/ui/UIManager", uiManagerCls_);
    if (uiManagerCls_ != nullptr && uiFboField_ == nullptr) {
        uiFboField_ = staticFieldOrNull(env, uiManagerCls_, "uiFbo", "Lzombie/core/textures/TextureFBO;");
        if (textureFboCls_ != nullptr) {
            fboGetWidth_ = methodOrNull(env, textureFboCls_, "getWidth", "()I");
            fboGetHeight_ = methodOrNull(env, textureFboCls_, "getHeight", "()I");
        }
    }

    // Размер буфера интерфейса: в B42 это UIManager.uiFbo, в B41 — Core.getOffscreenWidth(0).
    int fboW = 0, fboH = 0;
    if (jobject fbo = staticFieldObject(env, uiManagerCls_, uiFboField_); fbo != nullptr) {  // B42: UIManager.uiFbo
        fboW = callInt(env, fbo, fboGetWidth_);
        fboH = callInt(env, fbo, fboGetHeight_);
    }
    if (fboW <= 0 && coreCls_ != nullptr) {  // B41: Core.getOffscreenWidth(0)
        if (jobject core = staticObject(env, coreCls_, coreGetInstance_); core != nullptr) {
            fboW = callInt(env, core, getOffscreenWidth_, 0);
            fboH = callInt(env, core, getOffscreenHeight_, 0);
        }
    }
    if (jobject core = staticObject(env, coreCls_, coreGetInstance_); core != nullptr) {
        const int coreW = callInt(env, core, getScreenWidth_, 0);
        const int coreH = callInt(env, core, getScreenHeight_, 0);
        // Проверка: «экран» по Core должен совпадать с клиентской областью, иначе он
        // относится к другому разрешению и исказит ярлыки.
        const int dw = coreW > viewportW ? coreW - viewportW : viewportW - coreW;
        const int dh = coreH > viewportH ? coreH - viewportH : viewportH - coreH;
        if ((dw <= 8 && dh <= 8) && coreW > 0 && coreH > 0) {
            screenW = coreW;
            screenH = coreH;
        }
    }
    if (screenW <= 0) screenW = viewportW;
    if (screenH <= 0) screenH = viewportH;
    uiW = fboW > 0 ? fboW : screenW;
    uiH = fboH > 0 ? fboH : screenH;
    if (fboW <= 0) return 1.0f;
    const float scale = static_cast<float>(screenW) / static_cast<float>(fboW);
    return (scale >= 0.5f && scale <= 4.0f) ? scale : 1.0f;  // правдоподобный диапазон, иначе 1.0
}

// ---------------------------------------------------------------------------------------------
// Ярлыки
// ---------------------------------------------------------------------------------------------

// Добавить ярлык игрока на карту (если его позиция видна в текущем виде).
void MapBridge::addLabel(JNIEnv* env, const PlayerInfo& info, jobject api, const Found& found, float uiScale) {
    if (state_.count >= MapState::kMaxLabels) return;
    float uiX = 0.0f, uiY = 0.0f;
    if (!worldToUI(env, api, info.x, info.y, uiX, uiY)) return;
    MapLabel& label = state_.labels[state_.count];
    label.info = info;

    // worldToUIX/Y возвращает координаты на холсте ВСЕЙ карты. Центр вида
    // (getCenterWorldX/Y) находится в середине элемента карты, поэтому позиция считается
    // относительно него:
    //     ярлык = (холст(игрок) - холст(центрВида)) + размерЭлемента/2 + началоЭлемента
    // Если центр не читается, используется абсолютная формула (поведение до B42.2).
    float mapX = uiX + static_cast<float>(found.originX);
    float mapY = uiY + static_cast<float>(found.originY);
    if (viewOk_) {
        mapX = (uiX - viewCanvasX_) + static_cast<float>(elemW_) * 0.5f + static_cast<float>(found.originX);
        mapY = (uiY - viewCanvasY_) + static_cast<float>(elemH_) * 0.5f + static_cast<float>(found.originY);
    }
    label.screenX = mapX * uiScale;
    label.screenY = mapY * uiScale;
    // Ярлык ставится только тем игрокам, чья позиция видна в текущем виде карты.
    const float margin = 48.0f;
    if (label.screenX < -margin || label.screenY < -margin ||
        (viewportW_ > 0 && label.screenX > static_cast<float>(viewportW_) + margin) ||
        (viewportH_ > 0 && label.screenY > static_cast<float>(viewportH_) + margin)) {
        return;
    }
    ++state_.count;
    ++state_.playersFound;
}

// Одна строка в журнал о состоянии карт (пишется при изменении ситуации).
void MapBridge::logCandidates(int n, bool picked, const Found& best, bool widgetOnly, double uiW, double uiH) const {
    char kind[32];
    snprintf(kind, sizeof(kind), "%s %.0fx%.0f", best.viaAtom ? "atom" : "classic", best.width, best.height);
    if (picked) {
        pzlog::printf("map: full world map open (%s at %.0f,%.0f), ui buffer %.0fx%.0f, players via %s", kind,
                      best.originX, best.originY, uiW, uiH, playersNote_);
        return;
    }
    if (widgetOnly) {
        pzlog::printf("map: %d map widget(s) on screen, none covers %d%% of the UI canvas - the full map (M) is not "
                      "open, arrows stay on",
                      n, static_cast<int>(kFullMapFraction * 100.0));
        return;
    }
    pzlog::printf("map: %d map object(s) in the UI tree, all hidden or collapsed - no map on screen, arrows stay on", n);
}

// ---------------------------------------------------------------------------------------------
// Обновление на кадр
// ---------------------------------------------------------------------------------------------

// Обновить состояние карты (вызывается каждый кадр из App::frameImpl).
void MapBridge::update(JavaBridge& bridge, const PlayerList& players, int viewportW, int viewportH, bool enabled) {
    state_.open = false;
    state_.count = 0;
    state_.playersFound = 0;
    viewportW_ = viewportW;
    viewportH_ = viewportH;
    if (!enabled) return;  // чекбокс «Ярлыки игроков на карте» выключен

    JNIEnv* env = bridge.env();
    if (env == nullptr) return;
    // Локальный кадр на 512 ссылок: обход дерева создаёт много локальных ссылок.
    if (env->PushLocalFrame(512) != JNI_OK) {
        clearException(env);
        return;
    }

    if (!ui_.probed()) {
        ui_.probe(env);
        ui_.logProbe();
    }

    // 1. Найти в дереве интерфейса все карты и выбрать среди них полную.
    Found cands[8];
    const int nCands = findMapCandidates(env, cands, 8);

    int screenW = 0, screenH = 0, uiW = 0, uiH = 0;
    state_.uiScale = computeUiScale(env, viewportW, viewportH, screenW, screenH, uiW, uiH);
    snprintf(playersNote_, sizeof(playersNote_), "%s", players.source());

    Found best;
    bool widgetOnly = false;
    const bool picked = pickFullMap(cands, nCands, uiW, uiH, best, widgetOnly);

    // Одна строка в журнал при изменении ситуации (журнал — единственная диагностика внутри игры).
    const int situation = picked ? 2 : (widgetOnly ? 1 : 0);
    static thread_local int lastSituation = -1;
    if (situation != lastSituation) {
        lastSituation = situation;
        logCandidates(nCands, picked, picked ? best : (nCands > 0 ? cands[0] : Found()), widgetOnly, uiW, uiH);
    }
    if (!picked) {
        env->PopLocalFrame(nullptr);
        return;
    }

    snprintf(mapNote_, sizeof(mapNote_), "%s %.0fx%.0f (origin %.0f,%.0f)", best.viaAtom ? "atom" : "classic",
             best.width, best.height, best.originX, best.originY);

    // 2. Методы worldToUIX/Y ищутся один раз — после того как карта найдена хотя бы раз
    //    (объект API существует только тогда).
    if (getApi_ == nullptr && best.mapUI != nullptr) {
        const jclass mapCls = env->GetObjectClass(best.mapUI);
        getApi_ = methodOrNull(env, mapCls, "getAPIv1", "()Lzombie/worldMap/UIWorldMapV1;");
        if (getApi_ == nullptr) getApi_ = methodOrNull(env, mapCls, "getAPI", "()Lzombie/worldMap/UIWorldMapV1;");
    }
    if (getApi_ != nullptr && worldToUiX_ == nullptr) {
        if (jobject probeApi = getMapApi(env, best.mapUI); probeApi != nullptr) {
            const jclass apiCls = env->GetObjectClass(probeApi);
            // Сначала вариант с float, затем с double.
            worldToUiX_ = methodOrNull(env, apiCls, "worldToUIX", "(FF)F");
            worldToUiY_ = methodOrNull(env, apiCls, "worldToUIY", "(FF)F");
            if (worldToUiX_ != nullptr && worldToUiY_ != nullptr) {
                snprintf(transformNote_, sizeof(transformNote_), "worldToUIX/Y(FF)F");
            } else {
                worldToUiX_ = methodOrNull(env, apiCls, "worldToUIX", "(DD)D");
                worldToUiY_ = methodOrNull(env, apiCls, "worldToUIY", "(DD)D");
                worldToUiDouble_ = (worldToUiX_ != nullptr && worldToUiY_ != nullptr);
                if (worldToUiDouble_) snprintf(transformNote_, sizeof(transformNote_), "worldToUIX/Y(DD)D");
            }
            centerWX_ = methodOrNull(env, apiCls, "getCenterWorldX", "()F");
            centerWY_ = methodOrNull(env, apiCls, "getCenterWorldY", "()F");
            centerView_ = (centerWX_ != nullptr && centerWY_ != nullptr);
            pzlog::printf("map: transform %s%s", transformNote_, centerView_ ? ", view-centred" : "");
        }
    }

    // 3. Разместить ярлыки всех игроков.
    if (jobject api = getMapApi(env, best.mapUI); api != nullptr) {
        if (worldToUiX_ != nullptr && worldToUiY_ != nullptr) {
            viewOk_ = false;
            const double elemW = best.width > 0.0 ? best.width : static_cast<double>(uiW);
            const double elemH = best.height > 0.0 ? best.height : static_cast<double>(uiH);
            if (centerView_ && elemW > 0.0 && elemH > 0.0) {
                // Где на холсте находится центр вида.
                const float cwx = callFloat(env, api, centerWX_, -1.0f);
                const float cwy = callFloat(env, api, centerWY_, -1.0f);
                float ccx = 0.0f, ccy = 0.0f;
                if (cwx >= 0.0f && cwy >= 0.0f && worldToUI(env, api, cwx, cwy, ccx, ccy)) {
                    viewOk_ = true;
                    viewCanvasX_ = ccx;
                    viewCanvasY_ = ccy;
                    elemW_ = elemW;
                    elemH_ = elemH;
                } else if (!complainedCentre_) {
                    complainedCentre_ = true;
                    pzlog::printf("map: view centre unreadable - absolute (pre-B42) label mode");
                }
            }
            const NearbyPlayers& list = players.list();
            for (int i = 0; i < list.count && state_.count < MapState::kMaxLabels; ++i)
                addLabel(env, list.players[i], api, best, state_.uiScale);
            state_.open = true;  // ярлыков может не быть и честно (никого не видно)
            if (state_.count != lastLoggedCount_) {
                lastLoggedCount_ = state_.count;
                pzlog::printf("map: %d label(s), uiScale %.3f (screen %dx%d, ui buffer %dx%d)", state_.count,
                              state_.uiScale, screenW, screenH, uiW, uiH);
            }
        } else if (!complainedTransform_) {
            complainedTransform_ = true;
            pzlog::printf("map: found (%s) but no worldToUIX/Y transform on the API - press F9 and send the log", mapNote_);
        }
    } else if (!complainedApi_) {
        complainedApi_ = true;
        pzlog::printf("map: found (%s) but getAPIv1()/getAPI() returned nothing - press F9 and send the log", mapNote_);
    }

    env->PopLocalFrame(nullptr);
}

// ---------------------------------------------------------------------------------------------
// F9: полный отчёт по дереву интерфейса в файл журнала
// ---------------------------------------------------------------------------------------------

namespace {
struct DumpCtx {
    JNIEnv* env;
    const UiTree* ui;
};
}  // namespace

// Посетитель: печатает в журнал один элемент дерева.
static bool dumpVisitor(void* voidCtx, jobject element, int depth) {
    DumpCtx& c = *static_cast<DumpCtx*>(voidCtx);
    JNIEnv* env = c.env;
    const UiTree& ui = *c.ui;
    char name[128];
    className(env, element, name, sizeof(name));
    UiTree::Rect r;
    ui.rect(env, element, r);
    const char* tag = ui.isAtomMap(env, element) ? "  <== AtomUIMap"
                     : ui.isWorldMap(env, element) ? "  <== UIWorldMap"
                                                   : (ui.isAtom(env, element) ? "  (atom)" : "");
    pzlog::printf("%*s[%d] %s  x=%.0f y=%.0f w=%.0f h=%.0f visible=%d%s", depth * 2, "", depth, name, r.x, r.y, r.w, r.h,
                  r.visible ? 1 : 0, tag);
    return true;
}

void MapBridge::dumpUIReport(JavaBridge& bridge, int viewportW, int viewportH) {
    pzlog::printf("=== UI TREE REPORT (F9) ===");
    JNIEnv* env = bridge.env();
    if (env == nullptr) {
        pzlog::printf("no JNIEnv");
        return;
    }
    if (env->PushLocalFrame(512) != JNI_OK) {
        clearException(env);
        return;
    }
    if (!ui_.probed()) {
        ui_.probe(env);
        ui_.logProbe();
    }

    int screenW = 0, screenH = 0, uiW = 0, uiH = 0;
    const float scale = computeUiScale(env, viewportW, viewportH, screenW, screenH, uiW, uiH);
    pzlog::printf("viewport %dx%d, Core screen %dx%d, ui buffer %dx%d, scale %.3f", viewportW, viewportH, screenW, screenH,
                  uiW, uiH, scale);

    // Всё дерево интерфейса.
    DumpCtx ctx{env, &ui_};
    const int visited = ui_.walk(env, &dumpVisitor, &ctx, 400);
    pzlog::printf("UI TREE REPORT end: %d entries", visited);

    // Найденные карты и то, как они были оценены.
    Found cands[8];
    const int n = findMapCandidates(env, cands, 8);
    Found best;
    bool widgetOnly = false;
    const bool picked = pickFullMap(cands, n, uiW, uiH, best, widgetOnly);
    pzlog::printf("map candidates: %d", n);
    for (int i = 0; i < n; ++i) {
        const Found& c = cands[i];
        char name[128];
        className(env, c.mapUI, name, sizeof(name));
        pzlog::printf("  candidate %d: %s (%s) %.0fx%.0f at %.0f,%.0f visible=%d -> %s", i, name,
                      c.viaAtom ? "atom" : "classic", c.width, c.height, c.originX, c.originY, c.visible ? 1 : 0,
                      (!c.visible)                      ? "hidden"
                      : (c.width <= 0.0 || c.height <= 0.0) ? "collapsed"
                      : (picked && &c == &best)             ? "PICKED as the full map"
                                                           : "widget (too small)");
    }
    logCandidates(n, picked, best, widgetOnly, uiW, uiH);

    if (n > 0) {
        if (jobject api = getMapApi(env, cands[0].mapUI); api != nullptr) {
            char name[128];
            className(env, api, name, sizeof(name));
            const jclass apiCls = env->GetObjectClass(api);
            const jmethodID ffx = methodOrNull(env, apiCls, "worldToUIX", "(FF)F");
            const jmethodID fdd = methodOrNull(env, apiCls, "worldToUIX", "(DD)D");
            pzlog::printf("map api of candidate 0: %s, worldToUIX(FF)F=%d worldToUIX(DD)D=%d", name, ffx != nullptr,
                          fdd != nullptr);
        }
    }
    env->PopLocalFrame(nullptr);
}
