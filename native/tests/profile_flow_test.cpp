// Exercise the production C boundary, using the same hit boxes as UIKit and Android.
// All on-disk work is in an exclusive, disposable directory.
#include "../game/checkpoint.h"
#include "../game/pact_game.h"
#include "../game/pilot_profile.h"
#include <algorithm>
#include <cmath>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>
namespace {
namespace fs = std::filesystem;
using namespace pact;
void check(bool ok, const std::string &why) {
    if (!ok)
        throw std::runtime_error(why);
}
struct Fixture {
    fs::path directory;
    std::unique_ptr<PactGame, decltype(&pact_game_destroy)> game{nullptr, pact_game_destroy};
    struct Target {
        uint32_t index, id;
        float u, v;
        std::string name;
    };
    Fixture() {
        directory = fs::temp_directory_path() /
                    fs::u8path("NEMESIS 航行試験 " +
                               std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        check(fs::create_directory(directory), "could not allocate a fresh save folder");
        std::ofstream(directory / "pilot-v1.txt") << "0 1 0 1 8765 1\n"; // Legacy pre-XR pilot.
    }
    ~Fixture() {
        game.reset();
        std::error_code ec;
        fs::remove_all(directory, ec);
    }
    void reopen(const fs::path &folder, const char *language) {
        game.reset(pact_game_create());
        pact_game_configure(game.get(), folder.u8string().c_str(), language);
        pact_game_set_display_size(game.get(), 2340, 1080);
        event("audio-lost");
        event("touch");
    }
    void reopen() { reopen(directory, "ja"); }
    bool fighting() const { return pact_game_in_combat(game.get()); }
    void event(const char *name, float x = 0, float y = 0) { pact_game_event(game.get(), name, x, y); }
    std::vector<Target> read() const {
        auto *g = game.get();
        std::set<uint32_t> ids;
        std::vector<Target> rows;
        const float width = float(pact_game_width(g)), height = float(pact_game_height(g));
        const auto count = pact_game_button_count(g);
        check(pact_game_button_id(g, count) == 0, "out of bounds button id");
        check(!pact_game_button_selected(g, count), "out of bounds selection");
        for (uint32_t i = 0; i < count; i++) {
            const uint32_t id = pact_game_button_id(g, i);
            char label[2048]{};
            float x, y, w, h;
            bool available = pact_game_button(g, i, &x, &y, &w, &h, label, sizeof(label));
            check(available == (id != 0), "inconsistent stale/disabled control");
            if (!available)
                continue;
            check(w > 0 && h > 0 && x >= 0 && y >= 0 && x + w <= width && y + h <= height,
                  "out of bounds target");
            check(ids.insert(id).second, "repeated button id on the same screen");
            const float u = (x + w * .5f) / width, v = (y + h * .5f) / height;
            check(pact_game_is_button(g, u, v), std::string("missing center / ") + label);
            rows.push_back({i, id, u, v, label});
        }
        return rows;
    }
    bool has(const std::string &key) const {
        for (const auto &b : read())
            if (b.name.find(key) != std::string::npos)
                return true;
        return false;
    }
    Target find(const std::string &key) const {
        std::string actual;
        for (const auto &b : read()) {
            if (b.name.find(key) != std::string::npos)
                return b;
            actual += " [" + b.name + "]";
        }
        throw std::runtime_error("missing " + key + " in" + actual);
    }
    void tap(const std::string &key) {
        if (!fighting())
            for (int i = 0; i < 3; ++i)
                pact_game_update(game.get(), .1f);
        auto b = find(key);
        event("click", b.u, b.v);
    }
    std::unique_ptr<Simulation> resume(Phase phase) const {
        auto w = loadCheckpoint(directory);
        check(w && w->phase == phase, "checkpoint missing or wrong phase");
        return w;
    }
    void recovery() {
        const auto slot = directory / "slot", offline = directory / "offline";
        const auto primary = slot / "expedition-v1.sav", mirror = slot / "expedition-v1.bak";
        const auto snapshot = [&] {
            std::vector<std::string> bytes;
            for (auto name : {"pilot-v1.txt", "pilot-v1.bak", "expedition-v1.sav", "expedition-v1.bak"}) {
                std::ifstream in(slot / name, std::ios::binary);
                check(bool(in), std::string("missing save file: ") + name);
                bytes.emplace_back(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            }
            return bytes;
        };
        PilotProfile pilot;
        pilot.best = pilot.records[4] = 9182;
        pilot.seals[3] = 3;
        Simulation original(Mode::Expedition, "RETURNING PILOT");
        check(original.choose(0) && original.choose(0) && original.phase == Phase::Combat &&
                  savePilotProfile(offline, pilot) == PilotWrite::Saved && saveCheckpoint(offline, original),
              "could not prepare recovery fixture");

        // An inaccessible directory at startup must not grant permission to
        // save defaults or delete an unseen battle if access later returns.
        std::ofstream(slot) << "offline";
        reopen(slot, "en");
        fs::remove(slot);
        fs::rename(offline, slot);
        const auto good = snapshot();
        event("suspend");
        event("foreground");
        check(snapshot() == good, "suspending wrote defaults over an unreadable pilot");
        tap("Settings");
        tap("Master  80%  /  Increase");
        event("back");
        tap("Campaign & training");
        tap("Launch");
        event("pause");
        tap("End run");
        tap("End run");
        game.reset();
        check(snapshot() == good, "offline play changed previously inaccessible saves");

        // Block the primary commit while the original battle remains loaded.
        // Continuing after access returns must restore the saved exit action.
        reopen(slot, "en");
        check(has("Continue expedition"), "existing battle missing after restart");
        fs::rename(primary, offline);
        fs::create_directory(primary);
        tap("Campaign & training");
        tap("Launch");
        tap("Start a new expedition");
        check(has("Start a new expedition") && fs::is_directory(primary), "replacement failure lost slot");
        fs::remove(primary);
        fs::rename(offline, primary);
        event("back");
        event("back");
        tap("Continue expedition");
        check(fighting(), "failed replacement lost the existing battle");
        event("pause");
        tap("Return to title with save");
        game.reset();
        check(snapshot() == good, "failed replacement changed existing save data");

        // Two unreadable copies require explicit replacement. The safe default
        // preserves both, and the next launch rechecks a repaired mirror.
        std::ofstream(primary) << "truncated";
        std::ofstream(mirror) << "invalid";
        const auto damaged = snapshot();
        reopen(slot, "en");
        check(!has("Continue expedition"), "offered a damaged save");
        tap("Campaign & training");
        tap("Launch");
        check(has("Start a new expedition"), "unreadable slot replaced silently");
        event("accept");
        check(has("Launch") && snapshot() == damaged, "default action replaced an unreadable slot");
        std::ofstream(mirror, std::ios::binary) << good[3];
        tap("Launch");
        event("back");
        event("back");
        check(has("Continue expedition"), "launch did not rediscover a repaired mirror");
        game.reset();
        std::ofstream(mirror) << "invalid";
        reopen(slot, "en");
        tap("Campaign & training");
        tap("Launch");
        tap("Start a new expedition");
        auto replacement = loadCheckpoint(slot);
        check(replacement && replacement->seed != original.seed && replacement->phase == Phase::Route,
              "confirmed replacement could not recover the slot");
        event("pause");
        tap("Return to title with save");
        check(has("Continue expedition"), "replaced slot still treated as unreadable");
    }
    void verifyOptions() {
        reopen();
        check(pact_game_width(game.get()) == 1732 && has("First contact") && !has("Continue"),
              "legacy profile / language");
        check(!pact_game_audio_requested(game.get()), "muted legacy pilot requested device focus");
        event("audio-ready");
        event("audio-lost");
        tap("Settings");
        tap("Master  80%  /  Increase");
        check(pact_game_audio_requested(game.get()), "host interruption changed pilot preference");
        tap("BGM  70%  /  Decrease");
        tap("Sound effects  80%  /  Decrease");
        tap("Text size");
        tap("Effects /");
        tap("Combat tips");
        tap("Sound / On");
        check(!pact_game_audio_requested(game.get()), "muted player still requesting device focus");
        tap("Privacy & credits");
        check(!has("browser"), "unconfigured external link");
        pact_game_set_privacy_link_enabled(game.get(), true);
        tap("Open privacy");
        check(pact_game_take_privacy_link_request(game.get()) &&
                  !pact_game_take_privacy_link_request(game.get()),
              "privacy action must be one-shot");
        tap("Credits");
        event("back");
        event("back");
        event("back");
        check(has("First contact"), "return to title");
        reopen();
        tap("Settings");
        check(has("Master  90%") && has("BGM  60%") && has("Sound effects  70%") && has("Sound / Off") &&
                  has("Text size / Large") && has("Effects / Reduced") && has("Combat tips / Off"),
              "options missing after process restart");
        int ja, ship, difficulty, automatic, best, silent;
        auto in = std::ifstream(directory / "pilot-v1.txt");
        check(bool(in >> ja >> ship >> difficulty >> automatic >> best >> silent) && !ja && ship == 1 &&
                  difficulty == 0 && automatic == 1 && best == 8765 && silent,
              "migration lost legacy flight settings/score");
        event("back");
    }
    void trial(const std::string &seed) {
        tap("Pact trials");
        check(pact_game_button_selected(game.get(), 0), "first trial should be selected on arrival");
        tap("The Choir");
        check(!pact_game_button_selected(game.get(), 0) &&
                  pact_game_button_selected(game.get(), find("The Choir").index),
              "wrong selected boss");
        tap("Choose a pact");
        tap("Sacred Ground /");
        check(!pact_game_button_selected(game.get(), 0) &&
                  pact_game_button_selected(game.get(), find("Sacred Ground /").index) &&
                  !pact_game_button_selected(game.get(), find("Sign & enter combat").index),
              "wrong selected pact");
        tap("Sign & enter combat");
        // Supply real input events from an independent copy of this fixed drill.
        // Keep the actual UI, result transition and settings file under test.
        Simulation reference(Mode::Expedition, "PACT-TRIAL-2", Difficulty::Assist, Airframe::Wraith);
        check(reference.prepareTrial(1) && reference.choose(1), "could not construct parallel trial");
        check(!saveCheckpoint(directory, reference), "saving a trial was allowed");
        bool amended = false;
        for (int i = 0; i < 21600 && reference.phase == Phase::Combat; ++i) {
            check(fighting(), "trial ended ahead of reference");
            if (!amended && reference.canParley()) {
                event("parley");
                check(!fighting() && !has("Sign change"), "unchanged trial could be signed");
                event("right");
                event("accept");
                event("accept");
                check(!fighting() && has("Sign change"), "queued accept signed an unseen amendment");
                for (int frame = 0; frame < 3; ++frame)
                    pact_game_update(game.get(), .1f);
                event("accept");
                check(fighting() && reference.requestParley() && reference.choose(1), "trial amendment");
                amended = true;
            }
            auto input = demoInput(reference);
            event("move", input.mx, input.my);
            if (input.parry)
                event("parry");
            if (input.nova)
                event("nova");
            if (input.dash)
                event("dash");
            reference.step(1.f / 120, input);
            pact_game_update(game.get(), 1.f / 120);
        }
        check(reference.phase == Phase::Won && amended && !fighting() && has("Retry trial"),
              "trial outcome mismatch");
        reopen();
        tap("Pact trials");
        check(find("The Choir").name.find("1 / 3") != std::string::npos, "earned seal lost after restart");
        tap("The Choir");
        tap("Choose a pact");
        check(find("Sacred Ground /").name.find("Assist seal") != std::string::npos,
              "seal awarded to wrong slot");
        check(resume(Phase::Combat)->seed == seed, "trial modified a campaign");
        event("back");
        event("back");
    }
    void manual() {
        tap("Campaign & training");
        tap("Launch");
        auto route = resume(Phase::Route);
        check(route->currentAirframe() == Airframe::Wraith &&
                  route->currentDifficulty() == Difficulty::Assist,
              "wrong saved pilot after launch");
        tap("Formation");
        check(resume(Phase::Route)->currentDirector() == Director::Pursuit, "formation not saved");
        tap("The Forgotten Way");
        tap("Enter this route");
        check(resume(Phase::Pact)->credits == 80, "route reward missing");
        auto sign = find("Sign & enter combat");
        event("click", sign.u, sign.v);
        check(!fighting(), "route tap also signed the default pact");
        pact_game_update(game.get(), .16f);
        pact_game_update(game.get(), .10f);
        event("click", sign.u, sign.v);
        event("accept");
        check(!fighting() && resume(Phase::Pact)->credits == 80,
              "second click or queued confirm committed an unread pact");
        tap("Sign & enter combat");
        check(fighting(), "sign did not launch");
        auto combat = resume(Phase::Combat);
        const auto seed = combat->seed;
        check(combat->waveTime == 0 && combat->credits == 80, "wrong checkpoint after signing");
        auto parry = find("Parry /");
        check(parry.u > .84f, "wide phone action not in thumb panel");
        tap("Parry /");
        pact_game_update(game.get(), .05f);
        check(find("Parry /").id == parry.id && !has("Parry / Ready"), "cooldown or stable accessibility id");
        event("suspend");
        event("foreground");
        check(!fighting() && has("Resume"), "suspend did not preserve pause");
        tap("Settings");
        event("back");
        tap("Resume");
        check(fighting(), "resume failed");
        event("pause");
        tap("Return to title with save");
        check(!fighting() && has("Continue expedition"), "saved return");
        reopen();
        tap("Continue expedition");
        check(fighting(), "reopen into saved battle");
        for (int i = 0; i < 24; ++i)
            pact_game_update(game.get(), .1f);
        // Simulate terminating the process without going through a menu.
        reopen();
        auto restored = resume(Phase::Combat);
        check(restored->seed == seed && restored->credits == 80 && restored->p.hp == combat->p.hp &&
                  restored->waveTime == 0 && restored->pactId == combat->pactId,
              "battle rollback or duplicate credit");
        tap("Campaign & training");
        tap("Launch");
        check(has("Start a new expedition"), "no replacement confirmation");
        const auto replace = find("Start a new expedition");
        event("click", replace.u, replace.v);
        check(has("Start a new expedition") && resume(Phase::Combat)->seed == seed,
              "unseen replacement accepted a queued click");
        event("left");
        event("accept");
        check(has("Launch") && resume(Phase::Combat)->seed == seed, "default confirmation overwrote a save");
        tap("Demo expedition");
        tap("Take control");
        check(!has("Return to title with save"), "demo writes enabled");
        tap("End run");
        tap("End run");
        tap("Campaign & training");
        tap("Training");
        event("pause");
        tap("End run");
        tap("End run");
        tap("First contact");
        tap("Sign & enter combat");
        event("pause");
        tap("End run");
        tap("End run");
        check(resume(Phase::Combat)->seed == seed, "non-manual activity damaged an expedition");
        trial(seed);
        tap("Campaign & training");
        tap("Launch");
        tap("Start a new expedition");
        check(resume(Phase::Route)->seed != seed, "replacement did not create new expedition");
        event("pause");
        tap("End run");
        auto confirm = find("End run");
        event("click", confirm.u, confirm.v);
        event("accept");
        check(has("End run") && !has("Resume") && loadCheckpoint(directory),
              "a second tap or accept erased the unconfirmed checkpoint");
        event("back");
        check(has("Resume") && loadCheckpoint(directory), "abandon cancelling deleted save");
        tap("End run");
        tap("End run");
        reopen();
        check(!has("Continue") && !loadCheckpoint(directory), "confirmed abandon left an active slot");
    }
};
void range() {
    for (auto mode : {Mode::Training, Mode::Classic, Mode::Expedition, Mode::Gauntlet}) {
        for (auto ship : {Airframe::Vanguard, Airframe::Wraith, Airframe::Bastion}) {
            Simulation flight(mode, "HANGAR", Difficulty::Standard, ship);
            if (flight.phase == Phase::Route)
                check(flight.choose(1), "route for ship test");
            if (flight.phase == Phase::Pact)
                check(flight.choose(0), "pact for ship test");
            Input dash;
            dash.dash = true;
            flight.step(1.f / 120, dash);
            const float hp = ship == Airframe::Wraith ? 5.f : ship == Airframe::Bastion ? 9.f : 7.f;
            const float scale = ship == Airframe::Wraith ? .75f : ship == Airframe::Bastion ? 1.2f : 1.f;
            check(flight.p.maxHp == hp && std::abs(flight.p.dashCd - .95f * scale) < .001f,
                  "hangar loadout and in-flight hull or cooldown disagree");
        }
    }
    // Dashing straight at the turret runs along the beam, so there is a
    // vulnerable overlap after the dash ends. It must not pass the drill.
    Simulation straight(Mode::Training, "FALSE DODGE");
    bool attempted = false;
    for (int i = 0; i < 120 * 14; ++i) {
        Input move;
        move.shoot = false;
        if (!attempted && !straight.lasers.empty() && straight.lasers.front().time < .11f)
            attempted = move.dash = true;
        straight.step(1.f / 120, move);
        check(straight.trainingDodges == 0, "running along a laser counted as a successful dodge");
    }
    check(attempted, "negative dodge scenario never fired");
    Simulation drill(Mode::Training, "LASER DRILL");
    Input in;
    in.shoot = false;
    bool red = false, gold = false, beam = false, alarm = false;
    for (int i = 0; i < 120 * 40; i++) {
        in.dash = false;
        in.mx = 0;
        in.parry = false;
        for (const auto &b : drill.bullets) {
            if (!b.hostile)
                continue;
            if (b.shape == 0)
                red = true;
            if (b.shape == 1)
                gold = true;
            if (std::hypot(b.x - drill.p.x, b.y - drill.p.y) < 68 && drill.p.parryCd <= 0)
                in.parry = true;
        }
        if (!drill.lasers.empty()) {
            auto &laser = drill.lasers.front();
            if (!laser.active && laser.time < .09f && !laser.drillCrossed) {
                in.dash = true;
                in.mx = drill.p.x < 640 ? 1.f : -1.f;
            }
        }
        drill.step(1.f / 120, in);
        if (drill.soundEvents & unsigned(Effect::Warning))
            alarm = true;
        if (drill.soundEvents & unsigned(Effect::Laser))
            beam = true;
        check(drill.p.hp == drill.p.maxHp && drill.phase == Phase::Combat,
              "drill took damage or exited unexpectedly");
    }
    check(red && gold && alarm && beam && drill.drillComplete() && drill.trainingDodges <= 6,
          "drill did not teach both shot types, real laser dodges and parries");
}
} // namespace
int main() try {
    range();
    Fixture f;
    f.verifyOptions();
    f.manual();
    f.recovery();
    std::cout << "Public game C API profile, recovery, pause, nonmanual isolation and confirmation checks "
                 "passed.\n";
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
