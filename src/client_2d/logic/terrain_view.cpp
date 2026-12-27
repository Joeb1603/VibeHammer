#include "terrain_view.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>
#include <variant>

#include "core/engine/engine.hpp"
#include "core/geometry/oval.hpp"
#include "core/geometry/units.hpp"
#include "core/rules/card_rules.hpp"
#include "core/rules/shooting.hpp"
#include "core/rules/terrain.hpp"
#include "core/state/queries.hpp"
#include "dice_cards.hpp"
#include "unit_style.hpp"

namespace wh40k::client {

namespace {

std::string count_of(int n, const std::string& one, const std::string& many) {
    return std::to_string(n) + " " + (n == 1 ? one : many);
}

// "2 dense features, 1 light feature": the area's features by category, densest first.
std::string feature_counts(const core::TerrainArea& area) {
    int counts[3] = {0, 0, 0};
    for (const core::TerrainFeature& f : area.features) ++counts[static_cast<int>(f.category)];
    const char* names[3] = {"exposed", "light", "dense"};
    std::string out;
    for (int c = 2; c >= 0; --c) {
        if (counts[c] == 0) continue;
        if (!out.empty()) out += ", ";
        out += count_of(counts[c], std::string(names[c]) + " feature", std::string(names[c]) + " features");
    }
    return out;
}

std::string area_title(const core::TerrainArea& area) {
    std::string out = area.name;
    if (area.objective && *area.objective != area.name) out += " (objective " + *area.objective + ")";
    if (area.objective && *area.objective == area.name) out += " (objective)";
    return out;
}

std::string feature_line(const core::TerrainFeature& f) {
    std::string out = "  " + f.name + ": " + std::string(core::terrain_category_name(f.category));
    switch (f.category) {
        case core::TerrainCategory::Exposed:
            out += ", blocks no move and no line of sight";
            break;
        case core::TerrainCategory::Light:
            out += ", no model ends a move on it";
            break;
        case core::TerrainCategory::Dense:
            if (f.height_mm) out += ", " + core::format_inches(*f.height_mm) + " tall";
            out += "; blocks lines of sight (13.11); only INFANTRY/BEASTS/SWARM/MOBILE move through it";
            if (f.height_mm && !core::more_than(*f.height_mm, core::kDenseMoveHeightMm)) out += " (any model: 2\" or less)";
            break;
    }
    return out;
}

// Reasons about the weapon alone (not about this target): the target can't explain them.
bool about_the_weapon(const std::string& reason) {
    for (const std::string_view prefix : {"04.01", "10.05", "10.06: '", "24.07", "D-016", "D-026", "D-069", "D-071"}) {
        if (reason.rfind(prefix, 0) == 0) return true;
    }
    return false;
}

}  // namespace

std::vector<TerrainMark> terrain_marks(const core::GameState& state) {
    std::vector<TerrainMark> out;
    for (const core::TerrainArea& a : state.terrain) {
        out.push_back(TerrainMark{true, a.shape, core::TerrainCategory::Exposed, core::is_obscuring(a), a.name});
    }
    for (const core::TerrainArea& a : state.terrain) {
        for (const core::TerrainFeature& f : a.features) out.push_back(TerrainMark{false, f.shape, f.category, false, ""});
    }
    return out;
}

std::vector<std::string> terrain_tooltip(const core::GameState& state, const core::Position& p) {
    std::vector<std::string> out;
    const core::oval_detail::Vec v{p.x, p.y};
    for (const core::TerrainArea& a : state.terrain) {
        if (core::point_shape_signed_distance(v, a.shape) > 0.0) continue;
        std::string head = area_title(a) + ": terrain area";
        if (core::is_obscuring(a)) head += ", obscuring (13.10)";
        out.push_back(head);
        out.push_back("  INFANTRY/BEASTS/SWARM within it have the benefit of cover (13.08)");
        if (core::has_dense(a)) {
            out.push_back("  and are hidden unless they shot this turn or last: visible only within 15\" (13.09)");
        }
        // D-283: features with the same rules are one line ("Centre wall 1 and 13 more: dense, ..."), so a ruin's
        // fourteen walls don't make a tooltip taller than the board.
        std::vector<std::pair<std::string, std::vector<std::string>>> groups;  // the rules, the features' names
        for (const core::TerrainFeature& f : a.features) {
            const std::string line = feature_line(f);
            const std::string rules = line.substr(2 + f.name.size());  // ": dense, ..."
            auto g = std::find_if(groups.begin(), groups.end(), [&](const auto& e) { return e.first == rules; });
            if (g == groups.end()) {
                groups.emplace_back(rules, std::vector<std::string>{f.name});
            } else {
                g->second.push_back(f.name);
            }
        }
        for (const auto& [rules, names] : groups) {
            std::string who = names.front();
            if (names.size() == 2) who += " and " + names[1];
            if (names.size() > 2) who += " and " + std::to_string(names.size() - 1) + " more";
            out.push_back("  " + who + rules);
        }
    }
    return out;
}

std::vector<std::string> terrain_summary(const core::GameState& state) {
    std::vector<std::string> out;
    for (const core::TerrainArea& a : state.terrain) {
        std::string line = area_title(a) + ": " + feature_counts(a);
        if (core::is_obscuring(a)) line += "; obscuring";
        if (core::has_dense(a)) line += "; hides";
        out.push_back(line);
    }
    return out;
}

std::optional<std::string> target_refusal_text(const core::GameState& state, core::UnitId shooter,
                                               core::ShootingType type, core::UnitId target) {
    const core::Unit* u = state.find_unit(shooter);
    if (u == nullptr || state.find_unit(target) == nullptr) return std::nullopt;
    std::optional<std::string> first;
    for (const core::Model& m : u->models) {
        for (std::size_t w = 0; w < m.weapons.size(); ++w) {
            for (std::size_t p = 0; p < m.weapons[w].profiles.size(); ++p) {
                const core::ShotDeclaration d{m.id, w, p, target};
                const std::vector<std::string> problems =
                    core::shot_problems(state, *u, type, std::span<const core::ShotDeclaration>(&d, 1));
                if (problems.empty()) return std::nullopt;  // the target can be selected
                for (const std::string& r : problems) {
                    if (!first && !about_the_weapon(r)) first = r;
                }
            }
        }
    }
    return first;
}

namespace {

// An engine reason for the player: no leading rule code, "unit N" by its name, a capital first letter.
std::string readable(const core::GameState& state, std::string_view reason) {
    std::string text = plain_text(reason);
    std::string out;
    std::size_t i = 0;
    while (i < text.size()) {
        if (text.compare(i, 5, "unit ") == 0 && i + 5 < text.size() && text[i + 5] >= '0' && text[i + 5] <= '9' &&
            (i == 0 || text[i - 1] == ' ')) {
            std::size_t j = i + 5;
            std::uint32_t id = 0;
            while (j < text.size() && text[j] >= '0' && text[j] <= '9') id = id * 10 + static_cast<std::uint32_t>(text[j++] - '0');
            if (state.find_unit(core::UnitId{id}) != nullptr) {
                out += unit_display_name(state, core::UnitId{id});
                i = j;
                continue;
            }
        }
        out += text[i++];
    }
    if (!out.empty() && out.front() >= 'a' && out.front() <= 'z') out.front() = static_cast<char>(out.front() - 'a' + 'A');
    return out;
}

}  // namespace

std::optional<std::string> shooter_refusal_text(const core::GameState& state, core::UnitId unit) {
    if (!state.pending || !std::holds_alternative<core::decision::Shoot>(state.pending->kind)) return std::nullopt;
    const core::Unit* u = state.find_unit(unit);
    if (u == nullptr || u->side != state.pending->side) return std::nullopt;
    if (std::optional<std::string> problem = core::unit_shoot_problem(state, *u)) return readable(state, *problem);
    bool ranged = false;
    for (const core::Model& m : u->models) {
        for (const core::Weapon& w : m.weapons) {
            for (const core::WeaponProfile& p : w.profiles) ranged = ranged || p.kind == core::WeaponKind::Ranged;
        }
    }
    if (!ranged) return std::string("It has no ranged weapons.");
    const std::vector<core::ShootingType> types = core::eligible_shooting_types(state, *u);
    if (types.empty()) {
        if (std::optional<std::string> why = core::shooting_type_problem(state, *u, core::ShootingType::Normal)) {
            return readable(state, *why);
        }
        return std::string("No kind of shooting is open to it now.");
    }
    for (const core::ShootingType type : types) {
        for (const core::Unit& enemy : state.units) {
            if (enemy.side == u->side) continue;
            if (!target_refusal_text(state, unit, type, enemy.id)) return std::nullopt;  // something to shoot at
        }
    }
    return std::string("No enemy unit is in range and visible to it.");
}

bool shooting_type_only_refusal(const core::GameState& state, core::UnitId unit) {
    const core::Unit* u = state.find_unit(unit);
    return u != nullptr && !core::unit_shoot_problem(state, *u) && core::eligible_shooting_types(state, *u).empty();
}

std::vector<std::size_t> named_terrain_areas(const core::GameState& state, const std::vector<core::GameAction>& legal) {
    std::vector<std::size_t> out;
    if (!state.pending || state.terrain.empty()) return out;
    if (const auto* d = std::get_if<core::decision::SelectCardItems>(&state.pending->kind)) {
        if (!state.mission || d->card >= state.mission->cards.size()) return out;
        const std::optional<core::CardSelection> sel =
            core::card_selection(state, core::SelectionDue{d->card, d->rule, d->unit, d->objective});
        if (!sel || sel->kind != core::ItemKind::TerrainArea) return out;
        for (std::size_t i = 0; i < state.terrain.size(); ++i) out.push_back(i);
        return out;
    }
    for (const core::GameAction& a : legal) {
        const auto* start = std::get_if<core::action::StartAction>(&a);
        if (start == nullptr || !start->subject || start->action >= state.actions.size()) continue;
        if (state.actions[start->action].subject != core::ActionSubject::TerrainArea) continue;
        if (std::find(out.begin(), out.end(), start->subject->index) == out.end()) out.push_back(start->subject->index);
    }
    return out;
}

}  // namespace wh40k::client
