#include "../flat_input.h"
#include "../flat_viewport.h"
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

// Exercise the same input router as the Windows, Android and iOS hosts, with
// deterministic hit targets and no dependency on a window, GPU or real pad.
struct PactGame {
    bool combat{}, mirrored{}, firing{};
    float mx{}, my{}, ax{}, ay{}, rx{}, ry{};
    int shots{};
    std::string device;
    std::vector<std::string> events;
    int count(const char *action) const {
        return int(std::count(events.begin(), events.end(), action));
    }
};

extern "C" int pact_game_width(PactGame *) { return 1280; }
extern "C" bool pact_game_in_combat(const PactGame *g) { return g->combat; }
extern "C" bool pact_game_left_handed(const PactGame *g) { return g->mirrored; }
extern "C" bool pact_game_is_button(PactGame *g, float u, float v) {
    if (g->combat && g->device == "pad")
        return v > .6f && v < .8f && u > .5f && u < .65f;
    return g->combat ? v >= .85f : u > .3f && u < .7f && v > .6f;
}
extern "C" void pact_game_event(PactGame *g, const char *action, float x, float y) {
    auto &name = g->events.emplace_back(action);
    if (name == "move") {
        g->mx = x;
        g->my = y;
    } else if (name == "aim") {
        g->ax = x;
        g->ay = y;
    } else if (name == "aim-stick") {
        g->rx = x;
        g->ry = y;
    } else if (name == "fire") {
        g->firing = x > 0;
        if (g->firing) ++g->shots;
    } else if (name == "touch" || name == "keyboard" || name == "pad")
        g->device = name;
    else if (name == "accept" || name == "click")
        g->combat = true;
    else if (name == "pause")
        g->combat = !g->combat;
    else if (name == "suspend")
        g->combat = false;
}

namespace {
void check(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}
bool near(float a, float b) { return std::abs(a - b) < .0001f; }

void touchOwnership() {
    PactGame g;
    pact::FlatInput input;
    input.setGame(&g);
    input.touch();
    input.touchDown(0, .2f, .3f);
    input.touchDown(1, .6f, .75f);
    input.touchMove(1, .8f, .5f);
    input.touchMove(0, .5f, .1f);
    check(g.combat && g.shots == 0 && g.mx == 0 && g.my == 0, "Signing must not steer or shoot");
    input.touchUp(1);
    input.touchUp(0);
    input.touchDown(5, -.08f, .45f);
    input.touchMove(5, .12f, .45f);
    check(near(g.mx, 1) && g.my == 0, "Allow a steering drag from a wide phone's side gutter");
    input.touchDown(8, .25f, .35f);
    input.touchMove(8, .85f, .35f);
    check(!g.firing && near(g.mx, 1), "Another finger on the steering side must not take over");
    input.touchDown(11, .66f, .32f);
    input.touchDown(7, .76f, .93f);
    input.touchMove(7, .07f, .75f);
    input.touchUp(7);
    check(g.shots == 1 && g.firing && g.count("click") == 2 && near(g.ax, .66f) &&
          near(g.ay, .32f) && near(g.mx, 1), "Combat button stole or moved an active finger");
    input.touchMove(11, .12f, .99f);
    check(near(g.ax, .12f) && g.count("click") == 2, "Dragging across a button must not press it");
    input.touchUp(5);
    check(g.mx == 0 && g.my == 0 && g.firing, "Releasing the movement finger stopped aiming");
    input.cancelTouches();
    check(!g.firing && g.mx == 0, "Cancellation left a held action");
    g.mirrored = true;
    input.touchDown(3, 1.12f, .5f);
    input.touchMove(3, 1.12f, .375f);
    input.touchDown(6, .26f, .4f);
    check(near(g.my, -1) && g.firing && near(g.ax, .26f), "Left-handed layout did not mirror both roles");
    g.combat = false;
    input.update();
    g.combat = true;
    input.update();
    input.touchMove(3, .7f, .2f);
    input.touchMove(6, .1f, .2f);
    check(!g.firing && g.mx == 0 && g.my == 0, "Automatic parley kept a stale drag");
    input.touchDown(1, .9f, -.05f);
    input.touchDown(2, .33f, 1.01f);
    input.touchMove(1, .6f, .5f);
    check(g.mx == 0 && !g.firing, "Vertical letterbox claimed a gesture");
}

void padActions() {
    PactGame g;
    pact::FlatInput input;
    input.setGame(&g);
    input.keyboard();
    pact::PadState pad;
    pad.lx = .12f;
    pad.ry = -.14f;
    input.pad(pad);
    check(g.device == "keyboard" && !pad.engaged(), "Stick drift changed the active device");
    pad.a = true;
    pad.ly = 1;
    input.padBaseline(pad);
    input.pad(pad);
    check(!g.combat && g.count("down") == 0, "Connection accepted a held button or stick");
    input.pad({});
    pad = {};
    pad.left = true;
    input.pad(pad);
    input.pad(pad);
    input.pad({});
    pad = {};
    pad.ly = .8f;
    input.pad(pad);
    pad.ly = .5f;
    input.pad(pad);
    pad.ly = .89f;
    input.pad(pad);
    check(g.count("left") == 1 && g.count("down") == 1, "Held navigation repeated");
    input.pad({});
    pad = {};
    pad.b = true;
    input.pad(pad);
    input.pad({});
    pad = {};
    pad.a = true;
    input.pad(pad);
    input.pad(pad);
    check(g.device == "pad" && g.count("back") == 1 && g.count("accept") == 1 &&
          g.combat && !g.count("parry"), "A and B must not leak from menu into combat");
    const auto tap = [&](bool pact::PadState::*button, const char *action) {
        input.pad({});
        pact::PadState pressed;
        pressed.*button = true;
        input.pad(pressed);
        input.pad(pressed);
        check(g.count(action) == 1, action);
    };
    tap(&pact::PadState::a, "parry");
    tap(&pact::PadState::b, "dash");
    tap(&pact::PadState::x, "parley");
    tap(&pact::PadState::y, "nova");
    tap(&pact::PadState::lb, "pact");
    pad = {};
    pad.lx = pad.ly = 1;
    pad.rx = -1;
    input.pad(pad);
    check(near(std::hypot(g.mx, g.my), 1) && g.mx > 0 && g.my > 0 && near(g.rx, -1) &&
          g.ry == 0 && g.firing, "Dual-stick movement, direction or shooting failed");
    input.pad({});
    check(!g.firing && !g.rx && !g.ry && !g.mx && !g.my, "Neutral sticks did not stop the ship and gun");
    input.pad(pad);
    pad.start = true;
    input.pad(pad);
    input.pad(pad);
    check(g.count("pause") == 1 && !g.combat && !g.firing && !g.mx && !g.rx, "Start did not pause cleanly");
    pad.start = false;
    input.pad(pad);
    pad.start = true;
    input.pad(pad);
    input.pad(pad);
    check(g.combat && !g.firing && !g.mx && !g.rx, "Resume reused held sticks before re-centering");
    input.pad({});
    pad.start = false;
    input.pad(pad);
    check(g.mx > 0 && g.firing, "Fresh input lost after resuming");
    input.keyboard();
    input.pad(pad);
    check(input.usingKeyboard() && !g.mx && !g.firing && !g.rx, "Held pad reclaimed keyboard input");
    input.padDisconnected();
    check(g.combat, "Idle controller disconnection paused a keyboard player");
    input.pad(pad);
    input.padDisconnected();
    check(!g.combat && !g.mx && !g.rx && !g.firing && g.count("suspend") == 1 &&
          input.usingKeyboard(), "Active disconnect did not pause and release input");
}

void changeDeviceMidBattle() {
    for (bool mirrored : {false, true}) {
        PactGame g;
        g.combat = true;
        g.mirrored = mirrored;
        pact::FlatInput input;
        input.setGame(&g);
        input.touch();
        pact::PadState pad;
        pad.lx = .9f;
        input.pad(pad);
        input.pad({});
        check(g.device == "pad", "Pad layout missing");
        input.touchDown(6, .57f, .71f);
        input.touchUp(6);
        check(g.device == "touch" && g.count("click") == 1 && !g.shots,
              "First tap missed the visible pad target");
        input.pad(pad);
        input.pad({});
        const float u = mirrored ? .94f : .06f;
        input.touchDown(7, u, .92f);
        input.touchMove(7, u + .05f, .92f);
        check(g.device == "touch" && g.count("click") == 1 && g.mx > 0,
              "Swapping layouts activated a previously invisible touch target");
        input.touchUp(7);
        input.touchDown(8, 1.f-u, .92f);
        input.touchUp(8);
        check(g.count("click") == 2 && !g.firing, "Next touch target was not active");
    }
}

void safeArea() {
    auto view = pact::fitViewport(2400, 1080, 1280, 800, {96, 0, 0, 40});
    check(view.w == 1664 && view.h == 1040 && view.x == 416 && view.y == 0, "Notch and system gesture area");
    check(near(view.u(1248), .5f) && near(view.v(520), .5f), "Blit and hit test disagree");
    view = pact::fitViewport(800, 1280, 1280, 800);
    check(view.w == 800 && view.h == 500 && view.y == 390, "Portrait letterbox");
    view = pact::fitViewport(1025, 640, 1280, 800);
    check(view.x == 0 && view.w == 1024 && view.h == 640, "Odd desktop window rounding");
    view = pact::fitViewport(1280, 800, 1280, 800, {800, 900, 800, 0});
    check(view.w == 1280 && view.h == 800, "Stale orientation insets invalidated viewport");
    check(!pact::fitViewport(0, 0, 1280, 800).w, "Minimized window had a usable viewport");
}
} // namespace

int main() {
    touchOwnership();
    padActions();
    changeDeviceMidBattle();
    safeArea();
    std::cout << "Touch ownership, mirrored controls, gamepad, suspend and safe-area checks passed.\n";
}
