#pragma once

// M153 (D-155): what the client shows of the army rules in play, built from core's read-only queries only (D-024): each
// modifier with its source (the dice cards and the attack previews), the auras on the board (22.01), the rules in
// effect on a unit (the datasheet window) and a side's stratagems (15.01) with whether each is usable now. With army
// rules off every function here returns nothing (the client then shows exactly what it showed before).

#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/rules/attacks.hpp"
#include "core/rules/modifier_pipeline.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/game_state.hpp"
#include "ring_outline.hpp"
#include "rules_help.hpp"
#include "stratagem_picks.hpp"

namespace wh40k::client {

// ---- Modifiers with their sources (app 02.02.01) ----

// A modifier's source: a core rule's name and number ("[HEAVY] (24.16)"), or a record's name ("Focus of Hatred").
[[nodiscard]] std::string modifier_source_name(const core::GameState& state, const core::ModifierSource& source);
// What a modifier does to `value`: "+1 to hit", "-1 to wound", "S +1", "BS improved by 1", "AP improved by 1", "D set
// to 0", "+1 to the charge roll".
[[nodiscard]] std::string modifier_words(core::ModifiedValue value, const core::Modifier& m);
// One line per modifier of `value` whose source is a record: "Focus of Hatred: +1 to hit". Core-sourced ones are left
// out (the cards and previews already name them, D-037, D-073, D-089).
[[nodiscard]] std::vector<EffectLine> record_modifier_lines(const core::GameState& state, core::ModifiedValue value,
                                                            std::span<const core::Modifier> modifiers);

// Which of an attack's rolls the lines are for.
enum class AttackRoll { Hit, Wound, Save, Damage, All };
// The records' part of an attack's values (core's selection_attack_values): their modifiers of BS/WS and the hit roll
// (Hit), S, the wound roll and the target's T (Wound), AP and the target's Sv / InSv (Save), D (Damage), their critical
// thresholds and their re-rolls of these rolls (by name). Empty with no record in play.
[[nodiscard]] std::vector<EffectLine> attack_record_lines(const core::GameState& state,
                                                          const core::AttackValues& values, core::UnitId target,
                                                          AttackRoll roll);
// The same for one selection (the values the engine gives it now). nullopt (no lines) when the selection's model or
// target is gone; `expected` (the batch's stored profile): no lines unless the values now give exactly it (so a card in
// the log never names a source the attack didn't have).
[[nodiscard]] std::vector<EffectLine> selection_record_lines(const core::GameState& state,
                                                             const core::WeaponSelection& selection,
                                                             const core::AttackContext& context, AttackRoll roll,
                                                             const core::AttackProfile* expected = nullptr);
// A charge roll's: the records' modifiers for charging `targets` (Eager for Vengeance's +1).
[[nodiscard]] std::vector<EffectLine> charge_record_lines(const core::GameState& state, core::UnitId unit,
                                                          const std::vector<core::UnitId>& targets);
// A battle-shock or Leadership test's: the records making it 3D6 (Synapse) and their modifiers of the unit's Ld.
// `battle_shock` false: a Leadership test's (app 01.06.01), the Ld modifiers only.
[[nodiscard]] std::vector<EffectLine> battle_shock_record_lines(const core::GameState& state, core::UnitId unit,
                                                                bool battle_shock = true);

// ---- The datasheet window ----

// "Army rules in effect now" for `unit`: each record effect that holds for it or one of its models (its name and what
// it does; a Combat Doctrine's definition is unit_doctrine_lines' instead, M182a), each characteristic a record changes ("Hive Tyrant: T 10 -> 11 (Some Rule)"), each ability or keyword a
// record grants ("Feel No Pain 5+ (Guardian Organism)"). Empty with army rules off.
[[nodiscard]] std::vector<std::string> army_rule_lines(const core::GameState& state, const core::Unit& unit);
// D-190 part 26: the limited rules of `unit` (or of its whole army) already used, by name, with the limit: {"Resilient
// Organism", "once per battle"}. Empty with army rules off.
struct UsedRule {
    std::string name;
    std::string limit;
    friend bool operator==(const UsedRule&, const UsedRule&) = default;
};
[[nodiscard]] std::vector<UsedRule> used_rules(const core::GameState& state, const core::Unit& unit);

// ---- Combat Doctrines and psychic levels (M182a, D-201) ----

// A doctrine's name as the cards print it: "assault" -> "Assault Doctrine".
[[nodiscard]] std::string doctrine_title(const std::string& name);
// The unit's Combat Doctrines active now (D-180), each with how long and what it does: "Assault Doctrine active until the
// start of your next Command phase: ..." ("in addition to any other" where it is); empty with none.
[[nodiscard]] std::vector<std::string> unit_doctrine_lines(const core::GameState& state, const core::Unit& unit);
// The unit's psyker level (D-187, PS1) and psychic abilities: "Psyker level 2: 1 of 2 psychic levels used this battle
// round" (the levels counted only where a psychic limit holds), "Psychic abilities: Veil of Time (level 1), ..."; empty
// for a unit that is no psyker and has none.
[[nodiscard]] std::vector<std::string> unit_psychic_lines(const core::GameState& state, const core::Unit& unit);
// Doctrines first, then its Orders (unit_order_lines), then the psychic lines (the datasheet window's and the selected
// unit's lines).
[[nodiscard]] std::vector<std::string> unit_rule_state_lines(const core::GameState& state, const core::Unit& unit);
// Short tags for a unit's row in the army list: "Assault Doctrine", "Order: Take Aim!", "2 Orders left", "psyker 1/2";
// empty with none.
[[nodiscard]] std::vector<std::string> unit_rule_tags(const core::GameState& state, const core::Unit& unit);

// A side's Combat Doctrines (D-180): each with what it does, how often the side has selected it this battle, whether it
// can select it again (each once per battle, plus the extra selections its rules allow) and the units it is active for.
struct DoctrineView {
    std::string title;    // "Assault Doctrine"
    std::string effect;   // its definition's words
    int selections = 0;   // this battle
    bool selectable = false;
    std::vector<core::UnitId> active_for;
    friend bool operator==(const DoctrineView&, const DoctrineView&) = default;
};
// Empty with army rules off or when the side's records define none.
[[nodiscard]] std::vector<DoctrineView> side_doctrine_views(const core::GameState& state, core::Side side);
// "Selected once this battle; can't be selected again", "Not selected yet", ...
[[nodiscard]] std::string doctrine_status_text(const DoctrineView& view);

// ---- Astra Militarum's Orders (M211b, D-244) ----

// The Orders affecting `unit` now (D-232, OR1, OR4), each with how long and what it does: "Take Aim! Order active until
// the start of your next Command phase: ..." ("shared with it by Kasrkin 3" where another unit shares it); then each of
// its OFFICER models that can issue Orders: "Cadian Castellan: 1 Order left to issue this battle round". Empty with no
// Orders in play.
[[nodiscard]] std::vector<std::string> unit_order_lines(const core::GameState& state, const core::Unit& unit);

// An Order one side's rules define: what it does, which units it can be issued to (empty: any its OFFICERs can order) and
// the units it affects now.
struct OrderView {
    std::string title;   // "Take Aim!"
    std::string effect;  // its definition's words
    std::string to;      // "ARMOURED SKIRMISHER units"
    std::vector<core::UnitId> affects;
    friend bool operator==(const OrderView&, const OrderView&) = default;
};
// An OFFICER model that can issue Orders now, and how many it has left this battle round (core's orders_left).
struct OfficerView {
    core::UnitId unit{};
    std::string model;  // its type: "Cadian Castellan"
    int left = 0;
    std::optional<core::UnitId> embarked_in;  // it issues them from within that TRANSPORT
    friend bool operator==(const OfficerView&, const OfficerView&) = default;
};
struct OrdersView {
    std::vector<OfficerView> officers;  // in unit order, the embarked ones last
    std::vector<OrderView> orders;      // in record order (side_orders)
    friend bool operator==(const OrdersView&, const OrdersView&) = default;
};
// Empty with army rules off or when the side's records define no Order.
[[nodiscard]] OrdersView side_orders_view(const core::GameState& state, core::Side side);
// "3 Orders left this battle round: 2 with Cadian Castellan 1, 1 with Ursula Creed 4", "No Orders left this battle round",
// "No OFFICER can issue Orders now".
[[nodiscard]] std::string orders_left_text(const core::GameState& state, const OrdersView& view);
// "Affects Kasrkin 3", "Affects no unit now".
[[nodiscard]] std::string order_status_text(const core::GameState& state, const OrderView& view);

// ---- Rule markers (M168b, D-175) ----

struct RuleMarkerView {
    core::Position at{};
    float radius_mm = 0.0f;
    core::Side side = core::Side::A;
    std::string label;  // "Tunnel Marker (Side A)"
    friend bool operator==(const RuleMarkerView&, const RuleMarkerView&) = default;
};
// Every marker a rule placed and not yet removed (GameState::markers: Surprise Assault's Tunnel Markers), at its
// footprint, for its player: drawn on the board in that player's colour. Empty when there is none.
[[nodiscard]] std::vector<RuleMarkerView> rule_marker_views(const core::GameState& state);

// ---- Auras (22.01) ----

struct AuraView {
    std::string name;     // the record's name: "Synapse"
    std::string effect;   // what it does: "its battle-shock tests roll 3D6; add 1 to the S of its melee weapons"
    core::Side side = core::Side::A;
    std::vector<core::AuraSourceModel> sources;  // a ring round each
    std::vector<core::UnitId> affected;          // the units within it now
    friend bool operator==(const AuraView&, const AuraView&) = default;
};
// Every aura in play (core's auras_in_play), worded; empty with army rules off.
[[nodiscard]] std::vector<AuraView> aura_views(const core::GameState& state);
// The circles to draw: one per source model, the aura's range out from its base's edge (01.04; round its circumscribed
// radius for an oval, D-074).
[[nodiscard]] std::vector<Circle> aura_circles(const core::GameState& state, const std::vector<AuraView>& auras);
// The board tooltip's lines at `at`: each aura whose ring holds the point ("Synapse (Side B aura, 22.01): ..." and the
// units in it), empty when none.
[[nodiscard]] std::vector<std::string> aura_tooltip(const core::GameState& state, const std::vector<AuraView>& auras,
                                                    const core::Position& at);
// Whether `unit` is in one of the auras (its models are marked on the board).
[[nodiscard]] bool in_an_aura(const std::vector<AuraView>& auras, core::UnitId unit);

// ---- A side's stratagems (15.01) ----

struct StratagemRow {
    core::Stratagem stratagem{};
    StratagemCard card;
    bool faction = false;
    bool usable = false;  // a legal answer of the side's uses it now
    std::string why;      // "Usable now", or why not: the CP (15.01), the window's refusal, its WHEN
    bool refused = false;  // its WHEN is now (the side's window) and `why` is what stops it: a limit, or no unit to target
    friend bool operator==(const StratagemRow&, const StratagemRow&) = default;
};
// The side's faction stratagems (in record order), then the core ten (15.02-15.12); empty with army rules off.
[[nodiscard]] std::vector<StratagemRow> stratagem_list(const core::GameState& state, core::Side side);

}  // namespace wh40k::client
