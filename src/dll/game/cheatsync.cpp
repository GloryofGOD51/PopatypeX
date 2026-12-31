// Реализация сверки чекбоксов UNSAFE с игрой (описание — в cheatsync.h).
#include "game/cheatsync.h"

#include <cstdio>

#include "core/log.h"

void CheatSync::sync(CheatSystem& cheats, JavaBridge& bridge, Menu& menu, unsigned long long nowMs) {
    if (nowMs - lastMs_ < kPeriodMs) return;  // ещё не прошло 500 мс с прошлой сверки
    lastMs_ = nowMs;
    int count = 0;
    const CheatDef* defs = cheatList(count);
    char note[128];
    for (int i = 0; i < count; ++i) {
        const CheatDef& def = defs[i];
        const int slot = static_cast<int>(def.action) & 63;
        bool value = false;
        if (!cheats.read(bridge, def, value)) continue;  // в этой сборке нет геттера — пропускаем
        if (menu.isOn(def.action)) {
            if (value) {
                strikes_[slot] = 0;  // всё в порядке
                continue;
            }
            if (++strikes_[slot] > kMaxReapplies) {
                // Игра сбрасывает чит слишком часто: сдаёмся и снимаем галочку.
                menu.setToggle(def.action, false);
                snprintf(note, sizeof(note), u8"Игра сбрасывает «%s» - нет прав на этом сервере", def.label);
                menu.flash(false, note);
                pzlog::printf("cheats: %s dropped by the game %u times - checkbox reset", def.label, kMaxReapplies);
                continue;
            }
            cheats.set(bridge, def, true, note, sizeof(note));  // один повтор на каждый замеченный сброс
        } else if (menu.open && value) {
            menu.setToggle(def.action, true);  // чит включили в самой игре (её отладочное меню)
        }
    }
}
