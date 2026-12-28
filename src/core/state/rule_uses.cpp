#include "core/state/rule_uses.hpp"

#include <array>
#include <string>
#include <utility>

#include "core/serialization/json.hpp"
#include "core/serialization/json_util.hpp"

namespace wh40k::core {

namespace {

constexpr std::array<std::pair<RuleLimit, std::string_view>, 4> kLimits{{
    {RuleLimit::OncePerPhase, "once_per_phase"},
    {RuleLimit::OncePerTurn, "once_per_turn"},
    {RuleLimit::OncePerBattleRound, "once_per_battle_round"},
    {RuleLimit::OncePerBattle, "once_per_battle"},
}};

constexpr std::array<std::pair<RuleLifetime, std::string_view>, 14> kLifetimes{{
    {RuleLifetime::Phase, "phase"},
    {RuleLifetime::Turn, "turn"},
    {RuleLifetime::BattleRound, "battle_round"},
    {RuleLifetime::UntilYourNextCommandPhase, "until_your_next_command_phase"},
    {RuleLifetime::Battle, "battle"},
    {RuleLifetime::Attacks, "attacks"},  // M149 (D-151)
    // M158 (D-164):
    {RuleLifetime::UntilYourNextTurn, "until_your_next_turn"},
    {RuleLifetime::UntilYourNextMovementPhase, "until_your_next_movement_phase"},
    {RuleLifetime::UntilYourNextShootingPhase, "until_your_next_shooting_phase"},
    {RuleLifetime::UntilEndOfYourNextFightPhase, "until_end_of_your_next_fight_phase"},
    {RuleLifetime::UntilEndOfOpponentsNextTurn, "until_end_of_opponents_next_turn"},
    {RuleLifetime::UntilHasShot, "until_has_shot"},
    {RuleLifetime::UntilEndOfOpponentsNextMovementPhase, "until_end_of_opponents_next_movement_phase"},  // M174 (D-187)
    {RuleLifetime::FightMove, "fight_move"},  // M181 (D-198, F1)
}};

}  // namespace

std::string_view to_string(RuleLifetime l) {
    for (const auto& [k, s] : kLifetimes) {
        if (k == l) return s;
    }
    return "";
}

std::optional<RuleLifetime> rule_lifetime_from_string(std::string_view s) {
    for (const auto& [k, n] : kLifetimes) {
        if (n == s) return k;
    }
    return std::nullopt;
}

std::string_view to_string(RecordSetUp h) {
    switch (h) {
        case RecordSetUp::Reserves: return "reserves";
        case RecordSetUp::DeepStrike: return "deep_strike";
        case RecordSetUp::Disembark: return "disembark";
    }
    return "";
}

std::optional<RecordSetUp> record_set_up_from_string(std::string_view s) {
    for (const RecordSetUp h : {RecordSetUp::Reserves, RecordSetUp::DeepStrike, RecordSetUp::Disembark}) {
        if (to_string(h) == s) return h;
    }
    return std::nullopt;
}

// M148 (D-150): defaults omitted.
void to_json(nlohmann::json& j, const TriggeredRule& v) {
    j = nlohmann::json{{"record", v.record}, {"effect", v.effect}, {"side", v.side}};
    if (v.unit) j["unit"] = *v.unit;
    if (!v.models.empty()) j["models"] = v.models;
    if (!v.candidates.empty()) j["candidates"] = v.candidates;
    if (v.about) j["about"] = *v.about;  // M159 (D-165)
    if (v.about_model) j["about_model"] = *v.about_model;  // M168 (D-174)
    if (v.count != 0) j["count"] = v.count;                 // M168 (D-174)
    if (!v.doctrines.empty()) j["doctrines"] = v.doctrines;  // M173 (D-180)
    if (v.activation_add != 0) j["activation_add"] = v.activation_add;  // M188 (D-214)
}
void from_json(const nlohmann::json& j, TriggeredRule& v) {
    v = TriggeredRule{};
    j.at("record").get_to(v.record);
    j.at("effect").get_to(v.effect);
    j.at("side").get_to(v.side);
    if (const auto it = j.find("unit"); it != j.end()) v.unit = it->get<UnitId>();
    if (const auto it = j.find("models"); it != j.end()) it->get_to(v.models);
    if (const auto it = j.find("candidates"); it != j.end()) it->get_to(v.candidates);
    if (const auto it = j.find("about"); it != j.end()) v.about = it->get<UnitId>();
    if (const auto it = j.find("about_model"); it != j.end()) v.about_model = it->get<Model>();  // M168 (D-174)
    v.count = j.value("count", 0);
    v.doctrines = j.value("doctrines", std::vector<std::string>{});  // M173 (D-180)
    v.activation_add = j.value("activation_add", 0);                 // M188 (D-214)
}

void to_json(nlohmann::json& j, const ActiveRuleEffect& v) {
    j = nlohmann::json{{"record", v.record}, {"effect", v.effect}, {"side", v.side}};
    if (v.unit) j["unit"] = *v.unit;
    if (!v.models.empty()) j["models"] = v.models;
    if (v.option) j["option"] = *v.option;
    if (!v.name.empty()) j["name"] = v.name;
    if (!v.selected.empty()) j["selected"] = v.selected;
    j["until"] = std::string(to_string(v.until));
    if (v.wounds != 0) j["wounds"] = v.wounds;  // M151 (D-153)
    if (v.armed) j["armed"] = true;              // M158 (D-164)
    if (v.in_addition) j["in_addition"] = true;  // M173 (D-180)
    if (v.objective) j["objective"] = *v.objective;  // M174 (D-187)
    if (v.feature) j["feature"] = nlohmann::json::array({v.feature->first, v.feature->second});  // M174 (D-187)
    if (!v.selected_models.empty()) j["selected_models"] = v.selected_models;  // M188 (D-214)
}

void from_json(const nlohmann::json& j, ActiveRuleEffect& v) {
    v = ActiveRuleEffect{};
    j.at("record").get_to(v.record);
    j.at("effect").get_to(v.effect);
    j.at("side").get_to(v.side);
    if (const auto it = j.find("unit"); it != j.end()) v.unit = it->get<UnitId>();
    if (const auto it = j.find("models"); it != j.end()) it->get_to(v.models);
    if (const auto it = j.find("option"); it != j.end()) v.option = it->get<std::uint32_t>();
    if (const auto it = j.find("name"); it != j.end()) it->get_to(v.name);
    if (const auto it = j.find("selected"); it != j.end()) it->get_to(v.selected);
    if (const auto it = j.find("wounds"); it != j.end()) it->get_to(v.wounds);  // M151 (D-153)
    if (const auto it = j.find("armed"); it != j.end()) it->get_to(v.armed);    // M158 (D-164)
    if (const auto it = j.find("in_addition"); it != j.end()) it->get_to(v.in_addition);  // M173 (D-180)
    if (const auto it = j.find("objective"); it != j.end()) v.objective = it->get<std::uint32_t>();  // M174 (D-187)
    if (const auto it = j.find("feature"); it != j.end()) {  // M174 (D-187)
        v.feature = std::pair<std::uint32_t, std::uint32_t>{it->at(0).get<std::uint32_t>(), it->at(1).get<std::uint32_t>()};
    }
    if (const auto it = j.find("selected_models"); it != j.end()) it->get_to(v.selected_models);  // M188 (D-214)
    const std::optional<RuleLifetime> l = rule_lifetime_from_string(j.at("until").get<std::string>());
    if (!l) json_detail::bad_enum("RuleLifetime", j.at("until"));
    v.until = *l;
}

std::string_view to_string(RuleLimit l) {
    for (const auto& [k, s] : kLimits) {
        if (k == l) return s;
    }
    return "";
}

std::optional<RuleLimit> rule_limit_from_string(std::string_view s) {
    for (const auto& [k, n] : kLimits) {
        if (n == s) return k;
    }
    return std::nullopt;
}

std::string_view limit_words(RuleLimit l) {
    switch (l) {
        case RuleLimit::None: return "";
        case RuleLimit::OncePerPhase: return "once per phase";
        case RuleLimit::OncePerTurn: return "once per turn";
        case RuleLimit::OncePerBattleRound: return "once per battle round";
        case RuleLimit::OncePerBattle: return "once per battle";
    }
    return "";
}

void to_json(nlohmann::json& j, const RuleBlockRef& v) {
    j = nlohmann::json{{"record", v.record}, {"effect", v.effect}, {"block", v.block}};
}

void from_json(const nlohmann::json& j, RuleBlockRef& v) {
    j.at("record").get_to(v.record);
    j.at("effect").get_to(v.effect);
    j.at("block").get_to(v.block);
}

void to_json(nlohmann::json& j, const RuleUse& v) {
    j = nlohmann::json{{"record", v.record}, {"effect", v.effect}, {"side", v.side}};
    if (v.unit) j["unit"] = *v.unit;
    if (v.limit != RuleLimit::None) j["limit"] = std::string(to_string(v.limit));  // D-150: a window's use has none
    if (v.option) j["option"] = *v.option;                                          // M158 (D-164)
}

void from_json(const nlohmann::json& j, RuleUse& v) {
    j.at("record").get_to(v.record);
    j.at("effect").get_to(v.effect);
    j.at("side").get_to(v.side);
    v.unit.reset();
    if (const auto it = j.find("unit"); it != j.end()) v.unit = it->get<UnitId>();
    v.limit = RuleLimit::None;
    if (const auto it = j.find("limit"); it != j.end()) {
        const std::optional<RuleLimit> l = rule_limit_from_string(it->get<std::string>());
        if (!l) json_detail::bad_enum("RuleLimit", *it);
        v.limit = *l;
    }
    v.option.reset();
    if (const auto it = j.find("option"); it != j.end()) v.option = it->get<std::uint32_t>();  // M158 (D-164)
}

// M202 (D-232): an Order issued, its counts' record.
void to_json(nlohmann::json& j, const IssuedOrder& v) {
    j = nlohmann::json{{"side", v.side}, {"unit", v.unit}, {"round", v.round}};
    if (v.model) j["model"] = *v.model;
    if (v.counted) {
        j["allowance"] = nlohmann::json{{"record", v.allowance.record}, {"effect", v.allowance.effect},
                                        {"block", v.allowance.block}};
    } else {
        j["counted"] = false;
    }
    if (v.command_phase) j["command_phase"] = true;
    if (v.command_only) j["command_only"] = true;
    if (v.through) j["through"] = *v.through;  // M209 (D-239)
    if (v.funded_by) {
        j["funded_by"] = nlohmann::json{{"record", v.funded_by->record}, {"effect", v.funded_by->effect},
                                        {"block", v.funded_by->block}};
    }
}

void from_json(const nlohmann::json& j, IssuedOrder& v) {
    j.at("side").get_to(v.side);
    j.at("unit").get_to(v.unit);
    j.at("round").get_to(v.round);
    v.model.reset();
    if (const auto it = j.find("model"); it != j.end()) v.model = it->get<ModelId>();
    v.counted = j.value("counted", true);
    v.allowance = RuleBlockRef{};
    if (const auto it = j.find("allowance"); it != j.end()) {
        it->at("record").get_to(v.allowance.record);
        it->at("effect").get_to(v.allowance.effect);
        it->at("block").get_to(v.allowance.block);
    }
    v.command_phase = j.value("command_phase", false);
    v.command_only = j.value("command_only", false);
    v.through.reset();
    if (const auto it = j.find("through"); it != j.end()) v.through = it->get<UnitId>();
    v.funded_by.reset();
    if (const auto it = j.find("funded_by"); it != j.end()) {
        RuleBlockRef b;
        it->at("record").get_to(b.record);
        it->at("effect").get_to(b.effect);
        it->at("block").get_to(b.block);
        v.funded_by = b;
    }
}

}  // namespace wh40k::core
