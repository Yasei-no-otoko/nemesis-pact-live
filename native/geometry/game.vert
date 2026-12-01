#version 450
layout(location=0) in vec3 position;
layout(location=1) in vec4 color;
layout(location=0) out vec4 tint;
layout(location=1) out vec2 boardPosition;
layout(push_constant) uniform Camera { mat4 clipFromGame; uint srgbAttachment; } camera;
void main() {
    bool ui = position.z < -4000.0;
    boardPosition = position.xy;
    gl_Position = camera.clipFromGame * vec4(position.xy, ui ? 0.0 : position.z, 1.0);
    if(ui) gl_Position.z = 0.001 * gl_Position.w;
    tint = color;
    if(camera.srgbAttachment != 0) {
        tint.rgb = mix(tint.rgb / 12.92, pow((tint.rgb + 0.055) / 1.055, vec3(2.4)), greaterThan(tint.rgb, vec3(0.04045)));
    }
}
