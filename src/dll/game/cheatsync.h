// Keeps the UNSAFE checkboxes in step with the game - the policy behind the toggles.
//
// Twice a second every cheat toggle is compared with the game:
//   * ON in the menu, ON in the game          -> nothing to do
//   * ON in the menu, OFF in the game         -> the game dropped it (new character after
//                                                death, respawn, or no permission): it is
//                                                re-applied ONCE, at most kMaxReapplies
//                                                times in a row; then the checkbox is
//                                                reset with a note instead of fighting
//                                                the game's anti-cheat forever
//   * OFF in the menu, ON in the game         -> the checkbox follows (switched on in the
//                                                game's own debug menu); menu open only
// Portable (no Windows), so the policy is unit-tested against the mock game.
#pragma once
#include "game/cheats.h"
#include "game/javabridge.h"
#include "ui/menu.h"

class CheatSync {
public:
    static constexpr unsigned kMaxReapplies = 3;     // bounded: never a loop against the game
    static constexpr unsigned long long kPeriodMs = 500;

    void sync(CheatSystem& cheats, JavaBridge& bridge, Menu& menu, unsigned long long nowMs);
    // The user clicked the toggle: a new attempt, the drop counter starts over.
    void noteUserClick(MenuAction action) { strikes_[static_cast<int>(action) & 63] = 0; }

private:
    unsigned char strikes_[64] = {};
    unsigned long long lastMs_ = 0;
};
