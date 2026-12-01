#include "simulation.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace pact {
const std::array<Sector, 6> sectors{{{"Verdigris Bastion", "The Notary", 2400},
                                     {"Violet Foundry", "The Choir", 3600},
                                     {"Crown of Ash", "The Sovereign", 5100},
                                     {"Tidal Archive", "The Leviathan", 5600},
                                     {"Prism Orchard", "The Weaver", 6800},
                                     {"The Unwritten Sky", "The Unwritten", 8200}}};

namespace {
constexpr float tau = 6.283185307f;
std::uint32_t hashSeed(const std::string &text) {
    std::uint32_t state = 2166136261u;
    for (unsigned char c : text)
        state = (state ^ c) * 16777619u;
    return state;
}
// Same Mulberry32 sequence as PactCore.rng. Seeds are ASCII in the native UI.
double sample(std::uint32_t &state) {
    state += 0x6D2B79F5u;
    auto t = (state ^ (state >> 15)) * (1u | state);
    t = (t + ((t ^ (t >> 7)) * (61u | t))) ^ t;
    return double(t ^ (t >> 14)) / 4294967296.0;
}
const std::array<Card, 7> pacts{
    {{"mercy", "Slow Violence", "Enemy bullets travel 30% slower.", "About 40% more bullets."},
     {"mirror", "Return to Sender", "Reflected damage x2.2.", "Normal shots deal 25% less."},
     {"glass", "Glass Covenant", "Enemy hull reduced by 30%.", "Take double damage."},
     {"silence", "Ceasefire", "Bullets stop for 1.3s every 5s.", "Your guns stop too."},
     {"duel", "No Witnesses", "Bosses summon no reinforcements.", "Boss attacks 25% faster."},
     {"sanctuary", "Sacred Ground", "Center circle erases enemy fire.", "Normal shots deal 22% less."},
     {"velocity", "Fast & Fearless", "Dash cooldown reduced by 45%.", "Enemy bullets travel 30% faster."}}};
constexpr int pactSets[6][3] = {{0, 1, 2}, {3, 5, 4}, {6, 1, 3}, {0, 4, 5}, {2, 1, 6}, {3, 1, 4}};
const std::array<Card, 13> equipment{
    {{"scatter", "Trident", "Add two projectiles per shot.", "Damage per projectile -18%."},
     {"rapid", "Overclock", "Shot interval reduced by 18%.", ""},
     {"rail", "Phase Rail", "+2 pierce and +20% damage.", ""},
     {"echo", "Echo Wing", "An armed echo retraces your flight.", ""},
     {"parry", "Mirror Engine", "Parry window +0.08 seconds.", "Parry cooldown reduced by 22%."},
     {"razor", "Razor Drive", "Dashing into an enemy deals 90 damage.", ""},
     {"orbit", "Orbital", "A satellite circles you and fires.", ""},
     {"magnet", "Danger Magnet", "Graze radius +14.", "Energy gain +35%."},
     {"hull", "Second Heart", "Max hull +2. Restore 3 hull.", ""},
     {"leech", "Regenerator", "Restore 1 hull every 12 kills.", ""},
     {"homing", "Seeker", "Shots home in on enemies.", "Shot damage +10%."},
     {"nova", "Supernova", "Nova damage +70%.", "Nova energy cost -20."},
     {"repair", "Field Repair", "Fully restore your hull.", ""}}};
constexpr int equipmentCaps[] = {2, 3, 2, 2, 2, 2, 3, 2, 2, 1, 1, 2, 99};
const std::array<Card, 8> relicCards{
    {{"needle", "Thread of Tomorrow", "Friendly projectiles pierce one more enemy.", "80 credits"},
     {"capacitor", "Storm Capacitor", "Energy gain +20%. Receive 20 energy.", "70 credits"},
     {"second", "Unbroken Heart", "Survive one lethal hit with 3 hull.", "100 credits"},
     {"razor", "Judgment Drive", "Gain a Razor Drive stack.", "80 credits"},
     {"echo", "The Other You", "Gain an Echo Wing stack.", "90 credits"},
     {"lens", "Mercy Lens", "Enemy projectile speed -8%.", "75 credits"},
     {"nova", "Borrowed Sunrise", "Nova energy cost -15 (minimum 35).", "90 credits"},
     {"satellite", "Little Witness", "Gain an Orbital stack.", "80 credits"}}};
constexpr int relicPrices[] = {80, 70, 100, 80, 90, 75, 90, 80};
using Shield = Covenant::Shield;
using Price = Covenant::Price;
const std::array<Covenant, 3> initialClauses{{{Shield::Left, true, false, Price::Reinforcements},
                                              {Shield::None, true, true, Price::WeakerGun},
                                              {Shield::Right, false, true, Price::Fragile}}};
std::string title(const Covenant &spec) {
    switch (spec.shield) {
    case Shield::Left:
        return "Left-side Covenant";
    case Shield::Right:
        return "Right-side Covenant";
    case Shield::Center:
        return "Center-side Covenant";
    default:
        return spec.charged ? "Return to Sender" : "Borrowed Time";
    }
}
Card describe(const Covenant &spec) {
    std::string benefit;
    switch (spec.shield) {
    case Shield::Left:
        benefit = "Left shield";
        break;
    case Shield::Center:
        benefit = "Center shield";
        break;
    case Shield::Right:
        benefit = "Right shield";
        break;
    default:
        break;
    }
    if (spec.slow)
        benefit += benefit.empty() ? "Bullets -28% speed" : " / bullets -28% speed";
    if (spec.charged)
        benefit += benefit.empty() ? "Reflections x1.8" : " / reflections x1.8";
    const char *prices[] = {"Gun damage -35%.", "Two turrets every 9s (up to four).", "Take double damage.",
                            "Boss attacks 25% faster."};
    return {"covenant", title(spec), benefit, prices[static_cast<int>(spec.price)]};
}
Covenant amendment(const Covenant &current, int index) {
    if (index == 0)
        return current;
    if (index == 1)
        return {current.shield == Shield::None ? Shield::Center : current.shield, false, false,
                Price::WeakerGun};
    return initialClauses[1];
}
} // namespace
Simulation::Simulation(Mode runMode, std::string runSeed, Difficulty level, Airframe ship)
    : mode(runMode), seed(std::move(runSeed)), difficulty(level), airframe(ship),
      randomState(hashSeed(seed)) {
    p.hp = p.maxHp = difficulty == Difficulty::Assist ? 10 : 7;
    // Updates to a carrier or boss can append enemies while it is being stepped.
    enemies.reserve(56);
    bullets.reserve(1100);
    if (mode == Mode::FirstContact) {
        wave = 2;
        p.hp = p.maxHp = difficulty == Difficulty::Veteran ? 7 : 10;
        p.energy = 50;
        upgrades[Rail] = upgrades[Parry] = 1;
        for (const auto &spec : initialClauses)
            choices.push_back(describe(spec));
    } else if (mode == Mode::Training) {
        phase = Phase::Combat;
        spawn(Type::Turret, 640, 210);
        enemies[0].hp = enemies[0].maxHp = 999999;
    } else if (mode == Mode::Classic) {
        offerPacts();
    } else {
        p.maxHp += airframe == Airframe::Bastion ? 2 : airframe == Airframe::Wraith ? -2 : 0;
        p.hp = p.maxHp;
        upgrades[airframe == Airframe::Bastion ? Orbit : airframe == Airframe::Wraith ? Parry : Rail] = 1;
        if (mode == Mode::Gauntlet) {
            upgrades[Rapid] = upgrades[Rail] = 1;
            p.energy = 100;
        }
        credits = 50;
        offerRoutes();
        refreshShop();
    }
}
float Simulation::random() { return static_cast<float>(sample(randomState)); }
bool Simulation::has(const char *id) const {
    return std::find(relics.begin(), relics.end(), id) != relics.end();
}
void Simulation::offerRoutes() {
    phase = Phase::Route;
    choices = {{"refuge", "The Quiet Way", "Heal 2 hull. Fewer enemies.", "Lower salvage."},
               {"salvage", "The Forgotten Way", "Gain 30 credits. Collect salvage.", "Standard threat."},
               {"elite", "The Broken Way", "More salvage. Boss bonus: 60 credits.",
                "More enemies. Elite hull +40%."}};
}
void Simulation::offerPacts() {
    phase = Phase::Pact;
    choices.clear();
    for (int i : pactSets[stage])
        choices.push_back(pacts[i]);
}
void Simulation::refreshShop() {
    auto state = hashSeed(seed + "/shop/" + std::to_string(stage));
    shop.clear();
    std::vector<Card> pool;
    for (const auto &item : relicCards) {
        if (has(item.id.c_str()))
            continue;
        if ((item.id == "razor" && upgrades[Razor] >= 2) || (item.id == "echo" && upgrades[Echo] >= 2) ||
            (item.id == "satellite" && upgrades[Orbit] >= 3))
            continue;
        pool.push_back(item);
    }
    while (!pool.empty() && shop.size() < 3) {
        auto it = pool.begin() + int(sample(state) * pool.size());
        shop.push_back(*it);
        pool.erase(it);
    }
}
bool Simulation::purchase(int i) {
    if ((phase != Phase::Route && phase != Phase::Pact && phase != Phase::Upgrade) || i < 0 ||
        i >= int(shop.size()))
        return false;
    auto id = shop[i].id;
    auto it = std::find_if(relicCards.begin(), relicCards.end(), [&](const Card &c) { return c.id == id; });
    if (it == relicCards.end())
        return false;
    int price = relicPrices[it - relicCards.begin()];
    if (credits < price || has(id.c_str()) || (id == "razor" && upgrades[Razor] >= 2) ||
        (id == "echo" && upgrades[Echo] >= 2) || (id == "satellite" && upgrades[Orbit] >= 3))
        return false;
    credits -= price;
    relics.push_back(id);
    shop.erase(shop.begin() + i);
    if (id == "capacitor")
        energy(20);
    if (id == "razor")
        ++upgrades[Razor];
    if (id == "echo")
        ++upgrades[Echo];
    if (id == "satellite")
        ++upgrades[Orbit];
    return true;
}
bool Simulation::repair() {
    if ((phase != Phase::Route && phase != Phase::Pact && phase != Phase::Upgrade) || credits < 35 ||
        p.hp >= p.maxHp)
        return false;
    credits -= 35;
    heal(2);
    return true;
}
bool Simulation::setDirector(Director d) {
    if (mode != Mode::Expedition || (phase != Phase::Route && phase != Phase::Pact))
        return false;
    director = d;
    return true;
}
void Simulation::offerUpgrades() {
    phase = Phase::Upgrade;
    choices.clear();
    bullets.clear();
    lasers.clear();
    auto state = hashSeed(seed + "/upgrade/" + std::to_string(stage) + "/" + std::to_string(wave));
    std::vector<Card> pool;
    for (int i = 0; i < Repair; i++)
        if (upgrades[i] < equipmentCaps[i])
            pool.push_back(equipment[i]);
    while (!pool.empty() && choices.size() < 3) {
        auto it = pool.begin() + int(sample(state) * pool.size());
        choices.push_back(*it);
        pool.erase(it);
    }
    if (p.hp <= p.maxHp * .55f || choices.empty()) {
        if (choices.size() == 3)
            choices.back() = equipment[Repair];
        else
            choices.push_back(equipment[Repair]);
    }
}
bool Simulation::choose(int index) {
    if (index < 0 || index >= int(choices.size()))
        return false;
    const auto selected = choices[index];
    if ((phase == Phase::Pact || phase == Phase::Parley) && mode == Mode::FirstContact)
        return signCovenant(phase == Phase::Parley ? amendment(covenant, index) : initialClauses[index]);
    if (phase == Phase::Route) {
        route = selected.id;
        if (route == "refuge")
            heal(2);
        if (route == "salvage")
            credits += 30;
        offerPacts();
        return true;
    }
    if (phase == Phase::Pact) {
        const auto &id = selected.id;
        mods = {};
        broken = false;
        pactName = selected.title;
        if (id == "mercy") {
            mods.speed = .7f;
            mods.extra = true;
        }
        if (id == "mirror") {
            mods.reflect = 2.2f;
            mods.gun = .75f;
        }
        if (id == "glass") {
            mods.hp = .7f;
            mods.damage = 2;
        }
        if (id == "silence")
            mods.silence = true;
        if (id == "duel") {
            mods.noAdds = true;
            mods.bossRate = 1.25f;
        }
        if (id == "sanctuary") {
            mods.sanctuary = true;
            mods.gun = .78f;
        }
        if (id == "velocity") {
            mods.dash = .55f;
            mods.speed = 1.3f;
        }
        soundEvents |= unsigned(Effect::Signed);
        startWave();
        return true;
    }
    if (phase != Phase::Upgrade)
        return false;
    auto it =
        std::find_if(equipment.begin(), equipment.end(), [&](const Card &c) { return c.id == selected.id; });
    if (it == equipment.end())
        return false;
    ++upgrades[it - equipment.begin()];
    soundEvents |= unsigned(Effect::Signed);
    if (selected.id == "hull") {
        p.maxHp += 2;
        heal(3);
    }
    if (selected.id == "repair")
        p.hp = p.maxHp;
    if (gauntletDraft) {
        gauntletDraft = false;
        offerRoutes();
    } else {
        ++wave;
        startWave();
    }
    return true;
}
bool Simulation::signCovenant(const Covenant &spec) {
    if (mode != Mode::FirstContact || (phase != Phase::Pact && phase != Phase::Parley) || broken ||
        (revision && !amendments))
        return false;
    int benefit = (spec.shield != Shield::None ? 2 : 0) + int(spec.slow) + int(spec.charged);
    int payment = spec.price == Price::Fragile || spec.price == Price::Reinforcements ? 3 : 2;
    if (benefit == 0 || benefit > 3 || benefit > payment)
        return false;
    const float oldSpeed = mods.speed;
    covenant = spec;
    pactName = title(spec);
    mods = {};
    mods.speed = spec.slow ? .72f : 1;
    mods.reflect = spec.charged ? 1.8f : 1;
    mods.noAdds = spec.price != Price::Reinforcements;
    if (spec.price == Price::WeakerGun)
        mods.gun = .65f;
    if (spec.price == Price::Fragile)
        mods.damage = 2;
    if (spec.price == Price::Haste)
        mods.bossRate = 1.25f;
    soundEvents |= unsigned(Effect::Signed);
    if (revision++ == 0) {
        startWave();
        enemies.front().special = 9;
    } else {
        --amendments;
        for (auto &b : bullets)
            if (b.hostile) {
                b.vx *= mods.speed / oldSpeed;
                b.vy *= mods.speed / oldSpeed;
            }
        phase = Phase::Combat;
        choices.clear();
    }
    return true;
}
bool Simulation::requestParley() {
    if (mode != Mode::FirstContact || phase != Phase::Combat || broken || amendments <= 0 || time < 8 ||
        std::none_of(
            enemies.begin(), enemies.end(), [](const Enemy &e) { return e.type == Type::Boss && e.hp > 0; }))
        return false;
    phase = Phase::Parley;
    autoParley = false;
    choices.clear();
    for (int i = 0; i < 3; ++i)
        choices.push_back(describe(amendment(covenant, i)));
    return true;
}
bool Simulation::cancelParley() {
    if (phase != Phase::Parley)
        return false;
    phase = Phase::Combat;
    choices.clear();
    autoParley = false;
    return true;
}
Zone Simulation::zone() const {
    if (mode == Mode::FirstContact) {
        if (!revision || broken || covenant.shield == Shield::None)
            return {};
        return {covenant.shield == Shield::Left    ? 320.f
                : covenant.shield == Shield::Right ? 960.f
                                                   : 640.f,
                520, 86};
    }
    return mods.sanctuary ? Zone{640, 400, 76} : Zone{};
}
void Simulation::startWave() {
    if (mode == Mode::Gauntlet)
        wave = 2;
    phase = Phase::Combat;
    waveTime = clearTime = 0;
    bullets.clear();
    lasers.clear();
    enemies.clear();
    pickups.clear();
    choices.clear();
    history.clear();
    plan.clear();
    planIndex = 0;
    ceasefire = false;
    p.x = 640;
    p.y = 560;
    p.vx = p.vy = 0;
    p.inv = 1.8f;
    p.dash = p.parry = 0;
    p.fire = .25f;
    ++encounters;
    if (wave == 2) {
        spawn(Type::Boss, 640, 230);
        return;
    }
    const std::string stageWave = std::to_string(stage) + "/" + std::to_string(wave);
    if (mode == Mode::Classic) {
        auto state = hashSeed(seed + "/wave/" + stageWave);
        std::vector<Type> pool =
            stage ? std::vector<Type>{Type::Chaser, Type::Turret, Type::Spinner, Type::Lancer, Type::Warden}
                  : std::vector<Type>{Type::Chaser, Type::Chaser, Type::Turret, Type::Spinner};
        for (int i = 0; i < 12 + stage * 6 + wave * 6; ++i) {
            auto type = pool[int(sample(state) * pool.size())];
            float a = float(sample(state)) * tau;
            float x = std::clamp(640 + std::cos(a) * 540, 70.f, 1210.f),
                  y = std::clamp(400 + std::sin(a) * 300, 120.f, 660.f);
            if (i == 0) {
                x = 360;
                y = 170;
            }
            if (i == 1) {
                x = 920;
                y = 180;
            }
            plan.push_back({1 + i * (wave ? 1.05f : 1.3f), type, x, y});
        }
        return;
    }
    const char *directors[] = {"balanced", "pursuit", "crossfire"};
    auto state = hashSeed(seed + "/expedition/" + stageWave + "/" + route + "/" +
                          directors[static_cast<int>(director)]);
    const std::vector<Type> pools[] = {
        {Type::Chaser, Type::Turret, Type::Spinner},
        {Type::Chaser, Type::Turret, Type::Harrier, Type::Lancer},
        {Type::Spinner, Type::Warden, Type::Prism, Type::Chaser},
        {Type::Harrier, Type::Prism, Type::Carrier, Type::Lancer, Type::Turret, Type::Chaser}};
    const auto &pool = pools[std::min(stage, 3)];
    const int count = std::min(36, int(std::round((12 + stage * 3 + wave * 4) * (route == "refuge"  ? .85
                                                                                 : route == "elite" ? 1.2
                                                                                                    : 1))));
    for (int i = 0; i < count; i++) {
        auto type = pool[int(sample(state) * pool.size())];
        float a = float(i * 2.39996 + sample(state) * .5);
        if (i % 4 == 0 && director == Director::Pursuit)
            type = Type::Harrier;
        if (i % 4 == 0 && director == Director::Crossfire)
            type = stage > 1 ? Type::Prism : Type::Turret;
        plan.push_back({1.25f + i * (director == Director::Crossfire ? 1.2f : 1.05f), type,
                        std::clamp(640 + std::cos(a) * 499.2f, 75.f, 1205.f),
                        std::clamp(336 + std::sin(a) * 240, 162.f, 630.f)});
    }
}
void Simulation::completeEncounter() {
    if (mode == Mode::FirstContact) {
        enemies.clear();
        bullets.clear();
        lasers.clear();
        phase = Phase::Won;
        soundEvents |= unsigned(Effect::Victory);
        score += broken ? 1000 : 3500;
        return;
    }
    pickups.clear();
    if (wave != 2) {
        offerUpgrades();
        return;
    }
    score += broken ? 1000 : 3000;
    heal(2);
    if (route == "elite")
        credits += 60;
    ++stage;
    wave = 0;
    bullets.clear();
    lasers.clear();
    history.clear();
    if (stage == (mode == Mode::Classic ? 3 : 6)) {
        phase = Phase::Won;
        soundEvents |= unsigned(Effect::Victory);
        score += std::max(0, int(std::round(mode == Mode::Classic ? 6000 - time * 4 : 9000 - time * 3))) +
                 int(p.hp) * 250;
    } else if (mode == Mode::Classic) {
        offerPacts();
    } else {
        offerRoutes();
        refreshShop();
        p.energy = std::max(35.f, p.energy);
        if (mode == Mode::Gauntlet) {
            gauntletDraft = true;
            offerUpgrades();
        }
    }
}
} // namespace pact
