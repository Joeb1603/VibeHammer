#include "core/rules/mortal_wounds.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>

#include "core/model/keywords.hpp"
#include "core/rules/characteristics.hpp"

namespace wh40k::core {

std::vector<ModelId> mortal_wound_candidates(const Unit& unit) {
    std::vector<ModelId> wounded_other;      // tier 1
    std::vector<ModelId> other;              // tier 2: all non-CHARACTER models
    std::vector<ModelId> wounded_character;  // tier 3
    std::vector<ModelId> character;          // tier 4: all CHARACTER models
    for (const Model& m : unit.models) {
        if (is_character(unit, m)) {
            character.push_back(m.id);
            if (is_wounded(unit, m)) wounded_character.push_back(m.id);
        } else {
            other.push_back(m.id);
            if (is_wounded(unit, m)) wounded_other.push_back(m.id);
        }
    }
    if (!wounded_other.empty()) return wounded_other;
    if (!other.empty()) return other;
    if (!wounded_character.empty()) return wounded_character;
    return character;
}

MortalWoundsResult inflict_mortal_wounds(Unit& unit, int count, const ModelChooser& choose, bool ask_when_forced,
                                         const FeelNoPainRoller& fnp, bool psychic, const FeelNoPainOf& fnp_of) {
    MortalWoundsResult out;
    for (int i = 0; i < count; ++i) {
        const std::vector<ModelId> options = mortal_wound_candidates(unit);
        if (options.empty()) {
            out.not_inflicted = count - i;  // the unit is destroyed
            break;
        }
        ModelId chosen = options.front();
        if (options.size() > 1 || ask_when_forced) {
            chosen = choose(unit, options);
            if (std::find(options.begin(), options.end(), chosen) == options.end()) {
                throw std::logic_error("06.02: selected model " + std::to_string(chosen.v) +
                                       " is not a legal choice");
            }
        }
        // 06.02 Resolve Damage: loses 1 wound (24.12; D-144 follow-up: a mortal wound; M148, D-150: a psychic attack
        // when a psychic ability inflicts it, 22.03)
        const DamageResult d = resolve_damage(unit, chosen, 1, fnp, WoundOrigin{true, psychic}, fnp_of);
        out.models_destroyed += d.destroyed ? 1 : 0;
        out.steps.push_back(d);
    }
    return out;
}

HazardRolls judge_hazard_rolls(const Unit& unit, std::span<const int> faces) { return judge_hazard_rolls(unit, faces, 0); }

HazardRolls judge_hazard_rolls(const Unit& unit, std::span<const int> faces, int modifier) {
    const std::vector<int> each(faces.size(), modifier);
    return judge_hazard_rolls_each(unit, faces, each);
}

HazardRolls judge_hazard_rolls_each(const Unit& unit, std::span<const int> faces, std::span<const int> modifiers) {
    HazardRolls out;
    bool all_monster_vehicle = !unit.models.empty();
    for (const Model& m : unit.models) {
        all_monster_vehicle = all_monster_vehicle && is_monster_or_vehicle(unit, m);
    }
    const int per_failure = all_monster_vehicle ? 3 : 1;
    for (std::size_t i = 0; i < faces.size(); ++i) {
        const int r = faces[i];
        out.rolls.push_back(r);
        if (r + (i < modifiers.size() ? modifiers[i] : 0) <= 2) {
            ++out.failures;
            out.mortal_wounds += per_failure;
        }
    }
    return out;
}

HazardRolls make_hazard_rolls(DiceSource& dice, const Unit& unit, int count) {
    const std::vector<int> faces = roll_d6s(dice, count);
    return judge_hazard_rolls(unit, faces);
}

}  // namespace wh40k::core
