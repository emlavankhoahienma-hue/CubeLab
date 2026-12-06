#include "Solver/RouxSolver.hpp"
#include "Cube/CubieCube.hpp"
#include "Cube/Symmetry.hpp"
#include "Solver/ErgoScorer.hpp"
#include "Solver/SolutionVerifier.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <limits>
#include <mutex>

namespace cubelab {

namespace {

constexpr std::array<Move, 18> kOuterMoves = {
    Move::U, Move::U2, Move::Up,
    Move::R, Move::R2, Move::Rp,
    Move::F, Move::F2, Move::Fp,
    Move::D, Move::D2, Move::Dp,
    Move::L, Move::L2, Move::Lp,
    Move::B, Move::B2, Move::Bp
};

// Second Block allowed moves: <R, r, U, M> (preserves First Block completely!)
constexpr std::array<Move, 12> kSBMoves = {
    Move::U, Move::U2, Move::Up,
    Move::R, Move::R2, Move::Rp,
    Move::r, Move::r2, Move::rp,
    Move::M, Move::M2, Move::Mp
};

// LSE allowed moves: <M, U>
constexpr std::array<Move, 6> kLSEMoves = {
    Move::U, Move::U2, Move::Up,
    Move::M, Move::M2, Move::Mp
};

// L6E edge slots on FaceletCube: UR(5,10), UF(7,19), UL(3,37), UB(1,46), DF(28,25), DB(34,52)
constexpr std::array<std::array<uint8_t, 2>, 6> kL6EFacelets = {{
    {5, 10}, {7, 19}, {3, 37}, {1, 46}, {28, 25}, {34, 52}
}};

// Canonical colors of the 6 L6E edges (in order UR, UF, UL, UB, DF, DB)
constexpr std::array<std::array<uint8_t, 2>, 6> kL6EColors = {{
    {0, 1}, {0, 2}, {0, 4}, {0, 5}, {3, 2}, {3, 5}
}};

struct RouxTables {
    // FB corners (DLF=5, DBL=6): 8*8 * 9 = 576 bytes
    std::array<uint8_t, 576> fb_c_pdb{};
    // FB edges (DL=6, FL=9, BL=10): 12^3 * 8 = 13,824 bytes
    std::vector<uint8_t> fb_e_pdb;
    // SB square (DR, FR, DFR) under <R,r,U,M>: 18*18*18*4 = 23,328 bytes
    std::vector<uint8_t> sb_sq_pdb;
    // SB back pair (BR, DRB) + m_phase under <R,r,U,M>: 18*18*4 = 1,296 bytes
    std::vector<uint8_t> sb_bk_pdb;
    // LSE exact distance table: 4 (m_phase) * 4 (c_auf) * 720 (perm6) * 32 (eo5) = 368,640 bytes
    std::vector<uint8_t> lse_dist;
};

// Under <R,r,U,M>, right/top/middle pieces only inhabit 6 corners and 9 edges:
constexpr std::array<std::array<uint8_t, 3>, 6> kSBCorners = {{
    {8, 9, 20},   // URF (0)
    {6, 18, 38},  // UFL (1)
    {0, 36, 47},  // ULB (2)
    {2, 45, 11},  // UBR (3)
    {29, 26, 15}, // DFR (4)
    {35, 17, 51}  // DRB (5)
}};
constexpr std::array<std::array<uint8_t, 2>, 9> kSBEdges = {{
    {5, 10},  // UR (0)
    {7, 19},  // UF (1)
    {3, 37},  // UL (2)
    {1, 46},  // UB (3)
    {32, 16}, // DR (4)
    {28, 25}, // DF (5)
    {34, 52}, // DB (6)
    {23, 12}, // FR (7)
    {48, 14}  // BR (8)
}};

uint8_t find_sb_corner(const FaceletCube& fc, uint8_t c0, uint8_t c1, uint8_t c2) noexcept {
    for (uint8_t s = 0; s < 6; ++s) {
        uint8_t a = fc.stickers[kSBCorners[s][0]];
        uint8_t b = fc.stickers[kSBCorners[s][1]];
        uint8_t c = fc.stickers[kSBCorners[s][2]];
        if (a == c0 && b == c1 && c == c2) return static_cast<uint8_t>(s * 3u + 0u);
        if (b == c0 && c == c1 && a == c2) return static_cast<uint8_t>(s * 3u + 1u);
        if (c == c0 && a == c1 && b == c2) return static_cast<uint8_t>(s * 3u + 2u);
    }
    return 0;
}

uint8_t find_sb_edge(const FaceletCube& fc, uint8_t c0, uint8_t c1) noexcept {
    for (uint8_t s = 0; s < 9; ++s) {
        uint8_t a = fc.stickers[kSBEdges[s][0]];
        uint8_t b = fc.stickers[kSBEdges[s][1]];
        if (a == c0 && b == c1) return static_cast<uint8_t>(s * 2u + 0u);
        if (b == c0 && a == c1) return static_cast<uint8_t>(s * 2u + 1u);
    }
    return 0;
}

uint32_t encode_sb_sq(const FaceletCube& fc) noexcept {
    uint8_t u4 = fc.stickers[4];
    uint8_t mp = (u4 == 0) ? 0 : (u4 == 2 ? 1 : (u4 == 3 ? 2 : 3));
    uint8_t dr = find_sb_edge(fc, 3, 1);
    uint8_t fr = find_sb_edge(fc, 2, 1);
    uint8_t dfr = find_sb_corner(fc, 3, 2, 1);
    return (((static_cast<uint32_t>(dr) * 18u + fr) * 18u + dfr) * 4u) + mp;
}

uint32_t encode_sb_bk(const FaceletCube& fc) noexcept {
    uint8_t u4 = fc.stickers[4];
    uint8_t mp = (u4 == 0) ? 0 : (u4 == 2 ? 1 : (u4 == 3 ? 2 : 3));
    uint8_t br = find_sb_edge(fc, 5, 1);
    uint8_t drb = find_sb_corner(fc, 3, 1, 5);
    return (static_cast<uint32_t>(br) * 18u + drb) * 4u + mp;
}

uint16_t encode_fb_corners(const CubieCube& cc) noexcept {
    uint8_t p0 = 0, o0 = 0, p1 = 0, o1 = 0;
    for (uint8_t s = 0; s < 8; ++s) {
        if (cc.cp[s] == DLF) { p0 = s; o0 = cc.co[s]; }
        else if (cc.cp[s] == DBL) { p1 = s; o1 = cc.co[s]; }
    }
    return static_cast<uint16_t>((p0 * 8u + p1) * 9u + (o0 * 3u + o1));
}

uint32_t encode_fb_edges(const CubieCube& cc) noexcept {
    uint8_t p0 = 0, p1 = 0, p2 = 0;
    uint8_t o0 = 0, o1 = 0, o2 = 0;
    for (uint8_t s = 0; s < 12; ++s) {
        if (cc.ep[s] == DL) { p0 = s; o0 = cc.eo[s]; }
        else if (cc.ep[s] == FL) { p1 = s; o1 = cc.eo[s]; }
        else if (cc.ep[s] == BL) { p2 = s; o2 = cc.eo[s]; }
    }
    uint32_t p = (static_cast<uint32_t>(p0) * 12u + p1) * 12u + p2;
    uint32_t o = (static_cast<uint32_t>(o0) << 2) | (static_cast<uint32_t>(o1) << 1) | o2;
    return p * 8u + o;
}

uint32_t encode_lse(const FaceletCube& fc) noexcept {
    // 1. m_phase from U4 center (stickers[4] in {0=U, 2=F, 3=D, 5=B})
    uint8_t u4 = fc.stickers[4];
    uint8_t m_phase = (u4 == 0) ? 0 : (u4 == 2 ? 1 : (u4 == 3 ? 2 : 3));

    // 2. c_auf from R0 (stickers[9] in {1=R, 2=F, 4=L, 5=B})
    // On solved URF corner, R0=1(R), F2=2(F). Rotating U moves URF->UFL->ULB->UBR:
    // U0=0, U8=0, so check which slot holds URF's R-facelet:
    // Wait: simpler -> at slot URF (8,9,20), stickers[9] is 1(R) if URF is at 0,
    // 2(F) if UFL is at 0, 4(L) if ULB is at 0, 5(B) if UBR is at 0!
    uint8_t r0 = fc.stickers[9];
    uint8_t c_auf = (r0 == 1) ? 0 : (r0 == 2 ? 1 : (r0 == 4 ? 2 : 3));

    // 3. 6 L6E edges
    std::array<uint8_t, 6> ep{};
    std::array<uint8_t, 6> eo{};
    for (int i = 0; i < 6; ++i) {
        uint8_t a = fc.stickers[kL6EFacelets[i][0]];
        uint8_t b = fc.stickers[kL6EFacelets[i][1]];
        for (uint8_t p = 0; p < 6; ++p) {
            if (kL6EColors[p][0] == a && kL6EColors[p][1] == b) {
                ep[i] = p;
                eo[i] = 0;
                break;
            }
            if (kL6EColors[p][0] == b && kL6EColors[p][1] == a) {
                ep[i] = p;
                eo[i] = 1;
                break;
            }
        }
    }
    static constexpr std::array<uint16_t, 6> kFact6 = {120, 24, 6, 2, 1, 1};
    uint32_t perm_rank = 0;
    for (int i = 0; i < 6; ++i) {
        uint32_t smaller = 0;
        for (int j = i + 1; j < 6; ++j) {
            if (ep[j] < ep[i]) ++smaller;
        }
        perm_rank += smaller * kFact6[i];
    }
    uint32_t eo_rank = 0;
    for (int i = 0; i < 5; ++i) {
        eo_rank = (eo_rank << 1) | eo[i];
    }
    return (((static_cast<uint32_t>(m_phase) * 4u + c_auf) * 720u + perm_rank) * 32u) + eo_rank;
}

const RouxTables& get_roux_tables() {
    static RouxTables tbl;
    static std::once_flag flag;
    std::call_once(flag, []() {
        tbl.fb_c_pdb.fill(255);
        {
            std::vector<std::pair<CubieCube, uint8_t>> q;
            CubieCube s = CubieCube::solved();
            tbl.fb_c_pdb[encode_fb_corners(s)] = 0;
            q.push_back({s, 0});
            size_t h = 0;
            while (h < q.size()) {
                auto [cur, d] = q[h++];
                if (d >= 7) continue;
                for (Move m : kOuterMoves) {
                    CubieCube nxt = cur.multiplied(CubieCube::move_cube(m));
                    uint16_t k = encode_fb_corners(nxt);
                    if (tbl.fb_c_pdb[k] == 255) {
                        tbl.fb_c_pdb[k] = static_cast<uint8_t>(d + 1);
                        q.push_back({nxt, static_cast<uint8_t>(d + 1)});
                    }
                }
            }
        }

        tbl.fb_e_pdb.assign(1728u * 8u, 255);
        {
            std::vector<std::pair<CubieCube, uint8_t>> q;
            CubieCube s = CubieCube::solved();
            tbl.fb_e_pdb[encode_fb_edges(s)] = 0;
            q.push_back({s, 0});
            size_t h = 0;
            while (h < q.size()) {
                auto [cur, d] = q[h++];
                if (d >= 8) continue;
                for (Move m : kOuterMoves) {
                    CubieCube nxt = cur.multiplied(CubieCube::move_cube(m));
                    uint32_t k = encode_fb_edges(nxt);
                    if (tbl.fb_e_pdb[k] == 255) {
                        tbl.fb_e_pdb[k] = static_cast<uint8_t>(d + 1);
                        q.push_back({nxt, static_cast<uint8_t>(d + 1)});
                    }
                }
            }
        }

        tbl.sb_sq_pdb.assign(23328u, 255);
        {
            std::vector<std::pair<FaceletCube, uint8_t>> q;
            q.reserve(23328u);
            // Goal states: DR, FR, DFR solved regardless of M-center phase (apply M^k to solved!)
            for (int mp = 0; mp < 4; ++mp) {
                FaceletCube s = FaceletCube::solved();
                for (int k = 0; k < mp; ++k) s.apply_move(Move::M);
                uint32_t k0 = encode_sb_sq(s);
                if (tbl.sb_sq_pdb[k0] == 255) {
                    tbl.sb_sq_pdb[k0] = 0;
                    q.push_back({s, 0});
                }
            }
            size_t h = 0;
            while (h < q.size()) {
                auto [cur, d] = q[h++];
                for (Move m : kSBMoves) {
                    FaceletCube nxt = cur;
                    nxt.apply_move(m);
                    uint32_t k = encode_sb_sq(nxt);
                    if (tbl.sb_sq_pdb[k] == 255) {
                        tbl.sb_sq_pdb[k] = static_cast<uint8_t>(d + 1);
                        q.push_back({nxt, static_cast<uint8_t>(d + 1)});
                    }
                }
            }
        }

        tbl.sb_bk_pdb.assign(1296u, 255);
        {
            std::vector<std::pair<FaceletCube, uint8_t>> q;
            q.reserve(1296u);
            for (int mp = 0; mp < 4; ++mp) {
                FaceletCube s = FaceletCube::solved();
                for (int k = 0; k < mp; ++k) s.apply_move(Move::M);
                uint32_t k0 = encode_sb_bk(s);
                if (tbl.sb_bk_pdb[k0] == 255) {
                    tbl.sb_bk_pdb[k0] = 0;
                    q.push_back({s, 0});
                }
            }
            size_t h = 0;
            while (h < q.size()) {
                auto [cur, d] = q[h++];
                for (Move m : kSBMoves) {
                    FaceletCube nxt = cur;
                    nxt.apply_move(m);
                    uint32_t k = encode_sb_bk(nxt);
                    if (tbl.sb_bk_pdb[k] == 255) {
                        tbl.sb_bk_pdb[k] = static_cast<uint8_t>(d + 1);
                        q.push_back({nxt, static_cast<uint8_t>(d + 1)});
                    }
                }
            }
        }

        tbl.lse_dist.assign(368640u, 255);
        {
            std::vector<std::pair<FaceletCube, uint8_t>> q;
            q.reserve(184320u);
            FaceletCube s = FaceletCube::solved();
            tbl.lse_dist[encode_lse(s)] = 0;
            q.push_back({s, 0});
            size_t h = 0;
            while (h < q.size()) {
                auto [cur, d] = q[h++];
                for (Move m : kLSEMoves) {
                    FaceletCube nxt = cur;
                    nxt.apply_move(m);
                    uint32_t k = encode_lse(nxt);
                    if (tbl.lse_dist[k] == 255) {
                        tbl.lse_dist[k] = static_cast<uint8_t>(d + 1);
                        q.push_back({nxt, static_cast<uint8_t>(d + 1)});
                    }
                }
            }
        }
    });
    return tbl;
}

// Check if SB pair 1 (DR + DFR + FR) or full SB is solved on FaceletCube (ignoring M-slice centers!)
bool is_fb_and_sb_base_pair_on_facelet(const FaceletCube& fc) noexcept {
    // Check FB (D0, D3, D6, F6, L6, L7, L8, B8, F3, L5, B5, L3, L4)
    if (fc.stickers[40] != 4 || fc.stickers[13] != 1) return false; // L4==4, R4==1
    // FB corners DLF(27,44,24), DBL(33,53,42) and edges DL(30,43), FL(21,41), BL(50,39)
    if (fc.stickers[27] != 3 || fc.stickers[44] != 4 || fc.stickers[24] != 2) return false;
    if (fc.stickers[33] != 3 || fc.stickers[53] != 5 || fc.stickers[42] != 4) return false;
    if (fc.stickers[30] != 3 || fc.stickers[43] != 4) return false;
    if (fc.stickers[21] != 2 || fc.stickers[41] != 4) return false;
    if (fc.stickers[50] != 5 || fc.stickers[39] != 4) return false;

    // SB square: DR(32,16), DFR(29,26,15), FR(23,12)
    return fc.stickers[32] == 3 && fc.stickers[16] == 1 &&
           fc.stickers[29] == 3 && fc.stickers[26] == 2 && fc.stickers[15] == 1 &&
           fc.stickers[23] == 2 && fc.stickers[12] == 1;
}

bool is_sb_full_on_facelet(const FaceletCube& fc) noexcept {
    if (!is_fb_and_sb_base_pair_on_facelet(fc)) return false;
    // Back pair: DRB(35,17,51), BR(48,14)
    return fc.stickers[35] == 3 && fc.stickers[17] == 1 && fc.stickers[51] == 5 &&
           fc.stickers[48] == 5 && fc.stickers[14] == 1;
}

bool abort_check(uint64_t& nodes, uint64_t max_nodes,
                 const std::atomic<bool>* cancel_flag,
                 std::chrono::steady_clock::time_point deadline) noexcept {
    if (++nodes > max_nodes) return true;
    if ((nodes & 0x3FFu) == 0u) {
        if (cancel_flag && cancel_flag->load(std::memory_order_relaxed)) return true;
        if (std::chrono::steady_clock::now() >= deadline) return true;
    }
    return false;
}

std::optional<std::vector<Move>> solve_fb(
    const RouxTables& tbl,
    const CubieCube& start,
    const std::atomic<bool>* cancel_flag,
    std::chrono::steady_clock::time_point deadline) {
    if (start.is_roux_fb_solved()) return std::vector<Move>{};

    auto h_fn = [&](const CubieCube& cc) -> int {
        uint8_t hc = tbl.fb_c_pdb[encode_fb_corners(cc)];
        uint8_t he = tbl.fb_e_pdb[encode_fb_edges(cc)];
        return std::max(hc == 255 ? 8 : static_cast<int>(hc),
                        he == 255 ? 9 : static_cast<int>(he));
    };

    uint64_t nodes = 0;
    bool aborted = false;
    std::vector<Move> path;
    auto dfs = [&](auto& self, const CubieCube& cc, int d, int bound, uint8_t lf) -> bool {
        if (abort_check(nodes, 180000ULL, cancel_flag, deadline)) {
            aborted = true;
            return false;
        }
        if (d + h_fn(cc) > bound) return false;
        if (cc.is_roux_fb_solved()) return true;
        if (d == bound) return false;
        for (Move m : kOuterMoves) {
            uint8_t f = move_base(m);
            if (f == lf) continue;
            if (lf < 6 && (f % 3) == (lf % 3) && f < lf) continue;
            path.push_back(m);
            if (self(self, cc.multiplied(CubieCube::move_cube(m)), d + 1, bound, f)) return true;
            path.pop_back();
            if (aborted) return false;
        }
        return false;
    };

    for (int b = h_fn(start); b <= 9; ++b) {
        path.clear();
        if (dfs(dfs, start, 0, b, 255)) return path;
        if (aborted) break;
    }
    return std::nullopt;
}

// Solves Second Block in two fast <R, r, U, M> stages (DR+DFR+FR square, then BR+DRB pair, then M-center align)
std::optional<std::vector<Move>> solve_sb(
    const RouxTables& tbl,
    const FaceletCube& start,
    const std::atomic<bool>* cancel_flag,
    std::chrono::steady_clock::time_point deadline) {

    std::vector<Move> total;
    FaceletCube fc = start;

    auto search_sb_goal = [&](auto&& goal_fn, auto&& h_fn, int max_d, uint64_t max_nodes) -> std::optional<std::vector<Move>> {
        if (goal_fn(fc)) return std::vector<Move>{};
        uint64_t nodes = 0;
        bool aborted = false;
        std::vector<Move> path;
        auto dfs = [&](auto& self, const FaceletCube& cur, int d, int bound, uint8_t last_base) -> bool {
            if (abort_check(nodes, max_nodes, cancel_flag, deadline)) {
                aborted = true;
                return false;
            }
            if (d + h_fn(cur) > bound) return false;
            if (goal_fn(cur)) return true;
            if (d == bound) return false;
            for (Move m : kSBMoves) {
                uint8_t b = move_base(m);
                if (b == last_base) continue;
                if (last_base != 255 && move_axis(m) == 1 &&
                    ((last_base == 9 && b == 1) || (last_base == 6 && (b == 1 || b == 9)))) {
                    continue;
                }
                FaceletCube nxt = cur;
                nxt.apply_move(m);
                path.push_back(m);
                if (self(self, nxt, d + 1, bound, b)) return true;
                path.pop_back();
                if (aborted) return false;
            }
            return false;
        };
        int h0 = h_fn(fc);
        for (int bound = std::max(1, h0); bound <= max_d; ++bound) {
            path.clear();
            if (dfs(dfs, fc, 0, bound, 255)) return path;
            if (aborted) break;
        }
        return std::nullopt;
    };

    // Sub-step 2a: DR + DFR + FR square
    if (!is_fb_and_sb_base_pair_on_facelet(fc)) {
        auto h_sq = [&](const FaceletCube& c) -> int {
            uint8_t d = tbl.sb_sq_pdb[encode_sb_sq(c)];
            return (d == 255) ? 9 : static_cast<int>(d);
        };
        auto p1 = search_sb_goal(is_fb_and_sb_base_pair_on_facelet, h_sq, 12, 300000ULL);
        if (!p1) return std::nullopt;
        fc.apply_sequence(*p1);
        total.insert(total.end(), p1->begin(), p1->end());
    }

    // Sub-step 2b: Back slot (BR + DRB)
    if (!is_sb_full_on_facelet(fc)) {
        auto h_bk = [&](const FaceletCube& c) -> int {
            uint8_t d1 = tbl.sb_sq_pdb[encode_sb_sq(c)];
            uint8_t d2 = tbl.sb_bk_pdb[encode_sb_bk(c)];
            int h1 = (d1 == 255) ? 9 : static_cast<int>(d1);
            int h2 = (d2 == 255) ? 7 : static_cast<int>(d2);
            return std::max(h1, h2);
        };
        auto p2 = search_sb_goal(is_sb_full_on_facelet, h_bk, 12, 300000ULL);
        if (!p2) return std::nullopt;
        fc.apply_sequence(*p2);
        total.insert(total.end(), p2->begin(), p2->end());
    }

    // Sub-step 2c: Align M-slice centers (U4==0, F4==2) via 0..1 M turn so CMLL matches CubieCube cleanly
    if (fc.stickers[4] != 0 || fc.stickers[22] != 2) {
        for (Move mm : {Move::M, Move::M2, Move::Mp}) {
            FaceletCube probe = fc;
            probe.apply_move(mm);
            if (probe.stickers[4] == 0 && probe.stickers[22] == 2) {
                fc = probe;
                total.push_back(mm);
                break;
            }
        }
    }

    return cancel_adjacent_moves(total);
}

std::optional<std::vector<Move>> solve_lse(
    const RouxTables& tbl,
    const FaceletCube& start) {
    FaceletCube fc = start;
    std::vector<Move> moves;
    int guard = 0;
    while (!fc.is_solved() && guard++ < 20) {
        uint8_t cur_d = tbl.lse_dist[encode_lse(fc)];
        if (cur_d == 0) break;
        if (cur_d == 255) return std::nullopt;

        bool stepped = false;
        for (Move m : kLSEMoves) {
            FaceletCube nxt = fc;
            nxt.apply_move(m);
            uint8_t nd = tbl.lse_dist[encode_lse(nxt)];
            if (nd < cur_d) {
                fc = nxt;
                moves.push_back(m);
                stepped = true;
                break;
            }
        }
        if (!stepped) return std::nullopt;
    }
    return fc.is_solved() ? std::optional<std::vector<Move>>(cancel_adjacent_moves(moves)) : std::nullopt;
}

SolveResult solve_roux_for_orientation(
    const FaceletCube& input_fc,
    uint8_t ori,
    const AlgDatabase& db,
    const std::atomic<bool>* cancel_flag,
    std::chrono::steady_clock::time_point deadline) {

    SolveResult res;
    res.cross_face = CubeSymmetry::d_face_in_user_frame(ori);
    const auto& tbl = get_roux_tables();

    FaceletCube fc = input_fc;
    const auto& rot_moves = CubeSymmetry::orientation_rotations(ori);
    if (!rot_moves.empty()) {
        fc.apply_sequence(rot_moves);
        SolveStage st;
        st.name = "Định hướng";
        st.detail_vi = "Xoay khối về hướng giải Roux";
        st.moves = rot_moves;
        st.goal_type = StageGoalType::Orientation;
        res.stages.push_back(std::move(st));
    }

    // Normalize sticker colors to canonical U=0, R=1, F=2, D=3, L=4, B=5 inside FaceletCube
    auto cc_init = CubieCube::from_facelet(fc);
    if (!cc_init) return res;
    FaceletCube canon_fc = fc.canonicalized_by_centers();
    CubieCube cc = *cc_init;

    if (cc.is_solved()) {
        res.success = true;
        res.verified = true;
        return res;
    }

    // 1. First Block
    if (!cc.is_roux_fb_solved()) {
        auto fb = solve_fb(tbl, cc, cancel_flag, deadline);
        if (!fb) return res;
        *fb = cancel_adjacent_moves(*fb);
        canon_fc.apply_sequence(*fb);
        auto next_cc = CubieCube::from_facelet(canon_fc);
        if (!next_cc) return res;
        cc = *next_cc;

        SolveStage st;
        st.name = "First Block";
        st.detail_vi = "Hoàn thành khối 1×2×3 bên trái (L)";
        st.moves = std::move(*fb);
        st.goal_type = StageGoalType::RouxFB;
        st.htm = ErgoScorer::score(st.moves).htm;
        res.stages.push_back(std::move(st));
    }

    // 2. Second Block
    if (!cc.is_roux_sb_solved()) {
        auto sb = solve_sb(tbl, canon_fc, cancel_flag, deadline);
        if (!sb) return res;
        canon_fc.apply_sequence(*sb);
        auto next_cc = CubieCube::from_facelet(canon_fc);
        if (!next_cc || !next_cc->is_roux_sb_solved()) return res;
        cc = *next_cc;

        SolveStage st;
        st.name = "Second Block";
        st.detail_vi = "Hoàn thành khối 1×2×3 bên phải (R)";
        st.moves = std::move(*sb);
        st.goal_type = StageGoalType::RouxSB;
        st.htm = ErgoScorer::score(st.moves).htm;
        res.stages.push_back(std::move(st));
    }

    // 3. CMLL
    if (!cc.is_roux_cmll_solved_up_to_auf()) {
        auto cmll = db.lookup_3x3(SubsetId::CMLL, cc);
        if (!cmll) return res;
        canon_fc.apply_sequence(cmll->moves);
        auto next_cc = CubieCube::from_facelet(canon_fc);
        if (!next_cc || !next_cc->is_roux_cmll_solved_up_to_auf()) return res;
        cc = *next_cc;

        SolveStage st;
        st.name = "CMLL";
        st.detail_vi = "Định hướng và hoán vị 4 góc mặt trên";
        st.moves = std::move(cmll->moves);
        st.goal_type = StageGoalType::RouxCMLL;
        st.htm = ErgoScorer::score(st.moves).htm;
        res.stages.push_back(std::move(st));
    }

    // 4. LSE / L6E
    if (!canon_fc.is_solved()) {
        auto lse = solve_lse(tbl, canon_fc);
        if (!lse) return res;
        canon_fc.apply_sequence(*lse);
        if (!canon_fc.is_solved()) return res;

        SolveStage st;
        st.name = "LSE / L6E";
        st.detail_vi = "Giải 6 cạnh cuối bằng trục M và U";
        st.moves = std::move(*lse);
        st.goal_type = StageGoalType::CubeSolved;
        st.htm = ErgoScorer::score(st.moves).htm;
        res.stages.push_back(std::move(st));
    }

    for (const auto& st : res.stages) {
        res.all_moves.insert(res.all_moves.end(), st.moves.begin(), st.moves.end());
    }
    auto sc = ErgoScorer::score(res.all_moves);
    res.total_htm = sc.htm;
    res.total_qtm = sc.qtm;
    res.ergo_cost_x100 = sc.cost_x100;
    res.success = true;
    res.verified = SolutionVerifier::verify_3x3(input_fc, res);
    if (!res.verified) res.success = false;
    return res;
}

} // namespace

void RouxSolver::warm_up() {
    (void)get_roux_tables();
}

SolveResult RouxSolver::solve(
    const FaceletCube& input,
    const AlgDatabase& db,
    const SolveOptions& opts,
    const std::atomic<bool>* cancel_flag) {

    warm_up();
    auto t0 = std::chrono::steady_clock::now();
    if (!CubieCube::from_facelet(input)) {
        SolveResult err;
        CubeDiagnostic d;
        (void)CubieCube::from_facelet(input, &d);
        err.error_vi = d.message_vi.empty() ? "Trạng thái khối Rubik không hợp lệ." : d.message_vi;
        return err;
    }

    if (input.is_solved()) {
        SolveResult done;
        done.success = true;
        done.verified = true;
        return done;
    }

    auto all_oris = CubeSymmetry::six_cross_orientations();
    std::vector<uint8_t> cand_oris;
    if (opts.color_neutrality == ColorNeutrality::FixedWhiteD) {
        cand_oris.push_back(0);
    } else if (opts.color_neutrality == ColorNeutrality::WhiteYellow) {
        cand_oris.push_back(0);
        for (uint8_t o : all_oris) {
            if (o != 0 && CubeSymmetry::d_face_in_user_frame(o) == input.stickers[4]) {
                cand_oris.push_back(o);
                break;
            }
        }
    } else {
        cand_oris.assign(all_oris.begin(), all_oris.end());
    }

    int budget = std::max(50, opts.time_budget_ms);
    auto overall_deadline = t0 + std::chrono::milliseconds(budget);

    SolveResult best;
    for (size_t i = 0; i < cand_oris.size(); ++i) {
        if (cancel_flag && cancel_flag->load(std::memory_order_relaxed)) {
            best.cancelled = true;
            best.success = false;
            return best;
        }
        if (i > 0 && std::chrono::steady_clock::now() >= overall_deadline) break;
        auto per_ori_deadline = std::min(
            overall_deadline,
            std::chrono::steady_clock::now() + std::chrono::milliseconds(std::max(30, budget / static_cast<int>(cand_oris.size()))));

        SolveResult cand = solve_roux_for_orientation(input, cand_oris[i], db, cancel_flag, per_ori_deadline);
        if (cand.cancelled) {
            cand.success = false;
            return cand;
        }
        if (cand.success && cand.verified) {
            if (!best.success || cand.ergo_cost_x100 < best.ergo_cost_x100) {
                best = std::move(cand);
            }
        }
    }

    if (!best.success && !(cancel_flag && cancel_flag->load(std::memory_order_relaxed))) {
        auto fallback_dl = std::chrono::steady_clock::now() + std::chrono::milliseconds(std::max(300, budget));
        SolveResult cand = solve_roux_for_orientation(input, cand_oris[0], db, cancel_flag, fallback_dl);
        if (cand.success && cand.verified) best = std::move(cand);
    }

    if (!best.success) {
        best.error_vi = "Không tìm thấy lời giải Roux trong giới hạn thời gian.";
    }
    auto t1 = std::chrono::steady_clock::now();
    best.solve_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    return best;
}

} // namespace cubelab
