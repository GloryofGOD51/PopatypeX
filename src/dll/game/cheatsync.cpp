#include "game/cheatsync.h"

#include <cstdio>

#include "core/log.h"

void CheatSync::sync(CheatSystem& cheats, JavaBridge& bridge, Menu& menu, unsigned long long nowMs) {
    if (nowMs - lastMs_ < kPeriodMs) return;
    lastMs_ = nowMs;
    int count = 0;
    const CheatDef* defs = cheatList(count);
    char note[128];
    for (int i = 0; i < count; ++i) {
        const CheatDef& def = defs[i];
        const int slot = static_cast<int>(def.action) & 63;
        bool value = false;
        if (!cheats.read(bridge, def, value)) continue;  // no getter in this build
        if (menu.isOn(def.action)) {
            if (value) {
                strikes_[slot] = 0;
                continue;
            }
            if (++strikes_[slot] > kMaxReapplies) {
                menu.setToggle(def.action, false);
                snprintf(note, sizeof(note), u8"Игра сбрасывает «%s» - нет прав на этом сервере", def.label);
                menu.flash(false, note);
                pzlog::printf("cheats: %s dropped by the game %u times - checkbox reset", def.label, kMaxReapplies);
                continue;
            }
            cheats.set(bridge, def, true, note, sizeof(note));  // one re-apply per observed drop
        } else if (menu.open && value) {
            menu.setToggle(def.action, true);  // switched on in the game itself (its debug menu)
        }
    }
}
