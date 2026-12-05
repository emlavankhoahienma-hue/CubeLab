#pragma once

#include "Cube/FaceletCube.hpp"
#include "Cube/Move.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace cubelab {

enum Corner : uint8_t {
    URF = 0, UFL = 1, ULB = 2, UBR = 3,
    DFR = 4, DLF = 5, DBL = 6, DRB = 7
};

enum Edge : uint8_t {
    UR = 0, UF = 1, UL = 2, UB = 3,
    DR = 4, DF = 5, DL = 6, DB = 7,
    FR = 8, FL = 9, BL = 10, BR = 11
};

struct alignas(8) CubieCube {
    std::array<uint8_t, 8> cp{0, 1, 2, 3, 4, 5, 6, 7};
    std::array<uint8_t, 8> co{0, 0, 0, 0, 0, 0, 0, 0};
    std::array<uint8_t, 12> ep{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
    std::array<uint8_t, 12> eo{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};

    [[nodiscard]] static CubieCube solved() noexcept { return CubieCube{}; }

    // Composition: (*this) followed by rhs
    [[nodiscard]] CubieCube multiplied(const CubieCube& rhs) const noexcept;
    void multiply(const CubieCube& rhs) noexcept;
    [[nodiscard]] CubieCube inverse() const noexcept;

    // Fast outer-move application (U..B')
    void apply_outer_move(Move m) noexcept;
    void apply_outer_sequence(const std::vector<Move>& moves) noexcept;

    // Full 54-move application via FaceletCube (supports M/E/S, wide, rotations when centers matter)
    [[nodiscard]] bool apply_any_move_preserving_centers(Move m) noexcept;

    [[nodiscard]] bool is_solved() const noexcept;
    [[nodiscard]] bool is_valid(CubeDiagnostic* out_diag = nullptr) const noexcept;

    // Conversions with FaceletCube
    [[nodiscard]] FaceletCube to_facelet() const noexcept;
    [[nodiscard]] static std::optional<CubieCube> from_facelet(
        const FaceletCube& fc,
        CubeDiagnostic* out_diag = nullptr) noexcept;

    // Kociemba coordinates
    [[nodiscard]] uint16_t twist() const noexcept;
    void set_twist(uint16_t t) noexcept;
    [[nodiscard]] uint16_t flip() const noexcept;
    void set_flip(uint16_t f) noexcept;
    [[nodiscard]] uint16_t ud_slice() const noexcept;
    void set_ud_slice(uint16_t s) noexcept;
    [[nodiscard]] uint16_t corner_perm() const noexcept;
    void set_corner_perm(uint16_t p) noexcept;
    [[nodiscard]] uint16_t ud_edge_perm() const noexcept;
    void set_ud_edge_perm(uint16_t p) noexcept;
    [[nodiscard]] uint8_t slice_perm() const noexcept;
    void set_slice_perm(uint8_t p) noexcept;

    // Geometric sub-goal predicates (canonical frame: D = Cross, U = LL)
    [[nodiscard]] bool is_cross_solved() const noexcept;
    // Bitmask of solved F2L slots: bit0=FR(DFR+FR), bit1=FL(DLF+FL), bit2=BL(DBL+BL), bit3=BR(DRB+BR)
    [[nodiscard]] uint8_t solved_f2l_slots_mask() const noexcept;
    [[nodiscard]] int solved_f2l_slots_count() const noexcept;
    [[nodiscard]] bool is_f2l_solved() const noexcept;
    [[nodiscard]] bool is_ll_edges_oriented() const noexcept;
    [[nodiscard]] bool is_ll_oriented() const noexcept;
    [[nodiscard]] bool is_ll_corners_solved_up_to_auf() const noexcept;
    [[nodiscard]] bool is_solved_up_to_auf() const noexcept;

    // Roux predicates (L = First Block, R = Second Block)
    [[nodiscard]] bool is_roux_fb_solved() const noexcept;
    [[nodiscard]] bool is_roux_sb_solved() const noexcept;
    [[nodiscard]] bool is_roux_cmll_solved_up_to_auf() const noexcept;

    // Access precomputed outer move cubes (0..17)
    [[nodiscard]] static const CubieCube& move_cube(Move m) noexcept;

    bool operator==(const CubieCube& o) const noexcept = default;
};

// Corner and Edge facelet indices used by FaceletCube <-> CubieCube
inline constexpr std::array<std::array<uint8_t, 3>, 8> kCornerFacelets = {{
    {8, 9, 20},   // URF
    {6, 18, 38},  // UFL
    {0, 36, 47},  // ULB
    {2, 45, 11},  // UBR
    {29, 26, 15}, // DFR
    {27, 44, 24}, // DLF
    {33, 53, 42}, // DBL
    {35, 17, 51}  // DRB
}};

inline constexpr std::array<std::array<uint8_t, 3>, 8> kCornerColors = {{
    {0, 1, 2}, // URF
    {0, 2, 4}, // UFL
    {0, 4, 5}, // ULB
    {0, 5, 1}, // UBR
    {3, 2, 1}, // DFR
    {3, 4, 2}, // DLF
    {3, 5, 4}, // DBL
    {3, 1, 5}  // DRB
}};

inline constexpr std::array<std::array<uint8_t, 2>, 12> kEdgeFacelets = {{
    {5, 10},  // UR
    {7, 19},  // UF
    {3, 37},  // UL
    {1, 46},  // UB
    {32, 16}, // DR
    {28, 25}, // DF
    {30, 43}, // DL
    {34, 52}, // DB
    {23, 12}, // FR
    {21, 41}, // FL
    {50, 39}, // BL
    {48, 14}  // BR
}};

inline constexpr std::array<std::array<uint8_t, 2>, 12> kEdgeColors = {{
    {0, 1}, // UR
    {0, 2}, // UF
    {0, 4}, // UL
    {0, 5}, // UB
    {3, 1}, // DR
    {3, 2}, // DF
    {3, 4}, // DL
    {3, 5}, // DB
    {2, 1}, // FR
    {2, 4}, // FL
    {5, 4}, // BL
    {5, 1}  // BR
}};

} // namespace cubelab
