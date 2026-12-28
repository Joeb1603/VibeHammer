#pragma once

// M214 (D-245): remembered line of sight answers. In the bot's simulated turns no model moves, yet every step asks again
// which models see which: nearly half of the bot's thinking. A line of sight (06.01, 13.10, 13.11) and full visibility
// (13.08) are functions of the two bases, the bases that can stand in the way and the terrain alone, so a memo that
// keeps each answer under exactly those gives the same answers. Only the bot attaches one, to its own copies of a state
// (state_memos.hpp); the game's own state has none and works every answer out.

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "core/geometry/pose.hpp"
#include "core/geometry/terrain_shape.hpp"
#include "core/state/terrain.hpp"

namespace wh40k::core {

class SightMemo {
public:
    // For states with exactly this terrain (it is fixed for a game); `terrain` is kept to check that.
    explicit SightMemo(std::vector<TerrainArea> terrain);
    [[nodiscard]] const std::vector<TerrainArea>& terrain() const noexcept { return terrain_; }

    // has_line_of_sight(observer, observed, blockers, shapes) (with no shapes: past the models only). `mask` names
    // `shapes`: TerrainView's areas mask, whose sight_blockers they are.
    [[nodiscard]] bool line_of_sight(const PosedModel& observer, const PosedModel& observed,
                                     std::span<const PosedModel> blockers, std::uint32_t mask,
                                     std::span<const TerrainShape* const> shapes);
    // fully_visible_past(observer, observed, shapes), `shapes` the cover_blockers of `mask`, or every Dense feature.
    enum class Past : std::uint8_t { CoverBlockers, DenseFeatures };
    [[nodiscard]] bool fully_visible(const PosedModel& observer, const PosedModel& observed, Past past, std::uint32_t mask,
                                     std::span<const TerrainShape* const> shapes);

    // Answers kept, and how often one was found (tests and measurements).
    [[nodiscard]] std::size_t size() const noexcept { return count_; }
    [[nodiscard]] std::size_t hits() const noexcept { return hits_; }

private:
    struct Slot {
        std::uint64_t hash = 0;
        std::uint32_t at = 0;    // the key's place in words_
        std::uint32_t size = 0;  // its length; 0: an empty slot
        bool answer = false;
    };

    void add(const PosedModel& m);
    // The slot of key_ (its hash `hash`): its own, or the empty one it goes into.
    [[nodiscard]] std::size_t slot_of(std::uint64_t hash) const;
    template <typename Work>
    bool remember(Work&& work);
    void grow();

    std::vector<TerrainArea> terrain_;
    std::vector<Slot> slots_;           // open addressing, a power of two
    std::vector<std::uint32_t> words_;  // the keys, one after another
    std::size_t count_ = 0;
    std::size_t hits_ = 0;
    // Reused from question to question.
    std::vector<std::uint32_t> key_;
    std::vector<PosedModel> near_;
};

}  // namespace wh40k::core
