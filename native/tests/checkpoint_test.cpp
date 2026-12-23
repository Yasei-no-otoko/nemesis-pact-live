#include "checkpoint.h"

#include <chrono>
#include <fstream>
#include <iostream>
#include <limits>
#include <locale>
#include <set>
#include <stdexcept>
#include <string_view>

namespace {
using namespace pact;
namespace fs = std::filesystem;
constexpr float step = 1.f / 120;
void check(bool condition, const char *label) {
    if (!condition)
        throw std::runtime_error(label);
}
struct Slot {
    fs::path path = fs::temp_directory_path() /
                    fs::u8path(u8"NEMESIS-\u9060\u5f81-" +
                               std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Slot() { check(fs::create_directory(path), "create isolated checkpoint directory"); }
    ~Slot() {
        clearCheckpoint(path);
        std::error_code ec;
        fs::remove(path, ec);
    }
};
void sameCards(const std::vector<Card> &a, const std::vector<Card> &b) {
    check(a.size() == b.size(), "card count");
    for (std::size_t i = 0; i < a.size(); ++i)
        check(a[i].id == b[i].id && a[i].title == b[i].title && a[i].benefit == b[i].benefit &&
                  a[i].price == b[i].price,
              "card contents");
}
void compare(const Simulation &a, const Simulation &b) {
    check(a.seed == b.seed && a.currentAirframe() == b.currentAirframe() &&
              a.currentDifficulty() == b.currentDifficulty() && a.currentDirector() == b.currentDirector(),
          "flight configuration");
    check(a.phase == b.phase && a.stage == b.stage && a.wave == b.wave && a.encounters == b.encounters &&
              a.time == b.time && a.waveTime == b.waveTime,
          "progress");
    check(a.pactId == b.pactId && a.pactName == b.pactName && a.broken == b.broken &&
              a.amendments == b.amendments && a.revision == b.revision && a.ceasefire == b.ceasefire &&
              a.zone().x == b.zone().x && a.zone().r == b.zone().r && a.novaCost() == b.novaCost(),
          "contract");
    check(a.score == b.score && a.kills == b.kills && a.bossKills == b.bossKills &&
              a.breaches == b.breaches && a.parries == b.parries && a.perfectParries == b.perfectParries &&
              a.grazes == b.grazes && a.credits == b.credits && a.shielded == b.shielded &&
              a.damageTaken == b.damageTaken && a.lastDamage == b.lastDamage && a.gunDamage == b.gunDamage &&
              a.reflectedDamage == b.reflectedDamage,
          "score, damage and currency");
    const auto &p = a.p;
    const auto &q = b.p;
    check(p.x == q.x && p.y == q.y && p.vx == q.vx && p.vy == q.vy && p.angle == q.angle && p.hp == q.hp &&
              p.maxHp == q.maxHp && p.energy == q.energy && p.inv == q.inv && p.dash == q.dash &&
              p.parry == q.parry && p.dashCd == q.dashCd && p.parryCd == q.parryCd && p.fire == q.fire &&
              p.dashAngle == q.dashAngle && p.parryAge == q.parryAge,
          "pilot");
    check(a.bullets.size() == b.bullets.size() && a.enemies.size() == b.enemies.size() &&
              a.pickups.size() == b.pickups.size() && a.lasers.size() == b.lasers.size(),
          "arena counts");
    for (std::size_t i = 0; i < a.enemies.size(); ++i) {
        const auto &e = a.enemies[i];
        const auto &f = b.enemies[i];
        check(e.id == f.id && e.type == f.type && e.hp == f.hp && e.fire == f.fire && e.rot == f.rot &&
                  e.x == f.x && e.y == f.y && e.special == f.special,
              "encounter RNG and boss state");
    }
    sameCards(a.choices, b.choices);
    sameCards(a.shop, b.shop);
}
std::unique_ptr<Simulation> roundTrip(const fs::path &dir, const Simulation &original) {
    check(saveCheckpoint(dir, original), "write checkpoint");
    auto restored = loadCheckpoint(dir);
    check(restored && restored->mode == Mode::Expedition && restored->soundEvents == 0,
          "quiet restore of expedition");
    compare(original, *restored);
    return restored;
}
void shopAndRecovery(const fs::path &dir) {
    check(!loadCheckpoint(dir) && !loadCheckpoint({}), "empty slot");
    Simulation w(Mode::Expedition, "NEBULA", Difficulty::Veteran, Airframe::Bastion);
    check(w.setDirector(Director::Crossfire) && w.choose(1) && w.credits == 80, "salvage reward");
    roundTrip(dir, w);
    check(w.shop[0].id == "satellite" && w.purchase(0) && w.credits == 0, "buy orbital relic");
    roundTrip(dir, w);
    const auto primary = dir / "expedition-v1.sav", backup = dir / "expedition-v1.bak";
    std::ofstream(primary, std::ios::binary | std::ios::app) << "interrupted write";
    auto recovered = loadCheckpoint(dir);
    check(recovered && recovered->credits == 0 && recovered->shop.size() == 2,
          "recover last purchase from mirror");
    std::array<Companion, 5> escorts{};
    check(recovered->companions(escorts) == 2, "starting satellite and purchase applied once");
    compare(w, *recovered);
    roundTrip(dir, *recovered);
    recovered = loadCheckpoint(dir);
    check(recovered && recovered->companions(escorts) == 2, "loading twice cannot duplicate a relic");

    auto invalid = w;
    invalid.p.energy = std::numeric_limits<float>::quiet_NaN();
    check(!saveCheckpoint(dir, invalid), "reject invalid pilot");
    invalid = w;
    invalid.stage = int(sectors.size());
    check(!saveCheckpoint(dir, invalid), "reject invalid stage");
    invalid = w;
    invalid.shop[0].id = "unknown";
    check(!saveCheckpoint(dir, invalid), "reject unknown relic");
    check(!saveCheckpoint(dir, Simulation()) && !saveCheckpoint({}, w), "reject other modes and empty paths");
    check(w.choose(0), "start encounter");
    roundTrip(dir, w);
    w.step(step, {});
    check(!saveCheckpoint(dir, w), "reject mid-combat overwrites");
    auto start = loadCheckpoint(dir);
    check(start && start->waveTime == 0 && start->phase == Phase::Combat, "retain exact encounter start");
    for (int i = 0; i < 600; ++i) {
        if (i > 0)
            w.step(step, {});
        start->step(step, {});
    }
    compare(w, *start);
    std::ofstream(primary, std::ios::binary | std::ios::trunc) << std::string(9000, 'x');
    std::ofstream(backup, std::ios::binary | std::ios::trunc) << "NEMESIS-EXPEDITION-2\n";
    check(!loadCheckpoint(dir), "reject corrupt and incompatible files");
    check(clearCheckpoint(dir) && clearCheckpoint(dir) && fs::is_empty(dir), "clear both copies, even twice");
}
void interruptedReplacement(const fs::path &dir) {
    const auto primary = dir / "expedition-v1.sav", backup = dir / "expedition-v1.bak";
    Simulation first(Mode::Expedition, "Original run"), another(Mode::Expedition, "New run");
    roundTrip(dir, first);
    // A directory occupying the target name causes an atomic rename to fail on
    // all supported platforms, even when these tests run with elevated access.
    check(fs::remove(primary) && fs::create_directory(primary), "block primary replacement");
    check(!saveCheckpoint(dir, another), "failed replacement must be reported");
    auto fallback = loadCheckpoint(dir);
    check(fallback && fallback->seed == first.seed, "failed replacement preserves previous fallback");
    check(fs::remove(primary) && fs::remove(backup) && fs::create_directory(backup), "block mirror refresh");
    roundTrip(dir, another);
    check(!clearCheckpoint(dir) && fs::is_directory(backup), "never remove directories as save files");
    check(fs::remove(backup) && clearCheckpoint(dir) && fs::is_empty(dir), "retire only checkpoint files");
}
void settingsChange(const fs::path &dir) {
    struct Comma : std::numpunct<char> {
        char do_decimal_point() const override { return ','; }
    };
    Simulation w(Mode::Expedition, "Seed with spaces and \"quotes\"");
    check(w.choose(0) && w.choose(2), "glass pact for locale test");
    const auto old = std::locale::global(std::locale(std::locale::classic(), new Comma));
    const bool saved = saveCheckpoint(dir, w);
    std::locale::global(old);
    auto loaded = loadCheckpoint(dir);
    check(saved && loaded, "decimal comma locale must not alter checkpoint encoding");
    compare(w, *loaded);
}
void brokenAndRepaired(const fs::path &dir) {
    Simulation w(Mode::Expedition, "NEMESIS", Difficulty::Assist, Airframe::Wraith);
    check(w.setDirector(Director::Pursuit) && w.choose(1) && w.choose(1), "start breach fixture");
    auto breach = demoInput(w);
    breach.breach = true;
    w.step(step, breach);
    for (int i = 0; i < 16000 && w.phase == Phase::Combat; ++i)
        w.step(step, demoInput(w));
    check(w.phase == Phase::Upgrade && w.broken && w.amendments == 0, "broken contract enters refit");
    w.p.hp = 2;
    const int credits = w.credits;
    check(w.repair() && w.p.hp == 4 && w.credits == credits - 35, "field repair");
    auto restored = roundTrip(dir, w);
    check(restored->choose(0) && w.choose(0), "refit after repair");
    compare(w, *restored);
    auto next = roundTrip(dir, w);
    check(next->broken && !next->requestParley(), "broken contract persists");
    for (int i = 0; i < 1000; ++i) {
        const auto in = demoInput(w);
        next->step(step, in);
        w.step(step, in);
    }
    compare(w, *next);
}
void campaign(const fs::path &dir) {
    Simulation original(Mode::Expedition, "NEMESIS", Difficulty::Standard);
    int encounters = 0, decisions = 0;
    bool triedAmendment = false;
    for (int transition = 0; transition < 60 && original.phase != Phase::Won; ++transition) {
        auto restored = roundTrip(dir, original);
        if (original.phase != Phase::Combat) {
            check(advanceDemoMenu(original) && advanceDemoMenu(*restored),
                  "same legal route, shop and refit");
            compare(original, *restored);
            ++decisions;
            continue;
        }
        ++encounters;
        for (int i = 0; i < 24000 && original.phase == Phase::Combat; ++i) {
            const auto input = demoInput(original);
            original.step(step, input);
            restored->step(step, input);
            if (!triedAmendment && original.canParley()) {
                auto changed = original;
                check(changed.requestParley() && !saveCheckpoint(dir, changed),
                      "reject parley as a checkpoint");
                check(changed.choose(1) && !saveCheckpoint(dir, changed), "reject mid-fight amended terms");
                auto previous = loadCheckpoint(dir);
                check(previous && previous->revision == 1 && previous->amendments == 1 &&
                          previous->waveTime == 0 && !previous->canParley(),
                      "restart at signed boss entry");
                triedAmendment = true;
            }
            if (i % 30 == 0)
                compare(original, *restored);
        }
        check(original.phase != Phase::Combat && original.phase != Phase::Dead, "survive encounter");
        compare(original, *restored);
    }
    check(original.phase == Phase::Won && encounters == 18 && decisions == 24 && triedAmendment,
          "resume all six sectors");
    check(!saveCheckpoint(dir, original) && clearCheckpoint(dir) && !loadCheckpoint(dir) && fs::is_empty(dir),
          "retire completed expedition");
}
// Optional release exercise. Cross all difficulties, airframes and positions
// in the three-card offer; restore before and after the intervening purchases.
void extendedCampaigns(const fs::path &dir) {
    int wins = 0, menus = 0, battles = 0, shops = 0, changes = 0;
    std::set<std::string> rules, amended;
    constexpr int runs = 3 * 3 * 3;
    for (int trial = 1; trial <= runs; ++trial) {
        const auto level = Difficulty((trial - 1) / 9);
        const auto ship = Airframe((trial - 1) / 3 % 3);
        const int contract = (trial - 1) % 3;
        Simulation live(Mode::Expedition, "CHECKPOINT+" + std::to_string(trial), level, ship);
        for (int n = 0; n < 64 && live.phase != Phase::Won && live.phase != Phase::Dead; ++n) {
            auto restored = roundTrip(dir, live);
            if (live.phase != Phase::Combat) {
                ++menus;
                if (live.phase == Phase::Route)
                    check(live.setDirector(Director((trial + live.stage) % 3)), "choose enemy formation");
                bool repaired = live.p.hp <= live.p.maxHp - 2 && live.repair();
                if ((!live.shop.empty() && live.purchase(int(live.shop.size()) - 1)) || repaired)
                    ++shops;
                restored = roundTrip(dir, live);
                int choice = (trial + live.stage) % 3;
                if (live.phase == Phase::Upgrade)
                    choice = demoChoice(live);
                if (live.phase == Phase::Pact) {
                    choice = contract;
                    rules.insert(live.choices[choice].id);
                }
                check(live.choose(choice) && restored->choose(choice), "select after recovery");
                compare(live, *restored);
                continue;
            }
            ++battles;
            for (int tick = 0; tick < 24000 && live.phase == Phase::Combat; ++tick) {
                auto input = demoInput(live);
                if (trial % 7 == 0 && tick == 44 && live.wave == 0)
                    input.breach = true;
                live.step(step, input);
                restored->step(step, input);
                if (live.canParley() && live.p.energy >= 50) {
                    check(live.requestParley() && restored->requestParley(), "unlock renegotiation");
                    const int option = live.choices.size() == 3 && trial % 2 ? 2 : 1;
                    check(live.choose(option) && restored->choose(option), "sign amendment");
                    ++changes;
                    amended.insert(live.pactId);
                }
                if (tick % 30 == 0)
                    compare(live, *restored);
            }
            compare(live, *restored);
            check(live.phase != Phase::Combat, "progress through encounter");
        }
        check(live.phase == Phase::Won || live.phase == Phase::Dead, "complete trial");
        if (live.phase == Phase::Won)
            ++wins;
        check(clearCheckpoint(dir), "clean trial slot");
    }
    std::cout << "runs=" << runs << " wins=" << wins << " menuStates=" << menus << " battles=" << battles
              << " shopStops=" << shops << " amendments=" << changes << " contracts=" << rules.size()
              << " amendedContracts=" << amended.size() << '\n';
    check(rules.size() == 7 && amended.size() == 7, "cover all seven contract families");
}
} // namespace

int main(int argc, char **argv) {
    try {
        const Slot slot;
        if (argc == 2 && std::string_view(argv[1]) == "--matrix") {
            extendedCampaigns(slot.path);
            return 0;
        }
        check(argc == 1, "expected no arguments or --matrix");
        shopAndRecovery(slot.path);
        interruptedReplacement(slot.path);
        settingsChange(slot.path);
        brokenAndRepaired(slot.path);
        campaign(slot.path);
        std::cout << "Checkpoint recovery, shop and 18 deterministic encounter restarts passed.\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
