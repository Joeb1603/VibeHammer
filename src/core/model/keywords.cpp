#include "core/model/keywords.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

#include "core/model/attached.hpp"

namespace wh40k::core {

namespace {

constexpr std::string_view kWarlordKeyword = "Warlord";

bool iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

bool lists_have(const std::vector<std::string>& keywords, const std::vector<std::string>& faction_keywords,
                std::string_view keyword) {
    for (const std::string& k : keywords) {
        if (iequals(k, keyword)) {
            return true;
        }
    }
    for (const std::string& k : faction_keywords) {
        if (iequals(k, keyword)) {
            return true;
        }
    }
    return false;
}

}  // namespace

bool granted_in_effect(const Unit& unit, const GrantedRule& g) {
    if (g.effect) return false;  // M161 (D-167): a conditional grant is read only with the state (grant_holds_now)
    if (g.sources.empty()) return true;
    return std::any_of(unit.models.begin(), unit.models.end(), [&g](const Model& m) {
        return std::find(g.sources.begin(), g.sources.end(), m.id) != g.sources.end();
    });
}

bool has_granted_keyword(const Unit& unit, const Model& model, std::string_view keyword) {
    for (const GrantedRule& g : model.granted) {
        if (!g.keyword.empty() && iequals(g.keyword, keyword) && granted_in_effect(unit, g)) return true;
    }
    return false;
}

bool has_keyword(const Unit& unit, std::string_view keyword) {
    // M139 (D-141): 25.04: the WARLORD keyword is its model's (a unit has it while that model is in it).
    if (iequals(keyword, kWarlordKeyword)) {
        return std::any_of(unit.models.begin(), unit.models.end(), [](const Model& m) { return m.warlord; });
    }
    if (unit.attached.empty()) {
        if (lists_have(unit.keywords, unit.faction_keywords, keyword)) return true;
        // M146 (D-148): app 02.05.01: a unit has every keyword of its models (a record's grant to one of them).
        return std::any_of(unit.models.begin(), unit.models.end(), [&unit, keyword](const Model& m) {
            return !m.granted.empty() && has_granted_keyword(unit, m, keyword);
        });
    }
    // D-109: 19.03 / FAQ Q51: while one of its models has it.
    if (unit.models.empty()) {
        if (lists_have(unit.keywords, unit.faction_keywords, keyword)) return true;
        return std::any_of(unit.attached.begin(), unit.attached.end(), [keyword](const AttachedUnit& p) {
            return lists_have(p.keywords, p.faction_keywords, keyword);
        });
    }
    return std::any_of(unit.models.begin(), unit.models.end(),
                       [&unit, keyword](const Model& m) { return model_has_keyword(unit, m, keyword); });
}

bool model_has_keyword(const Unit& unit, const Model& model, std::string_view keyword) {
    if (iequals(keyword, kWarlordKeyword)) return model.warlord;  // M139 (D-141): 25.04
    if (!model.granted.empty() && has_granted_keyword(unit, model, keyword)) return true;  // M146 (D-148)
    const AttachedUnit* part = attached_part_of(unit, model.id);
    return part != nullptr ? lists_have(part->keywords, part->faction_keywords, keyword)
                           : lists_have(unit.keywords, unit.faction_keywords, keyword);
}

bool has_any_keyword(const Unit& unit, std::span<const std::string> keywords) {
    for (const std::string& k : keywords) {
        if (has_keyword(unit, k) || has_keyword(unit, k + "s")) return true;
        if (k.size() > 1 && (k.back() == 's' || k.back() == 'S') && has_keyword(unit, std::string_view(k).substr(0, k.size() - 1))) {
            return true;
        }
    }
    return false;
}

bool is_character(const Unit& unit, const Model& model) {
    return model_has_keyword(unit, model, "Character");
}

bool is_monster_or_vehicle(const Unit& unit, const Model& model) {
    return model_has_keyword(unit, model, "Monster") || model_has_keyword(unit, model, "Vehicle");
}

bool is_explosives_or_grenades(const Unit& unit, const Model& model) {
    // App 02.05.01: keywords separated by slashes mean any one of them; a keyword's singular and plural are alike.
    for (const std::string_view k : {"Explosives", "Explosive", "Grenades", "Grenade"}) {
        if (model_has_keyword(unit, model, k)) return true;
    }
    return false;
}

bool is_destroyed(const Unit& unit) {
    return unit.models.empty();
}

}  // namespace wh40k::core
