#pragma once

#include <cstdint>
#include <stdexcept>

namespace pact {

// Both flat Vulkan presenters preserve a swapchain image across timeouts,
// never a borrowed CPU vertex pointer. Only a signalled submit fence permits
// reuse of commands and buffers. The app can service events between polls.
class FlatFrame {
  public:
    static constexpr uint64_t waitNs = 4'000'000;
    enum class Acquire { Retry, Ready, Suboptimal, OutOfDate };
    enum class Present { Done, Rebuild };

    template<class Surface> bool prepare(Surface &surface) {
        if (stage == Stage::Submitted && !finish(surface))
            return false;
        if (stage == Stage::Ready)
            return true;
        const auto result = surface.acquire(image, waitNs);
        if (result == Acquire::Retry)
            return false;
        if (result == Acquire::OutOfDate) {
            surface.rebuild();
            return false;
        }
        suboptimal = result == Acquire::Suboptimal;
        stage = Stage::Ready;
        return true;
    }

    template<class Surface, class Frame> void submit(Surface &surface, const Frame &frame) {
        if (stage != Stage::Ready)
            throw std::logic_error("No swapchain image ready for submission");
        surface.submit(image, frame);
        stage = Stage::Submitted;
        // Fast GPUs present on this same iteration, without extra frames in flight.
        finish(surface);
    }

  private:
    enum class Stage { Idle, Ready, Submitted } stage = Stage::Idle;
    uint32_t image{};
    bool suboptimal{};

    template<class Surface> bool finish(Surface &surface) {
        if (!surface.drawComplete(waitNs))
            return false;
        const auto posted = surface.present(image);
        stage = Stage::Idle;
        if (suboptimal || posted == Present::Rebuild)
            surface.rebuild();
        return true;
    }
};

} // namespace pact
