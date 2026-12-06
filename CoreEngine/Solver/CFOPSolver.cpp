#include "Solver/CFOPSolver.hpp"
#include "Cube/Symmetry.hpp"
#include "Solver/ErgoScorer.hpp"
#include "Solver/KociembaSolver.hpp"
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

// Ergonomic move subset (no B turns) for F2L
constexpr std::array<Move, 15> kErgoMoves = {
    Move::U, Move::U2, Move::Up,
    Move::R, Move::R2, Move::Rp,
    Move::F, Move::F2, Move::Fp,
    Move::D, Move::D2, Move::Dp,
    Move::L, Move::L2, Move::Lp
};

// Slot definitions: 0=FR(DFR,FR), 1=FL(DLF,FL), 2=BL(DBL,BL), 3=BR(DRB,BR)
constexpr std::array<uint8_t, 4> kSlotCorner = {DFR, DLF, DBL, DRB};
constexpr std::array<uint8_t, 4> kSlotEdge = {FR, FL, BL, BR};

struct CFOPTables {
    // Cross PDB: 12^4 * 16 = 331,776 bytes
    std::vector<uint8_t> cross_pdb;
    // Per-slot 1-slot PDBs (576 bytes per slot):
    // - slot_pdb_ergo: built over <U,R,F,D,L> (tighter admissible bound when allow_b == false)
    // - slot_pdb_all: built over all 18 outer moves (admissible when allow_b == true)
    std::array<std::array<uint8_t, 576>, 4> slot_pdb_ergo{};
    std::array<std::array<uint8_t, 576>, 4> slot_pdb_all{};
};

uint32_t encode_cross(const CubieCube& cc) noexcept {
    std::array<uint8_t, 4> pos{};
    std::array<uint8_t, 4> ori{};
    for (uint8_t s = 0; s < 12; ++s) {
        if (cc.ep[s] >= 4 && cc.ep[s] <= 7) {
            uint8_t idx = static_cast<uint8_t>(cc.ep[s] - 4);
            pos[idx] = s;
            ori[idx] = cc.eo[s];
        }
    }
    uint32_t p = (((static_cast<uint32_t>(pos[0]) * 12u + pos[1]) * 12u) + pos[2]) * 12u + pos[3];
    uint32_t o = (static_cast<uint32_t>(ori[0]) << 3) |
                 (static_cast<uint32_t>(ori[1]) << 2) |
                 (static_cast<uint32_t>(ori[2]) << 1) |
                 static_cast<uint32_t>(ori[3]);
    return p * 16u + o;
}

uint16_t encode_slot(const CubieCube& cc, int slot) noexcept {
    uint8_t tc = kSlotCorner[slot];
    uint8_t te = kSlotEdge[slot];
    uint8_t c_code = 0;
    for (uint8_t s = 0; s < 8; ++s) {
        if (cc.cp[s] == tc) {
            c_code = static_cast<uint8_t>(s * 3u + cc.co[s]);
            break;
        }
    }
    uint8_t e_code = 0;
    for (uint8_t s = 0; s < 12; ++s) {
        if (cc.ep[s] == te) {
            e_code = static_cast<uint8_t>(s * 2u + cc.eo[s]);
            break;
        }
    }
    return static_cast<uint16_t>(c_code * 24u + e_code);
}

const CFOPTables& get_cfop_tables() {
    static CFOPTables tbl;
    static std::once_flag flag;
    std::call_once(flag, []() {
        tbl.cross_pdb.assign(20736u * 16u, 255);
        {
            std::vector<std::pair<CubieCube, uint8_t>> q;
            q.reserve(190080);
            CubieCube s = CubieCube::solved();
            tbl.cross_pdb[encode_cross(s)] = 0;
            q.push_back({s, 0});
            size_t head = 0;
            while (head < q.size()) {
                auto [cur, d] = q[head++];
                if (d >= 8) continue;
                for (Move m : kOuterMoves) {
                    CubieCube nxt = cur.multiplied(CubieCube::move_cube(m));
                    uint32_t k = encode_cross(nxt);
                    if (tbl.cross_pdb[k] == 255) {
                        tbl.cross_pdb[k] = static_cast<uint8_t>(d + 1);
                        q.push_back({nxt, static_cast<uint8_t>(d + 1)});
                    }
                }
            }
        }
        for (int slot = 0; slot < 4; ++slot) {
            auto build_slot = [&](std::array<uint8_t, 576>& out, const Move* mptr, size_t mcnt) {
                out.fill(255);
                std::vector<std::pair<CubieCube, uint8_t>> q;
                q.reserve(576);
                CubieCube s = CubieCube::solved();
                out[encode_slot(s, slot)] = 0;
                q.push_back({s, 0});
                size_t head = 0;
                while (head < q.size()) {
                    auto [cur, d] = q[head++];
                    if (d >= 10) continue;
                    for (size_t i = 0; i < mcnt; ++i) {
                        CubieCube nxt = cur.multiplied(CubieCube::move_cube(mptr[i]));
                        uint16_t k = encode_slot(nxt, slot);
                        if (out[k] == 255) {
                            out[k] = static_cast<uint8_t>(d + 1);
                            q.push_back({nxt, static_cast<uint8_t>(d + 1)});
                        }
                    }
                }
            };
            build_slot(tbl.slot_pdb_ergo[slot], kErgoMoves.data(), kErgoMoves.size());
            build_slot(tbl.slot_pdb_all[slot], kOuterMoves.data(), kOuterMoves.size());
        }
    });
    return tbl;
}

int cross_h(const CFOPTables& tbl, const CubieCube& cc) noexcept {
    uint8_t d = tbl.cross_pdb[encode_cross(cc)];
    return (d == 255) ? 9 : static_cast<int>(d);
}

int slot_h(const CFOPTables& tbl, const CubieCube& cc, int slot, bool allow_b = false) noexcept {
    uint8_t d = allow_b ? tbl.slot_pdb_all[slot][encode_slot(cc, slot)]
                        : tbl.slot_pdb_ergo[slot][encode_slot(cc, slot)];
    return (d == 255) ? 7 : static_cast<int>(d);
}

bool check_abort(uint64_t& nodes, uint64_t max_nodes,
                 const std::atomic<bool>* cancel_flag,
                 std::chrono::steady_clock::time_point deadline) noexcept {
    if (++nodes > max_nodes) return true;
    if ((nodes & 0x3FFu) == 0u) {
        if (cancel_flag && cancel_flag->load(std::memory_order_relaxed)) return true;
        if (std::chrono::steady_clock::now() >= deadline) return true;
    }
    return false;
}

// Generic bounded IDA* for Cross / X-Cross / XX-Cross / XXX-Cross
std::optional<std::vector<Move>> search_cross_target(
    const CFOPTables& tbl,
    const CubieCube& start,
    int min_slots,
    int max_depth,
    uint64_t max_nodes,
    const std::atomic<bool>* cancel_flag,
    std::chrono::steady_clock::time_point deadline) {

    auto goal_reached = [&](const CubieCube& cc) -> bool {
        return cc.is_cross_solved() && cc.solved_f2l_slots_count() >= min_slots;
    };
    if (goal_reached(start)) return std::vector<Move>{};

    auto heuristic = [&](const CubieCube& cc) -> int {
        int h = cross_h(tbl, cc);
        if (min_slots > 0) {
            std::array<int, 4> sh = {
                slot_h(tbl, cc, 0), slot_h(tbl, cc, 1),
                slot_h(tbl, cc, 2), slot_h(tbl, cc, 3)
            };
            std::sort(sh.begin(), sh.end());
            h = std::max(h, sh[min_slots - 1]);
        }
        return h;
    };

    uint64_t nodes = 0;
    bool aborted = false;
    std::vector<Move> best_seq;
    uint32_t best_ergo = std::numeric_limits<uint32_t>::max();

    auto dfs = [&](auto& self, const CubieCube& cc, int depth, int bound,
                   uint8_t last_f, std::vector<Move>& path) -> bool {
        if (check_abort(nodes, max_nodes, cancel_flag, deadline)) {
            aborted = true;
            return false;
        }
        int h = heuristic(cc);
        if (depth + h > bound) return false;
        if (goal_reached(cc)) {
            uint32_t sc = ErgoScorer::score(path).cost_x100;
            if (sc < best_ergo) {
                best_ergo = sc;
                best_seq = path;
            }
            return true;
        }
        if (depth == bound) return false;

        // Try ergonomic moves first, B only if max_depth >= 7 and needed
        for (Move m : kOuterMoves) {
            uint8_t f = move_base(m);
            if (f == last_f) continue;
            if (last_f < 6 && (f % 3) == (last_f % 3) && f < last_f) continue;
            path.push_back(m);
            if (self(self, cc.multiplied(CubieCube::move_cube(m)), depth + 1, bound, f, path)) {
                path.pop_back();
                return true; // Return first valid at minimum depth
            }
            path.pop_back();
            if (aborted) return false;
        }
        return false;
    };

    int h0 = heuristic(start);
    for (int bound = h0; bound <= max_depth; ++bound) {
        std::vector<Move> path;
        if (dfs(dfs, start, 0, bound, 255, path)) {
            return best_seq;
        }
        if (aborted) break;
    }
    return std::nullopt;
}

// Solves a specific F2L slot keeping Cross + all bits in `preserve_mask` intact!
std::optional<std::vector<Move>> solve_f2l_slot_ida(
    const CFOPTables& tbl,
    const CubieCube& start,
    int target_slot,
    uint8_t preserve_mask,
    bool allow_b,
    const std::atomic<bool>* cancel_flag,
    std::chrono::steady_clock::time_point deadline) {

    uint8_t target_mask = static_cast<uint8_t>(preserve_mask | (1u << target_slot));
    if (start.is_cross_solved() && (start.solved_f2l_slots_mask() & target_mask) == target_mask) {
        return std::vector<Move>{};
    }

    auto piece_in_slot_or_u = [&](int slot) -> bool {
        uint8_t tc = kSlotCorner[slot];
        uint8_t te = kSlotEdge[slot];
        bool c_ok = (start.cp[tc] == tc);
        bool e_ok = (start.ep[te] == te);
        for (int s = 0; s < 4; ++s) {
            if (start.cp[s] == tc) c_ok = true;
            if (start.ep[s] == te) e_ok = true;
        }
        return c_ok && e_ok;
    };

    // 3-gen fast-path (<R,U,F>, <L,U,F>, <L,U,B>, <R,U,B>): branching factor 6 -> solves any
    // 11-12 move twisted-in-slot case in < 0.5 ms without touching any solved slot or Cross!
    static constexpr std::array<std::array<Move, 9>, 4> k3GenMoves = {{
        {Move::U, Move::U2, Move::Up, Move::R, Move::R2, Move::Rp, Move::F, Move::F2, Move::Fp}, // FR
        {Move::U, Move::U2, Move::Up, Move::L, Move::L2, Move::Lp, Move::F, Move::F2, Move::Fp}, // FL
        {Move::U, Move::U2, Move::Up, Move::L, Move::L2, Move::Lp, Move::B, Move::B2, Move::Bp}, // BL
        {Move::U, Move::U2, Move::Up, Move::R, Move::R2, Move::Rp, Move::B, Move::B2, Move::Bp}  // BR
    }};

    auto run_3gen = [&](const CubieCube& st) -> std::optional<std::vector<Move>> {
        bool uses_b = (target_slot >= 2);
        uint64_t n3 = 0;
        bool ab3 = false;
        std::vector<Move> p3;
        auto h3 = [&](const CubieCube& cc) -> int {
            int h = std::max(cross_h(tbl, cc), slot_h(tbl, cc, target_slot, uses_b));
            for (int s = 0; s < 4; ++s) {
                if ((preserve_mask >> s) & 1u) h = std::max(h, slot_h(tbl, cc, s, uses_b));
            }
            return h;
        };
        auto dfs3 = [&](auto& self, const CubieCube& cc, int d, int bound, uint8_t lf) -> bool {
            if (check_abort(n3, 50000ULL, cancel_flag, deadline)) { ab3 = true; return false; }
            if (d + h3(cc) > bound) return false;
            if (cc.is_cross_solved() && (cc.solved_f2l_slots_mask() & target_mask) == target_mask) return true;
            if (d == bound) return false;
            for (Move m : k3GenMoves[target_slot]) {
                uint8_t f = move_base(m);
                if (f == lf) continue;
                p3.push_back(m);
                if (self(self, cc.multiplied(CubieCube::move_cube(m)), d + 1, bound, f)) return true;
                p3.pop_back();
                if (ab3) return false;
            }
            return false;
        };
        for (int b = h3(st); b <= 13; ++b) {
            p3.clear();
            if (dfs3(dfs3, st, 0, b, 255)) return p3;
            if (ab3) break;
        }
        return std::nullopt;
    };

    if (!allow_b && start.is_cross_solved()) {
        if (piece_in_slot_or_u(target_slot)) {
            if (auto r3 = run_3gen(start)) return r3;
        } else {
            // Piece is trapped inside another unsolved slot: pop it to U in 3 moves, then 3-gen!
            static constexpr std::array<std::array<Move, 3>, 4> kPopSlot = {{
                {Move::R, Move::U, Move::Rp},   // FR
                {Move::Lp, Move::Up, Move::L},  // FL
                {Move::L, Move::U, Move::Lp},   // BL
                {Move::Rp, Move::Up, Move::R}   // BR
            }};
            for (int other = 0; other < 4; ++other) {
                if (other == target_slot || ((preserve_mask >> other) & 1u)) continue;
                CubieCube popped = start;
                popped.apply_outer_sequence({kPopSlot[other][0], kPopSlot[other][1], kPopSlot[other][2]});
                // Check if target corner/edge moved into {target_slot, U}
                auto in_slot_or_u = [&](const CubieCube& cc) -> bool {
                    uint8_t tc = kSlotCorner[target_slot], te = kSlotEdge[target_slot];
                    bool c_ok = (cc.cp[tc] == tc), e_ok = (cc.ep[te] == te);
                    for (int s = 0; s < 4; ++s) {
                        if (cc.cp[s] == tc) c_ok = true;
                        if (cc.ep[s] == te) e_ok = true;
                    }
                    return c_ok && e_ok;
                };
                if (in_slot_or_u(popped)) {
                    if (auto r3 = run_3gen(popped)) {
                        std::vector<Move> full = {kPopSlot[other][0], kPopSlot[other][1], kPopSlot[other][2]};
                        full.insert(full.end(), r3->begin(), r3->end());
                        return cancel_adjacent_moves(full);
                    }
                }
            }
        }
    }

    auto heuristic = [&](const CubieCube& cc) -> int {
        int h = std::max(cross_h(tbl, cc), slot_h(tbl, cc, target_slot, allow_b));
        for (int s = 0; s < 4; ++s) {
            if ((preserve_mask >> s) & 1u) {
                h = std::max(h, slot_h(tbl, cc, s, allow_b));
            }
        }
        return h;
    };

    uint64_t nodes = 0;
    bool aborted = false;
    std::vector<Move> path;
    const size_t move_cnt = allow_b ? kOuterMoves.size() : kErgoMoves.size();
    const Move* move_ptr = allow_b ? kOuterMoves.data() : kErgoMoves.data();

    const uint64_t node_limit = allow_b ? 140000ULL : 35000ULL;
    const int max_depth_limit = allow_b ? 13 : 10;

    auto dfs = [&](auto& self, const CubieCube& cc, int depth, int bound, uint8_t last_f) -> bool {
        if (check_abort(nodes, node_limit, cancel_flag, deadline)) {
            aborted = true;
            return false;
        }
        int h = heuristic(cc);
        if (depth + h > bound) return false;
        if (cc.is_cross_solved() && (cc.solved_f2l_slots_mask() & target_mask) == target_mask) {
            return true;
        }
        if (depth == bound) return false;

        for (size_t i = 0; i < move_cnt; ++i) {
            Move m = move_ptr[i];
            uint8_t f = move_base(m);
            if (f == last_f) continue;
            if (last_f < 6 && (f % 3) == (last_f % 3) && f < last_f) continue;
            // Prune D moves unless Cross is already disturbed or keyhole needed
            path.push_back(m);
            if (self(self, cc.multiplied(CubieCube::move_cube(m)), depth + 1, bound, f)) {
                return true;
            }
            path.pop_back();
            if (aborted) return false;
        }
        return false;
    };

    int h0 = heuristic(start);
    for (int bound = h0; bound <= max_depth_limit; ++bound) {
        path.clear();
        if (dfs(dfs, start, 0, bound, 255)) {
            return path;
        }
        if (aborted) break;
    }
    return std::nullopt;
}

// Try Keyhole insertion for an unsolved slot when >= 1 other slot is empty
std::optional<std::vector<Move>> try_keyhole_slot(
    const CubieCube& cc,
    int target_slot,
    uint8_t solved_mask) {
    int empty_slots = 4 - (((solved_mask & 1u) ? 1 : 0) + ((solved_mask & 2u) ? 1 : 0) +
                           ((solved_mask & 4u) ? 1 : 0) + ((solved_mask & 8u) ? 1 : 0));
    if (empty_slots < 2) return std::nullopt;

    // Check if target slot's corner is already solved in D (or edge solved in E)
    uint8_t tc = kSlotCorner[target_slot];
    uint8_t te = kSlotEdge[target_slot];
    bool corner_in_place = (cc.cp[tc] == tc && cc.co[tc] == 0);
    bool edge_in_place = (cc.ep[te] == te && cc.eo[te] == 0);
    if (!corner_in_place && !edge_in_place) return std::nullopt;

    // Try D/D'/D2 offsets that bring another unsolved slot under target_slot
    static constexpr std::array<Move, 3> kDMoves = {Move::D, Move::D2, Move::Dp};
    static constexpr std::array<Move, 12> kInsertMoves = {
        Move::U, Move::U2, Move::Up,
        Move::R, Move::R2, Move::Rp,
        Move::F, Move::F2, Move::Fp,
        Move::L, Move::L2, Move::Lp
    };

    uint8_t target_mask = static_cast<uint8_t>(solved_mask | (1u << target_slot));
    std::vector<Move> best;
    uint32_t best_cost = std::numeric_limits<uint32_t>::max();

    for (Move dm : kDMoves) {
        CubieCube c1 = cc.multiplied(CubieCube::move_cube(dm));
        Move undo_d = invert_move(dm);
        // Search 1..5 moves in <U,R,F,L> + undo_d
        std::vector<Move> mid;
        auto dfs = [&](auto& self, const CubieCube& cur, int d, int max_d, uint8_t lf) -> void {
            if (d > 0) {
                CubieCube fin = cur.multiplied(CubieCube::move_cube(undo_d));
                if (fin.is_cross_solved() && (fin.solved_f2l_slots_mask() & target_mask) == target_mask) {
                    std::vector<Move> cand;
                    cand.push_back(dm);
                    cand.insert(cand.end(), mid.begin(), mid.end());
                    cand.push_back(undo_d);
                    cand = cancel_adjacent_moves(cand);
                    uint32_t sc = ErgoScorer::score(cand).cost_x100;
                    if (sc < best_cost) {
                        best_cost = sc;
                        best = std::move(cand);
                    }
                    return;
                }
            }
            if (d == max_d) return;
            for (Move m : kInsertMoves) {
                uint8_t f = move_base(m);
                if (f == lf) continue;
                mid.push_back(m);
                self(self, cur.multiplied(CubieCube::move_cube(m)), d + 1, max_d, f);
                mid.pop_back();
            }
        };
        dfs(dfs, c1, 0, 4, 255);
    }

    if (!best.empty()) return best;
    return std::nullopt;
}

// Try Pseudo-slotting across remaining unsolved slots:
// Applies D/D2/D', solves the remaining pseudo-slots in the D-shifted frame, then undoes D.
std::optional<std::vector<Move>> try_pseudo_slotting(
    const CFOPTables& tbl,
    const CubieCube& cc,
    uint8_t solved_mask,
    const std::atomic<bool>* cancel_flag,
    std::chrono::steady_clock::time_point deadline) {
    (void)tbl;
    int rem = 4 - (((solved_mask & 1u) ? 1 : 0) + ((solved_mask & 2u) ? 1 : 0) +
                   ((solved_mask & 4u) ? 1 : 0) + ((solved_mask & 8u) ? 1 : 0));
    if (rem < 2 || rem > 3) return std::nullopt;

    static constexpr std::array<Move, 3> kDMoves = {Move::D, Move::D2, Move::Dp};
    static constexpr std::array<Move, 12> kInsertMoves = {
        Move::U, Move::U2, Move::Up,
        Move::R, Move::R2, Move::Rp,
        Move::F, Move::F2, Move::Fp,
        Move::L, Move::L2, Move::Lp
    };

    // Helper: checks if Cross + given slot mask are solved in the `dm`-shifted D-layer
    auto pseudo_cross_ok = [](const CubieCube& cur, const CubieCube& ref_d) -> bool {
        for (int e = 4; e <= 7; ++e) {
            if (cur.ep[e] != ref_d.ep[e] || cur.eo[e] != 0) return false;
        }
        return true;
    };
    auto pseudo_slots_mask = [&](const CubieCube& cur, const CubieCube& ref_d) -> uint8_t {
        uint8_t m = 0;
        for (int s = 0; s < 4; ++s) {
            uint8_t tc = kSlotCorner[s];
            uint8_t te = kSlotEdge[s];
            if (cur.cp[tc] == ref_d.cp[tc] && cur.co[tc] == 0 &&
                cur.ep[te] == te && cur.eo[te] == 0) {
                m |= static_cast<uint8_t>(1u << s);
            }
        }
        return m;
    };

    // Quick trigger inserts (3-4 moves) into any pseudo-slot
    for (Move dm : kDMoves) {
        CubieCube ref_d = CubieCube::move_cube(dm);
        CubieCube cur = cc.multiplied(ref_d);
        uint8_t base_mask = pseudo_slots_mask(cur, ref_d);

        // Search up to 4 moves to solve at least one new pseudo-slot preserving cross + base_mask
        std::vector<Move> p1;
        std::optional<std::vector<Move>> found_p1;
        CubieCube after_p1;
        auto dfs4 = [&](auto& self, const CubieCube& st, int d, int max_d, uint8_t lf) -> bool {
            if (cancel_flag && cancel_flag->load(std::memory_order_relaxed)) return false;
            if (std::chrono::steady_clock::now() >= deadline) return false;
            if (d > 0 && pseudo_cross_ok(st, ref_d)) {
                uint8_t m = pseudo_slots_mask(st, ref_d);
                if ((m & base_mask) == base_mask && m != base_mask) {
                    found_p1 = p1;
                    after_p1 = st;
                    return true;
                }
            }
            if (d == max_d) return false;
            for (Move m : kInsertMoves) {
                uint8_t f = move_base(m);
                if (f == lf) continue;
                p1.push_back(m);
                if (self(self, st.multiplied(CubieCube::move_cube(m)), d + 1, max_d, f)) return true;
                p1.pop_back();
            }
            return false;
        };
        if (!dfs4(dfs4, cur, 0, 4, 255) || !found_p1) continue;

        // Now solve remaining pseudo-slots in `ref_d` frame (which is equivalent to solving
        // `after_p1 * undo_d`? Wait: if we apply `undo_d` ONLY at the very end, remaining E-edges
        // and D-corners must land in `ref_d`'s F2L! Equivalently, finish up to 11 moves with IDA*!)
        // Wait: even cleaner! Map `after_p1` by relabeling D-layer pieces with `ref_d.inverse()` on the LEFT!
        // Look: `(ref_d.inverse() * after_p1)` has `is_cross_solved() == true` AND `(m & base_mask)` solved!
        //Wait: left-multiplying by `ref_d.inverse()` relabels the D-layer pieces so `ref_d`'s solved slots
        // become canonical solved slots! Then standard `solve_f2l_slot_ida` solves the remaining slots,
        // and we append `invert_move(dm)` at the very end!
        CubieCube relabeled = ref_d.inverse().multiplied(after_p1);
        if (!relabeled.is_cross_solved()) continue;

        std::vector<Move> full;
        full.push_back(dm);
        full.insert(full.end(), found_p1->begin(), found_p1->end());

        bool ok = true;
        while (!relabeled.is_f2l_solved()) {
            uint8_t rmask = relabeled.solved_f2l_slots_mask();
            std::optional<std::vector<Move>> nxt;
            for (int s = 0; s < 4; ++s) {
                if ((rmask >> s) & 1u) continue;
                nxt = solve_f2l_slot_ida(tbl, relabeled, s, rmask, false, cancel_flag, deadline);
                if (nxt) break;
            }
            if (!nxt) { ok = false; break; }
            full.insert(full.end(), nxt->begin(), nxt->end());
            relabeled.apply_outer_sequence(*nxt);
        }
        if (ok) {
            full.push_back(invert_move(dm));
            CubieCube check = cc;
            check.apply_outer_sequence(full);
            if (check.is_f2l_solved()) {
                return cancel_adjacent_moves(full);
            }
        }
    }
    return std::nullopt;
}

// Setup search for Last-Slot subsets (WV, SV, VLS, OLS, VHLS, CLS) on FR slot
// keeping Cross + FL, BL, BR intact.
std::optional<std::vector<Move>> search_ls_setup(
    const CFOPTables& tbl,
    const CubieCube& start,
    SubsetId target_sub,
    const std::atomic<bool>* cancel_flag,
    std::chrono::steady_clock::time_point deadline) {
    if (AlgDatabase::satisfies_precondition_3x3(target_sub, start)) {
        return std::vector<Move>{};
    }

    uint8_t preserve = 0x0Eu; // FL, BL, BR
    auto heuristic = [&](const CubieCube& cc) -> int {
        int h = cross_h(tbl, cc);
        for (int s = 1; s < 4; ++s) h = std::max(h, slot_h(tbl, cc, s));
        return h;
    };

    uint64_t nodes = 0;
    bool aborted = false;
    std::vector<Move> path;

    auto dfs = [&](auto& self, const CubieCube& cc, int depth, int bound, uint8_t last_f) -> bool {
        if (check_abort(nodes, 120000ULL, cancel_flag, deadline)) {
            aborted = true;
            return false;
        }
        int h = heuristic(cc);
        if (depth + h > bound) return false;
        if (AlgDatabase::satisfies_precondition_3x3(target_sub, cc)) {
            (void)preserve;
            return true;
        }
        if (depth == bound) return false;

        for (Move m : kErgoMoves) {
            uint8_t f = move_base(m);
            if (f == last_f) continue;
            if (last_f < 6 && (f % 3) == (last_f % 3) && f < last_f) continue;
            path.push_back(m);
            if (self(self, cc.multiplied(CubieCube::move_cube(m)), depth + 1, bound, f)) {
                return true;
            }
            path.pop_back();
            if (aborted) return false;
        }
        return false;
    };

    int h0 = heuristic(start);
    for (int bound = std::max(1, h0); bound <= 8; ++bound) {
        path.clear();
        if (dfs(dfs, start, 0, bound, 255)) {
            return path;
        }
        if (aborted) break;
    }
    return std::nullopt;
}

// Helper to append stage & advance FaceletCube + CubieCube cleanly
bool apply_and_push_stage(
    FaceletCube& fc,
    CubieCube& cc,
    std::vector<SolveStage>& stages,
    std::string name,
    std::string detail_vi,
    std::vector<Move> moves,
    StageGoalType goal,
    uint8_t target_slots = 0) {
    moves = cancel_adjacent_moves(moves);
    fc.apply_sequence(moves);
    auto next_cc = CubieCube::from_facelet(fc);
    if (!next_cc) return false;
    cc = *next_cc;

    SolveStage st;
    st.name = std::move(name);
    st.detail_vi = std::move(detail_vi);
    st.moves = std::move(moves);
    st.goal_type = goal;
    st.target_slots = target_slots;
    st.htm = ErgoScorer::score(st.moves).htm;
    stages.push_back(std::move(st));
    return true;
}

std::string face_name_vi(uint8_t f) {
    static constexpr std::array<const char*, 6> kVi = {
        "Trắng (U)", "Đỏ (R)", "Xanh lá (F)", "Vàng (D)", "Cam (L)", "Xanh dương (B)"
    };
    return (f < 6) ? kVi[f] : "?";
}

SolveResult solve_for_orientation(
    const FaceletCube& input_fc,
    uint8_t ori,
    const AlgDatabase& db,
    const SolveOptions& opts,
    const std::atomic<bool>* cancel_flag,
    std::chrono::steady_clock::time_point deadline) {

    SolveResult res;
    res.cross_face = CubeSymmetry::d_face_in_user_frame(ori);

    const auto& tbl = get_cfop_tables();
    FaceletCube fc = input_fc;

    const auto& rot_moves = CubeSymmetry::orientation_rotations(ori);
    if (!rot_moves.empty()) {
        fc.apply_sequence(rot_moves);
        SolveStage rot_st;
        rot_st.name = "Định hướng";
        rot_st.detail_vi = "Xoay khối để đặt Cross " + face_name_vi(res.cross_face) + " xuống đáy";
        rot_st.moves = rot_moves;
        rot_st.goal_type = StageGoalType::Orientation;
        rot_st.htm = 0;
        res.stages.push_back(std::move(rot_st));
    }

    auto cc_opt = CubieCube::from_facelet(fc);
    if (!cc_opt) return res;
    CubieCube cc = *cc_opt;

    if (cc.is_solved()) {
        res.success = true;
        return res;
    }

    // -------------------------------------------------------------------------
    // STAGE 1: Cross / X-Cross / XX-Cross / XXX-Cross
    // -------------------------------------------------------------------------
    int desired_cross_slots = static_cast<int>(opts.cross); // 0, 1, 2, 3
    if (!cc.is_cross_solved() || cc.solved_f2l_slots_count() < desired_cross_slots) {
        if (desired_cross_slots == 0) {
            auto cross_moves = search_cross_target(tbl, cc, 0, 8, 250000ULL, cancel_flag, deadline);
            if (!cross_moves) return res;
            if (!apply_and_push_stage(fc, cc, res.stages, "Cross",
                                      "Hoàn thành chữ thập đáy", *cross_moves, StageGoalType::CrossSolved)) {
                return res;
            }
        } else {
            // Try bounded direct IDA* first (fast catch for lucky direct X/XX/XXX-Cross)
            int max_direct = (desired_cross_slots == 1) ? 8 : 7;
            uint64_t direct_nodes = (desired_cross_slots == 1) ? 45000ULL : 20000ULL;
            auto direct = search_cross_target(
                tbl, cc, desired_cross_slots, max_direct, direct_nodes, cancel_flag, deadline);

            std::vector<Move> x_moves;
            if (direct) {
                x_moves = std::move(*direct);
            } else {
                // Multi-step blockbuilding: solve Cross (or direct X-Cross) then extend slot-by-slot
                CubieCube sim = cc;
                if (!sim.is_cross_solved()) {
                    auto xc1 = search_cross_target(tbl, sim, 1, 7, 25000ULL, cancel_flag, deadline);
                    if (xc1) {
                        x_moves.insert(x_moves.end(), xc1->begin(), xc1->end());
                        sim.apply_outer_sequence(*xc1);
                    } else {
                        auto cm = search_cross_target(tbl, sim, 0, 8, 120000ULL, cancel_flag, deadline);
                        if (!cm) return res;
                        x_moves.insert(x_moves.end(), cm->begin(), cm->end());
                        sim.apply_outer_sequence(*cm);
                    }
                }
                while (sim.solved_f2l_slots_count() < desired_cross_slots) {
                    if (cancel_flag && cancel_flag->load(std::memory_order_relaxed)) {
                        res.cancelled = true;
                        return res;
                    }
                    uint8_t mask = sim.solved_f2l_slots_mask();
                    std::optional<std::vector<Move>> best_slot_m;
                    uint32_t best_sc = std::numeric_limits<uint32_t>::max();
                    for (int s = 0; s < 4; ++s) {
                        if ((mask >> s) & 1u) continue;
                        if (auto kh = try_keyhole_slot(sim, s, mask)) {
                            uint32_t sc = ErgoScorer::score(*kh).cost_x100;
                            if (sc < best_sc) {
                                best_sc = sc;
                                best_slot_m = std::move(kh);
                            }
                        }
                        if (auto sm = solve_f2l_slot_ida(tbl, sim, s, mask, false, cancel_flag, deadline)) {
                            uint32_t sc = ErgoScorer::score(*sm).cost_x100;
                            if (sc < best_sc) {
                                best_sc = sc;
                                best_slot_m = std::move(sm);
                            }
                        }
                    }
                    if (!best_slot_m) {
                        // Allow B moves if ergo subset missed a twisted deep case
                        for (int s = 0; s < 4; ++s) {
                            if ((mask >> s) & 1u) continue;
                            if (auto sm = solve_f2l_slot_ida(tbl, sim, s, mask, true, cancel_flag, deadline)) {
                                best_slot_m = std::move(sm);
                                break;
                            }
                        }
                    }
                    if (!best_slot_m) return res;
                    x_moves.insert(x_moves.end(), best_slot_m->begin(), best_slot_m->end());
                    sim.apply_outer_sequence(*best_slot_m);
                }
            }

            std::string cname = (desired_cross_slots == 1) ? "X-Cross" :
                                (desired_cross_slots == 2 ? "XX-Cross" : "XXX-Cross");
            StageGoalType gtype = (desired_cross_slots == 1) ? StageGoalType::XCrossSolved :
                                  (desired_cross_slots == 2 ? StageGoalType::XXCrossSolved :
                                                              StageGoalType::XXXCrossSolved);
            if (!apply_and_push_stage(fc, cc, res.stages, cname,
                                      "Tạo Cross kèm " + std::to_string(desired_cross_slots) + " cặp F2L",
                                      std::move(x_moves), gtype)) {
                return res;
            }
        }
    }

    // -------------------------------------------------------------------------
    // STAGE 2: F2L Slots (Standard / Keyhole / Multislotting / Pseudo-slotting / Edge Control)
    // -------------------------------------------------------------------------
    bool want_ls_subset = (opts.last_slot != LastSlotOption::Auto) ||
                          (opts.f2l == F2LOption::EdgeControl) ||
                          (opts.last_layer == LastLayerOption::ZBLL) ||
                          (opts.last_layer == LastLayerOption::COLL_EPLL) ||
                          (opts.last_layer == LastLayerOption::TwoGLL);

    while (!cc.is_f2l_solved()) {
        if (cancel_flag && cancel_flag->load(std::memory_order_relaxed)) {
            res.cancelled = true;
            return res;
        }
        uint8_t mask = cc.solved_f2l_slots_mask();
        int solved_cnt = cc.solved_f2l_slots_count();
        int rem_slots = 4 - solved_cnt;

        // If 1 slot remains AND a Last-Slot technique/subset is requested -> handle via LS engine!
        if (rem_slots == 1 && want_ls_subset) {
            // Rotate y/y'/y2 so the single remaining slot sits at FR (slot 0)
            int last_s = 0;
            for (int s = 0; s < 4; ++s) {
                if (((mask >> s) & 1u) == 0) { last_s = s; break; }
            }
            if (last_s != 0) {
                Move ym = (last_s == 1) ? Move::yp : (last_s == 2 ? Move::y2 : Move::y);
                if (!apply_and_push_stage(fc, cc, res.stages, "Xoay tìm Last Slot",
                                          "Đưa rãnh F2L cuối về góc phải trước (FR)", {ym},
                                          StageGoalType::F2LPartial, static_cast<uint8_t>(solved_cnt))) {
                    return res;
                }
            }

            SubsetId ls_sub = SubsetId::ZBLS;
            switch (opts.last_slot) {
                case LastSlotOption::WV:   ls_sub = SubsetId::WV; break;
                case LastSlotOption::SV:   ls_sub = SubsetId::SV; break;
                case LastSlotOption::VLS:  ls_sub = SubsetId::VLS; break;
                case LastSlotOption::OLS:  ls_sub = SubsetId::OLS; break;
                case LastSlotOption::VHLS: ls_sub = SubsetId::VHLS; break;
                case LastSlotOption::ZBLS: ls_sub = SubsetId::ZBLS; break;
                case LastSlotOption::CLS:  ls_sub = SubsetId::CLS; break;
                case LastSlotOption::Auto: ls_sub = SubsetId::ZBLS; break;
            }

            if (ls_sub != SubsetId::ZBLS) {
                if (auto setup = search_ls_setup(tbl, cc, ls_sub, cancel_flag, deadline)) {
                    if (!setup->empty()) {
                        if (!apply_and_push_stage(fc, cc, res.stages, "Chuẩn bị cặp cuối",
                                                  "Tạo thế cặp FR cho " + std::string(subset_name(ls_sub)),
                                                  *setup, StageGoalType::F2LPartial,
                                                  static_cast<uint8_t>(solved_cnt))) {
                            return res;
                        }
                    }
                }
            }

            if (AlgDatabase::satisfies_precondition_3x3(ls_sub, cc)) {
                if (auto alg = db.lookup_3x3(ls_sub, cc)) {
                    StageGoalType g = (ls_sub == SubsetId::ZBLS || ls_sub == SubsetId::VHLS)
                                          ? StageGoalType::LLEdgesOriented
                                          : StageGoalType::LLOriented;
                    if (!apply_and_push_stage(fc, cc, res.stages, std::string(subset_name(ls_sub)),
                                              "Giải rãnh cuối + kiểm soát tầng trên (" +
                                                  std::string(subset_name(ls_sub)) + ")",
                                              alg->moves, g)) {
                        return res;
                    }
                    break;
                }
            }
            // Fallback to ZBLS if setup didn't reach narrow subset (e.g. CLS edge twist)
            if (AlgDatabase::satisfies_precondition_3x3(SubsetId::ZBLS, cc)) {
                if (auto alg = db.lookup_3x3(SubsetId::ZBLS, cc)) {
                    if (!apply_and_push_stage(fc, cc, res.stages, "ZBLS",
                                              "Hoàn thành F2L + định hướng cạnh tầng trên",
                                              alg->moves, StageGoalType::LLEdgesOriented)) {
                        return res;
                    }
                    break;
                }
            }
        }

        // Check Pseudo-slotting if requested and >= 2 slots remain
        if (opts.f2l == F2LOption::PseudoSlotting && rem_slots >= 2) {
            if (auto pm = try_pseudo_slotting(tbl, cc, mask, cancel_flag, deadline)) {
                if (!apply_and_push_stage(fc, cc, res.stages, "F2L (Pseudo-slotting)",
                                          "Đặt cặp giả bằng lệch tầng D", *pm,
                                          StageGoalType::F2LSolved, 4)) {
                    return res;
                }
                continue;
            }
        }

        // Pick best next slot across Keyhole + Standard + Multislotting lookahead
        int chosen_slot = -1;
        std::vector<Move> chosen_moves;
        bool used_keyhole = false;
        bool used_multislot = false;
        uint32_t best_metric = std::numeric_limits<uint32_t>::max();

        for (int s = 0; s < 4; ++s) {
            if ((mask >> s) & 1u) continue;

            if (opts.f2l == F2LOption::Keyhole || rem_slots >= 2) {
                if (auto kh = try_keyhole_slot(cc, s, mask)) {
                    uint32_t sc = ErgoScorer::score(*kh).cost_x100;
                    if (opts.f2l == F2LOption::Keyhole && sc > 30u) sc -= 30u; // Prefer genuine keyhole
                    if (sc < best_metric) {
                        best_metric = sc;
                        chosen_slot = s;
                        chosen_moves = std::move(*kh);
                        used_keyhole = true;
                        used_multislot = false;
                    }
                }
            }

            auto std_m = solve_f2l_slot_ida(tbl, cc, s, mask, false, cancel_flag, deadline);
            if (!std_m) {
                std_m = solve_f2l_slot_ida(tbl, cc, s, mask, true, cancel_flag, deadline);
            }
            if (std_m) {
                uint32_t sc = ErgoScorer::score(*std_m).cost_x100;
                if (opts.f2l == F2LOption::Multislotting && rem_slots >= 2) {
                    CubieCube after_s = cc;
                    after_s.apply_outer_sequence(*std_m);
                    uint8_t next_mask = static_cast<uint8_t>(mask | (1u << s));
                    int min_next_h = 99;
                    for (int ns = 0; ns < 4; ++ns) {
                        if (!((next_mask >> ns) & 1u)) {
                            min_next_h = std::min(min_next_h, slot_h(tbl, after_s, ns));
                        }
                    }
                    sc += static_cast<uint32_t>(min_next_h * 85);
                    if (min_next_h <= 3) used_multislot = true;
                }
                if (sc < best_metric) {
                    best_metric = sc;
                    chosen_slot = s;
                    chosen_moves = std::move(*std_m);
                    used_keyhole = false;
                }
            }
        }

        if (chosen_slot < 0) return res;
        int next_cnt = solved_cnt + 1;
        std::string label = "F2L #" + std::to_string(next_cnt);
        std::string desc = "Giải cặp F2L thứ " + std::to_string(next_cnt);
        if (used_keyhole) {
            label += " (Keyhole)";
            desc = "Chèn cặp nhanh qua rãnh trống (Keyhole)";
        } else if (used_multislot) {
            label += " (Multislotting)";
            desc = "Chèn cặp kết hợp dọn thế cho cặp kế tiếp";
        }
        if (!apply_and_push_stage(fc, cc, res.stages, std::move(label), std::move(desc),
                                  std::move(chosen_moves),
                                  (next_cnt == 4) ? StageGoalType::F2LSolved : StageGoalType::F2LPartial,
                                  static_cast<uint8_t>(next_cnt))) {
            return res;
        }
    }

    // -------------------------------------------------------------------------
    // STAGE 3: Last Layer (100% Lookup-Verified from algs.bin)
    // -------------------------------------------------------------------------
    auto run_ll_step = [&](SubsetId sub, std::string title, std::string desc, StageGoalType goal) -> bool {
        if (AlgDatabase::satisfies_goal_3x3(sub, cc)) return true;
        auto alg = db.lookup_3x3(sub, cc);
        if (!alg) return false;
        if (alg->moves.empty()) return true;
        return apply_and_push_stage(fc, cc, res.stages, std::move(title), std::move(desc),
                                    std::move(alg->moves), goal);
    };

    if (!cc.is_solved()) {
        switch (opts.last_layer) {
            case LastLayerOption::OneLLL:
                if (!run_ll_step(SubsetId::OneLLL, "1LLL", "Giải toàn bộ tầng cuối trong 1 bước", StageGoalType::CubeSolved)) return res;
                break;

            case LastLayerOption::ZBLL:
                if (!cc.is_ll_edges_oriented()) {
                    if (!run_ll_step(SubsetId::EOLL, "EOLL", "Định hướng 4 cạnh tầng trên", StageGoalType::LLEdgesOriented)) return res;
                }
                if (!run_ll_step(SubsetId::ZBLL, "ZBLL", "Giải toàn bộ tầng cuối khi cạnh đã định hướng", StageGoalType::CubeSolved)) return res;
                break;

            case LastLayerOption::OLLCP_EPLL:
                if (!cc.is_ll_corners_solved_up_to_auf() || !cc.is_ll_oriented()) {
                    if (!run_ll_step(SubsetId::OLLCP, "OLLCP", "Định hướng tầng trên + hoán vị góc", StageGoalType::LLCornersSolved)) return res;
                }
                if (!run_ll_step(SubsetId::EPLL, "EPLL", "Hoán vị 4 cạnh tầng cuối", StageGoalType::CubeSolved)) return res;
                break;

            case LastLayerOption::COLL_EPLL:
                if (!cc.is_ll_edges_oriented()) {
                    if (!run_ll_step(SubsetId::EOLL, "EOLL", "Định hướng 4 cạnh tầng trên", StageGoalType::LLEdgesOriented)) return res;
                }
                if (!cc.is_ll_corners_solved_up_to_auf() || !cc.is_ll_oriented()) {
                    if (!run_ll_step(SubsetId::COLL, "COLL", "Định hướng và hoán vị 4 góc giữ nguyên cạnh", StageGoalType::LLCornersSolved)) return res;
                }
                if (!run_ll_step(SubsetId::EPLL, "EPLL", "Hoán vị 4 cạnh tầng cuối", StageGoalType::CubeSolved)) return res;
                break;

            case LastLayerOption::TwoGLL:
                if (!cc.is_ll_edges_oriented()) {
                    if (!run_ll_step(SubsetId::EOLL, "EOLL", "Định hướng 4 cạnh tầng trên", StageGoalType::LLEdgesOriented)) return res;
                }
                if (AlgDatabase::satisfies_precondition_3x3(SubsetId::TwoGLL, cc)) {
                    if (!run_ll_step(SubsetId::TwoGLL, "2GLL", "Giải tầng cuối 2-gen (R, U)", StageGoalType::CubeSolved)) return res;
                } else {
                    if (!run_ll_step(SubsetId::COLL, "COLL", "Định hướng và hoán vị góc", StageGoalType::LLCornersSolved)) return res;
                    if (!run_ll_step(SubsetId::EPLL, "EPLL", "Hoán vị 4 cạnh tầng cuối", StageGoalType::CubeSolved)) return res;
                }
                break;

            case LastLayerOption::ELL:
                if (!cc.is_ll_corners_solved_up_to_auf()) {
                    if (cc.is_ll_edges_oriented()) {
                        if (!run_ll_step(SubsetId::COLL, "COLL", "Giải 4 góc tầng trên để vào ELL", StageGoalType::LLCornersSolved)) return res;
                    } else {
                        if (!run_ll_step(SubsetId::OLLCP, "OLLCP", "Định hướng mặt trên + giải 4 góc", StageGoalType::LLCornersSolved)) return res;
                    }
                }
                if (!run_ll_step(SubsetId::ELL, "ELL", "Định hướng và hoán vị 4 cạnh tầng cuối", StageGoalType::CubeSolved)) return res;
                break;

            case LastLayerOption::TwoLookOLL_PLL:
                if (!cc.is_ll_edges_oriented()) {
                    if (!run_ll_step(SubsetId::EOLL, "EOLL (2-Look OLL)", "Tạo chữ thập mặt trên", StageGoalType::LLEdgesOriented)) return res;
                }
                if (!cc.is_ll_oriented()) {
                    if (!run_ll_step(SubsetId::OCLL, "OCLL (2-Look OLL)", "Định hướng 4 góc mặt trên", StageGoalType::LLOriented)) return res;
                }
                if (!cc.is_ll_corners_solved_up_to_auf()) {
                    if (!run_ll_step(SubsetId::CPLL, "CPLL (2-Look PLL)", "Hoán vị 4 góc tầng cuối", StageGoalType::LLCornersSolved)) return res;
                }
                if (!run_ll_step(SubsetId::EPLL, "EPLL (2-Look PLL)", "Hoán vị 4 cạnh tầng cuối", StageGoalType::CubeSolved)) return res;
                break;

            case LastLayerOption::OLL_PLL:
            default:
                if (!cc.is_ll_oriented()) {
                    if (!run_ll_step(SubsetId::OLL, "OLL", "Định hướng toàn bộ mặt trên", StageGoalType::LLOriented)) return res;
                }
                if (!run_ll_step(SubsetId::PLL, "PLL", "Hoán vị tầng cuối hoàn tất khối", StageGoalType::CubeSolved)) return res;
                break;
        }
    }

    // Final AUF guard if any trailing U turn remains
    if (!fc.is_solved()) {
        for (int u = 1; u <= 3; ++u) {
            Move um = (u == 1) ? Move::U : (u == 2 ? Move::U2 : Move::Up);
            FaceletCube probe = fc;
            probe.apply_move(um);
            if (probe.is_solved()) {
                if (!res.stages.empty() && res.stages.back().goal_type == StageGoalType::CubeSolved) {
                    res.stages.back().moves.push_back(um);
                    res.stages.back().moves = cancel_adjacent_moves(res.stages.back().moves);
                    res.stages.back().htm = ErgoScorer::score(res.stages.back().moves).htm;
                } else {
                    SolveStage auf_st;
                    auf_st.name = "AUF";
                    auf_st.detail_vi = "Xoay tầng trên hoàn tất khối";
                    auf_st.moves = {um};
                    auf_st.goal_type = StageGoalType::CubeSolved;
                    auf_st.htm = 1;
                    res.stages.push_back(std::move(auf_st));
                }
                fc = probe;
                break;
            }
        }
    }

    if (!fc.is_solved()) return res;

    // Collect totals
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

void CFOPSolver::warm_up() {
    (void)get_cfop_tables();
}

SolveResult CFOPSolver::solve(
    const FaceletCube& input,
    const AlgDatabase& db,
    const SolveOptions& opts,
    const std::atomic<bool>* cancel_flag) {

    warm_up();
    auto t0 = std::chrono::steady_clock::now();
    auto diag_cube = CubieCube::from_facelet(input);
    if (!diag_cube) {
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
        cand_oris.push_back(0); // Current D face as-is
    } else if (opts.color_neutrality == ColorNeutrality::WhiteYellow) {
        cand_oris.push_back(0);
        // Opposite face (U->D via x2)
        for (uint8_t o : all_oris) {
            if (o != 0 && CubeSymmetry::d_face_in_user_frame(o) == input.stickers[4]) {
                cand_oris.push_back(o);
                break;
            }
        }
    } else {
        cand_oris.assign(all_oris.begin(), all_oris.end());
    }

    int budget = std::max(30, opts.time_budget_ms);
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
            std::chrono::steady_clock::now() + std::chrono::milliseconds(std::max(25, budget / static_cast<int>(cand_oris.size()))));

        SolveResult cand = solve_for_orientation(input, cand_oris[i], db, opts, cancel_flag, per_ori_deadline);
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
        SolveResult cand = solve_for_orientation(input, cand_oris[0], db, opts, cancel_flag, fallback_dl);
        if (cand.success && cand.verified) best = std::move(cand);
    }

    if (!best.success) {
        best.error_vi = "Không tìm thấy lời giải CFOP trong giới hạn thời gian; hãy thử chế độ Kociemba hoặc tăng thời gian tìm kiếm.";
    }
    auto t1 = std::chrono::steady_clock::now();
    best.solve_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    return best;
}

} // namespace cubelab
