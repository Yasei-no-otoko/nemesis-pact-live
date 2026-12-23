// Offline output only. Calls the same scheduler and synthesizer as the game.
#include "audio.h"
#include "mixer.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace pact;
constexpr int rate = 48000, block = 480;
using Samples = std::array<std::int16_t, block * 2>;

int frames(int cue, int bars) {
    return int(std::round(bars * 240.0 / Audio::trackBpm(cue) * rate));
}

std::ofstream open(const std::string &name) {
    std::ofstream file;
    file.exceptions(std::ios::badbit | std::ios::failbit);
    file.open(name, std::ios::binary);
    return file;
}

void album() {
    auto list = open("tracks.tsv");
    list << "Number\tTitle\tBpm\tFrames\tPhases\n";
    for (int cue = 0; cue < 17; ++cue) {
        Mixer mixer;
        auto pcm = open(std::to_string(cue + 1) + ".s16");
        const int length = frames(cue, 32), fade = frames(cue, 1);
        int pos = 0, phases = 0;
        for (int bar = 0; bar < 32; ++bar) {
            // The sound room leaves non-boss cues unchanged at every phase.
            auto state = Audio::preview({cue, bar < 8 ? 0 : bar < 20 ? 1 : 2});
            if (state.cue != cue || state.effects || state.warningSeconds)
                throw std::runtime_error("Unexpected sound-room state");
            phases |= 1 << state.bossPhase;
            state.master = .8f;
            state.music = .7f;
            state.sfx = 0;
            const int stop = frames(cue, bar + 1);
            while (pos < stop) {
                Samples stereo;
                const int n = std::min(block, stop - pos);
                mixer.render(stereo.data(), n, rate, state);
                for (int i = 0; i < n; ++i) {
                    const int left = length - 1 - pos - i;
                    if (left >= fade)
                        continue;
                    const double gain = .5 - .5 * std::cos(3.141592653589793 * left / fade);
                    for (int c : {2 * i, 2 * i + 1})
                        stereo[c] = std::int16_t(std::round(stereo[c] * gain));
                }
                pcm.write(reinterpret_cast<const char *>(stereo.data()), 4 * n);
                pos += n;
            }
        }
        pcm.close();
        if (phases != 1 && phases != 7)
            throw std::runtime_error("Incomplete phase progression");
        list << cue + 1 << '\t' << Audio::trackName(cue) << '\t' << Audio::trackBpm(cue) << '\t'
             << pos << '\t' << (phases == 7 ? 3 : 1) << '\n';
    }
    list.close();
}

// Preserve the original Overture's score transitions, event timing and named RIFF markers.
struct Cut {
    int cue, bars, phase;
};
constexpr Cut cuts[] = {{0, 2, 0},  {2, 1, 0},  {3, 2, 0},  {4, 4, 1},  {5, 2, 0},
                        {6, 4, 2},  {7, 2, 0},  {8, 4, 1},  {9, 2, 0},  {10, 4, 2},
                        {11, 2, 0}, {12, 4, 2}, {13, 2, 0}, {14, 6, 2}, {15, 4, 0}};
struct Event {
    int cue;
    double time;
    Effect sound;
    const char *label = nullptr;
};
constexpr Event events[] = {
    {4, 0, Effect::Signed},       {4, .95, Effect::Shoot},          {4, 1.10, Effect::Shoot},
    {4, 1.25, Effect::Shoot},     {4, 1.65, Effect::Parry},         {4, 1.77, Effect::Reflect, "Reflect"},
    {4, 2.58, Effect::Parry},     {4, 2.61, Effect::Perfect, "Perfect reflection"},
    {4, 3.65, {}, "Parley"},      {4, 5.45, Effect::Amend, "Amendment"},
    {4, 6.87, Effect::Kill},      {6, 1.25, Effect::Warning, "Laser warning"},
    {6, 2.07, Effect::Dash, "Dash"}, {6, 2.20, Effect::Laser, "Laser fire"},
    {6, 4.92, Effect::Nova, "Nova"}, {8, 2.61, Effect::Breach, "Breach"},
    {10, 4.75, Effect::Heal, "Heal"}, {12, 2.16, Effect::Reflect},
    {12, 2.52, Effect::Perfect, "Perfect reflection"}, {14, 3.2, {}, "Phase 2"},
    {14, 6.4, {}, "Phase 3"}, {14, 8.01, Effect::Nova, "Nova"}, {15, 0, Effect::Victory}};

std::string word(unsigned n, int bytes = 4) {
    std::string out;
    for (int i = 0; i < bytes; ++i)
        out += char((n >> (8 * i)) & 255);
    return out;
}

std::string chunk(const std::string &id, const std::string &data) {
    return id + word(unsigned(data.size())) + data + std::string(data.size() % 2, '\0');
}

// One fresh sound-room mixer per button. The first block opens the device
// envelope, so short transients have the same attack as in the live game.
void effects() {
    constexpr Effect sounds[] = {Effect::Warning, Effect::Laser, Effect::Parry, Effect::Reflect,
                                 Effect::Perfect, Effect::Signed, Effect::Amend, Effect::Breach,
                                 Effect::Dash, Effect::Nova, Effect::Shoot, Effect::Hurt, Effect::Kill,
                                 Effect::Heal, Effect::Upgrade, Effect::Victory, Effect::Death};
    const auto format = word(1, 2) + word(2, 2) + word(rate) + word(rate * 4) + word(4, 2) + word(16, 2);
    int index = 0;
    unsigned mask = 0;
    for (const auto effect : sounds) {
        Mixer mixer;
        std::string pcm;
        int peak = 0, last = 0;
        for (int i = 0; i < 210; ++i) {
            Listening room{};
            room.music = false;
            room.effect = i == 1 ? unsigned(effect) : 0;
            if (effect == Effect::Warning && i > 0 && i <= 140)
                room.warningSeconds = (141 - i) * .01f;
            auto state = Audio::preview(room);
            state.master = .8f;
            state.sfx = .8f;
            Samples stereo{};
            mixer.render(stereo.data(), block, rate, state);
            for (const auto sample : stereo) {
                peak = std::max(peak, std::abs(int(sample)));
                if (sample != 0)
                    last = i + 1;
            }
            pcm.append(reinterpret_cast<const char *>(stereo.data()), 4 * block);
        }
        if (peak < 100 || peak > 28000 || last < 2 || last > 200)
            throw std::runtime_error("Check effect onset, peak or tail " + std::to_string(index + 1));
        pcm.resize(size_t(last + 5) * block * 4);
        const auto body = "WAVE" + chunk("fmt ", format) + chunk("data", pcm);
        ++index;
        auto name = std::string("SE-") + (index < 10 ? "0" : "") + std::to_string(index) + ".wav";
        auto out = open(name);
        out << "RIFF" << word(unsigned(body.size())) << body;
        out.close();
        mask |= unsigned(effect);
        std::cout << name << " " << (last + 5) * 10 << " ms, peak " << peak << '\n';
    }
    if (mask != (1u << 17) - 1 || index != 17)
        throw std::runtime_error("Incomplete effects bank");
}

void overture() {
    int length = 0;
    unsigned count = 0;
    std::string markers, labels = "adtl";
    auto mark = [&](int frame, const char *title) {
        const auto id = word(++count);
        markers += id + word(frame) + "data" + word(0) + word(0) + word(frame);
        labels += chunk("labl", id + title + '\0');
    };
    for (auto cut : cuts) {
        mark(length, Audio::trackName(cut.cue));
        for (auto e : events)
            if (e.cue == cut.cue && e.label)
                mark(length + int(e.time * rate), e.label);
        length += frames(cut.cue, cut.bars);
    }
    auto info = [](const char *id, std::string text) { return chunk(id, text + '\0'); };
    const auto tags = "INFO" + info("INAM", "Overture") + info("IPRD", "NEMESIS PACT") +
                      info("IGNR", "Game Soundtrack") +
                      info("ICMT", "Original score and combat effects, rendered in the game mixer. Arranged preview.");
    const auto format = word(1, 2) + word(2, 2) + word(rate) + word(rate * 4) + word(4, 2) + word(16, 2);
    const auto header = "WAVE" + chunk("fmt ", format) + chunk("LIST", tags) +
                        chunk("cue ", word(count) + markers) + chunk("LIST", labels) + "data" + word(4 * length);
    auto wav = open("NEMESIS-PACT-Overture.wav");
    wav << "RIFF" << word(unsigned(header.size()) + 4 * length) << header;
    Mixer mixer;
    for (auto cut : cuts) {
        const int end = frames(cut.cue, cut.bars);
        for (int pos = 0; pos < end; pos += block) {
            Samples stereo;
            const int n = std::min(block, end - pos);
            const double s = double(pos) / rate;
            MixState state;
            state.cue = cut.cue;
            state.intensity = cut.phase == 2 ? 98 : cut.phase == 1 ? 80 : 56;
            state.bossPhase = cut.cue == 14 ? std::min(2, int(s / 3.2)) : cut.phase;
            state.master = .8f;
            state.music = .7f;
            state.sfx = .8f;
            state.parley = cut.cue == 4 && s >= 3.65 && s < 5.45;
            state.broken = cut.cue == 8 && s >= 2.61;
            if (cut.cue == 6 && s >= 1.25 && s < 2.2)
                state.warningSeconds = float(2.2 - s);
            for (auto e : events)
                if (e.cue == cut.cue && e.time * rate >= pos && e.time * rate < pos + n)
                    state.effects |= unsigned(e.sound);
            mixer.render(stereo.data(), n, rate, state);
            if (cut.cue == 15)
                for (int i = 0; i < n; ++i) {
                    const float gain = std::min(1.f, (end - pos - i) / (rate * 1.8f));
                    for (int c : {2 * i, 2 * i + 1})
                        stereo[c] = std::int16_t(stereo[c] * gain);
                }
            wav.write(reinterpret_cast<const char *>(stereo.data()), 4 * n);
        }
    }
    wav.close();
    std::cout << "Overture: " << length << " frames, " << count << " markers\n";
}

// Run for both the original stereo PCM and the decoded, gapless MP3.
void check(const char *name, int expected) {
    std::ifstream pcm(name, std::ios::binary);
    Samples stereo;
    int pos = 0, peak = 0, run = 0, gap = 0, edge = 0, different = 0;
    while (pos < expected) {
        const int n = std::min(block, expected - pos);
        if (!pcm.read(reinterpret_cast<char *>(stereo.data()), 4 * n))
            throw std::runtime_error("Missing or truncated audio");
        for (int i = 0; i < n; ++i, ++pos) {
            const int l = stereo[i * 2], r = stereo[i * 2 + 1];
            const int amplitude = std::max(std::abs(l), std::abs(r));
            peak = std::max(peak, amplitude);
            different += l != r;
            if (pos == 0 || pos == expected - 1)
                edge = std::max(edge, amplitude);
            if (pos > rate / 5 && pos < expected - rate / 5) {
                run = amplitude < 16 ? run + 1 : 0;
                gap = std::max(run, gap);
            }
        }
    }
    if (pcm.peek() != std::char_traits<char>::eof() || peak < 1024 || peak >= 32767 ||
        gap >= rate / 10 || edge > 128 || different < expected / 4) {
        std::cerr << name << " peak=" << peak << " gap=" << gap << " edge=" << edge
                  << " stereo=" << different << '\n';
        throw std::runtime_error("Invalid length, level, gap, fade or stereo image");
    }
    std::cout << gap << '\n';
}
} // namespace

int main(int argc, char **argv) try {
    if (argc == 4 && std::string(argv[1]) == "--check")
        check(argv[2], std::stoi(argv[3]));
    else if (argc == 2 && std::string(argv[1]) == "--effects")
        effects();
    else if (argc == 1 || (argc == 2 && std::string(argv[1]) == "--overture")) {
        overture();
        if (argc == 1)
            album();
    } else
        throw std::runtime_error("Usage: render [--effects | --overture | --check stereo.s16 expectedFrames]");
    return 0;
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
