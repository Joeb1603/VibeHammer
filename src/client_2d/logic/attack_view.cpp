#include "attack_view.hpp"

#include <algorithm>
#include <array>
#include <limits>

#include "core/geometry/distance.hpp"
#include "core/state/queries.hpp"

namespace wh40k::client {

namespace {

const core::Model* find_on_board(const core::GameState& state, core::ModelId id, const core::Unit** unit) {
    for (const core::Unit& u : state.units) {
        for (const core::Model& m : u.models) {
            if (m.id == id) {
                if (unit != nullptr) *unit = &u;
                return &m;
            }
        }
    }
    return nullptr;
}

std::string weapon_label(const core::Weapon& w, std::size_t profile) {
    if (w.profiles.size() <= 1 || profile >= w.profiles.size()) return w.name;
    const std::string& p = w.profiles[profile].name;
    if (p.empty()) return w.name;
    if (p.rfind(w.name, 0) == 0) return p;  // profile names usually include the weapon ("Bolt rifle - Rapid fire")
    return w.name + " (" + p + ")";
}

std::optional<core::Position> closest_model(const core::GameState& state, core::UnitId target, core::Position from) {
    const core::Unit* t = state.find_unit(target);
    if (t == nullptr || t->models.empty()) return std::nullopt;
    float best = std::numeric_limits<float>::max();
    core::Position at = t->models.front().position;
    for (const core::Model& m : t->models) {
        const float d = core::centre_distance(from, m.position);
        if (d < best) {
            best = d;
            at = m.position;
        }
    }
    return at;
}

std::string join_names(const core::GameState& state, const std::vector<core::UnitId>& ids) {
    std::string out;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        if (i > 0) out += i + 1 == ids.size() ? " and " : ", ";
        out += unit_display_name(state, ids[i]);
    }
    return out;
}

}  // namespace

Rgb attack_weapon_colour(int index) {
    // Bright, distinct from the sides' blues and reds where possible (D-065), readable on the dark board.
    static constexpr std::array<Rgb, 6> kPalette{{
        {255, 220, 80},   // gold
        {80, 230, 230},   // cyan
        {200, 120, 255},  // violet
        {140, 240, 110},  // green
        {255, 150, 60},   // orange
        {255, 255, 255},  // white
    }};
    const auto n = static_cast<int>(kPalette.size());
    return kPalette[static_cast<std::size_t>(((index % n) + n) % n)];
}

std::optional<AttackView> attack_view(const core::GameState& state) {
    if (!state.flow.attack) return std::nullopt;
    const core::AttackFlow& flow = *state.flow.attack;
    const core::Unit* attacker = state.find_unit(flow.attacker);
    if (attacker == nullptr) return std::nullopt;
    AttackView view;
    view.attacker = flow.attacker;
    view.side = attacker->side;

    // Each selection's batch: Now (being resolved), Done, or Waiting.
    std::vector<AttackLineState> selection_state(flow.selections.size(), AttackLineState::Waiting);
    for (std::size_t b = 0; b < flow.batches.size(); ++b) {
        AttackLineState s = AttackLineState::Waiting;
        if (flow.current && flow.current->batch == b) {
            s = AttackLineState::Now;
        } else if (b < flow.batch_done.size() && flow.batch_done[b]) {
            s = AttackLineState::Done;
        }
        for (const std::size_t i : flow.batches[b].selections) {
            if (i < selection_state.size()) selection_state[i] = s;
        }
    }

    std::vector<core::UnitId> targets;
    std::optional<std::string> now_weapon;
    std::optional<core::UnitId> now_target;
    for (std::size_t i = 0; i < flow.selections.size(); ++i) {
        const core::WeaponSelection& sel = flow.selections[i];
        const core::Model* m = find_on_board(state, sel.attacker, nullptr);
        if (m == nullptr) continue;  // destroyed since, or not on the battlefield
        std::string name = sel.weapon_index < m->weapons.size() ? weapon_label(m->weapons[sel.weapon_index], sel.profile_index)
                                                                : std::string("weapon");
        if (std::find(targets.begin(), targets.end(), sel.target) == targets.end()) targets.push_back(sel.target);
        const auto w = std::find_if(view.weapons.begin(), view.weapons.end(),
                                    [&](const AttackWeapon& x) { return x.name == name; });
        int weapon = static_cast<int>(w - view.weapons.begin());
        if (w == view.weapons.end()) {
            weapon = static_cast<int>(view.weapons.size());
            view.weapons.push_back({name, attack_weapon_colour(weapon)});
        }
        if (selection_state[i] == AttackLineState::Now && !now_weapon) {
            now_weapon = name;
            now_target = sel.target;
        }
        const std::optional<core::Position> to = closest_model(state, sel.target, m->position);
        if (!to) continue;
        const AttackLine line{m->id, sel.target, m->position, *to, weapon, selection_state[i]};
        // One line per model, weapon and target (a weapon with several selections is one line).
        if (std::find_if(view.lines.begin(), view.lines.end(), [&](const AttackLine& l) {
                return l.model == line.model && l.target == line.target && l.weapon == line.weapon;
            }) == view.lines.end()) {
            view.lines.push_back(line);
        }
    }
    if (targets.empty()) return std::nullopt;

    const std::string who = unit_display_name(state, flow.attacker);
    if (flow.context.type == core::AttackType::Fighting) {
        view.banner = who + " fighting " + join_names(state, targets);
    } else if (flow.context.snap_shooting) {
        view.banner = who + " firing overwatch at " + join_names(state, targets);
    } else {
        view.banner = who + " shooting at " + join_names(state, targets);
    }
    if (now_weapon) {
        view.banner += ": " + *now_weapon;
        if (targets.size() > 1 && now_target) view.banner += " at " + unit_display_name(state, *now_target);
    } else if (view.weapons.size() == 1) {
        view.banner += ": " + view.weapons.front().name;
    }
    return view;
}

void AttackViewHold::update(const core::GameState& state, bool dice_showing) {
    if (std::optional<AttackView> now = attack_view(state)) {
        view_ = std::move(now);
        return;
    }
    if (!dice_showing) view_.reset();  // the attacks are over and their dice have been read
}

}  // namespace wh40k::client
