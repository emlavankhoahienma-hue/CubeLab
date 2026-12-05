#include "Vision/CubeAutoRecovery.hpp"
#include "Cube/Cube2x2.hpp"
#include "Cube/CubieCube.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace cubelab {

namespace {

bool is_center_index(size_t idx) noexcept {
    return (idx % 9) == 4;
}

// Enumerates all face-rotation tuples of exact Hamming weight `target_weight` (0..6)
// and returns true on the first tuple that produces a valid CubieCube.
bool search_rotations_weight(
    const FaceletCube& base,
    int target_weight,
    FaceletCube& out_cube,
    std::array<uint8_t, 6>& out_rots) noexcept {

    std::array<uint8_t, 6> rots{};
    auto dfs = [&](auto& self, int face, int rem_weight, FaceletCube cur) -> bool {
        if (6 - face < rem_weight) return false;
        if (face == 6) {
            if (rem_weight != 0) return false;
            if (CubieCube::from_facelet(cur).has_value()) {
                out_cube = cur;
                out_rots = rots;
                return true;
            }
            return false;
        }
        // Option 1: 0 rotation on this face
        rots[face] = 0;
        if (self(self, face + 1, rem_weight, cur)) return true;

        // Option 2: 1, 2, 3 quarter turns CW
        if (rem_weight > 0) {
            for (uint8_t t = 1; t <= 3; ++t) {
                FaceletCube next = cur;
                next.rotate_face_only(static_cast<Face>(face), t);
                rots[face] = t;
                if (self(self, face + 1, rem_weight - 1, next)) return true;
            }
        }
        return false;
    };

    return dfs(dfs, 0, target_weight, base);
}

std::string build_recovery_summary(
    uint8_t rot_cnt,
    const std::array<uint8_t, 6>& rots,
    const std::vector<std::pair<uint8_t, uint8_t>>& swaps) {
    if (rot_cnt == 0 && swaps.empty()) {
        return "Trạng thái hợp lệ.";
    }
    static constexpr std::array<const char*, 6> kFaces = {"U", "R", "F", "D", "L", "B"};
    std::string s;
    if (rot_cnt > 0) {
        s += "Đã tự động xoay chỉnh ";
        s += std::to_string(rot_cnt);
        s += " mặt (";
        bool first = true;
        for (int f = 0; f < 6; ++f) {
            if (rots[f] != 0) {
                if (!first) s += ", ";
                s += kFaces[f];
                s += (rots[f] == 1 ? "+90°" : (rots[f] == 2 ? "+180°" : "-90°"));
                first = false;
            }
        }
        s += ")";
    }
    if (!swaps.empty()) {
        if (!s.empty()) s += "; ";
        s += "đã hiệu chỉnh ";
        s += std::to_string(swaps.size());
        s += " cặp màu biên nghi ngờ.";
    }
    return s;
}

} // namespace

RecoveryResult CubeAutoRecovery::recover_face_orientations(const FaceletCube& raw_cube) {
    RecoveryResult res;
    res.cube = raw_cube;

    for (int w = 0; w <= 6; ++w) {
        if (search_rotations_weight(raw_cube, w, res.cube, res.face_rotations_cw)) {
            res.recovered = true;
            res.rotated_face_count = static_cast<uint8_t>(w);
            res.diagnostic.code = CubeDiagnostic::Code::Valid;
            res.summary_vi = build_recovery_summary(res.rotated_face_count, res.face_rotations_cw, {});
            return res;
        }
    }

    (void)CubieCube::from_facelet(raw_cube, &res.diagnostic);
    return res;
}

RecoveryResult CubeAutoRecovery::recover_3x3(const ColorClassificationResult& classification) {
    // Stage 1: Pure face-orientation recovery (0..6 rotated faces, preferring minimal user error)
    RecoveryResult rot_res = recover_face_orientations(classification.cube);
    if (rot_res.recovered) {
        return rot_res;
    }

    // Stage 2: Boundary color-swap healing on lowest-confidence stickers
    struct CandSticker {
        uint8_t idx;
        float margin;
    };
    std::vector<CandSticker> ambiguous;
    ambiguous.reserve(48);
    for (uint8_t i = 0; i < 54; ++i) {
        if (!is_center_index(i)) {
            ambiguous.push_back({i, classification.confidence_margin[i]});
        }
    }
    std::sort(ambiguous.begin(), ambiguous.end(), [](const CandSticker& a, const CandSticker& b) {
        return a.margin < b.margin;
    });
    const size_t kPool = std::min<size_t>(14, ambiguous.size());

    struct SwapCand {
        uint8_t i;
        uint8_t j;
        float penalty;
    };
    std::vector<SwapCand> swaps;
    for (size_t a = 0; a < kPool; ++a) {
        for (size_t b = a + 1; b < kPool; ++b) {
            uint8_t i = ambiguous[a].idx;
            uint8_t j = ambiguous[b].idx;
            uint8_t ci = classification.cube.stickers[i];
            uint8_t cj = classification.cube.stickers[j];
            if (ci == cj) continue;
            float penalty = (classification.cost_matrix[i][cj] + classification.cost_matrix[j][ci]) -
                            (classification.cost_matrix[i][ci] + classification.cost_matrix[j][cj]);
            if (penalty <= 32.0f) {
                swaps.push_back({i, j, penalty});
            }
        }
    }
    std::sort(swaps.begin(), swaps.end(), [](const SwapCand& a, const SwapCand& b) {
        return a.penalty < b.penalty;
    });

    // Try 1-pair swaps combined with 0..2 face rotations (prioritizing 0 rotations first!)
    const size_t max_swaps = std::min<size_t>(32, swaps.size());
    for (int max_w = 0; max_w <= 2; ++max_w) {
        for (size_t s = 0; s < max_swaps; ++s) {
            FaceletCube fc = classification.cube;
            std::swap(fc.stickers[swaps[s].i], fc.stickers[swaps[s].j]);

            RecoveryResult res;
            if (search_rotations_weight(fc, max_w, res.cube, res.face_rotations_cw)) {
                res.recovered = true;
                res.rotated_face_count = static_cast<uint8_t>(max_w);
                res.swapped_stickers = {{swaps[s].i, swaps[s].j}};
                res.diagnostic.code = CubeDiagnostic::Code::Valid;
                res.summary_vi = build_recovery_summary(
                    res.rotated_face_count, res.face_rotations_cw, res.swapped_stickers);
                return res;
            }
        }
    }

    // Try 2-pair swaps among the top 6 lowest-penalty swaps (with 0..1 face rotations)
    const size_t top_s = std::min<size_t>(6, swaps.size());
    for (int w = 0; w <= 1; ++w) {
        for (size_t a = 0; a < top_s; ++a) {
            for (size_t b = a + 1; b < top_s; ++b) {
                if (swaps[a].i == swaps[b].i || swaps[a].i == swaps[b].j ||
                    swaps[a].j == swaps[b].i || swaps[a].j == swaps[b].j) {
                    continue;
                }
                FaceletCube fc = classification.cube;
                std::swap(fc.stickers[swaps[a].i], fc.stickers[swaps[a].j]);
                std::swap(fc.stickers[swaps[b].i], fc.stickers[swaps[b].j]);

                RecoveryResult res;
                if (search_rotations_weight(fc, w, res.cube, res.face_rotations_cw)) {
                    res.recovered = true;
                    res.rotated_face_count = static_cast<uint8_t>(w);
                    res.swapped_stickers = {{swaps[a].i, swaps[a].j}, {swaps[b].i, swaps[b].j}};
                    res.diagnostic.code = CubeDiagnostic::Code::Valid;
                    res.summary_vi = build_recovery_summary(
                        res.rotated_face_count, res.face_rotations_cw, res.swapped_stickers);
                    return res;
                }
            }
        }
    }

    // Stage 3: Unrecoverable -> return exact physical diagnostic
    RecoveryResult fail;
    fail.cube = classification.cube;
    (void)CubieCube::from_facelet(classification.cube, &fail.diagnostic);
    if (!swaps.empty() && swaps[0].penalty < 10.0f) {
        fail.diagnostic.message_vi += " Có thể hai màu gần nhau bị nhầm (ví dụ Đỏ/Cam hoặc Trắng/Vàng).";
    }
    fail.summary_vi = fail.diagnostic.message_vi;
    return fail;
}

bool CubeAutoRecovery::recover_2x2(
    const ColorClassification2x2Result& classification,
    std::array<uint8_t, 24>& out_stickers,
    CubeDiagnostic* out_diag) {
    out_stickers = classification.stickers;
    if (Cube2x2::from_facelets(out_stickers, out_diag).has_value()) {
        return true;
    }

    struct Cand { uint8_t idx; float margin; };
    std::vector<Cand> cands;
    for (uint8_t i = 0; i < 24; ++i) {
        cands.push_back({i, classification.confidence_margin[i]});
    }
    std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) {
        return a.margin < b.margin;
    });

    const size_t pool = std::min<size_t>(10, cands.size());
    float best_pen = std::numeric_limits<float>::max();
    std::pair<uint8_t, uint8_t> best_pair{0, 0};
    bool found = false;

    for (size_t a = 0; a < pool; ++a) {
        for (size_t b = a + 1; b < pool; ++b) {
            uint8_t i = cands[a].idx;
            uint8_t j = cands[b].idx;
            uint8_t ci = classification.stickers[i];
            uint8_t cj = classification.stickers[j];
            if (ci == cj) continue;
            float pen = (classification.cost_matrix[i][cj] + classification.cost_matrix[j][ci]) -
                        (classification.cost_matrix[i][ci] + classification.cost_matrix[j][cj]);
            if (pen < best_pen && pen <= 30.0f) {
                auto test = classification.stickers;
                std::swap(test[i], test[j]);
                if (Cube2x2::from_facelets(test).has_value()) {
                    best_pen = pen;
                    best_pair = {i, j};
                    found = true;
                }
            }
        }
    }
    if (found) {
        std::swap(out_stickers[best_pair.first], out_stickers[best_pair.second]);
        if (out_diag) out_diag->code = CubeDiagnostic::Code::Valid;
        return true;
    }
    return false;
}

} // namespace cubelab
