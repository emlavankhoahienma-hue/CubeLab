#pragma once

#include "Cube/Cube2x2.hpp"
#include "Solver/AlgDatabase.hpp"
#include "Solver/SolveResult.hpp"

#include <atomic>

namespace cubelab {

class Cube2x2Solver {
public:
    static void warm_up();

    [[nodiscard]] static SolveResult solve(
        const Cube2x2& input,
        const AlgDatabase& db,
        const SolveOptions& opts,
        const std::atomic<bool>* cancel_flag = nullptr);
};

} // namespace cubelab
