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

namespace {

enum class AttackKind { Shooting, Snap, Fighting };

// The view of `selections` by `attacker`'s models, each selection with its state (D-159).
std::optional<AttackView> view_of(const core::GameState& state, core::UnitId attacker_id, AttackKind kind,
                                  const std::vector<core::WeaponSelection>& selections,
                                  const std::vector<AttackLineState>& selection_state) {
    const core::Unit* attacker = state.find_unit(attacker_id);
    if (attacker == nullptr) return std::nullopt;
    AttackView view;
    view.attacker = attacker_id;
    view.side = attacker->side;
    view.melee = kind == AttackKind::Fighting;
    std::vector<core::UnitId> targets;
    std::optional<std::string> now_weapon;
    std::optional<core::UnitId> now_target;
    for (std::size_t i = 0; i < selections.size(); ++i) {
        const core::WeaponSelection& sel = selections[i];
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
        const AttackLineState line_state = i < selection_state.size() ? selection_state[i] : AttackLineState::Waiting;
        if (line_state == AttackLineState::Now && !now_weapon) {
            now_weapon = name;
            now_target = sel.target;
        }
        const std::optional<core::Position> to = closest_model(state, sel.target, m->position);
        if (!to) continue;
        const AttackLine line{m->id, sel.target, m->position, *to, weapon, line_state};
        // One line per model, weapon and target (a weapon with several selections is one line).
        if (std::find_if(view.lines.begin(), view.lines.end(), [&](const AttackLine& l) {
                return l.model == line.model && l.target == line.target && l.weapon == line.weapon;
            }) == view.lines.end()) {
            view.lines.push_back(line);
        }
    }
    if (targets.empty()) return std::nullopt;

    const std::string who = unit_display_name(state, attacker_id);
    switch (kind) {
        case AttackKind::Fighting: view.banner = who + " fighting " + join_names(state, targets); break;
        case AttackKind::Snap: view.banner = who + " firing overwatch at " + join_names(state, targets); break;
        case AttackKind::Shooting: view.banner = who + " shooting at " + join_names(state, targets); break;
    }
    if (now_weapon && view.weapons.size() > 1) {
        view.banner += ": " + *now_weapon;
        if (targets.size() > 1 && now_target) view.banner += " at " + unit_display_name(state, *now_target);
    } else if (view.weapons.size() == 1) {
        view.banner += ": " + view.weapons.front().name;
    }
    return view;
}

}  // namespace

std::optional<AttackView> attack_view(const core::GameState& state) {
    // D-185: a unit's shooting waiting for the rules and stratagems its selection triggered (a window just after it
    // selected its targets, M148-M149): its attacks are declared, every line Now. Without this the view went at that
    // window, and the hit rolls after it were shown with no lines.
    if (!state.flow.attack && state.flow.deferred_shooting) {
        const core::DeferredShooting& d = *state.flow.deferred_shooting;
        // A fight's declared attacks wait here too (fight.cpp): its context says which.
        const AttackKind kind = d.context.type == core::AttackType::Fighting ? AttackKind::Fighting
                                : d.context.snap_shooting || d.type == core::ShootingType::Snap ? AttackKind::Snap
                                                                                                 : AttackKind::Shooting;
        return view_of(state, d.unit, kind, d.selections,
                       std::vector<AttackLineState>(d.selections.size(), AttackLineState::Now));
    }
    if (!state.flow.attack) return std::nullopt;
    const core::AttackFlow& flow = *state.flow.attack;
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
    const AttackKind kind = flow.context.type == core::AttackType::Fighting ? AttackKind::Fighting
                            : flow.context.snap_shooting                   ? AttackKind::Snap
                                                                            : AttackKind::Shooting;
    return view_of(state, flow.attacker, kind, flow.selections, selection_state);
}

std::optional<AttackView> attack_view_of_events(const core::GameState& shown, const std::vector<LogEntry>& log,
                                                std::size_t from) {
    std::optional<AttackView> out;
    for (std::size_t i = from; i < log.size(); ++i) {
        for (const core::GameEvent& e : log[i].events) {
            if (const auto* s = std::get_if<core::event::ShootingStarted>(&e)) {
                const AttackKind kind = s->type == core::ShootingType::Snap ? AttackKind::Snap : AttackKind::Shooting;
                if (auto v = view_of(shown, s->unit, kind, s->selections,
                                     std::vector<AttackLineState>(s->selections.size(), AttackLineState::Now))) {
                    out = std::move(v);
                }
            } else if (const auto* m = std::get_if<core::event::MeleeAttacksDeclared>(&e)) {
                if (auto v = view_of(shown, m->unit, AttackKind::Fighting, m->selections,
                                     std::vector<AttackLineState>(m->selections.size(), AttackLineState::Now))) {
                    out = std::move(v);
                }
            }
        }
    }
    return out;
}

std::optional<core::SightLine> SightLines::between(const core::GameState& state, core::ModelId model,
                                                   core::UnitId target) {
    const core::Model* m = core::find_model(state, model);
    const core::Unit* t = state.find_unit(target);
    if (m == nullptr || t == nullptr) return std::nullopt;
    std::vector<core::Position> targets;
    for (const core::Model& x : t->models) targets.push_back(x.position);
    const auto it = std::find_if(kept_.begin(), kept_.end(),
                                 [&](const Kept& k) { return k.model == model && k.target == target; });
    if (it != kept_.end() && it->from == m->position && it->targets == targets) return it->line;
    std::optional<core::SightLine> found = core::clear_sight_line(state, *m, *t);
    // The models it saw are casualties of these attacks and the rest are out of its sight: the shots were still made
    // along the line it had, so that stays, not one through a wall to a model it never saw.
    if (!found && it != kept_.end() && it->from == m->position &&
        std::all_of(targets.begin(), targets.end(), [&](const core::Position& p) {
            return std::find(it->targets.begin(), it->targets.end(), p) != it->targets.end();
        })) {
        found = it->line;
    }
    Kept k{model, target, m->position, std::move(targets), found};
    const std::optional<core::SightLine> line = k.line;
    if (it != kept_.end()) {
        *it = std::move(k);
    } else {
        kept_.push_back(std::move(k));
    }
    return line;
}

void AttackViewHold::aim(const core::GameState& state, AttackView& view) {
    if (view.melee) return;
    for (AttackLine& l : view.lines) {
        if (const auto sight = sight_.between(state, l.model, l.target)) {
            l.from = sight->from;
            l.to = sight->to;
        }
    }
}

void AttackViewHold::capture(const core::GameState& shown, std::optional<AttackView> view) {
    if (!view) return;
    aim(shown, *view);
    view_ = std::move(view);
}

void AttackViewHold::update(const core::GameState& state, bool dice_showing) {
    if (std::optional<AttackView> now = attack_view(state)) {
        aim(state, *now);
        view_ = std::move(now);
        return;
    }
    if (dice_showing) return;
    view_.reset();  // the attacks are over and their dice have been read
    sight_.clear();
}

}  // namespace wh40k::client
