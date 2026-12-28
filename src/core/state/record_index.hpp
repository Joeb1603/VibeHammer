#pragma once

// M214 (D-245): an index of a game's records (ArmyRulesState), so that a query reads only the effects that can matter to
// it. The queries (core/rules/record_effects.cpp) are asked thousands of times in the bot's simulated turns, and each used
// to walk every record, both sides and every attachment. The index is derived from the records and the attachments when
// an ArmyRulesState is put into its Shared value (they never change there), and is never part of the state: operator==
// and the JSON don't read it.

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <span>
#include <type_traits>
#include <variant>
#include <vector>

#include "core/state/rule_record.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

struct ArmyRulesState;

// The kinds of block an effect has: one bit per alternative of RecordBlock.
using BlockKinds = std::bitset<std::variant_size_v<RecordBlockVariant>>;

namespace index_detail {
template <typename T, typename Variant>
struct AlternativeIndex;
template <typename T, typename... Ts>
struct AlternativeIndex<T, std::variant<Ts...>> {
    static constexpr std::size_t value = [] {
        const std::array<bool, sizeof...(Ts)> same{std::is_same_v<T, Ts>...};
        std::size_t i = 0;
        while (i < same.size() && !same[i]) ++i;
        return i;
    }();
    static_assert(value < sizeof...(Ts), "not a block of RecordBlock");
};
}  // namespace index_detail

// The bits of the block types `T...`.
template <typename... T>
[[nodiscard]] BlockKinds block_kinds() {
    BlockKinds out;
    (out.set(index_detail::AlternativeIndex<T, RecordBlockVariant>::value), ...);
    return out;
}

// A passive effect in play: one of a record attached to `side`, not a stratagem's and with no trigger (those hold only
// through their persisting entries, GameState::rule_effects).
struct PassiveEffect {
    std::uint32_t record = 0;
    std::uint32_t effect = 0;
    Side side = Side::A;
    BlockKinds kinds;
};

struct RecordIndex {
    bool built = false;
    // In the order the queries read them: by record, then side A before side B, then by effect.
    std::vector<PassiveEffect> passive;
    std::vector<std::vector<BlockKinds>> kinds;  // [record][effect]
    BlockKinds passive_kinds;                    // every kind a passive effect has
    // The attachments (indexes into ArmyRulesState::attachments, in order):
    std::vector<std::vector<std::uint32_t>> attached;  // [2 * record + side]: of that record and side
    std::vector<std::uint32_t> range_changers;   // whose record changes an aura's range (no aura's own change)
    std::vector<std::uint32_t> always_in_aura;   // whose record has an "always_in_aura" block
    bool doctrines = false;                      // a record has a part of the Combat Doctrines (RuleRecord::doctrines)
    bool orders = false;                         // or of the Orders (RuleRecord::orders)

    // Derived data: two equal states are equal whether or not an index was built.
    friend bool operator==(const RecordIndex&, const RecordIndex&) { return true; }

    [[nodiscard]] std::span<const std::uint32_t> attached_to(std::uint32_t record, Side side) const {
        const std::size_t i = 2 * static_cast<std::size_t>(record) + (side == Side::A ? 0 : 1);
        return i < attached.size() ? std::span<const std::uint32_t>(attached[i]) : std::span<const std::uint32_t>{};
    }
    // The kinds of an effect's blocks (none for a reference out of range).
    [[nodiscard]] BlockKinds kinds_of(std::uint32_t record, std::uint32_t effect) const {
        return record < kinds.size() && effect < kinds[record].size() ? kinds[record][effect] : BlockKinds{};
    }
};

[[nodiscard]] RecordIndex build_record_index(const ArmyRulesState& rules);

}  // namespace wh40k::core
