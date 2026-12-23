#include "../geometry/geometry.h"
#include "../geometry/tabletop.h"
#include "internal.h"
#include <chrono>
#include <cstdio>
#include <thread>

namespace {
template <typename Function> Function resolve(XrInstance instance, const char *name) {
    PFN_xrVoidFunction result{};
    check(xrGetInstanceProcAddr(instance, name, &result), name);
    require(result, name);
    return reinterpret_cast<Function>(result);
}
bool poseValid(XrSpaceLocationFlags flags) {
    constexpr auto needed = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_POSITION_VALID_BIT;
    return (flags & needed) == needed;
}
const char *blendName(XrEnvironmentBlendMode mode) {
    switch (mode) {
    case XR_ENVIRONMENT_BLEND_MODE_OPAQUE: return "opaque";
    case XR_ENVIRONMENT_BLEND_MODE_ADDITIVE: return "additive";
    case XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND: return "alpha blend";
    default: return "runtime default";
    }
}
} // namespace

bool pact_supports_passthrough(const PactPresenter *p) { return p && p->xrModes.passthrough; }
bool pact_supports_opaque(const PactPresenter *p) { return p && p->xrModes.opaque; }
bool pact_supports_gaze(const PactPresenter *p) { return p && p->gaze.supported; }

void pact_set_xr_preferences(PactPresenter *p, bool passthrough, bool useGazeForUi) {
    if (!p || !p->config.xr)
        return;
    p->gaze.enabled = useGazeForUi && p->gaze.supported;
    p->passthrough = p->xrModes.usePassthrough(passthrough);
    const auto chosen = p->xrModes.select(passthrough);
    if (p->blend != chosen) {
        p->blend = chosen;
        p->log(std::string("OpenXR environment: ") + blendName(chosen));
    }
}

void PactPresenter::initXR() {
#ifdef __ANDROID__
    XrLoaderInitInfoAndroidKHR loader{XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR};
    loader.applicationVM = config.instance;
    loader.applicationContext = config.activity;
    check(resolve<PFN_xrInitializeLoaderKHR>(XR_NULL_HANDLE, "xrInitializeLoaderKHR")(
              reinterpret_cast<const XrLoaderInitInfoBaseHeaderKHR *>(&loader)),
          "initialize Android XR loader");
#endif
    uint32_t count{};
    check(xrEnumerateInstanceExtensionProperties(nullptr, 0, &count, nullptr),
          "enumerate OpenXR runtime extensions");
    std::vector<XrExtensionProperties> properties(count, {XR_TYPE_EXTENSION_PROPERTIES});
    check(xrEnumerateInstanceExtensionProperties(nullptr, count, &count, properties.data()),
          "get OpenXR runtime extensions");
    auto extension = [&](const char *name) {
        return std::any_of(properties.begin(), properties.end(),
                           [&](const auto &p) { return std::strcmp(p.extensionName, name) == 0; });
    };
    require(extension(XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME),
            "Active OpenXR runtime lacks XR_KHR_vulkan_enable2");
    std::vector<const char *> enabled{XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME};
    handProfile = extension(XR_EXT_HAND_INTERACTION_EXTENSION_NAME);
    if (handProfile)
        enabled.push_back(XR_EXT_HAND_INTERACTION_EXTENSION_NAME);
    // This extension adds paths only, so it also works with older SDK headers.
    constexpr char mouseExtension[] = "XR_ANDROID_mouse_interaction";
    mouseProfile = extension(mouseExtension);
    if (mouseProfile)
        enabled.push_back(mouseExtension);
    XrInstanceCreateInfo ci{XR_TYPE_INSTANCE_CREATE_INFO};
#ifdef __ANDROID__
    const bool gazeExtension = extension(XR_EXT_EYE_GAZE_INTERACTION_EXTENSION_NAME);
    if (gazeExtension)
        enabled.push_back(XR_EXT_EYE_GAZE_INTERACTION_EXTENSION_NAME);
    enabled.push_back(XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME);
    XrInstanceCreateInfoAndroidKHR androidInfo{XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR};
    androidInfo.applicationVM = config.instance;
    androidInfo.applicationActivity = config.activity;
    ci.next = &androidInfo;
#endif
    ci.enabledExtensionCount = uint32_t(enabled.size());
    ci.enabledExtensionNames = enabled.data();
    std::strcpy(ci.applicationInfo.applicationName, "NEMESIS PACT");
    ci.applicationInfo.applicationVersion = 1;
    ci.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 0);
    check(xrCreateInstance(&ci, &xr), "create OpenXR instance");
    XrSystemGetInfo get{XR_TYPE_SYSTEM_GET_INFO};
    get.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    check(xrGetSystem(xr, &get, &system), "get OpenXR headset system");
    XrSystemProperties props{XR_TYPE_SYSTEM_PROPERTIES};
#ifdef __ANDROID__
    XrSystemEyeGazeInteractionPropertiesEXT gazeProps{XR_TYPE_SYSTEM_EYE_GAZE_INTERACTION_PROPERTIES_EXT};
    if (gazeExtension)
        props.next = &gazeProps;
#endif
    check(xrGetSystemProperties(xr, system, &props), "get headset model");
#ifdef __ANDROID__
    gaze.supported = gazeExtension && gazeProps.supportsEyeGazeInteraction;
#endif
    log(std::string("OpenXR system: ") + props.systemName);
    check(xrEnumerateEnvironmentBlendModes(xr, system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0, &count,
                                           nullptr),
          "count stereo blend modes");
    require(count > 0, "No stereo blend modes");
    std::vector<XrEnvironmentBlendMode> modes(count);
    check(xrEnumerateEnvironmentBlendModes(xr, system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, count, &count,
                                           modes.data()),
          "read stereo blend modes");
#ifdef __ANDROID__
    constexpr bool allowPassthrough = true;
#else
    constexpr bool allowPassthrough = false;
#endif
    xrModes.configure(modes, allowPassthrough);
    pact_set_xr_preferences(this, allowPassthrough, false);
}

uint32_t PactPresenter::xrVkVersion() {
    XrGraphicsRequirementsVulkan2KHR requirements{XR_TYPE_GRAPHICS_REQUIREMENTS_VULKAN2_KHR};
    check(resolve<PFN_xrGetVulkanGraphicsRequirements2KHR>(xr, "xrGetVulkanGraphicsRequirements2KHR")(
              xr, system, &requirements),
          "get OpenXR Vulkan requirements");
    auto v = requirements.minApiVersionSupported;
    return VK_MAKE_VERSION(XR_VERSION_MAJOR(v), XR_VERSION_MINOR(v), XR_VERSION_PATCH(v));
}
void PactPresenter::createInstance(const VkInstanceCreateInfo &info) {
    XrVulkanInstanceCreateInfoKHR create{XR_TYPE_VULKAN_INSTANCE_CREATE_INFO_KHR};
    create.systemId = system;
    create.pfnGetInstanceProcAddr = vkGetInstanceProcAddr;
    create.vulkanCreateInfo = &info;
    VkResult result{};
    check(resolve<PFN_xrCreateVulkanInstanceKHR>(xr, "xrCreateVulkanInstanceKHR")(xr, &create, &instance,
                                                                                  &result),
          "xrCreateVulkanInstanceKHR");
    check(result, "create XR Vulkan instance");
}
void PactPresenter::selectXRDevice() {
    XrVulkanGraphicsDeviceGetInfoKHR get{XR_TYPE_VULKAN_GRAPHICS_DEVICE_GET_INFO_KHR};
    get.systemId = system;
    get.vulkanInstance = instance;
    check(resolve<PFN_xrGetVulkanGraphicsDevice2KHR>(xr, "xrGetVulkanGraphicsDevice2KHR")(xr, &get, &physical),
          "select XR Vulkan device");
}
void PactPresenter::bindDevice(const VkDeviceCreateInfo &ci) {
    XrVulkanDeviceCreateInfoKHR create{XR_TYPE_VULKAN_DEVICE_CREATE_INFO_KHR};
    create.systemId = system;
    create.pfnGetInstanceProcAddr = vkGetInstanceProcAddr;
    create.vulkanPhysicalDevice = physical;
    create.vulkanCreateInfo = &ci;
    VkResult result{};
    check(resolve<PFN_xrCreateVulkanDeviceKHR>(xr, "xrCreateVulkanDeviceKHR")(xr, &create, &device, &result),
          "xrCreateVulkanDeviceKHR");
    check(result, "create XR Vulkan device");
}

void PactPresenter::initSession() {
    XrGraphicsBindingVulkan2KHR binding{XR_TYPE_GRAPHICS_BINDING_VULKAN2_KHR};
    binding.instance = instance;
    binding.physicalDevice = physical;
    binding.device = device;
    binding.queueFamilyIndex = family;
    XrSessionCreateInfo si{XR_TYPE_SESSION_CREATE_INFO};
    si.next = &binding;
    si.systemId = system;
    check(xrCreateSession(xr, &si, &session), "create OpenXR session");
    XrReferenceSpaceCreateInfo space{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    space.poseInReferenceSpace = identityPose();
    space.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
    check(xrCreateReferenceSpace(session, &space, &local), "create local reference space");
    space.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
    check(xrCreateReferenceSpace(session, &space, &view), "create head reference space");
    setupEyes();
    std::vector<PactColorTarget> destinations;
    for (const auto &eye : eyes)
        for (const auto &image : eye.images)
            destinations.push_back({image.image, eye.size.width, eye.size.height});
    geometry = pact_geometry_create(physical, device);
    const auto samples = pact_geometry_prepare_targets(geometry, outputFormat, destinations.data(),
                                                       uint32_t(destinations.size()), true);
    require(samples != 0, "Could not prepare stereo Vulkan attachments");
    log("OpenXR tabletop raster samples: " + std::to_string(samples) + "x");
    initActions();
}

void PactPresenter::setupEyes() {
    uint32_t count{};
    check(xrEnumerateSwapchainFormats(session, 0, &count, nullptr), "count XR swapchain formats");
    std::vector<int64_t> formats(count);
    check(xrEnumerateSwapchainFormats(session, count, &count, formats.data()), "read XR swapchain formats");
    for (auto candidate : {VK_FORMAT_R8G8B8A8_SRGB, VK_FORMAT_B8G8R8A8_SRGB, VK_FORMAT_R8G8B8A8_UNORM,
                           VK_FORMAT_B8G8R8A8_UNORM}) {
        if (std::find(formats.begin(), formats.end(), candidate) != formats.end()) {
            outputFormat = candidate;
            break;
        }
    }
    require(outputFormat != VK_FORMAT_UNDEFINED, "OpenXR runtime requires an unsupported color format");
    std::array<XrViewConfigurationView, 2> configViews;
    configViews.fill({XR_TYPE_VIEW_CONFIGURATION_VIEW});
    check(xrEnumerateViewConfigurationViews(xr, system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 2, &count,
                                            configViews.data()),
          "read stereo view configuration");
    require(count == eyes.size(), "OpenXR runtime did not provide a stereo view pair");
    for (size_t i = 0; i < eyes.size(); ++i) {
        auto &eye = eyes[i];
        eye.size = {configViews[i].recommendedImageRectWidth, configViews[i].recommendedImageRectHeight};
        XrSwapchainCreateInfo ci{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        ci.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
        ci.format = outputFormat;
        ci.width = eye.size.width;
        ci.height = eye.size.height;
        ci.sampleCount = ci.faceCount = ci.arraySize = ci.mipCount = 1;
        check(xrCreateSwapchain(session, &ci, &eye.chain), "create eye swapchain");
        check(xrEnumerateSwapchainImages(eye.chain, 0, &count, nullptr), "count eye images");
        eye.images.assign(count, {XR_TYPE_SWAPCHAIN_IMAGE_VULKAN2_KHR});
        check(xrEnumerateSwapchainImages(eye.chain, count, &count,
                                         reinterpret_cast<XrSwapchainImageBaseHeader *>(eye.images.data())),
              "enumerate Vulkan eye images");
    }
}

bool PactPresenter::renderEyes(const FrameData &frame, XrTime time,
                               std::array<XrCompositionLayerProjectionView, 2> &output) {
    XrViewLocateInfo locate{XR_TYPE_VIEW_LOCATE_INFO};
    locate.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    locate.displayTime = time;
    locate.space = local;
    XrViewState viewsState{XR_TYPE_VIEW_STATE};
    std::array<XrView, 2> views;
    views.fill({XR_TYPE_VIEW});
    uint32_t count{};
    check(xrLocateViews(session, &locate, &viewsState, uint32_t(views.size()), &count, views.data()),
          "locate predicted eye views");
    constexpr auto valid = XR_VIEW_STATE_ORIENTATION_VALID_BIT | XR_VIEW_STATE_POSITION_VALID_BIT;
    if (count != views.size() || (viewsState.viewStateFlags & valid) != valid)
        return false;
    if (!anchored) {
        XrSpaceLocation head{XR_TYPE_SPACE_LOCATION};
        check(xrLocateSpace(view, local, time, &head), "locate initial head pose");
        if (!poseValid(head.locationFlags))
            return false;
        table = tabletop::anchor(head.pose);
        anchored = true;
    }
    check(vkResetCommandBuffer(commands, 0), "reset stereo command buffer");
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(vkBeginCommandBuffer(commands, &begin), "begin stereo commands");
    for (size_t i = 0; i < eyes.size(); ++i) {
        auto &eye = eyes[i];
        XrSwapchainImageAcquireInfo acquire{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
        uint32_t index{};
        check(xrAcquireSwapchainImage(eye.chain, &acquire, &index), "acquire eye image");
        XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
        wait.timeout = XR_INFINITE_DURATION;
        check(xrWaitSwapchainImage(eye.chain, &wait), "wait for eye image");
        auto image = eye.images.at(index).image;
        VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        barrier.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        barrier.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = image;
        barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                             VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0, nullptr, 0, nullptr, 1,
                             &barrier);
        auto matrix = tabletop::clipFromGame(views[i].pose, views[i].fov, table);
        require(pact_geometry_draw(geometry, commands, image, outputFormat, eye.size.width, eye.size.height,
                                   frame.vertices, frame.count, matrix.data(), passthrough),
                "draw stereoscopic game geometry");
        output[i] = {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW};
        output[i].pose = views[i].pose;
        output[i].fov = views[i].fov;
        output[i].subImage.swapchain = eye.chain;
        output[i].subImage.imageRect.extent = {int32_t(eye.size.width), int32_t(eye.size.height)};
    }
    check(vkEndCommandBuffer(commands), "end stereo commands");
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &commands;
    check(vkQueueSubmit(queue, 1, &submit, finished), "submit stereo draw");
    check(vkWaitForFences(device, 1, &finished, VK_TRUE, UINT64_MAX), "wait for stereo draw");
    check(vkResetFences(device, 1, &finished), "reset stereo fence");
    XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    for (auto &eye : eyes)
        check(xrReleaseSwapchainImage(eye.chain, &release), "release eye image");
    return true;
}

void PactPresenter::measureCadence(bool projected) {
    const bool combat = config.inCombat && config.inCombat(config.user);
    int &frames = cadenceFrames[combat];
    int &other = cadenceFrames[!combat];
    if (other > 0) other = 0;
    if (frames < 0) return;
    if (!projected || state != XR_SESSION_STATE_FOCUSED) {
        frames = 0;
        return;
    }
    // Measure continuous focused submissions, excluding the first 15 warm-up frames.
    if (++frames == 15) cadenceStart = std::chrono::steady_clock::now();
    if (frames == 195) {
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - cadenceStart).count();
        char report[128];
        std::snprintf(report, sizeof(report), "OpenXR %s: 180 submitted stereo frames in %.3f s (%.1f fps)",
                      combat ? "combat" : "menu", seconds, 180.0 / seconds);
        log(report);
        frames = -1;
    }
}

bool PactPresenter::xrFrame(const FrameData &game) {
    XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
    XrResult eventResult;
    while ((eventResult = xrPollEvent(xr, &event)) == XR_SUCCESS) {
        if (event.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING)
            return false;
        if (event.type == XR_TYPE_EVENT_DATA_INTERACTION_PROFILE_CHANGED) {
            pointerProfilesDirty = true;
            resetInput();
        }
        if (event.type == XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING) {
            const auto &change = reinterpret_cast<const XrEventDataReferenceSpaceChangePending &>(event);
            if (change.referenceSpaceType == XR_REFERENCE_SPACE_TYPE_LOCAL) {
                // Re-establish the table in the new origin on its first display time.
                referenceChange = change.changeTime;
            }
        }
        if (event.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
            auto next = reinterpret_cast<const XrEventDataSessionStateChanged &>(event).state;
            if (state == XR_SESSION_STATE_FOCUSED && next != state) {
                resetInput();
                input("suspend");
            }
            if (state != XR_SESSION_STATE_FOCUSED && next == XR_SESSION_STATE_FOCUSED)
                input("foreground");
            state = next;
            if (state == XR_SESSION_STATE_READY && !running) {
                XrSessionBeginInfo begin{XR_TYPE_SESSION_BEGIN_INFO};
                begin.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                check(xrBeginSession(session, &begin), "begin OpenXR session");
                running = true;
            } else if (state == XR_SESSION_STATE_STOPPING && running) {
                check(xrEndSession(session), "end OpenXR session");
                running = false;
                anchored = false;
            } else if (state == XR_SESSION_STATE_EXITING || state == XR_SESSION_STATE_LOSS_PENDING)
                return false;
        }
        event = {XR_TYPE_EVENT_DATA_BUFFER};
    }
    check(eventResult, "poll OpenXR events");
    if (!running) {
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
        return true;
    }
    XrFrameWaitInfo wait{XR_TYPE_FRAME_WAIT_INFO};
    XrFrameState timing{XR_TYPE_FRAME_STATE};
    check(xrWaitFrame(session, &wait, &timing), "wait for predicted display time");
    XrFrameBeginInfo begin{XR_TYPE_FRAME_BEGIN_INFO};
    check(xrBeginFrame(session, &begin), "begin XR frame");
    if (referenceChange && timing.predictedDisplayTime >= referenceChange) {
        anchored = false;
        referenceChange = 0;
        resetInput();
    }
    XrCompositionLayerProjection projection{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    std::array<XrCompositionLayerProjectionView, 2> views{};
    const auto *layer = reinterpret_cast<const XrCompositionLayerBaseHeader *>(&projection);
    XrFrameEndInfo end{XR_TYPE_FRAME_END_INFO};
    end.displayTime = timing.predictedDisplayTime;
    end.environmentBlendMode = blend;
    if (timing.shouldRender && renderEyes(game, timing.predictedDisplayTime, views)) {
        projection.layerFlags = xrModes.layerFlags(passthrough);
        projection.space = local;
        projection.viewCount = uint32_t(views.size());
        projection.views = views.data();
        end.layerCount = 1;
        end.layers = &layer;
    }
    if (anchored && state == XR_SESSION_STATE_FOCUSED)
        syncInput(timing.predictedDisplayTime);
    check(xrEndFrame(session, &end), "submit OpenXR stereo frame");
    measureCadence(end.layerCount > 0);
    if (end.layerCount && !submitted) {
        submitted = true;
        log("Submitted stereoscopic tabletop projection (two tracked views)");
    }
    return true;
}

void PactPresenter::stopSession() {
    // Give the runtime the normal STOPPING transition before destroying its
    // resources. Continue timing frames while the compositor fades out.
    if (XR_FAILED(xrRequestExitSession(session)))
        return;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (std::chrono::steady_clock::now() < deadline) {
        XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
        while (xrPollEvent(xr, &event) == XR_SUCCESS) {
            if (event.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING)
                return;
            if (event.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
                state = reinterpret_cast<const XrEventDataSessionStateChanged &>(event).state;
                if (state == XR_SESSION_STATE_STOPPING) {
                    xrEndSession(session);
                    running = false;
                    return;
                }
                if (state == XR_SESSION_STATE_EXITING || state == XR_SESSION_STATE_LOSS_PENDING)
                    return;
            }
            event = {XR_TYPE_EVENT_DATA_BUFFER};
        }
        XrFrameWaitInfo wait{XR_TYPE_FRAME_WAIT_INFO};
        XrFrameState timing{XR_TYPE_FRAME_STATE};
        XrFrameBeginInfo begin{XR_TYPE_FRAME_BEGIN_INFO};
        if (XR_FAILED(xrWaitFrame(session, &wait, &timing)) || XR_FAILED(xrBeginFrame(session, &begin)))
            return;
        XrFrameEndInfo end{XR_TYPE_FRAME_END_INFO};
        end.displayTime = timing.predictedDisplayTime;
        end.environmentBlendMode = blend;
        if (XR_FAILED(xrEndFrame(session, &end)))
            return;
    }
}
