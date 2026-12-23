#include "../render/render_worker.h"
#include <iostream>

namespace {
using namespace std::chrono_literals;

void expect(bool value, const char *what) {
    if (!value)
        throw std::runtime_error(what);
}

// A blocked driver does not even return VK_TIMEOUT. Explicit barriers keep
// this test deterministic, with a deadline only to catch deadlocks.
struct Trace {
    std::mutex mutex;
    std::condition_variable changed;
    const std::thread::id looper = std::this_thread::get_id();
    std::thread::id owner{};
    int prepares{}, wakes{}, draws{}, closes{}, retries{};
    bool blockPrepare{}, blockWake{}, blockDraw{}, failPrepare{}, failDraw{};
    bool timedOut{}, wrongOwner{};
    uint32_t prepareWidth{}, prepareHeight{};
    pact::RenderPacket image{};

    void event() {
        const auto here = std::this_thread::get_id();
        if (owner == std::thread::id{})
            owner = here;
        if (looper == here || owner != here)
            wrongOwner = true;
        changed.notify_all();
    }

    void gate(std::unique_lock<std::mutex> &lock, bool &blocked) {
        if (!changed.wait_for(lock, 5s, [&] { return !blocked; }))
            timedOut = true;
    }

    void release(bool &blocked) {
        std::lock_guard<std::mutex> lock(mutex);
        blocked = false;
        changed.notify_all();
    }

    template <class Condition> void wait(Condition condition) {
        std::unique_lock<std::mutex> lock(mutex);
        expect(changed.wait_for(lock, 5s, condition), "render thread did not reach barrier");
    }

    void checkShutdown() {
        expect(closes == 1 && !wrongOwner, "renderer operation on wrong thread, or leaked window");
        expect(!timedOut, "looper could not service input while renderer was blocked");
    }
};

struct Driver {
    Trace &trace;
    explicit Driver(Trace &t) : trace(t) {}

    bool prepare(uint32_t width, uint32_t height) {
        std::unique_lock<std::mutex> lock(trace.mutex);
        ++trace.prepares;
        trace.prepareWidth = width;
        trace.prepareHeight = height;
        trace.event();
        trace.gate(lock, trace.blockPrepare);
        if (trace.failPrepare)
            throw std::runtime_error("surface unavailable");
        return trace.prepares > trace.retries;
    }
    void wake() {
        std::unique_lock<std::mutex> lock(trace.mutex);
        ++trace.wakes;
        trace.event();
        trace.gate(lock, trace.blockWake);
    }
    void draw(const pact::RenderPacket &frame) {
        std::unique_lock<std::mutex> lock(trace.mutex);
        ++trace.draws;
        trace.event();
        trace.gate(lock, trace.blockDraw);
        if (trace.failDraw)
            throw std::runtime_error("device unavailable");
        trace.image = frame;
    }
    void close() {
        std::lock_guard<std::mutex> lock(trace.mutex);
        ++trace.closes;
        trace.event();
    }
};

using Worker = pact::RenderWorker<Driver>;
using State = Worker::State;

void expectRejected(Worker &worker) {
    try {
        worker.submit(nullptr, 0, 1280, 800, {});
        throw std::runtime_error("accepted an unsolicited frame");
    } catch (const std::logic_error &) {
    }
}

void stalledDriver() {
    Trace t;
    t.blockPrepare = t.blockWake = t.blockDraw = true;
    t.retries = 3;
    {
        Worker worker(1280, 800, t);
        t.wait([&] { return t.prepares == 1; });
        // Even with a completely stuck driver, looper callbacks can finish.
        for (int i = 0; i < 1000; ++i) {
            expect(worker.state() == State::Busy, "unsafe publish during prepare");
            worker.pause(true);
            worker.pause(false);
        }
        expectRejected(worker);
        t.release(t.blockPrepare);
        t.wait([&] { return t.wakes == 1; });
        expect(worker.state() == State::Requested && t.prepares == 4, "wrong number of acquire polls");
        PactVertex vertex{42, 12, 1, 9};
        worker.submit(&vertex, 1, 1280, 800, {});
        expect(worker.state() == State::Queued, "packet not handed off");
        worker.pause(true);
        expect(worker.state() == State::Requested, "queued combat frame survived pause");
        expectRejected(worker);
        t.release(t.blockWake);
        worker.pause(false);
        vertex.x = 73;
        worker.submit(&vertex, 1, 1800, 800, {40, 0, 10, 27});
        t.wait([&] { return t.draws == 1; });
        vertex.x = 99;
        expectRejected(worker);
        expect(worker.state() == State::Busy, "reused a frame while drawing");
        worker.pause(true);
        t.release(t.blockDraw);
        worker.pause(false);
        t.wait([&] { return t.wakes == 2; });
        expect(t.image.vertices.size() == 1 && t.image.vertices[0].x == 73, "borrowed or stale vertices");
        expect(t.image.width == 1800 && t.image.insets.left == 40 && t.image.insets.bottom == 27 &&
                   t.prepareWidth == 1800 && t.prepareHeight == 800,
               "safe area and viewport became detached from frame");
        worker.pause(true);
        // Destroy while waiting for geometry, as a backgrounded surface does.
    }
    t.checkShutdown();
    expect(t.draws == 1, "posted a stale image during window destruction");
}

void failure(bool beforeDrawing) {
    Trace t;
    t.failPrepare = beforeDrawing;
    t.failDraw = !beforeDrawing;
    {
        Worker worker(1280, 800, t);
        if (!beforeDrawing) {
            t.wait([&] { return t.wakes == 1; });
            worker.submit(nullptr, 0, 1280, 800, {});
        }
        t.wait([&] { return t.closes == 1; });
        expect(worker.state() == State::Failed, "renderer failure looked like a timeout");
        expect(worker.error() == (beforeDrawing ? "surface unavailable" : "device unavailable"),
               "lost renderer diagnostic");
        expect(t.wakes == (beforeDrawing ? 1 : 2), "failure did not wake looper");
        expectRejected(worker);
    }
    t.checkShutdown();
}

void repeatedHandoffs() {
    Trace t;
    {
        Worker worker(1280, 800, t);
        for (int i = 1; i <= 256; ++i) {
            t.wait([&] { return t.wakes == i; });
            if (i > 1)
                expect(t.image.vertices.front().rgba == uint32_t(i - 1), "wrong handoff order");
            const PactVertex vertex{10, 20, 30, uint32_t(i)};
            worker.submit(&vertex, 1, 1280 + (i % 2) * 560, 800, {});
        }
        t.wait([&] { return t.wakes == 257; });
    }
    t.checkShutdown();
    expect(t.draws == 256 && t.image.vertices.front().rgba == 256, "dropped or duplicated frame");
}
} // namespace

int main() {
    stalledDriver();
    failure(true);
    failure(false);
    repeatedHandoffs();
    std::cout << "Flat render worker: blocked driver, pause, resize, teardown, failures and 256 frames passed\n";
}
