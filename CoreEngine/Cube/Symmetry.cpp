#include "Cube/Symmetry.hpp"

#include <array>
#include <mutex>
#include <queue>

namespace cubelab {

namespace {

struct SymTable {
    std::array<std::vector<Move>, 24> rot_seqs{};
    std::array<std::array<uint8_t, 54>, 24> facelet_perm{};
    std::array<std::array<Move, 54>, 24> move_to_user{};
    std::array<uint8_t, 24> d_face{};
    std::array<uint8_t, 6> six_d_oris{};
};

const SymTable& get_sym_table() noexcept {
    static SymTable tbl;
    static std::once_flag flag;
    std::call_once(flag, []() {
        // Generate all 24 cube orientations via BFS over {x, y, z}
        std::vector<FaceletCube> states;
        std::vector<std::vector<Move>> seqs;

        FaceletCube id = FaceletCube::solved();
        states.push_back(id);
        seqs.push_back({});

        static constexpr std::array<Move, 9> kRotMoves = {
            Move::x, Move::x2, Move::xp,
            Move::y, Move::y2, Move::yp,
            Move::z, Move::z2, Move::zp
        };

        size_t head = 0;
        while (head < states.size() && states.size() < 24) {
            for (Move rm : kRotMoves) {
                FaceletCube next = states[head];
                next.apply_move(rm);
                bool seen = false;
                for (const auto& s : states) {
                    if (s == next) {
                        seen = true;
                        break;
                    }
                }
                if (!seen) {
                    auto next_seq = seqs[head];
                    next_seq.push_back(rm);
                    states.push_back(next);
                    seqs.push_back(std::move(next_seq));
                    if (states.size() == 24) break;
                }
            }
            ++head;
        }

        // Precompute facelet permutation, D-face, and move mapping for each of the 24 orientations
        // Precompute reference FaceletCubes for all 54 single moves on solved cube
        std::array<FaceletCube, 54> single_move_states;
        for (uint8_t m = 0; m < 54; ++m) {
            FaceletCube fc = FaceletCube::solved();
            fc.apply_move(static_cast<Move>(m));
            single_move_states[m] = fc;
        }

        // Encode sticker positions uniquely by labeling 0..53
        std::array<uint8_t, 54> id_labels{};
        for (uint8_t i = 0; i < 54; ++i) id_labels[i] = i;

        for (uint8_t ori = 0; ori < 24; ++ori) {
            tbl.rot_seqs[ori] = seqs[ori];
            tbl.d_face[ori] = states[ori].stickers[31]; // D center (index 31)

            FaceletCube probe;
            for (uint8_t i = 0; i < 54; ++i) {
                probe.stickers[i] = i;
            }
            probe.apply_sequence(seqs[ori]);
            for (uint8_t dst = 0; dst < 54; ++dst) {
                tbl.facelet_perm[ori][dst] = probe.stickers[dst];
            }

            // Build inverse rotation sequence
            auto inv_seq = invert_sequence(seqs[ori]);
            for (uint8_t m = 0; m < 54; ++m) {
                FaceletCube fc = FaceletCube::solved();
                fc.apply_sequence(seqs[ori]);
                fc.apply_move(static_cast<Move>(m));
                fc.apply_sequence(inv_seq);

                Move matched = static_cast<Move>(m);
                for (uint8_t cand = 0; cand < 54; ++cand) {
                    if (fc == single_move_states[cand]) {
                        matched = static_cast<Move>(cand);
                        break;
                    }
                }
                tbl.move_to_user[ori][m] = matched;
            }
        }

        // Pick 6 canonical orientations placing faces 0..5 on D (preferring minimal rotation)
        std::array<bool, 6> found{};
        for (uint8_t ori = 0; ori < 24; ++ori) {
            uint8_t df = tbl.d_face[ori];
            if (!found[df]) {
                found[df] = true;
                tbl.six_d_oris[df] = ori;
            }
        }
    });
    return tbl;
}

} // namespace

const std::vector<Move>& CubeSymmetry::orientation_rotations(uint8_t ori) noexcept {
    const auto& tbl = get_sym_table();
    return tbl.rot_seqs[ori < 24 ? ori : 0];
}

FaceletCube CubeSymmetry::rotate_facelet(const FaceletCube& fc, uint8_t ori) noexcept {
    if (ori == 0 || ori >= 24) return fc;
    const auto& perm = get_sym_table().facelet_perm[ori];
    FaceletCube out;
    for (size_t i = 0; i < 54; ++i) {
        out.stickers[i] = fc.stickers[perm[i]];
    }
    return out;
}

CubieCube CubeSymmetry::rotate_cubie_canonical(const CubieCube& cc, uint8_t ori) noexcept {
    if (ori == 0 || ori >= 24) return cc;
    FaceletCube fc = cc.to_facelet();
    FaceletCube rotated = rotate_facelet(fc, ori);
    return CubieCube::from_facelet(rotated).value_or(cc);
}

Move CubeSymmetry::map_move_to_user_frame(uint8_t ori, Move canon_move) noexcept {
    if (ori == 0 || ori >= 24) return canon_move;
    uint8_t m = static_cast<uint8_t>(canon_move);
    if (m >= 54) return canon_move;
    return get_sym_table().move_to_user[ori][m];
}

std::vector<Move> CubeSymmetry::map_sequence_to_user_frame(
    uint8_t ori,
    const std::vector<Move>& canon_moves) {
    if (ori == 0 || ori >= 24) return canon_moves;
    std::vector<Move> out;
    out.reserve(canon_moves.size());
    for (Move m : canon_moves) {
        out.push_back(map_move_to_user_frame(ori, m));
    }
    return out;
}

uint8_t CubeSymmetry::d_face_in_user_frame(uint8_t ori) noexcept {
    return get_sym_table().d_face[ori < 24 ? ori : 0];
}

std::array<uint8_t, 6> CubeSymmetry::six_cross_orientations() noexcept {
    return get_sym_table().six_d_oris;
}

} // namespace cubelab
