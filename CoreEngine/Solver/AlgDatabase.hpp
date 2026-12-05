#pragma once

#include "Cube/Cube2x2.hpp"
#include "Cube/CubieCube.hpp"
#include "Cube/Move.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace cubelab {

enum class SubsetId : uint8_t {
    EOLL = 0,
    OCLL = 1,
    OLL = 2,
    CPLL = 3,
    EPLL = 4,
    PLL = 5,
    COLL = 6,
    ELL = 7,
    TwoGLL = 8,
    ZBLL = 9,
    OLLCP = 10,
    OneLLL = 11,
    WV = 12,
    SV = 13,
    VLS = 14,
    OLS = 15,
    VHLS = 16,
    ZBLS = 17,
    CLS = 18,
    CMLL = 19,
    CLL_2x2 = 20,
    PBL_2x2 = 21,
    // Composite / virtual lookup tags (routed via pairs of above tables)
    TwoLookOLL = 22,
    TwoLookPLL = 23,
    Count = 24
};

[[nodiscard]] std::string_view subset_name(SubsetId id) noexcept;
[[nodiscard]] std::optional<SubsetId> parse_subset_name(std::string_view name) noexcept;

struct AlgEntry {
    SubsetId subset = SubsetId::OLL;
    uint64_t case_key = 0;
    uint16_t case_id = 0;
    uint16_t ergo_cost_x100 = 0;
    std::vector<Move> moves;
};

struct AlgLookupResult {
    uint16_t case_id = 0;
    std::vector<Move> moves; // Full sequence including required pre-AUF and post-AUF
};

class AlgDatabase {
public:
    AlgDatabase() = default;

    [[nodiscard]] bool load_from_file(const std::string& path);
    [[nodiscard]] bool load_from_memory(const uint8_t* data, size_t size);
    [[nodiscard]] bool save_to_file(const std::string& path) const;

    void add_entry(AlgEntry entry);
    void finalize(); // Sorts entries and builds index

    [[nodiscard]] bool is_loaded() const noexcept { return !entries_.empty(); }
    [[nodiscard]] size_t total_entries() const noexcept { return entries_.size(); }
    [[nodiscard]] size_t count_for_subset(SubsetId subset) const noexcept;
    [[nodiscard]] const std::vector<AlgEntry>& all_entries() const noexcept { return entries_; }

    // Canonical key computation for 3x3 and 2x2
    [[nodiscard]] static std::optional<std::pair<uint64_t, uint8_t>> canonical_key_3x3(
        SubsetId subset,
        const CubieCube& cc) noexcept;

    [[nodiscard]] static std::optional<std::pair<uint64_t, uint8_t>> canonical_key_2x2(
        SubsetId subset,
        const Cube2x2& c2) noexcept;

    // Look up and adapt an algorithm (pre-AUF + core alg + post-AUF)
    [[nodiscard]] std::optional<AlgLookupResult> lookup_3x3(
        SubsetId subset,
        const CubieCube& cc) const;

    [[nodiscard]] std::optional<AlgLookupResult> lookup_2x2(
        SubsetId subset,
        const Cube2x2& c2) const;

    // Direct raw entry lookup by canonical key
    [[nodiscard]] const AlgEntry* find_raw(SubsetId subset, uint64_t key) const noexcept;

    // Verify exact goal predicate after applying sequence to a state
    [[nodiscard]] static bool satisfies_precondition_3x3(SubsetId subset, const CubieCube& cc) noexcept;
    [[nodiscard]] static bool satisfies_goal_3x3(SubsetId subset, const CubieCube& cc) noexcept;
    [[nodiscard]] static bool satisfies_precondition_2x2(SubsetId subset, const Cube2x2& c2) noexcept;
    [[nodiscard]] static bool satisfies_goal_2x2(SubsetId subset, const Cube2x2& c2) noexcept;

private:
    std::vector<AlgEntry> entries_;
    // Range [start, end) in sorted entries_ per SubsetId
    std::array<std::pair<size_t, size_t>, static_cast<size_t>(SubsetId::Count)> ranges_{};
};

} // namespace cubelab
