#pragma once

#include "Cube/Move.hpp"
#include "Solver/AlgDatabase.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace cubelab {

enum class SolveMode : uint8_t {
    KociembaOptimal = 0,
    CFOP = 1,
    Roux = 2,
    Cube2x2Optimal = 3,
    Cube2x2Ortega = 4,
    Cube2x2CLL = 5
};

enum class CrossOption : uint8_t {
    Standard = 0,
    XCross = 1,
    XXCross = 2,
    XXXCross = 3
};

enum class F2LOption : uint8_t {
    Standard = 0,
    Keyhole = 1,
    Multislotting = 2,
    PseudoSlotting = 3,
    EdgeControl = 4
};

enum class LastSlotOption : uint8_t {
    Auto = 0,
    WV = 1,
    SV = 2,
    VLS = 3,
    OLS = 4,
    VHLS = 5,
    ZBLS = 6,
    CLS = 7
};

enum class LastLayerOption : uint8_t {
    OLL_PLL = 0,
    TwoLookOLL_PLL = 1,
    COLL_EPLL = 2,
    OLLCP_EPLL = 3,
    ZBLL = 4,
    OneLLL = 5,
    TwoGLL = 6,
    ELL = 7
};

enum class ColorNeutrality : uint8_t {
    FixedWhiteD = 0, // Canonical current D face
    WhiteYellow = 1,
    SixColor = 2
};

struct SolveOptions {
    SolveMode mode = SolveMode::CFOP;
    CrossOption cross = CrossOption::Standard;
    F2LOption f2l = F2LOption::Standard;
    LastSlotOption last_slot = LastSlotOption::Auto;
    LastLayerOption last_layer = LastLayerOption::OLL_PLL;
    ColorNeutrality color_neutrality = ColorNeutrality::SixColor;
    int time_budget_ms = 120;
};

enum class StageGoalType : uint8_t {
    Orientation = 0,
    CrossSolved,
    XCrossSolved,
    XXCrossSolved,
    XXXCrossSolved,
    F2LPartial,      // Cross + >= target_slots solved (or pseudo/multislot progress)
    F2LSolved,
    LLEdgesOriented, // F2L + LL edges oriented
    LLOriented,      // F2L + OLL solved
    LLCornersSolved, // F2L + LL edges oriented + LL corners solved up to AUF
    RouxFB,
    RouxSB,
    RouxCMLL,
    Cube2x2FirstFace,
    Cube2x2FirstLayer,
    Cube2x2OLL,
    CubeSolved
};

struct SolveStage {
    std::string name;
    std::string detail_vi;
    std::vector<Move> moves;
    StageGoalType goal_type = StageGoalType::CubeSolved;
    uint8_t target_slots = 0; // Used for F2LPartial
    uint16_t htm = 0;
};

struct SolveResult {
    bool success = false;
    bool verified = false;
    bool cancelled = false;
    std::string error_vi;
    std::vector<SolveStage> stages;
    std::vector<Move> all_moves;
    uint16_t total_htm = 0;
    uint16_t total_qtm = 0;
    uint32_t ergo_cost_x100 = 0;
    uint8_t cross_face = 3; // Canonical D=3
    double solve_ms = 0.0;
};

} // namespace cubelab
