#include <android/log.h>
#include <android/native_window.h>
#include <android_native_app_glue.h>
#include <jni.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <string>
#include "pact_game.h"
#include "pact_present.h"

namespace {
using Clock = std::chrono::steady_clock;
struct App {
    android_app* os = nullptr;
    JNIEnv* env = nullptr;
    PactGame* game = nullptr;
    PactPresenter* presenter = nullptr;
    bool xr = false, resumed = false, failed = false;
    bool waitingForEyePermission = false;
    jmethodID askEye{}, hasEye{}, eyeResult{};
    int stick = -1, trigger = -1;
    float stickX = 0, stickY = 0;
    std::array<bool, 256> keys{};
    Clock::time_point last;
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
    if (app.presenter) pact_destroy(app.presenter);
    app.presenter = nullptr;
}
void clearControls(App& app) {
    app.stick = app.trigger = -1;
    app.keys.fill(false);
    input(&app, "move", 0, 0);
    input(&app, "fire", 0, 0);
}
void command(android_app* os, int32_t cmd) {
    auto& app = *static_cast<App*>(os->userData);
    switch (cmd) {
    case APP_CMD_RESUME:
        app.resumed = true;
        app.last = Clock::now();
        if (app.xr && pact_game_wants_ui_gaze(app.game) && !app.env->CallBooleanMethod(os->activity->clazz,app.hasEye))
            pact_game_gaze_permission(app.game, false);
        break;
    case APP_CMD_PAUSE:
        app.resumed = false;
        clearControls(app);
        input(&app, "suspend", 0, 0);
        stopPresenter(app);
        break;
    case APP_CMD_TERM_WINDOW: if (!app.xr) stopPresenter(app); break;
    case APP_CMD_LOST_FOCUS:
        clearControls(app);
        if (!app.xr) input(&app, "suspend", 0, 0);
        break;
    }
}

bool key(App& app, AInputEvent* event) {
    const int code = AKeyEvent_getKeyCode(event);
    if (code < 0 || size_t(code) >= app.keys.size()) return false;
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
    if (app.keys[code] == down) return true;
    app.keys[code] = down;
    const auto& k = app.keys;
    input(&app, "move", float(k[AKEYCODE_D] || k[AKEYCODE_DPAD_RIGHT]) - float(k[AKEYCODE_A] || k[AKEYCODE_DPAD_LEFT]),
                        float(k[AKEYCODE_S] || k[AKEYCODE_DPAD_DOWN]) - float(k[AKEYCODE_W] || k[AKEYCODE_DPAD_UP]));
    if (down) input(&app, action, 0, 0);
    return true;
}

int32_t handleInput(android_app* os, AInputEvent* event) {
    auto& app = *static_cast<App*>(os->userData);
    if (AInputEvent_getType(event) == AINPUT_EVENT_TYPE_KEY) return key(app, event);
    if (AInputEvent_getType(event) != AINPUT_EVENT_TYPE_MOTION) return 0;
    const auto source = AInputEvent_getSource(event);
    if ((source & AINPUT_SOURCE_JOYSTICK) == AINPUT_SOURCE_JOYSTICK) {
        input(&app, "move", AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_X, 0),
                            AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_Y, 0));
        return 1;
    }
    if (app.xr || !os->window) return 0;
    const int raw = AMotionEvent_getAction(event);
    const int action = raw & AMOTION_EVENT_ACTION_MASK;
    if (action == AMOTION_EVENT_ACTION_CANCEL) { clearControls(app); return 1; }
    const int index = (raw & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;
    const int width = ANativeWindow_getWidth(os->window), height = ANativeWindow_getHeight(os->window);
    const int gameW = pact_game_width(app.game), gameH = pact_game_height(app.game);
    const float scale = std::min(float(width) / gameW, float(height) / gameH);
    if (scale <= 0) return 0;
    const float left = (width - gameW * scale) * 0.5f, top = (height - gameH * scale) * 0.5f;
    for (size_t i = 0; i < AMotionEvent_getPointerCount(event); ++i) {
        const int id = AMotionEvent_getPointerId(event, i);
        const float x = (AMotionEvent_getX(event, i) - left) / (gameW * scale);
        const float y = (AMotionEvent_getY(event, i) - top) / (gameH * scale);
        if (int(i) == index && (action == AMOTION_EVENT_ACTION_DOWN || action == AMOTION_EVENT_ACTION_POINTER_DOWN)) {
            if (x < 0 || x > 1 || y < 0 || y > 1) continue;
            input(&app, "click", x, y);
            if (app.stick == -1 && x < 0.48f) {
                app.stick = id; app.stickX = x; app.stickY = y;
            } else if (app.trigger == -1) {
                app.trigger = id;
                input(&app, "aim", x, y);
                input(&app, "fire", 1, 0);
            }
        } else if (action == AMOTION_EVENT_ACTION_MOVE) {
            if (app.stick == id) {
                const float dx = (x - app.stickX) * float(gameW) / gameH * 8, dy = (y - app.stickY) * 8;
                const float length = std::max(1.f, std::hypot(dx, dy));
                input(&app, "move", dx/length, dy/length);
            } else if (id == app.trigger) input(&app, "aim", std::clamp(x, 0.f, 1.f), std::clamp(y, 0.f, 1.f));
        } else if (int(i) == index && (action == AMOTION_EVENT_ACTION_UP || action == AMOTION_EVENT_ACTION_POINTER_UP)) {
            if (id == app.stick) { app.stick = -1; input(&app, "move", 0, 0); }
            if (id == app.trigger) { app.trigger = -1; input(&app, "fire", 0, 0); }
        }
    }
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
    }
    app.env->DeleteLocalRef(klass);
    app.game = pact_game_create();
    if (app.game) {
        char language[3]{};
        AConfiguration_getLanguage(os->config, language);
        pact_game_configure(app.game, activity->internalDataPath, language);
    }
    os->userData = &app;
    os->onAppCmd = command;
    os->onInputEvent = handleInput;
    if (!app.game) { reportFailure(app, showError); }
    while (!os->destroyRequested) {
        const bool active = app.resumed && !app.failed && (app.xr || os->window);
        android_poll_source* source = nullptr;
        int events;
        const int id = ALooper_pollOnce(active ? 0 : -1, nullptr, &events, reinterpret_cast<void**>(&source));
        if (id >= 0 && source) {
            source->process(os, source);
            continue;
        }
        if (!active) continue;
        if (!app.presenter) {
            PactConfig config{app.xr, os->window, activity->vm, activity->clazz, input, &app, logMessage, inCombat, isButton, relativeHand};
            app.presenter = pact_create(&config);
            app.last = Clock::now();
            if (!app.presenter) { reportFailure(app, showError); continue; }
            if (app.xr) pact_game_configure_xr(app.game,pact_supports_passthrough(app.presenter),
                                                pact_supports_opaque(app.presenter),pact_supports_gaze(app.presenter));
        }
        if (app.xr) updateXrControls(app);
        const auto now = Clock::now();
        pact_game_update(app.game, std::min(std::chrono::duration<float>(now - app.last).count(), .1f));
        app.last = now;
        uint32_t count = 0;
        const auto* vertices = pact_game_vertices(app.game, &count);
        if (pact_game_wants_exit(app.game) ||
            !pact_frame_vertices(app.presenter, vertices, count, pact_game_width(app.game), pact_game_height(app.game))) {
            app.resumed = false;
            ANativeActivity_finish(activity);
        }
    }
    stopPresenter(app);
    pact_game_destroy(app.game);
    activity->vm->DetachCurrentThread();
}
