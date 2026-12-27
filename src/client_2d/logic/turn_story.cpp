#include "turn_story.hpp"

#include <algorithm>

#include "core/rules/record_stratagems.hpp"
#include "core/rules/unit_strength.hpp"
#include "reaction_card.hpp"
#include "rolled_event.hpp"
#include "unit_style.hpp"

namespace wh40k::client {

namespace {

namespace e = core::event;

struct Attack {
    core::UnitId unit;
    std::vector<core::UnitId> targets;
    bool melee = false;
    std::size_t entry = 0;
    int slain = 0;                         // enemy models
    std::vector<core::UnitId> destroyed;   // enemy units
};

std::string names(const core::GameState& state, const std::vector<core::UnitId>& units) {
    std::string s;
    for (std::size_t i = 0; i < units.size(); ++i) {
        s += (i == 0 ? "" : i + 1 == units.size() ? " and " : ", ") + unit_display_name(state, units[i]);
    }
    return s;
}

class Teller {
public:
    explicit Teller(const core::GameState& state) : state_(state) {}

    void turn_started() {
        lines_.clear();
        attack_.reset();
    }
    void add(core::UnitId unit, std::size_t entry, const std::string& what) {
        close();
        push(side_of(unit), entry, unit_display_name(state_, unit) + " " + what);
    }
    void event(const core::GameEvent& ev, std::size_t entry) {
        if (const auto* m = std::get_if<e::UnitMoveCommitted>(&ev)) {
            switch (m->move_type) {
                case core::MoveType::Normal: add(m->unit, entry, "moved"); break;
                case core::MoveType::Advance: add(m->unit, entry, "advanced"); break;
                case core::MoveType::FallBack: add(m->unit, entry, "fell back"); break;
                case core::MoveType::Scout: add(m->unit, entry, "scouted ahead"); break;
                case core::MoveType::Surge: add(m->unit, entry, "surged"); break;
                default: break;  // a charge is told when it lands; pile-ins and consolidations belong to the fight
            }
        } else if (const auto* s = std::get_if<e::ShootingStarted>(&ev)) {
            start(s->unit, s->selections, false, entry);
        } else if (const auto* f = std::get_if<e::MeleeAttacksDeclared>(&ev)) {
            start(f->unit, f->selections, true, entry);
        } else if (const auto* d = std::get_if<e::ModelDestroyed>(&ev)) {
            if (attack_ && side_of(d->unit) != side_of(attack_->unit)) ++attack_->slain;
        } else if (const auto* u = std::get_if<e::UnitDestroyed>(&ev)) {
            if (attack_ && side_of(u->unit) != side_of(attack_->unit)) {
                attack_->destroyed.push_back(u->unit);
            } else {
                push(side_of(u->unit), entry, unit_display_name(state_, u->unit) + " was destroyed");
            }
        } else if (const auto* t = std::get_if<e::ChargeTargetsSelected>(&ev)) {
            charge_targets_ = t->targets;
        } else if (const auto* r = rolled_event<e::ChargeRolled>(ev)) {
            charge_roll_ = r->roll.total();
        } else if (const auto* c = std::get_if<e::ChargeResolved>(&ev)) {
            add(c->unit, entry, c->charge_move_made ? "charged " + names(state_, charge_targets_)
                                                    : "failed a charge (rolled " + std::to_string(charge_roll_) + ")");
        } else if (const auto* b = rolled_event<e::BattleShockRolled>(ev)) {
            // A roll changed after it was made is told once, as it ended.
            if (rerolled_event<e::BattleShockRolled>(ev) != nullptr && !attack_ && !lines_.empty() &&
                lines_.back().text == shocked_text(b->unit)) {
                lines_.pop_back();
            }
            if (b->roll.becomes_battle_shocked) {
                close();
                push(side_of(b->unit), entry, shocked_text(b->unit));
            }
        } else if (const auto* a = std::get_if<e::UnitArrived>(&ev)) {
            add(a->unit, entry, "arrived from reserves");
        } else if (const auto* s2 = std::get_if<e::StratagemUsed>(&ev)) {
            const std::string name = s2->name.empty() ? core::stratagem_label(state_, s2->stratagem) : s2->name;
            // Said within an attack without ending it.
            push(s2->side, entry, name + " used on " + unit_display_name(state_, s2->unit));
        } else if (const auto* v = std::get_if<e::MissionVpScored>(&ev)) {
            if (v->vp > 0) {
                close();
                push(v->side, entry, "+" + std::to_string(v->vp) + " VP: " + v->card_name);
            }
        } else if (std::holds_alternative<e::PhaseStarted>(ev)) {
            close();
        }
    }
    std::vector<StoryLine> finish() {
        // Still to be made or being made: the rules just after its targets are picked (a reaction) come before its attacks.
        const std::optional<WaitingAttacks> waiting = waiting_attacks(state_);
        const bool open = attack_ && waiting && waiting->attacker == attack_->unit;
        close(open);
        return std::move(lines_);
    }

private:
    std::optional<core::Side> side_of(core::UnitId id) const {
        const core::Unit* u = state_.find_unit(id);
        if (u == nullptr) return std::nullopt;
        return u->side;
    }
    std::string shocked_text(core::UnitId unit) const { return unit_display_name(state_, unit) + " is battle-shocked"; }
    void push(std::optional<core::Side> side, std::size_t entry, std::string text) {
        lines_.push_back(StoryLine{std::move(text), side, entry, false});
    }
    void start(core::UnitId unit, const std::vector<core::WeaponSelection>& selections, bool melee, std::size_t entry) {
        close();
        if (selections.empty()) return;
        Attack a{unit, {}, melee, entry, 0, {}};
        for (const core::WeaponSelection& s : selections) {
            if (std::find(a.targets.begin(), a.targets.end(), s.target) == a.targets.end()) a.targets.push_back(s.target);
        }
        attack_ = std::move(a);
        at_ = lines_.size();  // stratagems used during the attack come after its line
        push(side_of(unit), entry, {});
    }
    void close(bool open = false) {
        if (!attack_) return;
        const Attack& a = *attack_;
        const std::string who = unit_display_name(state_, a.unit);
        const std::string at = names(state_, a.targets);
        std::string text;
        if (open) {
            text = who + (a.melee ? " is fighting " : " is shooting ") + at;
        } else {
            text = who + (a.melee ? " fought " : " shot ") + at + ": ";
            if (!a.destroyed.empty()) {
                text += a.destroyed.size() == a.targets.size() ? "destroyed" : names(state_, a.destroyed) + " destroyed";
            } else {
                text += a.slain == 0 ? "none slain" : std::to_string(a.slain) + " slain";
            }
        }
        lines_[at_].text = std::move(text);
        lines_[at_].open = open;
        attack_.reset();
    }

    const core::GameState& state_;
    std::vector<StoryLine> lines_;
    std::optional<Attack> attack_;
    std::size_t at_ = 0;
    std::vector<core::UnitId> charge_targets_;
    int charge_roll_ = 0;
};

}  // namespace

std::vector<StoryLine> turn_story(const core::GameState& state, const std::vector<LogEntry>& log, std::size_t count,
                                  bool whole) {
    Teller teller(state);
    for (std::size_t i = 0; i < std::min(count, log.size()); ++i) {
        for (const core::GameEvent& ev : log[i].events) {
            if (!whole && std::holds_alternative<e::TurnStarted>(ev)) teller.turn_started();
            teller.event(ev, i);
        }
    }
    return teller.finish();
}

CommandStart command_start(const core::GameState& state, const std::vector<LogEntry>& log, std::size_t count,
                           core::Side side) {
    CommandStart out;
    std::vector<core::UnitId> failed;
    std::vector<core::UnitId> passed;
    for (std::size_t i = 0; i < std::min(count, log.size()); ++i) {
        for (const core::GameEvent& ev : log[i].events) {
            if (std::holds_alternative<e::TurnStarted>(ev)) {
                out.cp_gained = 0;
                failed.clear();
                passed.clear();
            } else if (const auto* c = std::get_if<e::CommandPointGained>(&ev)) {
                if (c->side == side) ++out.cp_gained;
            } else if (const auto* b = rolled_event<e::BattleShockRolled>(ev)) {
                const core::Unit* u = state.find_unit(b->unit);
                if (u == nullptr || u->side != side) continue;
                // A test rolled again (a re-roll) counts once, as it ended.
                std::erase(failed, b->unit);
                std::erase(passed, b->unit);
                (b->roll.becomes_battle_shocked ? failed : passed).push_back(b->unit);
            }
        }
    }
    if (!failed.empty()) out.battle_shock = "Battle-shock: " + names(state, failed) + " failed.";
    if (!passed.empty()) {
        out.battle_shock += (failed.empty() ? "Battle-shock: " : " ") + names(state, passed) + " passed.";
    }
    if (out.battle_shock.empty()) {
        const bool shaken = std::any_of(state.units.begin(), state.units.end(), [&](const core::Unit& u) {
            return u.side == side && !u.models.empty() && core::at_or_below_half_strength(u);
        });
        if (!shaken) out.battle_shock = "No battle-shock tests: every unit is above half strength.";
    }
    return out;
}

}  // namespace wh40k::client
