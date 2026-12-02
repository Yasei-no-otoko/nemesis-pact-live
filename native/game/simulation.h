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
enum class Mode { FirstContact, Expedition, Gauntlet, Classic, Training };
enum class Phase { Route, Pact, Combat, Upgrade, Parley, Won, Dead };
enum class Type { Chaser, Turret, Spinner, Lancer, Warden, Harrier, Prism, Carrier, Boss };
enum class Tell { None, Ring, Fan, Laser };
enum class Difficulty { Assist, Standard, Veteran };
enum class Airframe { Vanguard, Wraith, Bastion };
enum class Director { Balanced, Pursuit, Crossfire };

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
    std::string seed, pactName;
    Pilot p;
    unsigned soundEvents = 0;
    int stage = 0, wave = 0, score = 0, kills = 0, bossKills = 0, breaches = 0, parries = 0, grazes = 0;
    int credits = 0, revision = 0, amendments = 1, shielded = 0, encounters = 0, damageTaken = 0;
    float time = 0, waveTime = 0, reflectedDamage = 0, gunDamage = 0;
    bool broken = false, ceasefire = false;
    std::vector<Enemy> enemies;
    std::vector<Bullet> bullets;
    std::vector<Laser> lasers;
    std::vector<Pickup> pickups;
    std::vector<Card> choices, shop;
    Covenant covenant;
    // For Route/Pact/Upgrade/Parley, the caller previews choices and confirms one.
    bool choose(int index);
    bool signCovenant(const Covenant &spec);
    bool requestParley();
    bool cancelParley();
    bool purchase(int shopIndex);
    bool repair();
    bool setDirector(Director director);
    float novaCost() const;
    Zone zone() const;
    int companions(std::array<Companion, 5> &output) const;
    void step(float dt, const Input &input = {});

  private:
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
    void enemyShot(float, float, float, float, int shape = 0);
    void ring(const Enemy &, int, float, float, float gap = 100);
    void shoot(float, float, float, float scale = 1, bool ghost = false);
    void hit(Enemy &, float, bool reflected = false, bool shot = true);
    bool hurt();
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
