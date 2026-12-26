// M181d (D-203): abilities on non-weapon wargear in play (WG1, D-200 section 4's smallest form, for every faction).
// The fetch tool marks a non-weapon wargear entry every model of a model type carries (`EntryAbility::carried`: a
// vox-caster, a medi-pack, a standard); an option's non-weapon wargear (D-179's `WargearOption::wargear`: the Thunderhawk
// Gunship's cluster bombs) is found through the list building. The rules inventory keys their abilities and
// attach_records attaches their records to the models that carry the wargear. Thunderhawk Cluster Bombs is the first
// record of the form (D-195's last row of the five that waited for their data).

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/army_rules.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/faction_index.hpp"
#include "core/data/load_error.hpp"
#include "core/data/rule_records.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/serialization/json.hpp"
#include "core/state/game_state.hpp"
#include "core/state/rule_record.hpp"
#include "support/army_rules_helpers.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::build;
using wh40k::test::repo_root;
using wh40k::test::small_battle;
using wh40k::test::tyranids_strike_force;
using wh40k::test::unit_json;
using wh40k::test::unit_with;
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
        for (const FactionIndexEntry& e : faction_index(root, load_factions(root))) out.all.push_back(catalogue_faction(root, e));
        return out;
    }();
    return f;
}

const std::string kSM = "imperium_space_marines";
const std::string kThunderhawk = "data/units/imperium_space_marines/thunderhawk_gunship.json";

const Catalogue& catalogue(const std::string& id) {
    const Faction* f = find_faction(factions().all, id);
    if (f == nullptr) throw DataError("no faction " + id);
    return *f->loaded.data;
}

Json termagants(float x = 20.0f) {
    return unit_json("tyranids/termagants.json", {{"Termagants", 10, {"Fleshborer", "Chitinous claws and teeth"}}}, x);
}

// A Thunderhawk Gunship with its fixed weapons, its main weapon and, in its "Bombs or missiles" slot, the cluster bombs
// (no weapon) or the Hellstrike missile battery.
Json thunderhawk(bool hellstrikes) {
    std::vector<std::string> weapons{"Armoured hull", "Lascannon", "Twin heavy bolter", "Thunderhawk heavy cannon"};
    if (hellstrikes) weapons.push_back("Hellstrike missile battery");
    return {{"unit_file", kThunderhawk},
            {"models", Json::array({{{"type", "Thunderhawk Gunship"}, {"count", 1}, {"weapons", weapons}}})},
            {"formation", {{"ranks", 1}, {"gap_in", 0}, {"centre_x_in", 30.0f}, {"anchor", "zone_front"}}}};
}

// A Strike Force roster of Gladius Task Force with a Chaplain (the Warlord) and the scenario's units, so the inventory
// holds their datasheets' rules (D-147), as M178's tests build it.
ArmyList list_with(const std::vector<Json>& units) {
    const Catalogue& c = catalogue(kSM);
    const CatalogueDatasheet* d = find_offered(c, "Chaplain");
    if (d == nullptr || !d->path) throw DataError("no Chaplain");
    const std::optional<ArmyUnit> chaplain = default_unit(factions().resolve(*d->path), *d->path);
    if (!chaplain) throw DataError("no default Chaplain");
    ArmyList l{"M181d", kSM, {*chaplain}, BattleSize::StrikeForce, std::nullopt};
    const std::vector<std::string> dets{"Gladius Task Force"};
    l.roster = ArmyRoster{army_faction_keywords(c).front(), dets,
                          available_dispositions(c, std::span<const std::string>(dets)).front(),
                          ArmyWarlord{0, l.units[0].models.front().type}};
    for (const Json& u : units) {
        ArmyUnit au;
        au.unit_file = u.at("unit_file").get<std::string>();
        for (const Json& m : u.at("models")) {
            au.models.push_back(ArmyModelGroup{m.at("type").get<std::string>(), m.at("count").get<int>(),
                                               m.at("weapons").get<std::vector<std::string>>()});
        }
        l.units.push_back(au);
    }
    return l;
}

GameState battle(const std::vector<Json>& a) {
    Json scenario = small_battle(a, {termagants()});
    scenario["points_limit"] = 2000;
    scenario["sides"]["A"]["deployment_zone"]["depth_in"] = 20;  // room for a Thunderhawk
    add_army_rules(scenario, list_with(a), tyranids_strike_force(), factions().all, factions().resolve);
    return build(scenario);
}

std::optional<std::uint32_t> find_record(const GameState& gs, const std::string& name) {
    for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
        if (gs.army_rules->records[i].key.name == name) return i;
    }
    return std::nullopt;
}

bool attached(const GameState& gs, const std::string& name) {
    const auto r = find_record(gs, name);
    return r && std::any_of(gs.army_rules->attachments.begin(), gs.army_rules->attachments.end(),
                            [&](const RecordAttachment& a) { return a.record == *r && a.unit && !a.models.empty(); });
}

const InventoryRule* inventory_rule(const std::vector<InventoryRule>& rules, const std::string& name,
                                    const std::string& entry) {
    for (const InventoryRule& r : rules) {
        if (r.key.kind == RuleKind::WargearAbility && r.key.name == name && r.key.entry == entry) return &r;
    }
    return nullptr;
}

// A model type with fixed weapons and one slot: a shield (no weapon, the wargear "Shield") or a pistol.
ModelWargear shield_or_pistol() {
    ModelWargear w;
    w.model_type = "Veteran";
    w.fixed = {"Sword"};
    WargearSlot s;
    s.name = "Off hand";
    s.options = {WargearOption{"Shield", {}, {"Shield"}, 0}, WargearOption{"Pistol", {"Pistol"}, {}, 0}};
    s.default_option = "Shield";
    w.slots.push_back(s);
    return w;
}

}  // namespace

// ---- the form ----

TEST(D203_NonWeaponWargear, AnOptionsWargearIsTheOptionTheWeaponsFit) {
    const ModelWargear w = shield_or_pistol();
    EXPECT_TRUE(loadout_gives_wargear(w, {"Sword"}, "Shield"));
    EXPECT_FALSE(loadout_gives_wargear(w, {"Sword", "Pistol"}, "Shield"));
    EXPECT_FALSE(loadout_gives_wargear(w, {"Sword"}, "Banner"));
    EXPECT_FALSE(loadout_gives_wargear(w, {"Axe"}, "Shield"));  // weapons that don't fit give nothing
    ListBuilding lb;
    lb.wargear.push_back(w);
    EXPECT_TRUE(offers_wargear(lb, "Shield"));
    EXPECT_FALSE(offers_wargear(lb, "Pistol"));  // a weapon, not wargear
}

TEST(D203_NonWeaponWargear, TheFileNamesTheModelTypesThatCarryIt) {
    const Datasheet ds = load_datasheet(repo_root() / "data/units/imperium_astra_militarum_library/kasrkin.json");
    const auto vox = std::find_if(ds.entry_abilities.begin(), ds.entry_abilities.end(),
                                  [](const EntryAbility& e) { return e.wargear == "Vox-caster"; });
    ASSERT_NE(vox, ds.entry_abilities.end());
    EXPECT_EQ(vox->carried, std::vector<std::string>{"Kasrkin Trooper w/ Vox-caster"});
    // An option's wargear is not "carried": the list building names it.
    const Datasheet th = load_datasheet(repo_root() / kThunderhawk);
    const auto bombs = std::find_if(th.entry_abilities.begin(), th.entry_abilities.end(),
                                    [](const EntryAbility& e) { return e.wargear == "Thunderhawk cluster bombs"; });
    ASSERT_NE(bombs, th.entry_abilities.end());
    EXPECT_TRUE(bombs->carried.empty());
    ASSERT_TRUE(th.list_building.has_value());
    EXPECT_TRUE(offers_wargear(*th.list_building, "Thunderhawk cluster bombs"));
}

TEST(D203_NonWeaponWargear, TheCataloguesViewKeysTheirAbilities) {
    const Datasheet th = load_datasheet(repo_root() / kThunderhawk);
    const std::vector<InventoryRule> rules = datasheet_inventory(catalogue(kSM), th, kThunderhawk);
    EXPECT_NE(inventory_rule(rules, "Thunderhawk Cluster Bombs", "Thunderhawk cluster bombs"), nullptr);
}

TEST(D203_NonWeaponWargear, AnArmysViewKeysThemOnlyForTheModelsThatTookThem) {
    const auto rules_of = [](bool hellstrikes) {
        const ArmyList list = list_with({thunderhawk(hellstrikes)});
        InventorySide side;
        side.list = &list;
        side.catalogue = &catalogue(kSM);
        return side_inventory(side, factions().resolve).rules;
    };
    EXPECT_NE(inventory_rule(rules_of(false), "Thunderhawk Cluster Bombs", "Thunderhawk cluster bombs"), nullptr);
    EXPECT_EQ(inventory_rule(rules_of(true), "Thunderhawk Cluster Bombs", "Thunderhawk cluster bombs"), nullptr);
}

// ---- the record ----

TEST(AR_ThunderhawkClusterBombs, AfterANormalMoveSixDiceOnThreesAgainstAUnitMovedOver) {
    const RuleRecord r = parse_rule_record(
        read_json_file(repo_root() / "data/rules/imperium_space_marines/thunderhawk_cluster_bombs.json"), "test");
    ASSERT_EQ(r.effects.size(), 1u);
    const RecordEffect& e = r.effects.front();
    ASSERT_TRUE(e.trigger);
    EXPECT_EQ(e.trigger->on, std::vector<RecordTrigger>{RecordTrigger::EndsMove});
    EXPECT_TRUE(e.optional);
    ASSERT_EQ(e.steps.size(), 2u);
    EXPECT_TRUE(std::get<RecordSelect>(e.steps[0]).units.moved_over);
    EXPECT_EQ(std::get<RecordPool>(e.steps[1]).dice, 6);
    EXPECT_EQ(std::get<RecordPool>(e.steps[1]).on, 3);
}

TEST(AR_ThunderhawkClusterBombs, AttachedToAThunderhawkWithTheBombsAndNotWithHellstrikes) {
    const GameState bombs = battle({thunderhawk(false)});
    EXPECT_TRUE(attached(bombs, "Thunderhawk Cluster Bombs"));
    const GameState missiles = battle({thunderhawk(true)});
    EXPECT_FALSE(attached(missiles, "Thunderhawk Cluster Bombs"));
}
