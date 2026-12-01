#pragma once
#include <memory>

namespace pact {
class Simulation;

class Audio {
  public:
    Audio();
    ~Audio();
    Audio(const Audio &) = delete;
    Audio &operator=(const Audio &) = delete;
    // Called from the game thread. A null run selects the title score.
    void update(Simulation *run, bool silent = false);

  private:
    struct Device;
    std::unique_ptr<Device> device;
};
} // namespace pact
