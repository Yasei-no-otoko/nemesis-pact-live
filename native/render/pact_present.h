#pragma once
#include "../pact_vertex.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct PactPresenter PactPresenter;

typedef struct PactInsets {
    int left, top, right, bottom;
} PactInsets;

typedef struct PactConfig {
    bool xr;
    void *window;   /* HWND or ANativeWindow; only used for flat mode. */
    void *instance; /* HINSTANCE or JavaVM. */
    void *activity; /* Android Activity reference valid until pact_destroy. */
    /* aim and click use tabletop coordinates [0,1], origin top left.
       click, parry, dash, nova, pact, parley and pause are press edges.
       fire is a right-trigger held state (x=0/1).
       move is a signed stick vector, positive down/right, zero on loss of focus.
       Off-table aim is sent as (-1,-1); it never generates a click. */
    void (*input)(void *user, const char *action, float x, float y);
    void *user;
    void (*log)(void *user, const char *message);
    bool (*inCombat)(void *user);
    bool (*isButton)(void *user, float u, float v);
    /* Control the optical left grip's position steering. The default is enabled.
       xr-steer-offset is an absolute offset from the ship's current anchor, in
       arena widths (right) and heights (toward the pilot). xr-steer-lost drops
       that anchor. The next offset starts from the current ship position. */
    bool (*relativeHand)(void *user);
    PactInsets safeInsets;
} PactConfig;

PactPresenter *pact_create(const PactConfig *config);
bool pact_supports_passthrough(const PactPresenter *presenter);
bool pact_supports_opaque(const PactPresenter *presenter);
bool pact_supports_gaze(const PactPresenter *presenter);
/* Call on the presentation thread. Set useGazeForUi only for UI with
   explicit user opt-in and a currently granted Android EYE_TRACKING_FINE permission. */
void pact_set_xr_preferences(PactPresenter *presenter, bool passthrough, bool useGazeForUi);
/* Run on one owner thread. False signals exit or error. */
bool pact_frame_vertices(PactPresenter *presenter, const PactVertex *vertices, uint32_t count, uint32_t width,
                         uint32_t height);
#if defined(__ANDROID__) || defined(_WIN32)
/* Flat Vulkan. Wait briefly for the previous submission or the next image before
   generating vertices. A busy surface keeps ownership until the next poll. */
typedef enum PactFlatStatus { PACT_FLAT_FAILED, PACT_FLAT_BUSY, PACT_FLAT_READY } PactFlatStatus;
PactFlatStatus pact_prepare_flat(PactPresenter *presenter, uint32_t width, uint32_t height);
#endif
/* Window pixels reserved for a camera cutout, navigation bar or mandatory system gestures. */
void pact_set_safe_insets(PactPresenter *presenter, PactInsets insets);
void pact_destroy(PactPresenter *presenter);

#ifdef __cplusplus
}
#endif
