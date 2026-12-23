#include "simulation.h"

#include <algorithm>
#include <cmath>

namespace pact {
namespace {
constexpr float pi = 3.141592654f, tau = 2 * pi;
float aim(float x, float y, float tx, float ty) { return std::atan2(ty - y, tx - x); }
float distance(float x, float y, float tx, float ty) { return std::hypot(tx - x, ty - y); }
bool intersects(float x, float y, float tx, float ty, float cx, float cy, float r) {
    const float dx = tx - x, dy = ty - y, len = dx * dx + dy * dy;
    const float t = len ? std::clamp(((cx - x) * dx + (cy - y) * dy) / len, 0.f, 1.f) : 0;
    const float a = x + t * dx - cx, b = y + t * dy - cy;
    return a * a + b * b <= r * r;
}
template <class T, class Predicate> void removeIf(std::vector<T> &v, Predicate predicate) {
    v.erase(std::remove_if(v.begin(), v.end(), predicate), v.end());
}
void clearHostiles(std::vector<Bullet> &bullets) {
    for (auto &b : bullets)
        if (b.hostile)
            b.life = 0;
}
} // namespace
void Simulation::burst(Effect effect, float x, float y) {
    soundEvents |= unsigned(effect);
    ++burstSerial;
    bursts[(burstSerial - 1) % bursts.size()] = {effect, x, y, time, burstSerial};
}
void Simulation::spawn(Type type, float x, float y) {
    if (enemies.size() >= 56)
        return;
    constexpr int baseHp[] = {30, 58, 78, 54, 130, 72, 100, 180};
    constexpr int radius[] = {18, 18, 18, 18, 24, 19, 21, 28, 54};
    Enemy e;
    e.type = type;
    e.id = nextId++;
    e.x = x;
    e.y = y;
    e.r = float(radius[int(type)]);
    // Standalone trials have no preceding waves or random equipment. Scale
    // boss endurance only. All attack scripts and pact modifiers are shared.
    constexpr int trialHp[] = {13600, 9000, 12200, 10500, 13900, 14100};
    float hp = float(type != Type::Boss          ? baseHp[int(type)]
                     : mode == Mode::FirstContact ? 3600
                     : trial                      ? trialHp[stage]
                                                  : sectors[stage].bossHp);
    // Gauntlet skips both waves. Its route applies to the boss itself,
    // independently of the pact, even when No Witnesses prevents all adds.
    if (mode == Mode::Gauntlet && type == Type::Boss)
        hp *= route == "refuge" ? .9f : route == "elite" ? 1.15f : 1.f;
    e.hp = e.maxHp = hp * mods.hp * (difficulty == Difficulty::Veteran ? 1.25f : 1);
    e.fire = 1.1f + random();
    e.rot = random() * tau;
    e.spawn = .8f;
    e.special = (type == Type::Harrier || type == Type::Prism || type == Type::Carrier) ? 3.f : 2.6f;
    if (mode == Mode::Expedition && type != Type::Boss && route == "elite" && e.id % 5 == 0) {
        e.elite = true;
        e.hp *= 1.4f;
        e.maxHp = e.hp;
    }
    enemies.push_back(e);
}
Enemy *Simulation::nearest(float x, float y) {
    Enemy *target = nullptr;
    float best = 1e20f;
    for (auto &e : enemies) {
        if (e.hp <= 0 || e.spawn > 0)
            continue;
        const float dx = e.x - x, dy = e.y - y, d = dx * dx + dy * dy;
        if (d < best) {
            best = d;
            target = &e;
        }
    }
    return target;
}
Bullet *Simulation::bullet(float x, float y, float a, float speed, bool hostile) {
    if (bullets.size() >= 1100)
        return nullptr;
    if (hostile) {
        speed *= mods.speed * (difficulty == Difficulty::Assist    ? .77f
                               : difficulty == Difficulty::Veteran ? 1.18f
                                                                   : 1.f);
        if (has("lens"))
            speed *= .92f;
    }
    Bullet b;
    b.x = x;
    b.y = y;
    b.vx = std::cos(a) * speed;
    b.vy = std::sin(a) * speed;
    b.hostile = hostile;
    b.r = hostile ? 5.f : 3.2f;
    b.life = hostile ? 9.f : 2.1f;
    b.pierce = !hostile && has("needle") ? 1 : 0;
    ++nextId;
    bullets.push_back(std::move(b));
    return &bullets.back();
}
void Simulation::enemyShot(float x, float y, float a, float speed, int shape, float extraOffset) {
    if (ceasefire)
        return;
    if (auto *b = bullet(x, y, a, speed, true))
        b->shape = shape;
    if (mods.extra && random() < mods.extraChance)
        if (auto *b = bullet(x, y, a + extraOffset, speed * .96f, true))
            b->shape = shape;
}
void Simulation::notaryFan(const Enemy &e, float direction, float speed) {
    const int half = fanHalfCount(e.phase);
    // Slow Violence can add a companion round. Keep the last one inside the
    // outer warning ray without changing the number or order of random draws.
    for (int i = -half; i <= half; ++i)
        enemyShot(e.x, e.y, direction + i * fanStep, speed, 0, i == half ? -.085f : .085f);
}
void Simulation::ring(const Enemy &e, int n, float speed, float offset, float gap) {
    for (int i = 0; i < n; ++i) {
        float a = i * tau / n + offset;
        if (gap == 100 || std::fabs(std::remainder(a - gap, tau)) > .19f)
            enemyShot(e.x, e.y, a, speed);
    }
}
void Simulation::shoot(float x, float y, float a, float scale, bool ghost) {
    int count = 1 + upgrades[Scatter] * 2;
    float damage = 10 * std::pow(.82f, float(upgrades[Scatter])) * std::pow(1.2f, float(upgrades[Rail])) *
                   (upgrades[Homing] ? 1.1f : 1) * mods.gun * scale;
    for (int i = 0; i < count; i++) {
        if (auto *b = bullet(x + std::cos(a) * 20, y + std::sin(a) * 20, a + (i - (count - 1) * .5f) * .13f,
                             760, false)) {
            b->damage = damage;
            b->pierce += upgrades[Rail] * 2;
            b->homing = upgrades[Homing] > 0;
            b->ghost = ghost;
        }
    }
}
void Simulation::energy(float n) {
    p.energy =
        std::clamp(p.energy + n * (1 + upgrades[Magnet] * .35f) * (has("capacitor") ? 1.2f : 1), 0.f, 100.f);
}
void Simulation::heal(float n) {
    if (p.hp < p.maxHp && n > 0)
        soundEvents |= unsigned(Effect::Heal);
    p.hp = std::min(p.maxHp, p.hp + n);
}
float Simulation::novaCost() const {
    return float(std::max(35, 100 - upgrades[Nova] * 20 - (has("nova") ? 15 : 0)));
}
void Simulation::hit(Enemy &e, float damage, bool reflected, bool shot) {
    if (e.hp <= 0 || e.spawn > 0)
        return;
    if (reflected)
        reflectedDamage += std::min(e.hp, damage);
    else if (shot)
        gunDamage += std::min(e.hp, damage);
    if (shot && !reflected)
        random(); // Original hit spark sampling shares the run RNG.
    e.hp -= damage;
    e.hit = .07f;
    if (e.hp > 0)
        return;
    burst(Effect::Kill, e.x, e.y);
    ++kills;
    combo = std::min(50, combo + 1);
    comboTime = 4;
    const bool boss = e.type == Type::Boss;
    score += int(std::round((boss ? 4500 : 100) * (1 + (combo / 5) * .25f)));
    energy(boss ? 25.f : 3.f);
    if (upgrades[Leech] && kills % 12 == 0)
        heal(1);
    if (boss) {
        ++bossKills;
        parleyNotice = 0;
        amendments = 0;
    }
    if (!trial && mode != Mode::Classic && mode != Mode::Training) {
        credits += int(std::ceil((boss      ? 30
                                  : e.elite ? 7
                                            : 2) *
                                 (route == "salvage"  ? 1.25f
                                  : route == "elite"  ? 1.5f
                                  : route == "refuge" ? .8f
                                                      : 1)));
        if (kills % 3 == 0 || e.elite) {
            if (pickups.size() >= 32)
                pickups.erase(pickups.begin());
            pickups.push_back({e.x, e.y, 9, e.elite ? 6 : 3});
        }
    }
}
bool Simulation::hurt(const char *cause) {
    if (p.inv > 0 || p.dash > 0 || phase != Phase::Combat || mode == Mode::Training)
        return false;
    // The glass amendment protects exactly one vulnerable hit. A dash or
    // invulnerability frame must never silently spend it.
    const float damage = mods.reprieve ? 1.f : mods.damage;
    mods.reprieve = false;
    if (!revived && has("second") && p.hp <= damage) {
        revived = true;
        p.hp = std::min(3.f, p.maxHp);
        p.inv = 2;
        clearHostiles(bullets);
        return true;
    }
    lastDamage = cause;
    damageTaken += int(std::min(p.hp, damage));
    p.hp = std::max(0.f, p.hp - damage);
    burst(Effect::Hurt, p.x, p.y);
    p.inv = 1.35f;
    combo = 0;
    for (auto &b : bullets)
        if (b.hostile && distance(b.x, b.y, p.x, p.y) < 95)
            b.life = 0;
    if (p.hp <= 0) {
        soundEvents |= unsigned(Effect::Death);
        parleyNotice = 0;
        phase = Phase::Dead;
    }
    return true;
}
void Simulation::breach() {
    if (phase != Phase::Combat || pactName.empty() || broken || mode == Mode::Training)
        return;
    const float previousScale = mods.hp;
    broken = true;
    burst(Effect::Breach, p.x, p.y);
    ++breaches;
    autoParley = false;
    amendments = 0;
    parleyNotice = 0;
    mods = {};
    mods.enemyRate = 1.25f;
    ceasefire = false;
    clearHostiles(bullets);
    lasers.clear();
    heal(1);
    p.inv = 2;
    for (auto &e : enemies) {
        e.hp /= previousScale;
        e.maxHp /= previousScale;
        e.stun = 2;
        e.tell = Tell::None;
        hit(e, e.type == Type::Boss ? e.maxHp * .2f : 100, false, false);
    }
}
void Simulation::nova() {
    if (phase != Phase::Combat || p.energy < novaCost())
        return;
    burst(Effect::Nova, p.x, p.y);
    p.energy -= novaCost();
    p.inv = std::max(p.inv, .85f);
    int count = 0;
    for (auto &b : bullets)
        if (b.hostile && b.life > 0) {
            ++count;
            b.life = 0;
        }
    lasers.clear();
    for (auto &e : enemies)
        hit(e, 210 * (1 + .7f * upgrades[Nova]), false, false);
    score += count * 8;
}
void Simulation::updateEnemy(Enemy &e, float dt) {
    float a = aim(e.x, e.y, p.x, p.y), d = distance(e.x, e.y, p.x, p.y);
    const bool expansion = e.type == Type::Harrier || e.type == Type::Prism || e.type == Type::Carrier;
    e.rot += dt * (expansion ? .6f : .7f);
    switch (e.type) {
    case Type::Chaser: {
        float s = (80 + stage * 13) * dt;
        e.x += std::cos(a) * s;
        e.y += std::sin(a) * s;
        break;
    }
    case Type::Turret:
        if (d < 180) {
            e.x -= std::cos(a) * 40 * dt;
            e.y -= std::sin(a) * 40 * dt;
        }
        break;
    case Type::Spinner:
        e.x += std::cos(e.rot) * 32 * dt;
        e.y += std::sin(e.rot) * 32 * dt;
        break;
    case Type::Warden:
        e.x += std::cos(a) * 30 * dt;
        e.y += std::sin(a) * 30 * dt;
        break;
    case Type::Lancer:
        if (e.charge > 0) {
            e.charge -= dt;
            e.x += e.vx * dt;
            e.y += e.vy * dt;
        } else if (e.fire < .65f && !ceasefire && !e.locked) {
            e.tx = p.x;
            e.ty = p.y;
            e.locked = true;
        }
        break;
    case Type::Harrier:
        if (std::fmod(e.age, 3.4f) < 2) {
            e.x += std::cos(a + pi * .42f) * 70 * dt;
            e.y += std::sin(a + pi * .42f) * 70 * dt;
        }
        break;
    case Type::Carrier:
        e.x += std::sin(e.age * .6f) * 25 * dt;
        break;
    default:
        break;
    }
    e.x = std::clamp(e.x, expansion ? 55.f : 45.f, expansion ? 1225.f : 1235.f);
    e.y = std::clamp(e.y, expansion ? 136.f : 112.f, expansion ? 671.f : 695.f);
    if (ceasefire)
        return;
    e.fire -= dt * mods.enemyRate;
    e.special -= dt;
    if (e.type == Type::Carrier && e.special <= 0) {
        if (enemies.size() < 14)
            spawn(Type::Chaser, e.x + 45, e.y + 25);
        e.special = 6;
    }
    if (e.fire > 0)
        return;
    switch (e.type) {
    case Type::Chaser:
        enemyShot(e.x, e.y, a, 185);
        e.fire = 2.8f;
        break;
    case Type::Turret:
        // The range teaches both returnable shapes and the one attack that
        // needs a dash. All three use the exact live collision and audio paths.
        if (mode == Mode::Training && e.attackCount%3==2) {
            lasers.push_back({e.x,e.y,a,1.15f,18.f});
            soundEvents |= unsigned(Effect::Warning);
            e.fire = 2.5f;
        } else {
            const int gold = mode==Mode::Training && e.attackCount%3==1;
            for (int j = -1; j <= 1; ++j)
                enemyShot(e.x, e.y, a + j * .19f, 210, gold);
            e.fire = mode == Mode::Training ? 2.2f : 1.9f;
        }
        if (mode==Mode::Training) e.attackCount=(e.attackCount+1)%3;
        break;
    case Type::Spinner:
        ring(e, 8, 140, e.rot);
        e.fire = 2.2f;
        break;
    case Type::Warden:
        ring(e, 14, 125, e.rot);
        e.fire = 2.6f;
        break;
    case Type::Lancer: {
        float target = aim(e.x, e.y, e.tx, e.ty);
        e.vx = std::cos(target) * 450;
        e.vy = std::sin(target) * 450;
        e.charge = .6f;
        e.locked = false;
        e.fire = 3;
        break;
    }
    case Type::Harrier:
        for (int j = -1; j <= 1; ++j)
            enemyShot(e.x, e.y, a + j * .13f, 205);
        e.fire = 1.8f;
        break;
    case Type::Prism:
        for (int i = 0; i < 3; i++)
            enemyShot(e.x, e.y, e.rot + i * tau / 3, 155, 1);
        e.fire = .75f;
        break;
    case Type::Carrier:
        ring(e, 10, 125, e.rot, a);
        e.fire = 2.3f;
        break;
    default:
        break;
    }
}
void Simulation::firstContactBoss(Enemy &e, float dt) {
    const float ratio = e.hp / e.maxHp;
    int phaseIndex = ratio < .35f ? 2 : ratio < .7f ? 1 : 0;
    if (e.phase != phaseIndex) {
        e.phase = phaseIndex;
        e.tell = Tell::None;
        e.fire = 1.3f;
        e.stun = .6f;
        clearHostiles(bullets);
    }
    float rate = mods.bossRate * mods.enemyRate;
    e.rot += dt * (.3f + phaseIndex * .15f);
    e.x += (640 + std::sin(e.age * .45f) * 204.8f - e.x) * (1 - std::exp(-1.4f * dt));
    e.y = 235 + std::sin(e.age * .6f) * 24;
    if (e.tell != Tell::None) {
        // The Notary moves as it winds up. Keep the central warning ray on
        // the original mark in the arena so a sidestep actually evades it.
        if (e.tell == Tell::Fan || e.tell == Tell::Laser)
            e.tellAngle = aim(e.x, e.y, e.tx, e.ty);
        e.tellTime -= dt;
        if (e.tellTime <= 0) {
            if (e.tell == Tell::Fan)
                notaryFan(e, e.tellAngle, 195.f + phaseIndex * 12);
            if (e.tell == Tell::Ring)
                ring(e, 18 + phaseIndex * 4, 165.f + phaseIndex * 12, e.rot, e.tellAngle);
            if (e.tell == Tell::Laser)
                lasers.push_back({e.x, e.y, e.tellAngle, laserArmDelay, firstLaserWidth(phaseIndex)});
            e.tell = Tell::None;
            e.fire = phaseIndex == 2 ? .7f : 1.1f;
        }
    } else {
        e.fire -= dt * rate;
        if (e.fire <= 0) {
            int n = e.attackCount++;
            e.tell = phaseIndex > 0 && n % 4 == 3 ? Tell::Laser : n % 2 ? Tell::Fan : Tell::Ring;
            e.tx = p.x;
            e.ty = p.y;
            e.tellAngle = aim(e.x, e.y, e.tx, e.ty);
            e.tellTime = e.tell == Tell::Laser ? 1.15f : .75f;
            if (e.tell == Tell::Laser)
                soundEvents |= unsigned(Effect::Warning);
        }
    }
    e.special -= dt * rate;
    if (e.special <= 0) {
        e.special = 9;
        if (!broken && covenant.price == Covenant::Price::Reinforcements) {
            for (float x : {.18f, .82f})
                if (std::count_if(enemies.begin(), enemies.end(), [](const Enemy &unit) {
                        return unit.hp > 0 && unit.type != Type::Boss;
                    }) < 4)
                    spawn(Type::Turret, arenaWidth * x, 330);
        } else if (broken)
            ring(e, 16, 195, e.rot);
    }
}
void Simulation::updateBoss(Enemy &e, float dt) {
    if (mode == Mode::FirstContact) {
        firstContactBoss(e, dt);
        return;
    }
    int k = e.hp / e.maxHp < .32f ? 2 : e.hp / e.maxHp < .66f ? 1 : 0;
    bool late = stage >= 3;
    if (e.phase != k) {
        e.phase = k;
        e.stun = late ? .8f : 1;
        clearHostiles(bullets);
        // Unlock at the first change of pattern. Remind at the second if the
        // amendment is still available. Neither transition opens a modal.
        if (k > 0 && canParley())
            parleyNotice = 3.f;
    }
    float tx = 640 + std::sin(e.age * (late ? .32f : .35f)) * (late ? 220 : stage == 2 ? 275 : 225);
    float ty = 235 + std::sin(e.age * (late ? .57f : .52f)) * (late ? 40 : 65);
    e.x += (tx - e.x) * (1 - std::exp(-1.5f * dt));
    e.y += (ty - e.y) * (1 - std::exp(-1.5f * dt));
    e.rot += dt * (late ? .35f : .4f + k * .15f);
    if (ceasefire)
        return;
    float a = aim(e.x, e.y, p.x, p.y), rate = mods.bossRate * mods.enemyRate;
    e.fire -= dt * rate;
    e.special -= dt * rate;
    if (e.fire <= 0) {
        switch (stage) {
        case 0:
            if (!k) {
                ring(e, 16, 145, e.rot, a);
                e.fire = 1.05f;
            } else {
                for (int i = 0; i < 3; i++)
                    enemyShot(e.x, e.y, e.rot * 2.5f + i * tau / 3, 155.f + k * 14);
                e.fire = .13f;
            }
            break;
        case 1:
            for (int i = 0; i < 4; i++) {
                float b = e.rot * 1.7f + i * tau / 4;
                enemyShot(e.x + std::cos(b) * 75, e.y + std::sin(b) * 75, b + std::sin(e.age) * .7f,
                          160.f + k * 10, 1);
            }
            e.fire = .22f - k * .025f;
            break;
        case 2:
            ring(e, 20 + k * 4, 165.f + k * 14, e.rot * .8f, a + std::sin(e.age) * .22f);
            e.fire = .85f - k * .13f;
            break;
        case 3:
            for (int i = -4 - k; i <= 4 + k; i++)
                enemyShot(e.x, e.y, pi * .5f + i * .16f + std::sin(e.age) * .32f, 170.f + k * 14, 1);
            e.fire = .82f;
            break;
        case 4:
            for (int i = 0; i < 4; i++) {
                float b = e.rot * 1.5f + i * tau / 4;
                enemyShot(e.x, e.y, b, 155.f + k * 15, 1);
                enemyShot(e.x, e.y, b + .08f, 130);
            }
            e.fire = .25f;
            break;
        default:
            ring(e, 20 + k * 4, 155.f + k * 15, e.rot, a);
            for (int i = -1; i <= 1; i++)
                enemyShot(e.x, e.y, a + i * .14f, 220);
            e.fire = .8f - k * .12f;
        }
    }
    if (e.special > 0)
        return;
    if (stage == 0) {
        notaryFan(e, a, 235);
        if ((!mods.noAdds || mods.witness) && k && enemies.size() < 5) {
            spawn(Type::Chaser, e.x + (random() - .5f) * 230, e.y + 80);
            mods.witness = false;
        }
        e.special = 2;
    } else {
        int n = late ? (stage == 4 ? 4 : 2) : (stage == 2 ? 3 : 2);
        soundEvents |= unsigned(Effect::Warning);
        for (int i = 0; i < n; i++) {
            float offset = i - (n - 1) * .5f;
            lasers.push_back({e.x + offset * (late ? 55 : 105), e.y, a + offset * (late ? .24f : .26f),
                              late ? 1.15f : .95f,
                              late         ? 18.f
                              : stage == 2 ? 22.f
                                           : 28.f});
        }
        if ((!mods.noAdds || mods.witness) && k && enemies.size() < 4) {
            if (late)
                spawn(stage == 4 ? Type::Prism : Type::Harrier, random() > .5f ? 100.f : 1180.f, 290);
            else
                spawn(stage == 2 ? Type::Spinner : Type::Turret, random() > .5f ? 1135.f : 145.f, 250);
            mods.witness = false;
        }
        e.special = late ? (stage == 5 ? 3.8f : 4.4f) : (stage == 2 ? 3.4f : 3.2f);
    }
}
void Simulation::updateBullets(float dt) {
    const Zone shield = zone();
    for (auto &b : bullets) {
        if (b.life <= 0)
            continue;
        const float x0 = b.x, y0 = b.y;
        if (!b.hostile && b.homing) {
            if (auto *enemy = nearest(b.x, b.y)) {
                float speed = std::hypot(b.vx, b.vy), a = aim(b.x, b.y, enemy->x, enemy->y),
                      f = 1 - std::exp(-4 * dt);
                b.vx += (std::cos(a) * speed - b.vx) * f;
                b.vy += (std::sin(a) * speed - b.vy) * f;
            }
        }
        if (!b.hostile || !ceasefire) {
            b.x += dt * b.vx;
            b.y += dt * b.vy;
            b.life -= dt;
        }
        if (b.x < -80 || b.x > 1360 || b.y < -80 || b.y > 880) {
            b.life = 0;
            continue;
        }
        if (b.hostile) {
            if (shield.r > 0 && intersects(x0, y0, b.x, b.y, shield.x, shield.y, shield.r)) {
                b.life = 0;
                ++shielded;
                continue;
            }
            if (p.parry > 0 && intersects(x0, y0, b.x, b.y, p.x, p.y, parryRadius)) {
                b.hostile = false;
                b.reflected = true;
                b.homing = true;
                b.life = 2.8f;
                b.hitIds.clear();
                auto *enemy = nearest(b.x, b.y);
                float a = enemy ? aim(b.x, b.y, enemy->x, enemy->y) : p.angle;
                b.vx = std::cos(a) * 830;
                b.vy = std::sin(a) * 830;
                bool perfect = p.parryAge < .105f;
                b.damage = (perfect ? 58 : 38) * mods.reflect;
                b.pierce = 1;
                burst(perfect ? Effect::Perfect : Effect::Reflect, b.x, b.y);
                if (perfect) {
                    ++perfectParries;
                    perfectFlash = .24f;
                }
                ++parries;
                energy(perfect ? 8.f : 4.f);
                score += perfect ? 100 : 40;
                continue;
            }
            float d = distance(b.x, b.y, p.x, p.y);
            if (!b.grazed && d < 32 + upgrades[Magnet] * 14 && d > b.r + 7) {
                b.grazed = true;
                ++grazes;
                energy(2);
                score += 12;
            }
            if (intersects(x0, y0, b.x, b.y, p.x, p.y, pilotRadius + b.r) && hurt("Bullet"))
                b.life = 0;
        } else {
            for (auto &e : enemies) {
                if (e.hp <= 0 || e.spawn > 0 ||
                    std::find(b.hitIds.begin(), b.hitIds.end(), e.id) != b.hitIds.end())
                    continue;
                if (intersects(x0, y0, b.x, b.y, e.x, e.y, e.r + b.r)) {
                    b.hitIds.push_back(e.id);
                    hit(e, b.damage, b.reflected);
                    if (b.pierce-- <= 0) {
                        b.life = 0;
                        break;
                    }
                }
            }
        }
    }
    removeIf(bullets, [](const Bullet &b) { return b.life <= 0; });
}
void Simulation::step(float dt, const Input &input) {
    if (phase != Phase::Combat || !std::isfinite(dt) || dt <= 0)
        return;
    dt = std::min(dt, 1.f / 30);
    time += dt;
    waveTime += dt;
    const bool shortTruce = mods.shortTruceFrom > 0 && waveTime >= mods.shortTruceFrom;
    ceasefire = mods.silence && (shortTruce ? std::fmod(waveTime - mods.shortTruceFrom, 3.f) >= 2.2f
                                            : std::fmod(waveTime, 5.f) >= 3.7f);
    auto tick = [dt](float &seconds) { seconds = std::max(0.f, seconds - dt); };
    tick(parleyNotice);
    tick(perfectFlash);
    tick(p.inv);
    tick(p.fire);
    tick(p.dash);
    tick(p.parry);
    tick(p.dashCd);
    tick(p.parryCd);
    p.parryAge += dt;
    comboTime -= dt;
    if (comboTime <= 0)
        combo = 0;
    float mx = std::clamp(input.mx, -1.f, 1.f), my = std::clamp(input.my, -1.f, 1.f),
          len = std::hypot(mx, my);
    if (len > 1) {
        mx /= len;
        my /= len;
    }
    const bool followHand = input.followHand && std::isfinite(input.targetX) && std::isfinite(input.targetY);
    float handVx = 0, handVy = 0;
    if (followHand) {
        // Follow a position in short, collision-tested steps. A stationary hand has
        // a stationary destination, independent of input/render refresh rate.
        const float dx = std::clamp(input.targetX, pilotMinX, pilotMaxX) - p.x;
        const float dy = std::clamp(input.targetY, pilotMinY, pilotMaxY) - p.y;
        const float distance = std::hypot(dx, dy);
        if (distance > .25f) {
            const float gain = std::min((1.f - std::exp(-dt / .055f)) / dt, 720.f / distance);
            handVx = dx * gain;
            handVy = dy * gain;
        }
        mx = dx;
        my = dy;
        len = distance > 8.f ? 1.f : 0.f;
    }
    if (std::isfinite(input.aimX) && std::isfinite(input.aimY))
        p.angle = aim(p.x, p.y, input.aimX, input.aimY);
    if (input.autoAim)
        if (auto *e = nearest(p.x, p.y))
            p.angle = aim(p.x, p.y, e->x, e->y);
    if (input.dash && p.dashCd <= 0) {
        soundEvents |= unsigned(Effect::Dash);
        p.dash = .17f;
        const auto kit = mode == Mode::FirstContact ? Airframe::Vanguard : airframe;
        p.dashCd = airframeDashCooldown(kit) * mods.dash;
        p.inv = std::max(p.inv, .22f);
        p.dashAngle = len > .1f ? std::atan2(my, mx) : p.angle;
        for (auto &e : enemies)
            e.dashHit = false;
    }
    if (input.parry && p.parryCd <= 0) {
        soundEvents |= unsigned(Effect::Parry);
        p.parry = .23f + upgrades[Parry] * .08f;
        p.parryAge = 0;
        p.parryCd = 1.35f * std::pow(.78f, float(upgrades[Parry]));
    }
    if (input.nova)
        nova();
    if (input.breach)
        breach();
    float oldX = p.x, oldY = p.y;
    if (p.dash > 0) {
        p.vx = std::cos(p.dashAngle) * 1060;
        p.vy = std::sin(p.dashAngle) * 1060;
    } else if (followHand) {
        p.vx = handVx;
        p.vy = handVy;
    } else {
        float ease = 1 - std::exp(-24 * dt);
        p.vx += (mx * 310 - p.vx) * ease;
        p.vy += (my * 310 - p.vy) * ease;
    }
    p.x = std::clamp(p.x + p.vx * dt, pilotMinX, pilotMaxX);
    p.y = std::clamp(p.y + p.vy * dt, pilotMinY, pilotMaxY);
    bool fired = input.shoot && p.fire <= 0 && !ceasefire;
    if (fired) {
        soundEvents |= unsigned(Effect::Shoot);
        p.fire = .11f * std::pow(.82f, float(upgrades[Rapid]));
        shoot(p.x, p.y, p.angle);
    }
    history.push_back({time, p.x, p.y, p.angle, fired});
    while (!history.empty() && history.front().time < time - 1.6f)
        history.pop_front();
    if (!ceasefire)
        for (int i = 1; i <= upgrades[Echo]; i++) {
            auto it = std::lower_bound(history.begin(), history.end(), time - i * .55f,
                                       [](const History &h, float t) { return h.time < t; });
            if (it != history.end() && it->fired)
                shoot(it->x, it->y, it->angle, .38f, true);
        }
    orbitTime -= dt;
    if (!ceasefire && orbitTime <= 0 && upgrades[Orbit]) {
        orbitTime = .32f;
        for (int i = 0; i < upgrades[Orbit]; i++) {
            float a = time * 1.8f + i * tau / upgrades[Orbit], x = p.x + std::cos(a) * 45,
                  y = p.y + std::sin(a) * 45;
            if (auto *e = nearest(x, y))
                shoot(x, y, aim(x, y, e->x, e->y), .5f, true);
        }
    }
    while (planIndex < plan.size() && waveTime >= plan[planIndex].at) {
        auto n = plan[planIndex++];
        if (distance(n.x, n.y, p.x, p.y) < 150)
            n.x = n.x < 640 ? 1180.f : 100.f;
        spawn(n.type, n.x, n.y);
    }
    // A copied run may have lost its original vector capacity. Boss and carrier
    // spawns append during this loop and must never invalidate the current enemy.
    enemies.reserve(56);
    for (std::size_t i = 0; i < enemies.size(); i++) {
        auto &e = enemies[i];
        if (e.hp <= 0)
            continue;
        e.age += dt;
        tick(e.hit);
        tick(e.spawn);
        tick(e.stun);
        if (e.spawn > 0 || e.stun > 0)
            continue;
        if (e.type == Type::Boss)
            updateBoss(e, dt);
        else
            updateEnemy(e, dt);
        if (p.dash > 0 && upgrades[Razor] && !e.dashHit &&
            intersects(oldX, oldY, p.x, p.y, e.x, e.y, e.r + 20)) {
            e.dashHit = true;
            hit(e, float(90 * upgrades[Razor]), false, false);
        }
        if (distance(e.x, e.y, p.x, p.y) < e.r + 7)
            hurt("Collision");
    }
    for (auto &l : lasers) {
        l.time -= dt;
        if (l.time <= 0 && !l.active) {
            soundEvents |= unsigned(Effect::Laser);
            l.active = true;
            l.time = .36f;
        }
        // Running along a beam is unsafe once the invulnerable window ends.
        // Credit a crossing only once the entire active beam has expired.
        if (l.time <= 0) {
            if (mode == Mode::Training && l.drillCrossed && !l.drillHit) {
                ++trainingDodges;
                lastDodgeTime = time;
                soundEvents |= unsigned(Effect::Heal);
            }
            continue;
        }
        if (ceasefire) continue;
        const bool drilling = mode == Mode::Training && p.dash > 0 && (l.active || l.time <= .17f);
        if ((drilling || l.active) &&
            intersects(l.x, l.y, l.x + std::cos(l.angle) * 1600, l.y + std::sin(l.angle) * 1600, p.x, p.y,
                       l.width * .5f + pilotRadius)) {
            if (drilling) l.drillCrossed = true;
            if (mode == Mode::Training && l.active && p.dash <= 0 && p.inv <= 0) l.drillHit = true;
            if (l.active) hurt("Laser");
        }
    }
    removeIf(lasers, [](const Laser &l) { return l.active && l.time <= 0; });
    updateBullets(dt);
    removeIf(enemies, [](const Enemy &e) { return e.hp <= 0; });
    if (mode == Mode::Training) {
        p.hp = p.maxHp;
        p.energy = 100;
        return;
    }
    if (phase != Phase::Combat)
        return;
    if (enemies.empty() && planIndex == plan.size()) {
        clearTime += dt;
        if (clearTime > 1.2f)
            completeEncounter();
    } else
        clearTime = 0;
    if (phase != Phase::Combat)
        return;
    for (auto &item : pickups) {
        item.life -= dt;
        float d = distance(item.x, item.y, p.x, p.y);
        if (d < 160) {
            float a = aim(item.x, item.y, p.x, p.y);
            item.x += std::cos(a) * 250 * dt;
            item.y += std::sin(a) * 250 * dt;
        }
        if (d < 22) {
            credits += item.value;
            energy(2);
            item.life = 0;
        }
    }
    removeIf(pickups, [](const Pickup &item) { return item.life <= 0; });
    if (bossKills && (mode == Mode::FirstContact || trial))
        completeEncounter();
    else if (mode == Mode::FirstContact && autoParley && time >= 18)
        requestParley();
}
} // namespace pact
