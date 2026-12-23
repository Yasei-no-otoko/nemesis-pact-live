#include "../render/flat_frame.h"
#include <iostream>
#include <stdexcept>

namespace {
using Frame = pact::FlatFrame;
void expect(bool value, const char *what) {
    if (!value)
        throw std::runtime_error(what);
}

struct Surface {
    Frame::Acquire next = Frame::Acquire::Ready;
    Frame::Present result = Frame::Present::Done;
    uint32_t image{};
    int acquires{}, submits{}, presents{}, rebuilds{}, busy{}, sample{-1};
    bool held{}, drawing{}, lost{};

    Frame::Acquire acquire(uint32_t &index, uint64_t wait) {
        expect(!held && !drawing && wait > 0 && wait <= 8'000'000, "unsafe acquire");
        ++acquires;
        if (next == Frame::Acquire::Ready || next == Frame::Acquire::Suboptimal) {
            held = true;
            index = image = (acquires + 1) % 3;
        }
        return next;
    }
    void submit(uint32_t index, int vertices) {
        expect(held && !drawing && index == image, "reuse of busy GPU memory");
        drawing = true;
        sample = vertices;
        ++submits;
    }
    bool drawComplete(uint64_t wait) {
        expect(held && drawing && wait > 0 && wait <= 8'000'000, "invalid fence wait");
        if (lost)
            throw std::runtime_error("device lost");
        if (busy > 0) {
            --busy;
            return false;
        }
        drawing = false;
        return true;
    }
    Frame::Present present(uint32_t index) {
        expect(held && !drawing && index == image, "presented the wrong image");
        held = false;
        ++presents;
        return result;
    }
    void rebuild() {
        expect(!held && !drawing, "swapchain rebuilt with a frame still in flight");
        ++rebuilds;
    }
};
} // namespace

int main() {
    Frame frame;
    Surface s;
    expect(frame.prepare(s) && frame.prepare(s) && s.acquires == 1, "acquired twice");
    frame.submit(s, 11);
    expect(s.presents == 1 && !s.held, "fast GPU delayed by one frame");

    // A six-second GPU stall must not own the input looper for six seconds.
    s.busy = 1501;
    expect(frame.prepare(s), "second image");
    frame.submit(s, 12);
    int serviced = 0;
    for (; serviced < 1500; ++serviced) {
        expect(!frame.prepare(s), "restarted a pending frame");
        expect(s.acquires == 2 && s.submits == 2 && s.presents == 1, "duplicated Vulkan work");
    }
    expect(serviced * Frame::waitNs >= 5'000'000'000ULL, "test shorter than input deadline");
    s.next = Frame::Acquire::Retry;
    expect(!frame.prepare(s) && s.presents == 2 && !s.held, "old image not released exactly once");
    s.next = Frame::Acquire::OutOfDate;
    expect(!frame.prepare(s) && s.rebuilds == 1 && !s.held, "outdated acquire");

    s.next = Frame::Acquire::Suboptimal;
    s.busy = 1;
    expect(frame.prepare(s), "suboptimal image still usable");
    frame.submit(s, 13);
    expect(s.rebuilds == 1, "premature swapchain replacement");
    s.result = Frame::Present::Rebuild;
    s.next = Frame::Acquire::Ready;
    expect(frame.prepare(s) && s.rebuilds == 2 && s.presents == 3, "rebuild exactly once after present");
    frame.submit(s, 14);
    expect(s.rebuilds == 3 && s.sample == 14 && !s.held, "new image was stale");

    bool rejected = false;
    try { frame.submit(s, 15); } catch (const std::logic_error &) { rejected = true; }
    expect(rejected, "submitted without a ready image");
    expect(frame.prepare(s), "last image");
    s.lost = true;
    bool failed = false;
    try { frame.submit(s, 16); } catch (const std::runtime_error &) { failed = true; }
    expect(failed && s.presents == 4, "driver failure hidden as a timeout");
    std::cout << "Flat Vulkan: immediate, " << serviced << " pending polls, resize and device loss passed\n";
}
