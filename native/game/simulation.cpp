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
// One amendment per authored pact, with a second destination for Sacred Ground.
const std::array<Card, 7> amendmentsByPact{{
    {"barrage", "Lighter barrage", "Enemy bullets travel 15% slower.", "About 15% more bullets."},
    {"balanced", "Balanced fire", "Reflected damage x1.5.", "Normal shots deal 10% less."},
    {"reprieve", "One reprieve", "Take normal damage on the next hit.", "Pay 50 Nova energy."},
    {"truce", "Short truce", "Bullets stop for 0.8s every 3s.", "Your guns stop too."},
    {"witness", "One witness", "Boss attacks only 10% faster.", "Allow one reinforcement."},
    {"left", "Left sanctuary", "Move the circle to the left.", "Normal shots deal 22% less."},
    {"steady", "Steady flight", "Dash cooldown reduced by 25%.", "Enemy bullets travel 10% faster."},
}};
const Card rightSanctuary{"right", "Right sanctuary", "Move the circle to the right.",
                          "Normal shots deal 22% less."};
constexpr float reprieveCost = 50;
int pactIndex(const std::string &id, int stage) {
    if (stage >= 0 && stage < int(sectors.size()))
        for (const int i : pactSets[stage])
            if (pacts[i].id == id)
                return i;
    return -1;
}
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
int equipmentIndex(const std::string &id) {
    for (int i = 0; i < int(equipment.size()); ++i)
        if (equipment[i].id == id)
            return i;
    return -1;
}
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
bool sameTerms(const Covenant &a, const Covenant &b) {
    return a.shield == b.shield && a.slow == b.slow && a.charged == b.charged && a.price == b.price;
}
} // namespace
const Card *Simulation::checkpointCard(const std::string &id, bool relic) {
    const auto lookup = [&id](const auto &cards) -> const Card * {
        for (const auto &card : cards)
            if (card.id == id)
                return &card;
        return nullptr;
    };
    return relic ? lookup(relicCards) : lookup(equipment);
}
int Simulation::upgradeLimit(int index) {
    return index >= 0 && index < UpgradeCount ? equipmentCaps[index] : 0;
}
Simulation::Simulation(Mode runMode, std::string runSeed, Difficulty level, Airframe ship)
    : mode(runMode), seed(std::move(runSeed)), difficulty(level), airframe(ship),
      randomState(hashSeed(seed)) {
    // A pilot rehearsing a chosen airframe must get the same loadout and
    // timings as in a run. Only the introductory duel has its own loadout.
    if (mode != Mode::FirstContact) {
        p.hp = p.maxHp = float(startingHull(difficulty, airframe));
        upgrades[airframe == Airframe::Bastion ? Orbit : airframe == Airframe::Wraith ? Parry : Rail] = 1;
    }
    // Updates to a carrier or boss can append enemies while it is being stepped.
    enemies.reserve(56);
    bullets.reserve(1100);
    if (mode == Mode::FirstContact) {
        wave = 2;
        amendments = 1;
        p.hp = p.maxHp = difficulty == Difficulty::Veteran ? 7.f : 10.f;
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
        if (mode == Mode::Gauntlet) {
            upgrades[Rapid] = upgrades[Rail] = 1;
            p.energy = 100;
        }
        credits = 50;
        offerRoutes();
        refreshShop();
    }
}
bool Simulation::prepareTrial(int sectorIndex) {
    if (sectorIndex < 0 || sectorIndex >= int(sectors.size()) || mode != Mode::Expedition || trial ||
        phase != Phase::Route || stage != 0 || wave != 0 || encounters != 0 || time != 0 || revision != 0 ||
        !route.empty() || !relics.empty())
        return false;

    trial = true;
    stage = sectorIndex;
    wave = 2;
    director = Director::Balanced;
    credits = 0;
    shop.clear();
    // Keep the selected airframe's inherent upgrade. Give every pilot a
    // Second Heart and a Mirror Engine, independent of the campaign draft.
    ++upgrades[Hull];
    ++upgrades[Parry];
    p.maxHp += 2;
    p.hp = p.maxHp;
    p.energy = 50;
    offerPacts();
    return true;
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
    if (mode == Mode::Gauntlet) {
        choices[0].benefit = "Heal 2 hull. Boss hull -10%.";
        choices[2].price = "Boss hull +15%.";
    }
}
void Simulation::offerPacts() {
    phase = Phase::Pact;
    choices.clear();
    for (int i : pactSets[stage])
        choices.push_back(pacts[i]);
}
bool Simulation::relicFits(const std::string &id) const {
    return !(id == "razor" && upgrades[Razor] >= equipmentCaps[Razor]) &&
           !(id == "echo" && upgrades[Echo] >= equipmentCaps[Echo]) &&
           !(id == "satellite" && upgrades[Orbit] >= equipmentCaps[Orbit]);
}
void Simulation::refreshShop() {
    auto state = hashSeed(seed + "/shop/" + std::to_string(stage));
    shop.clear();
    std::vector<Card> pool;
    for (const auto &item : relicCards) {
        if (has(item.id.c_str()))
            continue;
        if (!relicFits(item.id))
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
    if (trial || (phase != Phase::Route && phase != Phase::Pact && phase != Phase::Upgrade) || i < 0 ||
        i >= int(shop.size()))
        return false;
    auto id = shop[i].id;
    auto it = std::find_if(relicCards.begin(), relicCards.end(), [&](const Card &c) { return c.id == id; });
    if (it == relicCards.end())
        return false;
    int price = relicPrices[it - relicCards.begin()];
    if (credits < price || has(id.c_str()) || !relicFits(id))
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
    if (phase == Phase::Upgrade)
        refreshCappedOffer();
    soundEvents |= unsigned(Effect::Upgrade);
    return true;
}
bool Simulation::repair() {
    if (trial || (phase != Phase::Route && phase != Phase::Pact && phase != Phase::Upgrade) || credits < 35 ||
        p.hp >= p.maxHp)
        return false;
    credits -= 35;
    heal(2);
    soundEvents |= unsigned(Effect::Upgrade);
    return true;
}
bool Simulation::setDirector(Director d) {
    if (trial || mode != Mode::Expedition || (phase != Phase::Route && phase != Phase::Pact))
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
void Simulation::refreshCappedOffer() {
    // A relic bought during a refit can put one of the displayed upgrades at its cap.
    // Preserve the other cards and the combat random stream.
    for (int index = 0; index < int(choices.size()); ++index) {
        if (canChoose(index))
            continue;
        for (int i = 0; i < UpgradeCount; ++i) {
            if (upgrades[i] < equipmentCaps[i] &&
                std::none_of(choices.begin(), choices.end(),
                             [i](const Card &card) { return card.id == equipment[i].id; })) {
                choices[index] = equipment[i];
                return;
            }
        }
        choices.erase(choices.begin() + index);
        return;
    }
}
bool Simulation::applyPact(const std::string &id, bool breached) {
    const int i = pactIndex(id, stage);
    if (i < 0 || mode == Mode::FirstContact || mode == Mode::Training)
        return false;
    mods = {};
    pactId = id;
    pactName = pacts[i].title;
    revision = 1;
    amendments = mode == Mode::Expedition && !breached ? 1 : 0;
    broken = breached;
    if (broken)
        mods.enemyRate = 1.25f;
    else if (id == "mercy") {
        mods.speed = .7f;
        mods.extra = true;
    } else if (id == "mirror") {
        mods.reflect = 2.2f;
        mods.gun = .75f;
    } else if (id == "glass") {
        mods.hp = .7f;
        mods.damage = 2;
    } else if (id == "silence")
        mods.silence = true;
    else if (id == "duel") {
        mods.noAdds = true;
        mods.bossRate = 1.25f;
    } else if (id == "sanctuary") {
        mods.sanctuary = true;
        mods.gun = .78f;
    } else if (id == "velocity") {
        mods.dash = .55f;
        mods.speed = 1.3f;
    }
    return true;
}
bool Simulation::canChoose(int index) const {
    if (index < 0 || index >= int(choices.size()))
        return false;
    if ((phase == Phase::Pact || phase == Phase::Parley) && mode == Mode::FirstContact)
        return canSignCovenant(previewCovenant(index));
    if (phase == Phase::Parley) {
        if (!canAmend() || index == 0)
            return false;
        const int pact = pactIndex(pactId, stage);
        if (pact < 0)
            return false;
        if (index == 2)
            return pactId == "sanctuary" && choices[index].id == rightSanctuary.id;
        return index == 1 && choices[index].id == amendmentsByPact[pact].id &&
               (pactId != "glass" || p.energy >= reprieveCost);
    }
    if (phase == Phase::Upgrade) {
        const int i = equipmentIndex(choices[index].id);
        return i >= 0 && upgrades[i] < equipmentCaps[i];
    }
    return phase == Phase::Route || (phase == Phase::Pact && pactIndex(choices[index].id, stage) >= 0);
}
bool Simulation::choose(int index) {
    if (!canChoose(index))
        return false;
    const auto selected = choices[index];
    if ((phase == Phase::Pact || phase == Phase::Parley) && mode == Mode::FirstContact)
        return signCovenant(previewCovenant(index));
    if (phase == Phase::Parley) {
        signExpeditionAmendment(index);
        return true;
    }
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
        if (!applyPact(selected.id))
            return false;
        if (trial)
            signedTrialSlot = stage * 3 + index;
        soundEvents |= unsigned(Effect::Signed);
        startWave();
        return true;
    }
    if (phase != Phase::Upgrade)
        return false;
    ++upgrades[equipmentIndex(selected.id)];
    shop.erase(std::remove_if(shop.begin(), shop.end(), [this](const Card &c) { return !relicFits(c.id); }),
               shop.end());
    soundEvents |= unsigned(Effect::Upgrade);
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
Covenant Simulation::previewCovenant(int index) const {
    if (mode != Mode::FirstContact || index < 0 || index >= int(initialClauses.size()))
        return covenant;
    if (phase == Phase::Pact)
        return initialClauses[index];
    if (phase != Phase::Parley || index == 0)
        return covenant;
    // Offer a fresh position and a reflection build. Neither can duplicate the
    // current terms, including a contract composed manually in the editor.
    if (index == 1) {
        const auto destination = covenant.shield == Shield::None   ? Shield::Center
                                 : covenant.shield == Shield::Left ? Shield::Right
                                                                    : Shield::Left;
        return {destination, false, false, Price::WeakerGun};
    }
    return covenant.shield == Shield::None && covenant.charged ? initialClauses[2] : initialClauses[1];
}
bool Simulation::canSignCovenant(const Covenant &spec) const {
    if (mode != Mode::FirstContact || broken || spec.shield < Shield::None || spec.shield > Shield::Right ||
        spec.price < Price::WeakerGun || spec.price > Price::Haste)
        return false;
    if (phase == Phase::Parley) {
        if (!canAmend() || sameTerms(spec, covenant))
            return false;
    } else if (phase != Phase::Pact || revision != 0)
        return false;
    int benefit = (spec.shield != Shield::None ? 2 : 0) + int(spec.slow) + int(spec.charged);
    int payment = spec.price == Price::Fragile || spec.price == Price::Reinforcements ? 3 : 2;
    return benefit > 0 && benefit <= payment;
}
bool Simulation::signCovenant(const Covenant &spec) {
    if (!canSignCovenant(spec))
        return false;
    covenant = spec;
    pactId = "covenant";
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
    if (revision++ == 0) {
        soundEvents |= unsigned(Effect::Signed);
        startWave();
        enemies.front().special = 9;
    } else {
        soundEvents |= unsigned(Effect::Amend);
        --amendments;
        phase = Phase::Combat;
        choices.clear();
    }
    return true;
}
void Simulation::signExpeditionAmendment(int index) {
    // choose() has rechecked the live boss, the offered clause and its price.
    // No wave reset and no edits to projectiles already in flight.
    const auto &offer = choices[index];
    if (pactId == "mercy") {
        mods.speed = .85f;
        mods.extraChance = .15f;
    } else if (pactId == "mirror") {
        mods.reflect = 1.5f;
        mods.gun = .9f;
    } else if (pactId == "glass") {
        p.energy -= reprieveCost;
        mods.reprieve = true;
    } else if (pactId == "silence")
        mods.shortTruceFrom = (std::floor(waveTime / 5.f) + 1) * 5.f;
    else if (pactId == "duel") {
        mods.bossRate = 1.1f;
        mods.witness = true;
    } else if (pactId == "sanctuary")
        mods.sanctuaryX = index == 1 ? 320.f : 960.f;
    else if (pactId == "velocity") {
        mods.dash = .75f;
        mods.speed = 1.1f;
    }
    pactName = offer.title;
    ++revision;
    --amendments;
    soundEvents |= unsigned(Effect::Amend);
    phase = Phase::Combat;
    choices.clear();
}
bool Simulation::canAmend() const {
    if (broken || revision != 1 || amendments != 1 || wave != 2 || p.hp <= 0)
        return false;
    if (mode == Mode::FirstContact) {
        if (time < 8)
            return false;
    } else if (mode != Mode::Expedition || pactIndex(pactId, stage) < 0)
        return false;
    return std::any_of(enemies.begin(), enemies.end(), [this](const Enemy &e) {
        return e.type == Type::Boss && e.hp > 0 && (mode == Mode::FirstContact || e.phase > 0);
    });
}
bool Simulation::canParley() const { return phase == Phase::Combat && canAmend(); }
bool Simulation::requestParley() {
    if (!canParley())
        return false;
    phase = Phase::Parley;
    autoParley = false;
    parleyNotice = 0;
    choices.clear();
    if (mode == Mode::FirstContact) {
        for (int i = 0; i < 3; ++i)
            choices.push_back(describe(previewCovenant(i)));
    } else {
        const int current = pactIndex(pactId, stage);
        choices = {pacts[current], amendmentsByPact[current]};
        if (pactId == "sanctuary")
            choices.push_back(rightSanctuary);
    }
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
    return mods.sanctuary ? Zone{mods.sanctuaryX, 400, 76} : Zone{};
}
void Simulation::startWave() {
    if (mode == Mode::Gauntlet)
        wave = 2;
    phase = Phase::Combat;
    waveTime = clearTime = 0;
    parleyNotice = perfectFlash = 0;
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
    if (mode == Mode::FirstContact || trial) {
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
        return;
    }
    mods = {};
    broken = ceasefire = false;
    revision = amendments = 0;
    pactId.clear();
    pactName.clear();
    if (mode == Mode::Classic) {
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
