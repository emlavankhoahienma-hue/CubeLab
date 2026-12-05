#include "Cube/FaceletCube.hpp"

#include <algorithm>

namespace cubelab {

namespace {

inline void cycle4(std::array<uint8_t, 54>& s, int a, int b, int c, int d) noexcept {
    // a -> b -> c -> d -> a
    uint8_t tmp = s[d];
    s[d] = s[c];
    s[c] = s[b];
    s[b] = s[a];
    s[a] = tmp;
}

inline void rotate_face_cw(std::array<uint8_t, 54>& s, int base) noexcept {
    cycle4(s, base + 0, base + 2, base + 8, base + 6);
    cycle4(s, base + 1, base + 5, base + 7, base + 3);
}

inline void apply_U(std::array<uint8_t, 54>& s) noexcept {
    rotate_face_cw(s, 0);
    cycle4(s, 18, 36, 45, 9);
    cycle4(s, 19, 37, 46, 10);
    cycle4(s, 20, 38, 47, 11);
}

inline void apply_R(std::array<uint8_t, 54>& s) noexcept {
    rotate_face_cw(s, 9);
    cycle4(s, 20, 2, 51, 29);
    cycle4(s, 23, 5, 48, 32);
    cycle4(s, 26, 8, 45, 35);
}

inline void apply_F(std::array<uint8_t, 54>& s) noexcept {
    rotate_face_cw(s, 18);
    cycle4(s, 6, 9, 29, 44);
    cycle4(s, 7, 12, 28, 41);
    cycle4(s, 8, 15, 27, 38);
}

inline void apply_D(std::array<uint8_t, 54>& s) noexcept {
    rotate_face_cw(s, 27);
    cycle4(s, 24, 15, 51, 42);
    cycle4(s, 25, 16, 52, 43);
    cycle4(s, 26, 17, 53, 44);
}

inline void apply_L(std::array<uint8_t, 54>& s) noexcept {
    rotate_face_cw(s, 36);
    cycle4(s, 0, 18, 27, 53);
    cycle4(s, 3, 21, 30, 50);
    cycle4(s, 6, 24, 33, 47);
}

inline void apply_B(std::array<uint8_t, 54>& s) noexcept {
    rotate_face_cw(s, 45);
    cycle4(s, 2, 36, 33, 17);
    cycle4(s, 1, 39, 34, 14);
    cycle4(s, 0, 42, 35, 11);
}

inline void apply_M(std::array<uint8_t, 54>& s) noexcept {
    cycle4(s, 1, 19, 28, 52);
    cycle4(s, 4, 22, 31, 49);
    cycle4(s, 7, 25, 34, 46);
}

inline void apply_E(std::array<uint8_t, 54>& s) noexcept {
    cycle4(s, 21, 12, 48, 39);
    cycle4(s, 22, 13, 49, 40);
    cycle4(s, 23, 14, 50, 41);
}

inline void apply_S(std::array<uint8_t, 54>& s) noexcept {
    cycle4(s, 3, 10, 32, 43);
    cycle4(s, 4, 13, 31, 40);
    cycle4(s, 5, 16, 30, 37);
}

inline void apply_base_cw(std::array<uint8_t, 54>& s, uint8_t base) noexcept {
    switch (base) {
        case 0: apply_U(s); break;
        case 1: apply_R(s); break;
        case 2: apply_F(s); break;
        case 3: apply_D(s); break;
        case 4: apply_L(s); break;
        case 5: apply_B(s); break;
        case 6: apply_M(s); break;
        case 7: apply_E(s); break;
        case 8: apply_S(s); break;
        case 9: // r = R + M'
            apply_R(s);
            apply_M(s); apply_M(s); apply_M(s);
            break;
        case 10: // l = L + M
            apply_L(s);
            apply_M(s);
            break;
        case 11: // u = U + E'
            apply_U(s);
            apply_E(s); apply_E(s); apply_E(s);
            break;
        case 12: // d = D + E
            apply_D(s);
            apply_E(s);
            break;
        case 13: // f = F + S
            apply_F(s);
            apply_S(s);
            break;
        case 14: // b = B + S'
            apply_B(s);
            apply_S(s); apply_S(s); apply_S(s);
            break;
        case 15: // x = R + M' + L'
            apply_R(s);
            apply_M(s); apply_M(s); apply_M(s);
            apply_L(s); apply_L(s); apply_L(s);
            break;
        case 16: // y = U + E' + D'
            apply_U(s);
            apply_E(s); apply_E(s); apply_E(s);
            apply_D(s); apply_D(s); apply_D(s);
            break;
        case 17: // z = F + S + B'
            apply_F(s);
            apply_S(s);
            apply_B(s); apply_B(s); apply_B(s);
            break;
        default: break;
    }
}

} // namespace

FaceletCube::FaceletCube() noexcept {
    for (int f = 0; f < 6; ++f) {
        for (int i = 0; i < 9; ++i) {
            stickers[static_cast<size_t>(f * 9 + i)] = static_cast<uint8_t>(f);
        }
    }
}

FaceletCube FaceletCube::solved() noexcept {
    return FaceletCube{};
}

void FaceletCube::apply_move(Move m) noexcept {
    uint8_t base = move_base(m);
    uint8_t amt = move_amount(m) + 1; // 1, 2, 3
    for (uint8_t i = 0; i < amt; ++i) {
        apply_base_cw(stickers, base);
    }
}

void FaceletCube::apply_sequence(const std::vector<Move>& moves) noexcept {
    for (Move m : moves) {
        apply_move(m);
    }
}

void FaceletCube::rotate_face_only(Face f, int turns_cw) noexcept {
    int t = ((turns_cw % 4) + 4) % 4;
    int base = static_cast<int>(f) * 9;
    for (int i = 0; i < t; ++i) {
        rotate_face_cw(stickers, base);
    }
}

bool FaceletCube::is_solved() const noexcept {
    for (int f = 0; f < 6; ++f) {
        uint8_t center = stickers[static_cast<size_t>(f * 9 + 4)];
        for (int i = 0; i < 9; ++i) {
            if (stickers[static_cast<size_t>(f * 9 + i)] != center) {
                return false;
            }
        }
        // Also ensure centers are all distinct
        for (int g = f + 1; g < 6; ++g) {
            if (center == stickers[static_cast<size_t>(g * 9 + 4)]) {
                return false;
            }
        }
    }
    return true;
}

bool FaceletCube::is_solved_canonical() const noexcept {
    for (int f = 0; f < 6; ++f) {
        for (int i = 0; i < 9; ++i) {
            if (stickers[static_cast<size_t>(f * 9 + i)] != static_cast<uint8_t>(f)) {
                return false;
            }
        }
    }
    return true;
}

std::optional<std::array<uint8_t, 6>> FaceletCube::center_to_face_map() const noexcept {
    std::array<uint8_t, 6> color_to_face{};
    color_to_face.fill(255);
    for (uint8_t f = 0; f < 6; ++f) {
        uint8_t c = stickers[static_cast<size_t>(f * 9 + 4)];
        if (c >= 6 || color_to_face[c] != 255) {
            return std::nullopt;
        }
        color_to_face[c] = f;
    }
    return color_to_face;
}

FaceletCube FaceletCube::canonicalized_by_centers() const noexcept {
    auto cmap = center_to_face_map();
    if (!cmap) {
        return *this;
    }
    FaceletCube out;
    for (size_t i = 0; i < 54; ++i) {
        uint8_t c = stickers[i];
        out.stickers[i] = (c < 6) ? (*cmap)[c] : c;
    }
    return out;
}

std::string FaceletCube::to_facelet_string() const {
    static constexpr char kChars[6] = {'U', 'R', 'F', 'D', 'L', 'B'};
    std::string out(54, '?');
    for (size_t i = 0; i < 54; ++i) {
        if (stickers[i] < 6) {
            out[i] = kChars[stickers[i]];
        }
    }
    return out;
}

std::optional<FaceletCube> FaceletCube::from_facelet_string(std::string_view str) noexcept {
    if (str.size() != 54) {
        return std::nullopt;
    }
    FaceletCube fc;
    for (size_t i = 0; i < 54; ++i) {
        switch (str[i]) {
            case 'U': fc.stickers[i] = 0; break;
            case 'R': fc.stickers[i] = 1; break;
            case 'F': fc.stickers[i] = 2; break;
            case 'D': fc.stickers[i] = 3; break;
            case 'L': fc.stickers[i] = 4; break;
            case 'B': fc.stickers[i] = 5; break;
            default: return std::nullopt;
        }
    }
    return fc;
}

} // namespace cubelab
