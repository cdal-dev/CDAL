// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace bsx::cosave {
using Bytes = std::vector<std::uint8_t>;
using Digest = std::array<std::uint8_t, 32>;
struct Target {
    std::string account;
    std::uint32_t slot = 0;
    std::filesystem::path directory; // read-only native slot, never an output path
    std::string key() const { return account + "/slot" + std::to_string(slot); }
};
bool valid_slot(std::uint32_t);
bool target_from_path(const std::filesystem::path&, Target&);
// Opens both files read-only with write/delete sharing, so observations cannot
// block native saves. Captured identities/metadata are rechecked around reads.
class Pair {
public:
    static std::shared_ptr<Pair> open(const Target&);
    ~Pair();
    Digest fingerprint(const Target&); // worker only; bounded full-content SHA-256
    bool stable(const Target&) const;
private:
    Pair() = default;
    std::array<void*, 2> files_{};
    struct Identity { std::uint32_t volume, high, low, size, time_high, time_low; };
    std::array<Identity, 2> identities_{};
};
Digest digest(const Bytes&);
// other_save: a whole, uncorrupted file that belongs to another version of this native save.
struct Loaded { std::uint32_t status; Bytes bytes; bool other_save{}; };
class Store {
public:
    explicit Store(std::filesystem::path root) : root_(std::move(root)) {}
    // write_temp flushes and closes before returning. commit retains .prev.
    std::filesystem::path write_temp(const Target&, const std::string&, const Digest&, const Bytes&);
    void commit(const std::filesystem::path& temporary);
    Loaded load(const Target&, const std::string&, const Digest&);
    void discard(const std::filesystem::path& temporary) noexcept;
    std::vector<std::string> owners(const Target&); // names with a current file; bounded
    void erase(const Target&);
private:
    std::filesystem::path directory(const Target&, bool create);
    std::filesystem::path root_;
};
}
