// Реализация доступа к дереву интерфейса (описание — в uitree.h).
#include "game/uitree.h"

#include "core/jniutil.h"
#include "core/log.h"

using namespace jniutil;

// Найти все классы, поля и методы. Выполняется один раз.
bool UiTree::probe(JNIEnv* env) {
    probed_ = true;
    findClassOrNull(env, "zombie/ui/UIManager", uiManagerCls_);
    findClassOrNull(env, "zombie/ui/UIElementInterface", elementIfCls_);
    findClassOrNull(env, "zombie/ui/AtomUI", atomCls_);
    findClassOrNull(env, "zombie/ui/AtomUIMap", atomMapCls_);
    findClassOrNull(env, "zombie/worldMap/UIWorldMap", worldMapCls_);
    findClassOrNull(env, "zombie/ui/UIElement", uiElementCls_);
    findClassOrNull(env, "java/util/List", listCls_);
    if (listCls_ != nullptr) {
        listSize_ = methodOrNull(env, listCls_, "size", "()I");
        listGet_ = methodOrNull(env, listCls_, "get", "(I)Ljava/lang/Object;");
    }
    // Корневой список элементов интерфейса.
    if (uiManagerCls_ != nullptr) {
        uiListField_ = staticFieldOrNull(env, uiManagerCls_, "UI", "Ljava/util/ArrayList;");
        if (uiListField_ == nullptr) uiListField_ = staticFieldOrNull(env, uiManagerCls_, "UI", "Ljava/util/List;");
        getUiList_ = staticMethodOrNull(env, uiManagerCls_, "getUI", "()Ljava/util/ArrayList;");
        if (getUiList_ == nullptr) getUiList_ = staticMethodOrNull(env, uiManagerCls_, "getUI", "()Ljava/util/List;");
    }
    // Геттеры интерфейса элемента (возвращают упакованные Boolean / Double).
    if (elementIfCls_ != nullptr) {
        ifVisible_ = methodOrNull(env, elementIfCls_, "isVisible", "()Ljava/lang/Boolean;");
        ifX_ = methodOrNull(env, elementIfCls_, "getX", "()Ljava/lang/Double;");
        ifY_ = methodOrNull(env, elementIfCls_, "getY", "()Ljava/lang/Double;");
        ifW_ = methodOrNull(env, elementIfCls_, "getWidth", "()Ljava/lang/Double;");
        ifH_ = methodOrNull(env, elementIfCls_, "getHeight", "()Ljava/lang/Double;");
        ifParent_ = methodOrNull(env, elementIfCls_, "getParent", "()Lzombie/ui/UIElementInterface;");
    }
    // Поля и методы классического UIElement.
    if (uiElementCls_ != nullptr) {
        visibleField_ = fieldOrNull(env, uiElementCls_, "visible", "Z");
        xField_ = fieldOrNull(env, uiElementCls_, "x", "D");
        yField_ = fieldOrNull(env, uiElementCls_, "y", "D");
        widthField_ = fieldOrNull(env, uiElementCls_, "width", "D");
        heightField_ = fieldOrNull(env, uiElementCls_, "height", "D");
        getControls_ = methodOrNull(env, uiElementCls_, "getControls", "()Ljava/util/ArrayList;");
        controlsField_ = fieldOrNull(env, uiElementCls_, "Controls", "Ljava/util/ArrayList;");
    }
    // Фреймворк Atom.
    if (atomCls_ != nullptr) {
        atomGetNodes_ = methodOrNull(env, atomCls_, "getNodes", "()Ljava/util/ArrayList;");
        atomGetParentNode_ = methodOrNull(env, atomCls_, "getParentNode", "()Lzombie/ui/AtomUI;");
    }
    if (atomMapCls_ != nullptr) {
        atomMapGetUI_ = methodOrNull(env, atomMapCls_, "getMapUI", "()Lzombie/worldMap/UIWorldMap;");
        atomMapField_ = fieldOrNull(env, atomMapCls_, "map", "Lzombie/worldMap/UIWorldMap;");
    }
    return uiManagerCls_ != nullptr && (uiListField_ != nullptr || getUiList_ != nullptr);
}

// Записать в журнал, что удалось найти (две строки).
void UiTree::logProbe() const {
    pzlog::printf("ui: classes uiManager=%d elementInterface=%d atom=%d atomMap=%d worldMap=%d uiElement=%d list=%d",
                  uiManagerCls_ != nullptr, elementIfCls_ != nullptr, atomCls_ != nullptr, atomMapCls_ != nullptr,
                  worldMapCls_ != nullptr, uiElementCls_ != nullptr, listCls_ != nullptr);
    pzlog::printf("ui: lookups uiListField=%d getUI()=%d isVisible=%d getX=%d getWidth=%d getParent=%d atomNodes=%d "
                  "getControls=%d atomMapUI=%d",
                  uiListField_ != nullptr, getUiList_ != nullptr, ifVisible_ != nullptr, ifX_ != nullptr, ifW_ != nullptr,
                  ifParent_ != nullptr, atomGetNodes_ != nullptr, getControls_ != nullptr || controlsField_ != nullptr,
                  atomMapGetUI_ != nullptr || atomMapField_ != nullptr);
}

// Обход дерева в ширину: элементы берутся из очереди, их дети добавляются в её конец.
int UiTree::walk(JNIEnv* env, Visit visit, void* ctx, int maxElements) const {
    if (uiManagerCls_ == nullptr || (uiListField_ == nullptr && getUiList_ == nullptr)) return 0;
    if (listSize_ == nullptr || listGet_ == nullptr) return 0;

    // Очередь элементов с их глубиной.
    struct Entry {
        jobject el;
        int depth;
    };
    Entry queue[1024];
    int head = 0, tail = 0;

    // Корневой список — все элементы верхнего уровня.
    jobject rootList = staticFieldObject(env, uiManagerCls_, uiListField_);
    if (rootList == nullptr) rootList = staticObject(env, uiManagerCls_, getUiList_);
    if (rootList == nullptr) return 0;

    // Добавить в очередь всех детей элемента (на глубине childDepth).
    const auto pushChildren = [&](jobject element, int childDepth) {
        if (childDepth > 12 || tail >= 1024) return;  // предел глубины и размера очереди
        jobject children = nullptr;
        if (isAtom(env, element)) children = callObject(env, element, atomGetNodes_);  // Atom: getNodes()
        if (children == nullptr && isClassic(env, element)) {                          // классика: getControls() / Controls
            children = callObject(env, element, getControls_);
            if (children == nullptr && controlsField_ != nullptr) {
                children = env->GetObjectField(element, controlsField_);
                if (clearException(env)) children = nullptr;
            }
        }
        if (children == nullptr) return;
        const int n = listSize(env, children, listSize_);
        for (int i = 0; i < n && tail < 1024; ++i) {
            if (jobject child = listGet(env, children, listGet_, i)) {
                queue[tail].el = child;
                queue[tail].depth = childDepth;
                ++tail;
            }
        }
    };

    const int n = listSize(env, rootList, listSize_);
    for (int i = 0; i < n && tail < 1024; ++i) {
        if (jobject element = listGet(env, rootList, listGet_, i)) {
            queue[tail].el = element;
            queue[tail].depth = 0;
            ++tail;
        }
    }

    // Сам обход.
    int visited = 0;
    while (head < tail && visited < maxElements) {
        const jobject element = queue[head].el;
        const int depth = queue[head].depth;
        ++head;
        ++visited;
        if (!visit(ctx, element, depth)) break;  // посетитель попросил остановиться
        pushChildren(element, depth + 1);
    }
    return visited;
}

// Прочитать позицию, размер и видимость элемента.
bool UiTree::rect(JNIEnv* env, jobject element, Rect& out) const {
    out = Rect();
    if (element == nullptr) return false;
    // Видимость: геттер интерфейса (оба фреймворка); поле классического элемента — быстрый путь.
    if (visibleField_ != nullptr && isClassic(env, element)) {
        const jboolean v = env->GetBooleanField(element, visibleField_);
        if (!clearException(env)) out.visible = v != JNI_FALSE;
    } else if (!boxedBoolean(env, element, ifVisible_, out.visible)) {
        out.visible = true;  // неизвестно — считаем видимым (проверка размера отсеет скрытые карты)
    }
    const bool classic = isClassic(env, element);
    // Прочитать одну величину: сначала геттер интерфейса, затем поле классического элемента.
    const auto read = [&](jmethodID getter, jfieldID field, double& v) {
        if (boxedDouble(env, element, getter, v)) return true;
        if (field != nullptr && classic) {  // запасной путь через поле (старые сборки без интерфейса)
            const double raw = env->GetDoubleField(element, field);
            if (!clearException(env)) {
                v = raw;
                return true;
            }
        }
        v = 0.0;
        return false;
    };
    const bool hasX = read(ifX_, xField_, out.x);
    const bool hasY = read(ifY_, yField_, out.y);
    const bool hasW = read(ifW_, widthField_, out.w);
    const bool hasH = read(ifH_, heightField_, out.h);
    out.ok = hasW && hasH;
    return hasX && hasY && out.ok;
}

// Родитель элемента (через интерфейс, для Atom — getParentNode()).
jobject UiTree::parent(JNIEnv* env, jobject element) const {
    jobject p = callObject(env, element, ifParent_);
    if (p == nullptr && isAtom(env, element)) p = callObject(env, element, atomGetParentNode_);
    return p;
}

// Абсолютная позиция: свои x/y плюс x/y всех родителей вверх по цепочке.
bool UiTree::absoluteOrigin(JNIEnv* env, jobject element, double& x, double& y) const {
    x = 0.0;
    y = 0.0;
    if (element == nullptr) return false;
    bool any = false;
    for (jobject p = element; p != nullptr;) {
        Rect r;
        if (rect(env, p, r)) {
            x += r.x;
            y += r.y;
            any = true;
        }
        jobject parentObj = parent(env, p);
        if (parentObj == nullptr || env->IsSameObject(parentObj, p)) break;  // корень / защита от ссылки на себя
        p = parentObj;
    }
    return any;
}

// Классическая карта внутри обёртки Atom: getMapUI() или поле map.
jobject UiTree::atomMapUI(JNIEnv* env, jobject atomMap) const {
    if (atomMap == nullptr) return nullptr;
    jobject mapUI = callObject(env, atomMap, atomMapGetUI_);
    if (mapUI == nullptr && atomMapField_ != nullptr) {
        mapUI = env->GetObjectField(atomMap, atomMapField_);
        if (clearException(env)) mapUI = nullptr;
    }
    return mapUI;
}
