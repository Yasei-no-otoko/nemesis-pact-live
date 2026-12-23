#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#if defined(_WIN32)
#include <thread>
#endif

namespace pact::save_file {
namespace fs = std::filesystem;

// Only regular files belong to these slots. Treat directories, links and
// inaccessible paths as obstructions, including during a failed write.
enum class State { Missing, Regular, Blocked };
inline State inspect(const fs::path &file) {
    std::error_code ec;
    const auto status = fs::symlink_status(file, ec);
    if (ec == std::errc::no_such_file_or_directory || (!ec && !fs::exists(status)))
        return State::Missing;
    return !ec && fs::is_regular_file(status) ? State::Regular : State::Blocked;
}

// Detect damage and interrupted writes. This is not an anti-cheat mechanism.
inline std::uint32_t checksum(const std::string &body) {
    std::uint32_t result = 2166136261u;
    for (unsigned char c : body)
        result = (result ^ c) * 16777619u;
    return result;
}

template <std::size_t limit> State read(const fs::path &file, std::string &bytes) {
    const auto state = inspect(file);
    if (state != State::Regular)
        return state;
    std::ifstream in(file, std::ios::binary);
    if (!in)
        return State::Blocked;
    std::array<char, limit + 1> buffer;
    in.read(buffer.data(), buffer.size());
    if (in.bad() || in.gcount() <= 0 || in.gcount() > std::streamsize(limit))
        return State::Blocked;
    bytes.assign(buffer.data(), std::size_t(in.gcount()));
    return State::Regular;
}

// A Windows file observer can hold a just-closed save without delete sharing.
// Retry the same rename or removal briefly. Never delete a target to force a
// rename through, and never delay the normal successful path.
template <class Operation> bool commit(Operation operation) {
    std::error_code ec;
    operation(ec);
#if defined(_WIN32)
    for (int ms : {1, 4, 8}) {
        if (ec != std::errc::permission_denied && ec != std::errc::device_or_resource_busy &&
            ec != std::errc::no_lock_available && ec != std::errc::resource_unavailable_try_again)
            break;
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
        operation(ec);
    }
#endif
    return !ec;
}

inline bool removeRegular(const fs::path &file) {
    return commit([&](std::error_code &ec) {
        // Re-check on every attempt. Even an empty directory must survive.
        const auto state = inspect(file);
        if (state == State::Blocked)
            ec = std::make_error_code(std::errc::invalid_argument);
        else if (state == State::Missing)
            ec.clear();
        else
            fs::remove(file, ec);
    });
}

inline bool replace(const fs::path &file, const std::string &contents) {
    if (inspect(file) == State::Blocked)
        return false;
    auto temp = file;
    temp += "." + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".tmp";
    if (inspect(temp) != State::Missing)
        return false;
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    if (!out)
        return false;
    out.write(contents.data(), static_cast<std::streamsize>(contents.size()));
    out.close();
    if (out && commit([&](std::error_code &ec) { fs::rename(temp, file, ec); }))
        return true;
    removeRegular(temp);
    return false;
}
} // namespace pact::save_file
