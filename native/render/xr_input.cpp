#include "../geometry/tabletop.h"
#include "internal.h"

namespace {
XrPath pathOf(XrInstance xr, const std::string &name) {
    XrPath path{};
    check(xrStringToPath(xr, name.c_str(), &path), "convert OpenXR action path");
    return path;
}
} // namespace

void PactPresenter::initActions() {
    XrActionSetCreateInfo set{XR_TYPE_ACTION_SET_CREATE_INFO};
    std::strcpy(set.actionSetName, "pilot");
    std::strcpy(set.localizedActionSetName, "Pilot controls");
    check(xrCreateActionSet(xr, &set, &actionSet), "create pilot action set");
    pointerPaths = {pathOf(xr, "/user/hand/left"), pathOf(xr, "/user/hand/right")};
    if (mouseProfile)
        pointerPaths.push_back(pathOf(xr, "/user/mouse"));
    auto create = [&](const char *name, XrActionType type, bool perPointer) {
        XrActionCreateInfo info{XR_TYPE_ACTION_CREATE_INFO};
        std::strcpy(info.actionName, name);
        std::strcpy(info.localizedActionName, name);
        info.actionType = type;
        if (perPointer) {
            info.countSubactionPaths = uint32_t(pointerPaths.size());
            info.subactionPaths = pointerPaths.data();
        }
        XrAction result{};
        check(xrCreateAction(actionSet, &info, &result), "create pilot action");
        return result;
    };
    ray = create("aim", XR_ACTION_TYPE_POSE_INPUT, true);
    select = create("select", XR_ACTION_TYPE_BOOLEAN_INPUT, true);
    stick = create("move", XR_ACTION_TYPE_VECTOR2F_INPUT, false);
    for (size_t i = 0; i < actions.size(); ++i)
        actions[i] = create(buttons[i], XR_ACTION_TYPE_BOOLEAN_INPUT, false);

    struct Binding {
        XrAction action;
        const char *hand;
        const char *component;
    };
    auto suggest = [&](const char *profile, const char *press, std::initializer_list<Binding> extras) {
        std::vector<XrActionSuggestedBinding> bindings;
        auto add = [&](XrAction a, const char *hand, const char *component) {
            bindings.push_back({a, pathOf(xr, std::string("/user/hand/") + hand + "/input/" + component)});
        };
        for (const char *side : {"left", "right"}) {
            add(ray, side, "aim/pose");
            add(select, side, press);
        }
        for (auto extra : extras)
            add(extra.action, extra.hand, extra.component);
        XrInteractionProfileSuggestedBinding b{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
        b.interactionProfile = pathOf(xr, std::string("/interaction_profiles/") + profile);
        b.countSuggestedBindings = uint32_t(bindings.size());
        b.suggestedBindings = bindings.data();
        auto result = xrSuggestInteractionProfileBindings(xr, &b);
        if (result != XR_ERROR_PATH_UNSUPPORTED)
            check(result, "suggest controller bindings");
    };
    suggest("khr/simple_controller", "select/click", {{actions[5], "left", "menu/click"}});
    suggest("oculus/touch_controller", "trigger/value",
            {{stick, "left", "thumbstick"},
             {actions[0], "right", "a/click"},
             {actions[1], "right", "b/click"},
             {actions[2], "left", "x/click"},
             {actions[3], "left", "y/click"},
             {actions[4], "right", "squeeze/value"},
             {actions[5], "left", "menu/click"}});
    suggest("microsoft/motion_controller", "trigger/value",
            {{stick, "left", "thumbstick"},
             {actions[0], "right", "squeeze/click"},
             {actions[1], "left", "squeeze/click"},
             {actions[2], "right", "trackpad/click"},
             {actions[3], "left", "trackpad/click"},
             {actions[4], "right", "menu/click"},
             {actions[5], "left", "menu/click"}});
    suggest("valve/index_controller", "trigger/click",
            {{stick, "left", "thumbstick"},
             {actions[0], "right", "a/click"},
             {actions[1], "right", "b/click"},
             {actions[2], "left", "a/click"},
             {actions[3], "left", "b/click"},
             {actions[4], "right", "thumbstick/click"},
             {actions[5], "left", "thumbstick/click"}});
    suggest("htc/vive_controller", "trigger/click",
            {{stick, "left", "trackpad"},
             {actions[0], "right", "squeeze/click"},
             {actions[1], "left", "squeeze/click"},
             {actions[2], "right", "trackpad/click"},
             {actions[4], "right", "menu/click"},
             {actions[5], "left", "menu/click"}});
    if (mouseProfile) {
        const XrActionSuggestedBinding bindings[]{
            {ray, pathOf(xr, "/user/mouse/input/aim/pose")},
            {select, pathOf(xr, "/user/mouse/input/select/click")},
            {actions[0], pathOf(xr, "/user/mouse/input/secondary_android/click")},
            {actions[1], pathOf(xr, "/user/mouse/input/tertiary_android/click")}};
        XrInteractionProfileSuggestedBinding b{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
        b.interactionProfile = pathOf(xr, "/interaction_profiles/android/mouse_interaction_android");
        b.countSuggestedBindings = 4;
        b.suggestedBindings = bindings;
        check(xrSuggestInteractionProfileBindings(xr, &b), "suggest Android XR pointer bindings");
    }
    if (handProfile)
        suggest("ext/hand_interaction_ext", "aim_activate_ext/value", {});
    for (size_t i = 0; i < pointerPaths.size(); ++i) {
        XrActionSpaceCreateInfo space{XR_TYPE_ACTION_SPACE_CREATE_INFO};
        space.action = ray;
        space.subactionPath = pointerPaths[i];
        space.poseInActionSpace = identityPose();
        check(xrCreateActionSpace(session, &space, &rays[i]), "create aim space");
    }
    XrSessionActionSetsAttachInfo attach{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
    attach.countActionSets = 1;
    attach.actionSets = &actionSet;
    check(xrAttachSessionActionSets(session, &attach), "attach pilot action set");
}

void PactPresenter::syncInput(XrTime time) {
    XrActiveActionSet active{actionSet, XR_NULL_PATH};
    XrActionsSyncInfo sync{XR_TYPE_ACTIONS_SYNC_INFO};
    sync.countActiveActionSets = 1;
    sync.activeActionSets = &active;
    XrResult synced = xrSyncActions(session, &sync);
    if (synced == XR_SESSION_NOT_FOCUSED) {
        input("move");
        input("fire");
        dragSource = -1;
        return;
    }
    check(synced, "sync pilot inputs");
    XrActionStateGetInfo get{XR_TYPE_ACTION_STATE_GET_INFO};
    get.action = stick;
    XrActionStateVector2f velocity{XR_TYPE_ACTION_STATE_VECTOR2F};
    check(xrGetActionStateVector2f(session, &get, &velocity), "read movement");
    float dx = 0, dy = 0;
    if (velocity.isActive) {
        dx = velocity.currentState.x;
        dy = -velocity.currentState.y;
        if (dx * dx + dy * dy < .025f)
            dx = dy = 0;
    }
    float aimX = -1, aimY = -1;
    bool firing = false;
    int heldPointer = -1;
    float heldX{}, heldY{};
    for (size_t i = 0; i < pointerPaths.size(); ++i) {
        get.subactionPath = pointerPaths[i];
        get.action = select;
        XrActionStateBoolean press{XR_TYPE_ACTION_STATE_BOOLEAN};
        check(xrGetActionStateBoolean(session, &get, &press), "read select");
        get.action = ray;
        XrActionStatePose pose{XR_TYPE_ACTION_STATE_POSE};
        check(xrGetActionStatePose(session, &get, &pose), "read controller pose state");
        XrSpaceLocation location{XR_TYPE_SPACE_LOCATION};
        if (pose.isActive)
            check(xrLocateSpace(rays[i], local, time, &location), "locate controller aim");
        constexpr auto valid = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_POSITION_VALID_BIT;
        float u{}, v{};
        bool hit = (location.locationFlags & valid) == valid && tabletop::intersect(location.pose, table, u, v);
        bool held = press.isActive && press.currentState;
        if (i > 0 && hit && held)
            firing = true;
        if (hit) {
            aimX = u;
            aimY = v;
            if (held && press.changedSinceLastSync)
                input("click", u, v);
        }
        // Prefer the left hand for stickless play. A single right pointer or
        // an Android XR trackpad can use the same hold-and-drag gesture.
        if (held && hit && heldPointer < 0) {
            heldPointer = int(i);
            heldX = u;
            heldY = v;
        }
    }
    if (velocity.isActive || heldPointer < 0)
        dragSource = -1;
    else if (dragSource != heldPointer) {
        dragSource = heldPointer;
        dragX = heldX;
        dragY = heldY;
    } else {
        dx = std::clamp(8 * (heldX - dragX), -1.f, 1.f);
        dy = std::clamp(8 * (heldY - dragY), -1.f, 1.f);
    }
    input("aim", aimX, aimY);
    input("move", dx, dy);
    input("fire", firing ? 1.f : 0.f);
    get.subactionPath = XR_NULL_PATH;
    for (size_t i = 0; i < actions.size(); ++i) {
        get.action = actions[i];
        XrActionStateBoolean press{XR_TYPE_ACTION_STATE_BOOLEAN};
        check(xrGetActionStateBoolean(session, &get, &press), "read pilot button");
        if (press.isActive && press.currentState && press.changedSinceLastSync)
            input(buttons[i]);
    }
}
