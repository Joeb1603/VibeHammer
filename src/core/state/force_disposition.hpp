#pragma once

// M123 (D-125): the mission pack's five force dispositions (docs/gdmissions/force_disposition.md). Each primary mission
// card belongs to one disposition's deck and is the one that disposition scores against one opposing disposition.

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace wh40k::core {

enum class ForceDisposition : std::uint8_t { TakeAndHold, PurgeTheFoe, Reconnaissance, PriorityAssets, Disruption };

inline constexpr std::array<ForceDisposition, 5> kForceDispositions = {
    ForceDisposition::TakeAndHold, ForceDisposition::PurgeTheFoe, ForceDisposition::Reconnaissance,
    ForceDisposition::PriorityAssets, ForceDisposition::Disruption};

// Also the JSON and file names: "take_and_hold", "purge_the_foe", "reconnaissance", "priority_assets", "disruption".
[[nodiscard]] std::string_view force_disposition_name(ForceDisposition d);
[[nodiscard]] std::optional<ForceDisposition> force_disposition_from_name(std::string_view name);
// As the cards print it: "Take and Hold", ...
[[nodiscard]] std::string_view force_disposition_title(ForceDisposition d);

}  // namespace wh40k::core
