#pragma once

#include "../flat_input.h"

namespace pact {

// An input can change a menu while the worker is still drawing an older
// screen. A new request acknowledges that the preceding packet reached
// present. Only a packet submitted AFTER the change can unlock that menu.
// This is entirely UI-thread state. No sleeps or input queue are needed.
class DesktopInputGuard {
    enum class Stage { NeedsPacket, Submitted, Visible };
    Stage stage = Stage::NeedsPacket;

  public:
    void changed() { stage = Stage::NeedsPacket; }
    void submitted() {
        if (stage == Stage::NeedsPacket)
            stage = Stage::Submitted;
    }
    void presented() {
        if (stage == Stage::Submitted)
            stage = Stage::Visible;
    }
    bool visible() const { return stage == Stage::Visible; }
    bool menuPress() {
        if (!visible())
            return false;
        changed();
        return true;
    }

    void pad(PactGame *game, FlatInput &controls, const PadState &previous, const PadState &current) {
        const bool flight = pact_game_in_combat(game);
        if (!flight) {
            if (!visible() && current.engaged()) {
                // Keep the default focus on the safe button while a confirmation
                // is unseen. Consume held sticks and buttons until release.
                controls.padBaseline(current);
                return;
            }
            if ((current.a && !previous.a) || (current.b && !previous.b) ||
                (current.start && !previous.start))
                changed();
        }
        controls.pad(current);
        if (flight != pact_game_in_combat(game))
            changed();
    }

    void disconnected(PactGame *game, FlatInput &controls, bool focused) {
        controls.padDisconnected();
        // Losing the controller pauses play. It does not background the app
        // or silence the menu if this window still owns keyboard focus.
        if (focused)
            pact_game_event(game, "foreground", 0, 0);
        changed();
    }
};

} // namespace pact
