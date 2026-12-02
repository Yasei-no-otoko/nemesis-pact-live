#include "pact_game.h"
#include "art.h"
#include "xr_console.h"
#include "audio.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

using namespace pact;
using namespace art;
namespace {
enum class Screen { Title, Hangar, Run, Controls, Pause, Shop, Terms, Breach, Abandon };
enum class Action {
    First,
    Campaign,
    Help,
    Back,
    Resume,
    Mode,
    Kit,
    Difficulty,
    Aim,
    Launch,
    Demo,
    TakeControl,
    Select,
    Sign,
    Edit,
    Shield,
    Slow,
    Charged,
    Price,
    CustomSign,
    Parley,
    Break,
    ConfirmBreak,
    End,
    ConfirmEnd,
    Shop,
    Buy,
    Repair,
    Director,
    Home,
    Retry,
    Parry,
    Dash,
    Nova,
    Pause,
    Language,
    Sound,
    Room,
    Eye,
    Steering,
    Exit
};
struct Button {
    float x, y, w, h;
    Action action;
    int index;
};
constexpr const char *modes[]{"Expedition", "Boss gauntlet", "Classic", "Training"};
constexpr const char *kits[]{"Vanguard", "Wraith", "Bastion"};
constexpr const char *levels[]{"Assist", "Standard", "Veteran"};
constexpr const char *directors[]{"Balanced", "Pursuit", "Crossfire"};
constexpr const char *shields[]{"None", "Left", "Center", "Right"};
constexpr const char *prices[]{"Gun damage -35%", "Extra turrets every 9s", "Incoming damage x2",
                               "Boss attacks +25%"};
std::string num(int v) { return std::to_string(v); }
} // namespace

struct PactGame {
    Draw draw;
    Audio audio;
    std::unique_ptr<Simulation> run;
    Screen screen = Screen::Title, helpReturn = Screen::Title;
    std::vector<Button> buttons;
    Input input;
    Covenant draft;
    int mode = 0, ship = 0, level = 1, selected = 0, focus = 0, director = 0;
    float clock = 0, accumulator = 0, hoverX = -1, hoverY = -1, demoDelay = 0;
    bool automatic = true, fire = false, demo = false, quit = false, dirty = true;
    std::string feedback;
    std::filesystem::path profile;
    int best = 0;
    bool mutedAudio = false;
    bool xr = false, roomSupported = false, opaqueSupported = true, eyeSupported = false;
    bool room = true, eye = false, requestEye = false;
    bool relativeHand = true;
    float originX{}, originY{};
    float leftX = -1, leftY = -1, pressTime = -1, pressX = -1, pressY = -1;
    float uiX = -1, uiY = -1, rightX = -1, rightY = -1;

    bool inCombat() const { return screen == Screen::Run && run && run->phase == Phase::Combat; }

    void save() const {
        if (profile.empty())
            return;
        auto temporary = profile;
        temporary +=
            "." + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".tmp";
        std::ofstream out(temporary);
        if (!out)
            return;
        out << int(draw.japanese) << ' ' << ship << ' ' << level << ' ' << int(automatic) << ' ' << best
            << ' ' << int(mutedAudio) << ' ' << int(room) << ' ' << int(relativeHand) << '\n';
        out.close();
        std::error_code error;
        if (out)
            std::filesystem::rename(temporary, profile, error);
        if (!out || error)
            std::filesystem::remove(temporary, error);
    }
    void configure(const char *dir, const char *lang) {
        draw.japanese = lang && std::string_view(lang).substr(0, 2) == "ja";
        if (dir && *dir) {
            std::error_code error;
            auto folder = std::filesystem::u8path(dir);
            std::filesystem::create_directories(folder, error);
            if (!error) {
                profile = folder / "pilot-v1.txt";
                int ja, k, l, a, b, m;
                std::ifstream in(profile);
                if (in >> ja >> k >> l >> a >> b >> m) {
                    draw.japanese = ja == 1;
                    ship = std::clamp(k, 0, 2);
                    level = std::clamp(l, 0, 2);
                    automatic = a != 0;
                    best = std::max(0, b);
                    mutedAudio = m != 0;
                    int savedRoom;
                    if (in >> savedRoom)
                        room = savedRoom != 0;
                    int savedSteering;
                    if (in >> savedSteering)
                        relativeHand = savedSteering != 0;
                }
            }
        }
        dirty = true;
    }

    void enter(Screen s) {
        screen = s;
        input.followHand = false;
        uiX = uiY = -1;
        focus = selected = 0;
        feedback.clear();
        dirty = true;
        input.dash = input.parry = input.nova = input.breach = false;
        accumulator = 0;
    }
    void launch(Mode m, bool repeat = false) {
        static constexpr Mode campaign[]{Mode::Expedition, Mode::Gauntlet, Mode::Classic, Mode::Training};
        if (m != Mode::FirstContact)
            m = campaign[mode];
        auto seed = repeat && run
                        ? run->seed
                        : std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        run = std::make_unique<Simulation>(m, seed, static_cast<Difficulty>(level),
                                           m == Mode::FirstContact ? Airframe::Vanguard
                                                                   : static_cast<Airframe>(ship));
        input = Input{};
        fire = false;
        director = 0;
        demoDelay = 0;
        enter(Screen::Run);
    }
    void phaseChange() {
        input.followHand = false;
        focus = selected = 0;
        feedback.clear();
        dirty = true;
        demoDelay = .8f;
        if (!demo && (run->phase == Phase::Won || run->phase == Phase::Dead) && run->score > best) {
            best = run->score;
            save();
        }
    }
    void back() {
        switch (screen) {
        case Screen::Title:
            quit = true;
            break;
        case Screen::Hangar:
            enter(Screen::Title);
            break;
        case Screen::Controls:
            enter(helpReturn);
            break;
        case Screen::Run:
            if (run->phase == Phase::Dead || run->phase == Phase::Won) {
                run.reset();
                enter(Screen::Title);
            } else
                enter(Screen::Pause);
            break;
        case Screen::Abandon:
            enter(Screen::Pause);
            break;
        default:
            enter(Screen::Run);
            break;
        }
    }
    void use(Action a, int index = 0) {
        dirty = true;
        switch (a) {
        case Action::First:
            demo = false;
            launch(Mode::FirstContact);
            break;
        case Action::Campaign:
            demo = false;
            enter(Screen::Hangar);
            break;
        case Action::Back:
            back();
            break;
        case Action::Resume:
            enter(Screen::Run);
            break;
        case Action::Help:
            helpReturn = screen;
            enter(Screen::Controls);
            break;
        case Action::Mode:
            mode = (mode + 1) % 4;
            break;
        case Action::Kit:
            ship = (ship + 1) % 3;
            save();
            break;
        case Action::Difficulty:
            level = (level + 1) % 3;
            save();
            break;
        case Action::Aim:
            automatic = !automatic;
            save();
            break;
        case Action::Language:
            draw.japanese = !draw.japanese;
            save();
            break;
        case Action::Sound:
            mutedAudio = !mutedAudio;
            save();
            break;
        case Action::Room:
            if (roomSupported && opaqueSupported) {
                room = !room;
                save();
            }
            break;
        case Action::Steering:
            relativeHand = !relativeHand;
            input.followHand = false;
            save();
            break;
        case Action::Eye:
            if (eyeSupported) {
                if (eye)
                    eye = false;
                else
                    requestEye = true;
                feedback.clear();
            }
            break;
        case Action::Exit:
            quit = true;
            break;
        case Action::Launch:
            demo = false;
            launch(Mode::Expedition);
            break;
        case Action::Demo:
            demo = true;
            mode = 0;
            launch(Mode::Expedition);
            break;
        case Action::TakeControl:
            demo = false;
            enter(Screen::Pause);
            break;
        case Action::Retry:
            launch(run->mode, true);
            break;
        case Action::Select:
            selected = index;
            break;
        case Action::Sign:
            if (run->choose(selected))
                phaseChange();
            break;
        case Action::Edit:
            draft = run->revision ? run->covenant : Covenant{};
            enter(Screen::Terms);
            break;
        case Action::Shield:
            draft.shield = static_cast<Covenant::Shield>((int(draft.shield) + 1) % 4);
            break;
        case Action::Slow:
            draft.slow = !draft.slow;
            break;
        case Action::Charged:
            draft.charged = !draft.charged;
            break;
        case Action::Price:
            draft.price = static_cast<Covenant::Price>((int(draft.price) + 1) % 4);
            break;
        case Action::CustomSign:
            if (run->signCovenant(draft))
                enter(Screen::Run);
            else
                feedback = "Adjust the benefits or choose a higher price.";
            break;
        case Action::Parley:
            if (run->phase == Phase::Parley) {
                run->cancelParley();
                phaseChange();
            } else if (run->requestParley())
                phaseChange();
            break;
        case Action::Break:
            if (!run->broken)
                enter(Screen::Breach);
            break;
        case Action::ConfirmBreak:
            enter(Screen::Run);
            input.breach = true;
            break;
        case Action::End:
            enter(Screen::Abandon);
            break;
        case Action::Home:
        case Action::ConfirmEnd:
            run.reset();
            demo = false;
            enter(Screen::Title);
            break;
        case Action::Shop:
            enter(Screen::Shop);
            break;
        case Action::Buy:
            feedback = run->purchase(index) ? "Relic equipped." : "Unable to purchase this relic.";
            focus = 0;
            break;
        case Action::Repair:
            feedback = run->repair() ? "Hull restored." : "Repair needs 35 credits and damaged hull.";
            break;
        case Action::Director:
            director = (director + 1) % 3;
            run->setDirector(static_cast<Director>(director));
            break;
        case Action::Parry:
            input.parry = true;
            break;
        case Action::Dash:
            input.dash = true;
            break;
        case Action::Nova:
            input.nova = true;
            break;
        case Action::Pause:
            enter(Screen::Pause);
            break;
        }
    }
    int hit(float x, float y) const {
        for (int i = int(buttons.size()) - 1; i >= 0; --i) {
            const auto &b = buttons[i];
            if (x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h)
                return i;
        }
        return -1;
    }
    void button(float x, float y, float w, float h, std::string_view label, Action a, int index = 0,
                bool primary = false) {
        int id = int(buttons.size());
        buttons.push_back({x, y, w, h, a, index});
        const bool hot = xr && inCombat()    ? hit(uiX, uiY) == id
                         : xr && hoverX >= 0 ? hit(hoverX, hoverY) == id
                                             : focus == id;
        if (xr) {
            Color face = primary ? mint : hot ? rgb(40, 66, 74) : rgb(22, 41, 51);
            console::keycap(draw, x, y, w, h, face,
                            hot       ? ivory
                            : primary ? rgb(86, 154, 144)
                                      : rgb(82, 106, 112),
                            hot);
            const float sz = std::min(30.f, (w - 38) / std::max(1.f, draw.measure(1, label)));
            draw.text(x + 19, y + (h + sz * .65f) / 2 - 1, sz, label, primary ? ink : ivory);
            return;
        }
        Color bg = primary ? mint : hot ? rgb(41, 64, 67) : rgb(20, 35, 43);
        draw.rect(x, y, w, h, bg);
        draw.rect(x, y, w, 1, hot ? mint : lineColor);
        if (hot)
            draw.rect(x, y, 3, h, primary ? brass : mint);
        const float sz = std::min(24.f, std::max(16.f, (w - 24) / std::max(1.f, draw.measure(1, label))));
        draw.text(x + 15, y + (h + sz * .62f) / 2, sz, label, primary ? ink : ivory);
    }
    void chapter(std::string title, std::string_view desc, std::string_view label) {
        if (xr) {
            console::plate(draw, 12, 13, 1256, 774, 44, rgb(88, 111, 113));
            console::plate(draw, 16, 17, 1248, 766, 41, rgb(13, 29, 38));
            draw.rect(56, 78, 128, 4, mint);
        } else
            draw.rect(0, 0, 1280, 800, rgb(10, 21, 29));
        draw.rect(55, 80, 1170, 1, lineColor);
        draw.text(56, 58, xr ? 22.f : 17.f, label, brass, false, 2);
        draw.text(56, 181, 80, title, ivory, true);
        draw.text(59, 230, 23, desc, muted);
    }
    void cards() {
        const Phase phase = run->phase;
        const bool route = phase == Phase::Route, pact = phase == Phase::Pact || phase == Phase::Parley;
        const bool contact = run->mode == Mode::FirstContact;
        std::string title = route                     ? "Choose your passage."
                            : phase == Phase::Upgrade ? "Refit your airframe."
                            : phase == Phase::Parley  ? "Amend the covenant."
                                                      : "Put it in writing.";
        chapter(title,
                route  ? "Choose a route into the next encounter."
                : pact ? "Review the benefit and its price. Sign to apply your terms."
                       : "Select one upgrade for the rest of this run.",
                contact ? "FIRST CONTACT   /   LIVING COVENANT"
                        : ("SECTOR " + num(run->stage + 1) + "   /   " + sectors[run->stage].name));
        for (int i = 0; i < int(run->choices.size()); ++i) {
            float x = 56 + i * 394;
            const auto &c = run->choices[i];
            buttons.push_back({x, 287, 376, 252, Action::Select, i});
            const bool chosen = selected == i;
            if (xr)
                console::keycap(draw, x, 287, 376, 252, chosen ? rgb(26, 60, 61) : rgb(22, 42, 50),
                                chosen                             ? mint
                                : focus == int(buttons.size()) - 1 ? ivory
                                                                   : lineColor,
                                focus == int(buttons.size()) - 1);
            else {
                draw.rect(x, 287, 376, 252, chosen ? rgb(29, 53, 56) : rgb(19, 33, 42));
                draw.rect(x, 287, 376, 3, (chosen || focus == int(buttons.size()) - 1) ? mint : lineColor);
            }
            draw.text(x + 20, 332, xr ? 22.f : 17.f,
                      chosen  ? "SELECTED"
                      : route ? "ROUTE"
                      : pact  ? "OFFER"
                              : "UPGRADE",
                      chosen ? mint : brass, false, 1);
            float ts = std::min(47.f, 335 / std::max(1.f, draw.measure(1, c.title, true)));
            draw.text(x + 20, 395, ts, c.title, ivory, true);
            float next = draw.wrap(x + 20, 447, 334, 21, c.benefit, ivory);
            if (!c.price.empty())
                draw.wrap(x + 20, next + 7, 334, 19, c.price, brass);
        }
        button(56, 592, 310, 66,
               route  ? "Enter this route"
               : pact ? "Sign & enter combat"
                      : "Install upgrade",
               Action::Sign, 0, true);
        if (contact) {
            button(385, 592, 238, 66, "Edit clauses", Action::Edit);
            if (xr && relativeHand)
                draw.text(57,728,25,"Move your open left hand to fly. Pinch with the right to act.",muted);
            if (phase == Phase::Parley)
                button(643, 592, 240, 66, "Keep current terms", Action::Parley);
        } else if (run->mode == Mode::Expedition || run->mode == Mode::Gauntlet) {
            button(385, 592, 225, 66, "Relics & repair", Action::Shop);
            if (route && run->mode == Mode::Expedition)
                button(628, 592, 312, 66, std::string("Formation / ") + directors[director],
                       Action::Director);
            draw.text(57, 728, 21, "Salvage   " + num(run->credits) + " cr", brass);
        }
        if (demo)
            button(1003, 690, 221, 55, "Take control", Action::TakeControl);
    }
    void combatKey(float x, console::Icon symbol, Action action, std::string_view label, Color accent,
                   bool ready, const std::string &status) {
        constexpr float y = 682, w = 236, h = 96;
        const int id = int(buttons.size());
        buttons.push_back({x, y, w, h, action, 0});
        const bool hot = hit(uiX, uiY) == id;
        const bool pressed = clock - pressTime < .20f && hit(pressX, pressY) == id;
        const Color face = pressed ? rgb(54, 85, 88) : ready ? rgb(22, 41, 48) : rgb(24, 31, 39);
        console::keycap(draw, x, y, w, h, face, hot ? ivory : ready ? accent : rgb(92, 106, 111), hot);
        console::icon(draw, symbol, x + 38, y + 46, 20, ready ? accent : muted);
        draw.text(x + 76, y + 43, 31, label, ivory);
        draw.text(x + 76, y + 73, 23, status, ready ? accent : muted);
    }
    void xrHud() {
        auto &w = *run;
        constexpr Color steel = rgb(14, 31, 39);
        const auto boss = std::find_if(w.enemies.begin(), w.enemies.end(),
                                       [](const Enemy &e) { return e.type == Type::Boss && e.hp > 0; });
        console::plate(draw, 24, 22, 520, 82, 12, steel);
        draw.text(43, 57, 30, boss == w.enemies.end() ? sectors[w.stage].name : sectors[w.stage].boss, ivory);
        if (boss != w.enemies.end())
            console::meter(draw, 44, 72, 474, 12, 12, boss->hp / boss->maxHp, amber);
        else
            draw.text(44, 87, 22, "Wave " + num(w.wave + 1) + "    /    Score " + num(w.score), brass);
        if (w.mode == Mode::FirstContact && w.time >= 8 && w.amendments && !w.broken)
            button(655, 22, 168, 75, "Parley", Action::Parley);
        if (w.mode != Mode::Training && !w.broken)
            button(837, 22, 206, 75, "Break pact", Action::Break);
        button(1057, 22, 197, 75, "Pause", Action::Pause);
        if (demo)
            button(977, 108, 277, 65, "Demo / Take control", Action::TakeControl);

        console::plate(draw, 24, 682, 503, 96, 12, steel);
        draw.text(44, 721, 26, "Hull", ivory);
        draw.text(175, 721, 29, num(int(std::ceil(w.p.hp))) + "/" + num(int(w.p.maxHp)), ivory);
        console::meter(draw, 44, 741, 181, 14, std::clamp(int(w.p.maxHp), 1, 16), w.p.hp / w.p.maxHp,
                       w.p.hp <= 2 ? red : mint);
        draw.rect(249, 700, 2, 56, lineColor);
        draw.text(269, 721, 26, "Energy", ivory);
        draw.text(407, 721, 29, num(int(w.p.energy)) + "%", amber);
        console::meter(draw, 269, 741, 228, 14, 10, w.p.energy / 100.f, amber);
        auto readiness = [](float cd) {
            if (cd <= 0)
                return std::string("Ready");
            const int tenths = int(std::ceil(cd * 10));
            return num(tenths / 10) + "." + num(tenths % 10) + " s";
        };
        combatKey(537, console::Icon::Shield, Action::Parry, "Parry", mint, w.p.parryCd <= 0,
                  readiness(w.p.parryCd));
        combatKey(780, console::Icon::Dash, Action::Dash, "Dash", rgb(130, 209, 251), w.p.dashCd <= 0,
                  readiness(w.p.dashCd));
        const bool charged = w.p.energy >= w.novaCost();
        combatKey(1023, console::Icon::Nova, Action::Nova, "Nova", amber, charged,
                  charged ? "Ready" : num(int(w.p.energy)) + "/" + num(int(w.novaCost())));
    }
    void xrControls() {
        chapter("Flight controls.", "Point at the table. Pinch to confirm.", "PILOT HANDBOOK");
        constexpr float y = 280;
        for (int i = 0; i < 2; ++i) {
            const float x = 56 + i * 591;
            console::keycap(draw, x, y, 572, 188, rgb(19, 40, 49), lineColor, false);
            const Color accent = i == 0 ? rgb(130, 209, 251) : mint;
            console::icon(draw, i == 0 ? console::Icon::Move : console::Icon::Pinch, x + 48, y + 46, 18,
                          accent);
            draw.text(x + 85, y + 58, 35, i == 0 ? "Left hand" : "Right hand", accent);
            draw.wrap(x + 24, y + 111, 520, 26,
                      i == 0 ? (relativeHand ? "Rest your open hand, then move it left, right, forward or back. Hold still to stop."
                                             : "Pinch the playfield and drag to steer. Release to stop.")
                             : "Point and pinch to fire or press a combat key. Either hand can select menus.",
                      ivory);
        }
        std::string_view roomLabel =
            roomSupported && (!opaqueSupported || room) ? "Room view / On" : "Room view / Off";
        if (roomSupported && opaqueSupported)
            button(56, 503, 350, 75, roomLabel, Action::Room);
        else
            draw.text(73, 550, 26, roomLabel, muted);
        if (eyeSupported)
            button(424, 503, 383, 75, eye ? "Eye selection / On" : "Eye selection / Off", Action::Eye);
        else
            draw.text(443, 550, 25, "Eye input unavailable", muted);
        button(827, 503, 383, 75, mutedAudio ? "Sound / Off" : "Sound / On", Action::Sound);
        button(56,590,450,66,relativeHand ? "Steering / Hand position" : "Steering / Pinch and drag",Action::Steering);
        if (!feedback.empty())
            draw.wrap(530, 616, 685, 23, feedback, amber);
        else if (eyeSupported)
            draw.wrap(530, 616, 685, 23, "Look at a button and pinch to choose it.", muted);
        button(56, 670, 285, 76, "Back", Action::Back, 0, true);
        if (helpReturn == Screen::Title)
            button(915, 670, 295, 76, "Exit game", Action::Exit);
    }
    void hud() {
        auto &w = *run;
        draw.rect(20, 16, 329, 77, rgb(9, 23, 30, 230));
        draw.text(32, 43, 17, sectors[w.stage].name, brass);
        draw.text(32, 75, 23, "Hull  " + num(int(w.p.hp)) + " / " + num(int(w.p.maxHp)), ivory);
        draw.text(180, 75, 22, "Nova  " + num(int(w.p.energy)) + "%", mint);
        button(1158, 16, 104, 54, "Pause", Action::Pause);
        auto boss = std::find_if(w.enemies.begin(), w.enemies.end(),
                                 [](const Enemy &e) { return e.type == Type::Boss; });
        if (boss != w.enemies.end()) {
            draw.rect(415, 17, 456, 58, rgb(9, 23, 30, 222));
            draw.text(431, 44, 22, sectors[w.stage].boss, ivory);
            draw.rect(431, 54, 424, 7, lineColor);
            draw.rect(431, 54, 424 * std::clamp(boss->hp / boss->maxHp, 0.f, 1.f), 7, brass);
        }
        draw.rect(20, 724, 376, 56, rgb(9, 23, 30, 210));
        draw.text(33, 749, 17,
                  w.broken             ? "PACT BROKEN"
                  : w.pactName.empty() ? "TRAINING"
                                       : w.pactName,
                  w.broken ? red : mint);
        draw.text(33, 772, 17, "Score " + num(w.score) + "    /    Wave " + num(w.wave + 1), muted);
        if (w.mode == Mode::FirstContact && w.time >= 8 && w.amendments && !w.broken)
            button(412, 721, 134, 59, "Parley", Action::Parley);
        if (w.mode != Mode::Training && !w.broken)
            button(555, 721, 145, 59, "Break pact", Action::Break);
        button(721, 721, 158, 59, "Parry", Action::Parry);
        button(890, 721, 156, 59, "Dash", Action::Dash);
        button(1057, 721, 200, 59, "Nova", Action::Nova, 0, w.p.energy >= w.novaCost());
        if (demo)
            button(983, 83, 275, 52, "Demo / Take control", Action::TakeControl);
    }
    void render() {
        draw.vertices.clear();
        buttons.clear();
        if (screen == Screen::Title) {
            arena(draw, nullptr, Airframe::Vanguard, clock, xr);
            if (xr) {
                console::plate(draw, 22, 20, 578, 756, 33, rgb(82, 104, 107));
                console::plate(draw, 25, 23, 572, 750, 31, rgb(12, 28, 36));
            } else
                draw.rect(0, 0, 625, 800, rgb(9, 18, 26, 242));
            draw.rect(54, 74, 510, 1, lineColor);
            draw.text(57, 56, 18, "LIVING COVENANT", brass, false, 3.4f);
            draw.text(53, 231, 132, "NEMESIS", ivory, true, 1);
            draw.text(53, 347, 132, "PACT", brass, true, 1);
            draw.text(57, 416, xr ? 29.f : 34.f,
                      xr ? "Point at the table. Pinch to confirm." : "Negotiate the rules. Fight your deal.",
                      ivory, !xr);
            button(57, 474, 487, 70, "Make first contact", Action::First, 0, true);
            button(57, 560, 487, 67, "Full campaign", Action::Campaign);
            button(57, 648, 235, 55, "Flight controls", Action::Help);
            button(309, 648, 235, 55, draw.japanese ? "English" : "日本語", Action::Language);
            if (best)
                draw.text(59, 754, 20, "Best score  " + num(best), muted);
            if (xr)
                console::plate(draw, 720, 710, 518, 57, 10, rgb(14, 32, 41));
            draw.text(746, 748, xr ? 24.f : 21.f, "THE NOTARY  /  VERDIGRIS BASTION", brass, false, 1.4f);
        } else if (screen == Screen::Hangar) {
            chapter("Flight conditions.", "Choose an airframe, a campaign and a difficulty.",
                    "FULL CAMPAIGN   /   HANGAR");
            button(57, 282, 551, 68, std::string("Mode    /    ") + modes[mode], Action::Mode);
            button(57, 365, 551, 68, std::string("Airframe    /    ") + kits[ship], Action::Kit);
            button(57, 448, 551, 68, std::string("Difficulty    /    ") + levels[level],
                   Action::Difficulty);
            button(57, 533, 551, 68,
                   automatic ? "Aim & fire assist    /    On" : "Aim & fire assist    /    Off",
                   Action::Aim);
            constexpr const char *descriptions[]{
                "Six sectors. Choose your routes, buy relics, and sign a pact before each sector.",
                "Challenge six bosses with a reinforced starting build.",
                "Fly the original three-sector campaign.",
                "Practice movement and reflection against a training turret."};
            constexpr const char *kitInfo[]{
                "Balanced hull. Starts with Phase Rail.",
                "Two less hull. Faster dash recovery. Starts with Mirror Engine.",
                "Two extra hull. Slower dash recovery. Starts with an Orbital."};
            draw.wrap(660, 326, 535, 27, descriptions[mode], ivory);
            draw.wrap(660, 466, 520, 24, kitInfo[ship], muted);
            button(57, 660, 292, 68, "Launch", Action::Launch, 0, true);
            button(370, 660, 238, 68, "Back", Action::Back);
            button(657, 660, 323, 68, "Demo expedition", Action::Demo);
        } else if (screen == Screen::Controls && xr) {
            xrControls();
        } else if (screen == Screen::Controls) {
            chapter(
                "Flight controls.",
                "First Contact automatically aims and fires. Move into position and parry incoming fire.",
                "PILOT HANDBOOK");
            const char *left[]{"Movement", "Parry / dash", "Nova / break pact", "Renegotiate / pause"};
            const char *right[]{"WASD or arrows. On touch, drag on the left side.",
                                "E or right click / Space. Gold bullets can be returned.",
                                "F / Q. Nova spends energy. Breaking a pact restores hull.",
                                "R after 8 seconds in First Contact / Esc to pause."};
            for (int i = 0; i < 4; ++i) {
                float y = 308 + i * 61;
                draw.text(59, y, 25, left[i], brass);
                draw.text(363, y, 23, right[i], ivory);
            }
            draw.wrap(59, 581, 1150, 23,
                      "XR: point at the table and select. Use a stick to move, or hold the left-hand "
                      "select and drag across the table. The combat buttons work by pointing.",
                      muted);
            button(57, 685, 240, 62, "Back", Action::Back, 0, true);
            button(318, 685, 300, 62, mutedAudio ? "Sound / Off" : "Sound / On", Action::Sound);
        } else if (screen == Screen::Pause || screen == Screen::Abandon || screen == Screen::Breach) {
            bool pause = screen == Screen::Pause, breach = screen == Screen::Breach;
            chapter(pause    ? "Flight paused."
                    : breach ? "Break your word?"
                             : "End this run?",
                    pause    ? "Resume when you are ready."
                    : breach ? "Clear hostile fire, restore one hull and lose the signed effects. Enemy "
                               "attack rate rises."
                             : "Current flight progress will be lost.",
                    "FLIGHT CONTROL");
            if (pause) {
                button(58, 298, 375, 71, "Resume", Action::Resume, 0, true);
                button(58, 388, 375, 71, "Flight controls", Action::Help);
                button(58, 478, 375, 71, "End run", Action::End);
            } else {
                button(58, 300, 355, 70, "Back", Action::Back, 0, true);
                button(435, 300, 355, 70, breach ? "Break pact" : "End run",
                       breach ? Action::ConfirmBreak : Action::ConfirmEnd);
            }
        } else if (screen == Screen::Shop) {
            chapter("Relics & field repair.", "Salvage available: " + num(run->credits) + " credits.",
                    "EXPEDITION   /   WORKSHOP");
            for (int i = 0; i < int(run->shop.size()); ++i) {
                auto &c = run->shop[i];
                float y = 274 + i * 94;
                button(58, y, 375, 75, c.title, Action::Buy, i);
                draw.text(455, y + 28, 22, c.price, brass);
                draw.wrap(455, y + 57, 735, 21, c.benefit, ivory);
            }
            button(58, 580, 372, 61, "Repair 2 hull / 35 cr", Action::Repair);
            button(58, 690, 194, 61, "Back", Action::Back, 0, true);
            draw.text(459, 625, 22, feedback, brass);
        } else if (screen == Screen::Terms) {
            chapter("Write the clauses.",
                    "Choose a sanctuary, bullet speed, reflection strength and the price you will pay.",
                    "FIRST CONTACT   /   LOCAL RULES");
            button(58, 285, 551, 66, std::string("Sanctuary    /    ") + shields[int(draft.shield)],
                   Action::Shield);
            button(58, 366, 551, 66, draft.slow ? "Bullets    /    28% slower" : "Bullets    /    Normal",
                   Action::Slow);
            button(58, 447, 551, 66,
                   draft.charged ? "Reflection    /    x1.8" : "Reflection    /    Normal",
                   Action::Charged);
            button(58, 528, 551, 66, std::string("Price    /    ") + prices[int(draft.price)],
                   Action::Price);
            draw.wrap(662, 338, 500, 25,
                      "A sanctuary erases enemy bullets that cross its boundary. Dash through laser fire.",
                      ivory);
            draw.wrap(662, 477, 500, 22,
                      "Pair stronger benefits with reinforcements or double incoming damage.", brass);
            draw.wrap(662, 566, 500, 21, feedback, red);
            button(58, 676, 335, 68, "Sign & enter combat", Action::CustomSign, 0, true);
            button(413, 676, 196, 68, "Back", Action::Back);
        } else if (run->phase == Phase::Combat) {
            arena(draw, run.get(),
                  run->mode == Mode::FirstContact ? Airframe::Vanguard : static_cast<Airframe>(ship), clock,
                  xr);
            if (xr)
                xrHud();
            else
                hud();
        } else if (run->phase == Phase::Dead || run->phase == Phase::Won) {
            int last = run->mode == Mode::Classic ? 2 : 5;
            chapter(run->phase == Phase::Won ? "Covenant fulfilled." : "Signal lost.",
                    sectors[std::clamp(run->stage, 0, last)].name, "FLIGHT RECORDER");
            draw.text(56, 345, 92, num(run->score), ivory, true);
            draw.text(60, 393, 22, "FINAL SCORE", brass, false, 2);
            draw.text(60, 474, 27,
                      "Kills  " + num(run->kills) + "      Bosses  " + num(run->bossKills) +
                          "      Parries  " + num(run->parries),
                      ivory);
            draw.text(60, 529, 25,
                      "Sanctuary interceptions  " + num(run->shielded) + "      Reflected damage  " +
                          num(int(run->reflectedDamage)),
                      muted);
            draw.text(60, 584, 23, run->broken ? "Pact broken" : run->pactName, brass);
            button(58, 681, 288, 65, "Try again", Action::Retry, 0, true);
            button(373, 681, 254, 65, "Main menu", Action::Home);
        } else
            cards();
        if (xr) {
            if (inCombat() && input.followHand) {
                const float x = std::clamp(input.targetX,pilotMinX,pilotMaxX);
                const float y = std::clamp(input.targetY,pilotMinY,pilotMaxY);
                if (std::hypot(x-run->p.x,y-run->p.y)>16) {
                    draw.line(run->p.x,run->p.y,x,y,2,rgb(87,160,183),2);
                    draw.ring(x,y,10,2.5f,rgb(133,216,251),3,4);
                }
            } else if (leftX >= 0 && leftY >= 0 && (inCombat() || std::hypot(leftX - hoverX, leftY - hoverY) > 23))
                console::leftPointer(draw, leftX, leftY, input.mx, input.my);
            const bool targetHud = inCombat() && uiX >= 0 && uiY >= 0;
            const float x = targetHud ? uiX : hoverX, y = targetHud ? uiY : hoverY;
            if (rightX >= 0 && rightY >= 0 && std::hypot(rightX - x, rightY - y) > 23) {
                draw.ring(rightX, rightY, 8, 4, ink, PACT_UI_Z, 24);
                draw.ring(rightX, rightY, 8, 2, ivory, PACT_UI_Z, 24);
            }
            if (x >= 0 && y >= 0)
                console::pointer(draw, x, y, hit(x, y) >= 0,
                                 std::clamp(1.f - (clock - pressTime) * 5.f, 0.f, 1.f));
        } else if (hoverX >= 0 && hoverY >= 0) {
            draw.ring(hoverX, hoverY, 8, 1.8f, ivory, PACT_UI_Z, 20);
            draw.disc(hoverX, hoverY, 1.6f, mint);
        }
        dirty = false;
    }
    void event(std::string_view name, float x, float y) {
        if (name == "xr-steer-lost") {
            if (input.followHand && inCombat() && run->p.dash<=0) run->p.vx=run->p.vy=0;
            input.followHand=false;
            return;
        }
        if (name == "xr-steer-offset") {
            if (xr && relativeHand && inCombat() && !demo && std::isfinite(x) && std::isfinite(y)) {
                if (!input.followHand) { originX=run->p.x; originY=run->p.y; }
                input.followHand=true;
                input.targetX=originX+x*arenaWidth;
                input.targetY=originY+y*arenaHeight;
            }
            return;
        }
        if (name == "suspend") {
            fire = false;
            input = Input{};
            hoverX = hoverY = leftX = leftY = rightX = rightY = uiX = uiY = -1;
            audio.update(run.get(), true);
            if (screen == Screen::Run)
                enter(Screen::Pause);
            return;
        }
        if (name == "xr-left") {
            leftX = x * 1280;
            leftY = y * 800;
            return;
        }
        if (name == "xr-right") {
            rightX = x * 1280;
            rightY = y * 800;
            return;
        }
        if (name == "xr-ui-aim" || name == "xr-ui-click") {
            if (!inCombat())
                return;
            uiX = x * 1280;
            uiY = y * 800;
            if (name == "xr-ui-click") {
                if (dirty)
                    render();
                int id = hit(uiX, uiY);
                if (id >= 0) {
                    pressTime = clock;
                    pressX = uiX;
                    pressY = uiY;
                    auto b = buttons[id];
                    use(b.action, b.index);
                }
            }
            return;
        }
        if (name == "move") {
            input.mx = std::clamp(x, -1.f, 1.f);
            input.my = std::clamp(y, -1.f, 1.f);
            return;
        }
        if (name == "fire") {
            fire = x > 0;
            return;
        }
        if (name == "aim" || name == "click") {
            hoverX = x * 1280;
            hoverY = y * 800;
            if (x >= 0 && y >= 0) {
                input.aimX = hoverX;
                input.aimY = hoverY;
            }
            if (dirty)
                render();
            int id = hit(hoverX, hoverY);
            if (id >= 0) {
                focus = id;
                if (name == "click") {
                    pressTime = clock;
                    pressX = hoverX;
                    pressY = hoverY;
                    auto b = buttons[id];
                    use(b.action, b.index);
                }
            }
            return;
        }
        if (name == "back" || name == "pause") {
            back();
            return;
        }
        if (screen == Screen::Run && run->phase == Phase::Combat) {
            if (name == "parry")
                use(Action::Parry);
            if (name == "dash")
                use(Action::Dash);
            if (name == "nova")
                use(Action::Nova);
            if (name == "parley")
                use(Action::Parley);
            if (name == "pact")
                use(Action::Break);
            return;
        }
        if (dirty)
            render();
        const int n = int(buttons.size());
        if (!n)
            return;
        if (name == "up" || name == "left")
            focus = (focus + n - 1) % n;
        if (name == "down" || name == "right")
            focus = (focus + 1) % n;
        if (name == "accept") {
            const auto b = buttons[focus % n];
            use(b.action, b.index);
        }
        dirty = true;
    }
    void update(float dt) {
        dt = std::clamp(dt, 0.f, .16f);
        clock += dt;
        if (screen == Screen::Run) {
            if (run->phase == Phase::Combat) {
                constexpr float step = 1.f / 120.f;
                accumulator += dt;
                while (accumulator + .00000001f >= step && run->phase == Phase::Combat) {
                    input.autoAim =
                        (automatic || run->mode == Mode::FirstContact) && !(xr && fire && hoverX >= 0);
                    input.shoot = input.autoAim || fire;
                    const float oldX=run->p.x, oldY=run->p.y;
                    run->step(step, demo ? demoInput(*run) : input);
                    if (input.followHand && run->p.dash>0) {
                        // A dash moves the flight origin with the pilot. A stationary hand
                        // therefore holds the new position instead of undoing the dodge.
                        originX += run->p.x-oldX; originY += run->p.y-oldY;
                        input.targetX += run->p.x-oldX; input.targetY += run->p.y-oldY;
                    }
                    accumulator -= step;
                    input.parry = input.dash = input.nova = input.breach = false;
                }
                if (run->phase != Phase::Combat) {
                    phaseChange();
                    accumulator = 0;
                }
            } else if (demo && !run->choices.empty() && run->phase != Phase::Won &&
                       run->phase != Phase::Dead) {
                demoDelay -= dt;
                if (demoDelay <= 0 && advanceDemoMenu(*run))
                    phaseChange();
            }
        }
        audio.update(run.get(), mutedAudio || screen == Screen::Pause || screen == Screen::Abandon);
        render();
    }
};
extern "C" {
PactGame *pact_game_create() {
    auto *g = new PactGame;
    g->render();
    return g;
}
void pact_game_configure(PactGame *g, const char *folder, const char *lang) {
    if (g)
        g->configure(folder, lang);
}
void pact_game_configure_xr(PactGame *g, bool passthrough, bool opaque, bool gaze) {
    if (!g)
        return;
    g->xr = true;
    g->roomSupported = passthrough;
    g->opaqueSupported = opaque;
    g->eyeSupported = gaze;
    if (!gaze)
        g->eye = false;
    g->dirty = true;
}
bool pact_game_in_combat(const PactGame *g) { return g && g->inCombat(); }
bool pact_game_is_button(PactGame *g, float u, float v) {
    if (!g || u < 0 || u > 1 || v < 0 || v > 1)
        return false;
    if (g->dirty)
        g->render();
    return g->hit(u * 1280, v * 800) >= 0;
}
bool pact_game_wants_room(const PactGame *g) {
    return g && g->roomSupported && (g->room || !g->opaqueSupported);
}
bool pact_game_wants_ui_gaze(const PactGame *g) { return g && g->eye && g->eyeSupported; }
bool pact_game_uses_relative_hand(const PactGame *g) { return g && g->xr && g->relativeHand; }
bool pact_game_take_gaze_request(PactGame *g) {
    if (!g || !g->requestEye)
        return false;
    g->requestEye = false;
    return true;
}
void pact_game_gaze_permission(PactGame *g, bool granted) {
    if (!g)
        return;
    g->eye = g->eyeSupported && granted;
    g->feedback = granted ? "" : "Eye access is off. Point with either hand.";
    g->dirty = true;
}
void pact_game_destroy(PactGame *g) { delete g; }
const PactVertex *pact_game_vertices(PactGame *g, uint32_t *count) {
    if (g->dirty)
        g->render();
    *count = uint32_t(g->draw.vertices.size());
    return g->draw.vertices.data();
}
int pact_game_width(PactGame *) { return 1280; }
int pact_game_height(PactGame *) { return 800; }
void pact_game_event(PactGame *g, const char *action, float x, float y) {
    if (g && action)
        g->event(action, x, y);
}
void pact_game_update(PactGame *g, float dt) {
    if (g)
        g->update(dt);
}
bool pact_game_wants_exit(const PactGame *g) { return g && g->quit; }
}
