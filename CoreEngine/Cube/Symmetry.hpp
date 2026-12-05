#pragma once

#include "Cube/CubieCube.hpp"
#include "Cube/FaceletCube.hpp"
#include "Cube/Move.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace cubelab {

// All 24 rotational orientations of the cube (no reflections).
// Orientation 0 is Identity.
struct CubeSymmetry {
    // Returns the rotation sequence (0..3 moves from x, y, z) that takes a cube
    // from user orientation into canonical orientation `ori` (0..23).
    [[nodiscard]] static const std::vector<Move>& orientation_rotations(uint8_t ori) noexcept;

    // Applies orientation `ori` to a FaceletCube (rotates the whole cube in 3D space).
    [[nodiscard]] static FaceletCube rotate_facelet(const FaceletCube& fc, uint8_t ori) noexcept;

    // Applies orientation `ori` AND re-maps centers so canonical U=0..B=5 holds.
    [[nodiscard]] static CubieCube rotate_cubie_canonical(const CubieCube& cc, uint8_t ori) noexcept;

    // Maps a move executed in canonical orientation `ori` back to the user's frame.
    [[nodiscard]] static Move map_move_to_user_frame(uint8_t ori, Move canon_move) noexcept;
    [[nodiscard]] static std::vector<Move> map_sequence_to_user_frame(
        uint8_t ori,
        const std::vector<Move>& canon_moves);

    // Maps which original face color (0..5) sits on canonical D after applying orientation `ori`.
    [[nodiscard]] static uint8_t d_face_in_user_frame(uint8_t ori) noexcept;

    // Returns the 6 canonical orientations that place each of the 6 faces on D (0..5).
    [[nodiscard]] static std::array<uint8_t, 6> six_cross_orientations() noexcept;
};

} // namespace cubelab
