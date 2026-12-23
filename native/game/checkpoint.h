#pragma once
#include "simulation.h"
#include <filesystem>
#include <memory>

namespace pact {
// One slot per pilot directory. Save a manual expedition only at a decision,
// after a purchase, or before the first simulation tick of an encounter.
// False means the old slot is untouched. Once committed, a second file
// mirrors the snapshot for recovery from a damaged primary.
bool saveCheckpoint(const std::filesystem::path &directory, const Simulation &run);
// A null result normally means an empty slot. Set unreadable if at least
// one copy was present or inaccessible and neither could be recovered.
std::unique_ptr<Simulation> loadCheckpoint(const std::filesystem::path &directory, bool *unreadable = nullptr);
// Call on a win, loss or confirmed abandonment, never on ordinary app exit.
bool clearCheckpoint(const std::filesystem::path &directory);
} // namespace pact
