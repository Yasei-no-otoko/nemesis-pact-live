// Offline fixture runner. Include the presentation units here so the test can
// enter deterministic states and inspect exactly the same submitted glyphs
// without embedding any debug controls or test endpoints in the game.
#include "../game/art.h"
#include <initializer_list>
#include <iostream>
#include <stdexcept>
#include <string>

namespace preview {
void record(const art::Draw &, float, float, float, std::string_view, bool, float);
}
#define PACT_PREVIEW_TRACE ::preview::record
#include "../game/art.cpp"
#undef PACT_PREVIEW_TRACE
#include "../game/pact_game.cpp"
#include "preview/raster.h"

namespace preview {
struct Label {
    std::string text;
    size_t first, count = 0;
    float size, x0 = 1e6f, y0 = 1e6f, x1 = -1e6f, y1 = -1e6f;
    std::string missing;
};
static std::vector<Label> labels;
static bool tracing = false;

void record(const art::Draw &draw, float, float, float size, std::string_view s, bool serif, float) {
    if (!tracing)
        return;
    Label l{std::string(s), draw.vertices.size(), 0, size};
    for (size_t at = 0; at < s.size();) {
        const auto start = at;
        const auto cp = art::nextChar(s, at);
        const auto font = art::lookup(cp, serif);
        if (cp < 32 || (cp > 126 && !font.wide))
            l.missing += s.substr(start, at - start);
        l.count += font.glyph.count;
    }
    if (l.count)
        labels.push_back(std::move(l));
}

void require(bool condition, std::string_view msg) {
    if (!condition)
        throw std::runtime_error(std::string(msg));
}
float number(const std::string &value) {
    size_t used = 0;
    const float n = std::stof(value, &used);
    require(used == value.size() && std::isfinite(n), "Invalid number: " + value);
    return n;
}
int integer(const std::string &s, int lo, int hi) {
    const float n = number(s);
    require(n >= lo && n <= hi && std::floor(n) == n, "Out of range: " + s);
    return int(n);
}
struct Runner {
    PactGame game;
    std::filesystem::path out;
    std::string seed = "NEMESIS";
    bool srgb = false, images = true, strict = false, quiet = false, fitDisplay = false;
    int width = 1280, height = 800, samples = 1, warnings = 0, shots = 0;
    float minText = 0;
    explicit Runner(const char *dir) : out(std::filesystem::u8path(dir)) {
        if (out == "-")
            images = false;
        else
            std::filesystem::create_directories(out);
    }
    int canvas() { return pact_game_width(&game); }
    float margin() { return (canvas() - 1280) * .5f; }
    void setSize(int w, int h) {
        width = w;
        height = h;
        fitDisplay = true;
        pact_game_set_display_size(&game, width, height);
    }
    void viewMenu() {
        // Snapshots skip wall time between deliberate menu choices. Advance
        // just the confirmation guard, leaving the captured scene unchanged.
        if (!game.inCombat()) {
            game.advanceDecisionClock(0);
            game.advanceDecisionClock(.1f);
            game.advanceDecisionClock(.1f);
        }
    }
    void click(const Button &button) {
        const float u = (button.x + margin() + button.w * .5f) / canvas();
        const float v = (button.y + button.h * .5f) / 800;
        require(pact_game_is_button(&game, u, v), "No target for " + button.name);
        viewMenu();
        pact_game_event(&game, "click", u, v);
    }
    void tap(Action action, int index = 0, bool enabled = true) {
        game.render();
        auto it = std::find_if(game.buttons.begin(), game.buttons.end(),
                               [&](const Button &b) { return b.action == action && b.index == index; });
        require(it != game.buttons.end(), "Missing action: " + std::to_string(int(action)));
        require(it->enabled == enabled, "Unexpected button state: " + it->name);
        click(*it);
    }
    void capture(const std::string &name) {
        constexpr auto allowed = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ-_";
        require(!name.empty() && name.find_first_not_of(allowed) == std::string::npos,
                "Invalid name for a snapshot: " + name);
        labels.clear();
        tracing = true;
        game.render();
        tracing = false;
        const auto &v = game.draw.vertices;
        require(!v.empty() && v.size() % 3 == 0, name + ": empty or incomplete triangle list");
        require(!labels.empty(), name + ": no visible text");
        const int logicalWidth = canvas();
        require(logicalWidth >= 1280 && logicalWidth <= 2368 && logicalWidth % 2 == 0 &&
                    pact_game_height(&game) == 800,
                name + ": invalid canvas");
        for (auto &p : v)
            require(std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) && std::abs(p.x) < 1e6f &&
                        std::abs(p.y) < 1e6f && std::abs(p.z) < 1e6f,
                    "Non-finite or invalid vertex");
        const auto base = out / name;
        std::ofstream info;
        if (out != "-") {
            auto log = base;
            log += ".tsv";
            info.open(log);
            require(bool(info), "Could not open layout file");
            info << "kind\tx0\ty0\tx1\ty1\tsize\ttext\n";
        }
        auto issue = [&](const std::string &description) {
            std::cerr << name << ": " << description << '\n';
            ++warnings;
        };
        // The paint trace precedes the final wide-screen projection. Measure
        // the submitted vertices afterwards, exactly as the host sees them.
        for (size_t i = 0; i < labels.size(); ++i) {
            auto &l = labels[i];
            require(l.first + l.count <= v.size(), name + ": incomplete glyph data");
            for (size_t k = l.first; k < l.first + l.count; ++k) {
                const float x = v[k].x * logicalWidth / 1280.f;
                l.x0 = std::min(l.x0, x);
                l.y0 = std::min(l.y0, v[k].y);
                l.x1 = std::max(l.x1, x);
                l.y1 = std::max(l.y1, v[k].y);
            }
            if (info.is_open())
                info << "text\t" << l.x0 << '\t' << l.y0 << '\t' << l.x1 << '\t' << l.y1 << '\t' << l.size
                     << '\t' << l.text << '\n';
            if (!l.missing.empty())
                issue("missing glyph [" + l.missing + "] in " + l.text);
            size_t firstChar = 0;
            if (game.draw.japanese && !l.text.empty() &&
                art::prohibitedLineStart(art::nextChar(l.text, firstChar)))
                issue("prohibited character at line start in " + l.text);
            if (l.size < minText)
                issue("small text " + std::to_string(l.size) + ": " + l.text);
            if (l.x0 < -.5f || l.y0 < -.5f || l.x1 > logicalWidth + .5f || l.y1 > 800.5f)
                issue("clipped text: " + l.text);
            for (size_t j = 0; j < i; ++j) {
                const auto &a = labels[j];
                if (l.text != a.text && std::min(l.x1, a.x1) - std::max(l.x0, a.x0) > 2 &&
                    std::min(l.y1, a.y1) - std::max(l.y0, a.y0) > 2)
                    issue("possible text overlap: " + a.text + " / " + l.text);
            }
        }
        auto buttons = game.buttons;
        for (auto &b : buttons)
            b.x += margin();
        for (size_t i = 0; i < buttons.size(); ++i) {
            const auto &b = buttons[i];
            const std::string caption = game.draw.japanese ? localJapanese(b.name) : b.name;
            if (info.is_open())
                info << (b.enabled ? "button" : "disabled") << '\t' << b.x << '\t' << b.y << '\t' << b.x + b.w
                     << '\t' << b.y + b.h << "\t" << i << "\t" << caption << '\n';
            if (b.w <= 0 || b.h <= 0 || b.x < 0 || b.y < 0 || b.x + b.w > logicalWidth || b.y + b.h > 800)
                issue("invalid button: " + std::to_string(i));
            const float u = (b.x + b.w / 2) / logicalWidth, t = (b.y + b.h / 2) / 800;
            if (!pact_game_is_button(&game, u, t) || game.hit(game.arenaX(u), t * 800) != int(i))
                issue("button center obscured: " + std::to_string(i));
            // Use the same call and UTF-8 buffer size as the iOS accessibility bridge.
            char label[1024]{};
            float x = 0, y = 0, w = 0, h = 0;
            bool exposed = pact_game_button(&game, uint32_t(i), &x, &y, &w, &h, label, sizeof(label));
            if (exposed != b.enabled ||
                (exposed && (caption != label || x != b.x || y != b.y || w != b.w || h != b.h)))
                issue("incorrect accessibility entry: " + std::to_string(i) + " " + caption);
            for (const auto &l : labels) {
                const bool intersects = std::min(l.x1, b.x + b.w) - std::max(l.x0, b.x) > 2 &&
                                        std::min(l.y1, b.y + b.h) - std::max(l.y0, b.y) > 2;
                if (intersects &&
                    (l.x0 < b.x - 2 || l.y0 < b.y - 2 || l.x1 > b.x + b.w + 2 || l.y1 > b.y + b.h + 2))
                    issue("text crosses button " + std::to_string(i) + ": " + l.text);
            }
            for (size_t j = 0; j < i; ++j) {
                const auto &a = buttons[j];
                if (a.enabled && b.enabled &&
                    caption == (game.draw.japanese ? localJapanese(a.name) : a.name))
                    issue("duplicate accessibility label: " + caption);
                if (std::min(a.x + a.w, b.x + b.w) - std::max(a.x, b.x) > .1f &&
                    std::min(a.y + a.h, b.y + b.h) - std::max(a.y, b.y) > .1f)
                    issue("overlapping buttons: " + a.name + " / " + b.name);
            }
        }
        if (info.is_open()) {
            info.close();
            require(bool(info), name + ": could not write layout file");
        }
        if (images) {
            Raster raster((fitDisplay ? logicalWidth : width) * samples,
                          (fitDisplay ? 800 : height) * samples, srgb);
            raster.draw(v);
            raster.resolve(samples);
            if (fitDisplay)
                raster.present(width, height);
            raster.save(base);
        }
        ++shots;
        if (!quiet)
            std::cout << name << ": " << v.size() / 3 << " triangles, " << labels.size() << " labels, "
                      << game.buttons.size() << " buttons\n";
    }
    // Use the real update/event path but never open an audio device.
    void tick(int n) {
        const bool muted = game.mutedAudio;
        game.mutedAudio = true;
        while (n > 0) {
            const int batch = std::min(12, n);
            game.update(batch / 120.f);
            n -= batch;
        }
        game.mutedAudio = muted;
        game.dirty = true;
    }
    void start(Mode m) {
        game.run = std::make_unique<Simulation>(m, seed, static_cast<Difficulty>(game.level),
                                                m == Mode::FirstContact ? Airframe::Vanguard
                                                                        : static_cast<Airframe>(game.ship));
        game.demo = game.readOnlyRun = game.suspended = false;
        game.selected = game.director = 0;
        game.silenceInputs();
        game.hoverX = game.hoverY = -1;
        game.pressTime = -1;
        game.clock = 0;
        game.enter(Screen::Run);
    }
    void fixture(const std::string &cmd, int stage, int offer) {
        start(Mode::Expedition);
        auto &sim = *game.run;
        sim.stage = stage;
        if (cmd == "route")
            return;
        if (cmd == "shop") {
            game.use(Action::Shop);
            return;
        }
        require(sim.choose(1), "Could not select route");
        if (cmd == "offers")
            return;
        sim.wave = cmd == "wave" || cmd == "upgrade" ? 0 : 2;
        require(sim.choose(offer), "Could not select contract");
        if (cmd == "renegotiate" || cmd == "notice")
            sim.enemies.at(0).hp *= .61f;
        const int frames = cmd == "upgrade" ? 18000 : cmd == "notice" || cmd == "renegotiate" ? 174 : 540;
        for (int i = 0; i < frames && sim.phase == Phase::Combat; ++i)
            sim.step(1.f / 120, demoInput(sim));
        game.clock = sim.time;
        if (cmd == "renegotiate")
            require(sim.requestParley(), "Could not renegotiate");
        if (cmd == "upgrade")
            require(sim.phase == Phase::Upgrade, "Pilot could not reach refit for this seed");
        game.phaseChange();
    }
    void contact(const std::string &cmd, int offer) {
        start(Mode::FirstContact);
        auto &sim = *game.run;
        require(sim.choose(offer), "Could not sign");
        const bool result = cmd == "win" || cmd == "loss";
        const int count = result ? 24000 : cmd == "parley-ui" ? 990 : 720;
        for (int i = 0; i < count; ++i) {
            if (sim.phase == Phase::Parley)
                sim.cancelParley();
            if (sim.phase != Phase::Combat)
                break;
            Input idle;
            idle.shoot = false;
            sim.step(1.f / 120, cmd == "loss" ? idle : demoInput(sim));
        }
        if (cmd == "parley-ui")
            require(sim.requestParley(), "Could not open initial negotiation");
        if (result)
            require(sim.phase == (cmd == "win" ? Phase::Won : Phase::Dead),
                    "Pilot did not reach requested result");
        game.clock = sim.time;
        game.phaseChange();
    }
    // Run every encounter in order without editing stage, health, resources,
    // shots or timers. Use the same movement and purchase rules as the demo.
    void journey(const std::string &prefix) {
        start(Mode::Expedition);
        auto &sim = *game.run;
        int last = -1;
        for (int i = 0; i < 240000; ++i) {
            if (sim.phase == Phase::Dead || sim.phase == Phase::Won) {
                capture(prefix + "result");
                return;
            }
            if (sim.phase == Phase::Combat) {
                if (sim.wave == 2 && sim.stage != last && sim.waveTime >= 4.5f) {
                    last = sim.stage;
                    capture(prefix + "boss-" + std::to_string(last + 1));
                }
                sim.step(1.f / 120, demoInput(sim));
                game.clock = sim.time;
                if (sim.phase == Phase::Combat)
                    continue;
            } else {
                require(advanceDemoMenu(sim), "Pilot could not continue this expedition");
            }
            game.phaseChange();
        }
        throw std::runtime_error("Expedition exceeded the 240000 tick preview budget");
    }
    void gallery(const std::string &prefix) {
        auto shot = [&](const std::string &state) {
            handle(state);
            auto name = state;
            std::replace(name.begin(), name.end(), ':', '-');
            capture(prefix + name);
        };
        handle("fresh");
        shot("title");
        game.unreadablePilot = true;
        capture(prefix + "inaccessible-storage");
        game.unreadablePilot = false;
        game.unreadableCheckpoint = true;
        capture(prefix + "unreadable-expedition");
        game.enter(Screen::Replace);
        capture(prefix + "damaged-replace");
        game.unreadableCheckpoint = false;
        game.enter(Screen::Title);
        game.profileResult = PilotWrite::Failed;
        capture(prefix + "failed-profile");
        game.profileResult = PilotWrite::Saved;
        shot("settings");
        shot("sound");
        game.cue = 6;
        game.variation = 3;
        game.effectIndex = 4;
        capture(prefix + "sound-choir");
        game.cue = game.effectIndex = game.variation = 0;
        handle("back");
        game.enter(Screen::Quit);
        capture(prefix + "quit");
        game.enter(Screen::Settings);
        shot("privacy");
        shot("credits");
        handle("back");
        shot("privacy-link");
        pact_game_set_privacy_link_enabled(&game, false);
        handle("back");
        game.use(Action::Tips);
        game.use(Action::Sound);
        game.use(Action::Aim);
        capture(prefix + "settings-alt");
        game.use(Action::Tips);
        game.use(Action::Sound);
        handle("back");
        handle("help");
        capture(prefix + "help-alt");
        game.use(Action::Aim);
        capture(prefix + "help");
        shot("hangar");
        for (auto variant : {"gauntlet", "classic", "training"}) {
            game.use(Action::Mode);
            game.use(Action::Kit);
            game.use(Action::Difficulty);
            capture(prefix + "hangar-" + variant);
        }
        game.use(Action::Mode);
        shot("route");
        shot("shop");
        game.use(Action::Repair);
        capture(prefix + "repair-info");
        for (auto key : {"cards", "terms", "battle", "pause", "abandon"})
            shot(key);
        handle("back");
        handle("back");
        capture(prefix + "countdown");
        tick(192);
        shot("breach");
        shot("parley-ui");
        handle("terms");
        capture(prefix + "terms-unchanged");
        handle("back");
        handle("right");
        capture(prefix + "amend-first");
        for (auto key : {"win", "loss", "training", "wave", "upgrade"})
            shot(key);
        for (int stage = 1; stage <= 6; ++stage) {
            const auto s = std::to_string(stage);
            shot("offers:" + s);
            shot("boss:" + s);
        }
        shot("notice:2");
        for (auto key : {"1:0", "1:1", "1:2", "2:0", "2:1", "2:2", "3:0"}) {
            const auto state = std::string("renegotiate:") + key;
            handle(state);
            game.event("right", 0, 0);
            capture(prefix + "amend-" + game.run->pactId);
            if (game.run->pactId == "sanctuary") {
                handle("right");
                capture(prefix + "amend-sanctuary-right");
            }
            if (game.run->pactId == "glass") {
                game.run->p.energy = 100;
                capture(prefix + "amend-glass-funded");
            }
        }
        handle("wave");
        game.demo = game.readOnlyRun = true;
        capture(prefix + "demo-battle");
        handle("route");
        game.demo = game.readOnlyRun = true;
        capture(prefix + "demo-route");
        handle("route");
        handle("bookmark");
        handle("pause");
        capture(prefix + "expedition-paused");
        handle("title");
        capture(prefix + "continue");
        handle("hangar");
        game.use(Action::Launch);
        capture(prefix + "replace");
        handle("fresh");
    }
    void audit(const std::string &prefix = {}) {
        const bool oldQuiet = quiet;
        const int before = shots;
        quiet = true;
        for (auto locale : {"ja", "en"}) {
            for (auto device : {"keyboard", "touch", "pad"}) {
                for (bool big : {false, true}) {
                    handle(locale);
                    handle(device);
                    game.largeText = big;
                    game.draw.lowEffects = big;
                    game.leftHanded = big;
                    gallery(prefix + locale + "-" + device + (big ? "-large-" : "-"));
                }
            }
        }
        quiet = oldQuiet;
        std::cout << "Inspected " << shots - before << " layouts. Total warnings: " << warnings << '\n';
    }
    void walkthrough();
    void wideAudit();
    void trial(const std::string &cmd, int boss, int offer);
    void trialChecks();
    void handle(const std::string &token) {
        require(!token.empty(), "Empty preview command");
        if (token.front() == '@')
            return capture(token.substr(1));
        const auto split = token.find(':');
        const auto cmd = token.substr(0, split);
        if (cmd == "accept" || cmd == "tap" || cmd == "click")
            viewMenu();
        const auto tail = split == std::string::npos ? std::string{} : token.substr(split + 1);
        const auto sep = tail.find(':');
        const auto x = tail.substr(0, sep);
        const auto y = sep == std::string::npos ? std::string{} : tail.substr(sep + 1);
        if (cmd == "gallery")
            gallery(tail);
        else if (cmd == "journey")
            journey(tail.empty() ? "flight-" : tail);
        else if (cmd == "audit")
            audit();
        else if (cmd == "wide-audit")
            wideAudit();
        else if (cmd == "trial-audit")
            trialChecks();
        else if (cmd == "walkthrough")
            walkthrough();
        else if (cmd == "quiet")
            quiet = true;
        else if (cmd == "mintext")
            minText = float(integer(x, 0, 200));
        else if (cmd == "ja" || cmd == "en") {
            game.draw.japanese = cmd == "ja";
            game.dirty = true;
        } else if (cmd == "seed")
            seed = tail;
        else if (cmd == "size") {
            const auto sep = tail.find_first_of("xX");
            require(sep != std::string::npos, "Display size must be WIDTHxHEIGHT");
            setSize(integer(tail.substr(0, sep), 1, 8192), integer(tail.substr(sep + 1), 1, 8192));
        } else if (cmd == "width") {
            width = integer(x, 320, 3840);
            height = (width * 800 + canvas() / 2) / canvas();
            fitDisplay = false;
        } else if (cmd == "ssaa")
            samples = integer(x, 1, 3);
        else if (cmd == "srgb")
            srgb = true;
        else if (cmd == "strict")
            strict = true;
        else if (cmd == "layout")
            images = false;
        else if (cmd == "large" || cmd == "low" || cmd == "mirror" || cmd == "hints" || cmd == "auto") {
            const bool on = x.empty() || integer(x, 0, 1);
            if (cmd == "large")
                game.largeText = on;
            if (cmd == "low")
                game.draw.lowEffects = on;
            if (cmd == "mirror")
                game.leftHanded = on;
            if (cmd == "hints")
                game.hints = on;
            if (cmd == "auto")
                game.automatic = on;
            game.dirty = true;
        } else if (cmd == "ship" || cmd == "level") {
            (cmd == "ship" ? game.ship : game.level) = integer(x, 0, 2);
            game.dirty = true;
        } else if (cmd == "selected") {
            require(game.screen == Screen::Run && game.run &&
                        game.selected == integer(x, 0, int(game.run->choices.size()) - 1),
                    "Unexpected card selection, expected " + x);
        } else if (cmd == "expect") {
            static constexpr const char *screens[]{"title",   "hangar",  "run",     "help",    "pause",
                                                   "shop",    "terms",   "breach",  "abandon", "settings",
                                                   "replace", "privacy", "credits", "trials", "sound", "quit"};
            static constexpr const char *phases[]{"route",  "pact", "combat", "upgrade",
                                                  "parley", "won",  "dead"};
            std::string actual = screens[int(game.screen)];
            if (game.screen == Screen::Run && game.run && x != "run")
                actual = phases[int(game.run->phase)];
            require(x == actual, "Expected " + x + ", saw " + actual);
        } else if (cmd == "bookmark") {
            require(game.manualExpedition(), "bookmark requires an expedition");
            game.savedRun = std::make_unique<Simulation>(*game.run);
            game.dirty = true;
        } else if (cmd == "title" || cmd == "fresh") {
            if (cmd == "fresh") {
                game.savedRun.reset();
                game.best = game.lastRecord = 0;
                game.records.fill(0);
                game.seals.fill(0);
                game.trialBoss = 0;
                game.earnedSeal = false;
            }
            game.run.reset();
            game.demo = game.readOnlyRun = game.suspended = false;
            game.clock = 0;
            game.hoverX = game.hoverY = -1;
            game.pressTime = -1;
            game.enter(Screen::Title);
        } else if (cmd == "hangar")
            game.use(Action::Campaign);
        else if (cmd == "settings")
            game.use(Action::Settings);
        else if (cmd == "privacy" || cmd == "privacy-link") {
            pact_game_set_privacy_link_enabled(&game, cmd == "privacy-link");
            game.use(Action::Privacy);
        } else if (cmd == "credits")
            game.use(Action::Credits);
        else if (cmd == "sound")
            game.use(Action::SoundRoom);
        else if (cmd == "help")
            game.use(Action::Help);
        else if (cmd == "training")
            start(Mode::Training);
        else if (cmd == "breach") {
            require(game.inCombat(), "breach requires active combat");
            game.event("pact", 0, 0);
        } else if (cmd == "abandon") {
            require(game.screen == Screen::Pause, "abandon requires a paused game");
            game.use(Action::End);
        } else if (cmd == "terms") {
            if (!game.run || game.run->mode != Mode::FirstContact ||
                (game.run->phase != Phase::Pact && game.run->phase != Phase::Parley))
                start(Mode::FirstContact);
            game.use(Action::Edit);
        } else if (cmd == "cards")
            start(Mode::FirstContact);
        else if (cmd == "battle" || cmd == "parley-ui" || cmd == "win" || cmd == "loss")
            contact(cmd, x.empty() ? 0 : integer(x, 0, 2));
        else if (cmd == "trials" || cmd == "trial-cards" || cmd == "trial-battle" || cmd == "trial-win" ||
                 cmd == "trial-loss")
            trial(cmd, x.empty() ? 0 : integer(x, 1, 6) - 1, y.empty() ? -1 : integer(y, 0, 2));
        else if (cmd == "boss" || cmd == "offers" || cmd == "route" || cmd == "wave" ||
                 cmd == "renegotiate" || cmd == "notice" || cmd == "upgrade" || cmd == "shop")
            fixture(cmd, x.empty() ? 0 : integer(x, 1, 6) - 1, y.empty() ? 1 : integer(y, 0, 2));
        else if (cmd == "ticks" || cmd == "seconds") {
            const float n = cmd == "ticks" ? float(integer(x, 0, 36000)) : number(x) * 120;
            require(n >= 0 && n <= 36000, "Use a duration between 0 and 300 seconds");
            tick(int(n + .5f));
        } else if (cmd == "click" || cmd == "aim") {
            game.event(cmd, number(x) / canvas(), number(y) / 800);
        } else if (cmd == "tap") {
            const auto view = pact::fitViewport(width, height, canvas(), 800);
            const float u = view.u(number(x)), v = view.v(number(y));
            if (u >= 0 && u <= 1 && v >= 0 && v <= 1)
                game.event("click", u, v);
        } else if (cmd == "button") {
            game.render();
            click(game.buttons.at(integer(x, 0, int(game.buttons.size()) - 1)));
        } else {
            game.event(cmd, x.empty() ? 0 : number(x), y.empty() ? 0 : number(y));
        }
    }
};
#include "preview/trials.inl"
#include "preview/walkthrough.inl"
} // namespace preview

int main(int argc, char **argv) {
    if (argc < 2 || std::string_view(argv[1]) == "--help") {
        std::cout
            << "pact_premium_preview OUT_DIR ja title @title cards @cards button:3 ticks:120 @fight\n"
               "pact_premium_preview - strict walkthrough audit wide-audit\n"
               "Fixtures: fresh title hangar help settings privacy privacy-link credits\n"
               "          cards terms battle parley-ui win loss training\n"
               "          trials:N trial-cards:N trial-battle:N trial-win:N[:offer] trial-loss:N "
               "trial-audit\n"
               "          route shop offers:N wave:N upgrade boss:N notice:N renegotiate:N[:offer]\n"
               "          (sector 1-6, offer 0-2). Use gallery, audit or journey for batches.\n"
               "Controls: touch pad keyboard click:x:y aim:x:y button:N ticks:N seconds:N expect:state\n"
               "Options: ja en large low mirror hints:0 auto:0 level:N ship:N seed:STR width:N ssaa:2 srgb\n"
               "         size:2400x1080 tap:x:y mintext:N layout quiet\n"
               "Use - for no files, strict to fail on layout warnings. Click coordinates are logical "
               "pixels, tap coordinates are output pixels.\n";
        return argc < 2 ? 2 : 0;
    }
    try {
#if defined(_WIN32)
        preview::require(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)), "COM failed");
#endif
        preview::Runner run(argv[1]);
        for (int i = 2; i < argc; ++i)
            run.handle(argv[i]);
        if (!run.shots)
            run.capture("preview");
#if defined(_WIN32)
        CoUninitialize();
#endif
        return run.strict && run.warnings ? 1 : 0;
    } catch (const std::exception &e) {
        std::cerr << "Preview error: " << e.what() << '\n';
        return 2;
    }
}
