#pragma once

#include "../../flat_viewport.h"
#include "../../pact_vertex.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#endif

namespace preview {
// Scalar reference for geometry.cpp's flat camera, D16 LEQUAL, alpha blending
// and game.frag board mask. This is for layout QA, not GPU benchmarking.
class Raster {
    struct Point {
        float x, y, z, boardY;
        std::array<float, 4> c;
    };
    int width, height;
    bool srgb;
    std::vector<unsigned char> bgr;
    std::vector<uint16_t> depth;
    float linear[256]{};

    Point project(const PactVertex &v) const {
        const bool ui = v.z < -4000.f;
        Point p{v.x * width / 1280.f, (v.y - (ui ? 0 : .08f * v.z)) * height / 800.f,
                ui ? .001f : .65f - .002f * v.z, v.y};
        for (int i = 0; i < 3; ++i)
            p.c[i] = linear[(v.rgba >> (16 - 8 * i)) & 255];
        p.c[3] = (v.rgba >> 24) / 255.f;
        return p;
    }
    unsigned char encode(float f) const {
        f = std::clamp(f, 0.f, 1.f);
        if (srgb)
            f = f <= .0031308f ? 12.92f * f : 1.055f * std::pow(f, 1.f / 2.4f) - .055f;
        return static_cast<unsigned char>(f * 255 + .5f);
    }
    static float edge(const Point &a, const Point &b, float x, float y) {
        return (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x);
    }
    static bool inclusive(const Point &a, const Point &b) { return b.y < a.y || (b.y == a.y && b.x > a.x); }
    void triangle(Point a, Point b, Point c) {
        float area = edge(a, b, c.x, c.y);
        if (std::abs(area) < 1e-6f)
            return;
        if (area < 0) {
            std::swap(b, c);
            area = -area;
        }
        const float inv = 1.f / area;
        const int x0 = std::max(0, int(std::ceil(std::min({a.x, b.x, c.x}) - .5f)));
        const int x1 = std::min(width - 1, int(std::floor(std::max({a.x, b.x, c.x}) - .5f)));
        const int y0 = std::max(0, int(std::ceil(std::min({a.y, b.y, c.y}) - .5f)));
        const int y1 = std::min(height - 1, int(std::floor(std::max({a.y, b.y, c.y}) - .5f)));
        const bool ea = inclusive(b, c), eb = inclusive(c, a), ec = inclusive(a, b);
        const bool flat = a.c == b.c && a.c == c.c;
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                const float u = edge(b, c, x + .5f, y + .5f), v = edge(c, a, x + .5f, y + .5f),
                            w = edge(a, b, x + .5f, y + .5f);
                if (u < 0 || v < 0 || w < 0 || (u == 0 && !ea) || (v == 0 && !eb) || (w == 0 && !ec))
                    continue;
                auto mix = [&](float s, float t, float r) { return s + ((t - s) * v + (r - s) * w) * inv; };
                const float by = mix(a.boardY, b.boardY, c.boardY);
                const float z = mix(a.z, b.z, c.z);
                if (by < 0 || by > 800 || z < 0 || z > 1)
                    continue;
                const auto d = static_cast<uint16_t>(z * 65535 + .5f);
                const int n = y * width + x;
                if (d > depth[n])
                    continue;
                depth[n] = d;
                const float alpha = flat ? a.c[3] : mix(a.c[3], b.c[3], c.c[3]);
                for (int i = 0; i < 3; ++i) {
                    auto &out = bgr[n * 3 + i];
                    const float color = flat ? a.c[i] : mix(a.c[i], b.c[i], c.c[i]);
                    out = encode(color * alpha + linear[out] * (1 - alpha));
                }
            }
        }
    }

  public:
    Raster(int w, int h, bool useSrgb)
        : width(w), height(h), srgb(useSrgb), bgr(3 * w * h), depth(w * h, 65535) {
        for (int i = 0; i < 256; ++i) {
            const float f = i / 255.f;
            linear[i] = !srgb ? f : f <= .04045f ? f / 12.92f : std::pow((f + .055f) / 1.055f, 2.4f);
        }
        const unsigned char clear[]{encode(.033f), encode(.022f), encode(.014f)};
        for (size_t i = 0; i < bgr.size(); ++i)
            bgr[i] = clear[i % 3];
    }
    void draw(const std::vector<PactVertex> &vertices) {
        for (size_t i = 0; i + 2 < vertices.size(); i += 3)
            triangle(project(vertices[i]), project(vertices[i + 1]), project(vertices[i + 2]));
    }
    // Documentation mode draws the original triangles at 2x/3x on both axes,
    // then averages samples in the attachment's blending space. Each output
    // pixel precedes the next unread input block, so this can resolve in place.
    void resolve(int samples) {
        if (samples == 1)
            return;
        const int w = width / samples, h = height / samples;
        const float scale = 1.f / (samples * samples);
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                float sum[3]{};
                for (int i = 0; i < samples; ++i) {
                    int offset = ((y * samples + i) * width + x * samples) * 3;
                    for (int j = 0; j < samples; ++j)
                        for (int c = 0; c < 3; ++c)
                            sum[c] += linear[bgr[offset++]];
                }
                for (int c = 0; c < 3; ++c)
                    bgr[(y * w + x) * 3 + c] = encode(sum[c] * scale);
            }
        }
        width = w;
        height = h;
        bgr.resize(w * h * 3);
    }
    // Mirror the flat host's final filtered blit into the safe display area.
    // Draw the actual logical source first so letterboxing, pixel centres and
    // pointer translation agree for ratios outside the supported range too.
    void present(int w, int h) {
        if (w == width && h == height)
            return;
        const auto view = pact::fitViewport(w, h, width, height);
        std::vector<unsigned char> out(w * h * 3);
        for (int y = 0; y < view.h; ++y) {
            const float sy = std::clamp((y + .5f) * height / view.h - .5f, 0.f, float(height - 1));
            const int top = int(sy) * width;
            const int bottom = std::min(int(sy) + 1, height - 1) * width;
            const float fy = sy - int(sy);
            for (int x = 0; x < view.w; ++x) {
                const float sx = std::clamp((x + .5f) * width / view.w - .5f, 0.f, float(width - 1));
                const int left = int(sx), right = std::min(left + 1, width - 1);
                const float fx = sx - left;
                for (int c = 0; c < 3; ++c) {
                    auto row = [&](int base) {
                        return linear[bgr[(base + left) * 3 + c]] * (1 - fx) +
                               linear[bgr[(base + right) * 3 + c]] * fx;
                    };
                    out[((view.y + y) * w + view.x + x) * 3 + c] =
                        encode(row(top) * (1 - fy) + row(bottom) * fy);
                }
            }
        }
        width = w;
        height = h;
        bgr.swap(out);
    }
    void save(std::filesystem::path path) {
#if defined(_WIN32)
        using Microsoft::WRL::ComPtr;
        auto check = [](HRESULT hr) {
            if (FAILED(hr))
                throw std::runtime_error("Could not encode PNG with Windows Imaging Component");
        };
        path += ".png";
        ComPtr<IWICImagingFactory> factory;
        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapEncoder> encoder;
        ComPtr<IWICBitmapFrameEncode> frame;
        check(
            CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)));
        check(factory->CreateStream(&stream));
        check(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE));
        check(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder));
        check(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache));
        check(encoder->CreateNewFrame(&frame, nullptr));
        check(frame->Initialize(nullptr));
        check(frame->SetSize(width, height));
        auto format = GUID_WICPixelFormat24bppBGR;
        check(frame->SetPixelFormat(&format));
        if (format != GUID_WICPixelFormat24bppBGR)
            throw std::runtime_error("PNG encoder rejected 24-bit pixels");
        check(frame->WritePixels(height, width * 3, static_cast<UINT>(bgr.size()), bgr.data()));
        check(frame->Commit());
        check(encoder->Commit());
#else
        path += ".ppm";
        std::ofstream out(path, std::ios::binary);
        out << "P6\n" << width << ' ' << height << "\n255\n";
        for (size_t i = 0; i < bgr.size(); i += 3) {
            out.put(bgr[i + 2]);
            out.put(bgr[i + 1]);
            out.put(bgr[i]);
        }
        out.close();
        if (!out)
            throw std::runtime_error("Could not save PPM");
#endif
    }
};
} // namespace preview
