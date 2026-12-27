#include "turn_story.hpp"

#include <algorithm>
#include <iterator>
#include <type_traits>
#include <utility>
#include <variant>

#include "core/rules/record_stratagems.hpp"
#include "core/rules/unit_strength.hpp"
#include "dice_cards.hpp"
#include "event_text.hpp"
#include "reaction_card.hpp"
#include "roll_chips.hpp"
#include "rolled_event.hpp"
#include "unit_style.hpp"
#include "word_case.hpp"

namespace wh40k::client {

namespace {

namespace e = core::event;

struct Attack {
    core::UnitId unit;
    std::vector<core::UnitId> targets;
    bool melee = false;
    std::size_t entry = 0;
    int slain = 0;                         // enemy models
    int wounds = 0;                        // wounds the enemy lost
    std::vector<core::UnitId> destroyed;   // enemy units
};

std::string names(const core::GameState& state, const std::vector<core::UnitId>& units) {
    std::string s;
    for (std::size_t i = 0; i < units.size(); ++i) {
        s += (i == 0 ? "" : i + 1 == units.size() ? " and " : ", ") + unit_display_name(state, units[i]);
    }
    return s;
}

std::string counted(int n, const std::string& one) { return std::to_string(n) + " " + one + (n == 1 ? "" : "s"); }

std::string faces(const std::vector<int>& dice) {
    std::string s;
    for (const int d : dice) s += (s.empty() ? "" : " ") + std::to_string(d);
    return s;
}

// A roll's dice line: "hit    6 4 2 1  need 4+ \u2192 2 hits".
std::string dice_line(std::string name, const std::string& dice, const std::string& need, const std::string& result) {
    name.resize(std::max<std::size_t>(name.size(), 6), ' ');
    std::string s = name + " " + dice;
    if (!need.empty()) s += "  need " + need;
    if (!result.empty()) s += " \u2192 " + result;
    return s;
}

std::string hit_line(const core::HitRolls& r, const std::optional<int>& need) {
    std::vector<int> dice;
    for (const core::HitRoll& h : r.rolls) {
        if (h.unmodified) dice.push_back(*h.unmodified);  // none: [TORRENT] hits without a roll (24.37)
    }
    std::string result = counted(r.hits(), "hit");
    if (r.critical_hits() > 0) result += ", " + std::to_string(r.critical_hits()) + " critical";
    if (r.sustained_hits > 0) result += " (" + std::to_string(r.sustained_hits) + " more from Sustained Hits)";
    if (dice.empty()) return dice_line("hit", "automatic", "", result);
    return dice_line("hit", faces(dice), need ? std::to_string(*need) + "+" : "", result);
}

std::string wound_line(const core::WoundRolls& r, const std::optional<int>& need) {
    std::vector<int> dice;
    for (const core::WoundRoll& w : r.rolls) dice.push_back(w.unmodified);
    std::string result = counted(r.wounds(), "wound");
    if (r.critical_wounds() > 0) result += ", " + std::to_string(r.critical_wounds()) + " critical";
    if (r.automatic > 0) result += " (" + std::to_string(r.automatic) + " automatic, Lethal Hits)";
    if (dice.empty()) return dice_line("wound", "no roll", "", result);
    return dice_line("wound", faces(dice), need ? std::to_string(*need) + "+" : "", result);
}

// What the target's saves need (05.04): each allocation group's lowest save that holds, unlike ones together. Nothing
// where one batch's attacks have unlike AP (a record's better AP on a Critical Wound).
std::string save_need(const std::vector<core::AllocationGroup>& groups, const core::AttackProfile& profile) {
    if (profile.critical_wound_ap) return {};
    std::vector<std::string> needs;
    for (const core::AllocationGroup& g : groups) {
        const std::optional<int> need = save_needed(g, profile.armour_penetration);
        if (!need) continue;
        const std::string text = std::to_string(*need) + "+";
        if (std::find(needs.begin(), needs.end(), text) == needs.end()) needs.push_back(text);
    }
    std::string s;
    for (const std::string& n : needs) s += (s.empty() ? "" : " or ") + n;
    return s;
}

std::string leadership_faces(const core::LeadershipRoll& r) {
    std::vector<int> dice{r.roll.dice[0], r.roll.dice[1]};
    if (r.third_die) dice.push_back(*r.third_die);
    return faces(dice);
}

constexpr const char* kPassedTest = "passed its battle-shock test";

class Teller {
public:
    Teller(const core::GameState& state, bool whole) : state_(state), whole_(whole) {}

    void turn_started() {
        lines_.clear();
        dice_.clear();
        attack_.reset();
    }
    void add(core::UnitId unit, std::size_t entry, const std::string& what) {
        close();
        push(side_of(unit), entry, unit_display_name(state_, unit) + " " + what, unit);
    }
    // The rolls, kept for the line they belong to: the attack being made, or the next line told.
    void rolls(const core::GameEvent& ev) {
        const auto roll = [&](const auto& x) -> std::string {
            using T = std::decay_t<decltype(x)>;
            if constexpr (std::is_same_v<T, e::HitRollsMade>) {
                return hit_line(x.rolls, x.batch < profiles_.size() ? hit_needed(profiles_[x.batch]) : std::nullopt);
            } else if constexpr (std::is_same_v<T, e::WoundRollsMade>) {
                batch_ = x.batch;
                return wound_line(x.rolls, x.batch < profiles_.size()
                                               ? wound_needed_on(profiles_[x.batch], x.rolls.required)
                                               : std::optional<int>(x.rolls.required));
            } else if constexpr (std::is_same_v<T, e::SaveRollsMade>) {
                return dice_line("save", faces(x.rolls), save_need_, "");
            } else if constexpr (std::is_same_v<T, e::AdvanceRolled>) {
                advance_roll_ = x.roll;
                return dice_line("advance", std::to_string(x.roll), "", "");
            } else if constexpr (std::is_same_v<T, e::ChargeRolled>) {
                return dice_line("charge", faces({x.roll.dice[0], x.roll.dice[1]}), "", std::to_string(x.roll.total()) + "\"");
            } else if constexpr (std::is_same_v<T, e::BattleShockRolled>) {
                return dice_line("test", leadership_faces(x.roll.leadership),
                                 std::to_string(x.roll.leadership.target) + "+ in all",
                                 x.roll.leadership.success ? "passed" : "failed");
            } else {
                return {};
            }
        };
        if (const auto* g = std::get_if<e::AttackBatchesGathered>(&ev)) {
            profiles_.clear();  // what each batch's rolls need comes from its profile, through the engine's own judges
            for (const core::AttackBatch& b : g->batches) profiles_.push_back(b.profile);
        } else if (const auto* order = std::get_if<e::AllocationOrderDeclared>(&ev)) {
            save_need_ = batch_ < profiles_.size() ? save_need(order->groups, profiles_[batch_]) : std::string();
        } else if (const auto* s = std::get_if<e::SavesResolved>(&ev)) {
            const auto failed = std::count_if(s->result.steps.begin(), s->result.steps.end(),
                                              [](const core::SaveStep& x) { return x.damage.has_value(); });
            // On the dice's own line, a line of its own without one.
            std::vector<std::string>& to = attack_ ? lines_[at_].dice : dice_;
            const std::string result = " \u2192 " + std::to_string(failed) + " failed";
            const auto at = last_line(to, "save");
            if (at != to.end() && at->find("\u2192") == std::string::npos) {
                *at += result;
            } else {
                to.push_back("saves " + result);
            }
        } else if (const auto* d = std::get_if<e::DiceRerolled>(&ev)) {
            // Only the die picked for Command Re-roll (15.02), or every die of a roll re-rolled in full.
            std::vector<int> before = d->before;
            std::vector<int> after = d->after;
            if (d->die && *d->die < before.size() && *d->die < after.size()) {
                before = {before[*d->die]};
                after = {after[*d->die]};
            }
            changed(reroll_by_.empty() ? "re-roll" : reroll_by_, before, after, std::visit(roll, d->result));
            reroll_by_.clear();
        } else if (const auto* c = std::get_if<e::RollChangedByRule>(&ev)) {
            std::string by;
            for (const std::string& rule : c->rules) by += (by.empty() ? "" : ", ") + rule;
            changed(by.empty() ? "changed" : by, c->before, c->after, std::visit(roll, c->result));
        } else if (is_roll_event(ev)) {
            std::string line = std::visit(roll, ev);
            keep(line.empty() ? plain_text(format_event(ev)) : std::move(line));
        }
    }
    void event(const core::GameEvent& ev, std::size_t entry) {
        // A battle-shock test changed after it was made is told once, as it ended: its rolls go before the new one's.
        if (const auto* again = rerolled_event<e::BattleShockRolled>(ev); again != nullptr && !attack_) {
            forget_test(again->unit);
        }
        rolls(ev);  // first: a roll's own line (a battle-shock test's) has it
        if (const auto* m = std::get_if<e::UnitMoveCommitted>(&ev)) {
            switch (m->move_type) {
                case core::MoveType::Normal: add(m->unit, entry, "moved"); break;
                case core::MoveType::Advance:
                    add(m->unit, entry,
                        advance_roll_ ? "advanced (rolled " + std::to_string(*advance_roll_) + ")" : "advanced");
                    advance_roll_.reset();
                    break;
                case core::MoveType::FallBack: add(m->unit, entry, "fell back"); break;
                case core::MoveType::Scout: add(m->unit, entry, "scouted ahead"); break;
                case core::MoveType::Surge: add(m->unit, entry, "surged"); break;
                default: break;  // a charge is told when it lands; pile-ins and consolidations belong to the fight
            }
        } else if (const auto* s = std::get_if<e::ShootingStarted>(&ev)) {
            start(s->unit, s->selections, false, entry);
        } else if (const auto* f = std::get_if<e::MeleeAttacksDeclared>(&ev)) {
            start(f->unit, f->selections, true, entry);
        } else if (const auto* saves = std::get_if<e::SavesResolved>(&ev)) {
            if (hurts(saves->target)) {
                for (const core::SaveStep& x : saves->result.steps) {
                    if (x.damage) attack_->wounds += x.damage->wounds_lost;
                }
            }
        } else if (const auto* mortal = std::get_if<e::MortalWoundsInflicted>(&ev)) {
            if (hurts(mortal->unit)) {
                for (const core::DamageResult& x : mortal->result.steps) attack_->wounds += x.wounds_lost;
            }
        } else if (const auto* dev = std::get_if<e::DevastatingWoundsInflicted>(&ev)) {
            if (hurts(dev->target)) {
                for (const core::DevastatingStep& x : dev->result.steps) attack_->wounds += x.damage.wounds_lost;
            }
        } else if (const auto* d = std::get_if<e::ModelDestroyed>(&ev)) {
            if (hurts(d->unit)) ++attack_->slain;
        } else if (const auto* u = std::get_if<e::UnitDestroyed>(&ev)) {
            if (hurts(u->unit)) {
                attack_->destroyed.push_back(u->unit);
            } else {
                push(side_of(u->unit), entry, unit_display_name(state_, u->unit) + " was destroyed", u->unit);
            }
        } else if (const auto* t = std::get_if<e::ChargeTargetsSelected>(&ev)) {
            charge_targets_ = t->targets;
        } else if (const auto* r = rolled_event<e::ChargeRolled>(ev)) {
            charge_roll_ = r->roll.total();
        } else if (const auto* c = std::get_if<e::ChargeResolved>(&ev)) {
            add(c->unit, entry, c->charge_move_made ? "charged " + names(state_, charge_targets_)
                                                    : "failed a charge (rolled " + std::to_string(charge_roll_) + ")");
        } else if (const auto* b = rolled_event<e::BattleShockRolled>(ev)) {
            if (b->roll.becomes_battle_shocked) {
                close();
                push(side_of(b->unit), entry, shocked_text(b->unit), b->unit);
            } else if (whole_) {
                add(b->unit, entry, kPassedTest);
            }
        } else if (const auto* a = std::get_if<e::UnitArrived>(&ev)) {
            add(a->unit, entry, "arrived from reserves");
        } else if (const auto* s2 = std::get_if<e::StratagemUsed>(&ev)) {
            if (s2->stratagem == core::Stratagem::CommandReroll) reroll_by_ = "Command Re-roll";
            const std::string name = title_words(s2->name.empty() ? core::stratagem_label(state_, s2->stratagem) : s2->name);
            // Said within an attack without ending it.
            std::string text = name + " used on " + unit_display_name(state_, s2->unit);
            if (whole_) text += " (" + std::to_string(s2->cost) + " CP, " + std::to_string(s2->cp_left) + " left)";
            tell(StoryKind::Stratagem, s2->side, entry, std::move(text), name.size());
        } else if (const auto* v = std::get_if<e::MissionVpScored>(&ev)) {
            if (v->vp > 0) {
                close();
                score(v->side, entry, v->vp, v->card_name);
            }
        } else if (const auto* o = std::get_if<e::VictoryPointsScored>(&ev)) {
            if (o->vp > 0) {
                close();
                score(o->side, entry, o->vp, o->name);
            }
        } else if (const auto* embarked = std::get_if<e::UnitEmbarked>(&ev)) {
            add(embarked->unit, entry, "embarked in " + unit_display_name(state_, embarked->transport));
        } else if (const auto* out = std::get_if<e::UnitDisembarked>(&ev)) {
            add(out->unit, entry, "disembarked");
        } else if (const auto* away = std::get_if<e::UnitPlacedInReserves>(&ev)) {
            add(away->unit, entry, "went into reserves");
        } else if (const auto* act = std::get_if<e::ActionStarted>(&ev)) {
            add(act->unit, entry, "started " + act->name);
        } else if (const auto* done = std::get_if<e::ActionCompleted>(&ev)) {
            add(done->unit, entry, "completed " + done->name);
        } else if (const auto* cp = std::get_if<e::CommandPointGained>(&ev)) {
            if (whole_) {
                tell(StoryKind::CommandPoints, cp->side, entry, "+1 CP (" + std::to_string(cp->total) + " now)", 5);
            }
        } else if (const auto* rule = std::get_if<e::RuleUsed>(&ev)) {
            if (whole_) {
                const std::string name = title_words(rule->rule);
                tell(StoryKind::Rule, rule->side, entry,
                     name + (rule->unit ? ": " + unit_display_name(state_, *rule->unit) : std::string()),
                     name.size());
            }
        } else if (const auto* started = std::get_if<e::TurnStarted>(&ev)) {
            leave();
            round_ = started->round;
            turn_ = started->side;
            phase_ = core::Phase::None;
        } else if (const auto* phase = std::get_if<e::PhaseStarted>(&ev)) {
            leave();
            phase_ = phase->phase;
            turn_ = phase->side;
        }
        last_entry_ = entry;
    }
    std::vector<StoryLine> finish() {
        // Still to be made or being made: the rules just after its targets are picked (a reaction) come before its attacks.
        const std::optional<WaitingAttacks> waiting = waiting_attacks(state_);
        const bool open = attack_ && waiting && waiting->attacker == attack_->unit;
        close(open);
        leave();
        return std::move(lines_);
    }

private:
    std::optional<core::Side> side_of(core::UnitId id) const {
        const core::Unit* u = state_.find_unit(id);
        if (u == nullptr) return std::nullopt;
        return u->side;
    }
    // Is `unit` an enemy of the unit whose attacks are being made?
    bool hurts(core::UnitId unit) const { return attack_ && side_of(unit) != side_of(attack_->unit); }
    // A phase's end: the rolls no line took get one of their own in the battle log.
    void leave() {
        close();
        if (whole_ && !dice_.empty()) tell(StoryKind::Dice, std::nullopt, last_entry_, "Other rolls", 0);
        dice_.clear();
    }
    // Keeps a roll's line for the line it belongs to: the attack being made, or the next line told.
    void keep(std::string line) { (attack_ ? lines_[at_].dice : dice_).push_back(std::move(line)); }
    // A roll's last line among `lines`, by its name ("hit", "save"); the end without one.
    static std::vector<std::string>::iterator last_line(std::vector<std::string>& lines, const std::string& name) {
        const auto it = std::find_if(lines.rbegin(), lines.rend(),
                                     [&](const std::string& l) { return l.starts_with(name + " "); });
        return it == lines.rend() ? lines.end() : std::prev(it.base());
    }
    // A re-rolled or changed roll: the roll's line as it now stands (`now`; empty: said already) in place of the one
    // before, then the dice that changed ("Command Re-roll: 1 \u2192 3").
    void changed(const std::string& by, const std::vector<int>& before, const std::vector<int>& after,
                 const std::string& now) {
        if (!now.empty()) {
            std::vector<std::string>& to = attack_ ? lines_[at_].dice : dice_;
            const auto at = last_line(to, now.substr(0, now.find(' ')));
            if (at != to.end()) {
                *at = now;
            } else {
                to.push_back(now);
            }
        }
        keep(by + ": " + faces(before) + " \u2192 " + faces(after));
    }
    std::string shocked_text(core::UnitId unit) const { return unit_display_name(state_, unit) + " is battle-shocked"; }
    // The line of `unit`'s battle-shock test just made, taken back: its rolls go before the new one's. The stratagem or
    // rule that changed the roll was told after it.
    void forget_test(core::UnitId unit) {
        for (std::size_t i = lines_.size(); i-- > 0;) {
            const StoryLine& l = lines_[i];
            if (l.text == shocked_text(unit) || l.text == unit_display_name(state_, unit) + " " + kPassedTest) {
                dice_.insert(dice_.begin(), l.dice.begin(), l.dice.end());
                lines_.erase(lines_.begin() + static_cast<std::ptrdiff_t>(i));
                return;
            }
            if (l.kind != StoryKind::Stratagem && l.kind != StoryKind::Rule) return;
        }
    }
    void push(std::optional<core::Side> side, std::size_t entry, std::string text, core::UnitId unit) {
        StoryLine l = line(StoryKind::Unit, side, entry, std::move(text), unit_display_name(state_, unit).size());
        l.unit = unit;
        l.dice = std::exchange(dice_, {});
        lines_.push_back(std::move(l));
    }
    // A line about something else than a unit's doing. Only the leftover rolls' own line takes the rolls waiting.
    void tell(StoryKind kind, std::optional<core::Side> side, std::size_t entry, std::string text, std::size_t bold) {
        StoryLine l = line(kind, side, entry, std::move(text), bold);
        if (kind == StoryKind::Dice) l.dice = std::exchange(dice_, {});
        lines_.push_back(std::move(l));
    }
    void score(core::Side side, std::size_t entry, int vp, const std::string& what) {
        const std::string points = "+" + std::to_string(vp) + " VP";
        tell(StoryKind::Scoring, side, entry, points + ": " + what, points.size());
    }
    StoryLine line(StoryKind kind, std::optional<core::Side> side, std::size_t entry, std::string text,
                   std::size_t bold) const {
        StoryLine l;
        l.text = std::move(text);
        l.side = side;
        l.entry = entry;
        l.bold = bold;
        l.kind = kind;
        l.round = round_;
        l.turn = turn_;
        l.phase = phase_;
        return l;
    }
    void start(core::UnitId unit, const std::vector<core::WeaponSelection>& selections, bool melee, std::size_t entry) {
        close();
        if (selections.empty()) return;
        Attack a{unit, {}, melee, entry, 0, 0, {}};
        for (const core::WeaponSelection& s : selections) {
            if (std::find(a.targets.begin(), a.targets.end(), s.target) == a.targets.end()) a.targets.push_back(s.target);
        }
        profiles_.clear();
        push(side_of(unit), entry, {}, unit);
        attack_ = std::move(a);
        at_ = lines_.size() - 1;  // stratagems used during the attack come after its line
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
                text += a.slain > 0    ? std::to_string(a.slain) + " slain"
                        : a.wounds > 0 ? counted(a.wounds, "wound") + ", none slain"
                                       : "no damage";
            }
        }
        lines_[at_].text = std::move(text);
        lines_[at_].open = open;
        attack_.reset();
    }

    const core::GameState& state_;
    bool whole_ = false;
    int round_ = 0;
    std::optional<core::Side> turn_;
    core::Phase phase_ = core::Phase::None;
    std::size_t last_entry_ = 0;
    std::vector<std::string> dice_;          // rolls waiting for their line
    std::vector<core::AttackProfile> profiles_;  // per batch of the attack being made: what its rolls need
    std::size_t batch_ = 0;      // the batch whose wounds were rolled last: its saves come next
    std::string save_need_;      // what a save against it needs: "4+", "3+ or 5+" for unlike models
    std::string reroll_by_;      // the stratagem the next re-roll comes from
    std::optional<int> advance_roll_;
    std::vector<StoryLine> lines_;
    std::optional<Attack> attack_;
    std::size_t at_ = 0;
    std::vector<core::UnitId> charge_targets_;
    int charge_roll_ = 0;
};

}  // namespace

std::vector<StoryLine> turn_story(const core::GameState& state, const std::vector<LogEntry>& log, std::size_t count,
                                  bool whole) {
    Teller teller(state, whole);
    for (std::size_t i = 0; i < std::min(count, log.size()); ++i) {
        for (const core::GameEvent& ev : log[i].events) {
            if (!whole && std::holds_alternative<e::TurnStarted>(ev)) teller.turn_started();
            teller.event(ev, i);
        }
    }
    return teller.finish();
}

std::vector<core::UnitId> stationary_this_turn(const std::vector<LogEntry>& log, std::size_t count) {
    std::vector<core::UnitId> units;
    for (std::size_t i = 0; i < std::min(count, log.size()); ++i) {
        for (const core::GameEvent& ev : log[i].events) {
            if (std::holds_alternative<e::TurnStarted>(ev)) units.clear();
            if (const auto* still = std::get_if<e::UnitRemainedStationary>(&ev)) units.push_back(still->unit);
        }
    }
    return units;
}

bool story_shows(const StoryLine& line, StoryFilter filter, core::Side them) {
    switch (filter) {
        case StoryFilter::All: return true;
        case StoryFilter::Dice: return !line.dice.empty();
        case StoryFilter::Rules: return line.kind == StoryKind::Stratagem || line.kind == StoryKind::Rule;
        case StoryFilter::Scoring: return line.kind == StoryKind::Scoring;
        case StoryFilter::TheirTurns: return line.turn == them;
    }
    return true;
}

std::string story_heading(const StoryLine& line, std::optional<core::Side> you) {
    if (line.round < 1 || !line.turn) return "BEFORE THE BATTLE";
    const std::string whose = you ? (*line.turn == *you ? "YOUR TURN" : "THEIR TURN")
                                  : (*line.turn == core::Side::A ? "SIDE A'S TURN" : "SIDE B'S TURN");
    std::string s = "ROUND " + std::to_string(line.round) + " \u00b7 " + whose;
    if (line.phase != core::Phase::None) {
        std::string phase(core::phase_name(line.phase));
        for (char& c : phase) c = c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
        s += " \u00b7 " + phase;
    }
    return s;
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
