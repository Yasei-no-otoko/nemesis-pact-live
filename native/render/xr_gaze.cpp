#include "xr_gaze.h"
#include "../geometry/tabletop.h"
#include <cstring>

void XrGaze::bind(XrInstance instance, XrSession session) {
    if (!supported)
        return;
    supported = false;
    XrPath profile{}, component{};
    if (XR_FAILED(xrStringToPath(instance, "/interaction_profiles/ext/eye_gaze_interaction", &profile)) ||
        XR_FAILED(xrStringToPath(instance, "/user/eyes_ext/input/gaze_ext/pose", &component)))
        return;
    XrActionSetCreateInfo setInfo{XR_TYPE_ACTION_SET_CREATE_INFO};
    std::strcpy(setInfo.actionSetName, "menu_gaze");
    std::strcpy(setInfo.localizedActionSetName, "Menu eye targeting");
    if (XR_FAILED(xrCreateActionSet(instance, &setInfo, &set)))
        return;
    XrActionCreateInfo create{XR_TYPE_ACTION_CREATE_INFO};
    create.actionType = XR_ACTION_TYPE_POSE_INPUT;
    std::strcpy(create.actionName, "ui_eye_gaze");
    std::strcpy(create.localizedActionName, "Look at menu");
    if (XR_FAILED(xrCreateAction(set, &create, &action)))
        return;
    XrActionSuggestedBinding suggested{action, component};
    XrInteractionProfileSuggestedBinding binding{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
    binding.interactionProfile = profile;
    binding.countSuggestedBindings = 1;
    binding.suggestedBindings = &suggested;
    if (XR_FAILED(xrSuggestInteractionProfileBindings(instance, &binding)))
        return;
    XrActionSpaceCreateInfo info{XR_TYPE_ACTION_SPACE_CREATE_INFO};
    info.action = action;
    info.poseInActionSpace.orientation.w = 1.f;
    supported = XR_SUCCEEDED(xrCreateActionSpace(session, &info, &space));
}

XrResult XrGaze::attach(XrSession session, XrActionSet pilot) {
    XrActionSet sets[]{pilot, set};
    XrSessionActionSetsAttachInfo attach{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
    attach.actionSets = sets;
    attach.countActionSets = supported ? 2u : 1u;
    return xrAttachSessionActionSets(session, &attach);
}

XrResult XrGaze::sync(XrSession session, XrActionSet pilot, bool hasUi) const {
    // The first sync of a gaze action can trigger runtime calibration. Only activate
    // its dedicated set when the user has granted permission and chosen UI eye aim.
    XrActiveActionSet active[]{{pilot, XR_NULL_PATH}, {set, XR_NULL_PATH}};
    XrActionsSyncInfo sync{XR_TYPE_ACTIONS_SYNC_INFO};
    sync.activeActionSets = active;
    sync.countActiveActionSets = hasUi && enabled && supported ? 2u : 1u;
    return xrSyncActions(session, &sync);
}

void XrGaze::release() {
    if (space)
        xrDestroySpace(space);
    space = XR_NULL_HANDLE;
    if (set)
        xrDestroyActionSet(set);
    set = XR_NULL_HANDLE;
}

bool XrGaze::target(XrSession session, XrSpace local, XrTime time, XrPosef table, float &u, float &v) const {
    if (!enabled || !supported || !space)
        return false;
    XrActionStateGetInfo get{XR_TYPE_ACTION_STATE_GET_INFO};
    get.action = action;
    XrActionStatePose active{XR_TYPE_ACTION_STATE_POSE};
    if (XR_FAILED(xrGetActionStatePose(session, &get, &active)) || !active.isActive)
        return false;
    XrSpaceLocation ray{XR_TYPE_SPACE_LOCATION};
    if (XR_FAILED(xrLocateSpace(space, local, time, &ray)))
        return false;
    // EXT marks a nominal (targeting-quality) gaze with both tracked bits.
    // A valid but untracked estimate must hand targeting back to the user input ray.
    constexpr auto valid = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT |
                           XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_POSITION_TRACKED_BIT;
    return (ray.locationFlags & valid) == valid && tabletop::intersect(ray.pose, table, u, v);
}
