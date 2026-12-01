#include "mixer.h"

#include <algorithm>
#include <cmath>

namespace pact {
namespace {
float sine(float phase) {
    static const auto table = [] {
        std::array<float, 1024> values{};
        for (int i = 0; i < 1024; i++)
            values[i] = std::sin(i * 6.283185307f / 1024);
        return values;
    }();
    return table[unsigned(phase * 1024) & 1023];
}
float triangle(float p) { return 1 - 4 * std::fabs(p - std::floor(p) - .5f); }
int degree(int n, const int scale[7]) { return scale[(n % 7 + 7) % 7] + 12 * int(std::floor(n / 7.f)); }
float hz(int midi) { return 440 * std::exp2((midi - 69) / 12.f); }
} // namespace
void Mixer::add(Instrument kind, float frequency, float duration, float gain, float pan, float delay,
                float endHz) {
    auto &v = voices[voiceIndex++ % voices.size()];
    v = {};
    v.inst = kind;
    v.frequency = frequency / rate;
    v.remaining = std::max(1, int(duration * rate));
    v.delay = int(delay * rate);
    v.attack = std::max(1, int(rate * (kind == Instrument::Pad ? .15f : .004f)));
    v.gain = gain;
    v.pan = pan;
    v.decay = std::exp((kind == Instrument::Pad ? -1.8f : -5.f) / v.remaining);
    v.sweep = endHz > 0 ? std::pow(endHz / frequency, 1.f / v.remaining) : 1;
}
void Mixer::schedule(int cue, bool ceasefire, int intensity, bool broken) {
    struct Track {
        int bpm, root, scale[7], chords[8], motif[16], rhythm, bass, kick;
        float swing;
        Instrument lead;
        bool drive, ambient, boss, half, brokenBeat;
    };
    static constexpr Track tracks[] = {
#include "score.inc"
    };
    const auto &t = tracks[cue];
    int bar = (step / 16) % 32, tick = step++ % 16, part = bar / 8;
    const float beat = 60.f / t.bpm, swing = tick % 2 ? t.swing * beat / 4 : 0;
    untilStep += rate * beat / 4;
    int chord = t.chords[bar % 8], root = t.root + degree(chord, t.scale);
    bool breakdown = part == 2 && !t.boss;
    auto at = [tick](int mask) { return (mask & (1 << tick)) != 0; };
    if (tick == 0)
        for (int j = 0; j < 3; j++)
            add(Instrument::Pad,
                hz(t.root + 24 + degree(chord + j * 2 + (part == 3 && j == 2 ? 7 : 0), t.scale)), beat * 3.9f,
                .036f, (j - 1) * .55f);
    if (!ceasefire && at(t.bass) && (!breakdown || tick % 8 == 0))
        add(t.drive ? Instrument::Drive : Instrument::Bass, hz(root + (tick == 14 ? 7 : 0)),
            beat * (t.ambient ? 1.7f : .4f), t.ambient ? .11f : .22f);
    if (at(t.rhythm) && (!breakdown || tick % 4 == 0)) {
        int rank = 0;
        for (int j = 0; j < tick; j++)
            if (t.rhythm & (1 << j))
                ++rank;
        int idx = (bar % 2) * 8 + rank, transpose = (part == 1 && bar % 2) || part == 3 ? 7 : 0;
        float f = hz(t.root + 24 + degree(t.motif[idx % 16] + transpose, t.scale));
        add(t.lead, f,
            beat * (t.ambient                    ? 1.f
                    : t.lead == Instrument::Keys ? .75f
                                                 : .55f),
            t.boss ? .125f : .115f, std::sin((tick + bar) * .7f) * .24f, swing);
        if (t.boss && intensity > 55 && tick % 4 == 2)
            add(Instrument::Pluck, f / 2, beat * .25f, .045f, -.25f, swing);
    }
    if (!t.ambient && !ceasefire) {
        if (at(t.kick) && (!breakdown || !tick))
            add(Instrument::Kick, 145, .25f, t.boss ? .44f : .36f, 0, swing, 43);
        if ((t.half ? tick == 8 : tick == 4 || tick == 12) && !breakdown)
            add(Instrument::Snare, 168, .13f, t.boss ? .18f : .12f, 0, swing, 105);
        if (tick % (t.boss || intensity > 62 ? 1 : 2) == 0 && (!breakdown || tick % 4 == 0)) {
            bool open = tick == 14 && intensity > 45;
            add(open ? Instrument::OpenHat : Instrument::Hat, 6000, open ? .19f : .042f,
                tick % 4 == 2 ? .047f : .032f, tick % 4 < 2 ? -.32f : .32f, swing);
        }
        if (t.brokenBeat && (tick == 3 || tick == 11 || tick == 15) && intensity > 45)
            add(Instrument::Metal, hz(root + 36 + tick % 3 * 7), .075f, .035f, .5f, swing);
        if (bar % 8 == 7 && tick >= 12 && intensity > 40)
            add(Instrument::Tom, 145, .2f, .13f + (tick - 12) * .018f, (tick - 13.5f) * .15f, swing, 65);
        if (broken && tick == 0)
            add(Instrument::Drive, hz(t.root - 12), beat * .9f, .075f);
    }
    if (part == 3 && !ceasefire && tick % 4 == 2 && intensity > 50)
        add(Instrument::Bell, hz(root + 48 + int((tick / 4) % 2) * 7), beat * .6f, .033f,
            tick < 8 ? -.6f : .6f, swing);
    if (step == 512)
        step = 0;
}
void Mixer::play(unsigned bits) {
    auto has = [bits](Effect e) { return (bits & unsigned(e)) != 0; };
    using I = Instrument;
    if (has(Effect::Shoot))
        add(I::Triangle, 420, .055f, .055f, 0, 0, 170);
    if (has(Effect::Dash)) {
        add(I::Noise, 900, .14f, .13f);
        add(I::Sine, 240, .15f, .18f, 0, 0, 75);
    }
    if (has(Effect::Parry))
        add(I::Sine, 320, .11f, .11f, 0, 0, 700);
    if (has(Effect::Reflect)) {
        add(I::Sine, 1244, .22f, .25f);
        add(I::Triangle, 1661, .12f, .08f);
    }
    if (has(Effect::Hurt)) {
        add(I::Noise, 80, .25f, .5f);
        add(I::Saw, 140, .3f, .25f, 0, 0, 40);
    }
    if (has(Effect::Kill)) {
        add(I::Noise, 300, .14f, .16f);
        add(I::Triangle, 95, .16f, .17f, 0, 0, 28);
    }
    if (has(Effect::Nova) || has(Effect::Breach)) {
        add(I::Noise, 40, .45f, .6f);
        add(I::Sine, 65, .65f, .7f, 0, 0, 22);
        for (int i = 0; i < 3; i++)
            add(I::Triangle, float(220 + i * 110), .6f, .12f, 0, i * .06f, 70);
    }
    if (has(Effect::Heal)) {
        add(I::Sine, 659, .18f, .2f);
        add(I::Sine, 988, .25f, .17f, 0, .1f);
    }
    if (has(Effect::Signed)) {
        const int notes[] = {220, 330, 440, 660};
        for (int i = 0; i < 4; i++)
            add(I::Triangle, float(notes[i]), .4f, .17f, 0, i * .07f);
    }
    if (has(Effect::Laser)) {
        add(I::Noise, 1700, .18f, .16f);
        add(I::Saw, 110, .3f, .08f, 0, 0, 55);
    }
    if (has(Effect::Victory)) {
        int notes[] = {261, 329, 392, 523, 659, 784};
        for (int i = 0; i < 6; i++)
            add(I::Triangle, float(notes[i]), .9f, .18f, 0, i * .14f);
    }
    if (has(Effect::Death)) {
        int notes[] = {220, 196, 164, 110};
        for (int i = 0; i < 4; i++)
            add(I::Triangle, float(notes[i]), .8f, .15f, 0, i * .2f);
    }
}
void Mixer::render(std::int16_t *out, int frames, int sampleRate, int cue, unsigned effects, bool ceasefire,
                   int intensity, bool broken) {
    rate = sampleRate;
    if (cue != current) {
        current = cue;
        step = 0;
        untilStep = 0;
        voices = {};
    }
    if (cue < 0 || cue > 16) {
        std::fill_n(out, frames * 2, 0);
        return;
    }
    play(effects);
    for (int i = 0; i < frames; i++) {
        if (untilStep <= 0)
            schedule(cue, ceasefire, intensity, broken);
        untilStep -= 1;
        float left = 0, right = 0;
        for (auto &v : voices) {
            if (v.remaining <= 0)
                continue;
            if (v.delay > 0) {
                --v.delay;
                continue;
            }
            v.phase += v.frequency;
            v.phase -= std::floor(v.phase);
            const float secondaryRatio = v.inst == Instrument::Glass   ? 3.005f
                                         : v.inst == Instrument::Metal ? 2.76f
                                         : v.inst == Instrument::Pad   ? 1.0046f
                                                                       : 2;
            v.phase2 += v.frequency * secondaryRatio;
            v.phase2 -= std::floor(v.phase2);
            v.frequency *= v.sweep;
            float value = sine(v.phase);
            switch (v.inst) {
            case Instrument::Triangle:
                value = triangle(v.phase);
                break;
            case Instrument::Saw:
                value = 2 * v.phase - 1;
                break;
            case Instrument::Drive:
                value = .72f * value + .28f * (2 * v.phase - 1);
                break;
            case Instrument::Pad:
                value = .58f * triangle(v.phase) + .42f * triangle(v.phase2);
                break;
            case Instrument::Wide:
                value = .25f * (2 * v.phase - 1) + .6f * triangle(v.phase);
                break;
            case Instrument::Bass:
            case Instrument::Keys:
                value = .8f * value + .2f * triangle(v.phase);
                break;
            case Instrument::Pluck:
                value = .82f * triangle(v.phase) + .18f * sine(v.phase2);
                break;
            case Instrument::Metal:
            case Instrument::Bell:
            case Instrument::Glass:
                value = .8f * value + .2f * sine(v.phase2);
                break;
            case Instrument::Noise:
            case Instrument::Snare:
            case Instrument::Hat:
            case Instrument::OpenHat:
                noiseState ^= noiseState << 13;
                noiseState ^= noiseState >> 17;
                noiseState ^= noiseState << 5;
                value = (static_cast<float>(noiseState) / 2147483648.f - 1) *
                        (v.inst == Instrument::Snare ? .8f : 1.f);
                if (v.inst == Instrument::Snare)
                    value += .2f * triangle(v.phase);
                break;
            default:
                break;
            }
            float sample = value * v.gain * std::min(1.f, float(++v.age) / v.attack);
            left += sample * (1 - v.pan * .6f);
            right += sample * (1 + v.pan * .6f);
            v.gain *= v.decay;
            --v.remaining;
        }
        out[i * 2] = std::int16_t(std::clamp(left * .52f, -1.f, 1.f) * 32767);
        out[i * 2 + 1] = std::int16_t(std::clamp(right * .52f, -1.f, 1.f) * 32767);
    }
}
} // namespace pact
