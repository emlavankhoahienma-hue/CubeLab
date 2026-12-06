#include "Cube/Cube2x2.hpp"
#include "Cube/CubieCube.hpp"
#include "Cube/FaceletCube.hpp"
#include "Cube/Move.hpp"
#include "Cube/Symmetry.hpp"
#include "Solver/AlgDatabase.hpp"
#include "Solver/CFOPSolver.hpp"
#include "Solver/Cube2x2Solver.hpp"
#include "Solver/KociembaSolver.hpp"
#include "Solver/RouxSolver.hpp"
#include "Solver/SolutionVerifier.hpp"
#include "Solver/SolvePipeline.hpp"
#include "Vision/ColorClassifier.hpp"
#include "Vision/ColorScience.hpp"
#include "Vision/CubeAutoRecovery.hpp"

#include <atomic>
#include <cstdint>
#include <iostream>
#include <random>
#include <sys/resource.h>
#include <thread>
#include <vector>

using namespace cubelab;

namespace {

int g_failures = 0;

void check(bool cond, const char* msg) {
    if (!cond) {
        ++g_failures;
        if (g_failures <= 30) {
            std::cerr << "[FAIL] " << msg << "\n";
        }
    }
}

FaceletCube random_3x3(std::mt19937_64& rng, int len = 25) {
    FaceletCube fc = FaceletCube::solved();
    uint8_t lf = 255;
    for (int i = 0; i < len; ++i) {
        uint8_t f = static_cast<uint8_t>(rng() % 6);
        while (f == lf) f = static_cast<uint8_t>(rng() % 6);
        lf = f;
        fc.apply_move(make_move(f, static_cast<uint8_t>(rng() % 3)));
    }
    return fc;
}

Cube2x2 random_2x2(std::mt19937_64& rng, int len = 14) {
    Cube2x2 c2 = Cube2x2::solved();
    uint8_t lf = 255;
    for (int i = 0; i < len; ++i) {
        uint8_t f = static_cast<uint8_t>(rng() % 6);
        while (f == lf) f = static_cast<uint8_t>(rng() % 6);
        lf = f;
        c2.apply_move(make_move(f, static_cast<uint8_t>(rng() % 3)));
    }
    return c2;
}

size_t peak_rss_mb() {
    struct rusage ru{};
    if (getrusage(RUSAGE_SELF, &ru) != 0) return 0;
#ifdef __APPLE__
    return static_cast<size_t>(ru.ru_maxrss) / (1024u * 1024u);
#else
    return static_cast<size_t>(ru.ru_maxrss) / 1024u;
#endif
}

} // namespace

int main(int argc, char** argv) {
    std::string db_path = (argc >= 2) ? argv[1] : "Resources/algs.bin";

    SolvePipeline pipeline;
    bool loaded = pipeline.load_database(db_path);
    check(loaded, "Load Resources/algs.bin");
    if (!loaded) {
        std::cerr << "Cannot load database at " << db_path << "\n";
        return 1;
    }
    pipeline.warm_up_engines();
    std::cout << "[Suite] Loaded algs.bin entries: " << pipeline.database().total_entries() << std::endl;

    std::mt19937_64 rng(0x20261205ULL);

    // 1. Kociemba: 2,000 random scrambles
    {
        int pass = 0;
        for (int i = 0; i < 2000; ++i) {
            FaceletCube fc = random_3x3(rng);
            SolveOptions opts;
            opts.mode = SolveMode::KociembaOptimal;
            opts.time_budget_ms = 600;
            SolveResult r = pipeline.solve_3x3(fc, opts);
            if (r.success && r.verified && SolutionVerifier::verify_3x3(fc, r)) {
                ++pass;
            } else {
                std::cerr << "[DIAG CFOP] i=" << i << " cross=" << int(opts.cross)
                          << " f2l=" << int(opts.f2l) << " ls=" << int(opts.last_slot)
                          << " ll=" << int(opts.last_layer) << " err=" << r.error_vi << "\n";
            }
        }
        std::cout << "[Gate] Kociemba 2,000 scrambles: " << pass << "/2000" << std::endl;
        check(pass == 2000, "Kociemba 2000/2000");
    }

    // 2. CFOP + Advanced Human Modes: 2,000 random scrambles across all configurations
    {
        int pass = 0;
        const int kCases = 2000;
        for (int i = 0; i < kCases; ++i) {
            FaceletCube fc = random_3x3(rng);
            SolveOptions opts;
            opts.mode = SolveMode::CFOP;
            opts.cross = static_cast<CrossOption>(i % 4);          // Standard, X-Cross, XX-Cross, XXX-Cross
            opts.f2l = static_cast<F2LOption>(i % 5);              // Standard, Keyhole, Multislotting, Pseudo, EdgeCtrl
            opts.last_slot = static_cast<LastSlotOption>(i % 8);   // Auto, WV, SV, VLS, OLS, VHLS, ZBLS, CLS
            opts.last_layer = static_cast<LastLayerOption>(i % 8); // OLL_PLL, 2Look, COLL, OLLCP, ZBLL, 1LLL, 2GLL, ELL
            opts.color_neutrality = (i % 4 >= 2) ? ColorNeutrality::WhiteYellow : ColorNeutrality::SixColor;
            opts.time_budget_ms = 800;

            SolveResult r = pipeline.solve_3x3(fc, opts);
            if (r.success && r.verified && SolutionVerifier::verify_3x3(fc, r)) {
                ++pass;
            } else {
                std::cerr << "[DIAG CFOP] i=" << i << " cross=" << int(opts.cross)
                          << " f2l=" << int(opts.f2l) << " ls=" << int(opts.last_slot)
                          << " ll=" << int(opts.last_layer) << " err=" << r.error_vi << "\n";
            }
        }
        std::cout << "[Gate] CFOP & Advanced 2,000 scrambles: " << pass << "/2000" << std::endl;
        check(pass == kCases, "CFOP 2000/2000");
    }

    // 3. Roux: 1,000 random scrambles
    {
        int pass = 0;
        for (int i = 0; i < 1000; ++i) {
            FaceletCube fc = random_3x3(rng);
            SolveOptions opts;
            opts.mode = SolveMode::Roux;
            opts.color_neutrality = ColorNeutrality::SixColor;
            opts.time_budget_ms = 800;
            SolveResult r = pipeline.solve_3x3(fc, opts);
            if (r.success && r.verified && SolutionVerifier::verify_3x3(fc, r)) {
                ++pass;
            } else {
                std::cerr << "[DIAG CFOP] i=" << i << " cross=" << int(opts.cross)
                          << " f2l=" << int(opts.f2l) << " ls=" << int(opts.last_slot)
                          << " ll=" << int(opts.last_layer) << " err=" << r.error_vi << "\n";
            }
        }
        std::cout << "[Gate] Roux 1,000 scrambles: " << pass << "/1000" << std::endl;
        check(pass == 1000, "Roux 1000/1000");
    }

    // 4. 2x2 Modes (Optimal, Ortega PBL, CLL): 1,200 scrambles (400 each)
    {
        int pass = 0;
        for (int i = 0; i < 1200; ++i) {
            Cube2x2 c2 = random_2x2(rng);
            SolveOptions opts;
            opts.mode = (i % 3 == 0) ? SolveMode::Cube2x2Optimal
                                     : (i % 3 == 1 ? SolveMode::Cube2x2Ortega : SolveMode::Cube2x2CLL);
            SolveResult r = pipeline.solve_2x2(c2, opts);
            if (r.success && r.verified && SolutionVerifier::verify_2x2(c2, r)) {
                ++pass;
            }
        }
        std::cout << "[Gate] 2x2 (Optimal/Ortega/CLL) 1,200 scrambles: " << pass << "/1200" << std::endl;
        check(pass == 1200, "2x2 1200/1200");
    }

    // 5. Adversarial Inputs & Diagnostics
    {
        // Solved cube
        SolveOptions cfop_opts;
        cfop_opts.mode = SolveMode::CFOP;
        cfop_opts.time_budget_ms = 800;
        SolveResult r0 = pipeline.solve_3x3(FaceletCube::solved(), cfop_opts);
        check(r0.success && r0.total_htm == 0, "Solved cube returns 0 HTM");

        // 1-move away across all 18 outer moves
        for (uint8_t m = 0; m < 18; ++m) {
            FaceletCube fc = FaceletCube::solved();
            fc.apply_move(static_cast<Move>(m));
            SolveOptions k_opts;
            k_opts.mode = SolveMode::KociembaOptimal;
            k_opts.time_budget_ms = 500;
            SolveResult rm = pipeline.solve_3x3(fc, k_opts);
            if (!(rm.success && rm.total_htm == 1 && rm.verified)) {
                std::cerr << "[DIAG 1-move] m=" << int(m) << " (" << move_to_string(static_cast<Move>(m))
                          << ") success=" << rm.success << " htm=" << rm.total_htm
                          << " verified=" << rm.verified << " seq=" << sequence_to_string(rm.all_moves) << "\n";
            }
            check(rm.success && rm.total_htm == 1 && rm.verified, "1-move Kociemba optimal");
        }

        // Superflip
        FaceletCube superflip = FaceletCube::solved();
        superflip.apply_sequence(parse_sequence("U R2 F B R B2 R U2 L B2 R U' D' R2 F R' L B2 U2 F2"));
        SolveResult rsf = pipeline.solve_3x3(superflip, cfop_opts);
        check(rsf.success && rsf.verified, "Superflip CFOP solved");

        // Checkerboard
        FaceletCube checker = FaceletCube::solved();
        checker.apply_sequence(parse_sequence("U2 D2 R2 L2 F2 B2"));
        SolveResult rcb = pipeline.solve_3x3(checker, cfop_opts);
        if (!(rcb.success && rcb.verified)) {
            std::cerr << "[DIAG Checker] success=" << rcb.success << " verified=" << rcb.verified
                      << " err=" << rcb.error_vi << " stages=" << rcb.stages.size() << "\n";
        }
        check(rcb.success && rcb.verified, "Checkerboard CFOP solved");

        // Twisted corner
        CubieCube twisted = CubieCube::solved();
        twisted.co[0] = 1;
        CubeDiagnostic d1;
        check(!twisted.is_valid(&d1) && d1.code == CubeDiagnostic::Code::CornerTwistParity, "Twisted corner diag");

        // Flipped edge
        CubieCube flipped = CubieCube::solved();
        flipped.eo[0] = 1;
        CubeDiagnostic d2;
        check(!flipped.is_valid(&d2) && d2.code == CubeDiagnostic::Code::EdgeFlipParity, "Flipped edge diag");

        // Swapped 2 corners (parity)
        CubieCube swapped = CubieCube::solved();
        std::swap(swapped.cp[0], swapped.cp[1]);
        CubeDiagnostic d3;
        check(!swapped.is_valid(&d3) && d3.code == CubeDiagnostic::Code::PermutationParity, "Swapped parity diag");

        // Duplicate sticker count
        FaceletCube dup = FaceletCube::solved();
        dup.stickers[0] = 1;
        CubeDiagnostic d4;
        check(!CubieCube::from_facelet(dup, &d4).has_value() && d4.code == CubeDiagnostic::Code::InvalidStickerCount,
              "Duplicate sticker diag");

        std::cout << "[Gate] Adversarial & diagnostic tests complete.\n";
    }

    // 6. Cooperative cancellation + Multi-threaded concurrency stress
    {
        std::atomic<bool> pre_cancel{true};
        SolveOptions opts;
        opts.mode = SolveMode::CFOP;
        opts.cross = CrossOption::XXCross;
        SolveResult rc = pipeline.solve_3x3(random_3x3(rng), opts, &pre_cancel);
        check(rc.cancelled && !rc.success, "Pre-cancelled solve aborts immediately");

        std::atomic<int> mt_ok{0};
        std::vector<std::thread> threads;
        for (int t = 0; t < 4; ++t) {
            threads.emplace_back([&, t]() {
                std::mt19937_64 trng(1000ULL + static_cast<uint64_t>(t));
                for (int k = 0; k < 25; ++k) {
                    FaceletCube fc = random_3x3(trng);
                    SolveOptions topts;
                    topts.mode = (k % 2 == 0) ? SolveMode::KociembaOptimal : SolveMode::CFOP;
                    topts.time_budget_ms = 1200;
                    SolveResult r = pipeline.solve_3x3(fc, topts);
                    if (r.success && r.verified) ++mt_ok;
                }
            });
        }
        for (auto& th : threads) th.join();
        check(mt_ok.load() == 100, "Multi-threaded concurrent solves 100/100");
        std::cout << "[Gate] Multi-threaded stress: " << mt_ok.load() << "/100\n";
    }

    // 7. Vision, Color Science & Auto-Recovery Stress Suite (2,000+ cases)
    {
        // Palettes: Standard, Pastel/Macaron, Warm-shifted, Cool-shifted
        const std::array<std::array<RGB8, 6>, 4> palettes = {{
            {{ {245,245,245}, {200,25,30}, {0,155,70}, {250,215,0}, {255,115,0}, {0,80,205} }}, // Standard
            {{ {242,238,230}, {225,135,145}, {140,210,175}, {245,230,155}, {245,180,125}, {135,175,230} }}, // Pastel
            {{ {255,235,205}, {220,45,35}, {35,165,65}, {255,205,40}, {255,120,25}, {25,95,185} }}, // Warm tungsten
            {{ {225,238,255}, {180,30,45}, {0,165,110}, {235,220,30}, {235,110,30}, {10,75,225} }}  // Cool LED
        }};

        // 7a. Glare + Center Logo sticker extraction test (100 patches)
        int sample_ok = 0;
        for (int p = 0; p < 4; ++p) {
            for (int c = 0; c < 6; ++c) {
                RGB8 col = palettes[p][c];
                // Render 60x60 cell with plastic border, UV glare spot, and black center logo
                std::vector<uint8_t> img(60 * 60 * 3, 15);
                for (int y = 4; y < 56; ++y) {
                    for (int x = 4; x < 56; ++x) {
                        uint8_t r = col.r, g = col.g, b = col.b;
                        // Strong UV specular glare in upper-right corner (15% of cell)
                        if (x >= 36 && y <= 20) { r = 255; g = 255; b = 255; }
                        // Large black brand logo in center 18x18
                        if (x >= 21 && x <= 39 && y >= 21 && y <= 39) { r = 18; g = 18; b = 18; }
                        size_t off = static_cast<size_t>(y * 60 + x) * 3u;
                        img[off] = r; img[off + 1] = g; img[off + 2] = b;
                    }
                }
                LabColor sampled = ColorScience::sample_sticker_cell(img.data(), 60, 60, 60 * 3, 0, 0, 60, 60, true);
                LabColor truth = ColorScience::rgb_to_lab(col);
                if (ColorScience::delta_e_2000(sampled, truth) < 6.0f) {
                    ++sample_ok;
                }
            }
        }
        check(sample_ok == 24, "Glare+Logo sticker extraction 24/24");

        // 7b. 1,000 synthetic 54-sticker classifications across all 4 palettes + noise
        int cls_ok = 0;
        std::normal_distribution<float> noise(0.0f, 1.8f);
        for (int i = 0; i < 1000; ++i) {
            const auto& pal = palettes[i % 4];
            FaceletCube truth = random_3x3(rng);
            std::array<LabColor, 54> labs{};
            for (int s = 0; s < 54; ++s) {
                LabColor base = ColorScience::rgb_to_lab(pal[truth.stickers[s]]);
                labs[s] = LabColor{base.L + noise(rng), base.a + noise(rng), base.b + noise(rng)};
            }
            auto cls = ColorClassifier::classify_3x3(labs);
            if (cls.cube == truth) ++cls_ok;
        }
        std::cout << "[Gate] ColorClassifier 1,000 noisy/pastel/warm/cool cubes: " << cls_ok << "/1000\n";
        check(cls_ok >= 995, "ColorClassifier accuracy >= 99.5%");

        // 7c. 1,000 random valid cubes with 1, 2, or 3 randomly mis-rotated faces -> AutoRecovery
        int rot_rec_ok = 0;
        for (int i = 0; i < 1000; ++i) {
            FaceletCube truth = random_3x3(rng);
            FaceletCube mangled = truth;
            int num_rot = (i % 3) + 1; // 1, 2, or 3 faces rotated
            std::array<int, 6> faces{0, 1, 2, 3, 4, 5};
            for (int k = 0; k < num_rot; ++k) {
                int swap_idx = k + static_cast<int>(rng() % static_cast<uint64_t>(6 - k));
                std::swap(faces[k], faces[swap_idx]);
                mangled.rotate_face_only(static_cast<Face>(faces[k]), static_cast<int>((rng() % 3) + 1));
            }
            RecoveryResult rr = CubeAutoRecovery::recover_face_orientations(mangled);
            if (rr.recovered && CubieCube::from_facelet(rr.cube).has_value() && rr.rotated_face_count <= num_rot) {
                ++rot_rec_ok;
            }
        }
        std::cout << "[Gate] Face-rotation auto-recovery 1,000 cubes: " << rot_rec_ok << "/1000\n";
        check(rot_rec_ok == 1000, "Face-rotation auto-recovery 1000/1000");

        // 7d. Boundary Red/Orange and White/Yellow swap healing (200 cases)
        int heal_ok = 0;
        for (int i = 0; i < 200; ++i) {
            FaceletCube truth = random_3x3(rng);
            std::array<LabColor, 54> labs{};
            const auto& pal = palettes[0];
            for (int s = 0; s < 54; ++s) labs[s] = ColorScience::rgb_to_lab(pal[truth.stickers[s]]);
            // Find 1 Red(1) and 1 Orange(4) non-center sticker and make them ambiguous + swapped
            int r_idx = -1, o_idx = -1;
            for (int s = 0; s < 54; ++s) {
                if (s % 9 == 4) continue;
                if (truth.stickers[s] == 1 && r_idx < 0) r_idx = s;
                if (truth.stickers[s] == 4 && o_idx < 0) o_idx = s;
            }
            if (r_idx >= 0 && o_idx >= 0) {
                // Swap their Lab samples slightly past the midpoint so initial assignment swaps them!
                LabColor r_lab = labs[r_idx];
                LabColor o_lab = labs[o_idx];
                labs[r_idx] = LabColor{0.45f * r_lab.L + 0.55f * o_lab.L,
                                       0.45f * r_lab.a + 0.55f * o_lab.a,
                                       0.45f * r_lab.b + 0.55f * o_lab.b};
                labs[o_idx] = LabColor{0.55f * r_lab.L + 0.45f * o_lab.L,
                                       0.55f * r_lab.a + 0.45f * o_lab.a,
                                       0.55f * r_lab.b + 0.45f * o_lab.b};
                auto cls = ColorClassifier::classify_3x3(labs);
                RecoveryResult rr = CubeAutoRecovery::recover_3x3(cls);
                if (rr.recovered && CubieCube::from_facelet(rr.cube).has_value()) {
                    ++heal_ok;
                }
            }
        }
        std::cout << "[Gate] Boundary swap auto-healing 200 cubes: " << heal_ok << "/200\n";
        check(heal_ok >= 190, "Boundary swap auto-healing >= 95%");
    }

    size_t rss = peak_rss_mb();
    std::cout << "[Benchmark] Peak RSS memory: " << rss << " MB (budget < 250 MB)\n";
    check(rss < 250, "Peak RSS strictly < 250 MB");

    std::cout << (g_failures == 0 ? "[ALL GATES PASSED]\n" : "[FAILURES DETECTED]\n");
    return g_failures == 0 ? 0 : 1;
}
