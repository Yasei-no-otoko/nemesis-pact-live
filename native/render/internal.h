#pragma once
#include "pact_present.h"
#include "flat_frame.h"
#include "xr_hands.h"
#include "xr_steering.h"

#ifdef _WIN32
#include <volk.h>
#include <windows.h>
#else
#include <android/native_window.h>
#include <jni.h>
#include <vulkan/vulkan.h>
#endif
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include <stdexcept>
#include <string>
#include <vector>
#include "xr_gaze.h"
#include "xr_modes.h"

inline void require(bool condition, const char *why) {
    if (!condition)
        throw std::runtime_error(why);
}
inline void check(VkResult code, const char *op) {
    if (code != VK_SUCCESS)
        throw std::runtime_error(std::string(op) + " returned VkResult " + std::to_string(code));
}
inline void check(XrResult code, const char *op) {
    if (XR_FAILED(code))
        throw std::runtime_error(std::string(op) + " returned XrResult " + std::to_string(code));
}
inline XrPosef identityPose() {
    XrPosef pose{};
    pose.orientation.w = 1;
    return pose;
}

struct FrameData {
    const PactVertex *vertices{};
    uint32_t count{}, width{}, height{};
};
struct PactGeometry;
struct PactPresenter {
    PactGeometry *geometry{};
    explicit PactPresenter(const PactConfig &cfg) : config(cfg) {}
    ~PactPresenter();
    PactConfig config;
    VkInstance instance{};
    VkPhysicalDevice physical{};
    VkDevice device{};
    VkQueue queue{};
    uint32_t family{};
    VkSurfaceKHR surface{};
    VkSwapchainKHR chain{};
    std::vector<VkImage> images;
    VkFormat outputFormat{};
    VkExtent2D extent{};
    VkCommandPool pool{};
    VkCommandBuffer commands{};
    VkFence finished{};
    VkSemaphore imageAvailable{};
    pact::FlatFrame pendingFrame;
    VkImage source{};
    VkDeviceMemory sourceMemory{};
    VkExtent2D sourceSize{}, sourceLayout{};

    XrInstance xr{};
    XrSystemId system{};
    XrSession session{};
    XrSpace local{}, view{};
    struct Eye {
        XrSwapchain chain{};
        VkExtent2D size{};
        std::vector<XrSwapchainImageVulkan2KHR> images;
    };
    std::array<Eye, 2> eyes{};
    XrPosef table{};
    bool anchored{};
    XrTime referenceChange{};
    hands::Controls handControls;
    hands::GripSteering gripSteering;
    std::array<hands::PressLatch, 6> buttonEdges{};
    bool pointerProfilesDirty = true;
    std::array<bool, 2> opticalHand{};
    bool reportedHandSelect{}, reportedHandMove{}, reportedHandFire{}, reportedGazeSelect{};
    bool reportedGripReady{}, reportedGripMove{};

    XrEnvironmentBlendMode blend{};
    XrPresentationModes xrModes;
    XrGaze gaze;
    bool passthrough{};
    XrSessionState state{XR_SESSION_STATE_UNKNOWN};
    bool running{}, submitted{}, handProfile{}, mouseProfile{};
    std::array<int, 2> cadenceFrames{};
    std::chrono::steady_clock::time_point cadenceStart{};
    void measureCadence(bool projected);

    XrActionSet actionSet{};
    XrAction ray{}, select{}, stick{}, leftGrip{};
    XrSpace leftGripSpace{};
    std::vector<XrPath> pointerPaths;
    std::array<XrSpace, 3> rays{};
    static constexpr std::array<const char *, 6> buttons{"parry", "dash", "nova", "pact", "parley", "pause"};
    std::array<XrAction, buttons.size()> actions{};

    void log(const std::string &message) const {
        if (config.log)
            config.log(config.user, message.c_str());
    }
    void input(const char *name, float x = 0, float y = 0) const {
        if (config.input)
            config.input(config.user, name, x, y);
    }
    void init();
    bool flatFrame(const FrameData &);
    void initXR();
    void initSession();
    void stopSession();
    bool xrFrame(const FrameData &);
    void initActions();
    void syncInput(XrTime time);
    void resetInput();
    void setupEyes();
    void setupFlatChain(uint32_t width, uint32_t height);
    bool renderEyes(const FrameData &, XrTime time, std::array<XrCompositionLayerProjectionView, 2> &);
    void initSource(uint32_t width, uint32_t height);
    void freeSource();
    void draw(VkImage target, const FrameData &);
    uint32_t memoryType(uint32_t bits, VkMemoryPropertyFlags flags) const;
    void bindDevice(const VkDeviceCreateInfo &);
    void createInstance(const VkInstanceCreateInfo &);
    void selectXRDevice();
    uint32_t xrVkVersion();
    bool chooseQueue(VkPhysicalDevice candidate);
};
