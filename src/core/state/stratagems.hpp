#pragma once

// D-096 (M95): stratagems (15) and the reaction windows they are used in (01.03.02 Rules Sequencing, app-only). A window
// is a timing at which a side can use one or more of its rules; the engine offers it as a UseStratagems decision only
// when that side can use a stratagem there. D-099 (M97): Explosives is used at the Shoot decision instead (no window),
// and the effects of Explosives and Crushing Impact run as a StratagemEffect.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "core/state/decision.hpp"
#include "core/state/rule_uses.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

// 15: the stratagems the engine implements (declared in core/state/decision.hpp). Appended at the end only (JSON names,
// the bots' state_hash).
// M149 (D-151): an id, no longer a closed list: the ten core stratagems keep their values (0-9, their JSON names), and
// a faction stratagem's id is kFirstRecordStratagem + its record's index in GameState::army_rules->records (JSON
// "record:N", as action::UseRule names a record). Read a faction stratagem's name, CP, WHEN and TARGET from its record
// (core/rules/record_stratagems.hpp), never from the functions below, which know the core ten only.
enum class Stratagem : std::uint16_t {
    CommandReroll,       // 15.02 Command Re-roll (1CP)
    InsaneBravery,       // 15.04 Insane Bravery (1CP, once per battle)
    FireOverwatch,       // 15.08 Fire Overwatch (1CP; D-097, M96)
    HeroicIntervention,  // 15.11 Heroic Intervention (1CP; Into the Fray +1CP)
    Counteroffensive,    // 15.12 Counteroffensive (2CP)
    Explosives,          // 15.05 Explosives (1CP; D-099, M97; the PDF's number, D-098)
    CrushingImpact,      // 15.06 Crushing Impact (1CP; D-099)
    RapidIngress,        // 15.07 Rapid Ingress (1CP; D-112, M110)
    EpicChallenge,       // 15.03 Epic Challenge (1CP; D-114, M112)
    Smokescreen,         // 15.10 Smokescreen (1CP; D-114)
};

// M149 (D-151): the first faction stratagem's id; a record's stratagem and back.
inline constexpr std::uint16_t kFirstRecordStratagem = 256;
[[nodiscard]] constexpr bool is_core_stratagem(Stratagem s) noexcept {
    return static_cast<std::uint16_t>(s) < kFirstRecordStratagem;
}
[[nodiscard]] constexpr Stratagem record_stratagem(std::uint32_t record) noexcept {
    return static_cast<Stratagem>(static_cast<std::uint16_t>(kFirstRecordStratagem + record));
}
[[nodiscard]] constexpr std::optional<std::uint32_t> stratagem_record(Stratagem s) noexcept {
    if (is_core_stratagem(s)) return std::nullopt;
    return static_cast<std::uint32_t>(static_cast<std::uint16_t>(s) - kFirstRecordStratagem);
}

// D-097 (M96): 15.11 Heroic Intervention's modes, selected before the charge roll (with the stratagem). Appended only.
enum class StratagemMode : std::uint8_t {
    LeapToDefend,  // only enemy units that made a charge move this phase can be charge targets
    IntoTheFray,   // +1CP; the charge roll is at most 6; any enemy unit within 6" can be a charge target
};

// Every stratagem the engine implements, in enum order (D-097: for the clients' and the bots' lists).
inline constexpr std::array<Stratagem, 10> kAllStratagems{
    Stratagem::CommandReroll,    Stratagem::InsaneBravery,  Stratagem::FireOverwatch,  Stratagem::HeroicIntervention,
    Stratagem::Counteroffensive, Stratagem::Explosives,     Stratagem::CrushingImpact, Stratagem::RapidIngress,
    Stratagem::EpicChallenge,    Stratagem::Smokescreen};

// The core ten's (a faction stratagem's: "a stratagem", "?", 0; read its record instead, M149).
[[nodiscard]] std::string_view stratagem_name(Stratagem s);  // "Command Re-roll", as the rules name it
[[nodiscard]] std::string_view stratagem_key(Stratagem s);   // "CommandReroll"; also the JSON name
[[nodiscard]] std::optional<Stratagem> stratagem_from_key(std::string_view key);
[[nodiscard]] std::string_view stratagem_rule(Stratagem s);  // "15.02"
[[nodiscard]] int stratagem_cost(Stratagem s);               // its CP cost (15.01)
[[nodiscard]] bool once_per_battle(Stratagem s);             // its RESTRICTIONS say once per battle
[[nodiscard]] std::string_view stratagem_mode_name(StratagemMode m);  // "Leap to Defend"
[[nodiscard]] std::string_view stratagem_mode_key(StratagemMode m);   // "LeapToDefend"; also the JSON name
[[nodiscard]] std::optional<StratagemMode> stratagem_mode_from_key(std::string_view key);
// 15.01 / FAQ Q45: what using `s` in `mode` costs. Into the Fray's +1CP makes Heroic Intervention's original cost 2CP.
[[nodiscard]] int stratagem_use_cost(Stratagem s, std::optional<StratagemMode> mode);
// D-097: whether `s` is used in a mode (Heroic Intervention), so its answer must name one.
[[nodiscard]] bool has_modes(Stratagem s);
// D-114 (M112): whether using `s` selects a model of its unit (15.03 Epic Challenge's CHARACTER model), so its answer
// must name one.
[[nodiscard]] bool selects_model(Stratagem s);

// 15.01: one side's record of the stratagems it has used. The per-phase lists end with the phase (D-096: cleared on
// leaving each End of Phase step); the once-per-battle list never ends.
struct StratagemRecord {
    std::vector<Stratagem> used_this_phase;   // 15.01: the same stratagem at most once per phase
    std::vector<UnitId> targeted_this_phase;  // 15.01: one stratagem per unit per phase
    std::vector<Stratagem> used_this_battle;  // the once-per-battle stratagems used (15.04)
    [[nodiscard]] bool empty() const noexcept {
        return used_this_phase.empty() && targeted_this_phase.empty() && used_this_battle.empty();
    }
    friend bool operator==(const StratagemRecord&, const StratagemRecord&) = default;
};

// D-096: an open window. The roll it comes after (AfterRoll) or before (BeforeRoll), for `unit` (its controlling player
// rolls; for a Save the target unit, for a Damage roll the attacker, as the RollDice was). Set only while its
// UseStratagems decision waits, never at another decision. D-097 (M96): an EndOfPhase window has no roll and no unit;
// an AfterAttacks window has no roll, and its unit is the enemy unit that has just fought.
struct StratagemWindow {
    WindowTiming timing = WindowTiming::AfterRoll;
    std::optional<RollKind> roll = RollKind::Hit;
    std::optional<UnitId> unit;
    std::size_t batch = 0;          // the attack batch the roll is for (attack rolls only; 0 otherwise)
    std::vector<Side> sides;        // 01.03.02: the sides still to answer, in order; the first answers now
    std::vector<int> faces;         // AfterRoll: the roll's dice, as rolled (and as re-rolled)
    std::vector<std::size_t> rerolled{};  // 01.05.02: the dice already re-rolled, ascending (Twin-linked's too)
    // M147 (D-149): the dice the records' mandatory re-rolls are due on (the 1s), ascending: while not empty the roller
    // makes them (RollDice{Reroll}) before the roll goes on; and the dice a record has set to a value (01.05.08),
    // ascending, never re-rolled or set again. Each omitted from JSON when empty.
    std::vector<std::size_t> reroll_due{};
    std::vector<std::size_t> set_dice{};
    // M148 (D-150): the optional triggered rules the window offers (a trigger's window: its side's, each used once);
    // omitted from JSON when empty.
    std::vector<TriggeredRule> triggered{};
    // M150 (D-152): an AfterMoveEnded window's move (absent: an ingress or disembark move); omitted from JSON when absent.
    std::optional<MoveType> moved{};
    // M159 (D-165): an AfterSetUp window's set-up, an AfterTest window's test (a Battle-shock test or not, passed or
    // not); each omitted from JSON when absent.
    std::optional<RecordSetUp> how{};
    std::optional<bool> battle_shock{};
    std::optional<bool> passed{};
    // M162 (D-168): an AfterDestroys window's victim (the enemy unit destroyed) and an AfterShooting window's units hit
    // (the units the attacks hit, in unit order), each kept only for a faction stratagem in play that reads it (a WHEN's
    // "victim", a TARGET's "hit"); each omitted from JSON when absent or empty.
    std::optional<UnitId> victim{};
    std::vector<UnitId> hit{};
    // M168 (D-174): a Destroyed window's unit's last model as it was (05.04.06: "within 6\" of that destroyed unit"),
    // kept only for a faction stratagem in play whose TARGET is measured from it; omitted from JSON when absent.
    std::optional<Model> last_model{};
    // M168 (D-174): an AfterShooting window's units that lost wounds to the attacks (in unit order), kept only for a
    // faction stratagem in play whose TARGET reads it ("wounded"); omitted from JSON when empty.
    std::vector<UnitId> wounded{};
    // M175 (D-191, F3): an AfterShooting window's units one or more of whose models the attacks destroyed (in unit
    // order), kept only for a faction stratagem in play whose TARGET reads it ("lost_models"); omitted from JSON when
    // empty.
    std::vector<UnitId> lost_models{};
    // M176 (D-192, F1): an AfterShooting window's units the attacks targeted (in unit order), kept only for a faction
    // stratagem in play whose has_shot TARGET reads it ("targeted"); JSON "targets", omitted when empty.
    std::vector<UnitId> targets{};
    // M176 (D-192, F6): an AfterMoveEnded window's enemy units the Fall Back move's unit was engaged with as the move
    // began (in unit order), kept only for a faction stratagem in play whose TARGET reads it ("fell_back_from"); JSON
    // "left", omitted when empty.
    std::vector<UnitId> left{};
    // M181b (D-199, W1): the window a core stratagem's effect closed, opened again once the effect is resolved (a save
    // or replay of format 8 or older never met it: declined there). JSON "reopened", omitted when false.
    bool reopened = false;
    friend bool operator==(const StratagemWindow&, const StratagemWindow&) = default;
};

// D-099 (M97): the EFFECT of 15.05 Explosives or 15.06 Crushing Impact, once the stratagem is used on `unit` and its CP
// are paid (15.01), until its mortal wounds are inflicted: the model and enemy unit selected (SelectModelAndEnemy), the
// roll (RollDice), then the enemy unit's casualties and the unit's (OrderCasualties, 06.02). Omitted from JSON when
// absent (FlowState::effect).
struct StratagemEffect {
    Stratagem stratagem = Stratagem::Explosives;
    UnitId unit;                   // the stratagem's target: the EXPLOSIVES/GRENADES or MONSTER/VEHICLE unit
    std::optional<ModelId> model;  // steps 1-2, once selected: the model of the unit
    std::optional<UnitId> enemy;   // and the enemy unit
    bool rolled = false;           // step 3: the dice are rolled
    int enemy_mortal_wounds = 0;   // the mortal wounds still to inflict on the enemy unit (after the cap)
    int unit_mortal_wounds = 0;    // Crushing Impact: the mortal wounds still to inflict on the unit (after the cap)
    friend bool operator==(const StratagemEffect&, const StratagemEffect&) = default;
};

// 01.03.02 Rules Sequencing, for the optional rules (stratagems) of one timing: the active player's first, then the
// opposing player's, each only if they have one to use. (Mandatory rules are the engine's own flow and come first.)
[[nodiscard]] std::vector<Side> sequence_sides(Side active, std::array<bool, 2> has_rule);

}  // namespace wh40k::core
