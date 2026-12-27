#include "secondary_choice.hpp"

#include <variant>

#include "card_text.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/scoring.hpp"
#include "core/rules/secondaries.hpp"
#include "core/state/secondary.hpp"

namespace wh40k::client {

namespace {

// What achieving `name` gives now, before the mission's VP limits: its blocks due at the moment it was offered at.
int achieve_vp(const core::GameState& state, core::Side side, const std::string& name) {
    if (!state.mission || !state.mission->secondaries || state.mission->secondaries->due.empty()) return 0;
    const auto moment = static_cast<core::ScoringMoment>(state.mission->secondaries->due.front().moment);
    int vp = 0;
    for (const core::ScoringCard& card : state.mission->cards) {
        if (card.side != side || !card.active || card.name != name) continue;
        for (const core::ScoringBlock& block : card.blocks) {
            if (!core::block_due(state, block, side, moment, core::turn_side(state))) continue;
            for (const core::RowOutcome& row : core::evaluate_block(state, side, block)) vp += row.vp;
        }
    }
    return vp;
}

}  // namespace

std::optional<SecondaryChoice> secondary_choice(const core::GameState& state,
                                                const std::vector<core::GameAction>& answers) {
    if (!state.pending) return std::nullopt;
    const auto* d = std::get_if<core::decision::ResolveSecondary>(&state.pending->kind);
    if (d == nullptr) return std::nullopt;
    const bool own_turn = core::turn_side(state) == state.pending->side;
    const std::string whose = own_turn ? "YOUR" : "THEIR";
    SecondaryChoice c;
    switch (d->step) {
        case core::SecondaryStep::WhenDrawn:
            c.moment = "CARD DRAWN";
            c.question = "Redraw " + d->card + "?";
            c.help = "You can put it aside and draw a new card instead.";
            c.verb = "Redraw";
            c.keep = "Keep it";
            c.asks_about_one = true;
            c.keep_is_main = true;
            break;
        case core::SecondaryStep::Swap:
            c.moment = "END OF " + whose + " COMMAND PHASE";
            c.question = "Swap a card?";
            c.help = "Once per battle you can spend 1 CP to discard a card and draw a new one.";
            c.verb = "Swap";
            c.price = "1 CP";
            c.keep = "Keep them all";
            break;
        case core::SecondaryStep::Achieve:
            c.moment = "SECONDARY MET";
            c.question = "Score " + d->card + "?";
            if (const int vp = achieve_vp(state, state.pending->side, d->card); vp > 0) c.price = std::to_string(vp) + " VP";
            c.help = "Scoring it gains its VP now, within the mission's limits, and discards it. Or keep it, without the VP, "
                     "to try again later.";
            c.verb = "Score it";
            c.keep = "Keep it";
            c.asks_about_one = true;
            break;
        case core::SecondaryStep::Discard: {
            c.moment = "END OF " + whose + " TURN";
            c.question = "Discard a card?";
            const bool gained = state.mission && state.mission->secondaries &&
                                state.mission->secondaries->hands[core::side_index(state.pending->side)].discard_cp_gained;
            c.help = gained ? "You have gained this turn's CP for discarding. You can discard more, for nothing."
                            : "The first card you discard this turn gains 1 CP. You draw new ones in your next Command "
                              "phase.";
            c.verb = "Discard";
            if (!gained) c.price = "+1 CP";
            c.keep = "Keep them all";
            break;
        }
        case core::SecondaryStep::Draw:
            return std::nullopt;
    }
    bool keep = false;
    for (const core::GameAction& a : answers) {
        const auto* r = std::get_if<core::action::ResolveSecondary>(&a);
        if (r == nullptr) continue;
        if (!r->card) {
            c.keep_action = a;
            keep = true;
            continue;
        }
        SecondaryOption o{*r->card, {}, a};
        if (const core::SecondaryCard* card = core::find_secondary_card(state, *r->card)) {
            o.lines = secondary_card_lines(*card, core::SecondaryMode::Tactical, state.battle_rounds);
        }
        c.options.push_back(std::move(o));
    }
    if (!keep || c.options.empty()) return std::nullopt;
    return c;
}

}  // namespace wh40k::client
