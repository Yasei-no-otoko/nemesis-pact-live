#include "../audio/mixer.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <set>
#include <stdexcept>

int main() {
    constexpr int rate = 24000, frames = 480;
    std::set<std::uint64_t> hashes;
    for (int cue = 0; cue < 17; ++cue) {
        pact::Mixer first, second;
        std::uint64_t hash = 1469598103934665603ull;
        std::array<std::int16_t, frames * 2> a{}, b{};
        double energy = 0;
        for (int block = 0; block < 100; ++block) {
            first.render(a.data(), frames, rate, cue, 0, false, 80, false);
            second.render(b.data(), frames, rate, cue, 0, false, 80, false);
            if (a != b)
                throw std::runtime_error("nondeterministic audio");
            for (auto sample : a) {
                hash = (hash ^ std::uint16_t(sample)) * 1099511628211ull;
                energy += double(sample) * sample;
            }
        }
        if (std::sqrt(energy / (frames * 200)) < 30)
            throw std::runtime_error("inaudible cue");
        hashes.insert(hash);
    }
    if (hashes.size() != 17)
        throw std::runtime_error("aliased track");
    pact::Mixer silent, control;
    std::array<std::int16_t, frames * 2> a{}, b{};
    silent.render(a.data(), frames, rate, 0, unsigned(pact::Effect::Nova), false, 20, false);
    control.render(b.data(), frames, rate, 0, 0, false, 20, false);
    if (a == b)
        throw std::runtime_error("missing nova sound");
    silent.render(a.data(), frames, rate, -1, unsigned(pact::Effect::Shoot), false, 20, false);
    if (std::any_of(a.begin(), a.end(), [](auto x) { return x != 0; }))
        throw std::runtime_error("pause leaked sound");
    std::cout << "17 distinct deterministic soundtrack cues, combat effects and mute passed.\n";
}
