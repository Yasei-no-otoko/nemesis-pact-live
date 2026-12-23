#include <android/log.h>
#include <android/native_window.h>
#include <android_native_app_glue.h>
#include <jni.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <memory>
#include <string>
#include <vector>
#include "pact_game.h"
#include "pact_present.h"
#include "phone_renderer.h"
#include "../flat_input.h"
#include "../flat_viewport.h"

namespace {
using Clock = std::chrono::steady_clock;

struct AndroidPad {
    int id = -1;
    pact::PadState state;
    float hatX{}, hatY{};
    Clock::time_point checkAt{};
};

struct AccessibleButton {
    int id;
    std::array<int, 4> bounds;
    float u, v;
    std::string label;
    bool selected;
};

struct Accessibility {
    jmethodID takeRequest{}, publishButtonStates{}, hoverButton{};
    std::vector<AccessibleButton> published;
    int revision = 0, hovered = 0;
    Clock::time_point pollAt{};
};

struct App {
    android_app* os = nullptr;
    JNIEnv* env = nullptr;
    PactGame* game = nullptr;
    PactPresenter* presenter = nullptr; // OpenXR only.
    std::unique_ptr<pact::PhoneWorker> phone;
    int windowWidth{}, windowHeight{};
    bool xr = false, resumed = false, focused = false, failed = false;
    bool waitingForEyePermission = false;
    jmethodID askEye{}, hasEye{}, eyeResult{};
    jmethodID safeInsets{}, hasPad{};
    jmethodID takeAudioState{}, setGameAudioEnabled{}, requestGameAudio{};
    bool audioEnabled = false, audioGranted = false, retryAudio = false;
    Accessibility access;
    PactInsets insets{};
    pact::FlatInput controls;
    AndroidPad pad;
    std::array<bool, 256> keys{};
    Clock::time_point last;
    Clock::time_point lastBack{};
    bool lastBackFromSystem = false;
    std::string lastLog;
};
void input(void* user, const char* action, float x, float y) {
    if (auto* game = static_cast<App*>(user)->game) pact_game_event(game, action, x, y);
}
bool inCombat(void* user) { return pact_game_in_combat(static_cast<App*>(user)->game); }
bool isButton(void* user, float u, float v) { return pact_game_is_button(static_cast<App*>(user)->game,u,v); }
bool relativeHand(void* user) { return pact_game_uses_relative_hand(static_cast<App*>(user)->game); }
void updateXrControls(App& app) {
    auto activity = app.os->activity->clazz;
    if (pact_game_take_gaze_request(app.game) && !app.waitingForEyePermission) {
        if (app.env->CallBooleanMethod(activity, app.hasEye)) {
            pact_game_gaze_permission(app.game, true);
        } else {
            app.waitingForEyePermission = true;
            app.env->CallVoidMethod(activity, app.askEye);
        }
    }
    if (app.waitingForEyePermission) {
        const int result = app.env->CallIntMethod(activity, app.eyeResult);
        if (result != 0) {
            app.waitingForEyePermission = false;
            pact_game_gaze_permission(app.game, result > 0);
        }
    }
    pact_set_xr_preferences(app.presenter, pact_game_wants_room(app.game), pact_game_wants_ui_gaze(app.game));
}
void logMessage(void* user, const char* message) {
    static_cast<App*>(user)->lastLog = message;
    __android_log_print(ANDROID_LOG_INFO, "NemesisPact", "%s", message);
}
void stopPresenter(App& app) {
    app.phone.reset();
    if (app.presenter) pact_destroy(app.presenter);
    app.presenter = nullptr;
}
void measureWindow(App& app) {
    app.windowWidth = app.os->window ? ANativeWindow_getWidth(app.os->window) : 0;
    app.windowHeight = app.os->window ? ANativeWindow_getHeight(app.os->window) : 0;
    app.access.pollAt = {};
    app.controls.cancelTouches();
}
void clearControls(App& app) {
    app.keys.fill(false);
    if (app.xr) {
        input(&app, "move", 0, 0);
        input(&app, "fire", 0, 0);
    } else {
        app.pad = {};
        app.access.hovered = 0;
        app.controls.suspend();
    }
}
void foregroundIfActive(App& app) {
    // Clear transient suspension only. The pilot still has to choose Resume.
    if (app.resumed && app.focused && app.os->window && !app.failed)
        input(&app, "foreground", 0, 0);
}
void disconnectPad(App& app) {
    app.controls.padDisconnected();
    app.pad = {};
    // A lost controller is not an Activity focus change. If Android never
    // sends GAINED_FOCUS, menu music must still recover for touch users.
    foregroundIfActive(app);
}
bool syncPhoneAudio(App& app) {
    constexpr int granted = 1, interrupted = 2, waitForInput = 4; // PactAudioFocus.java
    auto activity = app.os->activity->clazz;
    const bool enabled = pact_game_audio_requested(app.game);
    if (enabled != app.audioEnabled) {
        app.audioEnabled = enabled;
        app.env->CallVoidMethod(activity, app.setGameAudioEnabled, jboolean(enabled));
    }
    const int state = app.env->CallIntMethod(activity, app.takeAudioState);
    app.retryAudio = enabled && (state & waitForInput);
    const bool available = enabled && (state & granted);
    if (state & interrupted) {
        // The app may keep window focus during a call or headset unplug.
        // Preserve the pause even if focus returned between two polls.
        clearControls(app);
        app.env->CallLongMethod(activity, app.access.takeRequest);
    }
    if (available != app.audioGranted) {
        app.audioGranted = available;
        input(&app, available ? "audio-ready" : "audio-lost", 0, 0);
    }
    if (state & interrupted) foregroundIfActive(app);
    return (state & interrupted) != 0;
}
void retryAudioOnInput(App& app) {
    if (!app.retryAudio) return;
    app.retryAudio = false;
    app.env->CallVoidMethod(app.os->activity->clazz, app.requestGameAudio);
}
void command(android_app* os, int32_t cmd) {
    auto& app = *static_cast<App*>(os->userData);
    switch (cmd) {
    case APP_CMD_RESUME:
        app.resumed = true;
        app.last = Clock::now();
        app.access.pollAt = {};
        if (app.phone) app.phone->pause(false);
        if (!app.xr) foregroundIfActive(app);
        if (app.xr && pact_game_wants_ui_gaze(app.game) && !app.env->CallBooleanMethod(os->activity->clazz,app.hasEye))
            pact_game_gaze_permission(app.game, false);
        break;
    case APP_CMD_PAUSE:
        app.resumed = false;
        clearControls(app);
        if (app.xr) {
            input(&app, "suspend", 0, 0);
            stopPresenter(app);
        } else {
            app.audioGranted = app.retryAudio = false;
            input(&app, "audio-lost", 0, 0);
            if (app.phone) app.phone->pause(true);
        }
        break;
    case APP_CMD_INIT_WINDOW:
        if (!app.xr) {
            measureWindow(app);
            foregroundIfActive(app);
        }
        break;
    case APP_CMD_TERM_WINDOW:
        if (!app.xr) {
            clearControls(app);
            // The NDK's destruction callback must not return with a worker
            // still accessing the window, even if we hold a native reference.
            stopPresenter(app);
            app.windowWidth = app.windowHeight = 0;
        }
        break;
    case APP_CMD_WINDOW_RESIZED:
        if (!app.xr) measureWindow(app);
        break;
    case APP_CMD_GAINED_FOCUS:
        app.focused = true;
        app.access.pollAt = {};
        app.last = Clock::now();
        if (!app.xr) foregroundIfActive(app);
        break;
    case APP_CMD_LOST_FOCUS:
        app.focused = false;
        clearControls(app);
        break;
    }
}

std::vector<AccessibleButton> readButtons(App& app) {
    const int w = pact_game_width(app.game), h = pact_game_height(app.game);
    const auto view = pact::fitViewport(app.windowWidth, app.windowHeight, w, h, app.insets);
    std::vector<AccessibleButton> rows;
    if (!view.w || !view.h) return rows;
    const auto count = pact_game_button_count(app.game);
    rows.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        float x, y, width, height;
        char text[2048];
        const int id = int(pact_game_button_id(app.game, i));
        if (id <= 0 || !pact_game_button(app.game, i, &x, &y, &width, &height, text, sizeof(text)))
            continue;
        const auto px = [&](float u) { return view.x + int(std::lround(u * view.w / w)); };
        const auto py = [&](float v) { return view.y + int(std::lround(v * view.h / h)); };
        rows.push_back({id, {px(x), py(y), px(x + width), py(y + height)},
                        (x + width / 2) / w, (y + height / 2) / h, text,
                        pact_game_button_selected(app.game, i)});
    }
    return rows;
}

// Only the game thread reads PactGame. Java queues a snapshot request (-1)
// or a click (revision and stable button id) without waiting for a frame.
void handleAccessibility(App& app, jlong request) {
    auto& bridge = app.access;
    auto fresh = readButtons(app);
    auto sameLayout = [&] {
        return std::equal(fresh.begin(), fresh.end(), bridge.published.begin(), bridge.published.end(),
                          [](const auto& a, const auto& b) {
                              return a.id == b.id && a.bounds == b.bounds && a.u == b.u && a.v == b.v &&
                                     a.selected == b.selected;
                          });
    };
    auto sameText = [&] {
        return std::equal(fresh.begin(), fresh.end(), bridge.published.begin(), bridge.published.end(),
                          [](const auto& a, const auto& b) { return a.label == b.label; });
    };
    if (request > 0 && (request >> 32) == bridge.revision && sameLayout() &&
        (pact_game_in_combat(app.game) || sameText())) {
        const auto id = uint32_t(request);
        for (const auto& b : fresh) {
            if (uint32_t(b.id) != id) continue;
            retryAudioOnInput(app);
            input(&app, "click", b.u, b.v);
            app.controls.touch();
            app.controls.update();
            break;
        }
        fresh = readButtons(app);
    }
    const bool layoutChanged = !sameLayout();
    if (!layoutChanged && sameText()) return;
    const bool structure = layoutChanged || !pact_game_in_combat(app.game);
    const int revision = structure ? (bridge.revision == INT32_MAX ? 1 : bridge.revision + 1) : bridge.revision;

    // Transfer one bounded array pair per changed snapshot. UTF-8 labels are
    // decoded by Java, not JNI's modified UTF-8 string conversion.
    std::vector<jint> geometry;
    std::string labels;
    geometry.reserve(fresh.size() * 7);
    for (const auto& b : fresh) {
        geometry.push_back(b.id);
        geometry.insert(geometry.end(), b.bounds.begin(), b.bounds.end());
        geometry.push_back(int(b.label.size()));
        geometry.push_back(b.selected ? 1 : 0);
        labels += b.label;
    }
    auto env = app.env;
    auto entries = env->NewIntArray(jsize(geometry.size()));
    if (!entries) return;
    auto names = env->NewByteArray(jsize(labels.size()));
    if (!names) {
        env->DeleteLocalRef(entries);
        return;
    }
    if (!geometry.empty())
        env->SetIntArrayRegion(entries, 0, jsize(geometry.size()), geometry.data());
    if (!labels.empty())
        env->SetByteArrayRegion(names, 0, jsize(labels.size()), reinterpret_cast<const jbyte*>(labels.data()));
    env->CallVoidMethod(app.os->activity->clazz, bridge.publishButtonStates, revision, jboolean(structure), entries, names);
    env->DeleteLocalRef(entries);
    env->DeleteLocalRef(names);
    bridge.revision = revision;
    bridge.published = std::move(fresh);
}

void hoverAccessibility(App& app, AInputEvent* event, bool exit) {
    auto& bridge = app.access;
    int id = 0;
    if (!exit && AMotionEvent_getPointerCount(event)) {
        const float x = AMotionEvent_getX(event, 0), y = AMotionEvent_getY(event, 0);
        for (const auto& b : bridge.published) {
            const auto& r = b.bounds;
            if (x >= r[0] && y >= r[1] && x < r[2] && y < r[3]) id = b.id;
        }
    }
    if (bridge.hovered != id) {
        bridge.hovered = id;
        app.env->CallVoidMethod(app.os->activity->clazz, bridge.hoverButton, id);
    }
}

// On some devices the same Back gesture arrives via both the input queue
// and OnBackInvoked. Coalesce only cross-channel duplicates.
void dispatchBack(App& app, bool system) {
    const auto now=Clock::now();
    if (app.lastBackFromSystem!=system && now-app.lastBack<std::chrono::milliseconds(300))
        return;
    app.lastBack=now;
    app.lastBackFromSystem=system;
    retryAudioOnInput(app);
    input(&app,"back",0,0);
}

void updateFlatControls(App& app, Clock::time_point now) {
    // Coalesce native requests and inset updates. No View queries or waits on the UI thread.
    if (now < app.access.pollAt) return;
    app.access.pollAt = now + std::chrono::milliseconds(32);
    syncPhoneAudio(app);
    auto activity = app.os->activity->clazz;
    const auto packed = static_cast<uint64_t>(app.env->CallLongMethod(activity, app.safeInsets));
    const PactInsets insets{int(packed & 0xffff), int((packed >> 16) & 0xffff),
                            int((packed >> 32) & 0xffff), int(packed >> 48)};
    if (insets.left != app.insets.left || insets.top != app.insets.top ||
        insets.right != app.insets.right || insets.bottom != app.insets.bottom) {
        app.controls.cancelTouches();
        app.insets = insets;
    }
    if (app.windowWidth <= 0 || app.windowHeight <= 0) measureWindow(app);
    pact_game_set_display_size(app.game, app.windowWidth - insets.left - insets.right,
                               app.windowHeight - insets.top - insets.bottom);
    if (!app.focused) return;
    const auto request = app.env->CallLongMethod(activity, app.access.takeRequest);
    if (request == -2)
        dispatchBack(app, true);
    else if (request != 0)
        handleAccessibility(app, request);
    // Android sends no neutral axis event when a Bluetooth pad disappears.
    if (app.pad.id > 0 && now >= app.pad.checkAt) {
        app.pad.checkAt = now + std::chrono::milliseconds(500);
        if (!app.env->CallBooleanMethod(activity, app.hasPad, app.pad.id)) disconnectPad(app);
    }
    app.controls.update();
}

void submitPad(App& app, AInputEvent* event) {
    app.pad.id = AInputEvent_getDeviceId(event);
    auto state = app.pad.state;
    state.up |= app.pad.hatY < -.5f;
    state.down |= app.pad.hatY > .5f;
    state.left |= app.pad.hatX < -.5f;
    state.right |= app.pad.hatX > .5f;
    app.controls.pad(state);
}

bool padKey(App& app, AInputEvent* event, int code) {
    if (AKeyEvent_getRepeatCount(event)) return true;
    const bool down = AKeyEvent_getAction(event) == AKEY_EVENT_ACTION_DOWN;
    auto& p = app.pad.state;
    switch (code) {
    case AKEYCODE_DPAD_UP: p.up = down; break;
    case AKEYCODE_DPAD_DOWN: p.down = down; break;
    case AKEYCODE_DPAD_LEFT: p.left = down; break;
    case AKEYCODE_DPAD_RIGHT: p.right = down; break;
    case AKEYCODE_DPAD_CENTER: case AKEYCODE_BUTTON_A: p.a = down; break;
    case AKEYCODE_BUTTON_B: p.b = down; break;
    case AKEYCODE_BUTTON_X: p.x = down; break;
    case AKEYCODE_BUTTON_Y: p.y = down; break;
    case AKEYCODE_BUTTON_L1: p.lb = down; break;
    case AKEYCODE_BUTTON_START: p.start = down; break;
    default: return false;
    }
    if (down) retryAudioOnInput(app);
    submitPad(app, event);
    return true;
}

bool key(App& app, AInputEvent* event) {
    const int code = AKeyEvent_getKeyCode(event);
    if (code < 0 || size_t(code) >= app.keys.size()) return false;
    const int source = AInputEvent_getSource(event);
    if (!app.xr && ((source & AINPUT_SOURCE_GAMEPAD) == AINPUT_SOURCE_GAMEPAD ||
                    (code >= AKEYCODE_BUTTON_A && code <= AKEYCODE_BUTTON_MODE))) {
        if (padKey(app, event, code)) return true;
    }
    const char* action = nullptr;
    switch (code) {
    case AKEYCODE_W: case AKEYCODE_DPAD_UP: action = "up"; break;
    case AKEYCODE_S: case AKEYCODE_DPAD_DOWN: action = "down"; break;
    case AKEYCODE_A: case AKEYCODE_DPAD_LEFT: action = "left"; break;
    case AKEYCODE_D: case AKEYCODE_DPAD_RIGHT: action = "right"; break;
    case AKEYCODE_ENTER: case AKEYCODE_DPAD_CENTER: case AKEYCODE_BUTTON_A: action = "accept"; break;
    case AKEYCODE_ESCAPE: case AKEYCODE_BACK: case AKEYCODE_BUTTON_B: action = "back"; break;
    case AKEYCODE_E: case AKEYCODE_BUTTON_L1: action = "parry"; break;
    case AKEYCODE_SPACE: case AKEYCODE_BUTTON_R1: action = "dash"; break;
    case AKEYCODE_F: case AKEYCODE_BUTTON_X: action = "nova"; break;
    case AKEYCODE_Q: case AKEYCODE_BUTTON_Y: action = "pact"; break;
    case AKEYCODE_R: case AKEYCODE_BUTTON_SELECT: action = "parley"; break;
    case AKEYCODE_P: case AKEYCODE_BUTTON_START: action = "pause"; break;
    default: return false;
    }
    const bool down = AKeyEvent_getAction(event) == AKEY_EVENT_ACTION_DOWN;
    // Focus loss clears the key bitmap while a physical keyboard can still
    // send repeated DOWN events from the old press. Leave system keys alone.
    if (!app.xr && down && AKeyEvent_getRepeatCount(event)) return true;
    if (!app.xr && code != AKEYCODE_BACK && !app.controls.usingKeyboard()) {
        if (!down) return true;
        app.keys.fill(false);
        app.controls.keyboard();
    }
    if (app.keys[code] == down) return true;
    app.keys[code] = down;
    const auto& k = app.keys;
    if (code != AKEYCODE_BACK)
        input(&app, "move", float(k[AKEYCODE_D] || k[AKEYCODE_DPAD_RIGHT]) - float(k[AKEYCODE_A] || k[AKEYCODE_DPAD_LEFT]),
                            float(k[AKEYCODE_S] || k[AKEYCODE_DPAD_DOWN]) - float(k[AKEYCODE_W] || k[AKEYCODE_DPAD_UP]));
    if (!app.xr && code == AKEYCODE_BACK) {
        if (!down && !(AKeyEvent_getFlags(event) & AKEY_EVENT_FLAG_CANCELED))
            dispatchBack(app, false);
    } else if (down) {
        if (!app.xr) retryAudioOnInput(app);
        input(&app, action, 0, 0);
    }
    if (!app.xr) app.controls.update();
    return true;
}

int32_t handleInput(android_app* os, AInputEvent* event) {
    auto& app = *static_cast<App*>(os->userData);
    if (!app.game || app.failed || (!app.xr && (!app.resumed || !app.focused || !os->window))) return 0;
    if (AInputEvent_getType(event) == AINPUT_EVENT_TYPE_KEY) {
        if (!app.xr && AKeyEvent_getAction(event) == AKEY_EVENT_ACTION_DOWN && syncPhoneAudio(app)) return 1;
        return key(app, event);
    }
    if (AInputEvent_getType(event) != AINPUT_EVENT_TYPE_MOTION) return 0;
    const int raw = AMotionEvent_getAction(event);
    const int action = raw & AMOTION_EVENT_ACTION_MASK;
    const auto source = AInputEvent_getSource(event);
    if ((source & AINPUT_SOURCE_JOYSTICK) == AINPUT_SOURCE_JOYSTICK) {
        const auto axis = [&](int code) { return AMotionEvent_getAxisValue(event, code, 0); };
        if (app.xr) {
            input(&app, "move", axis(AMOTION_EVENT_AXIS_X), axis(AMOTION_EVENT_AXIS_Y));
        } else if (action == AMOTION_EVENT_ACTION_CANCEL) {
            disconnectPad(app);
        } else {
            auto& p = app.pad.state;
            p.lx = axis(AMOTION_EVENT_AXIS_X);
            p.ly = axis(AMOTION_EVENT_AXIS_Y);
            p.rx = axis(AMOTION_EVENT_AXIS_Z);
            p.ry = axis(AMOTION_EVENT_AXIS_RZ);
            app.pad.hatX = axis(AMOTION_EVENT_AXIS_HAT_X);
            app.pad.hatY = axis(AMOTION_EVENT_AXIS_HAT_Y);
            submitPad(app, event);
        }
        return 1;
    }
    if (app.xr || !os->window) return 0;
    if (action == AMOTION_EVENT_ACTION_HOVER_ENTER || action == AMOTION_EVENT_ACTION_HOVER_MOVE ||
        action == AMOTION_EVENT_ACTION_HOVER_EXIT) {
        hoverAccessibility(app, event, action == AMOTION_EVENT_ACTION_HOVER_EXIT);
        return 1;
    }
    if (action == AMOTION_EVENT_ACTION_CANCEL) {
        app.controls.cancelTouches();
        return 1;
    }
    const size_t index = (raw & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >>
                         AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;
    const auto count = AMotionEvent_getPointerCount(event);
    if (index >= count) return 0;
    if (action == AMOTION_EVENT_ACTION_UP || action == AMOTION_EVENT_ACTION_POINTER_UP) {
        app.controls.touchUp(AMotionEvent_getPointerId(event, index));
        return 1;
    }
    const int width = app.windowWidth, height = app.windowHeight;
    const auto view = pact::fitViewport(width, height, pact_game_width(app.game), pact_game_height(app.game),
                                        app.insets);
    if (!view.w || !view.h) return 0;
    if (action == AMOTION_EVENT_ACTION_DOWN || action == AMOTION_EVENT_ACTION_POINTER_DOWN) {
        if (syncPhoneAudio(app)) return 1;
        if (action == AMOTION_EVENT_ACTION_DOWN) app.controls.cancelTouches();
        const float px = AMotionEvent_getX(event, index), py = AMotionEvent_getY(event, index);
        // Ignore a press beginning under a system gesture or cutout. A finger
        // already steering may still cross this edge without changing roles.
        if (px >= app.insets.left && px < width - app.insets.right &&
            py >= app.insets.top && py < height - app.insets.bottom) {
            if (action == AMOTION_EVENT_ACTION_DOWN) retryAudioOnInput(app);
            app.controls.touchDown(AMotionEvent_getPointerId(event, index), view.u(px), view.v(py));
        }
    } else if (action == AMOTION_EVENT_ACTION_MOVE) {
        for (size_t i = 0; i < count; ++i)
            app.controls.touchMove(AMotionEvent_getPointerId(event, i), view.u(AMotionEvent_getX(event, i)),
                                   view.v(AMotionEvent_getY(event, i)));
    } else return 0;
    return 1;
}

void reportFailure(App& app, jmethodID showError) {
    app.failed = true;
    std::string message = app.xr ? "Could not start the OpenXR session. " : "Could not start Vulkan. ";
    message += app.lastLog;
    __android_log_print(ANDROID_LOG_ERROR, "NemesisPact", "%s", message.c_str());
    const auto detail = app.env->NewStringUTF(message.c_str());
    app.env->CallVoidMethod(app.os->activity->clazz, showError, detail);
    app.env->DeleteLocalRef(detail);
}
}

void android_main(android_app* os) {
    App app;
    app.os = os;
    auto* activity = os->activity;
    if (activity->vm->AttachCurrentThread(&app.env, nullptr) != JNI_OK) { ANativeActivity_finish(activity); return; }
    auto klass = app.env->GetObjectClass(activity->clazz);
    auto isXr = app.env->GetMethodID(klass, "usesOpenXR", "()Z");
    auto showError = app.env->GetMethodID(klass, "showGraphicsFailure", "(Ljava/lang/String;)V");
    app.xr = app.env->CallBooleanMethod(activity->clazz, isXr);
    if (app.xr) {
        app.askEye = app.env->GetMethodID(klass,"askEyePermission","()V");
        app.hasEye = app.env->GetMethodID(klass,"hasEyePermission","()Z");
        app.eyeResult = app.env->GetMethodID(klass,"eyePermissionResult","()I");
    } else {
        app.safeInsets = app.env->GetMethodID(klass, "safeInsets", "()J");
        app.hasPad = app.env->GetMethodID(klass, "hasPad", "(I)Z");
        app.takeAudioState = app.env->GetMethodID(klass, "takeAudioState", "()I");
        app.setGameAudioEnabled = app.env->GetMethodID(klass, "setGameAudioEnabled", "(Z)V");
        app.requestGameAudio = app.env->GetMethodID(klass, "requestGameAudio", "()V");
        app.access.takeRequest = app.env->GetMethodID(klass, "takeUiRequest", "()J");
        app.access.publishButtonStates = app.env->GetMethodID(klass, "publishButtonStates", "(IZ[I[B)V");
        app.access.hoverButton = app.env->GetMethodID(klass, "hoverButton", "(I)V");
    }
    app.env->DeleteLocalRef(klass);
    app.game = pact_game_create();
    if (app.game) {
        char language[3]{};
        AConfiguration_getLanguage(os->config, language);
        pact_game_configure(app.game, activity->internalDataPath, language);
        if (!app.xr) {
            input(&app, "audio-lost", 0, 0);
            app.controls.setGame(app.game);
            app.controls.touch();
        }
    }
    os->userData = &app;
    os->onAppCmd = command;
    os->onInputEvent = handleInput;
    if (!app.game) { reportFailure(app, showError); }
    using PhoneState = pact::PhoneWorker::State;
    bool reportedBusy = false;
    while (!os->destroyRequested) {
        const auto active = [&] { return app.resumed && !app.failed && (app.xr || os->window); };
        // The worker wakes this looper as soon as a frame can be consumed.
        // Still poll JNI for Back, accessibility and pad removal during stalls.
        int delay = active() ? 0 : -1;
        if (!delay && app.phone) {
            const auto state = app.phone->state();
            if (state == PhoneState::Busy || state == PhoneState::Queued) delay = 24;
        }
        android_poll_source* source = nullptr;
        int events;
        const int id = ALooper_pollOnce(delay, nullptr, &events, reinterpret_cast<void**>(&source));
        if (id >= 0 && source) {
            source->process(os, source);
            if (app.xr || os->destroyRequested) continue;
        }
        if (!active()) continue;
        if (app.xr) {
            if (!app.presenter) {
                PactConfig config{true, os->window, activity->vm, activity->clazz, input, &app, logMessage,
                                  inCombat, isButton, relativeHand, app.insets};
                app.presenter = pact_create(&config);
                app.last = Clock::now();
                if (!app.presenter) { reportFailure(app, showError); continue; }
                pact_game_configure_xr(app.game, pact_supports_passthrough(app.presenter),
                                       pact_supports_opaque(app.presenter), pact_supports_gaze(app.presenter));
            }
            updateXrControls(app);
        } else {
            const auto now = Clock::now();
            updateFlatControls(app, now);
            if (pact_game_wants_exit(app.game)) {
                app.resumed = false;
                ANativeActivity_finish(activity);
                continue;
            }
            if (!app.phone) {
                app.last = now;
                reportedBusy = false;
                try {
                    app.phone = std::make_unique<pact::PhoneWorker>(
                        pact_game_width(app.game), pact_game_height(app.game), os->window, os->looper);
                } catch (const std::exception& e) {
                    app.lastLog = e.what();
                    reportFailure(app, showError);
                    continue;
                }
            }
            const auto state = app.phone->state();
            if (state == PhoneState::Failed) {
                app.lastLog = app.phone->error();
                reportFailure(app, showError);
                continue;
            }
            if (state != PhoneState::Requested) {
                if (!reportedBusy && now - app.last >= std::chrono::milliseconds(250)) {
                    __android_log_print(ANDROID_LOG_WARN, "NemesisPact",
                                        "Vulkan worker pending 250 ms, servicing Android events");
                    reportedBusy = true;
                }
                continue;
            }
            reportedBusy = false;
        }
        // Advance only for a requested frame. A stalled GPU must not consume
        // the player's dodge window or run the encounter for seconds unseen.
        const auto now = Clock::now();
        pact_game_update(app.game, std::min(std::chrono::duration<float>(now - app.last).count(), .1f));
        app.last = now;
        if (!app.xr) app.controls.update();
        uint32_t count = 0;
        const auto* vertices = pact_game_vertices(app.game, &count);
        const auto width = pact_game_width(app.game), height = pact_game_height(app.game);
        if (pact_game_wants_exit(app.game) ||
            (app.xr && !pact_frame_vertices(app.presenter, vertices, count, width, height))) {
            app.resumed = false;
            ANativeActivity_finish(activity);
        } else if (!app.xr) {
            try {
                app.phone->submit(vertices, count, width, height, app.insets);
            } catch (const std::exception& e) {
                app.lastLog = e.what();
                reportFailure(app, showError);
            }
        }
    }
    stopPresenter(app);
    pact_game_destroy(app.game);
    activity->vm->DetachCurrentThread();
}
