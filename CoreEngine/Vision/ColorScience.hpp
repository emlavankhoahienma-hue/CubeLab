#pragma once

#include <cstdint>
#include <vector>

namespace cubelab {

struct RGB8 {
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
};

struct LabColor {
    float L = 0.0f;
    float a = 0.0f;
    float b = 0.0f;
};

class ColorScience {
public:
    [[nodiscard]] static LabColor rgb_to_lab(RGB8 rgb) noexcept;
    [[nodiscard]] static float delta_e_2000(const LabColor& c1, const LabColor& c2) noexcept;

    // Extracts glare-, seam-, and logo-resistant Lab color from a flat RGB24 ROI patch.
    // `stride_bytes` is row stride of `rgb_pixels`.
    // `cell_x, cell_y, cell_w, cell_h` specify the bounding box of one sticker cell.
    [[nodiscard]] static LabColor sample_sticker_cell(
        const uint8_t* rgb_pixels,
        int img_w,
        int img_h,
        int stride_bytes,
        int cell_x,
        int cell_y,
        int cell_w,
        int cell_h,
        bool is_center_with_logo) noexcept;
};

} // namespace cubelab
