// Access to the game's UI tree, shared by the world-map lookup and the F9 report.
//
// Build 42 mixes two UI frameworks in one tree (UIManager.UI):
//   * classic zombie.ui.UIElement (Build 41 and older-style panels, UIWorldMap),
//   * the "Atom" framework (zombie.ui.AtomUI, AtomUIMap ...).
// Both implement zombie.ui.UIElementInterface, whose getters return BOXED values:
//     Boolean isVisible(), Double getX()/getY()/getWidth()/getHeight(),
//     UIElementInterface getParent()
// so position, size and visibility are read through that one interface for every
// element - there are no public x/y/width/height/visible fields on AtomUI, which is
// exactly where the earlier field-only readers failed (a hidden Atom map looked visible).
//
// Children come from AtomUI.getNodes() or UIElement.getControls(); the root list is
// UIManager.UI (field, with a getUI() static getter as the fallback).
#pragma once
#include <jni.h>

class UiTree {
public:
    struct Rect {
        double x = 0.0, y = 0.0;    // position relative to the parent
        double w = -1.0, h = -1.0;  // -1 when unreadable
        bool visible = true;        // isVisible(); true when unreadable
        bool ok = false;            // the size was read
    };

    // Visitor: return false to stop the walk.
    using Visit = bool (*)(void* ctx, jobject element, int depth);

    // Resolves every class/member once. False when UIManager is not available.
    bool probe(JNIEnv* env);
    bool probed() const { return probed_; }

    // Breadth-first over the whole tree; up to `maxElements` visits, depth <= 12.
    // Returns the number of visited elements (0 when the tree is unavailable).
    int walk(JNIEnv* env, Visit visit, void* ctx, int maxElements = 1200) const;

    // The element's own position, size and visibility (UIElementInterface getters).
    bool rect(JNIEnv* env, jobject element, Rect& out) const;
    // The element's x/y plus every ancestor's: the position on the UI canvas.
    bool absoluteOrigin(JNIEnv* env, jobject element, double& x, double& y) const;
    jobject parent(JNIEnv* env, jobject element) const;

    // Kind tests and the Atom -> classic map link.
    bool isAtom(JNIEnv* env, jobject element) const { return atomCls_ != nullptr && element != nullptr && env->IsInstanceOf(element, atomCls_); }
    bool isAtomMap(JNIEnv* env, jobject element) const { return atomMapCls_ != nullptr && element != nullptr && env->IsInstanceOf(element, atomMapCls_); }
    bool isWorldMap(JNIEnv* env, jobject element) const { return worldMapCls_ != nullptr && element != nullptr && env->IsInstanceOf(element, worldMapCls_); }
    bool isClassic(JNIEnv* env, jobject element) const { return uiElementCls_ != nullptr && element != nullptr && env->IsInstanceOf(element, uiElementCls_); }
    // AtomUIMap.getMapUI() (or the `map` field): the wrapped zombie.worldMap.UIWorldMap.
    jobject atomMapUI(JNIEnv* env, jobject atomMap) const;

    // One log line with what was resolved (called once after probe()).
    void logProbe() const;

private:
    bool probed_ = false;
    jclass uiManagerCls_ = nullptr;    // zombie.ui.UIManager
    jclass elementIfCls_ = nullptr;    // zombie.ui.UIElementInterface
    jclass atomCls_ = nullptr;         // zombie.ui.AtomUI
    jclass atomMapCls_ = nullptr;      // zombie.ui.AtomUIMap
    jclass worldMapCls_ = nullptr;     // zombie.worldMap.UIWorldMap
    jclass uiElementCls_ = nullptr;    // zombie.ui.UIElement
    jclass listCls_ = nullptr;         // java.util.List
    jfieldID uiListField_ = nullptr;   // UIManager.UI
    jmethodID getUiList_ = nullptr;    // UIManager.getUI()
    jmethodID listSize_ = nullptr, listGet_ = nullptr;
    jmethodID ifVisible_ = nullptr, ifX_ = nullptr, ifY_ = nullptr, ifW_ = nullptr, ifH_ = nullptr, ifParent_ = nullptr;
    // Classic UIElement fields: the fast path, and the fallback for builds without
    // UIElementInterface (the interface appeared during Build 42).
    jfieldID visibleField_ = nullptr, xField_ = nullptr, yField_ = nullptr, widthField_ = nullptr, heightField_ = nullptr;
    jmethodID atomGetNodes_ = nullptr;       // AtomUI.getNodes()
    jmethodID atomGetParentNode_ = nullptr;  // AtomUI.getParentNode()
    jmethodID getControls_ = nullptr;        // UIElement.getControls()
    jfieldID controlsField_ = nullptr;       // UIElement.Controls
    jmethodID atomMapGetUI_ = nullptr;       // AtomUIMap.getMapUI()
    jfieldID atomMapField_ = nullptr;        // AtomUIMap.map
};
