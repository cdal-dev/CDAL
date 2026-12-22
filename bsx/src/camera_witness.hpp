// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <algorithm>
#include <cstdint>
#include <iterator>
#include <vector>

// The camera hooks write a few game fields that have no offset ID. The game's own instructions
// that use those fields are the proof that they are still where the hooks expect them: no
// instruction, no write.
namespace bsx::camera_witness {
using Bytes = std::vector<std::uint8_t>;

template <std::size_t N>
bool has(const Bytes& code, const std::uint8_t (&pattern)[N]) {
    return std::search(code.begin(), code.end(), std::begin(pattern), std::end(pattern)) != code.end();
}

// PlayerCameraTPSMode::Slot2 loads the pending yaw and pitch from [rcx+0x358] and [rcx+0x35C].
constexpr std::size_t rotation_span = 0x80;
inline bool rotation(const Bytes& code) {
    constexpr std::uint8_t yaw[] = {0xC5, 0xFA, 0x10, 0x81, 0x58, 0x03, 0x00, 0x00};
    constexpr std::uint8_t pitch[] = {0xC5, 0xFA, 0x10, 0x81, 0x5C, 0x03, 0x00, 0x00};
    return has(code, yaw) && has(code, pitch);
}

// Past ControlGateBranch the game stores the move vector: mov [rdi+0x48], rcx.
constexpr std::size_t move_vector_span = 0xA0;
inline bool move_vector(const Bytes& code) {
    constexpr std::uint8_t store[] = {0x48, 0x89, 0x4F, 0x48};
    return has(code, store);
}

// ComposeCamera fills the composed camera through RBX: FOV at +0x9C, the depth-of-field switch at
// +0xA0, then focus distance, focal length, aperture and bokeh size up to +0xB0.
constexpr std::size_t compose_span = 0x400;
inline bool depth_of_field(const Bytes& code) {
    constexpr std::uint8_t fov[] = {0x89, 0x83, 0x9C, 0, 0, 0}, use[] = {0x88, 0x83, 0xA0, 0, 0, 0},
                           focus[] = {0x89, 0x83, 0xA4, 0, 0, 0}, focal[] = {0x89, 0x83, 0xA8, 0, 0, 0},
                           aperture[] = {0x89, 0x83, 0xAC, 0, 0, 0}, bokeh[] = {0x89, 0x83, 0xB0, 0, 0, 0};
    return has(code, fov) && has(code, use) && has(code, focus) && has(code, focal) && has(code, aperture) &&
           has(code, bokeh);
}
}  // namespace bsx::camera_witness
