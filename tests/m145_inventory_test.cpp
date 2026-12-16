// M145 (D-147): the rules inventory on the stock lists, its JSON, the stratagem stubs and the coverage report.

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <map>
#include <set>
#include <string>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/load_error.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::repo_root;
namespace fs = std::filesystem;
using Json = nlohmann::json;

namespace {

const std::vector<Faction>& factions() {
    static const std::vector<Faction> f = load_factions(repo_root());
    return f;
}

const DatasheetResolver& resolver() {
    static const DatasheetResolver r = caching_datasheet_resolver(repo_root());
    return r;
}

SideInventory stock_inventory(const std::string& army_file) {
    const ArmyList list = load_army(repo_root() / army_file);
    const Faction* f = find_faction(factions(), list.faction);
    EXPECT_NE(f, nullptr);
    const Catalogue* c = f != nullptr && f->loaded.data ? f->loaded.data.get() : nullptr;
    const RuleRecords* records = f != nullptr ? f->loaded.records.get() : nullptr;  // M146 (D-148)
    return side_inventory(InventorySide{&list, c, records}, resolver());
}

const RuleRecords& records() {
    static const RuleRecords r = load_rule_records(repo_root());
    return r;
}

const std::vector<std::string>& stock_lists() {
    static const std::vector<std::string> l{
        "data/armies/chaos_space_marines_incursion.json", "data/armies/chaos_space_marines_strike_force.json",
        "data/armies/tyranids_incursion.json", "data/armies/tyranids_strike_force.json"};
    return l;
}

std::size_t count_kind(const SideInventory& inv, RuleKind kind) {
    return static_cast<std::size_t>(std::count_if(inv.rules.begin(), inv.rules.end(),
                                                  [kind](const InventoryRule& r) { return r.key.kind == kind; }));
}

}  // namespace

// ---- the hash ----

TEST(D147_Inventory, Fnv1a64MatchesTheKnownVectors) {
    // The FNV-1a 64 test vectors (the fetch tool's tests check the same three).
    EXPECT_EQ(fnv1a64(""), "fnv1a64:cbf29ce484222325");
    EXPECT_EQ(fnv1a64("a"), "fnv1a64:af63dc4c8601ec8c");
    EXPECT_EQ(fnv1a64("foobar"), "fnv1a64:85944171f73967e8");
}

// ---- the stock lists ----

TEST(D147_Inventory, EveryRuleOfTheStockListsHasAKeyAndAHash) {
    for (const std::string& file : stock_lists()) {
        SCOPED_TRACE(file);
        const SideInventory inv = stock_inventory(file);
        ASSERT_FALSE(inv.rules.empty());
        std::set<std::string> seen;
        for (const InventoryRule& r : inv.rules) {
            SCOPED_TRACE(r.name);
            EXPECT_FALSE(r.name.empty());
            EXPECT_EQ(r.hash.rfind("fnv1a64:", 0), 0u);
            EXPECT_EQ(r.hash.size(), 8u + 16u);
            EXPECT_FALSE(r.reason.empty());
            switch (r.key.kind) {
                case RuleKind::CoreAbility:
                case RuleKind::ArmyRule: EXPECT_FALSE(r.key.name.empty()); break;
                case RuleKind::DatasheetAbility:
                case RuleKind::WargearAbility:
                case RuleKind::DetachmentRule:
                case RuleKind::Enhancement:
                case RuleKind::Stratagem: EXPECT_FALSE(r.key.id.empty()); break;
            }
            // Each key once (a rule several units share is one entry naming them all).
            const std::string key = std::string(to_string(r.key.kind)) + "|" + r.key.id + "|" + r.key.name + "|" +
                                    r.key.entry;
            EXPECT_TRUE(seen.insert(key).second) << key;
        }
    }
}

TEST(D147_Inventory, OnlyTheCoreAbilitiesAndTheRecordsAreApplied) {
    // M146 (D-148): a rule with a current record is applied by it; every other one as M145 left it.
    for (const std::string& file : stock_lists()) {
        SCOPED_TRACE(file);
        const SideInventory inv = stock_inventory(file);
        for (const InventoryRule& r : inv.rules) {
            SCOPED_TRACE(r.name);
            if (r.key.kind == RuleKind::CoreAbility) {
                EXPECT_EQ(r.status, RuleStatus::Engine);
                EXPECT_EQ(r.reason.rfind("core ability (24.", 0), 0u) << r.reason;
            } else if (r.key.kind == RuleKind::DetachmentRule && r.status == RuleStatus::Engine) {
                // Invasion Fleet's "Lethal Hits": only a copy of 24.23's text. M151 (D-153): and its "Sustained Hits",
                // 24.36's text named bare.
                EXPECT_EQ(r.reason, "a core weapon ability's text (24)");
            } else if (const RuleRecord* rec = records().find(r.key); rec != nullptr && has_hand_written(*rec)) {
                // M151 (D-153): a record with a hand-written rule (Black Crusade, Hive Predators' option).
                EXPECT_EQ(r.status, RuleStatus::HandWritten);
                EXPECT_EQ(r.reason, "D-153: by its record and a hand-written rule");
            } else if (records().find(r.key) != nullptr) {
                EXPECT_EQ(r.status, RuleStatus::Record);
                EXPECT_EQ(r.reason, "D-148: by its record");
            } else {
                EXPECT_EQ(r.status, RuleStatus::NotApplied);
                EXPECT_EQ(r.reason, "D-147: no record yet");
            }
        }
        EXPECT_EQ(inv.applied() + inv.not_applied(), static_cast<int>(inv.rules.size()));
        EXPECT_GT(inv.applied(), 0);
    }
}

TEST(D147_Inventory, TheDetachmentsStratagemStubsAreListed) {
    EXPECT_EQ(count_kind(stock_inventory("data/armies/chaos_space_marines_incursion.json"), RuleKind::Stratagem), 6u);
    EXPECT_EQ(count_kind(stock_inventory("data/armies/chaos_space_marines_strike_force.json"), RuleKind::Stratagem),
              6u + 3u);
    EXPECT_EQ(count_kind(stock_inventory("data/armies/tyranids_incursion.json"), RuleKind::Stratagem), 6u);
    EXPECT_EQ(count_kind(stock_inventory("data/armies/tyranids_strike_force.json"), RuleKind::Stratagem), 6u);
}

TEST(D147_Inventory, TheArmysRulesComeFirst) {
    const SideInventory inv = stock_inventory("data/armies/tyranids_incursion.json");
    const auto rank = [](RuleKind k) {
        return k == RuleKind::ArmyRule ? 0 : k == RuleKind::DetachmentRule ? 1 : k == RuleKind::Stratagem ? 2 : 3;
    };
    for (std::size_t i = 1; i < inv.rules.size(); ++i) {
        EXPECT_LE(rank(inv.rules[i - 1].key.kind), rank(inv.rules[i].key.kind));
    }
    const auto synapse = std::find_if(inv.rules.begin(), inv.rules.end(), [](const InventoryRule& r) {
        return r.key.kind == RuleKind::ArmyRule && r.key.name == "Synapse";
    });
    ASSERT_NE(synapse, inv.rules.end());
    EXPECT_GT(synapse->units.size(), 1u);  // one entry naming each datasheet that has it
}

TEST(D147_Inventory, TheMarksAndTheGiftsAreNotListed) {
    // D-147 6.3: the Chaos Lord's marks and the Terminators' gifts are on entries list building can't select.
    const std::set<std::string> marks_and_gifts{"Khorne",         "Nurgle",          "Slaanesh",        "Tzeentch",
                                                "Warp Stalker",   "Unholy Speed",    "Mutant Form",     "Massive Fangs",
                                                "Eightfold Eyes", "Daemonic Flesh",  "Scorpion Tail",   "Iron-hard Talons",
                                                "Dark Blessing"};
    for (const std::string& file : {std::string("data/armies/chaos_space_marines_incursion.json"),
                                    std::string("data/armies/chaos_space_marines_strike_force.json")}) {
        SCOPED_TRACE(file);
        for (const InventoryRule& r : stock_inventory(file).rules) {
            if (r.key.kind != RuleKind::WargearAbility) continue;
            EXPECT_EQ(marks_and_gifts.count(r.key.entry), 0u) << r.name << " on " << r.key.entry;
        }
    }
}

TEST(D147_Inventory, AFormatOneListHasNoArmyFaction) {
    // 22.02: without a roster there is no army faction, so no army rule is in play and no detachment is listed.
    ArmyList list = load_army(repo_root() / "data/armies/tyranids_incursion.json");
    list.roster.reset();
    const SideInventory inv = side_inventory(InventorySide{&list, nullptr}, resolver());
    EXPECT_EQ(count_kind(inv, RuleKind::DetachmentRule), 0u);
    EXPECT_EQ(count_kind(inv, RuleKind::Stratagem), 0u);
    for (const InventoryRule& r : inv.rules) {
        if (r.key.kind == RuleKind::ArmyRule) EXPECT_EQ(r.reason, "22.02: no army faction");
    }
    EXPECT_GT(count_kind(inv, RuleKind::ArmyRule), 0u);
}

TEST(D147_Inventory, AnArmyFactionNotOnTheDatasheetLeavesItsArmyRulesOut) {
    ArmyList list = load_army(repo_root() / "data/armies/tyranids_incursion.json");
    ASSERT_TRUE(list.roster);
    list.roster->army_faction = "Heretic Astartes";
    const Faction* f = find_faction(factions(), list.faction);
    ASSERT_NE(f, nullptr);
    const SideInventory inv = side_inventory(InventorySide{&list, f->loaded.data.get()}, resolver());
    for (const InventoryRule& r : inv.rules) {
        if (r.key.kind == RuleKind::ArmyRule) EXPECT_EQ(r.reason, "22.02: the army faction is not on the datasheet");
    }
}

// ---- JSON ----

TEST(D147_Inventory, TheInventoryRoundTripsThroughJson) {
    ArmyRulesState state;
    state.sides[0] = stock_inventory("data/armies/chaos_space_marines_strike_force.json");
    state.sides[1] = stock_inventory("data/armies/tyranids_strike_force.json");
    const Json j = state;
    EXPECT_EQ(j.get<ArmyRulesState>(), state);
    Json bad = j;
    bad["A"]["rules"][0]["status"] = "maybe";
    EXPECT_THROW((void)bad.get<ArmyRulesState>(), DataError);
    Json unknown = j;
    unknown["A"]["rules"][0]["text"] = "no text is stored";
    EXPECT_THROW((void)unknown.get<ArmyRulesState>(), DataError);
}

TEST(D147_Inventory, AGamesArmyRulesRoundTripAndAreAbsentWhenOff) {
    const ArmyList a = load_army(repo_root() / "data/armies/chaos_space_marines_incursion.json");
    const ArmyList b = load_army(repo_root() / "data/armies/tyranids_incursion.json");
    Json scenario = custom_battle_scenario(a, b, Side::A, factions(), resolver());
    const GameState off = build_game_state(scenario, resolver());
    EXPECT_FALSE(off.army_rules);
    EXPECT_FALSE(Json(off).contains("army_rules"));

    add_army_rules(scenario, a, b, factions(), resolver());
    const GameState on = build_game_state(scenario, resolver());
    ASSERT_TRUE(on.army_rules);
    EXPECT_EQ(on.army_rules->sides[0], stock_inventory("data/armies/chaos_space_marines_incursion.json"));
    const Json j = on;
    ASSERT_TRUE(j.contains("army_rules"));
    EXPECT_EQ(j.get<GameState>(), on);
}

// ---- the catalogue's stubs ----

TEST(D147_Inventory, TheCatalogueReadsRuleIdsAndStratagemStubsStrictly) {
    const Json file = read_json_file(repo_root() / "data/catalogues/tyranids.json");
    const Catalogue c = parse_catalogue(file);
    const auto fleet = std::find_if(c.detachments.begin(), c.detachments.end(),
                                    [](const Detachment& d) { return d.name == "Invasion Fleet"; });
    ASSERT_NE(fleet, c.detachments.end());
    ASSERT_FALSE(fleet->rules.empty());
    EXPECT_FALSE(fleet->rules.front().id.empty());
    ASSERT_EQ(fleet->stratagems.size(), 6u);
    for (const StratagemStub& s : fleet->stratagems) {
        EXPECT_FALSE(s.wahapedia.empty());
        EXPECT_GE(s.cp, 0);
        EXPECT_EQ(s.hash.rfind("fnv1a64:", 0), 0u);
    }
    EXPECT_EQ(Json(c), file);  // written back exactly

    Json bad = file;
    for (Json& d : bad["detachments"]) {
        if (d.contains("stratagems")) {
            d["stratagems"][0]["hash"] = "md5:0";
            break;
        }
    }
    EXPECT_THROW((void)parse_catalogue(bad), DataError);
}

// ---- the coverage report (docs/dev/coverage/army_rules.json, written by tools/fetch_bsdata.py --all) ----

namespace {

const Json& report() {
    static const Json r = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    return r;
}

}  // namespace

TEST(D147_ArmyRulesReport, RecordsTheBsdataCommit) {
    const Json source = read_json_file(repo_root() / "data/bsdata/source.json");
    EXPECT_EQ(report().at("bsdata_commit"), source.at("commit"));
}

TEST(D147_ArmyRulesReport, EveryFactionCatalogueIsInTheReport) {
    std::set<std::string> in_report;
    for (const Json& c : report().at("catalogues")) in_report.insert(c.at("catalogue").get<std::string>());
    std::set<std::string> factions_on_disk;
    for (const std::string& file : catalogue_files(repo_root())) {
        if (!read_json_file(repo_root() / file).value("library", false)) factions_on_disk.insert(file);
    }
    EXPECT_EQ(in_report, factions_on_disk);
}

TEST(D147_ArmyRulesReport, EveryRulesVerdictIsTheEnginesNow) {
    for (const Json& entry : report().at("catalogues")) {
        const std::string file = entry.at("catalogue").get<std::string>();
        SCOPED_TRACE(file);
        ASSERT_FALSE(entry.contains("error")) << entry.at("error");
        const CatalogueInventory inv =
            catalogue_inventory(load_catalogue(repo_root(), file), resolver(), &records());  // M146 (D-148)
        EXPECT_EQ(entry.at("rules"), Json(inv.rules));
        EXPECT_EQ(entry.at("not_selectable").get<int>(), inv.not_selectable);
        EXPECT_EQ(entry.at("empty_links").get<int>(), inv.empty_links);
    }
}

TEST(D147_ArmyRulesReport, TheTotalsAddUp) {
    std::map<std::string, int> by_status;
    int rules = 0;
    int not_selectable = 0;
    int empty_links = 0;
    for (const Json& entry : report().at("catalogues")) {
        for (const Json& r : entry.at("rules")) {
            ++rules;
            ++by_status[r.at("status").get<std::string>()];
        }
        not_selectable += entry.at("not_selectable").get<int>();
        empty_links += entry.at("empty_links").get<int>();
    }
    const Json& totals = report().at("totals");
    EXPECT_EQ(totals.at("rules").get<int>(), rules);
    int sum = 0;
    for (const std::string status : {"engine", "record", "hand_written", "not_applied", "not_in_play"}) {  // M167 (D-173)
        EXPECT_EQ(totals.at(status).get<int>(), by_status[status]) << status;
        sum += totals.at(status).get<int>();
    }
    EXPECT_EQ(sum, rules);
    EXPECT_EQ(totals.at("not_selectable").get<int>(), not_selectable);
    EXPECT_EQ(totals.at("empty_links").get<int>(), empty_links);
}
