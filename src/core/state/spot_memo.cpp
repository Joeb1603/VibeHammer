#include "core/state/spot_memo.hpp"

#include <bit>

namespace wh40k::core {

namespace {

// The spots kept before the memo starts afresh (about 8 MB).
constexpr std::size_t kMaxSpots = std::size_t{1} << 19;

}  // namespace

SpotMemo::Key SpotMemo::key_of(const BasePose& target, const Base& mover, float mover_facing_deg, int count, float gap_mm) {
    const auto bits = [](float v) { return std::bit_cast<std::uint32_t>(v); };
    return Key{static_cast<std::uint32_t>(target.base.shape),
               bits(target.base.diameter_mm),
               bits(target.base.length_mm),
               bits(target.position.x),
               bits(target.position.y),
               bits(target.position.z),
               bits(target.facing_deg),
               static_cast<std::uint32_t>(mover.shape),
               bits(mover.diameter_mm),
               bits(mover.length_mm),
               bits(mover_facing_deg),
               static_cast<std::uint32_t>(count),
               bits(gap_mm)};
}

void SpotMemo::keep(const Key& key, const Spots& spots) {
    if (kept_spots_ > kMaxSpots) {
        rings_.clear();
        kept_spots_ = 0;
    }
    rings_.emplace(key, spots);
    kept_spots_ += spots.size();
}

}  // namespace wh40k::core
