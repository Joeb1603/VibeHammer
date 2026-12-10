#pragma once

// D-096 (M95): a human's answer to a reaction window, picked in the client before it is submitted: the die Command
// Re-roll re-rolls (15.02; none to pick for a charge roll, re-rolled in full), or Insane Bravery (15.04). Built from
// core's window_info, so the client works none of it out (D-024). Board-free and raylib-free: the rolled card and the
// pop-up draw these dice and pick them; the action bar offers the answers. Client state only.

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "core/engine/actions.hpp"
#include "core/engine/engine.hpp"
#include "core/state/game_state.hpp"

namespace wh40k::client {

// D-097 (M96): one answer to a window that follows no roll (15.08, 15.11, 15.12): a stratagem, its mode and the friendly
// unit it targets, with its button label ("Fire Overwatch (1 CP): Termagants", "Into the Fray (2 CP): Hive Tyrant").
struct ReactionChoice {
    core::GameAction action;
    std::string label;
    core::UnitId unit;
    friend bool operator==(const ReactionChoice&, const ReactionChoice&) = default;
};

// D-099 (M97): one answer to 15.05 Explosives' or 15.06 Crushing Impact's selection (EFFECT steps 1-2): an enemy unit,
// with the first model of the stratagem's unit that can be selected with it, and its button label ("Termagants (model
// 3)", or with the model's T for Crushing Impact: "Legionaries (model 37, T10: 10 dice)").
struct EffectChoice {
    core::GameAction action;  // a SelectModelAndEnemy of the engine's legal answers
    std::string label;
    core::UnitId enemy;
    core::ModelId model;
    friend bool operator==(const EffectChoice&, const EffectChoice&) = default;
};

// The pending selection's answers, one per enemy unit (in unit order), each with its first legal model (model order);
// empty unless a SelectModelAndEnemy decision is pending. Built from the engine's legal answers (D-024). D-100 (M98):
// with `model` (chosen on the board), that model's answers only.
[[nodiscard]] std::vector<EffectChoice> effect_choices(const core::GameState& state,
                                                       std::optional<core::ModelId> model = std::nullopt);
// D-100 (M98): why `enemy` can't be picked at the pending selection: the engine's reason (validate_action) for the pair
// of `model` (chosen on the board), or else of the stratagem unit's model closest to `enemy` (01.04, edge to edge).
// nullopt when that pair can be picked, `enemy` isn't an enemy unit on the battlefield, or no selection is pending.
[[nodiscard]] std::optional<std::string> effect_refusal_text(const core::GameState& state, core::UnitId enemy,
                                                             std::optional<core::ModelId> model = std::nullopt);
// What the selection is about, for the action bar: "Explosives: pick the enemy unit (15.05)".
[[nodiscard]] std::string effect_headline(const core::GameState& state);
// One line on what follows: the dice and what each needs.
[[nodiscard]] std::string effect_hint(const core::GameState& state);

// M147 (D-149): one answer that uses a record's optional re-roll or roll change in the window (a UseRule of the
// engine's legal answers), with its button label ("Mark of Legend: re-roll die 2 (a 1)").
struct RuleChoice {
    core::GameAction action;
    std::string label;
    friend bool operator==(const RuleChoice&, const RuleChoice&) = default;
};

// M149 (D-151): a faction stratagem's card in words, from its record's structure only (D-135: no stored prose): its name
// and CP, WHEN, TARGET and EFFECT ("ENDLESS SWARM (1CP)", "your Command phase", "up to 2 ENDLESS MULTITUDE units from
// your army within Synapse range, or one other", "up to D3+3 destroyed models return to it, with full wounds (app
// 01.02.03)"). nullopt for a core stratagem (its own words are the client's, D-096).
struct StratagemCard {
    std::string name;
    int cp = 0;
    std::string when;
    std::string target;
    std::string effect;
    friend bool operator==(const StratagemCard&, const StratagemCard&) = default;
};
[[nodiscard]] std::optional<StratagemCard> stratagem_card(const core::GameState& state, core::Stratagem s);
// "ENDLESS SWARM (1CP). WHEN: ... TARGET: ... EFFECT: ..." (empty for a core stratagem).
[[nodiscard]] std::string stratagem_card_line(const core::GameState& state, core::Stratagem s);

class StratagemPicks {
public:
    StratagemPicks() = default;
    // The pending window's dice and stratagems, with no die picked (the only pickable die, when there is one).
    // Inactive when no window is pending.
    explicit StratagemPicks(const core::GameState& state);

    [[nodiscard]] bool active() const noexcept { return info_.has_value(); }
    // The window (only while active).
    [[nodiscard]] const core::WindowInfo& info() const { return info_.value(); }
    [[nodiscard]] bool offers(core::Stratagem s) const;
    [[nodiscard]] int cost(core::Stratagem s) const;  // its CP (0 when not offered)

    // Command Re-roll's die: a click picks a pickable die, or drops it again; others are ignored.
    void pick(std::size_t die);
    [[nodiscard]] std::optional<std::size_t> picked() const noexcept { return picked_; }
    [[nodiscard]] bool pickable(std::size_t die) const;
    // Whether Command Re-roll can be submitted now: it is offered, and a die is picked (a charge roll needs none).
    [[nodiscard]] bool reroll_ready() const;

    // D-097 (M96): the window follows no roll (Fire Overwatch, Heroic Intervention, Counteroffensive), and its answers
    // other than the decline, in the engine's order (by stratagem, then mode, then unit). M149 (D-151): then each legal
    // answer that uses a faction stratagem (its targets, "up to" more) or changes a stratagem's cost (15.01.01), in any
    // window, worded by action_label: "ENDLESS SWARM (1 CP): Termagants (5)", "Command Re-roll (0 CP, Lord of Chaos):
    // re-roll die 2 (a 1)".
    [[nodiscard]] bool reaction_window() const noexcept { return info_ && !info_->roll; }
    [[nodiscard]] std::vector<ReactionChoice> reactions(const core::GameState& state) const;
    // M149 (D-151): whether the window offers a faction stratagem, or one of the core ten.
    [[nodiscard]] bool offers_faction() const;
    [[nodiscard]] bool offers_core() const;
    // M149 (D-151): a roll's window: its stratagem answers with a 15.01.01 cost change (Lord of Chaos, Will of the Hive
    // Mind), Insane Bravery's and Command Re-roll's on the picked die (or the whole roll), each a button.
    [[nodiscard]] std::vector<ReactionChoice> discounted() const;
    // M147 (D-149): the records' optional re-rolls and roll changes the window offers, in the engine's order (by rule,
    // then dice: an "any" re-roll's failed dice first). Empty when it offers none.
    [[nodiscard]] bool offers_rules() const noexcept { return info_ && !info_->rule_options.empty(); }
    [[nodiscard]] const std::vector<RuleChoice>& rule_choices() const noexcept { return rules_; }

    // The answers: decline (the window's first answer, D-096), Command Re-roll of the picked die, Insane Bravery.
    [[nodiscard]] static core::GameAction decline() { return core::action::DeclineStratagems{}; }
    [[nodiscard]] std::optional<core::GameAction> command_reroll() const;
    [[nodiscard]] std::optional<core::GameAction> insane_bravery() const;

    // Button labels: "Command Re-roll (1 CP)", "Insane Bravery (1 CP)", and the decline's ("Keep the roll" after a
    // roll, "Roll normally" before one, "No stratagem" for a window that follows no roll). The hint says what each
    // stratagem does.
    [[nodiscard]] std::string reroll_label() const;
    [[nodiscard]] std::string insane_bravery_label() const;
    [[nodiscard]] std::string decline_label() const;
    // What the window is about, for the pop-up and the action bar: "Command Re-roll? (15.02)".
    [[nodiscard]] std::string headline() const;
    // One line on what to do: the CP, and "click a die to pick it" for a die to pick.
    [[nodiscard]] std::string hint() const;

private:
    std::optional<core::WindowInfo> info_;
    std::string faction_hint_;  // M149 (D-151): the faction stratagems' cards, worded when built
    // M149 (D-151): with records in play, the deciding side's legal answers (a core button shows only when legal: a
    // stratagem it can pay only with a cost change has only those answers) and the extra buttons, in the engine's order.
    bool records_ = false;
    std::vector<core::GameAction> legal_;
    std::vector<ReactionChoice> extra_;
    [[nodiscard]] std::string base_hint() const;
    std::optional<std::size_t> picked_;
    std::vector<RuleChoice> rules_;  // M147 (D-149)
};

}  // namespace wh40k::client
