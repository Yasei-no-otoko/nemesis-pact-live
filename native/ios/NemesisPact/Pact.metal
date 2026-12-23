#include <metal_stdlib>
using namespace metal;

struct GameVertex {
    packed_float3 position;
    uchar4 rgba;
};

struct Fragment {
    float4 position [[position]];
    float2 board;
    half4 color;
};

vertex Fragment pactVertex(uint id [[vertex_id]],
                           device const GameVertex *source [[buffer(0)]],
                           constant float2 &arena [[buffer(1)]]) {
    // Same orthographic camera and UI depth sentinel as geometry/game.vert.
    // Metal's positive clip-space Y points up, screen and arena Y point down.
    const float3 p = float3(source[id].position);
    const bool ui = p.z < -4000.0f;
    const float y = p.y - (ui ? 0.0f : 0.08f * p.z);
    const float depth = ui ? 0.001f : 0.65f - 0.002f * p.z;
    const float4 tint = float4(source[id].rgba) / 255.0f;
    const float3 linear = select(tint.rgb / 12.92f,
                                pow((tint.rgb + 0.055f) / 1.055f, float3(2.4f)),
                                tint.rgb > float3(0.04045f));
    Fragment out;
    out.position = float4(2.0f * p.x / arena.x - 1.0f, 1.0f - 2.0f * y / arena.y, depth, 1);
    out.board = p.xy / arena;
    out.color = half4(float4(linear, tint.a));
    return out;
}

fragment half4 pactFragment(Fragment in [[stage_in]]) {
    if (any(in.board < float2(0)) || any(in.board > float2(1)))
        discard_fragment();
    return in.color;
}
