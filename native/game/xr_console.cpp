#include "xr_console.h"
#include <algorithm>
#include <cmath>

namespace art::console {
void plate(Draw &d, float x, float y, float w, float h, float cut, Color fill) {
    const float c = std::min(cut, .5f * std::min(w, h));
    const float corners[][2] = {{c, 0},     {w - c, 0}, {w, c},     {w, h - c},
                                {w - c, h}, {c, h},     {0, h - c}, {0, c}};
    for (int i = 1; i < 7; ++i) {
        auto vertex = [&](int k) {
            return PactVertex{x + corners[k][0], y + corners[k][1], PACT_UI_Z, fill};
        };
        d.tri(vertex(0), vertex(i), vertex(i + 1));
    }
}

void keycap(Draw &d, float x, float y, float w, float h, Color face, Color rim, bool focused) {
    plate(d, x, y, w, h, 12, rim);
    const float edge = focused ? 4.f : 2.f;
    plate(d, x + edge, y + edge, w - 2 * edge, h - edge - 5, 10, face);
    if (focused) {
        d.line(x + 12, y + 7, x + std::min(45.f, w / 3), y + 7, 2, rim);
        d.line(x + w - 13, y + h - 9, x + w - 35, y + h - 9, 2, rim);
    }
}

void icon(Draw &d, Icon shape, float x, float y, float r, Color c) {
    auto stroke = [&](float x0, float y0, float x1, float y1) {
        d.line(x + x0 * r, y + y0 * r, x + x1 * r, y + y1 * r, std::max(2.5f, r * .17f), c);
    };
    switch (shape) {
    case Icon::Shield:
        stroke(-.8f, -.68f, 0, -.95f);
        stroke(0, -.95f, .8f, -.68f);
        stroke(.8f, -.68f, .68f, .25f);
        stroke(.68f, .25f, 0, .92f);
        stroke(0, .92f, -.68f, .25f);
        stroke(-.68f, .25f, -.8f, -.68f);
        stroke(-.4f, 0, -.12f, .32f);
        stroke(-.12f, .32f, .43f, -.37f);
        break;
    case Icon::Dash:
        for (float a : {-.82f, 0.f}) {
            stroke(a, -.63f, a + .68f, 0);
            stroke(a + .68f, 0, a, .63f);
        }
        break;
    case Icon::Nova:
        d.ring(x, y, r * .4f, std::max(2.f, r * .15f), c, PACT_UI_Z, 8);
        for (int i = 0; i < 8; ++i) {
            const float a = i * .78539816f, reach = i % 2 ? .8f : 1.f;
            stroke(.56f * std::cos(a), .56f * std::sin(a), reach * std::cos(a), reach * std::sin(a));
        }
        break;
    case Icon::Pinch:
        d.ring(x, y, r * .32f, 3, c, PACT_UI_Z, 16);
        stroke(-.92f, .69f, -.43f, .32f);
        stroke(.93f, -.68f, .42f, -.32f);
        break;
    case Icon::Move:
        stroke(-1, 0, 1, 0);
        stroke(0, -1, 0, 1);
        stroke(-1, 0, -.63f, -.34f);
        stroke(1, 0, .63f, .34f);
        stroke(0, -1, .34f, -.63f);
        stroke(0, 1, -.34f, .63f);
        break;
    }
}

void meter(Draw &d, float x, float y, float w, float h, int stops, float fraction, Color color) {
    const float step = w / stops, value = std::clamp(fraction, 0.f, 1.f) * stops;
    for (int i = 0; i < stops; ++i) {
        d.rect(x + i * step, y, step - 3, h, rgb(49, 71, 79));
        const float filled = std::clamp(value - i, 0.f, 1.f);
        if (filled > 0)
            d.rect(x + i * step, y, (step - 3) * filled, h, color);
    }
}

void leftPointer(Draw &d, float x, float y, float mx, float my) {
    constexpr auto blue = rgb(121, 208, 255);
    d.disc(x, y, 11, ink, PACT_UI_Z, 4);
    d.ring(x, y, 12, 3, blue, PACT_UI_Z, 4);
    if (std::hypot(mx, my) > .05f) {
        const float ox = x - 38 * mx, oy = y - 38 * my;
        d.line(ox, oy, x, y, 5, ink);
        d.line(ox, oy, x, y, 2.5f, blue);
        d.ring(ox, oy, 7, 2, blue, PACT_UI_Z, 16);
    }
}
void pointer(Draw &d, float x, float y, bool overButton, float pulse) {
    const auto c = overButton ? mint : ivory;
    const float radius = overButton ? 12.f : 9.f;
    d.ring(x, y, radius, 6, ink, PACT_UI_Z, 24);
    d.ring(x, y, radius, 2.8f, c, PACT_UI_Z, 24);
    d.disc(x, y, 2.6f, c);
    if (pulse > 0)
        d.ring(x, y, radius + 18 * (1 - pulse), 2, c, PACT_UI_Z, 24);
}
} // namespace art::console
