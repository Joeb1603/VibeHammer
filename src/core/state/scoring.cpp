#include "core/state/scoring.hpp"

#include <array>

namespace wh40k::core {

namespace {

template <typename E, std::size_t N>
std::optional<E> from_name(std::string_view name, const std::array<E, N>& all, std::string_view (*to_name)(E)) {
    for (const E e : all) {
        if (to_name(e) == name) return e;
    }
    return std::nullopt;
}

}  // namespace

std::string_view whose_name(Whose whose) {
    switch (whose) {
        case Whose::Any: return "any";
        case Whose::You: return "you";
        case Whose::Opponent: return "opponent";
    }
    return "any";
}
std::optional<Whose> whose_from_name(std::string_view name) {
    return from_name(name, std::array{Whose::Any, Whose::You, Whose::Opponent}, whose_name);
}

std::string_view scoring_set_name(ScoringSet set) {
    switch (set) {
        case ScoringSet::Objectives: return "objectives";
        case ScoringSet::TerrainAreas: return "terrain_areas";
        case ScoringSet::DestroyedUnits: return "destroyed_units";
        case ScoringSet::LeftBattlefield: return "left_battlefield";
        case ScoringSet::Units: return "units";
        case ScoringSet::CompletedActions: return "completed_actions";
        case ScoringSet::DestroyedModels: return "destroyed_models";
        case ScoringSet::OperationMarkers: return "operation_markers";
        case ScoringSet::TableQuarters: return "table_quarters";
        case ScoringSet::OppositeEdges: return "opposite_edges";
    }
    return "objectives";
}
std::optional<ScoringSet> scoring_set_from_name(std::string_view name) {
    return from_name(name,
                     std::array{ScoringSet::Objectives, ScoringSet::TerrainAreas, ScoringSet::DestroyedUnits,
                                ScoringSet::LeftBattlefield, ScoringSet::Units, ScoringSet::CompletedActions,
                                ScoringSet::DestroyedModels, ScoringSet::OperationMarkers, ScoringSet::TableQuarters,
                                ScoringSet::OppositeEdges},
                     scoring_set_name);
}

ItemKind item_kind(ScoringSet set) {
    switch (set) {
        case ScoringSet::Objectives: return ItemKind::Objective;
        case ScoringSet::TerrainAreas: return ItemKind::TerrainArea;
        case ScoringSet::DestroyedUnits:
        case ScoringSet::LeftBattlefield:
        case ScoringSet::Units:
        case ScoringSet::CompletedActions: return ItemKind::Unit;
        case ScoringSet::DestroyedModels: return ItemKind::Model;
        case ScoringSet::OperationMarkers: return ItemKind::Marker;
        case ScoringSet::TableQuarters: return ItemKind::Quarter;
        case ScoringSet::OppositeEdges: return ItemKind::EdgePair;
    }
    return ItemKind::Objective;
}

std::string_view also_units_name(AlsoUnits also) {
    switch (also) {
        case AlsoUnits::None: return "none";
        case AlsoUnits::Embarked: return "embarked";
        case AlsoUnits::NotDestroyed: return "not_destroyed";
    }
    return "none";
}
std::optional<AlsoUnits> also_units_from_name(std::string_view name) {
    return from_name(name, std::array{AlsoUnits::None, AlsoUnits::Embarked, AlsoUnits::NotDestroyed}, also_units_name);
}

std::string_view home_filter_name(HomeFilter home) {
    switch (home) {
        case HomeFilter::Any: return "any";
        case HomeFilter::Yours: return "yours";
        case HomeFilter::Opponents: return "opponents";
        case HomeFilter::NotYours: return "not_yours";
        case HomeFilter::NotHome: return "not_home";
    }
    return "any";
}
std::optional<HomeFilter> home_filter_from_name(std::string_view name) {
    return from_name(name,
                     std::array{HomeFilter::Any, HomeFilter::Yours, HomeFilter::Opponents, HomeFilter::NotYours,
                                HomeFilter::NotHome},
                     home_filter_name);
}

std::string_view scoring_region_name(ScoringRegion region) {
    switch (region) {
        case ScoringRegion::None: return "none";
        case ScoringRegion::YourTerritory: return "your_territory";
        case ScoringRegion::OpponentsTerritory: return "opponents_territory";
        case ScoringRegion::YourZone: return "your_deployment_zone";
        case ScoringRegion::OpponentsZone: return "opponents_deployment_zone";
        case ScoringRegion::NoMansLand: return "no_mans_land";
    }
    return "none";
}
std::optional<ScoringRegion> scoring_region_from_name(std::string_view name) {
    return from_name(name,
                     std::array{ScoringRegion::None, ScoringRegion::YourTerritory, ScoringRegion::OpponentsTerritory,
                                ScoringRegion::YourZone, ScoringRegion::OpponentsZone, ScoringRegion::NoMansLand},
                     scoring_region_name);
}

std::string_view row_link_name(RowLink link) {
    switch (link) {
        case RowLink::Normal: return "normal";
        case RowLink::Or: return "or";
        case RowLink::Cumulative: return "cumulative";
    }
    return "normal";
}
std::optional<RowLink> row_link_from_name(std::string_view name) {
    return from_name(name, std::array{RowLink::Normal, RowLink::Or, RowLink::Cumulative}, row_link_name);
}

std::string_view scoring_trigger_name(ScoringTrigger trigger) {
    switch (trigger) {
        case ScoringTrigger::EndOfYourTurn: return "end_of_your_turn";
        case ScoringTrigger::EndOfYourCommandPhase: return "end_of_your_command_phase";
        case ScoringTrigger::EndOfATurn: return "end_of_a_turn";
        case ScoringTrigger::EndOfOpponentsTurn: return "end_of_opponents_turn";
        case ScoringTrigger::EndOfOpponentsTurnOrLastRound: return "end_of_opponents_turn_or_last_round";
        case ScoringTrigger::EndOfBattle: return "end_of_battle";
        case ScoringTrigger::StartOfYourCommandPhase: return "start_of_your_command_phase";
    }
    return "end_of_your_turn";
}
std::optional<ScoringTrigger> scoring_trigger_from_name(std::string_view name) {
    return from_name(name,
                     std::array{ScoringTrigger::EndOfYourTurn, ScoringTrigger::EndOfYourCommandPhase,
                                ScoringTrigger::EndOfATurn, ScoringTrigger::EndOfOpponentsTurn,
                                ScoringTrigger::EndOfOpponentsTurnOrLastRound, ScoringTrigger::EndOfBattle,
                                ScoringTrigger::StartOfYourCommandPhase},
                     scoring_trigger_name);
}

std::string_view card_kind_name(CardKind kind) {
    switch (kind) {
        case CardKind::Primary: return "primary";
        case CardKind::Secondary: return "secondary";
    }
    return "primary";
}
std::optional<CardKind> card_kind_from_name(std::string_view name) {
    return from_name(name, std::array{CardKind::Primary, CardKind::Secondary}, card_kind_name);
}

std::string_view card_rule_when_name(CardRuleWhen when) {
    switch (when) {
        case CardRuleWhen::StartOfBattle: return "start_of_the_battle";
        case CardRuleWhen::StartOfYourTurn: return "start_of_your_turn";
        case CardRuleWhen::EndOfYourTurn: return "end_of_your_turn";
        case CardRuleWhen::EachTimeYourUnitDestroysAUnit: return "each_time_your_unit_destroys_a_unit";
        case CardRuleWhen::EachTimeYourUnitEndsAMove: return "each_time_your_unit_ends_a_move";
        case CardRuleWhen::WhenDrawn: return "when_drawn";  // M127 (D-129)
    }
    return "start_of_your_turn";
}
std::optional<CardRuleWhen> card_rule_when_from_name(std::string_view name) {
    return from_name(name,
                     std::array{CardRuleWhen::StartOfBattle, CardRuleWhen::StartOfYourTurn, CardRuleWhen::EndOfYourTurn,
                                CardRuleWhen::EachTimeYourUnitDestroysAUnit, CardRuleWhen::EachTimeYourUnitEndsAMove,
                                CardRuleWhen::WhenDrawn},
                     card_rule_when_name);
}

}  // namespace wh40k::core
