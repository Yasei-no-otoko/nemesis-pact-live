#include "simulation.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string_view>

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

    // Five seconds without firing on the neutral route, one run per stage.
    // The first pact changes boss hull at stage 5 and freezes bullets at 2/6.
    constexpr std::array<int, 6> counts{75, 20, 51, 42, 79, 43}, hp{2400, 3600, 5100, 5600, 4760, 8200};
    constexpr std::array<float, 6> x{858.83492f, 858.83492f, 907.46490f, 851.67723f, 851.67723f, 851.67723f};
    for (int k = 0; k < 6; k++) {
        Simulation boss(Mode::Gauntlet, "PATTERNS");
        boss.stage = k;
        check(boss.choose(1) && boss.choose(0), "gauntlet setup");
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
Input coast() {
    Input input;
    input.shoot = false;
    return input;
}
bool same(const Covenant &a, const Covenant &b) {
    return a.shield == b.shield && a.slow == b.slow && a.charged == b.charged && a.price == b.price;
}
void firstContactOffers() {
    using Shield = Covenant::Shield;
    using Price = Covenant::Price;
    for (int i = 0; i < 3; ++i) {
        Simulation w;
        const auto preview = w.previewCovenant(i);
        check(w.canChoose(i) && w.choose(i) && same(w.covenant, preview), "preview matches selected card");
    }
    for (int pos = 0; pos < 4; ++pos)
        for (int flags = 0; flags < 4; ++flags)
            for (int cost = 0; cost < 4; ++cost) {
                Simulation w;
                const Covenant initial{Shield(pos), bool(flags & 1), bool(flags & 2), Price(cost)};
                const int points = (pos ? 2 : 0) + int(initial.slow) + int(initial.charged);
                const bool valid = points > 0 && points <= ((cost == 1 || cost == 2) ? 3 : 2);
                check(w.canSignCovenant(initial) == valid && w.signCovenant(initial) == valid,
                      "custom terms validate effects and price");
                if (!valid)
                    continue;
                w.time = 8;
                check(w.requestParley() && w.choices.size() == 3, "custom parley opens");
                const auto a = w.previewCovenant(1), b = w.previewCovenant(2);
                check(same(initial, w.previewCovenant(0)) && !same(initial, a) && !same(initial, b) &&
                          !same(a, b) && w.canChoose(1) && w.canChoose(2),
                      "two distinct counteroffers for every legal opening");
                check(!w.canChoose(0) && !w.choose(0) && !w.canSignCovenant(initial) &&
                          !w.signCovenant(initial) && w.amendments == 1 && w.revision == 1,
                      "same terms cannot spend the amendment");
                w.bullets.push_back({});
                w.bullets[0].vx = 113;
                check(w.choose(1) && same(w.covenant, a) && w.bullets[0].vx == 113 && !w.choose(1) &&
                          w.amendments == 0 && w.revision == 2,
                      "first contact amendment is atomic and preserves live rounds");
            }
}
// Skip the two normal waves only in these isolated boss fixtures. All route,
// pact, phase-change and amendment decisions go through the public API.
Simulation bossFight(int stage, int offer, Difficulty level = Difficulty::Standard,
                     Airframe ship = Airframe::Vanguard, const std::string &seed = "TEST-PACT") {
    Simulation w(Mode::Expedition, seed, level, ship);
    w.stage = stage;
    check(w.choose(0), "boss fixture route");
    w.wave = 2;
    check(w.choose(offer) && w.enemies.size() == 1 && w.enemies[0].type == Type::Boss, "boss fixture contract");
    return w;
}
void changePattern(Simulation &w, float fraction = .6f) {
    auto &boss = w.enemies.front();
    boss.hp = boss.maxHp * fraction;
    boss.spawn = boss.stun = 0;
    boss.fire = boss.special = 60;
    w.step(tick, coast());
}
void gauntletRoutes() {
    constexpr float scale[]{.9f, 1.f, 1.15f};
    constexpr int credits[]{24, 30 + 38, 45 + 60};
    for (int route = 0; route < 3; ++route) {
        Simulation campaign(Mode::Expedition, "ROUTES");
        check(campaign.choices[0].benefit == "Heal 2 hull. Fewer enemies." &&
                  campaign.choices[2].price == "More enemies. Elite hull +40%." && campaign.choose(route),
              "regular expedition keeps its wave modifiers");
        campaign.wave = 2;
        check(campaign.choose(0), "expedition boss");
        near(campaign.enemies.front().maxHp, float(sectors[0].bossHp));

        // No Witnesses removes every add on these three bosses. The risk
        // and reward must still depend on the route throughout the fight.
        for (int stage : {1, 3, 5}) {
            Simulation w(Mode::Gauntlet, "ROUTES");
            w.stage = stage;
            w.p.hp = 2;
            check(w.choices[0].benefit == "Heal 2 hull. Boss hull -10%." &&
                      w.choices[2].price == "Boss hull +15%." && w.choose(route),
                  "gauntlet shows its boss modifiers");
            near(w.p.hp, route == 0 ? 4.f : 2.f);
            check(w.choose(stage == 3 ? 1 : 2) && w.pactId == "duel" && w.enemies.size() == 1,
                  "gauntlet No Witnesses");
            near(w.enemies.front().maxHp, sectors[stage].bossHp * scale[route]);
            near(w.enemies.front().hp, w.enemies.front().maxHp);
            changePattern(w);
            w.enemies.front().stun = w.enemies.front().special = 0;
            w.step(tick, coast());
            check(!w.lasers.empty() && w.enemies.size() == 1, "special attack cannot summon witnesses");

            w.enemies.front().hp = 1;
            Input finish = coast();
            finish.nova = true;
            w.step(tick, finish);
            advance(w, 160, coast());
            check(w.bossKills == 1 && w.credits == 50 + credits[route], "route credits including boss bonus");
            if (stage == 1) {
                const int next = (route + 1) % 3;
                check(w.phase == Phase::Upgrade && w.choose(0) && w.phase == Phase::Route &&
                          w.choose(next) && w.choose(1) && w.stage == 2,
                      "choose a different route after a gauntlet refit");
                near(w.enemies.front().maxHp, sectors[2].bossHp * scale[next]);
            }
        }
    }
    Simulation glass(Mode::Gauntlet, "ROUTES", Difficulty::Veteran);
    check(glass.choose(2) && glass.choose(2) && glass.pactId == "glass", "elite glass setup");
    const float base = sectors[0].bossHp * 1.15f * 1.25f;
    near(glass.enemies.front().maxHp, base * .7f);
    Input breach = coast();
    breach.breach = true;
    glass.step(tick, breach);
    check(glass.broken, "breach accepted");
    near(glass.enemies.front().maxHp, base);
}
void expeditionParley() {
    Simulation regular(Mode::Expedition);
    check(regular.choose(0) && regular.choose(0), "normal wave");
    regular.time = 60;
    check(!regular.canParley() && !regular.requestParley(), "normal waves never offer a parley");
    Simulation gauntlet(Mode::Gauntlet);
    check(gauntlet.choose(0) && gauntlet.choose(0), "gauntlet launch");
    changePattern(gauntlet);
    check(!gauntlet.canParley() && gauntlet.parleyNotice == 0, "gauntlet rules unchanged");

    auto w = bossFight(0, 1);
    w.time = 300;
    changePattern(w, .66f);
    check(!w.requestParley() && w.parleyNotice == 0, "exactly 66 percent is too early");
    changePattern(w, .659f);
    check(w.canParley() && w.parleyNotice > 0 && w.phase == Phase::Combat, "first pattern unlocks parley");
    advance(w, 370, coast());
    check(w.parleyNotice == 0 && w.canParley() && w.requestParley(), "amendment outlives its notice");
    check(w.cancelParley() && w.canParley(), "keeping the pact preserves the right");
    changePattern(w, .32f);
    check(w.parleyNotice == 0, "exactly 32 percent does not remind yet");
    changePattern(w, .319f);
    check(w.parleyNotice > 0 && w.phase == Phase::Combat && w.canParley(), "second pattern reminds once");
    check(w.requestParley() && w.choose(1), "amend on reminder");
    advance(w, 140, coast());
    check(!w.canParley() && w.parleyNotice == 0, "used amendment stays spent");

    for (int stage = 0; stage < 6; ++stage)
        for (int offer = 0; offer < 3; ++offer) {
            auto fight = bossFight(stage, offer);
            changePattern(fight);
            fight.p.energy = 80;
            fight.score = 777;
            fight.bullets.push_back({});
            fight.bullets[0].vy = 140;
            fight.lasers.push_back({23, 45, 0, .33f, 10});
            const auto before = fight;
            check(fight.requestParley() && !fight.requestParley(), "expedition parley opens only once");
            check(fight.choices.size() == (fight.pactId == "sanctuary" ? 3u : 2u) &&
                      fight.choices.front().id == fight.pactId && !fight.canChoose(0) && !fight.choose(0) &&
                      !fight.choose(-1) && !fight.choose(3) && !fight.signCovenant({}),
                  "valid options only, no free-form edits in an expedition");
            Input panic = coast();
            panic.nova = panic.breach = true;
            advance(fight, 80, panic);
            check(fight.cancelParley() && fight.p.energy == 80 && !fight.broken &&
                      fight.revision == 1 && fight.amendments == 1 && fight.requestParley(),
                  "preview, input and cancel never change combat");
            fight.soundEvents = 0;
            check(fight.choose(1) && !fight.choose(1) && !fight.requestParley() && fight.amendments == 0 &&
                      fight.revision == 2 && fight.soundEvents == unsigned(Effect::Amend) &&
                      fight.p.energy == (fight.pactId == "glass" ? 30 : 80),
                  "commit once, pay once");
            check(fight.time == before.time && fight.waveTime == before.waveTime && fight.score == 777 &&
                      fight.p.hp == before.p.hp && fight.enemies[0].hp == before.enemies[0].hp &&
                      fight.enemies[0].phase == 1 && fight.enemies[0].fire == before.enemies[0].fire &&
                      fight.enemies[0].special == before.enemies[0].special && fight.bullets.size() == 1 &&
                      fight.bullets[0].vy == 140 && fight.lasers.size() == 1 && fight.lasers[0].time == .33f,
                  "preserve both pilots, clock, hazards, attack phase, rewards and in-flight velocities");
            changePattern(fight, .25f);
            check(fight.parleyNotice == 0 && !fight.requestParley(), "no reminder after amendment");
        }
    auto breached = bossFight(1, 1);
    changePattern(breached);
    Input panic = coast();
    panic.breach = true;
    breached.step(tick, panic);
    check(breached.broken && !breached.canParley() && breached.amendments == 0 &&
              breached.parleyNotice == 0 && breached.zone().r == 0,
          "breach removes the offer, sanctuary and remaining rights");
    auto ended = bossFight(0, 0);
    changePattern(ended);
    ended.enemies[0].hp = 0;
    check(!ended.requestParley(), "defeated boss cannot negotiate");
}
void impact(Simulation &w) {
    Bullet shot;
    shot.x = w.p.x;
    shot.y = w.p.y;
    w.bullets.push_back(shot);
    w.step(tick, coast());
    w.bullets.clear();
}
void glassAndSanctuary() {
    auto glass = bossFight(0, 2);
    changePattern(glass);
    glass.p.energy = 49.9f;
    check(glass.requestParley() && !glass.canChoose(1) && !glass.choose(1) && glass.p.energy == 49.9f &&
              glass.amendments == 1 && glass.revision == 1 && glass.cancelParley(),
          "insufficient energy rejects entire transaction");
    glass.p.energy = 50;
    check(glass.requestParley() && glass.canChoose(1), "exact glass price is valid");
    glass.p.energy = 48;
    check(!glass.choose(1) && glass.p.energy == 48, "recheck energy at confirmation");
    glass.p.energy = 50;
    check(glass.choose(1) && glass.p.energy == 0 && !glass.choose(1), "one glass payment");
    impact(glass);
    check(glass.p.hp == 7 && glass.lastDamage.empty(), "invulnerability does not consume reprieve");
    glass.p.inv = 0;
    impact(glass);
    check(glass.p.hp == 6 && glass.lastDamage == "Bullet", "one protected hit");
    glass.p.inv = 0;
    impact(glass);
    check(glass.p.hp == 4 && glass.damageTaken == 3, "double damage resumes");
    for (int side : {1, 2}) {
        auto w = bossFight(1, 1);
        changePattern(w);
        const Zone initial = w.zone();
        check(initial.x == 640 && w.requestParley() && w.choose(side), "sign a different safe zone");
        const auto changed = w.zone();
        check(changed.x == (side == 1 ? 320 : 960) && changed.r == initial.r && changed.y == initial.y,
              "only the sanctuary position changes");
        w.p.fire = 0;
        w.step(tick);
        near(w.bullets.at(0).damage, 12 * .78f);
        w.bullets.clear();
        w.p.x = changed.x;
        w.p.y = changed.y;
        w.p.inv = 0;
        impact(w);
        check(w.shielded == 1 && w.p.hp == 7, "expedition sanctuary interception counted");
        w.lasers.push_back({w.p.x - 120, w.p.y, 0, .2f, 15, true});
        w.step(tick, coast());
        check(w.p.hp == 6 && w.lastDamage == "Laser" && w.shielded == 1, "sanctuary cannot stop lasers");
        w.lasers.clear();
        w.p.hp = 1;
        w.p.inv = 0;
        w.enemies[0].stun = 0;
        w.enemies[0].x = w.p.x;
        w.enemies[0].y = w.p.y;
        w.step(tick, coast());
        check(w.phase == Phase::Dead && w.lastDamage == "Collision" && !w.canParley(),
              "report the actual lethal contact");
    }
}
void adjustBallistics() {
    auto mercy = bossFight(0, 0);
    changePattern(mercy);
    auto amended = mercy;
    check(amended.requestParley() && amended.choose(1), "sign lighter barrage");
    auto sampleRate = [](Simulation &w, float scale) {
        int extras = 0;
        w.enemies[0].stun = 0;
        for (int i = 0; i < 600; ++i) {
            w.bullets.clear();
            w.enemies[0].fire = 0;
            w.step(tick, coast());
            const auto &shot = w.bullets.at(0);
            near(std::hypot(shot.vx, shot.vy), 169 * scale);
            extras += int(w.bullets.size()) - 3;
        }
        return extras / 1800.f;
    };
    check(std::fabs(sampleRate(mercy, .70f) - .40f) < .05f &&
              std::fabs(sampleRate(amended, .85f) - .15f) < .05f,
          "barrage trades speed for fewer projectiles");

    auto velocity = bossFight(2, 0);
    changePattern(velocity);
    check(velocity.requestParley() && velocity.choose(1), "sign steady flight");
    auto &boss = velocity.enemies[0];
    boss.fire = boss.stun = 0;
    Input dash = coast();
    dash.dash = true;
    velocity.step(tick, dash);
    const auto &fast = velocity.bullets.at(0);
    near(std::hypot(fast.vx, fast.vy), 179 * 1.1f);
    near(velocity.p.dashCd, .95f * .75f);

    auto mirror = bossFight(0, 1);
    changePattern(mirror);
    check(mirror.requestParley() && mirror.choose(1), "sign balanced fire");
    mirror.p.fire = 0;
    mirror.step(tick);
    near(mirror.bullets.at(0).damage, 12 * .90f);
    mirror.bullets.clear();
    Bullet b;
    b.x = mirror.p.x;
    b.y = mirror.p.y - parryRadius;
    b.shape = 1;
    mirror.bullets.push_back(b);
    b.y -= .5f;
    mirror.bullets.push_back(b);
    mirror.soundEvents = 0;
    Input parry = coast();
    parry.parry = true;
    mirror.step(tick, parry);
    check(mirror.parries == 1 && mirror.perfectParries == 1 && mirror.perfectFlash > 0 &&
              !mirror.bullets[0].hostile && mirror.bullets[1].hostile &&
              (mirror.soundEvents & unsigned(Effect::Perfect)) && !(mirror.soundEvents & unsigned(Effect::Reflect)),
          "exact reflection radius and distinct perfect cue");
    near(mirror.bullets[0].damage, 58 * 1.5f);
    check(mirror.bursts[0].effect == Effect::Perfect && mirror.bursts[0].serial == 1 &&
              mirror.bursts[0].time == mirror.time,
          "perfect reflection publishes its position and time");
    mirror.bullets.clear();
    mirror.soundEvents = 0;
    mirror.p.parryAge = .15f;
    b.shape = 0;
    b.y = mirror.p.y;
    mirror.bullets.push_back(b);
    mirror.step(tick, coast());
    check(mirror.parries == 2 && mirror.perfectParries == 1 &&
              (mirror.soundEvents & unsigned(Effect::Reflect)) && !(mirror.soundEvents & unsigned(Effect::Perfect)),
          "both colors reflect with separate normal and perfect feedback");
    near(mirror.bullets[0].damage, 38 * 1.5f);
    mirror.bullets[0].x = mirror.enemies[0].x;
    mirror.bullets[0].y = mirror.enemies[0].y;
    mirror.enemies[0].hp = 3;
    mirror.step(tick, coast());
    check(mirror.bossKills == 1 && mirror.reflectedDamage == 3 && mirror.gunDamage == 0,
          "only actual reflected hull loss credited, no overkill");
    advance(mirror, 160, coast());
    check(mirror.phase == Phase::Route && mirror.stage == 1 && mirror.pactId.empty() &&
              mirror.revision == 0 && mirror.amendments == 0 && mirror.perfectFlash == 0,
          "no previous sector effects leak forward");
    check(mirror.choose(0) && mirror.choose(1) && mirror.revision == 1 && mirror.amendments == 1 &&
              mirror.zone().x == 640 && mirror.reflectedDamage == 3,
          "new pact and rights with cumulative statistics");
}
void timedChanges() {
    auto silence = bossFight(1, 0);
    changePattern(silence);
    const auto frozenAt = [&silence](float second) {
        silence.waveTime = second - tick;
        silence.step(tick, coast());
        return silence.ceasefire;
    };
    check(frozenAt(3.8f) && silence.requestParley() && silence.choose(1) && frozenAt(4.9f),
          "short truce preserves the current period");
    check(!frozenAt(5.1f) && !frozenAt(7.19f) && frozenAt(7.21f) && frozenAt(7.99f) && !frozenAt(8.01f) &&
              frozenAt(10.21f),
          "next period freezes the last 0.8 seconds of every three");

    auto duel = bossFight(1, 2);
    changePattern(duel);
    auto &boss = duel.enemies[0];
    boss.stun = boss.special = 0;
    duel.step(tick, coast());
    check(duel.enemies.size() == 1 && duel.requestParley() && duel.choose(1), "no witness until amended");
    duel.soundEvents = 0;
    duel.lasers.clear();
    boss.special = 0;
    boss.fire = 1;
    duel.step(tick, coast());
    check(std::fabs(boss.fire - (1 - 1.1f * tick)) < .00001f && duel.enemies.size() == 2 &&
              duel.enemies.back().type == Type::Turret && duel.lasers.size() == 2 &&
              duel.soundEvents == unsigned(Effect::Warning),
          "one witness, reduced tempo and one warning for both Choir beams");
    boss.special = 0;
    duel.step(tick, coast());
    check(duel.enemies.size() == 2, "only one reinforcement permitted");
}
void telegraphs() {
    for (int k = 0; k < 3; ++k) {
        Simulation w;
        check(w.choose(1), "fan fixture");
        auto &boss = w.enemies.front();
        boss.hp = boss.maxHp * (k == 0 ? 1.f : k == 1 ? .5f : .25f);
        boss.spawn = 0;
        boss.phase = k;
        boss.attackCount = 1;
        boss.fire = 0;
        w.step(tick, coast());
        check(boss.tell == Tell::Fan, "fan warning");
        const float markedX = w.p.x, markedY = w.p.y;
        w.p.x += 230;
        advance(w, 54, coast());
        check(std::fabs(boss.tellAngle - std::atan2(markedY - boss.y, markedX - boss.x)) < .00001f,
              "fan points to its initial mark even when both ships move");
        boss.tellTime = tick * .5f;
        w.step(tick, coast());
        check(int(w.bullets.size()) == 2 * fanHalfCount(k) + 1, "all telegraphed fan lanes fire");
        for (int i = -fanHalfCount(k); i <= fanHalfCount(k); ++i) {
            const auto &bullet = w.bullets[i + fanHalfCount(k)];
            check(std::fabs(std::atan2(bullet.vy, bullet.vx) - (boss.tellAngle + i * fanStep)) < .00001f,
                  "fan end points stay inside the visible warning");
        }
        auto extra = bossFight(0, 0);
        auto &notary = extra.enemies.front();
        notary.spawn = 0;
        notary.hp = notary.maxHp * (k == 0 ? 1.f : k == 1 ? .5f : .25f);
        notary.phase = k;
        notary.fire = 60;
        int extras = 0;
        for (int n = 0; n < 20; ++n) {
            notary.special = 0;
            extra.bullets.clear();
            extra.step(tick, coast());
            const float angle = std::atan2(extra.p.y - notary.y, extra.p.x - notary.x);
            for (const auto &bullet : extra.bullets)
                check(std::fabs(std::atan2(bullet.vy, bullet.vx) - angle) <= fanHalfCount(k) * fanStep + .00001f,
                      "extra projectiles remain inside the warning");
            extras += int(extra.bullets.size()) - (2 * fanHalfCount(k) + 1);
        }
        check(extras > 0, "tested extra projectiles in each fan phase");
    }
    Simulation w;
    check(w.choose(1), "laser fixture");
    auto &boss = w.enemies[0];
    boss.phase = 1;
    boss.hp = boss.maxHp * .5f;
    boss.spawn = boss.fire = 0;
    boss.attackCount = 3;
    w.soundEvents = 0;
    w.step(tick, coast());
    check(boss.tell == Tell::Laser && w.lasers.empty() && w.soundEvents == unsigned(Effect::Warning),
          "laser warning starts with the sight line");
    const float markedX = w.p.x, markedY = w.p.y;
    w.p.x -= 220;
    advance(w, 74, coast());
    w.soundEvents = 0;
    boss.tellTime = .5f * tick;
    w.step(tick, coast());
    check(w.lasers.size() == 1 && !w.lasers[0].active && w.soundEvents == 0,
          "no duplicate warning while the laser arms");
    near(w.lasers[0].time, laserArmDelay - tick);
    near(w.lasers[0].width, firstLaserWidth(boss.phase));
    const auto &beam = w.lasers[0];
    check(std::fabs(beam.angle - std::atan2(markedY - beam.y, markedX - beam.x)) < .00001f,
          "laser aims at the announced location, not the pilot's new position");
    w.lasers[0].time = .5f * tick;
    w.step(tick, coast());
    check(w.lasers[0].active && (w.soundEvents & unsigned(Effect::Laser)), "impact cue on activation");
}
void refitAndShop() {
    Simulation w(Mode::Expedition, "NEBULA");
    check(w.choose(1) && w.choose(1) && w.shop.at(1).id == "razor", "refit and shop fixture");
    w.phase = Phase::Upgrade;
    w.choices = {{"razor", {}, {}, {}}};
    check(w.choose(0), "first razor stack");
    w.phase = Phase::Upgrade;
    w.choices = {{"hull", {}, {}, {}}, {"razor", {}, {}, {}}, {"echo", {}, {}, {}}};
    auto other = w;
    check(w.purchase(1) && w.credits == 0 && w.choices.size() == 3 && w.choices[0].id == "hull" &&
              w.choices[1].id != "razor" && w.choices[2].id == "echo" && w.canChoose(1),
          "relic purchase only replaces the newly capped offer");
    check(other.choose(1) && std::none_of(other.shop.begin(), other.shop.end(),
                                         [](const Card &item) { return item.id == "razor"; }),
          "choosing the last upgrade stack removes the matching relic");
}
Simulation trialFixture(int stage, Difficulty level = Difficulty::Standard,
                        Airframe ship = Airframe::Vanguard) {
    Simulation w(Mode::Expedition, "PACT-TRIAL-" + std::to_string(stage + 1), level, ship);
    check(w.prepareTrial(stage) && w.isTrial() && w.trialSlot() == -1, "prepare unsigned trial");
    return w;
}
void pactTrials() {
    for (auto mode : {Mode::FirstContact, Mode::Gauntlet, Mode::Classic, Mode::Training}) {
        Simulation other(mode);
        check(!other.prepareTrial(0) && !other.isTrial() && other.trialSlot() == -1,
              "only an expedition can enter trials");
    }
    Simulation expedition(Mode::Expedition);
    check(!expedition.prepareTrial(-1) && !expedition.prepareTrial(6) && !expedition.isTrial() &&
              expedition.trialSlot() == -1 && expedition.phase == Phase::Route && expedition.shop.size() == 3,
          "invalid sectors leave a campaign untouched");
    check(expedition.choose(2) && !expedition.prepareTrial(1) && expedition.choose(1) &&
              !expedition.prepareTrial(2) && expedition.trialSlot() == -1 && !expedition.isTrial(),
          "never convert a committed campaign");
    auto alternate = trialFixture(5, Difficulty::Assist, Airframe::Wraith);
    check(alternate.currentDifficulty() == Difficulty::Assist && alternate.currentAirframe() == Airframe::Wraith &&
              alternate.p.hp == 10 && alternate.seed == "PACT-TRIAL-6", "preserve the chosen airframe and rules");

    for (int stage = 0; stage < 6; ++stage)
        for (int card = 0; card < 3; ++card) {
            auto w = trialFixture(stage);
            const int slot = stage * 3 + card;
            check(w.phase == Phase::Pact && w.stage == stage && w.wave == 2 && w.choices.size() == 3 &&
                      w.encounters == 0 && w.enemies.empty() && w.shop.empty() && !w.purchase(0) && !w.repair() &&
                      !w.setDirector(Director::Pursuit) && !w.prepareTrial(0) && w.p.maxHp == 9 && w.p.hp == 9 &&
                      w.p.energy == 50 && !w.choose(-1) && !w.choose(3) && w.trialSlot() == -1,
                  "a fresh trial offers exactly three pacts and no campaign actions");
            auto regular = bossFight(stage, card, Difficulty::Standard, Airframe::Vanguard, w.seed);
            check(regular.pactId == w.choices[card].id && w.choose(card) && !w.choose(card) &&
                      w.trialSlot() == slot && w.pactId == regular.pactId && w.phase == Phase::Combat &&
                      w.encounters == 1 && w.enemies.size() == 1 && w.enemies.front().type == Type::Boss &&
                      !w.prepareTrial(stage) && !w.canParley(),
                  "the authored card order identifies all 18 records");
            advance(w, 410, coast());
            advance(regular, 410, coast());
            check(w.bullets.size() == regular.bullets.size() && w.lasers.size() == regular.lasers.size(),
                  "the opening pattern matches the expedition");
            for (size_t i = 0; i < w.bullets.size(); ++i) {
                near(w.bullets[i].x, regular.bullets[i].x);
                near(w.bullets[i].y, regular.bullets[i].y);
                near(w.bullets[i].vx, regular.bullets[i].vx);
                near(w.bullets[i].vy, regular.bullets[i].vy);
            }
            w.bullets.clear();
            w.lasers.clear();
            changePattern(w);
            check(w.requestParley() && !w.choose(0) && w.cancelParley() && w.trialSlot() == slot &&
                      w.requestParley() && w.choose(1) && w.trialSlot() == slot && w.revision == 2 &&
                      w.amendments == 0 && !w.canParley(), "the original signature survives renegotiation");
            auto breach = w;
            Input breakPact = coast();
            breakPact.breach = true;
            breach.step(tick, breakPact);
            check(breach.broken && breach.breaches == 1 && !breach.requestParley() &&
                      breach.trialSlot() == slot && breach.phase == Phase::Combat,
                  "breaches keep their original slot and revoke negotiation");

            auto loss = w;
            loss.p.inv = 0;
            loss.p.hp = 1;
            impact(loss);
            check(loss.phase == Phase::Dead && loss.trialSlot() == slot && loss.bossKills == 0 &&
                      loss.lastDamage == "Bullet" && !loss.prepareTrial(stage), "lethal damage ends a trial");

            // A surviving turret must not force a cleanup wave after the boss falls.
            Enemy turret;
            turret.type = Type::Turret;
            turret.x = 180;
            turret.y = 210;
            turret.hp = turret.maxHp = 1000;
            turret.fire = 60;
            w.enemies.push_back(turret);
            w.enemies[0].hp = 1;
            w.p.energy = 100;
            Input finish = coast();
            finish.nova = true;
            w.step(tick, finish);
            check(w.phase == Phase::Won && w.stage == stage && w.encounters == 1 && w.bossKills == 1 &&
                      w.kills == 1 && w.enemies.empty() && w.bullets.empty() && w.lasers.empty() &&
                      w.credits == 0 && w.trialSlot() == slot && !w.prepareTrial(stage) &&
                      (w.soundEvents & unsigned(Effect::Victory)), "boss defeat immediately ends each trial");
        }
}
// Optional full calibration across all three difficulty and airframe choices.
// Use the regular pilot and fixed-step combat with no state edits.
void compareTrials() {
    std::cout << "sector,pact,slot,difficulty,ship,win,seconds,damage,parries,score,eligible\n";
    for (int level = 0; level < 3; ++level)
        for (int ship = 0; ship < 3; ++ship)
            for (int stage = 0; stage < 6; ++stage)
                for (int card = 0; card < 3; ++card) {
                    auto w = trialFixture(stage, Difficulty(level), Airframe(ship));
                    check(w.choose(card), "trial contract");
                    bool eligible = false;
                    for (int n = 0; n < 120 * 240 && w.phase == Phase::Combat; ++n) {
                        w.step(tick, demoInput(w));
                        eligible |= w.canParley();
                    }
                    check(w.phase == Phase::Won || w.phase == Phase::Dead, "trial reached a decision");
                    std::cout << stage + 1 << ',' << w.pactId << ',' << w.trialSlot() << ',' << level << ','
                              << ship << ',' << int(w.phase == Phase::Won) << ',' << w.time << ','
                              << w.damageTaken << ',' << w.parries << ',' << w.score << ',' << int(eligible)
                              << '\n';
                }
}
// Optional, reproducible balance study. Isolate each boss with a stock
// airframe. Both branches use the same pilot, RNG state and live volley.
void compareAmendments() {
    static constexpr int limit = 120 * 180;
    auto finish = [](Simulation &fight) {
        for (int i = 0; i < limit && fight.phase == Phase::Combat; ++i)
            fight.step(tick, demoInput(fight));
        check(fight.phase == Phase::Dead || fight.phase == Phase::Route || fight.phase == Phase::Won,
              "boss comparison reached a decision");
    };
    std::cout << "stage,pact,option,difficulty,ship,seed,eligible,keep_win,amend_win,keep_damage,amend_damage,"
                 "keep_seconds,amend_seconds,keep_score,amend_score\n";
    for (int stage = 0; stage < 6; ++stage)
        for (int offer = 0; offer < 3; ++offer)
            for (int level = 0; level < 3; ++level)
                for (int ship = 0; ship < 3; ++ship)
                    for (int seed = 1; seed <= 3; ++seed) {
                        auto w = bossFight(stage, offer, Difficulty(level), Airframe(ship),
                                           "BALANCE-" + std::to_string(seed));
                        const auto id = w.pactId;
                        for (int i = 0; i < limit && w.phase == Phase::Combat; ++i) {
                            if (w.canParley() && (id != "glass" || w.p.energy >= 50))
                                break;
                            w.step(tick, demoInput(w));
                        }
                        const bool eligible = w.requestParley();
                        for (int choice = 1; choice <= (id == "sanctuary" ? 2 : 1); ++choice) {
                            std::cout << stage + 1 << ',' << id << ',' << choice << ',' << level << ',' << ship
                                      << ',' << seed << ',' << int(eligible);
                            if (!eligible) {
                                std::cout << ",,,,,,,,\n";
                                continue;
                            }
                            auto keep = w, changed = w;
                            check(keep.cancelParley() && changed.choose(choice), "paired amendment");
                            finish(keep);
                            finish(changed);
                            std::cout << ',' << int(keep.phase != Phase::Dead) << ','
                                      << int(changed.phase != Phase::Dead) << ',' << keep.damageTaken << ','
                                      << changed.damageTaken << ',' << keep.time << ',' << changed.time << ','
                                      << keep.score << ',' << changed.score << '\n';
                        }
                    }
}
// Test a handful of ordinary input patterns separately from the expert
// demo pilot. Flat aiming and fire stay assisted throughout First Contact.
void compareOpenings(bool exportCsv) {
    const std::array<std::string_view, 5> patterns{"idle", "weave", "periodic", "defend", "both"};
    if (exportCsv)
        std::cout << "pattern,pact,seed,win,seconds,damage,parries,perfect,shielded,parley,parley_hp,score\n";
    for (auto pattern : patterns) {
        if (!exportCsv && pattern != "idle" && pattern != "both")
            continue;
        for (int pick = 0; pick < 3; ++pick) {
            for (int i = 0; i < (exportCsv ? 18 : 1); ++i) {
                const std::string seed = i == 0 ? "NEMESIS" : "FIRST" + std::to_string(i);
                Simulation w(Mode::FirstContact, seed);
                check(w.choose(pick), "opening pact");
                float parley = 0, hull = 0;
                for (int t = 0; t < 120 * 180; ++t) {
                    if (w.phase == Phase::Parley) {
                        check(!parley, "only one automatic parley");
                        parley = w.time;
                        hull = w.p.hp;
                        check(w.cancelParley(), "retain opening pact");
                    }
                    if (w.phase != Phase::Combat)
                        break;
                    Input in;
                    if (pattern == "weave" || pattern == "both") {
                        const float x = 640 + 315 * std::sin(w.time * .80f);
                        in.mx = std::clamp((x - w.p.x) / 50.f, -1.f, 1.f);
                    }
                    if (pattern == "periodic")
                        in.parry = t % 180 == 0;
                    if ((pattern == "defend" || pattern == "both") && t % 24 == 0) {
                        for (auto &b : w.bullets) {
                            if (b.hostile && !b.ghost && std::hypot(w.p.x - b.x, w.p.y - b.y) < 110) {
                                in.parry = true;
                                break;
                            }
                        }
                        for (auto &l : w.lasers) {
                            if (!l.active && l.time <= .20f) {
                                in.dash = true;
                                in.mx = w.p.x > 640 ? -1.f : 1.f;
                                break;
                            }
                        }
                    }
                    w.step(tick, in);
                }
                const bool won = w.phase == Phase::Won;
                check(won || w.phase == Phase::Dead, "opening duel timeout");
                if (!exportCsv) {
                    check(parley >= 18 && hull > 0, "let a new pilot reach the first parley");
                    check(pattern == "idle" ? !won : won && w.parries > 0,
                          "all opening pacts reward active play");
                } else {
                    std::cout << pattern << ',' << pick + 1 << ',' << seed << ',' << int(won) << ','
                              << w.time << ',' << w.damageTaken << ',' << w.parries << ',' << w.perfectParries
                              << ',' << w.shielded << ',' << parley << ',' << hull << ',' << w.score << '\n';
                }
            }
        }
    }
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
int main(int argc, char **argv) {
    try {
        if (argc == 2 && std::string_view(argv[1]) == "--trials") {
            compareTrials();
            return 0;
        }
        if (argc == 2 && std::string_view(argv[1]) == "--balance") {
            compareAmendments();
            return 0;
        }
        if (argc == 2 && std::string_view(argv[1]) == "--openings") {
            compareOpenings(true);
            return 0;
        }
        sourceFixtures();
        followsHandPosition();
        amendmentAndCombat();
        firstContactOffers();
        gauntletRoutes();
        expeditionParley();
        pactTrials();
        glassAndSanctuary();
        adjustBallistics();
        timedChanges();
        telegraphs();
        compareOpenings(false);
        refitAndShop();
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
