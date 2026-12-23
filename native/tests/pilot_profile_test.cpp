#include "checkpoint.h"
#include "pilot_profile.h"
#include "save_file.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <locale>
#include <stdexcept>
#include <string>

namespace {
using namespace pact;
namespace fs = std::filesystem;

void check(bool ok, const char *reason) {
    if (!ok)
        throw std::runtime_error(reason);
}

struct Slot {
    fs::path directory =
        fs::temp_directory_path() /
        fs::u8path(u8"NEMESIS-\u5370-" +
                   std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::path primary = directory / "pilot-v1.txt", mirror = directory / "pilot-v1.bak";
    Slot() { check(fs::create_directory(directory), "exclusive profile test directory"); }
    ~Slot() {
        std::error_code ec;
        for (auto name : {"pilot-v1.txt", "pilot-v1.bak", "expedition-v1.sav", "expedition-v1.bak"})
            fs::remove(directory / name, ec);
        fs::remove(directory, ec);
    }
};

void put(const fs::path &file, const std::string &data) {
    std::ofstream stream(file, std::ios::binary);
    stream << data;
    stream.close();
    check(bool(stream), "write test fixture");
}
std::string get(const fs::path &file) {
    std::ifstream stream(file, std::ios::binary);
    check(bool(stream), "read test fixture");
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

bool equal(const PilotProfile &a, const PilotProfile &b) {
    return a.japanese == b.japanese && a.ship == b.ship && a.level == b.level && a.automatic == b.automatic &&
           a.best == b.best && a.mutedAudio == b.mutedAudio && a.room == b.room &&
           a.relativeHand == b.relativeHand && a.volume == b.volume && a.leftHanded == b.leftHanded &&
           a.largeText == b.largeText && a.lowEffects == b.lowEffects && a.hints == b.hints &&
           a.records == b.records && a.seals == b.seals;
}
PilotProfile sample() {
    PilotProfile p;
    p.japanese = p.mutedAudio = p.largeText = p.leftHanded = p.lowEffects = true;
    p.hints = p.automatic = p.room = p.relativeHand = false;
    p.ship = 1;
    p.level = 2;
    p.best = std::numeric_limits<int>::max();
    p.volume = {0, 10, 4};
    for (int i = 0; i < int(p.records.size()); ++i)
        p.records[i] = (i + 1) * 1009;
    for (int i = 0; i < int(p.seals.size()); ++i)
        p.seals[i] = i % 4;
    return p;
}
void legacy() {
    const Slot slot;
    auto p = sample();
    check(loadPilotProfile(slot.directory, p) == PilotRead::Missing && equal(p, sample()),
          "fresh install keeps system defaults");
    check(loadPilotProfile(slot.directory / "new", p) == PilotRead::Missing && equal(p, sample()),
          "missing pilot folder before the first write");
    check(loadPilotProfile({}, p) == PilotRead::Failed && savePilotProfile({}, p) == PilotWrite::Failed,
          "an empty directory must not use the working directory");
    auto read = [&](const std::string &data) {
        put(slot.primary, data);
        check(loadPilotProfile(slot.directory, p) == PilotRead::Loaded, "legacy profile rejected");
    };
    read("1 19 -6 2 -1 -1\r\n");
    check(p.japanese && p.ship == 2 && p.level == 0 && p.automatic && p.best == 0 && p.mutedAudio && p.room &&
              p.relativeHand && p.hints && p.volume[0] == 8 && p.seals[3] == 0,
          "six-field migration and bounds");
    read("0 0 1 1 8765 0 0");
    check(!p.japanese && p.best == 8765 && !p.mutedAudio && !p.room && p.relativeHand, "legacy room option");
    const std::string header = "1 2 0 0 43877 1 1 0\r\n";
    read(header);
    check(p.ship == 2 && !p.automatic && p.room && !p.relativeHand, "legacy hand steering");
    const auto options = header + "P2 -5 75 6 1 1 1 0";
    read(options + "\n");
    check(p.volume == std::array<int, 3>{0, 10, 6} && p.leftHanded && p.largeText && p.lowEffects &&
              !p.hints && p.records[14] == 0,
          "P2 settings-only profile");
    const auto scores = options + " 1 -1 3 4 5 6 7 8 9 10 11 12 13 14 1500\r\n";
    read(scores);
    check(p.records[0] == 1 && p.records[1] == 0 && p.records[14] == 1500, "P2 records");
    read(scores + "T1 0 1 2 3 1 -1 0 1 2 3 8 0 2 3 1 0 1 3\r\n");
    check(p.seals[3] == 3 && p.seals[5] == 0 && p.seals[10] == 0 && p.seals[17] == 3, "legacy seal bounds");
    const auto previous = p;
    for (auto broken : {header + "P2 1 2", options + " 1 2", scores + "T1 1 2 3", scores + "unknown"}) {
        put(slot.primary, broken);
        check(loadPilotProfile(slot.directory, p) == PilotRead::Failed && equal(p, previous),
              "partial legacy section changed the live pilot");
    }
}

void recovery() {
    const Slot slot;
    const auto original = sample();
    struct Grouped : std::numpunct<char> {
        std::string do_grouping() const override { return "\3"; }
    };
    const auto old = std::locale::global(std::locale(std::locale::classic(), new Grouped));
    const auto status = savePilotProfile(slot.directory, original);
    std::locale::global(old);
    check(status == PilotWrite::Saved, "profile commit");
    const auto bytes = get(slot.primary);
    check(bytes == get(slot.mirror), "mirror differs from committed pilot");
    int language, ship, level, automatic, best, silent;
    check(bool(std::ifstream(slot.primary) >> language >> ship >> level >> automatic >> best >> silent) &&
              language == 1 && ship == 1 && level == 2 && automatic == 0 && best == original.best && silent,
          "numeric prefix readable by original client");
    PilotProfile restored;
    check(loadPilotProfile(slot.directory, restored) == PilotRead::Loaded && equal(restored, original),
          "full profile round trip");
    auto damaged = [&](const std::string &data) {
        put(slot.primary, data);
        restored = {};
        check(loadPilotProfile(slot.directory, restored) == PilotRead::Recovered && equal(restored, original),
              "failed to restore complete pilot from mirror");
    };
    for (std::size_t cut = 0; cut < bytes.size(); ++cut)
        damaged(bytes.substr(0, cut)); // Includes every valid legacy boundary.
    auto flipped = bytes;
    flipped[flipped.find("T1 ") + 3] = '3';
    damaged(flipped);
    damaged(bytes + "junk");
    damaged(std::string(5000, '0'));
    auto higher = restored;
    higher.seals[0] = 3;
    check(savePilotProfile(slot.directory, higher) == PilotWrite::Saved, "repair after recovery");
    put(slot.mirror, bytes);
    check(loadPilotProfile(slot.directory, restored) == PilotRead::Loaded && equal(restored, higher),
          "a stale mirror overrode committed progress");
    auto invalid = higher;
    invalid.seals[0] = 4;
    check(savePilotProfile(slot.directory, invalid) == PilotWrite::Failed &&
              loadPilotProfile(slot.directory, restored) == PilotRead::Loaded && equal(restored, higher),
          "invalid rank replaced a good save");
    put(slot.primary, "damaged");
    put(slot.mirror, "also damaged");
    check(loadPilotProfile(slot.directory, restored) == PilotRead::Failed && equal(restored, higher),
          "a damaged pair was treated as a fresh install");
}

void commitErrors() {
    int attempts = 0;
    check(!save_file::commit([&](std::error_code &ec) {
        ++attempts;
        ec = std::make_error_code(std::errc::no_space_on_device);
    }) && attempts == 1,
          "disk-full failures should be immediate");
#if defined(_WIN32)
    for (const auto failure :
         {std::errc::permission_denied, std::errc::device_or_resource_busy, std::errc::no_lock_available}) {
        attempts = 0;
        check(save_file::commit([&](std::error_code &ec) {
                  ec = ++attempts == 1 ? std::make_error_code(failure) : std::error_code{};
              }) &&
                  attempts == 2,
              "transient Windows sharing error lost a commit");
    }
    attempts = 0;
    check(!save_file::commit([&](std::error_code &ec) {
        ++attempts;
        ec = std::make_error_code(std::errc::permission_denied);
    }) && attempts == 4,
          "permanent Windows sharing error did not stop after bounded retries");
#endif
}

void obstructions() {
    const Slot slot;
    auto p = sample();
    check(savePilotProfile(slot.directory, p) == PilotWrite::Saved, "create obstruction fixture");
    check(fs::remove(slot.primary) && fs::create_directory(slot.primary), "block primary");
    PilotProfile restored;
    check(savePilotProfile(slot.directory, {}) == PilotWrite::Failed && fs::is_directory(slot.primary) &&
              loadPilotProfile(slot.directory, restored) == PilotRead::Recovered && equal(restored, p),
          "blocked primary lost the mirror");
    check(fs::remove(slot.primary) && fs::remove(slot.mirror) && fs::create_directory(slot.mirror),
          "block mirror");
    p.seals.fill(3);
    check(savePilotProfile(slot.directory, p) == PilotWrite::PrimaryOnly && fs::is_directory(slot.mirror) &&
              loadPilotProfile(slot.directory, restored) == PilotRead::Loaded && equal(restored, p),
          "mirror failure must preserve the committed primary");
    check(loadPilotProfile(slot.primary, restored) == PilotRead::Failed && equal(restored, p) &&
              savePilotProfile(slot.primary, {}) == PilotWrite::Failed,
          "file as directory");

    auto mirror = slot.directory / "expedition-v1.bak";
    check(fs::create_directory(mirror) && saveCheckpoint(slot.directory, Simulation(Mode::Expedition)) &&
              loadCheckpoint(slot.directory),
          "checkpoint with blocked mirror");
    check(!clearCheckpoint(slot.directory) && fs::is_directory(mirror) && !loadCheckpoint(slot.directory),
          "a blocked mirror resurrected a retired expedition");
    check(loadPilotProfile(slot.directory, restored) == PilotRead::Loaded && equal(restored, p),
          "retiring the expedition removed the pilot");
}
} // namespace

int main() try {
    legacy();
    recovery();
    commitErrors();
    obstructions();
    std::cout << "Legacy pilot migration, every truncation, trial ranks and isolated recovery passed.\n";
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
