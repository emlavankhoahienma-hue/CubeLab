#pragma once

#include "Cube/Cube2x2.hpp"
#include "Cube/FaceletCube.hpp"
#include "Solver/AlgDatabase.hpp"
#include "Solver/SolveResult.hpp"

#include <atomic>
#include <string>

namespace cubelab {

class SolvePipeline {
public:
    SolvePipeline() = default;

    [[nodiscard]] bool load_database(const std::string& algs_bin_path);
    [[nodiscard]] bool load_database_memory(const uint8_t* data, size_t size);
    [[nodiscard]] bool is_database_loaded() const noexcept { return db_.is_loaded(); }
    [[nodiscard]] const AlgDatabase& database() const noexcept { return db_; }

    void warm_up_engines();

    [[nodiscard]] SolveResult solve_3x3(
        const FaceletCube& cube,
        const SolveOptions& opts,
        const std::atomic<bool>* cancel_flag = nullptr) const;

    [[nodiscard]] SolveResult solve_2x2(
        const Cube2x2& cube,
        const SolveOptions& opts,
        const std::atomic<bool>* cancel_flag = nullptr) const;

private:
    AlgDatabase db_;
};

} // namespace cubelab
