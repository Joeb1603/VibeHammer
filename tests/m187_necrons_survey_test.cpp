// M187 (D-213): the Necrons datasheet and wargear abilities with no new engine form (D-210's rows "M187"): 53 records
// in data/rules/necrons/ (55 keys), each tested as AR_<Rule> in tests/m187_necrons_abilities_{1..5}_test.cpp. Five
// rows the survey's drafts held went to later milestones (D-213 section 3): Hyperspace Hunters (M193), Chittering Swarm
// (M189), Wraith Form (M192), Weapon Sentinels (M185) and Multi-threat Eliminator (M193).

#include "support/m187_fixtures.hpp"

namespace {

using namespace m187;

struct Row {
    std::string name;
    std::string hash;
};

// D-210's rows "M187" in the committed survey (docs/dev/coverage/batch44_survey.json), by name and text hash.
const std::vector<Row>& m187_rows() {
    static const std::vector<Row> rows = [] {
        std::vector<Row> out;
        const Json survey = read_json_file(repo_root() / "docs/dev/coverage/batch44_survey.json");
        for (const Json& r : survey.at("rows")) {
            if (r.at("record") == "M187") out.push_back({r.at("name").get<std::string>(), r.at("hash").get<std::string>()});
        }
        return out;
    }();
    return rows;
}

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

TEST(D213_Survey, EveryM187RowIsAppliedByItsRecord) {
    ASSERT_EQ(m187_rows().size(), 53u);
    int keys = 0;
    for (const Row& row : m187_rows()) {
        SCOPED_TRACE(row.name);
        const std::vector<std::string> statuses = report_statuses(row);
        ASSERT_FALSE(statuses.empty());
        keys += static_cast<int>(statuses.size());
        for (const std::string& s : statuses) {
            if (row.name == "Deadly Demise") {
                EXPECT_EQ(s, "hand_written");  // the Silent King's copy of the core rule (core_definition, D-171)
            } else {
                EXPECT_EQ(s, "record");
            }
        }
    }
    EXPECT_EQ(keys, 55);
}

TEST(D213_Survey, EveryRecordOfTheMilestoneLoadsAndIsWrittenBackExactly) {
    const std::vector<std::string> files = m187_files();
    EXPECT_EQ(files.size(), 53u);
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
