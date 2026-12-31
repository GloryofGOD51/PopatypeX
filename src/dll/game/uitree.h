// Доступ к дереву интерфейса игры; используется и поиском карты мира, и отчётом по F9.
//
// В Build 42 в одном дереве (UIManager.UI) перемешаны два фреймворка интерфейса:
//   * классический zombie.ui.UIElement (панели в старом стиле и Build 41, UIWorldMap);
//   * фреймворк «Atom» (zombie.ui.AtomUI, AtomUIMap и т.п.).
// Оба реализуют zombie.ui.UIElementInterface, геттеры которого возвращают УПАКОВАННЫЕ
// значения:
//     Boolean isVisible(), Double getX()/getY()/getWidth()/getHeight(),
//     UIElementInterface getParent()
// поэтому позиция, размер и видимость читаются через этот один интерфейс у любого
// элемента — открытых полей x/y/width/height/visible у AtomUI нет, и именно здесь
// ошибались прежние «полевые» читалки (скрытая карта Atom выглядела видимой).
//
// Дочерние элементы берутся из AtomUI.getNodes() или UIElement.getControls(); корневой
// список — UIManager.UI (поле; запасной путь — статический геттер getUI()).
#pragma once
#include <jni.h>

class UiTree {
public:
    // Прямоугольник элемента.
    struct Rect {
        double x = 0.0, y = 0.0;    // позиция относительно родителя
        double w = -1.0, h = -1.0;  // -1, если не прочиталось
        bool visible = true;        // isVisible(); true, если не прочиталось
        bool ok = false;            // размер прочитан
    };

    // Посетитель: вернуть false, чтобы остановить обход.
    using Visit = bool (*)(void* ctx, jobject element, int depth);

    // Находит все классы и методы (один раз). false, если UIManager недоступен.
    bool probe(JNIEnv* env);
    bool probed() const { return probed_; }

    // Обход всего дерева в ширину; не более `maxElements` посещений, глубина не больше 12.
    // Возвращает количество посещённых элементов (0, если дерево недоступно).
    int walk(JNIEnv* env, Visit visit, void* ctx, int maxElements = 1200) const;

    // Собственные позиция, размер и видимость элемента (геттеры UIElementInterface).
    bool rect(JNIEnv* env, jobject element, Rect& out) const;
    // Позиция x/y элемента плюс позиции всех его родителей: координаты на холсте интерфейса.
    bool absoluteOrigin(JNIEnv* env, jobject element, double& x, double& y) const;
    jobject parent(JNIEnv* env, jobject element) const;  // родительский элемент

    // Проверки типа и связь «карта Atom -> классическая карта».
    bool isAtom(JNIEnv* env, jobject element) const { return atomCls_ != nullptr && element != nullptr && env->IsInstanceOf(element, atomCls_); }
    bool isAtomMap(JNIEnv* env, jobject element) const { return atomMapCls_ != nullptr && element != nullptr && env->IsInstanceOf(element, atomMapCls_); }
    bool isWorldMap(JNIEnv* env, jobject element) const { return worldMapCls_ != nullptr && element != nullptr && env->IsInstanceOf(element, worldMapCls_); }
    bool isClassic(JNIEnv* env, jobject element) const { return uiElementCls_ != nullptr && element != nullptr && env->IsInstanceOf(element, uiElementCls_); }
    // AtomUIMap.getMapUI() (или поле `map`): обёрнутая карта zombie.worldMap.UIWorldMap.
    jobject atomMapUI(JNIEnv* env, jobject atomMap) const;

    // Одна строка в журнал с тем, что удалось найти (вызывается один раз после probe()).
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
    // Поле классического UIElement: быстрый путь для видимости (поле visible есть и в 42.23).
    // Позиция и размер читаются только через UIElementInterface; запасной путь через поля
    // x/y/width/height для сборок без интерфейса (Build 41) убран в версии 4.4.
    jfieldID visibleField_ = nullptr;
    jmethodID atomGetNodes_ = nullptr;       // AtomUI.getNodes()
    jmethodID atomGetParentNode_ = nullptr;  // AtomUI.getParentNode()
    jmethodID getControls_ = nullptr;        // UIElement.getControls()
    jfieldID controlsField_ = nullptr;       // UIElement.Controls
    jmethodID atomMapGetUI_ = nullptr;       // AtomUIMap.getMapUI()
    jfieldID atomMapField_ = nullptr;        // AtomUIMap.map
};
