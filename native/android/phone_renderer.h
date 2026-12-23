#pragma once

#include "../render/render_worker.h"
#include <android/log.h>
#include <android/looper.h>
#include <android/native_window.h>
#include <pthread.h>

namespace pact {

// The window and looper outlive the Vulkan owner. Neither a JNIEnv nor the
// NativeActivity's game/input callbacks are shared with this thread.
class PhoneRenderer {
  public:
    PhoneRenderer(ANativeWindow *window, ALooper *looper) : window(window), looper(looper) {
        ANativeWindow_acquire(window);
        ALooper_acquire(looper);
    }
    ~PhoneRenderer() {
        ALooper_release(looper);
        ANativeWindow_release(window);
    }
    PhoneRenderer(const PhoneRenderer &) = delete;
    PhoneRenderer &operator=(const PhoneRenderer &) = delete;

    void wake() const { ALooper_wake(looper); }

    bool prepare(uint32_t width, uint32_t height) {
        if (!presenter) {
            pthread_setname_np(pthread_self(), "PactVulkan");
            PactConfig config{};
            config.window = window;
            config.user = this;
            config.log = [](void *user, const char *message) {
                static_cast<PhoneRenderer *>(user)->lastLog = message;
                __android_log_print(ANDROID_LOG_INFO, "NemesisPact", "%s", message);
            };
            presenter = pact_create(&config);
            if (!presenter)
                throw std::runtime_error(lastLog);
        }
        const auto status = pact_prepare_flat(presenter, width, height);
        if (status == PACT_FLAT_FAILED)
            recover();
        return status == PACT_FLAT_READY;
    }

    void draw(const RenderPacket &frame) {
        pact_set_safe_insets(presenter, frame.insets);
        if (!pact_frame_vertices(presenter, frame.vertices.data(), uint32_t(frame.vertices.size()),
                                 frame.width, frame.height))
            recover();
    }

    void close() {
        pact_destroy(presenter);
        presenter = nullptr;
    }

  private:
    ANativeWindow *window;
    ALooper *looper;
    PactPresenter *presenter = nullptr;
    std::string lastLog;
    bool retried = false;

    // A lost surface/device can need more than a swapchain rebuild. Discard
    // the entire presenter once per window, then surface a persistent failure.
    // A pending TERM_WINDOW cancels recreation when the worker next checks in.
    void recover() {
        if (retried)
            throw std::runtime_error(lastLog);
        retried = true;
        __android_log_print(ANDROID_LOG_WARN, "NemesisPact", "Recreating Vulkan after %s", lastLog.c_str());
        close();
    }
};

using PhoneWorker = RenderWorker<PhoneRenderer>;
} // namespace pact
