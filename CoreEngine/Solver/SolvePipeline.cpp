#include "Solver/SolvePipeline.hpp"
#include "Cube/CubieCube.hpp"
#include "Solver/CFOPSolver.hpp"
#include "Solver/Cube2x2Solver.hpp"
#include "Solver/ErgoScorer.hpp"
#include "Solver/KociembaSolver.hpp"
#include "Solver/RouxSolver.hpp"
#include "Solver/SolutionVerifier.hpp"

#include <chrono>

namespace cubelab {

bool SolvePipeline::load_database(const std::string& algs_bin_path) {
    return db_.load_from_file(algs_bin_path);
}

bool SolvePipeline::load_database_memory(const uint8_t* data, size_t size) {
    return db_.load_from_memory(data, size);
}

void SolvePipeline::warm_up_engines() {
    KociembaSolver::warm_up();
    CFOPSolver::warm_up();
    RouxSolver::warm_up();
    Cube2x2Solver::warm_up();
}

SolveResult SolvePipeline::solve_3x3(
    const FaceletCube& cube,
    const SolveOptions& opts,
    const std::atomic<bool>* cancel_flag) const {

    if (opts.mode == SolveMode::Roux) {
        return RouxSolver::solve(cube, db_, opts, cancel_flag);
    }
    if (opts.mode == SolveMode::CFOP) {
        return CFOPSolver::solve(cube, db_, opts, cancel_flag);
    }

    // Kociemba Optimal
    auto t0 = std::chrono::steady_clock::now();
    SolveResult res;
    CubeDiagnostic diag;
    auto cc_opt = CubieCube::from_facelet(cube, &diag);
    if (!cc_opt) {
        res.error_vi = diag.message_vi.empty() ? "Khối Rubik không hợp lệ." : diag.message_vi;
        return res;
    }
    if (cube.is_solved()) {
        res.success = true;
        res.verified = true;
        return res;
    }

    auto moves = KociembaSolver::solve(*cc_opt, 21, opts.time_budget_ms, cancel_flag);
    if (!moves) {
        if (cancel_flag && cancel_flag->load(std::memory_order_relaxed)) {
            res.cancelled = true;
        } else {
            res.error_vi = "Không tìm được lời giải Kociemba trong thời gian cho phép.";
        }
        return res;
    }

    SolveStage st;
    st.name = "Kociemba Tối ưu";
    st.detail_vi = "Lời giải máy tối ưu 2 pha";
    st.moves = std::move(*moves);
    st.goal_type = StageGoalType::CubeSolved;
    auto sc = ErgoScorer::score(st.moves);
    st.htm = sc.htm;
    res.all_moves = st.moves;
    res.stages.push_back(std::move(st));
    res.total_htm = sc.htm;
    res.total_qtm = sc.qtm;
    res.ergo_cost_x100 = sc.cost_x100;
    res.success = true;
    res.verified = SolutionVerifier::verify_3x3(cube, res);
    if (!res.verified) res.success = false;

    auto t1 = std::chrono::steady_clock::now();
    res.solve_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    return res;
}

SolveResult SolvePipeline::solve_2x2(
    const Cube2x2& cube,
    const SolveOptions& opts,
    const std::atomic<bool>* cancel_flag) const {
    return Cube2x2Solver::solve(cube, db_, opts, cancel_flag);
}

} // namespace cubelab
