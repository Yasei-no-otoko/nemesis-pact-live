#include "audio.h"
#include "mixer.h"
#include "simulation.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <utility>
#if defined(__ANDROID__)
#include <aaudio/AAudio.h>
#elif defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#include <thread>
#endif

namespace pact {
namespace {
std::int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}
} // namespace
struct Audio::Device {
    Mixer mixer;
    std::atomic<int> cue{-1}, intensity{20};
    std::atomic<unsigned> events{0};
    std::atomic<bool> ceasefire{false}, broken{false};
    std::atomic<std::int64_t> heartbeat{0};
    int rate = 48000;

    void render(std::int16_t *output, int frames) {
        // A suspended Activity or destroyed window stops sending updates.
        // Keep the callback silent until the foreground game has resumed.
        int current = nowMs() - heartbeat.load(std::memory_order_relaxed) < 500 ? cue.load() : -1;
        mixer.render(output, frames, rate, current, events.exchange(0), ceasefire.load(), intensity.load(),
                     broken.load());
    }

#if defined(__ANDROID__)
    AAudioStream *stream = nullptr;
    std::atomic<bool> disconnected{false};
    std::int64_t retry = 0;
    static aaudio_data_callback_result_t samples(AAudioStream *, void *user, void *data, int32_t frames) {
        static_cast<Device *>(user)->render(static_cast<std::int16_t *>(data), frames);
        return AAUDIO_CALLBACK_RESULT_CONTINUE;
    }
    static void error(AAudioStream *, void *user, aaudio_result_t) {
        static_cast<Device *>(user)->disconnected.store(true);
    }
    void start() {
        if (disconnected.exchange(false))
            close();
        if (stream || nowMs() < retry)
            return;
        retry = nowMs() + 3000;
        AAudioStreamBuilder *builder = nullptr;
        if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK)
            return;
        AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
        AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
        AAudioStreamBuilder_setChannelCount(builder, 2);
        AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_I16);
        AAudioStreamBuilder_setDataCallback(builder, samples, this);
        AAudioStreamBuilder_setErrorCallback(builder, error, this);
        auto opened = AAudioStreamBuilder_openStream(builder, &stream);
        AAudioStreamBuilder_delete(builder);
        if (opened != AAUDIO_OK) {
            stream = nullptr;
            return;
        }
        rate = AAudioStream_getSampleRate(stream);
        if (AAudioStream_requestStart(stream) != AAUDIO_OK)
            close();
    }
    void close() {
        if (stream) {
            AAudioStream_requestStop(stream);
            AAudioStream_close(stream);
            stream = nullptr;
        }
    }
    ~Device() { close(); }
#elif defined(_WIN32)
    HANDLE wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    std::atomic<bool> stopping{false};
    std::thread worker;
    void play() {
        constexpr int frames = 480, blocks = 4;
        WAVEFORMATEX format{};
        format.wFormatTag = WAVE_FORMAT_PCM;
        format.nChannels = 2;
        format.nSamplesPerSec = 48000;
        format.wBitsPerSample = 16;
        format.nBlockAlign = 4;
        format.nAvgBytesPerSec = 192000;
        while (!stopping) {
            HWAVEOUT wave = nullptr;
            if (waveOutOpen(&wave, WAVE_MAPPER, &format, reinterpret_cast<DWORD_PTR>(wake), 0,
                            CALLBACK_EVENT) != MMSYSERR_NOERROR) {
                WaitForSingleObject(wake, 3000);
                continue;
            }
            std::array<WAVEHDR, blocks> headers{};
            std::array<std::array<std::int16_t, frames * 2>, blocks> buffers{};
            int prepared = 0;
            for (; prepared < blocks; ++prepared) {
                auto &h = headers[prepared];
                h.lpData = reinterpret_cast<LPSTR>(buffers[prepared].data());
                h.dwBufferLength = DWORD(buffers[prepared].size() * sizeof(std::int16_t));
                if (waveOutPrepareHeader(wave, &h, sizeof h) != MMSYSERR_NOERROR)
                    break;
            }
            bool ready = prepared == blocks;
            int next = 0;
            while (ready && !stopping) {
                for (int i = 0; i < blocks; i++) {
                    auto &h = headers[next];
                    if (h.dwFlags & WHDR_INQUEUE)
                        break;
                    render(buffers[next].data(), frames);
                    if (waveOutWrite(wave, &h, sizeof h) != MMSYSERR_NOERROR) {
                        ready = false;
                        break;
                    }
                    next = (next + 1) % blocks;
                }
                if (ready)
                    WaitForSingleObject(wake, 50);
            }
            waveOutReset(wave);
            for (int i = 0; i < prepared; ++i)
                waveOutUnprepareHeader(wave, &headers[i], sizeof(WAVEHDR));
            waveOutClose(wave);
            if (!stopping)
                WaitForSingleObject(wake, 1000);
        }
    }
    void start() {
        if (wake && !worker.joinable())
            worker = std::thread([this] { play(); });
    }
    ~Device() {
        stopping = true;
        if (wake)
            SetEvent(wake);
        if (worker.joinable())
            worker.join();
        if (wake)
            CloseHandle(wake);
    }
#else
    void start() {}
#endif
};
Audio::Audio() = default;
Audio::~Audio() = default;
void Audio::update(Simulation *w, bool silent) {
    if (!device && silent) {
        if (w)
            w->soundEvents = 0;
        return;
    }
    if (!device)
        device = std::make_unique<Device>();
    int cue = 0, level = 20;
    if (w) {
        if (w->phase == Phase::Won)
            cue = 15;
        else if (w->phase == Phase::Dead)
            cue = 16;
        else if (w->phase != Phase::Combat)
            cue = 2;
        else {
            const auto boss = std::find_if(w->enemies.begin(), w->enemies.end(),
                                           [](const Enemy &e) { return e.type == Type::Boss && e.hp > 0; });
            cue = 3 + std::clamp(w->stage, 0, 5) * 2 + (boss != w->enemies.end());
            auto hostile = std::count_if(w->bullets.begin(), w->bullets.end(),
                                         [](const Bullet &b) { return b.hostile; });
            level = std::min(100, 28 + int(hostile * 100 / 180) +
                                      (boss == w->enemies.end() ? 0 : 20 + boss->phase * 11));
        }
    }
    unsigned events = w ? std::exchange(w->soundEvents, 0u) : 0;
    device->cue = silent ? -1 : cue;
    device->intensity = level;
    device->ceasefire = w && w->ceasefire;
    device->broken = w && w->broken;
    device->events.fetch_or(silent ? 0 : events);
    device->heartbeat = nowMs();
    if (!silent)
        device->start();
}
} // namespace pact
