#include "checkpoint.h"
#include "save_file.h"

#include <algorithm>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>

namespace pact {
namespace {
namespace fs = std::filesystem;
constexpr char primary[] = "expedition-v1.sav", backup[] = "expedition-v1.bak";
constexpr char signature[] = "NEMESIS-EXPEDITION-1";
constexpr std::size_t maxBytes = 8192;

using save_file::checksum;
bool between(float n, float lo, float hi) { return n >= lo && n <= hi; }
bool counter(int value) { return value >= 0 && value <= 1000000000; }
bool validPilot(const Pilot &p) {
    return between(p.x, pilotMinX, pilotMaxX) && between(p.y, pilotMinY, pilotMaxY) &&
           between(p.vx, -1100, 1100) && between(p.vy, -1100, 1100) && between(p.angle, -4, 4) &&
           between(p.maxHp, 1, 20) && between(p.hp, 1, p.maxHp) && between(p.energy, 0, 100) &&
           between(p.inv, 0, 3) && between(p.dash, 0, 1) && between(p.parry, 0, 1) &&
           between(p.dashCd, 0, 2) && between(p.parryCd, 0, 2) && between(p.fire, 0, 1) &&
           between(p.dashAngle, -4, 4) && between(p.parryAge, 0, 1e7f);
}
} // namespace

struct CheckpointCodec {
    // Text with fixed locale, full float precision and stable catalog IDs.
    // Store transactions as a single snapshot, never as actions to replay.
    static std::string encode(const Simulation &s) {
        if (s.mode != Mode::Expedition || (s.phase != Phase::Route && s.phase != Phase::Pact &&
                                           s.phase != Phase::Upgrade && s.phase != Phase::Combat))
            return {};
        if (s.phase == Phase::Combat &&
            (s.waveTime != 0 || s.planIndex != 0 || !s.lasers.empty() || !s.bullets.empty() ||
             !s.pickups.empty() || !s.history.empty() ||
             (s.wave == 2 ? s.enemies.size() != 1 || s.enemies[0].type != Type::Boss : !s.enemies.empty())))
            return {};

        std::ostringstream out;
        out.imbue(std::locale::classic());
        out << std::setprecision(std::numeric_limits<float>::max_digits10);
        out << std::quoted(s.seed) << ' ' << int(s.difficulty) << ' ' << int(s.airframe) << ' '
            << int(s.director) << ' ' << s.stage << ' ' << s.wave << ' ' << int(s.phase) << ' '
            << std::quoted(s.route) << ' ' << std::quoted(s.pactId) << ' ' << s.broken << '\n';
        out << s.score << ' ' << s.kills << ' ' << s.bossKills << ' ' << s.breaches << ' ' << s.parries << ' '
            << s.perfectParries << ' ' << s.grazes << ' ' << s.credits << ' ' << s.shielded << ' '
            << s.encounters << ' ' << s.damageTaken << ' ' << std::quoted(s.lastDamage) << '\n';
        out << s.time << ' ' << s.waveTime << ' ' << s.reflectedDamage << ' ' << s.gunDamage << ' ' << s.combo
            << ' ' << s.comboTime << ' ' << s.orbitTime << ' ' << s.randomState << ' ' << s.nextId << ' '
            << s.revived << ' ' << s.ceasefire << '\n';
        const auto &p = s.p;
        out << p.x << ' ' << p.y << ' ' << p.vx << ' ' << p.vy << ' ' << p.angle << ' ' << p.hp << ' '
            << p.maxHp << ' ' << p.energy << ' ' << p.inv << ' ' << p.dash << ' ' << p.parry << ' '
            << p.dashCd << ' ' << p.parryCd << ' ' << p.fire << ' ' << p.dashAngle << ' ' << p.parryAge
            << '\n';
        for (int value : s.upgrades)
            out << value << ' ';
        out << '\n' << s.relics.size();
        for (const auto &id : s.relics)
            out << ' ' << id;
        out << '\n' << s.shop.size();
        for (const auto &card : s.shop)
            out << ' ' << card.id;
        if (s.phase == Phase::Upgrade) {
            out << '\n' << s.choices.size();
            for (const auto &card : s.choices)
                out << ' ' << card.id;
        }
        if (s.phase == Phase::Combat && s.wave == 2) {
            const auto &boss = s.enemies[0];
            out << '\n' << boss.fire << ' ' << boss.rot;
        }
        out << '\n';
        const auto body = out.str();
        return std::string(signature) + ' ' + std::to_string(checksum(body)) + '\n' + body;
    }

    static bool readCards(std::istream &in, Simulation &s, bool relic) {
        int count;
        if (!(in >> count) || count < (relic ? 0 : 1) || count > 3)
            return false;
        auto &cards = relic ? s.shop : s.choices;
        cards.clear();
        for (int i = 0; i < count; ++i) {
            std::string id;
            if (!(in >> id) || (relic && (s.has(id.c_str()) || !s.relicFits(id))) ||
                std::any_of(cards.begin(), cards.end(), [&](const Card &c) { return c.id == id; }))
                return false;
            auto *card = Simulation::checkpointCard(id, relic);
            if (!card)
                return false;
            cards.push_back(*card);
            if (!relic && !s.canChoose(i))
                return false;
        }
        return true;
    }

    static std::unique_ptr<Simulation> decode(const std::string &bytes) {
        const auto newline = bytes.find('\n');
        if (bytes.size() > maxBytes || newline == std::string::npos)
            return {};
        const auto body = bytes.substr(newline + 1);
        if (bytes.substr(0, newline) != std::string(signature) + ' ' + std::to_string(checksum(body)))
            return {};
        std::istringstream in(body);
        in.imbue(std::locale::classic());
        std::string seed, route, pact;
        int level, frame, director, stage, wave, phase;
        bool broken;
        if (!(in >> std::quoted(seed) >> level >> frame >> director >> stage >> wave >> phase >>
              std::quoted(route) >> std::quoted(pact) >> broken) ||
            seed.empty() || seed.size() > 128 || level < 0 || level > int(Difficulty::Veteran) || frame < 0 ||
            frame > int(Airframe::Bastion) || director < 0 || director > int(Director::Crossfire) ||
            stage < 0 || stage >= int(sectors.size()) || wave < 0 || wave > 2 ||
            (phase != int(Phase::Route) && phase != int(Phase::Pact) && phase != int(Phase::Upgrade) &&
             phase != int(Phase::Combat)))
            return {};
        const bool active = phase == int(Phase::Combat) || phase == int(Phase::Upgrade);
        if ((!active && (wave != 0 || broken || !pact.empty())) ||
            (phase == int(Phase::Upgrade) && wave == 2) ||
            (route != "elite" && route != "salvage" && route != "refuge" &&
             !(route.empty() && phase == int(Phase::Route))))
            return {};

        auto run = std::make_unique<Simulation>(Mode::Expedition, seed, Difficulty(level), Airframe(frame));
        auto &s = *run;
        s.stage = stage;
        s.wave = wave;
        s.director = Director(director);
        s.route = route;
        if (active && !s.applyPact(pact, broken))
            return {};
        if (phase == int(Phase::Combat))
            s.startWave(); // Regenerate the encounter plan. Restore consumed RNG and counters below.
        else if (phase == int(Phase::Pact))
            s.offerPacts();
        else if (phase == int(Phase::Upgrade))
            s.phase = Phase::Upgrade;

        if (!(in >> s.score >> s.kills >> s.bossKills >> s.breaches >> s.parries >> s.perfectParries >>
              s.grazes >> s.credits >> s.shielded >> s.encounters >> s.damageTaken >>
              std::quoted(s.lastDamage)))
            return {};
        if (!counter(s.score) || !counter(s.kills) || s.bossKills != stage || s.breaches < 0 ||
            s.breaches > stage + int(active) || !counter(s.parries) || !counter(s.perfectParries) ||
            s.perfectParries > s.parries || !counter(s.grazes) || !counter(s.credits) ||
            !counter(s.shielded) || s.encounters != stage * 3 + wave + int(active) ||
            !counter(s.damageTaken) ||
            (!s.lastDamage.empty() && s.lastDamage != "Bullet" && s.lastDamage != "Laser" &&
             s.lastDamage != "Collision"))
            return {};
        if (!(in >> s.time >> s.waveTime >> s.reflectedDamage >> s.gunDamage >> s.combo >> s.comboTime >>
              s.orbitTime >> s.randomState >> s.nextId >> s.revived >> s.ceasefire) ||
            !between(s.time, 0, 1e7f) || !between(s.waveTime, 0, s.time) ||
            (s.phase == Phase::Combat && s.waveTime != 0) || !between(s.reflectedDamage, 0, 1e9f) ||
            !between(s.gunDamage, 0, 1e9f) || s.combo < 0 || s.combo > 50 ||
            !between(s.comboTime, -1e7f, 4) || !between(s.orbitTime, -1e7f, 1) || s.nextId < 1 ||
            !counter(s.nextId))
            return {};
        auto &p = s.p;
        const float initialHp = p.maxHp;
        if (!(in >> p.x >> p.y >> p.vx >> p.vy >> p.angle >> p.hp >> p.maxHp >> p.energy >> p.inv >> p.dash >>
              p.parry >> p.dashCd >> p.parryCd >> p.fire >> p.dashAngle >> p.parryAge) ||
            !validPilot(p))
            return {};
        for (int i = 0; i < Simulation::UpgradeCount; ++i) {
            int &value = s.upgrades[i];
            if (!(in >> value) || value < 0 || value > Simulation::upgradeLimit(i))
                return {};
        }
        if (p.maxHp != initialHp + float(s.upgrades[Simulation::Hull] * 2))
            return {};
        int count;
        if (!(in >> count) || count < 0 || count > 8)
            return {};
        for (int i = 0; i < count; ++i) {
            std::string id;
            if (!(in >> id) || s.has(id.c_str()) || !Simulation::checkpointCard(id, true))
                return {};
            s.relics.push_back(id);
        }
        if ((s.revived && !s.has("second")) || !readCards(in, s, true) ||
            (s.phase == Phase::Upgrade && !readCards(in, s, false)))
            return {};
        if (s.phase == Phase::Combat && s.wave == 2) {
            auto &boss = s.enemies.front();
            if (!(in >> boss.fire >> boss.rot) || !between(boss.fire, 1, 3) || !between(boss.rot, 0, 7) ||
                s.nextId < 2)
                return {};
            boss.id = s.nextId - 1;
        }
        in >> std::ws;
        if (!in.eof())
            return {};
        s.soundEvents = 0; // Never replay the last purchase or signature.
        return run;
    }
};

bool saveCheckpoint(const fs::path &directory, const Simulation &run) {
    if (directory.empty() || run.isTrial())
        return false;
    auto bytes = CheckpointCodec::encode(run);
    if (bytes.empty() || !CheckpointCodec::decode(bytes))
        return false;
    std::error_code ec;
    fs::create_directories(directory, ec);
    if (ec || !save_file::replace(directory / primary, bytes))
        return false;
    // The primary rename is the commit point. A failed mirror refresh leaves
    // its previous complete copy intact and must not roll the UI back to a
    // different expedition than the one on disk.
    save_file::replace(directory / backup, bytes);
    return true;
}

std::unique_ptr<Simulation> loadCheckpoint(const fs::path &directory, bool *unreadable) {
    if (unreadable)
        *unreadable = false;
    if (directory.empty())
        return {};
    bool found = false;
    for (auto file : {primary, backup}) {
        std::string bytes;
        const auto state = save_file::read<maxBytes>(directory / file, bytes);
        found |= state != save_file::State::Missing;
        if (state != save_file::State::Regular)
            continue;
        if (auto run = CheckpointCodec::decode(bytes))
            return run;
    }
    if (unreadable)
        *unreadable = found;
    return {};
}

bool clearCheckpoint(const fs::path &directory) {
    if (directory.empty())
        return false;
    // Remove the fallback first so an interrupted deletion can't revive an older snapshot.
    bool unobstructed = true;
    for (auto file : {backup, primary}) {
        const auto path = directory / file;
        if (save_file::removeRegular(path))
            continue;
        // A directory at the mirror path must not leave a defeated run
        // playable after restart. Preserve the obstruction and report it.
        if (save_file::inspect(path) != save_file::State::Blocked)
            return false;
        unobstructed = false;
    }
    return unobstructed;
}
} // namespace pact
