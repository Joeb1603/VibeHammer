#include "deploy_card.hpp"

#include <algorithm>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "action_text.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/state/reserves.hpp"
#include "core/state/transports.hpp"
#include "dice_cards.hpp"
#include "unit_style.hpp"

namespace wh40k::client {
namespace {

std::size_t still_to_place(const core::GameState& state, core::Side side) {
    return static_cast<std::size_t>(std::count_if(state.undeployed.begin(), state.undeployed.end(),
                                                  [side](const core::Unit& u) { return u.side == side; }));
}

bool has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

using Problems = std::vector<const core::SetUpProblem*>;

// What core's reason is about, in the few words that follow "3 models are"; empty for a reason that is told whole.
std::string in_few_words(const std::string& reason) {
    if (has(reason, "is not wholly on the battlefield")) return "off the battlefield";
    if (has(reason, "is not wholly within Side ") && reason.ends_with("'s deployment zone")) return "outside your deployment zone";
    if (has(reason, "would be set up on terrain feature")) return has(reason, "(dense") ? "on a wall" : "on terrain";
    if (has(reason, "of its own unit (D-064)")) return "on top of each other";
    if (has(reason, "would be set up on ")) return "on another unit";
    if (has(reason, "would be more than 2\" from every other model")) return "more than 2\" from the rest of the unit";
    if (has(reason, "would be more than 9\" from another model")) return "more than 9\" from another model of the unit";
    // Where a unit from reserves, a TRANSPORT or Infiltrators may stand (20.04, 24.09, 18.04, 18.05, 24.20). A reason that
    // names a rule of the enemy's (D-166's denials) or another distance keeps its own words.
    if (has(reason, "is not wholly within 6\" of a battlefield edge")) return "not wholly within 6\" of a battlefield edge";
    if (has(reason, "'s deployment zone (no model is set up there")) return "in the enemy's deployment zone";
    if (has(reason, "(its TRANSPORT)")) return "too far from its transport";
    if (has(reason, "would be within 8\" of Side ")) return "within 8\" of the enemy's deployment zone";
    if (has(reason, "would be within 8\" of model ") && !has(reason, "cannot be set up within")) return "within 8\" of an enemy unit";
    return {};
}

// "within 2\" of Termagants 1": an enemy unit the placement would be engaged with, by its name on the board.
std::string engaged_words(const std::string& reason) {
    static constexpr std::string_view kWith = "would be set up engaged with ";
    const std::string plain = plain_text(reason);
    const std::size_t at = plain.find(kWith);
    if (at == std::string::npos) return {};
    const std::size_t name = at + kWith.size();
    const std::size_t end = plain.find(" (", name);
    return "within 2\" of " + plain.substr(name, end == std::string::npos ? end : end - name);
}

// A reason without which model it is said of (or measured to), so that the same thing said of ten models is one kind.
std::string kind_of(const std::string& reason) {
    static constexpr std::string_view kModel = "model ";
    std::string out;
    for (std::size_t i = 0; i < reason.size();) {
        if (reason.compare(i, kModel.size(), kModel) == 0) {
            out += kModel;
            i += kModel.size();
            while (i < reason.size() && reason[i] >= '0' && reason[i] <= '9') ++i;
        } else {
            out += reason[i++];
        }
    }
    return out;
}

// One check from the reasons that are about it: ticked without any, else crossed with what is wrong, each thing once with
// how many models it is said of.
MoveCheck check(std::string text, const Problems& problems) {
    MoveCheck c;
    c.state = problems.empty() ? CheckState::Good : CheckState::Bad;
    c.text = std::move(text);
    std::vector<std::pair<std::string, std::vector<core::ModelId>>> counted;
    struct Whole {
        std::string kind;
        const std::string* first = nullptr;
        int more = 0;
    };
    std::vector<Whole> whole;  // each kind of reason with no short form, told whole once
    for (const core::SetUpProblem* p : problems) {
        std::string words = in_few_words(p->reason);
        if (words.empty()) words = engaged_words(p->reason);
        if (words.empty() || p->models.empty()) {
            std::string kind = kind_of(p->reason);
            const auto same = std::find_if(whole.begin(), whole.end(), [&](const Whole& w) { return w.kind == kind; });
            if (same == whole.end()) {
                whole.push_back({std::move(kind), &p->reason, 0});
            } else {
                ++same->more;
            }
            continue;
        }
        auto it = std::find_if(counted.begin(), counted.end(), [&](const auto& k) { return k.first == words; });
        if (it == counted.end()) it = counted.insert(counted.end(), {words, {}});
        for (const core::ModelId m : p->models) {
            if (std::find(it->second.begin(), it->second.end(), m) == it->second.end()) it->second.push_back(m);
        }
    }
    const auto add = [&](const std::string& line) { c.detail += (c.detail.empty() ? "" : "\n") + line; };
    for (const auto& [words, models] : counted) {
        const std::size_t n = models.size();
        add(std::to_string(n) + (n == 1 ? " model is " : " models are ") + words);
    }
    for (const Whole& w : whole) {
        add(sentence(plain_text(*w.first)) + (w.more > 0 ? " (+" + std::to_string(w.more) + " more)" : std::string()));
    }
    return c;
}

}  // namespace

std::optional<core::UnitId> only_undeployed(const core::GameState& state, core::Side side) {
    return still_to_place(state, side) == 1 ? first_undeployed(state, side) : std::nullopt;
}

std::optional<DeployChooser> deploy_chooser(const core::GameState& state) {
    if (!state.pending || !std::holds_alternative<core::decision::DeployUnits>(state.pending->kind)) return std::nullopt;
    DeployChooser out;
    out.side = state.pending->side;
    out.title = "Which unit next?";
    for (const core::Unit& u : state.undeployed) {
        if (u.side == out.side) out.rows.push_back({u.id, unit_display_name(state, u.id), models_and_points_text(u)});
    }
    const auto placed = static_cast<std::size_t>(std::count_if(
        state.units.begin(), state.units.end(), [&](const core::Unit& u) { return u.side == out.side; }));
    out.line = std::to_string(placed) + " of " + std::to_string(placed + out.rows.size()) + " units set up. The other side has " +
               std::to_string(still_to_place(state, core::opponent(out.side))) + " still to place.";
    return out;
}

bool is_arrival(const core::GameState& state, const core::GameAction& action) {
    const auto* d = std::get_if<core::action::DeployUnit>(&action);
    if (d == nullptr || !state.pending) return false;
    return core::find_in_reserves(state, d->unit) != nullptr || core::find_embarked(state, d->unit) != nullptr ||
           std::holds_alternative<core::decision::SetUpByRule>(state.pending->kind);
}

ArrivalChooser arrival_chooser(const core::GameState& state, const std::vector<core::GameAction>& offered) {
    ArrivalChooser out;
    if (!state.pending) return out;
    out.side = state.pending->side;
    for (const core::GameAction& a : offered) {
        if (!is_arrival(state, a)) continue;
        const auto& d = std::get<core::action::DeployUnit>(a);
        const auto same = std::find_if(out.rows.begin(), out.rows.end(), [&](const DeployRow& r) { return r.unit == d.unit; });
        if (same != out.rows.end()) {
            if (d.models.empty()) out.actions[static_cast<std::size_t>(same - out.rows.begin())] = a;
            continue;
        }
        const core::Unit* reserve = core::find_in_reserves(state, d.unit);
        const core::EmbarkedUnit* embarked = core::find_embarked(state, d.unit);
        const core::Unit* u = reserve != nullptr ? reserve : embarked != nullptr ? &embarked->unit
                                                                                 : core::find_undeployed(state, d.unit);
        std::string line = u != nullptr ? models_and_points_text(*u) : std::string();
        if (reserve != nullptr && core::has_deep_strike(*reserve)) line += ", Deep Strike";
        if (out.rows.empty()) {
            out.heading = std::holds_alternative<core::decision::SetUpByRule>(state.pending->kind) ? "SETTING UP"
                          : embarked != nullptr                                                    ? "DISEMBARKING"
                          : state.flow.stage == core::Stage::PreBattle ? "SETTING UP FROM RESERVES"
                                                                       : "ARRIVING FROM RESERVES";
        }
        out.rows.push_back({d.unit, unit_display_name(state, d.unit), std::move(line)});
        out.actions.push_back(a);
    }
    return out;
}

ArrivalChooser disembark_chooser(const core::GameState& state, const std::vector<core::GameAction>& offered) {
    ArrivalChooser out;
    if (!state.pending) return out;
    out.side = state.pending->side;
    out.heading = "IN A TRANSPORT";
    for (const core::GameAction& a : offered) {
        const auto* d = std::get_if<core::action::StartDisembark>(&a);
        const core::EmbarkedUnit* e = d != nullptr ? core::find_embarked(state, d->unit) : nullptr;
        if (e == nullptr) continue;
        out.rows.push_back({d->unit, unit_display_name(state, d->unit),
                            "Get out of " + unit_display_name(state, e->transport) + " \u00b7 " +
                                std::string(core::disembark_mode_name(d->mode))});
        out.actions.push_back(a);
    }
    return out;
}

DeployCard deploy_card(const core::GameState& state, const DeployPlan& plan,
                       const std::vector<core::SetUpProblem>& problems) {
    DeployCard card;
    card.unit = plan.unit();
    // M110 (D-112): a unit from strategic reserves; M111 (D-113): a disembarking one; M168b (D-175): one a rule sets up.
    const core::Unit* u = core::find_undeployed(state, plan.unit());
    const core::Unit* reserve = core::find_in_reserves(state, plan.unit());
    const core::EmbarkedUnit* embarked = core::find_embarked(state, plan.unit());
    const core::DisembarkInProgress* d = core::current_disembark(state);
    const bool by_rule = state.pending && std::holds_alternative<core::decision::SetUpByRule>(state.pending->kind);
    std::string where = "Wholly in your deployment zone";
    card.heading = "PLACING";
    if (by_rule) {
        where = "Where its rule lets it be set up";
        card.heading = "SETTING UP";
    } else if (embarked != nullptr) {
        const bool emergency = d != nullptr && d->mode == core::DisembarkMode::Emergency;  // 18.05, else 18.04
        where = emergency ? "Wholly within 6\" of its destroyed transport" : "Close enough to its transport";
        card.heading = emergency ? "EMERGENCY DISEMBARK" : "DISEMBARKING";
    } else if (reserve != nullptr && state.flow.stage == core::Stage::PreBattle) {
        card.heading = "SETTING UP FROM RESERVES";  // 24.31: its own zone
    } else if (reserve != nullptr) {
        where = "Where units from reserves can arrive";  // 20.04, 24.09
        card.heading = "ARRIVING FROM RESERVES";
    } else if (infiltrators_view(state, plan.unit())) {
        // 24.20 lets it: its own zone stands too, however near an enemy unit is.
        where = "In your deployment zone, or more than 8\" from the enemy and theirs";
    }
    if (u == nullptr) u = reserve != nullptr ? reserve : embarked != nullptr ? &embarked->unit : nullptr;
    if (u != nullptr) card.line = models_and_points_text(*u);

    // Core's reasons under the check each is about: coherency (03.03), a base on another or in terrain (03.01, D-087), an
    // enemy too close (03.02's engaged), and the rest: where the unit may be set up at all.
    Problems area;
    Problems clear;
    Problems together;
    Problems engaged;
    for (const core::SetUpProblem& p : problems) {
        const std::string& r = p.reason;
        Problems& list = r.rfind("03.03", 0) == 0                                   ? together
                                                : r.rfind("03.01", 0) == 0 || r.rfind("D-087", 0) == 0     ? clear
                                                : has(r, "would be set up engaged with")                   ? engaged
                                                                                                           : area;
        list.push_back(&p);
    }
    card.checks.push_back(check(std::move(where), area));
    card.checks.push_back(check("The unit stays together (2\")", together));
    card.checks.push_back(check("No model on another, or in a wall", clear));
    if (!engaged.empty()) card.checks.push_back(check("Not in combat range of an enemy", engaged));
    card.prompt = problems.empty() ? "Drag it where you want it, then place it."
                                   : "Drag it to a spot where every check is ticked.";
    return card;
}

}  // namespace wh40k::client
