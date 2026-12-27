#include "mission_view.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <map>
#include <tuple>
#include <utility>

#include "card_text.hpp"
#include "core/geometry/oval.hpp"
#include "core/geometry/terrain_shape.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/scoring.hpp"
#include "core/rules/scoring_forecast.hpp"
#include "core/rules/secondaries.hpp"
#include "core/rules/unit_actions.hpp"
#include "core/state/battlefield_roles.hpp"
#include "core/state/mission_pack.hpp"
#include "core/geometry/units.hpp"
#include "core/state/objectives.hpp"
#include "core/state/queries.hpp"
#include "unit_style.hpp"

namespace wh40k::client {
namespace {

using core::Side;

std::string side_label(Side s) { return s == Side::A ? "Side A" : "Side B"; }

std::string lifetime_text(const core::MissionTag& t) {
    switch (t.lifetime) {
        case core::TagLifetime::Battle: return "";
        case core::TagLifetime::EndOfTurn: return ", until the end of the turn";
        case core::TagLifetime::StartOfOwnersNextTurn: return ", until the start of " + side_label(t.owner) + "'s next turn";
    }
    return "";
}

// A tag's data name as words: "tempting_target" reads "tempting target".
std::string tag_label(std::string name) {
    std::replace(name.begin(), name.end(), '_', ' ');
    return name;
}

bool contains(const std::vector<std::string>& v, const std::string& s) { return std::find(v.begin(), v.end(), s) != v.end(); }

// Look A part 8 (D-190): a block's moment in a few words (in the last battle round, "or the end of your turn in the
// fifth battle round" reads as the end of your turn, as core's block_due scores it).
std::string trigger_words(const core::GameState& state, const core::ScoringBlock& b) {
    using T = core::ScoringTrigger;
    const T t = b.trigger;
    if (t == T::EndOfYourTurn) return "end of your turn";
    if (t == T::EndOfYourCommandPhase) {
        if (b.last_round_at_end_of_your_turn && state.flow.battle_round == state.battle_rounds) return "end of your turn";
        return "end of your Command phase";
    }
    if (t == T::StartOfYourCommandPhase) return "start of your Command phase";
    if (t == T::EndOfATurn) return "end of each turn";
    if (t == T::EndOfOpponentsTurn || t == T::EndOfOpponentsTurnOrLastRound) return "end of their turn";
    if (t == T::EndOfBattle) return "end of the battle";
    return "";
}

// The scoring moments of a battle round in order, each with its turn in the round (0: the first, 1: the second).
struct RoundMoment {
    int turn = 0;
    core::ScoringMoment moment = core::ScoringMoment::EndOfTurn;
};
constexpr std::array<RoundMoment, 7> kRoundMoments{{
    {0, core::ScoringMoment::StartOfCommandPhase},
    {0, core::ScoringMoment::EndOfCommandPhase},
    {0, core::ScoringMoment::EndOfTurn},
    {1, core::ScoringMoment::StartOfCommandPhase},
    {1, core::ScoringMoment::EndOfCommandPhase},
    {1, core::ScoringMoment::EndOfTurn},
    {1, core::ScoringMoment::EndOfLastRound},
}};

// How many of kRoundMoments the engine has scored already this battle round, by the stage now: the start of the
// Command phase is scored on entering it, its end on leaving it, the End of Turn step's scoring on entering it (or, with
// a secondary deck, before its secondary decisions: end_of_turn_rules_done), the end of the last battle round on
// entering the End of Battle Round step.
std::size_t moments_scored(const core::GameState& state) {
    const core::Stage stage = state.flow.stage;
    if (stage == core::Stage::StartOfBattleRound) return 0;
    if (stage == core::Stage::EndOfBattleRound) return kRoundMoments.size();
    const std::size_t base = state.flow.turn_in_round == 0 ? 0 : 3;
    if (stage == core::Stage::StartOfTurn) return base;
    if (stage == core::Stage::EndOfTurn) return base + (state.flow.end_of_turn_rules_done ? 3 : 2);
    const core::Phase phase = core::phase_of(stage);
    if (phase == core::Phase::Command) return base + 1;
    if (phase != core::Phase::None) return base + 2;
    return base;
}

// Where a block of a card of `side` stands this battle round, by core's block_due at each moment: whether every moment
// it is scored at has passed, whether the next one is in the turn in progress, and that moment's place in the round
// (kRoundMoments' index; after them for the end of the battle), the order the engine scores in.
struct BlockTiming {
    bool passed = false;
    bool this_turn = false;
    std::size_t moment = kRoundMoments.size();
};
// `achieving`: the moment of a Tactical secondary card's waiting Achieve decision (Secondaries::due): the moment it was
// offered at has been scored, but its VP come only when its player achieves it, so a block due at that moment stays
// open, this turn (achieving scores only the blocks due at it: score_card_due_blocks).
BlockTiming block_timing(const core::GameState& state, const core::ScoringBlock& b, core::Side side,
                         std::optional<core::ScoringMoment> achieving) {
    BlockTiming t;
    if (b.trigger == core::ScoringTrigger::EndOfBattle) return t;  // after the last battle round: never this turn
    const std::size_t scored = moments_scored(state);
    if (achieving && core::block_due(state, b, side, *achieving, core::turn_side(state))) {
        t.this_turn = true;
        t.moment = scored > 0 ? scored - 1 : 0;
        return t;
    }
    bool any_due = false;
    for (std::size_t k = 0; k < kRoundMoments.size(); ++k) {
        const RoundMoment& m = kRoundMoments[k];
        // The engine scores the end of the last battle round only in the last battle round.
        if (m.moment == core::ScoringMoment::EndOfLastRound && state.flow.battle_round != state.battle_rounds) continue;
        const core::Side turn_side = m.turn == 0 ? state.first_turn : core::opponent(state.first_turn);
        if (!core::block_due(state, b, side, m.moment, turn_side)) continue;
        any_due = true;
        if (k < scored) continue;
        t.this_turn = m.turn == state.flow.turn_in_round;
        t.moment = k;
        return t;  // its next moment is still to come
    }
    t.passed = any_due;
    return t;
}

// The moment `side`'s card `name` waits at for its player's Achieve decision, if it does.
std::optional<core::ScoringMoment> achieve_waiting(const core::GameState& state, core::Side side,
                                                   const std::string& name) {
    if (!state.mission || !state.mission->secondaries) return std::nullopt;
    for (const core::SecondaryDue& d : state.mission->secondaries->due) {
        if (d.side == side && d.step == core::SecondaryStep::Achieve && d.card == name) {
            return static_cast<core::ScoringMoment>(d.moment);
        }
    }
    return std::nullopt;
}

// The VP a row's words state: "+3 VP per ..." reads "+3 VP each", "5 VP if ..." reads "5 VP"; empty without.
std::string stated_vp(const std::string& text) {
    std::size_t i = text.rfind("or instead: ", 0) == 0 ? 12 : text.rfind("plus: ", 0) == 0 ? 6 : 0;
    const bool plus = i < text.size() && text[i] == '+';
    if (plus) ++i;
    const std::size_t digits = i;
    while (i < text.size() && text[i] >= '0' && text[i] <= '9') ++i;
    if (i == digits || text.compare(i, 3, " VP") != 0) return "";
    const std::string n = text.substr(digits, i - digits);
    const bool each = text.compare(i, 8, " VP for ") == 0 || text.compare(i, 8, " VP per ") == 0;
    return (plus ? "+" : "") + n + " VP" + (each ? " each" : "");
}

// The same without its words, for the column of numbers: "3", "4 ea".
std::string offered_vp(const std::string& text) {
    std::string s = stated_vp(text);
    if (!s.empty() && s[0] == '+') s.erase(0, 1);
    if (const std::size_t at = s.find(" VP each"); at != std::string::npos) return s.substr(0, at) + " ea";
    if (const std::size_t at = s.find(" VP"); at != std::string::npos) return s.substr(0, at);
    return s;
}

// The VP an offer's number states ("4 ea": 4); 0 without.
int offer_number(const std::string& offer) {
    int n = 0;
    for (std::size_t i = 0; i < offer.size() && offer[i] >= '0' && offer[i] <= '9'; ++i) n = n * 10 + (offer[i] - '0');
    return n;
}

// Why a row about objectives gives nothing now: who holds the ones that would achieve it, two names at most.
std::string at_risk_reason(const core::GameState& state, core::Side side, const std::vector<std::size_t>& objectives) {
    std::string names;
    bool theirs = true;
    bool nobodys = true;
    std::size_t n = 0;
    for (const std::size_t o : objectives) {
        if (o >= state.mission->objectives.size()) continue;
        const auto& x = state.mission->objectives[o];
        theirs = theirs && x.controller == core::opponent(side);
        nobodys = nobodys && !x.controller;
        if (++n <= 2) names += (names.empty() ? "" : ", ") + x.name;
    }
    if (n == 0) return "";
    if (n > 2) names += " +" + std::to_string(n - 2);
    if (theirs) return names + (n == 1 ? " is theirs" : ": theirs");
    if (nobodys) return "Nobody holds " + names;  // empty or contested (14.02)
    return names + ": not yours";
}

std::string counted_names(const core::GameState& state, const core::ScoringCount& count,
                          const std::vector<std::uint32_t>& items) {
    std::vector<std::string> names;
    for (const std::uint32_t item : items) {
        if (count.set == core::ScoringSet::Objectives && item < state.mission->objectives.size()) {
            names.push_back(state.mission->objectives[item].name);
        } else if (count.set == core::ScoringSet::Units) {
            names.push_back(unit_display_name(state, core::UnitId{item}));
        } else {
            return "";
        }
    }
    std::string out;
    for (std::size_t n = 0; n < names.size() && n < 3; ++n) out += (n == 0 ? "" : ", ") + names[n];
    if (names.size() > 3) out += " +" + std::to_string(names.size() - 3) + " more";
    return out;
}

}  // namespace

// Look A (D-190, layout pass 2): a row's words in the mockups' short form ("Hold a central objective"), the card's whole
// wording staying the row's hover: "you control" reads "hold", counts read as numbers, "there is" goes.
std::string short_words(std::string text) {
    static const std::array<std::pair<const char*, const char*>, 15> kSwaps{{
        {"There is exactly ", "Exactly "},
        {"there is exactly ", "exactly "},
        {"There are no ", "No "},
        {"there are no ", "no "},
        {"There are ", ""},
        {"there are ", ""},
        {"There is ", ""},
        {"there is ", ""},
        {"You control ", "Hold "},
        {"you control", "you hold"},
        {"two or more ", "2+ "},
        {"three or more ", "3+ "},
        {"four or more ", "4+ "},
        {"your opponent's ", "their "},
        {", other than your home objective", " but your home"},
    }};
    if (text.rfind("you control ", 0) == 0) text.replace(0, 12, "hold ");
    for (const auto& [from, to] : kSwaps) {
        for (std::size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + std::string(to).size())) {
            text.replace(at, std::string(from).size(), to);
        }
    }
    // "at least one" reads "a" ("an" before a vowel); "at least one of your units" stays as it is.
    const std::string one = "at least one ";
    for (std::size_t at = text.find(one); at != std::string::npos; at = text.find(one, at + 1)) {
        if (text.compare(at + one.size(), 3, "of ") == 0) continue;
        const char next = at + one.size() < text.size() ? text[at + one.size()] : ' ';
        const bool vowel = std::string("aeiouAEIOU").find(next) != std::string::npos;
        text.replace(at, one.size(), vowel ? "an " : "a ");
    }
    return text;
}

namespace {

// D-190 part 25 (the reviewer's recheck: long rows were cut before the part that matters): a long condition of the
// cards' in a few words, so it fits the Mission panel's two lines; the exact wording is the row's hover, as the rest.
std::string short_phrases(std::string text) {
    static const std::vector<std::pair<std::string, std::string>> kPhrases{
        {" (not counting AIRCRAFT or battle-shocked units)", ""},
        {"no expansion objectives you don't control, if an expansion objective", "hold every expansion objective"},
        {"exactly three table quarters", "exactly 3 table quarters"},
        {"table quarters with one of your units wholly inside it and more than 6\" from the centre",
         "quarters with a unit, 6\"+ from the centre"},
        {"more of your units wholly within No Man's Land than enemy units wholly within No Man's Land",
         "more units in No Man's Land than they have"},
        {"an enemy unit surveilled this turn not within range of an objective with an operation marker in range",
         "a surveilled unit, not on an objective with a marker"},
        {"exactly one of your operation markers on the battlefield, if at least one of your units in a terrain area with that "
         "marker and no enemy units in a terrain area with that marker",
         "one of your markers left, your unit and no enemy in its area"},
        {"exactly one of their operation markers on the battlefield, if at least one of your units in a terrain area with that "
         "marker and no enemy units in a terrain area with that marker",
         "one of their markers left, your unit and no enemy in its area"},
        {"a pair of opposite battlefield edges each with a different one of your units within 6\" (one of them outside your "
         "territory)",
         "units within 6\" of two opposite edges, one outside your territory"},
        {"more enemy units destroyed this turn than of your units destroyed in the previous turn",
         "destroy more units than you lost last turn"},
        {"an enemy CHARACTER model destroyed during the battle, if no enemy units with a CHARACTER model not yet destroyed",
         "every enemy CHARACTER destroyed"},
        {"each of those enemy CHARACTER models with 4 or more wounds destroyed this turn", "each of them with 4+ wounds"},
        {"each of those objectives but your home, if you hold your home objective", "each of them but your home, if you hold home"},
        {" of the centre, if no enemy units within 3\" of the centre", " of the centre, no enemy within 3\""},
        {" of the centre, if no enemy units within 6\" of the centre", " of the centre, no enemy within 6\""},
        {"t least one of your beacon units", " beacon unit"},
        {"t least one of your units that completed the ", " unit completed "},
        {"each of your units that completed the ", "each unit that completed "},
        {" action this turn", " this turn"},
        {"t least one of your units", " unit"},
        {" of a battlefield edge", " of an edge"},
        {" destroyed this turn that started the turn within range of ", " destroyed that began the turn on "},
        {" destroyed this turn that started the turn in ", " destroyed that began the turn in "},
        {" destroyed this turn by a unit within range of ", " destroyed by a unit on "},
        {" that you didn't control at the start of the turn but your home", " you took this turn, not your home"},
        {" with a starting strength of 13 or more", " of 13+ models"},
        {" or more wounds", "+ wounds"},
        {"operation markers", "markers"},
        {"while the unit guarding it stays in range", "its guard in range"},
        {"each of your units wholly within ", "each unit wholly in "},
        {"each objective you hold you took this turn, not your home", "each objective you took this turn, not your home"},
        {"each of those units within range of an objective in their territory", "each of them on an objective in their territory"},
        {" within range of one of those objectives", " on one of them"},
        {" within range of their home objective", " on their home objective"},
        {" enemy unit destroyed that began", " enemy unit killed that began"},
    };
    for (const auto& [from, to] : kPhrases) {
        // The first letter in either case: a phrase starts a row, or follows "Or: ".
        for (const bool upper_case : {false, true}) {
            std::string a = from;
            std::string b = to;
            const auto capital = [](std::string& w) {
                if (!w.empty() && w[0] >= 'a' && w[0] <= 'z') w[0] = static_cast<char>(w[0] - 'a' + 'A');
            };
            if (upper_case) {
                const std::string as_is = a;
                capital(a);
                capital(b);
                if (a == as_is) continue;
            }
            for (std::size_t at = text.find(a); at != std::string::npos; at = text.find(a, at + b.size())) {
                text.replace(at, a.size(), b);
            }
        }
    }
    return text;
}

}  // namespace

// A row's words without the VP the panel shows beside them: "3 VP if you control ..." reads "You control ...", "+5 VP for
// each objective ..." reads "Each objective ...", "or instead: 5 VP if ..." reads "Or: ...".
std::string brief_row(std::string text) {
    std::string lead;
    for (const char* p : {"or instead: ", "plus: "}) {
        if (text.rfind(p, 0) == 0) {
            lead = text.rfind("or", 0) == 0 ? "Or: " : "Plus: ";
            text.erase(0, std::string(p).size());
        }
    }
    std::size_t i = 0;
    if (i < text.size() && text[i] == '+') ++i;
    while (i < text.size() && text[i] >= '0' && text[i] <= '9') ++i;
    if (text.compare(i, 4, " VP ") == 0) {
        i += 4;
        if (text.compare(i, 3, "if ") == 0) {
            i += 3;
        } else if (text.compare(i, 4, "for ") == 0) {
            i += 4;
        }
        text.erase(0, i);
    }
    text = short_phrases(short_words(text));
    if (lead.empty() && !text.empty() && text[0] >= 'a' && text[0] <= 'z') text[0] = static_cast<char>(text[0] - 'a' + 'A');
    return lead + text;
}

namespace {

// The VP each row of each card gave this battle round, read from the session's log (core's MissionVpScored, one per row
// scored, after the round's BattleRoundStarted); `known` is false when the log doesn't reach back to the round's start
// (a game loaded mid-round), and the card's VP this round are then shown once instead.
struct RowScores {
    bool known = false;
    std::map<std::tuple<std::size_t, std::size_t, std::size_t>, int> vp;  // (card, block, row) -> VP this round
};
RowScores row_scores_this_round(const std::vector<LogEntry>* log, int round) {
    RowScores out;
    if (log == nullptr) return out;
    std::vector<const core::event::MissionVpScored*> seen;
    for (auto it = log->rbegin(); it != log->rend() && !out.known; ++it) {
        for (auto e = it->events.rbegin(); e != it->events.rend(); ++e) {
            if (const auto* r = std::get_if<core::event::BattleRoundStarted>(&*e); r != nullptr && r->round == round) {
                out.known = true;
                break;
            }
            if (const auto* v = std::get_if<core::event::MissionVpScored>(&*e)) seen.push_back(v);
        }
    }
    if (!out.known) return out;
    for (const core::event::MissionVpScored* v : seen) out.vp[{v->card, v->block, v->row}] += v->vp;
    return out;
}

// What `side` can still gain from cards of `kind` (the mission's source caps, as score_block applies them).
int source_room(const core::GameState& state, core::Side side, core::CardKind kind) {
    const core::Mission& m = *state.mission;
    const core::VpCap& cap = kind == core::CardKind::Primary ? m.vp_caps.primary : m.vp_caps.secondary;
    int battle = 0;
    int in_round = 0;
    const int round = state.flow.battle_round;
    for (const core::ScoringCard& c : m.cards) {
        if (c.side != side || c.kind != kind) continue;
        for (std::size_t r = 0; r < c.vp_by_round.size(); ++r) {
            battle += c.vp_by_round[r];
            if (static_cast<int>(r) + 1 == round) in_round += c.vp_by_round[r];
        }
    }
    int room = std::numeric_limits<int>::max();
    if (cap.battle) room = std::min(room, std::max(0, *cap.battle - battle));
    if (cap.round) room = std::min(room, std::max(0, *cap.round - in_round));
    return room;
}

// A row whose moments are still to come this battle round: what it would give before any cap, and where it is scored
// (the allowances are shared in the engine's scoring order, allocate_pending).
struct PendingRow {
    std::size_t card = 0;   // index into Mission::cards
    std::size_t block = 0;
    std::size_t row = 0;    // index into the card's rows
    std::size_t moment = 0; // BlockTiming::moment
    int raw = 0;            // evaluate_block's VP, before any cap
    bool this_turn = false;
    // Another row of its `or` chain gives VP now (evaluate_block gives a chain only its highest achieved row): this row
    // gives nothing, but the chain is not at risk.
    bool superseded = false;
    std::size_t block_row = 0;            // index into the block's rows
    std::vector<std::uint32_t> counted;   // the objectives it counts now (a count of objectives), else empty
};

std::vector<MissionRowView> card_rows_now(const core::GameState& state, std::size_t ci, const RowScores& scores,
                                          std::vector<PendingRow>& pending) {
    const core::ScoringCard& c = state.mission->cards[ci];
    std::vector<MissionRowView> out;
    const int round = state.flow.battle_round;
    if (!c.active || state.result || round < 1 || round > state.battle_rounds) return out;
    const std::size_t r = static_cast<std::size_t>(round - 1);
    const int scored_this_round = r < c.vp_by_round.size() ? c.vp_by_round[r] : 0;
    // The card's VP this battle round, shown once (on the first row of its first block whose moments have passed): the
    // card's VP are kept per battle round, not per block or row.
    bool scored_shown = false;
    const std::optional<core::ScoringMoment> achieving =
        c.kind == core::CardKind::Secondary ? achieve_waiting(state, c.side, c.name) : std::nullopt;
    for (std::size_t bi = 0; bi < c.blocks.size(); ++bi) {
        const core::ScoringBlock& b = c.blocks[bi];
        const int last = b.last_round == 0 ? state.battle_rounds : b.last_round;
        if (round < b.first_round || round > last) continue;
        if (b.trigger == core::ScoringTrigger::EndOfBattle && round != state.battle_rounds) continue;
        const std::vector<core::RowOutcome> outcomes = core::evaluate_block(state, c.side, b);
        const BlockTiming timing = block_timing(state, b, c.side, achieving);
        const bool passed = timing.passed;
        // Whether each row's `or` chain (a row and the `or` rows after it) gives VP now.
        std::vector<bool> chain_gives(b.rows.size(), false);
        for (std::size_t g = 0; g < b.rows.size();) {
            std::size_t end = g + 1;
            while (end < b.rows.size() && b.rows[end].link == core::RowLink::Or) ++end;
            bool gives = false;
            for (std::size_t k = g; k < end && k < outcomes.size(); ++k) gives = gives || outcomes[k].vp > 0;
            for (std::size_t k = g; k < end; ++k) chain_gives[k] = gives;
            g = end;
        }
        for (std::size_t i = 0; i < b.rows.size(); ++i) {
            MissionRowView v;
            v.text = row_text(b.rows[i]);
            v.brief = brief_row(v.text);
            // The same condition at two moments (Display of Might): each says whose turn it is scored in.
            const auto same_elsewhere = [&](const core::ScoringBlock& other) {
                return other.trigger != b.trigger && std::any_of(other.rows.begin(), other.rows.end(), [&](const core::ScoringRow& row) {
                    return brief_row(row_text(row)) == v.brief;
                });
            };
            if (std::any_of(c.blocks.begin(), c.blocks.end(), same_elsewhere)) {
                if (b.trigger == core::ScoringTrigger::EndOfYourTurn) v.brief = "Your turn: " + v.brief;
                if (b.trigger == core::ScoringTrigger::EndOfOpponentsTurn) v.brief = "Their turn: " + v.brief;
            }
            v.offer = offered_vp(v.text);
            if (passed) v.offer.clear();  // nothing more to win from it this battle round
            v.when = trigger_words(state, b);
            if (passed && scores.known) {
                // Its moments have passed this round: what this row gave.
                const auto found = scores.vp.find({ci, bi, i});
                v.vp = found == scores.vp.end() ? 0 : found->second;
                v.status = v.vp > 0 ? RowStatus::Scored : RowStatus::Later;
            } else if (passed) {
                // Its moments have passed and the log doesn't say which row gave what: the card's VP this round, once.
                v.status = scored_this_round > 0 ? RowStatus::Scored : RowStatus::Later;
                v.vp = scored_this_round > 0 && !scored_shown ? scored_this_round : 0;
                if (v.vp > 0) scored_shown = true;
            } else {
                // Its VP and status come from allocate_pending, once every card of the side is read.
                const int raw = i < outcomes.size() ? outcomes[i].vp : 0;
                PendingRow p{ci, bi, out.size(), timing.moment, raw,
                             timing.this_turn && core::turn_side(state) == c.side, raw <= 0 && chain_gives[i], i, {}};
                if (i < outcomes.size() && b.rows[i].test.count.set == core::ScoringSet::Objectives) {
                    p.counted = outcomes[i].items;
                }
                pending.push_back(std::move(p));
                if (i < outcomes.size()) v.counting = counted_names(state, b.rows[i].test.count, outcomes[i].items);
                v.this_turn = timing.this_turn && core::turn_side(state) == c.side;
            }
            out.push_back(std::move(v));
        }
    }
    return out;
}

// The pending rows of one side's cards, in the engine's scoring order (the moment, then the card, block and row, as
// score_mission goes through Mission::cards), each given what is left of its block's "up to", its card's cap and its
// source's battle and battle-round caps (as score_block applies them; Mission::vp_caps), shared with the rows before it.
// A row that can gain nothing more is Later, never At risk: nothing it could do would score.
void allocate_pending(const core::GameState& state, core::Side side, std::vector<PendingRow> pending,
                      std::vector<CardVpView>& cards) {
    const core::Mission& m = *state.mission;
    std::stable_sort(pending.begin(), pending.end(), [](const PendingRow& x, const PendingRow& y) {
        return std::tie(x.moment, x.card, x.block, x.row) < std::tie(y.moment, y.card, y.block, y.row);
    });
    constexpr int kNone = std::numeric_limits<int>::max();
    std::map<std::size_t, int> card_room;
    std::map<std::pair<std::size_t, std::size_t>, int> block_room;
    std::array<int, 2> source{source_room(state, side, core::CardKind::Primary),
                              source_room(state, side, core::CardKind::Secondary)};
    for (const PendingRow& p : pending) {
        const core::ScoringCard& c = m.cards[p.card];
        if (!card_room.contains(p.card)) {
            int room = kNone;
            if (c.cap) {
                int total = 0;
                for (const int vp : c.vp_by_round) total += vp;
                room = std::max(0, *c.cap - total);
            }
            card_room[p.card] = room;
        }
        const std::pair<std::size_t, std::size_t> bk{p.card, p.block};
        if (!block_room.contains(bk)) {
            const core::ScoringBlock& b = c.blocks[p.block];
            block_room[bk] = b.cap ? *b.cap : kNone;
        }
        int& src = source[c.kind == core::CardKind::Primary ? 0 : 1];
        const int avail = std::min({card_room[p.card], block_room[bk], src});
        const int vp = std::min(std::max(0, p.raw), avail);
        card_room[p.card] -= card_room[p.card] == kNone ? 0 : vp;
        block_room[bk] -= block_room[bk] == kNone ? 0 : vp;
        src -= src == kNone ? 0 : vp;
        for (CardVpView& cv : cards) {
            if (cv.card != p.card || p.row >= cv.rows.size()) continue;
            MissionRowView& v = cv.rows[p.row];
            v.vp = vp;
            v.status = vp > 0                                           ? RowStatus::OnTrack
                       : (avail > 0 && p.this_turn && !p.superseded) ? RowStatus::AtRisk
                                                                       : RowStatus::Later;
            if (vp == 0 && avail <= 0) {
                v.counting.clear();
                v.offer.clear();  // the caps leave it nothing
            }
            // The plan's marks on the board: the objectives an on-track row counts, or those whose control would
            // achieve a row at risk (core's objectives_for_row).
            if (v.status == RowStatus::OnTrack) {
                v.objectives.assign(p.counted.begin(), p.counted.end());
            } else if (v.status == RowStatus::AtRisk) {
                v.objectives = core::objectives_for_row(state, p.card, p.block, p.block_row);
                v.reason = at_risk_reason(state, side, v.objectives);
            }
        }
    }
    // The rows at risk share what those on track leave of the same caps, in the same order (open_vp); the alternatives
    // of one `or` chain share one allowance, as at most one of them gives VP.
    std::optional<std::pair<std::size_t, std::size_t>> chain_block;  // the chain's block
    int chain_took = 0;                                              // what its best row so far took
    for (const PendingRow& p : pending) {
        const std::pair<std::size_t, std::size_t> bk{p.card, p.block};
        const core::ScoringCard& c = m.cards[p.card];
        if (chain_block != bk || c.blocks[p.block].rows[p.block_row].link != core::RowLink::Or) {
            chain_block = bk;
            chain_took = 0;
        }
        int& src = source[c.kind == core::CardKind::Primary ? 0 : 1];
        for (CardVpView& cv : cards) {
            if (cv.card != p.card || p.row >= cv.rows.size()) continue;
            MissionRowView& v = cv.rows[p.row];
            if (v.status != RowStatus::AtRisk) continue;
            const int left = std::min({card_room[p.card], block_room[bk], src});
            v.room = left == kNone ? kNone : left + chain_took;
            const int more = std::max(0, std::min(offer_number(v.offer), *v.room) - chain_took);
            for (int* room : {&card_room[p.card], &block_room[bk], &src}) *room -= *room == kNone ? 0 : more;
            chain_took += more;
        }
    }
}

CardVpView card_view(const core::GameState& state, std::size_t i, const core::SecondaryHand* hand,
                     const RowScores& scores, std::vector<PendingRow>& pending) {
    const core::ScoringCard& c = state.mission->cards[i];
    CardVpView v;
    v.card = i;
    v.name = c.name;
    v.primary = c.kind == core::CardKind::Primary;
    v.active = c.active;
    v.fixed = !v.primary && hand != nullptr && hand->mode == core::SecondaryMode::Fixed;
    v.vp_by_round.assign(static_cast<std::size_t>(std::max(0, state.battle_rounds)), 0);
    for (std::size_t r = 0; r < c.vp_by_round.size(); ++r) {
        if (r < v.vp_by_round.size()) v.vp_by_round[r] = c.vp_by_round[r];
        v.total += c.vp_by_round[r];
    }
    if (c.active) {
        v.status = "active";
    } else if (hand != nullptr && contains(hand->achieved, c.name)) {
        v.status = "achieved";
    } else if (hand != nullptr && contains(hand->discarded, c.name)) {
        v.status = "discarded";
    } else {
        v.status = "set aside";  // WHEN DRAWN: shuffled back into the deck
    }
    v.lines = card_lines(c, state.battle_rounds);
    v.rows = card_rows_now(state, i, scores, pending);
    return v;
}

std::string cap_text(const char* what, const core::VpCap& cap) {
    std::string s = std::string(what) + ": up to ";
    if (cap.battle) s += std::to_string(*cap.battle) + " VP";
    if (cap.battle && cap.round) s += ", ";
    if (cap.round) s += std::to_string(*cap.round) + " VP a battle round";
    return s;
}

core::Position unit_middle(const core::Unit& u) {
    float x = 0.0f;
    float y = 0.0f;
    for (const core::Model& m : u.models) {
        x += m.position.x;
        y += m.position.y;
    }
    const float n = static_cast<float>(u.models.size());
    return core::Position{x / n, y / n, 0.0f};
}

// Where a subject's marks are drawn, or nullopt (a unit not on the battlefield, an index out of range).
std::optional<core::Position> subject_point(const core::GameState& state, const core::MissionSubject& s) {
    switch (s.kind) {
        case core::SubjectKind::Objective:
            if (s.index < state.mission->objectives.size()) return state.mission->objectives[s.index].centre;
            break;
        case core::SubjectKind::TerrainArea:
            if (s.index < state.terrain.size()) return core::shape_inner_point(state.terrain[s.index].shape);
            break;
        case core::SubjectKind::Unit:
            if (const core::Unit* u = state.find_unit(core::UnitId{s.index}); u != nullptr && !u->models.empty()) {
                return unit_middle(*u);
            }
            break;
    }
    return std::nullopt;
}

const core::MissionState* mission_state(const core::GameState& state) {
    return state.mission && state.mission->state ? &*state.mission->state : nullptr;
}

}  // namespace

std::optional<MissionPanelView> mission_panel_view(const core::GameState& state, const std::vector<LogEntry>* log) {
    if (!state.mission || (state.mission->cards.empty() && !core::is_mission_pack(state))) return std::nullopt;
    const core::Mission& m = *state.mission;
    MissionPanelView v;
    v.mission = m.name.empty() ? std::string("Mission") : m.name;
    if (m.pack) v.layout = m.pack->layout;
    v.battle_rounds = state.battle_rounds;
    const core::VpTally tally = state.result && state.result->vp ? *state.result->vp : core::vp_tally(state);
    // Step 5: the roles are decided once the roll-off's stage is over (a scenario with a map has them from the start).
    const bool roles_known = state.attacker.has_value() &&
                             !(m.pack && (state.flow.stage == core::Stage::NotStarted ||
                                          state.flow.stage == core::Stage::DetermineRoles));
    const bool with_secondaries = core::has_secondaries(state);
    // Step 6: secret until both have chosen.
    const bool both_chosen = with_secondaries &&
                             core::secondary_hand(state, Side::A)->mode != core::SecondaryMode::Undecided &&
                             core::secondary_hand(state, Side::B)->mode != core::SecondaryMode::Undecided;
    const RowScores scores = row_scores_this_round(log, state.flow.battle_round);
    for (const Side side : {Side::A, Side::B}) {
        const std::size_t si = core::side_index(side);
        SideMissionView& s = v.sides[si];
        s.side = side;
        s.title = side_label(side) + " (" + state.side(side).name + ")";
        if (m.pack) s.disposition = std::string(core::force_disposition_title(m.pack->dispositions[si]));
        if (roles_known) s.role = *state.attacker == side ? "Attacker" : "Defender";
        s.cp = state.command_points[si];
        const core::SecondaryHand* hand = with_secondaries ? core::secondary_hand(state, side) : nullptr;
        if (hand != nullptr) {
            if (hand->mode == core::SecondaryMode::Undecided) {
                s.secondary_mode = "Choosing...";
            } else if (!both_chosen) {
                s.secondary_mode = "Chosen (secret until both players have chosen)";
                s.secondary_hidden = true;
            } else {
                s.secondary_mode = hand->mode == core::SecondaryMode::Fixed ? "Fixed" : "Tactical";
                s.deck_left = hand->deck.size();
                s.swap_used = hand->swap_used;
            }
        }
        std::vector<CardVpView> cards;
        std::vector<PendingRow> pending;
        for (std::size_t i = 0; i < m.cards.size(); ++i) {
            if (m.cards[i].side == side) cards.push_back(card_view(state, i, hand, scores, pending));
        }
        allocate_pending(state, side, std::move(pending), cards);
        for (CardVpView& cv : cards) {
            const core::ScoringCard& c = m.cards[cv.card];
            const std::size_t r = static_cast<std::size_t>(std::max(0, state.flow.battle_round - 1));
            if (state.flow.battle_round >= 1 && r < c.vp_by_round.size()) s.scored_this_round += c.vp_by_round[r];
            if (cv.primary) {
                s.primary_vp += cv.total;
                s.primaries.push_back(std::move(cv));
            } else {
                s.secondary_vp += cv.total;
                if (!s.secondary_hidden) s.secondaries.push_back(std::move(cv));
            }
        }
        std::stable_partition(s.secondaries.begin(), s.secondaries.end(), [](const CardVpView& c) { return c.active; });
        s.total_vp = tally.total[si];
        s.other_vp = s.total_vp - s.primary_vp - s.secondary_vp;
    }
    if (m.vp_caps.primary.battle || m.vp_caps.primary.round) v.caps.push_back(cap_text("Primary missions", m.vp_caps.primary));
    if (m.vp_caps.secondary.battle || m.vp_caps.secondary.round) {
        v.caps.push_back(cap_text("Secondary missions", m.vp_caps.secondary));
    }
    if (m.vp_caps.fixed_card) v.caps.push_back("Each Fixed secondary card: up to " + std::to_string(*m.vp_caps.fixed_card) + " VP");
    return v;
}

std::vector<CardForecast> card_forecasts(const core::GameState& state) {
    std::vector<CardForecast> out;
    if (!state.mission || state.mission->cards.empty() || state.result) return out;
    const int round = state.flow.battle_round;
    if (round < 1 || round > state.battle_rounds) return out;
    const std::vector<core::ScoringPoint> points = core::scorings_after_turn(state, core::turn_side(state), round);
    if (points.empty()) return out;
    // One scratch copy: each card is forecast alone, with every other card set aside (forecast_vp sums active cards).
    core::GameState scratch = state;
    std::vector<core::ScoringCard>& cards = scratch.mission->cards;
    for (core::ScoringCard& c : cards) c.active = false;
    // forecast_vp also counts D-084's house card (objectives with VP of their own), which is no card's: what each side
    // scores with no card active is taken off, so a card's forecast is its own.
    const std::array<int, 2> house{core::forecast_vp(scratch, core::Side::A, points),
                                   core::forecast_vp(scratch, core::Side::B, points)};
    for (std::size_t i = 0; i < cards.size(); ++i) {
        if (!state.mission->cards[i].active) continue;
        cards[i].active = true;
        const core::Side side = cards[i].side;
        out.push_back(CardForecast{i, core::forecast_vp(scratch, side, points) - house[core::side_index(side)]});
        cards[i].active = false;
    }
    return out;
}

std::vector<MissionMark> mission_marks(const core::GameState& state) {
    std::vector<MissionMark> out;
    const core::MissionState* ms = mission_state(state);
    if (ms == nullptr) return out;
    for (const core::SubjectKind kind : {core::SubjectKind::Objective, core::SubjectKind::TerrainArea, core::SubjectKind::Unit}) {
        // Markers: one mark per subject and owner, counted (the subjects in the order their first marker was placed).
        for (const core::OperationMarker& om : ms->markers) {
            if (om.place.kind != kind) continue;
            const auto same = [&om](const MissionMark& mk) {
                return mk.marker && mk.subject == om.place && mk.owner == om.owner;
            };
            if (const auto it = std::find_if(out.begin(), out.end(), same); it != out.end()) {
                ++it->count;
                it->text = std::to_string(it->count) + " markers";
                continue;
            }
            const std::optional<core::Position> at = subject_point(state, om.place);
            if (!at) continue;
            out.push_back(MissionMark{om.place, *at, om.owner, true, 1, "marker"});
        }
        for (const core::MissionTag& t : ms->tags) {
            if (t.subject.kind != kind) continue;
            const std::optional<core::Position> at = subject_point(state, t.subject);
            if (!at) continue;
            out.push_back(MissionMark{t.subject, *at, t.owner, false, 1, tag_label(t.name)});
        }
    }
    return out;
}

std::vector<std::string> unit_tag_lines(const core::GameState& state, core::UnitId unit) {
    std::vector<std::string> out;
    const core::MissionState* ms = mission_state(state);
    if (ms == nullptr) return out;
    for (const core::MissionTag& t : ms->tags) {
        if (t.subject != core::unit_subject(unit)) continue;
        std::string s = tag_label(t.name) + " (" + side_label(t.owner) + "'s card" + lifetime_text(t);
        if (t.about) s += "; about " + core::subject_label(state, *t.about);
        out.push_back(s + ")");
    }
    return out;
}

std::vector<std::string> subject_mark_lines(const core::GameState& state, const core::MissionSubject& subject) {
    std::vector<std::string> out;
    const core::MissionState* ms = mission_state(state);
    if (ms == nullptr) return out;
    for (const Side side : {Side::A, Side::B}) {
        const auto n = std::count_if(ms->markers.begin(), ms->markers.end(), [&](const core::OperationMarker& om) {
            return om.place == subject && om.owner == side;
        });
        if (n == 1) out.push_back(side_label(side) + "'s operation marker");
        if (n > 1) out.push_back(std::to_string(n) + " of " + side_label(side) + "'s operation markers");
    }
    for (const core::MissionTag& t : ms->tags) {
        if (t.subject != subject) continue;
        std::string s = tag_label(t.name) + " by " + side_label(t.owner) + lifetime_text(t);
        if (t.about) {
            const std::string about = t.about->kind == core::SubjectKind::Unit
                                          ? unit_display_name(state, core::UnitId{t.about->index})
                                          : core::subject_label(state, *t.about);
            s += " (" + about + ")";
        }
        out.push_back(std::move(s));
    }
    return out;
}

std::vector<std::string> mission_tooltip(const core::GameState& state, const core::Position& p) {
    std::vector<std::string> out;
    if (mission_state(state) == nullptr) return out;
    const core::oval_detail::Vec v = core::oval_detail::to_vec(p);
    const auto add = [&](const core::MissionSubject& s) {
        for (const std::string& line : subject_mark_lines(state, s)) out.push_back(core::subject_label(state, s) + ": " + line);
    };
    for (std::size_t i = 0; i < state.mission->objectives.size(); ++i) {
        const core::ObjectiveArea& a = state.mission->objectives[i];
        const bool in = a.shape ? core::point_shape_signed_distance(v, *a.shape) <= 0.0
                                : (p.x - a.centre.x) * (p.x - a.centre.x) + (p.y - a.centre.y) * (p.y - a.centre.y) <=
                                      a.diameter_mm * a.diameter_mm * 0.25f;
        if (in) add(core::objective_subject(i));
    }
    for (std::size_t i = 0; i < state.terrain.size(); ++i) {
        if (core::point_shape_signed_distance(v, state.terrain[i].shape) <= 0.0) add(core::area_subject(i));
    }
    return out;
}

CentreMarks centre_marks(const core::GameState& state) {
    CentreMarks out;
    out.centre = core::battlefield_centre(state);
    if (!state.mission) return out;
    const auto add = [&out](float inches) {
        if (inches <= 0.0f) return;
        const float mm = inches * core::MM_PER_INCH;
        if (std::find(out.radii_mm.begin(), out.radii_mm.end(), mm) == out.radii_mm.end()) out.radii_mm.push_back(mm);
    };
    const auto count = [&add](const core::ScoringCount& c) {
        add(c.within_centre_in);
        add(c.not_within_centre_in);
    };
    for (const core::ScoringCard& card : state.mission->cards) {
        if (!card.active) continue;
        for (const core::ScoringBlock& block : card.blocks) {
            for (const core::ScoringRow& row : block.rows) {
                count(row.test.count);
                if (row.test.more_than) count(*row.test.more_than);
                for (const core::ScoringTest& t : row.also) {
                    count(t.count);
                    if (t.more_than) count(*t.more_than);
                }
            }
        }
    }
    std::sort(out.radii_mm.begin(), out.radii_mm.end());
    return out;
}

// The two units of `side` nearest to any of `objectives` (by their models' distance to its area, 01.04), worded
// "Closest: Legionaries 1 (8\") to Centre, Terminators 3 (in range)". Distance only: no judgement of which to send.
std::string closest_units(const core::GameState& state, core::Side side, const std::vector<std::size_t>& objectives) {
    if (!state.mission || objectives.empty()) return "";
    struct Near {
        float mm = 0.0f;
        core::UnitId unit;
        std::size_t objective = 0;
    };
    std::vector<Near> near;
    for (const core::Unit& u : state.units) {
        if (u.side != side || u.models.empty()) continue;
        std::optional<Near> best;
        for (const std::size_t o : objectives) {
            if (o >= state.mission->objectives.size()) continue;
            for (const core::Model& m : u.models) {
                const float gap = core::objective_gap_mm(core::pose_of(m), state.mission->objectives[o]);
                if (!best || gap < best->mm) best = Near{gap, u.id, o};
            }
        }
        if (best) near.push_back(*best);
    }
    std::stable_sort(near.begin(), near.end(), [](const Near& a, const Near& b) { return a.mm < b.mm; });
    std::string out;
    for (std::size_t n = 0; n < near.size() && n < 2; ++n) {
        const int inches = static_cast<int>(near[n].mm / core::MM_PER_INCH + 0.5f);
        out += (n == 0 ? "Closest: " : ", ") + unit_display_name(state, near[n].unit) +
               (near[n].mm <= core::EPS_MM ? std::string(" (in range)")
                                          : " (" + std::to_string(inches) + "\") to " +
                                                state.mission->objectives[near[n].objective].name);
    }
    return out;
}

int open_vp(const std::vector<MissionRowView>& rows) {
    int total = 0;
    int best = 0;
    for (const MissionRowView& r : rows) {
        if (r.text.rfind("or instead: ", 0) != 0) {
            total += best;
            best = 0;
        }
        if (r.status == RowStatus::OnTrack && r.vp > 0) {
            best = std::max(best, r.vp);
        } else if (r.status == RowStatus::AtRisk) {
            const int n = offer_number(r.offer);
            best = std::max(best, r.room ? std::min(n, *r.room) : n);
        }
    }
    return total + best;
}

CommandPlan command_plan(const core::GameState& state, const MissionPanelView& view, core::Side side,
                         const std::vector<CardForecast>& forecasts) {
    CommandPlan out;
    const SideMissionView& mine = view.sides[core::side_index(side)];
    const SideMissionView& theirs = view.sides[1 - core::side_index(side)];
    std::vector<std::string> names;
    for (const std::vector<CardVpView>* cards : {&mine.primaries, &mine.secondaries}) {
        for (const CardVpView& c : *cards) {
            // A row "or instead: ..." is an alternative of the rows before it (core's RowLink::Or: only the best achieved
            // row of the group gives VP). While one row of a group is on track, the group already scores: its other rows
            // are no more to do.
            std::vector<bool> group_on_track(c.rows.size(), false);
            for (std::size_t i = 0; i < c.rows.size();) {
                std::size_t end = i + 1;
                while (end < c.rows.size() && c.rows[end].text.rfind("or instead: ", 0) == 0) ++end;
                bool on_track = false;
                for (std::size_t k = i; k < end; ++k) on_track = on_track || c.rows[k].status == RowStatus::OnTrack;
                for (std::size_t k = i; k < end; ++k) group_on_track[k] = on_track;
                i = end;
            }
            for (std::size_t ri = 0; ri < c.rows.size(); ++ri) {
                const MissionRowView& r = c.rows[ri];
                const bool phase_end = r.when.find("Command phase") != std::string::npos;
                if (phase_end && r.status == RowStatus::OnTrack) {
                    out.phase_end_vp += r.vp;
                    if (!r.counting.empty()) names.push_back(r.counting);
                    continue;
                }
                if (phase_end) continue;  // scores as this phase ends, or not at all this turn
                PlanItem item;
                item.text = r.brief;  // an item stands alone: no "Or: "
                if (item.text.rfind("Or: ", 0) == 0) item.text.erase(0, 4);
                if (!item.text.empty() && item.text[0] >= 'a' && item.text[0] <= 'z') {
                    item.text[0] = static_cast<char>(item.text[0] - 'a' + 'A');
                }
                if (r.status == RowStatus::AtRisk) {
                    if (group_on_track[ri]) continue;
                    item.vp = stated_vp(r.text);
                } else if (r.status == RowStatus::OnTrack && r.this_turn) {
                    // Scored later this turn, whatever its words: the end of your turn, of each turn, or (the second
                    // player in the last battle round) "end of their turn" scored at the end of the round (D-123).
                    item.keep = true;
                    item.vp = std::to_string(r.vp) + " VP";
                } else {
                    continue;
                }
                item.objectives = r.objectives;
                if (!item.keep) item.closest = closest_units(state, side, r.objectives);
                item.note = c.name + " \u00b7 " + r.when;
                if (!r.counting.empty()) item.note += " \u00b7 " + r.counting;
                out.plan.push_back(std::move(item));
            }
        }
    }
    std::stable_partition(out.plan.begin(), out.plan.end(), [](const PlanItem& p) { return !p.keep; });
    for (std::size_t n = 0; n < names.size(); ++n) out.phase_end_names += (n == 0 ? "" : ", ") + names[n];
    for (const std::vector<CardVpView>* cards : {&theirs.primaries, &theirs.secondaries}) {
        for (const CardVpView& c : *cards) {
            if (!c.active) continue;
            for (const CardForecast& f : forecasts) {
                if (f.card != c.card || f.vp <= 0) continue;
                PlanItem w;
                w.warning = true;
                w.text = "They score " + c.name;
                w.vp = std::to_string(f.vp) + " VP";
                w.note = "if the battlefield stays as it is";
                out.plan.push_back(std::move(w));
            }
        }
    }
    return out;
}

}  // namespace wh40k::client
