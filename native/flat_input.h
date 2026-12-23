#pragma once

#include "game/pact_game.h"
#include <algorithm>
#include <cmath>

namespace pact {

// Hosts map their physical controls to these logical Xbox positions. Both axes
// run from -1 to +1, with right and down positive, independent of the platform.
struct PadState {
    float lx{}, ly{}, rx{}, ry{};
    bool up{}, down{}, left{}, right{};
    bool a{}, b{}, x{}, y{}, lb{}, start{};

    bool engaged() const {
        return up || down || left || right || a || b || x || y || lb || start ||
               std::hypot(lx, ly) > .24f || std::hypot(rx, ry) > .27f;
    }
};

class FlatInput {
    enum class Source { None, Keyboard, Touch, Pad };
    struct Stick {
        float x{}, y{};
        bool active() const { return x != 0 || y != 0; }
    };

    PactGame *game_ = nullptr;
    Source source_ = Source::None, fallback_ = Source::Keyboard;
    int moveFinger_ = -1, aimFinger_ = -1;
    float originX_{}, originY_{};
    PadState previous_;
    bool combat_ = false, waitLeft_ = false, waitRight_ = false;
    bool navigating_ = false, aiming_ = false;

    static Stick stick(float x, float y, float deadZone) {
        const float r = std::hypot(x, y);
        if (!std::isfinite(r) || r <= deadZone)
            return {};
        const float scale = std::min(1.f, (r - deadZone) / (1 - deadZone)) / r;
        return {x * scale, y * scale};
    }
    static Stick movement(const PadState &p) {
        if (p.left || p.right || p.up || p.down)
            return stick(float(p.right) - p.left, float(p.down) - p.up, 0);
        return stick(p.lx, p.ly, .24f);
    }
    static Stick aim(const PadState &p) { return stick(p.rx, p.ry, .27f); }

    void send(const char *action, float x = 0, float y = 0) {
        if (game_)
            pact_game_event(game_, action, x, y);
    }
    void parkSticks() {
        waitLeft_ = movement(previous_).active();
        waitRight_ = aim(previous_).active();
        navigating_ = false;
    }
    void release() {
        moveFinger_ = aimFinger_ = -1;
        aiming_ = false;
        send("move");
        send("fire");
        send("aim-stick");
    }
    void select(Source next) {
        if (source_ == next)
            return;
        if (source_ == Source::Pad)
            parkSticks();
        if (source_ != Source::None)
            release();
        source_ = next;
        if (next != Source::Pad)
            fallback_ = next;
        send(next == Source::Pad ? "pad" : next == Source::Touch ? "touch" : "keyboard");
        if (next != Source::Keyboard)
            send("aim", -1, -1);
    }
    void touchAim(float u, float v) {
        send("aim", std::clamp(u, 0.f, 1.f), std::clamp(v, 0.f, 1.f));
    }

  public:
    void setGame(PactGame *game) {
        *this = FlatInput{};
        game_ = game;
        combat_ = game && pact_game_in_combat(game);
    }
    void keyboard() { select(Source::Keyboard); }
    bool usingKeyboard() const { return source_ == Source::Keyboard; }
    void touch() { select(Source::Touch); }

    // Run after each simulation tick too. Automatic parley, victory and defeat
    // have no associated input edge on which to drop held controls.
    void update() {
        const bool fighting = game_ && pact_game_in_combat(game_);
        if (fighting == combat_)
            return;
        combat_ = fighting;
        parkSticks();
        release();
    }
    void suspend() {
        parkSticks();
        release();
        send("suspend");
        combat_ = game_ && pact_game_in_combat(game_);
    }

    // Coordinates include the visible instrument panels. Outside this area
    // the side gutters still support steering, but have no button targets.
    void touchDown(int id, float u, float v) {
        if (!game_ || id == -1 || id == moveFinger_ || id == aimFinger_ ||
            !std::isfinite(u) || !std::isfinite(v) || v < 0 || v > 1)
            return;
        update();
        // The first tap after a controller/keyboard input belongs to the
        // layout the player can see. Switching first would move combat keys
        // into the phone margins, potentially activating a different key.
        if (u >= 0 && u <= 1 && pact_game_is_button(game_, u, v)) {
            send("click", u, v);
            touch();
            update();
            return;
        }
        touch();
        if (!combat_)
            return;
        const bool steer = (u < .5f) != pact_game_left_handed(game_);
        if (steer) {
            if (moveFinger_ == -1) {
                moveFinger_ = id;
                originX_ = u;
                originY_ = v;
            }
        } else if (aimFinger_ == -1) {
            aimFinger_ = id;
            touchAim(u, v);
            send("fire", 1);
        }
    }
    void touchMove(int id, float u, float v) {
        if (id == -1 || !std::isfinite(u) || !std::isfinite(v))
            return;
        if (id == moveFinger_) {
            // 100 arena pixels = full speed in either direction.
            const auto m = stick((u - originX_) * (.01f * pact_game_width(game_)), (v - originY_) * 8.f, .06f);
            send("move", m.x, m.y);
        } else if (id == aimFinger_)
            touchAim(u, v);
    }
    void touchUp(int id) {
        if (id == -1)
            return;
        if (id == moveFinger_) {
            moveFinger_ = -1;
            send("move");
        }
        if (id == aimFinger_) {
            aimFinger_ = -1;
            send("fire");
            send("aim", -1, -1);
        }
    }
    void cancelTouches() {
        touchUp(moveFinger_);
        touchUp(aimFinger_);
    }

    // Newly connected or refocused controllers must release held buttons and
    // return their sticks to center before they can act on the current screen.
    void padBaseline(const PadState &p) {
        if (source_ == Source::Pad)
            release();
        previous_ = p;
        parkSticks();
    }
    void padDisconnected() {
        if (source_ == Source::Pad) {
            suspend();
            select(fallback_);
        }
        padBaseline({});
    }
    void pad(const PadState &p) {
        if (!game_)
            return;
        update();
        const auto old = previous_;
        previous_ = p;
        const auto l = movement(p), r = aim(p);
        if (!l.active())
            waitLeft_ = false;
        if (!r.active())
            waitRight_ = false;

        const bool accept = p.a && !old.a, back = p.b && !old.b;
        const bool parley = p.x && !old.x, nova = p.y && !old.y;
        const bool breach = p.lb && !old.lb, pause = p.start && !old.start;
        if (source_ != Source::Pad && !accept && !back && !parley && !nova && !breach && !pause &&
            (!l.active() || waitLeft_) && (!r.active() || waitRight_))
            return;
        select(Source::Pad);
        if (pause)
            send("pause");
        else if (!combat_) {
            // One navigation step per tilt, with hysteresis against stick noise.
            const auto amount = std::max(std::abs(l.x), std::abs(l.y));
            if (amount < .2f)
                navigating_ = false;
            if (back)
                send("back");
            else if (accept)
                send("accept");
            else if (!waitLeft_ && !navigating_ && amount > .4f) {
                navigating_ = true;
                if (std::abs(l.x) > std::abs(l.y))
                    send(l.x > 0 ? "right" : "left");
                else
                    send(l.y > 0 ? "down" : "up");
            }
        } else {
            if (!waitLeft_)
                send("move", l.x, l.y);
            if (!waitRight_ && r.active()) {
                send("aim-stick", r.x, r.y);
                if (!aiming_)
                    send("fire", 1);
                aiming_ = true;
            } else if (aiming_) {
                send("aim-stick");
                send("fire");
                aiming_ = false;
            }
            if (breach)
                send("pact");
            else if (parley)
                send("parley");
            else {
                if (accept)
                    send("parry");
                if (back)
                    send("dash");
                if (nova)
                    send("nova");
            }
        }
        update();
    }
};

} // namespace pact
