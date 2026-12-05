#include "Cube/Move.hpp"

#include <array>
#include <cctype>

namespace cubelab {

namespace {
constexpr std::array<std::string_view, 54> kMoveNames = {
    "U", "U2", "U'",
    "R", "R2", "R'",
    "F", "F2", "F'",
    "D", "D2", "D'",
    "L", "L2", "L'",
    "B", "B2", "B'",
    "M", "M2", "M'",
    "E", "E2", "E'",
    "S", "S2", "S'",
    "r", "r2", "r'",
    "l", "l2", "l'",
    "u", "u2", "u'",
    "d", "d2", "d'",
    "f", "f2", "f'",
    "b", "b2", "b'",
    "x", "x2", "x'",
    "y", "y2", "y'",
    "z", "z2", "z'"
};
} // namespace

std::string_view move_to_string(Move m) noexcept {
    uint8_t idx = static_cast<uint8_t>(m);
    if (idx >= kMoveNames.size()) {
        return "?";
    }
    return kMoveNames[idx];
}

std::optional<Move> parse_move(std::string_view token) noexcept {
    if (token.empty()) {
        return std::nullopt;
    }
    // Support Rw/Lw/Uw/Dw/Fw/Bw notation as aliases for r/l/u/d/f/b
    std::string normalized;
    if (token.size() >= 2 && token[1] == 'w') {
        char lower = static_cast<char>(std::tolower(static_cast<unsigned char>(token[0])));
        normalized.push_back(lower);
        normalized.append(token.substr(2));
        token = normalized;
    }
    for (uint8_t i = 0; i < kMoveNames.size(); ++i) {
        if (kMoveNames[i] == token) {
            return static_cast<Move>(i);
        }
    }
    return std::nullopt;
}

std::vector<Move> parse_sequence(std::string_view seq) {
    std::vector<Move> out;
    size_t i = 0;
    while (i < seq.size()) {
        while (i < seq.size() && (std::isspace(static_cast<unsigned char>(seq[i])) || seq[i] == '(' || seq[i] == ')')) {
            ++i;
        }
        if (i >= seq.size()) break;
        size_t start = i;
        while (i < seq.size() && !std::isspace(static_cast<unsigned char>(seq[i])) && seq[i] != '(' && seq[i] != ')') {
            ++i;
        }
        if (auto m = parse_move(seq.substr(start, i - start))) {
            out.push_back(*m);
        }
    }
    return out;
}

std::string sequence_to_string(const std::vector<Move>& moves) {
    std::string out;
    for (size_t i = 0; i < moves.size(); ++i) {
        if (i > 0) out.push_back(' ');
        out.append(move_to_string(moves[i]));
    }
    return out;
}

std::vector<Move> invert_sequence(const std::vector<Move>& moves) {
    std::vector<Move> out;
    out.reserve(moves.size());
    for (auto it = moves.rbegin(); it != moves.rend(); ++it) {
        out.push_back(invert_move(*it));
    }
    return out;
}

std::vector<Move> cancel_adjacent_moves(const std::vector<Move>& moves) {
    std::vector<Move> out;
    out.reserve(moves.size());
    for (Move m : moves) {
        uint8_t base = move_base(m);
        uint8_t amt = move_amount(m) + 1; // 1, 2, 3
        if (!out.empty() && move_base(out.back()) == base) {
            uint8_t prev_amt = move_amount(out.back()) + 1;
            uint8_t combined = (prev_amt + amt) % 4;
            out.pop_back();
            if (combined != 0) {
                out.push_back(make_move(base, static_cast<uint8_t>(combined - 1)));
            }
            continue;
        }
        // Check commuting opposite outer faces (U/D, R/L, F/B) separated by 1 move on same axis
        if (out.size() >= 2 && is_outer_move(m) && is_outer_move(out.back()) &&
            move_axis(m) == move_axis(out.back()) && move_base(out[out.size() - 2]) == base) {
            uint8_t prev_amt = move_amount(out[out.size() - 2]) + 1;
            uint8_t combined = (prev_amt + amt) % 4;
            Move mid = out.back();
            out.pop_back();
            out.pop_back();
            if (combined != 0) {
                out.push_back(make_move(base, static_cast<uint8_t>(combined - 1)));
            }
            out.push_back(mid);
            continue;
        }
        out.push_back(m);
    }
    return out;
}

} // namespace cubelab
