// M138 (D-140): the roster data in core. core/data/catalogue.hpp reads every catalogue file under data/catalogues/
// (D-137's datasheets, D-139's detachments, enhancements, Warlord rules, allies and category limits) and answers app
// 25.02 (the army faction keywords), 25.04 (the units available, a detachment's enhancements and their bearers, the
// Warlord rules, 19.01's pairings) and the Tournament Companion's step 1 (the force dispositions). Real transports
// (18.01) load with their capacity and play as M111's stand-ins do.

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/state/transports.hpp"
#include "support/engine_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::decider;
using wh40k::test::events_of;
using wh40k::test::neutral_action;
using wh40k::test::repo_root;
using Json = nlohmann::json;

namespace {

const std::vector<Catalogue>& catalogues() {
    static const std::vector<Catalogue> c = load_catalogues(repo_root(), false);
    return c;
}

const Catalogue& catalogue(std::string_view name) {
    const Catalogue* c = find_catalogue(catalogues(), name);
    if (c == nullptr) throw DataError("no catalogue " + std::string(name));
    return *c;
}

Datasheet sheet(const std::string& path) { return load_datasheet(repo_root() / path); }

std::vector<std::string> names(const std::vector<const Enhancement*>& v) {
    std::vector<std::string> out;
    for (const Enhancement* e : v) out.push_back(e->name);
    return out;
}

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

bool offers(const std::vector<const CatalogueDatasheet*>& v, std::string_view name) {
    return std::any_of(v.begin(), v.end(), [&](const CatalogueDatasheet* d) { return d->name == name; });
}

}  // namespace

// ==== Loading and round trips ====

TEST(D140_Catalogue, EveryCatalogueFileLoadsAndWritesBackExactly) {
    const std::vector<std::string> files = catalogue_files(repo_root());
    ASSERT_EQ(files.size(), 45u);  // 36 faction catalogues and 9 libraries (D-137)
    std::size_t factions = 0;
    for (const std::string& f : files) {
        const Json j = read_json_file(repo_root() / f);
        const Catalogue c = parse_catalogue(j, f);
        EXPECT_EQ(Json(c), j) << f;               // nothing read is lost, nothing is added
        EXPECT_EQ(j.get<Catalogue>(), c) << f;    // and the JSON round trip is the identity
        EXPECT_EQ(parse_catalogue(Json(c)), c) << f;
        factions += c.library ? 0 : 1;
    }
    EXPECT_EQ(factions, 36u);
    EXPECT_EQ(catalogues().size(), 45u);
    EXPECT_EQ(load_catalogues(repo_root()).size(), 36u);  // factions only
}

TEST(D140_Catalogue, TheDerivedDataIsLeftOutOfTheFileAndOfEquality) {
    const Catalogue loaded = load_catalogue(repo_root(), "data/catalogues/imperium_adepta_sororitas.json");
    EXPECT_TRUE(loaded.derived.loaded);
    const Catalogue parsed = parse_catalogue(read_json_file(repo_root() / "data/catalogues/imperium_adepta_sororitas.json"));
    EXPECT_FALSE(parsed.derived.loaded);
    EXPECT_TRUE(army_faction_keywords(parsed).empty());
    EXPECT_EQ(loaded, parsed);
    EXPECT_EQ(Json(loaded), Json(parsed));
    // Every offered datasheet with a path has its keywords.
    std::size_t with_path = 0;
    for (const CatalogueDatasheet& d : loaded.datasheets) {
        if (!d.path) continue;
        ++with_path;
        ASSERT_TRUE(loaded.derived.by_path.contains(*d.path)) << *d.path;
        EXPECT_EQ(loaded.derived.by_path.at(*d.path).name, d.name);
    }
    EXPECT_EQ(loaded.derived.by_path.size(), with_path);
}

TEST(D140_Catalogue, BearerConditionsRoundTrip) {
    const BearerCondition c{BearerCondition::Kind::All,
                            "",
                            {{BearerCondition::Kind::Keyword, "Character", {}},
                             {BearerCondition::Kind::Not, "", {{BearerCondition::Kind::Keyword, "Epic Hero", {}}}},
                             {BearerCondition::Kind::Any,
                              "",
                              {{BearerCondition::Kind::Datasheet, "Dark Apostle", {}},
                               {BearerCondition::Kind::Model, "Chaos Lord with Jump Pack", {}}}}}};
    const Json j = c;
    EXPECT_EQ(j, Json::parse(R"({"all":[{"keyword":"Character"},{"not":{"keyword":"Epic Hero"}},
                                  {"any":[{"datasheet":"Dark Apostle"},{"model":"Chaos Lord with Jump Pack"}]}]})"));
    EXPECT_EQ(j.get<BearerCondition>(), c);
    EXPECT_EQ(bearer_text(c), "(Character and not Epic Hero and (Dark Apostle (datasheet) or Chaos Lord with Jump Pack "
                              "(model)))");
}

TEST(D140_Catalogue, CorruptFilesAreRefused) {
    const Json good = read_json_file(repo_root() / "data/catalogues/imperium_adepta_sororitas.json");
    const auto refused = [](const Json& j, const std::string& part) {
        try {
            (void)parse_catalogue(j, "test");
        } catch (const DataError& e) {
            EXPECT_TRUE(has(e.what(), part)) << e.what();
            return;
        }
        ADD_FAILURE() << "accepted: " << part;
    };
    Json j = good;
    j["extra"] = 1;
    refused(j, "unknown field 'extra'");
    j = good;
    j["detachments"][0]["dp"] = 4;
    refused(j, "25.03: a detachment costs 1 to 3 DP");
    j = good;
    j["detachments"][0]["dispositions"] = Json::array({"hold_the_line"});
    refused(j, "unknown force disposition");
    j = good;
    j["enhancements"][0]["detachments"] = Json::array({"No Such Detachment"});
    refused(j, "names no detachment 'No Such Detachment'");
    j = good;
    j["enhancements"][0]["bearer"] = {{"keyword", "Canoness"}, {"model", "Canoness"}};
    refused(j, "a bearer condition has exactly one field");
    j = good;
    j["warlord"][0]["rule"] = "may";
    refused(j, "a Warlord rule is \"must\" or \"cannot\"");
    j = good;
    j.erase("category_limits");
    refused(j, "a faction catalogue has 'category_limits'");
    j = good;
    j["datasheets"][0]["excluded"] = "Legends";
    refused(j, "D-137: an offered datasheet has a path, or is excluded or failed");
    j = good;
    j["detachments"][0]["only_with"] = Json::array();
    refused(j, "is omitted when empty");
}

// ==== 25.02 Select Army Faction ====

TEST(R25_02_ArmyFaction, TheFactionKeywordsOfTheCharactersThatMayBeTheWarlord) {
    EXPECT_EQ(army_faction_keywords(catalogue("Imperium - Adepta Sororitas")), std::vector<std::string>{"Adepta Sororitas"});
    EXPECT_EQ(army_faction_keywords(catalogue("Xenos - Orks")), std::vector<std::string>{"Orks"});
    // A chapter: its own keyword beside the Adeptus Astartes it shares with the Space Marines' datasheets it imports.
    EXPECT_EQ(army_faction_keywords(catalogue("Imperium - Adeptus Astartes - Blood Angels")),
              (std::vector<std::string>{"Adeptus Astartes", "Blood Angels"}));
    // The allies' Warlord entries are hidden: Imperial Knights and Agents of the Imperium are not an army faction of the
    // Sisters; Genestealer Cults' Brood Brothers (Astra Militarum) can't lead the Cult.
    EXPECT_EQ(army_faction_keywords(catalogue("Xenos - Genestealer Cults")), std::vector<std::string>{"Genestealer Cults"});
    // No CHARACTER and no detachment (D-139), but Towering Example's army faction (M144, D-146: D-140 said none).
    EXPECT_EQ(army_faction_keywords(catalogue("Imperium - Adeptus Titanicus")),
              std::vector<std::string>{"Adeptus Titanicus"});
    EXPECT_TRUE(catalogue("Imperium - Adeptus Titanicus").detachments.empty());
    // A library has none.
    EXPECT_TRUE(army_faction_keywords(catalogue("Library - Tyranids")).empty());
    // Every faction catalogue with a detachment has an army faction.
    for (const Catalogue& c : catalogues()) {
        if (!c.library && (!c.detachments.empty() || !c.muster_rules.empty())) {
            EXPECT_FALSE(army_faction_keywords(c).empty()) << c.name;
        }
    }
}

// ==== The Companion's step 1 and 25.03 / 25.04 Select Detachments ====

TEST(R25_04_Detachments, ADetachmentsDPDispositionsAndRules) {
    const Catalogue& sisters = catalogue("Imperium - Adepta Sororitas");
    ASSERT_EQ(sisters.detachments.size(), 8u);
    const Detachment* martyrs = find_detachment(sisters, "Hallowed Martyrs");
    ASSERT_NE(martyrs, nullptr);
    EXPECT_EQ(martyrs->dp, 3);
    EXPECT_TRUE(martyrs->three_dp);  // 25.03: an Incursion army's only detachment
    EXPECT_EQ(martyrs->dispositions,
              (std::vector<ForceDisposition>{ForceDisposition::TakeAndHold, ForceDisposition::PriorityAssets}));
    ASSERT_EQ(martyrs->rules.size(), 1u);
    EXPECT_EQ(martyrs->rules[0].name, "The Blood of Martyrs");
    const Detachment* penitent = find_detachment(sisters, "Penitent Host");
    ASSERT_NE(penitent, nullptr);
    EXPECT_EQ(penitent->dp, 2);
    EXPECT_FALSE(penitent->three_dp);
    EXPECT_EQ(find_detachment(sisters, "Gladius Task Force"), nullptr);  // not the Sisters'
}

TEST(R25_04_Detachments, TheDispositionsAChoiceOfDetachmentsGives) {
    const Catalogue& sisters = catalogue("Imperium - Adepta Sororitas");
    const std::vector<std::string> martyrs{"Hallowed Martyrs"};
    EXPECT_EQ(available_dispositions(sisters, martyrs),
              (std::vector<ForceDisposition>{ForceDisposition::TakeAndHold, ForceDisposition::PriorityAssets}));
    const std::vector<std::string> both{"Penitent Host", "Hallowed Martyrs"};
    EXPECT_EQ(available_dispositions(sisters, both),
              (std::vector<ForceDisposition>{ForceDisposition::TakeAndHold, ForceDisposition::PurgeTheFoe,
                                             ForceDisposition::PriorityAssets}));
    EXPECT_TRUE(available_dispositions(sisters, std::vector<std::string>{}).empty());
    EXPECT_TRUE(available_dispositions(sisters, std::vector<std::string>{"Gladius Task Force"}).empty());
    // Every detachment gives one disposition, or two at 3 DP (D-139).
    for (const Catalogue& c : catalogues()) {
        for (const Detachment& d : c.detachments) {
            EXPECT_EQ(available_dispositions(c, std::vector<std::string>{d.name}).size(), d.three_dp ? 2u : 1u) << d.name;
        }
    }
}

TEST(R25_04_Detachments, TheUnitsAvailableToTheArmyFactionFollowTheDetachments) {
    // Reaper's Wager cannot include the Corsairs.
    const Catalogue& drukhari = catalogue("Xenos - Drukhari");
    const CatalogueDatasheet* skyreavers = find_offered(drukhari, "Corsair Skyreavers");
    ASSERT_NE(skyreavers, nullptr);
    const std::vector<std::string> wager{"Reaper's Wager"};
    EXPECT_FALSE(unit_availability_problem(drukhari, {}, *skyreavers).has_value());
    EXPECT_EQ(unit_availability_problem(drukhari, wager, *skyreavers).value_or(""),
              "25.04 (D-139): the Reaper's Wager detachment cannot include Corsair Skyreavers");
    EXPECT_TRUE(offers(available_units(drukhari, {}), "Corsair Skyreavers"));
    EXPECT_FALSE(offers(available_units(drukhari, wager), "Corsair Skyreavers"));
    // Devoted of Ynnead's Ynnari only with it.
    const Catalogue& craftworlds = catalogue("Xenos - Aeldari");
    const CatalogueDatasheet* yvraine = find_offered(craftworlds, "Yvraine");
    ASSERT_NE(yvraine, nullptr);
    EXPECT_EQ(unit_availability_problem(craftworlds, {}, *yvraine).value_or(""),
              "25.04 (D-139): Yvraine is available only with the Devoted of Ynnead detachment");
    EXPECT_FALSE(unit_availability_problem(craftworlds, std::vector<std::string>{"Devoted of Ynnead"}, *yvraine));
    EXPECT_FALSE(offers(available_units(craftworlds, {}), "Yvraine"));
    // A Legends entry is offered but never available.
    const auto legends = std::find_if(craftworlds.datasheets.begin(), craftworlds.datasheets.end(),
                                      [](const CatalogueDatasheet& d) { return d.excluded == "Legends"; });
    ASSERT_NE(legends, craftworlds.datasheets.end());
    EXPECT_TRUE(has(unit_availability_problem(craftworlds, {}, *legends).value_or(""), "excluded (Legends)"));
    // Imported datasheets (D-139's allies) are available: the Sisters' Imperial Knights and Agents.
    const Catalogue& sisters = catalogue("Imperium - Adepta Sororitas");
    const std::vector<const CatalogueDatasheet*> units = available_units(sisters, {});
    EXPECT_TRUE(offers(units, "Canoness"));
    EXPECT_TRUE(offers(units, "Callidus Assassin"));
    EXPECT_TRUE(offers(units, "Knight Destrier"));
}

TEST(R25_04_Detachments, ACategoryLimitPerBattleSizeAndDetachment) {
    const Catalogue& drukhari = catalogue("Xenos - Drukhari");
    const auto it = std::find_if(drukhari.category_limits.begin(), drukhari.category_limits.end(),
                                 [](const CategoryLimit& l) { return l.category == "Corsairs and Travelling Players"; });
    ASSERT_NE(it, drukhari.category_limits.end());
    EXPECT_EQ(it->per, LimitPer::Points);
    EXPECT_EQ(category_limit_cap(*it, BattleSize::Incursion, {}), 250);
    EXPECT_EQ(category_limit_cap(*it, BattleSize::StrikeForce, {}), 500);
    const std::vector<std::string> wager{"Reaper's Wager"};
    EXPECT_EQ(category_limit_cap(*it, BattleSize::StrikeForce, wager), std::nullopt);  // no cap with it
}

// ==== 25.04 Select Enhancements ====

TEST(R25_04_Enhancements, ADetachmentsEnhancements) {
    const Catalogue& sisters = catalogue("Imperium - Adepta Sororitas");
    const std::vector<const Enhancement*> martyrs = enhancements_of(sisters, "Hallowed Martyrs");
    ASSERT_FALSE(martyrs.empty());
    EXPECT_EQ(names(martyrs).front(), "Chaplet of Sacrifice");
    for (const Enhancement* e : martyrs) {
        EXPECT_NE(std::find(e->detachments.begin(), e->detachments.end(), "Hallowed Martyrs"), e->detachments.end());
    }
    const Enhancement* chaplet = find_enhancement(sisters, "Chaplet of Sacrifice");
    ASSERT_NE(chaplet, nullptr);
    EXPECT_EQ(chaplet->points, 25);
    EXPECT_EQ(chaplet->max, 1);
    EXPECT_FALSE(chaplet->upgrade);
    // Of two detachments, each once.
    const std::vector<std::string> two{"Hallowed Martyrs", "Penitent Host"};
    const std::vector<const Enhancement*> both = enhancements_of(sisters, two);
    EXPECT_EQ(both.size(), martyrs.size() + enhancements_of(sisters, "Penitent Host").size());
    EXPECT_TRUE(enhancements_of(sisters, std::vector<std::string>{}).empty());
    // Upgrades and uncosted entries are marked.
    const Enhancement* hagiomnifex = find_enhancement(sisters, "Hagiomnifex");
    ASSERT_NE(hagiomnifex, nullptr);
    EXPECT_TRUE(hagiomnifex->uncosted);
    std::size_t upgrades = 0;
    for (const Catalogue& c : catalogues()) {
        for (const Enhancement& e : c.enhancements) upgrades += e.upgrade ? 1 : 0;
    }
    EXPECT_EQ(upgrades, 173u);  // a shared detachment's Upgrade counts in each catalogue that offers it; M144 (D-146): +3 corrected
}

TEST(R25_04_Enhancements, AnEnhancementsRestrictionOnItsBearer) {
    // Keywords: "Canoness or Palatine model only".
    const Catalogue& sisters = catalogue("Imperium - Adepta Sororitas");
    const Enhancement* mantle = find_enhancement(sisters, "Mantle of Ophelia");
    ASSERT_NE(mantle, nullptr);
    const Datasheet canoness = sheet("data/units/imperium_adepta_sororitas/canoness.json");
    EXPECT_FALSE(enhancement_bearer_problem(*mantle, canoness, "Canoness").has_value());  // its name is a keyword
    const Datasheet arco = sheet("data/units/imperium_adepta_sororitas/arco_flagellants.json");
    EXPECT_EQ(enhancement_bearer_problem(*mantle, arco, "Arco-Flagellant").value_or(""),
              "25.04 (D-139): Mantle of Ophelia can be given only to (Canoness or Palatine); the Arco-Flagellant "
              "model of Arco-Flagellants is not");
    // A datasheet, and a model type: the same name in two detachments with different restrictions.
    const Catalogue& csm = catalogue("Chaos - Chaos Space Marines");
    const Datasheet apostle = sheet("data/units/chaos_chaos_space_marines/dark_apostle.json");
    const Datasheet lord = sheet("data/units/chaos_chaos_space_marines/chaos_lord.json");
    const Enhancement* amulet = find_enhancement(csm, "Amulet of Tainted Vigour");
    ASSERT_NE(amulet, nullptr);
    EXPECT_FALSE(enhancement_bearer_problem(*amulet, apostle, "Dark Apostle").has_value());
    EXPECT_FALSE(enhancement_bearer_problem(*amulet, apostle, "Dark Disciple").has_value());  // the datasheet's
    EXPECT_TRUE(enhancement_bearer_problem(*amulet, lord, "Chaos Lord").has_value());
    const Enhancement* thrusters = find_enhancement(csm, "Warp-fuelled Thrusters", "Dread Talons");
    ASSERT_NE(thrusters, nullptr);
    ASSERT_TRUE(thrusters->bearer.has_value());
    EXPECT_EQ(thrusters->bearer->kind, BearerCondition::Kind::Model);
    const Enhancement* hunt = find_enhancement(csm, "Warp-fuelled Thrusters", "Nightmare Hunt");
    ASSERT_NE(hunt, nullptr);
    EXPECT_NE(thrusters, hunt);
    EXPECT_EQ(hunt->bearer->kind, BearerCondition::Kind::Datasheet);
    const Datasheet jump = sheet("data/units/chaos_chaos_space_marines/chaos_lord_with_jump_pack.json");
    EXPECT_FALSE(enhancement_bearer_problem(*thrusters, jump, "Chaos Lord with Jump Pack").has_value());
    EXPECT_TRUE(enhancement_bearer_problem(*thrusters, lord, "Chaos Lord").has_value());
    EXPECT_EQ(find_enhancement(csm, "Warp-fuelled Thrusters", "Chaos Cult"), nullptr);
    // Without a restriction any model may bear it (25.04's own conditions are the list's: M139). Since M152 (D-154)
    // every enhancement has a bearer (Chaplet of Sacrifice's is Wahapedia's "ADEPTA SORORITAS model only"), so the
    // case without one is shown on a copy.
    const Enhancement* chaplet = find_enhancement(sisters, "Chaplet of Sacrifice");
    ASSERT_NE(chaplet, nullptr);
    ASSERT_TRUE(chaplet->bearer.has_value());
    EXPECT_EQ(chaplet->bearer->kind, BearerCondition::Kind::Keyword);
    EXPECT_FALSE(enhancement_bearer_problem(*chaplet, arco, "Arco-Flagellant").has_value());
    Enhancement unrestricted = *chaplet;
    unrestricted.bearer.reset();
    EXPECT_FALSE(enhancement_bearer_problem(unrestricted, arco, "Arco-Flagellant").has_value());
}

TEST(R25_04_Enhancements, EveryBearerConditionIsReadable) {
    // Every condition names a keyword, a datasheet or a model; a keyword is case-insensitive (02.05).
    const BearerFacts facts{"Canoness", "Canoness", {"CHARACTER", "Infantry"}};
    EXPECT_TRUE(bearer_allows({BearerCondition::Kind::Keyword, "character", {}}, facts));
    EXPECT_TRUE(bearer_allows({BearerCondition::Kind::Keyword, "CANONESS", {}}, facts));  // app 02.01.01
    EXPECT_FALSE(bearer_allows({BearerCondition::Kind::Keyword, "Vehicle", {}}, facts));
    EXPECT_FALSE(bearer_allows({BearerCondition::Kind::Datasheet, "canoness", {}}, facts));  // a name is exact
    std::size_t with_bearer = 0;
    for (const Catalogue& c : catalogues()) {
        for (const Enhancement& e : c.enhancements) with_bearer += e.bearer ? 1 : 0;
    }
    // M152 (D-154): every one, 116 corrected from Wahapedia's "X only" line; M185 (D-211): Pantheon of Woe's four
    // Necrodermal Bindings added from Wahapedia, each with its datasheet bearers
    EXPECT_EQ(with_bearer, 1173u);
}

// ==== 19.01: the pairings a selection adds (D-139 section 5) ====

TEST(R19_01_FormingAttachedUnits, AnEnhancementOrADetachmentReplacesALeadersList) {
    const Catalogue& csm = catalogue("Chaos - Chaos Space Marines");
    const Datasheet jump = sheet("data/units/chaos_chaos_space_marines/chaos_lord_with_jump_pack.json");
    EXPECT_EQ(jump.bodyguards, std::vector<std::string>{"Raptors"});
    const Enhancement* vulture = find_enhancement(csm, "Sorrowscent Vulture");
    ASSERT_NE(vulture, nullptr);
    const std::vector<std::string> hunt{"Nightmare Hunt"};
    EXPECT_EQ(bodyguards_with(csm, hunt, vulture, jump), (std::vector<std::string>{"Raptors", "Warp Talons"}));
    EXPECT_EQ(bodyguards_with(csm, hunt, nullptr, jump), std::vector<std::string>{"Raptors"});
    // Pactbound Zealots: "the same Mark of Chaos", unread before mustering: no bodyguard is known (D-139).
    const Datasheet abaddon = sheet("data/units/chaos_chaos_space_marines/abaddon_the_despoiler.json");
    EXPECT_FALSE(abaddon.bodyguards.empty());
    EXPECT_TRUE(bodyguards_with(csm, std::vector<std::string>{"Pactbound Zealots"}, nullptr, abaddon).empty());
    EXPECT_EQ(bodyguards_with(csm, {}, nullptr, abaddon), abaddon.bodyguards);
}

// ==== 25.04: the Warlord ====

TEST(R25_04_Warlord, MustCannotOrMay) {
    const Catalogue& sisters = catalogue("Imperium - Adepta Sororitas");
    EXPECT_EQ(warlord_rule(sisters, "data/units/imperium_adepta_sororitas/morvenn_vahl.json"), WarlordRule::Must);
    // An ally's Warlord entry is hidden by the Sisters.
    EXPECT_EQ(warlord_rule(sisters, "data/units/imperium_imperial_knights_library/knight_destrier.json"),
              WarlordRule::Cannot);
    EXPECT_EQ(warlord_rule(sisters, "data/units/imperium_adepta_sororitas/canoness.json"), WarlordRule::May);
    const Catalogue& csm = catalogue("Chaos - Chaos Space Marines");
    EXPECT_EQ(warlord_rule(csm, "data/units/chaos_chaos_space_marines/abaddon_the_despoiler.json"), WarlordRule::Must);
    // An old flat path of the eleven reads as its new one (D-137).
    EXPECT_EQ(warlord_rule(csm, "data/units/chaos_lord.json"), warlord_rule(csm, "data/units/chaos_chaos_space_marines/chaos_lord.json"));
    EXPECT_EQ(warlord_rule_name(WarlordRule::Must), "must");
    std::size_t must = 0;
    for (const Catalogue& c : catalogues()) {
        for (const WarlordEntry& w : c.warlord) must += w.rule == WarlordRule::Must ? 1 : 0;
    }
    EXPECT_EQ(must, 17u);  // D-139 section 7
}

// ==== 18.01: real transports, beside M111's stand-ins ====

namespace {

constexpr UnitId kRhino{1};
constexpr UnitId kPassengers{2};

DatasheetResolver resolver() {
    return [](const std::string& f) { return load_datasheet(repo_root() / f); };
}

// A scenario entry for the datasheet's default unit (D-079), with its points.
Json default_entry(const std::string& path) {
    const Datasheet d = sheet(path);
    if (const std::optional<ArmyUnit> u = default_unit(d, path)) {
        return Json{{"unit_file", path}, {"points", unit_points(d, *u, 0)}, {"models", u->models}};
    }
    // No pickable default loadout (a refused weapon option): the unit's minimum size with the default weapons, each
    // model type's minimum first, then the first types with room.
    std::vector<int> counts;
    int total = 0;
    for (const ModelTypeSheet& m : d.model_types) {
        counts.push_back(m.min);
        total += m.min;
    }
    for (std::size_t i = 0; i < counts.size() && total < d.min_models; ++i) {
        const int add = std::min(d.model_types[i].max - counts[i], d.min_models - total);
        counts[i] += add;
        total += add;
    }
    Json models = Json::array();
    for (std::size_t i = 0; i < counts.size(); ++i) {
        const ModelTypeSheet& m = d.model_types[i];
        if (counts[i] > 0) models.push_back({{"type", m.name}, {"count", counts[i]}, {"weapons", m.default_weapons}});
    }
    return Json{{"unit_file", path}, {"models", models}};
}

// M111's fixture with its stand-in TRANSPORT replaced by a real datasheet, and the embarked unit by `passengers`.
Json real_fixture(const std::string& transport, const std::string& passengers) {
    Json j = read_json_file(repo_root() / "tests/data/scenarios/m111_transports_44x30.json");
    Json t = default_entry(transport);
    t["formation"] = j["sides"]["A"]["units"][0]["formation"];
    j["sides"]["A"]["units"][0] = t;
    Json p = default_entry(passengers);
    p["embarked_in"] = 0;
    j["sides"]["A"]["units"][1] = p;
    return j;
}

std::string load_problem(const Json& j) {
    try {
        (void)build_game_state(j, resolver());
    } catch (const DataError& e) {
        return e.what();
    }
    return "";
}

constexpr const char* kRhinoFile = "data/units/imperium_space_marines/rhino.json";
constexpr const char* kIntercessors = "data/units/imperium_space_marines/intercessor_squad.json";

}  // namespace

TEST(R18_01_TransportCapacity, ARealRhinoCarriesItsCapacity) {
    const Datasheet rhino = sheet(kRhinoFile);
    ASSERT_TRUE(rhino.transport.has_value());
    EXPECT_EQ(rhino.transport->capacity, 12);
    EXPECT_EQ(rhino.transport->keywords, (std::vector<std::string>{"Adeptus Astartes", "Infantry"}));
    EXPECT_EQ(rhino.transport->excluded_keywords, (std::vector<std::string>{"Jump Pack", "Gravis", "Terminator"}));
    EXPECT_FALSE(rhino.transport_text.has_value());
    const GameState gs = build_game_state(real_fixture(kRhinoFile, kIntercessors), resolver());
    const Unit* t = gs.find_unit(kRhino);
    ASSERT_NE(t, nullptr);
    EXPECT_EQ(t->name, "Rhino");
    ASSERT_TRUE(t->transport.has_value());
    EXPECT_EQ(firing_deck_x(*t), 2);
    ASSERT_NE(find_embarked(gs, kPassengers), nullptr);
    EXPECT_EQ(spaces_used(gs, kRhino), 5);
    // GRAVIS models can't embark within it; Termagants aren't ADEPTUS ASTARTES.
    const std::string gravis =
        load_problem(real_fixture(kRhinoFile, "data/units/imperium_space_marines/heavy_intercessor_squad.json"));
    EXPECT_TRUE(has(gravis, "is not eligible to embark within unit 1")) << gravis;
    const std::string gants = load_problem(real_fixture(kRhinoFile, "data/units/tyranids/termagants.json"));
    EXPECT_TRUE(has(gants, "is not eligible to embark within unit 1")) << gants;
}

TEST(R18_01_TransportCapacity, ARealRepulsorGivesGravisModelsTwoSpaces) {
    const GameState gs = build_game_state(real_fixture("data/units/imperium_space_marines/repulsor.json",
                                                       "data/units/imperium_space_marines/heavy_intercessor_squad.json"),
                                          resolver());
    const Unit* t = gs.find_unit(kRhino);
    ASSERT_NE(t, nullptr);
    ASSERT_TRUE(t->transport.has_value());
    EXPECT_EQ(t->transport->capacity, 14);
    const EmbarkedUnit* e = find_embarked(gs, kPassengers);
    ASSERT_NE(e, nullptr);
    EXPECT_EQ(unit_spaces(*t->transport, e->unit), 2 * static_cast<int>(e->unit.models.size()));
    EXPECT_EQ(spaces_used(gs, kRhino), 2 * static_cast<int>(e->unit.models.size()));
}

TEST(R18_01_TransportCapacity, ATransportTextIsShownButIsNoCapacity) {
    // A capacity the block can't hold (D-139 section 6: the Tidewall Shieldline's, which doesn't load), on the Sororitas
    // Rhino: its text alone, as its file had it until M213 (D-243).
    const std::string file = "data/units/imperium_adepta_sororitas/sororitas_rhino.json";
    Json text_only = read_json_file(repo_root() / file);
    text_only["transport_text"] = text_only.at("transport").at("text");
    text_only.erase("transport");
    const Datasheet rhino = parse_datasheet(text_only);
    EXPECT_FALSE(rhino.transport.has_value());
    ASSERT_TRUE(rhino.transport_text.has_value());
    EXPECT_TRUE(has(*rhino.transport_text, "transport capacity of 12")) << *rhino.transport_text;
    std::string problem;
    try {
        (void)build_game_state(real_fixture(file, "data/units/imperium_adepta_sororitas/battle_sisters_squad.json"),
                               [&](const std::string& path) { return path == file ? rhino : resolver()(path); });
    } catch (const DataError& e) {
        problem = e.what();
    }
    EXPECT_TRUE(has(problem, "transport capacity is not in its datasheet")) << problem;
    // Both keys at once are refused.
    Json j = read_json_file(repo_root() / kRhinoFile);
    j["transport_text"] = "This model has a transport capacity of 12 ADEPTUS ASTARTES INFANTRY models.";
    EXPECT_THROW((void)parse_datasheet(j), DataError);
}

TEST(R18_04_DisembarkMove, FromARealRhinoAsFromTheStandIn) {
    GameState gs = build_game_state(real_fixture(kRhinoFile, kIntercessors), resolver());
    (void)start_game(gs);
    const auto at_move_units = [](const GameState& s) {
        return s.flow.battle_round == 1 && s.flow.stage == Stage::MoveUnits && s.pending && s.pending->side == Side::A &&
               std::holds_alternative<decision::MoveUnits>(s.pending->kind);
    };
    for (int i = 0; i < 4000 && gs.pending && !at_move_units(gs); ++i) {
        (void)apply_action_paced(gs, decider(gs), neutral_action(gs));
    }
    ASSERT_TRUE(at_move_units(gs));
    ASSERT_TRUE(validate_action(gs, Side::A, action::StartDisembark{kPassengers, DisembarkMode::Tactical}).ok());
    (void)apply_action(gs, Side::A, action::StartDisembark{kPassengers, DisembarkMode::Tactical});
    ASSERT_EQ(gs.pending, (PendingDecision{Side::A, decision::DisembarkSetUp{kPassengers}}));
    const std::vector<GameAction> legal = legal_actions(gs, Side::A);
    ASSERT_FALSE(legal.empty());
    const auto* proposal = std::get_if<action::DeployUnit>(&legal[0]);
    ASSERT_NE(proposal, nullptr);
    ASSERT_TRUE(validate_action(gs, Side::A, *proposal).ok());
    const auto events = apply_action(gs, Side::A, *proposal);
    EXPECT_EQ(events_of<event::UnitDisembarked>(events).size(), 1u);
    EXPECT_NE(gs.find_unit(kPassengers), nullptr);
    EXPECT_EQ(find_embarked(gs, kPassengers), nullptr);
    EXPECT_EQ(spaces_used(gs, kRhino), 0);
}
