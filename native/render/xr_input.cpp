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
    if (handProfile) {
        leftGrip = create("left_grip_position", XR_ACTION_TYPE_POSE_INPUT, false);
        suggest("ext/hand_interaction_ext", "pinch_ext/value", {{leftGrip, "left", "grip/pose"}});
        XrActionSpaceCreateInfo space{XR_TYPE_ACTION_SPACE_CREATE_INFO};
        space.action = leftGrip;
        space.poseInActionSpace = identityPose();
        check(xrCreateActionSpace(session, &space, &leftGripSpace), "create left hand grip space");
    }
    for (size_t i = 0; i < pointerPaths.size(); ++i) {
        XrActionSpaceCreateInfo space{XR_TYPE_ACTION_SPACE_CREATE_INFO};
        space.action = ray;
        space.subactionPath = pointerPaths[i];
        space.poseInActionSpace = identityPose();
        check(xrCreateActionSpace(session, &space, &rays[i]), "create aim space");
    }
    gaze.bind(xr, session);
    check(gaze.attach(session, actionSet), "attach pilot action sets");
}

void PactPresenter::resetInput() {
    handControls = {};
    if (gripSteering.reset())
        input("xr-steer-lost");
    buttonEdges = {};
    input("move");
    input("fire");
    input("aim", -1, -1);
    input("xr-left", -1, -1);
    input("xr-right", -1, -1);
    input("xr-ui-aim", -1, -1);
}

void PactPresenter::syncInput(XrTime time) {
    const bool combat = config.inCombat && config.inCombat(config.user);
    XrResult synced = gaze.sync(session, actionSet, config.isButton != nullptr);
    if (synced == XR_SESSION_NOT_FOCUSED) {
        resetInput();
        return;
    }
    check(synced, "sync pilot inputs");
    if (pointerProfilesDirty) {
        const XrPath optical =
            handProfile ? pathOf(xr, "/interaction_profiles/ext/hand_interaction_ext") : XR_NULL_PATH;
        for (size_t i = 0; i < pointerPaths.size(); ++i) {
            XrInteractionProfileState profile{XR_TYPE_INTERACTION_PROFILE_STATE};
            check(xrGetCurrentInteractionProfile(session, pointerPaths[i], &profile),
                  "read pointer interaction profile");
            if (i < opticalHand.size())
                opticalHand[i] = optical && optical == profile.interactionProfile;
            if (profile.interactionProfile) {
                char name[XR_MAX_PATH_LENGTH]{};
                uint32_t length{};
                if (XR_SUCCEEDED(xrPathToString(xr, profile.interactionProfile, sizeof name, &length, name)))
                    log(std::string("OpenXR ") +
                        (i == hands::Left    ? "left"
                         : i == hands::Right ? "right"
                                             : "mouse") +
                        " interaction profile " + name);
            }
        }
        pointerProfilesDirty = false;
    }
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
    hands::Pointers pointers{};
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
        auto &p = pointers[i];
        p.optical = i < opticalHand.size() && opticalHand[i];
        XrSpaceLocationFlags needed =
            XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_POSITION_VALID_BIT;
        // Runtime-predicted hand poses after tracking loss cannot confirm a press.
        // The simple controller and Puck may supply a valid emulated position.
        if (p.optical)
            needed |= XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT | XR_SPACE_LOCATION_POSITION_TRACKED_BIT;
        p.tracked = pose.isActive && (location.locationFlags & needed) == needed;
        p.selectActive = press.isActive;
        p.down = press.currentState;
        p.changed = press.changedSinceLastSync;
        float u{}, v{};
        if (p.tracked && tabletop::intersect(location.pose, table, u, v)) {
            p.point = {u, v};
            p.overButton = combat && config.isButton && config.isButton(config.user, u, v);
        }
    }
    hands::Point eye;
    float u{}, v{};
    if (config.isButton && gaze.target(session, local, time, table, u, v) && config.isButton(config.user, u, v))
        eye = {u, v};
    bool gripTracked = false;
    XrVector3f grip{};
    if (combat && leftGripSpace && opticalHand[hands::Left] &&
        (!config.relativeHand || config.relativeHand(config.user))) {
        get.action = leftGrip;
        get.subactionPath = XR_NULL_PATH;
        XrActionStatePose pose{XR_TYPE_ACTION_STATE_POSE};
        check(xrGetActionStatePose(session, &get, &pose), "read left grip position state");
        if (pose.isActive) {
            XrSpaceLocation location{XR_TYPE_SPACE_LOCATION};
            check(xrLocateSpace(leftGripSpace, local, time, &location), "locate left grip position");
            constexpr auto required = XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_POSITION_TRACKED_BIT;
            gripTracked = (location.locationFlags & required) == required;
            if (gripTracked)
                grip = tabletop::localPosition(location.pose.position, table);
        }
    }
    const auto out = handControls.update(pointers, combat, velocity.isActive, dx, dy, eye, gripTracked);
    const bool otherMovement = dx != 0 || dy != 0 || out.movedBy == hands::Right || out.movedBy == hands::Mouse;
    const auto steering = gripSteering.sample(gripTracked && !otherMovement, grip.x, grip.z, time,
                                              pointers[hands::Left]);
    input("xr-left", pointers[hands::Left].point.x, pointers[hands::Left].point.y);
    input("xr-right", pointers[hands::Right].point.x, pointers[hands::Right].point.y);
    input("aim", out.aim.x, out.aim.y);
    input("xr-ui-aim", out.uiAim.x, out.uiAim.y);
    if (steering.lost)
        input("xr-steer-lost");
    input("move", out.moveX, out.moveY);
    if (steering.active)
        input("xr-steer-offset", steering.x, steering.y);
    input("fire", out.firedBy >= 0 ? 1.f : 0.f);
    bool selectedButton =
        out.clickedBy >= 0 && config.isButton && config.isButton(config.user, out.click.x, out.click.y);
    if (out.clickedBy >= 0)
        input(combat ? "xr-ui-click" : "click", out.click.x, out.click.y);
    auto first = [&](bool &reported, bool happened, const char *message) {
        if (happened && !reported) {
            reported = true;
            log(message);
        }
    };
    first(reportedGripReady, steering.active, "OpenXR left grip position steering anchored");
    first(reportedGripMove, steering.active && (std::abs(steering.x) > .02f || std::abs(steering.y) > .02f),
          "OpenXR left grip position moved pilot target");
    first(reportedHandMove,
          out.movedBy == hands::Left && opticalHand[0] &&
              (std::abs(out.moveX) > .05f || std::abs(out.moveY) > .05f),
          "OpenXR left hand pinch moved pilot");
    first(reportedHandFire, out.firedBy == hands::Right && opticalHand[1], "OpenXR right hand pinch fired");
    first(reportedHandSelect, selectedButton && out.clickedBy < 2 && opticalHand[out.clickedBy],
          "OpenXR hand pinch selected UI");
    first(reportedGazeSelect, selectedButton && out.gazeClick,
          "OpenXR gaze target confirmed by explicit select");
    get.subactionPath = XR_NULL_PATH;
    for (size_t i = 0; i < actions.size(); ++i) {
        get.action = actions[i];
        XrActionStateBoolean press{XR_TYPE_ACTION_STATE_BOOLEAN};
        check(xrGetActionStateBoolean(session, &get, &press), "read pilot button");
        if (buttonEdges[i].press(press.isActive, press.currentState, press.changedSinceLastSync))
            input(buttons[i]);
    }
}
