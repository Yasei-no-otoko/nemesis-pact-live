#include "pact_game.h"
#include "art.h"
#include "checkpoint.h"
#include "pilot_profile.h"
#include "pact_locale.h"
#include "xr_console.h"
#include "audio.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>

using namespace pact;
using namespace art;
namespace {
enum class Screen {
    Title,
    Hangar,
    Run,
    Controls,
    Pause,
    Shop,
    Terms,
    Breach,
    Abandon,
    Settings,
    Replace,
    Privacy,
    Credits,
    Trials,
    SoundRoom,
    Quit
};
enum class Device { Keyboard, Pad, Touch };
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
    Settings,
    Volume,
    Effects,
    Hand,
    TextSize,
    Tips,
    Continue,
    SaveAndExit,
    Overwrite,
    Training,
    NewRun,
    Privacy,
    Credits,
    PrivacyLink,
    Trials,
    TrialBoss,
    TrialLaunch,
    Exit,
    SoundRoom,
    CueStep,
    Solo,
    Variation,
    EffectStep,
    Audition
};
struct Button {
    float x, y, w, h;
    Action action;
    int index;
    std::string name;
    bool enabled = true;
};
constexpr const char *modes[]{"Expedition", "Boss gauntlet", "Classic", "Training"};
constexpr const char *kits[]{"Vanguard", "Wraith", "Bastion"};
constexpr const char *levels[]{"Assist", "Standard", "Veteran"};
constexpr const char *directors[]{"Balanced", "Pursuit", "Crossfire"};
constexpr const char *shields[]{"None", "Left", "Center", "Right"};
constexpr const char *prices[]{"Gun damage -35%", "Extra turrets every 9s", "Incoming damage x2",
                               "Boss attacks +25%"};
std::string num(int v) {
    return std::to_string(v);
}
std::string two(int v) {
    return (v < 10 ? "0" : "") + num(v);
}
} // namespace

struct PactGame {
    Draw draw;
    Audio audio;
    std::unique_ptr<Simulation> run;
    std::unique_ptr<Simulation> savedRun;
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
    bool mutedAudio = false, hostAudioBlocked = false;
    // Hit tests and accessibility queries can rebuild a dirty UI without
    // showing it to the player. Count only subsequent frame updates.
    float decisionAge = 1;
    Device device = Device::Keyboard;
    int side = 0;
    int canvasWidth() const { return 1280 + 2 * side; }
    float arenaX(float u) const { return u * canvasWidth() - side; }
    bool thumbRails() const { return touch() && side >= 148; }
    int volume[3] = {8, 7, 8};
    bool leftHanded = false, largeText = false, hints = true, readOnlyRun = false;
    bool checkpointError = false, unreadableCheckpoint = false, suspended = false;
    PilotWrite profileResult = PilotWrite::Saved;
    bool unreadablePilot = false;
    float recoveryNoticeUntil = 0;
    int cue = 0, variation = 0, effectIndex = 0;
    bool previewMusic = true;
    float musicTime = 0, previewLength = 1, previewRemaining = 0;
    unsigned previewEvent = 0;
    bool isBossCue() const { return cue >= 4 && cue <= 14 && cue % 2 == 0; }
    bool privacyLinkEnabled = false, privacyLinkRequested = false;
    float countdown = 0, aimStickX = 0, aimStickY = 0;
    Screen settingsReturn = Screen::Title;
    // Independently compare runs with the same rules. The original profile's best is retained.
    std::array<int, 15> records{};
    int lastRecord = 0;
    int trialBoss = 0;
    bool earnedSeal = false;
    // 0 = open. 1, 2 and 3 are the strongest completed difficulty so far.
    std::array<int, 18> seals{};
    int sealCount() const {
        return int(std::count_if(seals.begin(), seals.end(), [](int v) { return v > 0; }));
    }
    bool xr = false, roomSupported = false, opaqueSupported = true, eyeSupported = false;
    bool room = true, eye = false, requestEye = false;
    bool relativeHand = true;
    float originX{}, originY{};
    float leftX = -1, leftY = -1, pressTime = -1, pressX = -1, pressY = -1;
    float uiX = -1, uiY = -1, rightX = -1, rightY = -1;

    bool inCombat() const { return screen == Screen::Run && run && run->phase == Phase::Combat; }
    bool manualExpedition() const {
        return run && run->mode == Mode::Expedition && !run->isTrial() && !demo && !readOnlyRun;
    }
    int recordIndex() const { return int(run->mode) * 3 + int(run->currentDifficulty()); }
    const char *tr(const char *en, const char *ja) const { return draw.japanese ? ja : en; }
    bool touch() const { return !xr && device == Device::Touch; }
    bool pad() const { return !xr && device == Device::Pad; }
    void checkpoint() {
        if (profile.empty() || !manualExpedition() || run->phase == Phase::Parley ||
            (run->phase == Phase::Combat && run->waveTime != 0))
            return;
        if (run->phase == Phase::Won || run->phase == Phase::Dead) {
            savedRun.reset();
            checkpointError = !clearCheckpoint(profile.parent_path());
        } else {
            checkpointError = !saveCheckpoint(profile.parent_path(), *run);
            if (!checkpointError) {
                unreadableCheckpoint = false;
                savedRun = std::make_unique<Simulation>(*run);
                savedRun->soundEvents = 0;
            }
        }
    }
    void silenceInputs() {
        input = Input{};
        fire = false;
        aimStickX = aimStickY = 0;
    }
    void resumeFlight() {
        silenceInputs();
        enter(Screen::Run);
        countdown = inCombat() && !xr ? 1.5f : 0.f;
    }

    void save() {
        if (profile.empty() || unreadablePilot)
            return;
        const PilotProfile data{draw.japanese, ship,         level,
                                automatic,     best,         mutedAudio,
                                room,          relativeHand, {volume[0], volume[1], volume[2]},
                                leftHanded,    largeText,    draw.lowEffects,
                                hints,         records,      seals};
        profileResult = savePilotProfile(profile.parent_path(), data);
        recoveryNoticeUntil = 0;
        dirty = true;
    }
    void retrySave() {
        if (profileResult != PilotWrite::Saved)
            save();
    }
    void configure(const char *dir, const char *lang) {
        draw.japanese = lang && std::string_view(lang).substr(0, 2) == "ja";
        dirty = true;
        if (!dir || !*dir)
            return;
        const auto folder = std::filesystem::u8path(dir);
        profile = folder / "pilot-v1.txt";
        std::error_code error;
        std::filesystem::create_directories(folder, error);
        if (error) {
            // Neither slot was inspected. Keep this session offline even if
            // access returns before a suspend, settings change or abandonment.
            profile.clear();
            savedRun.reset();
            unreadablePilot = true;
            return;
        }
        savedRun = loadCheckpoint(folder, &unreadableCheckpoint);
        PilotProfile data;
        const auto state = loadPilotProfile(folder, data);
        // Do not overwrite unreadable files with a blank pilot on backgrounding.
        unreadablePilot = state == PilotRead::Failed;
        if (unreadablePilot || state == PilotRead::Missing)
            return;
        if (state == PilotRead::Recovered)
            recoveryNoticeUntil = clock + 6;
        draw.japanese = data.japanese;
        ship = data.ship;
        level = data.level;
        automatic = data.automatic;
        best = data.best;
        mutedAudio = data.mutedAudio;
        room = data.room;
        relativeHand = data.relativeHand;
        std::copy(data.volume.begin(), data.volume.end(), volume);
        leftHanded = data.leftHanded;
        largeText = data.largeText;
        draw.lowEffects = data.lowEffects;
        hints = data.hints;
        records = data.records;
        seals = data.seals;
    }

    void enter(Screen s) {
        decisionAge = -1;
        if (s == Screen::Pause || s == Screen::Title)
            retrySave();
        if (s != Screen::SoundRoom) {
            previewRemaining = 0;
            previewEvent = 0;
        }
        screen = s;
        countdown = 0;
        if (s != Screen::Run)
            silenceInputs();
        input.followHand = false;
        uiX = uiY = -1;
        // Modal screens do not change the underlying offer. Only a new phase or
        // a new run resets it. Keep keyboard focus on the chosen card on return.
        focus = s == Screen::Run && run && !run->choices.empty() ? selected : 0;
        feedback.clear();
        dirty = true;
        input.dash = input.parry = input.nova = input.breach = false;
        accumulator = 0;
    }
    void launch(Mode m, bool repeat = false) {
        static constexpr Mode campaign[]{Mode::Expedition, Mode::Gauntlet, Mode::Classic, Mode::Training};
        if (m != Mode::FirstContact && !repeat)
            m = campaign[mode];
        auto seed = repeat && run
                        ? run->seed
                        : std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        run = std::make_unique<Simulation>(m, seed, static_cast<Difficulty>(level),
                                           m == Mode::FirstContact ? Airframe::Vanguard
                                                                   : static_cast<Airframe>(ship));
        silenceInputs();
        readOnlyRun = demo;
        director = 0;
        demoDelay = 0;
        selected = 0;
        enter(Screen::Run);
        checkpoint();
    }
    void launchTrial(bool retry = false) {
        const int offer = retry && run && run->trialSlot() >= 0 ? run->trialSlot() % 3 : 0;
        auto sim = std::make_unique<Simulation>(Mode::Expedition, "PACT-TRIAL-" + num(trialBoss + 1),
                                                static_cast<Difficulty>(level), static_cast<Airframe>(ship));
        if (!sim->prepareTrial(trialBoss))
            return;
        run = std::move(sim);
        silenceInputs();
        demo = readOnlyRun = earnedSeal = false;
        selected = offer;
        enter(Screen::Run);
    }
    void phaseChange() {
        decisionAge = -1;
        input.followHand = false;
        focus = selected = 0;
        feedback.clear();
        dirty = true;
        demoDelay = .8f;
        checkpoint();
        if (run->isTrial()) {
            const int slot = run->trialSlot();
            if (!demo && !readOnlyRun && !run->broken && run->phase == Phase::Won && slot >= 0 &&
                slot < int(seals.size())) {
                int rank = 1 + int(run->currentDifficulty());
                earnedSeal = seals[slot] < rank;
                seals[slot] = std::max(rank, seals[slot]);
                save();
            }
            return;
        }
        if (!demo && !readOnlyRun && run->mode != Mode::Training &&
            (run->phase == Phase::Won || run->phase == Phase::Dead)) {
            auto &high = records[recordIndex()];
            lastRecord = high;
            high = std::max(high, run->score);
            best = std::max(best, high);
            save();
        }
    }
    void back() {
        switch (screen) {
        case Screen::Title:
#if defined(_WIN32)
            if (!xr)
                enter(Screen::Quit);
            else
                quit = true;
#elif !defined(__APPLE__)
            quit = true;
#endif
            break;
        case Screen::Quit:
        case Screen::Trials:
        case Screen::Hangar:
            enter(Screen::Title);
            break;
        case Screen::Controls:
            enter(helpReturn);
            break;
        case Screen::Settings:
            enter(settingsReturn);
            break;
        case Screen::Credits:
            enter(Screen::Privacy);
            break;
        case Screen::SoundRoom:
            enter(Screen::Settings);
            break;
        case Screen::Privacy:
            enter(Screen::Settings);
            break;
        case Screen::Replace:
            enter(Screen::Hangar);
            break;
        case Screen::Pause:
        case Screen::Breach:
            resumeFlight();
            break;
        case Screen::Run:
            if (run->isTrial() &&
                (run->phase == Phase::Pact || run->phase == Phase::Dead || run->phase == Phase::Won)) {
                use(Action::Trials);
            } else if (run->phase == Phase::Dead || run->phase == Phase::Won) {
                run.reset();
                enter(Screen::Title);
            } else if (run->phase == Phase::Parley) {
                run->cancelParley();
                phaseChange();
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
    void advanceDecisionClock(float dt) {
        decisionAge = decisionAge < 0 ? 0 : std::min(1.f, decisionAge + dt);
    }
    bool canPress(const Button &b) const {
        if (!b.enabled)
            return false;
        // A second finger or a quick double click must not commit an offer
        // occupying the previous button's location. Keep cancel, navigation,
        // volume steps and all combat inputs immediate.
        switch (b.action) {
        case Action::ConfirmBreak:
        case Action::ConfirmEnd:
        case Action::Overwrite:
        case Action::Sign:
        case Action::CustomSign:
        case Action::Buy:
        case Action::Repair:
        case Action::Exit:
        case Action::PrivacyLink:
            return decisionAge >= .2f;
        default:
            return true;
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
            run.reset();
            mode = 0;
            enter(Screen::Hangar);
            break;
        case Action::Back:
            back();
            break;
        case Action::Resume:
            resumeFlight();
            break;
        case Action::Continue:
            if (savedRun) {
                run = std::make_unique<Simulation>(*savedRun);
                mode = 0;
                level = int(run->currentDifficulty());
                ship = int(run->currentAirframe());
                director = int(run->currentDirector());
                demo = readOnlyRun = false;
                selected = 0;
                // Retry the preserved snapshot after a failed replacement.
                if (checkpointError)
                    checkpoint();
                resumeFlight();
            }
            break;
        case Action::SaveAndExit:
            if (manualExpedition() && savedRun && !checkpointError) {
                run.reset();
                enter(Screen::Title);
            }
            break;
        case Action::Training:
            demo = false;
            mode = 3;
            launch(Mode::Training);
            break;
        case Action::Trials:
            run.reset();
            demo = readOnlyRun = earnedSeal = false;
            enter(Screen::Trials);
            focus = trialBoss;
            break;
        case Action::TrialBoss:
            if (index >= 0 && index < 6) {
                trialBoss = index;
                focus = index;
            }
            break;
        case Action::TrialLaunch:
            launchTrial();
            break;
        case Action::Privacy:
            enter(Screen::Privacy);
            break;
        case Action::Credits:
            enter(Screen::Credits);
            break;
        case Action::SoundRoom:
            musicTime = 0;
            enter(Screen::SoundRoom);
            break;
        case Action::CueStep:
            cue = (cue + 17 + index) % 17;
            variation = 0;
            musicTime = 0;
            break;
        case Action::Solo:
            previewMusic = !previewMusic;
            break;
        case Action::Variation:
            if (isBossCue())
                variation = (variation + 1) % 4;
            break;
        case Action::EffectStep:
            effectIndex = (effectIndex + index + 17) % 17;
            previewRemaining = 0;
            previewEvent = 0;
            break;
        case Action::Audition:
            if (!mutedAudio && !suspended && !hostAudioBlocked && volume[0] && volume[2])
                audition();
            break;
        case Action::PrivacyLink:
            if (privacyLinkEnabled && screen == Screen::Privacy)
                privacyLinkRequested = true;
            break;
        case Action::Settings:
            settingsReturn = screen;
            enter(Screen::Settings);
            break;
        case Action::Volume: {
            auto &value = volume[index / 2];
            value = std::clamp(value + (index % 2 ? 1 : -1), 0, 10);
            mutedAudio = false;
            save();
            break;
        }
        case Action::Effects:
            draw.lowEffects = !draw.lowEffects;
            save();
            break;
        case Action::Hand:
            leftHanded = !leftHanded;
            save();
            break;
        case Action::TextSize:
            largeText = !largeText;
            save();
            break;
        case Action::Tips:
            hints = !hints;
            save();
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
            if (mutedAudio) {
                previewEvent = 0;
                previewRemaining = 0;
            }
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
            // A temporarily inaccessible slot may now be recoverable.
            if (mode == 0 && unreadableCheckpoint)
                savedRun = loadCheckpoint(profile.parent_path(), &unreadableCheckpoint);
            if (mode == 0 && (savedRun || unreadableCheckpoint)) {
                enter(Screen::Replace);
                break;
            }
            [[fallthrough]];
        case Action::Overwrite:
            demo = false;
            launch(Mode::Expedition);
            if (checkpointError && manualExpedition() && (savedRun || unreadableCheckpoint)) {
                // An unsuccessful replacement must leave the old run playable.
                run.reset();
                enter(Screen::Replace);
                feedback = "Checkpoint unavailable";
            }
            break;
        case Action::Demo:
            demo = true;
            mode = 0;
            launch(Mode::Expedition);
            break;
        case Action::TakeControl:
            demo = false;
            readOnlyRun = true;
            enter(Screen::Pause);
            break;
        case Action::NewRun:
            mode = 0;
            use(Action::Launch);
            break;
        case Action::Retry:
            if (run->isTrial())
                launchTrial(true);
            else if (readOnlyRun)
                use(Action::Campaign);
            else
                launch(run->mode, true);
            break;
        case Action::Select:
            selected = index;
            feedback.clear();
            break;
        case Action::Sign:
            if (run->canChoose(selected) && run->choose(selected))
                phaseChange();
            break;
        case Action::Edit:
            draft = run->previewCovenant(selected);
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
            if (run->signCovenant(draft)) {
                enter(Screen::Run);
                phaseChange();
            } else
                feedback = "Adjust the benefits or choose a higher price.";
            break;
        case Action::Parley:
            if (run->phase == Phase::Parley) {
                run->cancelParley();
                enter(Screen::Run);
                phaseChange();
            } else if (run->requestParley())
                phaseChange();
            break;
        case Action::Break:
            if (!run->broken && run->mode != Mode::Training)
                enter(Screen::Breach);
            break;
        case Action::ConfirmBreak:
            enter(Screen::Run);
            input.breach = true;
            break;
        case Action::End:
            enter(Screen::Abandon);
            break;
        case Action::ConfirmEnd:
            if (run->isTrial()) {
                use(Action::Trials);
                break;
            }
            if (manualExpedition()) {
                if (!profile.empty() && !clearCheckpoint(profile.parent_path()) &&
                    loadCheckpoint(profile.parent_path())) {
                    feedback = "Could not clear the previous save.";
                    break;
                }
                savedRun.reset();
                checkpointError = false;
            }
            [[fallthrough]];
        case Action::Home:
            run.reset();
            demo = false;
            enter(Screen::Title);
            break;
        case Action::Shop:
            enter(Screen::Shop);
            break;
        case Action::Buy:
            if (run->purchase(index)) {
                decisionAge = -1;
                feedback = "Relic equipped.";
                checkpoint();
            } else
                feedback = "Unable to purchase this relic.";
            focus = 0;
            break;
        case Action::Repair:
            if (run->repair()) {
                decisionAge = -1;
                feedback = "Hull restored.";
                checkpoint();
            } else
                feedback = "Repair needs 35 credits and damaged hull.";
            break;
        case Action::Director:
            director = (director + 1) % 3;
            if (run->setDirector(static_cast<Director>(director)))
                checkpoint();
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
        // Touch-only forgiveness in the gap between controls. Visible targets
        // always win. A tap outside an irreversible choice cannot confirm it.
        if (!touch() || x < -side || x > 1280 + side || y < 0 || y > 800)
            return -1;
        float nearest = 1e9f;
        int result = -1;
        for (int i = 0; i < int(buttons.size()); ++i) {
            const auto &b = buttons[i];
            if (!b.enabled || b.action == Action::ConfirmBreak || b.action == Action::ConfirmEnd ||
                b.action == Action::Overwrite || b.action == Action::Buy || b.action == Action::Repair ||
                b.action == Action::Sign || b.action == Action::CustomSign || b.action == Action::Exit)
                continue;
            const float dx = std::abs(x - b.x - b.w * .5f), dy = std::abs(y - b.y - b.h * .5f);
            if (dx > std::max(48.f, b.w * .5f) || dy > std::max(48.f, b.h * .5f))
                continue;
            float distance = std::hypot(std::max(0.f, dx - b.w * .5f), std::max(0.f, dy - b.h * .5f));
            if (distance < nearest) {
                nearest = distance;
                result = i;
            }
        }
        return result;
    }
    // Use the actual button rectangles. First prefer the same column/row,
    // then the nearest gap. Skip unavailable actions. Wrap only on the same
    // axis, so pressing Right on a vertical list cannot confirm an action.
    int adjacent(std::string_view direction) const {
        const bool horizontal = direction == "left" || direction == "right";
        const int sign = direction == "up" || direction == "left" ? -1 : 1;
        const Button &from = buttons[focus];
        if (screen == Screen::Trials && horizontal) {
            if (from.action == Action::TrialBoss && sign > 0)
                return 6;
            if ((from.action == Action::Kit || from.action == Action::TrialLaunch) && sign < 0)
                return trialBoss;
        }
        const auto axis = [&](const Button &b) { return horizontal ? b.x + b.w * .5f : b.y + b.h * .5f; };
        const auto perp = [&](const Button &b) { return horizontal ? b.y + b.h * .5f : b.x + b.w * .5f; };
        int closest = focus;
        float bestCost = 1e8f;
        for (int i = 0; i < int(buttons.size()); ++i) {
            const auto &to = buttons[i];
            if (i == focus || !to.enabled)
                continue;
            const float delta = sign * (axis(to) - axis(from));
            const float extent = .5f * (horizontal ? from.w + to.w : from.h + to.h);
            const float sideDistance = std::abs(perp(from) - perp(to));
            const float across = .5f * (horizontal ? from.h + to.h : from.w + to.w);
            if (std::abs(delta) < extent - 1.f)
                continue;
            const bool aligned = sideDistance < across;
            if (!aligned && (horizontal || delta < 0))
                continue;
            const float cost =
                (delta < 0 ? 5000.f : 0.f) + delta - extent + (aligned ? 0.f : 1700.f) + sideDistance * .36f;
            if (cost < bestCost) {
                closest = i;
                bestCost = cost;
            }
        }
        return closest;
    }
    void button(float x, float y, float w, float h, std::string_view label, Action a, int index = 0,
                bool primary = false) {
        int id = int(buttons.size());
        buttons.push_back({x, y, w, h, a, index, std::string(label)});
        const bool hot = !xr && inCombat()   ? device == Device::Keyboard && hit(hoverX, hoverY) == id
                         : xr && inCombat()  ? hit(uiX, uiY) == id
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
        flatButton(buttons.back(), primary, hot);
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
    void cards();
    void flatButton(const Button &b, bool primary, bool hot);
    void flatTitle();
    void flatHangar();
    void flatControls();
    void trials();
    void settings();
    void exitPrompt();
    void soundRoom();
    void audition();
    void about();
    void hud();
    void sidePanels();
    void projectDisplay();
    void stats();
    void workshop();
    void editor();
    void confirmation();
    void backdrop();
    void fit(float x, float y, float size, float width, std::string_view text, Color color,
             bool serif = false, bool center = false);
    void nav(std::string_view text = "");
    void paintCard(int index, float x, float w);
    void heading(std::string_view kicker, std::string_view title, std::string_view desc);
    void sigil(std::string_view key, float x, float y, float size, Color color);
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
        if (w.canParley())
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
                      i == 0 ? (relativeHand ? "Rest your open hand, then move it left, right, forward or "
                                               "back. Hold still to stop."
                                             : "Pinch the playfield and drag to steer. Release to stop.")
                      : run && run->mode == Mode::FirstContact
                          ? tr("Auto-fire is on. Point and pinch to aim manually. Either hand can select menus.",
                               "初戦は自動射撃。指で狙ってつまむと手動照準。メニューはどちらの手でも選べます。")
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
        button(56, 590, 450, 66, relativeHand ? "Steering / Hand position" : "Steering / Pinch and drag",
               Action::Steering);
        if (!feedback.empty())
            draw.wrap(530, 616, 685, 23, feedback, amber);
        else if (eyeSupported)
            draw.wrap(530, 616, 685, 23, "Look at a button and pinch to choose it.", muted);
        button(56, 670, 285, 76, "Back", Action::Back, 0, true);
        if (helpReturn == Screen::Title)
            button(915, 670, 295, 76, "Exit game", Action::Exit);
    }
    void render() {
        draw.vertices.clear();
        buttons.clear();
        if (screen == Screen::Title) {
            arena(draw, nullptr, Airframe::Vanguard, clock, xr);
            if (xr) {
                console::plate(draw, 22, 20, 578, 756, 33, rgb(82, 104, 107));
                console::plate(draw, 25, 23, 572, 750, 31, rgb(12, 28, 36));
                draw.rect(54, 100, 510, 1, lineColor);
                draw.text(57, 72, 18, "LIVING COVENANT", brass, false, 3.4f);
                draw.text(53, 210, 126, "NEMESIS", ivory, true, 1);
                draw.text(53, 322, 126, "PACT", brass, true, 1);
                if (savedRun)
                    button(57, 386, 487, 70, "Continue expedition", Action::Continue, 0, true);
                else
                    draw.text(57, 416, 29, "Point at the table. Pinch to confirm.", ivory);
                button(57, 474, 487, 70, "Make first contact", Action::First, 0, !savedRun);
                button(57, 560, 248, 67, "Full campaign", Action::Campaign);
                button(321, 560, 223, 67, tr("Pact trials", "契約試練"), Action::Trials);
                button(57, 648, 235, 55, "Flight controls", Action::Help);
                button(309, 648, 235, 55, draw.japanese ? "English" : "日本語", Action::Language);
                button(363, 35, 181, 55, tr("Settings", "設定"), Action::Settings);
                if (best)
                    draw.text(59, 754, 20, "Best score  " + num(best), muted);
                console::plate(draw, 720, 710, 518, 57, 10, rgb(14, 32, 41));
                draw.text(746, 748, 24, "THE NOTARY  /  VERDIGRIS BASTION", brass, false, 1.4f);
            } else
                flatTitle();
        } else if (screen == Screen::Hangar) {
            flatHangar();
        } else if (screen == Screen::Controls) {
            if (xr)
                xrControls();
            else
                flatControls();
        } else if (screen == Screen::Trials) {
            trials();
        } else if (screen == Screen::Settings) {
            settings();
        } else if (screen == Screen::SoundRoom) {
            soundRoom();
        } else if (screen == Screen::Quit) {
            exitPrompt();
        } else if (screen == Screen::Privacy || screen == Screen::Credits) {
            about();
        } else if (screen == Screen::Shop) {
            workshop();
        } else if (screen == Screen::Terms) {
            editor();
        } else if (screen != Screen::Run) {
            confirmation();
        } else if (run->phase == Phase::Combat) {
            arena(draw, run.get(), run->currentAirframe(), clock, xr);
            if (xr)
                xrHud();
            else {
                sidePanels();
                hud();
            }
        } else if (run->phase == Phase::Dead || run->phase == Phase::Won)
            stats();
        else
            cards();
        // Keep status text off the combat controls. The same message stays
        // visible in pause, results and menus until the write succeeds.
        if (!inCombat() && !xr) {
            const char *status = nullptr;
            if (profile.empty() && unreadablePilot)
                status = tr("Saves offline. Restore access and restart.",
                            "保存先を確認し、ゲームを再起動してください。");
            else if ((checkpointError || unreadableCheckpoint) &&
                     (unreadablePilot || profileResult == PilotWrite::Failed))
                status = tr("Cannot save pilot or expedition.", "記録と遠征を保存できません。");
            else if (checkpointError)
                status = tr("Expedition not saved. Check storage.",
                            "遠征を保存できません。空き容量を確認してください。");
            else if (unreadableCheckpoint)
                status = tr("Cannot read expedition. Restart or replace it.",
                            "遠征を読み込めません。再起動するか上書きしてください。");
            else if (unreadablePilot)
                status = tr("Cannot read pilot. Records will not be saved.",
                            "記録を読み込めません。記録の保存を停止中です。");
            else if (profileResult == PilotWrite::Failed)
                status = tr("Settings and records not saved. Check storage.",
                            "設定と記録を保存できません。空き容量を確認してください。");
            else if (profileResult == PilotWrite::PrimaryOnly)
                status =
                    tr("Pilot saved. Backup unavailable.", "記録を保存しました。予備の保存に失敗しました。");
            else if (clock < recoveryNoticeUntil)
                status = tr("Pilot restored from backup.", "予備の保存データから記録を復元しました。");
            if (status) {
                draw.rect(576, 768, 695, 32, rgb(8, 17, 25));
                fit(586, 792, largeText ? 24.f : 21.f, 675, status,
                    unreadablePilot || checkpointError || unreadableCheckpoint || profileResult == PilotWrite::Failed
                        ? red
                        : brass,
                    false, true);
            }
        }
        if (xr) {
            if (inCombat() && input.followHand) {
                const float x = std::clamp(input.targetX, pilotMinX, pilotMaxX);
                const float y = std::clamp(input.targetY, pilotMinY, pilotMaxY);
                if (std::hypot(x - run->p.x, y - run->p.y) > 16) {
                    draw.line(run->p.x, run->p.y, x, y, 2, rgb(87, 160, 183), 2);
                    draw.ring(x, y, 10, 2.5f, rgb(133, 216, 251), 3, 4);
                }
            } else if (leftX >= 0 && leftY >= 0 &&
                       (inCombat() || std::hypot(leftX - hoverX, leftY - hoverY) > 23))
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
        } else if (device == Device::Keyboard && hoverX >= 0 && hoverY >= 0 && inCombat() && !automatic) {
            draw.ring(hoverX, hoverY, 8, 1.8f, ivory, PACT_UI_Z, 20);
            draw.disc(hoverX, hoverY, 1.6f, mint);
        }
        if (side && !xr) {
            if (!inCombat())
                sidePanels();
            projectDisplay();
        }
        dirty = false;
    }
    void event(std::string_view name, float x, float y) {
        if (!std::isfinite(x) || !std::isfinite(y))
            return;
        if (name == "audio-lost" || name == "audio-ready") {
            hostAudioBlocked = name == "audio-lost";
            if (hostAudioBlocked) {
                previewEvent = 0;
                previewRemaining = 0;
                audio.update(run.get(), true, false, true);
            }
            return;
        }
        if (name == "touch" || name == "pad" || name == "keyboard") {
            Device next = name == "pad" ? Device::Pad : name == "touch" ? Device::Touch : Device::Keyboard;
            if (device != next) {
                device = next;
                if (!xr)
                    hoverX = hoverY = -1;
                aimStickX = aimStickY = 0;
                dirty = true;
            }
            return;
        }
        if (name == "aim-stick") {
            aimStickX = std::clamp(x, -1.f, 1.f);
            aimStickY = std::clamp(y, -1.f, 1.f);
            return;
        }
        if (name == "foreground" || name == "click" || name == "accept" || name == "pause" ||
            name == "back" || name == "xr-ui-click")
            suspended = false;
        if (name == "foreground")
            return;
        if (name == "xr-steer-lost") {
            if (input.followHand && inCombat() && run->p.dash <= 0)
                run->p.vx = run->p.vy = 0;
            input.followHand = false;
            return;
        }
        if (name == "xr-steer-offset") {
            if (xr && relativeHand && inCombat() && !demo && std::isfinite(x) && std::isfinite(y)) {
                if (!input.followHand) {
                    originX = run->p.x;
                    originY = run->p.y;
                }
                input.followHand = true;
                input.targetX = originX + x * arenaWidth;
                input.targetY = originY + y * arenaHeight;
            }
            return;
        }
        if (name == "suspend") {
            silenceInputs();
            retrySave();
            previewEvent = 0;
            previewRemaining = 0;
            suspended = true;
            hoverX = hoverY = leftX = leftY = rightX = rightY = uiX = uiY = -1;
            audio.update(run.get(), mutedAudio, false, true);
            if (screen == Screen::Run && run->phase != Phase::Dead && run->phase != Phase::Won)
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
                if (id >= 0 && canPress(buttons[id])) {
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
            const float px = arenaX(x), py = y * 800;
            if (name == "aim") {
                hoverX = px;
                hoverY = py;
                if (x >= 0 && y >= 0) {
                    input.aimX = std::clamp(px, 0.f, 1280.f);
                    input.aimY = py;
                }
            }
            if (dirty)
                render();
            int id = hit(px, py);
            if (id >= 0) {
                focus = id;
                dirty = true;
                if (name == "click" && canPress(buttons[id])) {
                    pressTime = clock;
                    pressX = px;
                    pressY = py;
                    auto b = buttons[id];
                    use(b.action, b.index);
                }
            }
            return;
        }
        if (name == "pause") {
            if (screen == Screen::Pause)
                resumeFlight();
            else if (screen == Screen::Run && run->phase != Phase::Dead && run->phase != Phase::Won)
                enter(Screen::Pause);
            return;
        }
        if (name == "back") {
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
        const bool isCard = screen == Screen::Run && run && !run->choices.empty();
        const int cardCount = isCard ? int(run->choices.size()) : 0;
        auto confirmationIndex = [&] {
            return cardCount + int(run->phase == Phase::Parley && run->canChoose(selected));
        };
        if (focus >= n)
            focus = 0;
        if (isCard && (name == "left" || name == "right") && focus < int(run->choices.size())) {
            const int count = int(run->choices.size());
            focus = (focus + (name == "left" ? count - 1 : 1)) % count;
            selected = focus;
        } else if (isCard && name == "down" && focus < int(run->choices.size())) {
            selected = focus;
            focus = confirmationIndex();
        } else if (isCard && name == "up" && focus >= cardCount && buttons[focus].action != Action::Pause) {
            focus = selected;
        } else if (!xr && (name == "up" || name == "left" || name == "down" || name == "right")) {
            focus = adjacent(name);
            if (isCard && focus < cardCount)
                focus = selected;
        } else if (name == "up" || name == "left" || name == "down" || name == "right") {
            const int step = (name == "up" || name == "left") ? n - 1 : 1;
            for (int remaining = n; remaining > 0; --remaining) {
                focus = (focus + step) % n;
                if (buttons[focus].enabled)
                    break;
            }
        }
        if (screen == Screen::Trials && focus < 6)
            trialBoss = focus;
        if (name == "accept") {
            const auto b = buttons[focus % n];
            if (canPress(b)) {
                use(b.action, b.index);
                if (b.action == Action::Select)
                    focus = confirmationIndex();
                if (b.action == Action::TrialBoss)
                    focus = 8;
            }
        }
        dirty = true;
    }
    void update(float dt) {
        dt = std::clamp(dt, 0.f, .16f);
        advanceDecisionClock(dt);
        clock += dt;
        if (screen == Screen::Run && countdown > 0) {
            countdown = std::max(0.f, countdown - dt);
            input.parry = input.dash = input.nova = false;
        } else if (screen == Screen::Run) {
            if (run->phase == Phase::Combat) {
                constexpr float step = 1.f / 120.f;
                accumulator += dt;
                while (accumulator + .00000001f >= step && run->phase == Phase::Combat) {
                    bool directional = pad() && (aimStickX != 0 || aimStickY != 0);
                    if (directional) {
                        input.aimX = run->p.x + aimStickX * 500;
                        input.aimY = run->p.y + aimStickY * 500;
                    }
                    input.autoAim = (automatic || run->mode == Mode::FirstContact) && !directional &&
                                    !(xr && fire && hoverX >= 0);
                    input.shoot = input.autoAim || fire;
                    const float oldX = run->p.x, oldY = run->p.y;
                    run->step(step, demo ? demoInput(*run) : input);
                    if (input.followHand && run->p.dash > 0) {
                        // A dash moves the flight origin with the pilot. A stationary hand
                        // therefore holds the new position instead of undoing the dodge.
                        originX += run->p.x - oldX;
                        originY += run->p.y - oldY;
                        input.targetX += run->p.x - oldX;
                        input.targetY += run->p.y - oldY;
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
        audio.setVolumes(volume[0] * .1f, volume[1] * .1f, volume[2] * .1f);
        const bool paused = hostAudioBlocked || suspended || screen == Screen::Pause || screen == Screen::Abandon ||
                            (run && (screen == Screen::Controls || screen == Screen::Settings ||
                                     screen == Screen::Privacy || screen == Screen::Credits));
        if (screen == Screen::SoundRoom) {
            const bool silent = hostAudioBlocked || suspended || mutedAudio;
            if (!silent)
                musicTime += dt;
            if (silent || !volume[0] || !volume[2]) {
                previewRemaining = 0;
                previewEvent = 0;
            }
            const float warning = effectIndex == 0 ? previewRemaining : 0;
            audio.listen({cue, variation % 3, variation == 3, previewMusic, previewEvent, warning},
                         silent);
            previewEvent = 0;
            previewRemaining = std::max(0.f, previewRemaining - dt);
        } else
            audio.update(run.get(), mutedAudio, screen == Screen::Hangar || screen == Screen::Trials, paused);
        render();
    }
};
#include "flight_ui.inl"
#include "sound_room.inl"
extern "C" {
#if defined(__wasi__)
extern "C" const short *pact_web_audio(PactGame *game, int frames, int rate) {
    static short buffer[4096 * 2]{};
    if (game && frames > 0 && frames <= 4096)
        game->audio.renderWeb(buffer, frames, rate);
    return buffer;
}
#endif
PactGame *pact_game_create() {
    auto *g = new PactGame;
    g->render();
    return g;
}
void pact_game_configure(PactGame *g, const char *folder, const char *lang) {
    if (g)
        g->configure(folder, lang);
}
void pact_game_set_privacy_link_enabled(PactGame *g, bool enabled) {
    if (!g)
        return;
    g->privacyLinkEnabled = enabled;
    g->privacyLinkRequested = false;
    g->dirty = true;
}
bool pact_game_take_privacy_link_request(PactGame *g) {
    if (!g || !g->privacyLinkEnabled || !g->privacyLinkRequested)
        return false;
    g->privacyLinkRequested = false;
    return true;
}
void pact_game_configure_xr(PactGame *g, bool passthrough, bool opaque, bool gaze) {
    if (!g)
        return;
    g->xr = true;
    g->side = 0;
    g->roomSupported = passthrough;
    g->opaqueSupported = opaque;
    g->eyeSupported = gaze;
    if (!gaze)
        g->eye = false;
    g->dirty = true;
}
void pact_game_set_display_size(PactGame *g, int width, int height) {
    if (!g || g->xr || width <= 0 || height <= 0)
        return;
    // Quantize wide layouts in pairs of display pixels so the arena stays centred.
    const int side = int(std::clamp(int64_t(width) * 400 / height - 640, int64_t(0), int64_t(544)));
    if (side == g->side)
        return;
    g->side = side;
    g->hoverX = g->hoverY = g->pressX = g->pressY = -1;
    g->pressTime = -1;
    g->dirty = true;
}
bool pact_game_in_combat(const PactGame *g) {
    return g && g->inCombat();
}
bool pact_game_audio_requested(const PactGame *g) {
    return g && !g->mutedAudio && g->volume[0] > 0 && (g->volume[1] > 0 || g->volume[2] > 0);
}
bool pact_game_left_handed(const PactGame *g) {
    return g && g->leftHanded;
}
uint32_t pact_game_button_count(PactGame *g) {
    if (!g)
        return 0;
    if (g->dirty)
        g->render();
    return uint32_t(g->buttons.size());
}
uint32_t pact_game_button_id(PactGame *g, uint32_t i) {
    if (i >= pact_game_button_count(g))
        return 0;
    const auto &b = g->buttons[i];
    if (!b.enabled)
        return 0;
    const uint32_t phase = g->run ? uint32_t(g->run->phase) : 0u;
    return ((uint32_t(g->screen) + 1u) << 24) | (phase << 20) | ((uint32_t(b.action) + 1u) << 12) |
           (uint32_t(b.index) + 1u);
}
bool pact_game_button_focused(PactGame *g, uint32_t i) {
    return i < pact_game_button_count(g) && g->buttons[i].enabled && !g->inCombat() && int(i) == g->focus;
}
bool pact_game_button_selected(PactGame *g, uint32_t i) {
    if (i >= pact_game_button_count(g))
        return false;
    const auto &b = g->buttons[i];
    return b.enabled && ((b.action == Action::Select && b.index == g->selected) ||
                         (b.action == Action::TrialBoss && b.index == g->trialBoss));
}
bool pact_game_button(PactGame *g, uint32_t i, float *x, float *y, float *w, float *h, char *utf8,
                      uint32_t capacity) {
    if (!g || !x || !y || !w || !h || !utf8 || !capacity || i >= pact_game_button_count(g))
        return false;
    const auto &b = g->buttons[i];
    auto label = g->draw.japanese ? localJapanese(b.name) : b.name;
    if (label.empty() || label.size() >= capacity || !b.enabled)
        return false;
    *x = b.x + g->side;
    *y = b.y;
    *w = b.w;
    *h = b.h;
    std::memcpy(utf8, label.c_str(), label.size() + 1);
    return true;
}
bool pact_game_is_button(PactGame *g, float u, float v) {
    if (!g || u < 0 || u > 1 || v < 0 || v > 1)
        return false;
    if (g->dirty)
        g->render();
    return g->hit(g->arenaX(u), v * 800) >= 0;
}
bool pact_game_wants_room(const PactGame *g) {
    return g && g->roomSupported && (g->room || !g->opaqueSupported);
}
bool pact_game_wants_ui_gaze(const PactGame *g) {
    return g && g->eye && g->eyeSupported;
}
bool pact_game_uses_relative_hand(const PactGame *g) {
    return g && g->xr && g->relativeHand;
}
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
void pact_game_destroy(PactGame *g) {
    if (g)
        g->retrySave();
    delete g;
}
const PactVertex *pact_game_vertices(PactGame *g, uint32_t *count) {
    if (g->dirty)
        g->render();
    *count = uint32_t(g->draw.vertices.size());
    return g->draw.vertices.data();
}
int pact_game_width(PactGame *g) {
    return g ? g->canvasWidth() : 1280;
}
int pact_game_height(PactGame *) {
    return 800;
}
void pact_game_event(PactGame *g, const char *action, float x, float y) {
    if (g && action)
        g->event(action, x, y);
}
void pact_game_update(PactGame *g, float dt) {
    if (g)
        g->update(dt);
}
bool pact_game_wants_exit(const PactGame *g) {
    return g && g->quit;
}
}
