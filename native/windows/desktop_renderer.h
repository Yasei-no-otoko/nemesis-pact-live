#pragma once

#include <windows.h>
#include "../render/render_worker.h"

namespace pact {

// The game, HWND and XInput are owned by the UI thread. All flat Vulkan
// objects, including diagnostic strings, belong to the render thread.
class DesktopOutput {
  public:
    DesktopOutput(HWND window, HINSTANCE instance) : window(window), instance(instance) {}

    void wake() const { PostMessageW(window, WM_NULL, 0, 0); }

    bool prepare(uint32_t width, uint32_t height) {
        if (!presenter) {
            PactConfig config{};
            config.window = window;
            config.instance = instance;
            config.user = this;
            config.log = [](void *user, const char *message) {
                static_cast<DesktopOutput *>(user)->lastLog = message;
                OutputDebugStringA(message);
                OutputDebugStringA("\n");
            };
            presenter = pact_create(&config);
            if (!presenter)
                throw std::runtime_error(lastLog);
        }
        const auto status = pact_prepare_flat(presenter, width, height);
        if (status == PACT_FLAT_FAILED)
            throw std::runtime_error(lastLog);
        return status == PACT_FLAT_READY;
    }

    void draw(const RenderPacket &frame) {
        if (!pact_frame_vertices(presenter, frame.vertices.data(), uint32_t(frame.vertices.size()),
                                 frame.width, frame.height))
            throw std::runtime_error(lastLog);
    }

    void close() noexcept {
        pact_destroy(presenter);
        presenter = nullptr;
    }

  private:
    HWND window;
    HINSTANCE instance;
    PactPresenter *presenter = nullptr;
    std::string lastLog;
};

inline bool pumpWindowEvents() {
    bool quit = false;
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        if (message.message == WM_QUIT)
            quit = true;
        else {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    return !quit;
}

// WSI can send synchronous messages to the window owner during teardown.
// Keep dispatching them until the worker has released the surface. This
// guard also covers exceptions thrown while copying a frame on the UI side.
template <class Worker> struct WindowShutdown {
    Worker &renderer;
    bool *closing = nullptr;
    ~WindowShutdown() {
        if (closing)
            *closing = true;
        renderer.requestStop();
        while (!renderer.closed()) {
            pumpWindowEvents();
            MsgWaitForMultipleObjectsEx(0, nullptr, 8, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        }
    }
};

using DesktopWorker = RenderWorker<DesktopOutput>;

} // namespace pact
