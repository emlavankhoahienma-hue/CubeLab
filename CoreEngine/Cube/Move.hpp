#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cubelab {

enum class Face : uint8_t {
    U = 0,
    R = 1,
    F = 2,
    D = 3,
    L = 4,
    B = 5
};

enum class Move : uint8_t {
    U = 0, U2 = 1, Up = 2,
    R = 3, R2 = 4, Rp = 5,
    F = 6, F2 = 7, Fp = 8,
    D = 9, D2 = 10, Dp = 11,
    L = 12, L2 = 13, Lp = 14,
    B = 15, B2 = 16, Bp = 17,

    M = 18, M2 = 19, Mp = 20,
    E = 21, E2 = 22, Ep = 23,
    S = 24, S2 = 25, Sp = 26,

    r = 27, r2 = 28, rp = 29,
    l = 30, l2 = 31, lp = 32,
    u = 33, u2 = 34, up = 35,
    d = 36, d2 = 37, dp = 38,
    f = 39, f2 = 40, fp = 41,
    b = 42, b2 = 43, bp = 44,

    x = 45, x2 = 46, xp = 47,
    y = 48, y2 = 49, yp = 50,
    z = 51, z2 = 52, zp = 53,

    Count = 54
};

inline constexpr uint8_t kOuterMoveCount = 18;
inline constexpr uint8_t kTotalMoveCount = 54;

[[nodiscard]] constexpr bool is_outer_move(Move m) noexcept {
    return static_cast<uint8_t>(m) < kOuterMoveCount;
}

[[nodiscard]] constexpr uint8_t move_base(Move m) noexcept {
    return static_cast<uint8_t>(m) / 3;
}

[[nodiscard]] constexpr uint8_t move_amount(Move m) noexcept {
    return static_cast<uint8_t>(m) % 3; // 0 = CW, 1 = 180, 2 = CCW
}

[[nodiscard]] constexpr Move make_move(uint8_t base, uint8_t amount) noexcept {
    return static_cast<Move>(base * 3 + (amount % 3));
}

[[nodiscard]] constexpr Move invert_move(Move m) noexcept {
    uint8_t base = move_base(m);
    uint8_t amt = move_amount(m);
    uint8_t inv_amt = (amt == 0) ? 2 : (amt == 2 ? 0 : 1);
    return make_move(base, inv_amt);
}

[[nodiscard]] constexpr uint8_t move_axis(Move m) noexcept {
    // 0: U/D/E/u/d/y, 1: R/L/M/r/l/x, 2: F/B/S/f/b/z
    uint8_t b = move_base(m);
    switch (b) {
        case 0: case 3: case 7: case 11: case 12: case 16: return 0; // U,D,E,u,d,y
        case 1: case 4: case 6: case 9:  case 10: case 15: return 1; // R,L,M,r,l,x
        default: return 2; // F,B,S,f,b,z
    }
}

[[nodiscard]] std::string_view move_to_string(Move m) noexcept;
[[nodiscard]] std::optional<Move> parse_move(std::string_view token) noexcept;
[[nodiscard]] std::vector<Move> parse_sequence(std::string_view seq);
[[nodiscard]] std::string sequence_to_string(const std::vector<Move>& moves);
[[nodiscard]] std::vector<Move> invert_sequence(const std::vector<Move>& moves);
[[nodiscard]] std::vector<Move> cancel_adjacent_moves(const std::vector<Move>& moves);

} // namespace cubelab
