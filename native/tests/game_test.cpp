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
    if (!b) {
        std::cerr << msg << std::endl;
        throw std::runtime_error(msg);
    }
}
bool worldGeometry(PactGame *g) {
    uint32_t n;
    const auto *vertices = pact_game_vertices(g, &n);
    check(n > 0 && n % 3 == 0, "Game must produce triangles");
    return std::any_of(vertices, vertices + n, [](const auto &v) { return v.z > 8; });
}
void tap(PactGame *game, float x, float y) { pact_game_event(game, "click", x / 1280, y / 800); }
void viewOffer(PactGame *game) {
    pact_game_event(game, "audio-lost", 0, 0);
    for (int i = 0; i < 3; ++i)
        pact_game_update(game, .1f);
}
bool hasButton(PactGame *game, const std::string &name) {
    for (uint32_t i = 0; i < pact_game_button_count(game); ++i) {
        float x, y, w, h;
        char label[512];
        // The sound room appends the current cue to its accessible labels.
        if (pact_game_button(game, i, &x, &y, &w, &h, label, sizeof(label)) &&
            (name == label || std::string(label).find(name + "   /   ") == 0))
            return pact_game_is_button(game, (x + w * .5f) / 1280.f, (y + h * .5f) / 800.f);
    }
    return false;
}
void xrPremiumMenus() {
    auto session = create();
    auto *g = session.get();
    pact_game_configure(g, nullptr, "en");
    pact_game_configure_xr(g, true, true, true);
    viewOffer(g);
    check(hasButton(g, "Pact trials") && hasButton(g, "Settings"), "XR title exposes trials and settings");
    uint32_t rendered=0,skyStart=0,skyCount=0;
    auto *scene=pact_game_vertices(g,&rendered);
    pact_game_spatial_backdrop_span(g,&skyStart,&skyCount);
    check(skyCount>6000 && skyStart+skyCount<=rendered && skyCount%3==0,
          "XR uses the full authored 1.4 landscape as a separate planar art layer");
    unsigned gradients=0;
    for(uint32_t i=0;i+2<rendered;i+=3)
        gradients+=scene[i].rgba!=scene[i+1].rgba||scene[i+1].rgba!=scene[i+2].rgba;
    check(gradients>3000,"1.4 spatial art preserves authored gradients and luminous effects");
    uint32_t terrainStart=0,terrainCount=0;
    pact_game_spatial_relief_span(g,&terrainStart,&terrainCount);
    check(terrainCount>9000 && terrainStart==skyStart+skyCount && terrainStart+terrainCount<=rendered,
          "Authored 3D scenery exported from scenery040 is a real independent mesh span");
    float reliefMin=10000.f,reliefMax=-10000.f,hullTop=-10000.f;
    for(uint32_t i=terrainStart;i<terrainStart+terrainCount;++i) {
        reliefMin=std::min(reliefMin,scene[i].z);reliefMax=std::max(reliefMax,scene[i].z);
    }
    for(uint32_t i=terrainStart+terrainCount;i<rendered;++i)
        if(scene[i].z> -4000)hullTop=std::max(hullTop,scene[i].z);
    check(reliefMax-reliefMin>60.f && reliefMax<25.f && hullTop>100.f,
          "Recessed stage relief retains real height while flight models stand higher");
    tap(g, 440, 65);
    check(hasButton(g, "Sound room") && hasButton(g, "Steering / Hand position"), "XR settings use hand controls");
    tap(g, 750, 462);
    check(!pact_game_uses_relative_hand(g) && hasButton(g, "Steering / Pinch and drag"), "Change XR steering");
    tap(g, 750, 462);
    check(pact_game_uses_relative_hand(g), "Restore relative steering");
    tap(g, 620, 48);
    check(hasButton(g, "Next track") && hasButton(g, "Play sound"), "XR sound room");
    tap(g, 644, 570);
    check(hasButton(g, "Next track   /   Ready the Wings   /   Hangar"), "XR track selection");
    tap(g, 170, 662);
    tap(g, 170, 662);
    check(hasButton(g, "Full campaign"), "Sound room returns through settings to XR title");
    tap(g, 430, 594);
    check(hasButton(g, "Choose a pact"), "XR trial boss selection");
    tap(g, 170, 343);
    tap(g, 693, 650);
    check(!pact_game_in_combat(g), "Trial requires explicit confirmation");
    viewOffer(g);
    tap(g, 195, 629);
    check(pact_game_in_combat(g) && hasButton(g, "Pause"), "Signed trial launches on the table");
}
} // namespace
int main() {
    xrPremiumMenus();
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
    check(!pact_game_in_combat(game.get()), "Queued click signed an unseen custom offer");
    viewOffer(game.get());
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
    auto xr = create();
    // Six-column profiles shipped before room viewing was introduced.
    std::ofstream(filename) << "1 0 1 1 0 0\n";
    pact_game_configure(xr.get(), path.c_str(), "ja");
    pact_game_configure_xr(xr.get(),true,true,true);
    check(pact_game_wants_room(xr.get()) && !pact_game_wants_ui_gaze(xr.get()), "Default MR and optional gaze");
    tap(xr.get(),120,675);
    check(pact_game_uses_relative_hand(xr.get()),"Upgraded profiles use position steering by default");
    tap(xr.get(),210,620);
    check(!pact_game_uses_relative_hand(xr.get()),"Explicit pinch-drag preference");
    tap(xr.get(),120,535);
    check(!pact_game_wants_room(xr.get()),"Room switch");
    tap(xr.get(),510,535);
    check(pact_game_take_gaze_request(xr.get()) && !pact_game_take_gaze_request(xr.get()) &&
          !pact_game_wants_ui_gaze(xr.get()),"Eye opt-in waits for platform permission");
    pact_game_gaze_permission(xr.get(),false);
    check(!pact_game_wants_ui_gaze(xr.get()),"Denied permission preserves hand selection");
    tap(xr.get(),510,535);
    check(pact_game_take_gaze_request(xr.get()),"Player can request gaze again");
    pact_game_gaze_permission(xr.get(),true);
    check(pact_game_wants_ui_gaze(xr.get()),"Permission enables requested gaze");
    tap(xr.get(),510,535);
    check(!pact_game_wants_ui_gaze(xr.get()),"Gaze can be switched off");
    tap(xr.get(),120,708);
    tap(xr.get(),140,510);
    pact_game_event(xr.get(),"aim",.13f,.78f);
    check(!pact_game_in_combat(xr.get()),"Looking at signature cannot sign");
    viewOffer(xr.get());
    tap(xr.get(),170,620);
    check(pact_game_in_combat(xr.get()) && pact_game_is_button(xr.get(),.91f,.065f) &&
          !pact_game_is_button(xr.get(),.51f,.5f), "XR combat buttons occupy only their visible targets");
    pact_game_event(xr.get(),"xr-ui-aim",.91f,.065f);
    check(pact_game_in_combat(xr.get()),"Looking at Pause does not activate it");
    pact_game_event(xr.get(),"xr-ui-click",.91f,.065f);
    check(!pact_game_in_combat(xr.get()),"Confirmed HUD action pauses");
    auto fixed = create();
    pact_game_configure(fixed.get(),path.c_str(),"en");
    pact_game_configure_xr(fixed.get(),true,true,false);
    check(!pact_game_uses_relative_hand(fixed.get()),"Movement preference persists");
    check(!pact_game_wants_room(fixed.get()),"Room preference persists on restart");
    pact_game_configure_xr(fixed.get(),true,false,false);
    check(pact_game_wants_room(fixed.get()),"Optical-only runtime retains a valid blend");
    pact_game_configure_xr(fixed.get(),false,true,false);
    check(!pact_game_wants_room(fixed.get()),"Opaque-only runtime falls back");
    std::filesystem::remove(filename);
    std::filesystem::remove(folder / "pilot-v1.bak");
    std::filesystem::remove(folder);
    std::cout << "Profile, language, contract, pause, geometry and text checks passed.\n";
}
