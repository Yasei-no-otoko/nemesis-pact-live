#include "pilot_profile.h"
#include "save_file.h"

#include <algorithm>
#include <locale>
#include <sstream>
#include <string>

namespace pact {
namespace {
namespace fs = std::filesystem;
constexpr char primary[] = "pilot-v1.txt", backup[] = "pilot-v1.bak";
constexpr std::size_t maxBytes = 4096;

std::string encode(const PilotProfile &p) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    // The explicit sign on the first integer marks a checksummed profile from
    // byte one. Older readers still see the same eight integers, P2 and T1.
    // A truncated new file can never be mistaken for a complete legacy prefix.
    out << '+' << int(p.japanese) << ' ' << p.ship << ' ' << p.level << ' ' << p.automatic << ' ' << p.best
        << ' ' << p.mutedAudio << ' ' << p.room << ' ' << p.relativeHand << '\n';
    out << "P2 " << p.volume[0] << ' ' << p.volume[1] << ' ' << p.volume[2] << ' ' << p.leftHanded << ' '
        << p.largeText << ' ' << p.lowEffects << ' ' << p.hints;
    for (int record : p.records)
        out << ' ' << record;
    out << "\nT1";
    for (int seal : p.seals)
        out << ' ' << seal;
    out << '\n';
    const auto body = out.str();
    return body + "NEMESIS-PILOT-3 " + std::to_string(save_file::checksum(body)) + '\n';
}

bool finished(std::istream &in) {
    in >> std::ws;
    return in.eof();
}

// A legacy section is optional but must be complete if present. Never leak
// partially decoded options or ranks into the fallback copy or live session.
bool readSections(std::istream &in, PilotProfile &p) {
    int language, autoAim, muted;
    if (!(in >> language >> p.ship >> p.level >> autoAim >> p.best >> muted))
        return false;
    p.japanese = language == 1;
    p.ship = std::clamp(p.ship, 0, 2);
    p.level = std::clamp(p.level, 0, 2);
    p.automatic = autoAim != 0;
    p.best = std::max(0, p.best);
    p.mutedAudio = muted != 0;
    if (finished(in))
        return true;
    int room, steering;
    if (!(in >> room))
        return false;
    p.room = room != 0;
    if (finished(in))
        return true;
    if (!(in >> steering))
        return false;
    p.relativeHand = steering != 0;
    if (finished(in))
        return true;

    std::string tag;
    int left, large, low, hints;
    if (!(in >> tag) || tag != "P2" ||
        !(in >> p.volume[0] >> p.volume[1] >> p.volume[2] >> left >> large >> low >> hints))
        return false;
    for (int &volume : p.volume)
        volume = std::clamp(volume, 0, 10);
    p.leftHanded = left == 1;
    p.largeText = large == 1;
    p.lowEffects = low == 1;
    p.hints = hints == 1;
    if (finished(in))
        return true; // Early P2 profiles had settings only.
    for (int &record : p.records) {
        if (!(in >> record))
            return false;
        record = std::max(0, record);
    }
    if (finished(in))
        return true;
    if (!(in >> tag) || tag != "T1")
        return false;
    for (int &seal : p.seals) {
        if (!(in >> seal))
            return false;
        if (seal < 0 || seal > 3)
            seal = 0;
    }
    return true;
}

bool decode(const std::string &bytes, PilotProfile &target) {
    if (bytes.empty() || bytes.size() > maxBytes)
        return false;
    PilotProfile candidate;
    std::istringstream in(bytes);
    in.imbue(std::locale::classic());
    if (!readSections(in, candidate))
        return false;
    // Canonical re-encoding also rejects out-of-range values and extra data in
    // version 3. Preserve the original clamping rules for older installations.
    if (bytes.front() == '+' ? encode(candidate) != bytes : !finished(in))
        return false;
    target = candidate;
    return true;
}
} // namespace

PilotRead loadPilotProfile(const fs::path &directory, PilotProfile &target) {
    if (directory.empty())
        return PilotRead::Failed;
    std::error_code ec;
    const auto folder = fs::status(directory, ec);
    if (ec == std::errc::no_such_file_or_directory || (!ec && !fs::exists(folder)))
        return PilotRead::Missing;
    if (ec || !fs::is_directory(folder))
        return PilotRead::Failed;
    bool found = false;
    auto result = PilotRead::Loaded;
    for (auto file : {primary, backup}) {
        std::string bytes;
        const auto state = save_file::read<maxBytes>(directory / file, bytes);
        if (state == save_file::State::Regular && decode(bytes, target))
            return result;
        found |= state != save_file::State::Missing;
        result = PilotRead::Recovered;
    }
    return found ? PilotRead::Failed : PilotRead::Missing;
}

PilotWrite savePilotProfile(const fs::path &directory, const PilotProfile &source) {
    if (directory.empty())
        return PilotWrite::Failed;
    auto bytes = encode(source);
    PilotProfile verified;
    if (!decode(bytes, verified))
        return PilotWrite::Failed;
    std::error_code ec;
    fs::create_directories(directory, ec);
    if (ec || !save_file::replace(directory / primary, bytes))
        return PilotWrite::Failed;
    return save_file::replace(directory / backup, bytes) ? PilotWrite::Saved : PilotWrite::PrimaryOnly;
}
} // namespace pact
