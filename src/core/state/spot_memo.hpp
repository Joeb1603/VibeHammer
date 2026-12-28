#pragma once

// M214 (D-245): remembered contact spots. The bot weighs a charge from many places at the same few targets, and each time
// asked where a base of its own stands in contact with each of them, all round: for two oval bases a search per direction,
// most of its slowest single moves. The spots are a function of the target's base and pose, the mover's base and facing,
// the number of directions and the gap alone (contact_ring, client_2d/logic/base_shape.hpp, which works them out), so a
// memo that keeps each ring under exactly those gives the same spots. Only the bot attaches one (state_memos.hpp).

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <vector>

#include "core/geometry/pose.hpp"
#include "core/geometry/primitives.hpp"

namespace wh40k::core {

class SpotMemo {
public:
    using Spots = std::vector<std::optional<Position>>;  // one per direction

    // The ring kept for these, or `work()` kept from now on. The answer is a copy: a later question may start the memo
    // afresh.
    template <typename Work>
    [[nodiscard]] Spots ring(const BasePose& target, const Base& mover, float mover_facing_deg, int count, float gap_mm,
                             Work&& work) {
        const Key key = key_of(target, mover, mover_facing_deg, count, gap_mm);
        if (const auto it = rings_.find(key); it != rings_.end()) {
            ++hits_;
            return it->second;
        }
        Spots spots = work();
        keep(key, spots);
        return spots;
    }

    // Rings kept, and how often one was found (tests and measurements).
    [[nodiscard]] std::size_t size() const noexcept { return rings_.size(); }
    [[nodiscard]] std::size_t hits() const noexcept { return hits_; }

private:
    using Key = std::array<std::uint32_t, 13>;
    static Key key_of(const BasePose& target, const Base& mover, float mover_facing_deg, int count, float gap_mm);
    void keep(const Key& key, const Spots& spots);

    std::map<Key, Spots> rings_;
    std::size_t kept_spots_ = 0;
    std::size_t hits_ = 0;
};

}  // namespace wh40k::core
