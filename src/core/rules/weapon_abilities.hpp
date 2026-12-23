#pragma once

// M145 (D-147): a weapon's abilities in play: the profile's own, then any a rule grants it (24, 22.04). In M145 the
// only grant is 15.03 Epic Challenge's [PRECISION] on the selected CHARACTER model's melee weapons until the end of the
// phase; records add theirs from M146. A rule that asks whether a weapon has an ability in play reads this, never
// `WeaponProfile::has` alone (a datasheet check, such as the loader's or the builder's, reads the profile).
//
// The attack sequence's own functions take the AttackProfile and the WeaponSelection, which record what was granted at
// selection (`WeaponSelection::precision`), so a save is self-contained.

#include <span>
#include <variant>
#include <vector>

#include "core/model/unit.hpp"
#include "core/model/weapon.hpp"
#include "core/rules/modifier_pipeline.hpp"

namespace wh40k::core {

struct SourcedAbility {
    WeaponAbility ability;
    ModifierSource source;
    friend bool operator==(const SourcedAbility&, const SourcedAbility&) = default;
};

class WeaponAbilities {
public:
    explicit WeaponAbilities(const WeaponProfile& profile) : own_(&profile) {}

    // The profile's own, then the granted ones (has<T>/get<T> read as WeaponProfile's do).
    template <typename T>
    [[nodiscard]] bool has() const {
        if (removed<T>()) return false;  // M174b (D-189, WA1)
        return own_->has<T>() || granted_has<T>();
    }
    template <typename T>
    [[nodiscard]] const T* get() const {
        if (removed<T>()) return nullptr;
        if (const T* p = own_->get<T>()) return p;
        for (const SourcedAbility& g : granted_) {
            if (const T* p = std::get_if<T>(&g.ability)) return p;
        }
        return nullptr;
    }
    // Granted and not the profile's own (a grant of an ability the weapon already has changes nothing).
    template <typename T>
    [[nodiscard]] bool granted_has() const {
        if (removed<T>()) return false;
        for (const SourcedAbility& g : granted_) {
            if (std::holds_alternative<T>(g.ability)) return true;
        }
        return false;
    }
    [[nodiscard]] const WeaponProfile& profile() const { return *own_; }
    [[nodiscard]] std::span<const SourcedAbility> granted() const { return granted_; }
    void grant(SourcedAbility a) { granted_.push_back(std::move(a)); }
    // M174b (D-189, WA1): a rule's "Do not have [Heavy]": the weapon has no ability of that kind in play (its own or
    // granted), whatever its X.
    template <typename T>
    [[nodiscard]] bool removed() const {
        for (const SourcedAbility& r : removed_) {
            if (std::holds_alternative<T>(r.ability)) return true;
        }
        return false;
    }
    [[nodiscard]] bool removed(const WeaponAbility& kind) const {
        for (const SourcedAbility& r : removed_) {
            if (r.ability.index() == kind.index()) return true;
        }
        return false;
    }
    [[nodiscard]] std::span<const SourcedAbility> removals() const { return removed_; }
    void remove(SourcedAbility a) { removed_.push_back(std::move(a)); }

private:
    const WeaponProfile* own_;
    std::vector<SourcedAbility> granted_;  // empty (no allocation) when nothing is granted
    std::vector<SourcedAbility> removed_;  // M174b (D-189): empty unless a record removes one
};

// The abilities of `profile` (one of `model`'s weapons) in play now. The returned view refers to `profile`.
// M146 (D-148): with the state, the records' grants too (record_effects.hpp); every rule in the engine reads this form.
// The form without the state has the core rules' grants only: for [PRECISION] (15.03), [INDIRECT FIRE] and the
// other abilities a record can't grant (rule_record.hpp's grantable ones: [ASSAULT], [HEAVY], [LANCE], [IGNORES
// COVER], [PSYCHIC], [LETHAL HITS], [SUSTAINED HITS], [DEVASTATING WOUNDS], [TWIN-LINKED]).
struct GameState;
[[nodiscard]] WeaponAbilities weapon_abilities(const GameState& state, const Unit& unit, const Model& model,
                                               const WeaponProfile& profile);
[[nodiscard]] WeaponAbilities weapon_abilities(const Unit& unit, const Model& model, const WeaponProfile& profile);

}  // namespace wh40k::core
