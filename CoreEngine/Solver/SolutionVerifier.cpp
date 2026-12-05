#include "Solver/SolutionVerifier.hpp"
#include "Cube/CubieCube.hpp"

namespace cubelab {

bool SolutionVerifier::verify_3x3(const FaceletCube& initial, const SolveResult& result) noexcept {
    if (!result.success) return false;

    FaceletCube fc = initial;
    for (const auto& st : result.stages) {
        fc.apply_sequence(st.moves);

        if (st.goal_type == StageGoalType::Orientation) {
            continue;
        }
        if (st.goal_type == StageGoalType::CubeSolved) {
            if (!fc.is_solved()) return false;
            continue;
        }

        auto cc_opt = CubieCube::from_facelet(fc);
        if (!cc_opt) return false;
        const CubieCube& cc = *cc_opt;

        switch (st.goal_type) {
            case StageGoalType::CrossSolved:
                if (!cc.is_cross_solved()) return false;
                break;
            case StageGoalType::XCrossSolved:
                if (!cc.is_cross_solved() || cc.solved_f2l_slots_count() < 1) return false;
                break;
            case StageGoalType::XXCrossSolved:
                if (!cc.is_cross_solved() || cc.solved_f2l_slots_count() < 2) return false;
                break;
            case StageGoalType::XXXCrossSolved:
                if (!cc.is_cross_solved() || cc.solved_f2l_slots_count() < 3) return false;
                break;
            case StageGoalType::F2LPartial:
                if (!cc.is_cross_solved() || cc.solved_f2l_slots_count() < st.target_slots) {
                    return false;
                }
                break;
            case StageGoalType::F2LSolved:
                if (!cc.is_f2l_solved()) return false;
                break;
            case StageGoalType::LLEdgesOriented:
                if (!cc.is_f2l_solved() || !cc.is_ll_edges_oriented()) return false;
                break;
            case StageGoalType::LLOriented:
                if (!cc.is_f2l_solved() || !cc.is_ll_oriented()) return false;
                break;
            case StageGoalType::LLCornersSolved:
                if (!cc.is_f2l_solved() || !cc.is_ll_edges_oriented() || !cc.is_ll_corners_solved_up_to_auf()) {
                    return false;
                }
                break;
            case StageGoalType::RouxFB:
                if (!cc.is_roux_fb_solved()) return false;
                break;
            case StageGoalType::RouxSB:
                if (!cc.is_roux_sb_solved()) return false;
                break;
            case StageGoalType::RouxCMLL:
                if (!cc.is_roux_cmll_solved_up_to_auf()) return false;
                break;
            default:
                break;
        }
    }

    return fc.is_solved();
}

bool SolutionVerifier::verify_2x2(const Cube2x2& initial, const SolveResult& result) noexcept {
    if (!result.success) return false;

    Cube2x2 c2 = initial;
    for (const auto& st : result.stages) {
        c2.apply_sequence(st.moves);
        switch (st.goal_type) {
            case StageGoalType::Orientation:
                break;
            case StageGoalType::Cube2x2FirstFace:
                if (!c2.is_first_face_oriented_on_d()) return false;
                break;
            case StageGoalType::Cube2x2FirstLayer:
                if (!c2.is_first_layer_solved_on_d()) return false;
                break;
            case StageGoalType::Cube2x2OLL:
                if (!c2.is_first_face_oriented_on_d() || !c2.is_oll_solved()) return false;
                break;
            case StageGoalType::CubeSolved:
                if (!c2.is_solved()) return false;
                break;
            default:
                break;
        }
    }
    return c2.is_solved();
}

} // namespace cubelab
