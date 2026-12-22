#include "summaries.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <stdexcept>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "card_text.hpp"
#include "core/model/unit_ability.hpp"
#include "core/model/weapon.hpp"
#include "rules_help.hpp"

namespace wh40k::client {

namespace {

namespace fs = std::filesystem;

nlohmann::json read_json(const fs::path& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("D-181: can't read " + path.string());
    return nlohmann::json::parse(in);
}

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

bool is_x(std::string_view word) {  // a trailing X: "1", "D3", "D6+1", "4+", "6\"", "X"
    if (word.empty()) return false;
    if (word == "x" || word == "X") return true;
    for (const char c : word) {
        const bool ok = std::isdigit(static_cast<unsigned char>(c)) != 0 || c == '+' || c == '"' || c == 'D' ||
                        c == 'd' || c == '-';
        if (!ok) return false;
    }
    return std::any_of(word.begin(), word.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; });
}

}  // namespace

std::string summary_key(std::string_view text) {
    std::string s(text);
    // The leading sign of an effect line, and brackets.
    while (!s.empty() && (s.front() == ' ' || s.front() == '+' || s.front() == '-')) s.erase(s.begin());
    if (lower(std::string_view(s).substr(0, 4)) == "use ") s.erase(0, 4);  // a button: "Use Dark Pacts?"
    if (const std::size_t colon = s.find(':'); colon != std::string::npos) s.resize(colon);
    if (const std::size_t q = s.find('?'); q != std::string::npos) s.resize(q);
    if (const std::size_t paren = s.find(" ("); paren != std::string::npos) s.resize(paren);
    s.erase(std::remove_if(s.begin(), s.end(), [](char c) { return c == '[' || c == ']'; }), s.end());
    while (!s.empty() && s.back() == ' ') s.pop_back();
    // A trailing X.
    if (const std::size_t space = s.rfind(' '); space != std::string::npos && is_x(std::string_view(s).substr(space + 1))) {
        s.resize(space);
    }
    return lower(s);
}

Summaries Summaries::load(const fs::path& data_root) {
    Summaries out;
    const fs::path dir = data_root / "data" / "summaries";
    if (!fs::exists(dir)) return out;
    const nlohmann::json core = read_json(dir / "core.json");
    for (const auto& [name, text] : core.at("stratagems").items()) out.core_[name] = text.get<std::string>();
    std::vector<fs::path> files;
    if (fs::exists(dir / "rules")) {
        for (const fs::directory_entry& e : fs::directory_iterator(dir / "rules")) {
            if (e.path().extension() == ".json") files.push_back(e.path());
        }
    }
    std::sort(files.begin(), files.end());  // a fixed order, whatever the file system's
    for (const fs::path& f : files) {
        const nlohmann::json doc = read_json(f);
        for (const nlohmann::json& s : doc.at("summaries")) {
            out.rules_[s.at("hash").get<std::string>()] = s.at("summary").get<std::string>();
        }
    }
    return out;
}

std::string Summaries::by_hash(std::string_view hash) const {
    const auto it = rules_.find(std::string(hash));
    return it == rules_.end() ? std::string() : it->second;
}

std::string Summaries::stratagem(const core::GameState& state, core::Stratagem s) const {
    if (core::is_core_stratagem(s)) {
        const auto it = core_.find(std::string(core::stratagem_name(s)));
        return it == core_.end() ? std::string() : it->second;
    }
    const std::optional<std::uint32_t> index = core::stratagem_record(s);
    if (!index || !state.army_rules || *index >= state.army_rules->records.size()) return "";
    const core::RuleRecord& r = state.army_rules->records[*index];
    std::string text = by_hash(r.hash);
    for (const std::string& h : r.also_hashes) {
        if (!text.empty()) break;
        text = by_hash(h);
    }
    return text;
}

std::string Summaries::for_name(const core::GameState& state, std::string_view text) const {
    const std::string key = summary_key(text);
    if (key.empty()) return "";
    for (const auto& [name, sentence] : core_) {
        if (lower(name) == key) return sentence;
    }
    if (state.army_rules) {
        for (const core::SideInventory& side : state.army_rules->sides) {
            for (const core::InventoryRule& r : side.rules) {
                if (summary_key(r.name) != key) continue;
                if (std::string s = by_hash(r.hash); !s.empty()) return s;
            }
        }
    }
    // A mission card, by its name as written, or as a secondary's button names it ("Discard Behind Enemy Lines").
    if (std::string s = card_summary(std::string(text)); !s.empty()) return s;
    for (const std::string_view prefix : {"Spend 1 CP: discard ", "Discard ", "Redraw ", "Achieve "}) {
        if (!text.starts_with(prefix)) continue;
        std::string card(text.substr(prefix.size()));
        for (const std::string_view end : {" (", ": ", " and draw"}) {
            if (const std::size_t at = card.find(end); at != std::string::npos) card.resize(at);
        }
        if (std::string s = card_summary(card); !s.empty()) return s;
    }
    // A weapon ability, then a core ability (rules_help's words), each read with its X and without.
    std::string named(text);
    while (!named.empty() && (named.front() == ' ' || named.front() == '+' || named.front() == '-')) named.erase(named.begin());
    if (const std::size_t colon = named.find(':'); colon != std::string::npos) named.resize(colon);
    if (const std::size_t paren = named.find(" ("); paren != std::string::npos) named.resize(paren);
    named.erase(std::remove_if(named.begin(), named.end(), [](char c) { return c == '[' || c == ']'; }), named.end());
    for (const std::string& candidate : {named, key}) {
        const core::WeaponAbility w = core::parse_weapon_ability(candidate);
        if (!std::holds_alternative<core::ability::Unknown>(w)) return weapon_ability_help(w).summary;
    }
    for (const std::string& candidate : {named, key}) {
        const std::optional<core::UnitAbility> u = core::parse_unit_ability(candidate);
        if (u && !std::holds_alternative<core::unit_ability::Unknown>(*u)) return unit_ability_help(*u).summary;
    }
    return "";
}

}  // namespace wh40k::client
