#include "Cube/CubieCube.hpp"
#include "Cube/FaceletCube.hpp"
#include "Cube/Move.hpp"
#include "Solver/KociembaSolver.hpp"

#include <cstdint>
#include <iostream>
#include <random>

using namespace cubelab;

namespace {
int g_fail = 0;
void check(bool ok, const char* what) {
    if (!ok) {
        ++g_fail;
        std::cerr << "FAIL: " << what << "\n";
    }
}
} // namespace

int main() {
    // Move algebra: every outer move followed by its inverse is identity (facelet level)
    for (uint8_t m = 0; m < 54; ++m) {
        FaceletCube fc = FaceletCube::solved();
        fc.apply_move(static_cast<Move>(m));
        fc.apply_move(invert_move(static_cast<Move>(m)));
        check(fc.is_solved_canonical(), "move then inverse is identity");
    }

    // Four quarter turns of each outer face is identity; facelet <-> cubie roundtrip
    for (uint8_t m = 0; m < 18; m += 3) {
        FaceletCube fc = FaceletCube::solved();
        for (int i = 0; i < 4; ++i) fc.apply_move(static_cast<Move>(m));
        check(fc.is_solved_canonical(), "4 quarter turns identity");
    }

    std::mt19937_64 rng(12345);
    int solved_ok = 0;
    const int kN = 200;
    for (int i = 0; i < kN; ++i) {
        FaceletCube fc = FaceletCube::solved();
        for (int k = 0; k < 25; ++k) {
            fc.apply_move(make_move(static_cast<uint8_t>(rng() % 6), static_cast<uint8_t>(rng() % 3)));
        }
        auto cc = CubieCube::from_facelet(fc);
        check(cc.has_value(), "scramble is a valid cube");
        if (!cc) continue;
        check(cc->to_facelet() == fc, "facelet/cubie roundtrip");

        CubieCube via_mult = CubieCube::solved();
        (void)via_mult;

        auto sol = KociembaSolver::solve(*cc, 22, 3000);
        if (!sol) {
            check(false, "kociemba found solution");
            continue;
        }
        FaceletCube chk = fc;
        chk.apply_sequence(*sol);
        check(chk.is_solved_canonical(), "kociemba solution solves cube");
        if (chk.is_solved_canonical()) ++solved_ok;
    }
    std::cout << "kociemba solved " << solved_ok << "/" << kN << "\n";
    std::cout << (g_fail == 0 ? "ALL PASS" : "FAILURES") << "\n";
    return g_fail == 0 ? 0 : 1;
}
