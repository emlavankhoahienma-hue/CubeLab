#include "Vision/ColorScience.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace cubelab {

namespace {

inline float srgb_to_linear(uint8_t v) noexcept {
    float x = static_cast<float>(v) / 255.0f;
    return (x <= 0.04045f) ? (x / 12.92f) : std::pow((x + 0.055f) / 1.055f, 2.4f);
}

inline float lab_f(float t) noexcept {
    constexpr float kDelta = 6.0f / 29.0f;
    constexpr float kDelta3 = kDelta * kDelta * kDelta;
    return (t > kDelta3) ? std::cbrt(t) : (t / (3.0f * kDelta * kDelta) + 4.0f / 29.0f);
}

constexpr float kPi = 3.14159265358979323846f;
constexpr float kRad2Deg = 180.0f / kPi;
constexpr float kDeg2Rad = kPi / 180.0f;

} // namespace

LabColor ColorScience::rgb_to_lab(RGB8 rgb) noexcept {
    float r = srgb_to_linear(rgb.r);
    float g = srgb_to_linear(rgb.g);
    float b = srgb_to_linear(rgb.b);

    // sRGB D65 -> XYZ
    float X = 0.4124564f * r + 0.3575761f * g + 0.1804375f * b;
    float Y = 0.2126729f * r + 0.7151522f * g + 0.0721750f * b;
    float Z = 0.0193339f * r + 0.1191920f * g + 0.9503041f * b;

    // D65 reference white
    float fx = lab_f(X / 0.95047f);
    float fy = lab_f(Y / 1.00000f);
    float fz = lab_f(Z / 1.08883f);

    return LabColor{
        116.0f * fy - 16.0f,
        500.0f * (fx - fy),
        200.0f * (fy - fz)
    };
}

float ColorScience::delta_e_2000(const LabColor& c1, const LabColor& c2) noexcept {
    const float L1 = c1.L, a1 = c1.a, b1 = c1.b;
    const float L2 = c2.L, a2 = c2.a, b2 = c2.b;

    const float C1 = std::hypot(a1, b1);
    const float C2 = std::hypot(a2, b2);
    const float Cbar = 0.5f * (C1 + C2);
    const float Cbar7 = std::pow(Cbar, 7.0f);
    constexpr float k25_7 = 6103515625.0f; // 25^7
    const float G = 0.5f * (1.0f - std::sqrt(Cbar7 / (Cbar7 + k25_7)));

    const float a1p = (1.0f + G) * a1;
    const float a2p = (1.0f + G) * a2;
    const float C1p = std::hypot(a1p, b1);
    const float C2p = std::hypot(a2p, b2);

    auto hp_fn = [](float b, float ap) noexcept -> float {
        if (b == 0.0f && ap == 0.0f) return 0.0f;
        float h = std::atan2(b, ap) * kRad2Deg;
        return (h < 0.0f) ? (h + 360.0f) : h;
    };
    const float h1p = hp_fn(b1, a1p);
    const float h2p = hp_fn(b2, a2p);

    const float dLp = L2 - L1;
    const float dCp = C2p - C1p;

    float dhp = 0.0f;
    if (C1p * C2p != 0.0f) {
        float diff = h2p - h1p;
        if (std::abs(diff) <= 180.0f) dhp = diff;
        else if (diff > 180.0f) dhp = diff - 360.0f;
        else dhp = diff + 360.0f;
    }
    const float dHp = 2.0f * std::sqrt(C1p * C2p) * std::sin(0.5f * dhp * kDeg2Rad);

    const float Lbarp = 0.5f * (L1 + L2);
    const float Cbarp = 0.5f * (C1p + C2p);

    float hbarp = h1p + h2p;
    if (C1p * C2p == 0.0f) {
        hbarp = h1p + h2p;
    } else if (std::abs(h1p - h2p) <= 180.0f) {
        hbarp = 0.5f * (h1p + h2p);
    } else if (h1p + h2p < 360.0f) {
        hbarp = 0.5f * (h1p + h2p + 360.0f);
    } else {
        hbarp = 0.5f * (h1p + h2p - 360.0f);
    }

    const float T = 1.0f - 0.17f * std::cos((hbarp - 30.0f) * kDeg2Rad)
                         + 0.24f * std::cos((2.0f * hbarp) * kDeg2Rad)
                         + 0.32f * std::cos((3.0f * hbarp + 6.0f) * kDeg2Rad)
                         - 0.20f * std::cos((4.0f * hbarp - 63.0f) * kDeg2Rad);

    const float dTheta = 30.0f * std::exp(-std::pow((hbarp - 275.0f) / 25.0f, 2.0f));
    const float Cbarp7 = std::pow(Cbarp, 7.0f);
    const float RC = 2.0f * std::sqrt(Cbarp7 / (Cbarp7 + k25_7));

    const float Lm50_2 = (Lbarp - 50.0f) * (Lbarp - 50.0f);
    const float SL = 1.0f + (0.015f * Lm50_2) / std::sqrt(20.0f + Lm50_2);
    const float SC = 1.0f + 0.045f * Cbarp;
    const float SH = 1.0f + 0.015f * Cbarp * T;
    const float RT = -std::sin(2.0f * dTheta * kDeg2Rad) * RC;

    const float tL = dLp / SL;
    const float tC = dCp / SC;
    const float tH = dHp / SH;

    return std::sqrt(tL * tL + tC * tC + tH * tH + RT * tC * tH);
}

LabColor ColorScience::sample_sticker_cell(
    const uint8_t* rgb_pixels,
    int img_w,
    int img_h,
    int stride_bytes,
    int cell_x,
    int cell_y,
    int cell_w,
    int cell_h,
    bool is_center_with_logo) noexcept {

    if (!rgb_pixels || img_w <= 0 || img_h <= 0 || cell_w <= 2 || cell_h <= 2) {
        return LabColor{};
    }

    // Inner patch [25% .. 75%] avoids plastic seams & rounded corners;
    // center cells with brand logos use [10% .. 90%] bounded by annular ring [20%..42%]
    const int pad_pct = is_center_with_logo ? 10 : 25;
    const int x0 = std::clamp(cell_x + (cell_w * pad_pct) / 100, 0, img_w - 1);
    const int x1 = std::clamp(cell_x + (cell_w * (100 - pad_pct)) / 100, x0 + 1, img_w);
    const int y0 = std::clamp(cell_y + (cell_h * pad_pct) / 100, 0, img_h - 1);
    const int y1 = std::clamp(cell_y + (cell_h * (100 - pad_pct)) / 100, y0 + 1, img_h);

    const float cx = static_cast<float>(cell_x) + 0.5f * static_cast<float>(cell_w);
    const float cy = static_cast<float>(cell_y) + 0.5f * static_cast<float>(cell_h);
    const float r_inner = 0.20f * static_cast<float>(std::min(cell_w, cell_h));
    const float r_outer = 0.42f * static_cast<float>(std::min(cell_w, cell_h));

    // Subsample up to ~12x12 grid inside the ROI
    const int step_x = std::max(1, (x1 - x0) / 12);
    const int step_y = std::max(1, (y1 - y0) / 12);

    std::vector<LabColor> samples;
    samples.reserve(160);

    for (int y = y0; y < y1; y += step_y) {
        const uint8_t* row = rgb_pixels + static_cast<size_t>(y) * static_cast<size_t>(stride_bytes);
        for (int x = x0; x < x1; x += step_x) {
            if (is_center_with_logo) {
                float dist = std::hypot(static_cast<float>(x) - cx, static_cast<float>(y) - cy);
                if (dist < r_inner || dist > r_outer) continue;
            }
            const uint8_t* p = row + x * 3;
            LabColor lab = rgb_to_lab(RGB8{p[0], p[1], p[2]});
            // Skip black plastic / dark printed logo pixels when sticker itself is chromatic or light
            samples.push_back(lab);
        }
    }

    if (samples.empty()) {
        // Fallback single center pixel
        int mx = std::clamp(static_cast<int>(cx), 0, img_w - 1);
        int my = std::clamp(static_cast<int>(cy), 0, img_h - 1);
        const uint8_t* p = rgb_pixels + static_cast<size_t>(my) * static_cast<size_t>(stride_bytes) + mx * 3;
        return rgb_to_lab(RGB8{p[0], p[1], p[2]});
    }

    // Sort by luminance L* to strip dark logo/shadow tail and top specular UV glare tail
    std::sort(samples.begin(), samples.end(), [](const LabColor& a, const LabColor& b) {
        return a.L < b.L;
    });

    // If center logo is dark (e.g. black GAN/MoYu ink on bright sticker), discard low-L* pixels
    size_t lo = (samples.size() >= 10) ? (samples.size() * (is_center_with_logo ? 30u : 15u)) / 100u : 0;
    size_t hi = (samples.size() >= 10) ? (samples.size() * 75u) / 100u : samples.size();
    if (lo >= hi) {
        lo = 0;
        hi = samples.size();
    }

    // Also filter out extreme white glare spikes inside [lo, hi) if the median pixel has high chroma
    std::vector<float> ls, as, bs;
    ls.reserve(hi - lo);
    as.reserve(hi - lo);
    bs.reserve(hi - lo);
    for (size_t i = lo; i < hi; ++i) {
        ls.push_back(samples[i].L);
        as.push_back(samples[i].a);
        bs.push_back(samples[i].b);
    }
    auto median = [](std::vector<float>& v) -> float {
        size_t mid = v.size() / 2;
        std::nth_element(v.begin(), v.begin() + static_cast<ptrdiff_t>(mid), v.end());
        return v[mid];
    };
    return LabColor{median(ls), median(as), median(bs)};
}

} // namespace cubelab
