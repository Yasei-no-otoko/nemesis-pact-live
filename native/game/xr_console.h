#pragma once
#include "art.h"

namespace art::console {
enum class Icon { Shield, Dash, Nova, Pinch, Move };
void plate(Draw &d, float x, float y, float w, float h, float cut, Color fill);
void keycap(Draw &d, float x, float y, float w, float h, Color face, Color rim, bool focused);
void icon(Draw &d, Icon shape, float x, float y, float radius, Color color);
void meter(Draw &d, float x, float y, float width, float height, int stops, float fraction, Color color);
void leftPointer(Draw &d, float x, float y, float mx, float my);
void pointer(Draw &d, float x, float y, bool overButton, float pulse);
} // namespace art::console
