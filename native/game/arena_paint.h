#pragma once
#include "art.h"
#include <algorithm>
#include <cmath>

// Flat-camera artwork uses the same vertex stream as the miniature models.
// Keep each marker on its collision point, even above a tall model. Only
// the 3D models retain the camera's slight shear along the height axis.
namespace art::flat {
constexpr float circle = 6.283185307f;
constexpr Color gold = rgb(221, 171, 97), pearl = rgb(255, 246, 206), night = rgb(4, 10, 20);
constexpr Color jewel[] = {rgb(68, 247, 207), rgb(191, 139, 255), rgb(255, 180, 68),
                           rgb(86, 211, 255), rgb(253, 136, 194), rgb(208, 224, 255)};
inline Color alpha(Color c, float opacity) {
    return (c & 0xffffffu) | (uint32_t(std::clamp(opacity, 0.f, 1.f) * 255 + .5f) << 24);
}
inline Color mix(Color a, Color b, float t) {
    t = std::clamp(t, 0.f, 1.f);
    auto channel = [&](int shift) {
        int left = (a >> shift) & 255, right = (b >> shift) & 255;
        return int(left + (right - left) * t + .5f);
    };
    return rgb(channel(0), channel(8), channel(16), channel(24));
}
inline float wave(float a) {
    return .5f + .5f * std::sin(a);
}
inline float fract(float t) {
    return t - std::floor(t);
}

// Independent, fixed-seed scenery variation. Drawing must never affect a run.
struct Noise {
    uint32_t state;
    float operator()() {
        state = state * 1664525u + 1013904223u;
        return (state >> 8) * (1.f / 16777216.f);
    }
};
struct Point {
    float x, y;
    Point operator+(Point v) const { return {x + v.x, y + v.y}; }
    Point operator-(Point v) const { return {x - v.x, y - v.y}; }
    Point operator*(float s) const { return {x * s, y * s}; }
    Point normal() const { return {-y, x}; }
};
inline Point dir(float a) {
    return {std::cos(a), std::sin(a)};
}
inline Point normalized(Point p) {
    float length = std::sqrt(p.x * p.x + p.y * p.y);
    if (length < .0001f)
        return {1, 0};
    return p * (1.f / length);
}
struct Plane {
    Draw &d;
    float z;

    PactVertex vertex(Point p, Color c) const { return {p.x, p.y + z * .08f, z, c}; }
    void tri(Point a, Point b, Point c, Color ca, Color cb, Color cc) const {
        d.tri(vertex(a, ca), vertex(b, cb), vertex(c, cc));
    }
    void tri(Point a, Point b, Point c, Color color) const { tri(a, b, c, color, color, color); }
    void quad(Point a, Point b, Point c, Point e, Color ca, Color cb, Color cc, Color ce) const {
        tri(a, b, c, ca, cb, cc);
        tri(a, c, e, ca, cc, ce);
    }
    void rect(float x, float y, float w, float h, Color top, Color bottom) const {
        quad({x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}, top, top, bottom, bottom);
    }
    void taper(Point a, Point b, float w, float end, Color ca, Color cb) const {
        auto v = normalized(b - a).normal() * .5f;
        quad(a - v * w, a + v * w, b + v * end, b - v * end, ca, ca, cb, cb);
    }
    void line(Point a, Point b, float w, Color c) const { taper(a, b, w, w, c, c); }
    // One rotation per fan, even in a dense volley. The last triangle uses
    // the exact first vertex to keep opaque discs and soft glows seamless.
    void fan(Point p, float rx, float ry, Color c, Color edge, int sides) const {
        Point first{p.x + rx, p.y}, prev = first;
        Point v{1, 0}, step = dir(circle / sides);
        for (int i = 1; i < sides; ++i) {
            v = v * step.x + v.normal() * step.y;
            Point next{p.x + v.x * rx, p.y + v.y * ry};
            tri(p, prev, next, c, edge, edge);
            prev = next;
        }
        tri(p, prev, first, c, edge, edge);
    }
    void halo(Point p, float rx, float ry, Color c, int sides = 18) const {
        fan(p, rx, ry, c, alpha(c, 0), sides);
    }
    void disc(Point p, float radius, Color c, int sides = 18) const { fan(p, radius, radius, c, c, sides); }
    void arc(Point p, float r, float start, float length, float w, Color c, int steps) const {
        Point v = dir(start), step = dir(length / steps);
        float a = r - w * .5f, b = r + w * .5f;
        for (int i = 0; i < steps; ++i) {
            Point next = v * step.x + v.normal() * step.y;
            quad(p + v * a, p + v * b, p + next * b, p + next * a, c, c, c, c);
            v = next;
        }
    }
    void ring(Point p, float r, float w, Color c, int steps = 64) const { arc(p, r, 0, circle, w, c, steps); }
    void spark(Point p, float length, Color color, float tilt = 0) const {
        Point u = dir(tilt) * length, v = u.normal();
        auto dim = alpha(color, 0);
        for (float sign : {-1.f, 1.f}) {
            tri(p - v * .12f, p + u * sign, p + v * .12f, color, dim, color);
            tri(p - u * .12f, p + v * sign * .7f, p + u * .12f, color, dim, color);
        }
    }
    void lozenge(Point p, Point axis, float length, float width, Color lit, Color shade) const {
        Point u = axis * length, v = axis.normal() * width;
        tri(p - u, p - v, p + u, lit, shade, lit);
        tri(p - u, p + u, p + v, shade, lit, lit);
    }
};
} // namespace art::flat
