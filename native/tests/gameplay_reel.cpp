// Offline capture of one deterministic expedition. One pass scouts the run and
// records audio events. Another plays the same inputs and renders only the cuts.
// No screen recording, profile, network, or changes to the production simulation.
#include "../game/pact_game.cpp"
#include "../audio/mixer.h"
#include "flight_vulkan.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <io.h>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace reel {
constexpr int fps = 60, rate = 48000, samples = rate / fps, width = 1920, height = 1080;
enum Scene {
    Notary,
    Pact,
    Foundry,
    Upgrade,
    Choir,
    Parley,
    Moved,
    Sovereign,
    Leviathan,
    Weaver,
    Unwritten,
    Win,
    Title,
    Count,
    Skip
};
constexpr const char *names[Count]{"notary",    "sign",      "squadron",  "upgrade",   "choir",
                                   "amend",     "sanctuary", "sovereign", "leviathan", "weaver",
                                   "unwritten", "clear",     "title"};
constexpr int cues[Count]{4, 2, 5, 2, 6, 6, 6, 8, 10, 12, 14, 15, 0};

void require(bool ok, const std::string &why) {
    if (!ok)
        throw std::runtime_error(why);
}

// Cut on four-beat bars, rounded to the nearest video frame.
int bars(Scene scene, int count = 1) {
    const int bpm = Audio::trackBpm(cues[scene]);
    require(bpm > 0, "score is missing a tempo");
    return (fps * 240 * count + bpm / 2) / bpm;
}

struct Moment {
    MixState audio;
    int hostile = 0, fighters = 0, score = 0;
    bool visible = false, moving = false, beam = false;
    float time = 0;
    bool has(Effect effect) const { return (audio.effects & unsigned(effect)) != 0; }
};

// Use the same audio snapshot as the live device. The cue is checked against
// the edit, and the previous boss phase carries through the clear interval.
Moment sample(const PactGame &game, Scene scene, unsigned effects, int lastBossPhase) {
    Moment m;
    m.audio = Audio::scene(game.run.get(), false, cues[scene], lastBossPhase);
    require(m.audio.cue == cues[scene], std::string("score cue changed in ") + names[scene]);
    require(m.audio.effects == effects, "pending game sounds missing from the transport");
    m.audio.master = game.volume[0] * .1f;
    m.audio.music = game.volume[1] * .1f;
    m.audio.sfx = game.volume[2] * .1f;
    if (!game.run)
        return m;
    const auto &w = *game.run;
    m.score = w.score;
    m.time = w.time;
    m.visible = w.p.x > 84 && w.p.x < 1196 && w.p.y > 144 && w.p.y < 650;
    m.moving = std::hypot(w.p.vx, w.p.vy) > 120;
    for (const auto &b : w.bullets)
        m.hostile += b.hostile && b.life > 0 && b.x > 28 && b.x < 1252 && b.y > 110 && b.y < 690;
    for (const auto &e : w.enemies)
        m.fighters += e.hp > 0 && e.spawn <= 0;
    m.beam =
        std::any_of(w.lasers.begin(), w.lasers.end(), [](const Laser &l) { return l.active || l.time > 0; });
    return m;
}

// The deck is operated with ordinary navigation keys. For the second boss,
// actually open the amendment, move the sanctuary and resume the same fight.
template <typename Record> void expedition(Record record, bool japanese) {
    PactGame g;
    pact_game_configure(&g, nullptr, japanese ? "ja" : "en");
    pact_game_set_display_size(&g, width, height);
    g.use(Action::Campaign);
    g.use(Action::Launch);
    g.run = std::make_unique<Simulation>(Mode::Expedition, "NEMESIS");
    auto &w = *g.run;
    std::array<int, Count> counts{};
    auto frame = [&](Scene scene) {
        g.dirty = true;
        if (scene != Skip)
            record(g, scene, counts[scene]++, g.run ? g.run->soundEvents : 0u);
        if (g.run)
            g.run->soundEvents = 0;
    };
    auto hold = [&](Scene scene, int length, int choice = -1) {
        for (int i = 0; i < length; ++i) {
            for (int step = 1; step <= choice; ++step)
                if (i == length * step / (2 * (choice + 1)))
                    pact_game_event(&g, "right", 0, 0);
            if (choice >= 0 && i == length * 3 / 4)
                pact_game_event(&g, "down", 0, 0);
            g.advanceDecisionClock(1.f / fps);
            g.clock += 1.f / fps;
            frame(scene);
        }
        if (choice >= 0) {
            require(g.run && g.selected == choice && g.run->canChoose(choice),
                    "signing key did not select its offer");
            auto phase = g.run->phase;
            pact_game_event(&g, "accept", 0, 0);
            require(phase != g.run->phase, "menu confirmation was ignored");
        }
    };
    constexpr Scene bosses[]{Notary, Choir, Sovereign, Leviathan, Weaver, Unwritten};
    for (int n = 0; n < 120000; ++n) {
        require(g.profile.empty() && !g.demo && !g.xr && !g.readOnlyRun, "capture left isolated run");
        if (w.phase == Phase::Combat) {
            if (w.stage == 1 && w.canParley() && w.parleyNotice < 1.25f) {
                require(w.pactId == "sanctuary" && w.zone().x == 640, "expected the central sanctuary");
                pact_game_event(&g, "parley", 0, 0);
                require(w.phase == Phase::Parley, "parley key was ignored");
                const float t = w.time;
                hold(Parley, bars(Parley, 2), 1);
                require(w.phase == Phase::Combat && w.zone().x == 320 && w.time == t,
                        "amendment did not move the circle in place");
                continue;
            }
            constexpr float dt = 1.f / (2 * fps);
            for (int i = 0; i < 2 && w.phase == Phase::Combat; ++i) {
                w.step(dt, demoInput(w));
                g.clock += dt;
            }
            if (w.phase == Phase::Combat) {
                require(w.stage >= 0 && w.stage < int(sectors.size()), "unexpected sector");
                Scene s = Skip;
                if (w.wave == 2)
                    s = (w.stage == 1 && w.revision > 1) ? Moved : bosses[w.stage];
                else if (w.stage == 1 && w.wave == 0)
                    s = Foundry;
                frame(s);
            } else
                g.phaseChange();
        } else if (w.phase == Phase::Won) {
            require(w.encounters == 18 && w.bossKills == 6, "incomplete expedition");
            hold(Win, bars(Win));
            g.use(Action::Home);
            hold(Title, bars(Title));
            return;
        } else if (w.stage == 1 && w.phase == Phase::Pact) {
            hold(Pact, bars(Pact), demoChoice(w));
        } else if (w.stage == 1 && w.wave == 1 && w.phase == Phase::Upgrade) {
            hold(Upgrade, bars(Upgrade), demoChoice(w));
        } else {
            require(w.phase != Phase::Dead && advanceDemoMenu(w), "pilot failed to finish expedition");
            g.phaseChange();
            // These other menus are outside the selected excerpts.
            frame(Skip);
        }
    }
    throw std::runtime_error("simulation did not finish");
}

struct Clip {
    Scene scene;
    int first, frames;
    int stop() const { return first + frames; }
};
struct Edit {
    std::array<std::vector<Moment>, Count> source;
    std::vector<Clip> clips;
    int frames = 0;

    void cut(Scene s, int first, int n) {
        require(n > 0 && first >= 0 && first + n <= int(source[s].size()),
                std::string("source too short for ") + names[s]);
        if (!clips.empty()) {
            const auto &a = clips.back();
            require(a.scene < s || (a.scene == s && first >= a.stop()), "edit is out of order");
        }
        clips.push_back({s, first, n});
        frames += n;
    }

    // Prefer a complete warning -> beam -> dodge, a well-timed reflection,
    // and the pilot in view. No scripted hits or extra visual effects.
    void action(Scene s, int length, int begin = 0, int tail = 0) {
        auto &v = source[s];
        int best = -1, rank = -1;
        for (int i = begin; i + length + tail <= int(v.size()); i += 2) {
            int screen = 0, lasers = 0, strike = 0, dash = 0, nova = 0, kills = 0, damage = 0;
            for (int j = 0; j < length; ++j) {
                auto &m = v[i + j];
                screen += std::min(m.hostile, 60) + 8 * m.visible + 5 * m.moving + 3 * m.fighters;
                if (j < 12 || j > length - 25)
                    continue;
                lasers += m.has(Effect::Laser) && j > 76;
                strike += m.has(Effect::Perfect);
                dash += m.has(Effect::Dash);
                nova += m.has(Effect::Nova);
                kills += m.has(Effect::Kill);
                damage += m.has(Effect::Hurt);
            }
            const int opening = s == Notary ? std::min(v[i].hostile, 45) + 15 * std::min(strike, 2) : 0;
            const int weight = opening + screen / length + 34 * std::min(lasers, 1) +
                               25 * std::min(strike, 1) + 10 * std::min(dash, 1) + 11 * std::min(nova, 1) +
                               3 * kills - 18 * damage - 25 * v[i].beam;
            if (weight > rank) {
                best = i;
                rank = weight;
            }
        }
        cut(s, best, length);
    }

    Edit() {
        expedition(
            [&](PactGame &g, Scene s, int, unsigned fx) {
                auto &v = source[s];
                const int last = v.empty() ? 0 : v.back().audio.bossPhase;
                v.push_back(sample(g, s, fx, last));
            },
            true);
        action(Notary, bars(Notary, 2));
        cut(Pact, 0, bars(Pact));
        // Let the signature ring, then show the counterattack and the next formation.
        const int intro = bars(Foundry) / 2;
        cut(Foundry, 0, intro);
        const int half = int(source[Foundry].size()) / 2;
        action(Foundry, bars(Foundry, 3) - bars(Foundry) - intro, intro, half);
        action(Foundry, bars(Foundry), half);
        cut(Upgrade, 0, bars(Upgrade));
        cut(Choir, 0, bars(Choir));
        cut(Choir, int(source[Choir].size()) - bars(Choir, 2), bars(Choir, 2));
        cut(Parley, 0, bars(Parley, 2));
        cut(Moved, 0, bars(Moved, 2));
        action(Sovereign, bars(Sovereign, 2), 0, 140);
        action(Leviathan, bars(Leviathan, 2), 0, 112);
        action(Weaver, bars(Weaver, 2));
        // Preserve the full last attack and its unbroken cadence through the kill.
        cut(Unwritten, int(source[Unwritten].size()) - bars(Unwritten, 4), bars(Unwritten, 4));
        cut(Win, 0, bars(Win));
        cut(Title, 0, bars(Title));
        require(frames >= 30 * fps && frames <= 50 * fps, "duration outside expected range");
        struct CueCheck {
            Scene scene;
            Effect effect;
        };
        for (auto check : {CueCheck{Foundry, Effect::Signed}, CueCheck{Choir, Effect::Upgrade},
                           CueCheck{Moved, Effect::Amend}, CueCheck{Win, Effect::Victory}})
            require(source[check.scene].front().has(check.effect),
                    std::string("missing sync event at ") + names[check.scene]);
    }
    void describe() const {
        int offset = 0;
        std::cout << "clip\tframe\tlength\tcue\tsource\tavailable\tplaytime\tscore\tbullets\tlaser\tperfect\t"
                     "nova\tdash\tdamage\tsigned\tupgrade\tamended\tvictory\ttrack\n";
        for (auto c : clips) {
            auto &v = source[c.scene];
            auto &start = v[c.first];
            std::cout << names[c.scene] << '\t' << offset << '\t' << c.frames << '\t' << start.audio.cue
                      << '\t' << c.first << '\t' << v.size() << '\t' << std::fixed << std::setprecision(2)
                      << start.time << '\t' << start.score;
            int bullets = 0;
            for (int i = c.first; i < c.stop(); ++i)
                bullets = std::max(bullets, v[i].hostile);
            std::cout << '\t' << bullets;
            for (Effect e : {Effect::Laser, Effect::Perfect, Effect::Nova, Effect::Dash, Effect::Hurt,
                             Effect::Signed, Effect::Upgrade, Effect::Amend, Effect::Victory}) {
                std::cout << '\t';
                const char *separator = "";
                for (int i = c.first; i < c.stop(); ++i)
                    if (v[i].has(e)) {
                        std::cout << separator << i - c.first;
                        separator = ",";
                    }
            }
            std::cout << '\t' << Audio::trackName(start.audio.cue) << '\n';
            offset += c.frames;
        }
    }
    void mix(const std::filesystem::path &path) const {
        Mixer mixer;
        std::ofstream file(path, std::ios::binary);
        std::array<std::int16_t, samples * 2> pcm;
        int peak = 0;
        unsigned total = 0;
        for (auto c : clips) {
            for (int i = c.first; i < c.stop(); ++i) {
                mixer.render(pcm.data(), samples, rate, source[c.scene][i].audio);
                file.write(reinterpret_cast<const char *>(pcm.data()), sizeof(pcm));
                total += samples;
                for (auto v : pcm)
                    peak = std::max(peak, std::abs(int(v)));
            }
        }
        file.close();
        require(file.good() && peak > 1000 && peak < 32767 && total == frames * samples,
                "empty, incomplete or clipped mix");
        std::cerr << total << " stereo frames at " << rate << " Hz, peak " << peak << '\n';
    }

    void render(bool japanese) const {
        require(!_isatty(_fileno(stdout)) && _setmode(_fileno(stdout), _O_BINARY) != -1,
                "pipe raw frames to an encoder");
        flight::Offscreen gpu;
        size_t index = 0;
        int emitted = 0;
        expedition(
            [&](PactGame &g, Scene s, int f, unsigned fx) {
                if (index == clips.size())
                    return;
                auto &c = clips[index];
                if (s != c.scene || f < c.first)
                    return;
                const auto &m = source[s].at(f);
                require(f < c.stop() && m.audio.effects == fx && (!g.run || g.run->score == m.score),
                        "capture diverged from the recorded input");
                if (!emitted) {
                    gpu.init(pact_game_width(&g), pact_game_height(&g), true);
                    require(gpu.outWidth == width && gpu.outHeight == height && gpu.samples == 4,
                            "this capture requires 1920x1080 and 4x MSAA");
                    std::cerr << gpu.properties.deviceName << " / " << gpu.width << 'x' << gpu.height
                              << " 4x MSAA\n";
                }
                if (f == c.first)
                    std::cerr << emitted << " / " << frames << "  " << names[s] << '\n';
                uint32_t count = 0;
                const auto *vertices = pact_game_vertices(&g, &count);
                require(vertices && count && count % 3 == 0, "empty geometry");
                gpu.draw(vertices, count, true);
                const auto bytes = width * height * 4;
                require(gpu.bgra() && std::fwrite(gpu.bgra(), 1, bytes, stdout) == bytes,
                        "encoder disconnected");
                ++emitted;
                if (f + 1 == c.stop())
                    ++index;
            },
            japanese);
        require(emitted == frames && index == clips.size() && std::fflush(stdout) == 0, "lost frames");
    }
};
} // namespace reel

int wmain(int argc, wchar_t **argv) try {
    const std::wstring mode = argc > 1 ? argv[1] : L"";
    if (argc == 2 && mode == L"--list")
        reel::Edit{}.describe();
    else if (argc == 3 && mode == L"--mix")
        reel::Edit{}.mix(argv[2]);
    else if (argc == 3 && mode == L"--frames" &&
             (std::wstring(argv[2]) == L"ja" || std::wstring(argv[2]) == L"en"))
        reel::Edit{}.render(std::wstring(argv[2]) == L"ja");
    else
        throw std::runtime_error("Use --list, --mix FILE.s16le or --frames ja|en");
    return 0;
} catch (const std::exception &e) {
    std::cerr << "Reel failed: " << e.what() << '\n';
    return 1;
}
