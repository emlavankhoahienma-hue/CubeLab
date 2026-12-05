#include "Vision/ColorClassifier.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>
#include <vector>

namespace cubelab {

namespace {

// Weighted perceptual distance that keeps lighting-invariant hue/chroma strong
// while preserving enough L* separation for White vs Yellow / pastel cubes.
float classification_cost(const LabColor& s, const LabColor& anchor) noexcept {
    float de = ColorScience::delta_e_2000(s, anchor);
    // Mild boost on chroma/hue consistency when both have low chroma (White vs Pastel Yellow)
    float da = s.a - anchor.a;
    float db = s.b - anchor.b;
    float chroma_diff = std::hypot(da, db);
    return de + 0.15f * chroma_diff;
}

template <size_t N, size_t PerBucket>
void solve_balanced_assignment(
    const std::array<std::array<float, 6>, N>& cost,
    const std::array<bool, N>& is_fixed,
    std::array<uint8_t, N>& labels) noexcept {

    std::array<int, 6> counts{};
    for (size_t i = 0; i < N; ++i) {
        if (is_fixed[i]) {
            ++counts[labels[i]];
        }
    }

    // Sort free items by margin (2nd best - best) descending so confident stickers pick first
    struct Item {
        size_t idx = 0;
        float margin = 0.0f;
    };
    std::vector<Item> items;
    items.reserve(N);
    for (size_t i = 0; i < N; ++i) {
        if (is_fixed[i]) continue;
        float b1 = std::numeric_limits<float>::max();
        float b2 = std::numeric_limits<float>::max();
        for (int c = 0; c < 6; ++c) {
            float v = cost[i][c];
            if (v < b1) { b2 = b1; b1 = v; }
            else if (v < b2) { b2 = v; }
        }
        items.push_back({i, b2 - b1});
    }
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
        return a.margin > b.margin;
    });

    for (const auto& it : items) {
        int best_c = -1;
        float best_v = std::numeric_limits<float>::max();
        for (int c = 0; c < 6; ++c) {
            if (counts[c] < static_cast<int>(PerBucket) && cost[it.idx][c] < best_v) {
                best_v = cost[it.idx][c];
                best_c = c;
            }
        }
        if (best_c < 0) best_c = 0;
        labels[it.idx] = static_cast<uint8_t>(best_c);
        ++counts[best_c];
    }

    // 2-opt exact pairwise swap refinement until global minimum wrt pairwise exchanges
    bool improved = true;
    int iter = 0;
    while (improved && iter++ < 64) {
        improved = false;
        for (size_t i = 0; i < N; ++i) {
            if (is_fixed[i]) continue;
            for (size_t j = i + 1; j < N; ++j) {
                if (is_fixed[j] || labels[i] == labels[j]) continue;
                uint8_t ci = labels[i];
                uint8_t cj = labels[j];
                float cur_c = cost[i][ci] + cost[j][cj];
                float swp_c = cost[i][cj] + cost[j][ci];
                if (swp_c + 1e-4f < cur_c) {
                    labels[i] = cj;
                    labels[j] = ci;
                    improved = true;
                }
            }
        }
    }
}

} // namespace

ColorClassificationResult ColorClassifier::classify_3x3(
    const std::array<LabColor, 54>& samples) noexcept {

    ColorClassificationResult res;
    std::array<LabColor, 6> anchors{};
    std::array<bool, 54> is_center{};

    for (int f = 0; f < 6; ++f) {
        size_t c_idx = static_cast<size_t>(f * 9 + 4);
        anchors[f] = samples[c_idx];
        is_center[c_idx] = true;
        res.cube.stickers[c_idx] = static_cast<uint8_t>(f);
    }

    float min_sep = std::numeric_limits<float>::max();
    for (int a = 0; a < 6; ++a) {
        for (int b = a + 1; b < 6; ++b) {
            min_sep = std::min(min_sep, ColorScience::delta_e_2000(anchors[a], anchors[b]));
        }
    }
    res.min_center_separation = min_sep;

    for (size_t i = 0; i < 54; ++i) {
        for (int c = 0; c < 6; ++c) {
            res.cost_matrix[i][c] = classification_cost(samples[i], anchors[c]);
        }
    }

    solve_balanced_assignment<54, 9>(res.cost_matrix, is_center, res.cube.stickers);

    for (size_t i = 0; i < 54; ++i) {
        if (is_center[i]) {
            res.confidence_margin[i] = 999.0f;
            continue;
        }
        uint8_t assigned = res.cube.stickers[i];
        float c_assigned = res.cost_matrix[i][assigned];
        float best_other = std::numeric_limits<float>::max();
        for (int c = 0; c < 6; ++c) {
            if (c != assigned) {
                best_other = std::min(best_other, res.cost_matrix[i][c]);
            }
        }
        res.confidence_margin[i] = best_other - c_assigned;
    }

    return res;
}

ColorClassification2x2Result ColorClassifier::classify_2x2(
    const std::array<LabColor, 24>& samples) noexcept {

    ColorClassification2x2Result res;

    // Deterministic farthest-point initialization (K-means++ style without RNG)
    std::array<LabColor, 6> centroids{};
    centroids[0] = samples[0];
    std::array<float, 24> min_d{};
    for (size_t i = 0; i < 24; ++i) {
        min_d[i] = ColorScience::delta_e_2000(samples[i], centroids[0]);
    }
    for (int k = 1; k < 6; ++k) {
        size_t far_idx = 0;
        float far_d = -1.0f;
        for (size_t i = 0; i < 24; ++i) {
            if (min_d[i] > far_d) {
                far_d = min_d[i];
                far_idx = i;
            }
        }
        centroids[k] = samples[far_idx];
        for (size_t i = 0; i < 24; ++i) {
            min_d[i] = std::min(min_d[i], ColorScience::delta_e_2000(samples[i], centroids[k]));
        }
    }

    // Refine centroids with 8 iterations of balanced-cluster Lab updates
    std::array<bool, 24> none_fixed{};
    for (int it = 0; it < 8; ++it) {
        for (size_t i = 0; i < 24; ++i) {
            for (int c = 0; c < 6; ++c) {
                res.cost_matrix[i][c] = classification_cost(samples[i], centroids[c]);
            }
        }
        solve_balanced_assignment<24, 4>(res.cost_matrix, none_fixed, res.stickers);
        for (int c = 0; c < 6; ++c) {
            float sL = 0.0f, sa = 0.0f, sb = 0.0f;
            int cnt = 0;
            for (size_t i = 0; i < 24; ++i) {
                if (res.stickers[i] == c) {
                    sL += samples[i].L;
                    sa += samples[i].a;
                    sb += samples[i].b;
                    ++cnt;
                }
            }
            if (cnt > 0) {
                centroids[c] = LabColor{sL / cnt, sa / cnt, sb / cnt};
            }
        }
    }

    for (size_t i = 0; i < 24; ++i) {
        uint8_t assigned = res.stickers[i];
        float c_assigned = res.cost_matrix[i][assigned];
        float best_other = std::numeric_limits<float>::max();
        for (int c = 0; c < 6; ++c) {
            if (c != assigned) {
                best_other = std::min(best_other, res.cost_matrix[i][c]);
            }
        }
        res.confidence_margin[i] = best_other - c_assigned;
    }

    return res;
}

} // namespace cubelab
