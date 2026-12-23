// QA-only flight recorder. The test owns an isolated, muted game and reuses
// its production update, UI and draw code without a window, input or profile.
#include "../game/pact_game.cpp"
#include "flight_vulkan.h"
#include <windows.h>
#include <psapi.h>
#include <charconv>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace flight {
constexpr double budgetMs = 16.67;
void expect(bool value, const char *reason) {
    if (!value)
        throw std::runtime_error(reason);
}
struct Options {
    int seconds = 10, fps = 60;
    bool smoke = false, japanese = true, lowEffects = false, fourK = false;
    std::string seed = "NEMESIS";
    explicit Options(int argc, char **argv) {
        for (int i = 1; i < argc; ++i) {
            const std::string_view key(argv[i]);
            if (key == "--smoke") {
                smoke = true;
                continue;
            }
            if (key == "--low-effects") {
                lowEffects = true;
                continue;
            }
            if (key == "--4k") {
                fourK = true;
                continue;
            }
            expect(++i < argc, "expected a value for this option");
            const std::string_view value(argv[i]);
            if (key == "--seed") {
                expect(!value.empty() && value.size() <= 64 &&
                           value.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_")
                               == std::string_view::npos, "seed must be 1 to 64 ASCII letters, numbers, - or _");
                seed = value;
            } else if (key == "--lang") {
                expect(value == "en" || value == "ja", "--lang accepts en or ja");
                japanese = value == "ja";
            } else {
                expect(key == "--seconds" || key == "--fps", "unrecognized option");
                auto &number = key == "--seconds" ? seconds : fps;
                auto result = std::from_chars(value.data(), value.data() + value.size(), number);
                expect(result.ec == std::errc{} && result.ptr == value.data() + value.size(), "invalid integer");
            }
        }
        expect(seconds >= 1 && seconds <= 7200, "--seconds must be between 1 and 7200");
        expect(fps == 30 || fps == 60 || fps == 120, "--fps accepts 30, 60 or 120");
    }
};

using Clock = std::chrono::steady_clock;
double ms(Clock::duration elapsed) {
    return std::chrono::duration<double, std::milli>(elapsed).count();
}

struct Pacer {
    HANDLE timer;
    Pacer() : timer(CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                           TIMER_ALL_ACCESS)) {
        if (!timer)
            timer = CreateWaitableTimerW(nullptr, false, nullptr);
        expect(timer != nullptr, "cannot create local pacing timer");
    }
    ~Pacer() { CloseHandle(timer); }
    void wait(Clock::time_point deadline) {
        for (;;) {
            auto remaining = std::chrono::duration_cast<std::chrono::nanoseconds>(deadline - Clock::now());
            if (remaining.count() <= 0)
                return;
            LARGE_INTEGER delay{};
            delay.QuadPart = -std::max<long long>(1, remaining.count() / 100);
            expect(SetWaitableTimer(timer, &delay, 0, nullptr, nullptr, false) &&
                       WaitForSingleObject(timer, 5000) == WAIT_OBJECT_0,
                   "pacing timer failure");
        }
    }
};

enum Scene { Title, Hangar, Shop, Route, Pact, Wave, Boss, Upgrade, Parley, Victory, Defeat, SceneCount };
constexpr const char *names[] = {"title", "hangar", "shop", "route", "pact", "wave",
                                 "boss", "upgrade", "parley", "victory", "defeat"};
struct PilotScript {
    PactGame game;
    const Options &options;
    std::array<bool, 6> shopped{}, negotiated{};
    unsigned starts = 0, wins = 0, losses = 0, signs = 0, keeps = 0, transitions = 0;
    Scene scene = Title;
    float age = 0;
    explicit PilotScript(const Options &o) : options(o) {
        game.mutedAudio = true;
        game.draw.japanese = o.japanese;
        game.draw.lowEffects = o.lowEffects;
    }
    Scene currentScene() const {
        if (game.screen == Screen::Title)
            return Title;
        if (game.screen == Screen::Hangar)
            return Hangar;
        expect(game.run && game.demo && game.readOnlyRun && game.run->mode == Mode::Expedition,
               "left isolated demonstration");
        if (game.screen == Screen::Shop)
            return Shop;
        expect(game.screen == Screen::Run, "unexpected menu");
        const auto &run = *game.run;
        if (run.phase != Phase::Won)
            expect(run.stage >= 0 && run.stage < 6 && run.wave >= 0 && run.wave < 3, "invalid sector or wave");
        switch (run.phase) {
        case Phase::Route: return Route;
        case Phase::Pact: return Pact;
        case Phase::Combat: return run.wave == 2 ? Boss : Wave;
        case Phase::Upgrade: return Upgrade;
        case Phase::Parley: return Parley;
        case Phase::Won:
            expect(run.stage == 6 && run.bossKills == 6 && run.encounters == 18, "incomplete victory");
            return Victory;
        case Phase::Dead: return Defeat;
        }
        throw std::runtime_error("invalid simulation phase");
    }
    void update(float dt) {
        // Only the seed and the scripted UI choices override the built-in demo.
        if (scene == Title && age >= 1) {
            game.use(Action::Campaign);
        } else if (scene == Hangar && age >= 1) {
            game.use(Action::Demo);
            game.run = std::make_unique<Simulation>(Mode::Expedition, options.seed);
            game.phaseChange();
            shopped.fill(false);
            negotiated.fill(false);
            ++starts;
        } else if (scene == Route && game.demoDelay <= .5f && !shopped[game.run->stage]) {
            shopped[game.run->stage] = true;
            game.use(Action::Shop);
        } else if (scene == Shop && age >= .6f) {
            game.use(Action::Back);
        } else if (scene == Boss && game.run->canParley() && !negotiated[game.run->stage]) {
            negotiated[game.run->stage] = true;
            game.use(Action::Parley);
            expect(game.run->phase == Phase::Parley, "could not open a valid negotiation");
        } else if (scene == Parley) {
            if (game.demoDelay <= .5f && !game.selected)
                game.use(Action::Select, 1);
            if (game.demoDelay <= .2f) {
                if ((game.run->stage + starts) % 2 && game.run->canChoose(1)) {
                    game.use(Action::Sign);
                    ++signs;
                } else {
                    game.use(Action::Parley);
                    ++keeps;
                }
                expect(game.run->phase == Phase::Combat, "could not leave negotiation");
            }
        } else if ((scene == Victory || scene == Defeat) && age >= 1) {
            game.use(Action::Home);
        }
        expect(game.profile.empty() && !game.xr && game.mutedAudio && !game.quit, "QA isolation changed");
        pact_game_update(&game, dt);
        const Scene next = currentScene();
        if (next != scene) {
            ++transitions;
            wins += next == Victory;
            losses += next == Defeat;
            scene = next;
            age = 0;
        }
        age += dt;
        expect(age < (scene == Wave || scene == Boss ? 240.f : 5.f), "stalled demonstration");
    }
};

struct Series {
    std::vector<float> samples;
    double sum = 0;
    unsigned over = 0;
    void add(double value) {
        samples.push_back(float(value));
        sum += value;
        over += value > budgetMs;
    }
    void print(std::ostream &out) {
        if (samples.empty()) {
            out << "null";
            return;
        }
        std::sort(samples.begin(), samples.end());
        auto p = [&](size_t percent) { return samples[(samples.size() * percent - 1) / 100]; };
        out << "{\"n\":" << samples.size() << ",\"mean\":" << sum / samples.size()
            << ",\"p50\":" << p(50) << ",\"p95\":" << p(95) << ",\"p99\":" << p(99)
            << ",\"max\":" << samples.back() << ",\"over_16_67_ms\":" << over << "}";
    }
};
struct Timings {
    Series full, update, checks, submit, gpu;
    void record(Clock::time_point begin, Clock::time_point drawn, Clock::time_point checked,
                Clock::time_point complete, double gpuMs) {
        full.add(ms(complete - begin));
        update.add(ms(drawn - begin));
        checks.add(ms(checked - drawn));
        submit.add(ms(complete - checked));
        if (gpuMs >= 0)
            gpu.add(gpuMs);
    }
    void print(std::ostream &out) {
        out << "{\"full\":";
        full.print(out);
        out << ",\"update_and_geometry\":";
        update.print(out);
        out << ",\"geometry_checks\":";
        checks.print(out);
        out << ",\"submit_and_wait\":";
        submit.print(out);
        out << ",\"gpu_draw_blit\":";
        gpu.print(out);
        out << "}";
    }
};

double privateMiB() {
    PROCESS_MEMORY_COUNTERS_EX counters{};
    expect(GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&counters),
                                sizeof(counters)), "cannot read own process memory usage");
    return double(counters.PrivateUsage) / (1024 * 1024);
}

void run(const Options &options) {
    PilotScript pilot(options);
    Offscreen gpu;
    if (options.fourK) {
        gpu.outWidth = 3840;
        gpu.outHeight = 2160;
    }
    pact_game_set_display_size(&pilot.game, int(gpu.outWidth), int(gpu.outHeight));
    gpu.init(pact_game_width(&pilot.game), pact_game_height(&pilot.game));
    Pacer pacer;
    Timings all;
    Series recording, submitting, waiting, reading;
    Offscreen::DrawTimes worst{};
    double longest = 0, worstGpu = -1, worstAt = 0;
    std::array<Timings, SceneCount> scenes;
    std::array<Series, 6> bosses;
    std::vector<Series> minutes;
    Series cadence;
    uint32_t maxVertices = 0;
    size_t maxBullets = 0;
    unsigned frames = 0, missed = 0;
    const auto memoryStart = privateMiB();
    auto memoryPeak = memoryStart;
    auto period = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1. / options.fps));
    const float dt = options.smoke ? .15f : 1.f / options.fps;
    const auto start = Clock::now(), end = start + std::chrono::seconds(options.seconds);
    auto next = start, previous = start, progress = start;
    for (;;) {
        if (!options.smoke)
            pacer.wait(std::min(next, end));
        const auto begin = Clock::now();
        if (!options.smoke && begin >= end)
            break;
        auto from = pilot.scene;
        pilot.update(dt);
        auto scene = pilot.scene;
        expect(pact_game_width(&pilot.game) == int(gpu.logicalWidth) &&
                   pact_game_height(&pilot.game) == int(gpu.logicalHeight), "unexpected layout change");
        uint32_t n{};
        const auto *v = pact_game_vertices(&pilot.game, &n);
        const auto drawn = Clock::now();
        expect(v && n && n % 3 == 0, "empty or incomplete triangle list");
        for (uint32_t i = 0; i < n; ++i)
            expect(std::abs(v[i].x) < 1e6f && std::abs(v[i].y) < 1e6f && std::abs(v[i].z) < 1e6f,
                   "non-finite or invalid vertex");
        const auto checked = Clock::now();
        Offscreen::DrawTimes split;
        const double gpuMs = gpu.draw(v, n, from != scene || frames % 600 == 0, &split);
        const auto complete = Clock::now();
        recording.add(split.record);
        submitting.add(split.submit);
        waiting.add(split.fence);
        reading.add(split.readback);
        if (ms(complete - checked) > longest) {
            longest = ms(complete - checked);
            worst = split;
            worstGpu = gpuMs;
            worstAt = ms(begin - start) / 1000;
        }
        if (frames)
            cadence.add(ms(begin - previous));
        previous = begin;
        ++frames;
        all.record(begin, drawn, checked, complete, gpuMs);
        scenes[scene].record(begin, drawn, checked, complete, gpuMs);
        const auto minute = size_t(std::chrono::duration_cast<std::chrono::minutes>(begin - start).count());
        if (minute >= minutes.size())
            minutes.resize(minute + 1);
        minutes[minute].add(ms(complete - begin));
        if (scene == Boss)
            bosses[pilot.game.run->stage].add(ms(complete - begin));
        maxVertices = std::max(maxVertices, n);
        if (pilot.game.run)
            maxBullets = std::max(maxBullets, pilot.game.run->bullets.size());
        if (complete - progress >= std::chrono::seconds(30)) {
            progress = complete;
            memoryPeak = std::max(memoryPeak, privateMiB());
            std::cerr << int(ms(complete - start) / 1000) << "s " << frames << " frames, " << names[scene]
                      << ", " << pilot.wins << " wins, " << pilot.losses << " losses\n";
        }
        if (options.smoke) {
            if (pilot.wins || pilot.losses)
                break;
            expect(frames < 10000, "expedition timeout");
        } else {
            next += period;
            if (complete > next + period) {
                const auto skips = (complete - next) / period;
                missed += unsigned(skips);
                next += period * skips;
            }
        }
    }
    const double seconds = ms(Clock::now() - start) / 1000;
    const double memoryEnd = privateMiB();
    memoryPeak = std::max(memoryPeak, memoryEnd);
    expect(frames > 0 && gpu.probeCount > 0, "no verified frames");
    auto &out = std::cout;
    out << std::fixed << std::setprecision(4) << std::boolalpha
        << "{\n\"adapter\":" << std::quoted(gpu.properties.deviceName)
        << ",\"driver\":" << gpu.properties.driverVersion << ",\"api\":" << gpu.properties.apiVersion
        << ",\"logical\":[" << gpu.logicalWidth << "," << gpu.logicalHeight << "]"
        << ",\"source\":[" << gpu.width << "," << gpu.height << "],\"output\":[" << gpu.outWidth
        << "," << gpu.outHeight << "],\"samples\":" << gpu.samples
        << ",\"seed\":" << std::quoted(options.seed) << ",\"language\":\"" << (options.japanese ? "ja" : "en")
        << "\",\"low_effects\":" << options.lowEffects << ",\"smoke\":" << options.smoke
        << ",\"target_fps\":" << (options.smoke ? 0 : options.fps) << ",\"seconds\":" << seconds
        << ",\"simulated_seconds\":" << double(frames) * dt << ",\"frames\":" << frames
        << ",\"frames_per_wall_second\":" << frames / seconds << ",\"skipped_slots\":" << missed
        << ",\"starts\":" << pilot.starts << ",\"wins\":" << pilot.wins << ",\"losses\":" << pilot.losses
        << ",\"amendments\":" << pilot.signs << ",\"kept\":" << pilot.keeps
        << ",\"transitions\":" << pilot.transitions << ",\"pixel_probes\":" << gpu.probeCount
        << ",\"max_vertices\":" << maxVertices << ",\"max_bullets\":" << maxBullets
        << ",\"private_mib\":{\"start\":" << memoryStart << ",\"peak_sampled\":" << memoryPeak
        << ",\"end\":" << memoryEnd << "},\n\"timings_ms\":";
    all.print(out);
    out << ",\n\"draw_host_ms\":{\"commands_and_upload\":";
    recording.print(out);
    out << ",\"queue_submit\":";
    submitting.print(out);
    out << ",\"fence_wait\":";
    waiting.print(out);
    out << ",\"reset_and_readback\":";
    reading.print(out);
    out << ",\"longest_draw\":{\"at_seconds\":" << worstAt << ",\"wall\":" << longest
        << ",\"commands_and_upload\":" << worst.record << ",\"queue_submit\":" << worst.submit
        << ",\"fence_wait\":" << worst.fence << ",\"reset_and_readback\":" << worst.readback
        << ",\"gpu_draw_blit\":" << worstGpu << "}}";
    out << ",\n\"start_intervals_ms\":";
    cadence.print(out);
    out << ",\n\"scenes_ms\":{";
    for (int i = 0; i < SceneCount; ++i) {
        out << (i ? ",\n" : "\n") << std::quoted(names[i]) << ":";
        scenes[i].print(out);
    }
    out << "},\n\"boss_full_ms_by_sector\":[";
    for (int i = 0; i < 6; ++i) {
        if (i)
            out << ",";
        bosses[i].print(out);
    }
    out << "],\n\"full_ms_by_minute\":[";
    for (size_t i = 0; i < minutes.size(); ++i) {
        if (i)
            out << ",";
        minutes[i].print(out);
    }
    out << "],\n\"limits\":\"Windows Vulkan offscreen. Full includes script, fixed-step demo, UI, geometry checks, "
           "draw, blit and per-frame fence. GPU time overlaps submit and wait. Cadence includes pacing. Smoke "
           "is accelerated. Muted audio, no profile, display, compositor, Steam, input, XR or mobile device. "
           "Memory includes growing timing buffers. Scheduling, background load and thermals uncontrolled.\"}\n";
}
} // namespace flight

int main(int argc, char **argv) {
    try {
        flight::run(flight::Options(argc, argv));
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "Flight benchmark failed: " << error.what() << '\n';
        return 1;
    }
}
