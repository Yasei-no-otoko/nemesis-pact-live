#include "simulation.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace pact;
namespace {
constexpr float tick = 1.f / 120;
void check(bool condition, const char *label) {
    if (!condition)
        throw std::runtime_error(label);
}
void near(float a, float b) {
    if (std::fabs(a - b) > .03f)
        throw std::runtime_error("simulation diverged from web fixture");
}
void advance(Simulation &w, int frames, const Input &in = {}) {
    for (int i = 0; i < frames; ++i)
        w.step(tick, in);
}
void followsHandPosition() {
    Simulation w(Mode::FirstContact,"HAND");
    check(w.choose(0),"start position steering");
    Input in;
    in.followHand=true;
    in.targetX=w.p.x+140;
    in.targetY=w.p.y-80;
    const float startX=w.p.x;
    advance(w,1,in);
    check(w.p.x>startX && w.p.x-startX<=720*tick,"hand steering respects swept movement");
    advance(w,150,in);
    check(std::hypot(in.targetX-w.p.x,in.targetY-w.p.y)<.3f && w.p.vx==0 && w.p.vy==0,
          "stationary hand reaches a fixed destination");
    in.targetX=-200;
    in.targetY=-100;
    advance(w,190,in);
    check(std::hypot(w.p.x-pilotMinX,w.p.y-pilotMinY)<.3f,"playfield limits also bound the hand target");
}

// Fixtures from src/expansion.js and src/covenant.js at 120 Hz, desktop arena.
// Both implementations start the same seed, choose the same cards and receive
// the same input sequence. Small coordinate tolerances cover double -> float.
void sourceFixtures() {
    Simulation w(Mode::Expedition, "NEBULA");
    check(w.shop.size() == 3 && w.shop[0].id == "satellite" && w.shop[1].id == "razor" &&
              w.shop[2].id == "second",
          "seeded shop");
    check(!w.purchase(0), "insufficient funds");
    check(w.choose(1) && w.credits == 80 && w.choose(0), "salvage and mercy");
    Input in;
    in.mx = .5f;
    in.my = -.25f;
    advance(w, 300, in);
    near(w.p.x, 1021.66599f);
    near(w.p.y, 369.16701f);
    check(w.enemies.size() == 2 && w.enemies[0].type == Type::Spinner && w.enemies[1].type == Type::Turret,
          "formation types");
    near(w.enemies[0].x, 1109.76644f);
    near(w.enemies[0].y, 411.43502f);
    near(w.enemies[0].hp, 42);
    check(w.bullets.size() == 7, "formation projectiles");
    Simulation contact(Mode::FirstContact, "NEBULA");
    check(contact.choose(0), "left covenant");
    advance(contact, 240);
    near(contact.enemies[0].x, 746.77036f);
    near(contact.enemies[0].y, 257.36894f);
    near(contact.enemies[0].hp, 3456);
    near(contact.gunDamage, 144);
    check(contact.bullets.size() == 7, "first contact projectiles");

    // Five seconds without firing, one run per stage. The original pact
    // choice changes boss hull at stage 5 and freezes bullets at stages 2/6.
    constexpr std::array<int, 6> counts{75, 20, 51, 42, 79, 43}, hp{2400, 3600, 5100, 5600, 4760, 8200};
    constexpr std::array<float, 6> x{858.83492f, 858.83492f, 907.46490f, 851.67723f, 851.67723f, 851.67723f};
    for (int k = 0; k < 6; k++) {
        Simulation boss(Mode::Gauntlet, "PATTERNS");
        boss.stage = k;
        check(boss.choose(0) && boss.choose(0), "gauntlet setup");
        Input idle;
        idle.shoot = false;
        advance(boss, 600, idle);
        near(boss.enemies[0].x, x[k]);
        near(boss.enemies[0].y, k < 3 ? 282.04594f : 257.68352f);
        near(boss.enemies[0].maxHp, float(hp[k]));
        check(int(boss.bullets.size()) == counts[k], "per-boss volley counts");
        near(boss.p.hp, k == 2 ? 6.f : 7.f);
    }
}
void amendmentAndCombat() {
    Simulation w(Mode::FirstContact);
    Covenant overBudget{Covenant::Shield::Right, true, true, Covenant::Price::Fragile};
    check(!w.signCovenant(overBudget) && w.revision == 0, "unfunded unsigned pact");
    check(w.choose(0) && !w.choose(1), "distinct signature");
    check(!w.requestParley(), "early parley rejected");
    Input idle;
    idle.shoot = false;
    advance(w, 1000, idle);
    check(w.requestParley() && w.revision == 1, "parley unlocked");
    float before = w.time, hull = w.p.hp, boss = w.enemies[0].hp;
    advance(w, 30);
    check(w.time == before && w.enemies[0].hp == boss, "paused negotiation");
    check(w.choose(2) && w.amendments == 0 && w.revision == 2, "amended reflect/slow");
    check(w.time == before && w.p.hp == hull && w.enemies[0].hp == boss && w.zone().r == 0,
          "preserve live combat");
    w.bullets.clear();
    w.p.inv = 0;
    Bullet b;
    b.x = w.p.x;
    b.y = w.p.y - 40;
    w.bullets.push_back(b);
    idle.parry = true;
    w.step(tick, idle);
    check(w.parries == 1 && !w.bullets.back().hostile && w.bullets.back().reflected, "parry conversion");
    near(w.bullets.back().damage, 58 * 1.8f);
    idle.parry = false;
    idle.breach = true;
    w.step(tick, idle);
    check(w.broken && w.breaches == 1 && !w.requestParley(), "breach final");
    w.step(tick, idle);
    check(w.breaches == 1, "single breach per contract");
    Simulation shield(Mode::FirstContact);
    shield.choose(0);
    b.x = shield.zone().x - 100;
    b.y = shield.zone().y;
    b.vx = 5000;
    shield.bullets.push_back(b);
    idle.breach = false;
    shield.step(tick, idle);
    check(shield.shielded == 1 && shield.bullets.empty(), "swept shield intersection");
    shield.p.x = shield.zone().x;
    shield.p.y = shield.zone().y;
    shield.p.inv = 0;
    shield.lasers.push_back({shield.p.x - 100, shield.p.y, 0, .2f, 15, true});
    shield.step(tick, idle);
    check(shield.p.hp == 9, "shield does not block lasers");
    Simulation automatic(Mode::FirstContact);
    automatic.choose(1);
    advance(automatic, 2300, idle);
    check(automatic.phase == Phase::Parley && automatic.time >= 18, "automatic parley");
    check(automatic.cancelParley() && automatic.amendments == 1 && automatic.revision == 1,
          "cancel preserves amendment");
}
void campaignPlaysThrough(Mode mode, int sectorsExpected, int encountersExpected) {
    Simulation w(mode, "NEMESIS", Difficulty::Standard);
    int decisions = 0;
    for (int i = 0; i < 240000 && w.phase != Phase::Won && w.phase != Phase::Dead; i++) {
        if (w.phase == Phase::Combat) {
            w.step(tick, demoInput(w));
            continue;
        }
        check(advanceDemoMenu(w), "demo commits legal choice");
        ++decisions;
    }
    check(w.phase == Phase::Won && w.bossKills == sectorsExpected && w.encounters == encountersExpected &&
              w.parries > 0 && w.kills >= sectorsExpected && decisions > 0,
          "input-only campaign clear");
    std::cout << "Mode " << static_cast<int>(w.mode) << " cleared " << w.encounters << " encounters; "
              << w.bossKills << " bosses, " << w.kills << " enemies, " << w.parries << " parries.\n";
}
} // namespace
int main() {
    try {
        sourceFixtures();
        followsHandPosition();
        amendmentAndCombat();
        campaignPlaysThrough(Mode::FirstContact, 1, 1);
        campaignPlaysThrough(Mode::Classic, 3, 9);
        campaignPlaysThrough(Mode::Gauntlet, 6, 6);
        campaignPlaysThrough(Mode::Expedition, 6, 18);
        std::cout << "Native simulation checks passed.\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
