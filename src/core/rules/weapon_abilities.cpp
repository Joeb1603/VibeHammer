#include "core/rules/weapon_abilities.hpp"

#include "core/rules/record_effects.hpp"

namespace wh40k::core {

WeaponAbilities weapon_abilities(const Unit& unit, const Model& model, const WeaponProfile& profile) {
    WeaponAbilities out(profile);
    // 15.03 Epic Challenge (M112, D-114): "until the end of the phase, that model's melee weapons have the [PRECISION]
    // ability" (the flag is the phase's).
    if (profile.kind == WeaponKind::Melee && unit.phase_flags.epic_challenge == model.id &&
        !profile.has<ability::Precision>()) {
        out.grant(SourcedAbility{ability::Precision{}, ModifierSource{CoreSource::EpicChallenge, std::nullopt}});
    }
    return out;
}

WeaponAbilities weapon_abilities(const GameState& state, const Unit& unit, const Model& model,
                                 const WeaponProfile& profile) {
    WeaponAbilities out = weapon_abilities(unit, model, profile);
    add_record_weapon_abilities(state, unit, model, profile, out);  // M146 (D-148): returns at once without records
    return out;
}

}  // namespace wh40k::core
