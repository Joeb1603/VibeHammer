// M187 (D-213): the Necrons datasheet and wargear abilities with no new engine form (D-210's rows "M187"): 54 records
// in data/rules/necrons/ (56 keys), each tested as AR_<Rule> in tests/m187_necrons_abilities_{1..5}_test.cpp. Four
// rows wait (D-213 section 3): Hyperspace Hunters (a rule's shooting in the opponent's Movement phase), Chittering Swarm
// (within 6" of a keyword's models, not of their whole unit), Wraith Form (a rule's out-of-phase Normal move) and Weapon
// Sentinels (the Canoptek Tomb Crawlers' datasheet doesn't load a unit: BSData lists its model type twice, each 1-1).

#include "support/m187_fixtures.hpp"

namespace {

using namespace m187;

struct Row {
    std::string name;
    std::string hash;
};

// D-210's 58 rows "M187" (m184_survey_draft.md), by name and text hash.
const std::vector<Row>& m187_rows() {
    static const std::vector<Row> rows{
        {"Grand Strategist", "fnv1a64:db82e20e670ff9e7"},
        {"Lord of the Storm", "fnv1a64:877cb52502ef88a5"},
        {"Master Chronomancer", "fnv1a64:cb827ba508d304b4"},
        {"Illuminor", "fnv1a64:a0953ed560e4b375"},
        {"Mechanical Augmentation (Aura)", "fnv1a64:fb7eb14faf98436d"},
        {"Ancient Collector", "fnv1a64:96eeae45cbefeac8"},
        {"Adaptive Strategy", "fnv1a64:400d1b63688377fb"},
        {"Engrammatic Logic", "fnv1a64:04c5eac91bf41730"},
        {"United In Destruction", "fnv1a64:429e45183a77a730"},
        {"Crimson Harvest", "fnv1a64:a3f58c2077df395e"},
        {"Destroyer Cult", "fnv1a64:789d42eaa0e36e6a"},
        {"Driven by Hatred", "fnv1a64:f2d97c3f2827fef2"},
        {"Carrier Wave (Aura)", "fnv1a64:f58c64e49b9b8e7b"},
        {"Advanced Quantum Shielding", "fnv1a64:184ddd7f58b5dcb4"},
        {"Implacable Resilience", "fnv1a64:59d22723b1ca4ac9"},
        {"Rites of Reanimation", "fnv1a64:dc9f04b72a6a7a56"},
        {"Nightmare Shroud (Aura)", "fnv1a64:7b2d3eb82ee79ccd"},
        {"Harbinger of Despair", "fnv1a64:be6c65e3b345b818"},
        {"Timesplinter Mantle", "fnv1a64:49bfd1d1d8d97b8d"},
        {"Chronometron", "fnv1a64:1053baa188666e65"},
        {"Harbinger of Destruction", "fnv1a64:031d0d6a55eb87ba"},
        {"Implacable Eradication", "fnv1a64:5ce5ee2c2449ea8e"},
        {"Inescapable Death", "fnv1a64:7cf36799f6a7ec11"},
        {"Multi-threat Eliminator", "fnv1a64:95f52a7974887ba2"},
        {"Guardian Protocols", "fnv1a64:63bbf998d7bd4f75"},
        {"Hyperspace Hunters", "fnv1a64:3d62e0633324a5d6"},
        {"Flesh Hunger", "fnv1a64:513640e67d61709a"},
        {"Systematic Vigour", "fnv1a64:1352aa18bcae259c"},
        {"Whirling Onslaught", "fnv1a64:4c2c6be9787d33d0"},
        {"Grand Illusion", "fnv1a64:c50d3213b088539f"},
        {"Drain Life", "fnv1a64:3abe48d9d44aaf57"},
        {"Canoptek Swarm", "fnv1a64:ffbe8d7fabbc915e"},
        {"Chittering Swarm", "fnv1a64:b7981e14ee8b98e9"},
        {"Evasion Engrams", "fnv1a64:8a67df232a95dbbe"},
        {"Relentless Combatants", "fnv1a64:31590b306cc60c9b"},
        {"Wraith Form", "fnv1a64:78668d56ae3abc73"},
        {"Malevolent Arcing", "fnv1a64:a6b55643522d7107"},
        {"Damaged: 1-5 wounds remaining", "fnv1a64:b469fc815f268ebf"},
        {"Overwhelming Obliteration", "fnv1a64:51cd810117f942ab"},
        {"Optimised for Slaughter", "fnv1a64:18f5a8f0f2b1eb82"},
        {"Damaged: 1-4 wounds remaining", "fnv1a64:9b45631f0f37422a"},
        {"Sentinel Construct", "fnv1a64:479baf7f660f4489"},
        {"Quantum Invader", "fnv1a64:c54d6c99cff9aad6"},
        {"Damaged: 1-8 wounds remaining", "fnv1a64:d399a076432563f6"},
        {"Damaged: 1-7 wounds remaining", "fnv1a64:3006f95e441c3d3d"},
        {"Voice of the Triarch", "fnv1a64:38f11028981c17d3"},
        {"The Silent King (Aura)", "fnv1a64:1e9bd79a1cad9f98"},
        {"Deadly Demise", "fnv1a64:a24eebcdac4a6d90"},
        {"Triarchal Menhirs", "fnv1a64:d414ff5575cd1f5d"},
        {"Translocation Shroud", "fnv1a64:cd77a036c20cb4f4"},
        {"Harassment Swarm (Aura)", "fnv1a64:2526f13b97921c75"},
        {"Weapon Sentinels", "fnv1a64:e6f03cafcc3a7f83"},
        {"Tectonic Reverberations", "fnv1a64:2630db68eb301844"},
        {"Obelisk Node Control", "fnv1a64:581d71fc4f2a2e8b"},
        {"Vanguard Protocols", "fnv1a64:1c9b4e18a4929f43"},
        {"Protective Disciples", "fnv1a64:5c4809e0b010a0ae"},
        {"Infectious Murder\xE2\x80\x91" "madness (Aura)", "fnv1a64:793eef7e55fe28c6"},  // BSData's U+2011 hyphen
        {"Prophet of Destruction", "fnv1a64:ed510254a81b1d39"},
    };
    return rows;
}

// The rows that wait (D-213 section 3).
const std::set<std::string> kWaiting{"Hyperspace Hunters", "Chittering Swarm", "Wraith Form", "Weapon Sentinels"};

// The records of the milestone: every file in data/rules/necrons/ whose key is a datasheet or wargear ability of one
// of the rows.
std::vector<std::string> m187_files() {
    std::set<std::string> names;
    for (const Row& r : m187_rows()) names.insert(r.name);
    std::vector<std::string> out;
    for (const auto& e : std::filesystem::directory_iterator(repo_root() / "data/rules/necrons")) {
        const Json j = read_json_file(e.path());
        const std::string kind = j.at("source").at("kind").get<std::string>();
        if (kind != "datasheet_ability" && kind != "wargear_ability") continue;
        if (names.count(j.at("source").at("name").get<std::string>()) == 0) continue;
        out.push_back(e.path().stem().string());
    }
    std::sort(out.begin(), out.end());
    return out;
}

// The report's statuses of the Necrons rules with the row's text, by key.
std::vector<std::string> report_statuses(const Row& row) {
    static const Json report = read_json_file(repo_root() / "docs/dev/coverage/army_rules.json");
    std::vector<std::string> out;
    for (const Json& entry : report.at("catalogues")) {
        if (entry.at("catalogue").get<std::string>() != "data/catalogues/necrons.json") continue;
        for (const Json& r : entry.at("rules")) {
            if (r.at("hash") == row.hash && spaced(r.at("key").value("name", std::string())) == spaced(row.name)) {
                out.push_back(r.at("status").get<std::string>());
            }
        }
    }
    return out;
}

}  // namespace

TEST(D213_Survey, EveryM187RowIsAppliedByItsRecordOrWaits) {
    ASSERT_EQ(m187_rows().size(), 58u);
    int keys = 0;
    int applied = 0;
    for (const Row& row : m187_rows()) {
        SCOPED_TRACE(row.name);
        const std::vector<std::string> statuses = report_statuses(row);
        ASSERT_FALSE(statuses.empty());
        keys += static_cast<int>(statuses.size());
        for (const std::string& s : statuses) {
            if (kWaiting.count(row.name) != 0) {
                EXPECT_EQ(s, "not_applied");
            } else if (row.name == "Deadly Demise") {
                EXPECT_EQ(s, "hand_written");  // the Silent King's copy of the core rule (core_definition, D-165)
            } else {
                EXPECT_EQ(s, "record");
            }
        }
        if (kWaiting.count(row.name) == 0) applied += static_cast<int>(statuses.size());
    }
    EXPECT_EQ(keys, 60);
    EXPECT_EQ(applied, 56);
}

TEST(D213_Survey, EveryRecordOfTheMilestoneLoadsAndIsWrittenBackExactly) {
    const std::vector<std::string> files = m187_files();
    EXPECT_EQ(files.size(), 54u);
    for (const std::string& file : files) {
        SCOPED_TRACE(file);
        const Json j = record_json(file);
        EXPECT_EQ(Json(parse_rule_record(j, file)), j);
    }
}

// Each datasheet ability attaches to a unit of its datasheet in a Necrons battle (an AIRCRAFT unit in strategic reserves,
// beside Necron Warriors on the battlefield).
TEST(D213_Survey, EveryRecordIsInPlayOnAUnitOfItsDatasheet) {
    int checked = 0;
    for (const std::string& file : m187_files()) {
        SCOPED_TRACE(file);
        const Json j = record_json(file);
        const Json& s = j.at("source");
        if (!j.contains("effects")) continue;
        std::vector<std::string> ids;
        if (s.contains("datasheets")) ids = s.at("datasheets").get<std::vector<std::string>>();
        if (s.contains("datasheet")) ids.push_back(s.at("datasheet").get<std::string>());
        for (const std::string& id : ids) {
            SCOPED_TRACE(id);
            const auto d = std::find_if(necrons().datasheets.begin(), necrons().datasheets.end(),
                                        [&id](const CatalogueDatasheet& x) { return x.id == id; });
            ASSERT_NE(d, necrons().datasheets.end());
            ASSERT_TRUE(d->path.has_value());
            Json unit = default_json(*d->path, 30.0f);
            const Json sheet = read_json_file(repo_root() / *d->path);
            const auto kws = sheet.at("keywords").get<std::vector<std::string>>();
            if (std::find(kws.begin(), kws.end(), "Aircraft") != kws.end()) {  // 23.01: in strategic reserves
                unit["reserves"] = true;
                unit["points"] = 100;  // 20.01 (D-112): the 50% limit counts it
                unit.erase("formation");
            }
            const GameState gs = battle({necron("Necron Warriors", 10.0f), unit});
            std::optional<std::uint32_t> record;
            for (std::uint32_t i = 0; i < gs.army_rules->records.size(); ++i) {
                const RuleRecord& rr = gs.army_rules->records[i];
                const bool for_id = rr.key.id == id || std::find(rr.also_ids.begin(), rr.also_ids.end(), id) != rr.also_ids.end();
                if (for_id && rr.key.name == s.at("name").get<std::string>()) record = i;
            }
            ASSERT_TRUE(record.has_value());
            EXPECT_TRUE(std::any_of(gs.army_rules->attachments.begin(), gs.army_rules->attachments.end(),
                                    [&](const RecordAttachment& a) { return a.record == *record && a.unit; }));
            ++checked;
        }
    }
    EXPECT_GE(checked, 50);
}
