#pragma once

#include <array>
#include <filesystem>

namespace pact {

struct PilotProfile {
    bool japanese = false;
    int ship = 0, level = 1;
    bool automatic = true;
    int best = 0;
    bool mutedAudio = false, room = true, relativeHand = true;
    std::array<int, 3> volume{8, 7, 8};
    bool leftHanded = false, largeText = false, lowEffects = false, hints = true;
    std::array<int, 15> records{};
    std::array<int, 18> seals{};
};

// Pass the pilot directory. Missing or unreadable data never alters the caller's defaults.
// Recovered means the mirror supplied the entire profile, including settings and trial ranks.
enum class PilotRead { Missing, Loaded, Recovered, Failed };
PilotRead loadPilotProfile(const std::filesystem::path &directory, PilotProfile &target);

// The primary rename commits the save. PrimaryOnly means the mirror could not be refreshed.
enum class PilotWrite { Saved, PrimaryOnly, Failed };
PilotWrite savePilotProfile(const std::filesystem::path &directory, const PilotProfile &source);

} // namespace pact
