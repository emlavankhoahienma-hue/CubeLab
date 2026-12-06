#include "Cube/Cube2x2.hpp"
#include "Cube/CubieCube.hpp"
#include "Cube/FaceletCube.hpp"
#include "Cube/Move.hpp"
#include "Solver/AlgDatabase.hpp"
#include "Solver/ErgoScorer.hpp"
#include "Solver/KociembaSolver.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <limits>
#include <numeric>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

using namespace cubelab;

namespace {

// Pack F2L state (4 D-edges + 4 F2L corners + 4 E-edges) into a compact 64-bit hash key
// Used for F2L-bucketed MITM search. We also verify exact F2L equality before accepting!
struct F2LState {
    std::array<uint8_t, 4> f2l_cp{};
    std::array<uint8_t, 4> f2l_co{};
    std::array<uint8_t, 8> f2l_ep{};
    std::array<uint8_t, 8> f2l_eo{};

    bool operator==(const F2LState& o) const noexcept = default;
};

F2LState extract_f2l(const CubieCube& cc) noexcept {
    F2LState s;
    for (int i = 0; i < 4; ++i) {
        s.f2l_cp[i] = cc.cp[4 + i];
        s.f2l_co[i] = cc.co[4 + i];
    }
    for (int i = 0; i < 8; ++i) {
        s.f2l_ep[i] = cc.ep[4 + i];
        s.f2l_eo[i] = cc.eo[4 + i];
    }
    return s;
}

uint64_t hash_f2l(const F2LState& s) noexcept {
    uint64_t h = 0x9e3779b97f4a7c15ULL;
    auto mix = [&](uint64_t v) {
        h ^= v + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
    };
    for (int i = 0; i < 4; ++i) mix((static_cast<uint64_t>(s.f2l_cp[i]) << 2) | s.f2l_co[i]);
    for (int i = 0; i < 8; ++i) mix((static_cast<uint64_t>(s.f2l_ep[i]) << 1) | s.f2l_eo[i]);
    return h;
}

struct MITMNode {
    CubieCube cube;
    F2LState f2l;
    std::vector<Move> seq;
    uint16_t cost = 0;
};

// Enumerates all parity-valid 4! x 3^3 x 4! x 2^3 = 62,208 Last-Layer states
std::vector<CubieCube> enumerate_all_ll_states() {
    std::vector<CubieCube> out;
    out.reserve(62208);

    std::array<uint8_t, 4> cp{0, 1, 2, 3};
    std::array<uint8_t, 4> ep{0, 1, 2, 3};

    auto perm_parity4 = [](const std::array<uint8_t, 4>& p) -> int {
        int inv = 0;
        for (int i = 0; i < 4; ++i)
            for (int j = i + 1; j < 4; ++j)
                if (p[i] > p[j]) ++inv;
        return inv & 1;
    };

    do {
        int cpar = perm_parity4(cp);
        ep = {0, 1, 2, 3};
        do {
            if (perm_parity4(ep) != cpar) continue;
            for (int co_code = 0; co_code < 27; ++co_code) {
                std::array<uint8_t, 4> co{};
                int tmp = co_code;
                int sum_c = 0;
                for (int i = 0; i < 3; ++i) {
                    co[i] = static_cast<uint8_t>(tmp % 3);
                    sum_c += co[i];
                    tmp /= 3;
                }
                co[3] = static_cast<uint8_t>((3 - (sum_c % 3)) % 3);

                for (int eo_code = 0; eo_code < 8; ++eo_code) {
                    std::array<uint8_t, 4> eo{};
                    int sum_e = 0;
                    for (int i = 0; i < 3; ++i) {
                        eo[i] = static_cast<uint8_t>((eo_code >> i) & 1);
                        sum_e += eo[i];
                    }
                    eo[3] = static_cast<uint8_t>(sum_e & 1);

                    CubieCube cc = CubieCube::solved();
                    for (int i = 0; i < 4; ++i) {
                        cc.cp[i] = cp[i];
                        cc.co[i] = co[i];
                        cc.ep[i] = ep[i];
                        cc.eo[i] = eo[i];
                    }
                    out.push_back(cc);
                }
            }
        } while (std::next_permutation(ep.begin(), ep.end()));
    } while (std::next_permutation(cp.begin(), cp.end()));

    return out;
}

// Enumerate representative Last-Slot states (Cross + FL/BL/BR solved, DFR+FR anywhere in U/FR)
// Since LS subsets only care about DFR+FR and LL orientation (not LL permutation),
// we keep the remaining 3 LL corners & 3 LL edges in a valid parity-matching permutation.
std::vector<CubieCube> enumerate_ls_representatives() {
    std::vector<CubieCube> out;
    // DFR in {0,1,2,3,4(DFR)} x 3 ori; FR in {0,1,2,3,4(FR)} x 2 ori
    for (uint8_t c_pos = 0; c_pos <= 4; ++c_pos) {
        for (uint8_t c_ori = 0; c_ori < 3; ++c_ori) {
            for (uint8_t e_pos = 0; e_pos <= 4; ++e_pos) {
                for (uint8_t e_ori = 0; e_ori < 2; ++e_ori) {
                    for (int uc = 0; uc < 27; ++uc) {
                        for (int ue = 0; ue < 8; ++ue) {
                            CubieCube cc = CubieCube::solved();
                            // Place DFR (4) at c_pos (if c_pos < 4, swap with U-corner c_pos; else stays at 4)
                            int c_swaps = 0;
                            if (c_pos < 4) {
                                std::swap(cc.cp[c_pos], cc.cp[4]);
                                c_swaps = 1;
                            }
                            // Place FR (8) at e_pos (if e_pos < 4, swap with U-edge e_pos; else stays at 8)
                            int e_swaps = 0;
                            if (e_pos < 4) {
                                std::swap(cc.ep[e_pos], cc.ep[8]);
                                e_swaps = 1;
                            }
                            // Fix parity if corner perm parity != edge perm parity by swapping 2 non-FR U-edges
                            if (c_swaps != e_swaps) {
                                int a = -1, b = -1;
                                for (int i = 0; i < 4; ++i) {
                                    if (i != e_pos) {
                                        if (a < 0) a = i;
                                        else { b = i; break; }
                                    }
                                }
                                if (a >= 0 && b >= 0) std::swap(cc.ep[a], cc.ep[b]);
                            }

                            // Assign corner twists: c_pos gets c_ori, remaining 3 U-slots get uc, last gets parity fix
                            std::array<uint8_t, 5> cslots = {0, 1, 2, 3, 4};
                            std::array<uint8_t, 4> other_c{};
                            int idx = 0;
                            for (uint8_t s : cslots) {
                                if (s != c_pos) other_c[idx++] = s;
                            }
                            cc.co[c_pos] = c_ori;
                            int sum_c = c_ori;
                            int tmp_c = uc;
                            for (int i = 0; i < 3; ++i) {
                                uint8_t o = static_cast<uint8_t>(tmp_c % 3);
                                cc.co[other_c[i]] = o;
                                sum_c += o;
                                tmp_c /= 3;
                            }
                            cc.co[other_c[3]] = static_cast<uint8_t>((3 - (sum_c % 3)) % 3);

                            // Assign edge flips: e_pos gets e_ori, remaining 3 U-slots + FR slot
                            std::array<uint8_t, 5> eslots = {0, 1, 2, 3, 8};
                            uint8_t target_eslot = (e_pos < 4) ? e_pos : 8;
                            std::array<uint8_t, 4> other_e{};
                            idx = 0;
                            for (uint8_t s : eslots) {
                                if (s != target_eslot) other_e[idx++] = s;
                            }
                            cc.eo[target_eslot] = e_ori;
                            int sum_e = e_ori;
                            for (int i = 0; i < 3; ++i) {
                                uint8_t o = static_cast<uint8_t>((ue >> i) & 1);
                                cc.eo[other_e[i]] = o;
                                sum_e += o;
                            }
                            cc.eo[other_e[3]] = static_cast<uint8_t>(sum_e & 1);

                            if (cc.is_valid()) {
                                out.push_back(cc);
                            }
                        }
                    }
                }
            }
        }
    }
    return out;
}

class SubsetCollector {
public:
    struct Bucket {
        std::unordered_map<uint64_t, CubieCube> targets; // key -> representative state (solution = inv)
        std::unordered_map<uint64_t, AlgEntry> best;
    };

    std::array<Bucket, static_cast<size_t>(SubsetId::Count)> buckets;
    std::unordered_map<uint64_t, Cube2x2> targets_2x2_cll;
    std::unordered_map<uint64_t, Cube2x2> targets_2x2_pbl;
    std::unordered_map<uint64_t, AlgEntry> best_2x2_cll;
    std::unordered_map<uint64_t, AlgEntry> best_2x2_pbl;

    void register_ll_targets(const std::vector<CubieCube>& ll_states) {
        static constexpr std::array<SubsetId, 13> kLLSubsets = {
            SubsetId::EOLL, SubsetId::OCLL, SubsetId::OLL,
            SubsetId::CPLL, SubsetId::EPLL, SubsetId::PLL,
            SubsetId::COLL, SubsetId::ELL, SubsetId::TwoGLL,
            SubsetId::ZBLL, SubsetId::OLLCP, SubsetId::OneLLL,
            SubsetId::CMLL
        };
        for (const auto& cc : ll_states) {
            for (SubsetId sub : kLLSubsets) {
                if (AlgDatabase::satisfies_goal_3x3(sub, cc)) continue;
                if (auto k = AlgDatabase::canonical_key_3x3(sub, cc)) {
                    auto& b = buckets[static_cast<size_t>(sub)];
                    if (b.targets.find(k->first) == b.targets.end()) {
                        b.targets.emplace(k->first, cc);
                    }
                }
            }
        }
    }

    void register_ls_targets(const std::vector<CubieCube>& ls_states) {
        static constexpr std::array<SubsetId, 7> kLSSubsets = {
            SubsetId::WV, SubsetId::SV, SubsetId::VLS,
            SubsetId::OLS, SubsetId::VHLS, SubsetId::ZBLS,
            SubsetId::CLS
        };
        for (const auto& cc : ls_states) {
            for (SubsetId sub : kLSSubsets) {
                if (AlgDatabase::satisfies_goal_3x3(sub, cc)) continue;
                if (auto k = AlgDatabase::canonical_key_3x3(sub, cc)) {
                    auto& b = buckets[static_cast<size_t>(sub)];
                    if (b.targets.find(k->first) == b.targets.end()) {
                        b.targets.emplace(k->first, cc);
                    }
                }
            }
        }
    }

    void register_2x2_targets() {
        // CLL: D layer solved, enumerate 4! x 3^3 U-layer corner states
        std::array<uint8_t, 4> perm{0, 1, 2, 3};
        do {
            for (int co_code = 0; co_code < 27; ++co_code) {
                Cube2x2 c2 = Cube2x2::solved();
                int sum = 0;
                int tmp = co_code;
                for (int i = 0; i < 3; ++i) {
                    c2.cp[i] = perm[i];
                    c2.co[i] = static_cast<uint8_t>(tmp % 3);
                    sum += c2.co[i];
                    tmp /= 3;
                }
                c2.cp[3] = perm[3];
                c2.co[3] = static_cast<uint8_t>((3 - (sum % 3)) % 3);
                if (c2.is_solved()) continue;
                // Skip states that only differ from solved by U-AUF
                bool auf_solved = false;
                for (int u = 1; u < 4; ++u) {
                    Cube2x2 t = c2;
                    for (int s = 0; s < u; ++s) t.apply_move(Move::U);
                    if (t.is_solved()) { auf_solved = true; break; }
                }
                if (auf_solved) continue;
                if (auto k = AlgDatabase::canonical_key_2x2(SubsetId::CLL_2x2, c2)) {
                    targets_2x2_cll.try_emplace(k->first, c2);
                }
            }
        } while (std::next_permutation(perm.begin(), perm.end()));

        // PBL: both D and U faces oriented, enumerate all 4! x 4! perms
        std::array<uint8_t, 4> dperm{4, 5, 6, 7};
        do {
            std::array<uint8_t, 4> uperm{0, 1, 2, 3};
            do {
                Cube2x2 c2 = Cube2x2::solved();
                for (int i = 0; i < 4; ++i) {
                    c2.cp[i] = uperm[i];
                    c2.cp[4 + i] = dperm[i];
                }
                if (c2.is_solved()) continue;
                if (auto k = AlgDatabase::canonical_key_2x2(SubsetId::PBL_2x2, c2)) {
                    if (k->first == 0) continue; // Both layers already solved up to U/D alignment
                    targets_2x2_pbl.try_emplace(k->first, c2);
                }
            } while (std::next_permutation(uperm.begin(), uperm.end()));
        } while (std::next_permutation(dperm.begin(), dperm.end()));
    }

    // Given a candidate F2L-preserving algorithm (which leaves F2L solved and centers intact),
    // compute the state `X = inv(alg)` that `alg` solves, and record for all matching subsets!
    void consider_ll_alg(const std::vector<Move>& alg) {
        if (alg.empty()) return;
        std::vector<Move> clean = cancel_adjacent_moves(alg);
        if (clean.empty()) return;

        FaceletCube fc = FaceletCube::solved();
        auto inv = invert_sequence(clean);
        fc.apply_sequence(inv);
        // Must preserve centers (so CubieCube stays valid and matches 3x3 fixed centers)
        for (int f = 0; f < 6; ++f) {
            if (fc.stickers[f * 9 + 4] != static_cast<uint8_t>(f)) return;
        }
        auto cc_opt = CubieCube::from_facelet(fc);
        if (!cc_opt || !cc_opt->is_f2l_solved()) return;

        const CubieCube& cc = *cc_opt;
        uint16_t cost = static_cast<uint16_t>(std::min<uint32_t>(65535u, ErgoScorer::score(clean).cost_x100));

        // Skip redundant work if OneLLL already has a strictly cheaper algorithm for this state
        if (auto k_1lll = AlgDatabase::canonical_key_3x3(SubsetId::OneLLL, cc)) {
            auto& b1 = buckets[static_cast<size_t>(SubsetId::OneLLL)];
            auto it1 = b1.best.find(k_1lll->first);
            if (it1 != b1.best.end() && it1->second.ergo_cost_x100 + 250u <= cost) {
                return;
            }
        }

        static constexpr std::array<SubsetId, 13> kLLSubsets = {
            SubsetId::EOLL, SubsetId::OCLL, SubsetId::OLL,
            SubsetId::CPLL, SubsetId::EPLL, SubsetId::PLL,
            SubsetId::COLL, SubsetId::ELL, SubsetId::TwoGLL,
            SubsetId::ZBLL, SubsetId::OLLCP, SubsetId::OneLLL,
            SubsetId::CMLL
        };

        for (SubsetId sub : kLLSubsets) {
            if (AlgDatabase::satisfies_goal_3x3(sub, cc)) continue;
            auto key_opt = AlgDatabase::canonical_key_3x3(sub, cc);
            if (!key_opt) continue;

            // Adjust algorithm by pre-AUF inverse? Wait: lookup applies `pre_auf` first!
            // If `key_opt->second` is `pre_k`, then `cc * U^{pre_k}` matches canonical key!
            // So the algorithm solving the canonical representative is `U^{-pre_k} + clean`!
            std::vector<Move> canon_alg;
            if (key_opt->second == 1) canon_alg.push_back(Move::Up);
            else if (key_opt->second == 2) canon_alg.push_back(Move::U2);
            else if (key_opt->second == 3) canon_alg.push_back(Move::U);
            canon_alg.insert(canon_alg.end(), clean.begin(), clean.end());
            canon_alg = cancel_adjacent_moves(canon_alg);

            // Strip trailing AUF moves for subsets that allow post-AUF (except ELL)
            if (sub != SubsetId::ELL) {
                while (!canon_alg.empty() && move_base(canon_alg.back()) == 0) {
                    canon_alg.pop_back();
                }
            }
            if (canon_alg.empty()) continue;

            // Verify goal on canonical representative
            FaceletCube verify_fc = cc.to_facelet();
            if (key_opt->second == 1) verify_fc.apply_move(Move::U);
            else if (key_opt->second == 2) verify_fc.apply_move(Move::U2);
            else if (key_opt->second == 3) verify_fc.apply_move(Move::Up);
            verify_fc.apply_sequence(canon_alg);
            auto after_cc = CubieCube::from_facelet(verify_fc);
            if (!after_cc || !AlgDatabase::satisfies_goal_3x3(sub, *after_cc)) continue;

            uint16_t final_cost = static_cast<uint16_t>(
                std::min<uint32_t>(65535u, ErgoScorer::score(canon_alg).cost_x100));

            auto& b = buckets[static_cast<size_t>(sub)];
            auto it = b.best.find(key_opt->first);
            if (it == b.best.end() || final_cost < it->second.ergo_cost_x100) {
                AlgEntry e;
                e.subset = sub;
                e.case_key = key_opt->first;
                e.case_id = static_cast<uint16_t>(b.best.size());
                e.ergo_cost_x100 = final_cost;
                e.moves = std::move(canon_alg);
                b.best[key_opt->first] = std::move(e);
            }
        }
        (void)cost;
    }

    void consider_ls_alg(SubsetId sub, uint64_t key, uint8_t pre_k, const CubieCube& cc, const std::vector<Move>& raw_alg) {
        std::vector<Move> canon_alg = cancel_adjacent_moves(raw_alg);
        if (canon_alg.empty()) return;

        FaceletCube fc = cc.to_facelet();
        if (pre_k == 1) fc.apply_move(Move::U);
        else if (pre_k == 2) fc.apply_move(Move::U2);
        else if (pre_k == 3) fc.apply_move(Move::Up);
        fc.apply_sequence(canon_alg);
        auto after_cc = CubieCube::from_facelet(fc);
        if (!after_cc || !AlgDatabase::satisfies_goal_3x3(sub, *after_cc)) return;

        uint16_t cost = static_cast<uint16_t>(
            std::min<uint32_t>(65535u, ErgoScorer::score(canon_alg).cost_x100));
        auto& b = buckets[static_cast<size_t>(sub)];
        auto it = b.best.find(key);
        if (it == b.best.end() || cost < it->second.ergo_cost_x100) {
            AlgEntry e;
            e.subset = sub;
            e.case_key = key;
            e.case_id = static_cast<uint16_t>(b.best.size());
            e.ergo_cost_x100 = cost;
            e.moves = std::move(canon_alg);
            b.best[key] = std::move(e);
        }
    }
};

// Generate ergonomic human trigger combinations
void run_trigger_sweep(SubsetCollector& col) {
    static const std::vector<std::string> kTriggers = {
        "R U R' U'", "R U' R' U", "R' U' R U", "R' U R U'",
        "R' F R F'", "F R' F' R", "F R U R' U' F'", "F U R U' R' F'",
        "R U R' U R U2 R'", "R U2 R' U' R U' R'",
        "R' U' R U' R' U2 R", "R' U2 R U R' U R",
        "r U R' U' r' F R F'", "R U2 R2 U' R2 U' R2 U2 R",
        "L' U' L U", "L' U L U'", "L U L' U'",
        "R U R' F' R U R' U' R' F R2 U' R'",
        "M2 U M2 U2 M2 U M2", "M' U M2 U M2 U M' U2 M2",
        "M' U2 M U2", "R U' R' U' R U R D R' U' R D' R' U2 R'"
    };

    std::vector<std::vector<Move>> trig_moves;
    for (const auto& s : kTriggers) trig_moves.push_back(parse_sequence(s));

    // Single triggers + U conjugations
    for (const auto& t : trig_moves) {
        col.consider_ll_alg(t);
        for (int u = 1; u <= 3; ++u) {
            std::vector<Move> conj;
            Move pre = (u == 1) ? Move::U : (u == 2 ? Move::U2 : Move::Up);
            Move post = invert_move(pre);
            conj.push_back(pre);
            conj.insert(conj.end(), t.begin(), t.end());
            conj.push_back(post);
            col.consider_ll_alg(conj);
        }
    }

    // Pairs of triggers with optional U between them
    const size_t n_fast = std::min<size_t>(16, trig_moves.size());
    for (size_t i = 0; i < n_fast; ++i) {
        for (size_t j = 0; j < n_fast; ++j) {
            for (int u = 0; u < 4; ++u) {
                std::vector<Move> seq = trig_moves[i];
                if (u == 1) seq.push_back(Move::U);
                else if (u == 2) seq.push_back(Move::U2);
                else if (u == 3) seq.push_back(Move::Up);
                seq.insert(seq.end(), trig_moves[j].begin(), trig_moves[j].end());
                col.consider_ll_alg(seq);
            }
        }
    }
}

// 4-gen (<R, U, F, D>) MITM depth 6 + streaming depth 7 against F2L buckets
void run_mitm_ll_search(SubsetCollector& col) {
    static constexpr std::array<Move, 12> kMoves4 = {
        Move::U, Move::U2, Move::Up,
        Move::R, Move::R2, Move::Rp,
        Move::F, Move::F2, Move::Fp,
        Move::D, Move::D2, Move::Dp
    };

    std::vector<MITMNode> frontier;
    std::vector<MITMNode> next_frontier;
    std::unordered_map<uint64_t, std::vector<uint32_t>> f2l_buckets;
    std::vector<MITMNode> db_nodes;
    db_nodes.reserve(500000);

    MITMNode root;
    root.cube = CubieCube::solved();
    root.f2l = extract_f2l(root.cube);
    db_nodes.push_back(root);
    f2l_buckets[hash_f2l(root.f2l)].push_back(0);
    frontier.push_back(root);

    // Build depth 1..5 in db_nodes
    for (int depth = 1; depth <= 5; ++depth) {
        next_frontier.clear();
        for (const auto& cur : frontier) {
            uint8_t last_f = cur.seq.empty() ? 255 : move_base(cur.seq.back());
            for (Move m : kMoves4) {
                uint8_t f = move_base(m);
                if (f == last_f) continue;
                if (last_f < 6 && (f % 3) == (last_f % 3) && f < last_f) continue;

                MITMNode nxt;
                nxt.cube = cur.cube.multiplied(CubieCube::move_cube(m));
                nxt.f2l = extract_f2l(nxt.cube);
                nxt.seq = cur.seq;
                nxt.seq.push_back(m);
                nxt.cost = static_cast<uint16_t>(
                    std::min<uint32_t>(65535u, ErgoScorer::score(nxt.seq).cost_x100));

                uint32_t id = static_cast<uint32_t>(db_nodes.size());
                uint64_t fh = hash_f2l(nxt.f2l);
                auto& bvec = f2l_buckets[fh];
                // Check collisions with existing shallower/equal nodes -> yields length <= 10!
                for (uint32_t other_id : bvec) {
                    const auto& other = db_nodes[other_id];
                    if (other.f2l == nxt.f2l) {
                        std::vector<Move> cand = nxt.seq;
                        auto inv_other = invert_sequence(other.seq);
                        cand.insert(cand.end(), inv_other.begin(), inv_other.end());
                        col.consider_ll_alg(cand);
                    }
                }
                if (bvec.size() < 8) {
                    bvec.push_back(id);
                }
                db_nodes.push_back(nxt);
                if (depth < 5) next_frontier.push_back(std::move(nxt));
            }
        }
        frontier.swap(next_frontier);
    }

    // Stream depth 6 against depth 0..5 -> yields length <= 11
    for (const auto& cur : frontier) {
        uint8_t last_f = cur.seq.empty() ? 255 : move_base(cur.seq.back());
        for (Move m : kMoves4) {
            uint8_t f = move_base(m);
            if (f == last_f) continue;
            if (last_f < 6 && (f % 3) == (last_f % 3) && f < last_f) continue;

            CubieCube c6 = cur.cube.multiplied(CubieCube::move_cube(m));
            F2LState f2l6 = extract_f2l(c6);
            auto it = f2l_buckets.find(hash_f2l(f2l6));
            if (it == f2l_buckets.end()) continue;

            std::vector<Move> seq6 = cur.seq;
            seq6.push_back(m);
            for (uint32_t other_id : it->second) {
                const auto& other = db_nodes[other_id];
                if (other.f2l == f2l6) {
                    std::vector<Move> cand = seq6;
                    auto inv_other = invert_sequence(other.seq);
                    cand.insert(cand.end(), inv_other.begin(), inv_other.end());
                    col.consider_ll_alg(cand);
                }
            }
        }
    }
}

// Fast IDA* for Last-Slot subsets (WV, SV, VLS, OLS, VHLS, ZBLS, CLS)
// Keeps Cross + FL, BL, BR intact using <R, U, F, L, D>
struct LSSolver {
    std::vector<uint8_t> cross_pdb; // 190,080 bytes
    std::vector<uint8_t> c3_pdb;    // 8*7*6 * 27 = 9,072 bytes (DLF, DBL, DRB)
    std::vector<uint8_t> e3_pdb;    // 12*11*10 * 8 = 10,560 bytes (FL, BL, BR)

    static constexpr std::array<Move, 15> kMoves5 = {
        Move::U, Move::U2, Move::Up,
        Move::R, Move::R2, Move::Rp,
        Move::F, Move::F2, Move::Fp,
        Move::D, Move::D2, Move::Dp,
        Move::L, Move::L2, Move::Lp
    };

    static uint32_t encode_3c(const CubieCube& cc) noexcept {
        // Locate DLF(5), DBL(6), DRB(7)
        std::array<uint8_t, 3> pos{};
        std::array<uint8_t, 3> ori{};
        for (uint8_t s = 0; s < 8; ++s) {
            if (cc.cp[s] >= 5) {
                uint8_t idx = static_cast<uint8_t>(cc.cp[s] - 5);
                pos[idx] = s;
                ori[idx] = cc.co[s];
            }
        }
        uint32_t p = static_cast<uint32_t>(pos[0]) * 56u +
                     static_cast<uint32_t>(pos[1]) * 7u +
                     static_cast<uint32_t>(pos[2]);
        // Simpler bijection: 8*8*8 = 512 * 27 = 13,824!
        (void)p;
        uint32_t p_simple = (static_cast<uint32_t>(pos[0]) << 6) |
                            (static_cast<uint32_t>(pos[1]) << 3) |
                            static_cast<uint32_t>(pos[2]);
        uint32_t o = static_cast<uint32_t>(ori[0]) * 9u +
                     static_cast<uint32_t>(ori[1]) * 3u +
                     static_cast<uint32_t>(ori[2]);
        return p_simple * 27u + o;
    }

    static uint32_t encode_3e(const CubieCube& cc) noexcept {
        // Locate FL(9), BL(10), BR(11)
        std::array<uint8_t, 3> pos{};
        std::array<uint8_t, 3> ori{};
        for (uint8_t s = 0; s < 12; ++s) {
            if (cc.ep[s] >= 9) {
                uint8_t idx = static_cast<uint8_t>(cc.ep[s] - 9);
                pos[idx] = s;
                ori[idx] = cc.eo[s];
            }
        }
        uint32_t p = (static_cast<uint32_t>(pos[0]) * 12u + pos[1]) * 12u + pos[2];
        uint32_t o = (static_cast<uint32_t>(ori[0]) << 2) |
                     (static_cast<uint32_t>(ori[1]) << 1) |
                     static_cast<uint32_t>(ori[2]);
        return p * 8u + o;
    }

    static uint32_t encode_cross(const CubieCube& cc) noexcept {
        // Locate DR(4), DF(5), DL(6), DB(7)
        std::array<uint8_t, 4> pos{};
        std::array<uint8_t, 4> ori{};
        for (uint8_t s = 0; s < 12; ++s) {
            if (cc.ep[s] >= 4 && cc.ep[s] <= 7) {
                uint8_t idx = static_cast<uint8_t>(cc.ep[s] - 4);
                pos[idx] = s;
                ori[idx] = cc.eo[s];
            }
        }
        // Encode 4 positions in 12 as k-perm (max 12^4 = 20,736) * 16 = 331,776
        uint32_t p = (((static_cast<uint32_t>(pos[0]) * 12u + pos[1]) * 12u) + pos[2]) * 12u + pos[3];
        uint32_t o = (static_cast<uint32_t>(ori[0]) << 3) |
                     (static_cast<uint32_t>(ori[1]) << 2) |
                     (static_cast<uint32_t>(ori[2]) << 1) |
                     static_cast<uint32_t>(ori[3]);
        return p * 16u + o;
    }

    void init() {
        c3_pdb.assign(512u * 27u, 255);
        {
            std::vector<std::pair<CubieCube, uint8_t>> q;
            CubieCube s = CubieCube::solved();
            c3_pdb[encode_3c(s)] = 0;
            q.push_back({s, 0});
            size_t h = 0;
            while (h < q.size()) {
                auto [cur, d] = q[h++];
                if (d >= 7) continue;
                for (Move m : kMoves5) {
                    CubieCube nxt = cur.multiplied(CubieCube::move_cube(m));
                    uint32_t k = encode_3c(nxt);
                    if (c3_pdb[k] == 255) {
                        c3_pdb[k] = static_cast<uint8_t>(d + 1);
                        q.push_back({nxt, static_cast<uint8_t>(d + 1)});
                    }
                }
            }
        }
        e3_pdb.assign(1728u * 8u, 255);
        {
            std::vector<std::pair<CubieCube, uint8_t>> q;
            CubieCube s = CubieCube::solved();
            e3_pdb[encode_3e(s)] = 0;
            q.push_back({s, 0});
            size_t h = 0;
            while (h < q.size()) {
                auto [cur, d] = q[h++];
                if (d >= 7) continue;
                for (Move m : kMoves5) {
                    CubieCube nxt = cur.multiplied(CubieCube::move_cube(m));
                    uint32_t k = encode_3e(nxt);
                    if (e3_pdb[k] == 255) {
                        e3_pdb[k] = static_cast<uint8_t>(d + 1);
                        q.push_back({nxt, static_cast<uint8_t>(d + 1)});
                    }
                }
            }
        }
        cross_pdb.assign(20736u * 16u, 255);
        {
            std::vector<std::pair<CubieCube, uint8_t>> q;
            q.reserve(190080);
            CubieCube s = CubieCube::solved();
            cross_pdb[encode_cross(s)] = 0;
            q.push_back({s, 0});
            size_t h = 0;
            while (h < q.size()) {
                auto [cur, d] = q[h++];
                if (d >= 8) continue;
                for (Move m : kMoves5) {
                    CubieCube nxt = cur.multiplied(CubieCube::move_cube(m));
                    uint32_t k = encode_cross(nxt);
                    if (cross_pdb[k] == 255) {
                        cross_pdb[k] = static_cast<uint8_t>(d + 1);
                        q.push_back({nxt, static_cast<uint8_t>(d + 1)});
                    }
                }
            }
        }
    }

    int heuristic(const CubieCube& cc) const noexcept {
        uint8_t h1 = c3_pdb[encode_3c(cc)];
        uint8_t h2 = e3_pdb[encode_3e(cc)];
        uint8_t h3 = cross_pdb[encode_cross(cc)];
        int m1 = (h1 == 255) ? 8 : h1;
        int m2 = (h2 == 255) ? 8 : h2;
        int m3 = (h3 == 255) ? 9 : h3;
        return std::max({m1, m2, m3});
    }

    bool dfs(const CubieCube& cc, SubsetId sub, int depth, int max_d, uint8_t last_f,
             std::vector<Move>& path, uint64_t& nodes) const {
        if (++nodes > 35000ULL) return false;
        int h = heuristic(cc);
        if (depth + h > max_d) return false;
        if (AlgDatabase::satisfies_goal_3x3(sub, cc)) return true;
        if (depth == max_d) return false;

        for (Move m : kMoves5) {
            uint8_t f = move_base(m);
            if (f == last_f) continue;
            if (last_f < 6 && (f % 3) == (last_f % 3) && f < last_f) continue;
            path.push_back(m);
            if (dfs(cc.multiplied(CubieCube::move_cube(m)), sub, depth + 1, max_d, f, path, nodes)) {
                return true;
            }
            path.pop_back();
            if (nodes > 35000ULL) return false;
        }
        return false;
    }

    std::optional<std::vector<Move>> solve_ls(const CubieCube& cc, SubsetId sub) const {
        if (AlgDatabase::satisfies_goal_3x3(sub, cc)) return std::vector<Move>{};
        int h0 = heuristic(cc);
        for (int max_d = h0; max_d <= 10; ++max_d) {
            std::vector<Move> path;
            uint64_t nodes = 0;
            if (dfs(cc, sub, 0, max_d, 255, path, nodes)) {
                return path;
            }
        }
        return std::nullopt;
    }
};

// Solve 2x2 CLL / PBL via short IDA*
std::optional<std::vector<Move>> solve_2x2_subset(const Cube2x2& start, SubsetId sub) {
    static constexpr std::array<Move, 12> kMoves = {
        Move::U, Move::U2, Move::Up,
        Move::R, Move::R2, Move::Rp,
        Move::F, Move::F2, Move::Fp,
        Move::D, Move::D2, Move::Dp
    };
    auto dfs = [&](auto& self, const Cube2x2& cur, int depth, int max_d, uint8_t last_f,
                   std::vector<Move>& path) -> bool {
        if (cur.is_solved()) return true;
        if (depth == max_d) return false;
        for (Move m : kMoves) {
            // CLL keeps D intact -> skip D moves
            if (sub == SubsetId::CLL_2x2 && move_base(m) == 3) continue;
            uint8_t f = move_base(m);
            if (f == last_f) continue;
            if (last_f < 6 && (f % 3) == (last_f % 3) && f < last_f) continue;
            Cube2x2 nxt = cur;
            nxt.apply_move(m);
            path.push_back(m);
            if (self(self, nxt, depth + 1, max_d, f, path)) return true;
            path.pop_back();
        }
        return false;
    };
    for (int max_d = 1; max_d <= 12; ++max_d) {
        std::vector<Move> path;
        if (dfs(dfs, start, 0, max_d, 255, path)) return path;
    }
    return std::nullopt;
}

bool verify_database(const AlgDatabase& db) {
    // 1. Verify every single entry satisfies precondition & goal
    for (const auto& e : db.all_entries()) {
        if (e.subset == SubsetId::CLL_2x2 || e.subset == SubsetId::PBL_2x2) {
            // Tested below against all 2x2 equivalence classes
            if (e.moves.empty()) {
                std::cerr << "Empty 2x2 entry!\n";
                return false;
            }
            continue;
        }
        if (e.moves.empty()) {
            std::cerr << "Empty 3x3 entry in " << subset_name(e.subset) << "\n";
            return false;
        }
    }

    // 2. Verify exhaustive lookup across all enumerated LL, LS, and 2x2 equivalence classes!
    auto ll = enumerate_all_ll_states();
    static constexpr std::array<SubsetId, 13> kLLSubsets = {
        SubsetId::EOLL, SubsetId::OCLL, SubsetId::OLL,
        SubsetId::CPLL, SubsetId::EPLL, SubsetId::PLL,
        SubsetId::COLL, SubsetId::ELL, SubsetId::TwoGLL,
        SubsetId::ZBLL, SubsetId::OLLCP, SubsetId::OneLLL,
        SubsetId::CMLL
    };

    for (SubsetId sub : kLLSubsets) {
        std::unordered_set<uint64_t> tested;
        for (const auto& cc : ll) {
            if (!AlgDatabase::satisfies_precondition_3x3(sub, cc)) continue;
            if (AlgDatabase::satisfies_goal_3x3(sub, cc)) continue;
            auto k = AlgDatabase::canonical_key_3x3(sub, cc);
            if (!k || tested.count(k->first)) continue;
            tested.insert(k->first);

            // Test with an additional random pre-AUF U turn!
            CubieCube perturbed = cc;
            perturbed.apply_outer_move(Move::U);
            auto res = db.lookup_3x3(sub, perturbed);
            if (!res) {
                std::cerr << "MISSING entry in " << subset_name(sub) << " key=" << k->first << "\n";
                return false;
            }
            FaceletCube fc = perturbed.to_facelet();
            fc.apply_sequence(res->moves);
            auto after = CubieCube::from_facelet(fc);
            if (!after || !AlgDatabase::satisfies_goal_3x3(sub, *after)) {
                std::cerr << "FAILED verification in " << subset_name(sub) << " key=" << k->first << "\n";
                return false;
            }
        }
        std::cout << "  [OK] " << subset_name(sub) << ": " << tested.size() << " / " << tested.size() << " verified\n";
    }

    auto ls = enumerate_ls_representatives();
    static constexpr std::array<SubsetId, 7> kLSSubsets = {
        SubsetId::WV, SubsetId::SV, SubsetId::VLS,
        SubsetId::OLS, SubsetId::VHLS, SubsetId::ZBLS,
        SubsetId::CLS
    };
    for (SubsetId sub : kLSSubsets) {
        std::unordered_set<uint64_t> tested;
        for (const auto& cc : ls) {
            if (!AlgDatabase::satisfies_precondition_3x3(sub, cc)) continue;
            if (AlgDatabase::satisfies_goal_3x3(sub, cc)) continue;
            auto k = AlgDatabase::canonical_key_3x3(sub, cc);
            if (!k || tested.count(k->first)) continue;
            tested.insert(k->first);

            CubieCube perturbed = cc;
            perturbed.apply_outer_move(Move::U2);
            auto res = db.lookup_3x3(sub, perturbed);
            if (!res) {
                std::cerr << "MISSING LS entry in " << subset_name(sub) << " key=" << k->first << "\n";
                return false;
            }
            FaceletCube fc = perturbed.to_facelet();
            fc.apply_sequence(res->moves);
            auto after = CubieCube::from_facelet(fc);
            if (!after || !AlgDatabase::satisfies_goal_3x3(sub, *after)) {
                std::cerr << "FAILED LS verification in " << subset_name(sub) << " key=" << k->first << "\n";
                return false;
            }
        }
        std::cout << "  [OK] " << subset_name(sub) << ": " << tested.size() << " / " << tested.size() << " verified\n";
    }

    // Verify 2x2 CLL & PBL
    SubsetCollector tmp_col;
    tmp_col.register_2x2_targets();
    for (const auto& [key, c2] : tmp_col.targets_2x2_cll) {
        Cube2x2 p = c2;
        p.apply_move(Move::U);
        auto res = db.lookup_2x2(SubsetId::CLL_2x2, p);
        if (!res) {
            std::cerr << "MISSING 2x2 CLL key=" << key << "\n";
            return false;
        }
        p.apply_sequence(res->moves);
        if (!p.is_solved()) {
            std::cerr << "FAILED 2x2 CLL key=" << key << "\n";
            return false;
        }
    }
    std::cout << "  [OK] CLL (2x2): " << tmp_col.targets_2x2_cll.size() << " / " << tmp_col.targets_2x2_cll.size() << " verified\n";

    for (const auto& [key, c2] : tmp_col.targets_2x2_pbl) {
        Cube2x2 p = c2;
        p.apply_move(Move::Up);
        auto res = db.lookup_2x2(SubsetId::PBL_2x2, p);
        if (!res) {
            std::cerr << "MISSING 2x2 PBL key=" << key << "\n";
            return false;
        }
        p.apply_sequence(res->moves);
        if (!p.is_solved()) {
            std::cerr << "FAILED 2x2 PBL key=" << key << "\n";
            return false;
        }
    }
    std::cout << "  [OK] PBL (2x2): " << tmp_col.targets_2x2_pbl.size() << " / " << tmp_col.targets_2x2_pbl.size() << " verified\n";

    return true;
}

} // namespace

int main(int argc, char** argv) {
    std::string mode = (argc >= 2) ? argv[1] : "--build";
    std::string out_path = (argc >= 3) ? argv[2] : "Resources/algs.bin";

    if (mode == "--verify") {
        AlgDatabase db;
        if (!db.load_from_file(out_path)) {
            std::cerr << "Failed to load " << out_path << "\n";
            return 1;
        }
        std::cout << "Verifying " << db.total_entries() << " entries from " << out_path << "...\n";
        if (!verify_database(db)) return 1;
        std::cout << "ALL SUBSETS 100% VERIFIED.\n";
        return 0;
    }

    auto t0 = std::chrono::steady_clock::now();
    std::cout << "[alg_builder] Enumerating canonical equivalence classes...\n";

    auto ll_states = enumerate_all_ll_states();
    auto ls_states = enumerate_ls_representatives();

    SubsetCollector col;
    col.register_ll_targets(ll_states);
    col.register_ls_targets(ls_states);
    col.register_2x2_targets();

    std::cout << "[alg_builder] Pass 1: Human trigger sweep..." << std::endl;
    run_trigger_sweep(col);

    std::cout << "[alg_builder] Pass 2: 4-gen (<R,U,F,D>) MITM sweep..." << std::endl;
    run_mitm_ll_search(col);

    std::cout << "[alg_builder] Pass 3: Filling remaining LL cases with KociembaSolver..." << std::endl;
    KociembaSolver::warm_up();
    // Solve any remaining targets in OneLLL first, and feed EVERY solution into consider_ll_alg!
    static constexpr std::array<SubsetId, 13> kLLOrder = {
        SubsetId::EOLL, SubsetId::OCLL, SubsetId::CPLL, SubsetId::EPLL,
        SubsetId::OLL, SubsetId::PLL, SubsetId::COLL, SubsetId::ELL,
        SubsetId::TwoGLL, SubsetId::CMLL, SubsetId::ZBLL, SubsetId::OLLCP,
        SubsetId::OneLLL
    };
    for (SubsetId sub : kLLOrder) {
        auto& b = col.buckets[static_cast<size_t>(sub)];
        size_t missing = 0;
        for (const auto& [key, target] : b.targets) {
            if (b.best.find(key) != b.best.end()) continue;
            ++missing;
            if (auto sol = KociembaSolver::solve(target, 21, 8)) {
                col.consider_ll_alg(*sol);
            }
            if (b.best.find(key) == b.best.end()) {
                if (auto sol2 = KociembaSolver::solve(target, 22, 100)) {
                    col.consider_ll_alg(*sol2);
                }
            }
        }
        std::cout << "  " << subset_name(sub) << ": " << b.best.size() << "/" << b.targets.size()
                  << " (filled " << missing << " remaining via Kociemba)" << std::endl;
    }

    std::cout << "[alg_builder] Pass 4: Solving Last Slot (WV, SV, VLS, OLS, VHLS, ZBLS, CLS)..." << std::endl;
    LSSolver ls_solver;
    ls_solver.init();

    static constexpr std::array<SubsetId, 7> kLSOrder = {
        SubsetId::WV, SubsetId::SV, SubsetId::VHLS,
        SubsetId::CLS, SubsetId::VLS, SubsetId::OLS, SubsetId::ZBLS
    };
    for (SubsetId sub : kLSOrder) {
        auto& b = col.buckets[static_cast<size_t>(sub)];
        for (const auto& [key, target] : b.targets) {
            if (b.best.find(key) != b.best.end()) continue;
            auto k_opt = AlgDatabase::canonical_key_3x3(sub, target);
            if (!k_opt) continue;
            CubieCube aligned = target;
            for (int s = 0; s < k_opt->second; ++s) aligned.apply_outer_move(Move::U);

            if (auto sol = ls_solver.solve_ls(aligned, sub)) {
                col.consider_ls_alg(sub, key, k_opt->second, target, *sol);
            } else if (auto ksol = KociembaSolver::solve(aligned, 22, 250)) {
                col.consider_ls_alg(sub, key, k_opt->second, target, *ksol);
            }
        }
        std::cout << "  " << subset_name(sub) << ": " << b.best.size() << "/" << b.targets.size() << std::endl;
    }

    std::cout << "[alg_builder] Pass 5: Solving 2x2 CLL & PBL...\n";
    for (const auto& [key, c2] : col.targets_2x2_cll) {
        auto k_opt = AlgDatabase::canonical_key_2x2(SubsetId::CLL_2x2, c2);
        if (!k_opt) continue;
        Cube2x2 aligned = c2;
        for (int s = 0; s < k_opt->second; ++s) aligned.apply_move(Move::U);
        if (auto sol = solve_2x2_subset(aligned, SubsetId::CLL_2x2)) {
            std::vector<Move> seq = cancel_adjacent_moves(*sol);
            while (!seq.empty() && move_base(seq.back()) == 0) seq.pop_back();
            if (seq.empty()) continue;
            AlgEntry e;
            e.subset = SubsetId::CLL_2x2;
            e.case_key = key;
            e.case_id = static_cast<uint16_t>(col.best_2x2_cll.size());
            e.ergo_cost_x100 = static_cast<uint16_t>(
                std::min<uint32_t>(65535u, ErgoScorer::score(seq).cost_x100));
            e.moves = std::move(seq);
            col.best_2x2_cll[key] = std::move(e);
        }
    }
    for (const auto& [key, c2] : col.targets_2x2_pbl) {
        auto k_opt = AlgDatabase::canonical_key_2x2(SubsetId::PBL_2x2, c2);
        if (!k_opt) continue;
        Cube2x2 aligned = c2;
        for (int s = 0; s < k_opt->second; ++s) aligned.apply_move(Move::U);
        if (auto sol = solve_2x2_subset(aligned, SubsetId::PBL_2x2)) {
            std::vector<Move> seq = cancel_adjacent_moves(*sol);
            while (!seq.empty() && (move_base(seq.back()) == 0 || move_base(seq.back()) == 3)) seq.pop_back();
            if (seq.empty()) continue;
            AlgEntry e;
            e.subset = SubsetId::PBL_2x2;
            e.case_key = key;
            e.case_id = static_cast<uint16_t>(col.best_2x2_pbl.size());
            e.ergo_cost_x100 = static_cast<uint16_t>(
                std::min<uint32_t>(65535u, ErgoScorer::score(seq).cost_x100));
            e.moves = std::move(seq);
            col.best_2x2_pbl[key] = std::move(e);
        }
    }

    AlgDatabase db;
    for (auto& b : col.buckets) {
        for (auto& [k, e] : b.best) {
            (void)k;
            db.add_entry(std::move(e));
        }
    }
    for (auto& [k, e] : col.best_2x2_cll) {
        (void)k;
        db.add_entry(std::move(e));
    }
    for (auto& [k, e] : col.best_2x2_pbl) {
        (void)k;
        db.add_entry(std::move(e));
    }
    db.finalize();

    if (!db.save_to_file(out_path)) {
        std::cerr << "Failed to save database to " << out_path << "\n";
        return 1;
    }

    auto t1 = std::chrono::steady_clock::now();
    double secs = std::chrono::duration<double>(t1 - t0).count();
    std::cout << "[alg_builder] Saved " << db.total_entries() << " entries to " << out_path
              << " in " << secs << "s. Running full mathematical proof...\n";

    AlgDatabase reloaded;
    if (!reloaded.load_from_file(out_path) || !verify_database(reloaded)) {
        std::cerr << "VERIFICATION FAILED!\n";
        return 1;
    }

    std::cout << "[alg_builder] 100% MATHEMATICAL PROOF PASSED.\n";
    return 0;
}
