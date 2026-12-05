# CubeLab — UX Edge Cases & Picky-Cuber Friction Audit

Every edge case below was anticipated from the perspective of an impatient, experienced speedcuber using the app one-handed or at a desk under imperfect indoor lighting.

## 1. Camera Scanner Edge Cases
1. **Mis-rotated face during scanning:**
   - *Symptom:* User shows the Green center on top instead of facing White, rotating the face 90°/180°/270° by mistake.
   - *Handling:* `CubeAutoRecovery` automatically detects and corrects 1, 2, 3+ mis-rotated faces in `< 2 ms` without forcing a rescan. The user can also tap any scanned face on the live 3D companion cube to manually rotate it 90° at any time.
2. **UV-coated glossy specular glare & brand logos:**
   - *Symptom:* Overhead LED reflects a white glare spot on a Red/Blue sticker, or a large black GAN/MoYu center logo covers the middle of the center tile.
   - *Handling:* `StickerSampler` rejects the top 30% luminance specular tail inside each cell and samples an annular ring around center caps so logos and glare do not flip colors to White.
3. **Pastel / Macaron / Stickerless / Warm indoor tungsten shifts:**
   - *Symptom:* Pastel yellow looks like warm white; orange looks like red under 2700K bulbs.
   - *Handling:* Camera locks exposure/WB after the first stable face; `ColorClassifier` normalizes against the cube's own 6 center anchors in CIE Lab ($\Delta E_{00}$) and enforces exact `9 × 6` balanced assignment. Remaining low-margin Red/Orange or White/Yellow pairs are auto-healed via physical cubie parity invariants.
4. **One bad face or one misread sticker:**
   - *Symptom:* Traditional solvers force the user to restart all 6 faces from scratch.
   - *Handling:* Users can tap any single face on the 3D companion cube to **Quét lại mặt này** (rescan just that face), rotate that face 90°, or tap any individual sticker to paint/correct its color.
5. **Physically impossible cube (corner twist / popped & reassembled edge):**
   - *Symptom:* Real speedcube has 1 twisted corner or 2 swapped edges from a pop.
   - *Handling:* Scanner never hangs or shows a vague "Invalid Cube" alert. It identifies the exact defect in Vietnamese (e.g., *"Góc UFR bị xoắn — kiểm tra hoặc xoay lại góc trên khối 3D"*, *"Hai cạnh bị hoán đổi — khối lập phương không thể giải hợp lệ"*) and highlights the conflicting stickers.

## 2. Solver & Latency Edge Cases
6. **Deep `XX-Cross` / `XXX-Cross` searches freezing the UI:**
   - *Handling:* Every search runs off the main thread with strict node/time budgets AND an `std::atomic<bool>` cancellation token. Switching methods (`Kociemba`, `CFOP`, `Roux`, `2×2`), editing a sticker, or pressing cancel aborts the in-flight search within `< 1 ms`.
7. **Already solved, 1-move away, or trivial pattern (Superflip / Checkerboard):**
   - *Handling:* Engine short-circuits cleanly on solved cubes (`0 bước — Khối đã hoàn thành`), preserves exact 1-move solutions without unnecessary setup/undo moves, and verifies adversarial states like Superflip deterministically.
8. **Switching method on the same scanned cube:**
   - *Handling:* Changing from `Kociemba` to `CFOP (X-Cross + ZBLL)` or `Roux` immediately re-solves the existing `CubieCube` snapshot without requiring a rescan or re-entry.
9. **Subset applicability mismatch (e.g., user selects `ZBLL` on a cube whose LL edges aren't oriented yet):**
   - *Handling:* `CFOPSolver` automatically routes Last Slot through `ZBLS`/`Edge Control` (or `EOLL` before `ZBLL` / `COLL` / `2GLL`) so the selected Last Layer subset is genuinely reached and executed cleanly, never silently falling back to an unlabeled generic path.

## 3. 3D Playback & Interaction Edge Cases
10. **Losing orientation mid-playback:**
    - *Handling:* The 3D cube supports free 360° orbit plus an instant **Đưa về góc chuẩn** (Reset View) button, and displays a 3D directional turn arrow directly on the active layer for the current move.
11. **Mistapping / scrubbing mid-solution:**
    - *Handling:* Tapping any move chip in the monospaced notation strip jumps deterministically to that exact move index by replaying from the initial state (zero floating-point quaternion drift!).
12. **App launch friction:**
    - *Handling:* Opens directly into the 3D cube workspace + primary scan/input controls—no onboarding carousel, no account wall, no modal ads, no marketing copy.
13. **2×2×2 mode transition:**
    - *Handling:* Switching to `2×2` cleanly swaps the 3D model to an 8-cubie 2×2 cube, updates the manual color-paint/scanner grid to 2×2 faces (24 stickers), and unlocks `Tối ưu 2×2`, `Ortega (PBL)`, and `CLL`.
