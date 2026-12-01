#include "../game/pact_game.h"
#include "../game/art.h"
#include "../game/pact_locale.h"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

namespace {
using Game = std::unique_ptr<PactGame, decltype(&pact_game_destroy)>;
Game create() { return Game(pact_game_create(), pact_game_destroy); }
void check(bool b, const char *msg) {
    if (!b)
        throw std::runtime_error(msg);
}
bool worldGeometry(PactGame *g) {
    uint32_t n;
    const auto *vertices = pact_game_vertices(g, &n);
    check(n > 0 && n % 3 == 0, "Game must produce triangles");
    return std::any_of(vertices, vertices + n, [](const auto &v) { return v.z > 8; });
}
void tap(PactGame *game, float x, float y) { pact_game_event(game, "click", x / 1280, y / 800); }
} // namespace
int main() {
    auto folder =
        std::filesystem::temp_directory_path() /
        ("pact-menu-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    auto filename = folder / "pilot-v1.txt";
    auto game = create();
    const auto path = folder.u8string();
    pact_game_configure(game.get(), path.c_str(), "ja");
    check(worldGeometry(game.get()), "Title must contain raised models");
    tap(game.get(), 440, 674);
    int language = -1;
    check(bool(std::ifstream(filename) >> language) && language == 0,
          "Japanese default switches to English and is saved");
    game = create();
    pact_game_configure(game.get(), path.c_str(), "ja");
    tap(game.get(), 440, 674);
    check(bool(std::ifstream(filename) >> language) && language == 1, "Manual preference survives restart");
    tap(game.get(), 140, 510);
    check(!worldGeometry(game.get()), "First Contact must open review first");
    tap(game.get(), 689, 420);
    check(!worldGeometry(game.get()), "Selecting terms must not sign them");
    tap(game.get(), 525, 620);
    check(!worldGeometry(game.get()), "Editing clauses must keep combat stopped");
    tap(game.get(), 164, 706);
    check(worldGeometry(game.get()), "Explicit signature launches the boss fight");
    pact_game_event(game.get(), "suspend", 0, 0);
    check(!worldGeometry(game.get()), "Backgrounding must pause the run");
    pact_game_event(game.get(), "accept", 0, 0);
    check(worldGeometry(game.get()), "Resume restores the combat view");
    pact_game_event(game.get(), "pact", 0, 0);
    check(!worldGeometry(game.get()), "Breach needs confirmation");
    pact_game_event(game.get(), "back", 0, 0);
    check(worldGeometry(game.get()), "Cancel breach returns to the fight");
    check(localJapanese("Full campaign") != "Full campaign", "Japanese campaign label");
    art::Draw text;
    text.japanese = true;
    text.wrap(0, 24, 142, 24, "Choose a route into the next encounter.", art::ivory);
    check(!text.vertices.empty() &&
              std::all_of(text.vertices.begin(), text.vertices.end(), [](auto v) { return v.x < 147; }),
          "Japanese text wraps at character boundaries");
    std::filesystem::remove(filename);
    std::filesystem::remove(folder);
    std::cout << "Profile, language, contract, pause, geometry and text checks passed.\n";
}
