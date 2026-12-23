#pragma once
#include "../game/sound_event.h"
#include <array>
#include <cstdint>
#include <memory>

namespace pact {

// A snapshot prepared by the game. No game-world objects enter an audio callback.
struct MixState {
    // -1 freeze/silence, 0 title, 1 hangar, 2 interlude, 3..14 sector/boss, 15 win, 16 defeat.
    int cue = -1;
    unsigned effects = 0;
    bool ceasefire = false;
    int intensity = 20;
    bool broken = false;
    bool parley = false;
    int bossPhase = 0;
    // Zero cancels the warning, positive values track the nearest pending laser.
    float warningSeconds = 0;
    float master = 1, music = 1, sfx = 1;
    bool preview = false;
};

class Mixer {
  public:
    Mixer();
    ~Mixer();
    Mixer(const Mixer &) = delete;
    Mixer &operator=(const Mixer &) = delete;
    void render(std::int16_t *stereo, int frames, int sampleRate, const MixState &state);
    void render(std::int16_t *out, int frames, int sampleRate, int cue, unsigned effects, bool ceasefire,
                int intensity, bool broken) {
        MixState scene{cue, effects, ceasefire, intensity, broken};
        if (effects & unsigned(Effect::Warning))
            scene.warningSeconds = 1;
        render(out, frames, sampleRate, scene);
    }

  private:
    enum class Instrument {
        Sine,
        Buzz,
        Noise,
        Wind,
        Pluck,
        Metal,
        Bell,
        Keys,
        Glass,
        Wide,
        Choir,
        Pad,
        Bass,
        Drive,
        Kick,
        Snare,
        Hat,
        OpenHat,
        Tom
    };
    enum class Bus { Melody, Rhythm, Effect, Priority };
    struct Voice {
        Instrument inst{};
        Bus bus{};
        float phase = 0, phase2 = 0, freq = 0, ratio = 1, sweep = 1, gain = 0, decay = 1;
        float pan = 0, attack = 0, release = 0, filter = 0, air = 0, color = 1, damp = 1;
        int delay = 0, remaining = 0, age = 0;
    };
    struct Track;
    friend class Audio;
    static const Track &track(int cue);
    struct Space;
    std::unique_ptr<Space> space;
    std::array<Voice, 80> voices{};
    int current = -1, step = 0, rate = 0, duckHold = 0;
    int shootCooldown = 0, reflectCooldown = 0, perfectCooldown = 0, killCooldown = 0;
    unsigned shot = 0;
    double untilStep = 0;
    std::uint32_t noiseState = 0x4217abd3;
    float duck = 1, rhythm = 1, entrance = 0;
    float warningPhase = 0, pulsePhase = 0, warningGain = 0, warningHz = 0;
    float masterGain = 1, musicGain = 1, effectGain = 1;
    float limiter = 1;
    bool holdsRhythm = false, suspended = true;
    void add(Bus bus, Instrument instrument, float hz, float duration, float gain, float pan = 0,
             float delay = 0, float endHz = 0);
    float sample(Voice &v);
    void schedule(const MixState &state);
    void play(const MixState &state);
};
} // namespace pact
