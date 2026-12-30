// The item catalog behind the "Предметы" tab: every item script the game loaded.
//
// Build 42: zombie.scripting.ScriptManager.instance.getAllItems() -> ArrayList of
// zombie.scripting.objects.Item (modded items included - mod scripts load into the same
// manager). Loaded once; item scripts do not change while the game runs. Kept as a plain
// array so the menu can slice it cheaply.
#pragma once
#include <jni.h>

#include "game/javabridge.h"

// One entry of the item catalog.
struct CatalogEntry {
    char fullName[64];  // "Module.Name" - the string AddItem(String) expects
    char display[64];   // the localized display name (falls back to fullName)
};

class ItemCatalog {
public:
    static constexpr int kMaxItems = 16384;
    static constexpr int kNameMax = 64;

    // Reads every item once. False = not available yet (no VM / classes not found).
    bool ensure(JavaBridge& bridge);
    bool ready() const { return ready_; }
    int count() const { return count_; }
    const CatalogEntry* at(int i) const { return (i >= 0 && i < count_) ? &entries_[i] : nullptr; }
    void reset() { ready_ = false; count_ = 0; }

    // Case-insensitive substring search over both names (ASCII and Cyrillic folded).
    // Fills `out` with up to `max` entries starting at the `skip`-th match; `total`
    // receives the whole match count. Empty query matches everything.
    int search(const char* query, int skip, CatalogEntry* out, int max, int& total) const;

    // Gives `count` items to the local player: getInventory().AddItem(fullName).
    // Returns false with a note on failure.
    bool give(JavaBridge& bridge, const char* fullName, int count, char* note, size_t noteCap);

private:
    bool ready_ = false;
    int count_ = 0;
    CatalogEntry entries_[kMaxItems] = {};
    // resolved once (on the actual classes)
    jclass scriptManagerCls_ = nullptr;
    jfieldID smInstance_ = nullptr;      // ScriptManager.instance (static)
    jmethodID getAllItems_ = nullptr;    // ScriptManager.getAllItems() -> ArrayList
    jmethodID itemFullName_ = nullptr;   // Item.getFullName() -> "Module.Name"
    jmethodID itemDisplayName_ = nullptr;// Item.getDisplayName()
    jmethodID getInventory_ = nullptr;   // IsoGameCharacter.getInventory() -> ItemContainer
    jmethodID addItem_ = nullptr;        // ItemContainer.AddItem(String) -> InventoryItem
    jmethodID itemObsolete_ = nullptr;  // Item.getObsolete() - hidden legacy items
    jmethodID itemHidden_ = nullptr;    // Item.isHidden()
    jmethodID itemModule_ = nullptr;    // Item.getModuleName()
};
