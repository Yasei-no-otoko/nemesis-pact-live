#pragma once
#include "../pact_vertex.h"
#include "simulation.h"
#include <string_view>

namespace art {
using Color = uint32_t;
constexpr Color rgb(int r, int g, int b, int a = 255) {
    return uint32_t(r) | (uint32_t(g) << 8) | (uint32_t(b) << 16) | (uint32_t(a) << 24);
}
constexpr Color ivory = rgb(243, 238, 222), brass = rgb(202, 174, 128), mint = rgb(153, 231, 208),
                muted = rgb(163, 183, 189);
constexpr Color ink = rgb(10, 22, 29), lineColor = rgb(55, 76, 80), amber = rgb(244, 194, 111),
                red = rgb(251, 140, 121);
struct Draw {
    bool japanese = false;
    bool lowEffects = false;
    std::vector<PactVertex> vertices;
    uint32_t spatialBackdropStart=0, spatialBackdropCount=0;
    uint32_t spatialReliefStart=0, spatialReliefCount=0;
    void tri(PactVertex a, PactVertex b, PactVertex c);
    void rect(float x, float y, float w, float h, Color color, float z = PACT_UI_Z);
    void line(float x0, float y0, float x1, float y1, float thickness, Color c, float z = PACT_UI_Z);
    void ring(float x, float y, float radius, float thickness, Color c, float z = PACT_UI_Z, int sides = 64);
    void disc(float x, float y, float radius, Color c, float z = PACT_UI_Z, int sides = 18);
    void text(float x, float baseline, float size, std::string_view s, Color color, bool serif = false,
              float tracking = 0);
    float measure(float size, std::string_view s, bool serif = false, float tracking = 0) const;
    float wrap(float x, float baseline, float width, float size, std::string_view s, Color color);
};
void arena(Draw &d, const pact::Simulation *sim, pact::Airframe ship, float clock, bool xr = false);
void bossPortrait(Draw &draw, int sectorIndex, float x, float y, float radius, float clock);
void shipPortrait(Draw &draw, pact::Airframe kit, float x, float y, float radius, float clock);
} // namespace art
