#pragma once

#include "Cube/CubieCube.hpp"
#include "Cube/Move.hpp"

#include <atomic>
#include <cstdint>
#include <optional>
#include <vector>

namespace cubelab {

class KociembaSolver {
public:
    static void warm_up();

    // Solves any valid CubieCube to <= max_depth HTM (typically <= 20..21).
    // Supports cooperative cancellation via cancel_flag.
    [[nodiscard]] static std::optional<std::vector<Move>> solve(
        const CubieCube& cube,
        int max_depth = 21,
        int time_budget_ms = 60,
        const std::atomic<bool>* cancel_flag = nullptr);
};

} // namespace cubelab
