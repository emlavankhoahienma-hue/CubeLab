#pragma once

#include "Cube/Cube2x2.hpp"
#include "Cube/FaceletCube.hpp"
#include "Solver/SolveResult.hpp"

namespace cubelab {

class SolutionVerifier {
public:
    [[nodiscard]] static bool verify_3x3(const FaceletCube& initial, const SolveResult& result) noexcept;
    [[nodiscard]] static bool verify_2x2(const Cube2x2& initial, const SolveResult& result) noexcept;
};

} // namespace cubelab
