#include "Solver/AlgDatabase.hpp"
#include "Solver/ErgoScorer.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <limits>

namespace cubelab {

namespace {

constexpr uint32_t kAlgMagic = 0x47424C43u; // 'CLBG' little-endian
constexpr uint16_t kAlgVersion = 1;

uint32_t crc32_compute(const uint8_t* data, size_t len) noexcept {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            uint32_t mask = -(crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

// Left-multiply by U^m (shifts U-layer piece IDs cyclically: URF->UFL->ULB->UBR)
// Wait: let's compute `U^m * cc` directly via `CubieCube::move_cube(Move::U)`!
CubieCube apply_pre_post_auf(const CubieCube& cc, int pre_k, int post_m) noexcept {
    CubieCube res = cc;
    if (post_m > 0) {
        CubieCube prefix = CubieCube::solved();
        for (int i = 0; i < post_m; ++i) {
            prefix.apply_outer_move(Move::U);
        }
        res = prefix.multiplied(res);
    }
    for (int i = 0; i < pre_k; ++i) {
        res.apply_outer_move(Move::U);
    }
    return res;
}

void append_auf(std::vector<Move>& seq, int turns_cw) {
    int t = ((turns_cw % 4) + 4) % 4;
    if (t == 1) seq.push_back(Move::U);
    else if (t == 2) seq.push_back(Move::U2);
    else if (t == 3) seq.push_back(Move::Up);
}

void append_adf(std::vector<Move>& seq, int turns_cw) {
    int t = ((turns_cw % 4) + 4) % 4;
    if (t == 1) seq.push_back(Move::D);
    else if (t == 2) seq.push_back(Move::D2);
    else if (t == 3) seq.push_back(Move::Dp);
}

// Compute compact raw keys for each subset (without symmetry minimization)
uint64_t pack_ll_full(const CubieCube& cc) noexcept {
    uint64_t k = 0;
    for (int i = 0; i < 4; ++i) k = (k << 2) | (cc.cp[i] & 3u);
    for (int i = 0; i < 4; ++i) k = (k << 2) | (cc.co[i] & 3u);
    for (int i = 0; i < 4; ++i) k = (k << 2) | (cc.ep[i] & 3u);
    for (int i = 0; i < 4; ++i) k = (k << 1) | (cc.eo[i] & 1u);
    return k;
}

uint64_t pack_ll_zbll(const CubieCube& cc) noexcept {
    uint64_t k = 0;
    for (int i = 0; i < 4; ++i) k = (k << 2) | (cc.cp[i] & 3u);
    for (int i = 0; i < 4; ++i) k = (k << 2) | (cc.co[i] & 3u);
    for (int i = 0; i < 4; ++i) k = (k << 2) | (cc.ep[i] & 3u);
    return k;
}

uint64_t pack_ll_ollcp(const CubieCube& cc) noexcept {
    uint64_t k = 0;
    for (int i = 0; i < 4; ++i) k = (k << 2) | (cc.cp[i] & 3u);
    for (int i = 0; i < 4; ++i) k = (k << 2) | (cc.co[i] & 3u);
    for (int i = 0; i < 4; ++i) k = (k << 1) | (cc.eo[i] & 1u);
    return k;
}

uint64_t pack_ll_coll(const CubieCube& cc) noexcept {
    uint64_t k = 0;
    for (int i = 0; i < 4; ++i) k = (k << 2) | (cc.cp[i] & 3u);
    for (int i = 0; i < 4; ++i) k = (k << 2) | (cc.co[i] & 3u);
    return k;
}

uint64_t pack_ll_ell(const CubieCube& cc) noexcept {
    uint64_t k = 0;
    for (int i = 0; i < 4; ++i) k = (k << 2) | (cc.ep[i] & 3u);
    for (int i = 0; i < 4; ++i) k = (k << 1) | (cc.eo[i] & 1u);
    return k;
}

uint64_t pack_ll_epll(const CubieCube& cc) noexcept {
    uint64_t k = 0;
    for (int i = 0; i < 4; ++i) k = (k << 2) | (cc.ep[i] & 3u);
    return k;
}

uint64_t pack_ll_cpll(const CubieCube& cc) noexcept {
    uint64_t k = 0;
    for (int i = 0; i < 4; ++i) k = (k << 2) | (cc.cp[i] & 3u);
    return k;
}

uint64_t pack_ll_pll(const CubieCube& cc) noexcept {
    uint64_t k = 0;
    for (int i = 0; i < 4; ++i) k = (k << 2) | (cc.cp[i] & 3u);
    for (int i = 0; i < 4; ++i) k = (k << 2) | (cc.ep[i] & 3u);
    return k;
}

uint64_t pack_ll_oll(const CubieCube& cc) noexcept {
    uint64_t k = 0;
    for (int i = 0; i < 4; ++i) k = (k << 2) | (cc.co[i] & 3u);
    for (int i = 0; i < 4; ++i) k = (k << 1) | (cc.eo[i] & 1u);
    return k;
}

uint64_t pack_ll_ocll(const CubieCube& cc) noexcept {
    uint64_t k = 0;
    for (int i = 0; i < 4; ++i) k = (k << 2) | (cc.co[i] & 3u);
    return k;
}

uint64_t pack_ll_eoll(const CubieCube& cc) noexcept {
    uint64_t k = 0;
    for (int i = 0; i < 4; ++i) k = (k << 1) | (cc.eo[i] & 1u);
    return k;
}

// Last-slot helper: locates DFR corner (4) and FR edge (8) in {DFR/FR or U0..U3}
struct LSInfo {
    uint8_t c_pos = 255; // 0..3 (U) or 4 (DFR)
    uint8_t c_ori = 0;
    uint8_t e_pos = 255; // 0..3 (U) or 4 (FR)
    uint8_t e_ori = 0;
    uint64_t u_co_pack = 0;
    uint64_t u_eo_pack = 0;
};

std::optional<LSInfo> extract_ls_info(const CubieCube& cc) noexcept {
    if (!cc.is_cross_solved()) return std::nullopt;
    if ((cc.solved_f2l_slots_mask() & 0x0Eu) != 0x0Eu) return std::nullopt; // FL, BL, BR solved

    LSInfo info;
    for (uint8_t i = 0; i < 5; ++i) {
        if (cc.cp[i] == DFR) {
            info.c_pos = i;
            info.c_ori = cc.co[i];
            break;
        }
    }
    for (uint8_t i = 0; i < 4; ++i) {
        if (cc.ep[i] == FR) {
            info.e_pos = i;
            info.e_ori = cc.eo[i];
            break;
        }
    }
    if (cc.ep[FR] == FR) {
        info.e_pos = 4;
        info.e_ori = cc.eo[FR];
    }
    if (info.c_pos == 255 || info.e_pos == 255) return std::nullopt;

    for (int i = 0; i < 4; ++i) {
        info.u_co_pack = (info.u_co_pack << 2) | (cc.co[i] & 3u);
        info.u_eo_pack = (info.u_eo_pack << 1) | (cc.eo[i] & 1u);
    }
    return info;
}

uint64_t pack_ls_full(const LSInfo& info, bool include_co, bool include_eo) noexcept {
    uint64_t k = 0;
    k = (k << 3) | (info.c_pos & 7u);
    k = (k << 2) | (info.c_ori & 3u);
    k = (k << 3) | (info.e_pos & 7u);
    k = (k << 1) | (info.e_ori & 1u);
    if (include_co) k = (k << 8) | info.u_co_pack;
    if (include_eo) k = (k << 4) | info.u_eo_pack;
    return k;
}

// Check if all 4 LL edges (in U layer, not FR) have eo==0
bool ll_edges_oriented_in_ls(const CubieCube& cc) noexcept {
    for (int i = 0; i < 4; ++i) {
        if (cc.ep[i] != FR && cc.eo[i] != 0) return false;
    }
    return true;
}

bool post_auf_needed(SubsetId s) noexcept {
    switch (s) {
        case SubsetId::CPLL:
        case SubsetId::EPLL:
        case SubsetId::PLL:
        case SubsetId::COLL:
        case SubsetId::TwoGLL:
        case SubsetId::ZBLL:
        case SubsetId::OLLCP:
        case SubsetId::OneLLL:
        case SubsetId::CMLL:
        case SubsetId::CLL_2x2:
        case SubsetId::PBL_2x2:
            return true;
        default:
            return false;
    }
}

uint64_t pack_2x2_cll(const Cube2x2& c2) noexcept {
    uint64_t k = 0;
    for (int i = 0; i < 4; ++i) k = (k << 2) | (c2.cp[i] & 3u);
    for (int i = 0; i < 4; ++i) k = (k << 2) | (c2.co[i] & 3u);
    return k;
}

// Compute corner permutation class on one layer (0=solved, 1=adjacent swap, 2=diagonal swap)
// plus orientation offset so pre-AUF/ADF aligns adjacent swap deterministically!
uint8_t layer_perm_type_2x2(const std::array<uint8_t, 4>& perm, uint8_t base_offset) noexcept {
    // Compare adjacent pairs; normalize first element via cyclic rotation
    std::array<uint8_t, 4> rel{};
    for (int i = 0; i < 4; ++i) rel[i] = static_cast<uint8_t>((perm[i] - base_offset) & 3u);
    int min_rot = 0;
    for (int k = 0; k < 4; ++k) {
        if (rel[k] == 0) {
            min_rot = k;
            break;
        }
    }
    std::array<uint8_t, 4> rot{};
    for (int i = 0; i < 4; ++i) rot[i] = rel[(i + min_rot) % 4];
    if (rot[0] == 0 && rot[1] == 1 && rot[2] == 2 && rot[3] == 3) return 0; // Solved
    // Check diagonal vs adjacent swap
    // On cyclic order 0,1,2,3: diagonal swaps are (0,2) or (1,3) -> parity of adjacent diffs
    int adj_matches = 0;
    for (int i = 0; i < 4; ++i) {
        if (((rot[i] + 1) & 3u) == rot[(i + 1) % 4]) ++adj_matches;
    }
    return (adj_matches == 0) ? 2 : 1; // 2 = Diag, 1 = Adj
}

// Canonicalize D-layer + U-layer corner permutation for PBL (both layers oriented)
uint64_t pack_2x2_pbl(const Cube2x2& c2) noexcept {
    std::array<uint8_t, 4> uc{c2.cp[0], c2.cp[1], c2.cp[2], c2.cp[3]};
    std::array<uint8_t, 4> dc{c2.cp[4], c2.cp[5], c2.cp[6], c2.cp[7]};
    uint8_t u_type = layer_perm_type_2x2(uc, 0);
    uint8_t d_type = layer_perm_type_2x2(dc, 4);
    // Also include which pair on U and D is solved bar (when adj swap) so AUF/ADF aligns it!
    // Specifically: find position of adjacent bar on U (0..3) and D (0..3)
    auto find_bar = [](const std::array<uint8_t, 4>& p, uint8_t off) -> uint8_t {
        for (uint8_t i = 0; i < 4; ++i) {
            uint8_t a = static_cast<uint8_t>((p[i] - off) & 3u);
            uint8_t b = static_cast<uint8_t>((p[(i + 1) % 4] - off) & 3u);
            if (((a + 1) & 3u) == b) return i;
        }
        return 0;
    };
    uint8_t u_bar = (u_type == 1) ? find_bar(uc, 0) : 0;
    uint8_t d_bar = (d_type == 1) ? find_bar(dc, 4) : 0;
    return (static_cast<uint64_t>(d_type) << 6) |
           (static_cast<uint64_t>(u_type) << 4) |
           (static_cast<uint64_t>(d_bar) << 2) |
           static_cast<uint64_t>(u_bar);
}

} // namespace

std::string_view subset_name(SubsetId id) noexcept {
    static constexpr std::array<std::string_view, static_cast<size_t>(SubsetId::Count)> kNames = {
        "EOLL", "OCLL", "OLL", "CPLL", "EPLL", "PLL",
        "COLL", "ELL", "2GLL", "ZBLL", "OLLCP", "1LLL",
        "WV", "SV", "VLS", "OLS", "VHLS", "ZBLS", "CLS",
        "CMLL", "CLL", "PBL", "2-Look OLL", "2-Look PLL"
    };
    uint8_t idx = static_cast<uint8_t>(id);
    return (idx < kNames.size()) ? kNames[idx] : "Unknown";
}

std::optional<SubsetId> parse_subset_name(std::string_view name) noexcept {
    for (uint8_t i = 0; i < static_cast<uint8_t>(SubsetId::Count); ++i) {
        auto id = static_cast<SubsetId>(i);
        if (subset_name(id) == name) return id;
    }
    return std::nullopt;
}

void AlgDatabase::add_entry(AlgEntry entry) {
    entries_.push_back(std::move(entry));
}

void AlgDatabase::finalize() {
    std::sort(entries_.begin(), entries_.end(), [](const AlgEntry& a, const AlgEntry& b) {
        if (a.subset != b.subset) return static_cast<uint8_t>(a.subset) < static_cast<uint8_t>(b.subset);
        return a.case_key < b.case_key;
    });
    // Deduplicate keeping best ergo_cost
    std::vector<AlgEntry> dedup;
    dedup.reserve(entries_.size());
    for (auto& e : entries_) {
        if (!dedup.empty() && dedup.back().subset == e.subset && dedup.back().case_key == e.case_key) {
            if (e.ergo_cost_x100 < dedup.back().ergo_cost_x100) {
                dedup.back() = std::move(e);
            }
        } else {
            dedup.push_back(std::move(e));
        }
    }
    entries_ = std::move(dedup);

    ranges_.fill({0, 0});
    size_t i = 0;
    while (i < entries_.size()) {
        uint8_t s = static_cast<uint8_t>(entries_[i].subset);
        size_t j = i + 1;
        while (j < entries_.size() && static_cast<uint8_t>(entries_[j].subset) == s) {
            ++j;
        }
        if (s < ranges_.size()) {
            ranges_[s] = {i, j};
        }
        i = j;
    }
}

size_t AlgDatabase::count_for_subset(SubsetId subset) const noexcept {
    uint8_t s = static_cast<uint8_t>(subset);
    if (s >= ranges_.size()) return 0;
    return ranges_[s].second - ranges_[s].first;
}

const AlgEntry* AlgDatabase::find_raw(SubsetId subset, uint64_t key) const noexcept {
    uint8_t s = static_cast<uint8_t>(subset);
    if (s >= ranges_.size()) return nullptr;
    auto [lo, hi] = ranges_[s];
    if (lo >= hi) return nullptr;

    auto it = std::lower_bound(
        entries_.begin() + static_cast<ptrdiff_t>(lo),
        entries_.begin() + static_cast<ptrdiff_t>(hi),
        key,
        [](const AlgEntry& e, uint64_t k) { return e.case_key < k; });

    if (it != entries_.begin() + static_cast<ptrdiff_t>(hi) && it->case_key == key) {
        return &(*it);
    }
    return nullptr;
}

bool AlgDatabase::save_to_file(const std::string& path) const {
    std::vector<uint8_t> payload;
    payload.reserve(entries_.size() * 26);

    uint32_t count = static_cast<uint32_t>(entries_.size());
    auto append_u16 = [&](uint16_t v) {
        payload.push_back(static_cast<uint8_t>(v & 0xFFu));
        payload.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    };
    auto append_u64 = [&](uint64_t v) {
        for (int b = 0; b < 8; ++b) payload.push_back(static_cast<uint8_t>((v >> (8 * b)) & 0xFFu));
    };

    for (const auto& e : entries_) {
        payload.push_back(static_cast<uint8_t>(e.subset));
        append_u64(e.case_key);
        append_u16(e.case_id);
        append_u16(e.ergo_cost_x100);
        uint8_t len = static_cast<uint8_t>(std::min<size_t>(e.moves.size(), 255));
        payload.push_back(len);
        for (uint8_t i = 0; i < len; ++i) {
            payload.push_back(static_cast<uint8_t>(e.moves[i]));
        }
    }

    uint32_t crc = crc32_compute(payload.data(), payload.size());
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs) return false;

    uint8_t hdr[16]{};
    std::memcpy(hdr + 0, &kAlgMagic, 4);
    std::memcpy(hdr + 4, &kAlgVersion, 2);
    uint16_t reserved = 0;
    std::memcpy(hdr + 6, &reserved, 2);
    std::memcpy(hdr + 8, &count, 4);
    std::memcpy(hdr + 12, &crc, 4);

    ofs.write(reinterpret_cast<const char*>(hdr), sizeof(hdr));
    if (!payload.empty()) {
        ofs.write(reinterpret_cast<const char*>(payload.data()), static_cast<std::streamsize>(payload.size()));
    }
    return ofs.good();
}

bool AlgDatabase::load_from_file(const std::string& path) {
    std::ifstream ifs(path, std::ios::binary | std::ios::ate);
    if (!ifs) return false;
    std::streamsize sz = ifs.tellg();
    if (sz < 16) return false;
    ifs.seekg(0, std::ios::beg);
    std::vector<uint8_t> buf(static_cast<size_t>(sz));
    if (!ifs.read(reinterpret_cast<char*>(buf.data()), sz)) return false;
    return load_from_memory(buf.data(), buf.size());
}

bool AlgDatabase::load_from_memory(const uint8_t* data, size_t size) {
    if (!data || size < 16) return false;
    uint32_t magic = 0;
    uint16_t ver = 0;
    uint32_t count = 0;
    uint32_t expected_crc = 0;
    std::memcpy(&magic, data + 0, 4);
    std::memcpy(&ver, data + 4, 2);
    std::memcpy(&count, data + 8, 4);
    std::memcpy(&expected_crc, data + 12, 4);

    if (magic != kAlgMagic || ver != kAlgVersion) return false;
    uint32_t actual_crc = crc32_compute(data + 16, size - 16);
    if (actual_crc != expected_crc) return false;

    entries_.clear();
    entries_.reserve(count);
    size_t pos = 16;
    for (uint32_t idx = 0; idx < count; ++idx) {
        if (pos + 14 > size) {
            entries_.clear();
            return false;
        }
        AlgEntry e;
        e.subset = static_cast<SubsetId>(data[pos]);
        pos += 1;
        uint64_t key = 0;
        for (int b = 0; b < 8; ++b) key |= (static_cast<uint64_t>(data[pos + b]) << (8 * b));
        pos += 8;
        e.case_key = key;
        e.case_id = static_cast<uint16_t>(data[pos] | (data[pos + 1] << 8));
        pos += 2;
        e.ergo_cost_x100 = static_cast<uint16_t>(data[pos] | (data[pos + 1] << 8));
        pos += 2;
        uint8_t len = data[pos++];
        if (pos + len > size) {
            entries_.clear();
            return false;
        }
        e.moves.reserve(len);
        for (uint8_t m = 0; m < len; ++m) {
            uint8_t mv = data[pos + m];
            if (mv >= kTotalMoveCount) {
                entries_.clear();
                return false;
            }
            e.moves.push_back(static_cast<Move>(mv));
        }
        pos += len;
        entries_.push_back(std::move(e));
    }
    finalize();
    return true;
}

bool AlgDatabase::satisfies_precondition_3x3(SubsetId subset, const CubieCube& cc) noexcept {
    switch (subset) {
        case SubsetId::EOLL:
        case SubsetId::OLL:
        case SubsetId::OLLCP:
        case SubsetId::OneLLL:
            return cc.is_f2l_solved();
        case SubsetId::OCLL:
        case SubsetId::COLL:
        case SubsetId::ZBLL:
            return cc.is_f2l_solved() && cc.is_ll_edges_oriented();
        case SubsetId::CPLL:
        case SubsetId::PLL:
            return cc.is_f2l_solved() && cc.is_ll_oriented();
        case SubsetId::EPLL:
            return cc.is_f2l_solved() && cc.is_ll_oriented() && cc.is_ll_corners_solved_up_to_auf();
        case SubsetId::ELL:
            return cc.is_f2l_solved() && cc.is_ll_corners_solved_up_to_auf();
        case SubsetId::TwoGLL: {
            if (!cc.is_f2l_solved() || !cc.is_ll_edges_oriented()) return false;
            // Relative cyclic corner order must match solved up to AUF
            for (int m = 0; m < 4; ++m) {
                CubieCube t = apply_pre_post_auf(cc, 0, m);
                bool ok = true;
                for (int i = 0; i < 4; ++i) {
                    if (t.cp[i] != i) { ok = false; break; }
                }
                if (ok) return true;
            }
            return false;
        }
        case SubsetId::WV: {
            auto info = extract_ls_info(cc);
            if (!info || !ll_edges_oriented_in_ls(cc)) return false;
            // Formed pair ready for R U' R' (setup R U R'): DFR at UFL (co=2), FR at UF (eo=0)
            for (int k = 0; k < 4; ++k) {
                CubieCube t = cc;
                for (int s = 0; s < k; ++s) t.apply_outer_move(Move::U);
                if (t.cp[UFL] == DFR && t.co[UFL] == 2 && t.ep[UF] == FR && t.eo[UF] == 0) return true;
            }
            return false;
        }
        case SubsetId::SV: {
            auto info = extract_ls_info(cc);
            if (!info || !ll_edges_oriented_in_ls(cc)) return false;
            // Split pair ready for R U R' (setup R U' R'): DFR at URF (co=1), FR at UB (eo=0)
            for (int k = 0; k < 4; ++k) {
                CubieCube t = cc;
                for (int s = 0; s < k; ++s) t.apply_outer_move(Move::U);
                if (t.cp[URF] == DFR && t.co[URF] == 1 && t.ep[UB] == FR && t.eo[UB] == 0) return true;
            }
            return false;
        }
        case SubsetId::VLS: {
            auto info = extract_ls_info(cc);
            if (!info) return false;
            for (int k = 0; k < 4; ++k) {
                CubieCube t = cc;
                for (int s = 0; s < k; ++s) t.apply_outer_move(Move::U);
                if (t.cp[UFL] == DFR && t.co[UFL] == 2 && t.ep[UF] == FR && t.eo[UF] == 0) return true;
            }
            return false;
        }
        case SubsetId::OLS: {
            auto info = extract_ls_info(cc);
            if (!info) return false;
            for (int k = 0; k < 4; ++k) {
                CubieCube t = cc;
                for (int s = 0; s < k; ++s) t.apply_outer_move(Move::U);
                bool formed = (t.cp[UFL] == DFR && t.co[UFL] == 2 && t.ep[UF] == FR && t.eo[UF] == 0);
                bool split = (t.cp[URF] == DFR && t.co[URF] == 1 && t.ep[UB] == FR && t.eo[UB] == 0);
                if (formed || split) return true;
            }
            return false;
        }
        case SubsetId::VHLS: {
            auto info = extract_ls_info(cc);
            if (!info) return false;
            for (int k = 0; k < 4; ++k) {
                CubieCube t = cc;
                for (int s = 0; s < k; ++s) t.apply_outer_move(Move::U);
                bool r_formed = (t.cp[UFL] == DFR && t.co[UFL] == 2 && t.ep[UF] == FR && t.eo[UF] == 0);
                bool r_split  = (t.cp[URF] == DFR && t.co[URF] == 1 && t.ep[UB] == FR && t.eo[UB] == 0);
                bool f_formed = (t.cp[URF] == DFR && t.co[URF] == 2 && t.ep[UL] == FR && t.eo[UL] == 1);
                bool f_split  = (t.cp[UBR] == DFR && t.co[UBR] == 1 && t.ep[UR] == FR && t.eo[UR] == 1);
                if (r_formed || r_split || f_formed || f_split) return true;
            }
            return false;
        }
        case SubsetId::ZBLS: {
            auto info = extract_ls_info(cc);
            return info.has_value();
        }
        case SubsetId::CLS: {
            auto info = extract_ls_info(cc);
            return info.has_value() && info->e_pos == 4 && info->e_ori == 0 && ll_edges_oriented_in_ls(cc);
        }
        case SubsetId::CMLL:
            return cc.is_roux_sb_solved();
        default:
            return false;
    }
}

bool AlgDatabase::satisfies_goal_3x3(SubsetId subset, const CubieCube& cc) noexcept {
    switch (subset) {
        case SubsetId::EOLL:
        case SubsetId::VHLS:
        case SubsetId::ZBLS:
            return cc.is_f2l_solved() && cc.is_ll_edges_oriented();
        case SubsetId::OCLL:
        case SubsetId::OLL:
        case SubsetId::WV:
        case SubsetId::SV:
        case SubsetId::VLS:
        case SubsetId::OLS:
        case SubsetId::CLS:
            return cc.is_f2l_solved() && cc.is_ll_oriented();
        case SubsetId::CPLL:
        case SubsetId::COLL:
            return cc.is_f2l_solved() && cc.is_ll_edges_oriented() && cc.is_ll_corners_solved_up_to_auf();
        case SubsetId::OLLCP:
            return cc.is_f2l_solved() && cc.is_ll_oriented() && cc.is_ll_corners_solved_up_to_auf();
        case SubsetId::EPLL:
        case SubsetId::PLL:
        case SubsetId::ELL:
        case SubsetId::TwoGLL:
        case SubsetId::ZBLL:
        case SubsetId::OneLLL:
            return cc.is_solved_up_to_auf();
        case SubsetId::CMLL:
            return cc.is_roux_cmll_solved_up_to_auf();
        default:
            return false;
    }
}

bool AlgDatabase::satisfies_precondition_2x2(SubsetId subset, const Cube2x2& c2) noexcept {
    if (subset == SubsetId::CLL_2x2) return c2.is_first_layer_solved_on_d();
    if (subset == SubsetId::PBL_2x2) return c2.is_first_face_oriented_on_d() && c2.is_oll_solved();
    return false;
}

bool AlgDatabase::satisfies_goal_2x2(SubsetId subset, const Cube2x2& c2) noexcept {
    if (subset == SubsetId::CLL_2x2 || subset == SubsetId::PBL_2x2) {
        return c2.is_solved();
    }
    return false;
}

std::optional<std::pair<uint64_t, uint8_t>> AlgDatabase::canonical_key_3x3(
    SubsetId subset,
    const CubieCube& cc) noexcept {
    if (!satisfies_precondition_3x3(subset, cc)) return std::nullopt;

    uint64_t best_key = std::numeric_limits<uint64_t>::max();
    uint8_t best_pre = 0;

    auto test_pre_only = [&](auto&& packer) {
        for (uint8_t k = 0; k < 4; ++k) {
            CubieCube t = apply_pre_post_auf(cc, k, 0);
            uint64_t key = packer(t);
            if (key < best_key) {
                best_key = key;
                best_pre = k;
            }
        }
    };

    auto test_pre_and_post = [&](auto&& packer) {
        for (uint8_t k = 0; k < 4; ++k) {
            for (uint8_t m = 0; m < 4; ++m) {
                CubieCube t = apply_pre_post_auf(cc, k, m);
                uint64_t key = packer(t);
                if (key < best_key) {
                    best_key = key;
                    best_pre = k;
                }
            }
        }
    };

    switch (subset) {
        case SubsetId::EOLL: test_pre_only(pack_ll_eoll); break;
        case SubsetId::OCLL: test_pre_only(pack_ll_ocll); break;
        case SubsetId::OLL:  test_pre_only(pack_ll_oll); break;
        case SubsetId::CPLL: {
            // Keep corners aligned relative to F2L via U^k * X * U^{-k} (or matching U^m that fixes edges)
            for (uint8_t k = 0; k < 4; ++k) {
                uint8_t m = static_cast<uint8_t>((4 - k) & 3u);
                CubieCube t = apply_pre_post_auf(cc, k, m);
                uint64_t key = pack_ll_cpll(t);
                if (key < best_key) {
                    best_key = key;
                    best_pre = k;
                }
            }
            break;
        }
        case SubsetId::EPLL: {
            for (uint8_t k = 0; k < 4; ++k) {
                for (uint8_t m = 0; m < 4; ++m) {
                    CubieCube tm = apply_pre_post_auf(cc, k, m);
                    bool ok = true;
                    for (int i = 0; i < 4; ++i) {
                        if (tm.cp[i] != i || tm.co[i] != 0) { ok = false; break; }
                    }
                    if (ok) {
                        uint64_t key = pack_ll_epll(tm);
                        if (key < best_key) {
                            best_key = key;
                            best_pre = k;
                        }
                    }
                }
            }
            break;
        }
        case SubsetId::PLL:  test_pre_and_post(pack_ll_pll); break;
        case SubsetId::COLL: test_pre_and_post(pack_ll_coll); break;
        case SubsetId::OLLCP: test_pre_and_post(pack_ll_ollcp); break;
        case SubsetId::TwoGLL:
        case SubsetId::ZBLL: test_pre_and_post(pack_ll_zbll); break;
        case SubsetId::OneLLL: test_pre_and_post(pack_ll_full); break;
        case SubsetId::ELL: {
            for (uint8_t k = 0; k < 4; ++k) {
                // Find post-AUF that solves corners
                for (uint8_t m = 0; m < 4; ++m) {
                    CubieCube tm = apply_pre_post_auf(cc, k, m);
                    bool ok = true;
                    for (int i = 0; i < 4; ++i) {
                        if (tm.cp[i] != i || tm.co[i] != 0) { ok = false; break; }
                    }
                    if (ok) {
                        uint64_t key = pack_ll_ell(tm);
                        if (key < best_key) {
                            best_key = key;
                            best_pre = k;
                        }
                    }
                }
            }
            break;
        }
        case SubsetId::CMLL: {
            // CMLL only cares about U-layer corners cp[0..3], co[0..3]
            test_pre_and_post(pack_ll_coll);
            break;
        }
        case SubsetId::WV:
        case SubsetId::SV:
        case SubsetId::VLS:
        case SubsetId::OLS:
        case SubsetId::VHLS:
        case SubsetId::ZBLS:
        case SubsetId::CLS: {
            bool inc_co = (subset != SubsetId::VHLS && subset != SubsetId::ZBLS);
            bool inc_eo = (subset == SubsetId::VLS || subset == SubsetId::OLS ||
                           subset == SubsetId::VHLS || subset == SubsetId::ZBLS);
            for (uint8_t k = 0; k < 4; ++k) {
                CubieCube t = apply_pre_post_auf(cc, k, 0);
                auto info = extract_ls_info(t);
                if (!info) continue;
                if ((subset == SubsetId::WV || subset == SubsetId::VLS) &&
                    !(info->c_pos == UFL && info->c_ori == 2 && info->e_pos == UF && info->e_ori == 0)) {
                    continue;
                }
                if (subset == SubsetId::SV &&
                    !(info->c_pos == URF && info->c_ori == 1 && info->e_pos == UB && info->e_ori == 0)) {
                    continue;
                }
                if (subset == SubsetId::OLS &&
                    !((info->c_pos == UFL && info->c_ori == 2 && info->e_pos == UF && info->e_ori == 0) ||
                      (info->c_pos == URF && info->c_ori == 1 && info->e_pos == UB && info->e_ori == 0))) {
                    continue;
                }
                if (subset == SubsetId::VHLS &&
                    !((info->c_pos == UFL && info->c_ori == 2 && info->e_pos == UF && info->e_ori == 0) ||
                      (info->c_pos == URF && info->c_ori == 1 && info->e_pos == UB && info->e_ori == 0) ||
                      (info->c_pos == URF && info->c_ori == 2 && info->e_pos == UL && info->e_ori == 1) ||
                      (info->c_pos == UBR && info->c_ori == 1 && info->e_pos == UR && info->e_ori == 1))) {
                    continue;
                }
                uint64_t key = pack_ls_full(*info, inc_co, inc_eo);
                if (key < best_key) {
                    best_key = key;
                    best_pre = k;
                }
            }
            break;
        }
        default:
            return std::nullopt;
    }

    if (best_key == std::numeric_limits<uint64_t>::max()) return std::nullopt;
    return std::make_pair(best_key, best_pre);
}

// Normalize any Cube2x2 whose D-layer (for CLL) or D+U orientation (for PBL) is solved
// with arbitrary colors on D/F/R/L/B into canonical colors (U=0,R=1,F=2,D=3,L=4,B=5).
std::optional<Cube2x2> normalize_2x2_for_subset(SubsetId subset, const Cube2x2& c2) noexcept {
    const auto f = c2.to_facelets();
    if (subset == SubsetId::CLL_2x2) {
        // D layer is solved: D=f[12], R=f[6], F=f[10], L=f[18], B=f[22]
        uint8_t cD = f[12], cR = f[6], cF = f[10], cL = f[18], cB = f[22];
        std::array<bool, 6> used{};
        for (uint8_t c : {cD, cR, cF, cL, cB}) {
            if (c >= 6 || used[c]) return std::nullopt;
            used[c] = true;
        }
        uint8_t cU = 255;
        for (uint8_t c = 0; c < 6; ++c) {
            if (!used[c]) { cU = c; break; }
        }
        if (cU == 255) return std::nullopt;
        std::array<uint8_t, 6> cmap{};
        cmap[cU] = 0; cmap[cR] = 1; cmap[cF] = 2;
        cmap[cD] = 3; cmap[cL] = 4; cmap[cB] = 5;
        std::array<uint8_t, 24> norm_f{};
        for (size_t i = 0; i < 24; ++i) norm_f[i] = cmap[f[i]];
        return Cube2x2::from_facelets(norm_f);
    }
    if (subset == SubsetId::PBL_2x2) {
        // D face uniform = f[12], U face uniform = f[0], DBL corner has (14=D, 23=B, 18=L)
        uint8_t cD = f[12], cU = f[0], cB = f[23], cL = f[18];
        std::array<bool, 6> used{};
        for (uint8_t c : {cD, cU, cB, cL}) {
            if (c >= 6 || used[c]) return std::nullopt;
            used[c] = true;
        }
        std::array<uint8_t, 2> rem{};
        int ri = 0;
        for (uint8_t c = 0; c < 6; ++c) {
            if (!used[c] && ri < 2) rem[ri++] = c;
        }
        if (ri != 2) return std::nullopt;
        for (int sw = 0; sw < 2; ++sw) {
            std::array<uint8_t, 6> cmap{};
            cmap[cU] = 0; cmap[cD] = 3; cmap[cB] = 5; cmap[cL] = 4;
            cmap[rem[sw]] = 1; cmap[rem[1 - sw]] = 2;
            std::array<uint8_t, 24> norm_f{};
            for (size_t i = 0; i < 24; ++i) norm_f[i] = cmap[f[i]];
            if (auto res = Cube2x2::from_facelets(norm_f)) {
                return res;
            }
        }
    }
    return std::nullopt;
}

std::optional<std::pair<uint64_t, uint8_t>> AlgDatabase::canonical_key_2x2(
    SubsetId subset,
    const Cube2x2& c2) noexcept {
    if (!satisfies_precondition_2x2(subset, c2)) return std::nullopt;
    Cube2x2 norm = normalize_2x2_for_subset(subset, c2).value_or(c2);

    if (subset == SubsetId::CLL_2x2) {
        // Pre-AUF U^k + post-AUF U^m (relabeling U-corner IDs)
        uint64_t best_key = std::numeric_limits<uint64_t>::max();
        uint8_t best_pre = 0;
        for (uint8_t k = 0; k < 4; ++k) {
            Cube2x2 t = norm;
            for (int s = 0; s < k; ++s) t.apply_move(Move::U);
            for (uint8_t m = 0; m < 4; ++m) {
                Cube2x2 tm = t;
                // Left-multiply U^m on U corners (indices 0..3): U rotates 0->1->2->3
                for (int i = 0; i < 4; ++i) {
                    tm.cp[i] = static_cast<uint8_t>((tm.cp[i] + m) & 3u);
                }
                uint64_t key = pack_2x2_cll(tm);
                if (key < best_key) {
                    best_key = key;
                    best_pre = k;
                }
            }
        }
        return std::make_pair(best_key, best_pre);
    }

    if (subset == SubsetId::PBL_2x2) {
        uint64_t best_key = std::numeric_limits<uint64_t>::max();
        uint8_t best_pre = 0;
        for (uint8_t k = 0; k < 4; ++k) {
            Cube2x2 t = norm;
            for (int s = 0; s < k; ++s) t.apply_move(Move::U);
            uint64_t key = pack_2x2_pbl(t);
            if (key < best_key) {
                best_key = key;
                best_pre = k;
            }
        }
        return std::make_pair(best_key, best_pre);
    }

    return std::nullopt;
}

std::optional<AlgLookupResult> AlgDatabase::lookup_3x3(
    SubsetId subset,
    const CubieCube& cc) const {
    auto key_opt = canonical_key_3x3(subset, cc);
    if (!key_opt) return std::nullopt;
    auto [key, pre_k] = *key_opt;

    // Already satisfies goal?
    if (satisfies_goal_3x3(subset, cc)) {
        AlgLookupResult res;
        if (post_auf_needed(subset)) {
            // Find exact AUF if needed (e.g. solved up to U-turn -> add U/U2/U' if needed)
            if (subset == SubsetId::PLL || subset == SubsetId::EPLL || subset == SubsetId::ELL ||
                subset == SubsetId::TwoGLL || subset == SubsetId::ZBLL || subset == SubsetId::OneLLL) {
                for (int m = 0; m < 4; ++m) {
                    CubieCube tmp = cc;
                    for (int s = 0; s < m; ++s) tmp.apply_outer_move(Move::U);
                    if (tmp.is_solved()) {
                        append_auf(res.moves, m);
                        return res;
                    }
                }
            }
        }
        return res;
    }

    const AlgEntry* entry = find_raw(subset, key);
    if (!entry) return std::nullopt;

    AlgLookupResult res;
    res.case_id = entry->case_id;

    // Build move sequence: pre-AUF + entry->moves (+ post-AUF if needed to solve)
    // Wait: verify with FaceletCube because entry->moves can contain M/r/u wide moves!
    FaceletCube fc = cc.to_facelet();
    std::vector<Move> seq;
    append_auf(seq, pre_k);
    seq.insert(seq.end(), entry->moves.begin(), entry->moves.end());
    fc.apply_sequence(seq);

    if (subset == SubsetId::PLL || subset == SubsetId::EPLL || subset == SubsetId::ELL ||
        subset == SubsetId::TwoGLL || subset == SubsetId::ZBLL || subset == SubsetId::OneLLL) {
        for (int m = 0; m < 4; ++m) {
            FaceletCube probe = fc;
            for (int s = 0; s < m; ++s) probe.apply_move(Move::U);
            if (probe.is_solved()) {
                append_auf(seq, m);
                break;
            }
        }
    } else if (subset == SubsetId::CMLL) {
        // For CMLL, align U-layer corners if they differ only by AUF from DFR/DLF?
        // Actually in Roux, post-AUF is handled in LSE (<M, U>), so raw CMLL moves are sufficient!
        // Optionally align UFL/URF corners relative to L/R? Leave LSE to handle U alignment naturally.
    }

    res.moves = cancel_adjacent_moves(seq);
    return res;
}

std::optional<AlgLookupResult> AlgDatabase::lookup_2x2(
    SubsetId subset,
    const Cube2x2& c2) const {
    if (c2.is_solved()) {
        return AlgLookupResult{};
    }
    auto key_opt = canonical_key_2x2(subset, c2);
    if (!key_opt) return std::nullopt;
    auto [key, pre_k] = *key_opt;

    // If CLL_2x2 or PBL_2x2 is already solved up to U / D alignment, return exact AUF/ADF directly
    if (subset == SubsetId::CLL_2x2) {
        for (int u = 0; u < 4; ++u) {
            Cube2x2 t = c2;
            for (int i = 0; i < u; ++i) t.apply_move(Move::U);
            if (t.is_solved()) {
                AlgLookupResult res;
                append_auf(res.moves, u);
                return res;
            }
        }
    }
    if (subset == SubsetId::PBL_2x2 && key == 0) {
        AlgLookupResult res;
        for (int u = 0; u < 4; ++u) {
            for (int d = 0; d < 4; ++d) {
                Cube2x2 t = c2;
                for (int i = 0; i < u; ++i) t.apply_move(Move::U);
                for (int i = 0; i < d; ++i) t.apply_move(Move::D);
                if (t.is_solved()) {
                    append_auf(res.moves, u);
                    append_adf(res.moves, d);
                    res.moves = cancel_adjacent_moves(res.moves);
                    return res;
                }
            }
        }
    }

    const AlgEntry* entry = find_raw(subset, key);
    if (!entry) return std::nullopt;

    AlgLookupResult res;
    res.case_id = entry->case_id;

    std::vector<Move> seq;
    append_auf(seq, pre_k);
    seq.insert(seq.end(), entry->moves.begin(), entry->moves.end());

    Cube2x2 probe = c2;
    probe.apply_sequence(seq);
    if (!probe.is_solved()) {
        // Find post-AUF / post-ADF that solves 2x2
        bool found = false;
        for (int u = 0; u < 4 && !found; ++u) {
            for (int d = 0; d < 4 && !found; ++d) {
                if (subset == SubsetId::CLL_2x2 && d != 0) continue;
                Cube2x2 t = probe;
                for (int i = 0; i < u; ++i) t.apply_move(Move::U);
                for (int i = 0; i < d; ++i) t.apply_move(Move::D);
                if (t.is_solved()) {
                    append_auf(seq, u);
                    append_adf(seq, d);
                    found = true;
                }
            }
        }
    }
    res.moves = cancel_adjacent_moves(seq);
    return res;
}

} // namespace cubelab
