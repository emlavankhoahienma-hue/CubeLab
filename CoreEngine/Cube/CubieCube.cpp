#include "Cube/CubieCube.hpp"

#include <algorithm>
#include <array>
#include <mutex>

namespace cubelab {

namespace {

constexpr uint32_t comb(int n, int k) noexcept {
    if (k < 0 || k > n) return 0;
    if (k == 0 || k == n) return 1;
    uint32_t num = 1, den = 1;
    for (int i = 1; i <= k; ++i) {
        num *= static_cast<uint32_t>(n - i + 1);
        den *= static_cast<uint32_t>(i);
    }
    return num / den;
}

template <size_t N>
uint16_t encode_perm(const uint8_t* p) noexcept {
    uint16_t rank = 0;
    for (size_t i = 0; i < N; ++i) {
        uint16_t smaller = 0;
        for (size_t j = i + 1; j < N; ++j) {
            if (p[j] < p[i]) ++smaller;
        }
        static constexpr std::array<uint16_t, 9> kFact = {
            1, 1, 2, 6, 24, 120, 720, 5040, 40320
        };
        rank += smaller * kFact[N - 1 - i];
    }
    return rank;
}

template <size_t N>
void decode_perm(uint16_t rank, uint8_t* out, uint8_t offset = 0) noexcept {
    static constexpr std::array<uint16_t, 9> kFact = {
        1, 1, 2, 6, 24, 120, 720, 5040, 40320
    };
    std::array<bool, N> used{};
    for (size_t i = 0; i < N; ++i) {
        uint16_t f = kFact[N - 1 - i];
        uint16_t idx = rank / f;
        rank %= f;
        uint16_t count = 0;
        for (size_t v = 0; v < N; ++v) {
            if (!used[v]) {
                if (count == idx) {
                    used[v] = true;
                    out[i] = static_cast<uint8_t>(v + offset);
                    break;
                }
                ++count;
            }
        }
    }
}

template <size_t N>
int perm_parity(const std::array<uint8_t, N>& p) noexcept {
    int inv = 0;
    for (size_t i = 0; i < N; ++i) {
        for (size_t j = i + 1; j < N; ++j) {
            if (p[i] > p[j]) ++inv;
        }
    }
    return inv & 1;
}

std::string corner_name_vi(uint8_t idx) {
    static constexpr std::array<const char*, 8> kNames = {
        "URF", "UFL", "ULB", "UBR", "DFR", "DLF", "DBL", "DRB"
    };
    return (idx < 8) ? kNames[idx] : "?";
}

std::string edge_name_vi(uint8_t idx) {
    static constexpr std::array<const char*, 12> kNames = {
        "UR", "UF", "UL", "UB", "DR", "DF", "DL", "DB", "FR", "FL", "BL", "BR"
    };
    return (idx < 12) ? kNames[idx] : "?";
}

const std::array<CubieCube, 18>& get_move_cubes() noexcept {
    static std::array<CubieCube, 18> kMoves;
    static std::once_flag flag;
    std::call_once(flag, []() {
        for (uint8_t m = 0; m < 18; ++m) {
            FaceletCube fc = FaceletCube::solved();
            fc.apply_move(static_cast<Move>(m));
            auto cc = CubieCube::from_facelet(fc);
            kMoves[m] = cc.value_or(CubieCube::solved());
        }
    });
    return kMoves;
}

} // namespace

const CubieCube& CubieCube::move_cube(Move m) noexcept {
    const auto& moves = get_move_cubes();
    uint8_t idx = static_cast<uint8_t>(m);
    if (idx < 18) {
        return moves[idx];
    }
    static const CubieCube kIdentity = CubieCube::solved();
    return kIdentity;
}

CubieCube CubieCube::multiplied(const CubieCube& rhs) const noexcept {
    CubieCube res;
    for (int i = 0; i < 8; ++i) {
        uint8_t src = rhs.cp[i];
        res.cp[i] = cp[src];
        res.co[i] = static_cast<uint8_t>((co[src] + rhs.co[i]) % 3);
    }
    for (int i = 0; i < 12; ++i) {
        uint8_t src = rhs.ep[i];
        res.ep[i] = ep[src];
        res.eo[i] = static_cast<uint8_t>(eo[src] ^ rhs.eo[i]);
    }
    return res;
}

void CubieCube::multiply(const CubieCube& rhs) noexcept {
    *this = multiplied(rhs);
}

CubieCube CubieCube::inverse() const noexcept {
    CubieCube inv;
    for (uint8_t i = 0; i < 8; ++i) {
        inv.cp[cp[i]] = i;
        inv.co[cp[i]] = static_cast<uint8_t>((3 - co[i]) % 3);
    }
    for (uint8_t i = 0; i < 12; ++i) {
        inv.ep[ep[i]] = i;
        inv.eo[ep[i]] = eo[i];
    }
    return inv;
}

void CubieCube::apply_outer_move(Move m) noexcept {
    if (is_outer_move(m)) {
        multiply(move_cube(m));
    }
}

void CubieCube::apply_outer_sequence(const std::vector<Move>& moves) noexcept {
    for (Move m : moves) {
        apply_outer_move(m);
    }
}

bool CubieCube::apply_any_move_preserving_centers(Move m) noexcept {
    if (is_outer_move(m)) {
        apply_outer_move(m);
        return true;
    }
    FaceletCube fc = to_facelet();
    fc.apply_move(m);
    auto next = from_facelet(fc);
    if (!next) return false;
    *this = *next;
    return true;
}

bool CubieCube::is_solved() const noexcept {
    for (uint8_t i = 0; i < 8; ++i) {
        if (cp[i] != i || co[i] != 0) return false;
    }
    for (uint8_t i = 0; i < 12; ++i) {
        if (ep[i] != i || eo[i] != 0) return false;
    }
    return true;
}

bool CubieCube::is_valid(CubeDiagnostic* out_diag) const noexcept {
    std::array<bool, 8> seen_c{};
    int twist_sum = 0;
    for (int i = 0; i < 8; ++i) {
        if (cp[i] >= 8 || co[i] >= 3) {
            if (out_diag) {
                out_diag->code = CubeDiagnostic::Code::InvalidCornerPiece;
                out_diag->piece_index = static_cast<int8_t>(i);
                out_diag->message_vi = "Góc không hợp lệ tại vị trí " + corner_name_vi(static_cast<uint8_t>(i)) + ".";
            }
            return false;
        }
        if (seen_c[cp[i]]) {
            if (out_diag) {
                out_diag->code = CubeDiagnostic::Code::DuplicateCornerPiece;
                out_diag->piece_index = static_cast<int8_t>(i);
                out_diag->message_vi = "Trùng viên góc tại vị trí " + corner_name_vi(static_cast<uint8_t>(i)) + ".";
            }
            return false;
        }
        seen_c[cp[i]] = true;
        twist_sum += co[i];
    }
    if (twist_sum % 3 != 0) {
        if (out_diag) {
            out_diag->code = CubeDiagnostic::Code::CornerTwistParity;
            out_diag->message_vi = "Có ít nhất một viên góc bị xoắn vật lý (lệch tổng góc). Hãy kiểm tra lại 4 góc mặt trên/dưới.";
        }
        return false;
    }

    std::array<bool, 12> seen_e{};
    int flip_sum = 0;
    for (int i = 0; i < 12; ++i) {
        if (ep[i] >= 12 || eo[i] >= 2) {
            if (out_diag) {
                out_diag->code = CubeDiagnostic::Code::InvalidEdgePiece;
                out_diag->piece_index = static_cast<int8_t>(i);
                out_diag->message_vi = "Cạnh không hợp lệ tại vị trí " + edge_name_vi(static_cast<uint8_t>(i)) + ".";
            }
            return false;
        }
        if (seen_e[ep[i]]) {
            if (out_diag) {
                out_diag->code = CubeDiagnostic::Code::DuplicateEdgePiece;
                out_diag->piece_index = static_cast<int8_t>(i);
                out_diag->message_vi = "Trùng viên cạnh tại vị trí " + edge_name_vi(static_cast<uint8_t>(i)) + ".";
            }
            return false;
        }
        seen_e[ep[i]] = true;
        flip_sum += eo[i];
    }
    if (flip_sum % 2 != 0) {
        if (out_diag) {
            out_diag->code = CubeDiagnostic::Code::EdgeFlipParity;
            out_diag->message_vi = "Có một viên cạnh bị lật ngược (sai chẵn lẻ lật cạnh). Hãy kiểm tra lại các viên cạnh.";
        }
        return false;
    }

    if (perm_parity(cp) != perm_parity(ep)) {
        if (out_diag) {
            out_diag->code = CubeDiagnostic::Code::PermutationParity;
            out_diag->message_vi = "Hai viên góc hoặc hai viên cạnh bị hoán đổi bất hợp lệ (sai chẵn lẻ hoán vị).";
        }
        return false;
    }

    if (out_diag) {
        out_diag->code = CubeDiagnostic::Code::Valid;
        out_diag->message_vi.clear();
    }
    return true;
}

FaceletCube CubieCube::to_facelet() const noexcept {
    FaceletCube fc;
    for (uint8_t c = 0; c < 8; ++c) {
        uint8_t piece = cp[c];
        uint8_t ori = co[c];
        for (uint8_t k = 0; k < 3; ++k) {
            uint8_t facelet_idx = kCornerFacelets[c][(k + ori) % 3];
            fc.stickers[facelet_idx] = kCornerColors[piece][k];
        }
    }
    for (uint8_t e = 0; e < 12; ++e) {
        uint8_t piece = ep[e];
        uint8_t ori = eo[e];
        for (uint8_t k = 0; k < 2; ++k) {
            uint8_t facelet_idx = kEdgeFacelets[e][(k + ori) % 2];
            fc.stickers[facelet_idx] = kEdgeColors[piece][k];
        }
    }
    return fc;
}

std::optional<CubieCube> CubieCube::from_facelet(const FaceletCube& fc, CubeDiagnostic* out_diag) noexcept {
    auto cmap = fc.center_to_face_map();
    if (!cmap) {
        if (out_diag) {
            out_diag->code = CubeDiagnostic::Code::DuplicateCenterColor;
            out_diag->message_vi = "6 viên tâm phải có 6 màu khác nhau.";
        }
        return std::nullopt;
    }

    FaceletCube canon = fc.canonicalized_by_centers();
    std::array<uint8_t, 6> counts{};
    for (uint8_t s : canon.stickers) {
        if (s >= 6) {
            if (out_diag) {
                out_diag->code = CubeDiagnostic::Code::InvalidStickerCount;
                out_diag->message_vi = "Có sticker chưa được gán màu hợp lệ.";
            }
            return std::nullopt;
        }
        ++counts[s];
    }
    for (int i = 0; i < 6; ++i) {
        if (counts[i] != 9) {
            if (out_diag) {
                out_diag->code = CubeDiagnostic::Code::InvalidStickerCount;
                out_diag->color_counts = counts;
                out_diag->message_vi = "Mỗi màu phải xuất hiện đúng 9 lần trên toàn bộ khối Rubik.";
            }
            return std::nullopt;
        }
    }

    CubieCube cc;
    // Decode 8 corners
    for (uint8_t i = 0; i < 8; ++i) {
        std::array<uint8_t, 3> col{
            canon.stickers[kCornerFacelets[i][0]],
            canon.stickers[kCornerFacelets[i][1]],
            canon.stickers[kCornerFacelets[i][2]]
        };
        uint8_t ori = 255;
        for (uint8_t k = 0; k < 3; ++k) {
            if (col[k] == 0 || col[k] == 3) {
                ori = k;
                break;
            }
        }
        if (ori == 255) {
            if (out_diag) {
                out_diag->code = CubeDiagnostic::Code::InvalidCornerPiece;
                out_diag->piece_index = static_cast<int8_t>(i);
                out_diag->message_vi = "Viên góc " + corner_name_vi(i) + " thiếu màu mặt trên/dưới.";
            }
            return std::nullopt;
        }
        uint8_t c0 = col[ori];
        uint8_t c1 = col[(ori + 1) % 3];
        uint8_t c2 = col[(ori + 2) % 3];
        uint8_t found = 255;
        for (uint8_t p = 0; p < 8; ++p) {
            if (kCornerColors[p][0] == c0 && kCornerColors[p][1] == c1 && kCornerColors[p][2] == c2) {
                found = p;
                break;
            }
        }
        if (found == 255) {
            if (out_diag) {
                out_diag->code = CubeDiagnostic::Code::InvalidCornerPiece;
                out_diag->piece_index = static_cast<int8_t>(i);
                out_diag->message_vi = "Viên góc " + corner_name_vi(i) + " có bộ màu bất hợp lệ (2 màu đối diện hoặc sai thứ tự).";
            }
            return std::nullopt;
        }
        cc.cp[i] = found;
        cc.co[i] = ori;
    }

    // Decode 12 edges
    for (uint8_t i = 0; i < 12; ++i) {
        uint8_t c0 = canon.stickers[kEdgeFacelets[i][0]];
        uint8_t c1 = canon.stickers[kEdgeFacelets[i][1]];
        uint8_t found = 255;
        uint8_t ori = 0;
        for (uint8_t p = 0; p < 12; ++p) {
            if (kEdgeColors[p][0] == c0 && kEdgeColors[p][1] == c1) {
                found = p;
                ori = 0;
                break;
            }
            if (kEdgeColors[p][0] == c1 && kEdgeColors[p][1] == c0) {
                found = p;
                ori = 1;
                break;
            }
        }
        if (found == 255) {
            if (out_diag) {
                out_diag->code = CubeDiagnostic::Code::InvalidEdgePiece;
                out_diag->piece_index = static_cast<int8_t>(i);
                out_diag->message_vi = "Viên cạnh " + edge_name_vi(i) + " có cặp màu đối diện không tồn tại.";
            }
            return std::nullopt;
        }
        cc.ep[i] = found;
        cc.eo[i] = ori;
    }

    if (!cc.is_valid(out_diag)) {
        return std::nullopt;
    }
    return cc;
}

uint16_t CubieCube::twist() const noexcept {
    uint16_t ret = 0;
    for (int i = 0; i < 7; ++i) {
        ret = static_cast<uint16_t>(3 * ret + co[i]);
    }
    return ret;
}

void CubieCube::set_twist(uint16_t t) noexcept {
    int sum = 0;
    for (int i = 6; i >= 0; --i) {
        co[i] = static_cast<uint8_t>(t % 3);
        sum += co[i];
        t /= 3;
    }
    co[7] = static_cast<uint8_t>((3 - (sum % 3)) % 3);
}

uint16_t CubieCube::flip() const noexcept {
    uint16_t ret = 0;
    for (int i = 0; i < 11; ++i) {
        ret = static_cast<uint16_t>(2 * ret + eo[i]);
    }
    return ret;
}

void CubieCube::set_flip(uint16_t f) noexcept {
    int sum = 0;
    for (int i = 10; i >= 0; --i) {
        eo[i] = static_cast<uint8_t>(f & 1);
        sum += eo[i];
        f >>= 1;
    }
    eo[11] = static_cast<uint8_t>(sum & 1);
}

uint16_t CubieCube::ud_slice() const noexcept {
    int s = 0;
    int k = 3;
    for (int j = 11; j >= 0; --j) {
        if (ep[j] >= FR) {
            s += static_cast<int>(comb(11 - j, k + 1));
            --k;
        }
    }
    // Wait: standard Kociemba indexing uses C(j, k) with j from 11 down to 0 and k=3?
    // Let's use clean descending comb(j, k+1):
    // Actually let's compute canonical Kociemba comb(j, k) from 11 down to 0 so 0..494 is bijection and solved (8,9,10,11) -> 0!
    // Check: when ep = {0..7, 8,9,10,11}:
    // Wait: if ep[11]>=8 -> comb(11-11, 4) = 0; j=10 -> comb(1,3)=0; j=9 -> comb(2,2)=1 -> NOT 0!
    // Let's fix! We want ep={0..7,8,9,10,11} to map to 0, or just any exact bijection 0..494!
    // With j from 0 to 11: if ep[j]>=8 -> s += comb(j, k+1) and ++k? No, if j=8..11: comb(8,1)+comb(9,2)+comb(10,3)+comb(11,4) != 0.
    // Standard solved-is-0: iterate j = 11 down to 0, for NON-slice edges (ep[j] < FR): if k >= 0 ... OR simply count slice edges from j = 0..11, when ep[j] >= FR: k++; when ep[j] < FR: s += comb(11-j, ...)?
    // Let's do the exact standard Kociemba formula:
    // a = 0; x = 0; for j = 11 down to 0: if ep[j] >= FR: a += comb(11 - j, x + 1), x++; -> when {8,9,10,11} are at {8,9,10,11}:
    // j=11: 11-11=0, x+1=1 -> C(0,1)=0; j=10: C(1,2)=0; j=9: C(2,3)=0; j=8: C(3,4)=0! Sum = 0!
    int a = 0;
    int x = 0;
    for (int j = 11; j >= 0; --j) {
        if (ep[j] >= FR) {
            a += static_cast<int>(comb(11 - j, x + 1));
            ++x;
        }
    }
    (void)s;
    return static_cast<uint16_t>(a);
}

void CubieCube::set_ud_slice(uint16_t s) noexcept {
    int x = 3;
    int a = s;
    std::array<bool, 12> is_slice{};
    for (int j = 0; j < 12; ++j) {
        int c = static_cast<int>(comb(11 - j, x + 1));
        if (a - c >= 0) {
            is_slice[j] = true;
            a -= c;
            --x;
            if (x < 0) break;
        }
    }
    uint8_t next_slice = FR;
    uint8_t next_ud = UR;
    for (int j = 0; j < 12; ++j) {
        if (is_slice[j]) {
            ep[j] = next_slice++;
        } else {
            ep[j] = next_ud++;
        }
    }
}

uint16_t CubieCube::corner_perm() const noexcept {
    return encode_perm<8>(cp.data());
}

void CubieCube::set_corner_perm(uint16_t p) noexcept {
    decode_perm<8>(p, cp.data(), 0);
}

uint16_t CubieCube::ud_edge_perm() const noexcept {
    return encode_perm<8>(ep.data());
}

void CubieCube::set_ud_edge_perm(uint16_t p) noexcept {
    decode_perm<8>(p, ep.data(), 0);
}

uint8_t CubieCube::slice_perm() const noexcept {
    std::array<uint8_t, 4> rel{
        static_cast<uint8_t>(ep[8] - FR),
        static_cast<uint8_t>(ep[9] - FR),
        static_cast<uint8_t>(ep[10] - FR),
        static_cast<uint8_t>(ep[11] - FR)
    };
    return static_cast<uint8_t>(encode_perm<4>(rel.data()));
}

void CubieCube::set_slice_perm(uint8_t p) noexcept {
    decode_perm<4>(p, ep.data() + 8, FR);
}

bool CubieCube::is_cross_solved() const noexcept {
    return ep[DR] == DR && eo[DR] == 0 &&
           ep[DF] == DF && eo[DF] == 0 &&
           ep[DL] == DL && eo[DL] == 0 &&
           ep[DB] == DB && eo[DB] == 0;
}

uint8_t CubieCube::solved_f2l_slots_mask() const noexcept {
    uint8_t mask = 0;
    if (cp[DFR] == DFR && co[DFR] == 0 && ep[FR] == FR && eo[FR] == 0) mask |= 1u;
    if (cp[DLF] == DLF && co[DLF] == 0 && ep[FL] == FL && eo[FL] == 0) mask |= 2u;
    if (cp[DBL] == DBL && co[DBL] == 0 && ep[BL] == BL && eo[BL] == 0) mask |= 4u;
    if (cp[DRB] == DRB && co[DRB] == 0 && ep[BR] == BR && eo[BR] == 0) mask |= 8u;
    return mask;
}

int CubieCube::solved_f2l_slots_count() const noexcept {
    uint8_t m = solved_f2l_slots_mask();
    return ((m & 1u) ? 1 : 0) + ((m & 2u) ? 1 : 0) + ((m & 4u) ? 1 : 0) + ((m & 8u) ? 1 : 0);
}

bool CubieCube::is_f2l_solved() const noexcept {
    return is_cross_solved() && solved_f2l_slots_mask() == 0x0Fu;
}

bool CubieCube::is_ll_edges_oriented() const noexcept {
    // Assumes F2L is solved (or checking U-layer slots 0..3):
    // In our EO convention, an edge in U-layer with U-color on U has eo[i]==0 AND ep[i] < 4!
    for (int i = 0; i < 4; ++i) {
        if (ep[i] >= 4 || eo[i] != 0) return false;
    }
    return true;
}

bool CubieCube::is_ll_oriented() const noexcept {
    for (int i = 0; i < 4; ++i) {
        if (cp[i] >= 4 || co[i] != 0) return false;
        if (ep[i] >= 4 || eo[i] != 0) return false;
    }
    return true;
}

bool CubieCube::is_ll_corners_solved_up_to_auf() const noexcept {
    for (int k = 0; k < 4; ++k) {
        CubieCube tmp = *this;
        for (int t = 0; t < k; ++t) tmp.apply_outer_move(Move::U);
        bool ok = true;
        for (int i = 0; i < 4; ++i) {
            if (tmp.cp[i] != i || tmp.co[i] != 0) {
                ok = false;
                break;
            }
        }
        if (ok) return true;
    }
    return false;
}

bool CubieCube::is_solved_up_to_auf() const noexcept {
    for (int k = 0; k < 4; ++k) {
        CubieCube tmp = *this;
        for (int t = 0; t < k; ++t) tmp.apply_outer_move(Move::U);
        if (tmp.is_solved()) return true;
    }
    return false;
}

bool CubieCube::is_roux_fb_solved() const noexcept {
    // Left 1x2x3 block: corners DLF, DBL and edges DL, FL, BL
    return cp[DLF] == DLF && co[DLF] == 0 &&
           cp[DBL] == DBL && co[DBL] == 0 &&
           ep[DL] == DL && eo[DL] == 0 &&
           ep[FL] == FL && eo[FL] == 0 &&
           ep[BL] == BL && eo[BL] == 0;
}

bool CubieCube::is_roux_sb_solved() const noexcept {
    // Right 1x2x3 block: corners DFR, DRB and edges DR, FR, BR
    return is_roux_fb_solved() &&
           cp[DFR] == DFR && co[DFR] == 0 &&
           cp[DRB] == DRB && co[DRB] == 0 &&
           ep[DR] == DR && eo[DR] == 0 &&
           ep[FR] == FR && eo[FR] == 0 &&
           ep[BR] == BR && eo[BR] == 0;
}

bool CubieCube::is_roux_cmll_solved_up_to_auf() const noexcept {
    return is_roux_sb_solved() && is_ll_corners_solved_up_to_auf();
}

} // namespace cubelab
