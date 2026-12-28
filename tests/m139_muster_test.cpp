// M139 (D-141): app 25 Muster Armies as validation. A format-2 army list records its roster (25.01): the army faction
// (25.02), the battle size (25.03), detachments, the Warlord and enhancements (25.04) and the force disposition (the
// Tournament Companion's step 1). army_problems checks it against the faction's catalogue (M138), each problem rule-cited;
// the Warlord and the enhancements reach the game as the WARLORD keyword and the enhancement on the model. Format-1 lists
// keep D-079's checks.

#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <memory>
#include <regex>
#include <set>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/attachment.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/faction_index.hpp"
#include "core/data/load_error.hpp"
#include "core/data/muster.hpp"
#include "core/data/random_roster.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/model/keywords.hpp"
#include "core/serialization/json.hpp"
#include "support/army_fixtures.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::army_resolver;
using wh40k::test::csm;
using wh40k::test::factions;
using wh40k::test::format_one;
using wh40k::test::group;
using wh40k::test::repo_root;
using wh40k::test::tyranids;
using Json = nlohmann::json;

namespace {

std::string text_of(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}

ArmyList stock(const Faction& f, BattleSize size = BattleSize::Incursion) {
    return load_army(repo_root() / (size == BattleSize::StrikeForce ? f.strike_force_army : f.default_army));
}

ArmyList parse(const std::string& text) { return Json::parse(text).get<ArmyList>(); }

// The problems whose reason contains `part` (for the unit `unit`, or the army's when nullopt is asked for by `any_unit`).
std::vector<ArmyProblem> with(const std::vector<ArmyProblem>& problems, const std::string& part) {
    std::vector<ArmyProblem> out;
    for (const ArmyProblem& p : problems) {
        if (p.reason.find(part) != std::string::npos) out.push_back(p);
    }
    return out;
}

bool has_sheet_keyword(const Datasheet& ds, const std::string& keyword) {
    const auto match = [&](const std::string& k) {
        return k.size() == keyword.size() && std::equal(k.begin(), k.end(), keyword.begin(), [](char x, char y) {
                   return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
               });
    };
    return std::any_of(ds.keywords.begin(), ds.keywords.end(), match) ||
           std::any_of(ds.faction_keywords.begin(), ds.faction_keywords.end(), match);
}

// The builder's form (D-079): "NN.NN: ", "NN.NN (D-NNN): " or "D-NNN: ".
bool is_rule_cited(const std::string& reason) {
    static const std::regex kCited(R"(^(\d\d\.\d\d( \(D-\d{3}\))?|D-\d{3}): .+)");
    return std::regex_match(reason, kCited);
}

std::string all(const std::vector<ArmyProblem>& problems) {
    std::string out;
    for (const ArmyProblem& p : problems) {
        out += (p.unit ? "[" + std::to_string(*p.unit) + "] " : std::string("[army] ")) + p.reason + "\n";
    }
    return out;
}

std::vector<ArmyProblem> problems(const ArmyList& list, const Faction& f) {
    std::vector<ArmyProblem> out = army_problems(list, f, army_resolver());
    for (const ArmyProblem& p : out) EXPECT_TRUE(is_rule_cited(p.reason)) << p.reason;
    return out;
}

ArmyUnit new_unit(const std::string& file) {
    const std::optional<ArmyUnit> u = default_unit(army_resolver()(file), file);
    if (!u) throw std::logic_error("no default unit for " + file);
    return *u;
}

// A faction of another catalogue (the custom battles' list has two: D-079), for the restrictions only it has.
Faction faction_of_catalogue(const std::string& id, const std::string& keyword, const std::string& file) {
    Faction f;
    f.id = id;
    f.name = id;
    f.faction_keyword = keyword;
    f.unit_files = {"unused"};
    f.default_army = "unused";
    f.catalogue = file;
    f.loaded.data = std::make_shared<const Catalogue>(load_catalogue(repo_root(), file));
    return f;
}

const Faction& emperors_children() {
    static const Faction f =
        faction_of_catalogue("emperors_children", "Emperor's Children", "data/catalogues/chaos_emperors_children.json");
    return f;
}

const Faction& world_eaters() {
    static const Faction f = faction_of_catalogue("world_eaters", "World Eaters", "data/catalogues/chaos_world_eaters.json");
    return f;
}

constexpr const char* kChaosLord = "data/units/chaos_chaos_space_marines/chaos_lord.json";
constexpr const char* kSorcerer = "data/units/chaos_chaos_space_marines/sorcerer.json";
constexpr const char* kWarpsmith = "data/units/chaos_chaos_space_marines/warpsmith.json";
constexpr const char* kAbaddon = "data/units/chaos_chaos_space_marines/abaddon_the_despoiler.json";
constexpr const char* kDarkApostle = "data/units/chaos_chaos_space_marines/dark_apostle.json";
constexpr const char* kLegionaries = "data/units/chaos_chaos_space_marines/legionaries.json";
constexpr const char* kHavocs = "data/units/chaos_chaos_space_marines/havocs.json";
constexpr const char* kBloodmaster = "data/units/chaos_chaos_daemons_library/bloodmaster.json";
constexpr const char* kBloodthirster = "data/units/chaos_chaos_daemons_library/bloodthirster.json";
constexpr const char* kLordExultant = "data/units/chaos_emperors_children/lord_exultant.json";
constexpr const char* kFlawlessBlades = "data/units/chaos_emperors_children/flawless_blades.json";

// A small legal Emperor's Children roster: a Lord Exultant (the Warlord) and Flawless Blades.
ArmyList ec_roster(std::vector<std::string> detachments = {"Court of the Phoenician"}) {
    ArmyList l{"EC", "emperors_children", {}, BattleSize::Incursion, std::nullopt};
    l.units.push_back(new_unit(kLordExultant));
    l.units.push_back(new_unit(kFlawlessBlades));
    l.roster = ArmyRoster{"Emperor's Children", std::move(detachments), std::nullopt, ArmyWarlord{0, "Lord Exultant"}};
    return l;
}

}  // namespace

// ==== 25.01 Start Your Army Roster ====

TEST(R25_01_ArmyRoster, TheStockListsAreFormatTwoAndReadAndWriteByteForByte) {
    for (const Faction* f : {&csm(), &tyranids()}) {
        for (const std::string& file : {f->default_army, f->strike_force_army, f->starting_army}) {
            const ArmyList l = load_army(repo_root() / file);
            ASSERT_TRUE(l.roster.has_value()) << file;
            EXPECT_EQ(army_file_text(l), text_of(repo_root() / file)) << file;
            EXPECT_EQ(Json(l).get<ArmyList>(), l) << file;
            EXPECT_EQ(Json::parse(army_file_text(l)).at("format"), 2);
        }
    }
}

TEST(R25_01_ArmyRoster, AFormatTwoRosterRoundTripsEveryField) {
    ArmyList l = stock(csm());
    l.roster->disposition.reset();
    l.roster->army_faction.clear();
    l.units[1].enhancement = ArmyEnhancement{"Eye of Abaddon", std::string("Veterans of the Long War"), "Chaos Lord"};
    l.units[0].enhancement = ArmyEnhancement{"Some Upgrade", std::nullopt, std::nullopt};
    const std::string text = army_file_text(l);
    EXPECT_EQ(parse(text), l);
    EXPECT_EQ(Json(l).get<ArmyList>(), l);
    const Json j = Json::parse(text);
    EXPECT_FALSE(j.contains("army_faction"));  // written only when set
    EXPECT_FALSE(j.contains("disposition"));
    EXPECT_FALSE(j.at("units").at(2).contains("enhancement"));
    EXPECT_FALSE(j.at("units").at(0).at("enhancement").contains("model"));
    EXPECT_EQ(j.at("units").at(1).at("enhancement").at("detachment"), "Veterans of the Long War");
}

TEST(R25_01_ArmyRoster, AFormatOneListReadsAndWritesAsBefore) {
    for (const char* file : {"tests/data/armies/m73_chaos_space_marines.json", "tests/data/armies/m73_tyranids.json"}) {
        const ArmyList l = load_army(repo_root() / file);
        EXPECT_FALSE(l.roster.has_value()) << file;
        EXPECT_EQ(army_file_text(l), text_of(repo_root() / file)) << file;
        EXPECT_FALSE(Json(l).contains("detachments"));
        EXPECT_EQ(Json(l).at("format"), 1);
    }
}

TEST(R25_01_ArmyRoster, ARosterFieldInAFormatOneListIsRefused) {
    Json j = Json::parse(army_file_text(load_army(repo_root() / "tests/data/armies/m73_tyranids.json")));
    for (const char* key : {"army_faction", "detachments", "disposition", "warlord"}) {
        Json k = j;
        k[key] = key == std::string("detachments") ? Json::array() : Json("x");
        try {
            (void)k.get<ArmyList>();
            ADD_FAILURE() << key;
        } catch (const DataError& e) {
            EXPECT_NE(std::string(e.what()).find("format-2 field"), std::string::npos) << e.what();
        }
    }
    Json e = j;
    e["units"][0]["enhancement"] = Json{{"name", "Adaptive Biology"}, {"model", "Termagants"}};
    EXPECT_THROW((void)e.get<ArmyList>(), DataError);
}

TEST(R25_01_ArmyRoster, AFormatTwoFieldTheEngineDoesntReadIsRefused) {
    const Json good = Json::parse(text_of(repo_root() / csm().default_army));
    ASSERT_NO_THROW((void)good.get<ArmyList>());
    const auto refused = [&](const std::function<void(Json&)>& change, const std::string& why) {
        Json j = good;
        change(j);
        try {
            (void)j.get<ArmyList>();
            ADD_FAILURE() << why;
        } catch (const DataError& e) {
            EXPECT_NE(std::string(e.what()).find(why), std::string::npos) << e.what();
        }
    };
    refused([](Json& j) { j["allies"] = Json::array(); }, "has no field 'allies'");
    refused([](Json& j) { j["units"][0]["points"] = 5; }, "unit has no field 'points'");
    refused([](Json& j) { j.erase("detachments"); }, "records its 'detachments'");
    refused([](Json& j) { j["detachments"] = Json::array({1}); }, "named by a string");
    refused([](Json& j) { j["disposition"] = "hold_and_take"; }, "must be a force disposition");
    refused([](Json& j) { j["army_faction"] = 3; }, "must be a faction keyword");
    refused([](Json& j) { j["warlord"] = Json{{"unit", -1}, {"model", "Chaos Lord"}}; }, "'warlord' must be");
    refused([](Json& j) { j["warlord"] = Json{{"unit", 1}}; }, "'warlord' must be");
    refused([](Json& j) { j["units"][1]["enhancement"] = Json{{"model", "Chaos Lord"}}; }, "needs a 'name'");
    refused([](Json& j) { j["units"][1]["enhancement"] = Json{{"name", "X"}, {"points", 5}}; }, "no field 'points'");
    refused([](Json& j) { j["units"][1]["enhancement"] = "X"; }, "must be an object");
    refused([](Json& j) { j["format"] = 3; }, "unsupported army list format");
}

TEST(R25_01_ArmyRoster, TheRosterRecordsItsArmyFactionDetachmentsAndWarlord) {
    ArmyList l = stock(csm());
    ASSERT_TRUE(problems(l, csm()).empty()) << all(problems(l, csm()));
    l.roster = ArmyRoster{};
    const std::vector<ArmyProblem> p = problems(l, csm());
    EXPECT_EQ(with(p, "25.02: the roster notes no army faction").size(), 1u) << all(p);
    EXPECT_NE(all(p).find("Heretic Astartes"), std::string::npos);  // the choices are named
    EXPECT_EQ(with(p, "25.04: the army has no detachment: choose at least one").size(), 1u) << all(p);
    EXPECT_EQ(with(p, "25.04: the roster names no Warlord").size(), 1u) << all(p);
    for (const ArmyProblem& q : p) EXPECT_TRUE(is_rule_cited(q.reason)) << q.reason;
}

TEST(R25_01_ArmyRoster, TheWarlordAndEnhancementRecordsNameTheRostersUnitsAndModels) {
    ArmyList l = stock(csm());
    l.roster->warlord = ArmyWarlord{9, "Chaos Lord"};
    EXPECT_EQ(with(problems(l, csm()), "25.01: the Warlord's unit (9) is not a unit of the roster").size(), 1u);
    l.roster->warlord = ArmyWarlord{1, "Dark Apostle"};
    const auto p = with(problems(l, csm()), "25.01: the Warlord's model 'Dark Apostle' is not a model of this unit");
    ASSERT_EQ(p.size(), 1u);
    EXPECT_EQ(p.front().unit, 1u);
    l.roster->warlord = ArmyWarlord{1, "Chaos Lord"};
    l.units[1].enhancement = ArmyEnhancement{"Eye of Abaddon", std::nullopt, "Sorcerer"};
    EXPECT_EQ(with(problems(l, csm()), "25.01: Eye of Abaddon's model 'Sorcerer' is not a model of this unit").size(), 1u);
}

// ==== 25.02 Select Army Faction ====

TEST(R25_02_ArmyFaction, TheStockRostersNoteTheirCataloguesArmyFaction) {
    for (const Faction* f : {&csm(), &tyranids()}) {
        ASSERT_NE(f->loaded.data, nullptr) << f->id;
        for (const BattleSize size : {BattleSize::Incursion, BattleSize::StrikeForce}) {
            const ArmyList l = stock(*f, size);
            const std::vector<std::string>& choices = army_faction_keywords(*f->loaded.data);
            EXPECT_NE(std::find(choices.begin(), choices.end(), l.roster->army_faction), choices.end());
            EXPECT_EQ(l.roster->army_faction, f->faction_keyword);
            EXPECT_TRUE(problems(l, *f).empty()) << f->id << "\n" << all(problems(l, *f));
        }
    }
}

TEST(R25_02_ArmyFaction, AnArmyFactionTheCatalogueDoesntGiveIsRefused) {
    ArmyList l = stock(csm());
    l.roster->army_faction = "Adeptus Astartes";
    const auto p = with(problems(l, csm()), "25.02 (D-140): 'Adeptus Astartes' is not an army faction of");
    ASSERT_EQ(p.size(), 1u);
    EXPECT_FALSE(p.front().unit.has_value());
    l.roster->army_faction = "heretic astartes";  // 02.05: keywords are case-insensitive
    EXPECT_TRUE(with(problems(l, csm()), "25.02").empty());
}

TEST(R25_02_ArmyFaction, AFactionWithoutACatalogueCantCheckARoster) {
    Faction f = csm();
    f.catalogue.clear();
    f.loaded = {};
    const auto p = problems(stock(csm()), f);
    ASSERT_EQ(p.size(), 1u);
    EXPECT_NE(p.front().reason.find("names no catalogue"), std::string::npos);
    EXPECT_FALSE(Json(f).contains("catalogue"));
    EXPECT_EQ(Json(csm()).at("catalogue"), "data/catalogues/chaos_chaos_space_marines.json");
}

// ==== 25.03 Select Battle Size ====

TEST(R25_03_SelectBattleSize, DetachmentPointsAndTheEnhancementLimitPerBattleSize) {
    EXPECT_EQ(battle_size_dp(BattleSize::Incursion), 2);
    EXPECT_EQ(battle_size_dp(BattleSize::StrikeForce), 3);
    EXPECT_EQ(battle_size_enhancement_limit(BattleSize::Incursion), 2);
    EXPECT_EQ(battle_size_enhancement_limit(BattleSize::StrikeForce), 4);
}

TEST(R25_03_SelectBattleSize, TheDetachmentsCombinedDPWithinTheBattleSize) {
    ArmyList l = stock(csm());  // Veterans of the Long War, 2 DP
    l.roster->detachments.push_back("Cabal of Chaos");  // 1 DP more: 3 at Incursion
    const auto p = with(problems(l, csm()), "25.03: the detachments cost 3 DP, more than the Incursion battle's 2");
    ASSERT_EQ(p.size(), 1u) << all(problems(l, csm()));
    l.battle_size = BattleSize::StrikeForce;
    EXPECT_TRUE(with(problems(l, csm()), "DP").empty()) << all(problems(l, csm()));
    l.roster->detachments.push_back("Devotees of Destruction");  // 4 at Strike Force
    EXPECT_EQ(with(problems(l, csm()), "the detachments cost 4 DP, more than the Strike Force battle's 3").size(), 1u);
}

TEST(R25_03_SelectBattleSize, UnitLimitsComputedFromTheKeywords) {
    const DatasheetResolver& r = army_resolver();
    const auto limits = [&](const std::string& file) {
        const Datasheet ds = r(file);
        return std::pair{roster_unit_limit(ds, BattleSize::Incursion), roster_unit_limit(ds, BattleSize::StrikeForce)};
    };
    EXPECT_EQ(limits(kHavocs), (std::pair{2, 3}));
    EXPECT_EQ(limits(kChaosLord), (std::pair{2, 3}));
    EXPECT_EQ(limits(kLegionaries), (std::pair{4, 6}));                                     // BATTLELINE: double
    EXPECT_EQ(limits("data/units/chaos_chaos_space_marines/chaos_rhino.json"), (std::pair{4, 6}));  // DEDICATED TRANSPORT
    EXPECT_EQ(limits(kAbaddon), (std::pair{1, 1}));                                         // EPIC HERO: 1
    EXPECT_EQ(limits("data/units/tyranids/termagants.json"), (std::pair{4, 6}));
    // D-141 (own decision): BSData's lower force limit is the datasheet's own restriction (25.04).
    EXPECT_EQ(limits("data/units/genestealer_cults/patriarch.json"), (std::pair{1, 1}));
}

TEST(R25_03_SelectBattleSize, BSDatasForceLimitsCrossCheckTheComputedOnes) {
    // D-141 (own decision): BSData's force limits (trusted by format-1 lists, D-118) cross-check the limits computed from
    // 25.03's table and the keywords. Where they differ BSData's is lower, the datasheet's own restriction (25.04), and
    // roster_unit_limit keeps it: three datasheets at the pin.
    std::set<std::string> lower;
    std::set<std::string> higher;
    for (const auto& e : std::filesystem::recursive_directory_iterator(repo_root() / "data/units")) {
        if (!e.is_regular_file() || e.path().extension() != ".json") continue;
        Datasheet ds;
        try {
            ds = army_resolver()(std::filesystem::relative(e.path(), repo_root()).generic_string());
        } catch (const DataError&) {
            continue;  // not loadable (the coverage report lists it)
        }
        if (!ds.list_building) continue;
        for (const BattleSize size : {BattleSize::Incursion, BattleSize::StrikeForce}) {
            const int bsdata = size == BattleSize::StrikeForce ? ds.list_building->max_copies_default
                                                               : ds.list_building->max_copies_incursion;
            int computed = size == BattleSize::StrikeForce ? 3 : 2;
            if (has_sheet_keyword(ds, "Battleline") || has_sheet_keyword(ds, "Dedicated Transport")) computed *= 2;
            if (has_sheet_keyword(ds, "Epic Hero")) computed = 1;
            if (bsdata == 0 || bsdata == computed) {
                EXPECT_EQ(roster_unit_limit(ds, size), computed) << e.path();
                continue;
            }
            if (bsdata > computed) {
                // M166 (D-172 section 5): BSData's limit without its Incursion modifier (Mucolid Spores' 3, read since
                // M166 gave it list building): 25.03's table holds, the stricter.
                EXPECT_EQ(roster_unit_limit(ds, size), computed) << e.path();
                higher.insert(ds.name);
                continue;
            }
            EXPECT_EQ(roster_unit_limit(ds, size), bsdata) << e.path();
            lower.insert(ds.name);
        }
    }
    // M181c (D-200): the Harlequins' Death Jester and Troupe Master (one each, their own restriction) and, without an
    // Incursion modifier, the Armigers' and the Purgation Squad's 3 (25.03's 2 holds) read since M181c gave them list
    // building. M181d (D-203): the Emperor's Champion (one, its own restriction) and the Victrix Honour Guard (one
    // copy: its Chapter Champion and Chapter Ancient are one each in the army) read since M181d gave them list building.
    // M201 (D-231): the Purifier Squad's 3 without an Incursion modifier (25.03's 2 holds), read since M201's sixth pass
    // gave it list building.
    EXPECT_EQ(lower, (std::set<std::string>{"Chaplain Grimaldus", "Death Jester", "Emperor's Champion", "Patriarch",
                                            "Shadowseer", "Troupe Master", "Victrix Honour Guard"}));
    EXPECT_EQ(higher, (std::set<std::string>{"Armiger Helverin", "Armiger Moirax", "Armiger Warglaive", "Mucolid Spores",
                                             "Purgation Squad", "Purifier Squad"}));
}

TEST(R25_03_SelectBattleSize, TooManyUnitsWithTheSameDatasheetName) {
    ArmyList l = stock(csm());
    l.units.push_back(new_unit(kHavocs));
    l.units.push_back(new_unit(kHavocs));
    const auto p = with(problems(l, csm()), "25.03: at Incursion an army may include at most 2 'Havocs' units (this is the third)");
    ASSERT_EQ(p.size(), 1u) << all(problems(l, csm()));
    EXPECT_EQ(p.front().unit, l.units.size() - 1);
}

// 25.03 "the number of units with the same datasheet name": Black Templars offers its own Gladiator Lancer and the Space
// Marines one, two files of one name, which share one unit limit.
constexpr const char* kOwnLancer = "data/units/imperium_black_templars/gladiator_lancer.json";
constexpr const char* kMarinesLancer = "data/units/imperium_space_marines/gladiator_lancer.json";

const Faction& black_templars() {
    static const Faction f = [] {
        const auto root = repo_root();
        const std::vector<FactionIndexEntry> index = faction_index(root, load_factions(root));
        const FactionIndexEntry* e = find_index_entry(index, "imperium_black_templars");
        if (e == nullptr) throw std::logic_error("no Black Templars faction");
        return catalogue_faction(root, *e);
    }();
    return f;
}

int count_named(const ArmyList& l, const std::string& name) {
    return static_cast<int>(std::count_if(l.units.begin(), l.units.end(),
                                          [&](const ArmyUnit& u) { return army_resolver()(u.unit_file).name == name; }));
}

TEST(R25_03_SelectBattleSize, DatasheetsOfOneNameShareTheUnitLimit) {
    ASSERT_EQ(army_resolver()(kOwnLancer).name, "Gladiator Lancer");
    ASSERT_EQ(army_resolver()(kMarinesLancer).name, "Gladiator Lancer");
    // A legal Strike Force roster without a Gladiator Lancer (the first seed that draws none).
    ArmyList l;
    for (std::uint64_t seed = 1;; ++seed) {
        ASSERT_LE(seed, 20u) << "no seed draws a roster without a Gladiator Lancer";
        l = random_roster_army(black_templars(), army_resolver(), seed, BattleSize::StrikeForce);
        if (count_named(l, "Gladiator Lancer") == 0) break;
    }
    const std::string limit = "'Gladiator Lancer' units";
    // Three in all (two of one file, one of the other): within the limit of 3.
    l.units.push_back(new_unit(kOwnLancer));
    l.units.push_back(new_unit(kOwnLancer));
    l.units.push_back(new_unit(kMarinesLancer));
    EXPECT_TRUE(with(problems(l, black_templars()), limit).empty()) << all(problems(l, black_templars()));
    // A fourth, though only the second of its file, is one too many.
    l.units.push_back(new_unit(kMarinesLancer));
    const auto p = with(problems(l, black_templars()),
                        "25.03: at Strike Force an army may include at most 3 'Gladiator Lancer' units (this is the fourth)");
    ASSERT_EQ(p.size(), 1u) << all(problems(l, black_templars()));
    EXPECT_EQ(p.front().unit, l.units.size() - 1);
}

TEST(R25_03_SelectBattleSize, ThePointsIncludeTheEnhancements) {
    ArmyList l = stock(csm());
    const int before = army_points(l, csm(), army_resolver());
    EXPECT_EQ(before, army_points(l, army_resolver()));
    l.units[1].enhancement = ArmyEnhancement{"Eager for Vengeance", std::nullopt, "Chaos Lord"};
    EXPECT_EQ(enhancement_points(l, 1, csm()), 20);
    EXPECT_EQ(enhancement_points(l, 0, csm()), 0);
    EXPECT_EQ(army_points(l, csm(), army_resolver()), before + 20);
    EXPECT_EQ(army_points(l, army_resolver()), before);
    const int limit = before + 19;
    const auto p = with(army_problems(l, csm(), army_resolver(), limit),
                        "25.03: the army costs " + std::to_string(before + 20) + " points (enhancements included)");
    EXPECT_EQ(p.size(), 1u) << all(army_problems(l, csm(), army_resolver(), limit));
    EXPECT_TRUE(with(army_problems(l, csm(), army_resolver(), before + 20), "points (enhancements").empty());
}

TEST(R25_03_SelectBattleSize, TheEnhancementLimit) {
    ArmyList l = stock(csm(), BattleSize::StrikeForce);  // Veterans of the Long War and Cabal of Chaos; two Chaos Lords
    l.units[1].enhancement = ArmyEnhancement{"Eye of Abaddon", std::nullopt, "Chaos Lord"};
    l.units[5].enhancement = ArmyEnhancement{"Mark of Legend", std::nullopt, "Chaos Lord"};
    l.units.push_back(new_unit(kSorcerer));
    l.units.back().enhancement = ArmyEnhancement{"Eager for Vengeance", std::nullopt, "Sorcerer"};
    l.units.push_back(new_unit(kWarpsmith));
    l.units.back().enhancement = ArmyEnhancement{"Touched by the Warp", std::nullopt, "Warpsmith"};
    // Four at Strike Force: the limit (the points aside).
    EXPECT_TRUE(with(army_problems(l, csm(), army_resolver(), 5000), "25.03: the army includes").empty())
        << all(army_problems(l, csm(), army_resolver(), 5000));
    l.battle_size = BattleSize::Incursion;
    l.roster->detachments = {"Veterans of the Long War"};
    l.units.back().enhancement.reset();  // Touched by the Warp is Cabal of Chaos's
    const auto p = with(army_problems(l, csm(), army_resolver(), 5000),
                        "25.03: the army includes 3 enhancements, more than the Incursion limit of 2");
    EXPECT_EQ(p.size(), 1u) << all(army_problems(l, csm(), army_resolver(), 5000));
}

// ==== 25.04 Fill Your Army Roster: detachments ====

TEST(R25_04_Detachments, OnlyTheArmyFactionsOwnEachOnce) {
    ArmyList l = stock(csm());
    l.roster->detachments = {"Invasion Fleet"};  // a Tyranid detachment
    EXPECT_EQ(with(problems(l, csm()), "25.04: 'Invasion Fleet' is not a detachment available to the army faction").size(),
              1u);
    l.roster->detachments = {"Cabal of Chaos", "Cabal of Chaos"};
    EXPECT_EQ(with(problems(l, csm()), "25.04: the Cabal of Chaos detachment is selected more than once").size(), 1u);
    EXPECT_TRUE(with(problems(l, csm()), "DP").empty());  // counted once
}

TEST(R25_04_Detachments, AnIncursionArmyCanSelectA3DPDetachmentAsItsOnlyOne) {
    ArmyList l = stock(tyranids());  // Invasion Fleet: 3 DP, a 3DP detachment, alone at Incursion
    ASSERT_EQ(l.battle_size, BattleSize::Incursion);
    ASSERT_TRUE(find_detachment(*tyranids().loaded.data, "Invasion Fleet")->three_dp);
    EXPECT_TRUE(problems(l, tyranids()).empty()) << all(problems(l, tyranids()));
    l.roster->detachments.push_back("Ambush Predators");  // 4 DP: no longer its only detachment
    EXPECT_EQ(with(problems(l, tyranids()), "the detachments cost 4 DP, more than the Incursion battle's 2 (a 3DP").size(),
              1u);
    l.roster->detachments = {"Crusher Stampede", "Ambush Predators"};  // 3 DP, no 3DP detachment
    EXPECT_EQ(with(problems(l, tyranids()), "the detachments cost 3 DP").size(), 1u);
}

TEST(R25_04_Detachments, TaggedDetachmentsCantBeTakenTogether) {
    ArmyList l = stock(csm(), BattleSize::StrikeForce);
    l.roster->detachments = {"Murdertalon Raiders", "Nightmare Hunt"};  // both "Nightmare": 1 + 2 DP
    l.roster->disposition = ForceDisposition::Disruption;
    const auto p = with(problems(l, csm()), "25.04 (D-139): the Murdertalon Raiders and Nightmare Hunt detachments are all "
                                            "Nightmare detachments; an army can include at most 1");
    EXPECT_EQ(p.size(), 1u) << all(problems(l, csm()));
}

TEST(R25_04_Detachments, ADetachmentCanRuleOutAUnit) {
    ArmyList l = stock(csm(), BattleSize::StrikeForce);
    const CatalogueDatasheet* plague = find_offered(*csm().loaded.data, "Plague Marines");
    ASSERT_NE(plague, nullptr);
    ASSERT_TRUE(plague->path.has_value());
    l.units.push_back(ArmyUnit{*plague->path, {}, std::nullopt, false, std::nullopt, std::nullopt});
    l.roster->detachments = {"Renegade Warband"};
    l.roster->disposition = ForceDisposition::PriorityAssets;
    const auto p = with(problems(l, csm()), "25.04 (D-139): the Renegade Warband detachment cannot include Plague Marines");
    ASSERT_EQ(p.size(), 1u) << all(problems(l, csm()));
    EXPECT_EQ(p.front().unit, l.units.size() - 1);
    l.roster->detachments = {"Veterans of the Long War"};
    l.roster->disposition = ForceDisposition::TakeAndHold;
    EXPECT_TRUE(with(problems(l, csm()), "cannot include").empty());
}

TEST(R25_04_Detachments, AUnitAvailableOnlyWithADetachment) {
    ArmyList l = ec_roster();
    ASSERT_TRUE(problems(l, emperors_children()).empty()) << all(problems(l, emperors_children()));
    const Faction& we = world_eaters();
    ArmyList w{"WE", "world_eaters", {}, BattleSize::Incursion, std::nullopt};
    const CatalogueDatasheet* letters = find_offered(*we.loaded.data, "Bloodletters");
    ASSERT_NE(letters, nullptr);
    w.units.push_back(ArmyUnit{*letters->path, {}, std::nullopt, false, std::nullopt, std::nullopt});
    w.roster = ArmyRoster{"World Eaters", {"Berzerker Warband"}, std::nullopt, std::nullopt};
    EXPECT_EQ(with(problems(w, we), "25.04 (D-139): Bloodletters is available only with the Khorne Daemonkin detachment")
                  .size(),
              1u)
        << all(problems(w, we));
    w.roster->detachments = {"Khorne Daemonkin"};
    EXPECT_TRUE(with(problems(w, we), "available only").empty());
}

TEST(R25_04_Detachments, AUnitTheCatalogueDoesntOfferIsRefused) {
    ArmyList l = stock(csm());
    l.units.push_back(new_unit("data/units/tyranids/termagants.json"));
    const auto p = with(problems(l, csm()), "25.04 (D-146): 'data/units/tyranids/termagants.json' is not a datasheet");
    ASSERT_EQ(p.size(), 1u) << all(problems(l, csm()));
    // M144 (D-146): the reason cites both halves of 25.04's sentence, which the catalogue's offer covers.
    EXPECT_NE(p.front().reason.find("units with the army's faction keyword and units available to its army faction"),
              std::string::npos);
    EXPECT_EQ(p.front().unit, l.units.size() - 1);
    // A datasheet the catalogue offers but data/factions.json's list doesn't (D-079's) is a format-2 roster's choice.
    l.units.back() = new_unit(kSorcerer);
    EXPECT_TRUE(army_problems(l, csm(), army_resolver(), 5000).empty())
        << all(army_problems(l, csm(), army_resolver(), 5000));
}

TEST(R25_04_Detachments, ACategoryLimitOnTheArmy) {
    ArmyList l = stock(csm());
    l.units.erase(l.units.begin() + 2, l.units.end());  // Legionaries and the Chaos Lord
    l.units.push_back(new_unit(kBloodthirster));  // 320 points of Legiones Daemonica: the cap is 250 at Incursion
    const auto p = with(problems(l, csm()), "25.04 (D-139): the army's 'Faction: Legiones Daemonica' units cost 320 points, "
                                            "more than the Incursion limit of 250 points");
    ASSERT_EQ(p.size(), 1u) << all(problems(l, csm()));
    l.battle_size = BattleSize::StrikeForce;
    EXPECT_TRUE(with(problems(l, csm()), "Legiones Daemonica").empty());  // 500 at Strike Force
}

// ==== 25.04: the Warlord ====

TEST(R25_04_Warlord, ACharacterModelWithTheArmyFactionKeyword) {
    ArmyList l = stock(csm());
    l.roster->warlord = ArmyWarlord{0, "Aspiring Champion"};  // Legionaries: not a CHARACTER unit
    EXPECT_EQ(with(problems(l, csm()), "25.04: the Warlord's unit must be a CHARACTER unit; Legionaries is not").size(), 1u);
    l.units.push_back(new_unit(kBloodmaster));  // a CHARACTER without Heretic Astartes, and BSData hides its entry
    l.roster->warlord = ArmyWarlord{l.units.size() - 1, "Bloodmaster"};
    const std::vector<ArmyProblem> p = problems(l, csm());
    EXPECT_EQ(with(p, "25.04: the Warlord's unit must have the army faction keyword 'Heretic Astartes'; Bloodmaster does not")
                  .size(),
              1u)
        << all(p);
    EXPECT_EQ(with(p, "25.04 (D-139): Bloodmaster cannot be your WARLORD").size(), 1u) << all(p);
}

TEST(R25_04_Warlord, AUnitThatMustBeTheWarlordIsOne) {
    ArmyList l = stock(csm(), BattleSize::StrikeForce);
    l.units.push_back(new_unit(kAbaddon));
    const auto p = with(problems(l, csm()), "25.04 (D-139): the army includes Abaddon the Despoiler, so one of them must be "
                                            "your WARLORD");
    ASSERT_EQ(p.size(), 1u) << all(problems(l, csm()));
    l.roster->warlord = ArmyWarlord{l.units.size() - 1, "Abaddon the Despoiler"};
    EXPECT_TRUE(with(problems(l, csm()), "WARLORD").empty()) << all(problems(l, csm()));
}

TEST(R25_04_Warlord, CannotTakesPrecedenceOverMust) {
    // World Eaters: Angron must be the Warlord, Skarbrand cannot; with both, one "must" stays unmet once the Warlord is
    // Skarbrand, and Skarbrand's "cannot" is reported whatever the "must" says.
    const Faction& we = world_eaters();
    ArmyList w{"WE", "world_eaters", {}, BattleSize::StrikeForce, std::nullopt};
    w.units.push_back(ArmyUnit{"data/units/chaos_world_eaters/angron.json", {}, std::nullopt, false, std::nullopt,
                               std::nullopt});
    const CatalogueDatasheet* skarbrand = find_offered(*we.loaded.data, "Skarbrand");
    ASSERT_NE(skarbrand, nullptr);
    w.units.push_back(ArmyUnit{*skarbrand->path, {group("Skarbrand", 1, {})}, std::nullopt, false, std::nullopt,
                               std::nullopt});
    w.roster = ArmyRoster{"World Eaters", {"Khorne Daemonkin"}, std::nullopt, ArmyWarlord{1, "Skarbrand"}};
    const std::vector<ArmyProblem> p = problems(w, we);
    EXPECT_EQ(with(p, "25.04 (D-139): Skarbrand cannot be your WARLORD").size(), 1u) << all(p);
    EXPECT_EQ(with(p, "25.04 (D-139): the army includes Angron, so one of them must be your WARLORD").size(), 1u) << all(p);
}

TEST(R25_04_Warlord, ADetachmentsWarlordError) {
    // Devoted of Ynnead's "You must select Yvraine or the Yncarne as Warlord" (BSData's error on the detachment) is met
    // when the Warlord's datasheet is one the error's condition names, by id (M144, D-146; D-141 matched the name).
    const Faction cw = faction_of_catalogue("craftworlds", "Aeldari", "data/catalogues/aeldari_craftworlds.json");
    const Catalogue& c = *cw.loaded.data;
    ArmyList l{"CW", "craftworlds", {}, BattleSize::StrikeForce, std::nullopt};
    const auto add = [&](const std::string& name) {
        const CatalogueDatasheet* d = find_offered(c, name);
        if (d == nullptr || !d->path) throw std::logic_error("no " + name);
        l.units.push_back(ArmyUnit{*d->path, {}, std::nullopt, false, std::nullopt, std::nullopt});
    };
    add("Yvraine");
    add("Farseer");
    l.roster = ArmyRoster{"Aeldari", {"Devoted of Ynnead"}, std::nullopt, ArmyWarlord{1, "Farseer"}};
    std::vector<const Datasheet*> sheets;
    const Datasheet yvraine = army_resolver()(l.units[0].unit_file);
    const Datasheet farseer = army_resolver()(l.units[1].unit_file);
    sheets = {&yvraine, &farseer};
    const std::vector<ArmyProblem> p = muster_problems(l, c, sheets);
    EXPECT_EQ(with(p, "25.04 (D-139): the Devoted of Ynnead detachment: You must select Yvraine or the Yncarne as Warlord")
                  .size(),
              1u)
        << all(p);
    l.roster->warlord = ArmyWarlord{0, "Yvraine"};
    EXPECT_TRUE(with(muster_problems(l, c, sheets), "Devoted of Ynnead detachment").empty());
}

// ==== 25.04: attaching leaders and support units ====

TEST(R25_04_AttachedUnits, AnEnhancementsPairingIsTheRostersAndIsPlayed) {
    // Court of the Phoenician's Exalted Patron lets a Lord Exultant lead Flawless Blades (D-139 section 5), which its
    // datasheet doesn't list.
    ArmyList l = ec_roster();
    l.units[0].attached_to = 1;
    const auto refused = with(problems(l, emperors_children()), "19.01");
    ASSERT_EQ(refused.size(), 1u) << all(problems(l, emperors_children()));
    EXPECT_EQ(refused.front().unit, 0u);
    l.units[0].enhancement = ArmyEnhancement{"Exalted Patron", std::nullopt, "Lord Exultant"};
    ASSERT_TRUE(problems(l, emperors_children()).empty()) << all(problems(l, emperors_children()));
    // The scenario carries the roster's list, so the game forms the attached unit.
    const std::vector<Faction> two{emperors_children(), tyranids()};
    const Json scenario = custom_battle_scenario(l, stock(tyranids()), Side::A, two, army_resolver());
    const Json& lord = scenario.at("sides").at("A").at("units").at(0);
    EXPECT_EQ(lord.at("bodyguards"), Json::array({"Flawless Blades", "Infractors", "Tormentors"}));
    EXPECT_FALSE(scenario.at("sides").at("A").at("units").at(1).contains("bodyguards"));
    const GameState gs = build_game_state(scenario, army_resolver());
    const Unit& blades = gs.units.front();
    ASSERT_EQ(blades.attached.size(), 1u);
    EXPECT_EQ(blades.attached.front().name, "Lord Exultant");
}

TEST(R25_04_AttachedUnits, EverySupportUnitIsAttached) {
    // 25.04 "Each support unit in your roster must be attached to a bodyguard unit" holds for a format-2 roster too.
    ArmyList l = stock(csm());
    l.units.push_back(new_unit("data/units/chaos_chaos_space_marines/master_of_executions.json"));
    const auto p = with(army_problems(l, csm(), army_resolver(), 5000), "support unit");
    ASSERT_EQ(p.size(), 1u) << all(army_problems(l, csm(), army_resolver(), 5000));
    EXPECT_EQ(p.front().unit, l.units.size() - 1);
    l.units.back().attached_to = 0;  // the Legionaries
    EXPECT_TRUE(army_problems(l, csm(), army_resolver(), 5000).empty())
        << all(army_problems(l, csm(), army_resolver(), 5000));
}

// ==== 25.04: enhancements ====

TEST(R25_04_Enhancements, OnACharacterModelOfTheSelectedDetachments) {
    ArmyList l = stock(csm());
    l.units[1].enhancement = ArmyEnhancement{"Eye of Abaddon", std::nullopt, "Chaos Lord"};
    EXPECT_TRUE(problems(l, csm()).empty()) << all(problems(l, csm()));
    l.units[1].enhancement = ArmyEnhancement{"Touched by the Warp", std::nullopt, "Chaos Lord"};  // Cabal of Chaos's
    EXPECT_EQ(with(problems(l, csm()), "25.04: Touched by the Warp is not an enhancement of the selected detachments").size(),
              1u);
    l.units[1].enhancement = ArmyEnhancement{"Touched by the Warp", std::string("Cabal of Chaos"), "Chaos Lord"};
    EXPECT_EQ(with(problems(l, csm()), "the Cabal of Chaos detachment, which is not selected").size(), 1u);
    l.units[1].enhancement = ArmyEnhancement{"Eye of Abaddon", std::nullopt, std::nullopt};
    EXPECT_EQ(with(problems(l, csm()), "25.04: select the CHARACTER model of Chaos Lord to have Eye of Abaddon").size(), 1u);
    // Not a CHARACTER unit, not an Upgrade.
    l.units[1].enhancement.reset();
    l.units[0].enhancement = ArmyEnhancement{"Eye of Abaddon", std::nullopt, std::nullopt};
    EXPECT_EQ(with(problems(l, csm()), "25.04: only CHARACTER units can be given enhancements; Legionaries is not one").size(),
              1u);
}

TEST(R25_04_Enhancements, OneCharacterModelOfAUnitOfSeveral) {
    ArmyList l = stock(csm(), BattleSize::StrikeForce);
    l.units.pop_back();  // a Legionaries unit fewer, for the points
    l.units.push_back(new_unit(kDarkApostle));  // a Dark Apostle and Dark Disciples
    l.units.back().enhancement = ArmyEnhancement{"Mark of Legend", std::nullopt, "Dark Disciple"};
    EXPECT_TRUE(with(problems(l, csm()), "Mark of Legend").empty()) << all(problems(l, csm()));
    const GameState gs = build_game_state(
        custom_battle_scenario(l, stock(tyranids(), BattleSize::StrikeForce), Side::A, factions(), army_resolver()),
        army_resolver());
    const Unit* apostle = nullptr;
    for (const Unit& u : gs.units) {
        if (u.name == "Dark Apostle") apostle = &u;
    }
    ASSERT_NE(apostle, nullptr);
    int with_it = 0;
    for (const Model& m : apostle->models) with_it += m.enhancement == std::optional<std::string>("Mark of Legend") ? 1 : 0;
    EXPECT_EQ(with_it, 1);  // one model of the unit has it
    const auto it = std::find_if(apostle->models.begin(), apostle->models.end(),
                                 [](const Model& m) { return m.enhancement.has_value(); });
    EXPECT_EQ(it->type_name, "Dark Disciple");
}

TEST(R25_04_Enhancements, NoEpicHero) {
    ArmyList l = stock(csm(), BattleSize::StrikeForce);
    l.units.push_back(new_unit(kAbaddon));
    l.roster->warlord = ArmyWarlord{l.units.size() - 1, "Abaddon the Despoiler"};
    l.units.back().enhancement = ArmyEnhancement{"Eye of Abaddon", std::nullopt, "Abaddon the Despoiler"};
    const auto p = with(problems(l, csm()), "25.04: EPIC HERO models cannot be given enhancements (Abaddon the Despoiler)");
    ASSERT_EQ(p.size(), 1u) << all(problems(l, csm()));
    EXPECT_EQ(p.front().unit, l.units.size() - 1);
}

TEST(R25_04_Enhancements, OnePerUnitIncludingAttachedUnits) {
    // Emperor's Children's Elegant Brutes gives Upgrades (any EMPEROR'S CHILDREN unit): the Flawless Blades with one,
    // led by a Lord Exultant with another, are one unit with two.
    ArmyList l = ec_roster({"Court of the Phoenician", "Elegant Brutes"});
    l.battle_size = BattleSize::StrikeForce;
    l.units[0].attached_to = 1;
    l.units[0].enhancement = ArmyEnhancement{"Exalted Patron", std::nullopt, "Lord Exultant"};
    l.units[1].enhancement = ArmyEnhancement{"Frenzied Ferocity", std::nullopt, std::nullopt};
    const auto p = with(problems(l, emperors_children()),
                        "25.04: no unit (including attached units) can have more than one enhancement");
    ASSERT_EQ(p.size(), 1u) << all(problems(l, emperors_children()));
    EXPECT_EQ(p.front().unit, 1u);
    l.units[0].attached_to.reset();
    l.units[0].enhancement.reset();
    EXPECT_TRUE(problems(l, emperors_children()).empty()) << all(problems(l, emperors_children()));
}

TEST(R25_04_Enhancements, NoDuplicates) {
    ArmyList l = stock(csm(), BattleSize::StrikeForce);  // two Chaos Lords
    l.units[1].enhancement = ArmyEnhancement{"Eye of Abaddon", std::nullopt, "Chaos Lord"};
    l.units[5].enhancement = ArmyEnhancement{"Eye of Abaddon", std::nullopt, "Chaos Lord"};
    const auto p = with(problems(l, csm()), "25.04: the army can include Eye of Abaddon at most once; this is the second");
    ASSERT_EQ(p.size(), 1u) << all(problems(l, csm()));
    EXPECT_EQ(p.front().unit, 5u);
}

TEST(R25_04_Enhancements, UpgradesOnAnyUnitUpToThreeTheSecondAndThirdOutsideTheLimit) {
    // Elegant Brutes (1 DP) at Incursion: three Frenzied Ferocity (on two Flawless Blades units and a Maulerfiend) and
    // Cacophonic Accompaniment on a Lord Kakophonist count two towards the limit of 2.
    ArmyList l = ec_roster({"Elegant Brutes"});
    l.units.push_back(new_unit(kFlawlessBlades));
    l.units.push_back(new_unit("data/units/chaos_emperors_children/maulerfiend.json"));
    for (std::size_t i = 1; i < 4; ++i) l.units[i].enhancement = ArmyEnhancement{"Frenzied Ferocity", std::nullopt, std::nullopt};
    ASSERT_TRUE(problems(l, emperors_children()).empty()) << all(problems(l, emperors_children()));
    const Catalogue& c = *emperors_children().loaded.data;
    l.units.push_back(new_unit("data/units/chaos_emperors_children/lord_kakophonist.json"));
    l.units.back().enhancement = ArmyEnhancement{"Cacophonic Accompaniment", std::nullopt, "Lord Kakophonist"};
    EXPECT_TRUE(problems(l, emperors_children()).empty()) << all(problems(l, emperors_children()));
    l.units.pop_back();
    // A fourth is refused.
    l.units.push_back(new_unit("data/units/chaos_emperors_children/defiler.json"));
    l.units.back().enhancement = ArmyEnhancement{"Frenzied Ferocity", std::nullopt, std::nullopt};
    const auto p = with(problems(l, emperors_children()),
                        "25.04: the army can include Frenzied Ferocity at most 3 times (an Upgrade); this is the fourth");
    EXPECT_EQ(p.size(), 1u) << all(problems(l, emperors_children()));
    // Every model of a non-CHARACTER unit has its Upgrade, and its points are the unit's (D-076).
    l.units.pop_back();
    const std::vector<Faction> two{emperors_children(), tyranids()};
    const Json scenario = custom_battle_scenario(l, stock(tyranids()), Side::A, two, army_resolver());
    const Json& blades = scenario.at("sides").at("A").at("units").at(1);
    EXPECT_EQ(blades.at("enhancement"), (Json{{"name", "Frenzied Ferocity"}}));
    EXPECT_EQ(blades.at("points").get<int>(),
              unit_points(army_resolver()(kFlawlessBlades), l.units[1], 0) +
                  find_enhancement(c, "Frenzied Ferocity")->points);
    const GameState gs = build_game_state(scenario, army_resolver());
    for (const Model& m : gs.find_unit(UnitId{2})->models) EXPECT_EQ(m.enhancement, "Frenzied Ferocity");
    // An Upgrade given to a non-CHARACTER unit names no model.
    l.units[1].enhancement->model = "Flawless Blade";
    EXPECT_EQ(with(problems(l, emperors_children()), "an Upgrade given to a non-CHARACTER unit is the whole unit's").size(),
              1u);
}

TEST(R25_04_Enhancements, TheEnhancementsOwnRestriction) {
    ArmyList l = stock(csm());
    l.units[1].enhancement = ArmyEnhancement{"Warmaster's Gift", std::nullopt, "Chaos Lord"};  // CHAOS LORD only
    EXPECT_TRUE(problems(l, csm()).empty()) << all(problems(l, csm()));
    l.units.push_back(new_unit(kSorcerer));
    l.units[1].enhancement.reset();
    l.units.back().enhancement = ArmyEnhancement{"Warmaster's Gift", std::nullopt, "Sorcerer"};
    const auto p = with(problems(l, csm()), "25.04 (D-139): Warmaster's Gift can be given only to Chaos Lord");
    ASSERT_EQ(p.size(), 1u) << all(problems(l, csm()));
    EXPECT_EQ(p.front().unit, l.units.size() - 1);
}

TEST(R25_04_Enhancements, ANameTwoSelectedDetachmentsShareNamesItsDetachment) {
    ArmyList l = stock(csm(), BattleSize::StrikeForce);
    l.roster->detachments = {"Dread Talons", "Cabal of Chaos"};
    l.roster->disposition = ForceDisposition::Disruption;
    l.units[1].enhancement = ArmyEnhancement{"Warp-fuelled Thrusters", std::nullopt, "Chaos Lord"};
    // One detachment offers it: found; its restriction then refuses a Chaos Lord on foot.
    EXPECT_EQ(with(problems(l, csm()), "Warp-fuelled Thrusters can be given only to Chaos Lord with Jump Pack").size(), 1u);
    l.roster->detachments = {"Dread Talons", "Nightmare Hunt"};
    const auto p = with(problems(l, csm()), "25.04 (D-141): Warp-fuelled Thrusters is an enhancement of the Dread Talons and "
                                            "Nightmare Hunt detachments: the roster names which");
    EXPECT_EQ(p.size(), 1u) << all(problems(l, csm()));
    l.units[1].enhancement->detachment = "Nightmare Hunt";
    EXPECT_TRUE(with(problems(l, csm()), "the roster names which").empty());
    EXPECT_EQ(roster_enhancement(*csm().loaded.data, l, 1)->detachments, std::vector<std::string>{"Nightmare Hunt"});
}

// ==== The Tournament Companion's step 1: the force disposition (25.04: "Each one will give you access to different
// force dispositions") ====

TEST(R25_04_ForceDisposition, ARecordedDispositionIsOneTheDetachmentsGive) {
    ArmyList l = stock(tyranids());  // Invasion Fleet: Take and Hold or Priority Assets
    l.roster->disposition = ForceDisposition::PriorityAssets;
    EXPECT_TRUE(problems(l, tyranids()).empty());
    l.roster->disposition = ForceDisposition::Disruption;
    const auto p = with(problems(l, tyranids()), "D-141: Disruption is not a force disposition the detachments give "
                                                 "(Take and Hold or Priority Assets; the Companion's step 1)");
    EXPECT_EQ(p.size(), 1u) << all(problems(l, tyranids()));
    l.roster->disposition.reset();  // none recorded: no problem outside a mission-pack game
    EXPECT_TRUE(problems(l, tyranids()).empty());
}

TEST(R25_04_ForceDisposition, AMissionPackGamesDispositionIsTheRosters) {
    ArmyList l = stock(tyranids());
    EXPECT_FALSE(disposition_problem(l, tyranids(), ForceDisposition::TakeAndHold));
    ASSERT_TRUE(disposition_problem(l, tyranids(), ForceDisposition::PriorityAssets));
    EXPECT_EQ(*disposition_problem(l, tyranids(), ForceDisposition::PriorityAssets),
              "D-141: the roster records Take and Hold, not Priority Assets (the Companion's step 1)");
    l.roster->disposition.reset();
    EXPECT_FALSE(disposition_problem(l, tyranids(), ForceDisposition::PriorityAssets));
    ASSERT_TRUE(disposition_problem(l, tyranids(), ForceDisposition::Reconnaissance));
    // A format-1 list keeps a free one (PLAN.md's own decision).
    const ArmyList old = load_army(repo_root() / "tests/data/armies/m73_tyranids.json");
    for (const ForceDisposition d : kForceDispositions) EXPECT_FALSE(disposition_problem(old, tyranids(), d));
    // The mission-pack battle refuses a roster's side whose disposition its detachments don't give.
    MissionPackChoice pack;
    pack.dispositions = {ForceDisposition::TakeAndHold, ForceDisposition::Reconnaissance};
    const MissionMatrix matrix = parse_mission_matrix(read_json_file(repo_root() / pack.matrix), pack.matrix);
    pack.layout = matchup_layouts(matrix, pack.dispositions[0], pack.dispositions[1])->front();
    const auto refusal = [&](const ArmyList& b) -> std::string {
        try {
            (void)mission_pack_battle_scenario(stock(csm()), b, factions(), army_resolver(), pack);
        } catch (const DataError& e) {
            return e.what();
        }
        return "accepted";
    };
    EXPECT_NE(refusal(stock(tyranids())).find("side B: D-141: the roster records Take and Hold, not Reconnaissance"),
              std::string::npos)
        << refusal(stock(tyranids()));
    ArmyList unrecorded = stock(tyranids());
    unrecorded.roster->disposition.reset();
    EXPECT_NE(refusal(unrecorded).find("side B: D-141: Reconnaissance is not a force disposition the detachments give"),
              std::string::npos)
        << refusal(unrecorded);
    EXPECT_EQ(refusal(format_one(stock(tyranids()))), "accepted");  // a format-1 list: a free disposition
    pack.dispositions = {ForceDisposition::TakeAndHold, ForceDisposition::TakeAndHold};
    pack.layout = matchup_layouts(matrix, pack.dispositions[0], pack.dispositions[1])->front();
    EXPECT_NO_THROW((void)mission_pack_battle_scenario(stock(csm()), stock(tyranids()), factions(), army_resolver(), pack));
}

// ==== The game state: the WARLORD keyword and the enhancement on the model ====

TEST(R25_04_Warlord, TheWarlordModelGainsTheWarlordKeyword) {
    ArmyList a = stock(csm());
    a.units[1].enhancement = ArmyEnhancement{"Eye of Abaddon", std::nullopt, "Chaos Lord"};
    const GameState gs = build_game_state(
        custom_battle_scenario(a, stock(tyranids()), Side::A, factions(), army_resolver()), army_resolver());
    int warlords[2] = {0, 0};
    for (const Unit& u : gs.units) {
        for (const Model& m : u.models) {
            if (!model_has_keyword(u, m, "WARLORD")) continue;
            ++warlords[side_index(u.side)];
            EXPECT_TRUE(m.warlord);
            EXPECT_EQ(m.type_name, u.side == Side::A ? "Chaos Lord" : "Hive Tyrant");
            EXPECT_TRUE(has_keyword(u, "Warlord"));
        }
        if (u.name == "Chaos Lord") EXPECT_EQ(u.models.front().enhancement, "Eye of Abaddon");
        if (u.name == "Legionaries") {
            EXPECT_FALSE(has_keyword(u, "Warlord"));
        }
    }
    EXPECT_EQ(warlords[0], 1);
    EXPECT_EQ(warlords[1], 1);
    // The new fields round-trip, and are written only when set.
    const Json j = gs;
    EXPECT_EQ(j.get<GameState>(), gs);
    const Unit* lord = nullptr;
    for (const Unit& u : gs.units) {
        if (u.name == "Chaos Lord") lord = &u;
    }
    ASSERT_NE(lord, nullptr);
    const Json lj = lord->models.front();
    EXPECT_EQ(lj.at("warlord"), true);
    EXPECT_EQ(lj.at("enhancement"), "Eye of Abaddon");
    const Json other = gs.units.front().models.front();
    EXPECT_FALSE(other.contains("warlord"));
    EXPECT_FALSE(other.contains("enhancement"));
}

TEST(R25_04_Warlord, AStatesWarlordAndEnhancementAreChecked) {
    Model m;
    m.id = ModelId{7};
    m.type_name = "Chaos Lord";
    m.base = Base{BaseShape::Round, 40.0f, 0.0f};
    Json j = m;
    EXPECT_FALSE(j.contains("warlord"));
    j["warlord"] = false;
    EXPECT_THROW((void)j.get<Model>(), DataError);
    j.erase("warlord");
    j["enhancement"] = "";
    EXPECT_THROW((void)j.get<Model>(), DataError);
    j["enhancement"] = "Eye of Abaddon";
    j["warlord"] = true;
    const Model back = j.get<Model>();
    EXPECT_TRUE(back.warlord);
    EXPECT_EQ(back.enhancement, "Eye of Abaddon");
}

TEST(R25_04_Warlord, AScenariosWarlordAndEnhancementAreChecked) {
    Json scenario = custom_battle_scenario(stock(csm()), stock(tyranids()), Side::A, factions(), army_resolver());
    Json& lord = scenario["sides"]["A"]["units"][1];
    EXPECT_EQ(lord.at("warlord"), "Chaos Lord");
    Json bad = scenario;
    bad["sides"]["A"]["units"][1]["warlord"] = "Sorcerer";
    EXPECT_THROW((void)build_game_state(bad, army_resolver()), DataError);
    bad = scenario;
    bad["sides"]["A"]["units"][0]["warlord"] = "Aspiring Champion";  // a second WARLORD on the side
    EXPECT_THROW((void)build_game_state(bad, army_resolver()), DataError);
    bad = scenario;
    bad["sides"]["A"]["units"][1]["enhancement"] = Json{{"name", "X"}, {"points", 5}};
    EXPECT_THROW((void)build_game_state(bad, army_resolver()), DataError);
    bad = scenario;
    bad["sides"]["A"]["units"][1]["bodyguards"] = "Legionaries";
    EXPECT_THROW((void)build_game_state(bad, army_resolver()), DataError);
}

// ==== Format 1: D-079's checks, as before ====

TEST(D141_FormatOne, AFormatOneListKeepsD079sChecksAndPlaysAsBefore) {
    // The stock lists as they were (format 1, the same units): no roster field reaches the scenario.
    ArmyList a = stock(csm());
    ArmyList b = stock(tyranids());
    a.roster.reset();
    b.roster.reset();
    EXPECT_TRUE(problems(a, csm()).empty());
    const Json scenario = custom_battle_scenario(a, b, Side::A, factions(), army_resolver());
    EXPECT_EQ(scenario.dump().find("warlord"), std::string::npos);
    EXPECT_EQ(scenario.dump().find("enhancement"), std::string::npos);
    // D-079's faction list still binds a format-1 list (a catalogue's other datasheets are a roster's choice).
    a.units.push_back(new_unit(kSorcerer));
    EXPECT_EQ(with(problems(a, csm()), "D-079: 'data/units/chaos_chaos_space_marines/sorcerer.json' is not a Chaos Space "
                                       "Marines datasheet")
                  .size(),
              1u);
    // The roster's scenario differs only by the Warlord.
    Json with_roster = custom_battle_scenario(stock(csm()), stock(tyranids()), Side::A, factions(), army_resolver());
    with_roster["sides"]["A"]["units"][1].erase("warlord");
    with_roster["sides"]["B"]["units"][4].erase("warlord");
    EXPECT_EQ(with_roster, scenario);
}
