#pragma once

// M75 (D-082 part 1): the army builder behind the "Custom battle" screen. Each side builds an army list of its
// faction's datasheets (02.06, 02.07) for an Incursion battle (1000 points); the builder edits the two lists and
// shows what core's list rules say about them. Raylib- and ImGui-free; every rule comes from core's army list
// functions (D-024, D-079): points, problems, refusals, defaults and the battle itself. Client state only: nothing
// here is GameState until battle_state() builds the battle through core.

#include <array>
#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/faction_index.hpp"
#include "core/data/roster_import.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/state/army_rules.hpp"
#include "core/state/game_state.hpp"
#include "core/types/ids.hpp"
#include "settings.hpp"

namespace wh40k::client {

// The battle a custom game is built from: both armies (indexed by side), who takes the first turn and how the units
// are set up. "New game" rebuilds the battle from it (M75).
struct CustomBattleSetup {
    std::array<core::ArmyList, 2> armies;
    core::Side first_turn = core::Side::A;
    core::DeploymentMode deployment = core::DeploymentMode::Auto;
    // M133 (D-135): played as a mission-pack game (the first turn and deployment then come from its sequence).
    std::optional<core::MissionPackChoice> mission_pack;
    // M145 (D-147): the battle carries each side's rules inventory (GameState::army_rules), read by the pre-game notice
    // and the datasheet window's labels. Off by default here; the builder's "Army rules" checkbox is on by default.
    bool army_rules = false;
    friend bool operator==(const CustomBattleSetup&, const CustomBattleSetup&) = default;
};

// D-079: the custom battle's initial state (not started): core's custom_battle_scenario through build_game_state.
// Throws core::DataError when the setup can't be played (the same factions, an unknown faction, a list problem).
// D-084 (M86): with `mission` (a scenario file's "mission" block) the battle plays the objective mission.
// D-087 (M88): with `terrain` (a scenario file's "terrain" block) the battlefield has that terrain.
// M133 (D-135): a setup with a mission pack is core's mission_pack_battle_scenario instead (`mission` and `terrain`
// unused), its matrix, cards and layout read under `data_root`.
[[nodiscard]] core::GameState custom_battle_state(const CustomBattleSetup& setup,
                                                  const std::vector<core::Faction>& factions,
                                                  const core::DatasheetResolver& resolve,
                                                  const nlohmann::json* mission = nullptr,
                                                  const nlohmann::json* terrain = nullptr,
                                                  const std::filesystem::path& data_root = {});

// M133 (D-135): one of a matchup's layouts in the matrix, for the custom battle's layout combo.
struct LayoutOption {
    std::string path;  // relative to the data root, as the matrix lists it
    std::string name;  // the layout file's name ("Take and Hold Mirror: Layout 1")
    friend bool operator==(const LayoutOption&, const LayoutOption&) = default;
};

// A problem of one side's list, attached to its unit where it has one (army_problems), else to the army.
struct BuilderProblem {
    std::optional<std::size_t> unit;
    std::string text;  // rule-cited, as core gives it
    friend bool operator==(const BuilderProblem&, const BuilderProblem&) = default;
};

// "02.06: unit size 4 outside 5-5" -> "Unit size 4 outside 5-5 (02.06)": the plain words first, the rule after (for the
// screen's problem lists). Text without a leading citation is returned unchanged.
[[nodiscard]] std::string plain_first(const std::string& reason);

// One option of a wargear slot as the unit editor shows it.
struct OptionView {
    std::string name;
    int points = 0;                        // the option's own points (D-079), per model
    std::optional<std::string> refusal;    // D-079: why it can't be picked (greyed out); nullopt: pickable
    std::vector<std::string> weapons;      // what it gives a model ("2 heavy bolters": Heavy bolter)
};

struct SlotView {
    std::string name;
    std::vector<OptionView> options;
    std::optional<std::size_t> chosen;  // nullopt when the group's weapons don't fit the slots (02.07)
};

// A loadout group: `count` models of one type with the same weapons.
struct GroupView {
    std::string type;
    int count = 0;
    std::vector<std::string> weapons;
    std::vector<SlotView> slots;  // empty for a model type without options
    bool fits = true;             // the weapons decompose into the type's slots (02.07)
};

// A model type of the unit's datasheet with its count in the unit and its range (02.06).
struct ModelTypeView {
    std::string name;
    int min = 0;
    int max = 0;
    int count = 0;
    std::optional<std::string> unavailable;  // D-079: no playable loadout, and why
    bool has_options = false;                // its models have wargear slots
};

// One datasheet in the "Add unit" list.
struct AddUnitView {
    std::string unit_file;
    std::string name;
    int points = 0;      // its default unit's points (the cheapest way to add it), 0 without list data
    int copies = 0;      // copies in the list now
    int limit = 0;       // D-079: copies allowed at the battle size (25.03: Incursion 2, Strike Force 3; Battleline double)
    std::optional<std::string> refusal;  // why it can't be added now (the limit reached, no playable unit)
    // M140 (D-142): whether the engine loads the datasheet at all (greyed out when not, D-190 part 36), its
    // keywords and faction keywords (the search and the filter), and its coverage in words when the engine doesn't
    // play all of it ("1 weapon refused, 3 abilities not implemented"; empty: all of it).
    bool loads = true;
    std::vector<std::string> keywords;
    std::string coverage;
    // M182a (D-201): an allied unit's price in words (D-200: another catalogue's datasheet with allied points): "costs
    // 125 pts as an ally (110 in an Agents of the Imperium army)"; empty for a unit at its own price.
    std::string points_note;
};

// M140 (D-142): the add-unit list's search and filter. `search` matches a part of the name or of a keyword (any case);
// `keyword` keeps the datasheets with that keyword (empty: all); `playable_only` hides those that can't be added.
struct AddUnitFilter {
    std::string search;
    std::string keyword;
    bool playable_only = false;
    friend bool operator==(const AddUnitFilter&, const AddUnitFilter&) = default;
};

// M140 (D-142): one faction of the builder's faction list (core's faction_index): each faction catalogue, grouped by
// alliance, a Space Marine chapter under Space Marines.
struct FactionChoice {
    std::string id;
    std::string name;
    std::string alliance;
    bool chapter = false;     // listed under its parent
    int datasheets = 0;       // offered by its catalogue
    int detachments = 0;
    bool stock = false;       // it has stock lists (data/factions.json's: Chaos Space Marines, Tyranids)
    friend bool operator==(const FactionChoice&, const FactionChoice&) = default;
};

// A rule's name and whether a battle with army rules on applies it (the rules inventory's catalogue view: by the
// engine, a record or a hand-written rule), with the inventory's rule-cited reason.
struct RuleStatusView {
    std::string name;
    bool applied = false;
    std::string reason;
    friend bool operator==(const RuleStatusView&, const RuleStatusView&) = default;
};

// M140 (D-142): one of the catalogue's detachments in the roster's detachment list (25.04).
struct DetachmentView {
    std::string name;
    int dp = 0;
    std::vector<core::ForceDisposition> dispositions;  // the Companion's step 1
    bool three_dp = false;                             // 25.03: a 3DP detachment
    bool chosen = false;
    std::vector<RuleStatusView> rules;       // its rules, each with whether it is applied
    std::vector<RuleStatusView> stratagems;  // its stratagems, each with whether it is applied
    int enhancements = 0;            // the enhancements it offers
};

// M140 (D-142): what the roster records and its totals (25.01-25.04, the Companion's step 1). Empty (format1) for a
// format-1 list, which records none of it.
struct RosterView {
    bool format2 = false;
    std::string army_faction;                 // 25.02
    std::vector<std::string> army_factions;   // the catalogue's choices (D-140)
    std::vector<DetachmentView> detachments;  // every detachment of the catalogue, in its order
    int dp = 0;                               // the chosen detachments' DP (25.03)
    int dp_limit = 0;
    bool dp_over = false;                     // core's 25.03 DP problem (a 3DP detachment alone at Incursion is not)
    std::optional<core::ForceDisposition> disposition;      // recorded
    std::vector<core::ForceDisposition> dispositions_given; // by the chosen detachments (or the muster rule)
    std::string muster_rule;  // M144 (D-146): the army faction's muster rule ("Towering Example"); empty: none
    std::string warlord;                       // "Chaos Lord 2 (Chaos Lord)"; empty: none
    int enhancements = 0;                      // counted against the limit (the second and third of an Upgrade not)
    int enhancement_limit = 0;
};

// D-190 part 41: a force disposition a side could play on the mission pack, with why its army can't take it.
struct DispositionOptionView {
    core::ForceDisposition disposition = core::ForceDisposition::TakeAndHold;
    std::optional<std::string> refusal;
};

// M140 (D-142): a choice of the Warlord control (25.04): no Warlord, or a model type of a CHARACTER unit, with why it
// can't be picked (core's muster checks on the roster as it would be).
struct WarlordOptionView {
    std::optional<std::size_t> unit;
    std::string model;
    std::string label;
    std::optional<std::string> refusal;
    bool chosen = false;
};

// M140 (D-142): a choice of a unit's enhancement control (25.04): none, or an enhancement of a chosen detachment (on a
// model type of a CHARACTER unit, or an Upgrade on the whole of another unit), with its points, text and refusal.
struct EnhancementOptionView {
    std::optional<core::ArmyEnhancement> record;
    std::string label;
    int points = 0;
    bool upgrade = false;
    std::string text;
    std::optional<std::string> refusal;
    bool chosen = false;
    bool applied = false;  // a battle with army rules on applies its effect (the rules inventory's catalogue view)
};

// M162 (D-168): a choice of a unit's mark control (the Marks of Chaos, a detachment's muster rule): none, or a mark the
// rule lets the unit gain, with why it can't be picked (core's mark checks on the roster as it would be).
struct MarkOptionView {
    std::optional<std::string> mark;
    std::string label;
    std::optional<std::string> refusal;
    bool chosen = false;
};

// M168 (D-174): a detachment rule's muster selection the unit can be in (Keywords' Trygon CHARACTER, Masters of
// Misdirection's Infiltrators): the rule's name, whether the unit is selected, and why selecting it is refused.
struct SelectionOptionView {
    std::string rule;
    std::optional<std::string> refusal;
    bool chosen = false;
    // M182a (D-201): how a split divides the unit (D-199, LS1): "as equal a number of models as possible", "its Hunting
    // Wolves models form the second unit"; empty for a selection.
    std::string how;
};

// M140 (D-142): what of a list the engine doesn't play: its datasheets' refused weapons (D-071). M145 (D-147): and the
// rules its rules inventory lists as not applied, by kind, each name once. `line` sums it up for the side's column.
struct CoverageView {
    std::vector<std::string> refused_weapons;  // "Havocs: Lascannon (reason)"
    std::vector<std::string> army_rules;       // D-147: army rules (22.02)
    std::vector<std::string> abilities;        // datasheet and wargear abilities (and an unreadable core ability)
    std::vector<std::string> detachment_rules;
    std::vector<std::string> enhancements;
    std::vector<std::string> stratagems;  // D-147: the detachments' stratagems
    int applied = 0;                      // D-147: the inventory's rules applied (engine, record or hand-written)
    // M182a (D-201, M183's check): the builder's "Army rules" box is off, so the battle plays none of them.
    bool army_rules_off = false;
    std::string line;
};

// M107 (D-109): one choice of a leader or support unit's "Attached to" control: not attached (bodyguard nullopt) or a
// unit of the list its datasheet can lead (19.01), with why it can't be picked now (refusal: the unit leads another,
// or already has a leader or support unit, 24.22 / 24.34).
struct AttachOptionView {
    std::optional<std::size_t> bodyguard;
    std::string label;                   // "Not attached", "Legionaries 1"
    std::optional<std::string> refusal;  // rule-cited; nullopt: pickable
    bool chosen = false;
};

// An army file the Load combo offers.
struct ArmyFile {
    std::string path;     // relative to the data root, generic form ("data/armies/tyranids_incursion.json")
    std::string name;     // the list's name
    std::string faction;  // its faction id
    bool stock = false;   // a shipped list under data/armies (never overwritten)
};

// M141 (D-143): what the last import into a side brought: the file, its form, the entries it couldn't place and the
// roster's own points (a cross-check against the list's).
struct ImportReport {
    std::string file;
    core::RosterFormat format = core::RosterFormat::Ros;
    std::vector<core::RosterUnmatched> unmatched;
    std::optional<int> export_points;
};

class ArmyBuilder {
public:
    // Loads <data_root>/data/factions.json and the factions' stock armies. Side A starts on the first faction's stock
    // army and side B on the second's (Chaos Space Marines and Tyranids). Throws core::DataError if they can't be
    // loaded or there are fewer than two factions.
    // D-185 (item 1): with `stock_rosters` (the game's builder) the starting stock lists keep their rosters; without
    // (the default, D-142's start) they are format 1 until "Muster as a roster".
    explicit ArmyBuilder(std::filesystem::path data_root, bool stock_rosters = false);

    // ---- The settings (AppSettings::custom_battle) ----
    // An army missing from them, unreadable or of an unknown faction keeps the side's stock army.
    void apply(const CustomBattleSettings& settings);
    // The setup as settings: a side's army is left out (nullopt) while it equals that side's starting stock army.
    [[nodiscard]] CustomBattleSettings settings() const;

    // ---- Edits. Each returns nullopt when done, else why not (and changes nothing). ----
    // D-079 (no mirror matches): picking the other side's faction swaps the two sides' armies (the only way to change
    // factions while there are two); another faction gives the side that faction's stock army.
    std::optional<std::string> set_faction(core::Side side, const std::string& faction_id);
    std::optional<std::string> rename(core::Side side, const std::string& name);
    // A new unit of the datasheet with core's playable defaults (default_unit), appended and selected. Refused for a
    // datasheet of another faction, at the copy limit, or when no playable unit can be made (M173, D-180: or one a
    // detachment rule says the army cannot include). M211b (D-244): a unit that must join another (a Loyal Protector and a
    // COMMAND SQUAD, D-240) joins it at once when there is exactly one it can join, whichever of the two is added last.
    std::optional<std::string> add_unit(core::Side side, const std::string& unit_file);
    // M107 (D-109): a removed unit's leader and support units are no longer attached; the other attachments keep their
    // bodyguards. A copy is not attached (one leader per bodyguard, 24.22).
    std::optional<std::string> remove_unit(core::Side side, std::size_t unit);
    std::optional<std::string> duplicate_unit(core::Side side, std::size_t unit);  // inserted after it, at the limit refused
    // M107 (D-109): 19.01: attach a leader or support unit to a bodyguard unit of the list (nullopt: not attached).
    // Refused for a unit with neither Leader nor Support, a unit it can't lead, one that leads another unit, or a
    // bodyguard that already has a leader (or support) unit (core's attachment_problems).
    std::optional<std::string> set_attachment(core::Side side, std::size_t unit, std::optional<std::size_t> bodyguard);
    // M110 (D-112): 20.01: place the unit in strategic reserves (or not). Refused for a unit attached to another (it goes
    // with its bodyguard's flag); the 50% limit is one of problems() (core's reserves_problems), so a list over it shows
    // the reason and can't start.
    std::optional<std::string> set_reserves(core::Side side, std::size_t unit, bool reserves);
    // Whether the unit is in strategic reserves (its own flag, or its bodyguard's for an attached unit).
    [[nodiscard]] bool in_reserves(core::Side side, std::size_t unit) const;
    // M111 (D-113): 18.01: the unit starts embarked within the TRANSPORT unit at `transport` (or not). Refused for an
    // attached unit (it goes with its bodyguard) and by core's transport_problems for the unit on the list as it would
    // be (not a TRANSPORT, not eligible, no space left); a choice that leaves another problem (a DEDICATED TRANSPORT now
    // empty) is one of problems().
    std::optional<std::string> set_embarked_in(core::Side side, std::size_t unit, std::optional<std::size_t> transport);
    // The "Embarked in" choices for the unit: "Not embarked", then each other unit of the list whose datasheet has a
    // transport capacity, with its refusal. Empty when the list has no TRANSPORT (none of the factions' datasheets is
    // one), so the builder shows nothing new.
    [[nodiscard]] std::vector<AttachOptionView> embark_options(core::Side side, std::size_t unit) const;
    // 02.06: counts stay within each model type's min..max and the datasheet's maximum unit size. The unit may drop
    // below its minimum size while edited (so a model type can be swapped for another); that is a problem until fixed.
    std::optional<std::string> set_count(core::Side side, std::size_t unit, std::size_t group, int count);
    // One model of the model type with its default loadout (D-079): one more in a group that has that loadout, else a
    // new group (after the type's groups, or in the datasheet's model type order). Refused for an unavailable type, or
    // past the type's or the unit's maximum (02.06).
    std::optional<std::string> add_model_type(core::Side side, std::size_t unit, const std::string& type);
    // "+ another loadout": one model of the group moves into a new group of the same type and loadout right after it
    // (then its options can differ). Refused for a group of one model or a type without options.
    std::optional<std::string> split_group(core::Side side, std::size_t unit, std::size_t group);
    // The group's models join the first other group of the same model type (taking that group's loadout).
    std::optional<std::string> merge_group(core::Side side, std::size_t unit, std::size_t group);
    // The group's models leave the unit (refused if its model type would drop below its minimum, 02.06).
    std::optional<std::string> remove_group(core::Side side, std::size_t unit, std::size_t group);
    // D-079: the group's models take `option` in `slot`; a refused option can't be picked.
    std::optional<std::string> set_option(core::Side side, std::size_t unit, std::size_t group, std::size_t slot,
                                          std::size_t option);
    void reset_to_stock(core::Side side);
    // D-190 part 35: a random legal roster of the side's faction at the builder's battle size (core::random_roster_army,
    // D-144), unsaved. Refused (nothing changes) when none can be drawn.
    std::optional<std::string> random_list(core::Side side, std::uint64_t seed);
    // M116 (D-118): 25.03: the battle size of both lists. A side still on its stock list takes the faction's stock list
    // for the new size; an edited list keeps its units (now checked against the new size's points and unit limits).
    void set_battle_size(core::BattleSize size);
    [[nodiscard]] core::BattleSize battle_size() const;
    // Loads an army file (as given, else under the data root). Refused (nothing changes) for an unreadable file, an
    // unknown faction or the other side's faction (D-079: no mirror matches). M141 (D-143): a roster export
    // (is_roster_export) is imported instead (import_roster).
    std::optional<std::string> load(core::Side side, const std::filesystem::path& path);
    // ---- M141 (D-143): importing a roster exported by New Recruit or BattleScribe ----
    // Reads the export at `path` (a .ros, .rosz or New Recruit's JSON; as given, else under the data root) and makes it
    // the side's list: its faction made one of factions() (ensure_faction, by the export's catalogue id), the list a
    // format-2 list matched by BSData ids (core::import_roster), the builder's battle size the export's (25.03: both
    // lists, as set_battle_size). The list is unsaved (edited) and its problems are core's, as a hand-built list's.
    // Refused (nothing changes) for an unreadable export, a catalogue data/catalogues doesn't have, or the other side's
    // faction (D-079). What couldn't be placed is the side's import_report().
    std::optional<std::string> import_roster(core::Side side, const std::filesystem::path& path);
    // The import alone (nothing of the lists changes; the export's faction is made one of factions()).
    std::optional<std::string> read_import(const std::filesystem::path& path, core::RosterImport& out);
    // The side's last import, until its list is loaded, reset or its faction changed (nullopt: none).
    [[nodiscard]] const std::optional<ImportReport>& import_report(core::Side side) const {
        return reports_[core::side_index(side)];
    }
    // The exports Import offers: the .ros, .rosz and .json files in <data root>/rosters/, repo-relative and sorted.
    [[nodiscard]] std::vector<std::string> roster_files() const;
    // Writes the side's list. Refused for a path in <data root>/data/armies (the stock lists are never overwritten).
    std::optional<std::string> save(core::Side side, const std::filesystem::path& path);
    // <data root>/armies/<the list's name as a file name>.json, the folder created: the user's lists.
    std::optional<std::string> save_user(core::Side side);
    // D-183: the file save_user would replace (repo-relative) when it holds a list other than the one the side's list was
    // loaded from or last saved to (another army of the same name): the screen asks first. nullopt: nothing is lost.
    [[nodiscard]] std::optional<std::string> save_user_replaces(core::Side side) const;
    [[nodiscard]] std::filesystem::path user_army_path(core::Side side) const;

    void set_first_turn(core::Side side) { first_turn_ = side; }
    void set_deployment(core::DeploymentMode mode) { deployment_ = mode; }
    void set_play_mode(GameMode mode) { play_mode_ = mode; }
    void select(core::Side side, std::optional<std::size_t> unit);

    // ---- Views ----
    [[nodiscard]] const std::vector<core::Faction>& factions() const { return factions_; }
    [[nodiscard]] const core::DatasheetResolver& resolver() const { return resolve_; }
    [[nodiscard]] const std::filesystem::path& data_root() const { return data_root_; }
    [[nodiscard]] const core::ArmyList& list(core::Side side) const;
    [[nodiscard]] const core::Faction& faction(core::Side side) const;
    [[nodiscard]] core::Side first_turn() const { return first_turn_; }
    [[nodiscard]] core::DeploymentMode deployment() const { return deployment_; }
    [[nodiscard]] GameMode play_mode() const { return play_mode_; }
    [[nodiscard]] core::Side selected_side() const { return selected_side_; }
    [[nodiscard]] std::optional<std::size_t> selected_unit() const { return selected_unit_; }
    // Edited since the list was loaded, saved or reset.
    [[nodiscard]] bool edited(core::Side side) const { return edited_[core::side_index(side)]; }
    // Where the list was last loaded from or saved to (relative to the data root when under it); empty if neither.
    [[nodiscard]] const std::string& source(core::Side side) const { return source_[core::side_index(side)]; }

    // The datasheet of a unit of the list (nullopt if it can't be loaded).
    [[nodiscard]] std::optional<core::Datasheet> datasheet(core::Side side, std::size_t unit) const;
    // D-079: the army's points and one unit's (its copy surcharge counted from the units before it).
    [[nodiscard]] int points(core::Side side) const;
    [[nodiscard]] int unit_points(core::Side side, std::size_t unit) const;
    // M182a (D-201): the unit's allied price in words (AddUnitView::points_note's); empty at its own price.
    [[nodiscard]] std::string points_note(core::Side side, std::size_t unit) const;
    [[nodiscard]] int models(core::Side side, std::size_t unit) const;
    // D-079: army_problems, then battle_problems (both sides get those), in core's order.
    [[nodiscard]] std::vector<BuilderProblem> problems(core::Side side) const;
    // M144 (D-146): the notes of 25.04's restrictions that can't be checked (core::unverified_limits: BSData's unknown
    // category limits covering a unit of the list): "legality unverified". Never problems: they don't block Start.
    [[nodiscard]] std::vector<BuilderProblem> unverified(core::Side side) const;
    [[nodiscard]] std::vector<std::string> unit_problems(core::Side side, std::size_t unit) const;
    [[nodiscard]] std::vector<GroupView> groups(core::Side side, std::size_t unit) const;
    [[nodiscard]] std::vector<ModelTypeView> model_types(core::Side side, std::size_t unit) const;
    [[nodiscard]] std::vector<AddUnitView> add_list(core::Side side) const;
    // M107 (D-109): the "Attached to" control's choices for a leader or support unit ("Not attached" first, then each
    // unit of the list its datasheet can lead); empty for a unit with neither ability.
    [[nodiscard]] std::vector<AttachOptionView> attach_options(core::Side side, std::size_t unit) const;
    // M210 (D-240): the unit joins another instead of leading it (Loyal Protector): it counts as part of that unit.
    [[nodiscard]] bool joins_another(core::Side side, std::size_t unit) const;
    // "Legionaries 2": the datasheet name and the unit's position (the name alone in a one-unit list), as the screen
    // names units.
    [[nodiscard]] std::string unit_label(core::Side side, std::size_t unit) const;
    // The army files a side can load: stock lists then the user's, of the side's faction, sorted by path.
    [[nodiscard]] std::vector<ArmyFile> army_files(core::Side side) const;
    // D-190 part 35: an army file in a few words, telling lists of one name apart: "Incursion \u00b7 955" (a list without a
    // roster, which takes the builder's size: "955 points"). Read once per refresh_files; empty for an unreadable file.
    [[nodiscard]] const std::string& file_note(const ArmyFile& file) const;
    void refresh_files();  // re-reads the two folders (the screen calls it when it opens and after a save)

    // A one-unit battle holding just that unit (D-034's datasheet window needs a core::Unit); nullopt while the unit
    // has problems of its own or its datasheet can't be loaded.
    [[nodiscard]] std::optional<core::Unit> preview_unit(core::Side side, std::size_t unit) const;

    [[nodiscard]] bool can_start() const;
    // Why Start is disabled: the first problem, with its side ("Side B: ..."); nullopt when it can start.
    [[nodiscard]] std::optional<std::string> start_problem() const;
    [[nodiscard]] CustomBattleSetup setup() const;
    // The battle as a scenario (core's custom_battle_scenario of setup()), and its state (not started): what
    // custom_battle_state builds. Both throw core::DataError unless can_start().
    [[nodiscard]] nlohmann::json battle_scenario() const;
    // M145 (D-147): the battle carries each side's rules inventory (on by default: the batch's decision), and a side's
    // inventory now (core's side_inventory of its list; throws core::DataError when a datasheet can't be resolved).
    void set_army_rules(bool on) { army_rules_ = on; }
    [[nodiscard]] bool army_rules() const { return army_rules_; }
    [[nodiscard]] core::SideInventory inventory(core::Side side) const;
    [[nodiscard]] core::GameState battle_state() const;

    // D-084 (M86): the objective mission the battle plays: the "mission" block of a scenario file (the client gives it
    // data/scenarios/incursion_objectives_44x60.json's). Without one (the default) the battle is decided on points
    // destroyed (D-076), as before. load_mission throws core::DataError if the file has no mission.
    void load_mission(const std::filesystem::path& scenario_file);
    void set_mission(std::optional<nlohmann::json> mission) { mission_ = std::move(mission); }
    [[nodiscard]] const nlohmann::json* mission() const { return mission_ ? &*mission_ : nullptr; }

    // ---- M133 (D-135): the mission pack ----
    // Whether <data root>/data/missions/matrix.json was read (the custom battle screen offers the mission pack).
    [[nodiscard]] bool pack_available() const { return matrix_.has_value(); }
    // On (a choice: its layout must be one of the matrix's for its matchup) or off (nullopt: the objective mission or
    // points, as before). Refused (nothing changes) without the matrix or for a layout not of the matchup.
    std::optional<std::string> set_mission_pack(std::optional<core::MissionPackChoice> pack);
    // On with Take and Hold for both and the matchup's first layout (the screen's "Mission pack" choice).
    std::optional<std::string> use_mission_pack();
    // A side's force disposition (step 1); the layout becomes the new matchup's at the same place (1 to 3).
    std::optional<std::string> set_disposition(core::Side side, core::ForceDisposition disposition);
    // D-190 part 41: every disposition with why the side's army can't take it ("needs a different detachment"); a
    // format-1 list can take any (D-141).
    [[nodiscard]] std::vector<DispositionOptionView> disposition_options(core::Side side) const;
    // The matchup's `index`-th layout (step 3).
    std::optional<std::string> set_pack_layout(std::size_t index);
    [[nodiscard]] const std::optional<core::MissionPackChoice>& mission_pack() const { return pack_; }
    // The layouts of the matchup of the current dispositions, in the matrix's order (empty with the pack off).
    [[nodiscard]] std::vector<LayoutOption> pack_layouts() const;
    // The chosen layout's place among pack_layouts() (nullopt with the pack off).
    [[nodiscard]] std::optional<std::size_t> pack_layout_index() const;
    // The primary mission card a side plays (the matrix's card of its disposition against the other's): its name, from
    // the card file; empty with the pack off.
    [[nodiscard]] std::string pack_primary(core::Side side) const;

    // ---- M140 (D-142): every faction, the roster (format 2), the add-unit search, the coverage ----
    // Every faction catalogue, in the faction list's order (by alliance, chapters under their parent); read on the first
    // call (the catalogues without their datasheets). Without data/catalogues, data/factions.json's factions.
    [[nodiscard]] std::vector<FactionChoice> faction_choices() const;
    // Makes the faction `id` one of factions(): data/factions.json's, or a faction catalogue's (core's catalogue_faction,
    // read once). Refused for an id that is neither. set_faction, load and apply call it.
    std::optional<std::string> ensure_faction(const std::string& id);
    // Whether the side's list is format 2 (it records a roster: 25.01-25.04).
    [[nodiscard]] bool has_roster(core::Side side) const { return list(side).roster.has_value(); }
    // A format-1 list becomes format 2: the stock list's roster when its units are the faction's stock list's at the
    // battle size, else a roster with the first army faction keyword and nothing else chosen (25.01's problems then say
    // what it needs). Nothing for a list that has a roster.
    std::optional<std::string> start_roster(core::Side side);
    // 25.02: one of the catalogue's army faction keywords (D-140).
    std::optional<std::string> set_army_faction(core::Side side, const std::string& keyword);
    // 25.04: select (or deselect) a detachment of the faction's catalogue. Deselecting it drops the enhancements taken
    // from it (own decision). Its DP, its restrictions and the disposition it gives are problems(), not refusals.
    // A recorded force disposition the detachments no longer give is changed to one they give (the only one, or the
    // first of several), as is none at all; take_notice says so (fix_dependents). Also after set_army_faction.
    std::optional<std::string> set_detachment(core::Side side, const std::string& name, bool selected);
    // What the last edit changed for the player beside what they asked for ("Force disposition set to ..."), once:
    // empty after it is taken, or when nothing changed.
    [[nodiscard]] std::string take_notice();
    // The Companion's step 1: the disposition the roster records (nullopt: none). With the mission pack on, the side's
    // disposition in the pack follows it (set_disposition), so the two never disagree.
    std::optional<std::string> set_roster_disposition(core::Side side, std::optional<core::ForceDisposition> disposition);
    // 25.04: the Warlord: a model type of a unit of the list (nullopt: none). Refused for a unit or model type the list
    // doesn't have; whether it may be the Warlord is problems()' (and warlord_options' refusals).
    std::optional<std::string> set_warlord(core::Side side, std::optional<std::size_t> unit, const std::string& model = {});
    // 25.04: the unit's enhancement (nullopt: none). Refused for a format-1 list or a unit the list doesn't have.
    std::optional<std::string> set_enhancement(core::Side side, std::size_t unit,
                                               std::optional<core::ArmyEnhancement> enhancement);
    // M162 (D-168): the keyword the roster's muster rule makes the unit gain (the Marks of Chaos; nullopt: none). Refused
    // for a format-1 list or a unit the list doesn't have; whether it may gain it is problems()' (and mark_options').
    std::optional<std::string> set_mark(core::Side side, std::size_t unit, std::optional<std::string> mark);
    // "No mark" first, then each mark of the rule; empty without the rule or for a unit that gains none and has none.
    [[nodiscard]] std::vector<MarkOptionView> mark_options(core::Side side, std::size_t unit) const;
    // M168 (D-174): select the unit (or not) by a detachment rule's muster selection (ArmyUnit::selected). Refused for a
    // format-1 list or a unit the list doesn't have; whether it may be selected is problems()' (and selection_options').
    std::optional<std::string> set_selected(core::Side side, std::size_t unit, const std::string& rule, bool selected);
    // The roster's rules whose selection the unit can be in (and any that selected it); empty without one.
    [[nodiscard]] std::vector<SelectionOptionView> selection_options(core::Side side, std::size_t unit) const;
    // M181b (D-199, LS1): split the unit (or not) into two units in the Declare Battle Formations step (ArmyUnit::split)
    // by its datasheet's rule (Old Greymanes, Let Loose the Wolves). Refused for a format-1 list or a unit the list doesn't
    // have; whether it may be split is problems()' (and split_option's).
    std::optional<std::string> set_split(core::Side side, std::size_t unit, bool split);
    // The rule that can split the unit (its name, whether the list splits it, why it can't); nullopt without one.
    [[nodiscard]] std::optional<SelectionOptionView> split_option(core::Side side, std::size_t unit) const;
    [[nodiscard]] RosterView roster_view(core::Side side) const;
    // "No Warlord" first, then each model type of each CHARACTER unit.
    [[nodiscard]] std::vector<WarlordOptionView> warlord_options(core::Side side) const;
    // "No enhancement" first, then the chosen detachments' enhancements the unit could have; empty for a format-1 list.
    [[nodiscard]] std::vector<EnhancementOptionView> enhancement_options(core::Side side, std::size_t unit) const;
    // The add-unit list, searched and filtered. A format-2 list offers what its catalogue offers (25.04: units
    // available), sorted by name, those that don't load or can't be taken greyed with the reason; a format-1 list its
    // faction's datasheets (D-079) as add_list(side).
    [[nodiscard]] std::vector<AddUnitView> add_list(core::Side side, const AddUnitFilter& filter) const;
    // The keywords the add-unit filter offers for the side's faction (a fixed set of unit types and roles, those its
    // datasheets have).
    [[nodiscard]] std::vector<std::string> add_filter_keywords(core::Side side) const;
    [[nodiscard]] CoverageView coverage(core::Side side) const;

    // D-087 (M88): the terrain the battle is fought over: the "terrain" block of a scenario file (the client gives it
    // data/scenarios/incursion_terrain_44x60.json's, whose areas link to that mission's objectives). Without one (the
    // default) the battlefield is bare, as before. load_terrain throws core::DataError if the file has no terrain.
    void load_terrain(const std::filesystem::path& scenario_file);
    void set_terrain(std::optional<nlohmann::json> terrain) { terrain_ = std::move(terrain); }
    [[nodiscard]] const nlohmann::json* terrain() const { return terrain_ ? &*terrain_ : nullptr; }

private:
    void join_those_that_must(core::Side side);  // M211b (D-244)
    // M140 (D-142): what the add-unit list and the coverage read of a datasheet, read once (the resolver's datasheet).
    struct SheetInfo {
        bool loads = false;
        std::string name;
        std::vector<std::string> keywords;  // keywords and faction keywords
        bool list_building = false;
        std::optional<int> points;          // its default unit's (nullopt: no playable unit)
        std::vector<std::string> refused;   // "Lascannon (reason)": weapons the engine refuses (D-071)
        std::vector<std::string> abilities; // no typed core ability (a record may apply one)
        bool aircraft = false;
    };
    [[nodiscard]] const SheetInfo& sheet_info(const std::string& unit_file) const;
    [[nodiscard]] const core::Datasheet* sheet_ptr(const std::string& unit_file) const;  // nullptr: doesn't load
    [[nodiscard]] const core::Catalogue* catalogue(core::Side side) const;  // the faction's (nullptr: none)
    [[nodiscard]] const std::vector<core::FactionIndexEntry>& index() const;
    // M162/M168 (D-168, D-174): each unit's datasheet with the mark and the keywords its roster gives it (muster_sheet),
    // as army_problems reads them (nullopt: doesn't load).
    [[nodiscard]] std::vector<std::optional<core::Datasheet>> mustered_sheets(core::Side side,
                                                                             const core::ArmyList& l) const;
    // The new problems a trial list has against the side's list (muster_problems of each): unit `unit`'s and the army's.
    [[nodiscard]] std::optional<std::string> trial_refusal(core::Side side, const core::ArmyList& trial,
                                                           std::size_t unit) const;
    [[nodiscard]] AddUnitView add_view(core::Side side, const std::string& unit_file, const std::string& name) const;
    void sync_pack_disposition(core::Side side);  // the pack's disposition follows a roster that records one
    // D-185: the other way round: a roster records the pack's disposition for its side (a pack choice, not an edit of a
    // stock list; a list from the player's own file is then not saved).
    void adopt_pack_disposition(core::Side side);
    // D-190 part 41: the dispositions the side's roster gives (empty: no roster, or no detachment), whether the pack's
    // isn't one of them, and adopting the pack's where the army can take it, else moving the pack to one it can.
    [[nodiscard]] std::vector<core::ForceDisposition> given_dispositions(core::Side side) const;
    [[nodiscard]] bool disposition_refusal(core::Side side) const;
    void settle_pack_disposition(core::Side side);

    core::ArmyList& list_mut(core::Side side) { return armies_[core::side_index(side)]; }
    [[nodiscard]] const core::Faction* faction_of(const std::string& id) const;
    [[nodiscard]] core::ArmyList stock_list(const core::Faction& f) const;  // at battle_size_ (M116, D-118)
    [[nodiscard]] std::string stock_file(const core::Faction& f) const;     // its file
    // D-297: every stock list of the faction at battle_size_: stock_file, then the Incursion list of before the pair.
    [[nodiscard]] std::vector<std::string> stock_files(const core::Faction& f) const;
    [[nodiscard]] std::optional<std::string> check_unit(core::Side side, std::size_t unit) const;
    [[nodiscard]] std::optional<std::string> check_group(core::Side side, std::size_t unit, std::size_t group) const;
    // D-109: why `unit` can't be attached to `bodyguard` now (core's rules on the list as it would be); nullopt: it can.
    [[nodiscard]] std::optional<std::string> attach_refusal(core::Side side, std::size_t unit, std::size_t bodyguard) const;
    // M182a (D-201): each unit's datasheet as army_problems reads it for 19.01: in the role the army gives it (D-199,
    // LS2), and a leader's bodyguards with the roster's detachments, its enhancement and its records (roster_bodyguards:
    // D-140's pairings, D-168's marks, D-189's AT1); nullopt where it can't be loaded. A format-1 list: the datasheets.
    [[nodiscard]] std::vector<std::optional<core::Datasheet>> leading_sheets(core::Side side,
                                                                             const core::ArmyList& l) const;
    // M182a (D-201): `unit` (of datasheet `sheet`, `earlier` copies before it) at its allied price in words.
    [[nodiscard]] std::string allied_points_note(core::Side side, const core::Datasheet& sheet, const core::ArmyUnit& unit,
                                                 int earlier) const;
    // M181d (D-203): the copies before `unit` (of datasheet `sheet`) its copy surcharge counts (core::CopyCounter).
    [[nodiscard]] int earlier_copies(core::Side side, std::size_t unit, const core::Datasheet& sheet) const;
    [[nodiscard]] int copies(core::Side side, const std::string& unit_file) const;
    void touched(core::Side side);

    std::filesystem::path data_root_;
    bool stock_rosters_ = false;  // D-185 (item 1)
    std::optional<nlohmann::json> mission_;  // D-084 (M86)
    std::optional<nlohmann::json> terrain_;  // D-087 (M88)
    std::optional<core::MissionMatrix> matrix_;          // M133 (D-135): data/missions/matrix.json, when readable
    std::optional<core::MissionPackChoice> pack_;        // M133 (D-135)
    [[nodiscard]] std::string file_name(const std::string& path) const;  // a JSON file's "name" (cached)
    mutable std::map<std::string, std::string> names_;  // M133: file names read so far
    std::vector<core::Faction> factions_;
    core::DatasheetResolver resolve_;
    std::array<core::ArmyList, 2> armies_;
    std::array<core::ArmyList, 2> start_stock_;  // each side's starting stock army (settings() leaves it out)
    core::BattleSize battle_size_ = core::BattleSize::Incursion;  // M116 (D-118): 25.03, both lists
    std::array<bool, 2> edited_{false, false};
    std::array<std::string, 2> source_;
    std::array<std::optional<ImportReport>, 2> reports_;  // M141 (D-143)
    core::Side first_turn_ = core::Side::A;
    bool army_rules_ = true;  // M145 (D-147)
    core::DeploymentMode deployment_ = core::DeploymentMode::Auto;
    GameMode play_mode_ = GameMode::Hotseat;
    core::Side selected_side_ = core::Side::A;
    std::optional<std::size_t> selected_unit_;
    std::vector<ArmyFile> files_;
    mutable std::map<std::string, std::string> file_notes_;  // file_note's, by path
    // M140 (D-142): read once and kept (the copies of a builder share nothing but the resolver's datasheets).
    mutable std::optional<std::vector<core::FactionIndexEntry>> index_;
    mutable std::map<std::string, SheetInfo> sheet_info_;
    void fix_dependents(core::Side side);
    std::string notice_;
    // The rules inventory's catalogue view (core's roster_inventory, datasheet_inventory), by faction id (and
    // "<faction id>\n<unit file>" for a datasheet's), so the labels say what a battle with army rules on applies.
    [[nodiscard]] const std::vector<core::InventoryRule>& roster_rules(core::Side side) const;
    [[nodiscard]] const std::vector<core::InventoryRule>* sheet_rules(core::Side side, const std::string& unit_file) const;
    mutable std::map<std::string, std::vector<core::InventoryRule>> roster_rules_;
    mutable std::map<std::string, std::optional<std::vector<core::InventoryRule>>> sheet_rules_;
    mutable std::map<std::string, std::optional<core::Datasheet>> sheets_;
    struct ProblemCache {
        std::array<core::ArmyList, 2> armies;
        std::optional<core::MissionPackChoice> pack;
        std::vector<BuilderProblem> problems;
        std::vector<BuilderProblem> unverified;  // M144 (D-146)
    };
    mutable std::array<std::optional<ProblemCache>, 2> problem_cache_;
};

}  // namespace wh40k::client
