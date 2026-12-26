#include "core/rules/stratagem_targets.hpp"

#include <algorithm>
#include <vector>

#include "core/geometry/distance.hpp"
#include "core/geometry/oval.hpp"
#include "core/geometry/terrain_shape.hpp"
#include "core/geometry/units.hpp"
#include "core/geometry/visibility.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/shooting.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/queries.hpp"
#include "core/rules/weapon_abilities.hpp"

namespace wh40k::core {

namespace {

std::string unit_label(UnitId id) { return "unit " + std::to_string(id.v); }

bool has_character_model(const Unit& unit) {
    return std::any_of(unit.models.begin(), unit.models.end(), [&unit](const Model& m) {
        return is_character(unit, m);
    });
}

bool has_ranged_weapon(const Unit& unit) {
    return std::any_of(unit.models.begin(), unit.models.end(), [](const Model& m) {
        return std::any_of(m.weapons.begin(), m.weapons.end(),
                           [](const Weapon& w) { return w.kind == WeaponKind::Ranged; });
    });
}

// D-114: a SMOKE model's base as a blocking shape for fully_visible_past: a round base as its circle (exact); an oval
// as the 16-gon inscribed in it (own decision: it blocks no more than the base does), counter-clockwise.
TerrainShape base_shape(const Model& m) {
    if (m.base.shape == BaseShape::Round) return circle_shape(m.position, m.base.diameter_mm);
    const oval_detail::Ellipse e = oval_detail::ellipse_of(pose_of(m));
    std::vector<Position> vertices;
    vertices.reserve(kMaxPolygonVertices);
    for (std::size_t k = 0; k < kMaxPolygonVertices; ++k) {
        double s = 0.0;
        double c = 0.0;
        oval_detail::sin_cos_deg(360.0 * static_cast<double>(k) / static_cast<double>(kMaxPolygonVertices), s, c);
        const oval_detail::Vec p = e.c + e.u * (e.a * c) + e.v * (e.b * s);
        vertices.push_back(Position{static_cast<float>(p.x), static_cast<float>(p.y), 0.0f});
    }
    if (polygon_doubled_area(vertices) < 0.0) std::reverse(vertices.begin(), vertices.end());
    return polygon_shape(std::move(vertices));
}

}  // namespace

std::vector<ModelId> epic_challenge_models(const Unit& unit) {
    std::vector<ModelId> out;
    for (const Model& m : unit.models) {
        if (!is_character(unit, m)) continue;
        const bool melee_without_precision = std::any_of(m.weapons.begin(), m.weapons.end(), [&](const Weapon& w) {
            return std::any_of(w.profiles.begin(), w.profiles.end(), [&](const WeaponProfile& p) {
                return p.kind == WeaponKind::Melee && !weapon_abilities(unit, m, p).has<ability::Precision>();
            });
        });
        if (melee_without_precision) out.push_back(m.id);
    }
    return out;
}

std::optional<std::string> epic_challenge_problem(const GameState& state, const Unit& unit) {
    const std::string who = unit_label(unit.id);
    if (!has_character_model(unit)) return "15.03: Epic Challenge targets a CHARACTER unit (" + who + " is not)";
    if (epic_challenge_models(unit).empty()) {
        return "15.03: no CHARACTER model of " + who + " has a melee weapon without [PRECISION] (D-114)";
    }
    const float reach = inches_to_mm(kEpicChallengeReachInches);
    for (const Unit& enemy : state.units) {
        if (enemy.side == unit.side || is_destroyed(enemy) || !has_character_model(enemy)) continue;
        if (const auto d = unit_distance(unit, enemy); d && within(*d, reach)) return std::nullopt;
    }
    return "15.03: no enemy unit with a CHARACTER model is within 5\" of " + who +
           ", so [PRECISION] can do nothing this fight (D-114)";
}

bool is_smoke_unit(const Unit& unit) {
    return std::any_of(unit.models.begin(), unit.models.end(),
                       [&unit](const Model& m) { return model_has_keyword(unit, m, "SMOKE"); });
}

std::optional<std::string> smokescreen_problem(const GameState& state, const Unit& unit) {
    const std::string who = unit_label(unit.id);
    if (!is_smoke_unit(unit)) return "15.10: Smokescreen targets a SMOKE unit (" + who + " is not)";
    for (const Unit& enemy : state.units) {
        if (enemy.side == unit.side || is_destroyed(enemy)) continue;
        if (has_ranged_weapon(enemy) && !unit_shoot_problem(state, enemy)) return std::nullopt;
    }
    return "15.10: no enemy unit can shoot this phase, so Smokescreen can do nothing (D-114)";
}

bool smokescreen_cover(const GameState& state, const Model& attacker, const Unit& target) {
    if (target.phase_flags.smokescreen) return true;  // "an attack targets ... your SMOKE unit"
    const PosedModel from = posed_of(attacker);
    for (const Unit& smoke : state.units) {
        if (!smoke.phase_flags.smokescreen || smoke.side != target.side || smoke.id == target.id) continue;
        std::vector<TerrainShape> shapes;
        for (const Model& m : smoke.models) shapes.push_back(base_shape(m));
        std::vector<const TerrainShape*> blockers;
        blockers.reserve(shapes.size());
        for (const TerrainShape& s : shapes) blockers.push_back(&s);
        for (const Model& m : target.models) {
            // 06.01: the unit is fully visible only if every model is; one model screened is enough.
            if (!fully_visible_past(from, posed_of(m), blockers)) return true;
        }
    }
    return false;
}

bool malign_cover(const GameState& state, const Unit& attacking, const Unit& target) {
    if (!records_in_play(state)) return false;
    for (const Unit& fort : state.units) {
        if (fort.side != target.side || fort.id == target.id || is_destroyed(fort) ||
            !has_hand_written_block(state, fort, kMalignCover)) {
            continue;
        }
        std::vector<TerrainShape> shapes;
        for (const Model& m : fort.models) shapes.push_back(base_shape(m));
        std::vector<const TerrainShape*> blockers;
        blockers.reserve(shapes.size());
        for (const TerrainShape& s : shapes) blockers.push_back(&s);
        for (const Model& attacker : attacking.models) {
            const PosedModel from = posed_of(attacker);
            for (const Model& m : target.models) {
                if (!fully_visible_past(from, posed_of(m), blockers)) return true;
            }
        }
    }
    return false;
}

std::optional<std::uint32_t> selfless_protector(const GameState& state, const Unit& attacking, const Unit& target,
                                                const Model* model) {
    if (!records_in_play(state)) return std::nullopt;
    const auto knight = [&target](const Model& m) { return model_has_keyword(target, m, "IMPERIAL KNIGHTS"); };
    if (model != nullptr ? !knight(*model) : std::none_of(target.models.begin(), target.models.end(), knight)) {
        return std::nullopt;
    }
    for (const Unit& defender : state.units) {
        if (defender.side != target.side || defender.id == target.id || is_destroyed(defender)) continue;
        const std::optional<std::uint32_t> record = hand_written_record(state, defender, kSelflessProtector);
        if (!record) continue;
        std::vector<TerrainShape> shapes;
        for (const Model& m : defender.models) shapes.push_back(base_shape(m));
        std::vector<const TerrainShape*> blockers;
        blockers.reserve(shapes.size());
        for (const TerrainShape& s : shapes) blockers.push_back(&s);
        for (const Model& attacker : attacking.models) {
            const PosedModel from = posed_of(attacker);
            for (const Model& m : target.models) {
                if (model != nullptr && m.id != model->id) continue;
                if (!knight(m)) continue;
                if (!fully_visible_past(from, posed_of(m), blockers)) return record;
            }
        }
    }
    return std::nullopt;
}

// ---- M203 (D-233, CV1): the records' screens ----

namespace {

// The models of `unit` as the only blockers (D-114).
struct Blockers {
    std::vector<TerrainShape> shapes;
    std::vector<const TerrainShape*> of;
    explicit Blockers(const Unit& unit) {
        for (const Model& m : unit.models) shapes.push_back(base_shape(m));
        of.reserve(shapes.size());
        for (const TerrainShape& x : shapes) of.push_back(&x);
    }
};

bool screen_model(const RecordScreen& sc, const Unit& target, const Model& m) {
    return !sc.models || record_model_matches(*sc.models, target, m);
}

}  // namespace

bool record_screen_cover(const GameState& state, const Unit& attacking, const Model& attacker, const Unit& target,
                         const std::function<bool(const Model&)>& meets_cover) {
    if (!records_in_play(state)) return false;
    for (const Unit& d : state.units) {
        if (d.side != target.side || is_destroyed(d)) continue;
        const auto screens = record_screens(state, d);
        if (screens.empty()) continue;
        const Blockers b(d);
        for (const auto& [ri, sc] : screens) {
            if (!sc.cover) continue;
            if (d.id == target.id) {
                if (sc.self) return true;  // "an attack targets either your unit"
                continue;
            }
            if (!sc.per_model) {
                // 15.10's reading: one or more of its models not fully visible to the attacking model.
                for (const Model& m : target.models) {
                    if (screen_model(sc, target, m) && !fully_visible_past(posed_of(attacker), posed_of(m), b.of)) return true;
                }
                continue;
            }
            // D-198's reading: every model screened from one or more attacking models, or meeting 13.08's own conditions.
            bool any = false;
            const bool all = std::all_of(target.models.begin(), target.models.end(), [&](const Model& m) {
                const bool screened = screen_model(sc, target, m) &&
                                      std::any_of(attacking.models.begin(), attacking.models.end(), [&](const Model& a) {
                                          return !fully_visible_past(posed_of(a), posed_of(m), b.of);
                                      });
                any = any || screened;
                return screened || meets_cover(m);
            });
            if (all && any) return true;
        }
    }
    return false;
}

std::optional<ScreenInvuln> record_screen_invuln(const GameState& state, const Unit& attacking, const Unit& target,
                                                 const Model& model, std::optional<ModelId> attacker) {
    std::optional<ScreenInvuln> best;
    if (!records_in_play(state)) return best;
    // The attacking models judged: the one making the attack where it is known (15.10's reading), otherwise each.
    const auto judged = [&attacker](const Model& a) { return !attacker || a.id == *attacker; };
    for (const Unit& d : state.units) {
        if (d.side != target.side || is_destroyed(d)) continue;
        const auto screens = record_screens(state, d);
        if (screens.empty()) continue;
        const Blockers b(d);
        for (const auto& [ri, sc] : screens) {
            if (sc.invuln == 0) continue;
            bool screened = false;
            if (d.id == target.id) {
                screened = sc.self && screen_model(sc, target, model);
            } else if (sc.per_model) {
                // D-198's reading, judged for the model the attack is allocated to.
                screened = screen_model(sc, target, model) &&
                           std::any_of(attacking.models.begin(), attacking.models.end(), [&](const Model& a) {
                               return !fully_visible_past(posed_of(a), posed_of(model), b.of);
                           });
            } else {
                // 15.10's reading: one or more of the target's models not fully visible to the attacking model.
                screened = std::any_of(attacking.models.begin(), attacking.models.end(), [&](const Model& a) {
                    return judged(a) && std::any_of(target.models.begin(), target.models.end(), [&](const Model& m) {
                               return screen_model(sc, target, m) && !fully_visible_past(posed_of(a), posed_of(m), b.of);
                           });
                });
            }
            if (screened && (!best || sc.invuln < best->invuln)) best = ScreenInvuln{ri, sc.invuln};
        }
    }
    return best;
}

}  // namespace wh40k::core
