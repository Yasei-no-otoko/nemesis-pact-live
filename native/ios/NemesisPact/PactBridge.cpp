#include "PactBridge.h"
#include "../../flat_input.h"
#include "../../flat_viewport.h"
#include <cstddef>
#include <new>

// Pact.metal reads packed_float3 followed by uchar4, without a vertex descriptor.
static_assert(sizeof(PactVertex) == 16 && offsetof(PactVertex, rgba) == 12);

struct NPInput {
    pact::FlatInput controls;
};
extern "C" {
NPInput *np_input_create(PactGame *game) {
    auto *input = new (std::nothrow) NPInput;
    if (input) {
        input->controls.setGame(game);
        input->controls.touch();
    }
    return input;
}
void np_input_destroy(NPInput *input) { delete input; }
void np_input_update(NPInput *input) { input->controls.update(); }
void np_input_suspend(NPInput *input) { input->controls.suspend(); }
void np_touch_began(NPInput *input, int finger, float u, float v) {
    input->controls.touchDown(finger, u, v);
}
void np_touch_moved(NPInput *input, int finger, float u, float v) {
    input->controls.touchMove(finger, u, v);
}
void np_touch_ended(NPInput *input, int finger) { input->controls.touchUp(finger); }
void np_touches_cancel(NPInput *input) { input->controls.cancelTouches(); }
void np_pad_sample(NPInput *input, NPPad pad, bool baseline) {
    const pact::PadState sample{pad.lx, pad.ly, pad.rx, pad.ry, pad.up, pad.down, pad.left,
                                pad.right, pad.a, pad.b, pad.x, pad.y, pad.lb, pad.start};
    if (baseline)
        input->controls.padBaseline(sample);
    else
        input->controls.pad(sample);
}
void np_pad_disconnected(NPInput *input) { input->controls.padDisconnected(); }
NPViewport np_viewport(PactGame *game, int width, int height,
                       int left, int top, int right, int bottom) {
    const auto rect = pact::fitViewport(width, height, pact_game_width(game), pact_game_height(game),
                                         {left, top, right, bottom});
    return {rect.x, rect.y, rect.w, rect.h};
}
}
