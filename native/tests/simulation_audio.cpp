#include "../audio/mixer.h"
#include "../audio/audio.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace pact;
using PCM = std::vector<std::int16_t>;
constexpr int rate = 24000;

void require(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}
PCM render(Mixer &m, MixState scene, int frames, int block = 480) {
    PCM result(frames * 2);
    for (int pos = 0; pos < frames; pos += block) {
        m.render(result.data() + 2 * pos, std::min(block, frames - pos), rate, scene);
        scene.effects = 0;
    }
    return result;
}
double rms(const PCM &pcm) {
    double energy = 0;
    for (auto s : pcm)
        energy += double(s) * s;
    return std::sqrt(energy / pcm.size());
}
std::uint64_t digest(const PCM &pcm) {
    std::uint64_t hash = 1469598103934665603ull;
    for (auto s : pcm)
        hash = (hash ^ std::uint16_t(s)) * 1099511628211ull;
    return hash;
}
void soundtrack() {
    std::set<std::uint64_t> hashes;
    for (int cue = 0; cue < 17; ++cue) {
        Mixer first, second;
        MixState scene{cue, 0, false, 80};
        const auto a = render(first, scene, 2 * rate);
        require(a == render(second, scene, 2 * rate, 197), "score changed with device buffer length");
        require(rms(a) > 50, "inaudible cue");
        bool stereo = false;
        for (std::size_t i = 0; i < a.size(); i += 2)
            stereo |= a[i] != a[i + 1];
        require(stereo, "missing stereo image");
        hashes.insert(digest(a));
    }
    require(hashes.size() == 17, "duplicate soundtrack cue");
    for (int cue = 4; cue <= 14; cue += 2) {
        std::set<std::uint64_t> layers;
        for (int phase = 0; phase < 3; ++phase) {
            Mixer m;
            MixState scene{cue, 0, false, 80};
            scene.bossPhase = phase;
            layers.insert(digest(render(m, scene, rate)));
        }
        require(layers.size() == 3, "missing boss phase arrangement");
    }
}
void soundRoom() {
    std::set<std::string> titles;
    for (int i = 0; i < 17; ++i) {
        require(*Audio::trackName(i) && titles.insert(Audio::trackName(i)).second, "missing track name");
        require(Audio::trackBpm(i) >= 40 && Audio::trackBpm(i) <= 250, "invalid track tempo");
        Listening pick;
        pick.cue = i;
        pick.phase = 4;
        const auto state = Audio::preview(pick);
        const bool boss = i >= 4 && i <= 14 && !(i % 2);
        require(state.preview && state.cue == i && state.bossPhase == (boss ? 2 : 0), "wrong preview");
        Mixer preview, live;
        auto matching = state;
        matching.preview = false;
        require(render(preview, state, rate / 3) == render(live, matching, rate / 3),
                "preview does not match live arrangement");
    }
    require(std::string(Audio::trackName(0)) == "Before the First Signature" && Audio::trackBpm(10) == 120,
            "score metadata order");
    for (int i : {-1, 17, 999}) {
        require(!*Audio::trackName(i) && !Audio::trackBpm(i), "invalid track metadata");
        require(Audio::preview(Listening{i}).cue == -1, "invalid track playback");
    }
    require(Audio::scene(nullptr).cue == 0 && Audio::scene(nullptr, true).cue == 1, "menu and hangar");
    Listening solo;
    solo.cue = 6;
    solo.parley = true;
    solo.music = false;
    Mixer isolated, combat;
    require(rms(render(isolated, Audio::preview(solo), rate / 8)) == 0, "solo leaked music");
    solo.effect = unsigned(Effect::Warning);
    solo.warningSeconds = 1.f;
    const auto alarm = Audio::preview(solo);
    require(rms(render(isolated, alarm, rate / 8)) > 100, "parley muted the preview alarm");
    auto inGame = alarm;
    inGame.preview = false;
    require(rms(render(combat, inGame, rate / 8)) == 0, "preview override leaked into the game");
    solo.effect = 0;
    solo.warningSeconds = 0;
    const auto stopped = render(isolated, Audio::preview(solo), rate / 8);
    require(std::all_of(stopped.begin() + 2 * rate / 100, stopped.end(), [](auto x) { return !x; }),
            "preview alarm ignored cancellation");
    solo.effect = unsigned(Effect::Amend);
    require(rms(render(isolated, Audio::preview(solo), rate / 4)) > 100, "solo effect missing");
    Audio muted;
    muted.listen(solo, true);
    muted.listen(Listening{-1}, false);
}
void effects() {
    constexpr Effect all[]{Effect::Shoot, Effect::Dash, Effect::Parry, Effect::Reflect, Effect::Perfect,
                           Effect::Hurt, Effect::Kill, Effect::Nova, Effect::Breach, Effect::Heal,
                           Effect::Signed, Effect::Amend, Effect::Upgrade, Effect::Warning,
                           Effect::Laser, Effect::Victory, Effect::Death};
    std::set<std::uint64_t> hashes;
    for (Effect e : all) {
        Mixer m;
        MixState scene{4, unsigned(e)};
        scene.music = 0;
        scene.warningSeconds = e == Effect::Warning ? .95f : 0;
        const auto pcm = render(m, scene, rate);
        require(rms(pcm) > 20, "inaudible isolated effect");
        hashes.insert(digest(pcm));
    }
    require(hashes.size() == std::size(all), "duplicate effects");

    // These clustered impacts must not stack copies of the same transient.
    for (Effect e : {Effect::Perfect, Effect::Reflect, Effect::Shoot, Effect::Kill}) {
        Mixer a, b;
        MixState scene{6, unsigned(e)};
        render(a, scene, rate / 100);
        render(b, scene, rate / 100);
        auto repeated = render(a, scene, rate / 20);
        scene.effects = 0;
        require(repeated == render(b, scene, rate / 20), "event cooldown bypassed");
    }
    Mixer a, b;
    MixState alarm{6, unsigned(Effect::Warning)};
    alarm.music = 0;
    alarm.warningSeconds = .95f;
    auto far = render(a, alarm, rate / 10);
    alarm.warningSeconds = .12f;
    require(far != render(b, alarm, rate / 10), "warning ignores time to impact");
    alarm.warningSeconds = 0;
    alarm.effects = 0;
    auto cancelled = render(a, alarm, rate / 10);
    require(std::all_of(cancelled.begin() + 2 * rate / 100, cancelled.end(), [](auto x) { return x == 0; }),
            "warning survives cancelled attack");

    Mixer tail;
    MixState seal{4, unsigned(Effect::Signed)};
    seal.music = 0;
    render(tail, seal, rate / 20);
    seal.cue = 2;
    seal.effects = 0;
    require(rms(render(tail, seal, rate / 4)) > 100, "track switch cut the seal tone short");
}
void transport() {
    Mixer a, b;
    MixState scene{14};
    scene.master = .45f;
    render(a, scene, rate * 2 / 3);
    render(b, scene, rate * 2 / 3);
    require(rms(render(a, MixState{-1, unsigned(Effect::Nova)}, rate)) == 0, "pause leaked sound");
    auto resumed = render(a, scene, rate);
    auto uninterrupted = render(b, scene, rate);
    auto skip = 2 * rate / 100;
    require(std::equal(resumed.begin() + skip, resumed.end(), uninterrupted.begin() + skip),
            "pause restarted or advanced the music");

    // Device recovery suspends the active mixer with a single muted frame.
    // Neither a delayed note nor a warning may survive into the next output.
    for (bool preview : {false, true}) {
        Mixer route;
        MixState active{4, unsigned(Effect::Signed) | unsigned(Effect::Perfect) | unsigned(Effect::Warning)};
        active.preview = preview;
        active.music = 0;
        active.warningSeconds = .9f;
        require(rms(render(route, active, rate / 20)) > 100, "missing pre-disconnect effects");
        render(route, MixState{}, 1);
        active.effects = 0;
        active.warningSeconds = 0;
        require(rms(render(route, active, rate)) == 0, "old effects replayed after output restart");
        active.effects = unsigned(Effect::Reflect);
        require(rms(render(route, active, rate / 8)) > 100, "new effect lost after output restart");
    }

    // Cue 10 is 120 bpm. A parley ending 370ms into the first beat must restore
    // rhythm at 500ms. The melody continues in both renders.
    for (bool parley : {true, false}) {
        Mixer quiet, returning;
        MixState state{10};
        state.parley = parley;
        state.ceasefire = !parley;
        auto first = render(quiet, state, rate * 37 / 100);
        require(rms(first) > 150, "melody missing during negotiation or ceasefire");
        render(returning, state, rate * 37 / 100);
        auto open = state;
        open.parley = open.ceasefire = false;
        require(render(returning, open, rate / 10) == render(quiet, state, rate / 10),
                "drums resumed before the next beat");
        require(render(returning, open, rate / 4) != render(quiet, state, rate / 4),
                "drums never returned");
    }
}
void volumeAndPeak() {
    Mixer mute, noEffects, noMusic, reference;
    MixState scene{4, unsigned(Effect::Perfect)};
    scene.master = 0;
    require(rms(render(mute, scene, rate / 2)) == 0, "master mute leaked audio");
    scene.master = 1;
    scene.sfx = 0;
    auto music = render(noEffects, scene, rate);
    scene.effects = 0;
    require(music == render(reference, scene, rate), "muted effects change the music");
    scene.sfx = 1;
    scene.music = 0;
    require(rms(render(noMusic, scene, rate / 2)) == 0, "music mute leaked audio");
    scene.effects = unsigned(Effect::Reflect);
    require(rms(render(noMusic, scene, rate / 2)) > 50, "music mute also muted effects");

    Mixer stress;
    MixState loud{14, 0x1ffff, false, 100, true, false, 2, .2f};
    for (int sr : {22050, 24000, 44100, 48000, 96000}) {
        std::array<std::int16_t, 512> buffer{};
        int peak = 0;
        for (int i = 0; i < 60; ++i) {
            loud.cue = (i / 6) % 17;
            stress.render(buffer.data(), 256, sr, loud);
            for (auto s : buffer)
                peak = std::max(peak, std::abs(int(s)));
        }
        require(peak > 4000 && peak <= 27400, "missing output or peak exceeded headroom");
    }
}
} // namespace

int main() {
    soundtrack();
    soundRoom();
    effects();
    transport();
    volumeAndPeak();
    std::cout << "17 stereo cues, sound room metadata and isolation, 6 three-phase bosses, "
                 "17 effects, cancellation, beat-locked returns, "
                 "suspend, volume and peak tests at 5 sample rates passed.\n";
}
