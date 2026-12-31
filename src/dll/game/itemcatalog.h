// Каталог предметов для вкладки «Предметы»: все скрипты предметов, загруженные игрой.
//
// Build 42: zombie.scripting.ScriptManager.instance.getAllItems() -> ArrayList из
// zombie.scripting.objects.Item (предметы из модов тоже входят — их скрипты попадают в
// тот же менеджер). Загружается один раз: пока игра работает, скрипты предметов не
// меняются. Хранится простым массивом, чтобы меню могло дёшево «резать» его на страницы.
#pragma once
#include <jni.h>

#include "game/javabridge.h"

// Одна запись каталога.
struct CatalogEntry {
    char fullName[64];  // «Module.Name» — строка, которую ожидает AddItem(String)
    char display[64];   // локализованное отображаемое имя (если нет — копия fullName)
};

class ItemCatalog {
public:
    static constexpr int kMaxItems = 16384;  // максимум предметов в каталоге
    static constexpr int kNameMax = 64;      // максимум символов в имени

    // Читает все предметы один раз. false = пока недоступно (нет Java-машины / классов).
    bool ensure(JavaBridge& bridge);
    bool ready() const { return ready_; }
    int count() const { return count_; }
    const CatalogEntry* at(int i) const { return (i >= 0 && i < count_) ? &entries_[i] : nullptr; }
    void reset() { ready_ = false; count_ = 0; }  // забыть каталог (загрузится заново)

    // Поиск подстроки без учёта регистра по обоим именам (латиница и кириллица).
    // Заполняет `out` не более чем `max` записями, начиная с совпадения номер `skip`;
    // в `total` попадает общее число совпадений. Пустой запрос подходит под всё.
    int search(const char* query, int skip, CatalogEntry* out, int max, int& total) const;

    // Выдать локальному игроку `count` предметов: getInventory().AddItem(fullName).
    // При неудаче возвращает false и пишет причину в note.
    bool give(JavaBridge& bridge, const char* fullName, int count, char* note, size_t noteCap);

private:
    bool ready_ = false;     // каталог загружен
    int count_ = 0;          // сколько записей заполнено
    CatalogEntry entries_[kMaxItems] = {};
    // Найденные классы и методы (один раз, по настоящим классам игры)
    jclass scriptManagerCls_ = nullptr;
    jfieldID smInstance_ = nullptr;      // ScriptManager.instance (статическое поле)
    jmethodID getAllItems_ = nullptr;    // ScriptManager.getAllItems() -> ArrayList
    jmethodID itemFullName_ = nullptr;   // Item.getFullName() -> «Module.Name»
    jmethodID itemDisplayName_ = nullptr;// Item.getDisplayName()
    jmethodID getInventory_ = nullptr;   // IsoGameCharacter.getInventory() -> ItemContainer
    jmethodID addItem_ = nullptr;        // ItemContainer.AddItem(String) -> InventoryItem
    jmethodID itemObsolete_ = nullptr;  // Item.getObsolete() — устаревшие предметы
    jmethodID itemHidden_ = nullptr;    // Item.isHidden()
    jmethodID itemModule_ = nullptr;    // Item.getModuleName()
};
