#include "../render/xr_gaze.h"
#include "../render/xr_modes.h"
#include <cmath>
#include <cstring>
#include <iostream>
#include <stdexcept>

namespace {
void verify(bool result, const char *description) {
    if (!result)
        throw std::runtime_error(description);
}
int samples{}, locations{};
uint32_t attached{}, synced{};
bool measured = true;
XrSpaceLocation sample{XR_TYPE_SPACE_LOCATION};
}

// Simulate runtime permission loss, loss of tracking and the two standard gaze paths.
extern "C" {
XRAPI_ATTR XrResult XRAPI_CALL xrCreateActionSet(XrInstance, const XrActionSetCreateInfo *, XrActionSet *set) {
    *set = reinterpret_cast<XrActionSet>(2);
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL xrDestroyActionSet(XrActionSet) { return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL xrAttachSessionActionSets(XrSession, const XrSessionActionSetsAttachInfo *info) {
    attached = info->countActionSets;
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL xrSyncActions(XrSession, const XrActionsSyncInfo *info) {
    synced = info->countActiveActionSets;
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL xrStringToPath(XrInstance, const char *name, XrPath *path) {
    if (std::strcmp(name, "/interaction_profiles/ext/eye_gaze_interaction") == 0)
        *path = 1;
    else if (std::strcmp(name, "/user/eyes_ext/input/gaze_ext/pose") == 0)
        *path = 2;
    else
        return XR_ERROR_PATH_UNSUPPORTED;
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL xrCreateAction(XrActionSet, const XrActionCreateInfo *ci, XrAction *action) {
    verify(ci->actionType == XR_ACTION_TYPE_POSE_INPUT, "Gaze must only expose a pose");
    *action = reinterpret_cast<XrAction>(1);
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL xrSuggestInteractionProfileBindings(XrInstance,
                                                                  const XrInteractionProfileSuggestedBinding *b) {
    verify(b->interactionProfile == 1 && b->countSuggestedBindings == 1 &&
               b->suggestedBindings[0].binding == 2, "Gaze binding must use the eye pose");
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL xrCreateActionSpace(XrSession, const XrActionSpaceCreateInfo *, XrSpace *space) {
    *space = reinterpret_cast<XrSpace>(1);
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL xrDestroySpace(XrSpace) { return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL xrGetActionStatePose(XrSession, const XrActionStateGetInfo *, XrActionStatePose *out) {
    ++samples;
    out->isActive = measured ? XR_TRUE : XR_FALSE;
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL xrLocateSpace(XrSpace, XrSpace, XrTime, XrSpaceLocation *out) {
    ++locations;
    *out = sample;
    return XR_SUCCESS;
}
}

int main() {
    const auto opaque = XR_ENVIRONMENT_BLEND_MODE_OPAQUE, alpha = XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND,
               additive = XR_ENVIRONMENT_BLEND_MODE_ADDITIVE;
    XrPresentationModes modes;
    modes.configure({additive, opaque, alpha}, true);
    verify(modes.select(true) == alpha && modes.select(false) == opaque, "Android XR preference");
    verify(modes.layerFlags(true) == XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT && !modes.layerFlags(false),
           "Transparent projection supplies premultiplied alpha only in MR");
    modes.configure({additive}, true);
    verify(modes.select(false) == additive && modes.usePassthrough(false) && !modes.layerFlags(true),
           "Optical additive display stays see-through");
    modes.configure({alpha}, true);
    verify(modes.usePassthrough(false) && modes.layerFlags(false), "Alpha-only display stays see-through");
    modes.configure({opaque}, true);
    verify(!modes.usePassthrough(true) && modes.select(true) == opaque, "Opaque fallback");
    modes.configure({alpha, opaque}, false);
    verify(!modes.usePassthrough(true) && modes.select(true) == opaque, "Windows path");

    XrGaze gaze;
    XrPosef table{{0, 0, 0, 1}, {}};
    float u{}, v{};
    auto target = [&] { return gaze.target(XR_NULL_HANDLE, XR_NULL_HANDLE, 1, table, u, v); };
    gaze.enabled = true;
    verify(!target() && !samples, "Unsupported hardware must not sample");
    gaze.supported = true;
    gaze.bind(XR_NULL_HANDLE, XR_NULL_HANDLE);
    gaze.attach(XR_NULL_HANDLE, XR_NULL_HANDLE);
    verify(attached == 2, "Attach a distinct gaze action set");
    gaze.enabled = false;
    gaze.sync(XR_NULL_HANDLE, XR_NULL_HANDLE, true);
    verify(synced == 1, "Opted-out user must not activate runtime eye tracking/calibration");
    verify(!target() && !samples, "No permission/opt-in/menu must not sample");
    gaze.enabled = true;
    gaze.sync(XR_NULL_HANDLE, XR_NULL_HANDLE, false);
    verify(synced == 1, "No interactive UI must not activate eye tracking");
    gaze.sync(XR_NULL_HANDLE, XR_NULL_HANDLE, true);
    verify(synced == 2, "Opted-in menu activates eye tracking");
    measured = false;
    verify(!target() && samples == 1 && !locations, "Runtime permission loss must skip locating");
    measured = true;
    const float h = std::sqrt(.5f);
    sample.pose = {{-h, 0, 0, h}, {0, 1, 0}};
    sample.locationFlags = XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_VALID_BIT;
    verify(!target(), "Sub-nominal gaze must fall back");
    sample.locationFlags |= XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT | XR_SPACE_LOCATION_POSITION_TRACKED_BIT;
    verify(target() && std::abs(u - .5f) < .0001f && std::abs(v - .5f) < .0001f, "Measured gaze on target");
    sample.pose.position.x = 2;
    verify(!target(), "Off-table gaze must fall back");
    gaze.release();
    std::cout << "XR mode selection, permission/opt-in gates and measured eye aim passed.\n";
}
