#include "Solver/KociembaSolver.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <mutex>
#include <queue>

namespace cubelab {

namespace {

// Phase 2 allowed moves: U, U2, U', R2, F2, D, D2, D', L2, B2
constexpr std::array<uint8_t, 10> kP2Moves = {
    0, 1, 2,   // U, U2, U'
    4,         // R2
    7,         // F2
    9, 10, 11, // D, D2, D'
    13,        // L2
    16         // B2
};

constexpr std::array<uint8_t, 18> kMoveFace = {
    0, 0, 0, 1, 1, 1, 2, 2, 2, 3, 3, 3, 4, 4, 4, 5, 5, 5
};

struct KociembaTables {
    std::vector<uint16_t> twist_move;   // 2187 * 18
    std::vector<uint16_t> flip_move;    // 2048 * 18
    std::vector<uint16_t> slice_move;   // 495 * 18

    std::vector<uint8_t> prun_slice_twist; // 495 * 2187
    std::vector<uint8_t> prun_slice_flip;  // 495 * 2048

    std::vector<uint16_t> cp_move;      // 40320 * 10
    std::vector<uint16_t> ud_ep_move;   // 40320 * 10
    std::array<uint8_t, 24 * 10> sp_move{};

    std::vector<uint8_t> prun_sp_cp;    // 24 * 40320
    std::vector<uint8_t> prun_sp_udep;  // 24 * 40320
};

void build_tables(KociembaTables& t) {
    // Cache outer move cubes
    std::array<CubieCube, 18> mv;
    for (uint8_t m = 0; m < 18; ++m) {
        mv[m] = CubieCube::move_cube(static_cast<Move>(m));
    }

    // 1. Phase 1 move tables
    t.twist_move.resize(2187u * 18u);
    {
        CubieCube c;
        for (uint16_t i = 0; i < 2187; ++i) {
            c.set_twist(i);
            for (uint8_t m = 0; m < 18; ++m) {
                CubieCube next;
                for (int k = 0; k < 8; ++k) {
                    next.co[k] = static_cast<uint8_t>((c.co[mv[m].cp[k]] + mv[m].co[k]) % 3);
                }
                t.twist_move[static_cast<size_t>(i) * 18u + m] = next.twist();
            }
        }
    }

    t.flip_move.resize(2048u * 18u);
    {
        CubieCube c;
        for (uint16_t i = 0; i < 2048; ++i) {
            c.set_flip(i);
            for (uint8_t m = 0; m < 18; ++m) {
                CubieCube next;
                for (int k = 0; k < 12; ++k) {
                    next.eo[k] = static_cast<uint8_t>(c.eo[mv[m].ep[k]] ^ mv[m].eo[k]);
                }
                t.flip_move[static_cast<size_t>(i) * 18u + m] = next.flip();
            }
        }
    }

    t.slice_move.resize(495u * 18u);
    {
        CubieCube c;
        for (uint16_t i = 0; i < 495; ++i) {
            c.set_ud_slice(i);
            for (uint8_t m = 0; m < 18; ++m) {
                CubieCube next;
                for (int k = 0; k < 12; ++k) {
                    next.ep[k] = c.ep[mv[m].ep[k]];
                }
                t.slice_move[static_cast<size_t>(i) * 18u + m] = next.ud_slice();
            }
        }
    }

    // 2. Phase 1 pruning tables (BFS from 0)
    t.prun_slice_twist.assign(495u * 2187u, 255);
    {
        std::vector<uint32_t> q;
        q.reserve(495u * 2187u);
        t.prun_slice_twist[0] = 0;
        q.push_back(0);
        size_t head = 0;
        while (head < q.size()) {
            uint32_t cur = q[head++];
            uint8_t d = t.prun_slice_twist[cur];
            uint16_t s = static_cast<uint16_t>(cur / 2187u);
            uint16_t tw = static_cast<uint16_t>(cur % 2187u);
            for (uint8_t m = 0; m < 18; ++m) {
                uint16_t ns = t.slice_move[static_cast<size_t>(s) * 18u + m];
                uint16_t ntw = t.twist_move[static_cast<size_t>(tw) * 18u + m];
                uint32_t nxt = static_cast<uint32_t>(ns) * 2187u + ntw;
                if (t.prun_slice_twist[nxt] == 255) {
                    t.prun_slice_twist[nxt] = static_cast<uint8_t>(d + 1);
                    q.push_back(nxt);
                }
            }
        }
    }

    t.prun_slice_flip.assign(495u * 2048u, 255);
    {
        std::vector<uint32_t> q;
        q.reserve(495u * 2048u);
        t.prun_slice_flip[0] = 0;
        q.push_back(0);
        size_t head = 0;
        while (head < q.size()) {
            uint32_t cur = q[head++];
            uint8_t d = t.prun_slice_flip[cur];
            uint16_t s = static_cast<uint16_t>(cur / 2048u);
            uint16_t fl = static_cast<uint16_t>(cur % 2048u);
            for (uint8_t m = 0; m < 18; ++m) {
                uint16_t ns = t.slice_move[static_cast<size_t>(s) * 18u + m];
                uint16_t nfl = t.flip_move[static_cast<size_t>(fl) * 18u + m];
                uint32_t nxt = static_cast<uint32_t>(ns) * 2048u + nfl;
                if (t.prun_slice_flip[nxt] == 255) {
                    t.prun_slice_flip[nxt] = static_cast<uint8_t>(d + 1);
                    q.push_back(nxt);
                }
            }
        }
    }

    // 3. Phase 2 move tables
    t.cp_move.resize(40320u * 10u);
    {
        CubieCube c;
        for (uint16_t i = 0; i < 40320; ++i) {
            c.set_corner_perm(i);
            for (uint8_t mi = 0; mi < 10; ++mi) {
                const auto& m = mv[kP2Moves[mi]];
                CubieCube next;
                for (int k = 0; k < 8; ++k) next.cp[k] = c.cp[m.cp[k]];
                t.cp_move[static_cast<size_t>(i) * 10u + mi] = next.corner_perm();
            }
        }
    }

    t.ud_ep_move.resize(40320u * 10u);
    {
        CubieCube c;
        for (uint16_t i = 0; i < 40320; ++i) {
            c.set_ud_edge_perm(i);
            for (uint8_t mi = 0; mi < 10; ++mi) {
                const auto& m = mv[kP2Moves[mi]];
                CubieCube next;
                for (int k = 0; k < 8; ++k) next.ep[k] = c.ep[m.ep[k]];
                t.ud_ep_move[static_cast<size_t>(i) * 10u + mi] = next.ud_edge_perm();
            }
        }
    }

    {
        CubieCube c;
        for (uint8_t i = 0; i < 24; ++i) {
            c.set_slice_perm(i);
            for (uint8_t mi = 0; mi < 10; ++mi) {
                const auto& m = mv[kP2Moves[mi]];
                CubieCube next;
                for (int k = 8; k < 12; ++k) next.ep[k] = c.ep[m.ep[k]];
                t.sp_move[static_cast<size_t>(i) * 10u + mi] = next.slice_perm();
            }
        }
    }

    // 4. Phase 2 pruning tables
    t.prun_sp_cp.assign(24u * 40320u, 255);
    {
        std::vector<uint32_t> q;
        q.reserve(24u * 40320u);
        t.prun_sp_cp[0] = 0;
        q.push_back(0);
        size_t head = 0;
        while (head < q.size()) {
            uint32_t cur = q[head++];
            uint8_t d = t.prun_sp_cp[cur];
            uint8_t sp = static_cast<uint8_t>(cur / 40320u);
            uint16_t cp = static_cast<uint16_t>(cur % 40320u);
            for (uint8_t mi = 0; mi < 10; ++mi) {
                uint8_t nsp = t.sp_move[static_cast<size_t>(sp) * 10u + mi];
                uint16_t ncp = t.cp_move[static_cast<size_t>(cp) * 10u + mi];
                uint32_t nxt = static_cast<uint32_t>(nsp) * 40320u + ncp;
                if (t.prun_sp_cp[nxt] == 255) {
                    t.prun_sp_cp[nxt] = static_cast<uint8_t>(d + 1);
                    q.push_back(nxt);
                }
            }
        }
    }

    t.prun_sp_udep.assign(24u * 40320u, 255);
    {
        std::vector<uint32_t> q;
        q.reserve(24u * 40320u);
        t.prun_sp_udep[0] = 0;
        q.push_back(0);
        size_t head = 0;
        while (head < q.size()) {
            uint32_t cur = q[head++];
            uint8_t d = t.prun_sp_udep[cur];
            uint8_t sp = static_cast<uint8_t>(cur / 40320u);
            uint16_t ep = static_cast<uint16_t>(cur % 40320u);
            for (uint8_t mi = 0; mi < 10; ++mi) {
                uint8_t nsp = t.sp_move[static_cast<size_t>(sp) * 10u + mi];
                uint16_t nep = t.ud_ep_move[static_cast<size_t>(ep) * 10u + mi];
                uint32_t nxt = static_cast<uint32_t>(nsp) * 40320u + nep;
                if (t.prun_sp_udep[nxt] == 255) {
                    t.prun_sp_udep[nxt] = static_cast<uint8_t>(d + 1);
                    q.push_back(nxt);
                }
            }
        }
    }
}

const KociembaTables& get_tables() {
    static KociembaTables tables;
    static std::once_flag flag;
    std::call_once(flag, []() { build_tables(tables); });
    return tables;
}

struct SearchCtx {
    const KociembaTables& tbl;
    const CubieCube& start;
    const std::atomic<bool>* cancel_flag;
    std::chrono::steady_clock::time_point deadline;
    bool stop_at_first = false;
    std::chrono::steady_clock::time_point tighten_deadline{};
    bool found_any = false;
    uint64_t nodes = 0;
    bool aborted = false;

    int best_len = 999;
    std::vector<Move> best_moves;
    std::array<uint8_t, 32> p1_moves{};
    std::array<uint8_t, 32> p2_moves{};

    bool check_abort() noexcept {
        if ((++nodes & 0x3FFu) == 0u) {
            if (cancel_flag && cancel_flag->load(std::memory_order_relaxed)) {
                aborted = true;
                return true;
            }
            auto now = std::chrono::steady_clock::now();
            if (now >= deadline || (found_any && now >= tighten_deadline)) {
                aborted = true;
                return true;
            }
        }
        return aborted;
    }

    bool search_p2(uint16_t cp, uint16_t ep, uint8_t sp, int depth, int max_d, uint8_t last_face,
                   uint64_t& p2_nodes, uint64_t max_p2_nodes) {
        if (check_abort() || ++p2_nodes > max_p2_nodes) return false;
        uint8_t h1 = tbl.prun_sp_cp[static_cast<size_t>(sp) * 40320u + cp];
        uint8_t h2 = tbl.prun_sp_udep[static_cast<size_t>(sp) * 40320u + ep];
        uint8_t h = std::max(h1, h2);
        if (depth + h > max_d) return false;
        if (h == 0) {
            return cp == 0 && ep == 0 && sp == 0;
        }
        for (uint8_t mi = 0; mi < 10; ++mi) {
            uint8_t real_m = kP2Moves[mi];
            uint8_t f = kMoveFace[real_m];
            if (f == last_face) continue;
            if (depth > 0 && last_face < 6 && (f % 3) == (last_face % 3) && f < last_face) continue;
            p2_moves[depth] = real_m;
            if (search_p2(
                    tbl.cp_move[static_cast<size_t>(cp) * 10u + mi],
                    tbl.ud_ep_move[static_cast<size_t>(ep) * 10u + mi],
                    tbl.sp_move[static_cast<size_t>(sp) * 10u + mi],
                    depth + 1, max_d, f, p2_nodes, max_p2_nodes)) {
                return true;
            }
            if (aborted || p2_nodes > max_p2_nodes) return false;
        }
        return false;
    }

    void search_p1(uint16_t tw, uint16_t fl, uint16_t sl, int depth, int max_p1, uint8_t last_face) {
        if (aborted || check_abort()) return;
        uint8_t h1 = tbl.prun_slice_twist[static_cast<size_t>(sl) * 2187u + tw];
        uint8_t h2 = tbl.prun_slice_flip[static_cast<size_t>(sl) * 2048u + fl];
        uint8_t h = std::max(h1, h2);
        if (depth + h > max_p1) return;

        if (depth == max_p1) {
            if (h != 0) return;
            // Reconstruct cube after P1 moves
            CubieCube c = start;
            for (int i = 0; i < depth; ++i) {
                c.apply_outer_move(static_cast<Move>(p1_moves[i]));
            }
            uint16_t cp = c.corner_perm();
            uint16_t ep = c.ud_edge_perm();
            uint8_t sp = c.slice_perm();
            int max_p2 = best_len - depth - 1;
            const uint64_t max_p2_nodes = (depth <= 3) ? 3000ULL : (stop_at_first ? 15000ULL : 50000ULL);
            if (depth <= 3) max_p2 = std::min(max_p2, 12);
            if (max_p2 < 0) return;
            uint8_t p2_min = std::max(
                tbl.prun_sp_cp[static_cast<size_t>(sp) * 40320u + cp],
                tbl.prun_sp_udep[static_cast<size_t>(sp) * 40320u + ep]);
            if (p2_min > max_p2) return;

            // Avoid redundant move on same face at P1->P2 boundary unless needed
            uint8_t p1_last = (depth > 0) ? kMoveFace[p1_moves[depth - 1]] : 255;
            for (int d2 = p2_min; d2 <= max_p2; ++d2) {
                uint64_t p2_nodes = 0;
                if (search_p2(cp, ep, sp, 0, d2, p1_last, p2_nodes, max_p2_nodes)) {
                    best_len = depth + d2;
                    best_moves.clear();
                    best_moves.reserve(static_cast<size_t>(best_len));
                    for (int i = 0; i < depth; ++i) best_moves.push_back(static_cast<Move>(p1_moves[i]));
                    for (int i = 0; i < d2; ++i) best_moves.push_back(static_cast<Move>(p2_moves[i]));
                    if (!found_any) {
                        found_any = true;
                        tighten_deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(6);
                    }
                    if (stop_at_first || best_len <= 1 || (d2 == 0 && best_len <= 19)) {
                        aborted = true;
                    }
                    break;
                }
                if (aborted || p2_nodes > max_p2_nodes) break;
            }
            return;
        }

        for (uint8_t m = 0; m < 18; ++m) {
            uint8_t f = kMoveFace[m];
            if (f == last_face) continue;
            if (last_face < 6 && (f % 3) == (last_face % 3) && f < last_face) continue;
            p1_moves[depth] = m;
            search_p1(
                tbl.twist_move[static_cast<size_t>(tw) * 18u + m],
                tbl.flip_move[static_cast<size_t>(fl) * 18u + m],
                tbl.slice_move[static_cast<size_t>(sl) * 18u + m],
                depth + 1, max_p1, f);
            if (aborted) return;
        }
    }
};

} // namespace

void KociembaSolver::warm_up() {
    (void)get_tables();
}

std::optional<std::vector<Move>> KociembaSolver::solve(
    const CubieCube& cube,
    int max_depth,
    int time_budget_ms,
    const std::atomic<bool>* cancel_flag) {
    if (!cube.is_valid()) return std::nullopt;
    if (cube.is_solved()) return std::vector<Move>{};

    const auto& tbl = get_tables();
    auto start_time = std::chrono::steady_clock::now();
    auto deadline = start_time + std::chrono::milliseconds(std::max(5, time_budget_ms));

    SearchCtx ctx{tbl, cube, cancel_flag, deadline, (time_budget_ms <= 8), deadline, false, 0, false, 999, {}, {}, {}};
    ctx.best_len = std::min(30, max_depth + 1);

    uint16_t tw = cube.twist();
    uint16_t fl = cube.flip();
    uint16_t sl = cube.ud_slice();
    int p1_min = std::max(
        tbl.prun_slice_twist[static_cast<size_t>(sl) * 2187u + tw],
        tbl.prun_slice_flip[static_cast<size_t>(sl) * 2048u + fl]);

    for (int d1 = p1_min; d1 < ctx.best_len && d1 <= 12; ++d1) {
        ctx.search_p1(tw, fl, sl, 0, d1, 255);
        if (ctx.aborted) break;
        if (ctx.found_any && (ctx.stop_at_first || ctx.best_len <= 19)) break;
        if (ctx.best_len <= max_depth && d1 >= ctx.best_len - 1) break;
        auto now = std::chrono::steady_clock::now();
        if (now >= deadline || (ctx.found_any && now >= ctx.tighten_deadline)) break;
    }

    if (ctx.best_len <= max_depth && !ctx.best_moves.empty()) {
        return cancel_adjacent_moves(ctx.best_moves);
    }
    if (!ctx.best_moves.empty()) {
        return cancel_adjacent_moves(ctx.best_moves);
    }
    return std::nullopt;
}

} // namespace cubelab
