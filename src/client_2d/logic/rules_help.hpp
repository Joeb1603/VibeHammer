#pragma once

// Plain-English help for weapon abilities, keywords and shooting types (D-037, M24), and the lines that
// say what a weapon's abilities do to a particular volley. Text is paraphrased from docs/rules (with the
// rule number); what applies comes from core's read-only ability_effects (D-024). Plain ASCII only (the
// font has no other glyphs, D-034).

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/model/unit.hpp"
#include "core/model/weapon.hpp"
#include "core/rules/attack_types.hpp"
#include "core/rules/shooting_types.hpp"
#include "core/state/securing.hpp"
#include "core/state/surging.hpp"
#include "core/state/unit_actions.hpp"

namespace wh40k::client {

struct HelpEntry {
    std::string title;    // "[RAPID FIRE 1]", "INFANTRY", "Assault shooting"
    std::string summary;  // what it does, in plain words
    std::string rule;     // "24.30"
    bool in_this_game = false;  // the engine applies it
    friend bool operator==(const HelpEntry&, const HelpEntry&) = default;
};

[[nodiscard]] HelpEntry weapon_ability_help(const core::WeaponAbility& ability);
// M103 (D-105): a unit core ability (24.08 Deadly Demise, 24.12 Feel No Pain, 24.31 Scouts, ...), titled as the datasheet
// writes it ("Deadly Demise D6"). M104 (D-106): Feel No Pain and Deadly Demise are applied (`in_this_game`); the others
// are not yet, and their summary says so.
[[nodiscard]] HelpEntry unit_ability_help(const core::UnitAbility& ability);
// `faction`: a faction keyword (02.05: used when building armies).
[[nodiscard]] HelpEntry keyword_help(std::string_view keyword, bool faction = false);
[[nodiscard]] HelpEntry shooting_type_help(core::ShootingType type);
// M108 (D-110): an action (16.01): its card (STARTS, UNITS, USE LIMIT, COMPLETES, EFFECT) and the rules of 16.01.
[[nodiscard]] HelpEntry action_help(const core::ActionDefinition& action);
// M109 (D-111): a rule that secures objectives (14.03): its timing, its units and what securing does.
[[nodiscard]] HelpEntry secure_rule_help(const core::SecureRule& rule);
// M109 (D-111): 14.03 Secured Objectives, for a secured objective on the board and the Game panel.
[[nodiscard]] HelpEntry secured_objective_help();
// M110 (D-112): 20 Strategic Reserves (placing, the 50% limit, arriving by an ingress move, the end of battle round 3).
[[nodiscard]] HelpEntry strategic_reserves_help();
// M110 (D-112): 15.07 Rapid Ingress.
[[nodiscard]] HelpEntry rapid_ingress_help();
// M112 (D-114): 15.03 Epic Challenge and 15.10 Smokescreen.
[[nodiscard]] HelpEntry epic_challenge_help();
[[nodiscard]] HelpEntry smokescreen_help();
// M113 (D-115): 21.03 Flying Models (taking to the skies, with 24.17 Hover), a rule that allows a surge move (21.01) and
// 21.02's surge move.
[[nodiscard]] HelpEntry taking_to_the_skies_help();
[[nodiscard]] HelpEntry surge_rule_help(const core::SurgeRule& rule);
[[nodiscard]] HelpEntry surge_move_help();
// M114 (D-116): 23 Aircraft (deployment in reserves, the moves, back to reserves, charging and fighting).
[[nodiscard]] HelpEntry aircraft_help();
// M111 (D-113): 18 Transports (capacity, embarking, the disembark move and its modes, the emergency disembark).
[[nodiscard]] HelpEntry transports_help();
// M182a (D-201, M183's check): who sets up first while deploying: in a mission-pack game the Defender, a unit with a
// TITANIC model counting as two set-ups (D-128); otherwise the side taking the second turn (D-081).
[[nodiscard]] std::string deployment_order_text(const core::GameState& state);

// What one of a weapon's abilities does to a volley.
enum class EffectKind {
    Active,     // it changes these attacks (extra attacks, +1 to hit, hits automatically)
    Hurts,      // it changes these attacks for the worse (the target's cover, -1 to hit): shown "-" in red
    Inactive,   // it could, but its condition isn't met here (shown red)
    Info,       // it acts elsewhere (e.g. [ASSAULT] lets the unit shoot after Advancing)
    NotInGame,  // the engine doesn't implement it yet
};

struct EffectLine {
    std::string text;  // "Rapid Fire 1: +5 attacks (target within half range, 12\")"
    EffectKind kind = EffectKind::Info;
    friend bool operator==(const EffectLine&, const EffectLine&) = default;
};

// One line per ability on `weapon`, summed over `selections` (every selection uses `weapon`). With the
// shooting type, [ASSAULT] / [CLOSE-QUARTERS] are Active when they are what lets the unit shoot that way
// (10.05 / 10.06), and Info otherwise. M99: `target` is the selections' target unit, which [ANTI] reads (24.03); without
// it [ANTI] shows as having no effect.
[[nodiscard]] std::vector<EffectLine> effect_lines(const core::WeaponProfile& weapon,
                                                   std::span<const core::WeaponSelection> selections,
                                                   const core::AttackContext& context,
                                                   std::optional<core::ShootingType> type = std::nullopt,
                                                   const core::Unit* target = nullptr);

// D-073: what the shooting type and the target did to these selections' hit rolls: one line per rule that gave them
// -1 when their targets were selected (10.06: a MONSTER/VEHICLE in close-quarters shooting; 17.03: an engaged
// MONSTER/VEHICLE target), and one when D-011 caps `net`, the attacks' whole hit roll modifier ([HEAVY] included).
[[nodiscard]] std::vector<EffectLine> hit_modifier_lines(std::span<const core::WeaponSelection> selections, int net);

// M88 (D-089): 13.08 Benefit of Cover on these selections (one weapon profile with skill `skill`, before cover): one
// line when any of them has it, "Benefit of cover: BS 3+ worsened to 4+ (13.08)" (with "(n of N models)" when only some
// do). Nothing for [TORRENT] (no BS) or when none has it. M105 (D-107): `target` with 24.33 Stealth names it: "Benefit of
// cover (Stealth): BS 3+ worsened to 4+ (24.33, 13.08)".
[[nodiscard]] std::vector<EffectLine> cover_lines(std::span<const core::WeaponSelection> selections,
                                                  std::optional<int> skill, const core::Unit* target = nullptr);
[[nodiscard]] HelpEntry benefit_of_cover_help();

// D-073: help for 17.01 / 17.03 (the MONSTER and VEHICLE keywords' rules in this game).
[[nodiscard]] HelpEntry monsters_moving_help();
[[nodiscard]] HelpEntry engaged_monster_target_help();

// "24\"  A2  BS3+  S4  AP-1  D1" (WS for melee).
[[nodiscard]] std::string profile_stats(const core::WeaponProfile& weapon);
// "D2", but a rolled damage alone: "D6+1", as datasheets write it.
[[nodiscard]] std::string damage_text(const core::DiceExpr& damage);

// D-069 Random Characteristics: help for a random A ("Random A (D6+3)") or D ("Random D (D6+1)"); nullopt when the
// characteristic is fixed.
[[nodiscard]] std::optional<HelpEntry> random_attacks_help(const core::WeaponProfile& weapon);
[[nodiscard]] std::optional<HelpEntry> random_damage_help(const core::WeaponProfile& weapon);
// D-069: one Info line per random characteristic of `weapon`, for the weapon menus: "Attacks D6+3 per model, rolled
// when the attacks are resolved (D-069)".
[[nodiscard]] std::vector<EffectLine> random_characteristic_lines(const core::WeaponProfile& weapon);

}  // namespace wh40k::client
