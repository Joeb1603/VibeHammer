#include "datasheet_view.hpp"

#include "core/model/attached.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <type_traits>
#include <variant>

#include "core/geometry/units.hpp"
#include "core/model/dice_expr.hpp"
#include "core/rules/characteristics.hpp"
#include "pregame_notice.hpp"

namespace wh40k::client {

namespace {

std::string inches(float mm) {
    const float in = core::mm_to_inches(mm);
    const float rounded = std::round(in);
    char buf[32];
    if (std::fabs(in - rounded) < 0.05f) {
        std::snprintf(buf, sizeof(buf), "%d\"", static_cast<int>(rounded));
    } else {
        std::snprintf(buf, sizeof(buf), "%.1f\"", static_cast<double>(in));
    }
    return buf;
}

std::string plus(const std::optional<int>& v) { return v ? std::to_string(*v) + "+" : "-"; }
std::string number(const std::optional<int>& v) { return v ? std::to_string(*v) : "-"; }

std::string join(const std::vector<std::string>& items, std::string_view sep) {
    std::string out;
    for (const std::string& s : items) {
        if (!out.empty()) out += sep;
        out += s;
    }
    return out;
}

std::string upper(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

DatasheetWeaponRow weapon_row(const core::WeaponProfile& p) {
    DatasheetWeaponRow r;
    r.name = p.name;
    r.range = p.range_mm ? inches(*p.range_mm) : p.kind == core::WeaponKind::Ranged ? "N/A" : "Melee";  // D-240
    r.attacks = core::to_string(p.attacks);
    r.skill = p.skill ? plus(p.skill) : "N/A";
    r.strength = std::to_string(p.strength);
    r.armour_penetration = std::to_string(p.armour_penetration);
    r.damage = core::to_string(p.damage);
    std::vector<std::string> labels;
    for (const core::WeaponAbility& a : p.abilities) {
        labels.push_back(weapon_ability_label(a));
        r.ability_help.push_back(weapon_ability_help(a));
    }
    r.abilities = join(labels, " ");
    r.attacks_help = random_attacks_help(p);  // D-069
    r.damage_help = random_damage_help(p);
    return r;
}

DatasheetStatRow stat_row(const core::Model& m) {
    const core::Characteristics& c = m.characteristics;
    DatasheetStatRow r;
    r.model_type = m.type_name;
    r.move = c.move_mm ? inches(*c.move_mm) : "-";
    r.toughness = std::to_string(c.toughness);
    r.save = plus(c.save);
    r.invuln_save = plus(c.invuln_save);
    r.wounds = std::to_string(c.wounds);
    r.leadership = plus(c.leadership);
    r.objective_control = number(c.objective_control);
    r.base = base_text(m.base);
    return r;
}

}  // namespace

std::string base_text(const core::Base& base) {
    const auto mm = [](float v) { return std::to_string(static_cast<int>(std::lround(v))); };
    if (base.shape == core::BaseShape::Round) {
        return (base.hull ? "hull " : "") + mm(base.diameter_mm) + "mm";
    }
    // An oval's length first, as base sizes are written ("60 x 35mm"); its width is diameter_mm.
    return (base.hull ? "hull " : "") + mm(base.length_mm) + " x " + mm(base.diameter_mm) + "mm" +
           (base.hull ? "" : " oval");
}

std::string stat_line(const core::Characteristics& c) {
    std::string out = "M " + (c.move_mm ? inches(*c.move_mm) : std::string("-"));
    out += "  T " + std::to_string(c.toughness);
    out += "  Sv " + plus(c.save);
    if (c.invuln_save) out += "  InSv " + plus(c.invuln_save);
    out += "  W " + std::to_string(c.wounds);
    out += "  Ld " + plus(c.leadership);
    out += "  OC " + number(c.objective_control);
    return out;
}

namespace {
// 24.01 (M100): ": VEHICLE", ": NON-MONSTER/VEHICLE" after an ability's name; nothing when it always applies.
std::string condition_suffix(const core::ability::TargetCondition& c) {
    if (c.always()) return "";
    std::string keywords;
    for (const std::string& k : c.keywords) keywords += (keywords.empty() ? "" : "/") + upper(k);
    return ": " + std::string(c.non ? "NON-" : "") + keywords;
}
}  // namespace

std::string weapon_ability_label(const core::WeaponAbility& ability) {
    return std::visit(
        [](const auto& a) -> std::string {
            using T = std::decay_t<decltype(a)>;
            namespace ab = core::ability;
            if constexpr (std::is_same_v<T, ab::Assault>) return "[ASSAULT]";
            else if constexpr (std::is_same_v<T, ab::Heavy>) return "[HEAVY]";
            else if constexpr (std::is_same_v<T, ab::CloseQuarters>) return "[CLOSE-QUARTERS]";
            else if constexpr (std::is_same_v<T, ab::RapidFire>) {
                // M102 (D-104): a random X, "[RAPID FIRE D3]".
                return "[RAPID FIRE " + (a.random ? core::to_string(*a.random) : std::to_string(a.x)) + "]";
            }
            else if constexpr (std::is_same_v<T, ab::Blast>) return "[BLAST " + std::to_string(a.x) + "]";
            else if constexpr (std::is_same_v<T, ab::TwinLinked>) return "[TWIN-LINKED]";
            else if constexpr (std::is_same_v<T, ab::Torrent>) return "[TORRENT]";
            else if constexpr (std::is_same_v<T, ab::Hazardous>) return "[HAZARDOUS]";
            else if constexpr (std::is_same_v<T, ab::DevastatingWounds>) {
                return "[DEVASTATING WOUNDS" + condition_suffix(a.only_against) + "]";
            } else if constexpr (std::is_same_v<T, ab::SustainedHits>) {
                return "[SUSTAINED HITS " + (a.random ? core::to_string(*a.random) : std::to_string(a.x)) +
                       condition_suffix(a.only_against) + "]";  // M102 (D-104): a random X
            } else if constexpr (std::is_same_v<T, ab::LethalHits>) {
                return "[LETHAL HITS" + condition_suffix(a.only_against) + "]";  // 24.23 (M100)
            } else if constexpr (std::is_same_v<T, ab::Psychic>) return "[PSYCHIC]";
            else if constexpr (std::is_same_v<T, ab::Cleave>) return "[CLEAVE " + std::to_string(a.x) + "]";
            else if constexpr (std::is_same_v<T, ab::OneShot>) return "[ONE SHOT]";
            else if constexpr (std::is_same_v<T, ab::IndirectFire>) return "[INDIRECT FIRE]";  // 24.19 (M101)
            else if constexpr (std::is_same_v<T, ab::Precision>) return "[PRECISION]";         // 24.28 (M101)
            else if constexpr (std::is_same_v<T, ab::Harpooned>) return "[HARPOONED]";         // M166 (D-172)
            else if constexpr (std::is_same_v<T, ab::PlasmaWarhead>) return "[PLASMA WARHEAD]";  // M210 (D-240)
            else if constexpr (std::is_same_v<T, ab::ExtraAttacks>) return "[EXTRA ATTACKS]";
            else if constexpr (std::is_same_v<T, ab::IgnoresCover>) return "[IGNORES COVER]";
            else if constexpr (std::is_same_v<T, ab::Anti>) {
                // 24.03 (M99): "[ANTI-INFANTRY 4+]", "[ANTI-NON-MONSTER/VEHICLE 2+]"
                std::string keywords;
                for (const std::string& k : a.keywords) keywords += (keywords.empty() ? "" : "/") + upper(k);
                return "[ANTI-" + std::string(a.non ? "NON-" : "") + keywords + " " + std::to_string(a.threshold) + "+]";
            } else if constexpr (std::is_same_v<T, ab::Melta>) return "[MELTA " + std::to_string(a.x) + "]";
            else if constexpr (std::is_same_v<T, ab::Lance>) return "[LANCE]";
            else return "[" + upper(a.text) + "]";
        },
        ability);
}

namespace {

// An HTML tag at the start of `rest` ("<br>", "<span class=\"kwb\">", "</b>", "<ins>"): its length, or 0. M185's
// enhancements added from Wahapedia's export (D-211) keep its HTML (their text is the hash the survey keys).
std::size_t html_tag_length(std::string_view rest) {
    if (rest.size() < 3 || rest[0] != '<') return 0;
    const unsigned char first = static_cast<unsigned char>(rest[1] == '/' ? rest[2] : rest[1]);
    if (std::isalpha(first) == 0) return 0;
    const std::size_t end = rest.find('>');
    if (end == std::string_view::npos || end > 80 || rest.substr(1, end).find('<') != std::string_view::npos) return 0;
    return end + 1;
}

// The tag's name, lower case ("br", "li", "/b").
std::string html_tag_name(std::string_view tag) {
    std::string name;
    for (std::size_t i = 1; i < tag.size(); ++i) {
        const char c = tag[i];
        if (c == '>' || c == ' ' || (c == '/' && i > 1)) break;
        name += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return name;
}

}  // namespace

std::string clean_ability_text(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size();) {
        const std::string_view rest = text.substr(i);
        if (const std::size_t tag = html_tag_length(rest); tag > 0) {  // D-211: Wahapedia's HTML, as plain text
            const std::string name = html_tag_name(rest.substr(0, tag));
            if (name == "br") {
                out += '\n';
            } else if (name == "li") {
                out += "\n- ";
            }
            i += tag;
        } else if (rest.starts_with("\xC2\xA0")) {  // U+00A0 no-break space
            out += ' ';
            i += 2;
        } else if (rest.starts_with("\xE2\x96\xAA") || rest.starts_with("\xE2\x96\xA0")) {  // U+25AA, U+25A0
            out += '-';
            i += 3;
        } else if (rest.starts_with("**") || rest.starts_with("^^")) {
            i += 2;
        } else {
            out += text[i];
            ++i;
        }
    }
    // Trailing spaces before line breaks and at the end (left by the no-break spaces).
    std::string tidy;
    tidy.reserve(out.size());
    for (const char c : out) {
        if (c == '\n') {
            while (!tidy.empty() && tidy.back() == ' ') tidy.pop_back();
        }
        tidy += c;
    }
    while (!tidy.empty() && (tidy.back() == ' ' || tidy.back() == '\n')) tidy.pop_back();
    return tidy;
}

namespace {

// M145 (D-147): an ability's label. A typed core ability is applied by the engine (an unreadable one is refused at load,
// D-106); every other ability is its rules inventory entry's (the unit's side, by the datasheet that has it).
// M182a (D-201, M183's check): an army rule's record in this game names the keyword (a string of its structure, any
// case, other than its source, name or text): a keyword the core rules don't read is still used here then.
bool names_keyword(const nlohmann::json& j, std::string_view keyword) {
    if (j.is_string()) {
        const std::string& s = j.get_ref<const std::string&>();
        return s.size() == keyword.size() && std::equal(s.begin(), s.end(), keyword.begin(), [](char a, char b) {
                   return std::toupper(static_cast<unsigned char>(a)) == std::toupper(static_cast<unsigned char>(b));
               });
    }
    if (j.is_array()) {
        return std::any_of(j.begin(), j.end(), [&](const nlohmann::json& e) { return names_keyword(e, keyword); });
    }
    if (j.is_object()) {
        for (auto it = j.begin(); it != j.end(); ++it) {
            if (it.key() == "source" || it.key() == "name" || it.key() == "text") continue;
            if (names_keyword(it.value(), keyword)) return true;
        }
    }
    return false;
}

HelpEntry keyword_help_in_game(const std::string& keyword, bool faction, const core::ArmyRulesState* army_rules) {
    HelpEntry h = keyword_help(keyword, faction);
    if (h.in_this_game || army_rules == nullptr) return h;
    const bool named = std::any_of(army_rules->records.begin(), army_rules->records.end(),
                                   [&](const core::RuleRecord& r) { return names_keyword(r.json, keyword); });
    if (named) {
        h.summary = "A keyword other rules (datasheets, Stratagems, detachments) can refer to: the army rules in this "
                    "game do.";
        h.in_this_game = true;
    }
    return h;
}

void label_ability(DatasheetAbility& row, const core::AbilityText& a, const std::string& datasheet, core::Side side,
                   const core::ArmyRulesState* army_rules) {
    if (a.ability && !std::holds_alternative<core::unit_ability::Unknown>(*a.ability)) {
        row.applied = true;
        row.label = "Applied: core ability";  // D-185: no rule code
        return;
    }
    if (a.ability) {
        row.label = "Not applied: " + rule_reason_words("24.02 (D-105): an unreadable core ability");
        return;
    }
    if (army_rules == nullptr) {
        row.label = "Not applied: army rules are off";
        return;
    }
    for (const core::InventoryRule& r : army_rules->sides[core::side_index(side)].rules) {
        if (r.key.kind != core::RuleKind::ArmyRule && r.key.kind != core::RuleKind::DatasheetAbility) continue;
        if (r.key.name != a.name) continue;
        if (std::find(r.units.begin(), r.units.end(), datasheet) == r.units.end()) continue;
        row.applied = core::is_applied(r.status);
        // M167 (D-173): a rule not in play is neither applied nor missing.
        // D-185: an applied rule needs no reason; the others say why in words.
        if (row.applied) {
            row.label = "Applied";
        } else {
            row.label = std::string(r.status == core::RuleStatus::NotInPlay ? "Not in play: " : "Not applied: ") +
                        rule_reason_words(r.reason);
        }
        return;
    }
    row.label = "Not applied: " + rule_reason_words("D-147: not in the army's rules");
}

// Adds `row` to a part's abilities (from index `first`), one row to a name: a datasheet's Leader (the units it can lead)
// and the core ability Leader (24.22) are one, with both texts and the core ability's help and label.
void add_ability(std::vector<DatasheetAbility>& rows, std::size_t first, DatasheetAbility row) {
    const auto same = std::find_if(rows.begin() + static_cast<std::ptrdiff_t>(first), rows.end(),
                                   [&](const DatasheetAbility& o) { return o.name == row.name; });
    if (same == rows.end() || same->help.has_value() == row.help.has_value()) {
        rows.push_back(std::move(row));
        return;
    }
    const std::string text = same->text + "\n" + row.text;
    if (row.help) *same = std::move(row);
    same->text = text;
}

}  // namespace

DatasheetView datasheet_view(const core::Unit& unit, const core::ArmyRulesState* army_rules) {
    DatasheetView v;
    v.name = core::attached_unit_name(unit);  // D-109: "Legionaries + Chaos Lord"
    if (!unit.attached.empty()) {
        const auto models = [](int left, std::size_t total) {
            return std::to_string(left) + " of " + std::to_string(total) + (total == 1 ? " model" : " models");
        };
        // The bodyguard's models as set up: the starting strength less the leading parts'.
        std::size_t led = 0;
        for (const core::AttachedUnit& p : unit.attached) led += p.models.size();
        const auto bodyguard_total = static_cast<std::size_t>(std::max(0, unit.starting_strength - static_cast<int>(led)));
        // M210 (D-240): its own datasheet's models (a unit that joined it has its own line).
        const auto own = std::count_if(unit.models.begin(), unit.models.end(), [&unit](const core::Model& m) {
            return core::attached_part_of(unit, m.id) == nullptr;
        });
        v.parts.push_back(unit.name + (core::is_attached(unit) ? " (bodyguard unit): " : ": ") +
                          models(static_cast<int>(own), bodyguard_total));
        for (const core::AttachedUnit& p : unit.attached) {
            v.parts.push_back(p.name + " (" + core::role_name(p.role) + " unit): " +
                              models(core::models_left(unit, p), p.models.size()));
        }
    }
    v.side = unit.side == core::Side::A ? "Side A" : "Side B";
    v.models = std::to_string(unit.models.size()) + "/" + std::to_string(unit.starting_strength) + " models";
    v.battle_shocked = unit.battle_shocked;
    if (unit.models.size() == 1 && unit.starting_strength == 1) {
        const core::Model& m = unit.models.front();
        v.wounds = std::to_string(m.wounds_remaining) + "/" + std::to_string(core::wounds_characteristic(unit, m)) + " wounds";
    } else {
        for (const core::Model& m : unit.models) {
            const int full = core::wounds_characteristic(unit, m);
            if (m.wounds_remaining >= full) continue;
            v.wounds += (v.wounds.empty() ? "" : ", ") + ("one " + m.type_name) + " has " +
                        std::to_string(m.wounds_remaining) + " of " + std::to_string(full) + " wounds left";
        }
    }

    // One stat row per model type and characteristics, in the order the models appear.
    std::vector<const core::Model*> row_models;
    for (const core::Model& m : unit.models) {
        const auto same = std::find_if(row_models.begin(), row_models.end(), [&](const core::Model* r) {
            return r->type_name == m.type_name && r->characteristics == m.characteristics;
        });
        if (same == row_models.end()) {
            row_models.push_back(&m);
            v.stats.push_back(stat_row(m));
            v.stats.back().count = 1;
        } else {
            ++v.stats[static_cast<std::size_t>(same - row_models.begin())].count;
        }
    }

    // Each weapon once (by name), with every profile; how many models carry it.
    std::vector<std::string> seen;
    std::vector<std::size_t> first_row;  // per seen weapon: index of its first profile row
    std::vector<bool> is_melee;
    std::vector<std::size_t> row_count;
    for (const core::Model& m : unit.models) {
        for (const core::Weapon& w : m.weapons) {
            const auto it = std::find(seen.begin(), seen.end(), w.name);
            if (it != seen.end()) {
                const auto k = static_cast<std::size_t>(it - seen.begin());
                auto& rows = is_melee[k] ? v.melee : v.ranged;
                for (std::size_t r = 0; r < row_count[k]; ++r) ++rows[first_row[k] + r].carried_by;
                continue;
            }
            const bool melee = w.kind == core::WeaponKind::Melee;
            auto& rows = melee ? v.melee : v.ranged;
            seen.push_back(w.name);
            is_melee.push_back(melee);
            first_row.push_back(rows.size());
            row_count.push_back(w.profiles.size());
            for (const core::WeaponProfile& p : w.profiles) {
                rows.push_back(weapon_row(p));
                rows.back().carried_by = 1;
            }
        }
    }

    for (const core::AbilityText& a : unit.abilities) {
        DatasheetAbility row{clean_ability_text(a.name), clean_ability_text(a.text), std::nullopt, false, {}};
        if (a.ability) row.help = unit_ability_help(*a.ability);  // M103 (D-105)
        label_ability(row, a, unit.name, unit.side, army_rules);
        add_ability(v.abilities, 0, std::move(row));
    }
    // M107 (D-109): each leading part's abilities after the bodyguard's (19.04: each model has its own datasheet's).
    for (const core::AttachedUnit& p : unit.attached) {
        const std::size_t first = v.abilities.size();
        for (const core::AbilityText& a : p.abilities) {
            DatasheetAbility row{p.name + ": " + clean_ability_text(a.name), clean_ability_text(a.text), std::nullopt, false, {}};
            if (a.ability) row.help = unit_ability_help(*a.ability);
            label_ability(row, a, p.name, unit.side, army_rules);
            // The bodyguard's own already says it (Dark Pacts).
            const std::string name = clean_ability_text(a.name);
            const bool said = std::any_of(v.abilities.begin(), v.abilities.begin() + static_cast<std::ptrdiff_t>(first),
                                          [&](const DatasheetAbility& o) {
                                              return o.name == name && o.text == row.text && o.label == row.label;
                                          });
            if (!said) add_ability(v.abilities, first, std::move(row));
        }
    }
    // 19.03: an attached unit has every keyword of its parts (each listed once, the bodyguard's first).
    std::vector<std::string> keywords = unit.keywords;
    std::vector<std::string> faction_keywords = unit.faction_keywords;
    for (const core::AttachedUnit& p : unit.attached) {
        for (const std::string& k : p.keywords) {
            if (std::find(keywords.begin(), keywords.end(), k) == keywords.end()) keywords.push_back(k);
        }
        for (const std::string& k : p.faction_keywords) {
            if (std::find(faction_keywords.begin(), faction_keywords.end(), k) == faction_keywords.end()) {
                faction_keywords.push_back(k);
            }
        }
    }
    v.keywords = join(keywords, ", ");
    v.faction_keywords = join(faction_keywords, ", ");
    for (const std::string& k : keywords) v.keyword_help.push_back(keyword_help_in_game(k, false, army_rules));
    for (const std::string& k : faction_keywords) {
        v.faction_keyword_help.push_back(keyword_help_in_game(k, true, army_rules));
    }
    return v;
}

}  // namespace wh40k::client
