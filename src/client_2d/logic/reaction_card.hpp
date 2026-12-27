#pragma once

// D-190 part 25: a reaction window (01.03.02) that follows no roll, as the mockups draw it: the moment, what is being
// decided, each offer by name with its price, and what using it changes in the attacks it answers. The changes come from
// a forecaster the client is given (the client exe's is wh40k_ai's `forecast_reaction`), as D-160's. No raylib.

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/state/game_state.hpp"
#include "stratagem_picks.hpp"

namespace wh40k::client {

// The pending attacks at one unit, as they stand and with one answer used.
struct ReactionSide {
    int strength = 0;
    int ap = 0;                // as printed: -2
    int hit_modifier = 0;      // net, to the hit rolls
    int wound_modifier = 0;    // net, to the wound rolls
    std::optional<int> save;   // the lowest D6 that saves; nullopt: none can
    double models_lost = 0.0;  // expected
    friend bool operator==(const ReactionSide&, const ReactionSide&) = default;
};
struct ReactionForecast {
    core::UnitId target;
    ReactionSide before;
    ReactionSide after;
    friend bool operator==(const ReactionForecast&, const ReactionForecast&) = default;
};
using ReactionForecaster =
    std::function<std::optional<ReactionForecast>(const core::GameState&, const core::GameAction& answer)>;

// "Their AP  -2 → -1".
struct ReactionRow {
    std::string label;
    std::string before;
    std::string after;    // empty: the answer doesn't change it
    bool better = false;  // for the unit being attacked
    friend bool operator==(const ReactionRow&, const ReactionRow&) = default;
};
// The save and the models lost always; the others only when the answer changes them.
[[nodiscard]] std::vector<ReactionRow> reaction_rows(const core::GameState& state, const ReactionForecast& f);

// One stratagem or rule the window offers, with its answers (one per unit it can be used on).
struct ReactionOffer {
    std::string name;    // "Contemptuous Disregard"
    std::string price;   // "1 CP"; empty for a rule
    std::string effect;  // what it does, from its card
    std::string unit;    // the unit it is for, when only one can use it: "Terminators 3"
    std::string note;    // what is known of that unit's use: "6 shots, about 1.0 hits (only 6s hit)"
    std::vector<ReactionChoice> choices;
    std::vector<std::string> choice_names;  // "Legionaries 1"
    friend bool operator==(const ReactionOffer&, const ReactionOffer&) = default;
};

struct ReactionCard {
    std::string moment;     // "THEY JUST PICKED TARGETS"
    bool reaction = false;  // in the opponent's turn, to something other than its own unit's doing: "YOUR REACTION"
    std::string situation;  // "Hive Tyrant 5 is shooting your Terminators 3 with its heavy venom cannon."; may be empty
    std::vector<ReactionOffer> offers;
    int command_points = 0;
    friend bool operator==(const ReactionCard&, const ReactionCard&) = default;
};

// "2.3".
[[nodiscard]] std::string one_decimal(double v);
// A record's name in capitals ("ENDLESS SWARM") as the mockups write it ("Endless Swarm"); any other as it is.
[[nodiscard]] std::string title_case(const std::string& name);

// The pending window's; nullopt unless it follows no roll.
[[nodiscard]] std::optional<ReactionCard> reaction_card(const core::GameState& state, const StratagemPicks& picks);

// The attacks waiting to be made: a unit's being resolved, or its shooting once its targets are picked and before the
// rules that follow are done. nullopt with none.
struct WaitingAttacks {
    core::UnitId attacker;
    core::AttackContext context;
    core::ShootingType type = core::ShootingType::Normal;
    const std::vector<core::WeaponSelection>* selections = nullptr;  // the state's own
};
[[nodiscard]] std::optional<WaitingAttacks> waiting_attacks(const core::GameState& state);

// The attacks being made at `target` in a sentence, its weapons with their values: "Hive Tyrant 5 is shooting your
// Terminators 3: heavy venom cannon (S9 AP-2 D3)."; empty with none.
[[nodiscard]] std::string attack_sentence(const core::GameState& state, std::optional<core::UnitId> target);

}  // namespace wh40k::client
