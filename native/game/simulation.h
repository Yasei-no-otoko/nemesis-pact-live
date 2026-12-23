#pragma once
#include "sound_event.h"

#include <array>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace pact {

inline constexpr float arenaWidth = 1280, arenaHeight = 800;
inline constexpr float pilotMinX = 36, pilotMaxX = 1244, pilotMinY = 112, pilotMaxY = 695;
inline constexpr float parryRadius = 70.f, pilotRadius = 5.f, fanStep = .13f;
inline constexpr float laserArmDelay = .28f;
inline constexpr float firstLaserWidth(int phase) { return 15.f + phase * 2; }
inline constexpr int fanHalfCount(int phase) { return 3 + phase; }
enum class Mode { FirstContact, Expedition, Gauntlet, Classic, Training };
enum class Phase { Route, Pact, Combat, Upgrade, Parley, Won, Dead };
enum class Type { Chaser, Turret, Spinner, Lancer, Warden, Harrier, Prism, Carrier, Boss };
enum class Tell { None, Ring, Fan, Laser };
enum class Difficulty { Assist, Standard, Veteran };
enum class Airframe { Vanguard, Wraith, Bastion };
enum class Director { Balanced, Pursuit, Crossfire };

// Base stats shown in the hangar, before relics and pacts alter a run.
inline constexpr int startingHull(Difficulty level, Airframe kit) {
    return (level == Difficulty::Assist ? 10 : 7) +
           (kit == Airframe::Bastion ? 2 : kit == Airframe::Wraith ? -2 : 0);
}
inline constexpr float airframeDashCooldown(Airframe kit) {
    return .95f * (kit == Airframe::Bastion ? 1.2f : kit == Airframe::Wraith ? .75f : 1.f);
}

struct Card {
    std::string id, title, benefit, price;
};
struct Sector {
    const char *name;
    const char *boss;
    int bossHp;
};
extern const std::array<Sector, 6> sectors;

struct Pilot {
    float x = 640, y = 552, vx = 0, vy = 0, angle = -1.5707963f;
    float hp = 7, maxHp = 7, energy = 35, inv = 0, dash = 0, parry = 0, dashCd = 0, parryCd = 0;
    float fire = 0, dashAngle = 0, parryAge = 0;
};
struct Enemy {
    Type type = Type::Chaser;
    int id = 0, phase = 0, attackCount = 0;
    float x = 0, y = 0, r = 18, hp = 0, maxHp = 0, rot = 0, hit = 0, spawn = 0, stun = 0, age = 0;
    float fire = 0, special = 0, charge = 0, vx = 0, vy = 0, tx = 0, ty = 0, tellTime = 0, tellAngle = 0;
    Tell tell = Tell::None;
    bool elite = false, dashHit = false, locked = false;
};
struct Bullet {
    float x = 0, y = 0, vx = 0, vy = 0, r = 5, life = 9, damage = 10;
    bool hostile = true, reflected = false, grazed = false, homing = false, ghost = false;
    int shape = 0, pierce = 0;
    std::vector<int> hitIds;
};
struct Laser {
    float x, y, angle, time, width;
    bool active = false;
    bool drillCrossed = false, drillHit = false;
};
struct Pickup {
    float x, y, life;
    int value;
};
struct Companion {
    float x, y, angle;
    bool echo;
};
struct Zone {
    float x = 0, y = 0, r = 0;
};
// Transient graphics cues are separate from gameplay RNG and persisted run state.
struct Burst {
    Effect effect{};
    float x{}, y{}, time{};
    unsigned serial{};
};
struct Input {
    float mx = 0, my = 0, aimX = 640, aimY = 0;
    bool autoAim = true, shoot = true, dash = false, parry = false, nova = false, breach = false;
    bool followHand = false;
    float targetX{}, targetY{};
};
struct Covenant {
    enum class Shield { None, Left, Center, Right };
    enum class Price { WeakerGun, Reinforcements, Fragile, Haste };
    Shield shield = Shield::Center;
    bool slow = false, charged = false;
    Price price = Price::WeakerGun;
};

class Simulation {
  public:
    Simulation(Mode mode = Mode::FirstContact, std::string seed = "NEMESIS",
               Difficulty difficulty = Difficulty::Standard, Airframe airframe = Airframe::Vanguard);
    Mode mode;
    Phase phase = Phase::Pact;
    std::string seed, pactName, pactId, lastDamage;
    Pilot p;
    unsigned soundEvents = 0;
    std::array<Burst, 32> bursts{};
    unsigned burstSerial = 0;
    int stage = 0, wave = 0, score = 0, kills = 0, bossKills = 0, breaches = 0, parries = 0, grazes = 0;
    int credits = 0, revision = 0, amendments = 0, shielded = 0, encounters = 0, damageTaken = 0;
    int perfectParries = 0;
    // Training is endless. Count real intersections, independent of invulnerability.
    int trainingDodges = 0;
    float lastDodgeTime = -10;
    bool drillComplete() const { return mode==Mode::Training && parries>=3 && trainingDodges>0; }
    float time = 0, waveTime = 0, reflectedDamage = 0, gunDamage = 0;
    float parleyNotice = 0, perfectFlash = 0;
    bool broken = false, ceasefire = false;
    std::vector<Enemy> enemies;
    std::vector<Bullet> bullets;
    std::vector<Laser> lasers;
    std::vector<Pickup> pickups;
    std::vector<Card> choices, shop;
    Covenant covenant;
    // A trial starts at a single Expedition boss. Its record always belongs
    // to the original signed card, including after an amendment or breach.
    bool prepareTrial(int sectorIndex);
    bool isTrial() const { return trial; }
    int trialSlot() const { return signedTrialSlot; }
    // For Route/Pact/Upgrade/Parley, the caller previews choices and confirms one.
    bool canChoose(int index) const;
    bool choose(int index);
    Covenant previewCovenant(int index) const;
    bool canSignCovenant(const Covenant &spec) const;
    bool signCovenant(const Covenant &spec);
    bool canParley() const;
    bool requestParley();
    bool cancelParley();
    bool purchase(int shopIndex);
    bool repair();
    bool setDirector(Director director);
    Difficulty currentDifficulty() const { return difficulty; }
    Airframe currentAirframe() const { return airframe; }
    Director currentDirector() const { return director; }
    float novaCost() const;
    Zone zone() const;
    int companions(std::array<Companion, 5> &output) const;
    void step(float dt, const Input &input = {});

  private:
    friend struct CheckpointCodec;
    static const Card *checkpointCard(const std::string &id, bool relic);
    static int upgradeLimit(int index);
    bool relicFits(const std::string &id) const;
    void refreshCappedOffer();
    enum Upgrade {
        Scatter,
        Rapid,
        Rail,
        Echo,
        Parry,
        Razor,
        Orbit,
        Magnet,
        Hull,
        Leech,
        Homing,
        Nova,
        Repair,
        UpgradeCount
    };
    struct Mods {
        float speed = 1, hp = 1, damage = 1, gun = 1, reflect = 1, dash = 1, bossRate = 1, enemyRate = 1;
        bool extra = false, silence = false, sanctuary = false, noAdds = false;
        // Optional boss amendments expire with this sector or immediately on a breach.
        float extraChance = .4f, sanctuaryX = 640, shortTruceFrom = 0;
        bool reprieve = false, witness = false;
    } mods;
    struct Arrival {
        float at;
        Type type;
        float x, y;
    };
    struct History {
        float time, x, y, angle;
        bool fired;
    };
    Difficulty difficulty;
    Airframe airframe;
    Director director = Director::Balanced;
    bool trial = false;
    int signedTrialSlot = -1;
    std::array<int, UpgradeCount> upgrades{};
    std::vector<std::string> relics;
    std::string route;
    std::uint32_t randomState = 0;
    int nextId = 1, combo = 0;
    float clearTime = 0, comboTime = 0, orbitTime = 0;
    bool autoParley = true, revived = false, gauntletDraft = false;
    std::vector<Arrival> plan;
    std::size_t planIndex = 0;
    std::deque<History> history;
    bool applyPact(const std::string &id, bool breached = false);
    bool canAmend() const;
    void signExpeditionAmendment(int index);
    void offerRoutes();
    void offerPacts();
    void offerUpgrades();
    void refreshShop();
    void startWave();
    void completeEncounter();
    void spawn(Type, float, float);
    void updateEnemy(Enemy &, float);
    void updateBoss(Enemy &, float);
    void firstContactBoss(Enemy &, float);
    void updateBullets(float);
    Enemy *nearest(float, float);
    Bullet *bullet(float, float, float, float, bool);
    void enemyShot(float, float, float, float, int shape = 0, float extraOffset = .085f);
    void notaryFan(const Enemy &, float direction, float speed);
    void ring(const Enemy &, int, float, float, float gap = 100);
    void shoot(float, float, float, float scale = 1, bool ghost = false);
    void hit(Enemy &, float, bool reflected = false, bool shot = true);
    bool hurt(const char *cause);
    void burst(Effect effect, float x, float y);
    void energy(float);
    void heal(float);
    void breach();
    void nova();
    bool has(const char *) const;
    float random();
};
Input demoInput(const Simulation &);
int demoChoice(const Simulation &);
bool advanceDemoMenu(Simulation &);
} // namespace pact
