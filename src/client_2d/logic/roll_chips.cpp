#include "roll_chips.hpp"

#include <algorithm>
#include <array>
#include <optional>

#include "core/rules/attack_sequence.hpp"
#include "core/state/queries.hpp"

namespace wh40k::client {

namespace {

std::string plus(int n) { return std::to_string(n) + "+"; }

// The lowest unmodified D6 that passes, or nullopt when none does.
template <typename Passes>
std::optional<int> lowest_passing(Passes passes) {
    for (int d = 1; d <= 6; ++d) {
        if (passes(d)) return d;
    }
    return std::nullopt;
}

std::optional<int> wound_needed(const core::AttackProfile& profile, int toughness) {
    return lowest_passing([&](int d) {
        const std::array<int, 1> face{d};
        return core::judge_wound_rolls(profile, toughness, face).wounds() > 0;
    });
}

// "Hit 4+", worse or better than `usual` (the roll without its modifiers).
RollChip roll_chip(const std::string& name, std::optional<int> needed, std::optional<int> usual, const std::string& why) {
    RollChip chip;
    chip.text = needed ? name + " " + plus(*needed) : name + ": can't";
    if (needed != usual) {
        chip.tone = !needed || (usual && *needed > *usual) ? ChipTone::Worse : ChipTone::Better;
        chip.why = why + (usual ? " Without modifiers: " + plus(*usual) + "." : "");
    }
    return chip;
}

}  // namespace

std::optional<int> hit_needed(const core::AttackProfile& profile) {
    if (profile.torrent || !profile.skill) return std::nullopt;
    return lowest_passing([&](int d) {
        const std::array<int, 1> face{d};
        return core::judge_hit_rolls(profile, 1, face).hits() > 0;
    });
}

std::optional<int> wound_needed_on(const core::AttackProfile& profile, int required) {
    return lowest_passing([&](int d) {
        return core::wound_roll_result(d, core::cap_hit_wound_modifier(profile.wound_modifier), required,
                                       profile.critical_wound_on, profile.critical_wound_on_success)
                   .outcome != core::WoundOutcome::Fail;
    });
}

std::optional<int> save_needed(const core::AllocationGroup& group, int armour_penetration) {
    return lowest_passing([&](int d) {
        return core::check_save_roll(d, group, armour_penetration).outcome != core::SaveOutcome::InflictsDamage;
    });
}

std::vector<RollChip> roll_chips(const core::GameState& state, std::span<const core::WeaponSelection> selections,
                                 const core::AttackContext& context, core::WeaponKind kind) {
    if (selections.empty()) return {};
    const core::Unit* target = state.find_unit(selections.front().target);
    if (target == nullptr || target->models.empty()) return {};
    // The shots in cover speak for the volley (the chip says how many they are).
    const auto in_cover = [](const core::WeaponSelection& s) { return s.benefit_of_cover; };
    const auto covered = std::count_if(selections.begin(), selections.end(), in_cover);
    const auto it = std::find_if(selections.begin(), selections.end(), in_cover);
    const core::WeaponSelection& shown = it != selections.end() ? *it : selections.front();
    const core::AttackValues values = core::selection_attack_values(state, shown, context);
    const core::AttackProfile profile = core::to_attack_profile(values);
    std::vector<RollChip> out;

    if (values.torrent || !values.skill) {
        out.push_back({"Hits automatically", ChipTone::Better, "[TORRENT]: no hit roll is made."});
    } else {
        const std::string skill = kind == core::WeaponKind::Ranged ? "BS " : "WS ";
        const std::optional<int> needed = hit_needed(profile);
        // 15.09: a snap shot hits on its unmodified roll, whatever the skill.
        const bool cover_shows = !values.snap_shooting && covered > 0 && values.skill->value > values.skill->base;
        if (cover_shows) {
            RollChip cover{"Cover: " + skill + plus(values.skill->base) + " \u2192 " + plus(values.skill->value),
                           ChipTone::Worse, "The target has the benefit of cover."};
            if (static_cast<std::size_t>(covered) != selections.size()) {
                cover.text += " (" + std::to_string(covered) + " of " + std::to_string(selections.size()) + ")";
            }
            out.push_back(std::move(cover));
        }
        // With cover the only change, its chip already says the roll.
        if (!cover_shows || needed != std::optional<int>(values.skill->value)) {
            out.push_back(roll_chip("Hit", needed, values.skill->base,
                                    values.snap_shooting ? "Snap shooting hits on an unmodified roll only."
                                                         : "The hit roll or its skill is modified."));
        }
    }

    const int toughness = core::target_toughness(state, *target);
    out.push_back(roll_chip("Wound", wound_needed(profile, toughness),
                            core::required_wound_roll(values.strength.base, toughness),
                            "The Strength or the wound roll is modified."));

    const std::vector<core::AllocationGroup> groups = core::create_allocation_groups(
        state, *target, core::save_against(state, core::find_unit_of_model(state, shown.attacker)->id, shown,
                                           profile, kind));
    if (!groups.empty()) {
        const std::optional<int> save = save_needed(groups.front(), values.armour_penetration.value);
        out.push_back({save ? "Save " + plus(*save) : std::string("No save"), ChipTone::Plain,
                       "What the target needs to save, after this weapon's AP."});
    }
    return out;
}

}  // namespace wh40k::client
