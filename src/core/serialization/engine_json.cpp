#include "core/serialization/engine_json.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <variant>

#include "core/serialization/json_util.hpp"

namespace wh40k::core {

using json_detail::bad_enum;
using json_detail::get_opt;
using json_detail::put_opt;

// ---- leadership, hazards, mortal wounds ----
void to_json(Json& j, const TwoD6& v) { j = v.dice; }
void from_json(const Json& j, TwoD6& v) { j.get_to(v.dice); }
void to_json(Json& j, const LeadershipRoll& v) {
    j = Json{{"roll", v.roll}, {"target", v.target}, {"success", v.success}};
    if (v.third_die) j["third_die"] = *v.third_die;  // M146 (D-148): Synapse's 3D6; omitted when absent
    if (v.modifier != 0) j["modifier"] = v.modifier;  // M148 (D-150): omitted when 0
}
void from_json(const Json& j, LeadershipRoll& v) {
    j.at("roll").get_to(v.roll);
    j.at("target").get_to(v.target);
    j.at("success").get_to(v.success);
    v.third_die.reset();
    if (j.contains("third_die")) v.third_die = j.at("third_die").get<int>();
    v.modifier = j.value("modifier", 0);  // M148 (D-150)
}
void to_json(Json& j, const BattleShockRoll& v) {
    j = Json{{"leadership", v.leadership}, {"becomes_battle_shocked", v.becomes_battle_shocked}};
}
void from_json(const Json& j, BattleShockRoll& v) {
    j.at("leadership").get_to(v.leadership);
    j.at("becomes_battle_shocked").get_to(v.becomes_battle_shocked);
}
void to_json(Json& j, const HazardRolls& v) {
    j = Json{{"rolls", v.rolls}, {"failures", v.failures}, {"mortal_wounds", v.mortal_wounds}};
}
void from_json(const Json& j, HazardRolls& v) {
    j.at("rolls").get_to(v.rolls);
    j.at("failures").get_to(v.failures);
    j.at("mortal_wounds").get_to(v.mortal_wounds);
}
void to_json(Json& j, const MortalWoundsResult& v) {
    j = Json{{"steps", v.steps}, {"models_destroyed", v.models_destroyed}, {"not_inflicted", v.not_inflicted}};
}
void from_json(const Json& j, MortalWoundsResult& v) {
    j.at("steps").get_to(v.steps);
    j.at("models_destroyed").get_to(v.models_destroyed);
    j.at("not_inflicted").get_to(v.not_inflicted);
}

// ---- enums ----

void to_json(Json& j, HitOutcome v) {
    switch (v) {
        case HitOutcome::Fail: j = "Fail"; return;
        case HitOutcome::Hit: j = "Hit"; return;
        case HitOutcome::CriticalHit: j = "CriticalHit"; return;
        case HitOutcome::AutoHit: j = "AutoHit"; return;
    }
    throw std::logic_error("to_json: invalid HitOutcome");
}
void from_json(const Json& j, HitOutcome& v) {
    const auto s = j.get<std::string>();
    if (s == "Fail") v = HitOutcome::Fail;
    else if (s == "Hit") v = HitOutcome::Hit;
    else if (s == "CriticalHit") v = HitOutcome::CriticalHit;
    else if (s == "AutoHit") v = HitOutcome::AutoHit;
    else bad_enum("HitOutcome", j);
}

void to_json(Json& j, WoundOutcome v) {
    switch (v) {
        case WoundOutcome::Fail: j = "Fail"; return;
        case WoundOutcome::Wound: j = "Wound"; return;
        case WoundOutcome::CriticalWound: j = "CriticalWound"; return;
    }
    throw std::logic_error("to_json: invalid WoundOutcome");
}
void from_json(const Json& j, WoundOutcome& v) {
    const auto s = j.get<std::string>();
    if (s == "Fail") v = WoundOutcome::Fail;
    else if (s == "Wound") v = WoundOutcome::Wound;
    else if (s == "CriticalWound") v = WoundOutcome::CriticalWound;
    else bad_enum("WoundOutcome", j);
}

void to_json(Json& j, SaveOutcome v) {
    j = (v == SaveOutcome::AttackFails) ? "AttackFails" : "InflictsDamage";
}
void from_json(const Json& j, SaveOutcome& v) {
    const auto s = j.get<std::string>();
    if (s == "AttackFails") v = SaveOutcome::AttackFails;
    else if (s == "InflictsDamage") v = SaveOutcome::InflictsDamage;
    else bad_enum("SaveOutcome", j);
}

// ---- rolls and results ----
void to_json(Json& j, const HitRoll& v) {
    j = Json{{"outcome", v.outcome}};
    put_opt(j, "unmodified", v.unmodified);
    put_opt(j, "modified", v.modified);
}
void from_json(const Json& j, HitRoll& v) {
    get_opt(j, "unmodified", v.unmodified);
    get_opt(j, "modified", v.modified);
    j.at("outcome").get_to(v.outcome);
}
void to_json(Json& j, const HitRolls& v) {
    j = Json{{"rolls", v.rolls}};
    if (v.sustained_hits != 0) j["sustained_hits"] = v.sustained_hits;  // 24.36; omitted when 0
    if (!v.sustained_rolls.empty()) j["sustained_rolls"] = v.sustained_rolls;  // D-104; omitted when empty
}
void from_json(const Json& j, HitRolls& v) {
    j.at("rolls").get_to(v.rolls);
    v.sustained_hits = j.value("sustained_hits", 0);
    v.sustained_rolls.clear();
    if (j.contains("sustained_rolls")) j.at("sustained_rolls").get_to(v.sustained_rolls);  // D-104
}

void to_json(Json& j, const WoundRoll& v) {
    j = Json{{"unmodified", v.unmodified}, {"modified", v.modified}, {"outcome", v.outcome}};
}
void from_json(const Json& j, WoundRoll& v) {
    j.at("unmodified").get_to(v.unmodified);
    j.at("modified").get_to(v.modified);
    j.at("outcome").get_to(v.outcome);
}
void to_json(Json& j, const WoundRolls& v) {
    j = Json{{"required", v.required}, {"rolls", v.rolls}};
    if (v.automatic != 0) j["automatic"] = v.automatic;  // 24.23 (D-102): omitted when 0
}
void from_json(const Json& j, WoundRolls& v) {
    j.at("required").get_to(v.required);
    j.at("rolls").get_to(v.rolls);
    v.automatic = j.contains("automatic") ? j.at("automatic").get<int>() : 0;  // D-102
}
void to_json(Json& j, const WoundReroll& v) {
    j = Json{{"index", v.index}, {"before", v.before}, {"after", v.after}};
}
void from_json(const Json& j, WoundReroll& v) {
    j.at("index").get_to(v.index);
    j.at("before").get_to(v.before);
    j.at("after").get_to(v.after);
}

void to_json(Json& j, const SaveCheck& v) {
    j = Json{{"unmodified", v.unmodified},
             {"modified", v.modified},
             {"invulnerable_save", v.invulnerable_save},
             {"outcome", v.outcome}};
}
void from_json(const Json& j, SaveCheck& v) {
    j.at("unmodified").get_to(v.unmodified);
    j.at("modified").get_to(v.modified);
    j.at("invulnerable_save").get_to(v.invulnerable_save);
    j.at("outcome").get_to(v.outcome);
}

void to_json(Json& j, const DamageResult& v) {
    j = Json{{"model", v.model}, {"damage", v.damage}, {"wounds_lost", v.wounds_lost}, {"destroyed", v.destroyed}};
    if (!v.feel_no_pain.empty()) j["feel_no_pain"] = v.feel_no_pain;  // M104 (D-106): omitted when empty
}
void from_json(const Json& j, DamageResult& v) {
    j.at("model").get_to(v.model);
    j.at("damage").get_to(v.damage);
    j.at("wounds_lost").get_to(v.wounds_lost);
    j.at("destroyed").get_to(v.destroyed);
    v.feel_no_pain = j.contains("feel_no_pain") ? j.at("feel_no_pain").get<std::vector<int>>() : std::vector<int>{};
}

void to_json(Json& j, const SaveStep& v) {
    j = Json::object();
    put_opt(j, "group", v.group);
    put_opt(j, "check", v.check);
    put_opt(j, "damage", v.damage);
    if (v.damage_roll) j["damage_roll"] = *v.damage_roll;  // D-069: omitted for a fixed D
}
void from_json(const Json& j, SaveStep& v) {
    get_opt(j, "group", v.group);
    get_opt(j, "check", v.check);
    get_opt(j, "damage", v.damage);
    v.damage_roll.reset();
    if (j.contains("damage_roll")) v.damage_roll = j.at("damage_roll").get<CharacteristicRoll>();
}

void to_json(Json& j, const InflictDamageResult& v) {
    j = Json{{"steps", v.steps}, {"models_destroyed", v.models_destroyed}, {"attacks_lost", v.attacks_lost}};
}
void from_json(const Json& j, InflictDamageResult& v) {
    j.at("steps").get_to(v.steps);
    j.at("models_destroyed").get_to(v.models_destroyed);
    j.at("attacks_lost").get_to(v.attacks_lost);
}

// ---- D-101 (M99): 24.10 [DEVASTATING WOUNDS] ----
void to_json(Json& j, const DevastatingStep& v) {
    j = Json{{"damage", v.damage}};
    if (v.damage_roll) j["damage_roll"] = *v.damage_roll;  // D-069: omitted for a fixed D
}
void from_json(const Json& j, DevastatingStep& v) {
    j.at("damage").get_to(v.damage);
    v.damage_roll.reset();
    if (j.contains("damage_roll")) v.damage_roll = j.at("damage_roll").get<CharacteristicRoll>();
}
void to_json(Json& j, const DevastatingWoundsResult& v) {
    j = Json{{"steps", v.steps},
             {"models_destroyed", v.models_destroyed},
             {"critical_wounds_lost", v.critical_wounds_lost}};
}
void from_json(const Json& j, DevastatingWoundsResult& v) {
    j.at("steps").get_to(v.steps);
    j.at("models_destroyed").get_to(v.models_destroyed);
    j.at("critical_wounds_lost").get_to(v.critical_wounds_lost);
}

// ---- D-113: 24.14 Firing Deck's weapon of an embarked model ----
void to_json(Json& j, const FiringDeckWeapon& v) { j = Json{{"model", v.model}, {"weapon_index", v.weapon_index}}; }
void from_json(const Json& j, FiringDeckWeapon& v) {
    j.at("model").get_to(v.model);
    j.at("weapon_index").get_to(v.weapon_index);
}

// ---- D-081: a model's place when its unit is set up ----
void to_json(Json& j, const ModelPlacement& v) {
    j = Json{{"model", v.model}, {"position", v.position}};
    if (v.facing_deg != 0.0f) j["facing_deg"] = v.facing_deg;  // D-074: omitted when 0
}
void from_json(const Json& j, ModelPlacement& v) {
    j.at("model").get_to(v.model);
    j.at("position").get_to(v.position);
    v.facing_deg = j.contains("facing_deg") ? j.at("facing_deg").get<float>() : 0.0f;  // validation checks it
}

// ---- D-095: the dice roll a RollDice decision waits for ----
void to_json(Json& j, RollKind v) { j = std::string(roll_kind_name(v)); }
void from_json(const Json& j, RollKind& v) {
    const std::optional<RollKind> r = j.is_string() ? roll_kind_from_name(j.get<std::string>()) : std::nullopt;
    if (!r) json_detail::bad_enum("RollKind", j);
    v = *r;
}

// ---- D-096: stratagems and reaction windows ----
// M149 (D-151): the core ten by their names, as before; a faction stratagem as "record:N" (its record's index).
void to_json(Json& j, Stratagem v) {
    if (const std::optional<std::uint32_t> r = stratagem_record(v)) {
        j = "record:" + std::to_string(*r);
        return;
    }
    j = std::string(stratagem_key(v));
}
void from_json(const Json& j, Stratagem& v) {
    std::optional<Stratagem> s = j.is_string() ? stratagem_from_key(j.get<std::string>()) : std::nullopt;
    if (!s && j.is_string()) {
        const std::string t = j.get<std::string>();
        constexpr std::string_view kRecord = "record:";
        if (t.size() > kRecord.size() && t.compare(0, kRecord.size(), kRecord) == 0 &&
            std::all_of(t.begin() + static_cast<std::ptrdiff_t>(kRecord.size()), t.end(),
                        [](char c) { return c >= '0' && c <= '9'; }) &&
            t.size() <= kRecord.size() + 5) {
            const unsigned long n = std::stoul(t.substr(kRecord.size()));
            if (n + kFirstRecordStratagem <= 0xFFFFu) s = record_stratagem(static_cast<std::uint32_t>(n));
        }
    }
    if (!s) json_detail::bad_enum("Stratagem", j);
    v = *s;
}
void to_json(Json& j, WindowTiming v) { j = std::string(window_timing_name(v)); }
void from_json(const Json& j, WindowTiming& v) {
    const std::optional<WindowTiming> t = j.is_string() ? window_timing_from_name(j.get<std::string>()) : std::nullopt;
    if (!t) json_detail::bad_enum("WindowTiming", j);
    v = *t;
}
void to_json(Json& j, StratagemMode v) { j = std::string(stratagem_mode_key(v)); }  // D-097 (M96)
void from_json(const Json& j, StratagemMode& v) {
    const std::optional<StratagemMode> m = j.is_string() ? stratagem_mode_from_key(j.get<std::string>()) : std::nullopt;
    if (!m) json_detail::bad_enum("StratagemMode", j);
    v = *m;
}

// ---- actions ----
namespace action {

void to_json(Json& j, const GameAction& v) {
    j = Json{{"kind", std::string(action_name(v))}};
    std::visit(
        [&j](const auto& a) {
            using T = std::decay_t<decltype(a)>;
            if constexpr (std::is_same_v<T, StartMove>) {
                j["unit"] = a.unit;
                j["move_type"] = a.move_type;
                if (a.fall_back_mode) j["fall_back_mode"] = *a.fall_back_mode;
                if (!a.crossing.empty()) j["crossing"] = a.crossing;  // D-175: omitted when empty
            } else if constexpr (std::is_same_v<T, ProposeModelMove>) {
                j["model"] = a.model;
                j["path"] = a.path;
                if (!a.facings.empty()) j["facings"] = a.facings;  // D-074: omitted when there are none
            } else if constexpr (std::is_same_v<T, Shoot>) {
                j["unit"] = a.unit;
                j["type"] = a.type;
                j["shots"] = a.shots;
                if (!a.firing_deck.empty()) j["firing_deck"] = a.firing_deck;  // D-113 (24.14): omitted when empty
            } else if constexpr (std::is_same_v<T, DeclareCharge>) {
                j["unit"] = a.unit;
                if (a.harpooned) j["harpooned"] = *a.harpooned;  // D-172: omitted when absent
            } else if constexpr (std::is_same_v<T, SkipChargeMove>) {
                j["unit"] = a.unit;
            } else if constexpr (std::is_same_v<T, StartChargeMove>) {
                j["unit"] = a.unit;
                j["targets"] = a.targets;
            } else if constexpr (std::is_same_v<T, StartPileIn>) {
                j["unit"] = a.unit;
                j["targets"] = a.targets;
            } else if constexpr (std::is_same_v<T, StartConsolidation>) {
                j["unit"] = a.unit;
                j["targets"] = a.targets;
                if (a.objective) j["objective"] = *a.objective;  // M90 (D-091): omitted when empty
                if (a.normal_move) j["normal_move"] = true;      // M150 (D-152): omitted when false
            } else if constexpr (std::is_same_v<T, RemoveModelForCoherency>) {
                j["unit"] = a.unit;
                j["model"] = a.model;
            } else if constexpr (std::is_same_v<T, SkipPileIn>) {
                j["unit"] = a.unit;
            } else if constexpr (std::is_same_v<T, SelectToFight>) {
                j["unit"] = a.unit;
                j["type"] = a.type;
            } else if constexpr (std::is_same_v<T, Fight>) {
                j["unit"] = a.unit;
                j["declarations"] = a.declarations;
            } else if constexpr (std::is_same_v<T, SelectAttackBatch>) {
                j["batch"] = a.batch;
            } else if constexpr (std::is_same_v<T, DeclareAllocationOrder>) {
                j["target"] = a.target;
                j["order"] = a.order;
            } else if constexpr (std::is_same_v<T, OrderCasualties>) {
                j["target"] = a.target;
                j["priority"] = a.priority;
            } else if constexpr (std::is_same_v<T, RerollWoundRolls>) {
                j["indices"] = a.indices;  // 24.38 (D-072)
            } else if constexpr (std::is_same_v<T, DeployUnit>) {
                j["unit"] = a.unit;  // 03.02 (D-081)
                j["models"] = a.models;
            } else if constexpr (std::is_same_v<T, CannotSetUp>) {
                j["unit"] = a.unit;  // D-081
            } else if constexpr (std::is_same_v<T, RetargetAttacks>) {
                j["retargets"] = a.retargets;  // 04.03.03 (D-093)
            } else if constexpr (std::is_same_v<T, RollDice>) {
                j["roll"] = a.roll;  // D-095
                j["unit"] = a.unit;
            } else if constexpr (std::is_same_v<T, UseStratagem>) {
                j["stratagem"] = a.stratagem;  // D-096
                j["unit"] = a.unit;
                if (a.die) j["die"] = *a.die;  // omitted when absent (a charge roll, Insane Bravery)
                if (a.mode) j["mode"] = *a.mode;  // D-097: omitted when absent (every stratagem but 15.11)
                if (a.model) j["model"] = *a.model;  // D-114: omitted when absent (every stratagem but 15.03)
                if (!a.also.empty()) j["also"] = a.also;  // M149 (D-151): omitted when empty
                if (a.discount) j["discount"] = *a.discount;
            } else if constexpr (std::is_same_v<T, SelectModelAndEnemy>) {
                j["model"] = a.model;  // D-099 (15.05, 15.06)
                j["enemy"] = a.enemy;
            } else if constexpr (std::is_same_v<T, SelectPrecisionGroup>) {
                if (a.character) j["character"] = *a.character;  // D-103 (24.28): omitted for "none"
            } else if constexpr (std::is_same_v<T, ChooseAutomaticWounds>) {
                j["attacker"] = a.attacker;  // D-104 (24.23)
                j["automatic"] = a.automatic;
            } else if constexpr (std::is_same_v<T, SelectRandomAttackWeapons>) {
                j["unit"] = a.unit;  // D-104 (04.01)
                j["weapons"] = a.weapons;
            } else if constexpr (std::is_same_v<T, SelectDeadlyDemise>) {
                j["instance"] = a.instance;  // D-106 (24.02, 24.08)
            } else if constexpr (std::is_same_v<T, StartScoutMove> || std::is_same_v<T, SkipScoutMove>) {
                j["unit"] = a.unit;  // D-108 (24.31, 24.32)
            } else if constexpr (std::is_same_v<T, StartAction>) {
                j["unit"] = a.unit;  // D-110 (16.01)
                j["action"] = a.action;
                if (a.subject) j["subject"] = *a.subject;  // D-122 (M120): omitted when absent
            } else if constexpr (std::is_same_v<T, RemoveOperationMarker>) {
                j["unit"] = a.unit;  // D-122 (16.01)
                j["marker"] = a.marker;
            } else if constexpr (std::is_same_v<T, SelectCardItems>) {
                j["card"] = a.card;  // D-124
                j["rule"] = a.rule;
                if (a.unit) j["unit"] = *a.unit;  // omitted when absent
                j["items"] = a.items;
                if (a.objective) j["objective"] = *a.objective;  // M128 (D-130): omitted when absent
            } else if constexpr (std::is_same_v<T, ChooseAttacker>) {
                j["attacker"] = a.attacker;  // D-128
            } else if constexpr (std::is_same_v<T, ChooseSecondaryMissions>) {
                j["mode"] = std::string(secondary_mode_name(a.mode));  // D-129
                if (!a.fixed.empty()) j["fixed"] = a.fixed;  // omitted when empty
            } else if constexpr (std::is_same_v<T, ResolveSecondary>) {
                j["step"] = std::string(secondary_step_name(a.step));  // D-129
                if (a.card) j["card"] = *a.card;  // omitted when none
            } else if constexpr (std::is_same_v<T, UseRule>) {
                j["record"] = a.record;  // D-149
                j["effect"] = a.effect;
                j["block"] = a.block;
                j["dice"] = a.dice;
                if (a.unit) j["unit"] = *a.unit;  // D-150: omitted when absent
            } else if constexpr (std::is_same_v<T, ChooseRuleOption>) {
                j["option"] = a.option;  // D-150
            } else if constexpr (std::is_same_v<T, SelectRuleTargets>) {
                j["units"] = a.units;  // D-150
            } else if constexpr (std::is_same_v<T, HealWound>) {
                j["model"] = a.model;  // D-151
            } else if constexpr (std::is_same_v<T, ReturnModel>) {
                j["model"] = a.model;  // D-151
                j["position"] = a.position;
                if (a.facing_deg != 0.0f) j["facing_deg"] = a.facing_deg;  // D-074: omitted when 0
            } else if constexpr (std::is_same_v<T, StopReturningModels>) {
                // D-151: no fields
            } else if constexpr (std::is_same_v<T, Redeploy>) {
                if (a.unit) j["unit"] = *a.unit;  // D-152: omitted when no more units are redeployed
                if (a.reserves) j["reserves"] = true;
            } else if constexpr (std::is_same_v<T, PlaceMarker>) {
                j["position"] = a.position;  // D-175
            } else if constexpr (std::is_same_v<T, DeclineRuleShooting>) {
                j["unit"] = a.unit;  // D-175
            } else if constexpr (std::is_same_v<T, Embark>) {
                j["unit"] = a.unit;  // D-113 (18.02)
                j["transport"] = a.transport;
            } else if constexpr (std::is_same_v<T, DeclineEmbark> || std::is_same_v<T, CancelDisembark>) {
                j["unit"] = a.unit;  // D-113 (18.02, 03.02)
            } else if constexpr (std::is_same_v<T, StartDisembark>) {
                j["unit"] = a.unit;  // D-113 (18.04)
                j["mode"] = a.mode;
            } else if constexpr (std::is_same_v<T, TakeToTheSkies>) {
                j["unit"] = a.unit;  // D-115 (21.03)
                j["take"] = a.take;
            } else if constexpr (std::is_same_v<T, GainMobile>) {
                j["unit"] = a.unit;  // D-117 (24.35)
                j["gain"] = a.gain;
            } else if constexpr (std::is_same_v<T, StartSurgeMove>) {
                j["unit"] = a.unit;  // D-115 (21.02)
                j["target"] = a.target;
                if (a.objective) j["objective"] = *a.objective;  // D-175: omitted when absent
                if (a.instead) j["instead"] = true;              // D-189: omitted when false
            } else if constexpr (std::is_same_v<T, DeclineSurgeMove>) {
                j["unit"] = a.unit;  // D-115 (21.01)
            }
        },
        v);
}

void from_json(const Json& j, GameAction& v) {
    const auto kind = j.at("kind").get<std::string>();
    if (kind == "StartMove") {
        StartMove a{j.at("unit").get<UnitId>(), j.at("move_type").get<MoveType>(), std::nullopt};
        if (j.contains("fall_back_mode")) a.fall_back_mode = j.at("fall_back_mode").get<FallBackMode>();
        if (j.contains("crossing")) j.at("crossing").get_to(a.crossing);  // D-175
        v = a;
    } else if (kind == "ProposeModelMove") {
        ProposeModelMove a{j.at("model").get<ModelId>(), j.at("path").get<std::vector<Position>>(), {}};
        if (j.contains("facings")) j.at("facings").get_to(a.facings);  // D-074 (validation checks them)
        v = std::move(a);
    } else if (kind == "CommitUnitMove") {
        v = CommitUnitMove{};
    } else if (kind == "ResetUnitMove") {
        v = ResetUnitMove{};
    } else if (kind == "Shoot") {
        Shoot a{j.at("unit").get<UnitId>(), j.at("type").get<ShootingType>(),
                j.at("shots").get<std::vector<ShotDeclaration>>()};
        if (j.contains("firing_deck")) j.at("firing_deck").get_to(a.firing_deck);  // D-113 (24.14)
        v = std::move(a);
    } else if (kind == "EndShootStep") {
        v = EndShootStep{};
    } else if (kind == "DeclareCharge") {
        DeclareCharge a{j.at("unit").get<UnitId>()};
        if (const auto it = j.find("harpooned"); it != j.end() && !it->is_null()) a.harpooned = it->get<UnitId>();  // D-172
        v = a;
    } else if (kind == "StartChargeMove") {
        v = StartChargeMove{j.at("unit").get<UnitId>(), j.at("targets").get<std::vector<UnitId>>()};
    } else if (kind == "SkipChargeMove") {
        v = SkipChargeMove{j.at("unit").get<UnitId>()};
    } else if (kind == "StartPileIn") {
        v = StartPileIn{j.at("unit").get<UnitId>(), j.at("targets").get<std::vector<UnitId>>()};
    } else if (kind == "SkipPileIn") {
        v = SkipPileIn{j.at("unit").get<UnitId>()};
    } else if (kind == "EndPileIns") {
        v = EndPileIns{};
    } else if (kind == "SelectToFight") {
        v = SelectToFight{j.at("unit").get<UnitId>(), j.at("type").get<FightType>()};
    } else if (kind == "PassFight") {
        v = PassFight{};
    } else if (kind == "Fight") {
        v = Fight{j.at("unit").get<UnitId>(), j.at("declarations").get<std::vector<MeleeDeclaration>>()};
    } else if (kind == "StartConsolidation") {
        StartConsolidation a{j.at("unit").get<UnitId>(), j.at("targets").get<std::vector<UnitId>>()};
        if (j.contains("objective")) a.objective = j.at("objective").get<std::size_t>();
        a.normal_move = j.value("normal_move", false);  // M150 (D-152)
        v = a;
    } else if (kind == "RemoveModelForCoherency") {
        v = RemoveModelForCoherency{j.at("unit").get<UnitId>(), j.at("model").get<ModelId>()};
    } else if (kind == "EndConsolidations") {
        v = EndConsolidations{};
    } else if (kind == "EndChargeStep") {
        v = EndChargeStep{};
    } else if (kind == "SelectAttackBatch") {
        v = SelectAttackBatch{j.at("batch").get<std::size_t>()};
    } else if (kind == "DeclareAllocationOrder") {
        v = DeclareAllocationOrder{j.at("target").get<UnitId>(), j.at("order").get<std::vector<std::size_t>>()};
    } else if (kind == "OrderCasualties") {
        v = OrderCasualties{j.at("target").get<UnitId>(), j.at("priority").get<std::vector<ModelId>>()};
    } else if (kind == "RerollWoundRolls") {
        v = RerollWoundRolls{j.at("indices").get<std::vector<std::size_t>>()};
    } else if (kind == "DeployUnit") {
        v = DeployUnit{j.at("unit").get<UnitId>(), j.at("models").get<std::vector<ModelPlacement>>()};
    } else if (kind == "CannotSetUp") {
        v = CannotSetUp{j.at("unit").get<UnitId>()};
    } else if (kind == "RetargetAttacks") {
        v = RetargetAttacks{j.at("retargets").get<std::vector<AttackRetarget>>()};  // D-093
    } else if (kind == "RollDice") {
        v = RollDice{j.at("roll").get<RollKind>(), j.at("unit").get<UnitId>()};  // D-095
    } else if (kind == "UseStratagem") {
        UseStratagem a{j.at("stratagem").get<Stratagem>(), j.at("unit").get<UnitId>(), std::nullopt};  // D-096
        if (const auto it = j.find("die"); it != j.end() && !it->is_null()) a.die = it->get<std::size_t>();
        if (const auto it = j.find("mode"); it != j.end() && !it->is_null()) a.mode = it->get<StratagemMode>();  // D-097
        if (const auto it = j.find("model"); it != j.end() && !it->is_null()) a.model = it->get<ModelId>();  // D-114
        if (const auto it = j.find("also"); it != j.end()) a.also = it->get<std::vector<UnitId>>();  // M149 (D-151)
        if (const auto it = j.find("discount"); it != j.end()) a.discount = it->get<RuleBlockRef>();
        v = a;
    } else if (kind == "DeclineStratagems") {
        v = DeclineStratagems{};  // D-096
    } else if (kind == "SelectModelAndEnemy") {
        v = SelectModelAndEnemy{j.at("model").get<ModelId>(), j.at("enemy").get<UnitId>()};  // D-099
    } else if (kind == "SelectPrecisionGroup") {
        SelectPrecisionGroup a;  // D-103
        if (const auto it = j.find("character"); it != j.end() && !it->is_null()) a.character = it->get<ModelId>();
        v = a;
    } else if (kind == "ChooseAutomaticWounds") {
        v = ChooseAutomaticWounds{j.at("attacker").get<UnitId>(), j.at("automatic").get<int>()};  // D-104
    } else if (kind == "SelectRandomAttackWeapons") {
        v = SelectRandomAttackWeapons{j.at("unit").get<UnitId>(),
                                      j.at("weapons").get<std::vector<MeleeWeaponChoice>>()};  // D-104
    } else if (kind == "SelectDeadlyDemise") {
        v = SelectDeadlyDemise{j.at("instance").get<std::size_t>()};  // D-106
    } else if (kind == "StartScoutMove") {
        v = StartScoutMove{j.at("unit").get<UnitId>()};  // D-108
    } else if (kind == "SkipScoutMove") {
        v = SkipScoutMove{j.at("unit").get<UnitId>()};  // D-108
    } else if (kind == "StartAction") {
        StartAction s{j.at("unit").get<UnitId>(), j.at("action").get<std::size_t>(), std::nullopt};  // D-110
        if (j.contains("subject")) s.subject = j.at("subject").get<MissionSubject>();      // D-122 (M120)
        v = s;
    } else if (kind == "RemoveOperationMarker") {
        v = RemoveOperationMarker{j.at("unit").get<UnitId>(), j.at("marker").get<std::size_t>()};  // D-122
    } else if (kind == "SelectCardItems") {
        SelectCardItems s{j.at("card").get<std::size_t>(), j.at("rule").get<std::size_t>(), std::nullopt,
                          j.at("items").get<std::vector<std::uint32_t>>(), std::nullopt};  // D-124
        if (j.contains("unit")) s.unit = j.at("unit").get<UnitId>();
        if (j.contains("objective")) s.objective = j.at("objective").get<std::size_t>();  // M128 (D-130)
        v = s;
    } else if (kind == "ChooseAttacker") {
        v = ChooseAttacker{j.at("attacker").get<Side>()};  // D-128
    } else if (kind == "ChooseSecondaryMissions") {
        const std::optional<SecondaryMode> mode = secondary_mode_from_name(j.at("mode").get<std::string>());
        if (!mode) throw DataError("action JSON: D-129: unknown secondary mission mode " + j.at("mode").dump());
        ChooseSecondaryMissions c{*mode, {}};
        if (j.contains("fixed")) c.fixed = j.at("fixed").get<std::vector<std::string>>();
        v = c;
    } else if (kind == "ResolveSecondary") {
        const std::optional<SecondaryStep> step = secondary_step_from_name(j.at("step").get<std::string>());
        if (!step) throw DataError("action JSON: D-129: unknown secondary mission step " + j.at("step").dump());
        ResolveSecondary r{*step, std::nullopt};
        if (j.contains("card")) r.card = j.at("card").get<std::string>();
        v = r;
    } else if (kind == "UseRule") {
        UseRule u{j.at("record").get<std::uint32_t>(), j.at("effect").get<std::uint32_t>(),
                  j.at("block").get<std::uint32_t>(), j.at("dice").get<std::vector<std::size_t>>()};  // D-149
        if (const auto it = j.find("unit"); it != j.end()) u.unit = it->get<UnitId>();  // D-150
        v = u;
    } else if (kind == "ChooseRuleOption") {
        v = ChooseRuleOption{j.at("option").get<std::uint32_t>()};  // D-150
    } else if (kind == "SelectRuleTargets") {
        v = SelectRuleTargets{j.at("units").get<std::vector<UnitId>>()};  // D-150
    } else if (kind == "HealWound") {
        v = HealWound{j.at("model").get<ModelId>()};  // D-151
    } else if (kind == "ReturnModel") {
        v = ReturnModel{j.at("model").get<ModelId>(), j.at("position").get<Position>(),
                        j.value("facing_deg", 0.0f)};  // D-151
    } else if (kind == "StopReturningModels") {
        v = StopReturningModels{};  // D-151
    } else if (kind == "Redeploy") {
        Redeploy a;  // D-152
        if (const auto it = j.find("unit"); it != j.end()) a.unit = it->get<UnitId>();
        a.reserves = j.value("reserves", false);
        v = a;
    } else if (kind == "PlaceMarker") {
        v = PlaceMarker{j.at("position").get<Position>()};  // D-175
    } else if (kind == "DeclineRuleShooting") {
        v = DeclineRuleShooting{j.at("unit").get<UnitId>()};  // D-175
    } else if (kind == "Embark") {
        v = Embark{j.at("unit").get<UnitId>(), j.at("transport").get<UnitId>()};  // D-113
    } else if (kind == "DeclineEmbark") {
        v = DeclineEmbark{j.at("unit").get<UnitId>()};  // D-113
    } else if (kind == "StartDisembark") {
        v = StartDisembark{j.at("unit").get<UnitId>(), j.at("mode").get<DisembarkMode>()};  // D-113
    } else if (kind == "CancelDisembark") {
        v = CancelDisembark{j.at("unit").get<UnitId>()};  // D-113
    } else if (kind == "TakeToTheSkies") {
        v = TakeToTheSkies{j.at("unit").get<UnitId>(), j.at("take").get<bool>()};  // D-115
    } else if (kind == "StartSurgeMove") {
        StartSurgeMove a{j.at("unit").get<UnitId>(), j.at("target").get<UnitId>()};  // D-115
        if (const auto it = j.find("objective"); it != j.end()) a.objective = it->get<std::size_t>();  // D-175
        a.instead = j.value("instead", false);  // D-189
        v = a;
    } else if (kind == "DeclineSurgeMove") {
        v = DeclineSurgeMove{j.at("unit").get<UnitId>()};  // D-115
    } else if (kind == "GainMobile") {
        v = GainMobile{j.at("unit").get<UnitId>(), j.at("gain").get<bool>()};  // D-117
    } else {
        bad_enum("GameAction", j);
    }
}

}  // namespace action

// ---- events ----
namespace event {

namespace {

// D-096 (M95): a re-rolled roll's "result", the roll's own event. M147 (D-149): a battle-shock roll's too.
RerolledRoll rerolled_roll_from_json(const Json& j, std::string_view what) {
    const GameEvent result = j.at("result").get<GameEvent>();
    return std::visit(
        [&j, what](const auto& r) -> RerolledRoll {
            using R = std::decay_t<decltype(r)>;
            if constexpr (std::is_constructible_v<RerolledRoll, R> &&
                          (std::is_same_v<R, AdvanceRolled> || std::is_same_v<R, ChargeRolled> ||
                           std::is_same_v<R, HazardRollsMade> || std::is_same_v<R, AttackDiceRolled> ||
                           std::is_same_v<R, HitRollsMade> || std::is_same_v<R, WoundRollsMade> ||
                           std::is_same_v<R, SaveRollsMade> || std::is_same_v<R, DamageRolled> ||
                           std::is_same_v<R, MeleeAttacksRolled> || std::is_same_v<R, BattleShockRolled>)) {
                return r;
            } else {
                bad_enum(what, j);
            }
        },
        result);
}

}  // namespace

namespace {

// The second half of the events (MSVC refuses an if-else chain nested more than 128 deep, C1061).
template <typename T>
void later_event_to_json(Json& j, const T& e) {
    if constexpr (std::is_same_v<T, AttackerChosen>) {
        j["chooser"] = e.chooser;  // D-128
        j["attacker"] = e.attacker;
    } else if constexpr (std::is_same_v<T, SecondaryMissionsChosen>) {
        j["side"] = e.side;  // D-129
    } else if constexpr (std::is_same_v<T, SecondaryMissionsRevealed>) {
        Json modes = Json::array();  // D-129
        for (const SecondaryMode m : e.modes) modes.push_back(std::string(secondary_mode_name(m)));
        j["modes"] = std::move(modes);
        j["fixed"] = e.fixed;
    } else if constexpr (std::is_same_v<T, SecondaryMissionDrawn>) {
        j["side"] = e.side;  // D-129
        j["card"] = e.card;
    } else if constexpr (std::is_same_v<T, SecondaryMissionDiscarded>) {
        j["side"] = e.side;  // D-129
        j["card"] = e.card;
        j["why"] = std::string(secondary_discard_name(e.why));
        j["cp"] = e.cp;
    } else if constexpr (std::is_same_v<T, SecondaryMissionAchieved>) {
        j["side"] = e.side;  // D-129
        j["card"] = e.card;
        j["vp"] = e.vp;
    } else if constexpr (std::is_same_v<T, RollChangedByRule>) {
        j["roll"] = e.roll;  // D-149 (app 01.05.02, 01.05.08)
        j["unit"] = e.unit;
        j["rules"] = e.rules;
        j["dice"] = e.dice;
        j["before"] = e.before;
        j["after"] = e.after;
        if (e.set_to) j["set_to"] = *e.set_to;  // omitted for a re-roll
        j["result"] = std::visit([](const auto& r) { return Json(GameEvent{r}); }, e.result);
    } else if constexpr (std::is_same_v<T, RuleUsed>) {
        j["name"] = e.rule;  // D-150 ("rule" is the event's rule number)
        j["side"] = e.side;
        if (e.unit) j["unit"] = *e.unit;
    } else if constexpr (std::is_same_v<T, RuleOptionChosen>) {
        j["name"] = e.rule;  // D-150
        j["side"] = e.side;
        if (e.unit) j["unit"] = *e.unit;
        j["option"] = e.option;
        if (!e.label.empty()) j["label"] = e.label;
    } else if constexpr (std::is_same_v<T, RuleUnitsSelected>) {
        j["name"] = e.rule;  // D-150
        j["side"] = e.side;
        if (!e.as.empty()) j["as"] = e.as;
        j["units"] = e.units;
    } else if constexpr (std::is_same_v<T, RuleTestTaken>) {
        j["name"] = e.rule;  // D-150
        j["unit"] = e.unit;
        if (e.battle_shock) j["battle_shock"] = true;
        j["roll"] = e.roll;
        if (e.becomes_battle_shocked) j["becomes_battle_shocked"] = true;
    } else if constexpr (std::is_same_v<T, RuleDiceRolled>) {
        j["name"] = e.rule;  // D-150
        j["side"] = e.side;
        if (e.unit) j["unit"] = *e.unit;
        j["dice"] = e.dice;
        if (e.mortal_wounds != 0) j["mortal_wounds"] = e.mortal_wounds;
        if (e.on != 0) j["on"] = e.on;
        if (e.success) j["success"] = true;
        if (e.row) j["row"] = *e.row;                          // D-151
        if (e.heal != 0) j["heal"] = e.heal;                   // D-151
        if (e.return_models) j["return_models"] = true;        // D-151
        if (e.move_in != 0) j["move_in"] = e.move_in;          // D-152
        if (e.modifier != 0) j["modifier"] = e.modifier;       // D-164
    } else if constexpr (std::is_same_v<T, ModelHealed>) {
        j["name"] = e.rule;  // D-151
        j["unit"] = e.unit;
        j["model"] = e.model;
        j["wounds_remaining"] = e.wounds_remaining;
    } else if constexpr (std::is_same_v<T, ModelReturned>) {
        j["name"] = e.rule;  // D-151
        j["unit"] = e.unit;
        j["model"] = e.model;
        j["position"] = e.position;
        if (e.facing_deg != 0.0f) j["facing_deg"] = e.facing_deg;
        j["wounds_remaining"] = e.wounds_remaining;
        if (e.revived) j["revived"] = true;
    } else if constexpr (std::is_same_v<T, FightOnDeathRolled>) {
        j["name"] = e.rule;  // D-153 (app 05.04.05)
        j["unit"] = e.unit;
        j["model"] = e.model;
        j["roll"] = e.roll;
        j["on"] = e.on;
        if (e.stays) j["stays"] = true;
    } else if constexpr (std::is_same_v<T, FightingDeadRemoved>) {
        j["unit"] = e.unit;  // D-153 (app 05.04.05)
        j["model"] = e.model;
    } else if constexpr (std::is_same_v<T, UnitPlacedInReserves>) {
        j["unit"] = e.unit;  // D-166 (20.02)
        j["side"] = e.side;
        j["name"] = e.rule;
    } else if constexpr (std::is_same_v<T, UnitAddedToArmy>) {
        j["name"] = e.rule;  // D-175
        j["unit"] = e.unit;
        j["side"] = e.side;
        if (e.reserves) j["reserves"] = true;
    } else if constexpr (std::is_same_v<T, UnitSetUpByRule>) {
        j["name"] = e.rule;  // D-175
        j["unit"] = e.unit;
        j["side"] = e.side;
    } else if constexpr (std::is_same_v<T, MarkerChanged>) {
        j["name"] = e.rule;  // D-175
        j["side"] = e.side;
        j["marker"] = e.name;
        j["position"] = e.position;
        if (e.removed) j["removed"] = true;
        if (e.by) j["by"] = *e.by;
    } else if constexpr (std::is_same_v<T, ModelAdded>) {
        j["name"] = e.rule;  // D-175
        j["unit"] = e.unit;
        j["model"] = e.model;
        j["type"] = e.type;
        j["position"] = e.position;
    } else if constexpr (std::is_same_v<T, ModelSetBackUp>) {
        j["name"] = e.rule;  // D-175
        j["unit"] = e.unit;
        j["model"] = e.model;
        j["roll"] = e.roll;
        j["on"] = e.on;
        if (e.set_up) {
            j["set_up"] = true;
            j["position"] = e.position;
        }
    } else if constexpr (std::is_same_v<T, DatasheetChanged>) {
        j["name"] = e.rule;  // D-175
        j["unit"] = e.unit;
        j["from"] = e.from;
        j["to"] = e.to;
    } else if constexpr (std::is_same_v<T, ArrivalDenied>) {
        j["name"] = e.rule;  // D-175
        j["unit"] = e.unit;
        j["side"] = e.side;
    } else if constexpr (std::is_same_v<T, AttacksDropped>) {
        j["name"] = e.rule;  // D-175
        j["attacker"] = e.attacker;
        j["target"] = e.target;
    } else if constexpr (std::is_same_v<T, AbilitiesCopied>) {
        j["name"] = e.rule;  // D-175
        j["unit"] = e.unit;
        j["model"] = e.model;
        if (e.from) j["from"] = *e.from;
        if (e.restored) j["restored"] = true;
    } else if constexpr (std::is_same_v<T, LeaderAttached>) {
        j["name"] = e.rule;  // D-175
        j["leader"] = e.leader;
        j["bodyguard"] = e.bodyguard;
    } else if constexpr (std::is_same_v<T, DoctrineActive>) {
        j["name"] = e.rule;  // D-180
        j["side"] = e.side;
        j["unit"] = e.unit;
        j["doctrine"] = e.doctrine;
        if (e.in_addition) j["in_addition"] = true;
    } else if constexpr (std::is_same_v<T, ObjectiveStateChanged>) {
        j["name"] = e.rule;  // D-187
        j["side"] = e.side;
        j["objective"] = e.objective;
        j["objective_name"] = e.name;
        j["state"] = e.state;
        if (e.ended) j["ended"] = true;
    } else if constexpr (std::is_same_v<T, ChargeTargetsCleared>) {
        j["name"] = e.rule;  // D-199
        j["unit"] = e.unit;
        j["side"] = e.side;
    } else if constexpr (std::is_same_v<T, OathDetermined>) {
        j["name"] = e.rule;  // D-252
        j["side"] = e.side;
        j["deed"] = e.deed;
        j["quality"] = e.quality;
        if (e.random) j["random"] = true;
        if (e.additional) j["additional"] = true;
    } else if constexpr (std::is_same_v<T, OathTargetSelected>) {
        j["name"] = e.rule;  // D-252
        j["side"] = e.side;
        j["unit"] = e.unit;
        j["model"] = e.model;
    } else if constexpr (std::is_same_v<T, OathFulfilled>) {
        j["name"] = e.rule;  // D-252
        j["side"] = e.side;
        j["deed"] = e.deed;
        j["cp"] = e.cp;
    } else if constexpr (std::is_same_v<T, UnitRedeployed>) {
        j["unit"] = e.unit;  // D-152 (app 03.02.03)
        j["side"] = e.side;
        if (e.reserves) j["reserves"] = true;
        if (e.returned) j["returned"] = true;
    } else if constexpr (std::is_same_v<T, TakeToTheSkiesDeclared>) {
        j["unit"] = e.unit;  // D-115 (21.03)
        j["move_type"] = e.move_type;
        j["take"] = e.take;
        if (e.hover) j["hover"] = true;  // 24.17: omitted when false
    } else if constexpr (std::is_same_v<T, SurgeMoveTriggered>) {
        j["unit"] = e.unit;  // D-115 (21.01)
        j["surge_rule"] = e.surge_rule;  // "rule" is the event's rule number
        j["rule_name"] = e.rule_name;
        j["attacker"] = e.attacker;
    } else if constexpr (std::is_same_v<T, SurgeMoveNotAllowed>) {
        j["unit"] = e.unit;  // D-115 (21.02)
        j["reason"] = e.reason;
    } else if constexpr (std::is_same_v<T, SurgeMoveDeclined>) {
        j["unit"] = e.unit;  // D-115 (21.01)
    } else if constexpr (std::is_same_v<T, SurgeMoveStarted>) {
        j["unit"] = e.unit;  // D-115 (21.02)
        j["target"] = e.target;
        if (e.instead) j["instead"] = true;  // M174b (D-189)
    } else if constexpr (std::is_same_v<T, SurgeRolled>) {
        j["unit"] = e.unit;  // D-115 (21.02)
        j["expression"] = e.expression;
        j["faces"] = e.faces;
        j["distance_in"] = e.distance_in;
        if (e.reused) j["reused"] = true;  // D-005: omitted when false
    } else if constexpr (std::is_same_v<T, ObjectiveControlChanged>) {
        j["objective"] = e.objective;  // 14.02 (D-084)
        j["name"] = e.name;
        put_opt(j, "controller", e.controller);
        j["levels"] = e.levels;
    } else if constexpr (std::is_same_v<T, VictoryPointsScored>) {
        j["side"] = e.side;  // D-084
        j["objective"] = e.objective;
        j["name"] = e.name;
        j["vp"] = e.vp;
        j["total"] = e.total;
    } else if constexpr (std::is_same_v<T, AttacksRetargeted>) {
        j["attacker"] = e.attacker;  // 04.03.03 (D-093)
        j["retargets"] = e.retargets;
        j["selections"] = e.selections;
        j["first_batch"] = e.first_batch;
        j["batches"] = e.batches;
    } else if constexpr (std::is_same_v<T, DamageRolled>) {
        j["attacker"] = e.attacker;  // 05.04 (D-069, D-096)
        j["target"] = e.target;
        j["model"] = e.model;
        j["damage"] = e.damage;
        j["roll"] = e.roll;
    } else if constexpr (std::is_same_v<T, StratagemUsed>) {
        j["side"] = e.side;  // 15.01 (D-096)
        j["stratagem"] = e.stratagem;
        j["unit"] = e.unit;
        j["cost"] = e.cost;
        j["cp_left"] = e.cp_left;
        if (e.mode) j["mode"] = *e.mode;  // D-097: omitted when absent
        if (!e.name.empty()) j["name"] = e.name;  // M149 (D-151): each omitted when empty
        if (!e.also.empty()) j["also"] = e.also;
        if (!e.discount.empty()) j["discount"] = e.discount;
    } else if constexpr (std::is_same_v<T, DiceRerolled>) {
        j["roll"] = e.roll;  // 15.02 (D-096)
        j["unit"] = e.unit;
        if (e.die) j["die"] = *e.die;  // omitted for a roll re-rolled in full
        j["before"] = e.before;
        j["after"] = e.after;
        j["result"] = std::visit([](const auto& r) { return Json(GameEvent{r}); }, e.result);
    } else if constexpr (std::is_same_v<T, BattleShockPassedAutomatically>) {
        j["unit"] = e.unit;  // 15.04 (D-096)
    } else if constexpr (std::is_same_v<T, ModelAndEnemySelected>) {
        j["stratagem"] = e.stratagem;  // 15.05 / 15.06 (D-099)
        j["unit"] = e.unit;
        j["model"] = e.model;
        j["enemy"] = e.enemy;
    } else if constexpr (std::is_same_v<T, StratagemDiceRolled>) {
        j["stratagem"] = e.stratagem;  // 15.05 / 15.06 (D-099)
        j["unit"] = e.unit;
        j["model"] = e.model;
        j["enemy"] = e.enemy;
        j["dice"] = e.dice;
        j["enemy_mortal_wounds"] = e.enemy_mortal_wounds;
        j["unit_mortal_wounds"] = e.unit_mortal_wounds;
    } else if constexpr (std::is_same_v<T, PrecisionGroupSelected>) {
        j["attacker"] = e.attacker;  // 24.28 (D-103)
        j["target"] = e.target;
        if (e.character) j["character"] = *e.character;
    } else if constexpr (std::is_same_v<T, SustainedHitsRolled>) {
        j["batch"] = e.batch;  // 24.36 (D-104)
        j["x"] = e.x;
        j["rolls"] = e.rolls;
        j["sustained_hits"] = e.sustained_hits;
    } else if constexpr (std::is_same_v<T, AutomaticWoundsChosen>) {
        j["attacker"] = e.attacker;  // 24.23 (D-104)
        j["batch"] = e.batch;
        j["automatic"] = e.automatic;
        j["critical_hits"] = e.critical_hits;
    } else if constexpr (std::is_same_v<T, MeleeAttacksRolled>) {
        j["unit"] = e.unit;  // 04.02 (D-104)
        j["rolls"] = e.rolls;
    } else if constexpr (std::is_same_v<T, DevastatingWoundsInflicted>) {
        j["attacker"] = e.attacker;  // 24.10 (D-101)
        j["target"] = e.target;
        j["result"] = e.result;
    } else if constexpr (std::is_same_v<T, FeelNoPainRolled>) {
        j["unit"] = e.unit;  // 24.12 (D-106)
        if (e.model) j["model"] = *e.model;
        j["x"] = e.x;
        j["dice"] = e.dice;
    } else if constexpr (std::is_same_v<T, DeadlyDemiseRolled>) {
        j["unit"] = e.unit;  // 24.08 (D-106)
        j["model"] = e.model;
        j["roll"] = e.roll;
        j["units"] = e.units;
    } else if constexpr (std::is_same_v<T, DeadlyDemiseSelected>) {
        j["unit"] = e.unit;  // 24.02 (D-106)
        j["model"] = e.model;
        j["x"] = e.x;
    } else if constexpr (std::is_same_v<T, DeadlyDemiseWoundsRolled>) {
        j["unit"] = e.unit;  // 24.08 (D-106)
        j["model"] = e.model;
        j["x"] = e.x;
        j["units"] = e.units;
        j["rolls"] = e.rolls;
    } else if constexpr (std::is_same_v<T, DeadlyDemiseNotResolved>) {
        j["unit"] = e.unit;  // D-106
        j["model"] = e.model;
        j["units"] = e.units;
    } else if constexpr (std::is_same_v<T, UnreadableAbility>) {
        j["unit"] = e.unit;  // D-106
        j["text"] = e.text;
        j["rule"] = e.rule;
    } else if constexpr (std::is_same_v<T, AttachedPartDestroyed>) {
        j["unit"] = e.unit;  // D-109
        j["name"] = e.name;
        j["bodyguard"] = e.bodyguard;
    } else if constexpr (std::is_same_v<T, ActionStarted> || std::is_same_v<T, ActionCompleted>) {
        j["unit"] = e.unit;  // D-110 (16.01)
        j["action"] = e.action;
        j["name"] = e.name;
    } else if constexpr (std::is_same_v<T, ActionNotCompleted>) {
        j["unit"] = e.unit;  // D-110 (16.01, 01.07)
        j["action"] = e.action;
        j["name"] = e.name;
        j["reason"] = e.reason;
    } else if constexpr (std::is_same_v<T, ObjectiveSecured>) {
        j["objective"] = e.objective;  // D-111 (14.03)
        j["name"] = e.name;
        j["side"] = e.side;
        j["unit"] = e.unit;
        j["secure_rule"] = e.rule;  // "rule" is the event's rule number
        j["rule_name"] = e.rule_name;
    } else if constexpr (std::is_same_v<T, SecuredObjectiveLost>) {
        j["objective"] = e.objective;  // D-111 (14.03)
        j["name"] = e.name;
        j["side"] = e.side;
        j["levels"] = e.levels;
    } else {
        static_assert(sizeof(T) == 0, "unhandled event");
    }
}

}  // namespace

void to_json(Json& j, const GameEvent& v) {
    j = Json{{"kind", std::string(event_name(v))}, {"rule", std::string(event_rule(v))}};
    std::visit(
        [&j](const auto& e) {
            using T = std::decay_t<decltype(e)>;
            if constexpr (std::is_same_v<T, BattleRoundStarted> || std::is_same_v<T, BattleRoundEnded>) {
                j["round"] = e.round;
            } else if constexpr (std::is_same_v<T, TurnStarted> || std::is_same_v<T, TurnEnded>) {
                j["round"] = e.round;
                j["side"] = e.side;
            } else if constexpr (std::is_same_v<T, PhaseStarted> || std::is_same_v<T, PhaseEnded>) {
                j["phase"] = e.phase;
                j["side"] = e.side;
            } else if constexpr (std::is_same_v<T, UnitRemainedStationary>) {
                j["unit"] = e.unit;
                if (e.in_reserves) j["in_reserves"] = true;  // D-112: omitted when false
                if (e.embarked) j["embarked"] = true;        // D-113: omitted when false
            } else if constexpr (std::is_same_v<T, UnitDestroyed>) {
                j["unit"] = e.unit;
            } else if constexpr (std::is_same_v<T, MoveStarted>) {
                j["unit"] = e.unit;
                j["move_type"] = e.move_type;
                put_opt(j, "mode", e.mode);
            } else if constexpr (std::is_same_v<T, AdvanceRolled>) {
                j["unit"] = e.unit;
                j["roll"] = e.roll;
                j["reused"] = e.reused;
            } else if constexpr (std::is_same_v<T, HazardRollsMade>) {
                j["unit"] = e.unit;
                j["rolls"] = e.rolls;
            } else if constexpr (std::is_same_v<T, MortalWoundsInflicted>) {
                j["unit"] = e.unit;
                j["result"] = e.result;
            } else if constexpr (std::is_same_v<T, ModelMoveProposed>) {
                j["unit"] = e.unit;
                j["model"] = e.model;
                j["path"] = e.path;
                j["distance_mm"] = e.distance_mm;
                if (!e.facings.empty()) j["facings"] = e.facings;  // D-074: omitted when the path turns nowhere
            } else if constexpr (std::is_same_v<T, UnitMoveCommitted>) {
                j["unit"] = e.unit;
                j["move_type"] = e.move_type;
            } else if constexpr (std::is_same_v<T, UnitMoveReverted>) {
                j["unit"] = e.unit;
                j["reasons"] = e.reasons;
            } else if constexpr (std::is_same_v<T, BattleShockRolled>) {
                j["unit"] = e.unit;
                j["roll"] = e.roll;
            } else if constexpr (std::is_same_v<T, ShootingStarted>) {
                j["unit"] = e.unit;
                j["type"] = e.type;
                j["selections"] = e.selections;
            } else if constexpr (std::is_same_v<T, ChargeDeclared>) {
                j["unit"] = e.unit;
            } else if constexpr (std::is_same_v<T, ChargeRolled>) {
                j["unit"] = e.unit;
                j["roll"] = e.roll;
                j["eligible_targets"] = e.eligible_targets;
                if (e.capped) j["capped"] = *e.capped;  // D-097 (15.11 Into the Fray): omitted when not capped
                if (e.skies_distance) j["skies_distance"] = *e.skies_distance;  // D-115 (21.03): omitted when absent
            } else if constexpr (std::is_same_v<T, ChargeTargetsSelected>) {
                j["unit"] = e.unit;
                j["targets"] = e.targets;
            } else if constexpr (std::is_same_v<T, ChargeResolved>) {
                j["unit"] = e.unit;
                j["charge_move_made"] = e.charge_move_made;
                j["reason"] = e.reason;
            } else if constexpr (std::is_same_v<T, PileInStarted>) {
                j["unit"] = e.unit;
                j["targets"] = e.targets;
            } else if constexpr (std::is_same_v<T, UnitSelectedToFight>) {
                j["unit"] = e.unit;
                j["type"] = e.type;
                j["forced"] = e.forced;
            } else if constexpr (std::is_same_v<T, FightPassed>) {
                j["side"] = e.side;
            } else if constexpr (std::is_same_v<T, MeleeAttacksDeclared>) {
                j["unit"] = e.unit;
                j["selections"] = e.selections;
            } else if constexpr (std::is_same_v<T, FightStepEnded>) {
                j["reason"] = e.reason;
            } else if constexpr (std::is_same_v<T, ConsolidationStarted>) {
                j["unit"] = e.unit;
                j["mode"] = e.mode;
                j["targets"] = e.targets;
                if (e.objective) j["objective"] = *e.objective;  // M90 (D-091): omitted when empty
                if (!e.objective_name.empty()) j["objective_name"] = e.objective_name;
            } else if constexpr (std::is_same_v<T, UnitsForcedToFight>) {
                j["units"] = e.units;
            } else if constexpr (std::is_same_v<T, CommandPointGained>) {
                j["side"] = e.side;
                j["total"] = e.total;
            } else if constexpr (std::is_same_v<T, BattleShockEnded>) {
                j["unit"] = e.unit;
            } else if constexpr (std::is_same_v<T, ModelRemovedForCoherency>) {
                j["unit"] = e.unit;
                j["model"] = e.model;
            } else if constexpr (std::is_same_v<T, AttackBatchesGathered>) {
                j["attacker"] = e.attacker;
                j["batches"] = e.batches;
                j["context"] = e.context;
            } else if constexpr (std::is_same_v<T, AttackBatchSelected>) {
                j["attacker"] = e.attacker;
                j["batch"] = e.batch;
                j["target"] = e.target;
                j["attack_dice"] = e.attack_dice;
            } else if constexpr (std::is_same_v<T, HitRollsMade> || std::is_same_v<T, WoundRollsMade>) {
                j["batch"] = e.batch;
                j["rolls"] = e.rolls;
            } else if constexpr (std::is_same_v<T, AllocationOrderDeclared>) {
                j["target"] = e.target;
                j["groups"] = e.groups;
            } else if constexpr (std::is_same_v<T, SaveRollsMade>) {
                j["target"] = e.target;
                j["rolls"] = e.rolls;
            } else if constexpr (std::is_same_v<T, SavesResolved>) {
                j["target"] = e.target;
                j["result"] = e.result;
            } else if constexpr (std::is_same_v<T, ModelDestroyed>) {
                j["unit"] = e.unit;
                j["model"] = e.model;
            } else if constexpr (std::is_same_v<T, AttacksLost>) {
                j["target"] = e.target;
                j["batch"] = e.batch;
                j["attack_dice"] = e.attack_dice;
                if (!e.random_attacks.empty()) j["random_attacks"] = e.random_attacks;  // D-069: omitted when empty
            } else if constexpr (std::is_same_v<T, GameOver>) {
                put_opt(j, "winner", e.winner);
                j["reason"] = e.reason;
                if (e.points) j["points"] = *e.points;  // D-076: omitted unless the game was decided on points
                if (e.vp) j["vp"] = *e.vp;              // D-084: omitted unless the game was decided on the mission
            } else if constexpr (std::is_same_v<T, WoundRollsRerolled>) {
                j["batch"] = e.batch;  // 24.38 (D-072)
                j["rerolls"] = e.rerolls;
                j["rolls"] = e.rolls;
            } else if constexpr (std::is_same_v<T, AttackDiceRolled>) {
                j["batch"] = e.batch;  // 04.03 (D-069)
                j["rolls"] = e.rolls;
                j["attack_dice"] = e.attack_dice;
            } else if constexpr (std::is_same_v<T, DeploymentStarted> || std::is_same_v<T, PreBattleStarted>) {
                j["first"] = e.first;  // D-081, D-108
            } else if constexpr (std::is_same_v<T, UnitSetUp> || std::is_same_v<T, UnitNotSetUp> ||
                                 std::is_same_v<T, ScoutMoveSkipped> || std::is_same_v<T, ScoutsSetUp> ||
                                 std::is_same_v<T, ReservesDestroyed> || std::is_same_v<T, AircraftPlacedInReserves>) {
                j["unit"] = e.unit;  // 03.02 / D-081; D-108; D-112; D-116
                j["side"] = e.side;
                if constexpr (std::is_same_v<T, ReservesDestroyed>) {
                    if (e.final_turn) j["final_turn"] = true;  // D-116: app 20.01.02, omitted when false
                }
            } else if constexpr (std::is_same_v<T, UnitArrived>) {
                j["unit"] = e.unit;  // D-112 (20.04)
                j["side"] = e.side;
                if (e.deep_strike) j["deep_strike"] = true;  // 24.09
            } else if constexpr (std::is_same_v<T, UnitEmbarked>) {
                j["unit"] = e.unit;  // D-113 (18.02)
                j["transport"] = e.transport;
                j["side"] = e.side;
            } else if constexpr (std::is_same_v<T, DisembarkStarted>) {
                j["unit"] = e.unit;  // D-113 (18.04, 18.05)
                j["transport"] = e.transport;
                j["mode"] = e.mode;
            } else if constexpr (std::is_same_v<T, UnitDisembarked>) {
                j["unit"] = e.unit;  // D-113 (18.04, 18.05)
                j["transport"] = e.transport;
                j["mode"] = e.mode;
                j["side"] = e.side;
                if (!e.destroyed.empty()) j["destroyed"] = e.destroyed;
                if (e.battle_shocked) j["battle_shocked"] = true;
            } else if constexpr (std::is_same_v<T, DisembarkCancelled>) {
                j["unit"] = e.unit;  // D-113 (03.02)
                j["transport"] = e.transport;
            } else if constexpr (std::is_same_v<T, FiringDeckWeapons>) {
                j["transport"] = e.transport;  // D-113 (24.14)
                j["models"] = e.models;
                j["weapons"] = e.weapons;
                j["first_index"] = e.first_index;
                j["units"] = e.units;
            } else if constexpr (std::is_same_v<T, EpicChallengeAccepted>) {
                j["unit"] = e.unit;  // D-114 (15.03)
                j["model"] = e.model;
            } else if constexpr (std::is_same_v<T, SmokescreenDeployed>) {
                j["unit"] = e.unit;  // D-114 (15.10)
            } else if constexpr (std::is_same_v<T, MobileDeclared>) {
                j["unit"] = e.unit;  // D-117 (24.35)
                j["move_type"] = e.move_type;
                j["gain"] = e.gain;
            } else if constexpr (std::is_same_v<T, MobileRolled>) {
                j["unit"] = e.unit;  // D-117 (24.35)
                j["roll"] = e.roll;
                j["battle_shocked"] = e.battle_shocked;
                if (!e.rule.empty()) j["name"] = e.rule;  // D-166: a record's terrain roll
            } else if constexpr (std::is_same_v<T, TagAdded>) {
                j["tag"] = e.tag;  // D-121
            } else if constexpr (std::is_same_v<T, TagRemoved>) {
                j["tag"] = e.tag;  // D-121
                if (e.expired) j["expired"] = true;  // omitted when false
            } else if constexpr (std::is_same_v<T, OperationMarkerPlaced> || std::is_same_v<T, OperationMarkerRemoved>) {
                j["marker"] = e.marker;  // D-121
            } else if constexpr (std::is_same_v<T, MissionVpScored>) {
                j["side"] = e.side;  // D-123
                j["card"] = e.card;
                j["card_name"] = e.card_name;
                j["block"] = e.block;
                j["row"] = e.row;
                j["count"] = e.count;
                j["vp"] = e.vp;
                if (e.ignored != 0) j["ignored"] = e.ignored;  // omitted when 0
                j["total"] = e.total;
            } else if constexpr (std::is_same_v<T, CardItemsSelected>) {
                j["side"] = e.side;  // D-124
                j["card"] = e.card;
                j["card_name"] = e.card_name;
                j["card_rule"] = e.rule;  // "rule" is the event's rule number
                if (e.unit) j["unit"] = *e.unit;  // omitted when absent
                j["items"] = e.items;
            } else if constexpr (std::is_same_v<T, RollOffRolled>) {
                j["purpose"] = std::string(roll_off_purpose_name(e.purpose));  // D-128
                j["side"] = e.side;
                j["roll"] = e.roll;
            } else if constexpr (std::is_same_v<T, RollOffResolved>) {
                j["purpose"] = std::string(roll_off_purpose_name(e.purpose));  // D-128
                j["rolls"] = e.rolls;
                if (e.winner) j["winner"] = *e.winner;  // omitted on a tie
            } else {
                later_event_to_json(j, e);
            }
        },
        v);
}

namespace {

// The second half of the events (MSVC refuses an if-else chain nested more than 128 deep, C1061): false for a kind
// it doesn't read.
bool later_event_from_json(const Json& j, const std::string& kind, GameEvent& v) {
    if (kind == "DeadlyDemiseNotResolved") {
        v = DeadlyDemiseNotResolved{j.at("unit").get<UnitId>(), j.at("model").get<ModelId>(),
                                    j.at("units").get<std::vector<UnitId>>()};  // D-106
    } else if (kind == "UnreadableAbility") {
        v = UnreadableAbility{j.at("unit").get<UnitId>(), j.at("text").get<std::string>(),
                              j.at("rule").get<std::string>()};  // D-106
    } else if (kind == "PreBattleStarted") {
        v = PreBattleStarted{j.at("first").get<Side>()};  // D-108
    } else if (kind == "ScoutMoveSkipped") {
        v = ScoutMoveSkipped{j.at("unit").get<UnitId>(), j.at("side").get<Side>()};  // D-108
    } else if (kind == "AttachedPartDestroyed") {
        v = AttachedPartDestroyed{j.at("unit").get<UnitId>(), j.at("name").get<std::string>(),
                                  j.at("bodyguard").get<bool>()};  // D-109
    } else if (kind == "ActionStarted") {
        v = ActionStarted{j.at("unit").get<UnitId>(), j.at("action").get<std::size_t>(), j.at("name").get<std::string>()};  // D-110
    } else if (kind == "ActionCompleted") {
        v = ActionCompleted{j.at("unit").get<UnitId>(), j.at("action").get<std::size_t>(),
                            j.at("name").get<std::string>()};  // D-110
    } else if (kind == "ActionNotCompleted") {
        v = ActionNotCompleted{j.at("unit").get<UnitId>(), j.at("action").get<std::size_t>(),
                               j.at("name").get<std::string>(), j.at("reason").get<std::string>()};  // D-110
    } else if (kind == "ObjectiveSecured") {
        v = ObjectiveSecured{j.at("objective").get<std::size_t>(), j.at("name").get<std::string>(),
                             j.at("side").get<Side>(),             j.at("unit").get<UnitId>(),
                             j.at("secure_rule").get<std::size_t>(), j.at("rule_name").get<std::string>()};  // D-111
    } else if (kind == "SecuredObjectiveLost") {
        v = SecuredObjectiveLost{j.at("objective").get<std::size_t>(), j.at("name").get<std::string>(),
                                 j.at("side").get<Side>(), j.at("levels").get<std::array<int, 2>>()};  // D-111
    } else if (kind == "UnitArrived") {
        v = UnitArrived{j.at("unit").get<UnitId>(), j.at("side").get<Side>(),
                        j.contains("deep_strike") && j.at("deep_strike").get<bool>()};  // D-112
    } else if (kind == "ScoutsSetUp") {
        v = ScoutsSetUp{j.at("unit").get<UnitId>(), j.at("side").get<Side>()};  // D-112
    } else if (kind == "ReservesDestroyed") {
        v = ReservesDestroyed{j.at("unit").get<UnitId>(), j.at("side").get<Side>(),
                              j.contains("final_turn") && j.at("final_turn").get<bool>()};  // D-112, D-116
    } else if (kind == "AircraftPlacedInReserves") {
        v = AircraftPlacedInReserves{j.at("unit").get<UnitId>(), j.at("side").get<Side>()};  // D-116
    } else if (kind == "UnitEmbarked") {
        v = UnitEmbarked{j.at("unit").get<UnitId>(), j.at("transport").get<UnitId>(), j.at("side").get<Side>()};  // D-113
    } else if (kind == "DisembarkStarted") {
        v = DisembarkStarted{j.at("unit").get<UnitId>(), j.at("transport").get<UnitId>(),
                             j.at("mode").get<DisembarkMode>()};  // D-113
    } else if (kind == "UnitDisembarked") {
        UnitDisembarked e{j.at("unit").get<UnitId>(), j.at("transport").get<UnitId>(), j.at("mode").get<DisembarkMode>(),
                          j.at("side").get<Side>()};  // D-113
        if (j.contains("destroyed")) j.at("destroyed").get_to(e.destroyed);
        e.battle_shocked = j.contains("battle_shocked") && j.at("battle_shocked").get<bool>();
        v = std::move(e);
    } else if (kind == "DisembarkCancelled") {
        v = DisembarkCancelled{j.at("unit").get<UnitId>(), j.at("transport").get<UnitId>()};  // D-113
    } else if (kind == "FiringDeckWeapons") {
        v = FiringDeckWeapons{j.at("transport").get<UnitId>(), j.at("models").get<std::vector<ModelId>>(),
                              j.at("weapons").get<std::vector<std::string>>(), j.at("first_index").get<std::size_t>(),
                              j.at("units").get<std::vector<UnitId>>()};  // D-113
    } else if (kind == "EpicChallengeAccepted") {
        v = EpicChallengeAccepted{j.at("unit").get<UnitId>(), j.at("model").get<ModelId>()};  // D-114
    } else if (kind == "SmokescreenDeployed") {
        v = SmokescreenDeployed{j.at("unit").get<UnitId>()};  // D-114
    } else if (kind == "MobileDeclared") {
        v = MobileDeclared{j.at("unit").get<UnitId>(), j.at("move_type").get<MoveType>(), j.at("gain").get<bool>()};  // D-117
    } else if (kind == "MobileRolled") {
        v = MobileRolled{j.at("unit").get<UnitId>(), j.at("roll").get<int>(), j.at("battle_shocked").get<bool>(),
                         j.value("name", std::string{})};  // D-117; D-166: a record's
    } else if (kind == "TagAdded") {
        v = TagAdded{j.at("tag").get<MissionTag>()};  // D-121
    } else if (kind == "TagRemoved") {
        v = TagRemoved{j.at("tag").get<MissionTag>(), j.contains("expired") && j.at("expired").get<bool>()};  // D-121
    } else if (kind == "OperationMarkerPlaced") {
        v = OperationMarkerPlaced{j.at("marker").get<OperationMarker>()};  // D-121
    } else if (kind == "OperationMarkerRemoved") {
        v = OperationMarkerRemoved{j.at("marker").get<OperationMarker>()};  // D-121
    } else if (kind == "MissionVpScored") {
        v = MissionVpScored{j.at("side").get<Side>(),      j.at("card").get<std::size_t>(),
                            j.at("card_name").get<std::string>(), j.at("block").get<std::size_t>(),
                            j.at("row").get<std::size_t>(), j.at("count").get<int>(),
                            j.at("vp").get<int>(),          j.value("ignored", 0),
                            j.at("total").get<int>()};  // D-123
    } else if (kind == "CardItemsSelected") {
        CardItemsSelected c{j.at("side").get<Side>(), j.at("card").get<std::size_t>(),
                            j.at("card_name").get<std::string>(), j.at("card_rule").get<std::size_t>(), std::nullopt,
                            j.at("items").get<std::vector<std::uint32_t>>()};  // D-124
        if (j.contains("unit")) c.unit = j.at("unit").get<UnitId>();
        v = c;
    } else if (kind == "RollOffRolled" || kind == "RollOffResolved") {  // D-128
        const std::optional<RollOffPurpose> purpose = roll_off_purpose_from_name(j.at("purpose").get<std::string>());
        if (!purpose) throw DataError("event JSON: D-128: unknown roll-off purpose " + j.at("purpose").dump());
        if (kind == "RollOffRolled") {
            v = RollOffRolled{*purpose, j.at("side").get<Side>(), j.at("roll").get<int>()};
        } else {
            RollOffResolved r{*purpose, j.at("rolls").get<std::array<int, 2>>(), std::nullopt};
            if (j.contains("winner")) r.winner = j.at("winner").get<Side>();
            v = r;
        }
    } else if (kind == "AttackerChosen") {
        v = AttackerChosen{j.at("chooser").get<Side>(), j.at("attacker").get<Side>()};  // D-128
    } else if (kind == "SecondaryMissionsChosen") {
        v = SecondaryMissionsChosen{j.at("side").get<Side>()};  // D-129
    } else if (kind == "SecondaryMissionsRevealed") {
        SecondaryMissionsRevealed r;  // D-129
        const Json& modes = j.at("modes");
        if (!modes.is_array() || modes.size() != 2) throw DataError("event JSON: D-129: two modes");
        for (std::size_t i = 0; i < 2; ++i) {
            const std::optional<SecondaryMode> m = secondary_mode_from_name(modes.at(i).get<std::string>());
            if (!m) throw DataError("event JSON: D-129: unknown secondary mission mode " + modes.at(i).dump());
            r.modes[i] = *m;
        }
        r.fixed = j.at("fixed").get<std::array<std::vector<std::string>, 2>>();
        v = r;
    } else if (kind == "SecondaryMissionDrawn") {
        v = SecondaryMissionDrawn{j.at("side").get<Side>(), j.at("card").get<std::string>()};  // D-129
    } else if (kind == "SecondaryMissionDiscarded") {
        const std::optional<SecondaryDiscard> why = secondary_discard_from_name(j.at("why").get<std::string>());
        if (!why) throw DataError("event JSON: D-129: unknown reason " + j.at("why").dump());
        v = SecondaryMissionDiscarded{j.at("side").get<Side>(), j.at("card").get<std::string>(), *why,
                                      j.at("cp").get<int>()};
    } else if (kind == "SecondaryMissionAchieved") {
        v = SecondaryMissionAchieved{j.at("side").get<Side>(), j.at("card").get<std::string>(),
                                     j.at("vp").get<int>()};  // D-129
    } else if (kind == "RollChangedByRule") {
        RollChangedByRule c;  // D-149
        j.at("roll").get_to(c.roll);
        j.at("unit").get_to(c.unit);
        j.at("rules").get_to(c.rules);
        j.at("dice").get_to(c.dice);
        j.at("before").get_to(c.before);
        j.at("after").get_to(c.after);
        if (const auto it = j.find("set_to"); it != j.end()) c.set_to = it->get<int>();
        c.result = rerolled_roll_from_json(j, "RollChangedByRule result");
        v = std::move(c);
    } else if (kind == "RuleUsed") {
        RuleUsed r{j.at("name").get<std::string>(), j.at("side").get<Side>(), std::nullopt};  // D-150
        if (const auto it = j.find("unit"); it != j.end()) r.unit = it->get<UnitId>();
        v = std::move(r);
    } else if (kind == "RuleOptionChosen") {
        RuleOptionChosen r{j.at("name").get<std::string>(), j.at("side").get<Side>(), std::nullopt,
                           j.at("option").get<std::uint32_t>(), j.value("label", std::string())};  // D-150
        if (const auto it = j.find("unit"); it != j.end()) r.unit = it->get<UnitId>();
        v = std::move(r);
    } else if (kind == "RuleUnitsSelected") {
        v = RuleUnitsSelected{j.at("name").get<std::string>(), j.at("side").get<Side>(), j.value("as", std::string()),
                              j.at("units").get<std::vector<UnitId>>()};  // D-150
    } else if (kind == "RuleTestTaken") {
        v = RuleTestTaken{j.at("name").get<std::string>(), j.at("unit").get<UnitId>(), j.value("battle_shock", false),
                          j.at("roll").get<LeadershipRoll>(), j.value("becomes_battle_shocked", false)};  // D-150
    } else if (kind == "RuleDiceRolled") {
        RuleDiceRolled r{j.at("name").get<std::string>(), j.at("side").get<Side>(), std::nullopt,
                         j.at("dice").get<std::vector<int>>(), j.value("mortal_wounds", 0), j.value("on", 0),
                         j.value("success", false)};  // D-150
        if (const auto it = j.find("unit"); it != j.end()) r.unit = it->get<UnitId>();
        if (const auto it = j.find("row"); it != j.end()) r.row = it->get<std::uint32_t>();  // D-151
        r.heal = j.value("heal", 0);
        r.return_models = j.value("return_models", false);
        r.move_in = j.value("move_in", 0);  // D-152
        r.modifier = j.value("modifier", 0);  // D-164
        v = std::move(r);
    } else if (kind == "ModelHealed") {
        v = ModelHealed{j.at("name").get<std::string>(), j.at("unit").get<UnitId>(), j.at("model").get<ModelId>(),
                        j.at("wounds_remaining").get<int>()};  // D-151
    } else if (kind == "FightOnDeathRolled") {
        v = FightOnDeathRolled{j.at("name").get<std::string>(), j.at("unit").get<UnitId>(), j.at("model").get<ModelId>(),
                               j.at("roll").get<int>(), j.at("on").get<int>(), j.value("stays", false)};  // D-153
    } else if (kind == "FightingDeadRemoved") {
        v = FightingDeadRemoved{j.at("unit").get<UnitId>(), j.at("model").get<ModelId>()};  // D-153
    } else if (kind == "UnitPlacedInReserves") {
        v = UnitPlacedInReserves{j.at("unit").get<UnitId>(), j.at("side").get<Side>(), j.at("name").get<std::string>()};  // D-166
    } else if (kind == "UnitAddedToArmy") {  // D-175
        v = UnitAddedToArmy{j.at("name").get<std::string>(), j.at("unit").get<UnitId>(), j.at("side").get<Side>(),
                            j.value("reserves", false)};
    } else if (kind == "UnitSetUpByRule") {
        v = UnitSetUpByRule{j.at("name").get<std::string>(), j.at("unit").get<UnitId>(), j.at("side").get<Side>()};
    } else if (kind == "MarkerChanged") {
        MarkerChanged e{j.at("name").get<std::string>(), j.at("side").get<Side>(), j.at("marker").get<std::string>(),
                        j.at("position").get<Position>(), j.value("removed", false)};
        if (const auto it = j.find("by"); it != j.end()) e.by = it->get<UnitId>();
        v = e;
    } else if (kind == "ModelAdded") {
        v = ModelAdded{j.at("name").get<std::string>(), j.at("unit").get<UnitId>(), j.at("model").get<ModelId>(),
                       j.at("type").get<std::string>(), j.at("position").get<Position>()};
    } else if (kind == "ModelSetBackUp") {
        ModelSetBackUp e{j.at("name").get<std::string>(), j.at("unit").get<UnitId>(), j.at("model").get<ModelId>(),
                         j.at("roll").get<int>(), j.at("on").get<int>(), j.value("set_up", false), Position{}};
        if (e.set_up) e.position = j.at("position").get<Position>();
        v = e;
    } else if (kind == "DatasheetChanged") {
        v = DatasheetChanged{j.at("name").get<std::string>(), j.at("unit").get<UnitId>(), j.at("from").get<std::string>(),
                             j.at("to").get<std::string>()};
    } else if (kind == "ArrivalDenied") {
        v = ArrivalDenied{j.at("name").get<std::string>(), j.at("unit").get<UnitId>(), j.at("side").get<Side>()};
    } else if (kind == "AttacksDropped") {
        v = AttacksDropped{j.at("name").get<std::string>(), j.at("attacker").get<UnitId>(), j.at("target").get<UnitId>()};
    } else if (kind == "AbilitiesCopied") {
        AbilitiesCopied e{j.at("name").get<std::string>(), j.at("unit").get<UnitId>(), j.at("model").get<ModelId>()};
        if (const auto it = j.find("from"); it != j.end()) e.from = it->get<ModelId>();
        e.restored = j.value("restored", false);
        v = e;
    } else if (kind == "LeaderAttached") {
        v = LeaderAttached{j.at("name").get<std::string>(), j.at("leader").get<UnitId>(), j.at("bodyguard").get<UnitId>()};
    } else if (kind == "DoctrineActive") {
        v = DoctrineActive{j.at("name").get<std::string>(), j.at("side").get<Side>(), j.at("unit").get<UnitId>(),
                           j.at("doctrine").get<std::string>(), j.value("in_addition", false)};  // D-180
    } else if (kind == "ObjectiveStateChanged") {
        v = ObjectiveStateChanged{j.at("name").get<std::string>(), j.at("side").get<Side>(),
                                  j.at("objective").get<std::size_t>(), j.at("objective_name").get<std::string>(),
                                  j.at("state").get<std::string>(), j.value("ended", false)};  // D-187
    } else if (kind == "OathDetermined") {
        v = OathDetermined{j.at("name").get<std::string>(), j.at("side").get<Side>(), j.at("deed").get<std::string>(),
                           j.at("quality").get<std::string>(), j.value("random", false),
                           j.value("additional", false)};  // D-252
    } else if (kind == "OathTargetSelected") {
        v = OathTargetSelected{j.at("name").get<std::string>(), j.at("side").get<Side>(), j.at("unit").get<UnitId>(),
                               j.at("model").get<ModelId>()};  // D-252
    } else if (kind == "OathFulfilled") {
        v = OathFulfilled{j.at("name").get<std::string>(), j.at("side").get<Side>(), j.at("deed").get<std::string>(),
                          j.at("cp").get<int>()};  // D-252
    } else if (kind == "ChargeTargetsCleared") {
        v = ChargeTargetsCleared{j.at("name").get<std::string>(), j.at("unit").get<UnitId>(),
                                 j.at("side").get<Side>()};  // D-199
    } else if (kind == "UnitRedeployed") {
        v = UnitRedeployed{j.at("unit").get<UnitId>(), j.at("side").get<Side>(), j.value("reserves", false),
                           j.value("returned", false)};  // D-152
    } else if (kind == "ModelReturned") {
        v = ModelReturned{j.at("name").get<std::string>(), j.at("unit").get<UnitId>(), j.at("model").get<ModelId>(),
                          j.at("position").get<Position>(), j.value("facing_deg", 0.0f),
                          j.at("wounds_remaining").get<int>(), j.value("revived", false)};  // D-151
    } else if (kind == "TakeToTheSkiesDeclared") {
        v = TakeToTheSkiesDeclared{j.at("unit").get<UnitId>(), j.at("move_type").get<MoveType>(),
                                   j.at("take").get<bool>(), j.contains("hover") && j.at("hover").get<bool>()};  // D-115
    } else if (kind == "SurgeMoveTriggered") {
        v = SurgeMoveTriggered{j.at("unit").get<UnitId>(), j.at("surge_rule").get<std::size_t>(),
                               j.at("rule_name").get<std::string>(), j.at("attacker").get<UnitId>()};  // D-115
    } else if (kind == "SurgeMoveNotAllowed") {
        v = SurgeMoveNotAllowed{j.at("unit").get<UnitId>(), j.at("reason").get<std::string>()};  // D-115
    } else if (kind == "SurgeMoveDeclined") {
        v = SurgeMoveDeclined{j.at("unit").get<UnitId>()};  // D-115
    } else if (kind == "SurgeMoveStarted") {
        v = SurgeMoveStarted{j.at("unit").get<UnitId>(), j.at("target").get<UnitId>(),
                             j.value("instead", false)};  // D-115; M174b (D-189)
    } else if (kind == "SurgeRolled") {
        v = SurgeRolled{j.at("unit").get<UnitId>(), j.at("expression").get<std::string>(),
                        j.at("faces").get<std::vector<int>>(), j.at("distance_in").get<int>(),
                        j.contains("reused") && j.at("reused").get<bool>()};  // D-115
    } else {
        return false;
    }
    return true;
}

}  // namespace

void from_json(const Json& j, GameEvent& v) {
    const auto kind = j.at("kind").get<std::string>();
    if (kind == "BattleRoundStarted") {
        v = BattleRoundStarted{j.at("round").get<int>()};
    } else if (kind == "BattleRoundEnded") {
        v = BattleRoundEnded{j.at("round").get<int>()};
    } else if (kind == "TurnStarted") {
        v = TurnStarted{j.at("round").get<int>(), j.at("side").get<Side>()};
    } else if (kind == "TurnEnded") {
        v = TurnEnded{j.at("round").get<int>(), j.at("side").get<Side>()};
    } else if (kind == "PhaseStarted") {
        v = PhaseStarted{j.at("phase").get<Phase>(), j.at("side").get<Side>()};
    } else if (kind == "PhaseEnded") {
        v = PhaseEnded{j.at("phase").get<Phase>(), j.at("side").get<Side>()};
    } else if (kind == "UnitRemainedStationary") {
        v = UnitRemainedStationary{j.at("unit").get<UnitId>(),
                                   j.contains("in_reserves") && j.at("in_reserves").get<bool>(),  // D-112
                                   j.contains("embarked") && j.at("embarked").get<bool>()};  // D-113
    } else if (kind == "MoveStarted") {
        MoveStarted m{j.at("unit").get<UnitId>(), j.at("move_type").get<MoveType>(), std::nullopt};
        get_opt(j, "mode", m.mode);
        v = m;
    } else if (kind == "AdvanceRolled") {
        v = AdvanceRolled{j.at("unit").get<UnitId>(), j.at("roll").get<int>(), j.at("reused").get<bool>()};
    } else if (kind == "HazardRollsMade") {
        v = HazardRollsMade{j.at("unit").get<UnitId>(), j.at("rolls").get<HazardRolls>()};
    } else if (kind == "MortalWoundsInflicted") {
        v = MortalWoundsInflicted{j.at("unit").get<UnitId>(), j.at("result").get<MortalWoundsResult>()};
    } else if (kind == "ModelMoveProposed") {
        ModelMoveProposed e{j.at("unit").get<UnitId>(), j.at("model").get<ModelId>(),
                            j.at("path").get<std::vector<Position>>(), j.at("distance_mm").get<float>(), {}};
        if (j.contains("facings")) j.at("facings").get_to(e.facings);  // D-074
        v = std::move(e);
    } else if (kind == "UnitMoveCommitted") {
        v = UnitMoveCommitted{j.at("unit").get<UnitId>(), j.at("move_type").get<MoveType>()};
    } else if (kind == "UnitMoveReverted") {
        v = UnitMoveReverted{j.at("unit").get<UnitId>(), j.at("reasons").get<std::vector<std::string>>()};
    } else if (kind == "BattleShockRolled") {
        v = BattleShockRolled{j.at("unit").get<UnitId>(), j.at("roll").get<BattleShockRoll>()};
    } else if (kind == "ShootingStarted") {
        v = ShootingStarted{j.at("unit").get<UnitId>(), j.at("type").get<ShootingType>(),
                            j.at("selections").get<std::vector<WeaponSelection>>()};
    } else if (kind == "ChargeDeclared") {
        v = ChargeDeclared{j.at("unit").get<UnitId>()};
    } else if (kind == "ChargeRolled") {
        ChargeRolled c{j.at("unit").get<UnitId>(), j.at("roll").get<TwoD6>(),
                       j.at("eligible_targets").get<std::vector<UnitId>>()};
        if (const auto it = j.find("capped"); it != j.end() && !it->is_null()) c.capped = it->get<int>();  // D-097
        if (const auto it = j.find("skies_distance"); it != j.end() && !it->is_null()) {
            c.skies_distance = it->get<int>();  // D-115
        }
        v = c;
    } else if (kind == "ChargeTargetsSelected") {
        v = ChargeTargetsSelected{j.at("unit").get<UnitId>(), j.at("targets").get<std::vector<UnitId>>()};
    } else if (kind == "ChargeResolved") {
        v = ChargeResolved{j.at("unit").get<UnitId>(), j.at("charge_move_made").get<bool>(),
                           j.at("reason").get<std::string>()};
    } else if (kind == "PileInStarted") {
        v = PileInStarted{j.at("unit").get<UnitId>(), j.at("targets").get<std::vector<UnitId>>()};
    } else if (kind == "UnitSelectedToFight") {
        v = UnitSelectedToFight{j.at("unit").get<UnitId>(), j.at("type").get<FightType>(), j.at("forced").get<bool>()};
    } else if (kind == "FightPassed") {
        v = FightPassed{j.at("side").get<Side>()};
    } else if (kind == "MeleeAttacksDeclared") {
        v = MeleeAttacksDeclared{j.at("unit").get<UnitId>(), j.at("selections").get<std::vector<WeaponSelection>>()};
    } else if (kind == "FightStepEnded") {
        v = FightStepEnded{j.at("reason").get<std::string>()};
    } else if (kind == "ConsolidationStarted") {
        ConsolidationStarted e{j.at("unit").get<UnitId>(), j.at("mode").get<ConsolidationMode>(),
                               j.at("targets").get<std::vector<UnitId>>()};
        if (j.contains("objective")) e.objective = j.at("objective").get<std::size_t>();
        if (j.contains("objective_name")) e.objective_name = j.at("objective_name").get<std::string>();
        v = e;
    } else if (kind == "UnitsForcedToFight") {
        v = UnitsForcedToFight{j.at("units").get<std::vector<UnitId>>()};
    } else if (kind == "CommandPointGained") {
        v = CommandPointGained{j.at("side").get<Side>(), j.at("total").get<int>()};
    } else if (kind == "BattleShockEnded") {
        v = BattleShockEnded{j.at("unit").get<UnitId>()};
    } else if (kind == "ModelRemovedForCoherency") {
        v = ModelRemovedForCoherency{j.at("unit").get<UnitId>(), j.at("model").get<ModelId>()};
    } else if (kind == "AttackBatchesGathered") {
        v = AttackBatchesGathered{j.at("attacker").get<UnitId>(), j.at("batches").get<std::vector<AttackBatch>>(),
                                  j.contains("context") ? j.at("context").get<AttackContext>() : AttackContext{}};
    } else if (kind == "AttackBatchSelected") {
        v = AttackBatchSelected{j.at("attacker").get<UnitId>(), j.at("batch").get<std::size_t>(),
                                j.at("target").get<UnitId>(), j.at("attack_dice").get<int>()};
    } else if (kind == "HitRollsMade") {
        v = HitRollsMade{j.at("batch").get<std::size_t>(), j.at("rolls").get<HitRolls>()};
    } else if (kind == "WoundRollsMade") {
        v = WoundRollsMade{j.at("batch").get<std::size_t>(), j.at("rolls").get<WoundRolls>()};
    } else if (kind == "AllocationOrderDeclared") {
        v = AllocationOrderDeclared{j.at("target").get<UnitId>(), j.at("groups").get<std::vector<AllocationGroup>>()};
    } else if (kind == "SaveRollsMade") {
        v = SaveRollsMade{j.at("target").get<UnitId>(), j.at("rolls").get<std::vector<int>>()};
    } else if (kind == "SavesResolved") {
        v = SavesResolved{j.at("target").get<UnitId>(), j.at("result").get<InflictDamageResult>()};
    } else if (kind == "ModelDestroyed") {
        v = ModelDestroyed{j.at("unit").get<UnitId>(), j.at("model").get<ModelId>()};
    } else if (kind == "UnitDestroyed") {
        v = UnitDestroyed{j.at("unit").get<UnitId>()};
    } else if (kind == "AttacksLost") {
        AttacksLost lost{j.at("target").get<UnitId>(), j.at("batch").get<std::size_t>(), j.at("attack_dice").get<int>(), {}};
        if (j.contains("random_attacks")) j.at("random_attacks").get_to(lost.random_attacks);  // D-069
        v = lost;
    } else if (kind == "GameOver") {
        GameOver g;
        get_opt(j, "winner", g.winner);
        j.at("reason").get_to(g.reason);
        if (j.contains("points")) g.points = j.at("points").get<PointsTally>();  // D-076
        if (j.contains("vp")) g.vp = j.at("vp").get<VpTally>();                  // D-084
        v = g;
    } else if (kind == "WoundRollsRerolled") {
        v = WoundRollsRerolled{j.at("batch").get<std::size_t>(), j.at("rerolls").get<std::vector<WoundReroll>>(),
                               j.at("rolls").get<WoundRolls>()};
    } else if (kind == "AttackDiceRolled") {
        v = AttackDiceRolled{j.at("batch").get<std::size_t>(), j.at("rolls").get<std::vector<AttackDiceRoll>>(),
                             j.at("attack_dice").get<int>()};
    } else if (kind == "DeploymentStarted") {
        v = DeploymentStarted{j.at("first").get<Side>()};
    } else if (kind == "UnitSetUp") {
        v = UnitSetUp{j.at("unit").get<UnitId>(), j.at("side").get<Side>()};
    } else if (kind == "UnitNotSetUp") {
        v = UnitNotSetUp{j.at("unit").get<UnitId>(), j.at("side").get<Side>()};
    } else if (kind == "ObjectiveControlChanged") {
        ObjectiveControlChanged c;
        j.at("objective").get_to(c.objective);
        j.at("name").get_to(c.name);
        get_opt(j, "controller", c.controller);
        j.at("levels").get_to(c.levels);
        v = c;
    } else if (kind == "VictoryPointsScored") {
        v = VictoryPointsScored{j.at("side").get<Side>(), j.at("objective").get<std::size_t>(),
                                j.at("name").get<std::string>(), j.at("vp").get<int>(), j.at("total").get<int>()};
    } else if (kind == "AttacksRetargeted") {
        v = AttacksRetargeted{j.at("attacker").get<UnitId>(), j.at("retargets").get<std::vector<AttackRetarget>>(),
                              j.at("selections").get<std::vector<WeaponSelection>>(), j.at("first_batch").get<std::size_t>(), j.at("batches").get<std::vector<AttackBatch>>()};
    } else if (kind == "DamageRolled") {
        v = DamageRolled{j.at("attacker").get<UnitId>(), j.at("target").get<UnitId>(), j.at("model").get<ModelId>(),
                         j.at("damage").get<DiceExpr>(), j.at("roll").get<CharacteristicRoll>()};  // D-096
    } else if (kind == "StratagemUsed") {
        StratagemUsed u{j.at("side").get<Side>(), j.at("stratagem").get<Stratagem>(), j.at("unit").get<UnitId>(),
                        j.at("cost").get<int>(), j.at("cp_left").get<int>()};  // D-096
        if (const auto it = j.find("mode"); it != j.end() && !it->is_null()) u.mode = it->get<StratagemMode>();  // D-097
        if (const auto it = j.find("name"); it != j.end()) u.name = it->get<std::string>();  // M149 (D-151)
        if (const auto it = j.find("also"); it != j.end()) u.also = it->get<std::vector<UnitId>>();
        if (const auto it = j.find("discount"); it != j.end()) u.discount = it->get<std::string>();
        v = u;
    } else if (kind == "DiceRerolled") {
        DiceRerolled d;  // D-096
        j.at("roll").get_to(d.roll);
        j.at("unit").get_to(d.unit);
        if (const auto it = j.find("die"); it != j.end() && !it->is_null()) d.die = it->get<std::size_t>();
        j.at("before").get_to(d.before);
        j.at("after").get_to(d.after);
        d.result = rerolled_roll_from_json(j, "DiceRerolled result");
        v = std::move(d);
    } else if (kind == "BattleShockPassedAutomatically") {
        v = BattleShockPassedAutomatically{j.at("unit").get<UnitId>()};  // D-096
    } else if (kind == "ModelAndEnemySelected") {
        v = ModelAndEnemySelected{j.at("stratagem").get<Stratagem>(), j.at("unit").get<UnitId>(),
                                  j.at("model").get<ModelId>(), j.at("enemy").get<UnitId>()};  // D-099
    } else if (kind == "StratagemDiceRolled") {
        v = StratagemDiceRolled{j.at("stratagem").get<Stratagem>(), j.at("unit").get<UnitId>(),
                                j.at("model").get<ModelId>(),       j.at("enemy").get<UnitId>(),
                                j.at("dice").get<std::vector<int>>(), j.at("enemy_mortal_wounds").get<int>(),
                                j.at("unit_mortal_wounds").get<int>()};  // D-099
    } else if (kind == "PrecisionGroupSelected") {
        PrecisionGroupSelected e{j.at("attacker").get<UnitId>(), j.at("target").get<UnitId>(), std::nullopt};  // D-103
        if (const auto it = j.find("character"); it != j.end() && !it->is_null()) e.character = it->get<ModelId>();
        v = e;
    } else if (kind == "SustainedHitsRolled") {
        v = SustainedHitsRolled{j.at("batch").get<std::size_t>(), j.at("x").get<DiceExpr>(),
                                j.at("rolls").get<std::vector<CharacteristicRoll>>(),
                                j.at("sustained_hits").get<int>()};  // D-104
    } else if (kind == "AutomaticWoundsChosen") {
        v = AutomaticWoundsChosen{j.at("attacker").get<UnitId>(), j.at("batch").get<std::size_t>(),
                                  j.at("automatic").get<int>(), j.at("critical_hits").get<int>()};  // D-104
    } else if (kind == "MeleeAttacksRolled") {
        v = MeleeAttacksRolled{j.at("unit").get<UnitId>(),
                               j.at("rolls").get<std::vector<MeleeRandomAttacks>>()};  // D-104
    } else if (kind == "DevastatingWoundsInflicted") {
        v = DevastatingWoundsInflicted{j.at("attacker").get<UnitId>(), j.at("target").get<UnitId>(),
                                       j.at("result").get<DevastatingWoundsResult>()};  // D-101
    } else if (kind == "FeelNoPainRolled") {
        FeelNoPainRolled e{j.at("unit").get<UnitId>(), std::nullopt, j.at("x").get<int>(),
                           j.at("dice").get<std::vector<int>>()};  // D-106
        if (const auto it = j.find("model"); it != j.end() && !it->is_null()) e.model = it->get<ModelId>();
        v = e;
    } else if (kind == "DeadlyDemiseRolled") {
        v = DeadlyDemiseRolled{j.at("unit").get<UnitId>(), j.at("model").get<ModelId>(), j.at("roll").get<int>(),
                               j.at("units").get<std::vector<UnitId>>()};  // D-106
    } else if (kind == "DeadlyDemiseSelected") {
        v = DeadlyDemiseSelected{j.at("unit").get<UnitId>(), j.at("model").get<ModelId>(),
                                 j.at("x").get<DiceExpr>()};  // D-106
    } else if (kind == "DeadlyDemiseWoundsRolled") {
        v = DeadlyDemiseWoundsRolled{j.at("unit").get<UnitId>(), j.at("model").get<ModelId>(), j.at("x").get<DiceExpr>(),
                                     j.at("units").get<std::vector<UnitId>>(),
                                     j.at("rolls").get<std::vector<CharacteristicRoll>>()};  // D-106
    } else if (!later_event_from_json(j, kind, v)) {
        bad_enum("GameEvent", j);
    }
}

}  // namespace event

}  // namespace wh40k::core
