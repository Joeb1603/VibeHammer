// M107 (D-109): the client's side of attached units (19, 24.22, 24.34): the army builder's "Attached to" control and
// its attachments through removing and copying units, the attached unit named as one, the datasheet window listing its
// parts, the log line of a destroyed part, Leader and Support help marked as in the game, and a session that plays,
// saves and loads an attached unit (format 6 kept).

#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <vector>

#include "army_builder.hpp"
#include "core/data/army_list.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/engine.hpp"
#include "core/model/unit_ability.hpp"
#include "datasheet_view.hpp"
#include "event_text.hpp"
#include "rules_help.hpp"
#include "session.hpp"
#include "test_helpers.hpp"
#include "unit_style.hpp"

using namespace wh40k::client;
using wh40k::core::Side;
namespace core = wh40k::core;

namespace {

ArmyBuilder builder() { return ArmyBuilder(wh40k::test::repo_root()); }

bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

bool plain_ascii(const std::string& s) {
    for (const char c : s) {
        if (static_cast<unsigned char>(c) > 126) return false;
    }
    return true;
}

core::GameState fixture() {
    return core::load_scenario(wh40k::test::repo_root() / "tests/data/scenarios/m107_attached_24x24.json",
                               wh40k::test::repo_root());
}

std::vector<std::string> labels(const std::vector<AttachOptionView>& options) {
    std::vector<std::string> out;
    for (const AttachOptionView& o : options) out.push_back(o.label);
    return out;
}

}  // namespace

TEST(M107_UnitAbilityHelp, LeaderAndSupportAreInTheGame) {
    for (const char* name : {"Leader", "Support"}) {
        const std::optional<core::UnitAbility> a = core::parse_unit_ability(name);
        ASSERT_TRUE(a.has_value()) << name;
        const HelpEntry h = unit_ability_help(*a);
        EXPECT_EQ(h.title, name);
        EXPECT_EQ(h.rule, core::rule_number(*a));
        EXPECT_TRUE(h.in_this_game) << name;
        EXPECT_TRUE(plain_ascii(h.summary)) << h.summary;
        EXPECT_FALSE(contains(h.summary, "Not applied")) << name;
        EXPECT_TRUE(contains(h.summary, "19.01")) << h.summary;
    }
    const HelpEntry lone = unit_ability_help(*core::parse_unit_ability("Lone Operative"));
    EXPECT_TRUE(contains(lone.summary, "every model in it has it")) << lone.summary;
}

TEST(M107_ArmyBuilder, ALeaderIsAttachedToAUnitItCanLead) {
    ArmyBuilder b = builder();
    // The stock Chaos Space Marines: Legionaries 1, Chaos Lord 2, Terminators 3, Havocs 4, Legionaries 5.
    const std::vector<AttachOptionView> options = b.attach_options(Side::A, 1);
    EXPECT_EQ(labels(options), (std::vector<std::string>{"Not attached", "Legionaries 1", "Legionaries 5"}));
    EXPECT_TRUE(options[0].chosen);
    for (const AttachOptionView& o : options) EXPECT_FALSE(o.refusal.has_value()) << o.label;
    EXPECT_TRUE(b.attach_options(Side::A, 3).empty());  // the Havocs lead no unit
    EXPECT_EQ(b.set_attachment(Side::A, 1, 0), std::nullopt);
    EXPECT_EQ(b.list(Side::A).units[1].attached_to, std::optional<std::size_t>{0});
    EXPECT_TRUE(b.edited(Side::A));
    EXPECT_TRUE(b.attach_options(Side::A, 1)[1].chosen);
    EXPECT_TRUE(b.problems(Side::A).empty());
    // Refusals (rule-cited, nothing changes).
    const std::optional<std::string> havocs = b.set_attachment(Side::A, 3, 0);
    ASSERT_TRUE(havocs.has_value());
    EXPECT_TRUE(contains(*havocs, "19.01: Havocs has neither Leader (24.22) nor Support (24.34)")) << *havocs;
    const std::optional<std::string> terminators = b.set_attachment(Side::A, 1, 2);
    ASSERT_TRUE(terminators.has_value());
    EXPECT_TRUE(contains(*terminators, "19.01: Chaos Lord can't lead Chaos Terminator Squad")) << *terminators;
    EXPECT_EQ(b.list(Side::A).units[1].attached_to, std::optional<std::size_t>{0});
    // Not attached again.
    EXPECT_EQ(b.set_attachment(Side::A, 1, std::nullopt), std::nullopt);
    EXPECT_FALSE(b.list(Side::A).units[1].attached_to.has_value());
}

TEST(M107_ArmyBuilder, ASecondLeaderIsGreyedOutWithTheReason) {
    ArmyBuilder b = builder();
    ASSERT_EQ(b.set_attachment(Side::A, 1, 0), std::nullopt);
    ASSERT_EQ(b.duplicate_unit(Side::A, 1), std::nullopt);  // a second Chaos Lord at index 2, not attached
    EXPECT_FALSE(b.list(Side::A).units[2].attached_to.has_value());
    EXPECT_EQ(b.list(Side::A).units[1].attached_to, std::optional<std::size_t>{0});
    const std::vector<AttachOptionView> options = b.attach_options(Side::A, 2);
    ASSERT_EQ(options.size(), 3u);  // not attached, Legionaries 1, Legionaries 6
    ASSERT_TRUE(options[1].refusal.has_value());
    EXPECT_TRUE(contains(*options[1].refusal, "24.22")) << *options[1].refusal;
    EXPECT_FALSE(options[2].refusal.has_value());
    EXPECT_EQ(b.set_attachment(Side::A, 2, 5), std::nullopt);
    for (const BuilderProblem& p : b.problems(Side::A)) {  // only the points limit (a second Chaos Lord: 1,055 points)
        EXPECT_TRUE(contains(p.text, "D-079: the army costs")) << p.text;
    }
}

TEST(M107_ArmyBuilder, AttachmentsFollowTheirBodyguardsWhenUnitsAreRemovedOrCopied) {
    ArmyBuilder b = builder();
    ASSERT_EQ(b.set_attachment(Side::A, 1, 4), std::nullopt);  // the Chaos Lord leads Legionaries 5
    ASSERT_EQ(b.duplicate_unit(Side::A, 0), std::nullopt);       // a copy of Legionaries 1 at index 1
    EXPECT_EQ(b.list(Side::A).units[2].attached_to, std::optional<std::size_t>{5});
    ASSERT_EQ(b.remove_unit(Side::A, 0), std::nullopt);
    EXPECT_EQ(b.list(Side::A).units[1].attached_to, std::optional<std::size_t>{4});
    EXPECT_EQ(b.list(Side::A).units[4].unit_file, "data/units/chaos_chaos_space_marines/legionaries.json");
    ASSERT_EQ(b.remove_unit(Side::A, 4), std::nullopt);  // its bodyguard removed: not attached
    EXPECT_FALSE(b.list(Side::A).units[1].attached_to.has_value());
}

TEST(M107_ArmyBuilder, TheBattleAndTheSettingsKeepTheAttachment) {
    ArmyBuilder b = builder();
    ASSERT_EQ(b.set_attachment(Side::A, 1, 0), std::nullopt);
    ASSERT_EQ(b.set_attachment(Side::B, 4, 3), std::nullopt);  // the Hive Tyrant leads the Tyrant Guard
    const core::GameState gs = b.battle_state();
    const core::Unit& csm = gs.units[0];
    EXPECT_EQ(csm.attached.at(0).name, "Chaos Lord");
    EXPECT_EQ(unit_display_name(gs, csm.id), "Legionaries 1 + Chaos Lord");
    const core::Unit* guard = nullptr;
    for (const core::Unit& u : gs.units) {
        if (u.name == "Tyrant Guard") guard = &u;
    }
    ASSERT_NE(guard, nullptr);
    EXPECT_TRUE(contains(unit_display_name(gs, guard->id), "Tyrant Guard 4 + Hive Tyrant"));
    // The settings carry the lists with their attachments.
    ArmyBuilder again = builder();
    again.apply(b.settings());
    EXPECT_EQ(again.list(Side::A), b.list(Side::A));
    EXPECT_EQ(again.list(Side::B).units[4].attached_to, std::optional<std::size_t>{3});
}

TEST(M107_UnitNames, AnAttachedUnitIsNamedAsOneAndItsDatasheetListsItsParts) {
    core::GameState gs = fixture();
    EXPECT_EQ(unit_display_name(gs, core::UnitId{1}), "Legionaries + Chaos Lord");  // one unit a side: no number
    const DatasheetView v = datasheet_view(gs.units[0]);
    EXPECT_EQ(v.name, "Legionaries + Chaos Lord");
    EXPECT_EQ(v.models, "11/11 models");
    EXPECT_EQ(v.parts, (std::vector<std::string>{"Legionaries (bodyguard unit): 10 of 10 models",
                                                  "Chaos Lord (leader unit): 1 of 1 model"}));
    bool leader_ability = false;
    for (const DatasheetAbility& a : v.abilities) leader_ability = leader_ability || a.name == "Chaos Lord: Leader";
    EXPECT_TRUE(leader_ability);
    EXPECT_TRUE(contains(v.keywords, "Character"));
    // A unit that isn't attached shows as before.
    const DatasheetView plain = datasheet_view(wh40k::test::load_v1_scenario().units[0]);
    EXPECT_TRUE(plain.parts.empty());
    EXPECT_EQ(plain.name, "Intercessor Squad");
    // The log line of a destroyed part.
    EXPECT_TRUE(contains(format_event(core::event::AttachedPartDestroyed{core::UnitId{1}, "Chaos Lord", false}),
                         "The Chaos Lord of "));
    EXPECT_TRUE(contains(format_event(core::event::AttachedPartDestroyed{core::UnitId{1}, "Legionaries", true}),
                         "Every Legionaries model"));
}

TEST(M107_Session, AnAttachedUnitPlaysSavesAndLoads) {
    GameSession s = GameSession::new_game(fixture(), 107);
    for (int i = 0; i < 40 && !s.state().result; ++i) {
        const auto legal = core::legal_actions(s.state(), s.deciding_side());
        ASSERT_FALSE(legal.empty());
        ASSERT_TRUE(s.submit(legal.front()).ok());
    }
    const nlohmann::json save = s.to_save_json();
    const GameSession loaded = GameSession::from_save_json(save);
    EXPECT_EQ(loaded.state(), s.state());
    EXPECT_EQ(loaded.state().units[0].attached.at(0).name, "Chaos Lord");
}
