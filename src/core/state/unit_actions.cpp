#include "core/state/unit_actions.hpp"

namespace wh40k::core {

std::string_view action_starts_name(ActionStarts v) {
    switch (v) {
        case ActionStarts::YourShootingPhase: return "YourShootingPhase";
    }
    return "?";
}

std::string_view action_use_limit_name(ActionUseLimit v) {
    switch (v) {
        case ActionUseLimit::OncePerTurn: return "OncePerTurn";
        case ActionUseLimit::Unlimited: return "Unlimited";
    }
    return "?";
}

std::string_view action_completes_name(ActionCompletes v) {
    switch (v) {
        case ActionCompletes::Immediately: return "Immediately";
        case ActionCompletes::EndOfTurn: return "EndOfTurn";
    }
    return "?";
}

std::optional<ActionStarts> action_starts_from_name(std::string_view name) {
    if (name == "YourShootingPhase") return ActionStarts::YourShootingPhase;
    return std::nullopt;
}

std::optional<ActionUseLimit> action_use_limit_from_name(std::string_view name) {
    if (name == "OncePerTurn") return ActionUseLimit::OncePerTurn;
    if (name == "Unlimited") return ActionUseLimit::Unlimited;
    return std::nullopt;
}

std::optional<ActionCompletes> action_completes_from_name(std::string_view name) {
    if (name == "Immediately") return ActionCompletes::Immediately;
    if (name == "EndOfTurn") return ActionCompletes::EndOfTurn;
    return std::nullopt;
}

std::string_view action_starts_text(ActionStarts v) {
    switch (v) {
        case ActionStarts::YourShootingPhase: return "your Shooting phase";
    }
    return "?";
}

std::string_view action_use_limit_text(ActionUseLimit v) {
    switch (v) {
        case ActionUseLimit::OncePerTurn: return "once per turn";
        case ActionUseLimit::Unlimited: return "unlimited";
    }
    return "?";
}

std::string_view action_completes_text(ActionCompletes v) {
    switch (v) {
        case ActionCompletes::Immediately: return "immediately";
        case ActionCompletes::EndOfTurn: return "end of the turn";
    }
    return "?";
}

}  // namespace wh40k::core
