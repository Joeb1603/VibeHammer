#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace wh40k::core {

// 09.02 Select Move Type (the V1 move types; disembark/ingress are post-V1).
enum class MoveType : std::uint8_t {
    RemainStationary,  // 09.04
    Normal,            // 09.05
    Advance,           // 09.06
    FallBack,          // 09.07
    Charge,            // 11.04 (Charge phase only; not selectable in 09.02)
    PileIn,            // 12.03 (Fight phase only)
    Consolidation,     // 12.08 (Fight phase only)
    Scout,             // 24.32 (M106, D-108: the Resolve Pre-battle Abilities step only)
    Surge,             // 21.02 (M113, D-115: when a rule allowing it is triggered)
};

// 09.07 Before Moving: select fall-back mode.
enum class FallBackMode : std::uint8_t {
    OrderedRetreat,   // only if the unit is not battle-shocked
    DesperateEscape,  // hazard roll per model; may move through enemy models; battle-shock roll after
};

// 12.08 Before Moving: select consolidation mode (mandatory, in this priority order).
enum class ConsolidationMode : std::uint8_t {
    Ongoing,    // the unit is engaged: every enemy unit it is engaged with
    Engaging,   // otherwise, one or more enemy units within 3"
    Objective,  // otherwise, one objective within 3" (M90, D-091: the mission's objective areas)
};

// M111 (D-113): 18.04 Before Moving: the disembark mode (Rapid, Tactical, Combat), and 18.05's emergency disembark move.
enum class DisembarkMode : std::uint8_t {
    Rapid,      // 18.04: the TRANSPORT made a normal or ingress move this phase (3"; no charge this turn)
    Tactical,   // 18.04: it remained stationary or has not been selected to move (3"; then a normal or advance move)
    Combat,     // 18.04: otherwise (hazard rolls; 6"; may be engaged with its enemies; battle-shocked, no charge)
    Emergency,  // 18.05: the TRANSPORT was just destroyed (hazard rolls; 6"; battle-shocked, no charge)
    // M174b (D-189, TP1): the app's moves a rule allows (D-093): 18.06 Assault Disembark (3", no After Moving
    // restriction) and 18.07 Shock Disembark (3", even after the TRANSPORT advanced; no charge this turn).
    Assault,
    Shock,
};

[[nodiscard]] std::string_view disembark_mode_name(DisembarkMode m);  // "Rapid"; also the JSON name
[[nodiscard]] std::string_view disembark_mode_rule(DisembarkMode m);  // "18.04" / "18.05"
[[nodiscard]] std::optional<DisembarkMode> disembark_mode_from_name(std::string_view name);

[[nodiscard]] std::string_view move_type_name(MoveType t);  // also the JSON name
[[nodiscard]] std::string_view move_type_rule(MoveType t);  // "09.05"
[[nodiscard]] std::optional<MoveType> move_type_from_name(std::string_view name);
[[nodiscard]] std::string_view fall_back_mode_name(FallBackMode m);
[[nodiscard]] std::optional<FallBackMode> fall_back_mode_from_name(std::string_view name);
[[nodiscard]] std::string_view consolidation_mode_name(ConsolidationMode m);
[[nodiscard]] std::optional<ConsolidationMode> consolidation_mode_from_name(std::string_view name);

}  // namespace wh40k::core
