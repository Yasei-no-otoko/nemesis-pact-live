// Local QA only. Replay an actual pilot twice: first find the most readable
// attacks, then submit exactly those game frames to the production renderer.
// No window, screen capture, profile, demo overlay or synthetic HUD.
#include "../game/pact_game.cpp"
#include "flight_vulkan.h"
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>

namespace gallery {
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

void require(bool ok, const std::string &message) {
    if (!ok)
        throw std::runtime_error(message);
}
void check(HRESULT result, const char *op) {
    if (FAILED(result))
        throw std::runtime_error(std::string(op) + " failed, HRESULT " + std::to_string(result));
}
struct Com {
    Com() { check(CoInitializeEx(nullptr, COINIT_MULTITHREADED), "COM initialization"); }
    ~Com() { CoUninitialize(); }
};

struct Options {
    fs::path folder = L".work/gallery";
    std::string lang = "both";
    std::set<std::string> only;
    bool list = false, pad = false;
    Options(int argc, wchar_t **argv) {
        for (int i = 1; i < argc; ++i) {
            const std::wstring key = argv[i];
            if (key == L"--list") {
                list = true;
            } else if (key == L"--pad") {
                pad = true;
            } else {
                require(++i < argc, "Expected a value for --out, --lang or --only");
                if (key == L"--out")
                    folder = argv[i];
                else if (key == L"--lang")
                    lang = fs::path(argv[i]).string();
                else if (key == L"--only") {
                    std::istringstream items(fs::path(argv[i]).string());
                    for (std::string name; std::getline(items, name, ',');)
                        only.insert(name);
                    require(!only.empty(), "--only needs a comma-separated list of scene names");
                } else
                    throw std::runtime_error("Use --list, --out DIR, --lang ja|en|both, --only A,B or --pad");
            }
        }
        require(lang == "ja" || lang == "en" || lang == "both", "Invalid --lang");
        require(!folder.empty(), "Invalid output folder");
    }
};

struct Output {
    flight::Offscreen gpu;
    ComPtr<IWICImagingFactory> wic;
    unsigned written = 0;
    explicit Output(PactGame &game) {
        check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)),
              "WIC factory");
        gpu.init(pact_game_width(&game), pact_game_height(&game), true);
        std::cout << gpu.properties.deviceName << " / " << gpu.width << "x" << gpu.height << " / "
                  << gpu.samples << "x MSAA / " << gpu.outWidth << "x" << gpu.outHeight << " sRGB\n";
        require(gpu.samples == 4, "Product captures require a GPU that supports 4x MSAA");
    }
    void save(PactGame &game, const fs::path &path) {
        uint32_t count = 0;
        auto *vertices = pact_game_vertices(&game, &count);
        require(vertices && count && count % 3 == 0, "Invalid production vertex list");
        gpu.draw(vertices, count, true);
        require(gpu.bgra() != nullptr, "Missing resolved image");
        fs::create_directories(path.parent_path());
        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapEncoder> encoder;
        ComPtr<IWICBitmapFrameEncode> png;
        check(wic->CreateStream(&stream), "Create stream");
        check(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE), "Open PNG");
        check(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder), "PNG encoder");
        check(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache), "Initialize encoder");
        check(encoder->CreateNewFrame(&png, nullptr), "PNG frame");
        check(png->Initialize(nullptr), "Initialize frame");
        check(png->SetSize(gpu.outWidth, gpu.outHeight), "Frame size");
        WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
        check(png->SetPixelFormat(&format), "Pixel format");
        require(format == GUID_WICPixelFormat32bppBGRA, "Expected native BGRA output");
        // WIC declares this input non-const. All pixels are GPU output, after
        // MSAA resolve and the window renderer's sRGB blit, including borders.
        const UINT pitch = gpu.outWidth * 4;
        check(png->WritePixels(gpu.outHeight, pitch, pitch * gpu.outHeight, const_cast<BYTE *>(gpu.bgra())),
              "Encode pixels");
        check(png->Commit(), "Finish frame");
        check(encoder->Commit(), "Finish PNG");
        ++written;
    }
};

struct Cut {
    int tick = -1, rank = -1;
};
using Cuts = std::map<std::string, Cut>;

struct Pilot {
    const Options &options;
    Cuts &cuts;
    Output *output;
    PactGame game;
    int tick = 0;
    Pilot(const Options &o, Cuts &c, Output *target = nullptr) : options(o), cuts(c), output(target) {
        pact_game_set_display_size(&game, 1920, 1080);
        if (options.pad)
            pact_game_event(&game, "pad", 0, 0);
    }
    void consider(const std::string &name, int rank = 0) {
        if (!output) {
            auto &best = cuts[name];
            if (rank > best.rank)
                best = {tick, rank};
            return;
        }
        if (cuts.at(name).tick != tick || (!options.only.empty() && !options.only.count(name)))
            return;
        require(game.profile.empty() && !game.demo && !game.readOnlyRun && !game.xr, "QA isolation changed");
        std::cout << name << "  tick=" << tick;
        if (game.run)
            std::cout << "  score=" << game.run->score << "  bullets=" << game.run->bullets.size();
        std::cout << '\n';
        for (auto lang : {"ja", "en"}) {
            if (options.lang != "both" && options.lang != lang)
                continue;
            pact_game_configure(&game, nullptr, lang);
            output->save(game, options.folder / lang / (name + ".png"));
        }
    }
    void battle(const Simulation &sim) {
        if (sim.waveTime < 1 || sim.p.y < 145 || sim.p.y > 665)
            return;
        int visible = 0;
        for (const auto &b : sim.bullets)
            if (b.life > 0 && b.x >= 20 && b.x <= 1260 && b.y >= 110 && b.y <= 690)
                visible += b.hostile || b.reflected ? 3 : 1;
        const bool warning = std::any_of(sim.lasers.begin(), sim.lasers.end(),
                                         [](const Laser &l) { return !l.active && l.time > .08f; });
        const bool firing = std::any_of(sim.lasers.begin(), sim.lasers.end(),
                                        [](const Laser &l) { return l.active; });
        if (sim.mode == Mode::FirstContact) {
            consider("first-battle", visible);
            for (const auto &enemy : sim.enemies)
                if (enemy.tell != Tell::None && enemy.tellTime > .12f && enemy.tellTime < .5f)
                    consider("first-warning", visible + (enemy.tell == Tell::Laser ? 100 : 0));
        } else {
            if (sim.perfectFlash > .1f)
                consider("perfect-parry", visible);
            for (const auto &burst : sim.bursts)
                if (burst.serial && burst.effect == Effect::Nova && sim.time - burst.time > .09f &&
                    sim.time - burst.time < .17f)
                    consider("nova", visible);
            if (sim.wave != 2) {
                consider("squadron", visible + 6 * int(sim.enemies.size()));
                return;
            }
            const auto boss = "boss-" + std::to_string(sim.stage + 1);
            if (!warning && !firing)
                consider(boss, visible);
            if (warning)
                consider(boss + "-warning", visible);
            if (firing)
                consider(boss + "-laser", visible);
            if (sim.parleyNotice > 0 && !warning && sim.canParley())
                consider("parley-ready", visible);
        }
    }
    void mission(Mode mode) {
        const bool first = mode == Mode::FirstContact;
        game.use(first ? Action::First : Action::Launch);
        // Use a fixed seed instead of the host's launch timestamp. No gameplay
        // state is patched. Drive every encounter with the normal demo pilot.
        game.run = std::make_unique<Simulation>(mode, "NEMESIS");
        auto &sim = *game.run;
        int negotiated = -1;
        for (int step = 0; step < 240000; ++step) {
            ++tick;
            if (sim.phase == Phase::Combat) {
                battle(sim);
                if (sim.canParley() && negotiated != sim.stage && sim.parleyNotice <= 1.f) {
                    game.use(Action::Parley);
                    continue;
                }
                constexpr float dt = 1.f / 120;
                sim.step(dt, demoInput(sim));
                game.clock += dt;
                if (sim.phase != Phase::Combat)
                    game.phaseChange();
                continue;
            }
            if (sim.phase == Phase::Won) {
                require(first || (sim.bossKills == 6 && sim.encounters == 18), "Incomplete expedition");
                consider(first ? "first-score" : "score");
                game.use(Action::Home);
                return;
            }
            require(sim.phase != Phase::Dead, "Pilot lost before completing the run");
            if (sim.phase == Phase::Route) {
                consider("route");
                if (sim.stage == 1) {
                    game.use(Action::Shop);
                    consider("workshop");
                    game.use(Action::Back);
                }
            } else if (sim.phase == Phase::Pact) {
                consider(first ? "first-choices" : "pact");
                if (first) {
                    game.use(Action::Edit);
                    consider("first-editor");
                    game.use(Action::Back);
                }
            } else if (sim.phase == Phase::Upgrade) {
                consider("upgrade");
            } else if (sim.phase == Phase::Parley) {
                negotiated = sim.stage;
                pact_game_event(&game, "right", 0, 0);
                if (!first && sim.pactId == "sanctuary")
                    consider("sanctuary");
                else
                    consider(first ? "first-renegotiation" : "renegotiation");
            }
            require(advanceDemoMenu(sim), "Pilot could not continue");
            game.phaseChange();
        }
        throw std::runtime_error("Pilot exceeded the simulation limit");
    }
    void trial() {
        game.use(Action::Trials);
        game.use(Action::TrialBoss, 0);
        game.use(Action::TrialLaunch);
        require(game.run && game.run->isTrial(), "Could not start boss trial");
        auto &sim = *game.run;
        consider("trial-pact");
        require(advanceDemoMenu(sim), "Trial pact could not be signed");
        game.phaseChange();
        for (int step = 0; step < 36000 && sim.phase == Phase::Combat; ++step) {
            ++tick;
            constexpr float dt = 1.f / 120;
            sim.step(dt, demoInput(sim));
            game.clock += dt;
        }
        require(sim.phase == Phase::Won || sim.phase == Phase::Dead, "Trial did not finish");
        game.phaseChange();
        consider("trial-result");
        game.use(Action::Trials);
        consider("trials");
        game.use(Action::TrialBoss, 3);
        consider("trials-next");
    }
    void run() {
        game.clock = 2;
        consider("title");
        game.use(Action::Help);
        consider("controls");
        game.use(Action::Back);
        game.use(Action::Settings);
        consider("settings");
        game.use(Action::SoundRoom);
        for (int i = 0; i < 6; ++i)
            game.use(Action::CueStep, 1);
        consider("sound-room");
        game.use(Action::Back);
        game.use(Action::Back);
        mission(Mode::FirstContact);
        game.use(Action::Campaign);
        consider("hangar");
        mission(Mode::Expedition);
        trial();
    }
};
} // namespace gallery

int wmain(int argc, wchar_t **argv) try {
    using namespace gallery;
    Options options(argc, argv);
    Cuts cuts;
    gallery::Pilot scout(options, cuts);
    scout.run();
    if (options.list) {
        for (const auto &cut : cuts)
            std::cout << cut.first << "  tick=" << cut.second.tick << '\n';
        return 0;
    }
    for (const auto &name : options.only)
        require(cuts.count(name) == 1, "No recorded scene named " + name);
    Com apartment;
    Output output(scout.game);
    gallery::Pilot(options, cuts, &output).run();
    auto expected = (options.only.empty() ? cuts.size() : options.only.size()) * (options.lang == "both" ? 2 : 1);
    require(output.written == expected, "Replay did not reproduce all selected frames");
    std::cout << output.written << " PNGs written\n";
    return 0;
} catch (const std::exception &e) {
    std::cerr << "Gallery failed: " << e.what() << '\n';
    return 1;
}
