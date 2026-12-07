#pragma once

// D-079 (M72): the random army's own generator and its random unit, shared since M142 (D-144) by the format-1 random
// army (army_list.cpp) and the random roster (random_roster.cpp). Deterministic, independent of the game's dice.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

#include "core/data/army_list.hpp"
#include "core/data/datasheet.hpp"

namespace wh40k::core::detail {

// SplitMix64: random_army's own generator (deterministic, independent of the game's dice).
class SplitMix64 {
public:
    explicit SplitMix64(std::uint64_t seed) : state_(seed) {}
    std::uint64_t next() {
        std::uint64_t z = (state_ += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    std::size_t below(std::size_t n) { return n == 0 ? 0 : static_cast<std::size_t>(next() % n); }

private:
    std::uint64_t state_;
};

// D-079: a random unit of the datasheet (it must have list data): a random size, random model types and pickable
// loadouts within its limits, with no unit_problems; 20 tries, then default_unit (nullopt if that fails too).
[[nodiscard]] std::optional<ArmyUnit> random_unit(const Datasheet& ds, const std::string& file, SplitMix64& rng);

}  // namespace wh40k::core::detail
