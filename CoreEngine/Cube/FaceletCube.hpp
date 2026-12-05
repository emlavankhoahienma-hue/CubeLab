#pragma once

#include "Cube/Move.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace cubelab {

struct CubeDiagnostic {
    enum class Code : uint8_t {
        Valid = 0,
        InvalidStickerCount,
        DuplicateCenterColor,
        DuplicateCornerPiece,
        DuplicateEdgePiece,
        InvalidCornerPiece,
        InvalidEdgePiece,
        CornerTwistParity,
        EdgeFlipParity,
        PermutationParity,
        Unknown
    };

    Code code = Code::Valid;
    int8_t piece_index = -1;     // Corner (0..7) or Edge (0..11) index
    int8_t face_hint = -1;       // Face index (0..5) if localized
    std::array<uint8_t, 6> color_counts{};
    std::string message_vi;      // User-facing Vietnamese diagnostic
};

struct FaceletCube {
    // 54 stickers: U(0..8), R(9..17), F(18..26), D(27..35), L(36..44), B(45..53)
    // Values are color IDs 0..5.
    std::array<uint8_t, 54> stickers{};

    FaceletCube() noexcept;
    explicit FaceletCube(const std::array<uint8_t, 54>& s) noexcept : stickers(s) {}

    [[nodiscard]] static FaceletCube solved() noexcept;

    void apply_move(Move m) noexcept;
    void apply_sequence(const std::vector<Move>& moves) noexcept;

    // Rotate only the 9 facelets on face f by turns_cw * 90 deg (for scan orientation recovery)
    void rotate_face_only(Face f, int turns_cw) noexcept;

    [[nodiscard]] bool is_solved() const noexcept;
    [[nodiscard]] bool is_solved_canonical() const noexcept;

    // Maps stickers using the 6 center colors as canonical U(0),R(1),F(2),D(3),L(4),B(5)
    [[nodiscard]] std::optional<std::array<uint8_t, 6>> center_to_face_map() const noexcept;
    [[nodiscard]] FaceletCube canonicalized_by_centers() const noexcept;

    // String format: 54 chars of URFDLB
    [[nodiscard]] std::string to_facelet_string() const;
    [[nodiscard]] static std::optional<FaceletCube> from_facelet_string(std::string_view str) noexcept;

    bool operator==(const FaceletCube& o) const noexcept = default;
};

} // namespace cubelab
