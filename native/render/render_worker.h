#pragma once

#include "pact_present.h"
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace pact {

// A single packet, handed back and forth. PactGame may rebuild its vertices
// when a touch or accessibility query arrives, even while Vulkan is stalled.
struct RenderPacket {
    uint32_t width, height;
    PactInsets insets{};
    std::vector<PactVertex> vertices;
};

// The UI thread alone drives the game and calls submit(). Vulkan never runs
// under the mailbox mutex. Even a driver ignoring its own timeout cannot hold
// up input or the pause command. The window outlives the renderer.
template <class Output> class RenderWorker {
  public:
    enum class State { Busy, Requested, Queued, Failed };

    template <class... Args>
    RenderWorker(uint32_t width, uint32_t height, Args &&...args)
        : output(std::forward<Args>(args)...), frame{width, height, {}, {}},
          worker(&RenderWorker::run, this) {}

    ~RenderWorker() {
        requestStop();
        worker.join();
    }

    void requestStop() {
        {
            std::lock_guard<std::mutex> lock(mutex);
            stopping = true;
        }
        changed.notify_one();
    }

    bool closed() const {
        std::lock_guard<std::mutex> lock(mutex);
        return finished;
    }

    State state() const {
        std::lock_guard<std::mutex> lock(mutex);
        return stage;
    }

    std::string error() const {
        std::lock_guard<std::mutex> lock(mutex);
        return failure;
    }

    void pause(bool value) {
        {
            std::lock_guard<std::mutex> lock(mutex);
            paused = value;
            // Never deliver an unconsumed combat frame on foregrounding.
            if (paused && stage == State::Queued)
                stage = State::Requested;
        }
        changed.notify_one();
    }

    void submit(const PactVertex *data, uint32_t count, uint32_t width, uint32_t height, PactInsets insets) {
        std::lock_guard<std::mutex> lock(mutex);
        if (stage != State::Requested || paused || stopping || (count && !data) || !width || !height)
            throw std::logic_error("Invalid frame submission");
        frame.width = width;
        frame.height = height;
        frame.insets = insets;
        if (count)
            frame.vertices.assign(data, data + count);
        else
            frame.vertices.clear();
        stage = State::Queued;
        changed.notify_one();
    }

  private:
    mutable std::mutex mutex;
    std::condition_variable changed;
    State stage = State::Busy;
    bool paused = false, stopping = false, finished = false;
    std::string failure;
    Output output;
    RenderPacket frame;
    // Last member so the worker cannot see uninitialized state.
    std::thread worker;

    bool running() {
        std::unique_lock<std::mutex> lock(mutex);
        changed.wait(lock, [&] { return stopping || !paused; });
        return !stopping;
    }

    bool request() {
        std::unique_lock<std::mutex> lock(mutex);
        if (stopping)
            return false;
        stage = State::Requested;
        lock.unlock();
        output.wake();
        lock.lock();
        changed.wait(lock, [&] { return stopping || (!paused && stage == State::Queued); });
        if (stopping)
            return false;
        stage = State::Busy;
        return true;
    }

    void run() {
        try {
            while (running()) {
                const auto before = std::chrono::steady_clock::now();
                if (!output.prepare(frame.width, frame.height)) {
                    // Some drivers report NOT_READY immediately.
                    if (std::chrono::steady_clock::now() - before < std::chrono::milliseconds(1))
                        std::this_thread::sleep_for(std::chrono::milliseconds(1));
                    continue;
                }
                if (!request())
                    break;
                output.draw(frame);
            }
        } catch (const std::exception &e) {
            {
                std::lock_guard<std::mutex> lock(mutex);
                failure = e.what();
                stage = State::Failed;
            }
            output.wake();
        }
        output.close();
        std::lock_guard<std::mutex> lock(mutex);
        finished = true;
    }
};
} // namespace pact
