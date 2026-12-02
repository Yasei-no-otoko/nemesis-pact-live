#include "../render/xr_hands.h"
#include <stdexcept>

using namespace hands;
namespace {
void expect(bool yes, const char *why) {
    if (!yes)
        throw std::runtime_error(why);
}
bool near(float x, float y) { return std::abs(x - y) < .001f; }
Pointer tracked(float x, float y, bool optical = true) {
    return {true, true, false, false, false, optical, {x, y}};
}
void pinch(Pointer &p) {
    p.down = true;
    p.changed = true;
}
void release(Pointer &p) {
    p.down = false;
    p.changed = true;
}

void independentHands() {
    Controls c;
    Pointers p{tracked(.3f, .5f), tracked(.71f, .4f), tracked(.95f, .1f, false)};
    auto tick = [&] { return c.update(p, true, false, 0, 0); };
    tick();
    pinch(p[Left]);
    pinch(p[Right]);
    auto o = tick();
    expect(o.movedBy == Left && o.firedBy == Right && o.clickedBy < 0, "simultaneous combat pinches");
    p[Left].changed = p[Right].changed = false;
    p[Left].point = {.35f, .45f};
    o = tick();
    expect(near(o.moveX, .4f) && near(o.moveY, -.4f) && near(o.aim.x, .71f), "left drag and right aim");
    release(p[Right]);
    tick();
    p[Right].overButton = true;
    pinch(p[Right]);
    o = tick();
    expect(o.clickedBy == Right && o.firedBy < 0 && o.movedBy == Left, "skill while moving");
    p[Right].overButton = false;
    p[Right].changed = false;
    expect(tick().firedBy < 0, "held skill never leaks into fire");
    release(p[Right]);
    tick();
    pinch(p[Right]);
    tick();
    p[Left] = {};
    o = tick();
    expect(o.movedBy < 0 && o.firedBy == Right && near(o.moveX, 0),
           "left tracking loss releases only movement");
    p[Left] = tracked(.33f, .4f);
    pinch(p[Left]);
    expect(tick().movedBy < 0, "tracking regained with pinched hand");
    release(p[Left]);
    tick();
    pinch(p[Left]);
    expect(tick().movedBy == Left, "new left pinch re-arms movement");
    p[Right].point = {};
    expect(tick().firedBy < 0, "offboard stops fire");
    p[Right].point = {.6f, .6f};
    expect(tick().firedBy < 0, "held return does not restart fire");
}

void menusAndGaze() {
    Controls c;
    Pointers p{tracked(.18f, .5f), tracked(.72f, .5f), tracked(.9f, .8f, false)};
    Point gaze{.52f, .28f};
    auto tick = [&](Point eye = {}) { return c.update(p, false, false, 0, 0, eye); };
    auto o = tick();
    expect(near(o.aim.x, .72f) && o.clickedBy < 0, "idle mouse cannot steal hover");
    const auto initial = p;
    p[Left].point = p[Right].point = {};
    expect(!tick().aim.hit(), "stationary ghost mouse cannot steal off-board hands");
    p = initial;
    tick();
    p[Left].point.x = .24f;
    expect(near(tick().aim.x, .24f), "deliberate left hand hover");
    o = tick(gaze);
    expect(near(o.aim.x, .52f) && o.clickedBy < 0, "gaze has no dwell activation");
    p[Left].point = {};
    pinch(p[Left]);
    o = tick(gaze);
    expect(o.clickedBy == Left && o.gazeClick && near(o.click.y, .28f), "offboard tracked hand confirms gaze");
    expect(tick(gaze).clickedBy < 0, "held pinch never repeats");
    release(p[Left]);
    tick();
    p[Left].point = {.2f, .2f};
    pinch(p[Right]);
    pinch(p[Left]);
    o = tick();
    expect(o.clickedBy == Right && near(o.click.x, .72f), "one action per simultaneous pinch");
    // Signing by pinch and arriving in combat must not immediately move or fire.
    o = c.update(p, true, false, 0, 0, gaze);
    expect(o.clickedBy < 0 && o.firedBy < 0 && o.movedBy < 0 && near(o.aim.x, .72f),
           "screen transition hold suppression");
    p[Left] = {};
    p[Right] = {};
    tick();
    pinch(p[Mouse]);
    o = tick(gaze);
    expect(o.clickedBy == Mouse && !o.gazeClick && near(o.click.x, .9f), "puck click uses its direct ray");
    Controls restarted;
    o = restarted.update(p, false, false, 0, 0);
    expect(o.clickedBy < 0, "focus regained with click held");
}

void singlePointer() {
    Controls c;
    Pointers p{};
    p[Mouse] = tracked(.23f, .5f, false);
    auto tick = [&] { return c.update(p, true, false, 0, 0); };
    tick();
    pinch(p[Mouse]);
    tick();
    p[Mouse].point.x = .31f;
    auto o = tick();
    expect(o.movedBy == Mouse && near(o.moveX, .64f) && o.firedBy < 0, "one puck can drag on left half");
    release(p[Mouse]);
    tick();
    p[Mouse].point.x = .71f;
    pinch(p[Mouse]);
    o = tick();
    expect(o.firedBy == Mouse && o.movedBy < 0, "one puck fires on right half");
    release(p[Mouse]);
    tick();
    p[Mouse].overButton = true;
    pinch(p[Mouse]);
    o = tick();
    expect(o.clickedBy == Mouse && o.firedBy < 0, "puck taps combat action tile");
    p = {};
    p[Right] = tracked(.2f, .3f);
    tick();
    pinch(p[Right]);
    o = tick();
    expect(o.firedBy == Right && o.movedBy < 0,
           "optical right hand still fires across whole arena when left missing");
    o = c.update(p, true, true, .9f, -.5f);
    expect(near(o.moveX, .9f) && near(o.moveY, -.5f), "controller stick preserved");
}
void combatHudGaze() {
    Controls c;
    Pointers p{tracked(.14f, .88f), tracked(.58f, .21f), tracked(.9f, .8f, false)};
    Point tile{.94f, .05f}; // Only a confirmed actionable UI hit is supplied by the adapter.
    auto tick = [&](Point target) { return c.update(p, true, true, 0, 0, target); };
    auto o = tick(tile);
    expect(near(o.aim.x, .58f) && near(o.uiAim.x, .94f) && o.clickedBy < 0, "HUD gaze is a distinct cursor");
    p[Left].overButton = true;
    pinch(p[Left]);
    tick(tile);
    p[Left].point.x = .19f;
    pinch(p[Right]);
    o = tick(tile);
    expect(o.movedBy == Left && near(o.moveX, .4f) && o.firedBy < 0 && o.clickedBy == Right && o.gazeClick,
           "left drag remains independent during gaze and pinch on combat HUD");
    expect(near(o.aim.x, .58f) && near(o.click.x, .94f), "gaze HUD action never redirects weapon");
    release(p[Right]);
    tick(tile);
    p[Right].point = {};
    pinch(p[Right]);
    o = tick(tile);
    expect(o.clickedBy == Right && o.movedBy == Left && !o.aim.hit(),
           "off-board pinch confirms HUD without mouse stealing aim");
    release(p[Right]);
    p[Right].point = {.52f, .2f};
    tick({});
    pinch(p[Right]);
    o = tick({});
    expect(o.firedBy == Right && !o.uiAim.hit() && o.clickedBy < 0,
           "gaze misses buttons and physical firing works");
    o = tick(tile);
    expect(o.firedBy == Right && o.clickedBy < 0, "moving gaze cannot activate a HUD button while firing");
    p[Right].tracked = false;
    p[Right].point = {};
    tick(tile);
    p[Right].tracked = true;
    p[Right].changed = true;
    o = tick(tile);
    expect(o.clickedBy < 0 && o.firedBy < 0, "reacquiring held pinched hand does not confirm gazed-at HUD");
}
} // namespace
int main() {
    independentHands();
    menusAndGaze();
    singlePointer();
    combatHudGaze();
}
