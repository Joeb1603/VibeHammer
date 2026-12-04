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

// ---- M120 (D-122) ----

std::string_view action_subject_name(ActionSubject v) {
    switch (v) {
        case ActionSubject::None: return "None";
        case ActionSubject::Objective: return "Objective";
        case ActionSubject::TerrainArea: return "TerrainArea";
        case ActionSubject::EnemyUnit: return "EnemyUnit";
    }
    return "?";
}

std::string_view action_area_name(ActionArea v) {
    switch (v) {
        case ActionArea::Any: return "Any";
        case ActionArea::NotWithinYourTerritory: return "NotWithinYourTerritory";
        case ActionArea::WithinOpponentsTerritory: return "WithinOpponentsTerritory";
        case ActionArea::ObjectiveOrNotWithinYourZone: return "ObjectiveOrNotWithinYourZone";
    }
    return "?";
}

std::string_view action_condition_name(ActionCondition v) {
    switch (v) {
        case ActionCondition::None: return "None";
        case ActionCondition::UnitControlsSubject: return "UnitControlsSubject";
        case ActionCondition::NoEnemyWithinSubject: return "NoEnemyWithinSubject";
    }
    return "?";
}

std::string_view action_restriction_name(ActionRestriction v) {
    switch (v) {
        case ActionRestriction::None: return "None";
        case ActionRestriction::NotWithOnlyOneMarker: return "NotWithOnlyOneMarker";
    }
    return "?";
}

std::optional<ActionSubject> action_subject_from_name(std::string_view name) {
    for (const ActionSubject v :
         {ActionSubject::None, ActionSubject::Objective, ActionSubject::TerrainArea, ActionSubject::EnemyUnit}) {
        if (action_subject_name(v) == name) return v;
    }
    return std::nullopt;
}

std::optional<ActionArea> action_area_from_name(std::string_view name) {
    for (const ActionArea v : {ActionArea::Any, ActionArea::NotWithinYourTerritory, ActionArea::WithinOpponentsTerritory,
                               ActionArea::ObjectiveOrNotWithinYourZone}) {
        if (action_area_name(v) == name) return v;
    }
    return std::nullopt;
}

std::optional<ActionCondition> action_condition_from_name(std::string_view name) {
    for (const ActionCondition v :
         {ActionCondition::None, ActionCondition::UnitControlsSubject, ActionCondition::NoEnemyWithinSubject}) {
        if (action_condition_name(v) == name) return v;
    }
    return std::nullopt;
}

std::optional<ActionRestriction> action_restriction_from_name(std::string_view name) {
    for (const ActionRestriction v : {ActionRestriction::None, ActionRestriction::NotWithOnlyOneMarker}) {
        if (action_restriction_name(v) == name) return v;
    }
    return std::nullopt;
}

}  // namespace wh40k::core
