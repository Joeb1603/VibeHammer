#include "fight_order.hpp"

#include <algorithm>

#include "core/rules/charge.hpp"
#include "core/rules/fight.hpp"
#include "unit_style.hpp"

namespace wh40k::client {

namespace {

// The units selected to fight this phase, in order.
std::vector<core::UnitId> fought_in_order(const std::vector<LogEntry>* log) {
    std::vector<core::UnitId> out;
    if (log == nullptr) return out;
    for (const LogEntry& e : *log) {
        for (const core::GameEvent& ev : e.events) {
            if (std::holds_alternative<core::event::PhaseStarted>(ev)) out.clear();
            if (const auto* f = std::get_if<core::event::UnitSelectedToFight>(&ev)) out.push_back(f->unit);
        }
    }
    return out;
}

}  // namespace

std::optional<FightOrder> fight_order(const core::GameState& state, std::optional<core::Side> you,
                                      const std::vector<LogEntry>* log) {
    if (!state.flow.fight_sequence || state.flow.stage != core::Stage::Fight) return std::nullopt;
    const core::FightSequence& seq = *state.flow.fight_sequence;
    const bool first_step = seq.sub_step == core::FightSubStep::FightsFirst;
    const auto who = [&](core::Side s) {
        return you ? std::string(s == *you ? "you" : "they") : state.side(s).name;
    };
    const auto picks = [&](core::Side s) { return who(s) + (you ? " pick" : " picks"); };
    const auto charged = [](const core::Unit& u) { return u.turn_flags.made_charge_move; };
    const std::optional<core::UnitId> now = state.flow.fight ? std::optional(state.flow.fight->unit) : std::nullopt;

    FightOrder out;
    const auto add = [&](const core::Unit& u, FightTurn turn, std::string note) {
        if (charged(u) && turn != FightTurn::Now) note = "charged \u00b7 " + note;
        out.rows.push_back(FightOrderRow{u.id, u.side, unit_display_name(state, u.id), turn, std::move(note)});
    };
    // Fought, in the order they did; then any the log doesn't know (a loaded save keeps its own log).
    std::vector<core::UnitId> done;
    for (const core::UnitId id : fought_in_order(log)) {
        const core::Unit* u = state.find_unit(id);
        if (u == nullptr || u->models.empty() || id == now || !u->phase_flags.selected_to_fight) continue;
        if (std::find(done.begin(), done.end(), id) != done.end()) continue;
        done.push_back(id);
        add(*u, FightTurn::Fought, "fought");
    }
    for (const core::Unit& u : state.units) {
        if (!u.phase_flags.selected_to_fight || u.models.empty() || u.id == now) continue;
        if (std::find(done.begin(), done.end(), u.id) == done.end()) add(u, FightTurn::Fought, "fought");
    }
    if (now) {
        if (const core::Unit* u = state.find_unit(*now)) add(*u, FightTurn::Now, "fighting now");
    }
    // Who picks next: the players alternate, so after the unit fighting now its opponent does. A forced fight (12.08, or
    // app 05.04.05's destroyed models) is no pick: the sequence already names who picks after it.
    core::Side next = seq.selecting;
    if (now && !state.flow.fight->forced) {
        if (const core::Unit* u = state.find_unit(*now)) next = core::opponent(u->side);
    }
    std::vector<const core::Unit*> first;
    std::vector<const core::Unit*> rest;
    for (const core::Unit& u : state.units) {
        if (u.id == now || u.models.empty() || !core::eligible_to_fight(state, u)) continue;
        (core::is_fights_first_unit(state, u) ? first : rest).push_back(&u);
    }
    // D-020: a pass can't stall the Fights First step, so in the Remaining Combats step every eligible unit is a
    // candidate, the passer's Fights First ones too. Once a unit chosen in the sequence has fought, 12.04 returns to the
    // Fights First step while any such unit is eligible.
    const bool returns = now && !state.flow.fight->forced;
    if (!first_step && !returns) {
        rest.insert(rest.begin(), first.begin(), first.end());
        first.clear();
    }
    const std::vector<const core::Unit*>& step = first.empty() ? rest : first;
    const bool next_has = std::any_of(step.begin(), step.end(), [&](const core::Unit* u) { return u->side == next; });
    if (!next_has) next = core::opponent(next);  // 12.04: the other player goes on alone
    // 15.12 Counteroffensive: its unit must be the next one its player selects (D-097; it lapses if it can't fight).
    std::optional<core::UnitId> must;
    if (seq.next_to_fight) {
        for (const core::Unit* u : step) {
            const bool can = !core::fight_type_problem(state, *u, core::FightType::Normal) ||
                             !core::fight_type_problem(state, *u, core::FightType::Overrun);
            if (u->id == *seq.next_to_fight && u->side == next && can) must = u->id;
        }
    }
    const auto is_next = [&](const core::Unit& u) { return u.side == next && (!must || *must == u.id); };
    std::string next_names;
    int next_count = 0;
    for (const bool picking : {true, false}) {
        for (const core::Unit* u : step) {
            if (is_next(*u) != picking) continue;
            if (picking) {
                next_names += (next_count++ == 0 ? "" : ", ") + unit_display_name(state, u->id);
                add(*u, FightTurn::Next, picks(u->side) + (now ? " next" : " now"));
            } else {
                add(*u, FightTurn::Waiting, picks(u->side) + " after");
            }
        }
    }
    if (&step == &first) {
        for (const core::Unit* u : rest) add(*u, FightTurn::Waiting, "after the fights first units");
    }
    out.rule = first_step ? "Units that charged, and others with Fights First, fight first. Then the players take turns "
                            "to pick a unit."
                          : "The players take turns to pick a unit to fight.";
    if (now && next_count > 0) {
        std::string s = picks(next);
        if (s[0] >= 'a' && s[0] <= 'z') s[0] = static_cast<char>(s[0] - 'a' + 'A');
        out.after = s + (next_count == 1 ? " " + next_names + "." : " one of: " + next_names + ".");
    }
    return out;
}

}  // namespace wh40k::client
