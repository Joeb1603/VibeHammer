#pragma once

// Dice roll pop-ups (M20, D-033): the rolls in the game log, one card per roll event, with what the roll
// is for, what it needs and each die's result, built from the events of rolls already made. D-095 (M94): roll_prompt
// is the card of a roll still waiting to be made (a RollDice decision), its dice face down. No rendering.

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/state/game_state.hpp"
#include "rules_help.hpp"
#include "session.hpp"
#include "wound_table.hpp"

namespace wh40k::client {

struct DieFace {
    int value = 0;          // 1-6; 0 for an automatic hit ([TORRENT], no roll is made)
    bool pass = false;      // the die succeeded (hit, wound, save, ...)
    bool critical = false;  // a critical hit or wound (unmodified 6)
    bool neutral = false;   // no pass or fail on its own (advance and charge rolls)
    bool rerolled = false;  // D-096 (M95): the die Command Re-roll replaced (15.02)
    friend bool operator==(const DieFace&, const DieFace&) = default;
};

// The clarity batch (D-181, playtest 2026-12-20 item 12): one characteristic on a matchup's line ("S", "4"); `key` marks
// the ones that decide this roll (BS/WS for a hit roll, S and T for a wound roll, AP and Sv for a save).
struct StatCell {
    std::string label;
    std::string value;
    bool key = false;
    friend bool operator==(const StatCell&, const StatCell&) = default;
};

// One side of a matchup: whose line it is ("Genestealers 8: Rending claws"), its characteristics and its keywords.
struct StatBlock {
    std::string title;
    std::vector<StatCell> stats;
    std::string keywords;  // the weapon's abilities, or empty
    friend bool operator==(const StatBlock&, const StatBlock&) = default;
};

// Look A (D-190, Joe's playtest of 2026-12-26: "base | modifier | result with each underneath"): a roll's working as a
// small table, the characteristic the roll starts from, what changes it and the roll it needs; a save's invulnerable
// save on its own line under it, lit while it is the save used.
struct WorkingTable {
    std::string base_label;  // "BS", "S 5 vs T 12", "Sv"
    std::string base;        // "3+"
    std::string modifier;    // "-1", "AP -2", "none"
    std::string result;      // "4+"
    std::optional<std::string> invuln{};  // "5+"
    bool invuln_used = false;
    friend bool operator==(const WorkingTable&, const WorkingTable&) = default;
};
// D-181 (item 12): an attack roll's two datasheet lines side by side, the attacker's weapon and the target's profile,
// and the working in words ("S4 is lower than T5, so each wound roll needs a 5+.").
struct Matchup {
    StatBlock attacker;
    StatBlock target;
    std::string working;
    // Look A (D-190): a wound roll's table (05.02), the row that applies lit; empty on every other roll.
    std::vector<WoundTableRow> wound_table{};
    // Look A (D-190): the working as a table (hit, wound and save rolls); `working` stays its words (the table's hover).
    std::optional<WorkingTable> table{};
    friend bool operator==(const Matchup&, const Matchup&) = default;
};

struct DiceCard {
    std::string title;    // "Hit rolls"
    std::string purpose;  // "Intercessor Squad attacking Termagants (Bolt Rifle - Focused Fire)"
    std::string need;     // "Need 3+ to hit (an unmodified 6 is a critical hit)"
    std::string result;   // "3 hits (1 critical)"
    std::string rule;     // "05.01"
    core::Side roller = core::Side::A;  // the side making the roll
    std::vector<DieFace> dice;
    // D-037: what the attacker's weapon abilities did to these attacks (hit cards only), e.g.
    // "10 attack dice from 5 models", "Rapid Fire 1: +5 attacks (target within half range, 12\")".
    std::vector<EffectLine> notes{};
    // D-096 (M95): the roll the card shows, as core names it (the kind, and the unit the roll is for), so the window
    // waiting just after a roll finds its card. nullopt on a card with no roll of its own.
    std::optional<core::RollKind> roll{};
    core::UnitId unit{};
    // Playtest feedback item 2 (D-158): a secondary mission card drawn (RollDice{SecondaryDraw}), not dice: the
    // pre-roll card has a Draw button and no dice, and the card drawn is shown face up (its name as the result, its
    // words as the notes). The D6s that picked it stay in core (D-129) and the log.
    bool card_draw = false;
    // D-181 (item 12): a hit, wound, save or damage roll's matchup; nullopt on every other card.
    std::optional<Matchup> matchup{};
    // D-181 (item 13): a re-roll's dice on their own, before the whole roll: what each re-rolled die showed, and what it
    // shows now (empty while the re-roll waits to be made). `rule_text` is the text of the rule that re-rolls them.
    std::vector<DieFace> rerolled_from{};
    std::vector<DieFace> rerolled_to{};
    std::string rule_text{};
    // The rule's name when exactly one rule re-rolls them: a rule no datasheet carries the text of (a detachment rule,
    // an enhancement) shows its stored one-sentence summary instead (D-181 section 10).
    std::string rule_name{};
    // D-181 (item 21): a test's outcome (a Battle-shock or Leadership test, a rule's roll that succeeds or fails), shown
    // in big words once the dice show; nullopt on a card that passes or fails nothing as a whole.
    std::optional<bool> verdict{};
    std::string verdict_text{};  // "Passed", "Battle-shocked"
};

// D-053 (M37): whether the card has dice to roll. A card with none ("No hits to roll for") is shown with its
// result at once and an OK button, without a Roll click.
[[nodiscard]] inline bool needs_roll(const DiceCard& card) { return !card.dice.empty(); }

// D-181 (item 6): the cards as shown: a wound card with no dice and no automatic wounds, and a save card with no dice,
// are dropped (the attack scored nothing to roll for), and the card before them says why ("0 hits, so no wound rolls").
[[nodiscard]] std::vector<DiceCard> drop_empty_steps(std::vector<DiceCard> cards);

// D-181 (item 4): where the roll box goes: in the wider of the two strips of screen beside the board (the board drawn at
// [board_x, board_x + board_w) inside the area [area_x, area_x + area_w)), as wide as that strip allows between min_w and
// max_w, at the area's top; or, when neither strip is min_w wide, in the area's top-left corner (over the board's edge).
struct RollBoxSpot {
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    bool beside_board = false;
    friend bool operator==(const RollBoxSpot&, const RollBoxSpot&) = default;
};
[[nodiscard]] RollBoxSpot roll_box_spot(float area_x, float area_y, float area_w, float board_x, float board_w,
                                        float min_w, float max_w, float margin);

// D-181: a player-facing line without its rule codes: "(05.01)", "(D-069)", ", D-011" and "[24.38] " go; a code in words
// ("rule 05.01") and every other text stay. D-185: "app 02.02.04", "FAQ Q57" and a milestone ("M77") count as codes too,
// and while a PlayerNames scope is open, "unit 11" and "model 58" are named as the board names them ("Tyrannofex 6", "the
// Screamer-killer"; name_ids).
[[nodiscard]] std::string plain_text(std::string_view text);
// plain_text's codes alone (no naming).
[[nodiscard]] std::string plain_text_codes(std::string_view text);
// Look A (D-190, part 4): the text with its first letter in upper case (ASCII), to show a reason as a sentence.
[[nodiscard]] std::string sentence(std::string text);

// D-185: "unit N" / "Unit N" become the unit's board name (unit_display_name) and "model N" / "Model N" the model's type
// ("the Havoc w/ lascannon" mid-sentence), looked up in `now`, then in `start` (a unit or model no longer in play). An id
// found in neither stays as it is.
[[nodiscard]] std::string name_ids(std::string_view text, const core::GameState& now,
                                   const core::GameState* start = nullptr);

// D-185: while one is alive (the client opens one per frame, around its drawing), plain_text names units and models from
// these states. Scopes nest; the innermost wins. Client display only: core never sees it.
class PlayerNames {
public:
    // The states are read as each text is named, not when the scope opens: the client's frame can load or replace the
    // game it shows while the scope is open. A source that gives nullptr names nothing (`now`) or has no start.
    using Source = std::function<const core::GameState*()>;
    explicit PlayerNames(const core::GameState& now, const core::GameState* start = nullptr);
    PlayerNames(Source now, Source start);
    ~PlayerNames();
    PlayerNames(const PlayerNames&) = delete;
    PlayerNames& operator=(const PlayerNames&) = delete;

private:
    Source now_;
    Source start_;
    const PlayerNames* outer_;
    friend std::string plain_text(std::string_view text);
};

// The cards for the roll events in log entries [from, log.size()), in order. Earlier entries give context
// (which batch and weapon is attacking, the target's allocation groups). `state` is the state after the
// last entry, for unit names and sides.
[[nodiscard]] std::vector<DiceCard> dice_cards(const core::GameState& state, const std::vector<LogEntry>& log,
                                               std::size_t from);

// D-095 (M94): the card for the pending RollDice before it is made: who rolls, what for and what it needs, with its
// dice face down (DieFace::value 0; core's roll_dice_info gives how many). The log gives the attack's context, as for
// dice_cards. nullopt unless a RollDice is pending.
[[nodiscard]] std::optional<DiceCard> roll_prompt(const core::GameState& state, const std::vector<LogEntry>& log);

// D-096 (M95): the card of the roll a BeforeRoll window comes before (Insane Bravery's battle-shock roll, 15.04), face
// down as roll_prompt draws it once the roll waits (core's window_info gives the roll). nullopt unless such a window is
// pending.
[[nodiscard]] std::optional<DiceCard> window_prompt(const core::GameState& state, const std::vector<LogEntry>& log);

// D-096: the card of the roll the pending AfterRoll window comes after, from core's judgement of its dice now (the
// window's pop-up, when that roll's card isn't showing). nullopt unless such a window is pending.
[[nodiscard]] std::optional<DiceCard> window_card(const core::GameState& state, const std::vector<LogEntry>& log);

// D-096: whether `card` is the card of the roll the pending AfterRoll window comes after (the same roll, unit and
// roller), so the window's buttons go on it.
[[nodiscard]] bool is_window_card(const core::GameState& state, const DiceCard& card);

}  // namespace wh40k::client
