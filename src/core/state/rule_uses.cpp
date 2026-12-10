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

}  // namespace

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
    j["limit"] = std::string(to_string(v.limit));
}

void from_json(const nlohmann::json& j, RuleUse& v) {
    j.at("record").get_to(v.record);
    j.at("effect").get_to(v.effect);
    j.at("side").get_to(v.side);
    v.unit.reset();
    if (const auto it = j.find("unit"); it != j.end()) v.unit = it->get<UnitId>();
    const std::optional<RuleLimit> l = rule_limit_from_string(j.at("limit").get<std::string>());
    if (!l) json_detail::bad_enum("RuleLimit", j.at("limit"));
    v.limit = *l;
}

}  // namespace wh40k::core
