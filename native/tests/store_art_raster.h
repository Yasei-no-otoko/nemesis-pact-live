#pragma once

#include "../pact_vertex.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <stdexcept>
#include <vector>
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

namespace store {
// The title needs a transparent canvas, while Play needs a file with no
// alpha channel at all. Keep premultiplied coverage until after resolving.
class Canvas {
    const int w, h, samples, stride;
    const float scale;
    std::vector<uint32_t> pixels;
    std::vector<float> depth;

    static float edge(PactVertex a, PactVertex b, float x, float y) {
        return (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x);
    }
    static bool exclusive(PactVertex a, PactVertex b) {
        return a.y < b.y || (a.y == b.y && a.x > b.x);
    }
    void triangle(PactVertex a, PactVertex b, PactVertex c, bool model) {
        float area = edge(a, b, c.x, c.y);
        if (std::abs(area) < 1.e-6f)
            return;
        if (area < 0) {
            std::swap(b, c);
            area = -area;
        }
        const float inv = 1.f / area;
        const int x0 = std::max(0, int(std::ceil(std::min({a.x, b.x, c.x}) - .5f)));
        const int x1 = std::min(stride - 1, int(std::floor(std::max({a.x, b.x, c.x}) - .5f)));
        const int y0 = std::max(0, int(std::ceil(std::min({a.y, b.y, c.y}) - .5f)));
        const int y1 = std::min(h * samples - 1, int(std::floor(std::max({a.y, b.y, c.y}) - .5f)));
        const bool left = exclusive(b, c), top = exclusive(c, a), right = exclusive(a, b);
        const bool flat = a.rgba == b.rgba && a.rgba == c.rgba;
        auto channel = [](uint32_t color, int shift) { return float((color >> shift) & 255); };
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                const float u = edge(b, c, x + .5f, y + .5f);
                const float v = edge(c, a, x + .5f, y + .5f);
                const float t = edge(a, b, x + .5f, y + .5f);
                if (u < 0 || v < 0 || t < 0 || (!u && left) || (!v && top) || (!t && right))
                    continue;
                const int index = y * stride + x;
                auto interpolate = [&](float p, float q, float r) {
                    return p + ((q - p) * v + (r - p) * t) * inv;
                };
                if (model) {
                    float z = interpolate(a.z, b.z, c.z);
                    if (z < depth[index])
                        continue;
                    depth[index] = z;
                }
                auto &dest = pixels[index];
                if (flat && a.rgba >= 0xff000000u) {
                    dest = a.rgba;
                    continue;
                }
                auto source = [&](int shift) {
                    return interpolate(channel(a.rgba, shift), channel(b.rgba, shift), channel(c.rgba, shift));
                };
                float opacity = source(24) / 255.f;
                uint32_t result = 0;
                for (int shift : {0, 8, 16, 24}) {
                    float value = shift == 24 ? 255.f : source(shift);
                    value = value * opacity + channel(dest, shift) * (1 - opacity);
                    result |= uint32_t(std::clamp(value + .5f, 0.f, 255.f)) << shift;
                }
                dest = result;
            }
        }
    }

  public:
    Canvas(int width, int height, int aa)
        : w(width), h(height), samples(aa), stride(w * samples), scale(h * samples / 800.f),
          pixels(stride * h * samples) {}

    void paint(const std::vector<PactVertex> &vertices, bool model = false) {
        if (model)
            depth.assign(pixels.size(), -4096.f);
        auto project = [&](PactVertex v) {
            v.x *= scale;
            v.y *= scale;
            return v;
        };
        for (size_t i = 0; i + 2 < vertices.size(); i += 3)
            triangle(project(vertices[i]), project(vertices[i + 1]), project(vertices[i + 2]), model);
    }

    void save(const std::filesystem::path &path, bool transparent) const {
        const int channels = transparent ? 4 : 3;
        std::vector<BYTE> out(w * h * channels);
        BYTE *dst = out.data();
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                unsigned sum[4]{};
                for (int j = 0; j < samples; ++j)
                    for (int i = 0; i < samples; ++i) {
                        auto color = pixels[(y * samples + j) * stride + x * samples + i];
                        for (int k = 0; k < 4; ++k)
                            sum[k] += (color >> (8 * k)) & 255;
                    }
                const unsigned count = samples * samples;
                const unsigned coverage = sum[3];
                for (int k : {2, 1, 0})
                    *dst++ = coverage ? BYTE(std::min(255u, (sum[k] * 255 + coverage / 2) / coverage)) : 0;
                if (transparent)
                    *dst++ = BYTE((coverage + count / 2) / count);
                else if (coverage != count * 255)
                    throw std::runtime_error("Unpainted area in opaque store artwork");
            }
        }
        using Microsoft::WRL::ComPtr;
        auto check = [](HRESULT hr) {
            if (FAILED(hr))
                throw std::runtime_error("WIC could not write the store artwork");
        };
        ComPtr<IWICImagingFactory> factory;
        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapEncoder> encoder;
        ComPtr<IWICBitmapFrameEncode> frame;
        check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)));
        check(factory->CreateStream(&stream));
        check(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE));
        check(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder));
        check(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache));
        check(encoder->CreateNewFrame(&frame, nullptr));
        check(frame->Initialize(nullptr));
        check(frame->SetSize(w, h));
        auto required = transparent ? GUID_WICPixelFormat32bppBGRA : GUID_WICPixelFormat24bppBGR;
        auto format = required;
        check(frame->SetPixelFormat(&format));
        if (format != required)
            throw std::runtime_error("Unexpected PNG pixel format");
        check(frame->WritePixels(h, w * channels, static_cast<UINT>(out.size()), out.data()));
        check(frame->Commit());
        check(encoder->Commit());
    }
};
} // namespace store
