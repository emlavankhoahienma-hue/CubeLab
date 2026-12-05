#pragma once

#include "Cube/FaceletCube.hpp"
#include "Cube/Move.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace cubelab {

struct Cube2x2 {
    // 8 corners: URF(0), UFL(1), ULB(2), UBR(3), DFR(4), DLF(5), DBL(6), DRB(7)
    std::array<uint8_t, 8> cp{0, 1, 2, 3, 4, 5, 6, 7};
    std::array<uint8_t, 8> co{0, 0, 0, 0, 0, 0, 0, 0};

    [[nodiscard]] static Cube2x2 solved() noexcept { return Cube2x2{}; }

    void apply_move(Move m) noexcept;
    void apply_sequence(const std::vector<Move>& moves) noexcept;

    [[nodiscard]] bool is_solved_exact() const noexcept;
    // Checks solved under any of the 24 whole-cube rotations
    [[nodiscard]] bool is_solved() const noexcept;
    [[nodiscard]] bool is_valid(CubeDiagnostic* out_diag = nullptr) const noexcept;

    // 24 facelets: U(0..3), R(4..7), F(8..11), D(12..15), L(16..19), B(20..23)
    [[nodiscard]] std::array<uint8_t, 24> to_facelets() const noexcept;
    [[nodiscard]] static std::optional<Cube2x2> from_facelets(
        const std::array<uint8_t, 24>& stickers,
        CubeDiagnostic* out_diag = nullptr) noexcept;

    // Anchors DBL (index 6) to solved position/orientation via whole-cube rotations
    // and returns the rotation prefix + normalized <R,U,F>-solvable Cube2x2.
    [[nodiscard]] std::pair<std::vector<Move>, Cube2x2> normalized_dbl() const noexcept;

    // Compact coordinate in <R, U, F> space (DBL fixed at 6 with co=0):
    // 0 .. 3,674,159 (7! * 3^6 - 1)
    [[nodiscard]] uint32_t ruf_coord() const noexcept;
    [[nodiscard]] static Cube2x2 from_ruf_coord(uint32_t coord) noexcept;

    // Sub-goal predicates (canonical D = first face, U = LL)
    [[nodiscard]] bool is_first_face_oriented_on_d() const noexcept;
    [[nodiscard]] bool is_first_layer_solved_on_d() const noexcept;
    [[nodiscard]] bool is_oll_solved() const noexcept;

    bool operator==(const Cube2x2& o) const noexcept = default;
};

} // namespace cubelab
