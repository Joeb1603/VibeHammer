#include "reaction_card.hpp"

#include <algorithm>
#include <iterator>
#include <cstdlib>
#include <array>
#include <cmath>
#include <cstdio>
#include <map>

#include "core/engine/engine.hpp"
#include "core/model/dice_expr.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/queries.hpp"
#include "dice_cards.hpp"
#include "unit_style.hpp"

namespace wh40k::client {

namespace {

std::string signed_text(int v) { return (v > 0 ? "+" : "") + std::to_string(v); }

std::string one_decimal(double v) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.1f", v);
    return text;
}

std::string moment_text(const core::WindowInfo& info, const core::GameState& state, bool theirs) {
    using T = core::WindowTiming;
    const std::string they = theirs ? "THEY" : "YOU";
    const std::string their = theirs ? "THEIR" : "YOUR";
    std::string phase(core::phase_name(core::phase_of(state.flow.stage)));
    for (char& c : phase) c = c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
    switch (info.timing) {
        case T::EndOfPhase: return "END OF " + their + " " + phase + " PHASE";
        case T::StartOfPhase: return "START OF " + their + " " + phase + " PHASE";
        case T::StartOfBattleRound: return "START OF THE BATTLE ROUND";
        case T::StartOfTurn: return "START OF " + their + " TURN";
        case T::EndOfTurn: return "END OF " + their + " TURN";
        case T::CommandAbilities: return their + " COMMAND PHASE";
        case T::AfterTargetsSelected:
        case T::AfterTargeted: return "TARGETS JUST PICKED";
        case T::AfterSelectedToFight: return "A UNIT IS ABOUT TO FIGHT";
        case T::AfterSelectedToShoot: return "A UNIT IS ABOUT TO SHOOT";
        case T::AfterSelectedToMove: return "A UNIT IS ABOUT TO MOVE";
        case T::AttackAllocated: return "AN ATTACK GOT THROUGH";
        case T::AfterAttacks:
        case T::AfterFighting: return "A UNIT JUST FOUGHT";
        case T::AfterShooting: return "A UNIT JUST SHOT";
        case T::AfterChargeMove: return "A CHARGE JUST LANDED";
        case T::AfterChargeDeclared:
        case T::AfterChargeTargetsSelected: return "A CHARGE WAS JUST DECLARED";
        case T::AfterMoveEnded: return "A UNIT JUST MOVED";
        case T::AfterSetUp: return "A UNIT JUST ARRIVED";
        case T::AfterDestroyed:
        case T::AfterDestroys: return "A UNIT WAS DESTROYED";
        case T::AfterDestroysModel:
        case T::AfterModelDestroyed: return "A MODEL WAS DESTROYED";
        case T::StartOfMoveUnits: return they + (theirs ? " ARE ABOUT TO MOVE" : " ARE ABOUT TO MOVE");
        default: return their + " " + phase + " PHASE";
    }
}

// "ENDLESS SWARM (1 CP): Termagants (5)" -> "ENDLESS SWARM", "1 CP", "Termagants (5)".
struct LabelParts {
    std::string name;
    std::string price;
    std::string own;
};
LabelParts split_label(const std::string& label) {
    LabelParts p;
    std::string head = label;
    if (const std::size_t colon = label.find("): "); colon != std::string::npos) {
        head = label.substr(0, colon + 1);
        p.own = label.substr(colon + 3);
    } else if (const std::size_t plain = label.find(": "); plain != std::string::npos) {
        head = label.substr(0, plain);
        p.own = label.substr(plain + 2);
    }
    if (const std::size_t open = head.rfind(" ("); open != std::string::npos && head.find("CP", open) != std::string::npos) {
        p.price = head.substr(open + 2, head.size() - open - 3);
        head.resize(open);
    }
    p.name = head;
    return p;
}

std::string first_upper(std::string s) {
    if (!s.empty() && s[0] >= 'a' && s[0] <= 'z') s[0] = static_cast<char>(s[0] - 'a' + 'A');
    return s;
}

// A record's name in capitals ("ENDLESS SWARM") as the mockups write it ("Endless Swarm"); any other as it is.
std::string title_case(const std::string& name) {
    if (std::any_of(name.begin(), name.end(), [](char c) { return c >= 'a' && c <= 'z'; })) return name;
    static const std::array<std::string, 8> kSmall{"of", "the", "for", "in", "to", "and", "a", "from"};
    std::string out = name;
    bool start = true;
    for (char& c : out) {
        const bool letter = c >= 'A' && c <= 'Z';
        if (letter && !start) c = static_cast<char>(c - 'A' + 'a');
        start = !letter && c != '\'' && (static_cast<unsigned char>(c) & 0x80u) == 0;
    }
    for (const std::string& w : kSmall) {  // "Millennia of Experience"; the first word keeps its capital
        std::string title = w;
        title[0] = static_cast<char>(title[0] - 'a' + 'A');
        for (std::size_t at = out.find(" " + title + " "); at != std::string::npos; at = out.find(" " + title + " ", at + 1)) {
            out[at + 1] = w[0];
        }
    }
    return out;
}

}  // namespace

std::optional<WaitingAttacks> waiting_attacks(const core::GameState& state) {
    if (state.flow.attack) {
        const core::AttackFlow& f = *state.flow.attack;
        return WaitingAttacks{f.attacker, f.context, f.shooting_type, &f.selections};
    }
    if (state.flow.deferred_shooting) {
        const core::DeferredShooting& f = *state.flow.deferred_shooting;
        return WaitingAttacks{f.unit, f.context, f.type, &f.selections};
    }
    return std::nullopt;
}

std::string attack_sentence(const core::GameState& state, std::optional<core::UnitId> target) {
    const std::optional<WaitingAttacks> waiting = waiting_attacks(state);
    if (!waiting) return {};
    const WaitingAttacks& f = *waiting;
    std::vector<std::pair<std::string, int>> weapons;  // in declaration order, with how many
    std::optional<core::UnitId> at = target;
    for (const core::WeaponSelection& s : *f.selections) {
        if (!at) at = s.target;
        if (s.target != *at) continue;
        const core::Model* m = core::find_model(state, s.attacker);
        if (m == nullptr || s.weapon_index >= m->weapons.size()) continue;
        const core::Weapon& w = m->weapons[s.weapon_index];
        if (s.profile_index >= w.profiles.size()) continue;
        const core::WeaponProfile& p = w.profiles[s.profile_index];
        const std::string text = w.name + " (S" + std::to_string(p.strength) + " AP" + std::to_string(p.armour_penetration) +
                                 " D" + core::to_string(p.damage) + ")";
        const auto it = std::find_if(weapons.begin(), weapons.end(), [&](const auto& x) { return x.first == text; });
        if (it == weapons.end()) {
            weapons.push_back({text, 1});
        } else {
            ++it->second;
        }
    }
    if (!at || weapons.empty()) return {};
    std::string s = unit_display_name(state, f.attacker) +
                    (core::phase_of(state.flow.stage) == core::Phase::Fight ? " is attacking " : " is shooting ") +
                    unit_display_name(state, *at) + " with ";
    for (std::size_t i = 0; i < weapons.size(); ++i) {
        s += (i == 0 ? "" : i + 1 == weapons.size() ? " and " : ", ") +
             (weapons[i].second > 1 ? std::to_string(weapons[i].second) + "x " : std::string()) + weapons[i].first;
    }
    return s + ".";
}

std::optional<ReactionCard> reaction_card(const core::GameState& state, const StratagemPicks& picks) {
    if (!picks.active() || !picks.reaction_window()) return std::nullopt;
    const core::WindowInfo& info = picks.info();
    ReactionCard card;
    const bool theirs = core::turn_side(state) != info.side;
    // Its own unit about to fight or shoot in their turn is no reaction to them, unless it is their attacks it answers.
    const core::Unit* about = info.unit ? state.find_unit(*info.unit) : nullptr;
    const std::optional<WaitingAttacks> under = waiting_attacks(state);
    const core::Unit* attacker = under ? state.find_unit(under->attacker) : nullptr;
    const bool own_doing = attacker != nullptr ? attacker->side == info.side
                                               : info.timing == core::WindowTiming::AfterSelectedToFight &&
                                                     about != nullptr && about->side == info.side;
    card.reaction = theirs && !own_doing;
    card.command_points = info.command_points;
    card.moment = moment_text(info, state, theirs);
    std::vector<ReactionChoice> all = picks.reactions(state);
    for (const RuleChoice& r : picks.rule_choices()) {
        core::UnitId unit{};
        if (const auto* use = std::get_if<core::action::UseRule>(&r.action); use != nullptr && use->unit) unit = *use->unit;
        all.push_back(ReactionChoice{r.action, r.label, unit});
    }
    for (ReactionChoice& c : all) {
        // A rule's from the answer itself: its label's brackets can hold a side too ("Legionaries 1 (Side A)").
        LabelParts p;
        if (const auto* use = std::get_if<core::action::UseRule>(&c.action)) {
            p.name = core::record_name(state, use->record);
            if (use->unit) p.own = unit_player_name(state, *use->unit);
        } else {
            p = split_label(c.label);
        }
        // Fire Overwatch's hits to expect with its price waived too (15.01.01), not only at its own.
        if (const auto* use = std::get_if<core::action::UseStratagem>(&c.action);
            use != nullptr && use->stratagem == core::Stratagem::FireOverwatch && !p.own.empty() &&
            p.own.find(" - ") == std::string::npos) {
            p.own += overwatch_estimate(state, use->unit);
        }
        const std::string name = title_case(p.name);
        auto it = std::find_if(card.offers.begin(), card.offers.end(),
                               [&](const ReactionOffer& o) { return o.name == name && o.price == p.price; });
        if (it == card.offers.end()) {
            ReactionOffer offer;
            offer.name = name;
            offer.price = p.price;
            if (const auto* use = std::get_if<core::action::UseStratagem>(&c.action)) {
                const std::optional<StratagemCard> words = core::is_core_stratagem(use->stratagem)
                                                               ? core_stratagem_card(use->stratagem)
                                                               : stratagem_card(state, use->stratagem);
                if (words) offer.effect = first_upper(plain_text_codes(words->effect));  // no rule numbers (D-181)
            } else if (const auto* rule = std::get_if<core::action::UseRule>(&c.action)) {
                offer.effect = first_upper(plain_text_codes(rule_card(state, rule->record, rule->effect).effect));
            }
            card.offers.push_back(std::move(offer));
            it = std::prev(card.offers.end());
        }
        it->choice_names.push_back(first_upper(p.own.empty() ? std::string("Use it") : p.own));
        it->choices.push_back(std::move(c));
    }
    for (ReactionOffer& o : card.offers) {
        const bool one = o.choices.size() == 1;
        if (!one || state.find_unit(o.choices.front().unit) == nullptr) continue;
        o.unit = unit_display_name(state, o.choices.front().unit);
        // The choice's own words after the unit's name (Fire Overwatch's hits to expect) aren't lost with one unit.
        if (const std::size_t dash = o.choice_names.front().find(" - "); dash != std::string::npos) {
            o.note = o.choice_names.front().substr(dash + 3);
        }
    }
    // The same offer at two prices (a rule can waive it): side by side, the cheaper first.
    std::vector<ReactionOffer> ordered;
    for (const ReactionOffer& o : card.offers) {
        if (std::any_of(ordered.begin(), ordered.end(), [&](const ReactionOffer& x) { return x.name == o.name; })) continue;
        const auto from = static_cast<std::ptrdiff_t>(ordered.size());
        std::copy_if(card.offers.begin(), card.offers.end(), std::back_inserter(ordered),
                     [&](const ReactionOffer& x) { return x.name == o.name; });
        std::stable_sort(ordered.begin() + from, ordered.end(), [](const ReactionOffer& a, const ReactionOffer& b) {
            return std::atoi(a.price.c_str()) < std::atoi(b.price.c_str());
        });
    }
    card.offers = std::move(ordered);
    std::optional<core::UnitId> only;
    if (card.offers.size() == 1 && card.offers.front().choices.size() == 1) only = card.offers.front().choices.front().unit;
    // The attacks at the unit it is offered for, when that unit is one of their targets.
    if (const std::optional<WaitingAttacks> waiting = waiting_attacks(state)) {
        const auto& sel = *waiting->selections;
        const bool targeted = only && std::any_of(sel.begin(), sel.end(), [&](const auto& s) { return s.target == *only; });
        card.situation = attack_sentence(state, targeted ? only : std::nullopt);
    }
    if (card.situation.empty() && info.unit) {
        const std::string name = unit_display_name(state, *info.unit);
        using T = core::WindowTiming;
        if (info.timing == T::AfterAttacks || info.timing == T::AfterFighting) card.situation = name + " has just fought.";
        if (info.timing == T::AfterSelectedToFight) card.situation = name + " is about to fight.";
        if (info.timing == T::AfterChargeMove) card.situation = name + " has just charged.";
        if (info.timing == T::AfterMoveEnded) card.situation = name + " has just moved.";
        if (info.timing == T::AfterShooting) card.situation = name + " has just shot.";
    }
    return card;
}

std::vector<ReactionRow> reaction_rows(const core::GameState& state, const ReactionForecast& f) {
    std::vector<ReactionRow> out;
    const auto number = [&](const char* label, int before, int after, bool lower_is_better, const std::string& prefix,
                            bool with_sign) {
        if (before == after) return;
        const auto text = [&](int v) { return prefix + (with_sign ? signed_text(v) : std::to_string(v)); };
        out.push_back(ReactionRow{label, text(before), text(after), lower_is_better ? after < before : after > before});
    };
    number("Their strength", f.before.strength, f.after.strength, true, "S", false);
    number("Their hit rolls", f.before.hit_modifier, f.after.hit_modifier, true, "", true);
    number("Their wound rolls", f.before.wound_modifier, f.after.wound_modifier, true, "", true);
    number("Their AP", f.before.ap, f.after.ap, false, "", false);
    const auto save = [](const std::optional<int>& s) { return s ? std::to_string(*s) + "+" : std::string("none"); };
    const auto rank = [](const std::optional<int>& s) { return s.value_or(7); };
    ReactionRow saves{"Your save", save(f.before.save), {}, false};
    if (f.after.save != f.before.save) {
        saves.after = save(f.after.save);
        saves.better = rank(f.after.save) < rank(f.before.save);
    }
    out.push_back(saves);
    ReactionRow lost{unit_display_name(state, f.target) + " lost (expected)", one_decimal(f.before.models_lost), {}, false};
    const std::string after = one_decimal(f.after.models_lost);
    if (after != lost.before) {
        lost.after = after;
        lost.better = f.after.models_lost < f.before.models_lost;
    }
    out.push_back(lost);
    return out;
}

}  // namespace wh40k::client
