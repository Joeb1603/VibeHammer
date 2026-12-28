// M137 (D-139): the roster data tools/fetch_bsdata.py --all writes into each faction catalogue's file under
// data/catalogues/ (25.03 detachments, 25.04 enhancements and the Warlord rules, 19.01 pairings, allies and their caps)
// and the transport capacities it writes into the datasheet files (18.01, M111's "transport" block), checked against
// the cross-check report docs/dev/coverage/roster_data.json. Core reads none of it yet (M138 loads it).
#include <gtest/gtest.h>

#include <filesystem>
#include <map>
#include <set>
#include <string>

#include <nlohmann/json.hpp>

#include "core/data/datasheet.hpp"
#include "core/model/transport.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using wh40k::test::repo_root;
namespace fs = std::filesystem;
using Json = nlohmann::json;

namespace {

const Json& report() {
    static const Json r = read_json_file(repo_root() / "docs/dev/coverage/roster_data.json");
    return r;
}

const Json& datasheet_report() {
    static const Json r = read_json_file(repo_root() / "docs/dev/coverage/datasheets.json");
    return r;
}

// Every catalogue file under data/catalogues/, by its catalogue's name.
std::map<std::string, Json> catalogue_files() {
    std::map<std::string, Json> out;
    for (const auto& e : fs::directory_iterator(repo_root() / "data/catalogues")) {
        if (e.path().extension() != ".json") continue;
        Json j = read_json_file(e.path());
        out.emplace(j.at("source").at("catalogue").get<std::string>(), std::move(j));
    }
    return out;
}

const std::set<std::string> kDispositions = {"take_and_hold", "purge_the_foe", "reconnaissance", "priority_assets",
                                             "disruption"};
const std::set<std::string> kRosterKeys = {"detachments", "enhancements", "warlord", "allies", "category_limits"};

}  // namespace

TEST(D139_RosterData, EveryFactionCatalogueHasItsRosterDataAndNoLibraryHas) {
    std::size_t factions = 0;
    for (const auto& [name, c] : catalogue_files()) {
        for (const std::string& key : kRosterKeys) {
            EXPECT_EQ(c.contains(key), !c.at("library").get<bool>()) << name << " " << key;
        }
        if (!c.at("library").get<bool>()) ++factions;
    }
    EXPECT_EQ(factions, report().at("catalogues").size());
}

TEST(D139_RosterData, TheCountsAreTheReports) {
    const std::map<std::string, Json> files = catalogue_files();
    for (const Json& row : report().at("catalogues")) {
        const std::string name = row.at("catalogue").get<std::string>() + ".json";   // the BSData file's stem
        ASSERT_TRUE(files.contains(name)) << name;
        const Json& c = files.at(name);
        EXPECT_EQ(c.at("detachments").size(), row.at("detachments").get<std::size_t>()) << name;
        EXPECT_EQ(c.at("enhancements").size(), row.at("enhancements").get<std::size_t>()) << name;
        EXPECT_EQ(c.at("allies").size(), row.at("allies").get<std::size_t>()) << name;
        EXPECT_EQ(c.at("category_limits").size(), row.at("category_limits").get<std::size_t>()) << name;
        std::size_t must = 0, cannot = 0;
        for (const Json& w : c.at("warlord")) {
            const std::string rule = w.at("rule").get<std::string>();
            must += rule == "must" ? 1 : 0;
            cannot += rule == "cannot" ? 1 : 0;
            EXPECT_TRUE(fs::exists(repo_root() / w.at("path").get<std::string>())) << w.at("path");
        }
        EXPECT_EQ(must, row.at("warlord_must").get<std::size_t>()) << name;
        EXPECT_EQ(cannot, row.at("warlord_cannot").get<std::size_t>()) << name;
    }
    EXPECT_EQ(report().at("detachments").at("read").get<int>(), 256);  // every detachment with DP (Wahapedia: 256)
}

// 25.03: a detachment costs 1-3 DP and has one or two force dispositions; 25.04: an enhancement belongs to one of its
// catalogue's detachments and has points.
TEST(D139_RosterData, DetachmentsAndEnhancementsAreWellFormed) {
    for (const auto& [name, c] : catalogue_files()) {
        if (c.at("library").get<bool>()) continue;
        std::set<std::string> detachments;
        for (const Json& d : c.at("detachments")) {
            const int dp = d.at("dp").get<int>();
            EXPECT_TRUE(dp >= 1 && dp <= 3) << name << " " << d.at("name");
            EXPECT_TRUE(d.at("dispositions").size() == 1 || d.at("dispositions").size() == 2) << d.at("name");
            for (const Json& x : d.at("dispositions")) EXPECT_TRUE(kDispositions.contains(x.get<std::string>()));
            EXPECT_EQ(d.value("three_dp", false), dp == 3 && d.at("dispositions").size() == 2) << d.at("name");
            detachments.insert(d.at("name").get<std::string>());
        }
        for (const Json& e : c.at("enhancements")) {
            EXPECT_GE(e.at("points").get<int>(), 0) << e.at("name");
            ASSERT_FALSE(e.at("detachments").empty()) << e.at("name");
            for (const Json& d : e.at("detachments")) EXPECT_TRUE(detachments.contains(d.get<std::string>())) << d;
        }
    }
}

// 18.01: every "transport" block is in M111's bounds, and a file the engine loads carries it as its capacity.
TEST(D139_RosterData, EveryTransportBlockIsM111sAndLoads) {
    std::map<std::string, bool> loads;
    for (const Json& s : datasheet_report().at("datasheets")) {
        if (s.contains("engine")) loads[s.at("path").get<std::string>()] = s.at("engine").at("loads").get<bool>();
    }
    std::size_t blocks = 0, texts = 0, loaded = 0;
    for (const Json& t : report().at("transports").at("datasheets")) {
        const std::string path = t.at("path").get<std::string>();
        const Json file = read_json_file(repo_root() / path);
        if (!t.at("block").get<bool>()) {
            EXPECT_FALSE(file.contains("transport")) << path;
            EXPECT_TRUE(file.contains("transport_text")) << path;
            ++texts;
            continue;
        }
        ++blocks;
        const Json& b = file.at("transport");
        EXPECT_EQ(b.at("capacity"), t.at("capacity")) << path;
        EXPECT_TRUE(b.at("capacity").get<int>() >= 1 && b.at("capacity").get<int>() <= kMaxTransportCapacity);
        // Its keywords, or one of several sets of them (M213, D-243).
        EXPECT_NE(b.at("keywords").empty(), !b.contains("any_of")) << path;
        for (const Json& cost : b.value("costs", Json::array())) {
            EXPECT_TRUE(cost.at("models").get<int>() >= kMinTransportCost &&
                        cost.at("models").get<int>() <= kMaxTransportCost) << path;
        }
        if (!loads.at(path)) continue;  // refused for another reason (a hull without a sourced footprint: D-138)
        const Datasheet d = load_datasheet(repo_root() / path);
        ASSERT_TRUE(d.transport.has_value()) << path;
        EXPECT_EQ(d.transport->capacity, b.at("capacity").get<int>()) << path;
        ++loaded;
    }
    EXPECT_EQ(blocks, report().at("transports").at("blocks").get<std::size_t>());
    EXPECT_EQ(blocks + texts, report().at("transports").at("read").get<std::size_t>());
    EXPECT_GT(loaded, 20u);   // 61 at the pin: the others are hulls without a sourced footprint
}
