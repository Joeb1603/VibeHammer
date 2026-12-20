// M173 (D-180, AS1): the army builder and the chapters' restriction. A detachment rule's "cannot_include" greys the units
// it excludes in the add-unit list (with core's reason) and is one of the list's problems. No shipped record has the
// form until M175, so the test's data root is a copy of data/ whose Veterans of the Long War rule excludes Havocs.

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "army_builder.hpp"
#include "core/data/army_list.hpp"
#include "core/serialization/json.hpp"
#include "test_helpers.hpp"

using namespace wh40k::core;
using namespace wh40k::client;

TEST(M173_ArmyBuilder, AUnitTheArmyCannotIncludeIsGreyedWithTheReasonAndIsAProblem) {
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / "wh40k_m173_builder";
    fs::remove_all(root);
    fs::create_directories(root);
    fs::copy(wh40k::test::repo_root() / "data", root / "data", fs::copy_options::recursive);
    const fs::path record = root / "data/rules/chaos_chaos_space_marines/focus_of_hatred.json";
    nlohmann::json j = read_json_file(record);
    j["muster"] = {{"name", "Focus of Hatred"}, {"cannot_include", {{{"keywords", {"HAVOCS"}}}}}};
    std::ofstream(record) << j.dump(2);
    {
        ArmyBuilder b(root);
        const std::string havocs_file = "data/units/chaos_chaos_space_marines/havocs.json";
        // A format-1 list has no roster: D-079's checks only.
        ASSERT_FALSE(b.has_roster(Side::A));
        for (const AddUnitView& v : b.add_list(Side::A, AddUnitFilter{"Havocs", "", false})) {
            if (v.refusal) EXPECT_EQ(v.refusal->find("D-180"), std::string::npos) << *v.refusal;
        }
        // Mustered as a roster, side A's stock list (Veterans of the Long War) has a Havocs unit.
        ASSERT_EQ(b.start_roster(Side::A), std::nullopt);
        ASSERT_TRUE(b.has_roster(Side::A));
        const std::string reason = "25.04 (D-180): the army cannot include Havocs (Focus of Hatred, Veterans of the Long War)";
        bool reported = false;
        for (const BuilderProblem& p : b.problems(Side::A)) reported = reported || p.text.find(reason) != std::string::npos;
        EXPECT_TRUE(reported);

        bool havocs = false;
        bool legionaries = false;
        for (const AddUnitView& v : b.add_list(Side::A, AddUnitFilter{"", "", false})) {
            if (v.name == "Havocs") {
                havocs = true;
                ASSERT_TRUE(v.refusal.has_value());
                EXPECT_NE(v.refusal->find(reason), std::string::npos) << *v.refusal;
            }
            if (v.name == "Legionaries") {
                legionaries = true;
                EXPECT_FALSE(v.refusal.has_value()) << *v.refusal;
            }
        }
        EXPECT_TRUE(havocs);
        EXPECT_TRUE(legionaries);
        EXPECT_NE(b.add_unit(Side::A, havocs_file), std::nullopt);
        // Without the detachment, the restriction goes.
        ASSERT_EQ(b.set_detachment(Side::A, "Veterans of the Long War", false), std::nullopt);
        for (const BuilderProblem& p : b.problems(Side::A)) EXPECT_EQ(p.text.find("D-180"), std::string::npos) << p.text;
        // The Tyranids' list (side B) has no such rule.
        for (const BuilderProblem& p : b.problems(Side::B)) EXPECT_EQ(p.text.find("D-180"), std::string::npos) << p.text;
    }
    fs::remove_all(root);
}
