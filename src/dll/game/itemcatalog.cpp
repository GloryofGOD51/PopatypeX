// Реализация каталога предметов (описание — в itemcatalog.h).
#include "game/itemcatalog.h"

#include <cstdio>
#include <cstring>

#include "core/jniutil.h"
#include "core/log.h"
#include "core/textutil.h"

using namespace jniutil;
using textutil::foldedContains;

// Загрузить каталог из игры (один раз). Возвращает true, когда каталог готов.
bool ItemCatalog::ensure(JavaBridge& bridge) {
    if (ready_) return true;
    JNIEnv* env = bridge.env();
    if (env == nullptr) return false;
    // Локальный кадр на 256 ссылок: ниже в цикле создаются ссылки на каждый предмет.
    if (env->PushLocalFrame(256) != JNI_OK) {
        clearException(env);
        return false;
    }
    bool ok = false;
    if (findClassOrNull(env, "zombie/scripting/ScriptManager", scriptManagerCls_)) {
        if (smInstance_ == nullptr) smInstance_ = staticFieldOrNull(env, scriptManagerCls_, "instance", "Lzombie/scripting/ScriptManager;");
        jobject sm = staticFieldObject(env, scriptManagerCls_, smInstance_);  // ScriptManager.instance
        if (sm != nullptr) {
            if (getAllItems_ == nullptr)
                getAllItems_ = methodOrNull(env, scriptManagerCls_, "getAllItems", "()Ljava/util/ArrayList;");
            jobject list = callObject(env, sm, getAllItems_);  // ArrayList<Item>
            if (list != nullptr) {
                const jclass listCls = env->GetObjectClass(list);
                const jmethodID size = methodOrNull(env, listCls, "size", "()I");
                const jmethodID get = methodOrNull(env, listCls, "get", "(I)Ljava/lang/Object;");
                const int n = listSize(env, list, size);
                int count = 0;
                for (int i = 0; i < n && count < kMaxItems; ++i) {
                    jobject item = listGet(env, list, get, i);
                    if (item == nullptr) continue;
                    // Методы класса Item ищем по первому же предмету.
                    if (itemFullName_ == nullptr) {
                        const jclass itemCls = env->GetObjectClass(item);
                        itemFullName_ = methodOrNull(env, itemCls, "getFullName", "()Ljava/lang/String;");
                        itemDisplayName_ = methodOrNull(env, itemCls, "getDisplayName", "()Ljava/lang/String;");
                        itemObsolete_ = methodOrNull(env, itemCls, "getObsolete", "()Z");
                        itemHidden_ = methodOrNull(env, itemCls, "isHidden", "()Z");
                        itemModule_ = methodOrNull(env, itemCls, "getModuleName", "()Ljava/lang/String;");
                    }
                    // Пропускаем то, что скрывают и собственные списки предметов игры:
                    // устаревшие, скрытые/служебные предметы и модуль мебели «Moveables».
                    if (callBoolean(env, item, itemObsolete_, false)) continue;
                    if (callBoolean(env, item, itemHidden_, false)) continue;
                    if (itemModule_ != nullptr) {
                        const jstring jm = static_cast<jstring>(callObject(env, item, itemModule_));
                        if (jm != nullptr) {
                            char module[32];
                            stringToUtf8(env, jm, module, sizeof(module));
                            if (strcmp(module, "Moveables") == 0) continue;
                        }
                    }
                    const jstring full = static_cast<jstring>(callObject(env, item, itemFullName_));
                    const jstring display = static_cast<jstring>(callObject(env, item, itemDisplayName_));
                    stringToUtf8(env, full, entries_[count].fullName, kNameMax);
                    stringToUtf8(env, display, entries_[count].display, kNameMax);
                    if (entries_[count].display[0] == '\0') {  // отображаемого имени нет — берём полное
                        const size_t len = strnlen(entries_[count].fullName, kNameMax - 1);
                        memcpy(entries_[count].display, entries_[count].fullName, len);
                        entries_[count].display[len] = '\0';
                    }
                    if (entries_[count].fullName[0] != '\0') ++count;
                }
                count_ = count;
                ready_ = count > 0;
                ok = ready_;
                pzlog::printf("menu: item catalog loaded: %d items", count);
            }
        }
    }
    env->PopLocalFrame(nullptr);
    return ok;
}

// Поиск: проходит по каталогу, считает ВСЕ совпадения (total), а в out кладёт только
// те, что попадают в окно [skip, skip + max).
int ItemCatalog::search(const char* query, int skip, CatalogEntry* out, int max, int& total) const {
    total = 0;
    if (out == nullptr || max <= 0) return 0;
    if (skip < 0) skip = 0;
    int filled = 0;
    for (int i = 0; i < count_; ++i) {
        const CatalogEntry& e = entries_[i];
        if (!foldedContains(e.fullName, query) && !foldedContains(e.display, query)) continue;  // не подходит
        if (total >= skip && filled < max) out[filled++] = e;
        ++total;
    }
    return filled;
}

// Выдать предмет игроку через инвентарь. Возвращает true, если игра выдала хоть один.
bool ItemCatalog::give(JavaBridge& bridge, const char* fullName, int count, char* note, size_t noteCap) {
    if (note != nullptr && noteCap > 0) note[0] = '\0';
    if (fullName == nullptr || fullName[0] == '\0') {
        snprintf(note, noteCap, "%s", u8"Предмет не выбран");
        return false;
    }
    JNIEnv* env = bridge.env();
    if (env == nullptr) {
        snprintf(note, noteCap, "%s", u8"нет JNI");
        return false;
    }
    if (env->PushLocalFrame(16) != JNI_OK) {
        clearException(env);
        return false;
    }
    bool ok = false;
    jobject p = bridge.localPlayer(env);
    if (p == nullptr) {
        snprintf(note, noteCap, "%s", u8"Персонаж не найден");
    } else {
        const jclass pCls = env->GetObjectClass(p);
        if (getInventory_ == nullptr)
            getInventory_ = methodOrNull(env, pCls, "getInventory", "()Lzombie/inventory/ItemContainer;");
        jobject inv = callObject(env, p, getInventory_);  // инвентарь игрока
        if (inv == nullptr) {
            snprintf(note, noteCap, "%s", u8"Инвентарь не найден");
        } else {
            const jclass invCls = env->GetObjectClass(inv);
            if (addItem_ == nullptr)
                addItem_ = methodOrNull(env, invCls, "AddItem", "(Ljava/lang/String;)Lzombie/inventory/InventoryItem;");
            if (addItem_ == nullptr) {
                snprintf(note, noteCap, "%s", u8"AddItem недоступен в этой сборке");
            } else {
                const jstring jname = env->NewStringUTF(fullName);  // имя предмета как Java-строка
                if (jname == nullptr || clearException(env)) {
                    snprintf(note, noteCap, "%s", u8"Имя предмета не создано");
                } else {
                    int given = 0;
                    const int cap = (count > 0 && count <= 100) ? count : 1;  // не больше 100 за раз
                    for (int i = 0; i < cap; ++i) {  // AddItem(String) возвращает новый предмет или null, если тип неизвестен
                        const jobject item = env->CallObjectMethod(inv, addItem_, jname);
                        if (clearException(env)) break;
                        if (item != nullptr) ++given;
                    }
                    if (given > 0) {
                        // Для сообщения ищем отображаемое имя предмета в каталоге.
                        char display[64] = {};
                        for (int i = 0; i < count_; ++i)
                            if (strcmp(entries_[i].fullName, fullName) == 0) {
                                snprintf(display, sizeof(display), "%s", entries_[i].display);
                                break;
                            }
                        snprintf(note, noteCap, u8"Выдано: %s x%d", display[0] != '\0' ? display : fullName, given);
                        ok = true;
                        pzlog::printf("menu: give '%s' x%d", fullName, given);
                    } else {
                        snprintf(note, noteCap, "%s", u8"Игра не выдала предмет (нет такого типа?)");
                    }
                }
            }
        }
    }
    env->PopLocalFrame(nullptr);
    return ok;
}
