// M182a (D-201): the client half of M182 (PLAN.md): words for batch 4.3's new cases (a choice of up to N options, an
// option set, an allied unit's price, a split), Combat Doctrines and psychic levels in the sidebar and the datasheet
// window, the builder's "Attached to" control reading the roster's bodyguards and roles (roster_bodyguards,
// roster_role_sheets), and M183's check of the client's player-facing text against what the engine applies (the keyword
// help, the core stratagems' cards, the pre-game notice with army rules off, the builder's coverage line, the
// deployment order of a mission-pack game, a fight on death that stays with its unit).

#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <optional>
#include <regex>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "army_builder.hpp"
#include "army_rules_view.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/stratagems.hpp"
#include "event_text.hpp"
#include "pregame_notice.hpp"
#include "rules_help.hpp"
#include "stratagem_picks.hpp"
#include "support/army_rules_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;
using namespace wh40k::test;
using Json = nlohmann::json;

namespace {

bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

// What a player-facing text must not show: raw JSON (braces, a quote that is no inch mark) or a raw key (snake_case).
std::optional<std::string> raw_part(const std::string& text) {
    for (const char* bad : {"{", "}"}) {
        if (text.find(bad) != std::string::npos) return std::string("'") + bad + "'";
    }
    for (std::size_t i = text.find('"'); i != std::string::npos; i = text.find('"', i + 1)) {
        if (i == 0 || std::isdigit(static_cast<unsigned char>(text[i - 1])) == 0) return "'\"' at " + std::to_string(i);
    }
    static const std::regex snake("[a-z0-9]+_[a-z0-9_]+");
    std::smatch m;
    if (std::regex_search(text, m, snake)) return "'" + m.str() + "'";
    return std::nullopt;
}

// A game whose side A holds every shipped record (as M169_Cards builds it), its rules inventory naming each by path.
GameState every_shipped_record() {
    Json scenario = with_stock_rules(small_battle(
        {unit_json("chaos_chaos_space_marines/legionaries.json",
                   {{"Aspiring Champion", 1, {"Close combat weapon", "Bolt pistol", "Boltgun"}},
                    {"Legionary w/ boltgun", 4, {"Boltgun", "Bolt pistol", "Close combat weapon"}}},
                   30.0f)},
        {unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, 20.0f)}));
    std::vector<std::filesystem::path> files;
    for (const auto& e : std::filesystem::recursive_directory_iterator(repo_root() / "data/rules")) {
        if (e.is_regular_file() && e.path().extension() == ".json") files.push_back(e.path());
    }
    std::sort(files.begin(), files.end());
    for (const std::filesystem::path& f : files) {
        const RuleRecord r = parse_rule_record(read_json_file(f), f.string());
        const std::string name = "m182a:" + std::filesystem::relative(f, repo_root()).generic_string();
        scenario["army_rules"]["A"]["rules"].push_back(Json(InventoryRule{r.key, name, r.hash, {}, RuleStatus::Record, "D-148: by its record"}));
        scenario["army_rules"]["records"].push_back(r.json);
    }
    return build(scenario);
}

// The record of the game whose source file is data/rules/<path>.json (as every_shipped_record names it).
std::uint32_t record_at(const GameState& gs, const std::string& path) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (record_name(gs, i) == "m182a:data/rules/" + path + ".json") return i;
    }
    throw std::logic_error("no record " + path);
}

// The number of options of the effect's first choose step, or 0.
std::size_t choose_options(const RuleRecord& r, std::uint32_t effect) {
    const Json& e = r.json.at("effects").at(effect);
    for (const Json& d : e.value("do", Json::array())) {
        if (d.is_object() && d.contains("choose")) {
            const Json& c = d.at("choose");
            return (c.is_object() ? c.at("options") : c).size();
        }
    }
    return 0;
}

// A Space Marines (or chapter) roster in the builder: the faction, its first detachment, and the named datasheets.
ArmyBuilder marines(const std::string& faction, const std::vector<std::string>& names,
                    const std::string& detachment = {}) {
    ArmyBuilder b(repo_root());
    EXPECT_EQ(b.set_faction(Side::A, faction), std::nullopt);
    while (!b.list(Side::A).units.empty()) (void)b.remove_unit(Side::A, 0);
    if (!b.has_roster(Side::A)) {
        EXPECT_EQ(b.start_roster(Side::A), std::nullopt);
    }
    const RosterView r = b.roster_view(Side::A);
    EXPECT_FALSE(r.detachments.empty());
    if (!r.detachments.empty()) {
        EXPECT_EQ(b.set_detachment(Side::A, detachment.empty() ? r.detachments.front().name : detachment, true),
                  std::nullopt);
    }
    for (const std::string& name : names) {
        const std::vector<AddUnitView> found = b.add_list(Side::A, AddUnitFilter{name, "", false});
        const auto it = std::find_if(found.begin(), found.end(), [&](const AddUnitView& v) { return v.name == name; });
        EXPECT_NE(it, found.end()) << name;
        if (it != found.end()) {
            EXPECT_EQ(b.add_unit(Side::A, it->unit_file), std::nullopt) << name;
        }
    }
    return b;
}

std::optional<std::size_t> unit_named(const ArmyBuilder& b, const std::string& name);

// The unit of the game named `name` (set up or not yet).
const Unit* game_unit(const GameState& gs, const std::string& name) {
    for (const std::vector<Unit>* units : {&gs.units, &gs.undeployed}) {
        for (const Unit& u : *units) {
            if (u.name == name) return &u;
        }
    }
    return nullptr;
}

// A Gladius Task Force battle of a Librarian (the Warlord) and an Intercessor Squad against side B's stock army, with
// army rules on (the builder's battle).
GameState librarian_battle() {
    ArmyBuilder b = marines("imperium_space_marines", {"Librarian", "Intercessor Squad"}, "Gladius Task Force");
    const std::optional<std::size_t> lib = unit_named(b, "Librarian");
    EXPECT_TRUE(lib.has_value());
    if (lib) {
        EXPECT_EQ(b.set_warlord(Side::A, *lib, "Librarian"), std::nullopt);
    }
    EXPECT_TRUE(b.can_start()) << b.start_problem().value_or("");
    return b.battle_state();
}

std::optional<std::size_t> unit_named(const ArmyBuilder& b, const std::string& name) {
    const auto& units = b.list(Side::A).units;
    for (std::size_t i = 0; i < units.size(); ++i) {
        if (b.unit_label(Side::A, i).rfind(name, 0) == 0) return i;
    }
    return std::nullopt;
}

}  // namespace

// ==== Words for the new cases ====

TEST(D201_Words, EveryChoiceOfEveryShippedRecordIsWordedWithoutRawJson) {
    const GameState gs = every_shipped_record();
    std::size_t choices = 0;
    std::string bad;
    for (std::uint32_t r = 0; r < gs.army_rules->records.size(); ++r) {
        const RuleRecord& record = gs.army_rules->records[r];
        if (!record.json.contains("effects")) continue;
        for (std::uint32_t e = 0; e < record.json.at("effects").size(); ++e) {
            const std::size_t n = choose_options(record, e);
            for (std::uint32_t k = 0; k < n; ++k) {
                ++choices;
                const std::string words = rule_option_words(gs, r, e, k);
                if (words.empty() || raw_part(words)) bad += record_name(gs, r) + " option " + std::to_string(k) + ": " + words + "\n";
                // Core's label (the event log's) never shows raw JSON either (D-201: an unworded block gives the name).
                const std::string label = rule_option_label(gs, r, e, k);
                if (contains(label, "{")) bad += record_name(gs, r) + " label " + std::to_string(k) + ": " + label + "\n";
            }
            if (n >= 2) {  // a set of the first two options (D-199, F5): both, joined
                const std::string set = rule_option_words(gs, r, e, kOptionSet | 3u);
                if (!contains(set, " and ")) bad += record_name(gs, r) + " set: " + set + "\n";
            }
        }
    }
    EXPECT_GT(choices, 60u);
    EXPECT_TRUE(bad.empty()) << bad;
}

TEST(D201_Words, AChoiceOfUpToTwoIsWordedWithBothOptionsChosen) {
    const GameState gs = every_shipped_record();
    const std::uint32_t r = record_at(gs, "imperium_dark_angels/primarch_of_the_first_legion");
    EXPECT_EQ(rule_choice_up_to(gs, r, 0), 2);
    EXPECT_EQ(rule_option_words(gs, r, 0, kOptionSet | 0b101u), "Mist-wreathed Shadow Realms and No Hiding from the Watchers");
    EXPECT_EQ(rule_option_words(gs, r, 0, 1), "Martial Exemplar");
    // A choice without "up_to" is one option.
    EXPECT_EQ(rule_choice_up_to(gs, record_at(gs, "chaos_chaos_space_marines/hardened_killers"), 0), 0);
}

TEST(D201_Words, ANamelessChoiceIsWordedFromItsBlocks) {
    // Hardened Killers' options have no names: the words of each option's blocks, never the record's JSON.
    const GameState gs = every_shipped_record();
    const std::uint32_t r = record_at(gs, "chaos_chaos_space_marines/hardened_killers");
    for (std::uint32_t k = 0; k < 3; ++k) {
        const std::string w = rule_option_words(gs, r, 0, k);
        EXPECT_FALSE(raw_part(w)) << w;
        EXPECT_NE(w, "Option " + std::to_string(k + 1)) << w;
    }
    EXPECT_NE(rule_option_words(gs, r, 0, 0), rule_option_words(gs, r, 0, 2));
}

// ==== Combat Doctrines and psychic levels ====

TEST(D201_Doctrines, AUnitsActiveDoctrineIsShownWithItsLifetimeAndWhatItDoes) {
    GameState gs = librarian_battle();
    ASSERT_TRUE(records_in_play(gs));
    const Unit* squad = game_unit(gs, "Intercessor Squad");
    ASSERT_NE(squad, nullptr);
    const UnitId id = squad->id;
    EXPECT_TRUE(unit_doctrine_lines(gs, *squad).empty());
    const std::vector<std::string> before = army_rule_lines(gs, *squad);
    const std::optional<DoctrineRef> assault = find_doctrine(*gs.army_rules, Side::A, "assault");
    ASSERT_TRUE(assault.has_value());
    ActiveRuleEffect entry;
    entry.record = assault->record;
    entry.effect = assault->effect;
    entry.side = Side::A;
    entry.unit = id;
    entry.until = RuleLifetime::UntilYourNextCommandPhase;
    gs.rule_effects.push_back(entry);
    const Unit& u = *game_unit(gs, "Intercessor Squad");
    const std::vector<std::string> lines = unit_doctrine_lines(gs, u);
    ASSERT_EQ(lines.size(), 1u);
    EXPECT_EQ(lines[0].rfind("Assault Doctrine active until the start of your next Command phase: ", 0), 0u) << lines[0];
    EXPECT_FALSE(raw_part(lines[0])) << lines[0];
    EXPECT_EQ(unit_rule_tags(gs, u), std::vector<std::string>{"Assault Doctrine"});
    // The definition is shown as the doctrine's line, not among the army rules in effect.
    EXPECT_EQ(army_rule_lines(gs, u), before);
    // In addition to any other (CD3).
    gs.rule_effects.back().in_addition = true;
    EXPECT_TRUE(contains(unit_doctrine_lines(gs, *game_unit(gs, "Intercessor Squad"))[0], ", in addition to any other: "));
    // The side's doctrines: what each does, how often selected, and the units it is active for.
    const std::vector<DoctrineView> views = side_doctrine_views(gs, Side::A);
    const auto shown = std::find_if(views.begin(), views.end(), [](const DoctrineView& v) { return v.title == "Assault Doctrine"; });
    ASSERT_NE(shown, views.end());
    EXPECT_EQ(shown->active_for, std::vector<UnitId>{id});
    EXPECT_FALSE(shown->effect.empty());
    EXPECT_FALSE(raw_part(shown->effect)) << shown->effect;
    EXPECT_EQ(doctrine_status_text(*shown), "Not selected yet");
    EXPECT_TRUE(std::any_of(views.begin(), views.end(), [](const DoctrineView& v) { return v.title == "Devastator Doctrine"; }));
    EXPECT_TRUE(std::any_of(views.begin(), views.end(), [](const DoctrineView& v) { return v.title == "Tactical Doctrine"; }));
    EXPECT_TRUE(side_doctrine_views(gs, Side::B).empty());
    DoctrineView once{"Tactical Doctrine", "", 1, false, {}};
    EXPECT_EQ(doctrine_status_text(once), "Selected once this battle; can't be selected again");
    once.selectable = true;
    once.selections = 2;
    EXPECT_EQ(doctrine_status_text(once), "Selected 2 times this battle; can be selected again");
}

// D-190 part 26: a doctrine selected (D-180) or one option of a choice chosen (D-164) is spent alone, so the datasheet
// doesn't show the whole rule as used; the rule's own use still is.
TEST(D190_UsedRules, ADoctrineSelectedOrAnOptionChosenIsNotTheWholeRuleUsed) {
    GameState gs = librarian_battle();
    const std::optional<DoctrineRef> assault = find_doctrine(*gs.army_rules, Side::A, "assault");
    ASSERT_TRUE(assault.has_value());
    const auto used = [&gs] { return used_rules(gs, *game_unit(gs, "Intercessor Squad")); };
    gs.rule_uses.push_back(RuleUse{assault->record, assault->effect, Side::A, std::nullopt, RuleLimit::OncePerBattle});
    EXPECT_TRUE(used().empty());
    const std::vector<RecordEffect>& effects = gs.army_rules->records[assault->record].effects;
    const auto own = std::find_if(effects.begin(), effects.end(), [](const RecordEffect& e) { return e.doctrine.empty(); });
    ASSERT_NE(own, effects.end());
    RuleUse use{assault->record, static_cast<std::uint32_t>(own - effects.begin()), Side::A, std::nullopt, RuleLimit::OncePerBattle};
    use.option = 1;
    gs.rule_uses.push_back(use);
    EXPECT_TRUE(used().empty());
    use.option.reset();
    gs.rule_uses.push_back(use);
    EXPECT_EQ(used().size(), 1u);
}

TEST(D201_Doctrines, NothingWithArmyRulesOff) {
    const GameState gs = load_v1_scenario();
    EXPECT_TRUE(unit_rule_state_lines(gs, gs.units.front()).empty());
    EXPECT_TRUE(unit_rule_tags(gs, gs.units.front()).empty());
    EXPECT_TRUE(side_doctrine_views(gs, Side::A).empty());
}

TEST(D201_Psychic, ALibrariansLevelItsLevelsUsedAndItsPsychicAbilities) {
    const GameState gs = librarian_battle();
    const Unit* found = game_unit(gs, "Librarian");
    ASSERT_NE(found, nullptr);
    Unit librarian = *found;
    const std::vector<std::string> lines = unit_psychic_lines(gs, librarian);
    ASSERT_GE(lines.size(), 2u);
    EXPECT_EQ(lines[0], "Psyker level 1: 0 of 1 psychic levels used this battle round");
    EXPECT_EQ(lines[1].rfind("Psychic abilities: ", 0), 0u);
    EXPECT_TRUE(contains(lines[1], "Veil of Time (level 1)")) << lines[1];
    EXPECT_FALSE(contains(lines[1], "[")) << lines[1];
    EXPECT_EQ(unit_rule_tags(gs, librarian), std::vector<std::string>{"psyker 0/1"});
    librarian.psychic_levels = 1;
    EXPECT_EQ(unit_psychic_lines(gs, librarian)[0], "Psyker level 1: 1 of 1 psychic levels used this battle round");
    // 19.04: once the models its abilities come from are gone (the Librarian of an attached unit destroyed), the
    // unit no longer lists them.
    Unit gone = *found;
    for (Model& m : gone.models) m.id = ModelId{m.id.v + 1000};
    for (const std::string& line : unit_psychic_lines(gs, gone)) EXPECT_FALSE(contains(line, "Veil of Time")) << line;
    // An Intercessor Squad is no psyker.
    const Unit* squad = game_unit(gs, "Intercessor Squad");
    ASSERT_NE(squad, nullptr);
    EXPECT_TRUE(unit_psychic_lines(gs, *squad).empty());
}

// ==== The builder ====

TEST(D201_Builder, AnEnhancementsPairingIsOfferedByTheAttachedToControl) {
    // D-139 section 5: Wolf-Touched (Saga of the Beastslayer) lets an Iron Priest lead Wulfen, which its datasheet
    // doesn't list; the "Attached to" control reads the roster's bodyguards as army_problems does (D-189 section 3).
    ArmyBuilder b = marines("imperium_space_wolves", {"Iron Priest", "Wulfen"}, "Saga of the Beastslayer");
    const std::optional<std::size_t> priest = unit_named(b, "Iron Priest");
    const std::optional<std::size_t> wulfen = unit_named(b, "Wulfen");
    ASSERT_TRUE(priest && wulfen);
    const auto offered = [&](std::vector<AttachOptionView> options) {
        const auto it = std::find_if(options.begin(), options.end(), [&](const AttachOptionView& o) { return o.bodyguard == wulfen; });
        return it != options.end() && !it->refusal;
    };
    EXPECT_FALSE(offered(b.attach_options(Side::A, *priest)));
    EXPECT_TRUE(b.set_attachment(Side::A, *priest, *wulfen).has_value());
    ASSERT_EQ(b.set_enhancement(Side::A, *priest, ArmyEnhancement{"Wolf-Touched", "Saga of the Beastslayer", std::nullopt}),
              std::nullopt);
    EXPECT_TRUE(offered(b.attach_options(Side::A, *priest)));
    EXPECT_EQ(b.set_attachment(Side::A, *priest, *wulfen), std::nullopt);
}

TEST(D201_Builder, AnAlliedUnitsPriceIsWordedWithItsOwnArmysPrice) {
    ArmyBuilder b = marines("imperium_space_marines", {"Eversor Assassin"});
    const std::optional<std::size_t> eversor = unit_named(b, "Eversor Assassin");
    ASSERT_TRUE(eversor.has_value());
    EXPECT_EQ(b.points_note(Side::A, *eversor), "costs 110 pts as an ally (100 in an Agents of the Imperium army)");
    const std::vector<AddUnitView> rows = b.add_list(Side::A, AddUnitFilter{"Eversor", "", false});
    const auto row = std::find_if(rows.begin(), rows.end(), [](const AddUnitView& v) { return v.name == "Eversor Assassin"; });
    ASSERT_NE(row, rows.end());
    EXPECT_EQ(row->points_note, "costs 110 pts as an ally (100 in an Agents of the Imperium army)");
    // A unit at its own catalogue's price says nothing.
    const std::vector<AddUnitView> own = b.add_list(Side::A, AddUnitFilter{"Intercessor Squad", "", false});
    ASSERT_FALSE(own.empty());
    EXPECT_TRUE(own.front().points_note.empty());
}

TEST(D201_Builder, ASplitSaysHowItDividesTheUnit) {
    ArmyBuilder b = marines("imperium_space_wolves", {"Grey Hunters"});
    const std::optional<std::size_t> hunters = unit_named(b, "Grey Hunters");
    ASSERT_TRUE(hunters.has_value());
    const std::optional<SelectionOptionView> o = b.split_option(Side::A, *hunters);
    ASSERT_TRUE(o.has_value());
    EXPECT_EQ(o->rule, "Old Greymanes");
    EXPECT_EQ(o->how, "as equal a number of models as possible in each");
}

TEST(D201_Builder, TheCoverageLineSaysWhenArmyRulesAreOff) {
    ArmyBuilder b = marines("imperium_space_marines", {"Intercessor Squad"});
    EXPECT_FALSE(b.coverage(Side::A).army_rules_off);
    b.set_army_rules(false);
    const CoverageView c = b.coverage(Side::A);
    EXPECT_TRUE(c.army_rules_off);
    EXPECT_EQ(c.line.rfind("Army rules are off: only the core rules", 0), 0u) << c.line;
}

// ==== M183's check: the claims ====

TEST(D201_Claims, KeywordHelpSaysWhatTheEngineReads) {
    // Terrain is in the game since M88: INFANTRY, BEASTS and SWARM take cover and hide (13.08, 13.09).
    for (const char* k : {"Infantry", "Beasts", "Swarm", "Mobile"}) {
        const HelpEntry h = keyword_help(k);
        EXPECT_TRUE(h.in_this_game) << k;
        EXPECT_TRUE(contains(h.summary, "13.06")) << k;
        EXPECT_FALSE(contains(h.summary, "no terrain")) << k;
    }
    EXPECT_EQ(keyword_help("Titanic").rule, "15.08");
    EXPECT_TRUE(keyword_help("Titanic").in_this_game);
    EXPECT_EQ(keyword_help("Towering").rule, "22.05");
    EXPECT_EQ(keyword_help("Walker").rule, "15.11");
    EXPECT_EQ(keyword_help("Battleline").rule, "25.03");
    EXPECT_TRUE(contains(keyword_help("Epic Hero").summary, "enhancement"));
    // A faction keyword decides the army (25.01) and the army rules (22.02).
    const HelpEntry f = keyword_help("Adeptus Astartes", true);
    EXPECT_TRUE(f.in_this_game);
    EXPECT_FALSE(contains(f.summary, "Nothing in this game"));
    // Any other keyword: the core rules don't read it.
    const HelpEntry other = keyword_help("Grenadier");
    EXPECT_FALSE(other.in_this_game);
    EXPECT_FALSE(contains(other.summary, "Nothing in this game"));
    // AIRCRAFT: Plunging Fire is in the game (22.05) and has no effect on them (23.03).
    EXPECT_FALSE(contains(keyword_help("Aircraft").summary, "aren't modelled"));
}

TEST(D201_Claims, TheCoreStratagemsCardsAreEleventhEditionsWhenAndTarget) {
    const StratagemCard fo = core_stratagem_card(Stratagem::FireOverwatch).value();
    EXPECT_EQ(fo.when, "The end of your opponent's Movement phase");
    EXPECT_TRUE(contains(fo.target, "not TITANIC"));
    EXPECT_TRUE(contains(fo.effect, "24\""));
    const StratagemCard hi = core_stratagem_card(Stratagem::HeroicIntervention).value();
    EXPECT_TRUE(contains(hi.target, "within 12\""));
    EXPECT_TRUE(contains(hi.target, "CHARACTER or WALKER"));
    EXPECT_TRUE(contains(core_stratagem_card(Stratagem::Explosives)->target, "EXPLOSIVES or GRENADES"));
    EXPECT_TRUE(contains(core_stratagem_card(Stratagem::RapidIngress)->target, "not AIRCRAFT"));
    EXPECT_TRUE(contains(core_stratagem_card(Stratagem::CrushingImpact)->when, "MONSTER or VEHICLE"));
    const GameState gs = load_v1_scenario();
    EXPECT_TRUE(contains(explosives_tooltip(gs, gs.units.front().id), "within 8\""));
}

TEST(D201_Claims, ThePregameNoticeWithArmyRulesOffKeepsTheCoreAbilitiesAndStratagems) {
    const GameState gs = load_v1_scenario();
    const PregameNotice n = pregame_notice(gs);
    EXPECT_FALSE(n.army_rules);
    EXPECT_TRUE(contains(n.summary, "core abilities"));
    EXPECT_TRUE(contains(n.summary, "core stratagems"));
}

TEST(D201_Claims, TheDeploymentOrderNamesTheDefenderInAMissionPackGame) {
    EXPECT_TRUE(contains(deployment_order_text(load_v1_scenario()), "the side taking the second turn first"));
    GameState pack = load_v1_scenario();
    if (!pack.mission) pack.mission.emplace();
    pack.mission->pack.emplace();
    EXPECT_TRUE(contains(deployment_order_text(pack), "the Defender first"));
    EXPECT_TRUE(contains(deployment_order_text(pack), "TITANIC"));
}
