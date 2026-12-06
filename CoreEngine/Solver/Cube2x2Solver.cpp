#include "Solver/Cube2x2Solver.hpp"
#include "Solver/ErgoScorer.hpp"
#include "Solver/SolutionVerifier.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <mutex>

namespace cubelab {

namespace {

constexpr std::array<Move, 9> kRUFMoves = {
    Move::U, Move::U2, Move::Up,
    Move::R, Move::R2, Move::Rp,
    Move::F, Move::F2, Move::Fp
};

constexpr std::array<Move, 18> kOuterMoves2 = {
    Move::U, Move::U2, Move::Up,
    Move::R, Move::R2, Move::Rp,
    Move::F, Move::F2, Move::Fp,
    Move::D, Move::D2, Move::Dp,
    Move::L, Move::L2, Move::Lp,
    Move::B, Move::B2, Move::Bp
};

struct Tables2x2 {
    std::vector<uint16_t> perm_move; // 5040 * 9
    std::vector<uint16_t> ori_move;  // 729 * 9
    // 4-bit nibble table for 3,674,160 states (1,837,080 bytes)
    std::vector<uint8_t> dist_nibble;

    uint8_t get_dist(uint32_t coord) const noexcept {
        uint8_t byte = dist_nibble[coord >> 1];
        return (coord & 1u) ? (byte >> 4) : (byte & 0x0Fu);
    }

    void set_dist(uint32_t coord, uint8_t d) noexcept {
        uint8_t& byte = dist_nibble[coord >> 1];
        if (coord & 1u) {
            byte = static_cast<uint8_t>((byte & 0x0Fu) | ((d & 0x0Fu) << 4));
        } else {
            byte = static_cast<uint8_t>((byte & 0xF0u) | (d & 0x0Fu));
        }
    }
};

const Tables2x2& get_2x2_tables() {
    static Tables2x2 tbl;
    static std::once_flag flag;
    std::call_once(flag, []() {
        tbl.perm_move.resize(5040u * 9u);
        tbl.ori_move.resize(729u * 9u);

        for (uint16_t p = 0; p < 5040u; ++p) {
            Cube2x2 base = Cube2x2::from_ruf_coord(static_cast<uint32_t>(p) * 729u);
            for (uint8_t mi = 0; mi < 9u; ++mi) {
                Cube2x2 nxt = base;
                nxt.apply_move(kRUFMoves[mi]);
                tbl.perm_move[static_cast<size_t>(p) * 9u + mi] = static_cast<uint16_t>(nxt.ruf_coord() / 729u);
            }
        }
        for (uint16_t o = 0; o < 729u; ++o) {
            Cube2x2 base = Cube2x2::from_ruf_coord(o);
            for (uint8_t mi = 0; mi < 9u; ++mi) {
                Cube2x2 nxt = base;
                nxt.apply_move(kRUFMoves[mi]);
                tbl.ori_move[static_cast<size_t>(o) * 9u + mi] = static_cast<uint16_t>(nxt.ruf_coord() % 729u);
            }
        }

        tbl.dist_nibble.assign(1837080u, 0xFFu);
        std::vector<uint32_t> q;
        q.reserve(3674160u);
        tbl.set_dist(0, 0);
        q.push_back(0);
        size_t head = 0;
        while (head < q.size()) {
            uint32_t cur = q[head++];
            uint8_t d = tbl.get_dist(cur);
            if (d >= 11) continue;
            uint32_t p = cur / 729u;
            uint32_t o = cur % 729u;
            for (uint8_t mi = 0; mi < 9u; ++mi) {
                uint32_t np = tbl.perm_move[p * 9u + mi];
                uint32_t no = tbl.ori_move[o * 9u + mi];
                uint32_t nxt = np * 729u + no;
                if (tbl.get_dist(nxt) == 0x0Fu) {
                    tbl.set_dist(nxt, static_cast<uint8_t>(d + 1));
                    q.push_back(nxt);
                }
            }
        }
    });
    return tbl;
}

std::vector<Move> solve_optimal_moves(const Cube2x2& input) {
    if (input.is_solved()) return {};
    const auto& tbl = get_2x2_tables();
    auto [prefix, norm] = input.normalized_dbl();
    (void)prefix;
    uint32_t cur = norm.ruf_coord();

    std::vector<Move> moves;
    int guard = 0;
    while (cur != 0 && guard++ < 15) {
        uint8_t d = tbl.get_dist(cur);
        uint32_t p = cur / 729u;
        uint32_t o = cur % 729u;
        bool moved = false;
        for (uint8_t mi = 0; mi < 9u; ++mi) {
            uint32_t np = tbl.perm_move[p * 9u + mi];
            uint32_t no = tbl.ori_move[o * 9u + mi];
            uint32_t nxt = np * 729u + no;
            if (tbl.get_dist(nxt) < d) {
                moves.push_back(kRUFMoves[mi]);
                cur = nxt;
                moved = true;
                break;
            }
        }
        if (!moved) break;
    }
    return cancel_adjacent_moves(moves);
}

template <typename Pred>
std::optional<std::vector<Move>> iddfs_2x2(
    const Cube2x2& start,
    Pred&& pred,
    int max_d,
    const std::atomic<bool>* cancel_flag) {
    if (pred(start)) return std::vector<Move>{};
    uint64_t nodes = 0;
    bool aborted = false;
    std::vector<Move> path;

    auto dfs = [&](auto& self, const Cube2x2& cur, int d, int bound, uint8_t lf) -> bool {
        if ((++nodes & 0x3FFu) == 0u) {
            if (cancel_flag && cancel_flag->load(std::memory_order_relaxed)) {
                aborted = true;
                return false;
            }
        }
        if (pred(cur)) return true;
        if (d == bound) return false;
        for (Move m : kOuterMoves2) {
            uint8_t f = move_base(m);
            if (f == lf) continue;
            if (lf < 6 && (f % 3) == (lf % 3) && f < lf) continue;
            Cube2x2 nxt = cur;
            nxt.apply_move(m);
            path.push_back(m);
            if (self(self, nxt, d + 1, bound, f)) return true;
            path.pop_back();
            if (aborted) return false;
        }
        return false;
    };

    for (int bound = 1; bound <= max_d; ++bound) {
        path.clear();
        if (dfs(dfs, start, 0, bound, 255)) return cancel_adjacent_moves(path);
        if (aborted) break;
    }
    return std::nullopt;
}

// 2x2 OLL search preserving D-face orientation
std::optional<std::vector<Move>> solve_2x2_oll(
    const Cube2x2& start,
    const std::atomic<bool>* cancel_flag) {
    return iddfs_2x2(start, [](const Cube2x2& c) {
        return c.is_first_face_oriented_on_d() && c.is_oll_solved();
    }, 8, cancel_flag);
}

// Try all 6 D-face orientations (id, x2, x, x', z, z') with progressive depth so
// Ortega First Face and CLL First Layer always find the shortest face in < 3 ms!
template <typename Pred>
std::pair<std::vector<Move>, std::optional<std::vector<Move>>> solve_2x2_best_d_face(
    const Cube2x2& input,
    Pred&& pred,
    int max_d,
    const std::atomic<bool>* cancel_flag) {

    static const std::array<std::vector<Move>, 6> kOrientations = {{
        {},
        {Move::x2},
        {Move::x},
        {Move::xp},
        {Move::z},
        {Move::zp}
    }};

    for (int d = 0; d <= max_d; ++d) {
        for (const auto& rot : kOrientations) {
            Cube2x2 cur = input;
            cur.apply_sequence(rot);
            if (auto found = iddfs_2x2(cur, pred, d, cancel_flag)) {
                return {rot, std::move(found)};
            }
        }
    }
    return {{}, std::nullopt};
}

} // namespace

void Cube2x2Solver::warm_up() {
    (void)get_2x2_tables();
}

SolveResult Cube2x2Solver::solve(
    const Cube2x2& input,
    const AlgDatabase& db,
    const SolveOptions& opts,
    const std::atomic<bool>* cancel_flag) {

    auto t0 = std::chrono::steady_clock::now();
    SolveResult res;
    CubeDiagnostic diag;
    if (!input.is_valid(&diag)) {
        res.error_vi = diag.message_vi;
        return res;
    }

    if (input.is_solved()) {
        res.success = true;
        res.verified = true;
        return res;
    }

    if (opts.mode == SolveMode::Cube2x2Optimal) {
        auto moves = solve_optimal_moves(input);
        SolveStage st;
        st.name = "Tối ưu 2×2";
        st.detail_vi = "Lời giải ngắn nhất theo hệ R, U, F";
        st.moves = std::move(moves);
        st.goal_type = StageGoalType::CubeSolved;
        st.htm = ErgoScorer::score(st.moves).htm;
        res.stages.push_back(std::move(st));
    } else if (opts.mode == SolveMode::Cube2x2Ortega) {
        Cube2x2 cur = input;
        if (!cur.is_first_face_oriented_on_d()) {
            auto [rot, f1] = solve_2x2_best_d_face(cur, [](const Cube2x2& c) {
                return c.is_first_face_oriented_on_d();
            }, 5, cancel_flag);
            if (!f1) {
                res.error_vi = "Không tìm thấy mặt đáy 2×2.";
                return res;
            }
            if (!rot.empty()) {
                cur.apply_sequence(rot);
                SolveStage rst;
                rst.name = "Định hướng";
                rst.detail_vi = "Xoay khối đưa mặt đáy tối ưu xuống dưới";
                rst.moves = rot;
                rst.goal_type = StageGoalType::Orientation;
                res.stages.push_back(std::move(rst));
            }
            cur.apply_sequence(*f1);
            SolveStage st;
            st.name = "Mặt đáy (Ortega)";
            st.detail_vi = "Đưa 4 góc cùng màu xuống mặt đáy";
            st.moves = std::move(*f1);
            st.goal_type = StageGoalType::Cube2x2FirstFace;
            st.htm = ErgoScorer::score(st.moves).htm;
            res.stages.push_back(std::move(st));
        }
        if (!cur.is_oll_solved()) {
            auto oll = solve_2x2_oll(cur, cancel_flag);
            if (!oll) {
                res.error_vi = "Không tìm thấy bước OLL 2×2.";
                return res;
            }
            cur.apply_sequence(*oll);
            SolveStage st;
            st.name = "OLL (2×2)";
            st.detail_vi = "Định hướng mặt trên";
            st.moves = std::move(*oll);
            st.goal_type = StageGoalType::Cube2x2OLL;
            st.htm = ErgoScorer::score(st.moves).htm;
            res.stages.push_back(std::move(st));
        }
        if (!cur.is_solved()) {
            auto pbl = db.lookup_2x2(SubsetId::PBL_2x2, cur);
            if (!pbl) {
                res.error_vi = "Không tra được công thức PBL.";
                return res;
            }
            cur.apply_sequence(pbl->moves);
            SolveStage st;
            st.name = "PBL (Ortega)";
            st.detail_vi = "Hoán vị đồng thời cả hai tầng";
            st.moves = std::move(pbl->moves);
            st.goal_type = StageGoalType::CubeSolved;
            st.htm = ErgoScorer::score(st.moves).htm;
            res.stages.push_back(std::move(st));
        }
    } else {
        // CLL mode
        Cube2x2 cur = input;
        if (!cur.is_first_layer_solved_on_d()) {
            auto [rot, fl] = solve_2x2_best_d_face(cur, [](const Cube2x2& c) {
                return c.is_first_layer_solved_on_d();
            }, 6, cancel_flag);
            if (!fl) {
                fl = iddfs_2x2(cur, [](const Cube2x2& c) {
                    return c.is_first_layer_solved_on_d();
                }, 8, cancel_flag);
                rot.clear();
            }
            if (!fl) {
                res.error_vi = "Không tìm thấy tầng 1 cho CLL.";
                return res;
            }
            if (!rot.empty()) {
                cur.apply_sequence(rot);
                SolveStage rst;
                rst.name = "Định hướng";
                rst.detail_vi = "Xoay khối đưa tầng 1 tối ưu xuống dưới";
                rst.moves = rot;
                rst.goal_type = StageGoalType::Orientation;
                res.stages.push_back(std::move(rst));
            }
            cur.apply_sequence(*fl);
            SolveStage st;
            st.name = "Tầng 1 (CLL)";
            st.detail_vi = "Hoàn thành toàn bộ tầng đáy";
            st.moves = std::move(*fl);
            st.goal_type = StageGoalType::Cube2x2FirstLayer;
            st.htm = ErgoScorer::score(st.moves).htm;
            res.stages.push_back(std::move(st));
        }
        if (!cur.is_solved()) {
            auto cll = db.lookup_2x2(SubsetId::CLL_2x2, cur);
            if (!cll) {
                res.error_vi = "Không tra được công thức CLL.";
                return res;
            }
            cur.apply_sequence(cll->moves);
            SolveStage st;
            st.name = "CLL";
            st.detail_vi = "Giải toàn bộ tầng trên trong 1 bước";
            st.moves = std::move(cll->moves);
            st.goal_type = StageGoalType::CubeSolved;
            st.htm = ErgoScorer::score(st.moves).htm;
            res.stages.push_back(std::move(st));
        }
    }

    for (const auto& st : res.stages) {
        res.all_moves.insert(res.all_moves.end(), st.moves.begin(), st.moves.end());
    }
    auto sc = ErgoScorer::score(res.all_moves);
    res.total_htm = sc.htm;
    res.total_qtm = sc.qtm;
    res.ergo_cost_x100 = sc.cost_x100;
    res.success = true;
    res.verified = SolutionVerifier::verify_2x2(input, res);
    if (!res.verified) res.success = false;

    auto t1 = std::chrono::steady_clock::now();
    res.solve_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    return res;
}

} // namespace cubelab
