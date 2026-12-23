#include "core/rules/move_types.hpp"

#include <array>
#include <stdexcept>

namespace wh40k::core {

namespace {

struct MoveTypeInfo {
    MoveType type;
    std::string_view name;
    std::string_view rule;
};

constexpr std::array<MoveTypeInfo, 9> kMoveTypes{{
    {MoveType::RemainStationary, "RemainStationary", "09.04"},
    {MoveType::Normal, "Normal", "09.05"},
    {MoveType::Advance, "Advance", "09.06"},
    {MoveType::FallBack, "FallBack", "09.07"},
    {MoveType::Charge, "Charge", "11.04"},
    {MoveType::PileIn, "PileIn", "12.03"},
    {MoveType::Consolidation, "Consolidation", "12.08"},
    {MoveType::Scout, "Scout", "24.32"},  // M106 (D-108)
    {MoveType::Surge, "Surge", "21.02"},  // M113 (D-115)
}};

const MoveTypeInfo& info(MoveType t) {
    for (const auto& i : kMoveTypes) {
        if (i.type == t) return i;
    }
    throw std::logic_error("invalid MoveType");
}

}  // namespace

std::string_view disembark_mode_name(DisembarkMode m) {
    switch (m) {
        case DisembarkMode::Rapid: return "Rapid";
        case DisembarkMode::Tactical: return "Tactical";
        case DisembarkMode::Combat: return "Combat";
        case DisembarkMode::Emergency: return "Emergency";
        case DisembarkMode::Assault: return "Assault";  // M174b (D-189): app 18.06
        case DisembarkMode::Shock: return "Shock";      // app 18.07
    }
    throw std::logic_error("invalid DisembarkMode");
}

std::string_view disembark_mode_rule(DisembarkMode m) {
    switch (m) {
        case DisembarkMode::Emergency: return "18.05";
        case DisembarkMode::Assault: return "18.06";  // M174b (D-189): the app's (D-093)
        case DisembarkMode::Shock: return "18.07";
        default: return "18.04";
    }
}

std::optional<DisembarkMode> disembark_mode_from_name(std::string_view name) {
    for (const DisembarkMode m : {DisembarkMode::Rapid, DisembarkMode::Tactical, DisembarkMode::Combat,
                                  DisembarkMode::Emergency, DisembarkMode::Assault, DisembarkMode::Shock}) {
        if (disembark_mode_name(m) == name) return m;
    }
    return std::nullopt;
}

std::string_view move_type_name(MoveType t) { return info(t).name; }
std::string_view move_type_rule(MoveType t) { return info(t).rule; }

std::optional<MoveType> move_type_from_name(std::string_view name) {
    for (const auto& i : kMoveTypes) {
        if (i.name == name) return i.type;
    }
    return std::nullopt;
}

std::string_view fall_back_mode_name(FallBackMode m) {
    return m == FallBackMode::OrderedRetreat ? "OrderedRetreat" : "DesperateEscape";
}

std::string_view consolidation_mode_name(ConsolidationMode m) {
    switch (m) {
        case ConsolidationMode::Ongoing: return "Ongoing";
        case ConsolidationMode::Engaging: return "Engaging";
        case ConsolidationMode::Objective: return "Objective";
    }
    throw std::logic_error("invalid ConsolidationMode");
}

std::optional<ConsolidationMode> consolidation_mode_from_name(std::string_view name) {
    if (name == "Ongoing") return ConsolidationMode::Ongoing;
    if (name == "Engaging") return ConsolidationMode::Engaging;
    if (name == "Objective") return ConsolidationMode::Objective;
    return std::nullopt;
}

std::optional<FallBackMode> fall_back_mode_from_name(std::string_view name) {
    if (name == "OrderedRetreat") return FallBackMode::OrderedRetreat;
    if (name == "DesperateEscape") return FallBackMode::DesperateEscape;
    return std::nullopt;
}

}  // namespace wh40k::core
