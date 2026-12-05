#pragma once

#include "Cube/FaceletCube.hpp"
#include "Vision/ColorScience.hpp"

#include <array>
#include <cstdint>

namespace cubelab {

struct ColorClassificationResult {
    FaceletCube cube;
    // DeltaE2000 cost from each of 54 stickers to each of the 6 center anchors (0..5)
    std::array<std::array<float, 6>, 54> cost_matrix{};
    // Second-best cost minus assigned cost for each sticker (smaller = more ambiguous)
    std::array<float, 54> confidence_margin{};
    float min_center_separation = 0.0f;
};

struct ColorClassification2x2Result {
    std::array<uint8_t, 24> stickers{};
    std::array<std::array<float, 6>, 24> cost_matrix{};
    std::array<float, 24> confidence_margin{};
};

class ColorClassifier {
public:
    // Classifies 54 Lab samples anchored to the 6 center stickers (indices 4,13,22,31,40,49),
    // enforcing exact 9-stickers-per-color global min-cost balanced assignment.
    [[nodiscard]] static ColorClassificationResult classify_3x3(
        const std::array<LabColor, 54>& samples) noexcept;

    // Classifies 24 Lab samples (2x2 cube, no centers) via Lab clustering + 4x6 balanced assignment.
    [[nodiscard]] static ColorClassification2x2Result classify_2x2(
        const std::array<LabColor, 24>& samples) noexcept;
};

} // namespace cubelab
