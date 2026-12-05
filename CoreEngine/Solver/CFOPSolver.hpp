#pragma once

#include "Cube/CubieCube.hpp"
#include "Cube/FaceletCube.hpp"
#include "Solver/AlgDatabase.hpp"
#include "Solver/SolveResult.hpp"

#include <atomic>

namespace cubelab {

class CFOPSolver {
public:
    static void warm_up();

    [[nodiscard]] static SolveResult solve(
        const FaceletCube& input,
        const AlgDatabase& db,
        const SolveOptions& opts,
        const std::atomic<bool>* cancel_flag = nullptr);
};

} // namespace cubelab
