#pragma once

// What a unit's datasheet window shows (D-034, M21): built from the live unit, so it follows casualties.
// Display only (D-024).

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/model/unit.hpp"
#include "core/state/army_rules.hpp"
#include "core/model/weapon.hpp"
#include "rules_help.hpp"

namespace wh40k::client {

// One row of the profile table: a model type and its characteristics as text (02.02).
struct DatasheetStatRow {
    std::string model_type;  // e.g. "Intercessor"
    int count = 0;           // models of this type and profile on the table
    std::string move, toughness, save, invuln_save, wounds, leadership, objective_control;
    // Look A (D-190): the base, moved here from the board's hover by Joe's decision: "32mm", "60 x 35mm oval",
    // "hull 120 x 92mm" (a model without a base, 17.02).
    std::string base;
};

// Look A (D-190): a base's size in words, as the datasheet shows it.
[[nodiscard]] std::string base_text(const core::Base& base);

// One weapon profile (02.04) carried by models in the unit.
struct DatasheetWeaponRow {
    std::string name;  // the profile name, e.g. "Bolt Rifle - Saturation"
    std::string range, attacks, skill, strength, armour_penetration, damage;
    std::string abilities;  // e.g. "[ASSAULT] [RAPID FIRE 1]"; empty when none
    std::vector<HelpEntry> ability_help;  // D-037: one per ability, in the same order
    std::optional<HelpEntry> attacks_help;  // D-069: a random A's help (Random Characteristics); nullopt when fixed
    std::optional<HelpEntry> damage_help;   // D-069: a random D's
    int carried_by = 0;     // models carrying the weapon
};

struct DatasheetAbility {
    std::string name;
    std::string text;  // cleaned (clean_ability_text)
    // M103 (D-105): a core ability's help (24.xx), shown when its name is hovered; nullopt for a datasheet's own.
    std::optional<HelpEntry> help;
    // M145 (D-147): whether the game applies it and why: "Applied: core ability (24.31)", "Not applied: army rules are
    // off", or "Not applied: " / "Applied: " and the rules inventory's reason.
    bool applied = false;
    std::string label;
};

struct DatasheetView {
    std::string name;        // M107 (D-109): an attached unit's "Legionaries + Chaos Lord"
    // M107 (D-109): an attached unit's parts (19.01): "Legionaries (bodyguard unit): 10 of 10 models", "Chaos Lord
    // (leader unit): 1 of 1 model"; empty for a unit that isn't attached.
    std::vector<std::string> parts;
    std::string side;        // "Side A"
    std::string models;      // "5/5 models"
    // D-190 part 26: the wounds left: "12/16 wounds" for a single model, "a model has 1 of 3 wounds left" for a unit with
    // damaged models; empty for a unit whose models are all whole.
    std::string wounds;
    bool battle_shocked = false;
    std::vector<DatasheetStatRow> stats;
    std::vector<DatasheetWeaponRow> ranged;
    std::vector<DatasheetWeaponRow> melee;
    std::vector<DatasheetAbility> abilities;  // M107 (D-109): an attached unit's leading parts' after "Chaos Lord: "
    std::string keywords;          // comma-separated; D-109: every part's (19.03), each once
    std::string faction_keywords;  // comma-separated
    std::vector<HelpEntry> keyword_help;          // D-037: one per keyword
    std::vector<HelpEntry> faction_keyword_help;
};

// M145 (D-147): `army_rules` is the game's (GameState::army_rules; nullptr: army rules are off), read for the labels.
[[nodiscard]] DatasheetView datasheet_view(const core::Unit& unit, const core::ArmyRulesState* army_rules = nullptr);

// "M 6\"  T 5  Sv 3+  W 2  Ld 6+  OC 2" (InSv only when the model has one), for the hover tooltip.
[[nodiscard]] std::string stat_line(const core::Characteristics& c);

// "[ASSAULT]", "[RAPID FIRE 1]", "[BLAST 1]", ...; unrecognised abilities show their text in brackets.
[[nodiscard]] std::string weapon_ability_label(const core::WeaponAbility& ability);

// BSData text as the default font can show it: U+00A0 -> space, U+25AA / U+25A0 bullets -> "-",
// and the "**" / "^^" markup removed.
[[nodiscard]] std::string clean_ability_text(std::string_view text);

}  // namespace wh40k::client
