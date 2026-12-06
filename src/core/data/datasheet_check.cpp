#include "core/data/datasheet_check.hpp"

#include <algorithm>
#include <cctype>
#include <variant>

#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "core/model/unit.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/core_abilities.hpp"

namespace wh40k::core {

namespace {

using Json = nlohmann::json;

std::string upper(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return s;
}

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

void replace_all(std::string& text, const std::string& from, const std::string& to) {
    if (from.empty()) return;
    for (std::size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size())) {
        text.replace(at, from.size(), to);
    }
}

// The flags and unreadable abilities, from the file as written (a file that doesn't load has them too).
void read_flags(const Json& j, DatasheetCheck& out) {
    std::vector<std::string> flags;
    if (const auto it = j.find("keywords"); it != j.end() && it->is_array()) {
        for (const Json& k : *it) {
            if (!k.is_string()) continue;
            const std::string kw = upper(k.get<std::string>());
            if (kw == "AIRCRAFT" || kw == "FLY" || kw == "FRAME") flags.push_back(kw);
        }
    }
    if (const auto it = j.find("abilities"); it != j.end() && it->is_array()) {
        std::vector<AbilityText> abilities;
        for (const Json& a : *it) {
            if (!a.is_object() || !a.contains("name") || !a["name"].is_string()) continue;
            const std::string text = a.contains("text") && a["text"].is_string() ? a["text"].get<std::string>() : "";
            abilities.push_back(make_ability_text(a["name"].get<std::string>(), text));
            if (lower(text).find("surge move") != std::string::npos) flags.emplace_back("surge move");
        }
        for (const AbilityText& a : abilities) {
            if (!a.ability) continue;
            if (std::holds_alternative<unit_ability::Hover>(*a.ability)) flags.emplace_back("Hover");
            if (std::holds_alternative<unit_ability::SuperHeavyWalker>(*a.ability)) {
                flags.emplace_back("Super-Heavy Walker");
            }
        }
        for (const unit_ability::Unknown& u : unreadable_core_abilities(abilities)) {
            out.unreadable_abilities.push_back(u.text);
        }
    }
    if (const auto it = j.find("model_types"); it != j.end() && it->is_array()) {
        for (const Json& mt : *it) {
            const auto base = mt.find("base");
            if (base != mt.end() && base->is_object() && base->value("hull", false)) flags.emplace_back("hull");
        }
    }
    std::sort(flags.begin(), flags.end());
    flags.erase(std::unique(flags.begin(), flags.end()), flags.end());
    out.flags = std::move(flags);
}

}  // namespace

DatasheetCheck check_datasheet_file(const std::filesystem::path& repo_root, const std::string& unit_file) {
    DatasheetCheck out;
    const std::filesystem::path path = repo_root / unit_file;
    Json j;
    try {
        j = read_json_file(path);
    } catch (const DataError& e) {
        out.problem = e.what();
        replace_all(out.problem, path.string(), unit_file);
        return out;
    }
    read_flags(j, out);
    try {
        const Datasheet ds = parse_datasheet(j);
        out.loads = true;
        out.list_building = ds.list_building.has_value();
        for (const Weapon& w : ds.weapons) {
            for (const WeaponProfile& p : w.profiles) {
                if (const auto why = unimplemented_ability_problem(p)) {
                    out.refused_profiles.push_back({w.name, p.name, *why});
                }
            }
        }
    } catch (const DataError& e) {
        out.problem = e.what();
    }
    return out;
}

Json datasheet_check_json(const DatasheetCheck& c) {
    Json j{{"loads", c.loads}};
    if (c.loads) {
        j["list_building"] = c.list_building;
    } else {
        j["problem"] = c.problem;
    }
    if (!c.refused_profiles.empty()) {
        Json list = Json::array();
        for (const RefusedProfile& r : c.refused_profiles) {
            list.push_back(Json{{"weapon", r.weapon}, {"profile", r.profile}, {"reason", r.reason}});
        }
        j["refused_profiles"] = std::move(list);
    }
    if (!c.unreadable_abilities.empty()) j["unreadable_abilities"] = c.unreadable_abilities;
    if (!c.flags.empty()) j["flags"] = c.flags;
    return j;
}

}  // namespace wh40k::core
