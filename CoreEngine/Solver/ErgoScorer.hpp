#pragma once

#include "Cube/Move.hpp"

#include <cstdint>
#include <vector>

namespace cubelab {

struct ErgoScore {
    uint16_t htm = 0;
    uint16_t qtm = 0;
    // Lower is better (fixed-point x100, e.g. 100 = 1.00 ergonomic unit)
    uint32_t cost_x100 = 0;
};

class ErgoScorer {
public:
    [[nodiscard]] static ErgoScore score(const std::vector<Move>& moves) noexcept;
    [[nodiscard]] static uint32_t move_cost_x100(Move prev, Move curr) noexcept;
};

} // namespace cubelab
