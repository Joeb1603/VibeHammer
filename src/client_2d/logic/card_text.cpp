#include "card_text.hpp"

#include <cstdio>
#include <optional>

#include "core/state/mission.hpp"

namespace wh40k::client {
namespace {

using core::ScoringCount;
using core::ScoringRegion;
using core::ScoringSet;
using core::Whose;

std::string join(const std::vector<std::string>& parts, const char* sep) {
    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) out += (i == 0 ? "" : sep) + parts[i];
    return out;
}

std::string inches(float in) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%g\"", static_cast<double>(in));
    return buf;
}

// "a noun (q1, q2)", or the noun alone.
std::string with(const std::string& noun, const std::vector<std::string>& qualifiers) {
    return qualifiers.empty() ? noun : noun + " (" + join(qualifiers, ", ") + ")";
}

std::string player(Whose w) {
    switch (w) {
        case Whose::You: return "you";
        case Whose::Opponent: return "your opponent";
        case Whose::Any: break;
    }
    return "either player";
}

std::string players(Whose w) {  // possessive
    switch (w) {
        case Whose::You: return "your";
        case Whose::Opponent: return "your opponent's";
        case Whose::Any: break;
    }
    return "either player's";
}

std::string units_of(Whose w, const char* noun) {
    switch (w) {
        case Whose::You: return std::string("your ") + noun;
        case Whose::Opponent: return std::string("enemy ") + noun;
        case Whose::Any: break;
    }
    return noun;
}

std::string region(ScoringRegion r) {
    switch (r) {
        case ScoringRegion::YourTerritory: return "your territory";
        case ScoringRegion::OpponentsTerritory: return "your opponent's territory";
        case ScoringRegion::YourZone: return "your deployment zone";
        case ScoringRegion::OpponentsZone: return "your opponent's deployment zone";
        case ScoringRegion::NoMansLand: return "No Man's Land";
        case ScoringRegion::None: break;
    }
    return "anywhere";
}

std::string tag_text(const core::TagFilter& t, const char* verb) {
    std::string s = std::string(verb) + t.name;
    if (t.by != Whose::You) s += " by " + player(t.by);
    if (t.this_turn) s += " this turn";
    if (t.about_within_range) s += ", while its unit is within range";
    return s;
}

std::vector<std::string> objective_qualifiers(const core::ObjectiveFilter& f) {
    std::vector<std::string> q;
    if (f.index) q.push_back("objective " + std::to_string(*f.index + 1));
    if (f.controlled_by != Whose::Any) q.push_back("controlled by " + player(f.controlled_by));
    if (f.not_controlled_by != Whose::Any) q.push_back("not controlled by " + player(f.not_controlled_by));
    if (f.kind) {
        switch (*f.kind) {
            case core::ObjectiveKind::Home: q.emplace_back("home"); break;
            case core::ObjectiveKind::Central: q.emplace_back("central"); break;
            case core::ObjectiveKind::Expansion: q.emplace_back("expansion"); break;
            case core::ObjectiveKind::Unspecified: break;
        }
    }
    switch (f.home) {
        case core::HomeFilter::Yours: q.emplace_back("your home objective"); break;
        case core::HomeFilter::Opponents: q.emplace_back("your opponent's home objective"); break;
        case core::HomeFilter::NotYours: q.emplace_back("not your home objective"); break;
        case core::HomeFilter::NotHome: q.emplace_back("not a home objective"); break;
        case core::HomeFilter::Any: break;
    }
    if (f.territory != Whose::Any) q.push_back("within " + players(f.territory) + " territory");
    if (f.no_mans_land) q.emplace_back("within No Man's Land");
    if (f.not_controlled_at_turn_start) q.emplace_back("not yours at the start of the turn");
    if (!f.tag.name.empty()) q.push_back(tag_text(f.tag, ""));
    if (!f.not_tag.name.empty()) q.push_back(tag_text(f.not_tag, "not "));
    if (f.with_markers) {
        q.push_back(*f.with_markers == Whose::Any ? std::string("with an operation marker")
                                                  : "with " + players(*f.with_markers) + " operation marker");
    }
    return q;
}

std::string objectives(const core::ObjectiveFilter& f) { return with("objectives", objective_qualifiers(f)); }

std::vector<std::string> area_qualifiers(const core::AreaFilter& f) {
    std::vector<std::string> q;
    if (!f.tag.name.empty()) q.push_back(tag_text(f.tag, ""));
    if (f.is_objective) q.emplace_back("an objective");
    if (f.not_within != ScoringRegion::None) q.push_back("no part within " + region(f.not_within));
    return q;
}

std::string turn_text(bool previous) { return previous ? "in the previous turn" : "this turn"; }

// The unit filters a units, destroyed or left count shares.
void unit_qualifiers(const ScoringCount& c, std::vector<std::string>& q) {
    if (!c.unit_tag.name.empty()) q.push_back(tag_text(c.unit_tag, ""));
    if (c.starting_strength_at_least > 0) q.push_back("starting strength " + std::to_string(c.starting_strength_at_least) + "+");
}

std::string count_body(const ScoringCount& c) {
    std::vector<std::string> q;
    switch (c.set) {
        case ScoringSet::Objectives: return objectives(c.objective);
        case ScoringSet::TerrainAreas: return with("terrain areas", area_qualifiers(c.area));
        case ScoringSet::DestroyedUnits: {
            unit_qualifiers(c, q);
            if (c.by_unit_within_range) q.push_back("by a unit within range of " + objectives(*c.by_unit_within_range));
            if (c.started_within_range) q.push_back("that started the turn within range of " + objectives(*c.started_within_range));
            if (c.started_within_area) {
                q.push_back("that started the turn within " + with("a terrain area", area_qualifiers(*c.started_within_area)));
            }
            return with(units_of(c.side, "units") + " destroyed " + turn_text(c.previous_turn), q);
        }
        case ScoringSet::LeftBattlefield:
            unit_qualifiers(c, q);
            return with(units_of(c.side, "units") + " that left the battlefield " + turn_text(c.previous_turn), q);
        case ScoringSet::Units: {
            unit_qualifiers(c, q);
            if (c.character) q.emplace_back("with a CHARACTER model");
            if (c.model_wounds_at_least > 0) q.push_back("with a model of W " + std::to_string(c.model_wounds_at_least) + "+");
            if (c.not_aircraft_or_battle_shocked) q.emplace_back("not AIRCRAFT or battle-shocked");
            if (c.wholly_within != ScoringRegion::None) q.push_back("wholly within " + region(c.wholly_within));
            if (c.within != ScoringRegion::None) q.push_back("within " + region(c.within));
            if (c.not_within != ScoringRegion::None) q.push_back("not within " + region(c.not_within));
            if (c.within_centre_in > 0.0f) q.push_back("within " + inches(c.within_centre_in) + " of the centre");
            if (c.not_within_centre_in > 0.0f) q.push_back("not within " + inches(c.not_within_centre_in) + " of the centre");
            if (c.within_edge_in > 0.0f) q.push_back("within " + inches(c.within_edge_in) + " of a battlefield edge");
            if (c.within_range) q.push_back("within range of " + objectives(*c.within_range));
            if (c.not_within_range) q.push_back("within range of no " + objectives(*c.not_within_range));
            if (c.within_area_of_those_markers) q.emplace_back("within a terrain area with one of those markers");
            if (c.destroyed_units_of) q.push_back("that destroyed " + units_of(*c.destroyed_units_of, "units") + " " +
                                                  turn_text(c.previous_turn));
            const char* where = c.also == core::AlsoUnits::Embarked       ? " on the battlefield or embarked"
                                : c.also == core::AlsoUnits::NotDestroyed ? " not destroyed"
                                                                          : " on the battlefield";
            return with(units_of(c.side, "units") + where, q);
        }
        case ScoringSet::CompletedActions:
            return units_of(c.side, "units") + " that completed " +
                   (c.action.empty() ? std::string("an action") : "the " + c.action + " action") + " " +
                   turn_text(c.previous_turn);
        case ScoringSet::DestroyedModels: {
            if (c.character) q.emplace_back("CHARACTER");
            if (c.wounds_at_least > 0) q.push_back("W " + std::to_string(c.wounds_at_least) + "+");
            return with(units_of(c.side, "models") + " destroyed " +
                            (c.during_battle ? std::string("during the battle") : turn_text(c.previous_turn)),
                        q);
        }
        case ScoringSet::OperationMarkers: {
            if (c.marker_within_range) q.push_back("within range of " + objectives(*c.marker_within_range));
            if (c.marker_within_range_of_those) q.emplace_back("within range of one of those objectives");
            return with((c.owner == Whose::Any ? std::string("operation markers") : players(c.owner) + " operation markers"), q);
        }
        case ScoringSet::TableQuarters: {
            if (c.not_aircraft_or_battle_shocked) q.emplace_back("not AIRCRAFT or battle-shocked");
            if (c.wholly_within != ScoringRegion::None) q.push_back("wholly within " + region(c.wholly_within));
            if (c.not_within_centre_in > 0.0f) q.push_back("not within " + inches(c.not_within_centre_in) + " of the centre");
            return "table quarters with " + with(units_of(c.side, "units") + " wholly within", q);
        }
        case ScoringSet::OppositeEdges: {
            std::string s = "pairs of opposite battlefield edges, each with a different one of " +
                            units_of(c.side, "units") + " within " + inches(c.within_edge_in);
            if (c.one_not_within != ScoringRegion::None) s += " (one of them not within " + region(c.one_not_within) + ")";
            return s;
        }
    }
    return "items";
}

std::string test_text(const core::ScoringTest& t, int vp) {
    const std::string what = count_text(t.count);
    const std::string v = std::to_string(vp) + " VP";
    if (t.per) return "+" + v + " per one of " + what;
    if (t.more_than) return v + " if more " + what + " than " + count_text(*t.more_than);
    if (t.at_least && t.at_most) {
        return v + " if " + std::to_string(*t.at_least) + " to " + std::to_string(*t.at_most) + " " + what;
    }
    if (t.at_least) return v + " if " + std::to_string(*t.at_least) + " or more " + what;
    if (t.at_most) return v + " if at most " + std::to_string(*t.at_most) + " " + what;
    return v + " if one or more " + what;
}

// "if" tests: the same words without the VP.
std::string condition_text(const core::ScoringTest& t) {
    const std::string what = count_text(t.count);
    if (t.more_than) return "more " + what + " than " + count_text(*t.more_than);
    if (t.at_least && t.at_most) return std::to_string(*t.at_least) + " to " + std::to_string(*t.at_most) + " " + what;
    if (t.at_least) return std::to_string(*t.at_least) + " or more " + what;
    if (t.at_most) return "at most " + std::to_string(*t.at_most) + " " + what;
    return "one or more " + what;
}

std::string trigger_text(core::ScoringTrigger t) {
    switch (t) {
        case core::ScoringTrigger::EndOfYourTurn: return "at the end of your turn";
        case core::ScoringTrigger::EndOfYourCommandPhase: return "at the end of your Command phase";
        case core::ScoringTrigger::EndOfATurn: return "at the end of each player's turn";
        case core::ScoringTrigger::EndOfOpponentsTurn: return "at the end of your opponent's turn";
        case core::ScoringTrigger::EndOfOpponentsTurnOrLastRound:
            return "at the end of your opponent's turn (or of the last battle round)";
        case core::ScoringTrigger::EndOfBattle: return "at the end of the battle";
        case core::ScoringTrigger::StartOfYourCommandPhase: return "at the start of your Command phase";
    }
    return "";
}

std::string when_text(core::CardRuleWhen w) {
    switch (w) {
        case core::CardRuleWhen::StartOfBattle: return "At the start of the battle";
        case core::CardRuleWhen::StartOfYourTurn: return "At the start of your turn";
        case core::CardRuleWhen::EndOfYourTurn: return "At the end of your turn";
        case core::CardRuleWhen::EachTimeYourUnitDestroysAUnit: return "Each time one of your units destroys a unit";
        case core::CardRuleWhen::EachTimeYourUnitEndsAMove: return "Each time one of your units ends a move";
        case core::CardRuleWhen::WhenDrawn: return "When drawn";
    }
    return "";
}

std::string lifetime_text(core::TagLifetime l) {
    switch (l) {
        case core::TagLifetime::Battle: return "";
        case core::TagLifetime::EndOfTurn: return " until the end of the turn";
        case core::TagLifetime::StartOfOwnersNextTurn: return " until the start of your next turn";
    }
    return "";
}

std::string amount(int min, int max) {
    return min == max ? std::to_string(min) : std::to_string(min) + " to " + std::to_string(max);
}

}  // namespace

std::string count_text(const ScoringCount& count) {
    return (count.of_those ? std::string("of those, ") : std::string()) + count_body(count);
}

std::string row_text(const core::ScoringRow& row) {
    std::string s;
    if (row.link == core::RowLink::Or) s = "or: ";
    if (row.link == core::RowLink::Cumulative) s = "and then: ";
    s += test_text(row.test, row.vp);
    if (!row.also.empty()) {
        std::vector<std::string> ifs;
        for (const core::ScoringTest& t : row.also) ifs.push_back(condition_text(t));
        s += ", if " + join(ifs, " and ");
    }
    return s;
}

std::string block_heading(const core::ScoringBlock& block, int battle_rounds) {
    const int last = block.last_round == 0 ? battle_rounds : block.last_round;
    std::string s;
    if (block.first_round <= 1 && last >= battle_rounds) {
        s = "Every battle round";
    } else if (block.first_round == last) {
        s = "Battle round " + std::to_string(last);
    } else {
        s = "Battle rounds " + std::to_string(block.first_round) + "-" + std::to_string(last);
    }
    if (block.trigger == core::ScoringTrigger::EndOfBattle) s = "The battle";
    s += ", " + trigger_text(block.trigger);
    if (block.last_round_at_end_of_your_turn) s += " (at the end of your turn in the last battle round)";
    if (block.cap) s += "; up to " + std::to_string(*block.cap) + " VP";
    return s;
}

std::vector<std::string> block_lines(const core::ScoringBlock& block, int battle_rounds) {
    std::vector<std::string> out{block_heading(block, battle_rounds)};
    for (const core::ScoringRow& r : block.rows) out.push_back("  " + row_text(r));
    return out;
}

std::string rule_text(const core::CardRule& r) {
    std::string s = when_text(r.when);
    if (r.for_each_unit_tagged.size() > 0) s += ", for each of your " + r.for_each_unit_tagged + " units";
    if (r.for_each_objective) s += ", for each objective";
    s += ": ";
    if (core::is_selection(r.when)) {
        std::vector<std::string> from;
        for (const ScoringCount& c : r.select) from.push_back(count_text(c));
        s += std::string(r.opponent_selects ? "your opponent selects " : "select ") + amount(r.min, r.max) + " of " +
             join(from, " or ");
        if (!r.otherwise.empty()) {
            std::vector<std::string> other;
            for (const ScoringCount& c : r.otherwise) other.push_back(count_text(c));
            s += " (if you can't, " + std::to_string(r.otherwise_count) + " of " + join(other, " or ") + ")";
        }
    } else {
        s += "that unit";  // "each time" rules act on the friendly unit
    }
    std::vector<std::string> effects;
    if (!r.tag.empty()) effects.push_back("tag it " + r.tag + lifetime_text(r.lifetime));
    if (r.place_marker) effects.emplace_back("place one of your operation markers on it");
    if (r.remove_unit_tag) effects.push_back("remove the unit's " + r.for_each_unit_tagged + " tag");
    if (r.remove_opponents_markers) {
        effects.emplace_back("remove your opponent's operation markers within range of each objective it is within range of");
    }
    if (!effects.empty()) s += ": " + join(effects, "; ");
    return s;
}

std::vector<std::string> card_lines(const core::ScoringCard& card, int battle_rounds) {
    std::vector<std::string> out;
    for (const core::ScoringBlock& b : card.blocks) {
        for (std::string& l : block_lines(b, battle_rounds)) out.push_back(std::move(l));
    }
    if (card.cap) out.push_back("Up to " + std::to_string(*card.cap) + " VP over the battle");
    for (const core::CardRule& r : card.rules) out.push_back(rule_text(r));
    return out;
}

std::vector<std::string> secondary_card_lines(const core::SecondaryCard& card, core::SecondaryMode mode,
                                              int battle_rounds) {
    std::vector<std::string> out;
    const bool fixed = mode == core::SecondaryMode::Fixed;
    if (fixed && !card.fixed) return {"Can't be a Fixed mission"};
    for (const core::ScoringBlock& b : fixed ? *card.fixed : card.tactical) {
        for (std::string& l : block_lines(b, battle_rounds)) out.push_back(std::move(l));
    }
    if (!fixed && card.when_drawn.redraw != core::WhenDrawnRedraw::None) {
        std::vector<std::string> ifs;
        if (card.when_drawn.first_round) ifs.emplace_back("it is the first battle round");
        if (!card.when_drawn.if_active.empty()) ifs.push_back(card.when_drawn.if_active + " is active for you");
        if (card.when_drawn.if_test) ifs.push_back(condition_text(*card.when_drawn.if_test));
        std::string s = "When drawn";
        if (!ifs.empty()) s += ", if " + join(ifs, " and ");
        s += card.when_drawn.optional ? ": you can " : ": ";
        s += card.when_drawn.redraw == core::WhenDrawnRedraw::Discard
                 ? "discard it and draw a new card"
                 : "draw a new card and shuffle this one back into your deck";
        out.push_back(std::move(s));
    }
    for (const core::CardRule& r : card.rules) {
        if (fixed && r.when == core::CardRuleWhen::WhenDrawn) continue;  // only Tactical cards are drawn
        out.push_back(rule_text(r));
    }
    return out;
}

}  // namespace wh40k::client
