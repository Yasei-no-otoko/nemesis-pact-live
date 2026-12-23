#include "mixer.h"
#include "audio.h"

#include <algorithm>
#include <cmath>

namespace pact {
namespace {
// Initialise before any device starts. No allocations, locks or file IO in render.
constexpr float tau = 6.28318530718f;
const auto sineTable = [] {
    std::array<float, 2049> table{};
    for (unsigned i = 0; i < table.size(); ++i)
        table[i] = std::sin(tau * i / 2048);
    return table;
}();
float sine(float phase) {
    float pos = phase * 2048;
    unsigned index = unsigned(pos), cell = index & 2047;
    return sineTable[cell] + (sineTable[cell + 1] - sineTable[cell]) * (pos - float(index));
}
// Polynomial correction at the saw's edge keeps the driven bass and strings
// from folding high harmonics back into the audible range.
float saw(float phase, float width) {
    float v = 1 - 2 * phase;
    if (phase < width) {
        float p = phase / width - 1;
        v -= p * p;
    } else if (phase > 1 - width) {
        float p = (phase - 1) / width + 1;
        v += p * p;
    }
    return v;
}
int degree(int n, const int scale[7]) {
    return scale[(n % 7 + 7) % 7] + 12 * int(std::floor(n / 7.f));
}
float hz(int midi) {
    return 440 * std::exp2((midi - 69) / 12.f);
}
struct Stereo {
    float l = 0, r = 0;
    void add(float v, float pan) {
        l += v * (1 - pan * .64f);
        r += v * (1 + pan * .64f);
    }
};
} // namespace

// Stereo crossing echoes and a short four-delay diffusion network. Only the
// pitched music enters the room. A cancelled alarm never echoes over the next shot.
struct Mixer::Space {
    std::array<std::array<float, 4608>, 4> room{};
    std::array<std::array<float, 32768>, 2> echo{};
    int pos[6]{}, length[6]{};
    float damped[4]{};
    Stereo repeats{};

    void configure(int rate) {
        constexpr float times[]{.0297f, .0361f, .0409f, .0457f, .231f, .319f};
        for (int j = 0; j < 6; ++j) {
            pos[j] = 0;
            length[j] = std::clamp(int(rate * times[j]), 1, j < 4 ? 4608 : 32768);
        }
        for (auto &line : room)
            line.fill(0);
        for (auto &line : echo)
            line.fill(0);
        for (auto &v : damped)
            v = 0;
        repeats = {};
    }
    void process(Stereo &m) {
        for (int j = 0; j < 4; ++j)
            damped[j] += .42f * (room[j][pos[j]] - damped[j]);
        float a = damped[0] + damped[1], b = damped[0] - damped[1];
        float c = damped[2] + damped[3], d = damped[2] - damped[3];
        room[0][pos[0]] = m.l + (a + c) * .335f;
        room[1][pos[1]] = m.r + (b + d) * .335f;
        room[2][pos[2]] = m.l + (a - c) * .335f;
        room[3][pos[3]] = m.r + (b - d) * .335f;
        repeats.l += .33f * (echo[0][pos[4]] - repeats.l);
        repeats.r += .33f * (echo[1][pos[5]] - repeats.r);
        echo[0][pos[4]] = m.r + .26f * repeats.r;
        echo[1][pos[5]] = m.l + .26f * repeats.l;
        m.l += .116f * (a + d) + .20f * repeats.l;
        m.r += .116f * (c - b) + .20f * repeats.r;
        float side = .24f * (m.l - m.r);
        m.l += side;
        m.r -= side;
        for (int j = 0; j < 6; ++j)
            if (++pos[j] == length[j])
                pos[j] = 0;
    }
};

Mixer::Mixer() : space(std::make_unique<Space>()) {
}
Mixer::~Mixer() = default;

void Mixer::add(Bus bus, Instrument kind, float frequency, float duration, float gain, float pan,
                float delay, float endHz) {
    // Separate reservations prevent gunfire or a large chord from stealing a
    // perfect-reflection cue. Within each reservation, reuse quiet tails first.
    constexpr int limits[]{0, 32, 48, 64, 80};
    auto first = voices.begin() + limits[int(bus)];
    auto last = voices.begin() + limits[int(bus) + 1];
    auto next = std::find_if(first, last, [](const Voice &v) { return !v.remaining; });
    if (next == last)
        next = std::min_element(first, last, [](const Voice &a, const Voice &b) {
            return a.gain + (a.delay > 0) < b.gain + (b.delay > 0);
        });
    auto &v = *next;
    v = {};
    v.inst = kind;
    v.bus = bus;
    v.freq = std::min(.24f, frequency / rate);
    v.remaining = std::max(1, int(duration * rate));
    v.delay = int(delay * rate);
    v.gain = gain;
    v.pan = pan;
    v.sweep = endHz > 0 ? std::pow(std::min(.24f, endHz / rate) / v.freq, 1.f / v.remaining) : 1;
    using I = Instrument;
    bool bed = kind == I::Pad || kind == I::Choir;
    float onset = bed ? .095f : kind == I::Wide ? .017f : kind == I::Keys ? .008f : .002f;
    v.attack = 1.f / std::max(1.f, rate * std::min(duration * .2f, onset));
    v.release = 1.f / std::max(1.f, rate * std::min(duration * .4f, bed ? .21f : .012f));
    float loss = bed ? .75f : kind == I::Wide || kind == I::Drive || kind == I::Bass ? 2.5f : 4.3f;
    v.decay = std::exp(-loss / v.remaining);
    v.damp = std::exp(-1.f / (rate * (kind == I::Kick ? .011f : kind == I::Snare ? .021f : .093f)));
    switch (kind) {
    case I::Wide:
    case I::Pad:
    case I::Drive:
        v.ratio = kind == I::Pad ? 1.005f : .994f;
        v.air = 1 - std::exp(-tau * (kind == I::Drive ? 670.f : kind == I::Pad ? 1040.f : 2640.f) / rate);
        break;
    case I::Choir:
        // Tune the strongest partials to a vowel's first two resonances.
        v.ratio = .996f;
        v.filter = std::max(1.f, std::round(790 / frequency));
        v.air = std::max(2.f, std::round(1200 / frequency));
        break;
    case I::Metal: v.ratio = 2.756f; break;
    case I::Glass: v.ratio = 3.008f; break;
    case I::Bell: v.ratio = 2.709f; break;
    case I::Keys: v.ratio = 1.002f; break;
    case I::Noise:
    case I::Wind:
    case I::Snare:
    case I::Hat:
    case I::OpenHat: v.air = 1 - std::exp(-tau * v.freq); break;
    default: v.ratio = 2; break;
    }
}

float Mixer::sample(Voice &v) {
    using I = Instrument;
    if (v.delay) {
        --v.delay;
        return 0;
    }
    float pitch = v.freq;
    if (v.inst == I::Kick)
        pitch *= 1 + 3.2f * v.color;
    if (v.inst == I::Choir || v.inst == I::Wide)
        pitch *= 1 + .0034f * sine(v.age * (5.32f / rate));
    v.phase += pitch;
    v.phase -= int(v.phase);
    v.phase2 += pitch * v.ratio;
    v.phase2 -= int(v.phase2);
    v.freq *= v.sweep;
    float p = v.phase, q = v.phase2, s = sine(p), x = s;
    switch (v.inst) {
    case I::Pluck:
        x = .74f * s + v.color * (.31f * sine(q) + .24f * sine(3 * p) + .14f * sine(5 * p)) +
            v.color * v.color * .11f * sine(7 * p);
        break;
    case I::Metal:
        x = .54f * s + .35f * sine(q) + v.color * (.32f * sine(2 * p + q) + .14f * sine(6 * p));
        break;
    case I::Glass: x = .70f * s + .24f * sine(q) + .17f * v.color * sine(7 * p); break;
    case I::Bell:
        x = .69f * s + .21f * sine(2 * p) + v.color * (.29f * sine(q) + .12f * sine(2 * q + p));
        break;
    case I::Keys:
        x = .68f * sine(1 + p + .064f * v.color * sine(2 * q)) + .31f * sine(q) +
            .10f * v.color * sine(3 * p);
        break;
    case I::Wide:
        v.filter += v.air * (.62f * (saw(p, pitch) + saw(q, pitch * v.ratio)) - v.filter);
        x = v.filter + .30f * s + .18f * sine(2 * q);
        break;
    case I::Choir:
        x = .30f * s + .26f * sine(q) + .16f * sine(2 * q) + .215f * sine(v.filter * p) +
            .182f * sine(v.filter * q) + .19f * sine(v.air * q) + .10f * sine((v.air + 1) * p);
        break;
    case I::Pad:
        v.filter += v.air * (saw(q, pitch * v.ratio) - v.filter);
        x = .43f * s + .23f * sine(q) + .38f * v.filter + .086f * sine(2 * q);
        break;
    case I::Bass:
    case I::Drive:
        x = .81f * s + .32f * sine(q);
        if (v.inst == I::Drive) {
            v.filter += v.air * (saw(p, pitch) - v.filter);
            x = .72f * x + .54f * v.filter + (.18f + .11f * v.color) * sine(3 * p) +
                .12f * v.color * sine(5 * p);
        }
        break;
    case I::Kick: x = .94f * s + .17f * sine(q) + .19f * v.color * sine(7 * p); break;
    case I::Tom: x = .81f * s + .24f * sine(q) + .1f * v.color * sine(3 * p); break;
    case I::Buzz: x = .53f * s + .24f * sine(q) + .16f * sine(3 * p) + .15f * v.color * sine(5 * p); break;
    case I::Noise:
    case I::Wind:
    case I::Snare:
    case I::Hat:
    case I::OpenHat: {
        noiseState ^= noiseState << 13;
        noiseState ^= noiseState >> 17;
        noiseState ^= noiseState << 5;
        float white = float(noiseState) / 2147483648.f - 1;
        v.filter += v.air * (white - v.filter);
        x = v.inst == I::Wind ? v.filter : white - v.filter;
        if (v.inst == I::Snare)
            x = x * .74f + .61f * v.color * s;
        break;
    }
    case I::Sine: break;
    }
    float env = std::min({1.f, ++v.age * v.attack, v.remaining * v.release});
    float value = x * v.gain * env;
    v.gain *= v.decay;
    v.color *= v.damp;
    --v.remaining;
    return value;
}

struct Mixer::Track {
    int bpm, root, scale[7], chords[8], motif[16], answer[16], melody, bass, kick;
    float swing;
    Instrument lead;
    bool drive, ambient, boss, half, brokenBeat;
    const char *name;
};

const Mixer::Track &Mixer::track(int cue) {
    static constexpr Track tracks[] = {
#include "score.inc"
    };
    static_assert(sizeof(tracks) / sizeof(Track) == 17);
    return tracks[cue];
}

const char *Audio::trackName(int cue) {
    return cue >= 0 && cue < 17 ? Mixer::track(cue).name : "";
}
int Audio::trackBpm(int cue) {
    return cue >= 0 && cue < 17 ? Mixer::track(cue).bpm : 0;
}
// 16 ticks per bar. The 32-bar form moves from a call/answer, through a
// variation and a breakdown, to a final reprise. It never consumes gameplay RNG.
void Mixer::schedule(const MixState &scene) {
    using I = Instrument;
    const auto &t = track(current);
    const int bar = step / 16, tick = step % 16, part = bar / 8;
    step = (step + 1) % 512;
    const float beat = 60.f / t.bpm;
    const float swing = tick % 2 ? t.swing * beat / 4 : 0;
    untilStep += rate * beat / 4;
    if (!scene.parley && !scene.ceasefire && tick % 4 == 0)
        holdsRhythm = false;

    const int stage = current >= 3 && current <= 14 ? (current - 3) / 2 : -1;
    const int chord = t.chords[bar % 8];
    const int phase = t.boss ? scene.bossPhase : 0;
    const bool breakdown = part == 2 && !t.boss;
    const bool answer = (bar % 4 >= 2) != (part == 1);
    const auto &notes = answer ? t.answer : t.motif;
    auto at = [tick](int mask) { return (mask & (1 << tick)) != 0; };
    auto pitch = [&](int n) { return hz(t.root + 24 + degree(chord + n, t.scale)); };
    auto tone = [&](I inst, int n, float beats, float gain, float pan, float delay = 0.f) {
        add(Bus::Melody, inst, pitch(n), beat * beats, gain, pan, delay);
    };

    // The slower texture carries through ceasefires and renegotiation.
    if (!tick) {
        for (int i = 0; i < 3; ++i)
            tone(I::Pad, i * 2 - (i == 0 || (i == 2 && part == 1) ? 7 : 0), 4.25f,
                 t.ambient ? .070f : .053f, (i - 1) * .65f, i * .012f);
        if (stage == 2) {
            tone(I::Bell, -7, 3.6f, .14f, -.17f);
            tone(I::Bell, -14, 4.5f, .124f, .16f, .027f);
        }
        if (stage == 5 || current == 15)
            tone(I::Choir, 6, 3.7f, .050f, .35f);
        if (t.boss && phase == 2)
            tone(I::Wide, -3, 3.2f, .057f, -.31f);
    }
    if (at(t.melody) && (!breakdown || tick % 4 == 0 || t.ambient)) {
        int rank = 0;
        for (int i = 0; i < tick; ++i)
            rank += (t.melody >> i) & 1;
        int n = notes[(bar % 2) * 8 + rank];
        if (part == 3 && bar % 2)
            n += 7;
        float duration = t.ambient    ? 2.3f
                         : stage == 3 ? 1.58f
                         : stage == 4 ? .61f
                         : stage == 5 ? 1.17f
                                      : .94f;
        float strength = (t.boss ? .174f : .158f) * (tick % 4 ? .82f : 1.f);
        if (tick % 4 == 0 && rank % 2 == 0)
            duration *= 1.26f;
        if (t.lead == I::Wide && !t.boss)
            strength *= .87f;
        if (stage == 1 && tick >= 8)
            strength *= .58f;
        tone(t.lead, n, duration, strength, (rank % 2 ? .18f : -.17f), swing);
        if (stage == 5 || current == 15)
            tone(I::Pluck, n - 7, .83f, .079f, -.32f, .009f);
        if (phase >= 1 && rank % 2 == 0)
            tone(stage == 1 ? I::Choir : I::Keys, n - 5, .94f, .069f, .43f, swing);
    }

    // Individual replies: the opening vow, resonators, descending crown,
    // tidal piano, interlocking crystals and finally the combined ensemble.
    if (stage == 0 && (t.boss || bar % 4 == 3) && tick % 4 == 0) {
        constexpr int vow[]{0, 4, 8, 7};
        tone(I::Bell, vow[tick / 4], 1.4f, .073f, .34f);
    } else if (stage == 1 && tick == 8) {
        for (int n : {-5, 0, 4})
            tone(I::Choir, n, 2.56f, t.boss ? .133f : .106f, n * .14f);
    } else if (stage == 2 && tick % 4 == 0 && (part == 1 || phase > 0)) {
        constexpr int descent[]{7, 6, 4, 2};
        tone(I::Wide, descent[tick / 4] - 7, 1.22f, .082f, .29f);
    } else if (stage == 3 && (tick == 4 || tick == 12)) {
        tone(I::Keys, tick == 4 ? -3 : -5, 1.6f, .097f, tick == 4 ? -.5f : .5f);
        tone(I::Keys, tick == 4 ? 4 : 2, 1.3f, .071f, .24f, beat * .14f);
    } else if (stage == 4 && !at(t.melody) && (!breakdown || tick % 2)) {
        tone(I::Pluck, t.answer[15 - tick] - 7, .58f, .095f, tick < 8 ? -.62f : .62f);
        if (phase == 2 && tick % 2)
            tone(I::Glass, t.answer[tick] + 2, .49f, .048f, .42f);
    } else if (stage == 5 && tick % 4 == 0) {
        constexpr I players[]{I::Pluck, I::Metal, I::Bell, I::Keys, I::Glass, I::Wide};
        constexpr int vow[]{0, 4, 8, 7};
        tone(players[bar % 6], vow[tick / 4], 1.27f, .094f, .4f);
        if (phase == 2 && bar % 2 == 0)
            for (int i = 0; i < 3; ++i)
                tone(players[(bar + 1 + i) % 6], vow[tick / 4] - (i ? 7 : 0), 1.1f, .042f, -.56f + .54f * i,
                     i * .009f);
    }
    if (holdsRhythm)
        return;

    const float base = pitch(-14);
    if (at(t.bass) && (!breakdown || tick % 8 == 0)) {
        const float f = tick == 14 ? base * 1.5f : (tick == 6 && phase > 0 ? base * 2 : base);
        add(Bus::Rhythm, t.drive ? I::Drive : I::Bass, f,
            beat * (t.ambient    ? 2.5f
                    : stage == 3 ? .99f
                                 : .63f),
            t.ambient ? .135f : .229f);
    }
    if (t.ambient)
        return;
    if (at(t.kick) && (!breakdown || !tick))
        add(Bus::Rhythm, I::Kick, 52, .29f, t.boss ? .436f : .375f, 0, swing);
    if ((t.half ? tick == 8 : tick == 4 || tick == 12) && !breakdown) {
        add(Bus::Rhythm, I::Snare, 185, .19f, t.boss ? .202f : .165f, .07f, swing, 120);
        if (t.brokenBeat)
            add(Bus::Rhythm, I::Noise, 1350, .096f, .082f, -.22f, swing + .013f);
    }
    if ((tick % 2 == 0 || scene.intensity > 62 || phase > 0) && (!breakdown || tick % 4 == 0)) {
        bool open = tick == 14 && scene.intensity > 45;
        add(Bus::Rhythm, open ? I::OpenHat : I::Hat, open ? 4300.f : 5400.f, open ? .20f : .058f,
            tick % 4 == 2 ? .081f : .049f, tick % 4 < 2 ? -.42f : .42f, swing);
    }
    if (stage == 2 && (tick == 12 || (phase == 2 && tick == 4))) {
        for (int i = 0; i < 3; ++i)
            add(Bus::Rhythm, I::Tom, 163.f - i * 29, .26f, .177f, (i - 1) * .48f, beat * i / 3,
                76 - i * 11.f);
    } else if (stage != 2 && bar % 8 == 7 && tick >= 12 && scene.intensity > 40)
        add(Bus::Rhythm, I::Tom, 162.f - 20 * (tick - 12), .22f, .155f, (tick - 13.5f) * .30f, swing, 69);
    if (scene.broken && !tick)
        add(Bus::Rhythm, I::Drive, base * .5f, beat * 1.5f, .146f);
}

void Mixer::play(const MixState &scene) {
    using I = Instrument;
    const auto has = [&](Effect e) { return (scene.effects & unsigned(e)) != 0; };
    const auto fx = Bus::Effect, focus = Bus::Priority;
    const bool perfect = has(Effect::Perfect) && !perfectCooldown;
    const bool accent = perfect || has(Effect::Hurt) || has(Effect::Warning) || has(Effect::Laser);
    if (has(Effect::Shoot) && !shootCooldown && !accent) {
        shootCooldown = int(rate * .077f);
        float pan = (++shot & 1) ? -.17f : .17f;
        add(fx, I::Buzz, 508 + (shot % 3) * 17.f, .089f, .095f, pan, 0, 111);
        add(fx, I::Noise, 1520, .041f, .039f, pan);
    }
    if (has(Effect::Dash)) {
        add(fx, I::Wind, 2700, .18f, .28f, -.48f);
        add(fx, I::Wind, 1100, .18f, .21f, .48f, .053f);
        add(fx, I::Buzz, 377, .23f, .167f, 0, 0, 54);
    }
    if (has(Effect::Parry)) {
        add(fx, I::Sine, 328, .132f, .18f, 0, 0, 823);
        add(fx, I::Glass, 650, .135f, .09f, .22f, .016f);
    }
    if (has(Effect::Reflect) && !has(Effect::Perfect) && !reflectCooldown) {
        reflectCooldown = int(rate * .055f);
        add(fx, I::Bell, 830, .24f, .217f);
        add(fx, I::Noise, 3100, .077f, .132f);
    }
    if (perfect) {
        perfectCooldown = int(rate * .106f);
        reflectCooldown = int(rate * .083f);
        add(focus, I::Metal, 622, .172f, .184f);
        add(focus, I::Glass, 1244, .363f, .226f, -.16f, .012f);
        add(focus, I::Glass, 1865, .381f, .137f, .19f, .070f);
    }
    if (has(Effect::Hurt)) {
        add(focus, I::Wind, 3400, .235f, .55f);
        add(focus, I::Buzz, 188, .32f, .356f, 0, 0, 39);
        add(focus, I::Metal, 233, .20f, .16f, -.21f);
    }
    if (has(Effect::Kill) && !killCooldown && !accent) {
        killCooldown = int(rate * .044f);
        add(fx, I::Wind, 2600, .196f, .29f);
        add(fx, I::Tom, 152, .21f, .189f, 0, 0, 38);
    }
    if (has(Effect::Nova)) {
        // A short upward intake, then a widening shock wave with a phone-audible fifth.
        add(fx, I::Sine, 145, .13f, .245f, 0, 0, 936);
        add(focus, I::Kick, 52, .79f, .55f, 0, .062f);
        add(fx, I::Buzz, 244, .64f, .286f, 0, .072f, 64);
        for (int i : {-1, 1}) {
            add(fx, I::Wind, 1070, .71f, .47f, i * .75f, .083f);
            add(fx, I::Wide, 330.f + i, .88f, .13f, i * .68f, .11f, 83);
        }
    }
    if (has(Effect::Breach)) {
        // A brittle seal fractures into falling shards; no Nova bass sweep.
        add(focus, I::Noise, 1650, .144f, .337f);
        add(fx, I::Metal, 317, .315f, .178f, .12f, 0, 104);
        constexpr float shards[]{1611, 2773, 1218, 1982, 872, 735};
        for (int i = 0; i < 6; ++i)
            add(fx, I::Glass, shards[i], .317f, .147f - i * .012f, (i % 2 ? -.59f : .59f),
                .011f + .014f * i * i, shards[i] * .72f);
    }
    if (has(Effect::Heal) || has(Effect::Upgrade)) {
        bool upgrade = has(Effect::Upgrade);
        add(fx, I::Keys, upgrade ? 440.f : 659.f, .31f, .184f, -.13f);
        add(fx, I::Bell, upgrade ? 660.f : 988.f, .355f, .171f, .13f, .089f);
        if (upgrade)
            add(fx, I::Pluck, 880, .328f, .129f, 0, .164f);
    }
    if (has(Effect::Signed) || has(Effect::Amend)) {
        bool amended = has(Effect::Amend);
        // Wax stamp, paper, then the D-A-E-D vow. A counter-signature answers it.
        add(fx, I::Wind, 2700, .089f, .368f);
        add(focus, I::Tom, 201, .198f, .405f, 0, 0, 67);
        add(fx, I::Noise, 1300, .051f, .087f, .21f, .049f);
        constexpr int vow[]{0, 7, 14, 12}, answer[]{12, 14, 7, 12};
        for (int i = 0; i < 4; ++i)
            add(focus, amended ? I::Glass : I::Pluck,
                hz(track(current).root + 24 + (amended ? answer[i] : vow[i])), i == 3 ? .61f : .33f, .19f,
                (i - 1.5f) * .17f, .04f + .091f * i);
    }
    if (has(Effect::Laser)) {
        add(focus, I::Noise, 1470, .219f, .196f);
        add(focus, I::Buzz, 1174, .233f, .221f, 0, 0, 159);
        add(fx, I::Wind, 821, .338f, .33f, 0, .033f);
    }
    if (has(Effect::Victory) || has(Effect::Death)) {
        constexpr int win[]{62, 69, 76, 74, 78, 81}, loss[]{74, 69, 65, 62, 57, 50};
        bool won = has(Effect::Victory);
        for (int i = 0; i < 6; ++i)
            add(focus, won ? I::Bell : I::Keys, hz(won ? win[i] : loss[i]), .91f, .15f, (i - 2.5f) * .12f,
                i * (won ? .118f : .168f));
    }
    if (scene.sfx > 0 && (has(Effect::Hurt) || perfect))
        duckHold = int(rate * .092f);
}

void Mixer::render(std::int16_t *out, int frames, int sampleRate, const MixState &scene) {
    if (frames <= 0)
        return;
    if (scene.cue < 0 || scene.cue > 16 || sampleRate < 8000) {
        if (!suspended) {
            // Freeze the phrase and its ambience. Never replay queued gunfire on resume.
            for (auto &v : voices)
                if (v.bus == Bus::Effect || v.bus == Bus::Priority)
                    v.remaining = 0;
            shootCooldown = reflectCooldown = perfectCooldown = killCooldown = duckHold = 0;
            warningGain = entrance = 0;
            suspended = true;
        }
        std::fill_n(out, frames * 2, std::int16_t{});
        return;
    }
    if (sampleRate != rate) {
        if (rate) {
            untilStep *= double(sampleRate) / rate;
            voices = {};
            shootCooldown = reflectCooldown = perfectCooldown = killCooldown = duckHold = 0;
        }
        rate = sampleRate;
        space->configure(rate);
    }
    if (scene.cue != current) {
        // Retain the old chord's release and the SE tails during scene changes.
        for (auto &v : voices)
            if (v.bus == Bus::Melody || v.bus == Bus::Rhythm) {
                int fade = int(rate * (v.bus == Bus::Melody ? .164f : .081f));
                v.gain *= std::min(1.f, v.remaining * v.release);
                v.remaining = v.delay ? 0 : std::min(v.remaining, fade);
                v.release = 1.f / std::max(1, v.remaining);
            }
        current = scene.cue;
        step = 0;
        untilStep = 0;
        holdsRhythm = false;
    }
    if (suspended) {
        masterGain = scene.master;
        musicGain = scene.music;
        effectGain = scene.sfx;
        suspended = false;
    }
    if (scene.parley || scene.ceasefire)
        holdsRhythm = true;
    if (scene.effects && scene.sfx > 0)
        play(scene);

    // A single rising pulse follows the simulation's countdown, never the number
    // of simultaneous beams. When the threat disappears, release within 6 ms.
    // An explicit preview of the alarm is independent of the selected arrangement.
    const bool warning = scene.warningSeconds > 0 && (scene.preview || (!scene.parley && !scene.ceasefire));
    const float danger = warning ? 1 - std::min(scene.warningSeconds / 1.43f, 1.f) : 0;
    if (warning && ((scene.effects & unsigned(Effect::Warning)) || warningGain <= 0)) {
        pulsePhase = .25f;
        warningHz = 483 + 481 * danger;
    }
    const float fade = 1.f / (rate * .005f);
    const float volumeSpeed = 1.f / (rate * .012f);
    const float duckAttack = 1.f / (rate * .006f), duckRelease = 1.f / (rate * .107f);
    const float smooth = 1.f / (rate * .019f);
    for (int i = 0; i < frames; ++i) {
        if (untilStep <= 0)
            schedule(scene);
        --untilStep;
        shootCooldown -= shootCooldown > 0;
        reflectCooldown -= reflectCooldown > 0;
        perfectCooldown -= perfectCooldown > 0;
        killCooldown -= killCooldown > 0;
        Stereo music{}, drums{}, effects{};
        for (auto &v : voices) {
            if (!v.remaining)
                continue;
            auto &bus = v.bus == Bus::Melody ? music : v.bus == Bus::Rhythm ? drums : effects;
            bus.add(sample(v), v.pan);
        }
        space->process(music);

        warningGain = std::clamp(warningGain + (warning ? fade : -fade), 0.f, 1.f);
        if (warningGain > 0) {
            warningHz += (483 + 481 * danger - warningHz) * smooth;
            warningPhase += warningHz / rate;
            pulsePhase += (2.15f + 5.f * danger) / rate;
            warningPhase -= int(warningPhase);
            pulsePhase -= int(pulsePhase);
            float swell = .63f + .37f * sine(pulsePhase);
            effects.add(warningGain * swell * (.169f * sine(warningPhase) + .059f * sine(warningPhase * 2)),
                        0);
        }
        duck += duckHold ? (.63f - duck) * duckAttack : (1 - duck) * duckRelease;
        duckHold -= duckHold > 0;
        rhythm += ((holdsRhythm ? 0.f : 1.f) - rhythm) * smooth;
        entrance = std::min(1.f, entrance + fade);
        masterGain += (scene.master - masterGain) * volumeSpeed;
        musicGain += (scene.music - musicGain) * volumeSpeed;
        effectGain += (scene.sfx - effectGain) * volumeSpeed;
        float l = (music.l + drums.l * rhythm) * (musicGain * duck) + effects.l * effectGain;
        float r = (music.r + drums.r * rhythm) * (musicGain * duck) + effects.r * effectGain;
        float gain = 1.22f * masterGain * entrance;
        l *= gain;
        r *= gain;
        // Stereo-linked peak control. Leave headroom for overlapping warnings,
        // explosions and the final boss chord, without moving the stereo image.
        float peak = std::max(std::fabs(l), std::fabs(r));
        float target = peak > .835f ? .835f / peak : 1.f;
        limiter = std::min(target, limiter + (1.f - limiter) * duckRelease);
        out[2 * i] = std::int16_t(l * limiter * 32767);
        out[2 * i + 1] = std::int16_t(r * limiter * 32767);
    }
}
} // namespace pact
