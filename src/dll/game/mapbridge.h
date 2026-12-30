// Finds the open FULL world map (M) and places every player's card at the player's
// position on it.
//
// Build 42 keeps small map widgets (a minimap is also a UIWorldMap) and hidden map
// objects in the UI tree, so "a map exists" is not "the map is open". A candidate
// counts as the open full map when it is VISIBLE (isVisible() on the Atom wrapper
// and on the map itself) and covers at least half of the UI canvas in both
// dimensions. Everything else - a minimap, a collapsed or hidden map - is ignored,
// which is what keeps the in-world arrows from being suppressed by a phantom map.
//
// World -> screen: UIWorldMap.getAPIv1() -> UIWorldMapV1.worldToUIX/Y(worldX, worldY)
// gives coordinates on the WHOLE map canvas, so the card position is computed
// relative to the view centre (getCenterWorldX/Y), which sits in the middle of the
// map element; the result is scaled from UI pixels to window pixels (uiScale).
#pragma once
#include <jni.h>

#include "game/javabridge.h"
#include "game/playerlist.h"
#include "game/uitree.h"

struct MapLabel {
    PlayerInfo info;
    float screenX = 0.0f;  // the player's anchor on the map, in screen pixels
    float screenY = 0.0f;
};

struct MapState {
    static constexpr int kMaxLabels = 48;

    bool open = false;     // the FULL world map is currently shown
    float uiScale = 1.0f;  // UI pixels -> screen pixels (the "UI scale" video option)
    int playersFound = 0;
    MapLabel labels[kMaxLabels];
    int count = 0;
};

class MapBridge {
public:
    // A visible map smaller than this fraction (both dimensions) of the UI canvas
    // is a widget (minimap), not the full screen map.
    static constexpr double kFullMapFraction = 0.5;

    // One map object found in the UI tree (also used by the F9 report).
    struct Found {
        jobject mapUI = nullptr;   // zombie.worldMap.UIWorldMap
        jobject wrapper = nullptr; // zombie.ui.AtomUIMap (B42) or null
        bool viaAtom = false;
        double originX = 0.0, originY = 0.0;  // position on the UI canvas
        bool visible = false;                 // wrapper AND map are visible
        double width = -1.0, height = -1.0;   // -1 when unreadable
    };

    // Refreshes the state; call once per frame from the render thread. viewportW/H
    // are the CLIENT size of the game window. `players` is the list the caller
    // refreshed this frame; `enabled` mirrors the menu checkbox (when off, nothing
    // is read and the state stays closed).
    void update(JavaBridge& bridge, const PlayerList& players, int viewportW, int viewportH, bool enabled);
    const MapState& state() const { return state_; }

    // F9: writes the whole UI tree (both frameworks) into the log file.
    void dumpUIReport(JavaBridge& bridge, int viewportW, int viewportH);

private:
    static bool collectVisitor(void* ctx, jobject element, int depth);
    int findMapCandidates(JNIEnv* env, Found* out, int maxOut);
    // Picks the full map among the candidates; sets `widgetOnly` when candidates
    // exist but all are too small / hidden (the arrows must stay on then).
    bool pickFullMap(const Found* cands, int n, double uiW, double uiH, Found& best, bool& widgetOnly) const;
    jobject getMapApi(JNIEnv* env, jobject mapUI);
    float computeUiScale(JNIEnv* env, int viewportW, int viewportH, int& screenW, int& screenH, int& uiW, int& uiH);
    bool worldToUI(JNIEnv* env, jobject api, float wx, float wy, float& uiX, float& uiY);
    void addLabel(JNIEnv* env, const PlayerInfo& info, jobject api, const Found& found, float uiScale);
    void logCandidates(int n, bool picked, const Found& best, bool widgetOnly, double uiW, double uiH) const;

    UiTree ui_;
    MapState state_;
    int viewportW_ = 0, viewportH_ = 0;  // the window client size

    // Cached lookups (classes are kept alive with global references).
    jclass coreCls_ = nullptr;         // zombie.core.Core
    jclass textureFboCls_ = nullptr;   // zombie.core.textures.TextureFBO
    jclass uiManagerCls_ = nullptr;    // zombie.ui.UIManager (for uiFbo)
    jfieldID uiFboField_ = nullptr;    // UIManager.uiFbo (static, B42)
    jmethodID fboGetWidth_ = nullptr, fboGetHeight_ = nullptr;
    jmethodID getApi_ = nullptr;          // UIWorldMap.getAPIv1()/getAPI()
    jmethodID worldToUiX_ = nullptr, worldToUiY_ = nullptr;
    jmethodID centerWX_ = nullptr, centerWY_ = nullptr;  // UIWorldMapV1.getCenterWorldX/Y()
    bool worldToUiDouble_ = false;
    bool centerView_ = false;  // labels are placed relative to the view centre
    jmethodID coreGetInstance_ = nullptr, getScreenWidth_ = nullptr, getScreenHeight_ = nullptr;
    jmethodID getOffscreenWidth_ = nullptr, getOffscreenHeight_ = nullptr;

    bool complainedTransform_ = false;
    bool complainedApi_ = false;
    bool complainedCentre_ = false;

    // Per-frame view state for the view-centred label placement.
    bool viewOk_ = false;
    float viewCanvasX_ = 0.0f, viewCanvasY_ = 0.0f;  // canvas coords of the view centre
    double elemW_ = 0.0, elemH_ = 0.0;               // the map element's size
    int lastLoggedCount_ = -1;

    // What worked, for the log.
    char transformNote_[64] = {};
    char playersNote_[64] = {};
    char mapNote_[96] = {};
};
