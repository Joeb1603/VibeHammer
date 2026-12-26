// M152 (D-154): muster rules. The allies rules typed from Wahapedia (Titanic Support, Freeblades, Dreadblades, and
// Titanicus Traitoris's swap) checked by army_problems and respected by random rosters; BSData's 101 category limits
// that depend on the army's units read from its conditions (none unknown); the 116 enhancements without a bearer
// corrected from Wahapedia's "X only" line.

#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/faction_index.hpp"
#include "core/data/load_error.hpp"
#include "core/data/muster.hpp"
#include "core/data/random_roster.hpp"
#include "core/data/scenario_loader.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::repo_root;
using Json = nlohmann::json;

namespace {

struct Factions {
    std::vector<Faction> all;
    DatasheetResolver resolve;
};

const Factions& factions() {
    static const Factions f = [] {
        Factions out;
        const auto root = repo_root();
        out.resolve = caching_datasheet_resolver(root);
        out.all = catalogue_factions(root, faction_index(root, load_factions(root)));
        return out;
    }();
    return f;
}

const Faction& faction(const std::string& id) {
    const Faction* f = find_faction(factions().all, id);
    if (f == nullptr) throw DataError("no faction " + id);
    return *f;
}

Datasheet sheet(const std::string& path) { return factions().resolve(path); }

std::string all(const std::vector<ArmyProblem>& problems) {
    std::string out;
    for (const ArmyProblem& p : problems) {
        out += (p.unit ? "[" + std::to_string(*p.unit) + "] " : std::string("[army] ")) + p.reason + "\n";
    }
    return out;
}

std::vector<ArmyProblem> with(const std::vector<ArmyProblem>& problems, const std::string& part) {
    std::vector<ArmyProblem> out;
    for (const ArmyProblem& p : problems) {
        if (p.reason.find(part) != std::string::npos) out.push_back(p);
    }
    return out;
}

std::string path_of(const Catalogue& c, const std::string& name) {
    const CatalogueDatasheet* d = find_offered(c, name);
    if (d == nullptr || !d->path) throw DataError("no " + name + " in " + c.name);
    return *d->path;
}

ArmyUnit unit_of(const Catalogue& c, const std::string& name) {
    const std::string path = path_of(c, name);
    const std::optional<ArmyUnit> u = default_unit(sheet(path), path);
    if (!u) throw DataError("no default unit for " + name);
    return *u;
}

// A unit of the datasheet's least models with no weapons recorded: for a datasheet without list data (BSData gives the
// Armigers and War Dogs none), whose other problems these tests leave aside.
ArmyUnit bare_unit(const Catalogue& c, const std::string& name) {
    const std::string path = path_of(c, name);
    ArmyUnit u{path, {}, std::nullopt, false, std::nullopt, std::nullopt};
    for (const ModelTypeSheet& m : sheet(path).model_types) {
        if (m.min > 0) u.models.push_back(ArmyModelGroup{m.name, m.min, {}});
    }
    return u;
}

// A Strike Force roster of the faction: its army faction, one detachment and that detachment's first disposition, and
// the named CHARACTER as the Warlord's unit (unit 0).
ArmyList base_roster(const std::string& id, const std::string& detachment, const std::string& warlord) {
    const Catalogue& c = *faction(id).loaded.data;
    ArmyList l{"M152", id, {}, BattleSize::StrikeForce, std::nullopt};
    l.units.push_back(unit_of(c, warlord));
    const std::vector<std::string> dets{detachment};
    l.roster = ArmyRoster{army_faction_keywords(c).front(), dets,
                          available_dispositions(c, std::span<const std::string>(dets)).front(),
                          ArmyWarlord{0, l.units[0].models.front().type}};
    return l;
}

std::vector<ArmyProblem> problems(const ArmyList& l) {
    return army_problems(l, faction(l.faction), factions().resolve, 5000);  // points apart
}

ArmyList space_marines() {
    return base_roster("imperium_space_marines", "Gladius Task Force", "Captain in Terminator Armour");
}

const MusterRule* rule_named(const Catalogue& c, const std::string& name) {
    for (const MusterRule* r : ally_rules(c)) {
        if (r->rule == name) return r;
    }
    return nullptr;
}

int models_of(const ArmyUnit& u) {
    int n = 0;
    for (const ArmyModelGroup& g : u.models) n += g.count;
    return n;
}

}  // namespace

// ==== 25.04 (D-154): the allies rules, typed ====

TEST(R25_04_AlliesRules, TypedFromWahapediaWithTheirSources) {
    const Catalogue& sm = *faction("imperium_space_marines").loaded.data;
    const MusterRule* titanic = rule_named(sm, "Titanic Support");
    ASSERT_NE(titanic, nullptr);
    EXPECT_EQ(titanic->source->source, "wahapedia:000008534");
    EXPECT_EQ(titanic->allies->faction, "Adeptus Titanicus");
    EXPECT_EQ(titanic->allies->every_model, "Imperium");
    ASSERT_EQ(titanic->allies->options.size(), 1u);
    EXPECT_TRUE(titanic->allies->options[0].keywords.empty());
    EXPECT_EQ(titanic->allies->options[0].models, 1);
    EXPECT_FALSE(titanic->swap.has_value());
    const MusterRule* free = rule_named(sm, "Freeblades");
    ASSERT_NE(free, nullptr);
    EXPECT_EQ(free->source->source, "wahapedia:000008461");
    EXPECT_EQ(free->allies->faction, "Imperial Knights");
    ASSERT_EQ(free->allies->options.size(), 2u);
    EXPECT_EQ(free->allies->options[0].keywords, std::vector<std::string>{"Titanic"});
    EXPECT_EQ(free->allies->options[0].models, 1);
    EXPECT_EQ(free->allies->options[1].keywords, std::vector<std::string>{"Armiger"});
    EXPECT_EQ(free->allies->options[1].models, 3);
    EXPECT_TRUE(free->allies->not_warlord);
    EXPECT_TRUE(free->allies->no_enhancements);
    // An allies rule is never the army's muster rule, nor gives an army faction keyword.
    EXPECT_EQ(muster_rule(sm, ""), nullptr);
    EXPECT_EQ(muster_rule(sm, "Imperial Knights"), nullptr);
    for (const std::string& k : army_faction_keywords(sm)) {
        EXPECT_NE(k, "Imperial Knights");
        EXPECT_NE(k, "");
    }
    // Every faction's: Titanic Support where Titans are offered, Freeblades in Imperium armies but the Knights',
    // Dreadblades in Chaos armies but the Knights'.
    std::map<std::string, int> count;
    for (const Faction& f : factions().all) {
        for (const MusterRule* r : ally_rules(*f.loaded.data)) ++count[r->rule];
    }
    EXPECT_EQ(count["Titanic Support"], 26);
    EXPECT_EQ(count["Freeblades"], 19);
    EXPECT_EQ(count["Dreadblades"], 7);
}

TEST(R25_04_TitanicSupport, OneTitanInAnArmyWhoseEveryModelIsImperium) {
    const Catalogue& c = *faction("imperium_space_marines").loaded.data;
    ArmyList l = space_marines();
    l.units.push_back(unit_of(c, "Chaplain"));
    l.units.push_back(unit_of(c, "Warhound Titan"));
    // The link gives the Titan its keywords: ADEPTUS TITANICUS and IMPERIUM (its file has neither).
    const std::vector<std::string> kws = offered_keywords(c, path_of(c, "Warhound Titan"), sheet(path_of(c, "Warhound Titan")));
    EXPECT_NE(std::find(kws.begin(), kws.end(), "Imperium"), kws.end());
    EXPECT_NE(std::find(kws.begin(), kws.end(), "Adeptus Titanicus"), kws.end());
    std::vector<ArmyProblem> p = problems(l);
    EXPECT_TRUE(p.empty()) << all(p);
    // A second Titan: "you can include 1 ADEPTUS TITANICUS model".
    l.units.push_back(unit_of(c, "Warhound Titan"));
    p = problems(l);
    const std::vector<ArmyProblem> second = with(p, "25.04 (D-154): Titanic Support");
    ASSERT_EQ(second.size(), 1u) << all(p);
    EXPECT_EQ(second[0].unit, 3u);
    EXPECT_EQ(second[0].reason, "25.04 (D-154): Titanic Support: an army can include 1 Adeptus Titanicus model; it has 2 "
                                "Adeptus Titanicus models (Warhound Titan)");
}

TEST(R25_04_TitanicSupport, ATitanInAnArmyWithAModelWithoutImperiumIsRefused) {
    const Catalogue& c = *faction("imperium_space_marines").loaded.data;
    ArmyList l = space_marines();
    // A unit without the IMPERIUM keyword: a test-only stand-in (no Imperium catalogue offers a loadable one; its own
    // problem, a datasheet the catalogue doesn't offer, aside).
    const std::string stand_in = "tests/data/units/m111_stand_in_transport.json";
    l.units.push_back(*default_unit(sheet(stand_in), stand_in));
    std::vector<ArmyProblem> p = problems(l);
    EXPECT_TRUE(with(p, "D-154").empty()) << all(p);  // no ally: the condition is not needed
    l.units.push_back(unit_of(c, "Warhound Titan"));
    p = problems(l);
    const std::vector<ArmyProblem> every = with(p, "every model in it has the Imperium keyword");
    ASSERT_EQ(every.size(), 1u) << all(p);
    EXPECT_EQ(every[0].unit, 1u);
    EXPECT_EQ(every[0].reason, "25.04 (D-154): Titanic Support: an army can include Adeptus Titanicus models only if "
                               "every model in it has the Imperium keyword; Stand-in Transport does not");
}

TEST(R25_04_Freeblades, EitherOneTitanicKnightOrUpToThreeArmigers) {
    const Catalogue& c = *faction("imperium_space_marines").loaded.data;
    ArmyList l = space_marines();
    l.units.push_back(unit_of(c, "Knight Paladin"));
    std::vector<ArmyProblem> p = problems(l);
    EXPECT_TRUE(p.empty()) << all(p);
    // Over the cap: a second TITANIC Knight.
    l.units.push_back(unit_of(c, "Knight Paladin"));
    p = problems(l);
    ASSERT_EQ(with(p, "25.04 (D-154): Freeblades").size(), 1u) << all(p);
    EXPECT_EQ(with(p, "25.04 (D-154): Freeblades")[0].reason,
              "25.04 (D-154): Freeblades: an army can include either 1 Titanic Imperial Knights model or 3 Armiger "
              "Imperial Knights models; it has 2 Imperial Knights models (Knight Paladin)");
    // BSData's own cap on the faction's units, read from its conditions, says so too.
    EXPECT_EQ(with(p, "the army's 'Faction: Imperial Knights' units number 2, more than the Strike Force limit of 1 with "
                      "the army's other units").size(),
              1u)
        << all(p);
    // Armigers (no list data in BSData: their own problems aside): up to three models, not with a TITANIC Knight.
    l = space_marines();
    int armigers = 0;
    while (armigers < 3) {
        l.units.push_back(bare_unit(c, "Armiger Warglaive"));
        armigers += models_of(l.units.back());
    }
    p = problems(l);
    EXPECT_TRUE(with(p, "D-154").empty()) << all(p);
    l.units.push_back(bare_unit(c, "Armiger Helverin"));
    EXPECT_FALSE(with(problems(l), "25.04 (D-154): Freeblades").empty()) << all(problems(l));
    l = space_marines();
    l.units.push_back(bare_unit(c, "Armiger Warglaive"));
    l.units.push_back(unit_of(c, "Knight Paladin"));
    p = problems(l);
    EXPECT_EQ(with(p, "25.04 (D-154): Freeblades").size(), 1u) << all(p);
    EXPECT_EQ(with(p, "the army's 'Faction: Imperial Knights' units number 2, more than the Strike Force limit of 0").size(),
              1u)
        << all(p);
}

TEST(R25_04_Freeblades, NotTheWarlordAndNoEnhancement) {
    const Catalogue& c = *faction("imperium_space_marines").loaded.data;
    ArmyList l = space_marines();
    l.units.push_back(unit_of(c, "Knight Paladin"));
    l.roster->warlord = ArmyWarlord{1, l.units[1].models.front().type};
    std::vector<ArmyProblem> p = problems(l);
    EXPECT_EQ(with(p, "Freeblades: none of the Imperial Knights models it allows can be your WARLORD (Knight Paladin)").size(),
              1u)
        << all(p);
    l = space_marines();
    l.units.push_back(unit_of(c, "Knight Paladin"));
    l.units[1].enhancement = ArmyEnhancement{"Artificer Armour", "Gladius Task Force", std::nullopt};
    p = problems(l);
    EXPECT_EQ(with(p, "Freeblades: the Imperial Knights models it allows cannot be given enhancements (Knight Paladin)")
                  .size(),
              1u)
        << all(p);
}

TEST(R25_04_Dreadblades, ChaosArmiesTakeWarDogsAndTraitorTitans) {
    const Catalogue& c = *faction("chaos_space_marines").loaded.data;
    ArmyList l = base_roster("chaos_space_marines", "Pactbound Zealots", "Chaos Lord");
    int dogs = 0;
    while (dogs < 3) {
        l.units.push_back(bare_unit(c, "War Dog Brigand"));  // no list data in BSData: its own problems aside
        dogs += models_of(l.units.back());
    }
    std::vector<ArmyProblem> p = problems(l);
    EXPECT_TRUE(with(p, "D-154").empty()) << all(p);
    l.units.push_back(bare_unit(c, "War Dog Huntsman"));
    p = problems(l);
    EXPECT_EQ(with(p, "25.04 (D-154): Dreadblades: an army can include either 1 Titanic Chaos Knights model or 3 War "
                      "Dog Chaos Knights models").size(),
              1u)
        << all(p);
    // Titanicus Traitoris: Titanic Support with IMPERIUM read as CHAOS and ADEPTUS TITANICUS as TITANICUS TRAITORIS.
    const MusterRule* titanic = rule_named(c, "Titanic Support");
    ASSERT_NE(titanic, nullptr);
    ASSERT_TRUE(titanic->swap.has_value());
    EXPECT_EQ(titanic->swap->rule, "Titanicus Traitoris");
    EXPECT_EQ(titanic->swap->source, "wahapedia:000008535");
    EXPECT_EQ(titanic->allies->faction, "Titanicus Traitoris");
    EXPECT_EQ(titanic->allies->every_model, "Chaos");
    l = base_roster("chaos_space_marines", "Pactbound Zealots", "Chaos Lord");
    l.units.front().mark = "KHORNE";  // M162 (D-168): Pactbound Zealots' Marks of Chaos (the Titan is no HERETIC ASTARTES)
    l.units.push_back(unit_of(c, "Warhound Titan"));
    const std::vector<std::string> kws = offered_keywords(c, path_of(c, "Warhound Titan"), sheet(path_of(c, "Warhound Titan")));
    EXPECT_NE(std::find(kws.begin(), kws.end(), "Chaos"), kws.end());
    EXPECT_NE(std::find(kws.begin(), kws.end(), "Titanicus Traitoris"), kws.end());
    p = problems(l);
    EXPECT_TRUE(p.empty()) << all(p);
    l.units.push_back(unit_of(c, "Warhound Titan"));
    p = problems(l);
    EXPECT_EQ(with(p, "25.04 (D-154): Titanic Support (Titanicus Traitoris): an army can include 1 Titanicus Traitoris "
                      "model; it has 2").size(),
              1u)
        << all(p);
}

TEST(R25_04_Dreadblades, ATraitorisArmyIsChaosSoItTakesWarDogs) {
    // A Titanicus Traitoris army (Towering Example): its Titans have the CHAOS keyword from the catalogue's link, so
    // Dreadblades' condition holds.
    const Catalogue& c = *faction("chaos_titanicus_traitoris").loaded.data;
    ArmyList l{"M152", "chaos_titanicus_traitoris", {}, BattleSize::StrikeForce, std::nullopt};
    l.units.push_back(unit_of(c, "Warhound Titan"));
    l.roster = ArmyRoster{"Titanicus Traitoris", {}, ForceDisposition::TakeAndHold,
                          ArmyWarlord{0, l.units[0].models.front().type}};
    l.units.push_back(bare_unit(c, "War Dog Brigand"));
    std::vector<ArmyProblem> p = problems(l);
    EXPECT_TRUE(with(p, "D-154").empty()) << all(p);
    const std::vector<std::string> kws = offered_keywords(c, path_of(c, "Warhound Titan"), sheet(path_of(c, "Warhound Titan")));
    EXPECT_NE(std::find(kws.begin(), kws.end(), "Chaos"), kws.end());
    // Two TITANIC Chaos Knights are more than Dreadblades allows.
    l.units.back() = unit_of(c, "Knight Tyrant");
    l.units.push_back(unit_of(c, "Knight Tyrant"));
    p = problems(l);
    EXPECT_EQ(with(p, "25.04 (D-154): Dreadblades").size(), 1u) << all(p);
}

// ==== 25.04 (D-154): BSData's category limits on the army's units ====

TEST(D154_ConditionalLimits, NoneUnknownTheHundredAndOneRead) {
    // Before M152 101 limits were unknown (D-146: "legality unverified"); BSData's conditions read, none is.
    std::size_t unknown = 0;
    std::size_t conditional = 0;
    for (const Faction& f : factions().all) {
        for (const CategoryLimit& limit : f.loaded.data->category_limits) {
            unknown += limit.unknown ? 1 : 0;
            conditional += limit.conditional ? 1 : 0;
        }
    }
    EXPECT_EQ(unknown, 0u);
    EXPECT_EQ(conditional, 101u);
}

TEST(D154_ConditionalLimits, StepsOnTheArmysUnits) {
    const Catalogue& c = *faction("imperium_space_marines").loaded.data;
    const CategoryLimit* knights = nullptr;
    const CategoryLimit* agents = nullptr;
    for (const CategoryLimit& limit : c.category_limits) {
        if (limit.category == "Faction: Imperial Knights") knights = &limit;
        if (limit.category == "Assigned Agents - Character") agents = &limit;
    }
    ASSERT_NE(knights, nullptr);
    ASSERT_NE(agents, nullptr);
    const std::vector<std::string> none;
    const auto cap = [&](const CategoryLimit& limit, BattleSize size, std::vector<std::string> army) {
        return category_limit_cap(limit, size, none, army);
    };
    // No Knight: no cap (BSData's -1); a TITANIC Knight alone: 1; Armigers alone: 3; both: 0.
    EXPECT_EQ(cap(*knights, BattleSize::StrikeForce, {"Captain"}), std::nullopt);
    EXPECT_EQ(cap(*knights, BattleSize::StrikeForce, {"Captain", "Knight Paladin"}), 1);
    EXPECT_EQ(cap(*knights, BattleSize::StrikeForce, {"Armiger Warglaive"}), 3);
    EXPECT_EQ(cap(*knights, BattleSize::StrikeForce, {"Armiger Warglaive", "Knight Paladin"}), 0);
    // Assigned Agents' CHARACTER units: 1 at Incursion, 2 at Strike Force (the game system's battle sizes).
    EXPECT_EQ(cap(*agents, BattleSize::Incursion, {"Captain"}), 1);
    EXPECT_EQ(cap(*agents, BattleSize::StrikeForce, {"Captain"}), 2);
    // The plain form has no cap for a conditional limit (its "incursion" and "strike_force" are null).
    EXPECT_EQ(category_limit_cap(*knights, BattleSize::StrikeForce, none), std::nullopt);
    // A repeat: once per `every` units counted, `times` each, rounded down unless round_up.
    CategoryLimit r;
    r.conditional = ConditionalCap{{{CapStep::Op::Set, 1, std::nullopt, std::nullopt},
                                    {CapStep::Op::Increment, 1, std::nullopt, CapRepeat{{"Termagants"}, 2, 1, false}}},
                                   {{CapStep::Op::Set, 1, std::nullopt, std::nullopt},
                                    {CapStep::Op::Increment, 2, std::nullopt, CapRepeat{{"Termagants"}, 2, 1, true}}}};
    const std::vector<std::string> three{"Termagants", "Termagants", "Termagants"};
    EXPECT_EQ(category_limit_cap(r, BattleSize::Incursion, none, three), 2);
    EXPECT_EQ(category_limit_cap(r, BattleSize::StrikeForce, none, three), 5);
}

TEST(D154_ConditionalLimits, TheFileIsWrittenBackExactly) {
    const auto root = repo_root();
    for (const std::string& file : catalogue_files(root)) {
        std::ifstream in(root / file);
        const Json j = Json::parse(in);
        const Catalogue c = parse_catalogue(j, file);
        Json back;
        to_json(back, c);
        EXPECT_EQ(back, j) << file;
    }
    // A malformed condition is refused.
    Json bad = Json::parse(R"({"category": "X", "per": "units", "incursion": null, "strike_force": null,
        "conditional": {"incursion": [{"set": 1}], "strike_force": [{"increment": 1}]}, "datasheets": [], "imported": 0})");
    Json cat = Json::parse(std::ifstream(root / "data/catalogues/imperium_space_marines.json"));
    cat["category_limits"] = Json::array({bad});
    EXPECT_THROW((void)parse_catalogue(cat, "bad"), DataError);
    bad["conditional"]["strike_force"] = Json::array({Json{{"set", 1}}, Json{{"set", 0}, {"if", {{"count", Json::array()}}}}});
    cat["category_limits"] = Json::array({bad});
    EXPECT_THROW((void)parse_catalogue(cat, "bad"), DataError);
}

// ==== D-154: the enhancements' bearers corrected from Wahapedia ====

TEST(D154_Corrections, EveryBearerlessEnhancementIsCorrectedFromItsXOnlyLine) {
    const auto root = repo_root();
    const Json table = Json::parse(std::ifstream(root / "tools/bsdata_corrections.json"));
    std::map<std::string, Json> bearers;  // by BSData id
    std::size_t replaced = 0;
    for (const Json& c : table.at("corrections")) {
        if (c.at("kind") != "enhancement_bearer") continue;
        if (!c.at("expect").is_null()) {  // D-251: a wrong bearer corrected, not a missing one (D251_Corrections)
            ++replaced;
            continue;
        }
        ASSERT_EQ(c.at("sources").size(), 1u);
        EXPECT_EQ(c.at("sources")[0].get<std::string>().rfind("docs/wahapedia/Enhancements.csv: ", 0), 0u);
        EXPECT_NE(c.at("sources")[0].get<std::string>().find(" only.\""), std::string::npos) << c.at("entry");
        bearers.emplace(c.at("id").get<std::string>(), c.at("value"));
    }
    EXPECT_EQ(bearers.size(), 116u);
    EXPECT_EQ(replaced, 2u);  // M221 (D-251): Cruel Lashmaster and Iconoclast Idol
    std::size_t seen = 0;
    std::size_t without = 0;
    for (const Faction& f : factions().all) {
        for (const Enhancement& e : f.loaded.data->enhancements) {
            if (!e.bearer) {
                ++without;
                continue;
            }
            const auto it = bearers.find(e.id);
            if (it == bearers.end()) continue;
            ++seen;
            Json ours;
            to_json(ours, *e.bearer);
            EXPECT_EQ(ours, it->second) << e.name;
        }
    }
    EXPECT_EQ(without, 0u);
    EXPECT_GE(seen, 116u);
    // The report applies every one (a stale one would be reported and not applied: D105_FetchTool's tests).
    const Json report = Json::parse(std::ifstream(root / "docs/dev/coverage/roster_data.json"));
    std::size_t applied = 0;
    for (const Json& c : report.at("corrections")) {
        if (c.at("kind") == "enhancement_bearer") applied += c.at("status") == "applied" ? 1 : 0;
    }
    EXPECT_EQ(applied, 116u + replaced);
}

TEST(D154_Corrections, TheFourCloseNamesAreCorrected) {
    // D-139's close names: Wahapedia's The Sixty-sixth Seal, Trivärg Cyber Implant, Phasal Subjugator (Aura) and
    // Relocational Optimiser are BSData's Sixty-sixth Seal, Trivârg Cyber Implant, Phasal Subjugator and Prelocational
    // Optimiser.
    const std::map<std::string, std::pair<std::string, std::string>> close{
        {"Sixty-sixth Seal", {"imperium_grey_knights", "Grey Knights"}},
        {"Trivârg Cyber Implant", {"leagues_of_votann", "Leagues of Votann"}},
        {"Phasal Subjugator", {"necrons", "Necrons"}},
        {"Prelocational Optimiser", {"necrons", "Necrons"}}};
    for (const auto& [name, where] : close) {
        const Enhancement* e = find_enhancement(*faction(where.first).loaded.data, name);
        ASSERT_NE(e, nullptr) << name;
        ASSERT_TRUE(e->bearer.has_value()) << name;
        EXPECT_EQ(e->bearer->kind, BearerCondition::Kind::Keyword) << name;
        EXPECT_EQ(e->bearer->name, where.second) << name;
    }
}

TEST(D154_Corrections, SanctifiedInSlaughterCannotGoOnAWarhound) {
    // "TERMINATOR SQUAD unit only." (an Upgrade of World Eaters' Butchers of Khorne).
    const Catalogue& c = *faction("chaos_world_eaters").loaded.data;
    const Enhancement* e = find_enhancement(c, "Sanctified in Slaughter", "Butchers of Khorne");
    ASSERT_NE(e, nullptr);
    EXPECT_TRUE(e->upgrade);
    const Datasheet warhound = sheet(path_of(c, "Warhound Titan"));
    const std::optional<std::string> p = enhancement_bearer_problem(*e, warhound, warhound.model_types.front().name);
    ASSERT_TRUE(p.has_value());
    EXPECT_NE(p->find("Terminator Squad"), std::string::npos) << *p;
    const Datasheet terminators = sheet("data/units/chaos_world_eaters/chaos_terminators.json");
    EXPECT_FALSE(enhancement_bearer_problem(*e, terminators, terminators.model_types.front().name)) << *p;
    // In a roster: the Warhound (a Titanic Support ally of a World Eaters army) is refused it.
    ArmyList l{"M152", "chaos_world_eaters", {}, BattleSize::StrikeForce, std::nullopt};
    const CatalogueDatasheet* lord = nullptr;
    for (const std::string& name : {"Lord Invocatus", "World Eaters Lord on Juggernaut", "Master of Executions"}) {
        if (lord == nullptr) lord = find_offered(c, name);
    }
    ASSERT_NE(lord, nullptr);
    l.units.push_back(unit_of(c, lord->name));
    l.units.push_back(unit_of(c, "Warhound Titan"));
    l.units[1].enhancement = ArmyEnhancement{"Sanctified in Slaughter", "Butchers of Khorne", std::nullopt};
    l.roster = ArmyRoster{"World Eaters", {"Butchers of Khorne"}, ForceDisposition::TakeAndHold,
                          ArmyWarlord{0, l.units[0].models.front().type}};
    const std::vector<ArmyProblem> pr = problems(l);
    EXPECT_FALSE(with(pr, "Sanctified in Slaughter").empty()) << all(pr);
}

// ==== D-154: random rosters respect the new rules ====

TEST(D154_RandomRosters, EveryFactionsRosterIsLegal) {
    std::size_t drawn = 0;
    for (const Faction& f : factions().all) {
        if (unmusterable_reason(f)) continue;
        for (const auto& [size, seed] : {std::pair<BattleSize, std::uint64_t>{BattleSize::StrikeForce, 1},
                                         {BattleSize::StrikeForce, 7},
                                         {BattleSize::Incursion, 3}}) {
            if (undrawable_reason(f, factions().resolve, size)) continue;
            {
                SCOPED_TRACE(f.id + " seed " + std::to_string(seed));
                const ArmyList l = random_roster_army(f, factions().resolve, seed, size);
                const std::vector<ArmyProblem> p = army_problems(l, f, factions().resolve);
                EXPECT_TRUE(p.empty()) << all(p);
                EXPECT_TRUE(unverified_limits(l, f, factions().resolve).empty());
                ++drawn;
            }
        }
    }
    EXPECT_GE(drawn, 90u);
}
