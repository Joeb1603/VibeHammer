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

// D-161: a tag's name as words ("tempting_target": "tempting target").
std::string tag_words(const std::string& name) {
    std::string out = name;
    for (char& c : out) {
        if (c == '_') c = ' ';
    }
    return out;
}

// D-161 (playtest item 3): a counted thing as a noun phrase in plain English, so that a row reads as a sentence: its
// owner ("your", "your opponent's"; empty for "enemy units", whose "enemy" is part of the noun), its singular and
// plural ("central objective", "central objectives"), what follows the noun (" you control, other than your home
// objective"), or one named thing that takes no number ("your home objective").
struct Noun {
    std::string owner;
    std::string one;
    std::string many;
    std::string post;
    std::string definite;
};

void add_post(Noun& n, const std::string& part) {
    if (part.empty()) return;
    n.post += part;
}

// "objective" with a prefix ("central objective") and its plural.
void set_noun(Noun& n, const std::string& prefix, const std::string& one, const std::string& many) {
    n.one = prefix + one;
    n.many = prefix + many;
}

std::string a_or_an(const std::string& word) {
    if (word.empty()) return "a ";
    const char c = word.front();
    return (c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u' || c == 'A' || c == 'E' || c == 'I' || c == 'O' ||
            c == 'U')
               ? "an "
               : "a ";
}

std::string tag_post(const core::TagFilter& t) {
    std::string s;
    if (t.by != Whose::You) s += " (marked " + tag_words(t.name) + " by " + player(t.by) + ")";
    if (t.about_within_range) s += " (while the unit guarding it stays in range)";
    return s;
}

Noun objective_noun(const core::ObjectiveFilter& f, bool with_control);

// One objective of a filter, indefinite: "an objective", "a central objective", "your opponent's home objective".
std::string an_objective(const core::ObjectiveFilter& f) {
    const Noun n = objective_noun(f, true);
    if (!n.definite.empty()) return n.definite + n.post;
    return a_or_an(n.one) + n.one + n.post;
}

Noun objective_noun(const core::ObjectiveFilter& f, bool with_control) {
    Noun n;
    std::string prefix;
    if (!f.tag.name.empty() && !f.tag.this_turn) prefix += tag_words(f.tag.name) + " ";
    if (f.kind) {
        switch (*f.kind) {
            case core::ObjectiveKind::Home: prefix += "home "; break;
            case core::ObjectiveKind::Central: prefix += "central "; break;
            case core::ObjectiveKind::Expansion: prefix += "expansion "; break;
            case core::ObjectiveKind::Unspecified: break;
        }
    }
    set_noun(n, prefix, "objective", "objectives");
    if (f.index) n.definite = "objective " + std::to_string(*f.index + 1);
    switch (f.home) {
        case core::HomeFilter::Yours: n.definite = "your home objective"; break;
        case core::HomeFilter::Opponents: n.definite = "your opponent's home objective"; break;
        case core::HomeFilter::NotYours: break;
        case core::HomeFilter::NotHome: break;
        case core::HomeFilter::Any: break;
    }
    if (!f.tag.name.empty() && f.tag.this_turn) add_post(n, " " + tag_words(f.tag.name) + " this turn");
    if (with_control) {
        if (f.controlled_by == Whose::You) add_post(n, n.definite.empty() ? " you control" : ", which you control");
        if (f.controlled_by == Whose::Opponent) {
            add_post(n, n.definite.empty() ? " your opponent controls" : ", which your opponent controls");
        }
    }
    if (f.not_controlled_by == Whose::You) add_post(n, " you don't control");
    if (f.not_controlled_by == Whose::Opponent) add_post(n, " your opponent doesn't control");
    if (f.not_controlled_at_turn_start) add_post(n, " that you didn't control at the start of the turn");
    if (f.territory != Whose::Any) add_post(n, " in " + players(f.territory) + " territory");
    if (f.no_mans_land) add_post(n, " in No Man's Land");
    if (!f.not_tag.name.empty()) add_post(n, " that isn't " + tag_words(f.not_tag.name) + " yet");
    if (f.with_markers) {
        add_post(n, *f.with_markers == Whose::Any ? std::string(" with an operation marker in range")
                                                  : " with one of " + players(*f.with_markers) + " operation markers in range");
    }
    add_post(n, tag_post(f.tag));
    if (f.home == core::HomeFilter::NotYours) add_post(n, ", other than your home objective");
    if (f.home == core::HomeFilter::NotHome) add_post(n, ", other than the home objectives");
    return n;
}

std::string an_area(const core::AreaFilter& f) {
    std::string prefix = (!f.tag.name.empty() && !f.tag.this_turn) ? tag_words(f.tag.name) + " " : std::string();
    std::string s = a_or_an(prefix.empty() ? std::string("terrain") : prefix) + prefix + "terrain area";
    if (f.is_objective) s += " that is an objective";
    if (f.not_within != ScoringRegion::None) s += " wholly outside " + region(f.not_within);
    return s;
}

Noun area_noun(const core::AreaFilter& f) {
    Noun n;
    const std::string prefix = (!f.tag.name.empty() && !f.tag.this_turn) ? tag_words(f.tag.name) + " " : std::string();
    set_noun(n, prefix, "terrain area", "terrain areas");
    if (!f.tag.name.empty() && f.tag.this_turn) add_post(n, " " + tag_words(f.tag.name) + " this turn");
    if (f.is_objective) add_post(n, " that are objectives");
    if (f.not_within != ScoringRegion::None) add_post(n, " wholly outside " + region(f.not_within));
    add_post(n, tag_post(f.tag));
    return n;
}

std::string turn_text(bool previous) { return previous ? "in the previous turn" : "this turn"; }

// "your units" / "enemy units" / "units", with a tag before the noun ("condemned enemy units") unless it is this turn's.
Noun unit_noun(Whose side, const core::TagFilter& tag, const char* one, const char* many) {
    Noun n;
    std::string prefix = (!tag.name.empty() && !tag.this_turn) ? tag_words(tag.name) + " " : std::string();
    if (side == Whose::You) n.owner = "your";
    if (side == Whose::Opponent) prefix += "enemy ";
    set_noun(n, prefix, one, many);
    if (!tag.name.empty() && tag.this_turn) add_post(n, " " + tag_words(tag.name) + " this turn");
    add_post(n, tag_post(tag));
    return n;
}

const char* kNotAircraft = " (not counting AIRCRAFT or battle-shocked units)";

Noun count_noun(const ScoringCount& c, bool with_control = true) {
    switch (c.set) {
        case ScoringSet::Objectives: return objective_noun(c.objective, with_control);
        case ScoringSet::TerrainAreas: return area_noun(c.area);
        case ScoringSet::DestroyedUnits: {
            Noun n = unit_noun(c.side, c.unit_tag, "unit", "units");
            if (c.starting_strength_at_least > 0) {
                add_post(n, " with a starting strength of " + std::to_string(c.starting_strength_at_least) + " or more");
            }
            add_post(n, " destroyed " + turn_text(c.previous_turn));
            if (c.by_unit_within_range) add_post(n, " by a unit within range of " + an_objective(*c.by_unit_within_range));
            if (c.started_within_range) add_post(n, " that started the turn within range of " + an_objective(*c.started_within_range));
            if (c.started_within_area) add_post(n, " that started the turn in " + an_area(*c.started_within_area));
            return n;
        }
        case ScoringSet::LeftBattlefield: {
            Noun n = unit_noun(c.side, c.unit_tag, "unit", "units");
            if (c.starting_strength_at_least > 0) {
                add_post(n, " with a starting strength of " + std::to_string(c.starting_strength_at_least) + " or more");
            }
            add_post(n, " removed from the battlefield " + turn_text(c.previous_turn));
            return n;
        }
        case ScoringSet::Units: {
            Noun n = unit_noun(c.side, c.unit_tag, "unit", "units");
            bool placed = false;
            if (c.starting_strength_at_least > 0) {
                add_post(n, " with a starting strength of " + std::to_string(c.starting_strength_at_least) + " or more");
            }
            if (c.character) add_post(n, " with a CHARACTER model");
            if (c.model_wounds_at_least > 0) {
                add_post(n, " with a model of " + std::to_string(c.model_wounds_at_least) + " or more wounds");
            }
            if (c.wholly_within != ScoringRegion::None) { add_post(n, " wholly within " + region(c.wholly_within)); placed = true; }
            if (c.within != ScoringRegion::None) { add_post(n, " within " + region(c.within)); placed = true; }
            if (c.within_centre_in > 0.0f) { add_post(n, " within " + inches(c.within_centre_in) + " of the centre"); placed = true; }
            if (c.within_edge_in > 0.0f) { add_post(n, " within " + inches(c.within_edge_in) + " of a battlefield edge"); placed = true; }
            if (c.not_within != ScoringRegion::None) { add_post(n, " outside " + region(c.not_within)); placed = true; }
            if (c.not_within_centre_in > 0.0f) {
                add_post(n, " more than " + inches(c.not_within_centre_in) + " from the centre");
                placed = true;
            }
            if (c.within_range) { add_post(n, " within range of " + an_objective(*c.within_range)); placed = true; }
            if (c.not_within_range) { add_post(n, " not within range of " + an_objective(*c.not_within_range)); placed = true; }
            if (c.within_area_of_those_markers) { add_post(n, " in a terrain area with that marker"); placed = true; }
            if (c.also == core::AlsoUnits::Embarked) add_post(n, " on the battlefield or embarked in a TRANSPORT");
            if (c.also == core::AlsoUnits::NotDestroyed) add_post(n, " not yet destroyed");
            if (c.also == core::AlsoUnits::None && !placed) add_post(n, " on the battlefield");
            if (c.destroyed_units_of) {
                add_post(n, " that destroyed " + std::string(*c.destroyed_units_of == Whose::You ? "one of your units" : "an enemy unit") +
                                " " + turn_text(c.previous_turn));
            }
            if (c.not_aircraft_or_battle_shocked) add_post(n, kNotAircraft);
            return n;
        }
        case ScoringSet::CompletedActions: {
            Noun n = unit_noun(c.side, core::TagFilter{}, "unit", "units");
            add_post(n, " that completed " + (c.action.empty() ? std::string("an action") : "the " + c.action + " action") +
                            " " + turn_text(c.previous_turn));
            return n;
        }
        case ScoringSet::DestroyedModels: {
            Noun n = unit_noun(c.side, core::TagFilter{}, c.character ? "CHARACTER model" : "model",
                               c.character ? "CHARACTER models" : "models");
            if (c.wounds_at_least > 0) add_post(n, " with " + std::to_string(c.wounds_at_least) + " or more wounds");
            add_post(n, " destroyed " + (c.during_battle ? std::string("during the battle") : turn_text(c.previous_turn)));
            return n;
        }
        case ScoringSet::OperationMarkers: {
            Noun n;
            if (c.owner != Whose::Any) n.owner = players(c.owner);
            set_noun(n, "", "operation marker", "operation markers");
            if (c.marker_within_range) add_post(n, " within range of " + an_objective(*c.marker_within_range));
            if (c.marker_within_range_of_those) add_post(n, " within range of one of those objectives");
            if (!c.marker_within_range && !c.marker_within_range_of_those) add_post(n, " on the battlefield");
            return n;
        }
        case ScoringSet::TableQuarters: {
            Noun n;
            set_noun(n, "", "table quarter", "table quarters");
            std::string who = c.side == Whose::You ? "one of your units" : c.side == Whose::Opponent ? "an enemy unit" : "a unit";
            add_post(n, " with " + who + " wholly inside it");
            if (c.not_within_centre_in > 0.0f) add_post(n, " and more than " + inches(c.not_within_centre_in) + " from the centre");
            if (c.not_aircraft_or_battle_shocked) add_post(n, kNotAircraft);
            return n;
        }
        case ScoringSet::OppositeEdges: {
            Noun n;
            set_noun(n, "", "pair of opposite battlefield edges", "pairs of opposite battlefield edges");
            std::string who = c.side == Whose::You ? "your units" : c.side == Whose::Opponent ? "enemy units" : "units";
            add_post(n, " each with a different one of " + who + " within " + inches(c.within_edge_in));
            if (c.one_not_within != ScoringRegion::None) add_post(n, " (one of them outside " + region(c.one_not_within) + ")");
            return n;
        }
    }
    Noun n;
    set_noun(n, "", "item", "items");
    return n;
}

std::string number_word(int n) {
    static const char* const kWords[] = {"no", "one", "two", "three", "four", "five", "six"};
    return n >= 0 && n <= 6 ? kWords[n] : std::to_string(n);
}

// The noun with a quantity in front: "at least one objective", "three or more of your operation markers", "each
// enemy unit", "none of your opponent's operation markers". `those`: the rows above's items ("each of those ...").
enum class Quantity { Each, AtLeast, Exactly, Between, AtMost, All };
std::string quantified(const Noun& n, Quantity q, int a, int b, bool those) {
    if (!n.definite.empty()) return n.definite + n.post;
    const std::string owner = those ? std::string("those") : n.owner;
    const bool of = !owner.empty();
    const std::string many = (of ? owner + " " : std::string()) + n.many + n.post;
    const std::string one = n.one + n.post;
    switch (q) {
        case Quantity::Each: return of ? "each of " + many : "each " + one;
        case Quantity::All: return many;
        case Quantity::AtLeast:
            if (a <= 1) return of ? "at least one of " + many : "at least one " + one;
            return number_word(a) + " or more " + (of ? "of " + many : n.many + n.post);
        case Quantity::Exactly:
            if (a == 1) return of ? "exactly one of " + many : "exactly one " + one;
            return "exactly " + number_word(a) + " " + (of ? "of " + many : n.many + n.post);
        case Quantity::Between:
            return number_word(a) + " to " + number_word(b) + " " + (of ? "of " + many : n.many + n.post);
        case Quantity::AtMost:
            if (a == 0) return of ? "none of " + many : "no " + n.many + n.post;
            return "at most " + number_word(a) + " " + (of ? "of " + many : n.many + n.post);
    }
    return many;
}

bool plural_quantity(Quantity q, int a) {
    return !(q == Quantity::AtLeast && a <= 1) && !(q == Quantity::Exactly && a == 1);
}

// Objectives counted by control alone: "you control ..." reads better than "there is ... you control".
bool you_control(const ScoringCount& c) {
    return c.set == ScoringSet::Objectives && !c.of_those && c.objective.controlled_by == Whose::You;
}

// A test as a clause: "you control at least one objective, other than your home objective", "there are no enemy units
// within your deployment zone", "you control more objectives than your opponent".
std::string condition_text(const core::ScoringTest& t) {
    const ScoringCount& c = t.count;
    if (t.more_than) {
        const ScoringCount& o = *t.more_than;
        const bool plain = [](const core::ObjectiveFilter& f, Whose w) {
            core::ObjectiveFilter bare;
            bare.controlled_by = w;
            return f == bare;
        }(c.objective, Whose::You);
        if (c.set == ScoringSet::Objectives && o.set == ScoringSet::Objectives && plain && !c.of_those &&
            o.objective.controlled_by == Whose::Opponent) {
            core::ObjectiveFilter bare;
            bare.controlled_by = Whose::Opponent;
            if (o.objective == bare) return "you control more objectives than your opponent";
        }
        const auto all = [](const ScoringCount& x) {
            const Noun n = count_noun(x);
            return (x.of_those || !n.owner.empty() ? "of " : "") + quantified(n, Quantity::All, 0, 0, x.of_those);
        };
        return "there are more " + all(c) + " than " + all(o);
    }
    Quantity q = Quantity::AtLeast;
    int a = 1;
    int b = 0;
    if (t.at_least && t.at_most) {
        q = *t.at_least == *t.at_most ? Quantity::Exactly : Quantity::Between;
        a = *t.at_least;
        b = *t.at_most;
    } else if (t.at_least) {
        a = *t.at_least;
    } else if (t.at_most) {
        q = Quantity::AtMost;
        a = *t.at_most;
    }
    if (you_control(c)) return "you control " + quantified(count_noun(c, false), q, a, b, false);
    const Noun n = count_noun(c);
    if (!n.definite.empty()) {
        // A named objective with a tag: "your opponent's home objective is consecrated".
        if (c.set == ScoringSet::Objectives && !c.objective.tag.name.empty()) {
            return n.definite + n.post + " is " + tag_words(c.objective.tag.name);
        }
        return n.definite + n.post + " counts";
    }
    return std::string(plural_quantity(q, a) ? "there are " : "there is ") + quantified(n, q, a, b, c.of_those);
}

std::string test_text(const core::ScoringTest& t, int vp) {
    const std::string v = std::to_string(vp) + " VP";
    if (t.per) return "+" + v + " for " + quantified(count_noun(t.count), Quantity::Each, 0, 0, t.count.of_those);
    return v + " if " + condition_text(t);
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



// D-161 (playtest item 3): each card's aim in one line, in our own words (the cards are Games Workshop's; these say what
// to go for, not what the card says). Keyed by the card's name; a card without one shows none.
struct Summary {
    const char* name;
    const char* text;
};
constexpr Summary kSummaries[] = {
    // Take and Hold
    {"Battlefield Dominance", "Hold objectives: points for each one, and more for each while you also keep your home objective."},
    {"Determined Acquisition", "Take ground: points for each objective you hold, more in enemy territory, and for each one newly taken."},
    {"Immovable Object", "Hold the centre and push out: big points for each objective you hold away from home."},
    {"Inescapable Dominion", "Hold lots of objectives, more than your opponent, and end on their home objective."},
    {"Purge and Secure", "Kill units on or near objectives, hold objectives away from home and keep taking new ones."},
    // Purge the Foe
    {"Consecrate", "Each unit that destroys an enemy can consecrate an objective it stands on; score consecrated objectives and holding ground."},
    {"Destroyer's Wrath", "Destroy an enemy unit every turn, outkill your opponent and hold more objectives than them."},
    {"Meatgrinder", "Destroy enemy units, outkill your opponent and take their home objective."},
    {"Punishment", "Each turn mark one to three enemy units as condemned; score when a condemned unit is removed, and for holding ground."},
    {"Unstoppable Force", "Destroy something every turn and keep taking objectives away from home; end on a central objective."},
    // Reconnaissance
    {"Gather Intel", "Grab the centre in round 1, then use the Extract Intelligence action on objectives to leave markers."},
    {"Reconnaissance Sweep", "Spread into three or four table quarters, away from the centre, and destroy enemy units."},
    {"Search and Scour", "Hold the centre, kill units hiding in terrain, hold objectives away from home, keep the enemy out of your territory."},
    {"Surveil the Foe", "Use the Surveil the Foe action on enemy units, and step onto objectives to clear your opponent's markers."},
    {"Triangulation", "Use the Triangulate action to mark up to three objectives, and end the battle holding four or more."},
    // Disruption
    {"Death Trap", "Booby-trap terrain areas with the action, and destroy enemy units that start their turn in a trapped area."},
    {"Delaying Action", "Destroy enemy units, and hold a central and an expansion objective at the same time."},
    {"Locate and Deny", "Hide markers in terrain at the start; sweep away the others until one is left, then hold its terrain area."},
    {"Outmanoeuvre", "Take objectives away from home, worth more as the battle goes on, and 10 VP for holding their home objective."},
    {"Smoke and Mirrors", "Use the Decoy action to mark objectives, worth more in enemy territory; 10 VP if four or more are decoyed at the end."},
    // Priority Assets
    {"Extract Relic", "Sensor-sweep your opponent's markers until one is left, then hold its terrain area; kill units near objectives."},
    {"Sabotage", "Use the Sabotage action on objectives away from home, worth more in enemy territory."},
    {"Secure Asset", "Use the Secure Asset action each turn, kill units near central objectives and hold three or more objectives."},
    {"Vanguard Operation", "Use the Vanguard Operation action in enemy terrain, destroy enemy units, and end on their home objective."},
    {"Vital Link", "Hold central objectives and build markers there with the Maintain Control action; end on their home objective."},
    // Secondaries
    {"A Grievous Blow", "Destroy big enemy units (a starting strength of 13 or more)."},
    {"A Tempting Target", "Hold the No Man's Land objective your opponent picks for you."},
    {"Assassination", "Destroy enemy CHARACTER models."},
    {"Beacon", "Get the unit you pick out of your deployment zone (more VP out of your territory) and keep it alive."},
    {"Behind Enemy Lines", "Get units wholly into your opponent's deployment zone."},
    {"Bring It Down", "Destroy enemy models with 10 or more wounds."},
    {"Burden of Trust", "Leave a unit guarding each objective you hold and keep it there through your opponent's turn."},
    {"Centre Ground", "Stand within 3\" of the centre with no enemy unit close to it."},
    {"Cleanse", "Use the Cleanse action on objectives away from home."},
    {"Defend Stronghold", "Keep your home objective, and your deployment zone clear of enemies, through your opponent's turn."},
    {"Display of Might", "Have more units than your opponent wholly in No Man's Land."},
    {"Engage on All Fronts", "Have units in three or four table quarters, away from the centre."},
    {"Forward Position", "Hold your opponent's home objective, or every expansion objective."},
    {"No Prisoners", "Destroy enemy units."},
    {"Outflank", "Get units close to the battlefield edges outside your territory; more VP on opposite edges."},
    {"Overwhelming Force", "Destroy enemy units that start their turn on objectives."},
    {"Plunder", "Use the Plunder action in a terrain area outside your territory."},
    {"Secure No Man's Land", "Hold two or more objectives in No Man's Land."},
};

}  // namespace

std::string card_summary(const std::string& name) {
    for (const Summary& x : kSummaries) {
        if (name == x.name) return x.text;
    }
    return "";
}

std::string count_text(const ScoringCount& count) {
    return quantified(count_noun(count), Quantity::All, 0, 0, count.of_those);
}

std::string row_text(const core::ScoringRow& row) {
    std::string s;
    if (row.link == core::RowLink::Or) s = "or instead: ";
    if (row.link == core::RowLink::Cumulative) s = "plus: ";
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
    if (block.trigger == core::ScoringTrigger::EndOfBattle) {
        s = "At the end of the battle";  // D-161
    } else {
        s += ", " + trigger_text(block.trigger);
    }
    if (block.last_round_at_end_of_your_turn) s += " (in the last battle round: at the end of your turn instead)";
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
    if (r.for_each_unit_tagged.size() > 0) s += ", for each of your " + tag_words(r.for_each_unit_tagged) + " units";
    if (r.for_each_objective) s += ", for each objective";
    s += ": ";
    if (core::is_selection(r.when)) {
        // D-161: "select up to 1 of your units on the battlefield", "your opponent selects 1 objective in No Man's Land".
        std::vector<std::string> from;
        for (const ScoringCount& c : r.select) {
            const Noun n = count_noun(c);
            std::string amount = r.min == r.max ? number_word(r.max)
                                 : r.min == 0   ? "up to " + number_word(r.max)
                                                : number_word(r.min) + " to " + number_word(r.max);
            const bool one = r.max == 1;
            const std::string owner = c.of_those ? std::string("those") : n.owner;
            if (!n.definite.empty()) {
                from.push_back(n.definite + n.post);
            } else if (!owner.empty()) {
                from.push_back(amount + " of " + owner + " " + n.many + n.post);
            } else {
                from.push_back(amount + " " + (one ? n.one : n.many) + n.post);
            }
        }
        s += std::string(r.opponent_selects ? "your opponent selects " : "select ") + join(from, ", or ");
        if (!r.otherwise.empty()) {
            std::vector<std::string> other;
            for (const ScoringCount& c : r.otherwise) {
                const Noun n = count_noun(c);
                other.push_back(number_word(r.otherwise_count) + " " + (r.otherwise_count == 1 ? n.one : n.many) + n.post);
            }
            s += " (if you can't, " + join(other, ", or ") + " instead)";
        }
    }
    std::vector<std::string> effects;
    // "each time" rules act on the friendly unit.
    const bool select = core::is_selection(r.when);
    const std::string it = !select ? "that unit" : r.max == 1 ? "it" : "each";
    if (!r.tag.empty()) effects.push_back("mark " + it + " as " + tag_words(r.tag) + lifetime_text(r.lifetime));
    if (r.place_marker) effects.emplace_back("place one of your operation markers on " + it);
    if (r.remove_unit_tag) effects.push_back("the unit stops being " + tag_words(r.for_each_unit_tagged));
    if (r.remove_opponents_markers) {
        effects.push_back("remove your opponent's operation markers in range of each objective " + it + " is in range of");
    }
    if (!effects.empty()) s += (select ? "; " : "") + join(effects, "; ");
    return s;
}

std::vector<std::string> card_lines(const core::ScoringCard& card, int battle_rounds) {
    std::vector<std::string> out;
    if (std::string aim = card_summary(card.name); !aim.empty()) out.push_back("Aim: " + aim);  // D-161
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
    if (std::string aim = card_summary(card.name); !aim.empty()) out.push_back("Aim: " + aim);  // D-161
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
