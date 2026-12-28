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

// M153 (D-155): a core stratagem's card in the client's own words (15.02-15.12; D-096's words): its name, CP (FAQ Q45's
// base mode), WHEN, TARGET and EFFECT. nullopt for a faction stratagem.
[[nodiscard]] std::optional<StratagemCard> core_stratagem_card(core::Stratagem s);
// Either: a faction stratagem's from its record (stratagem_card), a core one's (core_stratagem_card).
[[nodiscard]] std::optional<StratagemCard> any_stratagem_card(const core::GameState& state, core::Stratagem s);

// M153 (D-155): a rule's card (one effect of a record that isn't a stratagem), worded from the record's structure only
// (D-135): its name, when it acts (a trigger, an aura, "while leading", or always), whom it is for, what it does (its
// blocks and steps), its limit (app 01.03.01) and whether it is optional ("Optional: you can use it, D-150") or not.
struct RuleCard {
    std::string name;    // "Dark Pacts"
    std::string when;    // "Your Shooting phase, just after a unit is selected to shoot, or ..."; "Always"
    std::string who;     // "this unit", "the bearer", "your army"
    std::string effect;  // "It takes a Leadership test; if it is failed: D3 mortal wounds. Select one: ..."
    std::string limit;   // "once per battle"; empty: none
    bool optional = false;
    friend bool operator==(const RuleCard&, const RuleCard&) = default;
};
// Effect `effect` of record `record` (army rules on; an empty card otherwise).
[[nodiscard]] RuleCard rule_card(const core::GameState& state, std::uint32_t record, std::uint32_t effect);
// "Dark Pacts (optional, once per battle). WHEN: ... FOR: ... EFFECT: ..."
[[nodiscard]] std::string rule_card_line(const RuleCard& card);

// M182a (D-201): option `option` of record `record`'s effect `effect` in words, for a ChooseRuleOption answer: a choose
// step's option as core's rule_option_label words it where it can ("Swarming Instincts ([SUSTAINED HITS 1] ...)"), else
// by its name with its blocks' words, or those words alone (never the record's JSON); a set of options (D-199 F5's
// "up to N", kOptionSet) as each held joined by "and"; every other choice (a doctrine, a terrain feature, an objective,
// the dice of a roll of options, ...) as core's rule_option_label words it.
[[nodiscard]] std::string rule_option_words(const core::GameState& state, std::uint32_t record, std::uint32_t effect,
                                            std::uint32_t option);
// M182a (D-201): the "up to N" of the effect's choose step a ChooseRuleOption is about (D-199 F5); 0: one option.
[[nodiscard]] int rule_choice_up_to(const core::GameState& state, std::uint32_t record, std::uint32_t effect);

// M182a (D-201, M183's check): the Explosives button's tooltip at the Shoot step for `unit`, with the range a record sets
// (D-189), 8" otherwise (15.05).
[[nodiscard]] std::string explosives_tooltip(const core::GameState& state, core::UnitId unit);

// M182a (D-201): an effect's lifetime in words ("until the start of your next Command phase"), as the cards word it.
[[nodiscard]] std::string lifetime_text(core::RuleLifetime lifetime);
// M211b (D-244): the units an Order can only be issued to (D-232, OR1's "to"): "ARMOURED SKIRMISHER units"; empty for an
// Order without that restriction, or an effect that is no Order's definition.
[[nodiscard]] std::string order_to_words(const core::GameState& state, std::uint32_t record, std::uint32_t effect);

// M153 (D-155): the cards of what the pending decision is about, for the cards beside the action bar: in a window, each
// stratagem it offers (core and faction, in the window's order) and each record whose use it offers; at the Shoot step,
// each stratagem a legal answer uses; at a rule's own decision (a choice, a selection, a heal, returning models, a
// redeploy, a rule's move, a fight on death's roll), the running rule's. Empty with no such decision, and with army
// rules off (the client then shows what it showed before).
struct DecisionCard {
    std::optional<StratagemCard> stratagem;
    std::optional<RuleCard> rule;
    std::string discount;  // 15.01.01: "Will of the Hive Mind can make it 0CP" (a legal discounted answer); empty: none
    friend bool operator==(const DecisionCard&, const DecisionCard&) = default;
};
[[nodiscard]] std::vector<DecisionCard> decision_cards(const core::GameState& state);

// D-181 (item 8), D-185 (item 4): at the Shoot step, a faction stratagem for a unit that can't shoot now (no target,
// already shot, no ranged weapons, ...) would do nothing, so neither the bar nor the cards offer it. A unit kept from
// shooting only because no kind of shooting is open to it (engaged, advanced) keeps it: a stratagem may open one
// (Point-blank Destruction's [PISTOL] for an engaged unit). False for any other action or decision.
[[nodiscard]] bool shoot_step_stratagem_does_nothing(const core::GameState& state, const core::GameAction& action);

// The review of 2026-12-26 (D-190 part 23): one offer on a roll's card, in words: what gives it, its price ("1 CP", "once
// per turn"; empty: none) and what it does to which die ("Re-roll the 1").
struct RollOffer {
    core::GameAction action;
    std::string name;
    std::string price;
    std::string what;
    bool on_picked = false;  // it changes the picked die (what Space may use once the player picked it)
    friend bool operator==(const RollOffer&, const RollOffer&) = default;
};

// D-181 (item 3): " - 12 shots, about 2 hits (only 6s hit)", what Fire Overwatch with this unit is worth.
[[nodiscard]] std::string overwatch_estimate(const core::GameState& state, core::UnitId unit);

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

    // The die to change: a click picks a pickable die, or drops it again; others are ignored.
    void pick(std::size_t die);
    // A click on a die (or its number key): as pick, but on the die picked already for the player it takes it by hand.
    void click(std::size_t die);
    [[nodiscard]] std::optional<std::size_t> picked() const noexcept { return picked_; }
    // A die some offer can change: Command Re-roll's, or a record's re-roll or roll change (D-190 part 23).
    [[nodiscard]] bool pickable(std::size_t die) const;
    // Whether the player picked the die themselves (false for the only pickable one, picked already).
    // Space uses the first offer (the player picked its die), instead of keeping the roll.
    [[nodiscard]] bool space_uses() const;
    [[nodiscard]] bool picked_by_hand() const noexcept { return picked_by_hand_ && picked_.has_value(); }
    // The offers to show on the roll's card now: those on the picked die, and those that need no pick (a whole roll, a
    // rule's several dice, a rule's only answer), the picked die's own first. Every answer but the decline can be
    // reached by picking a die.
    [[nodiscard]] std::vector<RollOffer> roll_offers() const;
    // Whether some die has to be picked to see its offers, and none is.
    [[nodiscard]] bool needs_pick() const;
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
    // Look A (D-190, part 3): the hint when the action panel shows the stratagems' cards under the buttons: the CP,
    // and the core stratagems' words, without repeating the faction stratagems' cards.
    [[nodiscard]] std::string short_hint() const;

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
    bool picked_by_hand_ = false;
    std::vector<RuleChoice> rules_;  // M147 (D-149)
};

}  // namespace wh40k::client
