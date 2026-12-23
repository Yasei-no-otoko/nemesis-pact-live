// Controller-only player journey. Drive the host input adapter and observe the
// public game surface, without a window, a hardware controller or a real save.
#include "../flat_input.h"
#include <chrono>
#include <filesystem>
#include <initializer_list>
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>

namespace {
using pact::PadState;
namespace fs = std::filesystem;
using Key = bool PadState::*;
constexpr Key A = &PadState::a, B = &PadState::b, X = &PadState::x, Y = &PadState::y;
constexpr Key LB = &PadState::lb, Start = &PadState::start;
constexpr Key Up = &PadState::up, Down = &PadState::down, Left = &PadState::left, Right = &PadState::right;

struct Journey {
    bool japanese;
    fs::path profile =
        fs::temp_directory_path() /
        ("pact-pad-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::unique_ptr<PactGame, decltype(&pact_game_destroy)> game{nullptr, pact_game_destroy};
    pact::FlatInput pad;
    unsigned menus = 0, targets = 0;

    explicit Journey(bool ja) : japanese(ja) {
        if (!fs::create_directory(profile))
            throw std::runtime_error("Couldn't allocate a disposable gamepad profile");
    }
    ~Journey() {
        game.reset();
        std::error_code ignored;
        fs::remove_all(profile, ignored);
    }
    void boot() {
        game.reset(pact_game_create());
        pact_game_configure(game.get(), profile.u8string().c_str(), japanese ? "ja" : "en");
        pact_game_event(game.get(), "audio-lost", 0, 0);
        pact_game_set_display_size(game.get(), 1920, 1080);
        pad.setGame(game.get());
        pad.padBaseline({});
        press({Y}); // Select the pad as the host's active device without accepting a menu action.
    }
    // Each press has a neutral report before the next rising edge.
    void press(std::initializer_list<Key> keys) {
        for (Key key : keys) {
            if (key == A && !fighting())
                frames(3);
            PadState state;
            state.*key = true;
            pad.pad(state);
            pad.pad({});
        }
    }
    void frames(int count, PadState state = {}) {
        for (int i = 0; i < count; ++i) {
            pad.pad(state);
            pact_game_update(game.get(), .1f);
            pad.update();
        }
    }
    bool fighting() const { return pact_game_in_combat(game.get()); }
    std::string label(uint32_t i) const {
        char text[2048]{};
        float x, y, w, h;
        return pact_game_button(game.get(), i, &x, &y, &w, &h, text, sizeof(text)) ? text : "";
    }
    std::string labels(bool selected = false) const {
        std::string out;
        auto *g = game.get();
        for (uint32_t i = 0; i < pact_game_button_count(g); ++i) {
            if (selected && !pact_game_button_selected(g, i))
                continue;
            out += std::string(pact_game_button_focused(g, i) ? " >[" : " [") + label(i) + "]";
        }
        return out;
    }
    bool shows(const char *en, const char *ja, bool selected = false) const {
        return labels(selected).find(japanese ? ja : en) != std::string::npos;
    }
    void check(bool ok, const std::string &why) const {
        if (!ok || pact_game_wants_exit(game.get()))
            throw std::runtime_error(why + " / Visible buttons " + labels() + " / Selection " + labels(true));
    }
    // Walk each menu by direction alone and require exactly one focused control.
    // Check all enabled actions are visited, including the last row and side columns.
    void cover(std::initializer_list<Key> route) {
        auto *g = game.get();
        const auto count = pact_game_button_count(g);
        std::map<uint32_t, std::string> remaining;
        for (uint32_t i = 0; i < count; ++i)
            if (pact_game_button_id(g, i))
                remaining.emplace(i, label(i));
        ++menus;
        targets += static_cast<unsigned>(remaining.size());
        auto visit = [&] {
            unsigned focused = 0;
            for (uint32_t i = 0; i < count; ++i)
                if (pact_game_button_focused(g, i)) {
                    ++focused;
                    remaining.erase(i);
                }
            check(focused == 1 && !pact_game_button_focused(g, count), "Missing or duplicate focus");
        };
        visit();
        for (Key direction : route) {
            press({direction});
            visit();
        }
        std::string missing;
        for (const auto &button : remaining)
            missing += " [" + button.second + "]";
        check(remaining.empty(), "D-pad did not reach" + missing);
    }
    void finishFight() {
        // Keep A held across the automatic result transition. Winning or losing
        // must not automatically accept the first result action.
        PadState held;
        held.a = true;
        for (int i = 0; i < 1800 && fighting(); ++i)
            frames(1, held);
        frames(3, held);
        pad.pad({});
        check(!fighting(), "The fight did not end in time");
    }
    void settings() {
        boot();
        check(shows("First contact", "初めての交渉") && !shows("Continue expedition", "遠征を再開"),
              "Unexpected initial state");
        press({B});
        check(shows("Exit game", "ゲームを終了"), "B should ask before closing the game");
        cover({Right, Left});
        press({A});
        check(shows("First contact", "初めての交渉"), "Cannot cancel quit prompt");
        cover({Down, Down, Right, Down, Left, Up, Up, Up});
        // Exercise the player's mute preference independently of host availability.
        press({Down, Down, A});
        cover({Right, Right, Right, Right});
        press({Right, A});
        check(shows("Master  80%", "全体音量 80%"), "Cannot reach Settings from Controls");
        cover({Right, Right, Up, Left, Right, Down, Down, Down, Down, Down, Left, Up, Up, Right, Up, Left, Up});
        press({Right, Right, Up, Left, A});
        check(shows("Play sound", "試聴する"), "Cannot enter sound room");
        press({Right, Right, A, A, A, A});
        check(shows("Boss phase 1", "第1段階"), "Cannot navigate to first boss music");
        cover({Right, Right, Right, Down, Left, Left, Up, Right, Right});
        press({Down, A, A, A});
        check(shows("Parley", "再交渉"), "Boss music did not enter parley");
        press({B});
        press({Right, Right, Up, A});
        check(shows("Credits", "制作情報"), "Privacy screen");
        cover({Right, Left});
        press({Right, A});
        check(pact_game_button_count(game.get()) == 1 && shows("Back", "戻る"), "Credits screen");
        press({B, B});
        press({A});
        check(shows("Master  70%", "全体音量 70%"), "Master volume decrease");
        press({Down, A});
        check(shows("BGM  60%", "BGM 60%"), "BGM decrease");
        press({Down, A});
        check(shows("Sound effects  70%", "効果音 70%"), "SFX decrease");
        press({Down, A});
        check(shows("Sound / Off", "サウンド / オフ"), "Cannot mute from the pad");
        press({B, B});
        check(shows("First contact", "初めての交渉"), "Back from Settings and Controls");
    }
    void firstContact() {
        press({A});
        check(shows("Left-side Covenant", "左の聖域の契約", true), "Initial offer");
        cover({Right, Right, Right, Up, Down, Down, Right, Up});
        PadState tilt;
        tilt.lx = .9f;
        frames(4, tilt);
        check(shows("Return to Sender", "送り返し", true), "Held stick skipped a card");
        pad.pad({});
        press({Down, Right, A});
        check(shows("Sanctuary / None", "聖域 / なし"), "The clause editor lost the selected offer");
        cover({Down, Down, Down, Down, Right, Left, Up, Up, Up, Up});
        press({A}); // Add an unaffordable shield to the selected two-point offer.
        check(!shows("Sign & enter combat", "署名して戦闘へ"), "Invalid clauses could be signed");
        cover({Down, Down, Down, Down});
        press({A, A}); // Skip the disabled signature, go Back, then focus the original confirmation.
        check(!fighting() && shows("Return to Sender", "送り返し", true), "A signed without confirmation");
        press({A});
        check(fighting() && shows("LB   Break pact", "LB 契約を破棄") && shows("Start", "Start"),
              "Wrong combat or device");
        press({X});
        check(fighting(), "Parley became available too early");
        press({A, B});
        frames(1);
        check(shows("Parry /", "パリィ /") && shows("Dash /", "ダッシュ /") &&
                  !shows("Parry / Ready", "パリィ / 使用可能") &&
                  !shows("Dash / Ready", "ダッシュ / 使用可能"),
              "Parry and dash inputs");
        press({Start});
        cover({Down, Down, Down, Down});
        press({Down, A});
        check(shows("Settings", "設定") && !shows("End run", "出撃を終了"), "Flight controls from Pause");
        press({B, Start});
        check(fighting(), "Start must resume a paused fight");

        PadState playing;
        playing.rx = playing.ly = .8f;
        frames(18, playing);
        pad.padDisconnected();
        check(!fighting() && shows("Resume", "再開"), "Disconnect did not pause combat");
        playing.start = playing.a = true;
        pad.padBaseline(playing);
        frames(10, playing);
        check(!fighting() && shows("Resume", "再開"), "Held buttons auto-resumed after reconnection");
        pad.pad({});
        press({A});
        frames(1);
        check(fighting() && shows("LB   Break pact", "LB 契約を破棄"), "Reconnected pad failed to resume");
        frames(100);
        check(shows("X   Parley", "X 再交渉"), "Missing amendment prompt after eight seconds");
        press({X});
        check(!fighting() && shows("Keep current terms", "署名せず戦闘に戻る") &&
                  !shows("Sign change", "変更に署名"),
              "Unchanged offer enabled");
        cover({Right, Right, Right, Up, Down, Down, Right, Up});
        press({B, X, Right});
        check(shows("Center-side Covenant", "中央の聖域の契約", true) && shows("Sign change", "変更に署名"),
              "Cancel spent the amendment");
        press({A, A, X});
        check(fighting() && !shows("Parley", "再交渉"), "Signing failed or granted a second amendment");
        finishFight();
        check(shows("Try again", "再挑戦"), "First contact result skipped or missing");
        cover({Right, Right, Right, Right});
        press({Right, A});
        check(shows("Sign & enter combat", "署名して戦闘へ"), "First contact retry");
        press({Right, A, A});
        frames(173);
        check(fighting(), "Automatic negotiation opened too soon");
        frames(12, tilt); // Keep steering through the 18-second automatic interruption.
        check(!fighting() && shows("Return to Sender", "送り返し", true) &&
                  !shows("Sign change", "変更に署名"),
              "A held stick changed the terms during automatic negotiation");
        pad.pad({});
        press({A, A});
        check(fighting() && shows("X   Parley", "X 再交渉"), "Keeping terms spent the right to amend");
        press({Start, Up, A, Right, A});
        check(shows("Campaign & training", "遠征と訓練"), "End the retry and return home");
    }
    void expedition() {
        press({Down, A});
        cover({Down, Down, Down, Down, Right, Right, Right, Right, Up, Up, Up, Up});
        press({A});
        check(shows("Mode / Boss gauntlet", "モード / ボス・ガントレット"), "Mode selector");
        press({Down, A, A, Down, A, A});
        check(shows("Airframe / Bastion", "機体 / バスティオン") &&
                  shows("Difficulty / Assist", "難易度 / アシスト"),
              "Ship and difficulty");
        press({Down, Down, A}); // Launch
        press({A, A, A, A});    // Confirm the default passage and pact.
        check(fighting() && shows("Nova / Ready", "ノヴァ / 使用可能"), "Gauntlet launch and signature");
        press({Y});
        frames(1);
        check(shows("Nova / Need", "ノヴァ / あと"), "Nova did not spend energy");
        press({LB});
        cover({Right, Left});
        press({A});
        check(fighting() && shows("Break pact", "契約を破棄"), "Default confirmation broke a pact");
        press({LB, Right, A});
        frames(1);
        check(fighting() && !shows("Break pact", "契約を破棄"), "Confirmed breach failed");
        press({Start, Up, A, Right, A});
        check(shows("Campaign & training", "遠征と訓練") && !shows("Continue", "遠征を再開"),
              "Gauntlet created an expedition");

        press({Down, A, Down, Down, Down, Down, A});
        cover({Right, Right, Right, Up, Down, Down, Right, Right, Up});
        press({Right, Down, Right, A}); // Visit the shop before accepting the second route.
        check(shows("Repair 2 hull", "耐久力を2回復"), "Workshop unavailable");
        cover({Down, Down, Down, Down, Down});
        press({B});
        check(shows("The Forgotten Way", "忘れられた道", true), "Shop exit changed the route");
        press({A, A});
        check(shows("Slow Violence", "緩慢な暴力", true), "Route did not advance to a pact");
        cover({Right, Right, Right, Up, Down, Down, Right, Up});
        press({A, A, Start});
        cover({Down, Down, Down, Down, Down});
        press({Up, Up, A});
        check(shows("Continue expedition", "遠征を再開"), "Save and return to title");
        boot();
        check(shows("Continue expedition", "遠征を再開"), "Checkpoint lost after restart");
        cover({Down, Down, Down, Right, Down, Left, Up, Up, Up, Up});
        press({A, Start, Down, Down, A});
        check(shows("BGM  60%", "BGM 60%") && shows("Master  70%", "全体音量 70%") &&
                  shows("Sound effects  70%", "効果音 70%") && shows("Sound / Off", "サウンド / オフ"),
              "Settings lost on restart");
        press({B, Up, Up, A});
    }
    void trials() {
        press({Down, Down, Down, Down, Right, A});
        cover({Down, Down, Down, Down, Down, Up, Up, Up, Up, Up, Right, Right, Down, Left, Left});
        press({Down});
        check(shows("The Choir", "聖歌隊", true) && shows("Airframe / Bastion", "機体 / バスティオン") &&
                  shows("Difficulty / Assist", "難易度 / アシスト"),
              "Could not select Choir with saved loadout");
        press({Right, Left});
        check(shows("The Choir", "聖歌隊", true), "Airframe navigation changed the selected boss");
        press({A, A, Right});
        check(shows("Sacred Ground", "聖域 /", true), "Trial offer navigation");
        cover({Right, Right, Right, Up, Down, Down, Right, Up});
        press({A, A});
        check(fighting(), "Trial signature");
        finishFight();
        check(shows("Retry trial", "同じ試練に再挑戦"), "Trial result missing");
        cover({Right, Right, Right});
        press({A});
        check(shows("Sacred Ground", "聖域 /", true), "Trial retry changed the original pact");
        press({B});
        check(shows("The Choir", "聖歌隊", true), "Back lost the trial boss");
        press({B, A});
        check(fighting(), "Trial replaced or erased the active expedition");
    }
    void leave() {
        press({Start, Up, Up, A}); // Preserve the active flight before quitting via Controls.
        press({Down, Down, Down, A});
        check(shows("Exit game", "ゲームを終了"), "No gamepad exit from Controls");
        press({Left, A});
        if (!pact_game_wants_exit(game.get()))
            throw std::runtime_error("Gamepad exit failed");
        std::cout << (japanese ? "ja" : "en") << " / " << menus << " menu states / " << targets
                  << " enabled targets reached.\n";
    }
};
} // namespace

int main() try {
    for (bool ja : {false, true}) {
        Journey player(ja);
        player.settings();
        player.firstContact();
        player.expedition();
        player.trials();
        player.leave();
    }
    std::cout << "Japanese and English pad-only controls, pause, disconnect, amendments, retry, "
                 "resume and trials passed.\n";
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
