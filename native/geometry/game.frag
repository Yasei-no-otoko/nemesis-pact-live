#version 450
layout(location=0) in vec4 tint;
layout(location=1) in vec2 boardPosition;
layout(location=0) out vec4 result;
void main() {
    if(any(lessThan(boardPosition, vec2(0))) || any(greaterThan(boardPosition, vec2(1280, 800)))) discard;
    result = tint;
}
