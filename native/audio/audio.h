#pragma once
#include <memory>

namespace pact {
class Simulation;
struct MixState;

// The sound room sends an effect only on its trigger frame. A laser warning
// follows the remaining countdown, supplied on every subsequent frame.
struct Listening {
    int cue = 0, phase = 0;
    bool parley = false, music = true;
    unsigned effect = 0;
    float warningSeconds = 0;
};

class Audio {
  public:
    Audio();
    ~Audio();
    Audio(const Audio &) = delete;
    Audio &operator=(const Audio &) = delete;
    // Game thread only. A null run selects the title or hangar score.
    void update(Simulation *run, bool silent = false, bool hangar = false, bool paused = false);
    void listen(const Listening &state, bool silent);
    // Same cue and effect selection for the device and offline captures.
    // Snapshots never consume the simulation's pending effects.
    static MixState scene(const Simulation *run, bool hangar = false, int previousCue = -1,
                          int previousPhase = 0);
    static MixState preview(const Listening &state);
    static const char *trackName(int cue);
    static int trackBpm(int cue);
    void setVolumes(float master, float music, float effects);
#if defined(__wasi__)
    void renderWeb(short *output, int frames, int rate);
#endif

  private:
    struct Device;
    void publish(const MixState &state);
    std::unique_ptr<Device> device;
    float masterLevel = 1, musicLevel = 1, effectLevel = 1;
};
} // namespace pact
