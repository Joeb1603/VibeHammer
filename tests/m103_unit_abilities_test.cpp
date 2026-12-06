// M103 (D-105): unit core abilities as data. A datasheet ability's name gives its typed core ability (24.01, the app's
// 24.01.01), with 24.02's duplicated abilities and Scouts' lowest-number rule; the regenerated datasheets (BSData's name
// modifiers and the Chameleonic condition, D-070); and the JSON, which carries nothing new, so older files read and
// write byte for byte. No core unit ability is applied yet.

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/datasheet.hpp"
#include "core/engine/replay.hpp"
#include "core/model/unit_ability.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/serialization/json.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
namespace ua = wh40k::core::unit_ability;
using Json = nlohmann::json;
using wh40k::test::repo_root;

namespace {

UnitAbility parsed(std::string_view name) {
    const std::optional<UnitAbility> a = parse_unit_ability(name);
    EXPECT_TRUE(a.has_value()) << name;
    return a.value_or(UnitAbility{ua::Unknown{"?", "?"}});
}

// The name parses as an unreadable core ability (ua::Unknown) naming `ability`.
void expect_unknown(std::string_view name, std::string_view ability) {
    const UnitAbility a = parsed(name);
    const auto* u = std::get_if<ua::Unknown>(&a);
    ASSERT_NE(u, nullptr) << name;
    EXPECT_EQ(u->ability, ability) << name;
    EXPECT_EQ(u->text, name);
    EXPECT_EQ(to_string(a), name);  // shown as the datasheet writes it
}

std::vector<AbilityText> abilities(std::initializer_list<const char*> names) {
    std::vector<AbilityText> out;
    for (const char* n : names) out.push_back(make_ability_text(n, "text"));
    return out;
}

std::string read_file(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

const AbilityText* find(const std::vector<AbilityText>& list, std::string_view name) {
    for (const AbilityText& a : list) {
        if (a.name == name) return &a;
    }
    return nullptr;
}

}  // namespace

// ---- 24.01: a core ability's name gives its typed ability ----

TEST(R24_01_UnitAbilities, EveryCoreAbilityParsesFromItsDatasheetName) {
    EXPECT_EQ(parsed("Deadly Demise D6"), UnitAbility{ua::DeadlyDemise{parse_dice_expr("D6")}});
    EXPECT_EQ(parsed("Deadly Demise 1"), UnitAbility{ua::DeadlyDemise{DiceExpr::fixed(1)}});
    EXPECT_EQ(parsed("Deadly Demise 2D6+6"), UnitAbility{ua::DeadlyDemise{parse_dice_expr("2D6+6")}});
    EXPECT_EQ(parsed("Deep Strike"), UnitAbility{ua::DeepStrike{}});
    EXPECT_EQ(parsed("Feel No Pain 5+"), UnitAbility{ua::FeelNoPain{5}});
    EXPECT_EQ(parsed("Fights First"), UnitAbility{ua::FightsFirst{}});
    EXPECT_EQ(parsed("Firing Deck 2"), UnitAbility{ua::FiringDeck{2}});
    EXPECT_EQ(parsed("Firing Deck 45"), UnitAbility{ua::FiringDeck{45}});
    EXPECT_EQ(parsed("Hover"), UnitAbility{ua::Hover{}});
    EXPECT_EQ(parsed("Infiltrators"), UnitAbility{ua::Infiltrators{}});
    EXPECT_EQ(parsed("Leader"), UnitAbility{ua::Leader{}});
    EXPECT_EQ(parsed("Lone Operative"), UnitAbility{ua::LoneOperative{}});
    EXPECT_EQ(parsed("Lone Operative 18\""), UnitAbility{ua::LoneOperative{18}});
    EXPECT_EQ(parsed("Scouts 8\""), UnitAbility{ua::Scouts{8}});
    EXPECT_EQ(parsed("Stealth"), UnitAbility{ua::Stealth{}});
    EXPECT_EQ(parsed("Support"), UnitAbility{ua::Support{}});
    EXPECT_EQ(parsed("Super-Heavy Walker"), UnitAbility{ua::SuperHeavyWalker{}});
    EXPECT_EQ(parsed("Damaged 4"), UnitAbility{ua::Damaged{4}});
}

TEST(R24_01_UnitAbilities, CaseHyphensSpacingAndInchMarksDoNotMatter) {
    EXPECT_EQ(parsed("super heavy walker"), UnitAbility{ua::SuperHeavyWalker{}});
    EXPECT_EQ(parsed("Super\xE2\x80\x91Heavy  Walker"), UnitAbility{ua::SuperHeavyWalker{}});  // U+2011
    EXPECT_EQ(parsed("DEADLY DEMISE d3"), UnitAbility{ua::DeadlyDemise{parse_dice_expr("D3")}});
    EXPECT_EQ(parsed("Scouts 6\xE2\x80\xB3"), UnitAbility{ua::Scouts{6}});  // U+2033 double prime
    EXPECT_EQ(parsed("Scouts 9\xE2\x80\x9D"), UnitAbility{ua::Scouts{9}});  // U+201D
}

TEST(R24_01_UnitAbilities, ADatasheetsOwnAbilityIsNoCoreAbility) {
    for (const char* own : {"Synapse", "Bolter Discipline", "Combat Doctrines", "Dark Pacts", "Shadow in the Warp",
                            "Damaged: 1-5 Wounds Remaining", "Hovering Death", "Spiritual Leader", "Leadership",
                            "Invulnerable Save", ""}) {
        EXPECT_EQ(parse_unit_ability(own), std::nullopt) << own;
    }
}

TEST(R24_01_UnitAbilities, LabelsReadBackAsTheSameAbility) {
    for (const char* name : {"Deadly Demise D6+2", "Deadly Demise 1", "Deep Strike", "Feel No Pain 4+", "Fights First",
                             "Firing Deck 7", "Hover", "Infiltrators", "Leader", "Lone Operative",
                             "Lone Operative 15\"", "Scouts 6\"", "Stealth", "Support", "Super-Heavy Walker",
                             "Damaged 6"}) {
        const UnitAbility a = parsed(name);
        EXPECT_EQ(to_string(a), name);
        EXPECT_EQ(parse_unit_ability(to_string(a)), std::optional<UnitAbility>{a}) << name;
    }
}

TEST(R24_01_UnitAbilities, RuleNumbers) {
    EXPECT_EQ(rule_number(parsed("Deadly Demise D3")), "24.08");
    EXPECT_EQ(rule_number(parsed("Deep Strike")), "24.09");
    EXPECT_EQ(rule_number(parsed("Feel No Pain 6+")), "24.12");
    EXPECT_EQ(rule_number(parsed("Fights First")), "24.13");
    EXPECT_EQ(rule_number(parsed("Firing Deck 2")), "24.14");
    EXPECT_EQ(rule_number(parsed("Hover")), "24.17");
    EXPECT_EQ(rule_number(parsed("Infiltrators")), "24.20");
    EXPECT_EQ(rule_number(parsed("Leader")), "24.22");
    EXPECT_EQ(rule_number(parsed("Lone Operative")), "24.24");
    EXPECT_EQ(rule_number(parsed("Scouts 6\"")), "24.31");
    EXPECT_EQ(rule_number(parsed("Stealth")), "24.33");
    EXPECT_EQ(rule_number(parsed("Support")), "24.34");
    EXPECT_EQ(rule_number(parsed("Super-Heavy Walker")), "24.35");
    EXPECT_EQ(rule_number(parsed("Damaged 4")), "24.39");
    EXPECT_EQ(rule_number(parsed("Deadly Demise")), "24.08");  // an unreadable one keeps its ability's number
}

// ---- The parse failures: a core ability's name the engine can't read is Unknown, never dropped ----

TEST(R24_08_DeadlyDemise, AnUnreadableXIsUnknown) {
    expect_unknown("Deadly Demise", "Deadly Demise");  // "This ability always takes the form Deadly Demise X"
    expect_unknown("Deadly Demise D4", "Deadly Demise");
    expect_unknown("Deadly Demise 0", "Deadly Demise");
    expect_unknown("Deadly Demise X", "Deadly Demise");
    expect_unknown("Deadly Demise D6 (Aura)", "Deadly Demise");
}

TEST(R24_12_FeelNoPain, AnUnreadableXIsUnknown) {
    expect_unknown("Feel No Pain", "Feel No Pain");  // "always takes the form Feel No Pain X+"
    expect_unknown("Feel No Pain 5+*", "Feel No Pain");  // BSData's starred forms (a condition in the text)
    expect_unknown("Feel No Pain 5", "Feel No Pain");
    expect_unknown("Feel No Pain 7+", "Feel No Pain");
    expect_unknown("Feel No Pain 1+", "Feel No Pain");
}

TEST(R24_14_FiringDeck, AnUnreadableXIsUnknown) {
    expect_unknown("Firing Deck", "Firing Deck");
    expect_unknown("Firing Deck 0", "Firing Deck");
    expect_unknown("Firing Deck two", "Firing Deck");
    expect_unknown("Firing Deck 2\"", "Firing Deck");
}

TEST(R24_31_Scouts, AnUnreadableXIsUnknown) {
    expect_unknown("Scouts", "Scouts");  // "always takes the form Scouts X""
    expect_unknown("Scouts 6", "Scouts");  // no inch mark
    expect_unknown("Scouts 0\"", "Scouts");
    expect_unknown("Scouts D6\"", "Scouts");
}

TEST(R24_24_LoneOperative, TheDistanceIs12InchesUnlessGiven) {
    EXPECT_EQ(std::get<ua::LoneOperative>(parsed("Lone Operative")).distance_in(), 12);
    EXPECT_EQ(std::get<ua::LoneOperative>(parsed("Lone Operative 18\"")).distance_in(), 18);
    expect_unknown("Lone Operative 18", "Lone Operative");
    expect_unknown("Lone Operative X\"", "Lone Operative");
}

TEST(R24_39_Damaged, TheAppsFormNeedsANumber) {
    expect_unknown("Damaged", "Damaged");
    expect_unknown("Damaged 1-5", "Damaged");
}

TEST(R24_01_UnitAbilities, AnAbilityWithoutAnXFollowedByMoreWordsIsUnknown) {
    expect_unknown("Stealth (Aura)", "Stealth");
    expect_unknown("Leader 2", "Leader");
    expect_unknown("Deep Strike 9\"", "Deep Strike");
    expect_unknown("Super-Heavy Walker 4", "Super-Heavy Walker");
}

TEST(R24_01_UnitAbilities, UnreadableOnesAreListed) {
    const auto list = abilities({"Synapse", "Deadly Demise", "Feel No Pain 5+", "Scouts 6"});
    const std::vector<ua::Unknown> bad = unreadable_core_abilities(list);
    ASSERT_EQ(bad.size(), 2u);
    EXPECT_EQ(bad[0].text, "Deadly Demise");
    EXPECT_EQ(bad[1].text, "Scouts 6");
}

// ---- The app's 24.01.01: "any numbers following the ability are irrelevant" ----

TEST(R24_01_01_WithTheXAbility, NumbersDoNotMatter) {
    EXPECT_EQ(ability_name(parsed("Deadly Demise D6")), "Deadly Demise");
    EXPECT_EQ(ability_name(parsed("Deadly Demise 1")), "Deadly Demise");
    EXPECT_EQ(ability_name(parsed("Feel No Pain 5+")), "Feel No Pain");
    EXPECT_EQ(ability_name(parsed("Scouts 8\"")), "Scouts");
    EXPECT_EQ(ability_name(parsed("Lone Operative 18\"")), "Lone Operative");
    EXPECT_EQ(ability_name(parsed("Deadly Demise")), "Deadly Demise");
    // The example: Deadly Demise 1, D3 and D6 are each "a model with the Deadly Demise ability".
    EXPECT_TRUE(same_ability(parsed("Deadly Demise 1"), parsed("Deadly Demise D3")));
    EXPECT_TRUE(same_ability(parsed("Deadly Demise D6"), parsed("Deadly Demise D3")));
    EXPECT_TRUE(same_ability(parsed("Feel No Pain 5+"), parsed("Feel No Pain 6+")));
    EXPECT_TRUE(same_ability(parsed("Deadly Demise"), parsed("Deadly Demise D6")));
    EXPECT_FALSE(same_ability(parsed("Leader"), parsed("Support")));
    EXPECT_FALSE(same_ability(parsed("Scouts 6\""), parsed("Infiltrators")));
}

TEST(R24_01_01_WithTheXAbility, HasTheAbilityWhateverItsNumber) {
    const auto list = abilities({"Synapse", "Deadly Demise D3", "Leader", "Leader"});
    EXPECT_TRUE(has_core_ability<ua::DeadlyDemise>(list));
    EXPECT_TRUE(has_core_ability<ua::Leader>(list));
    EXPECT_FALSE(has_core_ability<ua::Stealth>(list));
    EXPECT_FALSE(has_core_ability<ua::DeadlyDemise>(abilities({"Deadly Demise"})));  // unreadable: not known to be it
}

// ---- 24.02 Duplicated Abilities: one instance applies ----

TEST(R24_02_DuplicatedAbilities, InstancesAreKeptInDatasheetOrder) {
    const auto list = abilities({"Feel No Pain 6+", "Synapse", "Feel No Pain 5+"});
    EXPECT_EQ(core_ability_instances<ua::FeelNoPain>(list), (std::vector<ua::FeelNoPain>{{6}, {5}}));
    EXPECT_EQ(deadly_demise(abilities({"Deadly Demise D3", "Deadly Demise 1"})),
              (std::vector<DiceExpr>{parse_dice_expr("D3"), DiceExpr::fixed(1)}));
}

TEST(R24_02_DuplicatedAbilities, TheInstanceThatIsNeverWorseApplies) {
    EXPECT_EQ(feel_no_pain(abilities({"Feel No Pain 6+", "Feel No Pain 5+"})), 5);
    EXPECT_EQ(feel_no_pain(abilities({"Synapse"})), std::nullopt);
    EXPECT_EQ(firing_deck(abilities({"Firing Deck 2", "Firing Deck 6"})), 6);
    EXPECT_EQ(firing_deck(abilities({})), std::nullopt);
    EXPECT_EQ(lone_operative_inches(abilities({"Lone Operative", "Lone Operative 15\""})), 15);
    EXPECT_EQ(lone_operative_inches(abilities({"Lone Operative", "Lone Operative 9\""})), 12);
    EXPECT_EQ(lone_operative_inches(abilities({"Stealth"})), std::nullopt);
    EXPECT_EQ(damaged(abilities({"Damaged 6", "Damaged 4"})), 4);
    EXPECT_EQ(scouts_inches(abilities({"Scouts 6\"", "Scouts 8\""})), 8);
    EXPECT_EQ(scouts_inches(abilities({"Scouts"})), std::nullopt);  // unreadable
}

// 24.02: "in the case of Scouts, you must select the lowest number not shared by every model in that unit".
TEST(R24_02_DuplicatedAbilities, ScoutsPerModelFollowsTheRulesExamples) {
    // "if every model in a unit has both Scouts 6" and Scouts 8", you could select Scouts 8""
    const std::vector<std::vector<AbilityText>> both(5, abilities({"Scouts 6\"", "Scouts 8\""}));
    EXPECT_EQ(scouts_inches(both), 8);
    // "if a unit contains one model with Scouts 6" and five with Scouts 8", you must select Scouts 6""
    std::vector<std::vector<AbilityText>> mixed(5, abilities({"Scouts 8\""}));
    mixed.insert(mixed.begin(), abilities({"Scouts 6\""}));
    EXPECT_EQ(scouts_inches(mixed), 6);
    // 24.31: "if every model in a unit has this ability": one model without it, and no models, give none.
    std::vector<std::vector<AbilityText>> lacking(3, abilities({"Scouts 8\""}));
    lacking.push_back(abilities({"Synapse"}));
    EXPECT_EQ(scouts_inches(lacking), std::nullopt);
    EXPECT_EQ(scouts_inches(std::span<const std::vector<AbilityText>>{}), std::nullopt);
}

// ---- The regenerated datasheets (D-105: BSData's name modifiers and hidden conditions, D-070) ----

TEST(D105_Datasheets, NameModifiersGiveTheX) {
    const Datasheet tyrant = load_datasheet(repo_root() / "data/units/tyranids/hive_tyrant.json");
    ASSERT_NE(find(tyrant.abilities, "Deadly Demise D3"), nullptr);  // the roster's "Deadly Demise D3" (D-070)
    EXPECT_EQ(deadly_demise(tyrant.abilities), (std::vector<DiceExpr>{parse_dice_expr("D3")}));
    EXPECT_EQ(core_ability_instances<ua::Leader>(tyrant.abilities).size(), 2u);  // a profile and the core rule
    EXPECT_EQ(find(tyrant.abilities, "Synapse")->ability, std::nullopt);
    EXPECT_EQ(deadly_demise(load_datasheet(repo_root() / "data/units/tyranids/screamer_killer.json").abilities),
              (std::vector<DiceExpr>{DiceExpr::fixed(1)}));
    EXPECT_EQ(deadly_demise(load_datasheet(repo_root() / "data/units/tyranids/tyrannofex.json").abilities),
              (std::vector<DiceExpr>{parse_dice_expr("D6")}));
    const Datasheet genestealers = load_datasheet(repo_root() / "data/units/tyranids/genestealers.json");
    EXPECT_EQ(scouts_inches(genestealers.abilities), 8);  // the roster's "Scouts 8"" (D-070)
}

TEST(D105_Datasheets, StealthIsHiddenWithoutChameleonic) {
    // D-070: BSData hides the Genestealers' Stealth unless the Chameleonic enhancement is taken by an attached leader;
    // the datasheet as fetched has neither, so the roster doesn't show it and neither does the file.
    const Datasheet genestealers = load_datasheet(repo_root() / "data/units/tyranids/genestealers.json");
    EXPECT_FALSE(has_core_ability<ua::Stealth>(genestealers.abilities));
    EXPECT_EQ(find(genestealers.abilities, "Stealth"), nullptr);
}

TEST(D105_Datasheets, EveryCoreAbilityInTheDataIsReadable) {
    for (const auto& entry : wh40k::test::shipped_unit_files()) {
        const Datasheet ds = load_datasheet(entry.path());
        EXPECT_TRUE(unreadable_core_abilities(ds.abilities).empty()) << entry.path();
    }
    const Datasheet terminators =
        load_datasheet(repo_root() / "data/units/chaos_chaos_space_marines/chaos_terminator_squad.json");
    EXPECT_TRUE(has_core_ability<ua::DeepStrike>(terminators.abilities));
    // The V1 units have no core ability: their rule links are faction and detachment rules.
    for (const char* v1 : {"intercessor_squad", "termagants"}) {
        for (const AbilityText& a : load_datasheet(repo_root() / wh40k::test::shipped_unit_file(v1)).abilities) {
            EXPECT_EQ(a.ability, std::nullopt) << a.name;
        }
    }
}

TEST(D105_Datasheets, AnOldUnitFileReadsAsBefore) {
    // A file written before M103: the X missing, no "core" key on one entry. It loads; the X-less name is shown as
    // written and read as an unreadable Deadly Demise.
    const Json j = Json::parse(R"({
        "name": "Old", "faction_keywords": [], "keywords": [],
        "abilities": [{"name": "Deadly Demise", "text": "t", "core": true}, {"name": "Synapse", "text": "s"},
                      {"name": "Deep Strike", "text": "d"}],
        "composition": {"min_models": 1, "max_models": 1},
        "model_types": [{"name": "Old", "min": 1, "max": 1, "base": {"shape": "round", "diameter_mm": 32.0},
                         "stats": {"M": 6, "T": 4, "Sv": 3, "InSv": null, "W": 2, "Ld": 6, "OC": 2},
                         "default_weapons": [], "weapon_options": []}],
        "weapons": {}})");
    const Datasheet ds = parse_datasheet(j);
    ASSERT_EQ(ds.abilities.size(), 3u);
    EXPECT_EQ(ds.abilities[0].name, "Deadly Demise");
    EXPECT_EQ(ds.abilities[0].text, "t");
    EXPECT_EQ(ds.abilities[0].ability, (std::optional<UnitAbility>{ua::Unknown{"Deadly Demise", "Deadly Demise"}}));
    EXPECT_EQ(ds.abilities[1].ability, std::nullopt);
    EXPECT_EQ(ds.abilities[2].ability, std::optional<UnitAbility>{ua::DeepStrike{}});
}

// ---- JSON: nothing new is written; the typed ability comes back from the name ----

TEST(D105_Serialization, AbilityTextWritesOnlyItsNameAndText) {
    const AbilityText a = make_ability_text("Feel No Pain 5+", "Each time ...");
    EXPECT_EQ(a.ability, std::optional<UnitAbility>{ua::FeelNoPain{5}});
    const Json j = a;
    EXPECT_EQ(j, (Json{{"name", "Feel No Pain 5+"}, {"text", "Each time ..."}}));
    EXPECT_EQ(j.get<AbilityText>(), a);
    const AbilityText own = make_ability_text("Synapse", "s");
    EXPECT_EQ(Json(own).get<AbilityText>(), own);
}

TEST(D105_Serialization, AStateWithTypedAbilitiesRoundTrips) {
    const GameState gs = wh40k::test::load_rosters_scenario();
    bool typed = false;
    for (const Unit& u : gs.units) {
        for (const AbilityText& a : u.abilities) typed = typed || a.ability.has_value();
    }
    EXPECT_TRUE(typed);
    const Json j = gs;
    const GameState back = j.get<GameState>();
    EXPECT_EQ(back, gs);
    EXPECT_EQ(Json(back).dump(), j.dump());
}

TEST(D105_Serialization, AnOldStateFileLoadsAndSavesByteForByte) {
    // tests/data/states/m68_desperate_escape.json was written at M68 (its "Deadly Demise" has no X).
    const std::filesystem::path path = repo_root() / "tests/data/states/m68_desperate_escape.json";
    const std::string text = read_file(path);
    const GameState gs = Json::parse(text).get<GameState>();
    bool old_name = false;
    for (const Unit& u : gs.units) {
        if (const AbilityText* a = find(u.abilities, "Deadly Demise")) {
            old_name = true;
            EXPECT_TRUE(a->ability && std::holds_alternative<ua::Unknown>(*a->ability));
        }
    }
    EXPECT_TRUE(old_name);
    const Json again = gs;
    EXPECT_EQ(again, Json::parse(text));
    EXPECT_EQ(again.dump(1) + "\n", text);
}

TEST(D105_Serialization, EverySavedReplayLoadsAndSavesByteForByte) {
    // The replays' embedded states hold abilities written before and after M103; each file reads and writes as it is.
    const std::filesystem::path tmp = std::filesystem::temp_directory_path() / "wh40k_d105_replay.json";
    int count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(repo_root() / "tests/replays")) {
        if (entry.path().extension() != ".json") continue;
        save_replay(load_replay(entry.path()), tmp);
        EXPECT_EQ(read_file(tmp), read_file(entry.path())) << entry.path();
        ++count;
    }
    std::filesystem::remove(tmp);
    EXPECT_GE(count, 36);
}
