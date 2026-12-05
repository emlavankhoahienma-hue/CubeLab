#include "Cube/Cube2x2.hpp"
#include "Cube/CubieCube.hpp"

#include <algorithm>
#include <mutex>

namespace cubelab {

namespace {

// 24 facelet indices for 2x2 corners matching 3x3 cyclic order (U/D, CW, CW)
constexpr std::array<std::array<uint8_t, 3>, 8> kCornerFacelets2 = {{
    {3, 4, 9},   // URF: U3, R0, F1
    {2, 8, 17},  // UFL: U2, F0, L1
    {0, 16, 21}, // ULB: U0, L0, B1
    {1, 20, 5},  // UBR: U1, B0, R1
    {13, 11, 6}, // DFR: D1, F3, R2
    {12, 19, 10},// DLF: D0, L3, F2
    {14, 23, 18},// DBL: D2, B3, L2
    {15, 7, 22}  // DRB: D3, R3, B2
}};

inline void cycle4_24(std::array<uint8_t, 24>& s, int a, int b, int c, int d) noexcept {
    uint8_t tmp = s[d];
    s[d] = s[c];
    s[c] = s[b];
    s[b] = s[a];
    s[a] = tmp;
}

inline void rot2(std::array<uint8_t, 24>& s, int base) noexcept {
    cycle4_24(s, base + 0, base + 1, base + 3, base + 2);
}

void apply_2x2_facelet_base(std::array<uint8_t, 24>& s, uint8_t base) noexcept {
    switch (base) {
        case 0: // U
            rot2(s, 0);
            cycle4_24(s, 8, 16, 20, 4);
            cycle4_24(s, 9, 17, 21, 5);
            break;
        case 1: // R
            rot2(s, 4);
            cycle4_24(s, 9, 1, 22, 13);
            cycle4_24(s, 11, 3, 20, 15);
            break;
        case 2: // F
            rot2(s, 8);
            cycle4_24(s, 2, 4, 13, 19);
            cycle4_24(s, 3, 6, 12, 17);
            break;
        case 3: // D
            rot2(s, 12);
            cycle4_24(s, 10, 6, 22, 18);
            cycle4_24(s, 11, 7, 23, 19);
            break;
        case 4: // L
            rot2(s, 16);
            cycle4_24(s, 0, 8, 12, 23);
            cycle4_24(s, 2, 10, 14, 21);
            break;
        case 5: // B
            rot2(s, 20);
            cycle4_24(s, 1, 16, 14, 7);
            cycle4_24(s, 0, 18, 15, 5);
            break;
        case 15: // x = R + L'
            apply_2x2_facelet_base(s, 1);
            apply_2x2_facelet_base(s, 4);
            apply_2x2_facelet_base(s, 4);
            apply_2x2_facelet_base(s, 4);
            break;
        case 16: // y = U + D'
            apply_2x2_facelet_base(s, 0);
            apply_2x2_facelet_base(s, 3);
            apply_2x2_facelet_base(s, 3);
            apply_2x2_facelet_base(s, 3);
            break;
        case 17: // z = F + B'
            apply_2x2_facelet_base(s, 2);
            apply_2x2_facelet_base(s, 5);
            apply_2x2_facelet_base(s, 5);
            apply_2x2_facelet_base(s, 5);
            break;
        default:
            break;
    }
}

struct CornerMap2x2 {
    std::array<uint8_t, 8> cp{};
    std::array<uint8_t, 8> co{};
};

std::optional<CornerMap2x2> decode_with_color_map(
    const std::array<uint8_t, 24>& s,
    const std::array<uint8_t, 6>& color_to_face) noexcept {
    CornerMap2x2 out;
    std::array<bool, 8> seen{};
    int twist_sum = 0;

    for (uint8_t i = 0; i < 8; ++i) {
        std::array<uint8_t, 3> c{
            color_to_face[s[kCornerFacelets2[i][0]]],
            color_to_face[s[kCornerFacelets2[i][1]]],
            color_to_face[s[kCornerFacelets2[i][2]]]
        };
        uint8_t ori = 255;
        for (uint8_t k = 0; k < 3; ++k) {
            if (c[k] == 0 || c[k] == 3) {
                ori = k;
                break;
            }
        }
        if (ori == 255) return std::nullopt;
        uint8_t c0 = c[ori];
        uint8_t c1 = c[(ori + 1) % 3];
        uint8_t c2 = c[(ori + 2) % 3];
        uint8_t found = 255;
        for (uint8_t p = 0; p < 8; ++p) {
            if (kCornerColors[p][0] == c0 && kCornerColors[p][1] == c1 && kCornerColors[p][2] == c2) {
                found = p;
                break;
            }
        }
        if (found == 255 || seen[found]) return std::nullopt;
        seen[found] = true;
        out.cp[i] = found;
        out.co[i] = ori;
        twist_sum += ori;
    }
    if (twist_sum % 3 != 0) return std::nullopt;
    return out;
}

const std::array<Cube2x2, 54>& get_2x2_moves() noexcept {
    static std::array<Cube2x2, 54> tbl;
    static std::once_flag flag;
    std::call_once(flag, []() {
        const std::array<uint8_t, 6> id_map = {0, 1, 2, 3, 4, 5};
        for (uint8_t m = 0; m < 54; ++m) {
            Move mv = static_cast<Move>(m);
            uint8_t base = move_base(mv);
            uint8_t amt = move_amount(mv) + 1;
            std::array<uint8_t, 24> s{};
            for (int f = 0; f < 6; ++f) {
                for (int i = 0; i < 4; ++i) s[f * 4 + i] = static_cast<uint8_t>(f);
            }
            for (uint8_t k = 0; k < amt; ++k) {
                apply_2x2_facelet_base(s, base);
            }
            auto dec = decode_with_color_map(s, id_map);
            if (dec) {
                tbl[m].cp = dec->cp;
                tbl[m].co = dec->co;
            }
        }
    });
    return tbl;
}

const std::vector<std::pair<std::vector<Move>, Cube2x2>>& get_24_rotations_2x2() noexcept {
    static std::vector<std::pair<std::vector<Move>, Cube2x2>> rots;
    static std::once_flag flag;
    std::call_once(flag, []() {
        static constexpr std::array<Move, 9> kRots = {
            Move::x, Move::x2, Move::xp,
            Move::y, Move::y2, Move::yp,
            Move::z, Move::z2, Move::zp
        };
        rots.push_back({{}, Cube2x2::solved()});
        size_t head = 0;
        while (head < rots.size() && rots.size() < 24) {
            for (Move rm : kRots) {
                Cube2x2 next = rots[head].second;
                next.apply_move(rm);
                bool seen = false;
                for (const auto& entry : rots) {
                    if (entry.second == next) {
                        seen = true;
                        break;
                    }
                }
                if (!seen) {
                    auto seq = rots[head].first;
                    seq.push_back(rm);
                    rots.push_back({std::move(seq), next});
                    if (rots.size() == 24) break;
                }
            }
            ++head;
        }
    });
    return rots;
}

} // namespace

void Cube2x2::apply_move(Move m) noexcept {
    uint8_t idx = static_cast<uint8_t>(m);
    if (idx >= 54) return;
    // Only outer moves and x/y/z rotations apply to 2x2
    uint8_t base = move_base(m);
    if (base >= 6 && base < 15) return;

    const Cube2x2& mv = get_2x2_moves()[idx];
    Cube2x2 next;
    for (int i = 0; i < 8; ++i) {
        uint8_t src = mv.cp[i];
        next.cp[i] = cp[src];
        next.co[i] = static_cast<uint8_t>((co[src] + mv.co[i]) % 3);
    }
    *this = next;
}

void Cube2x2::apply_sequence(const std::vector<Move>& moves) noexcept {
    for (Move m : moves) {
        apply_move(m);
    }
}

bool Cube2x2::is_solved_exact() const noexcept {
    for (uint8_t i = 0; i < 8; ++i) {
        if (cp[i] != i || co[i] != 0) return false;
    }
    return true;
}

bool Cube2x2::is_solved() const noexcept {
    const auto f = to_facelets();
    for (int face = 0; face < 6; ++face) {
        uint8_t c = f[face * 4];
        for (int i = 1; i < 4; ++i) {
            if (f[face * 4 + i] != c) return false;
        }
    }
    return true;
}

bool Cube2x2::is_valid(CubeDiagnostic* out_diag) const noexcept {
    std::array<bool, 8> seen{};
    int sum = 0;
    for (int i = 0; i < 8; ++i) {
        if (cp[i] >= 8 || co[i] >= 3 || seen[cp[i]]) {
            if (out_diag) {
                out_diag->code = CubeDiagnostic::Code::InvalidCornerPiece;
                out_diag->piece_index = static_cast<int8_t>(i);
                out_diag->message_vi = "Khối 2x2 có viên góc bị trùng hoặc sai màu.";
            }
            return false;
        }
        seen[cp[i]] = true;
        sum += co[i];
    }
    if (sum % 3 != 0) {
        if (out_diag) {
            out_diag->code = CubeDiagnostic::Code::CornerTwistParity;
            out_diag->message_vi = "Một viên góc trên khối 2x2 bị xoắn vật lý.";
        }
        return false;
    }
    if (out_diag) {
        out_diag->code = CubeDiagnostic::Code::Valid;
        out_diag->message_vi.clear();
    }
    return true;
}

std::array<uint8_t, 24> Cube2x2::to_facelets() const noexcept {
    std::array<uint8_t, 24> out{};
    for (uint8_t c = 0; c < 8; ++c) {
        uint8_t piece = cp[c];
        uint8_t ori = co[c];
        for (uint8_t k = 0; k < 3; ++k) {
            uint8_t f_idx = kCornerFacelets2[c][(k + ori) % 3];
            out[f_idx] = kCornerColors[piece][k];
        }
    }
    return out;
}

std::optional<Cube2x2> Cube2x2::from_facelets(
    const std::array<uint8_t, 24>& stickers,
    CubeDiagnostic* out_diag) noexcept {
    std::array<uint8_t, 6> counts{};
    for (uint8_t s : stickers) {
        if (s >= 6) {
            if (out_diag) {
                out_diag->code = CubeDiagnostic::Code::InvalidStickerCount;
                out_diag->message_vi = "Khối 2x2 có sticker chưa được gán màu.";
            }
            return std::nullopt;
        }
        ++counts[s];
    }
    for (int i = 0; i < 6; ++i) {
        if (counts[i] != 4) {
            if (out_diag) {
                out_diag->code = CubeDiagnostic::Code::InvalidStickerCount;
                out_diag->color_counts = counts;
                out_diag->message_vi = "Mỗi màu trên khối 2x2 phải xuất hiện đúng 4 lần.";
            }
            return std::nullopt;
        }
    }

    // Try standard color mapping first, then infer from DBL corner (index 6)
    const std::array<uint8_t, 6> std_map = {0, 1, 2, 3, 4, 5};
    if (auto dec = decode_with_color_map(stickers, std_map)) {
        Cube2x2 res;
        res.cp = dec->cp;
        res.co = dec->co;
        if (res.is_valid(out_diag)) return res;
    }

    // Fallback: anchor DBL sticker colors (D=3, B=5, L=4) and test 6 perms of remaining 3 colors
    uint8_t cD = stickers[kCornerFacelets2[6][0]];
    uint8_t cB = stickers[kCornerFacelets2[6][1]];
    uint8_t cL = stickers[kCornerFacelets2[6][2]];
    if (cD != cB && cB != cL && cD != cL) {
        std::array<uint8_t, 3> rem{};
        int r_idx = 0;
        for (uint8_t c = 0; c < 6; ++c) {
            if (c != cD && c != cB && c != cL && r_idx < 3) rem[r_idx++] = c;
        }
        std::sort(rem.begin(), rem.end());
        do {
            std::array<uint8_t, 6> cmap{};
            cmap[cD] = 3;
            cmap[cB] = 5;
            cmap[cL] = 4;
            cmap[rem[0]] = 0;
            cmap[rem[1]] = 1;
            cmap[rem[2]] = 2;
            if (auto dec = decode_with_color_map(stickers, cmap)) {
                Cube2x2 res;
                res.cp = dec->cp;
                res.co = dec->co;
                if (res.is_valid(out_diag)) return res;
            }
        } while (std::next_permutation(rem.begin(), rem.end()));
    }

    if (out_diag) {
        out_diag->code = CubeDiagnostic::Code::CornerTwistParity;
        out_diag->message_vi = "Trạng thái 2x2 không hợp lệ vật lý (góc bị xoắn hoặc sai cặp màu).";
    }
    return std::nullopt;
}

std::pair<std::vector<Move>, Cube2x2> Cube2x2::normalized_dbl() const noexcept {
    // Find which whole-cube rotation brings piece 6 (DBL) to slot 6 with orientation 0
    //Wait: if piece 6 is at slot `pos`, apply whole-cube rotations to move slot `pos` to 6?
    // Even simpler: apply each of 24 rotations `R` to `*this`, AND re-label piece IDs!
    // No: on 2x2, if we turn the whole cube `R` so piece `6` is at slot `6`? Wait: any piece at slot `6`
    // can just be taken as the reference DBL piece via a color remapping (solved cube rotation)!
    // Specifically: find the rotation `R_rot` among the 24 rotations such that after applying `R_rot`
    // to the cube? Wait: `U, R, F` keep slot `6` fixed!
    // What if we apply whole-cube rotation `rot` to `*this` (`tmp = *this; tmp.apply_sequence(rot)`)
    // AND re-label colors via `tmp.to_facelets()`? Wait: if we apply a whole-cube rotation `rot`,
    // `tmp` just moves the physical cube in 3D space! If piece `k` is at slot 6 with ori `o`,
    // then in `<R, U, F>` the solved state corresponding to `tmp`'s DBL corner is `rot_solved`!
    // To turn ANY 2x2 state into a `<R,U,F>`-solvable state with DBL = piece 6, ori 0:
    // Simply apply the unique rotation `rot_0..23` that brings DBL piece (whoever sits at slot 6? No, the physical piece `6`!)
    // Actually: find where piece `6` sits (`cp[pos] == 6`), rotate the physical cube so piece `6` moves to slot `6` with ori `0`!
    //Wait: wait! A corner at slot `pos` with ori `o` has ONLY ONE orientation among the 24 rotations
    // that puts `(piece 6)` at `(slot 6, ori 0)`? Let's check!
    // There are 8 slots * 3 orientations = 24 possibilities! And there are 24 cube rotations!
    // Wait: if we apply whole-cube rotation `rot` to `*this`, piece 6 moves to a new slot!
    // AND in the rotated frame, the solved reference cube is ALSO rotated by `rot`, unless we keep the
    // cube's color scheme fixed! Wait: on 2x2, you don't care which color is on D — any rotation of
    // the solved cube is solved! So if we simply re-index piece IDs so that whichever piece is currently
    // at slot 6 becomes piece `6` (i.e. multiply on the LEFT by `inv(rot_of_slot6)`!), then `<R,U,F>`
    // solves `*this` to a rotated solved state without needing ANY prefix rotation at all!!
    const auto& rots = get_24_rotations_2x2();
    for (const auto& entry : rots) {
        // entry.second is a solved-state rotation. Check if `entry.second.inverse * (*this)` has slot 6 == (6, 0)!
        // Equivalently: find `entry` whose `cp[6] == this->cp[6]` and `co[6] == this->co[6]`!
        if (entry.second.cp[6] == cp[6] && entry.second.co[6] == co[6]) {
            // Compute inv(entry.second) * (*this)
            Cube2x2 inv;
            for (uint8_t i = 0; i < 8; ++i) {
                inv.cp[entry.second.cp[i]] = i;
                inv.co[entry.second.cp[i]] = static_cast<uint8_t>((3 - entry.second.co[i]) % 3);
            }
            Cube2x2 norm;
            for (int i = 0; i < 8; ++i) {
                uint8_t src = cp[i];
                norm.cp[i] = inv.cp[src];
                norm.co[i] = static_cast<uint8_t>((inv.co[src] + co[i]) % 3);
            }
            return {{}, norm};
        }
    }
    return {{}, *this};
}

uint32_t Cube2x2::ruf_coord() const noexcept {
    // Corners 0,1,2,3,4,5,7 (skipping 6=DBL) -> remap value > 6 to value - 1
    static constexpr std::array<uint8_t, 7> kSlots = {0, 1, 2, 3, 4, 5, 7};
    static constexpr std::array<uint32_t, 7> kFact = {720, 120, 24, 6, 2, 1, 1};
    std::array<uint8_t, 7> p{};
    for (int i = 0; i < 7; ++i) {
        uint8_t v = cp[kSlots[i]];
        p[i] = (v > 6) ? static_cast<uint8_t>(v - 1) : v;
    }
    uint32_t perm_rank = 0;
    for (int i = 0; i < 7; ++i) {
        uint32_t smaller = 0;
        for (int j = i + 1; j < 7; ++j) {
            if (p[j] < p[i]) ++smaller;
        }
        perm_rank += smaller * kFact[i];
    }
    uint32_t ori_rank = 0;
    for (int i = 0; i < 6; ++i) {
        ori_rank = ori_rank * 3 + co[kSlots[i]];
    }
    return perm_rank * 729u + ori_rank;
}

Cube2x2 Cube2x2::from_ruf_coord(uint32_t coord) noexcept {
    static constexpr std::array<uint8_t, 7> kSlots = {0, 1, 2, 3, 4, 5, 7};
    static constexpr std::array<uint32_t, 7> kFact = {720, 120, 24, 6, 2, 1, 1};
    uint32_t perm_rank = coord / 729u;
    uint32_t ori_rank = coord % 729u;

    Cube2x2 c = Cube2x2::solved();
    std::array<bool, 7> used{};
    for (int i = 0; i < 7; ++i) {
        uint32_t idx = perm_rank / kFact[i];
        perm_rank %= kFact[i];
        uint32_t cnt = 0;
        for (uint8_t v = 0; v < 7; ++v) {
            if (!used[v]) {
                if (cnt == idx) {
                    used[v] = true;
                    uint8_t real_v = (v >= 6) ? static_cast<uint8_t>(v + 1) : v;
                    c.cp[kSlots[i]] = real_v;
                    break;
                }
                ++cnt;
            }
        }
    }
    int sum = 0;
    for (int i = 5; i >= 0; --i) {
        uint8_t o = static_cast<uint8_t>(ori_rank % 3);
        c.co[kSlots[i]] = o;
        sum += o;
        ori_rank /= 3;
    }
    c.co[7] = static_cast<uint8_t>((3 - (sum % 3)) % 3);
    c.cp[6] = 6;
    c.co[6] = 0;
    return c;
}

bool Cube2x2::is_first_face_oriented_on_d() const noexcept {
    const auto f = to_facelets();
    uint8_t c = f[12];
    return f[13] == c && f[14] == c && f[15] == c;
}

bool Cube2x2::is_first_layer_solved_on_d() const noexcept {
    const auto f = to_facelets();
    uint8_t d = f[12];
    if (f[13] != d || f[14] != d || f[15] != d) return false;
    // Check bottom rows of R(6,7), F(10,11), L(18,19), B(22,23)
    return f[6] == f[7] && f[10] == f[11] && f[18] == f[19] && f[22] == f[23];
}

bool Cube2x2::is_oll_solved() const noexcept {
    const auto f = to_facelets();
    uint8_t u = f[0];
    return f[1] == u && f[2] == u && f[3] == u;
}

} // namespace cubelab
