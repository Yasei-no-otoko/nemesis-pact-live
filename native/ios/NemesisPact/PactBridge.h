#pragma once

#include "../../game/pact_game.h"

#ifdef __cplusplus
extern "C" {
#endif

// A C boundary keeps C++ types and all the game state on the native side.
typedef struct NPInput NPInput;
typedef struct NPViewport {
    int x, y, width, height;
} NPViewport;
typedef struct NPPad {
    float lx, ly, rx, ry;
    bool up, down, left, right, a, b, x, y, lb, start;
} NPPad;

NPInput *np_input_create(PactGame *game);
void np_input_destroy(NPInput *input);
void np_input_update(NPInput *input);
void np_input_suspend(NPInput *input);
void np_touch_began(NPInput *input, int finger, float u, float v);
void np_touch_moved(NPInput *input, int finger, float u, float v);
void np_touch_ended(NPInput *input, int finger);
void np_touches_cancel(NPInput *input);
void np_pad_sample(NPInput *input, NPPad pad, bool baseline);
void np_pad_disconnected(NPInput *input);
NPViewport np_viewport(PactGame *game, int width, int height,
                       int left, int top, int right, int bottom);

#ifdef __cplusplus
}
#endif
