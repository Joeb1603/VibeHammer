#pragma once

// M133 (D-135): what the client shows of a mission's cards (the Mission panel), and the operation markers and tags
// it draws on the board. Display only (D-024): read from GameState, never changed. The secondary choice is secret until
// both players have made it (the Tournament Companion's step 6, "revealed together"): while one player is still
// choosing, neither player's choice is shown.

#include <array>
#include <cstdint>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "core/state/game_state.hpp"
#include "session.hpp"

namespace wh40k::client {

// Look A part 8 (D-190, the mockups' "YOUR MISSION"): one way a card scores in this battle round, and how it stands.
enum class RowStatus : std::uint8_t {
    Scored,   // its block was scored already this battle round and gave VP
    OnTrack,  // were it scored now it would give VP
    AtRisk,   // it scores in this turn (the card's player's) and would give nothing now
    Later,    // it scores later (the opponent's turn, a later moment) and would give nothing now
};
struct MissionRowView {
    std::string text;      // "+3 VP per objective (controlled by you, central)" (card_text's row_text)
    std::string brief;     // the same without its VP: "You control at least one central objective", "Each objective ..."
    std::string when;      // "end of your turn", "end of your Command phase", ...
    int vp = 0;            // what it gives were it scored now (Scored: what it gave)
    RowStatus status = RowStatus::Later;
    // The VP its words state, for a row that gives nothing now: "3", "4 ea" (part 24); empty when it can give nothing more
    // this battle round (its moment has passed, or the caps leave it nothing).
    std::string offer;
    std::string reason;    // At risk: what is missing in a few words: "Centre is theirs", "Nobody holds Centre"
    std::optional<int> room;  // At risk: the most VP the caps leave it, after the rows on track and those before it
    std::string counting;  // what it counts now: "West, Centre" (objectives) or units' names; empty for other sets
    // Look A part 11 (D-190): the objectives it is about now: those it counts (on track), or those whose control would
    // achieve it (at risk: core's objectives_for_row); Mission::objectives indices.
    std::vector<std::size_t> objectives;
    bool this_turn = false;  // its next moment is in the turn in progress, the card's player's (core's block_due)
    friend bool operator==(const MissionRowView&, const MissionRowView&) = default;
};

// The VP open in a card's rows: the best of each group of alternatives ("or instead"), what it gives now (whenever it is
// scored) or, at risk this turn, what its words state (one item of a "for each" row) within its `room`.
[[nodiscard]] int open_vp(const std::vector<MissionRowView>& rows);

// One mission card a player holds, with the VP it has scored in each battle round so far.
struct CardVpView {
    std::size_t card = 0;  // index into Mission::cards
    std::string name;
    bool primary = true;
    bool fixed = false;    // a Fixed secondary mission (else Tactical, for a secondary)
    bool active = true;    // a secondary no longer active (discarded, achieved) keeps its VP
    std::string status;    // "active", "achieved", "discarded", "set aside"
    std::vector<int> vp_by_round;  // one per battle round of the battle (0 where it scored nothing)
    int total = 0;
    std::vector<std::string> lines;  // what it scores, in words (card_text.hpp)
    // Look A part 8 (D-190): an active card's ways to score in this battle round (its blocks due this round), each with
    // its status; empty for a card no longer active, before the first battle round and after the battle.
    std::vector<MissionRowView> rows;
    friend bool operator==(const CardVpView&, const CardVpView&) = default;
};

// One player's side of the panel.
struct SideMissionView {
    core::Side side = core::Side::A;
    std::string title;                       // "Side A (Chaos Space Marines)"
    std::optional<std::string> disposition;  // "Take and Hold" (a mission-pack game)
    std::optional<std::string> role;         // "Attacker" or "Defender", once decided
    int cp = 0;
    std::vector<CardVpView> primaries;
    // The secondary missions (a game with a secondary deck): "Choosing...", "Chosen (secret until both have chosen)",
    // "Fixed" or "Tactical"; empty without secondaries.
    std::string secondary_mode;
    bool secondary_hidden = false;
    std::vector<CardVpView> secondaries;  // active ones first, then the others; empty while hidden
    std::size_t deck_left = 0;            // Tactical: cards left to draw
    bool swap_used = false;               // the once-per-battle 1CP swap
    int primary_vp = 0;                   // the primary cards' VP
    int secondary_vp = 0;                 // the secondary cards' VP
    int other_vp = 0;                     // objectives and kills outside the cards (D-084's house mission)
    int total_vp = 0;
    // Look A part 8 (D-190): the VP every card of this side (achieved and discarded ones too) scored this battle round.
    int scored_this_round = 0;
    friend bool operator==(const SideMissionView&, const SideMissionView&) = default;
};

struct MissionPanelView {
    std::string mission;                  // the mission's name
    std::optional<std::string> layout;    // a mission-pack game's layout
    int battle_rounds = 0;
    std::array<SideMissionView, 2> sides;
    std::vector<std::string> caps;        // "Primary missions: up to 45 VP, 15 a battle round", ...
    friend bool operator==(const MissionPanelView&, const MissionPanelView&) = default;
};

// The panel, or nullopt when the mission has no cards and is not a mission-pack game (the house mission's VP line in the
// Game panel is enough then; D-084's block becomes a card per side, M121, so a game with cards that are only the house
// cards is shown too).
// `log`: the session's log, read for what each row gave this battle round (without it, or when it doesn't reach back to
// the round's start, a card's VP this round are shown once).
[[nodiscard]] std::optional<MissionPanelView> mission_panel_view(const core::GameState& state,
                                                                 const std::vector<LogEntry>* log = nullptr);

// Look A (D-190): what each active card would score were the turn in progress to end with the battlefield as it is now
// (core's read-only forecast, D-136: the scorings after this turn, scorings_after_turn), so the Mission panel can say
// "+3 VP now" beside a card. One entry per active card of either side, in Mission::cards order; empty before the first
// battle round, after the battle, or without cards.
struct CardForecast {
    std::size_t card = 0;  // index into Mission::cards
    int vp = 0;
    friend bool operator==(const CardForecast&, const CardForecast&) = default;
};
[[nodiscard]] std::vector<CardForecast> card_forecasts(const core::GameState& state);

// Look A part 11 (D-190, the mockups' Command phase): the start of a player's turn read from their side of the panel.
// `phase_end_vp`: what their rows due as this Command phase ends would give now (On track), with the objectives or
// units they count. `plan`: this turn's ways to score, in the card's order, as numbered items: each row that scores in
// this turn and would give nothing now (At risk: something to do, with the VP its words state) and each that would give
// VP at the end of the turn (to keep), then one warning per card of the opponent's that would score now.
struct PlanItem {
    std::string text;      // the row in brief: "You control at least one central objective"
    std::string vp;        // "3 VP", "+5 VP each", ...; empty when its words state none
    std::string note;      // its moment and what it counts now
    bool keep = false;     // already on track: keep it so
    bool warning = false;  // the opponent's: "They score ..."
    std::vector<std::size_t> objectives;  // the objectives it is about (drawn on the board with its number)
    std::string closest;   // to do: "Closest: Legionaries 1 (8\") to Centre, ..." (the nearest units, by distance only)
    friend bool operator==(const PlanItem&, const PlanItem&) = default;
};
struct CommandPlan {
    int phase_end_vp = 0;
    std::string phase_end_names;
    std::vector<PlanItem> plan;
    friend bool operator==(const CommandPlan&, const CommandPlan&) = default;
};
[[nodiscard]] CommandPlan command_plan(const core::GameState& state, const MissionPanelView& view, core::Side side,
                                       const std::vector<CardForecast>& forecasts);

// An operation marker or a tag drawn on the board: on an objective or a terrain area (at its middle), or on a unit
// (at its models' middle). `text` is the label: "2 markers", "consecrated" (a tag's name with spaces for underscores).
struct MissionMark {
    core::MissionSubject subject;
    core::Position at;                    // mm
    std::optional<core::Side> owner;
    bool marker = false;                  // an operation marker (else a tag)
    int count = 1;                        // markers of that owner there
    std::string text;
    friend bool operator==(const MissionMark&, const MissionMark&) = default;
};
// Every mark, objectives first, then terrain areas, then units (a unit not on the battlefield has none drawn); markers
// before tags; in the mission state's order. Empty without mission state.
[[nodiscard]] std::vector<MissionMark> mission_marks(const core::GameState& state);

// A unit's tags for its hover box: "condemned (Side B's card, until the start of Side B's next turn)". Empty when it has
// none.
[[nodiscard]] std::vector<std::string> unit_tag_lines(const core::GameState& state, core::UnitId unit);

// The board hover text over an objective or a terrain area: its operation markers and tags, one line each ("Side A's
// operation marker", "consecrated by Side A"). Empty when it has none.
[[nodiscard]] std::vector<std::string> subject_mark_lines(const core::GameState& state, const core::MissionSubject& subject);

// D-181 (item 20): the centre of the battlefield, and the distinct "within X\" of the centre" distances (mm) the active
// mission cards' counts read (their within and not-within filters), smallest first; empty without such a card.
struct CentreMarks {
    core::Position centre;
    std::vector<float> radii_mm;
};
[[nodiscard]] CentreMarks centre_marks(const core::GameState& state);

// The board hover over `p` (mm): for each objective and terrain area `p` is in that has marks, "<name>: <mark line>".
[[nodiscard]] std::vector<std::string> mission_tooltip(const core::GameState& state, const core::Position& p);

// Look A (D-190, layout pass 2): a mission row's words in the mockups' short form ("You control at least one central
// objective" reads "Hold a central objective"); MissionRowView::brief is made with it.
[[nodiscard]] std::string short_words(std::string text);
[[nodiscard]] std::string brief_row(std::string text);

}  // namespace wh40k::client
