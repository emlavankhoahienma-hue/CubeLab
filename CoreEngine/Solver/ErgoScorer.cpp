#include "Solver/ErgoScorer.hpp"

namespace cubelab {

namespace {

uint32_t base_face_cost_x100(Move m) noexcept {
    uint8_t b = move_base(m);
    uint8_t amt = move_amount(m); // 0=CW, 1=180, 2=CCW
    uint32_t dbl_mult = (amt == 1) ? 135u : 100u;

    // Face comfort weights (x100): R/U best, L/F/D good, M/r good, B heavily penalized
    uint32_t face_w = 100u;
    switch (b) {
        case 0: // U
        case 1: // R
            face_w = 100u;
            break;
        case 3: // D
        case 4: // L
            face_w = 122u;
            break;
        case 2: // F
            face_w = 128u;
            break;
        case 5: // B
            face_w = 215u;
            break;
        case 6: // M
        case 9: // r
        case 11: // u
            face_w = 118u;
            break;
        case 7: // E
        case 8: // S
            face_w = 165u;
            break;
        case 15: case 16: case 17: // whole-cube rotations
            face_w = 95u;
            break;
        default:
            face_w = 135u;
            break;
    }
    return (face_w * dbl_mult) / 100u;
}

} // namespace

uint32_t ErgoScorer::move_cost_x100(Move prev, Move curr) noexcept {
    uint32_t c = base_face_cost_x100(curr);
    uint8_t pb = move_base(prev);
    uint8_t cb = move_base(curr);

    // Reward natural right/left hand alternating triggers (R<->U, L<->U, R<->F, M<->U)
    bool flow =
        ((pb == 1 || pb == 9) && cb == 0) || (pb == 0 && (cb == 1 || cb == 9)) ||
        ((pb == 4 || pb == 10) && cb == 0) || (pb == 0 && (cb == 4 || cb == 10)) ||
        (pb == 1 && cb == 2) || (pb == 2 && cb == 1) ||
        (pb == 6 && cb == 0) || (pb == 0 && cb == 6);
    if (flow && c > 20u) {
        c -= 18u;
    }

    // Penalize awkward regrip transitions (e.g. F<->B, R<->B, L<->B, D<->B)
    if ((pb == 5 && cb != 5) || (cb == 5 && pb != 5)) {
        c += 55u;
    }
    if ((pb == 2 && cb == 3) || (pb == 3 && cb == 2)) {
        c += 25u;
    }
    return c;
}

ErgoScore ErgoScorer::score(const std::vector<Move>& moves) noexcept {
    ErgoScore s;
    for (size_t i = 0; i < moves.size(); ++i) {
        Move m = moves[i];
        uint8_t b = move_base(m);
        bool is_rot = (b >= 15);
        if (!is_rot) {
            ++s.htm;
            s.qtm += (move_amount(m) == 1) ? 2u : 1u;
        }
        if (i == 0) {
            s.cost_x100 += base_face_cost_x100(m);
        } else {
            s.cost_x100 += move_cost_x100(moves[i - 1], m);
        }
    }
    return s;
}

} // namespace cubelab
