// JSON for the attack data stored in GameState, the flow state and pending decisions.

#include <stdexcept>
#include <string>
#include <type_traits>
#include <variant>

#include "core/serialization/engine_json.hpp"  // WoundRolls (24.38's pending re-rolls, M61)
#include "core/serialization/json.hpp"
#include "core/serialization/json_util.hpp"

namespace wh40k::core {

using json_detail::bad_enum;
using json_detail::get_opt;
using json_detail::put_opt;

namespace {

Json abilities_to_json(const std::vector<WeaponAbility>& abilities) {
    Json out = Json::array();
    for (const auto& a : abilities) {
        Json e;
        ability::to_json(e, a);
        out.push_back(std::move(e));
    }
    return out;
}

std::vector<WeaponAbility> abilities_from_json(const Json& j) {
    std::vector<WeaponAbility> out;
    for (const Json& e : j) {
        WeaponAbility a;
        ability::from_json(e, a);
        out.push_back(std::move(a));
    }
    return out;
}

}  // namespace

// ---- unit phase flags ----
void to_json(Json& j, const UnitPhaseFlags& v) {
    j = Json{{"selected_to_move", v.selected_to_move},
             {"desperate_escape_hazards_made", v.desperate_escape_hazards_made},
             {"selected_to_shoot", v.selected_to_shoot},
             {"declared_charge", v.declared_charge},
             {"piled_in", v.piled_in},
             {"engaged_at_fight_step_start", v.engaged_at_fight_step_start},
             {"selected_to_fight", v.selected_to_fight},
             {"eligible_to_fight_this_phase", v.eligible_to_fight_this_phase},
             {"selected_for_overrun", v.selected_for_overrun},
             {"forced_to_fight", v.forced_to_fight},
             {"consolidated", v.consolidated}};
    put_opt(j, "advance_roll", v.advance_roll);
    put_opt(j, "charge_roll", v.charge_roll);
    if (v.fights_first) j["fights_first"] = true;  // D-097 (15.12 Counteroffensive): omitted when false
    if (v.cannot_start_action) j["cannot_start_action"] = true;  // D-110 (10.04-10.07): omitted when false
    if (v.made_normal_move) j["made_normal_move"] = true;            // D-113 (18.04): omitted when false
    if (v.disembark_hazards_made) j["disembark_hazards_made"] = true;  // D-113 (18.04): omitted when false
    if (v.epic_challenge) j["epic_challenge"] = *v.epic_challenge;  // D-114 (15.03): omitted when absent
    if (v.smokescreen) j["smokescreen"] = true;                     // D-114 (15.10): omitted when false
    if (v.moved) j["moved"] = true;                                 // D-115 (21.02): omitted when false
    if (v.targeted) j["targeted"] = true;                           // D-164: omitted when false
    if (v.no_other_battle_shock_tests) j["no_other_battle_shock_tests"] = true;  // D-165: omitted when false
    if (!v.rules_used.empty()) j["rules_used"] = v.rules_used;        // D-168: omitted when empty
    if (!v.rules_passed.empty()) j["rules_passed"] = v.rules_passed;  // D-168: omitted when empty
    if (!v.stratagems.empty()) j["stratagems"] = v.stratagems;        // D-233: omitted when empty
    if (v.destroyed_unit) j["destroyed_unit"] = true;                 // D-170: omitted when false
    if (!v.cannot_target.empty()) j["cannot_target"] = v.cannot_target;  // D-175: omitted when empty
    if (v.destroyed_model) j["destroyed_model"] = true;                  // D-187: omitted when false
    if (v.set_up) j["set_up"] = true;                                    // D-237: omitted when false
    if (v.placed_marker) j["placed_marker"] = true;                      // D-240: omitted when false
}
void from_json(const Json& j, UnitPhaseFlags& v) {
    j.at("selected_to_move").get_to(v.selected_to_move);
    get_opt(j, "advance_roll", v.advance_roll);
    j.at("desperate_escape_hazards_made").get_to(v.desperate_escape_hazards_made);
    j.at("selected_to_shoot").get_to(v.selected_to_shoot);
    j.at("declared_charge").get_to(v.declared_charge);
    j.at("piled_in").get_to(v.piled_in);
    j.at("engaged_at_fight_step_start").get_to(v.engaged_at_fight_step_start);
    j.at("selected_to_fight").get_to(v.selected_to_fight);
    j.at("eligible_to_fight_this_phase").get_to(v.eligible_to_fight_this_phase);
    j.at("selected_for_overrun").get_to(v.selected_for_overrun);
    j.at("forced_to_fight").get_to(v.forced_to_fight);
    j.at("consolidated").get_to(v.consolidated);
    get_opt(j, "charge_roll", v.charge_roll);
    v.fights_first = j.contains("fights_first") && j.at("fights_first").get<bool>();  // D-097
    v.cannot_start_action = j.contains("cannot_start_action") && j.at("cannot_start_action").get<bool>();  // D-110
    v.made_normal_move = j.contains("made_normal_move") && j.at("made_normal_move").get<bool>();  // D-113
    v.disembark_hazards_made = j.contains("disembark_hazards_made") && j.at("disembark_hazards_made").get<bool>();
    if (const auto it = j.find("epic_challenge"); it != j.end() && !it->is_null()) {
        v.epic_challenge = it->get<ModelId>();  // D-114
    }
    v.smokescreen = j.contains("smokescreen") && j.at("smokescreen").get<bool>();  // D-114
    v.moved = j.contains("moved") && j.at("moved").get<bool>();                    // D-115
    v.targeted = j.contains("targeted") && j.at("targeted").get<bool>();           // D-164
    v.no_other_battle_shock_tests = j.value("no_other_battle_shock_tests", false);  // D-165
    if (const auto it = j.find("rules_used"); it != j.end()) it->get_to(v.rules_used);        // D-168
    if (const auto it = j.find("rules_passed"); it != j.end()) it->get_to(v.rules_passed);  // D-168
    if (const auto it = j.find("stratagems"); it != j.end()) it->get_to(v.stratagems);      // D-233
    v.destroyed_unit = j.value("destroyed_unit", false);  // D-170
    v.cannot_target = j.value("cannot_target", std::vector<UnitId>{});  // D-175
    v.destroyed_model = j.value("destroyed_model", false);  // D-187
    v.set_up = j.value("set_up", false);                    // D-237
    v.placed_marker = j.value("placed_marker", false);      // D-240
}

// ---- moves ----
void to_json(Json& j, DisembarkMode v) { j = std::string(disembark_mode_name(v)); }  // D-113
void from_json(const Json& j, DisembarkMode& v) {
    const auto m = j.is_string() ? disembark_mode_from_name(j.get<std::string>()) : std::nullopt;
    if (!m) bad_enum("DisembarkMode", j);
    v = *m;
}
void to_json(Json& j, MoveType v) { j = std::string(move_type_name(v)); }
void from_json(const Json& j, MoveType& v) {
    const auto t = move_type_from_name(j.get<std::string>());
    if (!t) bad_enum("MoveType", j);
    v = *t;
}
void to_json(Json& j, FallBackMode v) { j = std::string(fall_back_mode_name(v)); }
void from_json(const Json& j, FallBackMode& v) {
    const auto m = fall_back_mode_from_name(j.get<std::string>());
    if (!m) bad_enum("FallBackMode", j);
    v = *m;
}
void to_json(Json& j, const ModelStart& v) {
    j = Json{{"model", v.model}, {"position", v.position}};
    if (v.facing_deg != 0.0f) j["facing_deg"] = v.facing_deg;  // D-074: omitted when 0
}
void from_json(const Json& j, ModelStart& v) {
    j.at("model").get_to(v.model);
    j.at("position").get_to(v.position);
    v.facing_deg = j.contains("facing_deg")
                       ? json_detail::stored_facing(j.at("facing_deg"), "a move start's facing_deg")
                       : 0.0f;
}
void to_json(Json& j, const ModelPath& v) {
    j = Json{{"model", v.model}, {"points", v.points}};
    if (!v.facings.empty()) j["facings"] = v.facings;  // D-074: omitted when the path turns the model nowhere
}
void from_json(const Json& j, ModelPath& v) {
    j.at("model").get_to(v.model);
    j.at("points").get_to(v.points);
    v.facings.clear();
    if (j.contains("facings")) {
        const Json& fs = j.at("facings");
        if (!fs.is_array() || fs.size() != v.points.size()) {
            throw DataError("state JSON: D-074: a model path's facings must give one facing per point: " + fs.dump());
        }
        for (const Json& f : fs) v.facings.push_back(json_detail::stored_facing(f, "a model path's facing"));
    }
}
void to_json(Json& j, const MoveInProgress& v) {
    j = Json{{"unit", v.unit},
             {"type", v.type},
             {"starts", v.starts},
             {"paths", v.paths},
             {"pending_mortal_wounds", v.pending_mortal_wounds},
             {"targets", v.targets}};
    put_opt(j, "mode", v.mode);
    put_opt(j, "consolidation_mode", v.consolidation_mode);
    if (v.objective) j["objective"] = *v.objective;
    if (v.take_to_the_skies) j["take_to_the_skies"] = *v.take_to_the_skies;  // D-115 (21.03): omitted when absent
    if (v.mobile) j["mobile"] = *v.mobile;  // D-117 (24.35): omitted when absent
    if (v.rule_move_in) j["rule_move_in"] = *v.rule_move_in;                     // D-152: omitted when absent
    if (v.fight_move_in) j["fight_move_in"] = *v.fight_move_in;                   // D-198: omitted when absent
    if (v.instead_of_consolidation) j["instead_of_consolidation"] = true;  // D-152: omitted when false
    if (v.rule_fall_back) j["rule_fall_back"] = true;                      // D-166: omitted when false
    if (v.rule_normal) j["rule_normal"] = true;                            // D-191: omitted when false
    if (!v.left.empty()) j["left"] = v.left;                               // D-192: omitted when empty
    if (v.toward) j["toward"] = *v.toward;                                 // D-166: omitted when absent
    if (v.toward_objective) j["toward_objective"] = *v.toward_objective;   // D-175: omitted when absent
    if (v.spared) j["spared"] = true;                                       // D-175: omitted when false
    if (!v.crossing.empty()) j["crossing"] = v.crossing;                    // D-175: omitted when empty
    if (v.end_in_objective_range) j["end_in_objective_range"] = true;      // D-189: omitted when false
    if (v.objective_regardless) j["objective_regardless"] = true;          // D-189: omitted when false
}
void from_json(const Json& j, MoveInProgress& v) {
    j.at("unit").get_to(v.unit);
    j.at("type").get_to(v.type);
    get_opt(j, "mode", v.mode);
    j.at("starts").get_to(v.starts);
    j.at("paths").get_to(v.paths);
    j.at("pending_mortal_wounds").get_to(v.pending_mortal_wounds);
    j.at("targets").get_to(v.targets);
    get_opt(j, "consolidation_mode", v.consolidation_mode);
    v.objective.reset();
    if (j.contains("objective")) v.objective = j.at("objective").get<std::size_t>();
    v.take_to_the_skies.reset();
    if (const auto it = j.find("take_to_the_skies"); it != j.end() && !it->is_null()) {
        v.take_to_the_skies = it->get<bool>();  // D-115
    }
    v.mobile.reset();
    if (const auto it = j.find("mobile"); it != j.end() && !it->is_null()) v.mobile = it->get<bool>();  // D-117
    v.rule_move_in.reset();
    if (const auto it = j.find("rule_move_in"); it != j.end() && !it->is_null()) v.rule_move_in = it->get<int>();  // D-152
    v.fight_move_in.reset();
    if (const auto it = j.find("fight_move_in"); it != j.end() && !it->is_null()) v.fight_move_in = it->get<int>();  // D-198
    v.instead_of_consolidation = j.value("instead_of_consolidation", false);  // D-152
    v.rule_fall_back = j.value("rule_fall_back", false);                      // D-166
    v.rule_normal = j.value("rule_normal", false);                            // D-191
    v.left.clear();                                                           // D-192
    if (const auto it = j.find("left"); it != j.end()) it->get_to(v.left);
    v.toward.reset();
    if (const auto it = j.find("toward"); it != j.end() && !it->is_null()) v.toward = it->get<UnitId>();  // D-166
    v.toward_objective.reset();
    if (const auto it = j.find("toward_objective"); it != j.end()) v.toward_objective = it->get<std::size_t>();  // D-175
    v.spared = j.value("spared", false);  // D-175
    v.crossing.clear();
    if (const auto it = j.find("crossing"); it != j.end()) it->get_to(v.crossing);  // D-175
    v.end_in_objective_range = j.value("end_in_objective_range", false);  // D-189
    v.objective_regardless = j.value("objective_regardless", false);      // D-189
}
void to_json(Json& j, ConsolidationMode v) { j = std::string(consolidation_mode_name(v)); }
void from_json(const Json& j, ConsolidationMode& v) {
    const auto m = consolidation_mode_from_name(j.get<std::string>());
    if (!m) bad_enum("ConsolidationMode", j);
    v = *m;
}
void to_json(Json& j, FightType v) { j = std::string(fight_type_name(v)); }
void from_json(const Json& j, FightType& v) {
    const auto t = fight_type_from_name(j.get<std::string>());
    if (!t) bad_enum("FightType", j);
    v = *t;
}
void to_json(Json& j, const MeleeTarget& v) { j = Json{{"unit", v.unit}, {"attacks", v.attacks}}; }
void from_json(const Json& j, MeleeTarget& v) {
    j.at("unit").get_to(v.unit);
    j.at("attacks").get_to(v.attacks);
}
void to_json(Json& j, const MeleeDeclaration& v) {
    j = Json{{"model", v.model}, {"weapon_index", v.weapon_index}, {"profile_index", v.profile_index},
             {"targets", v.targets}};
}
void from_json(const Json& j, MeleeDeclaration& v) {
    j.at("model").get_to(v.model);
    j.at("weapon_index").get_to(v.weapon_index);
    j.at("profile_index").get_to(v.profile_index);
    j.at("targets").get_to(v.targets);
}
// M102 (D-104): a random-A melee weapon selected before Select Targets, and its roll once made (omitted until then).
void to_json(Json& j, const MeleeWeaponChoice& v) {
    j = Json{{"model", v.model}, {"weapon_index", v.weapon_index}, {"profile_index", v.profile_index}};
}
void from_json(const Json& j, MeleeWeaponChoice& v) {
    j.at("model").get_to(v.model);
    j.at("weapon_index").get_to(v.weapon_index);
    j.at("profile_index").get_to(v.profile_index);
}
void to_json(Json& j, const MeleeRandomAttacks& v) {
    j = Json{{"weapon", v.weapon}, {"A", v.attacks}};
    if (v.roll) j["roll"] = *v.roll;
}
void from_json(const Json& j, MeleeRandomAttacks& v) {
    j.at("weapon").get_to(v.weapon);
    j.at("A").get_to(v.attacks);
    v.roll.reset();
    if (const auto it = j.find("roll"); it != j.end() && !it->is_null()) v.roll = it->get<CharacteristicRoll>();
}
void to_json(Json& j, FightSubStep v) { j = (v == FightSubStep::FightsFirst) ? "FightsFirst" : "Remaining"; }
void from_json(const Json& j, FightSubStep& v) {
    const auto s = j.get<std::string>();
    if (s == "FightsFirst") v = FightSubStep::FightsFirst;
    else if (s == "Remaining") v = FightSubStep::Remaining;
    else bad_enum("FightSubStep", j);
}
void to_json(Json& j, const FightSequence& v) {
    j = Json{{"sub_step", v.sub_step}, {"selecting", v.selecting}};
    put_opt(j, "last_pass", v.last_pass);
    if (v.next_to_fight) j["next_to_fight"] = *v.next_to_fight;  // D-097 (15.12): omitted when absent
}
void from_json(const Json& j, FightSequence& v) {
    j.at("sub_step").get_to(v.sub_step);
    j.at("selecting").get_to(v.selecting);
    get_opt(j, "last_pass", v.last_pass);
    v.next_to_fight.reset();
    if (const auto it = j.find("next_to_fight"); it != j.end() && !it->is_null()) v.next_to_fight = it->get<UnitId>();
}
void to_json(Json& j, const FightInProgress& v) {
    j = Json{{"unit", v.unit},
             {"type", v.type},
             {"overrun_pile_in_pending", v.overrun_pile_in_pending},
             {"attacks_started", v.attacks_started},
             {"forced", v.forced}};
    if (!v.random_attacks.empty()) j["random_attacks"] = v.random_attacks;  // D-104: omitted when empty
}
void from_json(const Json& j, FightInProgress& v) {
    j.at("unit").get_to(v.unit);
    j.at("type").get_to(v.type);
    j.at("overrun_pile_in_pending").get_to(v.overrun_pile_in_pending);
    j.at("attacks_started").get_to(v.attacks_started);
    j.at("forced").get_to(v.forced);
    v.random_attacks.clear();
    if (j.contains("random_attacks")) j.at("random_attacks").get_to(v.random_attacks);  // D-104
}
void to_json(Json& j, const ChargeInProgress& v) {
    j = Json{{"unit", v.unit}};
    if (v.heroic) j["heroic"] = *v.heroic;  // D-097 (15.11 Heroic Intervention's mode): omitted when absent
    if (v.take_to_the_skies) j["take_to_the_skies"] = *v.take_to_the_skies;  // D-115 (21.03): omitted when absent
    if (v.harpooned) j["harpooned"] = *v.harpooned;  // D-172: omitted when absent
    if (v.target_rule) j["target_rule"] = *v.target_rule;  // D-174: omitted when absent
    if (v.only_target) j["only_target"] = *v.only_target;  // D-175: omitted when absent
    if (v.no_bonus) j["no_bonus"] = true;                  // D-175: omitted when false
}
void from_json(const Json& j, ChargeInProgress& v) {
    j.at("unit").get_to(v.unit);
    v.heroic.reset();
    if (const auto it = j.find("heroic"); it != j.end() && !it->is_null()) v.heroic = it->get<StratagemMode>();
    v.take_to_the_skies.reset();
    if (const auto it = j.find("take_to_the_skies"); it != j.end() && !it->is_null()) {
        v.take_to_the_skies = it->get<bool>();  // D-115
    }
    v.harpooned.reset();
    if (const auto it = j.find("harpooned"); it != j.end() && !it->is_null()) v.harpooned = it->get<UnitId>();  // D-172
    v.target_rule.reset();
    if (const auto it = j.find("target_rule"); it != j.end()) v.target_rule = it->get<RuleBlockRef>();  // D-174
    v.only_target.reset();
    if (const auto it = j.find("only_target"); it != j.end()) v.only_target = it->get<UnitId>();  // D-175
    v.no_bonus = j.value("no_bonus", false);                                                       // D-175
}

// ---- shooting ----
void to_json(Json& j, ShootingType v) { j = std::string(shooting_type_name(v)); }
void from_json(const Json& j, ShootingType& v) {
    const auto t = shooting_type_from_name(j.get<std::string>());
    if (!t) bad_enum("ShootingType", j);
    v = *t;
}
void to_json(Json& j, const ShotDeclaration& v) {
    j = Json{{"model", v.model}, {"weapon_index", v.weapon_index}, {"profile_index", v.profile_index},
             {"target", v.target}};
}
void from_json(const Json& j, ShotDeclaration& v) {
    j.at("model").get_to(v.model);
    j.at("weapon_index").get_to(v.weapon_index);
    j.at("profile_index").get_to(v.profile_index);
    j.at("target").get_to(v.target);
}

// ---- attack data ----
void to_json(Json& j, AttackType v) { j = (v == AttackType::Shooting) ? "Shooting" : "Fighting"; }
void from_json(const Json& j, AttackType& v) {
    const auto s = j.get<std::string>();
    if (s == "Shooting") v = AttackType::Shooting;
    else if (s == "Fighting") v = AttackType::Fighting;
    else bad_enum("AttackType", j);
}
// D-073: by rule number.
void to_json(Json& j, HitModifierRule v) {
    switch (v) {
        case HitModifierRule::CloseQuartersMonster: j = "10.06"; return;
        case HitModifierRule::EngagedMonsterTarget: j = "17.03"; return;
        case HitModifierRule::Damaged: j = "24.39"; return;  // M117 (D-119)
        case HitModifierRule::Fortification: j = "D-175"; return;  // M168b
    }
    j = "17.03";
}
void from_json(const Json& j, HitModifierRule& v) {
    const auto s = j.get<std::string>();
    if (s == "10.06") v = HitModifierRule::CloseQuartersMonster;
    else if (s == "17.03") v = HitModifierRule::EngagedMonsterTarget;
    else if (s == "24.39") v = HitModifierRule::Damaged;  // M117 (D-119)
    else if (s == "D-175") v = HitModifierRule::Fortification;  // M168b
    else bad_enum("HitModifierRule", j);
}

void to_json(Json& j, const AttackContext& v) {
    j = Json{{"type", v.type}, {"heavy_conditions_met", v.heavy_conditions_met}};
    if (v.snap_shooting) j["snap_shooting"] = true;  // D-097 (15.09): omitted when false
    if (v.charged) j["charged"] = true;              // D-101 (24.21): omitted when false
    if (v.hits_on_sixes) j["hits_on_sixes"] = true;  // D-237: omitted when false
}
void from_json(const Json& j, AttackContext& v) {
    j.at("type").get_to(v.type);
    j.at("heavy_conditions_met").get_to(v.heavy_conditions_met);
    v.snap_shooting = j.contains("snap_shooting") && j.at("snap_shooting").get<bool>();  // D-097
    v.charged = j.contains("charged") && j.at("charged").get<bool>();                    // D-101
    v.hits_on_sixes = j.value("hits_on_sixes", false);                                   // D-237
}

void to_json(Json& j, const WeaponSelection& v) {
    j = Json{{"attacker", v.attacker},
             {"weapon_index", v.weapon_index},
             {"profile_index", v.profile_index},
             {"target", v.target},
             {"target_within_half_range", v.target_within_half_range},
             {"target_models_at_selection", v.target_models_at_selection},
             {"hit_modifier", v.hit_modifier}};
    put_opt(j, "declared_attacks", v.declared_attacks);
    if (!v.hit_modifier_rules.empty()) j["hit_modifier_rules"] = v.hit_modifier_rules;  // D-073
    if (v.benefit_of_cover) j["benefit_of_cover"] = true;  // D-089 (M88): omitted when false
    if (v.hit_fails_to != 1) j["hit_fails_to"] = v.hit_fails_to;  // D-103 (10.07): omitted when 1
    if (v.rolled_attacks) j["rolled_attacks"] = *v.rolled_attacks;  // D-104: omitted when absent
    if (v.precision) j["precision"] = true;                         // D-114 (15.03): omitted when false
    if (v.plunging_fire) j["plunging_fire"] = true;                 // D-148 (22.05): omitted when false
    if (v.no_target) j["no_target"] = true;                         // D-240: omitted when false
}
void from_json(const Json& j, WeaponSelection& v) {
    j.at("attacker").get_to(v.attacker);
    j.at("weapon_index").get_to(v.weapon_index);
    j.at("profile_index").get_to(v.profile_index);
    j.at("target").get_to(v.target);
    get_opt(j, "declared_attacks", v.declared_attacks);
    j.at("target_within_half_range").get_to(v.target_within_half_range);
    j.at("target_models_at_selection").get_to(v.target_models_at_selection);
    j.at("hit_modifier").get_to(v.hit_modifier);
    v.hit_modifier_rules.clear();
    if (j.contains("hit_modifier_rules")) j.at("hit_modifier_rules").get_to(v.hit_modifier_rules);  // D-073
    v.benefit_of_cover = j.contains("benefit_of_cover") && j.at("benefit_of_cover").get<bool>();  // D-089
    v.hit_fails_to = j.contains("hit_fails_to") ? j.at("hit_fails_to").get<int>() : 1;            // D-103
    v.rolled_attacks.reset();
    if (const auto it = j.find("rolled_attacks"); it != j.end() && !it->is_null()) v.rolled_attacks = it->get<int>();
    v.precision = j.contains("precision") && j.at("precision").get<bool>();  // D-114
    v.plunging_fire = j.contains("plunging_fire") && j.at("plunging_fire").get<bool>();  // D-148
    v.no_target = j.contains("no_target") && j.at("no_target").get<bool>();              // D-240
}

void to_json(Json& j, const AttackProfile& v) {
    j = Json{{"torrent", v.torrent},
             {"S", v.strength},
             {"AP", v.armour_penetration},
             {"D", v.damage},
             {"hit_modifier", v.hit_modifier},
             {"wound_modifier", v.wound_modifier},
             {"attack_time_abilities", abilities_to_json(v.attack_time_abilities)}};
    put_opt(j, "skill", v.skill);
    if (v.snap_shooting) j["snap_shooting"] = true;  // D-097 (15.09): omitted when false
    if (v.critical_wound_on != 6) j["critical_wound_on"] = v.critical_wound_on;  // D-101 (24.03): omitted when 6
    if (v.critical_hit_on != 6) j["critical_hit_on"] = v.critical_hit_on;        // D-148: omitted when 6
    if (v.critical_hit_on_success != 6) j["critical_hit_on_success"] = v.critical_hit_on_success;        // D-169
    if (v.critical_wound_on_success != 6) j["critical_wound_on_success"] = v.critical_wound_on_success;  // D-169
    if (v.unmodified_hit_fails_to != 1) j["unmodified_hit_fails_to"] = v.unmodified_hit_fails_to;  // D-103 (10.07)
    if (!v.roll_rules.empty()) j["roll_rules"] = v.roll_rules;  // D-149: omitted when empty
    if (v.precision_on_critical_hit) j["precision_on_critical_hit"] = true;  // D-153: omitted when false
    if (v.devastating_count) j["devastating_count"] = *v.devastating_count;  // D-153: omitted when none
    if (v.critical_wound_ap) j["critical_wound_ap"] = *v.critical_wound_ap;  // D-167: omitted when none
    if (v.snap_hits_on) j["snap_hits_on"] = *v.snap_hits_on;                 // D-167: omitted when none
}
void from_json(const Json& j, AttackProfile& v) {
    get_opt(j, "skill", v.skill);
    j.at("torrent").get_to(v.torrent);
    j.at("S").get_to(v.strength);
    j.at("AP").get_to(v.armour_penetration);
    j.at("D").get_to(v.damage);
    j.at("hit_modifier").get_to(v.hit_modifier);
    j.at("wound_modifier").get_to(v.wound_modifier);
    v.attack_time_abilities = abilities_from_json(j.at("attack_time_abilities"));
    v.snap_shooting = j.contains("snap_shooting") && j.at("snap_shooting").get<bool>();  // D-097
    v.critical_wound_on = j.contains("critical_wound_on") ? j.at("critical_wound_on").get<int>() : 6;  // D-101
    v.critical_hit_on = j.contains("critical_hit_on") ? j.at("critical_hit_on").get<int>() : 6;        // D-148
    v.critical_hit_on_success =
        j.contains("critical_hit_on_success") ? j.at("critical_hit_on_success").get<int>() : 6;  // D-169
    v.critical_wound_on_success =
        j.contains("critical_wound_on_success") ? j.at("critical_wound_on_success").get<int>() : 6;  // D-169
    v.unmodified_hit_fails_to =
        j.contains("unmodified_hit_fails_to") ? j.at("unmodified_hit_fails_to").get<int>() : 1;  // D-103
    v.roll_rules.clear();
    if (const auto it = j.find("roll_rules"); it != j.end()) it->get_to(v.roll_rules);  // D-149
    v.precision_on_critical_hit = j.value("precision_on_critical_hit", false);  // D-153
    v.devastating_count.reset();
    if (const auto it = j.find("devastating_count"); it != j.end()) v.devastating_count = it->get<RuleBlockRef>();
    v.critical_wound_ap.reset();
    if (const auto it = j.find("critical_wound_ap"); it != j.end()) v.critical_wound_ap = it->get<int>();  // D-167
    v.snap_hits_on.reset();
    if (const auto it = j.find("snap_hits_on"); it != j.end()) v.snap_hits_on = it->get<int>();  // D-167
}

// ---- D-069 Random Characteristics ----

void to_json(Json& j, const CharacteristicRoll& v) { j = Json{{"dice", v.dice}, {"value", v.value}}; }
void from_json(const Json& j, CharacteristicRoll& v) {
    j.at("dice").get_to(v.dice);
    j.at("value").get_to(v.value);
}

void to_json(Json& j, const RandomAttackDice& v) {
    j = Json{{"selection", v.selection}, {"model", v.model}, {"A", v.attacks}, {"bonus", v.bonus}};
    if (v.rapid_fire) j["rapid_fire"] = *v.rapid_fire;  // D-104: omitted when absent
}
void from_json(const Json& j, RandomAttackDice& v) {
    j.at("selection").get_to(v.selection);
    j.at("model").get_to(v.model);
    j.at("A").get_to(v.attacks);
    j.at("bonus").get_to(v.bonus);
    v.rapid_fire.reset();
    if (const auto it = j.find("rapid_fire"); it != j.end() && !it->is_null()) v.rapid_fire = it->get<DiceExpr>();
}

void to_json(Json& j, const AttackDiceRoll& v) {
    j = Json{{"selection", v.selection}, {"model", v.model}, {"A", v.attacks},
             {"dice", v.roll.dice},      {"value", v.roll.value}, {"bonus", v.bonus}};
    if (v.rapid_fire) j["rapid_fire"] = *v.rapid_fire;  // D-104: omitted when absent
}
void from_json(const Json& j, AttackDiceRoll& v) {
    j.at("selection").get_to(v.selection);
    j.at("model").get_to(v.model);
    j.at("A").get_to(v.attacks);
    j.at("dice").get_to(v.roll.dice);
    j.at("value").get_to(v.roll.value);
    j.at("bonus").get_to(v.bonus);
    v.rapid_fire.reset();
    if (const auto it = j.find("rapid_fire"); it != j.end() && !it->is_null()) {
        v.rapid_fire = it->get<CharacteristicRoll>();  // D-104
    }
}

void to_json(Json& j, const AttackRetarget& v) { j = Json{{"selection", v.selection}, {"target", v.target}}; }
void from_json(const Json& j, AttackRetarget& v) {
    j.at("selection").get_to(v.selection);
    j.at("target").get_to(v.target);
}

void to_json(Json& j, const AttackBatch& v) {
    j = Json{{"target", v.target},
             {"profile", v.profile},
             {"selections", v.selections},
             {"attack_dice", v.attack_dice}};
    if (!v.random_attacks.empty()) j["random_attacks"] = v.random_attacks;  // D-069: omitted when empty
}
void from_json(const Json& j, AttackBatch& v) {
    j.at("target").get_to(v.target);
    j.at("profile").get_to(v.profile);
    j.at("selections").get_to(v.selections);
    j.at("attack_dice").get_to(v.attack_dice);
    v.random_attacks.clear();
    if (j.contains("random_attacks")) j.at("random_attacks").get_to(v.random_attacks);
}

void to_json(Json& j, const AllocationGroup& v) {
    j = Json{{"models", v.models}, {"character", v.character}, {"W", v.wounds}};
    put_opt(j, "Sv", v.save);
    put_opt(j, "InSv", v.invuln_save);
}
void from_json(const Json& j, AllocationGroup& v) {
    j.at("models").get_to(v.models);
    j.at("character").get_to(v.character);
    j.at("W").get_to(v.wounds);
    get_opt(j, "Sv", v.save);
    get_opt(j, "InSv", v.invuln_save);
}

// ---- flow ----
void to_json(Json& j, Stage v) { j = std::string(stage_name(v)); }
void from_json(const Json& j, Stage& v) {
    const auto s = stage_from_name(j.get<std::string>());
    if (!s) bad_enum("Stage", j);
    v = *s;
}

void to_json(Json& j, Phase v) { j = std::string(phase_name(v)); }
void from_json(const Json& j, Phase& v) {
    const auto p = phase_from_name(j.get<std::string>());
    if (!p) bad_enum("Phase", j);
    v = *p;
}

void to_json(Json& j, ActivationKind v) {
    switch (v) {
        case ActivationKind::Move: j = "Move"; return;
        case ActivationKind::Shoot: j = "Shoot"; return;
        case ActivationKind::Fight: j = "Fight"; return;
    }
    throw std::logic_error("to_json: invalid ActivationKind");
}
void from_json(const Json& j, ActivationKind& v) {
    const auto s = j.get<std::string>();
    if (s == "Move") v = ActivationKind::Move;
    else if (s == "Shoot") v = ActivationKind::Shoot;
    else if (s == "Fight") v = ActivationKind::Fight;
    else bad_enum("ActivationKind", j);
}

void to_json(Json& j, const Activation& v) { j = Json{{"unit", v.unit}, {"kind", v.kind}}; }
void from_json(const Json& j, Activation& v) {
    j.at("unit").get_to(v.unit);
    j.at("kind").get_to(v.kind);
}

void to_json(Json& j, const BatchInProgress& v) {
    j = Json{{"batch", v.batch}, {"wounds", v.wounds}, {"groups", v.groups}};
    put_opt(j, "order", v.order);
    put_opt(j, "save_rolls", v.save_rolls);
    if (v.priority) j["priority"] = *v.priority;  // D-095: omitted when absent
    if (!v.damage_rolls.empty()) j["damage_rolls"] = v.damage_rolls;  // D-096: omitted when empty
    if (v.devastating != 0) j["devastating"] = v.devastating;  // D-101 (24.10): omitted when 0
    if (v.mortal) j["mortal"] = true;                          // D-101: omitted when false
    if (v.precision_decided) j["precision_decided"] = true;    // D-103 (24.28): omitted when false
    if (v.precision) j["precision"] = *v.precision;            // D-103: omitted when absent
    if (!v.feel_no_pain.empty()) j["feel_no_pain"] = v.feel_no_pain;  // D-106 (24.12): omitted when empty
    if (v.allocations_answered != 0) j["allocations_answered"] = v.allocations_answered;  // D-150: omitted when 0
    if (v.zero_damage) j["zero_damage"] = *v.zero_damage;  // D-150: omitted when absent
    if (!v.allocated_grants.empty()) {  // D-174: omitted when empty
        Json& a = j["allocated_grants"] = Json::array();
        for (const AllocatedGrant& g : v.allocated_grants) a.push_back(Json{{"record", g.record}, {"step", g.step}});
    }
}
void from_json(const Json& j, BatchInProgress& v) {
    j.at("batch").get_to(v.batch);
    j.at("wounds").get_to(v.wounds);
    j.at("groups").get_to(v.groups);
    get_opt(j, "order", v.order);
    get_opt(j, "save_rolls", v.save_rolls);
    v.priority.reset();
    if (const auto it = j.find("priority"); it != j.end() && !it->is_null()) {
        v.priority = it->get<std::vector<ModelId>>();
    }
    v.damage_rolls.clear();
    if (const auto it = j.find("damage_rolls"); it != j.end()) it->get_to(v.damage_rolls);
    v.devastating = j.contains("devastating") ? j.at("devastating").get<int>() : 0;  // D-101
    v.mortal = j.contains("mortal") && j.at("mortal").get<bool>();                   // D-101
    v.precision_decided = j.contains("precision_decided") && j.at("precision_decided").get<bool>();  // D-103
    v.precision.reset();
    if (const auto it = j.find("precision"); it != j.end() && !it->is_null()) v.precision = it->get<ModelId>();
    v.feel_no_pain.clear();
    if (const auto it = j.find("feel_no_pain"); it != j.end()) it->get_to(v.feel_no_pain);  // D-106
    v.allocations_answered = j.value("allocations_answered", std::size_t{0});  // D-150
    v.zero_damage.reset();
    if (const auto it = j.find("zero_damage"); it != j.end() && !it->is_null()) v.zero_damage = it->get<std::size_t>();
    v.allocated_grants.clear();
    if (const auto it = j.find("allocated_grants"); it != j.end()) {  // D-174
        for (const Json& g : *it) {
            v.allocated_grants.push_back(AllocatedGrant{g.at("record").get<std::uint32_t>(), g.at("step").get<std::size_t>()});
        }
    }
}

void to_json(Json& j, const BatchRolls& v) {
    j = Json{{"batch", v.batch}};
    if (v.hits) j["hits"] = *v.hits;  // 05.01, once made
    if (v.lethal_chosen) j["lethal_chosen"] = true;  // D-104 (24.23): omitted when false
}
void from_json(const Json& j, BatchRolls& v) {
    j.at("batch").get_to(v.batch);
    v.hits.reset();
    if (const auto it = j.find("hits"); it != j.end() && !it->is_null()) v.hits = it->get<HitRolls>();
    v.lethal_chosen = j.contains("lethal_chosen") && j.at("lethal_chosen").get<bool>();  // D-104
}

void to_json(Json& j, const PendingWoundRerolls& v) {
    j = Json{{"batch", v.batch}, {"rolls", v.rolls}};
    if (!v.rerolled.empty()) j["rerolled"] = v.rerolled;  // D-149: omitted when empty
}
void from_json(const Json& j, PendingWoundRerolls& v) {
    j.at("batch").get_to(v.batch);
    j.at("rolls").get_to(v.rolls);
    v.rerolled.clear();
    if (const auto it = j.find("rerolled"); it != j.end()) it->get_to(v.rerolled);  // D-149
}

void to_json(Json& j, const AttackFlow& v) {
    j = Json{{"attacker", v.attacker},
             {"context", v.context},
             {"selections", v.selections},
             {"batches", v.batches},
             {"batch_done", v.batch_done}};
    put_opt(j, "current_target", v.current_target);
    put_opt(j, "current", v.current);
    if (v.hazard_rolls != 0) j["hazard_rolls"] = v.hazard_rolls;  // 24.15 (D-071); omitted when 0
    if (!v.hazard_modifiers.empty()) j["hazard_modifiers"] = v.hazard_modifiers;  // D-189; omitted when empty
    if (v.pending_mortal_wounds != 0) j["pending_mortal_wounds"] = v.pending_mortal_wounds;
    if (v.wound_rerolls) j["wound_rerolls"] = *v.wound_rerolls;  // 24.38 (D-072); omitted when absent
    if (v.shooting_type != ShootingType::Normal) j["shooting_type"] = v.shooting_type;  // D-093; omitted when Normal
    if (v.rolling) j["rolling"] = *v.rolling;  // D-095; omitted when absent
    if (v.automatic_wounds != 0) j["automatic_wounds"] = v.automatic_wounds;  // D-102 (24.23); omitted when 0
    if (!v.surge_watch.empty()) j["surge_watch"] = v.surge_watch;  // D-115 (21.01); omitted when empty
    if (!v.hit_batches.empty()) j["hit_batches"] = v.hit_batches;  // D-150; omitted when empty
    if (v.precision_hits != 0) j["precision_hits"] = v.precision_hits;  // D-153; omitted when 0
    if (!v.pools.empty()) j["pools"] = v.pools;                          // D-153; omitted when empty
    if (!v.destroyed.empty()) j["destroyed"] = v.destroyed;              // D-165; omitted when empty
    if (!v.wounded.empty()) j["wounded"] = v.wounded;                    // D-174; omitted when empty
    if (!v.targeted.empty()) j["targeted"] = v.targeted;                 // D-175; omitted when empty
    if (!v.hit_abilities.empty()) {                                      // D-233; omitted when empty
        Json a = Json::array();
        for (const std::vector<WeaponAbility>& x : v.hit_abilities) a.push_back(abilities_to_json(x));
        j["hit_abilities"] = std::move(a);
    }
}
void from_json(const Json& j, AttackFlow& v) {
    j.at("attacker").get_to(v.attacker);
    j.at("context").get_to(v.context);
    j.at("selections").get_to(v.selections);
    j.at("batches").get_to(v.batches);
    v.batch_done = j.at("batch_done").get<std::vector<bool>>();
    get_opt(j, "current_target", v.current_target);
    get_opt(j, "current", v.current);
    v.hazard_rolls = j.value("hazard_rolls", 0);
    v.hazard_modifiers.clear();
    if (const auto it = j.find("hazard_modifiers"); it != j.end()) it->get_to(v.hazard_modifiers);  // D-189
    v.pending_mortal_wounds = j.value("pending_mortal_wounds", 0);
    v.wound_rerolls.reset();
    if (const auto it = j.find("wound_rerolls"); it != j.end() && !it->is_null()) {
        v.wound_rerolls = it->get<PendingWoundRerolls>();
    }
    v.shooting_type = ShootingType::Normal;
    if (const auto it = j.find("shooting_type"); it != j.end()) it->get_to(v.shooting_type);
    v.rolling.reset();
    if (const auto it = j.find("rolling"); it != j.end() && !it->is_null()) v.rolling = it->get<BatchRolls>();
    v.automatic_wounds = j.contains("automatic_wounds") ? j.at("automatic_wounds").get<int>() : 0;  // D-102
    v.surge_watch.clear();
    if (const auto it = j.find("surge_watch"); it != j.end()) it->get_to(v.surge_watch);  // D-115
    v.hit_batches.clear();
    if (const auto it = j.find("hit_batches"); it != j.end()) it->get_to(v.hit_batches);  // D-150
    v.precision_hits = j.value("precision_hits", 0);  // D-153
    v.pools.clear();
    if (const auto it = j.find("pools"); it != j.end()) it->get_to(v.pools);
    v.destroyed.clear();
    if (const auto it = j.find("destroyed"); it != j.end()) it->get_to(v.destroyed);  // D-165
    v.wounded.clear();
    if (const auto it = j.find("wounded"); it != j.end()) it->get_to(v.wounded);  // D-174
    v.targeted.clear();
    if (const auto it = j.find("targeted"); it != j.end()) it->get_to(v.targeted);  // D-175
    v.hit_abilities.clear();  // D-233
    if (const auto it = j.find("hit_abilities"); it != j.end()) {
        for (const Json& x : *it) v.hit_abilities.push_back(abilities_from_json(x));
    }
}

// M159 (D-165).
void to_json(Json& j, const AttackVictim& v) { j = Json{{"unit", v.unit}, {"model", v.model}}; }
void from_json(const Json& j, AttackVictim& v) {
    j.at("unit").get_to(v.unit);
    j.at("model").get_to(v.model);
}

// M151 (D-153): app 05.03.02's attack pool.
void to_json(Json& j, const AttackPool& v) {
    j = Json{{"batch", v.batch}, {"saves", v.saves}, {"devastating", v.devastating}};
}
void from_json(const Json& j, AttackPool& v) {
    j.at("batch").get_to(v.batch);
    j.at("saves").get_to(v.saves);
    j.at("devastating").get_to(v.devastating);
}

// M113 (D-115): 21.01's record of one enemy unit with a surge rule while a unit shoots, and a surge move offered.
void to_json(Json& j, const SurgeWatch& v) {
    j = Json{{"unit", v.unit}, {"models", v.models}, {"wounds", v.wounds}};
    if (v.hit) j["hit"] = true;  // omitted when false
}
void from_json(const Json& j, SurgeWatch& v) {
    j.at("unit").get_to(v.unit);
    j.at("models").get_to(v.models);
    j.at("wounds").get_to(v.wounds);
    v.hit = j.contains("hit") && j.at("hit").get<bool>();
}
void to_json(Json& j, const SurgeOffer& v) {
    j = Json{{"unit", v.unit}, {"rule", v.rule}};
    if (v.distance_in) j["distance_in"] = *v.distance_in;  // omitted until rolled
    if (v.target) j["target"] = *v.target;                 // omitted until selected
    if (v.record) j["record"] = *v.record;                 // D-166: a record's surge, omitted otherwise
    if (v.step) j["step"] = true;                          // D-174: a record's step, omitted otherwise
    if (v.offered) j["offered"] = true;                    // D-175: omitted when false
    if (v.objective) j["objective"] = *v.objective;        // D-175: omitted when absent
    if (v.instead) j["instead"] = true;                    // D-189: omitted when false
}
void from_json(const Json& j, SurgeOffer& v) {
    j.at("unit").get_to(v.unit);
    j.at("rule").get_to(v.rule);
    v.distance_in.reset();
    if (const auto it = j.find("distance_in"); it != j.end() && !it->is_null()) v.distance_in = it->get<int>();
    v.target.reset();
    if (const auto it = j.find("target"); it != j.end() && !it->is_null()) v.target = it->get<UnitId>();
    v.record.reset();
    if (const auto it = j.find("record"); it != j.end() && !it->is_null()) v.record = it->get<RuleBlockRef>();  // D-166
    v.step = j.value("step", false);  // D-174
    v.offered = j.value("offered", false);  // D-175
    v.objective.reset();
    if (const auto it = j.find("objective"); it != j.end()) v.objective = it->get<std::size_t>();
    v.instead = j.value("instead", false);  // D-189
}

// D-096 (M95): the open reaction window.
// D-097 (M96): a window that follows no roll (15.08, 15.11, 15.12) has no "roll", "batch" or "faces", and an EndOfPhase
// window no "unit"; a roll window (M95's) is written as before.
void to_json(Json& j, const StratagemWindow& v) {
    j = Json{{"timing", v.timing}, {"sides", v.sides}};
    if (v.roll) {
        j["roll"] = *v.roll;
        j["batch"] = v.batch;
        j["faces"] = v.faces;
    }
    if (v.unit) j["unit"] = *v.unit;
    if (!v.rerolled.empty()) j["rerolled"] = v.rerolled;  // omitted when no die has been re-rolled
    if (!v.reroll_due.empty()) j["reroll_due"] = v.reroll_due;  // D-149: omitted when empty
    if (!v.set_dice.empty()) j["set_dice"] = v.set_dice;        // D-149: omitted when empty
    if (!v.triggered.empty()) j["triggered"] = v.triggered;  // D-150: omitted when empty
    if (v.moved) j["moved"] = *v.moved;                       // D-152: omitted when absent
    if (v.how) j["how"] = std::string(to_string(*v.how));     // D-165: each omitted when absent
    if (v.battle_shock) j["battle_shock"] = *v.battle_shock;
    if (v.passed) j["passed"] = *v.passed;
    if (v.victim) j["victim"] = *v.victim;          // D-168: omitted when absent
    if (!v.hit.empty()) j["hit"] = v.hit;           // D-168: omitted when empty
    if (v.last_model) j["last_model"] = *v.last_model;  // D-174: omitted when absent
    if (!v.wounded.empty()) j["wounded"] = v.wounded;    // D-174: omitted when empty
    if (!v.lost_models.empty()) j["lost_models"] = v.lost_models;  // D-191: omitted when empty
    if (!v.targets.empty()) j["targets"] = v.targets;              // D-192: omitted when empty
    if (!v.left.empty()) j["left"] = v.left;
    if (v.reopened) j["reopened"] = true;  // D-199: omitted when false
}
void from_json(const Json& j, StratagemWindow& v) {
    j.at("timing").get_to(v.timing);
    v.roll.reset();
    if (const auto it = j.find("roll"); it != j.end() && !it->is_null()) v.roll = it->get<RollKind>();
    v.unit.reset();
    if (const auto it = j.find("unit"); it != j.end() && !it->is_null()) v.unit = it->get<UnitId>();
    v.batch = j.value("batch", std::size_t{0});
    j.at("sides").get_to(v.sides);
    v.faces.clear();
    if (const auto it = j.find("faces"); it != j.end()) it->get_to(v.faces);
    v.rerolled.clear();
    if (const auto it = j.find("rerolled"); it != j.end()) it->get_to(v.rerolled);
    v.reroll_due.clear();
    if (const auto it = j.find("reroll_due"); it != j.end()) it->get_to(v.reroll_due);  // D-149
    v.set_dice.clear();
    if (const auto it = j.find("set_dice"); it != j.end()) it->get_to(v.set_dice);  // D-149
    v.triggered.clear();
    if (const auto it = j.find("triggered"); it != j.end()) it->get_to(v.triggered);  // D-150
    v.moved.reset();
    if (const auto it = j.find("moved"); it != j.end() && !it->is_null()) v.moved = it->get<MoveType>();  // D-152
    v.how.reset();  // D-165
    if (const auto it = j.find("how"); it != j.end()) {
        v.how = record_set_up_from_string(it->get<std::string>());
        if (!v.how) throw std::runtime_error("D-165: unknown set-up " + it->dump());
    }
    v.battle_shock.reset();
    if (const auto it = j.find("battle_shock"); it != j.end()) v.battle_shock = it->get<bool>();
    v.passed.reset();
    if (const auto it = j.find("passed"); it != j.end()) v.passed = it->get<bool>();
    v.victim.reset();  // D-168
    if (const auto it = j.find("victim"); it != j.end() && !it->is_null()) v.victim = it->get<UnitId>();
    v.hit.clear();
    if (const auto it = j.find("hit"); it != j.end()) it->get_to(v.hit);
    v.last_model.reset();  // D-174
    if (const auto it = j.find("last_model"); it != j.end()) v.last_model = it->get<Model>();
    v.wounded.clear();  // D-174
    if (const auto it = j.find("wounded"); it != j.end()) it->get_to(v.wounded);
    v.lost_models.clear();  // D-191
    if (const auto it = j.find("lost_models"); it != j.end()) it->get_to(v.lost_models);
    v.targets.clear();  // D-192
    if (const auto it = j.find("targets"); it != j.end()) it->get_to(v.targets);
    v.left.clear();
    if (const auto it = j.find("left"); it != j.end()) it->get_to(v.left);
    v.reopened = j.value("reopened", false);  // D-199
}

// D-096 (M95): one side's record of the stratagems it has used (15.01).
void to_json(Json& j, const StratagemRecord& v) {
    j = Json{{"used_this_phase", v.used_this_phase},
             {"targeted_this_phase", v.targeted_this_phase},
             {"used_this_battle", v.used_this_battle}};
}
void from_json(const Json& j, StratagemRecord& v) {
    j.at("used_this_phase").get_to(v.used_this_phase);
    j.at("targeted_this_phase").get_to(v.targeted_this_phase);
    j.at("used_this_battle").get_to(v.used_this_battle);
}

// D-099 (M97): the effect of 15.05 Explosives or 15.06 Crushing Impact in progress. What isn't selected, rolled or owed
// yet is omitted.
void to_json(Json& j, const StratagemEffect& v) {
    j = Json{{"stratagem", v.stratagem}, {"unit", v.unit}};
    if (v.model) j["model"] = *v.model;
    if (v.enemy) j["enemy"] = *v.enemy;
    if (v.rolled) j["rolled"] = true;
    if (v.enemy_mortal_wounds != 0) j["enemy_mortal_wounds"] = v.enemy_mortal_wounds;
    if (v.unit_mortal_wounds != 0) j["unit_mortal_wounds"] = v.unit_mortal_wounds;
}
void from_json(const Json& j, StratagemEffect& v) {
    j.at("stratagem").get_to(v.stratagem);
    j.at("unit").get_to(v.unit);
    v.model.reset();
    if (const auto it = j.find("model"); it != j.end() && !it->is_null()) v.model = it->get<ModelId>();
    v.enemy.reset();
    if (const auto it = j.find("enemy"); it != j.end() && !it->is_null()) v.enemy = it->get<UnitId>();
    v.rolled = j.value("rolled", false);
    v.enemy_mortal_wounds = j.value("enemy_mortal_wounds", 0);
    v.unit_mortal_wounds = j.value("unit_mortal_wounds", 0);
    if (v.enemy_mortal_wounds < 0 || v.unit_mortal_wounds < 0) {
        throw DataError("state JSON: D-099: a stratagem's mortal wounds can't be negative: " + j.dump());
    }
}

// M104 (D-106): 24.12's pending roll for a set of mortal wounds, and the deadly demises to resolve (24.08).
void to_json(Json& j, const PendingFeelNoPain& v) {
    j = Json{{"unit", v.unit}, {"mortal_wounds", v.mortal_wounds}, {"priority", v.priority}};
    if (v.psychic) j["psychic"] = true;  // D-150 (22.03): omitted when false
    if (v.only) j["only"] = *v.only;     // M168 (D-174)
    if (v.offered) j["offered"] = true;  // M168b (D-175)
}
void from_json(const Json& j, PendingFeelNoPain& v) {
    j.at("unit").get_to(v.unit);
    j.at("mortal_wounds").get_to(v.mortal_wounds);
    j.at("priority").get_to(v.priority);
    v.psychic = j.value("psychic", false);  // D-150
    if (const auto it = j.find("only"); it != j.end()) v.only = it->get<ModelId>();  // M168 (D-174)
    v.offered = j.value("offered", false);                                            // M168b (D-175)
    if (v.mortal_wounds <= 0) throw DataError("state JSON: D-106: a Feel No Pain roll needs mortal wounds: " + j.dump());
}
// M168b (D-175).
void to_json(Json& j, const SetBackUpEntry& v) {
    j = Json{{"record", v.record}, {"unit", v.unit}, {"model", v.model}, {"on", v.on}};
    if (v.wounds != 0) j["wounds"] = v.wounds;  // M176 (D-192, F4)
    if (v.wounds_dice) j["wounds_dice"] = *v.wounds_dice;  // M204 (D-234)
}
void from_json(const Json& j, SetBackUpEntry& v) {
    j.at("record").get_to(v.record);
    j.at("unit").get_to(v.unit);
    j.at("model").get_to(v.model);
    j.at("on").get_to(v.on);
    v.wounds = j.value("wounds", 0);
    v.wounds_dice.reset();
    if (const auto it = j.find("wounds_dice"); it != j.end()) v.wounds_dice = it->get<DiceExpr>();  // M204 (D-234)
}
void to_json(Json& j, const RuleShooting& v) {
    j = Json{{"record", v.record}, {"unit", v.unit}, {"target", v.target}};
    if (v.snap) j["snap"] = true;                // D-189: each omitted when false
    if (v.normal) j["normal"] = true;
    if (v.normal_only) j["normal_only"] = true;
    if (v.any_target) j["any_target"] = true;               // D-233: omitted when false / empty
    if (!v.models.empty()) j["models"] = v.models;
    if (!v.weapons.empty()) j["weapons"] = v.weapons;
    if (v.hits_on_sixes) j["hits_on_sixes"] = true;  // D-237: omitted when false
}
void from_json(const Json& j, RuleShooting& v) {
    j.at("record").get_to(v.record);
    j.at("unit").get_to(v.unit);
    j.at("target").get_to(v.target);
    v.snap = j.value("snap", false);  // D-189
    v.normal = j.value("normal", false);
    v.normal_only = j.value("normal_only", false);
    v.any_target = j.value("any_target", false);  // D-233
    v.hits_on_sixes = j.value("hits_on_sixes", false);  // D-237
    if (const auto it = j.find("models"); it != j.end()) it->get_to(v.models);
    if (const auto it = j.find("weapons"); it != j.end()) it->get_to(v.weapons);
}
// M151 (D-153): app 05.04.05.
void to_json(Json& j, const FightOnDeathEntry& v) {
    j = Json{{"unit", v.unit}, {"model", v.model}, {"on", v.on}};
    if (v.roll) j["roll"] = *v.roll;
    if (v.with_unit) j["with_unit"] = true;  // D-191: omitted when false
    if (v.demise_need != 6) j["demise_need"] = v.demise_need;  // M204 (D-234, DD1)
    if (v.shoot) {  // M204 (D-234, SD1): omitted when false
        j["shoot"] = true;
        j["record"] = v.record;
        j["destroyer"] = v.destroyer;
        if (v.at_destroyer) j["at_destroyer"] = true;
        if (v.normal_only) j["normal_only"] = true;
        if (v.had_shot) j["had_shot"] = true;
    }
}
void from_json(const Json& j, FightOnDeathEntry& v) {
    j.at("unit").get_to(v.unit);
    j.at("model").get_to(v.model);
    j.at("on").get_to(v.on);
    v.roll.reset();
    if (const auto it = j.find("roll"); it != j.end() && !it->is_null()) v.roll = it->get<int>();
    v.with_unit = j.value("with_unit", false);  // D-191
    v.shoot = j.value("shoot", false);  // M204 (D-234, SD1)
    v.record = v.shoot ? j.at("record").get<std::uint32_t>() : 0;
    v.destroyer = v.shoot ? j.at("destroyer").get<UnitId>() : UnitId{};
    v.at_destroyer = j.value("at_destroyer", false);
    v.normal_only = j.value("normal_only", false);
    v.had_shot = j.value("had_shot", false);
    v.demise_need = j.value("demise_need", 6);
    if (v.demise_need < 1 || v.demise_need > 6) throw DataError("state JSON: D-234: a deadly demise's success is 1-6: " + j.dump());
}

void to_json(Json& j, const DeadlyDemiseInProgress& v) {
    j = Json{{"unit", v.unit}, {"model", v.model}};
    if (v.x) j["x"] = *v.x;
    if (v.roll) j["roll"] = *v.roll;
    if (!v.units.empty()) j["units"] = v.units;
    if (!v.mortal_wounds.empty()) j["mortal_wounds"] = v.mortal_wounds;
    if (v.next != 0) j["next"] = v.next;
    if (v.offered) j["offered"] = true;      // M168 (D-174)
    if (v.automatic) j["automatic"] = true;  // M168 (D-174)
    if (v.need != 6) j["need"] = v.need;     // M204 (D-234, DD1)
}
void from_json(const Json& j, DeadlyDemiseInProgress& v) {
    j.at("unit").get_to(v.unit);
    j.at("model").get_to(v.model);
    v.x.reset();
    if (const auto it = j.find("x"); it != j.end() && !it->is_null()) v.x = it->get<DiceExpr>();
    v.roll.reset();
    if (const auto it = j.find("roll"); it != j.end() && !it->is_null()) v.roll = it->get<int>();
    v.units.clear();
    if (const auto it = j.find("units"); it != j.end()) it->get_to(v.units);
    v.mortal_wounds.clear();
    if (const auto it = j.find("mortal_wounds"); it != j.end()) it->get_to(v.mortal_wounds);
    v.next = j.value("next", std::size_t{0});
    v.offered = j.value("offered", false);
    v.automatic = j.value("automatic", false);
    v.need = j.value("need", 6);  // M204 (D-234, DD1)
    if (v.need < 1 || v.need > 6) throw DataError("state JSON: D-234: a deadly demise's success is 1-6: " + j.dump());
    if (!v.mortal_wounds.empty() && v.mortal_wounds.size() != v.units.size()) {
        throw DataError("state JSON: D-106: one deadly demise mortal wound count per unit: " + j.dump());
    }
}

// M106 (D-108): the Resolve Pre-battle Abilities step: the units still to resolve and each side's count resolved.
void to_json(Json& j, const PreBattleStep& v) { j = Json{{"units", v.units}, {"resolved", v.resolved}}; }
void from_json(const Json& j, PreBattleStep& v) {
    j.at("units").get_to(v.units);
    j.at("resolved").get_to(v.resolved);
    if (v.resolved[0] < 0 || v.resolved[1] < 0) {
        throw DataError("state JSON: D-108: a side can't have resolved a negative number of units: " + j.dump());
    }
    for (std::size_t i = 1; i < v.units.size(); ++i) {
        if (!(v.units[i - 1] < v.units[i])) {
            throw DataError("state JSON: D-108: the units to resolve must be distinct and in id order: " + j.dump());
        }
    }
}

// M111 (D-113): a disembark move or an emergency disembark move in progress; Firing Deck's weapons on the transport.
void to_json(Json& j, const DisembarkInProgress& v) {
    j = Json{{"unit", v.unit}, {"transport", v.transport}, {"mode", v.mode}};
    if (v.transport_model) j["transport_model"] = *v.transport_model;
    if (v.hazards_made) j["hazards_made"] = true;
    if (v.pending_mortal_wounds != 0) j["pending_mortal_wounds"] = v.pending_mortal_wounds;
    if (v.arrival) j["arrival"] = true;  // D-175: omitted when false
    if (v.by_rule) j["by_rule"] = true;  // D-189: omitted when false
    if (v.selection_rules) j["selection_rules"] = true;  // D-189: omitted when false
}
void from_json(const Json& j, DisembarkInProgress& v) {
    j.at("unit").get_to(v.unit);
    j.at("transport").get_to(v.transport);
    j.at("mode").get_to(v.mode);
    v.transport_model.reset();
    if (const auto it = j.find("transport_model"); it != j.end() && !it->is_null()) v.transport_model = it->get<Model>();
    v.hazards_made = j.contains("hazards_made") && j.at("hazards_made").get<bool>();
    v.pending_mortal_wounds = j.contains("pending_mortal_wounds") ? j.at("pending_mortal_wounds").get<int>() : 0;
    if (v.pending_mortal_wounds < 0) throw DataError("state JSON: D-113: negative pending mortal wounds: " + j.dump());
    v.arrival = j.value("arrival", false);  // D-175
    v.by_rule = j.value("by_rule", false);  // D-189
    v.selection_rules = j.value("selection_rules", false);  // D-189
    if ((v.mode == DisembarkMode::Emergency) != v.transport_model.has_value()) {
        throw DataError("state JSON: D-113: an emergency disembark (and only one) records its destroyed transport model");
    }
}
void to_json(Json& j, const FiringDeckInProgress& v) {
    j = Json{{"transport", v.transport}, {"model", v.model}, {"own_weapons", v.own_weapons}};
}
void from_json(const Json& j, FiringDeckInProgress& v) {
    j.at("transport").get_to(v.transport);
    j.at("model").get_to(v.model);
    j.at("own_weapons").get_to(v.own_weapons);
}

void to_json(Json& j, const FlowState& v) {
    j = Json{{"stage", v.stage}, {"battle_round", v.battle_round}, {"turn_in_round", v.turn_in_round}};
    put_opt(j, "activation", v.activation);
    put_opt(j, "attack", v.attack);
    put_opt(j, "move", v.move);
    put_opt(j, "charge", v.charge);
    j["step_done"] = v.step_done;
    put_opt(j, "fight_sequence", v.fight_sequence);
    put_opt(j, "fight", v.fight);
    j["forced_fights"] = v.forced_fights;
    if (!v.battle_shock_tests.empty()) j["battle_shock_tests"] = v.battle_shock_tests;  // D-095; omitted when empty
    if (v.window) j["window"] = *v.window;  // D-096; omitted when absent
    if (v.snap_shooter) j["snap_shooter"] = *v.snap_shooter;  // D-097 (15.08); omitted when absent
    if (v.effect) j["effect"] = *v.effect;  // D-099 (15.05, 15.06); omitted when absent
    if (v.feel_no_pain) j["feel_no_pain"] = *v.feel_no_pain;  // D-106 (24.12); omitted when absent
    if (!v.deadly_demises.empty()) j["deadly_demises"] = v.deadly_demises;  // D-106 (24.08); omitted when empty
    if (!v.retaliations.empty()) {  // M168 (D-174)
        Json a = Json::array();
        for (const RetaliationCount& r : v.retaliations) {
            Json x{{"record", r.record}, {"side", r.side}, {"unit", r.unit}, {"attacker", r.attacker}, {"dice", r.dice}};
            if (!r.as.empty()) x["as"] = r.as;  // omitted when unnamed
            a.push_back(std::move(x));
        }
        j["retaliations"] = a;
    }
    if (!v.fights_on_death.empty()) j["fights_on_death"] = v.fights_on_death;  // D-153; omitted when empty
    if (!v.fighting_dead.empty()) j["fighting_dead"] = v.fighting_dead;        // D-153; omitted when empty
    if (v.pre_battle) j["pre_battle"] = *v.pre_battle;  // D-108 (24.31); omitted when absent
    if (v.ingress) j["ingress"] = *v.ingress;  // D-112 (15.07); omitted when absent
    if (v.ingress_marker) j["ingress_marker"] = *v.ingress_marker;  // D-187; omitted when absent
    // D-113 (M111): each omitted when absent or empty.
    if (v.embark) j["embark"] = *v.embark;
    if (v.embark_rule_in != 0) j["embark_rule_in"] = v.embark_rule_in;  // D-189: omitted when 0
    if (v.embark_rule) j["embark_rule"] = *v.embark_rule;  // D-234: each omitted when absent
    if (v.embark_clears_charge) j["embark_clears_charge"] = *v.embark_clears_charge;
    if (v.mobile_roll) j["mobile_roll"] = *v.mobile_roll;  // D-117 (24.35): omitted when absent
    if (v.mobile_rule) j["mobile_rule"] = *v.mobile_rule;  // D-166: omitted when absent
    if (v.disembark) j["disembark"] = *v.disembark;
    if (v.disembarked_move) j["disembarked_move"] = *v.disembarked_move;
    if (!v.emergency_disembarks.empty()) j["emergency_disembarks"] = v.emergency_disembarks;
    if (v.firing_deck) j["firing_deck"] = *v.firing_deck;
    if (!v.surges.empty()) j["surges"] = v.surges;  // D-115 (21.01, 21.02); omitted when empty
    if (v.roll_off) {  // M126 (D-128): omitted when absent; each roll null until made
        Json rolls = Json::array();
        for (const std::optional<int>& r : v.roll_off->rolls) rolls.push_back(r ? Json(*r) : Json(nullptr));
        j["roll_off"] = Json{{"rolls", std::move(rolls)}};
    }
    if (v.end_of_turn_rules_done) j["end_of_turn_rules_done"] = true;  // M127 (D-129): omitted when false
    // M148 (D-150): each omitted when empty or absent.
    if (!v.rule_queue.empty()) j["rule_queue"] = v.rule_queue;
    if (v.rule_running) j["rule_running"] = *v.rule_running;
    if (v.deferred_shooting) j["deferred_shooting"] = *v.deferred_shooting;
    if (v.ended_move) {  // M150 (D-152): omitted when absent
        Json e{{"unit", v.ended_move->unit}};
        if (v.ended_move->type) e["type"] = *v.ended_move->type;
        if (!v.ended_move->moved_over.empty()) e["moved_over"] = v.ended_move->moved_over;  // M168b (D-175)
        if (!v.ended_move->left.empty()) e["left"] = v.ended_move->left;                    // M176 (D-192)
        j["ended_move"] = std::move(e);
    }
    if (!v.set_back_ups.empty()) j["set_back_ups"] = v.set_back_ups;  // M168b (D-175)
    if (v.rule_shooter) j["rule_shooter"] = *v.rule_shooter;
    if (!v.rule_shooters_next.empty()) j["rule_shooters_next"] = v.rule_shooters_next;  // D-234: omitted when empty
    if (v.phase_end_rules_waiting) j["phase_end_rules_waiting"] = true;  // M168b (D-175)
    if (v.reopen_window) j["reopen_window"] = *v.reopen_window;          // M181b (D-199)
}
void from_json(const Json& j, FlowState& v) {
    j.at("stage").get_to(v.stage);
    j.at("battle_round").get_to(v.battle_round);
    j.at("turn_in_round").get_to(v.turn_in_round);
    get_opt(j, "activation", v.activation);
    get_opt(j, "attack", v.attack);
    get_opt(j, "move", v.move);
    get_opt(j, "charge", v.charge);
    j.at("step_done").get_to(v.step_done);
    get_opt(j, "fight_sequence", v.fight_sequence);
    get_opt(j, "fight", v.fight);
    j.at("forced_fights").get_to(v.forced_fights);
    v.battle_shock_tests.clear();
    if (const auto it = j.find("battle_shock_tests"); it != j.end()) it->get_to(v.battle_shock_tests);
    v.window.reset();
    if (const auto it = j.find("window"); it != j.end() && !it->is_null()) v.window = it->get<StratagemWindow>();
    v.snap_shooter.reset();
    if (const auto it = j.find("snap_shooter"); it != j.end() && !it->is_null()) v.snap_shooter = it->get<UnitId>();
    v.effect.reset();
    if (const auto it = j.find("effect"); it != j.end() && !it->is_null()) v.effect = it->get<StratagemEffect>();
    v.feel_no_pain.reset();
    if (const auto it = j.find("feel_no_pain"); it != j.end() && !it->is_null()) {
        v.feel_no_pain = it->get<PendingFeelNoPain>();
    }
    v.deadly_demises.clear();
    if (const auto it = j.find("deadly_demises"); it != j.end()) it->get_to(v.deadly_demises);
    v.retaliations.clear();
    if (const auto it = j.find("retaliations"); it != j.end()) {  // M168 (D-174)
        for (const Json& r : *it) {
            RetaliationCount x;
            r.at("record").get_to(x.record);
            r.at("side").get_to(x.side);
            r.at("unit").get_to(x.unit);
            r.at("attacker").get_to(x.attacker);
            r.at("dice").get_to(x.dice);
            x.as = r.value("as", std::string{});
            v.retaliations.push_back(x);
        }
    }
    v.fights_on_death.clear();
    if (const auto it = j.find("fights_on_death"); it != j.end()) it->get_to(v.fights_on_death);  // D-153
    v.fighting_dead.clear();
    if (const auto it = j.find("fighting_dead"); it != j.end()) it->get_to(v.fighting_dead);
    v.pre_battle.reset();
    if (const auto it = j.find("pre_battle"); it != j.end() && !it->is_null()) v.pre_battle = it->get<PreBattleStep>();
    // D-108: the step's state exactly while the stage is PreBattle (a conservative check: no older file has either).
    if (v.pre_battle.has_value() != (v.stage == Stage::PreBattle)) {
        throw DataError("state JSON: D-108: \"pre_battle\" is given exactly while the stage is PreBattle");
    }
    v.ingress.reset();
    if (const auto it = j.find("ingress"); it != j.end() && !it->is_null()) v.ingress = it->get<UnitId>();  // D-112
    v.ingress_marker.reset();
    if (const auto it = j.find("ingress_marker"); it != j.end()) v.ingress_marker = it->get<RuleBlockRef>();  // D-187
    // D-113 (M111)
    v.embark.reset();
    if (const auto it = j.find("embark"); it != j.end() && !it->is_null()) v.embark = it->get<UnitId>();
    v.embark_rule_in = j.value("embark_rule_in", 0);  // D-189
    v.embark_rule.reset();  // D-234
    if (const auto it = j.find("embark_rule"); it != j.end()) v.embark_rule = it->get<RuleBlockRef>();
    v.embark_clears_charge.reset();
    if (const auto it = j.find("embark_clears_charge"); it != j.end()) v.embark_clears_charge = it->get<UnitId>();
    v.mobile_roll.reset();
    if (const auto it = j.find("mobile_roll"); it != j.end() && !it->is_null()) v.mobile_roll = it->get<UnitId>();  // D-117
    v.mobile_rule.reset();
    if (const auto it = j.find("mobile_rule"); it != j.end() && !it->is_null()) v.mobile_rule = it->get<std::uint32_t>();  // D-166
    v.disembark.reset();
    if (const auto it = j.find("disembark"); it != j.end() && !it->is_null()) v.disembark = it->get<DisembarkInProgress>();
    v.disembarked_move.reset();
    if (const auto it = j.find("disembarked_move"); it != j.end() && !it->is_null()) {
        v.disembarked_move = it->get<UnitId>();
    }
    v.emergency_disembarks.clear();
    if (const auto it = j.find("emergency_disembarks"); it != j.end()) it->get_to(v.emergency_disembarks);
    for (const DisembarkInProgress& e : v.emergency_disembarks) {
        // M168b (D-175): an arrival's owed disembark is a Rapid Disembark.
        // M174b (D-189): or an Assault Disembark (Drop Pod Assault); a rule's disembark (by_rule) is Tactical or Combat.
        const bool ok = e.arrival   ? e.mode == DisembarkMode::Rapid || e.mode == DisembarkMode::Assault
                        : e.by_rule ? e.mode == DisembarkMode::Tactical || e.mode == DisembarkMode::Combat
                                    : e.mode == DisembarkMode::Emergency;
        if (!ok) {
            throw DataError("state JSON: D-113: an owed emergency disembark has mode Emergency (D-175: an arrival's, "
                            "Rapid; D-189: or Assault; a rule's, Tactical or Combat)");
        }
    }
    if (v.disembark && v.disembark->mode == DisembarkMode::Emergency) {
        throw DataError("state JSON: D-113: \"disembark\" is a disembark move (18.04); emergency disembarks are owed in "
                        "\"emergency_disembarks\"");
    }
    v.firing_deck.reset();
    if (const auto it = j.find("firing_deck"); it != j.end() && !it->is_null()) {
        v.firing_deck = it->get<FiringDeckInProgress>();
    }
    v.surges.clear();
    if (const auto it = j.find("surges"); it != j.end()) it->get_to(v.surges);  // D-115
    v.roll_off.reset();
    if (const auto it = j.find("roll_off"); it != j.end()) {  // M126 (D-128)
        const Json& rolls = it->at("rolls");
        if (!rolls.is_array() || rolls.size() != 2) throw DataError("state JSON: D-128: \"rolls\" is a pair");
        RollOff r;
        for (std::size_t i = 0; i < 2; ++i) {
            if (rolls[i].is_null()) continue;
            const int roll = rolls[i].get<int>();
            if (roll < 1 || roll > 6) throw DataError("state JSON: D-128: a roll-off's D6 is 1-6, not " + rolls[i].dump());
            r.rolls[i] = roll;
        }
        if (v.stage != Stage::DetermineRoles && v.stage != Stage::DetermineFirstTurn) {
            throw DataError("state JSON: D-128: \"roll_off\" only in stage DetermineRoles or DetermineFirstTurn");
        }
        v.roll_off = r;
    }
    // M148 (D-150)
    v.rule_queue.clear();
    if (const auto it = j.find("rule_queue"); it != j.end()) it->get_to(v.rule_queue);
    v.rule_running.reset();
    if (const auto it = j.find("rule_running"); it != j.end() && !it->is_null()) v.rule_running = it->get<RuleResolution>();
    v.deferred_shooting.reset();
    if (const auto it = j.find("deferred_shooting"); it != j.end() && !it->is_null()) {
        v.deferred_shooting = it->get<DeferredShooting>();
    }
    v.ended_move.reset();
    if (const auto it = j.find("ended_move"); it != j.end() && !it->is_null()) {  // M150 (D-152)
        EndedMove e{it->at("unit").get<UnitId>(), std::nullopt};
        if (const auto t = it->find("type"); t != it->end()) e.type = t->get<MoveType>();
        if (const auto o = it->find("moved_over"); o != it->end()) o->get_to(e.moved_over);  // M168b (D-175)
        if (const auto o = it->find("left"); o != it->end()) o->get_to(e.left);              // M176 (D-192)
        v.ended_move = e;
    }
    v.set_back_ups.clear();  // M168b (D-175)
    if (const auto it = j.find("set_back_ups"); it != j.end()) it->get_to(v.set_back_ups);
    v.rule_shooter.reset();
    if (const auto it = j.find("rule_shooter"); it != j.end()) v.rule_shooter = it->get<RuleShooting>();
    v.rule_shooters_next = j.value("rule_shooters_next", std::vector<RuleShooting>{});  // D-234
    v.phase_end_rules_waiting = false;
    if (const auto it = j.find("phase_end_rules_waiting"); it != j.end()) {  // M168b (D-175)
        if (!it->is_boolean()) throw DataError("state JSON: D-175: \"phase_end_rules_waiting\" is true or false");
        v.phase_end_rules_waiting = it->get<bool>();
    }
    v.reopen_window.reset();  // M181b (D-199)
    if (const auto it = j.find("reopen_window"); it != j.end()) v.reopen_window = it->get<StratagemWindow>();
    v.end_of_turn_rules_done = false;
    if (const auto it = j.find("end_of_turn_rules_done"); it != j.end()) {  // M127 (D-129)
        if (!it->is_boolean()) throw DataError("state JSON: D-129: \"end_of_turn_rules_done\" is true or false");
        if (it->get<bool>() && v.stage != Stage::EndOfTurn) {
            throw DataError("state JSON: D-129: \"end_of_turn_rules_done\" only in stage EndOfTurn");
        }
        v.end_of_turn_rules_done = it->get<bool>();
    }
}

// D-076 (M67): the exact totals (numerators over the common denominator) and their display forms.
void to_json(Json& j, const PointsTally& v) {
    j = Json{{"destroyed", v.destroyed},
             {"denominator", v.denominator},
             {"display", v.display},
             {"battle_round", v.battle_round}};
}
void from_json(const Json& j, PointsTally& v) {
    j.at("destroyed").get_to(v.destroyed);
    j.at("denominator").get_to(v.denominator);
    j.at("display").get_to(v.display);
    j.at("battle_round").get_to(v.battle_round);
    if (v.denominator < 1 || v.destroyed[0] < 0 || v.destroyed[1] < 0) {
        throw DataError("state JSON: D-076: a points tally needs a positive denominator and totals of 0 or more: " +
                        j.dump());
    }
}

// D-084 (M86): both sides' objective, kill and total VP.
void to_json(Json& j, const VpTally& v) {
    j = Json{{"objectives", v.objectives}, {"kills", v.kills}, {"total", v.total}};
    if (v.cards != std::array<int, 2>{}) j["cards"] = v.cards;  // M121 (D-123): omitted without card VP
}
void from_json(const Json& j, VpTally& v) {
    j.at("objectives").get_to(v.objectives);
    j.at("kills").get_to(v.kills);
    j.at("total").get_to(v.total);
    v.cards = {};
    if (j.contains("cards")) j.at("cards").get_to(v.cards);  // M121 (D-123)
    for (std::size_t i = 0; i < 2; ++i) {
        if (v.objectives[i] < 0 || v.kills[i] < 0 || v.cards[i] < 0 ||
            v.total[i] != v.objectives[i] + v.kills[i] + v.cards[i]) {
            throw DataError("state JSON: D-084: a VP tally needs objective, kill and card VP of 0 or more and their "
                            "sum as the total: " + j.dump());
        }
    }
}

void to_json(Json& j, const GameResult& v) {
    j = Json{{"reason", v.reason}};
    put_opt(j, "winner", v.winner);
    if (v.points) j["points"] = *v.points;  // D-076: omitted unless the game was decided on points
    if (v.vp) j["vp"] = *v.vp;              // D-084: omitted unless the game was decided on the mission
}
void from_json(const Json& j, GameResult& v) {
    get_opt(j, "winner", v.winner);
    j.at("reason").get_to(v.reason);
    v.points.reset();
    if (j.contains("points")) v.points = j.at("points").get<PointsTally>();
    v.vp.reset();
    if (j.contains("vp")) v.vp = j.at("vp").get<VpTally>();
}

// ---- decisions ----
void to_json(Json& j, const PendingDecision& v) {
    j = Json{{"side", v.side}, {"kind", std::string(decision_name(v.kind))}};
    std::visit(
        [&j](const auto& k) {
            using T = std::decay_t<decltype(k)>;
            if constexpr (std::is_same_v<T, decision::MoveModels> || std::is_same_v<T, decision::SelectChargeTargets> ||
                          std::is_same_v<T, decision::OverrunPileIn> ||
                          std::is_same_v<T, decision::DeclareMeleeAttacks> ||
                          std::is_same_v<T, decision::RestoreCoherency> ||
                          std::is_same_v<T, decision::SelectDeadlyDemise> ||
                          std::is_same_v<T, decision::IngressMove> || std::is_same_v<T, decision::Embark> ||
                          std::is_same_v<T, decision::DisembarkSetUp> ||
                          std::is_same_v<T, decision::DisembarkedMove> ||
                          std::is_same_v<T, decision::EmergencyDisembark> ||
                          std::is_same_v<T, decision::SurgeMove>) {
                j["unit"] = k.unit;
            } else if constexpr (std::is_same_v<T, decision::SelectAttackBatch> ||
                                 std::is_same_v<T, decision::RerollWoundRolls> ||
                                 std::is_same_v<T, decision::RetargetAttacks> ||
                                 std::is_same_v<T, decision::ChooseAutomaticWounds>) {
                j["attacker"] = k.attacker;
            } else if constexpr (std::is_same_v<T, decision::DeclareAllocationOrder> ||
                                 std::is_same_v<T, decision::OrderCasualties>) {
                j["target"] = k.target;
            } else if constexpr (std::is_same_v<T, decision::SelectPrecisionGroup>) {
                j["attacker"] = k.attacker;  // D-103 (24.28)
                j["target"] = k.target;
            } else if constexpr (std::is_same_v<T, decision::RollDice>) {
                j["roll"] = k.roll;  // D-095
                j["unit"] = k.unit;
            } else if constexpr (std::is_same_v<T, decision::UseStratagems>) {
                j["timing"] = k.timing;  // D-096
                if (k.unit) j["unit"] = *k.unit;  // D-097: an EndOfPhase window has none
            } else if constexpr (std::is_same_v<T, decision::SnapShoot>) {
                j["unit"] = k.unit;  // D-097 (15.08, 15.09)
            } else if constexpr (std::is_same_v<T, decision::SelectModelAndEnemy>) {
                j["stratagem"] = k.stratagem;  // D-099 (15.05, 15.06)
                j["unit"] = k.unit;
            } else if constexpr (std::is_same_v<T, decision::TakeToTheSkies>) {
                j["unit"] = k.unit;  // D-115 (21.03)
                j["move_type"] = k.move_type;
            } else if constexpr (std::is_same_v<T, decision::GainMobile>) {
                j["unit"] = k.unit;  // D-117 (24.35)
                j["move_type"] = k.move_type;
            } else if constexpr (std::is_same_v<T, decision::RemoveOperationMarker>) {
                j["unit"] = k.unit;  // D-122 (16.01)
                j["action"] = k.action;
            } else if constexpr (std::is_same_v<T, decision::SelectCardItems>) {
                j["card"] = k.card;  // D-124
                j["rule"] = k.rule;
                if (k.unit) j["unit"] = *k.unit;  // omitted when absent
                if (k.objective) j["objective"] = *k.objective;  // M128 (D-130): omitted when absent
            } else if constexpr (std::is_same_v<T, decision::ResolveSecondary>) {
                j["step"] = std::string(secondary_step_name(k.step));  // D-129
                if (!k.card.empty()) j["card"] = k.card;  // omitted when empty
            } else if constexpr (std::is_same_v<T, decision::ChooseRuleOption>) {
                j["record"] = k.record;  // D-150
                j["effect"] = k.effect;
                if (k.unit) j["unit"] = *k.unit;
                j["options"] = k.options;
            } else if constexpr (std::is_same_v<T, decision::SelectRuleTargets>) {
                j["record"] = k.record;  // D-150
                j["effect"] = k.effect;
                if (k.unit) j["unit"] = *k.unit;
                j["candidates"] = k.candidates;
                j["count"] = k.count;
                if (k.up_to) j["up_to"] = true;  // M163 (D-169): written only when set
                if (k.or_none) j["or_none"] = true;  // M202 (D-232): written only when set
            } else if constexpr (std::is_same_v<T, decision::HealWound>) {
                j["unit"] = k.unit;  // D-151
                j["models"] = k.models;
            } else if constexpr (std::is_same_v<T, decision::ReturnModel>) {
                j["unit"] = k.unit;  // D-151
                j["models"] = k.models;
                if (k.optional) j["optional"] = true;
                if (k.revive) j["revive"] = true;
            } else if constexpr (std::is_same_v<T, decision::Redeploy>) {
                j["record"] = k.record;  // D-152
                j["candidates"] = k.candidates;
                j["left"] = k.left;
                if (k.reserves) j["reserves"] = true;
            } else if constexpr (std::is_same_v<T, decision::SetUpByRule> || std::is_same_v<T, decision::PlaceMarker>) {
                j["record"] = k.record;  // D-175
                j["unit"] = k.unit;
            } else if constexpr (std::is_same_v<T, decision::RuleShoot>) {
                j["record"] = k.record;  // D-175
                j["unit"] = k.unit;
                j["target"] = k.target;
            }
        },
        v.kind);
}
void from_json(const Json& j, PendingDecision& v) {
    j.at("side").get_to(v.side);
    const auto kind = j.at("kind").get<std::string>();
    if (kind == "MoveUnits") v.kind = decision::MoveUnits{};
    else if (kind == "MoveModels") v.kind = decision::MoveModels{j.at("unit").get<UnitId>()};
    else if (kind == "Shoot") v.kind = decision::Shoot{};
    else if (kind == "Charge") v.kind = decision::Charge{};
    else if (kind == "SelectChargeTargets") v.kind = decision::SelectChargeTargets{j.at("unit").get<UnitId>()};
    else if (kind == "PileIn") v.kind = decision::PileIn{};
    else if (kind == "OverrunPileIn") v.kind = decision::OverrunPileIn{j.at("unit").get<UnitId>()};
    else if (kind == "SelectUnitToFight") v.kind = decision::SelectUnitToFight{};
    else if (kind == "DeclareMeleeAttacks") v.kind = decision::DeclareMeleeAttacks{j.at("unit").get<UnitId>()};
    else if (kind == "Consolidate") v.kind = decision::Consolidate{};
    else if (kind == "ForcedFight") v.kind = decision::ForcedFight{};
    else if (kind == "RestoreCoherency") v.kind = decision::RestoreCoherency{j.at("unit").get<UnitId>()};
    else if (kind == "SelectAttackBatch") v.kind = decision::SelectAttackBatch{j.at("attacker").get<UnitId>()};
    else if (kind == "DeclareAllocationOrder") v.kind = decision::DeclareAllocationOrder{j.at("target").get<UnitId>()};
    else if (kind == "OrderCasualties") v.kind = decision::OrderCasualties{j.at("target").get<UnitId>()};
    else if (kind == "RerollWoundRolls") v.kind = decision::RerollWoundRolls{j.at("attacker").get<UnitId>()};
    else if (kind == "DeployUnits") v.kind = decision::DeployUnits{};  // D-081
    else if (kind == "RetargetAttacks") v.kind = decision::RetargetAttacks{j.at("attacker").get<UnitId>()};  // D-093
    else if (kind == "RollDice") v.kind = decision::RollDice{j.at("roll").get<RollKind>(), j.at("unit").get<UnitId>()};
    else if (kind == "UseStratagems") {
        decision::UseStratagems d{j.at("timing").get<WindowTiming>(), std::nullopt};  // D-096
        if (const auto it = j.find("unit"); it != j.end() && !it->is_null()) d.unit = it->get<UnitId>();  // D-097
        v.kind = d;
    } else if (kind == "SnapShoot") v.kind = decision::SnapShoot{j.at("unit").get<UnitId>()};  // D-097
    else if (kind == "SelectModelAndEnemy") {
        v.kind = decision::SelectModelAndEnemy{j.at("stratagem").get<Stratagem>(), j.at("unit").get<UnitId>()};  // D-099
    } else if (kind == "SelectPrecisionGroup") {
        v.kind = decision::SelectPrecisionGroup{j.at("attacker").get<UnitId>(), j.at("target").get<UnitId>()};  // D-103
    } else if (kind == "ChooseAutomaticWounds") {
        v.kind = decision::ChooseAutomaticWounds{j.at("attacker").get<UnitId>()};  // D-104
    } else if (kind == "SelectDeadlyDemise") {
        v.kind = decision::SelectDeadlyDemise{j.at("unit").get<UnitId>()};  // D-106
    } else if (kind == "PreBattleAbilities") {
        v.kind = decision::PreBattleAbilities{};  // D-108
    } else if (kind == "ChooseAttacker") {
        v.kind = decision::ChooseAttacker{};  // D-128
    } else if (kind == "ChooseSecondaryMissions") {
        v.kind = decision::ChooseSecondaryMissions{};  // D-129
    } else if (kind == "ChooseRuleOption") {
        decision::ChooseRuleOption d{j.at("record").get<std::uint32_t>(), j.at("effect").get<std::uint32_t>(),
                                     std::nullopt, j.at("options").get<std::uint32_t>()};  // D-150
        if (const auto it = j.find("unit"); it != j.end()) d.unit = it->get<UnitId>();
        v.kind = d;
    } else if (kind == "SelectRuleTargets") {
        decision::SelectRuleTargets d{j.at("record").get<std::uint32_t>(), j.at("effect").get<std::uint32_t>(),
                                      std::nullopt, j.at("candidates").get<std::vector<UnitId>>(),
                                      j.at("count").get<int>()};  // D-150
        if (const auto it = j.find("unit"); it != j.end()) d.unit = it->get<UnitId>();
        d.up_to = j.value("up_to", false);  // M163 (D-169)
        d.or_none = j.value("or_none", false);  // M202 (D-232)
        v.kind = d;
    } else if (kind == "HealWound") {
        v.kind = decision::HealWound{j.at("unit").get<UnitId>(), j.at("models").get<std::vector<ModelId>>()};  // D-151
    } else if (kind == "ReturnModel") {
        v.kind = decision::ReturnModel{j.at("unit").get<UnitId>(), j.at("models").get<std::vector<ModelId>>(),
                                       j.value("optional", false), j.value("revive", false)};  // D-151
    } else if (kind == "Redeploy") {
        v.kind = decision::Redeploy{j.at("record").get<std::uint32_t>(), j.at("candidates").get<std::vector<UnitId>>(),
                                    j.at("left").get<int>(), j.value("reserves", false)};  // D-152
    } else if (kind == "SetUpByRule") {
        v.kind = decision::SetUpByRule{j.at("record").get<std::uint32_t>(), j.at("unit").get<UnitId>()};  // D-175
    } else if (kind == "PlaceMarker") {
        v.kind = decision::PlaceMarker{j.at("record").get<std::uint32_t>(), j.at("unit").get<UnitId>()};  // D-175
    } else if (kind == "RuleShoot") {
        v.kind = decision::RuleShoot{j.at("record").get<std::uint32_t>(), j.at("unit").get<UnitId>(),
                                     j.at("target").get<UnitId>()};  // D-175
    } else if (kind == "ResolveSecondary") {
        const std::optional<SecondaryStep> step = secondary_step_from_name(j.at("step").get<std::string>());
        if (!step || *step == SecondaryStep::Draw) {
            throw DataError("state JSON: D-129: unknown secondary mission step " + j.at("step").dump());
        }
        v.kind = decision::ResolveSecondary{*step, j.contains("card") ? j.at("card").get<std::string>() : std::string()};
    } else if (kind == "IngressMove") {
        v.kind = decision::IngressMove{j.at("unit").get<UnitId>()};  // D-112
    } else if (kind == "Embark") {
        v.kind = decision::Embark{j.at("unit").get<UnitId>()};  // D-113
    } else if (kind == "DisembarkSetUp") {
        v.kind = decision::DisembarkSetUp{j.at("unit").get<UnitId>()};  // D-113
    } else if (kind == "DisembarkedMove") {
        v.kind = decision::DisembarkedMove{j.at("unit").get<UnitId>()};  // D-113
    } else if (kind == "EmergencyDisembark") {
        v.kind = decision::EmergencyDisembark{j.at("unit").get<UnitId>()};  // D-113
    } else if (kind == "TakeToTheSkies") {
        v.kind = decision::TakeToTheSkies{j.at("unit").get<UnitId>(), j.at("move_type").get<MoveType>()};  // D-115
    } else if (kind == "SurgeMove") {
        v.kind = decision::SurgeMove{j.at("unit").get<UnitId>()};  // D-115
    } else if (kind == "GainMobile") {
        v.kind = decision::GainMobile{j.at("unit").get<UnitId>(), j.at("move_type").get<MoveType>()};  // D-117
    } else if (kind == "RemoveOperationMarker") {
        v.kind = decision::RemoveOperationMarker{j.at("unit").get<UnitId>(), j.at("action").get<std::size_t>()};  // D-122
    } else if (kind == "SelectCardItems") {
        decision::SelectCardItems d{j.at("card").get<std::size_t>(), j.at("rule").get<std::size_t>(), std::nullopt,
                                    std::nullopt};
        if (j.contains("unit")) d.unit = j.at("unit").get<UnitId>();  // D-124
        if (j.contains("objective")) d.objective = j.at("objective").get<std::size_t>();  // M128 (D-130)
        v.kind = d;
    } else bad_enum("PendingDecision", j);
}


// M148 (D-150): the triggered rules' queue, the rule being resolved and a deferred shooting; defaults omitted.
void to_json(Json& j, const QueuedRule& v) {
    if (v.offer) {
        j = Json{{"offer", *v.offer}};
    } else {
        j = Json{{"rule", v.rule}};
    }
    if (v.after_shooting) j["after_shooting"] = true;  // M168 (D-174), M207 (D-237): omitted when false
}
void from_json(const Json& j, QueuedRule& v) {
    v = QueuedRule{};
    if (const auto it = j.find("offer"); it != j.end()) {
        v.offer = it->get<StratagemWindow>();
    } else {
        j.at("rule").get_to(v.rule);
    }
    v.after_shooting = j.value("after_shooting", false);  // M168 (D-174)
}
void to_json(Json& j, const ActivationAsked& v) {  // M188 (D-214)
    j = Json{{"record", v.record}};
    if (v.unit) j["unit"] = *v.unit;
}
void from_json(const Json& j, ActivationAsked& v) {
    j.at("record").get_to(v.record);
    v.unit.reset();
    if (const auto it = j.find("unit"); it != j.end()) v.unit = it->get<UnitId>();
}
void to_json(Json& j, const RuleResolution& v) {
    j = Json{{"rule", v.rule}, {"step", v.step}};
    if (v.started) j["started"] = true;
    if (!v.owed.empty()) j["owed"] = v.owed;
    if (!v.selected.empty()) j["selected"] = v.selected;
    if (v.wounded) j["wounded"] = *v.wounded;
    if (v.mortal_wounds != 0) j["mortal_wounds"] = v.mortal_wounds;
    if (v.mortal_rolled) j["mortal_rolled"] = true;
    if (v.heal_left != 0) j["heal_left"] = v.heal_left;  // M149 (D-151): each omitted when unset
    if (!v.returned.empty()) j["returned"] = v.returned;
    if (v.row) j["row"] = *v.row;
    if (v.distance) j["distance"] = *v.distance;  // M150 (D-152): each omitted when unset
    if (!v.redeployed.empty()) j["redeployed"] = v.redeployed;
    if (v.redeploying) j["redeploying"] = *v.redeploying;
    if (v.success) j["success"] = true;  // M159 (D-165): each omitted when unset
    if (v.test_passed) j["test_passed"] = *v.test_passed;
    if (v.test_result != 0) j["test_result"] = v.test_result;
    if (!v.faces.empty()) j["faces"] = v.faces;
    if (v.reroll) j["reroll"] = *v.reroll;
    if (!v.doomed.empty()) j["doomed"] = v.doomed;
    if (v.healed_model) j["healed_model"] = *v.healed_model;
    if (v.chosen) j["chosen"] = *v.chosen;  // M164 (D-170): omitted when unset
    if (v.placing) j["placing"] = *v.placing;  // M168b (D-175): each omitted when unset
    if (v.destroyed_at) j["destroyed_at"] = *v.destroyed_at;
    if (!v.engage.empty()) j["engage"] = v.engage;
    if (!v.markers_before.empty()) j["markers_before"] = v.markers_before;
    if (!v.detonating.empty()) j["detonating"] = v.detonating;
    if (!v.adding.empty()) j["adding"] = v.adding;
    if (!v.doctrines.empty()) j["doctrines"] = v.doctrines;  // M173 (D-180)
    if (!v.state_objectives.empty()) j["state_objectives"] = v.state_objectives;  // M174 (D-187)
    if (!v.selected_models.empty()) j["selected_models"] = v.selected_models;  // M188 (D-214): each omitted when unset
    if (v.inflicted != 0) j["inflicted"] = v.inflicted;
    if (!v.activation_asked.empty()) j["activation_asked"] = v.activation_asked;
    if (v.activation_added != 0) j["activation_added"] = v.activation_added;
    if (v.orders_issued != 0) j["orders_issued"] = v.orders_issued;  // M202 (D-232)
    if (v.order_officer) j["order_officer"] = *v.order_officer;
    if (!v.order.empty()) j["order"] = v.order;
    if (v.order_unit) j["order_unit"] = *v.order_unit;
    if (!v.order_also_done.empty()) j["order_also_done"] = v.order_also_done;
    if (!v.order_also_units.empty()) j["order_also_units"] = v.order_also_units;
    if (v.user) j["user"] = *v.user;  // M207 (D-237)
}
void from_json(const Json& j, RuleResolution& v) {
    v = RuleResolution{};
    j.at("rule").get_to(v.rule);
    j.at("step").get_to(v.step);
    v.started = j.value("started", false);
    if (const auto it = j.find("owed"); it != j.end()) it->get_to(v.owed);
    if (const auto it = j.find("selected"); it != j.end()) it->get_to(v.selected);
    if (const auto it = j.find("wounded"); it != j.end()) v.wounded = it->get<UnitId>();
    v.mortal_wounds = j.value("mortal_wounds", 0);
    v.mortal_rolled = j.value("mortal_rolled", false);
    v.heal_left = j.value("heal_left", 0);  // M149 (D-151)
    if (const auto it = j.find("returned"); it != j.end()) it->get_to(v.returned);
    if (const auto it = j.find("row"); it != j.end()) v.row = it->get<std::uint32_t>();
    if (const auto it = j.find("distance"); it != j.end()) v.distance = it->get<int>();  // M150 (D-152)
    if (const auto it = j.find("redeployed"); it != j.end()) it->get_to(v.redeployed);
    if (const auto it = j.find("redeploying"); it != j.end()) v.redeploying = it->get<UnitId>();
    v.success = j.value("success", false);  // M159 (D-165)
    if (const auto it = j.find("test_passed"); it != j.end()) v.test_passed = it->get<bool>();
    v.test_result = j.value("test_result", 0);
    v.faces = j.value("faces", std::vector<int>{});
    if (j.contains("reroll")) v.reroll = j.at("reroll").get<std::uint32_t>();
    v.doomed = j.value("doomed", std::vector<ModelId>{});
    if (const auto it = j.find("healed_model"); it != j.end()) v.healed_model = it->get<ModelId>();
    if (const auto it = j.find("chosen"); it != j.end()) v.chosen = it->get<std::uint32_t>();  // M164 (D-170)
    if (const auto it = j.find("placing"); it != j.end()) v.placing = it->get<UnitId>();  // M168b (D-175)
    if (const auto it = j.find("destroyed_at"); it != j.end()) v.destroyed_at = it->get<Model>();
    v.engage = j.value("engage", std::vector<UnitId>{});
    v.markers_before = j.value("markers_before", std::vector<std::uint32_t>{});
    v.detonating = j.value("detonating", std::vector<ModelId>{});
    v.adding = j.value("adding", std::vector<std::string>{});
    v.doctrines = j.value("doctrines", std::vector<std::string>{});  // M173 (D-180)
    v.state_objectives = j.value("state_objectives", std::vector<std::uint32_t>{});  // M174 (D-187)
    v.selected_models = j.value("selected_models", std::vector<ModelId>{});  // M188 (D-214)
    v.inflicted = j.value("inflicted", 0);
    v.activation_asked = j.value("activation_asked", std::vector<ActivationAsked>{});
    v.activation_added = j.value("activation_added", 0);
    v.orders_issued = j.value("orders_issued", 0);  // M202 (D-232)
    v.order_officer.reset();
    if (const auto it = j.find("order_officer"); it != j.end()) v.order_officer = it->get<ModelId>();
    v.order = j.value("order", std::string{});
    v.order_unit.reset();
    if (const auto it = j.find("order_unit"); it != j.end()) v.order_unit = it->get<UnitId>();
    v.order_also_done = j.value("order_also_done", std::vector<RuleBlockRef>{});
    v.order_also_units = j.value("order_also_units", std::vector<UnitId>{});
    v.user.reset();  // M207 (D-237)
    if (const auto it = j.find("user"); it != j.end()) v.user = it->get<UnitId>();
}
void to_json(Json& j, const DeferredShooting& v) {
    j = Json{{"unit", v.unit}, {"context", v.context}, {"selections", v.selections}};
    if (v.type != ShootingType::Normal) j["type"] = v.type;
}
void from_json(const Json& j, DeferredShooting& v) {
    j.at("unit").get_to(v.unit);
    j.at("context").get_to(v.context);
    j.at("selections").get_to(v.selections);
    v.type = ShootingType::Normal;
    if (const auto it = j.find("type"); it != j.end()) it->get_to(v.type);
}

}  // namespace wh40k::core
