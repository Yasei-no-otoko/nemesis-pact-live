#include "audio.h"
#include "mixer.h"
#include "simulation.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <utility>
#if defined(__ANDROID__)
#include <aaudio/AAudio.h>
#include <android/log.h>
#include <dlfcn.h>
#elif defined(__APPLE__)
#include <AudioToolbox/AudioToolbox.h>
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
    // An independent phrase and reverb preserve the exact game position while
    // auditioning tracks. Allocate on the game thread before first publication.
    std::unique_ptr<Mixer> room;
    bool inRoom = false; // Audio callback only, or after the device has stopped.
    // One lock-free publication keeps the score, attack clock and phase changes in sync.
    struct Transport {
        std::int8_t cue = -1;
        std::uint8_t intensity = 20, phase = 0;
        bool ceasefire = false, broken = false;
        bool parley : 1;
        bool preview : 1;
        std::uint16_t warningMs = 0;
        Transport() : parley(false), preview(false) {}
    };
    static_assert(std::atomic<Transport>::is_always_lock_free,
                  "Audio callback must not wait on game thread");
    std::atomic<Transport> transport{Transport{}};
    std::atomic<unsigned> events{0}, roomEvents{0};
    std::atomic<float> master{1}, music{1}, sfx{1};
    std::atomic<std::int64_t> heartbeat{0};
    int rate = 48000;

    void clearEvents() {
        events.store(0);
        roomEvents.store(0);
    }
    Mixer &active() { return inRoom ? *room : mixer; }
    void suspendMixer() {
        std::int16_t mute[2]{};
        active().render(mute, 1, rate, MixState{});
    }
    // Only on the Windows audio worker, or after mobile callbacks have stopped.
    // Forget queued and already sounding effects, preserving the current score.
    void resetPlayback() {
        clearEvents();
        suspendMixer();
    }
    void render(std::int16_t *output, int frames) {
        // A suspended Activity or destroyed window stops sending updates.
        const auto t = transport.load();
        if (t.preview != inRoom) {
            suspendMixer();
            inRoom = t.preview;
        }
        const auto bits = (inRoom ? roomEvents : events).exchange(0);
        const int cue = nowMs() - heartbeat.load(std::memory_order_relaxed) < 500 ? t.cue : -1;
        MixState scene{cue, bits, t.ceasefire, t.intensity, t.broken, t.parley, t.phase};
        scene.preview = inRoom;
        scene.warningSeconds = t.warningMs * .001f;
        scene.master = master.load(std::memory_order_relaxed);
        scene.music = music.load(std::memory_order_relaxed);
        scene.sfx = sfx.load(std::memory_order_relaxed);
        active().render(output, frames, rate, scene);
    }

#if defined(__ANDROID__)
    AAudioStream *stream = nullptr;
    std::atomic<bool> disconnected{false}, played{false};
    std::int64_t retry = 0, nextCheck = 0;
    int profile = 0, channels = 2, burst = 0, xruns = 0;
    bool floating = false;

    static aaudio_data_callback_result_t samples(AAudioStream *, void *user, void *data, int32_t frames) {
        auto &self = *static_cast<Device *>(user);
        self.played.store(true, std::memory_order_relaxed);
        if (!self.floating && self.channels == 2) {
            self.render(static_cast<std::int16_t *>(data), frames);
        } else {
            // Some routes only open with the device's native layout. Convert in
            // bounded chunks, even when the HAL requests a large callback.
            std::int16_t stereo[512 * 2];
            int index = 0;
            while (frames > 0) {
                const int count = std::min(frames, 512);
                self.render(stereo, count);
                for (int i = 0; i < count * self.channels; ++i, ++index) {
                    const int v = self.channels == 1 ? (stereo[2 * i] + stereo[2 * i + 1]) / 2 : stereo[i];
                    if (self.floating)
                        static_cast<float *>(data)[index] = v / 32768.f;
                    else
                        static_cast<std::int16_t *>(data)[index] = std::int16_t(v);
                }
                frames -= count;
            }
        }
        return AAUDIO_CALLBACK_RESULT_CONTINUE;
    }
    static void error(AAudioStream *, void *user, aaudio_result_t) {
        // Only the game thread may stop and close the stream.
        static_cast<Device *>(user)->disconnected.store(true);
    }
    aaudio_result_t open() {
        AAudioStreamBuilder *builder = nullptr;
        auto result = AAudio_createStreamBuilder(&builder);
        if (result != AAUDIO_OK)
            return result;
        // Keep API 26 loadable. The game usage setter was introduced in API 28.
        using SetUsage = void (*)(AAudioStreamBuilder *, aaudio_usage_t);
        static auto setUsage = reinterpret_cast<SetUsage>(dlsym(RTLD_DEFAULT, "AAudioStreamBuilder_setUsage"));
        if (setUsage)
            setUsage(builder, AAUDIO_USAGE_GAME);
        AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
        // Leave sample rate, buffer capacity and callback size to the current route.
        if (profile == 0)
            AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
        if (profile != 2) {
            AAudioStreamBuilder_setChannelCount(builder, 2);
            AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_I16);
        }
        AAudioStreamBuilder_setDataCallback(builder, samples, this);
        AAudioStreamBuilder_setErrorCallback(builder, error, this);
        result = AAudioStreamBuilder_openStream(builder, &stream);
        AAudioStreamBuilder_delete(builder);
        if (result != AAUDIO_OK) {
            stream = nullptr;
            return result;
        }
        rate = AAudioStream_getSampleRate(stream);
        channels = AAudioStream_getChannelCount(stream);
        const auto format = AAudioStream_getFormat(stream);
        floating = format == AAUDIO_FORMAT_PCM_FLOAT;
        if (rate < 8000 || (channels != 1 && channels != 2) || (!floating && format != AAUDIO_FORMAT_PCM_I16))
            return AAUDIO_ERROR_INVALID_FORMAT;
        burst = AAudioStream_getFramesPerBurst(stream);
        xruns = 0;
        if (burst > 0 && burst <= AAudioStream_getBufferCapacityInFrames(stream) / 2)
            AAudioStream_setBufferSizeInFrames(stream, burst * 2);
        played.store(false, std::memory_order_relaxed);
        result = AAudioStream_requestStart(stream);
        if (result == AAUDIO_OK)
            __android_log_print(ANDROID_LOG_INFO, "PactAudio",
                                "profile=%d rate=%d channels=%d format=%d perf=%d burst=%d buffer=%d",
                                profile, rate, channels, format, AAudioStream_getPerformanceMode(stream),
                                burst, AAudioStream_getBufferSizeInFrames(stream));
        return result;
    }
    void start() {
        const auto now = nowMs();
        if (disconnected.exchange(false))
            close();
        if (stream && now >= nextCheck) {
            nextCheck = now + 2000;
            if (!played.exchange(false, std::memory_order_relaxed)) {
                // The system may stop delivering data without an error callback.
                close();
            } else {
                const int count = AAudioStream_getXRunCount(stream);
                if (count > xruns && burst > 0) {
                    const int size = AAudioStream_getBufferSizeInFrames(stream);
                    if (size > 0 && size <= AAudioStream_getBufferCapacityInFrames(stream) - burst)
                        AAudioStream_setBufferSizeInFrames(stream, size + burst);
                }
                xruns = count;
            }
        }
        if (stream)
            return;
        if (now < retry) {
            clearEvents();
            return;
        }
        const auto result = open();
        if (result == AAUDIO_OK) {
            nextCheck = now + 2000;
            retry = 0;
            return;
        }
        __android_log_print(ANDROID_LOG_WARN, "PactAudio", "profile=%d failed with %d", profile, result);
        close();
        clearEvents();
        // Retry on later frames. First relax latency, then accept the device's
        // native layout. Back off after a complete cycle if no route is ready.
        constexpr int waitMs[]{120, 350, 3000};
        retry = nowMs() + waitMs[profile];
        profile = (profile + 1) % 3;
    }
    void close() {
        if (!stream)
            return;
        AAudioStream_requestStop(stream);
        AAudioStream_close(stream);
        stream = nullptr;
        disconnected.store(false);
        resetPlayback();
    }
    ~Device() { close(); }
#elif defined(__APPLE__)
    // The Swift host activates its playback session before the first game frame.
    // RemoteIO requests interleaved stereo PCM directly, without an extra render queue.
    AudioUnit unit = nullptr;
    std::int64_t retry = 0;
    static OSStatus samples(void *user, AudioUnitRenderActionFlags *, const AudioTimeStamp *, UInt32,
                            UInt32 frames, AudioBufferList *out) {
        if (!frames)
            return noErr;
        if (!out || out->mNumberBuffers != 1 || !out->mBuffers[0].mData ||
            out->mBuffers[0].mDataByteSize < frames * 2 * sizeof(std::int16_t))
            return kAudioUnitErr_FormatNotSupported;
        static_cast<Device *>(user)->render(static_cast<std::int16_t *>(out->mBuffers[0].mData),
                                            int(frames));
        return noErr;
    }
    void close() {
        if (!unit)
            return;
        AudioOutputUnitStop(unit);
        AudioUnitUninitialize(unit);
        AudioComponentInstanceDispose(unit);
        unit = nullptr;
        resetPlayback();
    }
    void start() {
        if (unit)
            return;
        if (nowMs() < retry) {
            clearEvents();
            return;
        }
        retry = nowMs() + 1000;
        AudioComponentDescription desc{kAudioUnitType_Output, kAudioUnitSubType_RemoteIO,
                                       kAudioUnitManufacturer_Apple, 0, 0};
        const AudioComponent component = AudioComponentFindNext(nullptr, &desc);
        if (!component || AudioComponentInstanceNew(component, &unit) != noErr) {
            clearEvents();
            return;
        }
        AudioStreamBasicDescription hardware{};
        UInt32 size = sizeof(hardware);
        if (AudioUnitGetProperty(unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 0,
                                 &hardware, &size) == noErr &&
            hardware.mSampleRate >= 16000 && hardware.mSampleRate <= 96000)
            rate = int(hardware.mSampleRate + .5);
        AudioStreamBasicDescription format{};
        format.mSampleRate = rate;
        format.mFormatID = kAudioFormatLinearPCM;
        format.mFormatFlags =
            kAudioFormatFlagsNativeEndian | kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked;
        format.mFramesPerPacket = 1;
        format.mChannelsPerFrame = 2;
        format.mBytesPerFrame = format.mBytesPerPacket = 4;
        format.mBitsPerChannel = 16;
        AURenderCallbackStruct callback{samples, this};
        if (AudioUnitSetProperty(unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &format,
                                 sizeof(format)) != noErr ||
            AudioUnitSetProperty(unit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0,
                                 &callback, sizeof(callback)) != noErr ||
            AudioUnitInitialize(unit) != noErr || AudioOutputUnitStart(unit) != noErr)
            close();
        else
            retry = 0;
    }
    ~Device() { close(); }
#elif defined(_WIN32)
    HANDLE wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    std::atomic<bool> stopping{false};
    std::thread worker;
    void waitForRetry(DWORD delay) {
        // Closing a wave device can signal the same event as a completed buffer.
        // Clear it before checking stopping so a shutdown cannot miss its wake.
        ResetEvent(wake);
        if (!stopping)
            WaitForSingleObject(wake, delay);
    }
    void play() {
        constexpr int frames = 480, blocks = 4;
        WAVEFORMATEX format{};
        format.wFormatTag = WAVE_FORMAT_PCM;
        format.nChannels = 2;
        format.nSamplesPerSec = 48000;
        format.wBitsPerSample = 16;
        format.nBlockAlign = 4;
        format.nAvgBytesPerSec = 192000;
        bool retrying = false;
        while (!stopping) {
            HWAVEOUT wave = nullptr;
            if (waveOutOpen(&wave, WAVE_MAPPER, &format, reinterpret_cast<DWORD_PTR>(wake), 0,
                            CALLBACK_EVENT) != MMSYSERR_NOERROR) {
                retrying = true;
                waitForRetry(3000);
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
            // The game keeps publishing while no device is available. Discard
            // that backlog only when a replacement is ready for its first frame.
            if (ready && retrying)
                resetPlayback();
            int next = 0;
            auto lastSubmission = nowMs();
            while (ready && !stopping) {
                // Some disconnected outputs never release WHDR_INQUEUE or
                // report a write error. Reopen if the 40 ms queue stalls.
                if (nowMs() - lastSubmission >= 2000)
                    break;
                for (int i = 0; i < blocks; i++) {
                    auto &h = headers[next];
                    if (h.dwFlags & WHDR_INQUEUE)
                        break;
                    render(buffers[next].data(), frames);
                    if (waveOutWrite(wave, &h, sizeof h) != MMSYSERR_NOERROR) {
                        ready = false;
                        break;
                    }
                    lastSubmission = nowMs();
                    next = (next + 1) % blocks;
                }
                if (ready)
                    WaitForSingleObject(wake, 50);
            }
            waveOutReset(wave);
            for (int i = 0; i < prepared; ++i)
                waveOutUnprepareHeader(wave, &headers[i], sizeof(WAVEHDR));
            waveOutClose(wave);
            retrying = true;
            waitForRetry(1000);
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
#if defined(__wasi__)
void Audio::renderWeb(short *output, int frames, int rate) {
    if (!device || rate < 8000 || rate > 192000) {
        std::fill_n(output, frames * 2, 0);
        return;
    }
    device->rate = rate;
    device->render(output, frames);
}
#endif
void Audio::setVolumes(float master, float music, float effects) {
    auto level = [](float value) { return std::isfinite(value) ? std::clamp(value, 0.f, 1.f) : 0.f; };
    masterLevel = level(master);
    musicLevel = level(music);
    effectLevel = level(effects);
}

MixState Audio::scene(const Simulation *w, bool hangar, int previousCue, int previousPhase) {
    MixState t;
    t.effects = w ? w->soundEvents : 0;
    t.cue = hangar ? 1 : 0;
    if (!w || hangar)
        return t;
    if (w->phase == Phase::Won)
        t.cue = 15;
    else if (w->phase == Phase::Dead)
        t.cue = 16;
    else if (w->phase != Phase::Combat && w->phase != Phase::Parley)
        t.cue = 2;
    else {
        t.ceasefire = w->ceasefire;
        t.broken = w->broken;
        t.parley = w->phase == Phase::Parley;
        const auto boss = std::find_if(w->enemies.begin(), w->enemies.end(),
                                       [](const Enemy &e) { return e.type == Type::Boss && e.hp > 0; });
        const bool alive = boss != w->enemies.end();
        t.cue = 3 + std::clamp(w->stage, 0, 5) * 2 + int(alive);
        if (alive)
            t.bossPhase = std::clamp(boss->phase, 0, 2);
        else if (w->wave == 2 && previousCue == t.cue + 1) {
            // Keep the boss theme during the short post-battle clear interval.
            t.cue = previousCue;
            t.bossPhase = std::clamp(previousPhase, 0, 2);
            t.ceasefire |= w->enemies.empty() && w->lasers.empty();
        }
        const auto hostile = std::count_if(w->bullets.begin(), w->bullets.end(),
                                           [](const Bullet &b) { return b.hostile; });
        t.intensity = std::min(100, 28 + int(hostile * 100 / 180) + (alive ? 20 + t.bossPhase * 11 : 0));
        // One warning for the nearest pending volley. Early clearance cancels it.
        float warning = alive && boss->tell == Tell::Laser ? boss->tellTime + laserArmDelay : 0.f;
        for (const auto &laser : w->lasers)
            if (!laser.active && laser.time > 0 && (warning <= 0 || laser.time < warning))
                warning = laser.time;
        if (!t.parley && !t.ceasefire && warning > 0)
            t.warningSeconds = int(std::clamp(warning * 1000, 1.f, 65535.f)) * .001f;
    }
    return t;
}

MixState Audio::preview(const Listening &state) {
    MixState t;
    if (state.cue < 0 || state.cue >= 17)
        return t;
    t.cue = state.cue;
    t.preview = true;
    t.music = state.music ? 1.f : 0.f;
    t.parley = state.parley;
    const bool boss = t.cue >= 4 && t.cue <= 14 && !(t.cue % 2);
    t.bossPhase = boss ? std::clamp(state.phase, 0, 2) : 0;
    t.intensity = boss ? 48 + 11 * t.bossPhase : t.cue >= 3 && t.cue <= 14 ? 36 : 20;
    t.effects = state.effect;
    if (std::isfinite(state.warningSeconds) && state.warningSeconds > 0)
        t.warningSeconds = std::clamp(state.warningSeconds, .001f, 65.535f);
    return t;
}

void Audio::update(Simulation *w, bool silent, bool hangar, bool paused) {
    MixState state;
    if (!silent && !paused) {
        const auto prev = device ? device->transport.load() : Device::Transport{};
        state = scene(w, hangar, prev.preview ? -1 : prev.cue, prev.phase);
    }
    if (w)
        w->soundEvents = 0;
    publish(state);
}

void Audio::listen(const Listening &state, bool silent) {
    publish(silent ? MixState{} : preview(state));
}

void Audio::publish(const MixState &state) {
    if (state.cue < 0) {
        if (device) {
            device->transport.store(Device::Transport{});
            device->clearEvents();
#if defined(__APPLE__) || defined(__ANDROID__)
            device->close();
            device->retry = 0;
#if defined(__ANDROID__)
            device->profile = 0;
#endif
#endif
        }
        return;
    }
    if (!device)
        device = std::make_unique<Device>();
    if (state.preview && !device->room)
        device->room = std::make_unique<Mixer>();
    Device::Transport t;
    t.cue = std::int8_t(state.cue);
    t.intensity = std::uint8_t(state.intensity);
    t.phase = std::uint8_t(state.bossPhase);
    t.ceasefire = state.ceasefire;
    t.broken = state.broken;
    t.parley = state.parley;
    t.preview = state.preview;
    t.warningMs = std::uint16_t(std::lround(state.warningSeconds * 1000));
    device->master.store(masterLevel, std::memory_order_relaxed);
    device->music.store(musicLevel * state.music, std::memory_order_relaxed);
    device->sfx.store(effectLevel, std::memory_order_relaxed);
    // Separate queues prevent a callback at a route change from playing a
    // preview effect in the live game, or vice versa.
    (t.preview ? device->events : device->roomEvents).store(0);
    device->transport.store(t);
    (t.preview ? device->roomEvents : device->events).fetch_or(state.effects);
    device->heartbeat = nowMs();
    device->start();
}
} // namespace pact
