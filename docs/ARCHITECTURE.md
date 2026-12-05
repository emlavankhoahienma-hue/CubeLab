# CubeLab — System Architecture & Engineering Tradeoffs

## 1. Overview
**CubeLab** is a 100% offline iOS Rubik's Cube (3×3×3 and 2×2×2) solver, speedcubing reconstruction engine, and camera scanner built in **C++20 + Objective-C++ + SwiftUI + SceneKit (Metal)**.

The codebase is strictly layered into four isolated domains:
1. **`CoreEngine/` (Pure C++20, Zero Apple SDK Dependencies):**
   - `CoreEngine/Cube/`: 3×3 (`CubieCube`, `FaceletCube`), 2×2 (`Cube2x2`), move tables, 24-orientation symmetries, and `CubeDiagnostic` validator.
   - `CoreEngine/Solver/`: `AlgDatabase` (`algs.bin` loader), `ErgoScorer`, `SolutionVerifier`, `KociembaSolver`, `CFOPSolver`, `RouxSolver`, and `Cube2x2Solver`.
   - `CoreEngine/Vision/`: CIE Lab / CIEDE2000 perceptual color science, glare/seam/logo-resistant `StickerSampler`, globally balanced `ColorClassifier`, and `CubeAutoRecovery`.
2. **`Tools/alg_builder/` (C++20 Offline & CI Generator/Prover):**
   - Deterministically generates, optimizes for ergonomics, canonicalizes across AUF rotations, mathematically proves against the cube simulator, and packs all 24 Last Slot / Last Layer / Roux / 2×2 subsets into `Resources/algs.bin`.
3. **`Bridge/` (Thin RAII Objective-C++ Boundary):**
   - `CubeBridge.h` / `CubeBridge.mm` exposing ARC-managed Obj-C classes (`CLBSolverEngine`, `CLBVisionEngine`) backed by `std::unique_ptr` and `std::atomic<bool>` cancellation tokens.
4. **`App/` (SwiftUI + SceneKit Metal 3D + AVFoundation Scanner):**
   - `App/Cube3D/`: Interactive 3D cube (`SCNView` with `.metal` rendering), quaternion orbit, tap hit-testing, active-layer directional overlays.
   - `App/Scanner/`: Locked-exposure/WB camera capture, temporal multi-frame stability filter, live 3D companion guide.
   - `App/UI/`: Industrial-design Vietnamese interface with zero gradients, zero glow borders, and zero AI buzzwords.

---

## 2. Paradigm Separation (No Entangled Solvers)
Each solving family operates in its own isolated module implementing a common `SolveResult` contract (`stages[]`, `total_htm`, `ergo_score`, `verified`):

| Mode / Paradigm | State Space | Search / Lookup Strategy | Sub-goal Verification |
|---|---|---|---|
| **Kociemba (Two-Phase)** | 3×3 coordinates (`Twist`, `Flip`, `UDSlice`, `CP`, `EP`, `SP`) | Phase 1 (`G0 -> G1`) + Phase 2 (`G1 -> Solved`) IDA* with ~4.1 MB pruning tables | Final state == Solved |
| **CFOP & Human F2L** | 3×3 `CubieCube` rotated into all 6 Cross-on-D frames (Color Neutral) | Cross (`190 KB` exact PDB), `X-Cross`/`XX-Cross`/`XXX-Cross` (bounded IDA* + beam blockbuilding), `F2L`/`Keyhole`/`Multislotting`/`Pseudo-slotting`/`Edge Control` (slot IDA* + joint 2-slot search) | Every stage checks exact geometric predicates (`cross_solved`, `slots_solved >= k`, `ll_eo`, `ll_oriented`, `solved`) |
| **Last Slot & LL Subsets** | Canonical AUF-invariant `CaseKey` (`uint64_t`) | $O(1)$ / $O(\log N)$ lookup in `algs.bin` across all 24 subsets (`WV`, `SV`, `VLS`, `ZBLS`, `VHLS`, `CLS`, `OLS`, `OLL`, `EOLL`, `OCLL`, `PLL`, `CPLL`, `EPLL`, `2-Look OLL`, `2-Look PLL`, `COLL`, `ZBLL`, `OLLCP`, `ELL`, `2GLL`, `1LLL`, `CMLL`, `CLL`, `PBL`) | Inverse setup -> lookup -> apply alg -> exact subset target predicate |
| **Roux** | 3×3 `CubieCube` (`L`-side FB, `R`-side SB) | `FB` (`DL+BL+FL` 1×2×3 block) IDA*, `SB` (`DR+BR+FR` `<R,r,U,M>` IDA*), `CMLL` lookup (`algs.bin`), `LSE/L6E` exact `<M, U>` IDA* | `fb_solved`, `sb_solved`, `cmll_solved`, `solved` |
| **2×2×2** | `Cube2x2` (`cp[8]`, `co[8]`) | Exact Optimal `<R, U, F>` PDB (`1.84 MB`), Ortega (`FirstFace + OLL + PBL`), and `CLL` (`FirstFace + CLL`) | `first_face`, `oll`, `solved` |

**Zero-Fake Guarantee:** `SolutionVerifier::verify()` executes in C++ before any result leaves `SolvePipeline`. If any move fails to satisfy its declared stage invariant or final solved state, the result is rejected internally rather than emitted.

---

## 3. Memory Budget (`< 250 MB` Peak RSS on 4 GB iPhones)
| Component | Allocation Strategy | Expected Footprint |
|---|---|---|
| `Resources/algs.bin` | Compact packed binary (`< 0.5 MB`), loaded once via `AlgDatabase` | `~0.5 MB` |
| Kociemba Pruning Tables | Lazy-initialized on first Kociemba solve (`Slice*Twist`, `Slice*Flip`, `SP*CP`, `SP*EP`) | `~4.1 MB` |
| CFOP Cross PDB | Lazy-initialized exact 4-edge table (`190,080` bytes) | `~0.2 MB` |
| 2×2 Optimal PDB | Lazy-initialized `<R,U,F>` 4-bit nibble table (`3,674,160 / 2` bytes) | `~1.8 MB` |
| Vision Frame Buffer | Single reused ROI scratch buffer (`640×480` RGB + Lab) | `~1.8 MB` |
| SceneKit 3D Scene | 27 shared-geometry rounded cubies + 54 material slots (Metal backend) | `~18 MB` |
| AVFoundation + SwiftUI + iOS Runtime | Locked-session video output (released immediately when scanner closes) | `~75 MB` |
| **Estimated Peak RSS** | **Active Camera + 3D Companion + Full Solver** | **~101 MB (< 250 MB ceiling)** |

---

## 4. 3D Rendering Choice: SceneKit (Metal Backend) vs. Raw Metal
**Decision:** `SCNView` configured with `preferredRenderingAPI = .metal` and `preferredFramesPerSecond = 120`.

**Tradeoff Analysis:**
- *Raw Metal* gives low-level shader control for custom post-processing, lighting, and instancing, at the cost of implementing custom quaternion arcball math, ray-triangle sticker hit-testing, hierarchical layer-rotation animation interpolation, and swapchain lifecycle code.
- *SceneKit over Metal* uses Apple's Metal renderer underneath while natively providing hierarchical pivot-node rotation (`SCNNode` layer parenting for crisp `90°`/`180°` turns), exact `hitTest(_:options:)` for tapping any sticker/face on the 3D cube, chamfered `SCNBox` cubie geometry, and `~18 MB` total memory footprint. Since CubeLab's industrial aesthetic forbids bloom, neon glows, and decorative shaders, SceneKit (Metal) delivers 60/120 FPS responsiveness with minimal defect surface and clean RAII teardown.

---

## 5. Algorithm Database Generation & Compression (`Tools/alg_builder` -> `algs.bin`)
Hardcoding or guessing thousands of algorithms (`1LLL` = 3,915 cases, `ZBLL` = 493 cases, `OLLCP`, `VLS`, `OLS`, `ZBLS`, `CLS`) is error-prone and banned. Instead:
1. `Tools/alg_builder` enumerates every mathematical equivalence class under AUF symmetry (`U^k · X · U^m`) directly from group-theoretic generators.
2. Uses a **Meet-In-The-Middle (MITM) F2L-bucketed table** combined with an **ergonomic-weighted IDA\* search** over `<R, U, F, L, D>` (plus `<M, r>` for `ELL`, `CMLL`, `OLL`, `PLL`) to discover fingertrickable solutions for every case.
3. Scores candidate solutions using `ErgoScorer` (penalizing `B` turns, awkward axis switches, and regrips; rewarding `<R, U, F>` flow and double flicks).
4. Verifies every entry mathematically (`apply(inverse_setup) -> apply(alg) -> verify_goal_predicate`).
5. Packs all verified entries into `algs.bin` (`CLBG` magic header, version, CRC32 checksum, sorted `(subset_id, case_key)` records with 1-byte encoded moves).

---

## 6. Color Science, Vision Pipeline & Auto-Recovery (`CoreEngine/Vision/`)
Real-world scanning fails when algorithms assume sRGB thresholds or perfect user rotations. CubeLab solves this in four stages:
1. **Capture Stabilization:** After the first face locks, exposure and white balance are locked across all 6 faces to keep inter-face chromaticity consistent. Each face requires 5 temporally stable frames (`max_deltaE < 3.5`) before auto-capturing.
2. **Glare-, Seam-, and Logo-Resistant Extraction:**
   - Outer cell borders (seams/chamfers) are excluded by sampling only the inner `46% × 46%` patch.
   - Specular glare on UV-coated cubes creates high-L*, low-chroma white spikes; the sampler ranks pixels by luminance and computes a trimmed median over the `20th–70th` percentile, rejecting glare highlights.
   - Center stickers (`index 4`) frequently carry dark/metallic brand logos; the center sampler reads an annular ring (`22%–40%` radius) and selects the dominant chromatic cluster.
3. **Relative Perceptual Classification:**
   - Converts all 54 Lab samples and uses the 6 center anchors (`C_0..C_5`) via **CIEDE2000** ($\Delta E_{00}$).
   - Solves exact **Global Balanced Assignment** (`48` non-center stickers $\to$ `8 × 6` color buckets) so every color automatically receives exactly 9 stickers—handling macaron/pastel, black-base, and warm/cool indoor lighting with zero hardcoded RGB rules.
4. **Autonomous Parity & Rotation Recovery:**
   - **Face Rotation Recovery:** Evaluates face-orientation combinations ordered strictly by **minimum number of mis-rotated faces** (0 -> 1 -> 2 -> 3 -> 4 -> all 4,096) until `CubieCube::is_valid()` succeeds.
   - **Boundary Swap Auto-Healing:** If orientation search finds no valid state, selects low-margin ambiguous pairs (e.g., Red/Orange or White/Yellow) and tests minimal-$\Delta E$-cost color swaps combined with 0..2 face rotations.
   - **Diagnostics:** Impossible physical states return an actionable `CubeDiagnostic` pointing to the exact faulty cubie or face.

---

## 7. Concurrency, ABI & Lifecycle Contracts
- **Thread Safety:** `SolverEngine` instances hold immutable shared references to `AlgDatabase` and thread-safe lazily initialized pruning tables (`std::call_once`). Each solve runs in its own local search state with an external `std::atomic<bool>` cancellation flag.
- **Obj-C++ ABI:** No C++ types appear in any `.h` imported by Swift. All Swift-facing models are immutable value objects or ARC-managed Obj-C classes whose `dealloc` cleanly destroys `std::unique_ptr` C++ handles.
