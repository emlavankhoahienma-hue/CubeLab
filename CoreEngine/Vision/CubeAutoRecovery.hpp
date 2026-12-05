#pragma once

#include "Cube/FaceletCube.hpp"
#include "Vision/ColorClassifier.hpp"

#include <array>
#include <cstdint>
#include <utility>
#include <vector>

namespace cubelab {

struct RecoveryResult {
    bool recovered = false;
    FaceletCube cube;
    // Quarter-turns CW applied per face (U,R,F,D,L,B) to fix mis-rotated scans
    std::array<uint8_t, 6> face_rotations_cw{};
    uint8_t rotated_face_count = 0;
    // Pairs of sticker indices (0..53) whose boundary color assignments were swapped
    std::vector<std::pair<uint8_t, uint8_t>> swapped_stickers;
    CubeDiagnostic diagnostic;
    std::string summary_vi;
};

class CubeAutoRecovery {
public:
    // Attempts:
    // 1. Direct validation
    // 2. Minimum-error face orientation recovery (0..6 rotated faces)
    // 3. Low-confidence boundary sticker swap healing + face orientation recovery
    // 4. Specific physical CubeDiagnostic if impossible
    [[nodiscard]] static RecoveryResult recover_3x3(
        const ColorClassificationResult& classification);

    // Direct recovery on raw FaceletCube (e.g. from manual paint or known colors)
    [[nodiscard]] static RecoveryResult recover_face_orientations(
        const FaceletCube& raw_cube);

    [[nodiscard]] static bool recover_2x2(
        const ColorClassification2x2Result& classification,
        std::array<uint8_t, 24>& out_stickers,
        CubeDiagnostic* out_diag = nullptr);
};

} // namespace cubelab
