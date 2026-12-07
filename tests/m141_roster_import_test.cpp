// M141 (D-143): importing a roster exported by New Recruit or BattleScribe. Our own readers (no new dependency): the
// XML reader into BSData's JSON convention, an RFC 1951 inflater and the zip container; the export read into a typed
// tree (.ros, .rosz, New Recruit's JSON); the import matched by BSData ids into a format-2 army list, anything it can't
// place listed with its entry, the list then checked by army_problems like a hand-built one (25.01-25.04). The
// fixtures are synthetic rosters built from our catalogues (tests/data/rosters/make_fixtures.py): no real export was
// in docs/datasheets/.

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <functional>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/load_error.hpp"
#include "core/data/roster_export.hpp"
#include "core/data/roster_import.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/data/xml_reader.hpp"
#include "core/data/zip_reader.hpp"
#include "support/army_fixtures.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::army_resolver;
using wh40k::test::csm;
using wh40k::test::factions;
using wh40k::test::repo_root;
using wh40k::test::tyranids;
using Json = nlohmann::json;

namespace {

std::string bytes_of(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}

std::filesystem::path fixture(const std::string& name) { return repo_root() / "tests/data/rosters" / name; }

RosterExport read_fixture(const std::string& name) { return parse_roster_export(bytes_of(fixture(name)), name); }

RosterImport import_fixture(const std::string& name) {
    return import_roster(read_fixture(name), csm(), army_resolver());
}

// The unmatched entries at `entry` (the names down to it).
std::vector<RosterUnmatched> unmatched_at(const RosterImport& r, const std::string& entry) {
    std::vector<RosterUnmatched> out;
    for (const RosterUnmatched& u : r.unmatched) {
        if (u.entry == entry) out.push_back(u);
    }
    return out;
}

bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

// A unit's models as (type, sorted weapons) -> count: loadouts compared as multisets (02.07, D-079).
std::map<std::pair<std::string, std::vector<std::string>>, int> loadouts(const ArmyUnit& u) {
    std::map<std::pair<std::string, std::vector<std::string>>, int> out;
    for (const ArmyModelGroup& g : u.models) {
        std::vector<std::string> w = g.weapons;
        std::sort(w.begin(), w.end());
        out[{g.type, w}] += g.count;
    }
    return out;
}

}  // namespace

// ---- The XML reader ----

TEST(D143_Xml, ElementsAttributesTextAndContainersInBsdataJsonForm) {
    const Json j = xml_to_json(
        "<?xml version=\"1.0\"?>\n<!-- a roster -->\n<roster name=\"A &amp; B\" id='r1'>"
        "<costs><cost name=\"pts\" value=\"95\"/><cost name=\"DP\" value=\"2\"/></costs>"
        "<forces/>"
        "<description>Leads &lt;the&gt; army &#x2013; &#65;</description>"
        "<rule name=\"x\"><![CDATA[a <b> & c]]></rule>"
        "</roster>");
    const Json& r = j.at("roster");
    EXPECT_EQ(r.at("name"), "A & B");
    EXPECT_EQ(r.at("id"), "r1");
    ASSERT_TRUE(r.at("costs").is_array());
    ASSERT_EQ(r.at("costs").size(), 2u);
    EXPECT_EQ(r.at("costs")[1].at("value"), "2");
    EXPECT_TRUE(r.at("forces").is_array());
    EXPECT_TRUE(r.at("forces").empty());
    EXPECT_EQ(r.at("description"), "Leads <the> army \xE2\x80\x93 A");
    EXPECT_EQ(r.at("rule").at("name"), "x");
    EXPECT_EQ(r.at("rule").at("$text"), "a <b> & c");
}

TEST(D143_Xml, MalformedXmlIsADataError) {
    for (const char* bad : {"", "<a>", "<a></b>", "<a x=\"1\" x=\"2\"/>", "<a x=1/>", "<a>&nope;</a>", "<a/><b/>",
                            "<a><!-- open</a>", "text", "<a x=\"<\"/>", "<!DOCTYPE a [<!ENTITY e \"x\">]><a/>"}) {
        EXPECT_THROW((void)xml_to_json(bad), DataError) << bad;
    }
}

// ---- RFC 1951 and the zip container ----

TEST(D143_Inflate, StoredFixedAndDynamicBlocks) {
    // Python's zlib, raw deflate (wbits -15): level 0 (a stored block) and Z_FIXED (a fixed Huffman block).
    const std::string stored("\x01\x16\x00\xe9\xff\x73\x74\x6f\x72\x65\x64\x20\x62\x6c\x6f\x63\x6b\x2c\x20\x42\x54\x59"
                             "\x50\x45\x20\x30\x30",
                             27);
    EXPECT_EQ(inflate_raw(stored), "stored block, BTYPE 00");
    const std::string fixed("\xcb\x48\xcd\xc9\xc9\x57\xc8\x40\x27\x75\x14\xd2\x32\x2b\x52\x53\x14\x3c\x4a\xd3\xd2\x72\x13"
                            "\xf3\x00",
                            25);
    EXPECT_EQ(inflate_raw(fixed), "hello hello hello hello, fixed Huffman");
    // A dynamic Huffman block: the .rosz's entry (zipfile, deflated) is the .ros byte for byte.
    const std::vector<ZipEntry> z = read_zip(bytes_of(fixture("m141_legal_strike_force.rosz")));
    ASSERT_EQ(z.size(), 1u);
    EXPECT_EQ(z[0].name, "Black Legion Strike Force.ros");
    EXPECT_EQ(z[0].data, bytes_of(fixture("m141_legal_strike_force.ros")));
}

TEST(D143_Inflate, MalformedStreamsAreDataErrors) {
    EXPECT_THROW((void)inflate_raw(std::string("\x07", 1)), DataError);              // block type 3
    EXPECT_THROW((void)inflate_raw(std::string("\x01\x16\x00\x00\x00", 5)), DataError);  // LEN vs NLEN
    EXPECT_THROW((void)inflate_raw(std::string("\xcb\x48\xcd", 3)), DataError);      // cut off
    const std::string fixed("\xcb\x48\xcd\xc9\xc9\x57\xc8\x40\x27\x75\x14\xd2\x32\x2b\x52\x53\x14\x3c\x4a\xd3\xd2\x72\x13"
                            "\xf3\x00",
                            25);
    EXPECT_THROW((void)inflate_raw(fixed, 10), DataError);  // larger than allowed
}

TEST(D143_Zip, StoredAndDeflatedEntriesCheckedByCrc32) {
    EXPECT_EQ(crc32("The quick brown fox jumps over the lazy dog"), 0x414fa339u);
    const std::string ros = bytes_of(fixture("m141_legal_strike_force.ros"));
    const std::vector<ZipEntry> stored = read_zip(bytes_of(fixture("m141_legal_strike_force_stored.rosz")));
    ASSERT_EQ(stored.size(), 1u);
    EXPECT_EQ(stored[0].data, ros);
    // One byte of the deflated data changed: the inflate fails or the CRC-32 does.
    std::string bad = bytes_of(fixture("m141_legal_strike_force_stored.rosz"));
    const std::size_t at = bad.find("Legionaries");
    ASSERT_NE(at, std::string::npos);
    bad[at] = 'l';
    EXPECT_THROW((void)read_zip(bad), DataError);
    std::string cut = bytes_of(fixture("m141_legal_strike_force.rosz"));
    EXPECT_THROW((void)read_zip(cut.substr(0, cut.size() / 2)), DataError);
    EXPECT_THROW((void)read_zip("PK not a zip"), DataError);
}

// ---- The export ----

TEST(D143_Export, TheThreeFormsReadTheSameRoster) {
    RosterExport ros = read_fixture("m141_legal_strike_force.ros");
    RosterExport rosz = read_fixture("m141_legal_strike_force.rosz");
    RosterExport json = read_fixture("m141_legal_strike_force.json");
    EXPECT_EQ(ros.format, RosterFormat::Ros);
    EXPECT_EQ(rosz.format, RosterFormat::Rosz);
    EXPECT_EQ(json.format, RosterFormat::Json);
    EXPECT_EQ(ros.name, "Black Legion Strike Force");
    ASSERT_EQ(ros.forces.size(), 1u);
    EXPECT_EQ(ros.forces[0].catalogue_id, csm().loaded.data->id);
    EXPECT_EQ(ros.forces[0].catalogue_name, "Chaos - Chaos Space Marines");
    // Apart from the container, the three are one roster (the JSON's numbers are numbers, the XML's text).
    rosz.format = RosterFormat::Ros;
    json.format = RosterFormat::Ros;
    EXPECT_EQ(rosz, ros);
    EXPECT_EQ(json, ros);
}

TEST(D143_Export, EntryIdChainsAndRefusals) {
    EXPECT_EQ(entry_id_parts("a1::b2::c3"), (std::vector<std::string>{"a1", "b2", "c3"}));
    EXPECT_EQ(entry_id_parts("x"), (std::vector<std::string>{"x"}));
    EXPECT_TRUE(entry_id_parts("").empty());
    EXPECT_THROW((void)parse_roster_export("hello"), DataError);
    EXPECT_THROW((void)parse_roster_export("{\"army\": 1}"), DataError);
    EXPECT_THROW((void)parse_roster_export("<roster name=\"x\"><forces/></roster>"), DataError);  // no force
    EXPECT_THROW((void)parse_roster_export("<roster><forces><force name=\"f\"/></forces></roster>"), DataError);
    EXPECT_THROW((void)parse_roster_export("<roster><forces><force catalogueId=\"c\"><selections><selection "
                                           "name=\"s\" number=\"x\" entryId=\"e\"/></selections></force></forces>"
                                           "</roster>"),
                 DataError);  // a number that isn't one
}

// ---- The import ----

TEST(M141_Import, TheLegalStrikeForceRosterImportsToALegalList) {
    const RosterImport r = import_fixture("m141_legal_strike_force.rosz");
    for (const RosterUnmatched& u : r.unmatched) ADD_FAILURE() << u.entry << ": " << u.reason;
    EXPECT_TRUE(army_problems(r.list, csm(), army_resolver()).empty());
    for (const ArmyProblem& p : army_problems(r.list, csm(), army_resolver())) ADD_FAILURE() << p.reason;
    const ArmyList stock = load_army(repo_root() / csm().strike_force_army);
    EXPECT_EQ(r.list.name, "Black Legion Strike Force");
    EXPECT_EQ(r.list.faction, "chaos_space_marines");
    EXPECT_EQ(r.list.battle_size, BattleSize::StrikeForce);
    ASSERT_TRUE(r.list.roster.has_value());
    EXPECT_EQ(r.list.roster->army_faction, "Heretic Astartes");
    EXPECT_EQ(r.list.roster->detachments, stock.roster->detachments);
    EXPECT_EQ(r.list.roster->disposition, ForceDisposition::TakeAndHold);
    EXPECT_EQ(r.list.roster->warlord, stock.roster->warlord);
    // The stock list's units, loadout for loadout, with the two enhancements on the Chaos Lords.
    ASSERT_EQ(r.list.units.size(), stock.units.size());
    for (std::size_t i = 0; i < stock.units.size(); ++i) {
        EXPECT_EQ(r.list.units[i].unit_file, stock.units[i].unit_file) << i;
        EXPECT_EQ(loadouts(r.list.units[i]), loadouts(stock.units[i])) << i;
    }
    ASSERT_TRUE(r.list.units[1].enhancement.has_value());
    EXPECT_EQ(*r.list.units[1].enhancement,
              (ArmyEnhancement{"Warmaster's Gift", std::string("Veterans of the Long War"), std::string("Chaos Lord")}));
    ASSERT_TRUE(r.list.units[5].enhancement.has_value());
    EXPECT_EQ(r.list.units[5].enhancement->name, "Mark of Legend");
    // The roster's own points agree with the engine's (25.03, D-076: enhancements counted).
    ASSERT_TRUE(r.export_points.has_value());
    EXPECT_EQ(*r.export_points, army_points(r.list, csm(), army_resolver()));
    EXPECT_EQ(*r.export_points, 2000);
}

TEST(M141_Import, EachFormatGivesTheSameList) {
    const RosterImport ros = import_fixture("m141_legal_strike_force.ros");
    EXPECT_EQ(ros.format, RosterFormat::Ros);
    for (const char* name : {"m141_legal_strike_force.rosz", "m141_legal_strike_force_stored.rosz",
                             "m141_legal_strike_force.json"}) {
        RosterImport other = import_fixture(name);
        EXPECT_NE(other.format, RosterFormat::Ros) << name;
        other.format = RosterFormat::Ros;
        EXPECT_EQ(other, ros) << name;
    }
    // And it round-trips as a format-2 army file.
    const std::string text = army_file_text(ros.list);
    EXPECT_EQ(Json::parse(text).get<ArmyList>(), ros.list);
}

TEST(M141_Import, TheImportedListPlaysOnTheHouseMissionAndThePack) {
    const ArmyList a = import_fixture("m141_legal_strike_force.ros").list;
    const ArmyList b = load_army(repo_root() / tyranids().strike_force_army);
    const GameState house =
        build_game_state(custom_battle_scenario(a, b, Side::A, factions(), army_resolver()), army_resolver());
    EXPECT_FALSE(house.units.empty());
    // The WARLORD keyword on the Warlord model (25.04, D-141).
    std::size_t warlords = 0;
    for (const Unit& u : house.units) {
        for (const Model& m : u.models) warlords += m.warlord ? 1u : 0u;
    }
    EXPECT_EQ(warlords, 2u);  // one each side
    MissionPackChoice pack;
    pack.layout = "data/layouts/take_and_hold_mirror_1.json";
    const GameState on_pack = build_game_state(mission_pack_battle_scenario(a, b, factions(), army_resolver(), pack),
                                               army_resolver(),
                                               [](const std::string& file) { return read_json_file(repo_root() / file); });
    EXPECT_FALSE(on_pack.units.empty() && on_pack.undeployed.empty());
}

TEST(M141_Import, EachMismatchIsListedWithItsEntry) {
    const RosterImport r = import_fixture("m141_mismatches.ros");
    const auto one = [&](const std::string& entry, const std::string& reason_part) {
        const std::vector<RosterUnmatched> at = unmatched_at(r, entry);
        ASSERT_EQ(at.size(), 1u) << entry;
        EXPECT_TRUE(contains(at[0].reason, reason_part)) << entry << ": " << at[0].reason;
        EXPECT_TRUE(contains(at[0].reason, "D-143")) << at[0].reason;
    };
    one("Unknown Squad", "no datasheet of Chaos - Chaos Space Marines has this id");
    EXPECT_EQ(unmatched_at(r, "Unknown Squad")[0].entry_id, "dead-beef-0000-0001");
    one("Exalted Champion [Legends]", "left out of the data (Legends");
    one("Detachment > Detachment of Bananas", "no datasheet, detachment or enhancement");
    one("Eye of Abaddon", "an enhancement outside a unit");  // the force-level one; the Chaos Lord's second below
    one("Chaos Lord > Gift of the Banana", "no weapon or wargear option named 'Gift of the Banana'");
    one("Legionaries > Legionary w/ chainsword > Banana gun", "no weapon or wargear option named 'Banana gun'");
    one("Legionaries > Legionary w/ banana", "no model type named 'Legionary w/ banana'");
    one("Army Roster", "a second force (Chaos - Chaos Daemons)");
    EXPECT_EQ(unmatched_at(r, "Chaos Lord > Eye of Abaddon").size(), 1u);  // 25.04: one enhancement per unit
    EXPECT_TRUE(contains(unmatched_at(r, "Chaos Lord > Eye of Abaddon")[0].reason, "a second enhancement"));
    EXPECT_EQ(unmatched_at(r, "Chaos Lord").size(), 1u);  // the second Warlord
    EXPECT_TRUE(contains(unmatched_at(r, "Chaos Lord")[0].reason, "a second Warlord"));
    // The configuration toggle (Show Legends) is no part of a list and isn't listed.
    EXPECT_TRUE(unmatched_at(r, "Show Legends").empty());
    EXPECT_EQ(r.unmatched.size(), 10u);
    // What did match is kept: the detachment, both Chaos Lords (the first the Warlord, with its first enhancement) and
    // the Legionaries without the unknown model.
    ASSERT_TRUE(r.list.roster.has_value());
    EXPECT_EQ(r.list.roster->detachments, (std::vector<std::string>{"Veterans of the Long War"}));
    ASSERT_EQ(r.list.units.size(), 3u);
    EXPECT_EQ(r.list.roster->warlord, (ArmyWarlord{0, "Chaos Lord"}));
    ASSERT_TRUE(r.list.units[0].enhancement.has_value());
    EXPECT_EQ(r.list.units[0].enhancement->name, "Warmaster's Gift");
    int legionaries = 0;
    for (const ArmyModelGroup& g : r.list.units[2].models) legionaries += g.count;
    EXPECT_EQ(legionaries, 10);
}

TEST(M141_Import, OnslaughtIsNotABattleSizeTheEnginePlays) {
    const RosterImport r = import_fixture("m141_onslaught.ros");
    const std::string onslaught = "Battle Size > 3. Onslaught (3000 Point limit)";
    ASSERT_EQ(unmatched_at(r, onslaught).size(), 1u);
    EXPECT_TRUE(contains(unmatched_at(r, onslaught)[0].reason, "Onslaught"));
    ASSERT_EQ(unmatched_at(r, "Battle Size").size(), 1u);  // so the list is Incursion
    EXPECT_EQ(r.list.battle_size, BattleSize::Incursion);
}

TEST(M141_Import, AMatchedButIllegalRosterIsReportedByArmyProblems) {
    const RosterImport r = import_fixture("m141_illegal.ros");
    EXPECT_TRUE(r.unmatched.empty());
    const std::vector<ArmyProblem> problems = army_problems(r.list, csm(), army_resolver());
    const auto any = [&](const std::string& part) {
        return std::any_of(problems.begin(), problems.end(), [&](const ArmyProblem& p) { return contains(p.reason, part); });
    };
    std::string all;
    for (const ArmyProblem& p : problems) all += p.reason + "\n";
    EXPECT_TRUE(any("25.04")) << all;  // the Warlord (not a CHARACTER) and an enhancement of no selected detachment
    EXPECT_TRUE(any("25.03")) << all;  // four Chaos Lords: the unit limit at Strike Force is 3
    EXPECT_EQ(r.list.roster->warlord, (ArmyWarlord{0, "Aspiring Champion"}));
}

TEST(M141_Import, AnotherCatalogueOrNoneIsRefused) {
    EXPECT_THROW((void)import_roster(read_fixture("m141_legal_strike_force.ros"), tyranids(), army_resolver()),
                 DataError);
    Faction bare = csm();
    bare.loaded.data.reset();
    EXPECT_THROW((void)import_roster(read_fixture("m141_legal_strike_force.ros"), bare, army_resolver()), DataError);
}

TEST(M141_Import, TheGameSystemsIdsAreThePinnedOnes) {
    // The fixed table of the game system's battle sizes and force dispositions (D-143) against data/bsdata.
    const Json gs = read_json_file(repo_root() / "data/bsdata/catalogues/Warhammer 40,000.json").at("gameSystem");
    std::map<std::string, std::string> names;
    std::function<void(const Json&)> walk = [&](const Json& n) {
        if (n.is_object()) {
            if (n.contains("id") && n.contains("name") && n["id"].is_string()) names[n["id"]] = n["name"];
            for (const auto& [k, v] : n.items()) walk(v);
        } else if (n.is_array()) {
            for (const Json& v : n) walk(v);
        }
    };
    walk(gs);
    EXPECT_EQ(names.at(std::string(kBsdataIncursion)), "1. Incursion (1000 Point limit)");
    EXPECT_EQ(names.at(std::string(kBsdataStrikeForce)), "2. Strike Force (2000 Point limit)");
    EXPECT_EQ(names.at(std::string(kBsdataWarlordCategory)), "Warlord");
    EXPECT_EQ(names.at(std::string(kBsdataConfigurationCategory)), "Configuration");
    for (const char* id : {"a271-bfab-1b97-c55d", "7da4-f0a6-65ec-da48", "3b81-de3e-f72c-b208", "081d-bc07-5d4e-ab22",
                           "31ed-50f0-6571-c4c1"}) {
        const std::optional<ForceDisposition> d = bsdata_disposition(id);
        ASSERT_TRUE(d.has_value()) << id;
        EXPECT_EQ(names.at(id), force_disposition_title(*d)) << id;
    }
}
