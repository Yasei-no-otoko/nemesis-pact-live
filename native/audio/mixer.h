#pragma once
#include "../game/sound_event.h"
#include <array>
#include <cstdint>

namespace pact {
class Mixer {
  public:
    // Set cue (-1 silence; 0 title; 1 hangar; 2 interlude; 3..14 sector/boss;
    // 15 victory; 16 defeat) and pending effects on the device thread only.
    void render(std::int16_t *stereo, int frames, int rate, int cue, unsigned effects, bool ceasefire,
                int intensity, bool broken);

  private:
    enum class Instrument {
        Sine,
        Triangle,
        Saw,
        Noise,
        Pluck,
        Metal,
        Bell,
        Keys,
        Glass,
        Wide,
        Pad,
        Bass,
        Drive,
        Kick,
        Snare,
        Hat,
        OpenHat,
        Tom
    };
    struct Voice {
        Instrument inst = Instrument::Sine;
        float phase = 0, phase2 = 0, frequency = 0, sweep = 1, gain = 0, decay = 1, pan = 0;
        int delay = 0, remaining = 0, age = 0, attack = 0;
    };
    std::array<Voice, 64> voices{};
    int voiceIndex = 0, current = -1, step = 0, rate = 48000;
    double untilStep = 0;
    std::uint32_t noiseState = 0x4217abd3;
    void add(Instrument, float hz, float duration, float gain, float pan = 0, float delay = 0,
             float endHz = 0);
    void schedule(int cue, bool ceasefire, int intensity, bool broken);
    void play(unsigned effects);
};
} // namespace pact
