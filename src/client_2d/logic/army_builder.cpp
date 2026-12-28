#include "army_builder.hpp"

#include "core/data/attachment.hpp"

#include <algorithm>
#include <cctype>
#include <exception>
#include <map>
#include <system_error>
#include <utility>

#include "core/data/army_rules.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "core/data/muster.hpp"
#include "core/data/random_roster.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/model/unit_ability.hpp"
#include "datasheet_view.hpp"
#include "new_battle.hpp"
#include "pregame_notice.hpp"
#include "roster_file.hpp"
#include "word_case.hpp"

namespace wh40k::client {
namespace {

// A rule of the rules inventory's catalogue view, found by its key's kind, id and name; not found: not applied.
RuleStatusView rule_status(const std::vector<core::InventoryRule>& rules, core::RuleKind kind, const std::string& id,
                           const std::string& name) {
    for (const core::InventoryRule& r : rules) {
        if (r.key.kind == kind && r.key.id == id && r.key.name == name) {
            return RuleStatusView{name, core::is_applied(r.status), rule_reason_words(r.reason)};  // D-185: in words
        }
    }
    return RuleStatusView{name, false, "not in the rules inventory"};
}

// D-079 / M116 (D-118): the unit limit's refusal (an Incursion army's as before).
std::string limit_text(core::BattleSize size, int limit, const std::string& name) {
    return std::string(size == core::BattleSize::Incursion ? "D-079: an Incursion army" : "25.03 (D-118): a Strike Force army") +
           " may include at most " + std::to_string(limit) + " '" + name + "' units";
}

namespace fs = std::filesystem;
using core::Side;

// M140 (D-142): a format-2 list's unit limit (25.03 from the keywords, D-141) and its refusal, as army_problems words it.
int list_unit_limit(const core::ArmyList& list, const core::Datasheet& sheet) {
    return list.roster ? core::roster_unit_limit(sheet, list.battle_size) : core::unit_limit(sheet, list.battle_size);
}
std::string list_limit_text(const core::ArmyList& list, int limit, const std::string& name) {
    if (!list.roster) return limit_text(list.battle_size, limit, name);
    return "25.03: at " + std::string(core::battle_size_name(list.battle_size)) + " an army may include at most " +
           std::to_string(limit) + " '" + name + "' units";
}

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

bool icontains(const std::string& text, const std::string& part) { return lower(text).find(lower(part)) != std::string::npos; }

bool has_keyword(const std::vector<std::string>& keywords, const std::string& k) {
    return std::any_of(keywords.begin(), keywords.end(), [&](const std::string& x) { return lower(x) == lower(k); });
}

// The unit types and roles the add-unit filter offers (those the faction's datasheets have), in this order.
constexpr const char* kFilterKeywords[] = {"Character", "Epic Hero", "Battleline", "Dedicated Transport", "Infantry",
                                           "Mounted", "Beast", "Swarm", "Monster", "Vehicle", "Walker", "Fly",
                                           "Transport", "Psyker", "Fortification"};

std::string joined(const std::vector<std::string>& v) {
    std::string out;
    for (const std::string& x : v) out += (out.empty() ? "" : ", ") + x;
    return out;
}

// A datasheet without list-building data: docs/dev/coverage/datasheets.md says what the fetch tool couldn't read.
constexpr const char* kNoListData = "D-079: its models and weapons can't be chosen in the builder yet";
// A datasheet the engine doesn't load, or one with no file: the same report has the loader's reason.
constexpr const char* kNotLoaded = "D-142: the engine can't load this datasheet yet: some of its data is missing";

std::string counted(std::size_t n, const char* one, const char* many) {
    return std::to_string(n) + " " + (n == 1 ? one : many);
}

std::string side_label(Side side) { return side == Side::A ? "Side A" : "Side B"; }

bool is_citation_char(char c) {
    return std::isdigit(static_cast<unsigned char>(c)) != 0 || c == '.' || c == '-' || c == 'D' || c == ' ' ||
           c == '(' || c == ')' || c == ',';
}

// The group's slot choices: its weapons' decomposition, else (weapons that don't fit) the type's default loadout's.
std::optional<std::vector<std::size_t>> current_options(const core::Datasheet& sheet, const core::ModelWargear& w,
                                                        const core::ArmyModelGroup& g) {
    core::SlotFit fit = core::loadout_fits_slots(w, g.weapons);
    if (fit.fits()) return fit.options;
    if (const auto weapons = core::default_model_weapons(sheet, g.type)) {
        fit = core::loadout_fits_slots(w, *weapons);
        if (fit.fits()) return fit.options;
    }
    return std::nullopt;
}

bool same_path(const fs::path& a, const fs::path& b) {
    std::error_code ec1;
    std::error_code ec2;
    const fs::path ca = fs::weakly_canonical(a, ec1);
    const fs::path cb = fs::weakly_canonical(b, ec2);
    if (ec1 || ec2) return a.lexically_normal() == b.lexically_normal();
    return ca == cb;
}

}  // namespace

core::GameState custom_battle_state(const CustomBattleSetup& setup, const std::vector<core::Faction>& factions,
                                    const core::DatasheetResolver& resolve, const nlohmann::json* mission,
                                    const nlohmann::json* terrain, const fs::path& data_root) {
    if (setup.mission_pack) {
        // M133 (D-135): the mission pack's sequence decides the first turn and the set-up (D-128).
        nlohmann::json scenario =
            core::mission_pack_battle_scenario(setup.armies[0], setup.armies[1], factions, resolve, *setup.mission_pack);
        if (setup.army_rules) core::add_army_rules(scenario, setup.armies[0], setup.armies[1], factions, resolve);
        return core::build_game_state(scenario, resolve, [&data_root](const std::string& file) {
            return core::read_json_file(data_root / file);
        });
    }
    nlohmann::json scenario = core::custom_battle_scenario(setup.armies[0], setup.armies[1], setup.first_turn, factions,
                                                           resolve, setup.deployment, mission, terrain);
    if (setup.army_rules) core::add_army_rules(scenario, setup.armies[0], setup.armies[1], factions, resolve);  // D-147
    return core::build_game_state(scenario, resolve);
}

std::string plain_first(const std::string& reason) {
    // A leading citation: "02.06: ", "D-079: ", "02.07 (D-079): ", "24.10: " ...
    const std::size_t colon = reason.find(": ");
    if (colon == std::string::npos || colon == 0 || colon > 16) return reason;
    const std::string cite = reason.substr(0, colon);
    if (!std::all_of(cite.begin(), cite.end(), is_citation_char)) return reason;
    if (std::none_of(cite.begin(), cite.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; })) {
        return reason;
    }
    std::string text = reason.substr(colon + 2);
    if (text.empty()) return reason;
    text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));
    return text + " (" + cite + ")";
}

// ---- Construction and settings ----

ArmyBuilder::ArmyBuilder(fs::path data_root, bool stock_rosters)
    : data_root_(std::move(data_root)),
      stock_rosters_(stock_rosters),
      factions_(core::load_factions(data_root_)),
      resolve_(core::caching_datasheet_resolver(data_root_)) {
    factions_.reserve(64);  // M140 (D-142): ensure_faction appends the catalogues' factions
    if (factions_.size() < 2) throw core::DataError("D-079: a custom battle needs two factions in data/factions.json");
    for (const Side side : {Side::A, Side::B}) {
        const std::size_t i = core::side_index(side);
        armies_[i] = stock_list(factions_[i]);
        start_stock_[i] = armies_[i];
        source_[i] = stock_file(factions_[i]);
    }
    refresh_files();
    // M133 (D-135): the mission pack is offered when its matrix can be read.
    try {
        matrix_ = core::parse_mission_matrix(core::read_json_file(data_root_ / core::MissionPackChoice{}.matrix),
                                             "matrix '" + core::MissionPackChoice{}.matrix + "'");
    } catch (const std::exception&) {
        matrix_.reset();
    }
}

void ArmyBuilder::apply(const CustomBattleSettings& settings) {
    battle_size_ = settings.battle_size;  // M116 (D-118)
    std::array<bool, 2> stock{};
    for (const Side side : {Side::A, Side::B}) {
        const std::size_t i = core::side_index(side);
        const std::optional<core::ArmyList>& saved = side == Side::A ? settings.army_a : settings.army_b;
        if (saved) (void)ensure_faction(saved->faction);  // M140 (D-142): any faction catalogue
        if (saved && faction_of(saved->faction) != nullptr) {
            armies_[i] = *saved;
            armies_[i].battle_size = battle_size_;
            source_[i].clear();
        } else {
            armies_[i] = stock_list(factions_[i]);
            source_[i] = stock_file(factions_[i]);
            stock[i] = true;
        }
        edited_[i] = false;
    }
    first_turn_ = settings.first_turn;
    deployment_ = settings.deployment;
    play_mode_ = settings.play_mode;
    selected_side_ = Side::A;
    selected_unit_.reset();
    // M133 (D-135): a pack the matrix no longer offers (another layout, no matrix) is off.
    if (set_mission_pack(settings.mission_pack)) pack_.reset();
    // D-185: a side left on its stock list (its roster now kept) records the pack's disposition, as picking it does.
    // A saved list keeps its own unless its army can't take the pack's (D-190 part 41: a saved refused choice moves).
    for (const Side side : {Side::A, Side::B}) {
        if (stock[core::side_index(side)] || disposition_refusal(side)) settle_pack_disposition(side);
    }
}

CustomBattleSettings ArmyBuilder::settings() const {
    CustomBattleSettings s;
    // M116 (D-118): a side is left out while it is its starting faction's stock army at the battle size. D-185: with
    // the pack's disposition in its roster (a pack choice, which apply() records again), so it stays the stock army.
    const auto stock_at_size = [&](std::size_t i) {
        core::ArmyList stock = battle_size_ == core::BattleSize::Incursion ? start_stock_[i] : stock_list(factions_[i]);
        if (pack_ && stock.roster) stock.roster->disposition = pack_->dispositions[i];
        return stock;
    };
    if (armies_[0] != stock_at_size(0)) s.army_a = armies_[0];
    if (armies_[1] != stock_at_size(1)) s.army_b = armies_[1];
    s.battle_size = battle_size_;
    s.first_turn = first_turn_;
    s.deployment = deployment_;
    s.play_mode = play_mode_;
    s.mission_pack = pack_;  // M133 (D-135)
    return s;
}

// ---- M133 (D-135): the mission pack ----

std::string ArmyBuilder::file_name(const std::string& path) const {
    if (const auto it = names_.find(path); it != names_.end()) return it->second;
    std::string name = fs::path(path).stem().string();
    try {
        const nlohmann::json j = core::read_json_file(data_root_ / path);
        if (j.is_object() && j.contains("name") && j.at("name").is_string()) name = j.at("name").get<std::string>();
    } catch (const std::exception&) {
        // the file's stem stands in for an unreadable file (the battle itself then fails with the reason)
    }
    names_.emplace(path, name);
    return name;
}

std::optional<std::string> ArmyBuilder::set_mission_pack(std::optional<core::MissionPackChoice> pack) {
    if (!pack) {
        pack_.reset();
        return std::nullopt;
    }
    if (!matrix_) return "D-135: the mission pack's matrix (" + core::MissionPackChoice{}.matrix + ") can't be read";
    if (pack->matrix != core::MissionPackChoice{}.matrix) return "D-135: the mission pack is played from " +
                                                                 core::MissionPackChoice{}.matrix;
    const std::vector<std::string>* listed = core::matchup_layouts(*matrix_, pack->dispositions[0], pack->dispositions[1]);
    if (listed == nullptr || std::find(listed->begin(), listed->end(), pack->layout) == listed->end()) {
        return "D-128: '" + pack->layout + "' is not one of the matrix's layouts for " +
               std::string(core::force_disposition_title(pack->dispositions[0])) + " against " +
               std::string(core::force_disposition_title(pack->dispositions[1]));
    }
    pack_ = std::move(pack);
    return std::nullopt;
}

std::optional<std::string> ArmyBuilder::use_mission_pack() {
    if (pack_) return std::nullopt;
    core::MissionPackChoice p;
    if (matrix_) {
        if (const auto* listed = core::matchup_layouts(*matrix_, p.dispositions[0], p.dispositions[1]);
            listed != nullptr && !listed->empty()) {
            p.layout = listed->front();
        }
    }
    if (auto refused = set_mission_pack(p)) return refused;
    // M140 (D-142): a roster's recorded disposition is the side's in the pack.
    for (const Side side : {Side::A, Side::B}) sync_pack_disposition(side);
    return std::nullopt;
}

std::optional<std::string> ArmyBuilder::set_disposition(Side side, core::ForceDisposition disposition) {
    if (!pack_) return std::string("D-135: the battle is not played on the mission pack");
    core::MissionPackChoice p = *pack_;
    p.dispositions[core::side_index(side)] = disposition;
    const std::size_t place = pack_layout_index().value_or(0);
    const auto* listed = core::matchup_layouts(*matrix_, p.dispositions[0], p.dispositions[1]);
    if (listed == nullptr || listed->empty()) {
        return "D-128: the matrix has no layout for " + std::string(core::force_disposition_title(p.dispositions[0])) +
               " against " + std::string(core::force_disposition_title(p.dispositions[1]));
    }
    p.layout = (*listed)[std::min(place, listed->size() - 1)];
    if (auto refused = set_mission_pack(p)) return refused;
    // D-185: the pack's disposition is the roster's (D-141 checks them equal), so picking one on the pack records it in
    // the side's roster too (the stock rosters start every custom battle now, item 1).
    adopt_pack_disposition(side);
    return std::nullopt;
}

std::vector<core::ForceDisposition> ArmyBuilder::given_dispositions(Side side) const {
    const core::Catalogue* c = catalogue(side);
    if (c == nullptr || !has_roster(side)) return {};
    const core::ArmyRoster& r = *list(side).roster;
    return core::roster_dispositions(*c, r.army_faction, std::span<const std::string>(r.detachments));
}

std::vector<DispositionOptionView> ArmyBuilder::disposition_options(Side side) const {
    const std::vector<core::ForceDisposition> given = given_dispositions(side);
    const core::Catalogue* c = catalogue(side);
    const core::MusterRule* rule =
        has_roster(side) && c != nullptr ? core::muster_rule(*c, list(side).roster->army_faction) : nullptr;
    std::vector<DispositionOptionView> out;
    for (const core::ForceDisposition d : core::kForceDispositions) {
        DispositionOptionView v{d, std::nullopt};
        if (has_roster(side) && std::find(given.begin(), given.end(), d) == given.end()) {
            v.refusal = rule != nullptr ? "set by " + rule->rule
                        : given.empty() ? std::string("needs a detachment")
                                        : std::string("needs a different detachment");
        }
        out.push_back(std::move(v));
    }
    return out;
}

// Whether the pack's disposition for the side is one its army's detachments don't give, though they give another.
bool ArmyBuilder::disposition_refusal(Side side) const {
    const std::vector<core::ForceDisposition> given = given_dispositions(side);
    return pack_ && !given.empty() &&
           std::find(given.begin(), given.end(), pack_->dispositions[core::side_index(side)]) == given.end();
}

void ArmyBuilder::settle_pack_disposition(Side side) {
    if (!disposition_refusal(side)) {
        adopt_pack_disposition(side);
        return;
    }
    const std::vector<core::ForceDisposition> given = given_dispositions(side);
    const std::optional<core::ForceDisposition> own = list(side).roster->disposition;
    const bool keeps = own && std::find(given.begin(), given.end(), *own) != given.end();
    (void)set_disposition(side, keeps ? *own : given.front());
}

void ArmyBuilder::adopt_pack_disposition(Side side) {
    if (!pack_ || !has_roster(side)) return;
    const core::ForceDisposition disposition = pack_->dispositions[core::side_index(side)];
    if (list(side).roster->disposition != disposition) {
        list_mut(side).roster->disposition = disposition;  // a pack choice: a stock list stays one (not edited)
        // A list from a file of the player's own now differs from it, so it is "not saved" (D-190 part 41).
        const std::string& source = source_[core::side_index(side)];
        const std::vector<std::string> stock = stock_files(faction(side));
        if (!source.empty() && std::find(stock.begin(), stock.end(), source) == stock.end()) touched(side);
    }
}

std::optional<std::string> ArmyBuilder::set_pack_layout(std::size_t index) {
    if (!pack_) return std::string("D-135: the battle is not played on the mission pack");
    const std::vector<LayoutOption> layouts = pack_layouts();
    if (index >= layouts.size()) return "D-128: the matchup has " + std::to_string(layouts.size()) + " layouts";
    core::MissionPackChoice p = *pack_;
    p.layout = layouts[index].path;
    return set_mission_pack(p);
}

std::vector<LayoutOption> ArmyBuilder::pack_layouts() const {
    std::vector<LayoutOption> out;
    if (!pack_ || !matrix_) return out;
    if (const auto* listed = core::matchup_layouts(*matrix_, pack_->dispositions[0], pack_->dispositions[1])) {
        for (const std::string& path : *listed) out.push_back(LayoutOption{path, file_name(path)});
    }
    return out;
}

std::optional<std::size_t> ArmyBuilder::pack_layout_index() const {
    if (!pack_) return std::nullopt;
    const std::vector<LayoutOption> layouts = pack_layouts();
    for (std::size_t i = 0; i < layouts.size(); ++i) {
        if (layouts[i].path == pack_->layout) return i;
    }
    return std::nullopt;
}

std::string ArmyBuilder::pack_primary(Side side) const {
    if (!pack_ || !matrix_) return {};
    const std::size_t own = static_cast<std::size_t>(pack_->dispositions[core::side_index(side)]);
    const std::size_t opp = static_cast<std::size_t>(pack_->dispositions[core::side_index(core::opponent(side))]);
    return file_name(matrix_->primaries[own][opp]);
}

// ---- Helpers ----

const core::Faction* ArmyBuilder::faction_of(const std::string& id) const { return core::find_faction(factions_, id); }

std::string ArmyBuilder::stock_file(const core::Faction& f) const {
    // M116 (D-118): the faction's stock Strike Force roster at Strike Force (its Incursion roster if it has none).
    if (battle_size_ == core::BattleSize::StrikeForce && !f.strike_force_army.empty()) return f.strike_force_army;
    // D-297: the game's builder (stock_rosters) starts on the matched pair at Incursion.
    if (stock_rosters_ && battle_size_ == core::BattleSize::Incursion && !f.starting_army.empty()) return f.starting_army;
    return f.default_army;
}

std::vector<std::string> ArmyBuilder::stock_files(const core::Faction& f) const {
    std::vector<std::string> out;
    if (std::string file = stock_file(f); !file.empty()) out.push_back(std::move(file));
    // D-297: the lists of before the matched pair stay stock lists at Incursion.
    if (battle_size_ == core::BattleSize::Incursion && !f.default_army.empty() &&
        std::find(out.begin(), out.end(), f.default_army) == out.end()) {
        out.push_back(f.default_army);
    }
    return out;
}

core::ArmyList ArmyBuilder::stock_list(const core::Faction& f) const {
    if (stock_file(f).empty()) {
        // M140 (D-142): a faction catalogue without stock lists starts on an empty format-2 list: its roster notes the
        // first army faction keyword (25.02), and its problems say what else it needs.
        core::ArmyList l;
        l.name = f.name;
        l.faction = f.id;
        l.battle_size = battle_size_;
        l.roster = core::ArmyRoster{};
        if (f.loaded.data != nullptr && !core::army_faction_keywords(*f.loaded.data).empty()) {
            l.roster->army_faction = core::army_faction_keywords(*f.loaded.data).front();
        }
        return l;
    }
    // M139 (D-141): the stock list's units without its roster (format 1), the start D-142 kept. D-185 (the playability
    // review's item 1): the game's builder (stock_rosters) starts on the stock list as mustered, its roster included,
    // so its detachment and army rules are in play from the first game, with no "Muster as a roster" step.
    core::ArmyList l = core::load_army(data_root_ / stock_file(f));
    if (!stock_rosters_) l.roster.reset();
    l.battle_size = battle_size_;
    return l;
}

void ArmyBuilder::set_battle_size(core::BattleSize size) {
    if (size == battle_size_) return;
    std::array<bool, 2> stock{};
    for (const Side side : {Side::A, Side::B}) {
        const std::size_t i = core::side_index(side);
        const std::vector<std::string> files = stock_files(faction(side));
        // A faction without a stock file (D-142) has "" for one, as a list kept in the settings has for its source: only
        // the empty roster such a faction starts on is its stock list, never an army (D-190 part 35).
        const bool on_stock = files.empty() ? source_[i].empty() && armies_[i] == stock_list(faction(side))
                                            : std::find(files.begin(), files.end(), source_[i]) != files.end();
        stock[i] = !edited_[i] && on_stock;
    }
    battle_size_ = size;
    for (const Side side : {Side::A, Side::B}) {
        const std::size_t i = core::side_index(side);
        if (stock[i]) {
            armies_[i] = stock_list(faction(side));  // the stock list for the new size
            source_[i] = stock_file(faction(side));
            settle_pack_disposition(side);  // D-185: its roster keeps the pack's disposition, if it can take it
            if (selected_side_ == side) selected_unit_.reset();
        } else {
            armies_[i].battle_size = size;
            touched(side);
        }
    }
}

core::BattleSize ArmyBuilder::battle_size() const { return battle_size_; }

const core::ArmyList& ArmyBuilder::list(Side side) const { return armies_[core::side_index(side)]; }

const core::Faction& ArmyBuilder::faction(Side side) const {
    const core::Faction* f = faction_of(list(side).faction);
    // A list always holds a known faction (apply, load and set_faction keep it so).
    return f != nullptr ? *f : factions_[core::side_index(side)];
}

std::optional<std::string> ArmyBuilder::check_unit(Side side, std::size_t unit) const {
    if (unit >= list(side).units.size()) return "no unit " + std::to_string(unit + 1) + " in " + side_label(side) + "'s list";
    return std::nullopt;
}

std::optional<std::string> ArmyBuilder::check_group(Side side, std::size_t unit, std::size_t group) const {
    if (auto p = check_unit(side, unit)) return p;
    if (group >= list(side).units[unit].models.size()) return "no such model group";
    return std::nullopt;
}

int ArmyBuilder::copies(Side side, const std::string& unit_file) const {
    const auto& units = list(side).units;
    if (!has_roster(side)) {
        return static_cast<int>(
            std::count_if(units.begin(), units.end(), [&](const core::ArmyUnit& u) { return u.unit_file == unit_file; }));
    }
    // 25.03 "the number of units with the same datasheet name" (a roster's limit, as muster_problems counts it): a
    // catalogue can offer two files of one name. A file that doesn't load is named by its path (sheet_info).
    const std::string& name = sheet_info(unit_file).name;
    return static_cast<int>(std::count_if(units.begin(), units.end(), [&](const core::ArmyUnit& u) {
        return u.unit_file == unit_file || sheet_info(u.unit_file).name == name;
    }));
}

void ArmyBuilder::touched(Side side) { edited_[core::side_index(side)] = true; }

std::optional<core::Datasheet> ArmyBuilder::datasheet(Side side, std::size_t unit) const {
    if (check_unit(side, unit)) return std::nullopt;
    try {
        return resolve_(list(side).units[unit].unit_file);
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

// ---- Edits ----

std::optional<std::string> ArmyBuilder::set_faction(Side side, const std::string& faction_id) {
    if (auto refused = ensure_faction(faction_id)) return refused;  // M140 (D-142)
    const core::Faction* f = faction_of(faction_id);
    if (f == nullptr) return "D-079: no faction '" + faction_id + "'";
    const std::size_t i = core::side_index(side);
    const std::size_t o = 1 - i;
    if (armies_[i].faction == faction_id) return std::nullopt;
    if (armies_[o].faction == faction_id) {
        // D-079 (no mirror matches): the sides swap armies.
        std::swap(armies_[i], armies_[o]);
        std::swap(edited_[i], edited_[o]);
        std::swap(source_[i], source_[o]);
        std::swap(reports_[i], reports_[o]);
        selected_unit_.reset();
        // D-190 part 41: each side's disposition in the pack is its new army's.
        for (const Side s : {Side::A, Side::B}) sync_pack_disposition(s);
        return std::nullopt;
    }
    armies_[i] = stock_list(*f);
    edited_[i] = false;
    source_[i] = stock_file(*f);
    reports_[i].reset();
    if (selected_side_ == side) selected_unit_.reset();
    sync_pack_disposition(side);
    return std::nullopt;
}

std::optional<std::string> ArmyBuilder::ensure_faction(const std::string& id) {
    if (faction_of(id) != nullptr) return std::nullopt;
    const core::FactionIndexEntry* entry = core::find_index_entry(index(), id);
    if (entry == nullptr) return "D-142: no faction '" + id + "' (data/factions.json or data/catalogues)";
    try {
        if (factions_.size() == factions_.capacity()) factions_.reserve(factions_.size() + 64);
        factions_.push_back(core::catalogue_faction(data_root_, *entry));
    } catch (const std::exception& e) {
        return std::string("D-142: ") + e.what();
    }
    return std::nullopt;
}

std::optional<std::string> ArmyBuilder::rename(Side side, const std::string& name) {
    if (list(side).name == name) return std::nullopt;
    list_mut(side).name = name;
    touched(side);
    return std::nullopt;
}

std::optional<std::string> ArmyBuilder::add_unit(Side side, const std::string& unit_file) {
    const core::Faction& f = faction(side);
    if (has_roster(side)) {
        // M140 (D-142): 25.04: a datasheet the catalogue offers, available with the chosen detachments.
        const core::Catalogue* c = catalogue(side);
        if (c == nullptr) return "25.02 (D-141): faction '" + f.id + "' has no catalogue";
        const auto offered = std::find_if(c->datasheets.begin(), c->datasheets.end(),
                                          [&](const core::CatalogueDatasheet& d) { return d.path == unit_file; });
        if (offered == c->datasheets.end()) {
            return "25.04 (D-140): '" + unit_file + "' is not a datasheet " + f.name + " offers";
        }
        if (auto why = core::unit_availability_problem(*c, std::span<const std::string>(list(side).roster->detachments),
                                                       *offered)) {
            return why;
        }
    } else if (std::find(f.unit_files.begin(), f.unit_files.end(), unit_file) == f.unit_files.end()) {
        return "D-079: '" + unit_file + "' is not a " + f.name + " datasheet";
    }
    core::Datasheet sheet;
    try {
        sheet = resolve_(unit_file);
    } catch (const std::exception& e) {
        return std::string("D-079: ") + e.what();
    }
    if (has_roster(side)) {
        // M173 (D-180, AS1): a unit the army cannot include (as the add-unit list greys it).
        if (auto why = core::inclusion_problem(core::roster_muster_parts(f, list(side)), sheet)) return why;
    }
    if (sheet.list_building && copies(side, unit_file) >= list_unit_limit(list(side), sheet)) {
        return list_limit_text(list(side), list_unit_limit(list(side), sheet), sheet.name);
    }
    std::optional<core::ArmyUnit> unit = core::default_unit(sheet, unit_file);
    if (!unit) return "D-079: no playable '" + sheet.name + "' unit can be made";
    // M114 (D-116): 23.01: an AIRCRAFT unit must be placed in strategic reserves, so it is added there.
    if (std::any_of(sheet.keywords.begin(), sheet.keywords.end(), [](const std::string& k) {
            return k.size() == 8 && std::equal(k.begin(), k.end(), "aircraft", [](char x, char y) {
                       return std::tolower(static_cast<unsigned char>(x)) == y;
                   });
        })) {
        unit->reserves = true;
    }
    list_mut(side).units.push_back(std::move(*unit));
    touched(side);
    select(side, list(side).units.size() - 1);
    // D-280 (the playtest of 2026-12-26): a roster with no Warlord yet takes the first unit that may be one, so a new
    // list isn't refused for a Warlord the player didn't know to pick; the Warlord control still changes it.
    if (has_roster(side) && !list(side).roster->warlord) {
        const std::size_t added = list(side).units.size() - 1;
        for (const WarlordOptionView& o : warlord_options(side)) {
            if (o.unit == added && !o.refusal) {
                list_mut(side).roster->warlord = core::ArmyWarlord{added, o.model};
                break;
            }
        }
    }
    join_those_that_must(side);
    return std::nullopt;
}

void ArmyBuilder::join_those_that_must(Side side) {
    for (std::size_t i = 0; i < list(side).units.size(); ++i) {
        if (list(side).units[i].attached_to) continue;
        const std::vector<std::optional<core::Datasheet>> sheets = leading_sheets(side, list(side));
        if (!sheets[i] || !sheets[i]->joins || !sheets[i]->joins->must) continue;
        std::vector<std::size_t> open;
        for (const AttachOptionView& o : attach_options(side, i)) {
            if (o.bodyguard && !o.refusal) open.push_back(*o.bodyguard);
        }
        if (open.size() != 1) continue;  // none yet, or the player's choice
        list_mut(side).units[i].attached_to = open.front();
        touched(side);
    }
}

std::optional<std::string> ArmyBuilder::remove_unit(Side side, std::size_t unit) {
    if (auto p = check_unit(side, unit)) return p;
    auto& units = list_mut(side).units;
    units.erase(units.begin() + static_cast<std::ptrdiff_t>(unit));
    // M139 (D-141): a format-2 roster's Warlord follows its unit (and is gone with it: 25.01 then reports it).
    if (std::optional<core::ArmyRoster>& roster = list_mut(side).roster; roster && roster->warlord) {
        if (roster->warlord->unit == unit) {
            roster->warlord.reset();
        } else if (roster->warlord->unit > unit) {
            --roster->warlord->unit;
        }
    }
    for (core::ArmyUnit& u : units) {  // D-109: the attachments follow their bodyguards
        // M111 (D-113): and the embarked units their TRANSPORTs.
        if (u.embarked_in) {
            if (*u.embarked_in == unit) {
                u.embarked_in.reset();
            } else if (*u.embarked_in > unit) {
                --*u.embarked_in;
            }
        }
        if (!u.attached_to) continue;
        if (*u.attached_to == unit) {
            u.attached_to.reset();
        } else if (*u.attached_to > unit) {
            --*u.attached_to;
        }
    }
    touched(side);
    if (selected_side_ == side && selected_unit_) {
        if (*selected_unit_ == unit) {
            selected_unit_.reset();
        } else if (*selected_unit_ > unit) {
            --*selected_unit_;
        }
    }
    return std::nullopt;
}

std::optional<std::string> ArmyBuilder::duplicate_unit(Side side, std::size_t unit) {
    if (auto p = check_unit(side, unit)) return p;
    const core::ArmyUnit copy = list(side).units[unit];
    const std::optional<core::Datasheet> sheet = datasheet(side, unit);
    if (sheet && sheet->list_building && copies(side, copy.unit_file) >= list_unit_limit(list(side), *sheet)) {
        return list_limit_text(list(side), list_unit_limit(list(side), *sheet), sheet->name);
    }
    auto& units = list_mut(side).units;
    for (core::ArmyUnit& u : units) {  // D-109: the attachments follow their bodyguards
        if (u.attached_to && *u.attached_to > unit) ++*u.attached_to;
        if (u.embarked_in && *u.embarked_in > unit) ++*u.embarked_in;  // M111 (D-113)
    }
    if (std::optional<core::ArmyRoster>& roster = list_mut(side).roster;  // M139 (D-141)
        roster && roster->warlord && roster->warlord->unit > unit) {
        ++roster->warlord->unit;
    }
    core::ArmyUnit inserted = copy;
    inserted.attached_to.reset();  // 24.22: the copy leads no unit yet
    inserted.embarked_in.reset();  // M111 (D-113): nor starts embarked (the transport may have no space)
    inserted.enhancement.reset();  // M139 (D-141): 25.04, no duplicate enhancements
    units.insert(units.begin() + static_cast<std::ptrdiff_t>(unit + 1), std::move(inserted));
    touched(side);
    select(side, unit + 1);
    return std::nullopt;
}

std::optional<std::string> ArmyBuilder::set_attachment(Side side, std::size_t unit, std::optional<std::size_t> bodyguard) {
    if (auto p = check_unit(side, unit)) return p;
    if (list(side).units[unit].attached_to == bodyguard) return std::nullopt;
    if (bodyguard) {
        if (*bodyguard >= list(side).units.size()) return "no such unit";
        if (auto why = attach_refusal(side, unit, *bodyguard)) return why;
    }
    list_mut(side).units[unit].attached_to = bodyguard;
    touched(side);
    return std::nullopt;
}

std::optional<std::string> ArmyBuilder::set_reserves(Side side, std::size_t unit, bool reserves) {
    if (auto p = check_unit(side, unit)) return p;
    core::ArmyUnit& u = list_mut(side).units[unit];
    if (u.attached_to && reserves) {
        return "20.01 (D-112): an attached unit goes into strategic reserves with its bodyguard unit: mark the bodyguard";
    }
    if (u.reserves == reserves) return std::nullopt;
    u.reserves = reserves;
    touched(side);
    return std::nullopt;
}

std::optional<std::string> ArmyBuilder::set_embarked_in(Side side, std::size_t unit,
                                                        std::optional<std::size_t> transport) {
    if (auto p = check_unit(side, unit)) return p;
    if (list(side).units[unit].embarked_in == transport) return std::nullopt;
    if (transport) {
        if (*transport >= list(side).units.size() || *transport == unit) return "no such unit";
        core::ArmyList trial = list(side);
        trial.units[unit].embarked_in = transport;
        // M179 (D-196, F7): a roster's records' transport spaces, as army_problems counts them.
        const core::Faction* f = trial.roster ? faction_of(trial.faction) : nullptr;
        for (const core::ArmyProblem& p : core::transport_problems(trial, resolve_, f)) {
            if (p.unit == unit) return p.reason;
        }
    }
    list_mut(side).units[unit].embarked_in = transport;
    touched(side);
    return std::nullopt;
}

std::vector<AttachOptionView> ArmyBuilder::embark_options(Side side, std::size_t unit) const {
    std::vector<AttachOptionView> out;
    const core::ArmyList& l = list(side);
    if (unit >= l.units.size()) return out;
    const std::optional<std::size_t> now = l.units[unit].embarked_in;
    for (std::size_t t = 0; t < l.units.size(); ++t) {
        if (t == unit) continue;
        const std::optional<core::Datasheet> sheet = datasheet(side, t);
        if (!sheet || !sheet->transport) continue;
        std::optional<std::string> refusal;
        core::ArmyList trial = l;
        trial.units[unit].embarked_in = t;
        const core::Faction* f = trial.roster ? faction_of(trial.faction) : nullptr;  // M179 (D-196, F7)
        for (const core::ArmyProblem& p : core::transport_problems(trial, resolve_, f)) {
            if (p.unit == unit && !refusal) refusal = p.reason;
        }
        out.push_back(AttachOptionView{t, unit_label(side, t), refusal, now == t});
    }
    if (!out.empty()) out.insert(out.begin(), AttachOptionView{std::nullopt, "Not embarked", std::nullopt, !now});
    return out;
}

bool ArmyBuilder::in_reserves(Side side, std::size_t unit) const {
    const core::ArmyList& l = list(side);
    if (unit >= l.units.size()) return false;
    return l.units[core::attached_root(l, unit)].reserves;
}

std::vector<std::optional<core::Datasheet>> ArmyBuilder::leading_sheets(Side side, const core::ArmyList& l) const {
    std::vector<std::optional<core::Datasheet>> sheets;
    for (std::size_t i = 0; i < l.units.size(); ++i) sheets.push_back(datasheet(side, i));
    const core::Faction* f = l.roster ? faction_of(l.faction) : nullptr;
    if (f == nullptr || f->loaded.data == nullptr) return sheets;
    // M181b (D-199, LS2): each unit in the role the army gives it (a Leader made Support: Captain of the Honour Guard).
    std::vector<const core::Datasheet*> own;
    for (const std::optional<core::Datasheet>& s : sheets) own.push_back(s ? &*s : nullptr);
    std::vector<core::Datasheet> roles = core::roster_role_sheets(*f->loaded.data, f->loaded.records.get(), l, own);
    for (std::size_t i = 0; i < sheets.size(); ++i) {
        if (sheets[i]) sheets[i] = std::move(roles[i]);
    }
    // M182a (D-201): a leader's bodyguards as army_problems reads them (D-140, D-168, D-189 section 3).
    const core::RecordMarks* marks = core::roster_marks(*f, l);
    for (std::size_t i = 0; i < sheets.size(); ++i) {
        if (!sheets[i] || !core::leader_role(*sheets[i])) continue;
        sheets[i]->bodyguards = core::roster_bodyguards(*f->loaded.data, l, i, *sheets[i], marks, f->loaded.records.get());
    }
    return sheets;
}

std::optional<std::string> ArmyBuilder::attach_refusal(Side side, std::size_t unit, std::size_t bodyguard) const {
    // D-109: core's 19.01 / 24.22 / 24.34 rules on the list as it would be, each leader with the roster's bodyguards
    // (M182a, D-201: as army_problems reads them).
    core::ArmyList trial = list(side);
    trial.units[unit].attached_to = bodyguard;
    const std::vector<std::optional<core::Datasheet>> sheets = leading_sheets(side, trial);
    std::vector<const core::Datasheet*> ptrs;
    std::vector<std::optional<std::size_t>> attached_to;
    for (std::size_t i = 0; i < trial.units.size(); ++i) {
        ptrs.push_back(sheets[i] ? &*sheets[i] : nullptr);
        attached_to.push_back(trial.units[i].attached_to);
    }
    if (!sheets[unit] || !sheets[bodyguard]) return "the unit's datasheet can't be loaded";
    if (auto why = core::cannot_attach(ptrs, attached_to, unit, bodyguard)) return why;
    for (const core::AttachmentProblem& p : core::attachment_problems(ptrs, attached_to)) {
        if (p.unit == unit || attached_to[p.unit] == bodyguard) return p.reason;
        if (attached_to[p.unit] && *attached_to[p.unit] == unit) {
            return "19.01 (D-109): " + sheets[unit]->name + " has a unit attached to it, so it can't be attached itself";
        }
    }
    return std::nullopt;
}

std::vector<AttachOptionView> ArmyBuilder::attach_options(Side side, std::size_t unit) const {
    std::vector<AttachOptionView> out;
    if (unit >= list(side).units.size()) return out;
    // M182a (D-201): the units it can lead with the roster (its detachments' pairings, its enhancement, its records).
    const std::vector<std::optional<core::Datasheet>> sheets = leading_sheets(side, list(side));
    const std::optional<core::Datasheet>& sheet = sheets[unit];
    if (!sheet || !core::leader_role(*sheet)) return out;
    const std::optional<std::size_t> now = list(side).units[unit].attached_to;
    std::vector<const core::Datasheet*> ptrs;
    std::vector<std::optional<std::size_t>> attached_to;
    for (std::size_t i = 0; i < sheets.size(); ++i) {
        ptrs.push_back(sheets[i] ? &*sheets[i] : nullptr);
        attached_to.push_back(list(side).units[i].attached_to);
    }
    out.push_back(AttachOptionView{std::nullopt, "Not attached", std::nullopt, !now});
    for (std::size_t b = 0; b < list(side).units.size(); ++b) {
        if (b == unit) continue;
        const std::optional<core::Datasheet>& other = sheets[b];
        // Only the units it can lead (19.01), or join (M210, D-240).
        if (!other || core::cannot_attach(ptrs, attached_to, unit, b)) continue;
        out.push_back(AttachOptionView{b, unit_label(side, b), attach_refusal(side, unit, b), now == b});
    }
    return out;
}

bool ArmyBuilder::joins_another(Side side, std::size_t unit) const {
    const std::vector<std::optional<core::Datasheet>> sheets = leading_sheets(side, list(side));
    return unit < sheets.size() && sheets[unit] && sheets[unit]->joins;
}

std::string ArmyBuilder::unit_label(Side side, std::size_t unit) const {
    const std::optional<core::Datasheet> sheet = datasheet(side, unit);
    std::string name = sheet ? sheet->name : list(side).units[unit].unit_file;
    if (list(side).units.size() > 1) name += " " + std::to_string(unit + 1);
    return name;
}

std::optional<std::string> ArmyBuilder::set_count(Side side, std::size_t unit, std::size_t group, int count) {
    if (auto p = check_group(side, unit, group)) return p;
    const std::optional<core::Datasheet> sheet = datasheet(side, unit);
    if (!sheet) return "the unit's datasheet can't be loaded";
    core::ArmyUnit& u = list_mut(side).units[unit];
    core::ArmyModelGroup& g = u.models[group];
    if (count == g.count) return std::nullopt;
    if (count < 1) return "a model group has at least one model (remove the group instead)";
    const core::ModelTypeSheet* mt = sheet->find_model_type(g.type);
    int type_total = 0;
    int unit_total = 0;
    for (const core::ArmyModelGroup& other : u.models) {
        unit_total += other.count;
        if (other.type == g.type) type_total += other.count;
    }
    const int delta = count - g.count;
    if (mt != nullptr && (type_total + delta > mt->max || type_total + delta < mt->min)) {
        return "02.06: '" + g.type + "' count must stay within " + std::to_string(mt->min) + "-" + std::to_string(mt->max);
    }
    if (delta > 0 && unit_total + delta > sheet->max_models) {
        return "02.06: '" + sheet->name + "' has at most " + std::to_string(sheet->max_models) + " models";
    }
    g.count = count;
    touched(side);
    return std::nullopt;
}

std::optional<std::string> ArmyBuilder::add_model_type(Side side, std::size_t unit, const std::string& type) {
    if (auto p = check_unit(side, unit)) return p;
    const std::optional<core::Datasheet> sheet = datasheet(side, unit);
    if (!sheet) return "the unit's datasheet can't be loaded";
    const core::ModelTypeSheet* mt = sheet->find_model_type(type);
    if (mt == nullptr) return "02.06: '" + sheet->name + "' has no model type '" + type + "'";
    if (auto r = core::unavailable_reason(*sheet, type)) return r;
    const std::optional<std::vector<std::string>> weapons = core::default_model_weapons(*sheet, type);
    if (!weapons) return "D-079: '" + type + "' has no playable loadout";
    core::ArmyUnit& u = list_mut(side).units[unit];
    int type_total = 0;
    int unit_total = 0;
    for (const core::ArmyModelGroup& g : u.models) {
        unit_total += g.count;
        if (g.type == type) type_total += g.count;
    }
    if (type_total + 1 > mt->max) {
        return "02.06: '" + type + "' count must stay within " + std::to_string(mt->min) + "-" + std::to_string(mt->max);
    }
    if (unit_total + 1 > sheet->max_models) {
        return "02.06: '" + sheet->name + "' has at most " + std::to_string(sheet->max_models) + " models";
    }
    // One more model of a group that already has the default loadout; else a new group after the type's last group,
    // or in model_types order among the other groups.
    const auto sorted = [](std::vector<std::string> v) {
        std::sort(v.begin(), v.end());
        return v;
    };
    for (core::ArmyModelGroup& g : u.models) {
        if (g.type == type && sorted(g.weapons) == sorted(*weapons)) {  // the same weapons in any order (02.07)
            ++g.count;
            touched(side);
            return std::nullopt;
        }
    }
    std::size_t at = u.models.size();
    for (std::size_t i = 0; i < u.models.size(); ++i) {
        if (u.models[i].type == type) at = i + 1;
    }
    if (type_total == 0) {
        const auto order = [&](const std::string& name) {
            for (std::size_t i = 0; i < sheet->model_types.size(); ++i) {
                if (sheet->model_types[i].name == name) return i;
            }
            return sheet->model_types.size();
        };
        at = u.models.size();
        for (std::size_t i = 0; i < u.models.size(); ++i) {
            if (order(u.models[i].type) > order(type)) {
                at = i;
                break;
            }
        }
    }
    u.models.insert(u.models.begin() + static_cast<std::ptrdiff_t>(at), core::ArmyModelGroup{type, 1, *weapons});
    touched(side);
    return std::nullopt;
}

std::optional<std::string> ArmyBuilder::split_group(Side side, std::size_t unit, std::size_t group) {
    if (auto p = check_group(side, unit, group)) return p;
    const std::optional<core::Datasheet> sheet = datasheet(side, unit);
    core::ArmyUnit& u = list_mut(side).units[unit];
    core::ArmyModelGroup& g = u.models[group];
    const core::ModelWargear* w =
        sheet && sheet->list_building ? sheet->list_building->find_wargear(g.type) : nullptr;
    if (w == nullptr || w->slots.empty()) return "'" + g.type + "' has no wargear options to vary";
    if (g.count < 2) return "a group of one model can't be split";
    --g.count;
    core::ArmyModelGroup copy{g.type, 1, g.weapons};
    u.models.insert(u.models.begin() + static_cast<std::ptrdiff_t>(group + 1), std::move(copy));
    touched(side);
    return std::nullopt;
}

std::optional<std::string> ArmyBuilder::merge_group(Side side, std::size_t unit, std::size_t group) {
    if (auto p = check_group(side, unit, group)) return p;
    core::ArmyUnit& u = list_mut(side).units[unit];
    for (std::size_t i = 0; i < u.models.size(); ++i) {
        if (i == group || u.models[i].type != u.models[group].type) continue;
        u.models[i].count += u.models[group].count;
        u.models.erase(u.models.begin() + static_cast<std::ptrdiff_t>(group));
        touched(side);
        return std::nullopt;
    }
    return "no other '" + u.models[group].type + "' group to merge with";
}

std::optional<std::string> ArmyBuilder::remove_group(Side side, std::size_t unit, std::size_t group) {
    if (auto p = check_group(side, unit, group)) return p;
    const std::optional<core::Datasheet> sheet = datasheet(side, unit);
    core::ArmyUnit& u = list_mut(side).units[unit];
    const core::ArmyModelGroup& g = u.models[group];
    if (sheet) {
        int type_total = 0;
        for (const core::ArmyModelGroup& other : u.models) {
            if (other.type == g.type) type_total += other.count;
        }
        const core::ModelTypeSheet* mt = sheet->find_model_type(g.type);
        if (mt != nullptr && type_total - g.count < mt->min) {
            return "02.06: '" + g.type + "' count must stay within " + std::to_string(mt->min) + "-" +
                   std::to_string(mt->max);
        }
    }
    if (u.models.size() == 1) return "a unit keeps at least one model group (remove the unit instead)";
    u.models.erase(u.models.begin() + static_cast<std::ptrdiff_t>(group));
    touched(side);
    return std::nullopt;
}

std::optional<std::string> ArmyBuilder::set_option(Side side, std::size_t unit, std::size_t group, std::size_t slot,
                                                   std::size_t option) {
    if (auto p = check_group(side, unit, group)) return p;
    const std::optional<core::Datasheet> sheet = datasheet(side, unit);
    if (!sheet || !sheet->list_building) return "the unit's datasheet has no list data";
    core::ArmyModelGroup& g = list_mut(side).units[unit].models[group];
    const core::ModelWargear* w = sheet->list_building->find_wargear(g.type);
    if (w == nullptr || slot >= w->slots.size() || option >= w->slots[slot].options.size()) return "no such option";
    if (auto r = core::option_refusal(*sheet, w->slots[slot].options[option])) return r;
    std::optional<std::vector<std::size_t>> choice = current_options(*sheet, *w, g);
    if (!choice) return "02.07 (D-079): the group's weapons don't fit its slots";
    if ((*choice)[slot] == option && core::loadout_fits_slots(*w, g.weapons).fits()) return std::nullopt;
    (*choice)[slot] = option;
    g.weapons = core::loadout_weapons(*w, *choice);
    touched(side);
    return std::nullopt;
}

void ArmyBuilder::reset_to_stock(Side side) {
    const std::size_t i = core::side_index(side);
    const core::Faction& f = faction(side);
    armies_[i] = stock_list(f);
    edited_[i] = false;
    source_[i] = stock_file(f);
    reports_[i].reset();
    if (selected_side_ == side) selected_unit_.reset();
    sync_pack_disposition(side);  // D-190 part 41
}

std::optional<std::string> ArmyBuilder::random_list(Side side, std::uint64_t seed) {
    core::ArmyList drawn;
    try {
        drawn = core::random_roster_army(faction(side), resolve_, seed, battle_size_);
    } catch (const std::exception& e) {
        // Why none can be drawn, where there is a reason to tell (D-146: no Titan fits an Incursion army's points).
        if (auto why = core::undrawable_reason(faction(side), resolve_, battle_size_)) return why;
        return "no random army of " + faction(side).name + ": " + e.what();
    }
    const std::size_t i = core::side_index(side);
    armies_[i] = std::move(drawn);
    armies_[i].name = "Random " + faction(side).name;
    source_[i].clear();
    reports_[i].reset();
    touched(side);
    sync_pack_disposition(side);
    if (selected_side_ == side) selected_unit_.reset();
    return std::nullopt;
}

std::optional<std::string> ArmyBuilder::load(Side side, const fs::path& path) {
    fs::path file = path;
    std::error_code ec;
    if (!fs::exists(file, ec) && fs::exists(data_root_ / file, ec)) file = data_root_ / file;
    if (is_roster_export(file)) return import_roster(side, path);  // M141 (D-143)
    core::ArmyList loaded;
    try {
        loaded = core::load_army(file);
    } catch (const std::exception& e) {
        return std::string("could not load ") + path.generic_string() + ": " + e.what();
    }
    (void)ensure_faction(loaded.faction);  // M140 (D-142): any faction catalogue
    if (faction_of(loaded.faction) == nullptr) return "D-079: the list's faction '" + loaded.faction + "' is unknown";
    const std::size_t i = core::side_index(side);
    if (armies_[1 - i].faction == loaded.faction) {
        return "D-079: " + side_label(core::opponent(side)) + " plays " + faction_of(loaded.faction)->name +
               "; a custom battle needs two different factions";
    }
    // D-282: a roster is built for one battle size (25.03), so loading one sets the builder's (both lists), as an
    // import does; a format-1 list takes the builder's (M116, D-118). Before D-282 a Strike Force roster loaded into an
    // Incursion builder came out over its points limit.
    if (loaded.roster) set_battle_size(loaded.battle_size);
    armies_[i] = std::move(loaded);
    armies_[i].battle_size = battle_size_;  // M116 (D-118): the builder's battle size, both lists
    edited_[i] = false;
    reports_[i].reset();
    const fs::path rel = file.lexically_relative(data_root_);
    source_[i] = !rel.empty() && rel.generic_string().rfind("..", 0) != 0 ? rel.generic_string() : file.generic_string();
    sync_pack_disposition(side);  // M140 (D-142); after the source, which says whether a change here is an edit
    if (selected_side_ == side) selected_unit_.reset();
    return std::nullopt;
}

std::optional<std::string> ArmyBuilder::read_import(const fs::path& path, core::RosterImport& out) {
    try {
        const core::RosterExport e = read_roster_export(path);
        const core::FactionIndexEntry& entry = export_faction_entry(e, index());
        if (auto refused = ensure_faction(entry.id)) return refused;
        const core::Faction* f = faction_of(entry.id);
        if (f == nullptr) return "D-143: no faction '" + entry.id + "'";
        out = core::import_roster(e, *f, resolve_);
    } catch (const std::exception& e) {
        return "could not import " + path.generic_string() + ": " + e.what();
    }
    return std::nullopt;
}

std::optional<std::string> ArmyBuilder::import_roster(Side side, const fs::path& path) {
    fs::path file = path;
    std::error_code ec;
    if (!fs::exists(file, ec) && fs::exists(data_root_ / file, ec)) file = data_root_ / file;
    core::RosterImport r;
    if (auto refused = read_import(file, r)) return refused;
    const std::size_t i = core::side_index(side);
    if (armies_[1 - i].faction == r.list.faction) {
        return "D-079: " + side_label(core::opponent(side)) + " plays " + faction_of(r.list.faction)->name +
               "; a custom battle needs two different factions";
    }
    set_battle_size(r.list.battle_size);  // 25.03: a roster is built for one battle size (both lists)
    armies_[i] = std::move(r.list);
    edited_[i] = true;  // imported, not saved as an army file yet
    const fs::path rel = file.lexically_relative(data_root_);
    source_[i] = !rel.empty() && rel.generic_string().rfind("..", 0) != 0 ? rel.generic_string() : file.generic_string();
    reports_[i] = ImportReport{source_[i], r.format, std::move(r.unmatched), r.export_points};
    sync_pack_disposition(side);
    if (selected_side_ == side) selected_unit_.reset();
    return std::nullopt;
}

std::vector<std::string> ArmyBuilder::roster_files() const {
    std::vector<std::string> out;
    std::error_code ec;
    const fs::path dir = data_root_ / "rosters";
    if (!fs::is_directory(dir, ec)) return out;
    for (const fs::directory_entry& e : fs::directory_iterator(dir, ec)) {
        if (!e.is_regular_file(ec)) continue;
        std::string ext = e.path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (ext == ".ros" || ext == ".rosz" || ext == ".json") {
            out.push_back(e.path().lexically_relative(data_root_).generic_string());
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::optional<std::string> ArmyBuilder::save(Side side, const fs::path& path) {
    if (same_path(path.parent_path(), data_root_ / "data" / "armies")) {
        return "the lists in data/armies are the stock lists and are never overwritten; save to " +
               (data_root_ / "armies").generic_string() + " instead";
    }
    try {
        std::error_code ec;
        if (path.has_parent_path()) fs::create_directories(path.parent_path(), ec);
        core::save_army(list(side), path);
    } catch (const std::exception& e) {
        return std::string("could not save: ") + e.what();
    }
    const std::size_t i = core::side_index(side);
    edited_[i] = false;
    const fs::path rel = path.lexically_relative(data_root_);
    source_[i] = !rel.empty() && rel.generic_string().rfind("..", 0) != 0 ? rel.generic_string() : path.generic_string();
    refresh_files();
    return std::nullopt;
}

fs::path ArmyBuilder::user_army_path(Side side) const {
    std::string stem;
    for (const char c : list(side).name) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (std::isalnum(u) != 0) {
            stem += static_cast<char>(std::tolower(u));
        } else if (!stem.empty() && stem.back() != '_') {
            stem += '_';
        }
    }
    while (!stem.empty() && stem.back() == '_') stem.pop_back();
    if (stem.empty()) stem = "army";
    return data_root_ / "armies" / (stem + ".json");
}

std::optional<std::string> ArmyBuilder::save_user(Side side) { return save(side, user_army_path(side)); }

std::optional<std::string> ArmyBuilder::save_user_replaces(Side side) const {
    const fs::path path = user_army_path(side);
    std::error_code ec;
    if (!fs::exists(path, ec)) return std::nullopt;
    const std::string& from = source_[core::side_index(side)];
    if (!from.empty() && same_path(data_root_ / from, path)) return std::nullopt;  // an absolute `from` stands alone
    return path.lexically_relative(data_root_).generic_string();
}

void ArmyBuilder::select(Side side, std::optional<std::size_t> unit) {
    selected_side_ = side;
    selected_unit_ = unit && *unit < list(side).units.size() ? unit : std::nullopt;
}

// ---- Views ----

// M139 (D-141): with a format-2 roster's enhancements (25.04, D-076).
int ArmyBuilder::points(Side side) const { return core::army_points(list(side), faction(side), resolve_); }

int ArmyBuilder::unit_points(Side side, std::size_t unit) const {
    const std::optional<core::Datasheet> sheet = datasheet(side, unit);
    if (!sheet || !sheet->list_building) return 0;
    const auto& units = list(side).units;
    return core::unit_points(*sheet, units[unit], earlier_copies(side, unit, *sheet),
                             core::army_catalogue(faction(side))) +
           core::enhancement_points(list(side), unit, faction(side));
}

int ArmyBuilder::earlier_copies(Side side, std::size_t unit, const core::Datasheet& sheet) const {
    // M181d (D-203): the copies its surcharge counts (by its file, or by a surcharge's keyword), each earlier unit's
    // datasheet read once per builder (sheet_ptr)
    const auto& units = list(side).units;
    core::CopyCounter copies;
    for (std::size_t i = 0; i < unit && i < units.size(); ++i) copies.add(sheet_ptr(units[i].unit_file), units[i].unit_file);
    return copies.earlier(&sheet, units[unit].unit_file);
}

std::string ArmyBuilder::allied_points_note(Side side, const core::Datasheet& sheet, const core::ArmyUnit& unit,
                                            int earlier) const {
    if (!sheet.list_building || !sheet.list_building->allied) return {};
    const std::string& own = sheet.list_building->allied->catalogue;
    const std::string_view army = core::army_catalogue(faction(side));
    if (army == own) return {};
    // A catalogue's BSData name without its alliance ("Imperium - Agents of the Imperium" -> "Agents of the Imperium").
    const std::size_t dash = own.find(" - ");
    const std::string name = dash == std::string::npos ? own : own.substr(dash + 3);
    const int at_own = core::unit_points(sheet, unit, earlier, own);
    if (army.empty()) {
        // D-200: no catalogue known (a format-1 list): the higher of its two prices.
        return "costs " + std::to_string(core::unit_points(sheet, unit, earlier)) + " pts, the higher of its price in an " +
               name + " army (" + std::to_string(at_own) + ") and as an ally";
    }
    return "costs " + std::to_string(core::unit_points(sheet, unit, earlier, army)) + " pts as an ally (" +
           std::to_string(at_own) + " in an " + name + " army)";
}

std::string ArmyBuilder::points_note(Side side, std::size_t unit) const {
    const std::optional<core::Datasheet> sheet = datasheet(side, unit);
    if (!sheet || !sheet->list_building) return {};
    return allied_points_note(side, *sheet, list(side).units[unit], earlier_copies(side, unit, *sheet));
}

int ArmyBuilder::models(Side side, std::size_t unit) const {
    if (check_unit(side, unit)) return 0;
    int n = 0;
    for (const core::ArmyModelGroup& g : list(side).units[unit].models) n += g.count;
    return n;
}

std::vector<BuilderProblem> ArmyBuilder::problems(Side side) const {
    // M140 (D-142): kept until either list or the pack changes (the screen asks every frame; a Strike Force roster's
    // checks lay out its zone and read its catalogue).
    std::optional<ProblemCache>& cache = problem_cache_[core::side_index(side)];
    if (cache && cache->armies == armies_ && cache->pack == pack_) return cache->problems;
    std::vector<BuilderProblem> out;
    for (const core::ArmyProblem& p : core::army_problems(list(side), faction(side), resolve_)) {
        out.push_back(BuilderProblem{p.unit, p.reason});
    }
    for (const std::string& p : core::battle_problems(armies_[0], armies_[1])) out.push_back(BuilderProblem{std::nullopt, p});
    // M139 (D-141): the Companion's step 1, a format-2 roster's disposition in a mission-pack battle.
    if (pack_) {
        if (auto p = core::disposition_problem(list(side), faction(side), pack_->dispositions[core::side_index(side)])) {
            // army_problems words the roster's own the same: said once.
            if (std::none_of(out.begin(), out.end(), [&p](const BuilderProblem& o) { return o.text == *p; })) {
                out.push_back(BuilderProblem{std::nullopt, *p});
            }
        }
    }
    std::vector<BuilderProblem> notes;
    for (const core::ArmyProblem& p : core::unverified_limits(list(side), faction(side), resolve_)) {
        notes.push_back(BuilderProblem{p.unit, p.reason});
    }
    cache = ProblemCache{armies_, pack_, out, std::move(notes)};
    return out;
}

std::vector<BuilderProblem> ArmyBuilder::unverified(Side side) const {
    (void)problems(side);  // fills the cache
    return problem_cache_[core::side_index(side)]->unverified;
}

std::vector<std::string> ArmyBuilder::unit_problems(Side side, std::size_t unit) const {
    std::vector<std::string> out;
    for (const BuilderProblem& p : problems(side)) {
        if (p.unit == unit) out.push_back(p.text);
    }
    return out;
}

std::vector<GroupView> ArmyBuilder::groups(Side side, std::size_t unit) const {
    std::vector<GroupView> out;
    if (check_unit(side, unit)) return out;
    const std::optional<core::Datasheet> sheet = datasheet(side, unit);
    for (const core::ArmyModelGroup& g : list(side).units[unit].models) {
        GroupView v{g.type, g.count, g.weapons, {}, true};
        const core::ModelWargear* w =
            sheet && sheet->list_building ? sheet->list_building->find_wargear(g.type) : nullptr;
        if (w != nullptr) {
            const core::SlotFit fit = core::loadout_fits_slots(*w, g.weapons);
            v.fits = fit.fits();
            for (std::size_t s = 0; s < w->slots.size(); ++s) {
                SlotView slot;
                slot.name = w->slots[s].name;
                for (const core::WargearOption& o : w->slots[s].options) {
                    slot.options.push_back(OptionView{o.name, o.points, core::option_refusal(*sheet, o), o.weapons});
                }
                if (fit.fits()) slot.chosen = fit.options[s];
                v.slots.push_back(std::move(slot));
            }
        }
        out.push_back(std::move(v));
    }
    return out;
}

std::vector<ModelTypeView> ArmyBuilder::model_types(Side side, std::size_t unit) const {
    std::vector<ModelTypeView> out;
    const std::optional<core::Datasheet> sheet = datasheet(side, unit);
    if (!sheet) return out;
    for (const core::ModelTypeSheet& mt : sheet->model_types) {
        ModelTypeView v{mt.name, mt.min, mt.max, 0, core::unavailable_reason(*sheet, mt.name), false};
        for (const core::ArmyModelGroup& g : list(side).units[unit].models) {
            if (g.type == mt.name) v.count += g.count;
        }
        if (sheet->list_building) {
            if (const core::ModelWargear* w = sheet->list_building->find_wargear(mt.name)) v.has_options = !w->slots.empty();
        }
        out.push_back(std::move(v));
    }
    return out;
}

std::vector<AddUnitView> ArmyBuilder::add_list(Side side) const {
    if (has_roster(side)) return add_list(side, AddUnitFilter{});  // M140 (D-142): the catalogue's
    std::vector<AddUnitView> out;
    for (const std::string& file : faction(side).unit_files) {
        AddUnitView v;
        v.unit_file = file;
        v.copies = copies(side, file);
        try {
            const core::Datasheet sheet = resolve_(file);
            v.name = sheet.name;
            if (!sheet.list_building) {
                v.refusal = kNoListData;
            } else {
                v.limit = core::unit_limit(sheet, battle_size_);  // M116 (D-118): 25.03
                if (const std::optional<core::ArmyUnit> u = core::default_unit(sheet, file)) {
                    v.points = core::unit_points(sheet, *u, 0, core::army_catalogue(faction(side)));
                    v.points_note = allied_points_note(side, sheet, *u, 0);  // M182a (D-201)
                } else {
                    v.refusal = "D-079: no playable '" + sheet.name + "' unit can be made";
                }
                if (!v.refusal && v.copies >= v.limit) {
                    v.refusal = limit_text(battle_size_, v.limit, sheet.name);
                }
            }
        } catch (const std::exception&) {
            v.name = file;
            v.refusal = kNotLoaded;
        }
        const SheetInfo& info = sheet_info(file);  // M140 (D-142)
        v.loads = info.loads;
        v.keywords = info.keywords;
        v.coverage = add_view(side, file, v.name).coverage;
        out.push_back(std::move(v));
    }
    return out;
}

const std::string& ArmyBuilder::file_note(const ArmyFile& file) const {
    const auto [it, fresh] = file_notes_.try_emplace(file.path);
    if (!fresh) return it->second;
    try {
        const core::ArmyList l = core::load_army(data_root_ / file.path);
        const core::Faction* f = faction_of(l.faction);
        if (f == nullptr) return it->second;
        const std::string points = std::to_string(core::army_points(l, *f, resolve_));
        it->second = l.roster ? std::string(core::battle_size_name(l.battle_size)) + " \u00b7 " + points : points + " points";
    } catch (const std::exception&) {
        // Unreadable: the name alone.
    }
    return it->second;
}

void ArmyBuilder::refresh_files() {
    files_.clear();
    file_notes_.clear();
    for (const auto& [dir, stock] : {std::pair{std::string("data/armies"), true}, std::pair{std::string("armies"), false}}) {
        for (const std::string& path : list_json_files(data_root_, dir)) {
            try {
                const core::ArmyList l = core::load_army(data_root_ / path);
                files_.push_back(ArmyFile{path, l.name, l.faction, stock});
            } catch (const std::exception&) {
                // Not an army list: not offered.
            }
        }
    }
}

std::vector<ArmyFile> ArmyBuilder::army_files(Side side) const {
    std::vector<ArmyFile> out;
    for (const ArmyFile& f : files_) {
        if (f.faction == list(side).faction) out.push_back(f);
    }
    return out;
}

std::optional<core::Unit> ArmyBuilder::preview_unit(Side side, std::size_t unit) const {
    const std::optional<core::Datasheet> sheet = datasheet(side, unit);
    if (!sheet) return std::nullopt;
    if (!core::unit_problems(*sheet, list(side).units[unit]).empty()) return std::nullopt;
    // D-081's hand deployment: the unit is built without a formation (into GameState::undeployed).
    using Json = nlohmann::json;
    const auto side_json = [](const char* name, const char* edge, Json units) {
        Json zone = Json::object();
        zone["edge"] = edge;
        zone["depth_in"] = core::kCustomBattleZoneDepthIn;
        Json j = Json::object();
        j["name"] = name;
        j["deployment_zone"] = std::move(zone);
        j["units"] = std::move(units);
        return j;
    };
    Json entry = Json::object();
    entry["unit_file"] = list(side).units[unit].unit_file;
    entry["models"] = list(side).units[unit].models;
    Json battlefield = Json::object();
    battlefield["width_in"] = core::kCustomBattleWidthIn;
    battlefield["depth_in"] = core::kCustomBattleDepthIn;
    Json sides = Json::object();
    sides["A"] = side_json("Preview", "south", Json::array({entry}));
    sides["B"] = side_json("-", "north", Json::array());
    Json scenario = Json::object();
    scenario["name"] = "Datasheet preview";
    scenario["battlefield"] = std::move(battlefield);
    scenario["battle_rounds"] = core::kCustomBattleRounds;
    scenario["first_turn"] = "A";
    scenario["deployment"] = "alternating";
    scenario["sides"] = std::move(sides);
    try {
        core::GameState gs = core::build_game_state(scenario, resolve_);
        if (gs.undeployed.size() != 1) return std::nullopt;
        core::Unit u = std::move(gs.undeployed.front());
        u.side = side;
        return u;
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

std::optional<std::string> ArmyBuilder::start_problem() const {
    for (const Side side : {Side::A, Side::B}) {
        const std::vector<BuilderProblem> p = problems(side);
        if (!p.empty()) return side_label(side) + ": " + plain_first(p.front().text);
    }
    return std::nullopt;
}

bool ArmyBuilder::can_start() const { return !start_problem().has_value(); }

CustomBattleSetup ArmyBuilder::setup() const {
    return CustomBattleSetup{armies_, first_turn_, deployment_, pack_, army_rules_};
}

nlohmann::json ArmyBuilder::battle_scenario() const {
    nlohmann::json scenario =
        pack_ ? core::mission_pack_battle_scenario(armies_[0], armies_[1], factions_, resolve_, *pack_)  // D-135
              : core::custom_battle_scenario(armies_[0], armies_[1], first_turn_, factions_, resolve_, deployment_,
                                             mission(), terrain());
    if (army_rules_) core::add_army_rules(scenario, armies_[0], armies_[1], factions_, resolve_);  // M145 (D-147)
    return scenario;
}

core::SideInventory ArmyBuilder::inventory(Side side) const {
    return core::side_inventory(core::InventorySide{&list(side), catalogue(side), faction(side).loaded.records.get()},
                                resolve_);  // M146 (D-148): with the records, as the game's
}

core::GameState ArmyBuilder::battle_state() const {
    return custom_battle_state(setup(), factions_, resolve_, mission(), terrain(), data_root_);
}

// ---- M140 (D-142): every faction, the roster, the add-unit search, the coverage ----

const std::vector<core::FactionIndexEntry>& ArmyBuilder::index() const {
    if (!index_) {
        try {
            index_ = core::faction_index(data_root_, factions_);
        } catch (const std::exception&) {
            index_.emplace();  // no catalogues: data/factions.json's factions only
        }
    }
    return *index_;
}

std::vector<FactionChoice> ArmyBuilder::faction_choices() const {
    std::vector<FactionChoice> out;
    for (const core::FactionIndexEntry& e : index()) {
        const core::Faction* f = faction_of(e.id);
        out.push_back(FactionChoice{e.id, f != nullptr ? f->name : e.name, e.alliance, e.parent.has_value(),
                                    e.datasheets, e.detachments, f != nullptr && !f->default_army.empty()});
    }
    for (const core::Faction& f : factions_) {  // data/factions.json's without a catalogue
        if (core::find_index_entry(index(), f.id) == nullptr) {
            out.push_back(FactionChoice{f.id, f.name, "", false, static_cast<int>(f.unit_files.size()), 0,
                                        !f.default_army.empty()});
        }
    }
    return out;
}

const core::Catalogue* ArmyBuilder::catalogue(Side side) const { return faction(side).loaded.data.get(); }

const core::Datasheet* ArmyBuilder::sheet_ptr(const std::string& unit_file) const {
    auto it = sheets_.find(unit_file);
    if (it == sheets_.end()) {
        std::optional<core::Datasheet> sheet;
        try {
            sheet = resolve_(unit_file);
        } catch (const std::exception&) {
        }
        it = sheets_.emplace(unit_file, std::move(sheet)).first;
    }
    return it->second ? &*it->second : nullptr;
}

const ArmyBuilder::SheetInfo& ArmyBuilder::sheet_info(const std::string& unit_file) const {
    if (const auto it = sheet_info_.find(unit_file); it != sheet_info_.end()) return it->second;
    SheetInfo info;
    info.name = unit_file;
    try {
        const core::Datasheet sheet = resolve_(unit_file);
        info.loads = true;
        info.name = sheet.name;
        info.keywords = sheet.keywords;
        info.keywords.insert(info.keywords.end(), sheet.faction_keywords.begin(), sheet.faction_keywords.end());
        info.list_building = sheet.list_building.has_value();
        info.aircraft = has_keyword(sheet.keywords, "Aircraft");
        if (sheet.list_building) {
            if (const std::optional<core::ArmyUnit> u = core::default_unit(sheet, unit_file)) {
                info.points = core::unit_points(sheet, *u, 0);
            }
        }
        for (const core::Weapon& w : sheet.weapons) {
            if (const auto why = core::weapon_refusal(sheet, w.name)) info.refused.push_back(w.name + " (" + problem_line(*why) + ")");
        }
        for (const core::AbilityText& a : sheet.abilities) {
            // Abilities without a typed core ability (a record may apply them: add_view reads the records), and a core
            // ability the engine can't read (D-105).
            if (a.ability && !std::holds_alternative<core::unit_ability::Unknown>(*a.ability)) continue;
            if (std::find(info.abilities.begin(), info.abilities.end(), a.name) == info.abilities.end()) {
                info.abilities.push_back(a.name);
            }
        }
    } catch (const std::exception&) {
        // It doesn't load: `loads` stays false (kNotLoaded).
    }
    return sheet_info_.emplace(unit_file, std::move(info)).first->second;
}

const std::vector<core::InventoryRule>& ArmyBuilder::roster_rules(Side side) const {
    const core::Faction& f = faction(side);
    if (const auto it = roster_rules_.find(f.id); it != roster_rules_.end()) return it->second;
    std::vector<core::InventoryRule> rules;
    if (const core::Catalogue* c = catalogue(side)) rules = core::roster_inventory(*c, f.loaded.records.get());
    return roster_rules_.emplace(f.id, std::move(rules)).first->second;
}

const std::vector<core::InventoryRule>* ArmyBuilder::sheet_rules(Side side, const std::string& unit_file) const {
    const core::Faction& f = faction(side);
    const std::string key = f.id + "\n" + unit_file;
    auto it = sheet_rules_.find(key);
    if (it == sheet_rules_.end()) {
        std::optional<std::vector<core::InventoryRule>> rules;
        const core::Catalogue* c = catalogue(side);
        if (const core::Datasheet* sheet = sheet_ptr(unit_file); c != nullptr && sheet != nullptr) {
            rules = core::datasheet_inventory(*c, *sheet, unit_file, f.loaded.records.get());
        }
        it = sheet_rules_.emplace(key, std::move(rules)).first;
    }
    return it->second ? &*it->second : nullptr;
}

AddUnitView ArmyBuilder::add_view(Side side, const std::string& unit_file, const std::string& name) const {
    AddUnitView v;
    v.unit_file = unit_file;
    v.name = name;
    v.copies = copies(side, unit_file);
    const SheetInfo& info = sheet_info(unit_file);
    v.loads = info.loads;
    v.keywords = info.keywords;
    std::vector<std::string> parts;
    if (!info.refused.empty()) parts.push_back(counted(info.refused.size(), "weapon refused", "weapons refused"));
    // The abilities a battle with army rules on doesn't apply: the rules inventory's catalogue view of the datasheet
    // (its records), or, for a faction without a catalogue, every ability without a typed core ability.
    std::vector<std::string> unapplied;
    if (const std::vector<core::InventoryRule>* rules = sheet_rules(side, unit_file)) {
        for (const core::InventoryRule& r : *rules) {
            if (r.status != core::RuleStatus::NotApplied || r.key.kind == core::RuleKind::Stratagem) continue;
            if (std::find(unapplied.begin(), unapplied.end(), r.name) == unapplied.end()) unapplied.push_back(r.name);
        }
    } else {
        unapplied = info.abilities;
    }
    if (!unapplied.empty()) {
        parts.push_back(counted(unapplied.size(), "ability not applied", "abilities not applied"));
    }
    v.coverage = joined(parts);
    if (!info.loads) {
        v.refusal = kNotLoaded;
        return v;
    }
    v.name = info.name;
    if (const core::Catalogue* c = catalogue(side); c != nullptr && has_roster(side)) {
        const auto offered = std::find_if(c->datasheets.begin(), c->datasheets.end(),
                                          [&](const core::CatalogueDatasheet& d) { return d.path == unit_file; });
        if (offered != c->datasheets.end()) {
            v.refusal = core::unit_availability_problem(*c, std::span<const std::string>(list(side).roster->detachments),
                                                        *offered);
            if (v.refusal) return v;
        }
    }
    if (!info.list_building) {
        v.refusal = kNoListData;
        return v;
    }
    const core::Datasheet* sheet = sheet_ptr(unit_file);
    v.limit = sheet != nullptr ? list_unit_limit(list(side), *sheet) : 0;
    if (sheet != nullptr && has_roster(side)) {
        // M173 (D-180, AS1): a unit a detachment rule says the army cannot include (the chapters' restriction), unless
        // another rule includes it as allies.
        if (auto why = core::inclusion_problem(core::roster_muster_parts(faction(side), list(side)), *sheet)) {
            v.refusal = *why;
            return v;
        }
    }
    if (!info.points) {
        v.refusal = "D-079: no playable '" + info.name + "' unit can be made";
        return v;
    }
    v.points = *info.points;
    if (sheet != nullptr && sheet->list_building && sheet->list_building->allied) {
        // M181c (D-200): a datasheet with allied points costs the army's price
        if (const std::optional<core::ArmyUnit> u = core::default_unit(*sheet, unit_file)) {
            v.points = core::unit_points(*sheet, *u, 0, core::army_catalogue(faction(side)));
            v.points_note = allied_points_note(side, *sheet, *u, 0);  // M182a (D-201)
        }
    }
    if (v.copies >= v.limit) v.refusal = list_limit_text(list(side), v.limit, info.name);
    return v;
}

std::vector<AddUnitView> ArmyBuilder::add_list(Side side, const AddUnitFilter& filter) const {
    std::vector<AddUnitView> all;
    if (!has_roster(side)) {
        all = add_list(side);
    } else if (const core::Catalogue* c = catalogue(side)) {
        std::vector<std::string> seen;
        for (const core::CatalogueDatasheet& d : c->datasheets) {
            if (d.excluded) continue;  // Legends, hidden, Crusade (D-137): not matched play
            if (!d.path) {
                AddUnitView v;
                v.name = d.name;
                v.loads = false;
                v.refusal = kNotLoaded;
                all.push_back(std::move(v));
                continue;
            }
            if (std::find(seen.begin(), seen.end(), *d.path) != seen.end()) continue;
            seen.push_back(*d.path);
            all.push_back(add_view(side, *d.path, d.name));
        }
        std::stable_sort(all.begin(), all.end(), [](const AddUnitView& a, const AddUnitView& b) {
            return lower(a.name) < lower(b.name);
        });
    }
    std::vector<AddUnitView> out;
    for (AddUnitView& v : all) {
        if (filter.playable_only && v.refusal) continue;
        if (!filter.keyword.empty() && !has_keyword(v.keywords, filter.keyword)) continue;
        if (!filter.search.empty() && !icontains(v.name, filter.search) &&
            std::none_of(v.keywords.begin(), v.keywords.end(),
                         [&](const std::string& k) { return icontains(k, filter.search); })) {
            continue;
        }
        out.push_back(std::move(v));
    }
    return out;
}

std::vector<std::string> ArmyBuilder::add_filter_keywords(Side side) const {
    std::vector<std::string> out;
    const std::vector<AddUnitView> all = add_list(side, AddUnitFilter{});
    for (const char* k : kFilterKeywords) {
        if (std::any_of(all.begin(), all.end(), [&](const AddUnitView& v) { return has_keyword(v.keywords, k); })) {
            out.emplace_back(k);
        }
    }
    return out;
}

void ArmyBuilder::sync_pack_disposition(Side side) {
    if (!pack_ || !has_roster(side)) return;
    if (!list(side).roster->disposition) {
        if (disposition_refusal(side)) settle_pack_disposition(side);  // none recorded: one the army can take
        return;
    }
    if (pack_->dispositions[core::side_index(side)] == *list(side).roster->disposition) return;
    (void)set_disposition(side, *list(side).roster->disposition);
}

std::optional<std::string> ArmyBuilder::start_roster(Side side) {
    if (has_roster(side)) return std::nullopt;
    const core::Faction& f = faction(side);
    if (catalogue(side) == nullptr) return "25.02 (D-141): faction '" + f.id + "' names no catalogue to muster against";
    core::ArmyList& l = list_mut(side);
    for (const std::string& file : stock_files(f)) {
        // One of the faction's stock lists at the battle size, unedited: its roster (D-141 section 5).
        try {
            const core::ArmyList stock = core::load_army(data_root_ / file);
            if (stock.roster && stock.units == l.units) {
                l.roster = stock.roster;
                touched(side);
                sync_pack_disposition(side);
                return std::nullopt;
            }
        } catch (const std::exception&) {
            // a stock file that can't be read gives no roster: an empty one below
        }
    }
    l.roster = core::ArmyRoster{};
    if (!core::army_faction_keywords(*catalogue(side)).empty()) {
        l.roster->army_faction = core::army_faction_keywords(*catalogue(side)).front();
    }
    touched(side);
    return std::nullopt;
}

// The roster's choices that follow its detachments and army faction, fixed for the player once those change: a
// recorded force disposition none of them gives (the Companion's step 1) becomes the one they give, or the first of
// several, and so does no disposition at all; the notice says what changed (take_notice).
void ArmyBuilder::fix_dependents(Side side) {
    const core::Catalogue* c = catalogue(side);
    if (c == nullptr || !has_roster(side)) return;
    notice_.clear();
    const auto add_notice = [this](const std::string& line) { notice_ += (notice_.empty() ? "" : " ") + line; };
    const core::ArmyRoster& r = *list(side).roster;
    const std::vector<core::ForceDisposition> given =
        core::roster_dispositions(*c, r.army_faction, std::span<const std::string>(r.detachments));
    if (!given.empty() && (!r.disposition || std::find(given.begin(), given.end(), *r.disposition) == given.end())) {
        const std::optional<core::ForceDisposition> before = r.disposition;
        (void)set_roster_disposition(side, given.front());
        const auto title = [](core::ForceDisposition f) { return std::string(core::force_disposition_title(f)); };
        std::string others;
        for (std::size_t i = 1; i < given.size(); ++i) others += (i == 1 ? "" : ", ") + title(given[i]);
        std::string line = "Force disposition set to " + title(given.front());
        if (before) line += ": " + title(*before) + " isn't one your detachments give";
        if (given.size() > 1) {
            line += " (you can pick " + others + " instead).";
        } else {
            line += before ? ", and this is the only one." : ", the only one your detachments give.";
        }
        add_notice(line);
    }
    // M162 (D-168): a unit that must gain a Mark of Chaos and has none gets the first it can gain (the Mark picker
    // changes it).
    std::vector<std::string> given_marks;
    for (std::size_t i = 0; i < list(side).units.size(); ++i) {
        if (list(side).units[i].mark) continue;
        const std::vector<MarkOptionView> options = mark_options(side, i);
        if (options.empty()) continue;  // no mark to gain
        const auto pick = std::find_if(options.begin(), options.end(),
                                       [](const MarkOptionView& o) { return o.mark && !o.refusal; });
        if (pick == options.end()) continue;
        list_mut(side).units[i].mark = pick->mark;
        touched(side);
        given_marks.push_back(*pick->mark);
    }
    if (!given_marks.empty()) {  // short, for one line: each unit shows its own mark
        const bool one = std::all_of(given_marks.begin(), given_marks.end(),
                                     [&](const std::string& m) { return m == given_marks.front(); });
        add_notice(counted(given_marks.size(), "unit was", "units were") + " given " +
                   (one ? "the Mark of " + title_words(given_marks.front()) : std::string("a Mark of Chaos")) + ".");
    }
}

std::string ArmyBuilder::take_notice() { return std::exchange(notice_, std::string()); }

std::optional<std::string> ArmyBuilder::set_army_faction(Side side, const std::string& keyword) {
    if (!has_roster(side)) return std::string("D-142: a format-1 list records no roster (muster it first)");
    const core::Catalogue* c = catalogue(side);
    if (c == nullptr) return "25.02 (D-141): faction '" + faction(side).id + "' names no catalogue";
    const std::vector<std::string>& choices = core::army_faction_keywords(*c);
    if (std::find(choices.begin(), choices.end(), keyword) == choices.end()) {
        return "25.02 (D-140): '" + keyword + "' is not an army faction of " + c->name;
    }
    if (list(side).roster->army_faction == keyword) return std::nullopt;
    list_mut(side).roster->army_faction = keyword;
    touched(side);
    fix_dependents(side);
    return std::nullopt;
}

std::optional<std::string> ArmyBuilder::set_detachment(Side side, const std::string& name, bool selected) {
    if (!has_roster(side)) return std::string("D-142: a format-1 list records no roster (muster it first)");
    const core::Catalogue* c = catalogue(side);
    if (c == nullptr || core::find_detachment(*c, name) == nullptr) {
        return "25.04: '" + name + "' is not a detachment of " + faction(side).name;
    }
    core::ArmyRoster& r = *list_mut(side).roster;
    const auto it = std::find(r.detachments.begin(), r.detachments.end(), name);
    if (selected == (it != r.detachments.end())) return std::nullopt;
    if (selected) {
        r.detachments.push_back(name);
    } else {
        r.detachments.erase(it);
        // The enhancements taken from it go with it (25.04: "from the detachments you selected"; own decision): one
        // recorded with it, or recorded by name alone when no detachment left offers that name.
        const std::vector<const core::Enhancement*> left =
            core::enhancements_of(*c, std::span<const std::string>(r.detachments));
        const std::vector<const core::Enhancement*> gone = core::enhancements_of(*c, name);
        const auto offers = [](const std::vector<const core::Enhancement*>& v, const std::string& n) {
            return std::any_of(v.begin(), v.end(), [&](const core::Enhancement* e) { return e->name == n; });
        };
        for (core::ArmyUnit& u : list_mut(side).units) {
            if (!u.enhancement) continue;
            const bool drop = u.enhancement->detachment
                                  ? *u.enhancement->detachment == name
                                  : offers(gone, u.enhancement->name) && !offers(left, u.enhancement->name);
            if (drop) u.enhancement.reset();
        }
        // M162 (D-168): the marks go with the last rule that gives them (the Mark picker is hidden without one, and
        // mark_problems refuses a mark no detachment gives).
        if (core::roster_marks(faction(side), list(side)) == nullptr) {
            for (core::ArmyUnit& u : list_mut(side).units) u.mark.reset();
        }
        // M168 (D-174): and a muster selection goes with its rule.
        const std::vector<const core::RecordMuster*> muster = core::roster_muster(faction(side), list(side));
        for (core::ArmyUnit& u : list_mut(side).units) {
            std::erase_if(u.selected, [&muster](const std::string& rule) {
                return std::none_of(muster.begin(), muster.end(), [&rule](const core::RecordMuster* m) { return m->rule == rule; });
            });
        }
    }
    touched(side);
    fix_dependents(side);
    return std::nullopt;
}

std::optional<std::string> ArmyBuilder::set_roster_disposition(Side side, std::optional<core::ForceDisposition> disposition) {
    if (!has_roster(side)) return std::string("D-142: a format-1 list records no roster (muster it first)");
    if (list(side).roster->disposition != disposition) {
        list_mut(side).roster->disposition = disposition;
        touched(side);
    }
    sync_pack_disposition(side);
    return std::nullopt;
}

std::optional<std::string> ArmyBuilder::set_warlord(Side side, std::optional<std::size_t> unit, const std::string& model) {
    if (!has_roster(side)) return std::string("D-142: a format-1 list records no roster (muster it first)");
    std::optional<core::ArmyWarlord> w;
    if (unit) {
        if (auto p = check_unit(side, *unit)) return p;
        const auto& groups = list(side).units[*unit].models;
        if (std::none_of(groups.begin(), groups.end(), [&](const core::ArmyModelGroup& g) { return g.type == model; })) {
            return "25.01: '" + model + "' is not a model of " + unit_label(side, *unit);
        }
        w = core::ArmyWarlord{*unit, model};
    }
    if (list(side).roster->warlord == w) return std::nullopt;
    list_mut(side).roster->warlord = w;
    touched(side);
    return std::nullopt;
}

std::optional<std::string> ArmyBuilder::set_enhancement(Side side, std::size_t unit,
                                                        std::optional<core::ArmyEnhancement> enhancement) {
    if (!has_roster(side)) return std::string("D-142: a format-1 list records no roster (muster it first)");
    if (auto p = check_unit(side, unit)) return p;
    if (list(side).units[unit].enhancement == enhancement) return std::nullopt;
    list_mut(side).units[unit].enhancement = std::move(enhancement);
    touched(side);
    return std::nullopt;
}

std::optional<std::string> ArmyBuilder::set_mark(Side side, std::size_t unit, std::optional<std::string> mark) {
    if (!has_roster(side)) return std::string("D-142: a format-1 list records no roster (muster it first)");
    if (auto p = check_unit(side, unit)) return p;
    if (list(side).units[unit].mark == mark) return std::nullopt;
    list_mut(side).units[unit].mark = std::move(mark);
    touched(side);
    return std::nullopt;
}

std::vector<MarkOptionView> ArmyBuilder::mark_options(Side side, std::size_t unit) const {
    std::vector<MarkOptionView> out;
    const core::ArmyList& l = list(side);
    if (!l.roster || unit >= l.units.size()) return out;
    const core::Datasheet* sheet = sheet_ptr(l.units[unit].unit_file);
    const core::RecordMarks* marks = core::roster_marks(faction(side), l);
    if (sheet == nullptr || marks == nullptr || (!core::needs_mark(*marks, *sheet) && !l.units[unit].mark)) return out;
    const auto refusal = [&](const std::optional<std::string>& mark) -> std::optional<std::string> {
        core::ArmyList trial = l;
        trial.units[unit].mark = mark;
        std::vector<const core::Datasheet*> sheets;
        for (const core::ArmyUnit& u : l.units) sheets.push_back(sheet_ptr(u.unit_file));
        const std::vector<core::ArmyProblem> before = core::mark_problems(l, marks, sheets);
        for (const core::ArmyProblem& p : core::mark_problems(trial, marks, sheets)) {
            if (p.unit == unit && std::find(before.begin(), before.end(), p) == before.end()) return p.reason;
        }
        return std::nullopt;
    };
    out.push_back(MarkOptionView{std::nullopt, "No mark", std::nullopt, !l.units[unit].mark});
    for (const std::string& m : marks->keywords) {
        MarkOptionView o;
        o.mark = m;
        o.label = m;
        o.chosen = l.units[unit].mark == m;
        if (!o.chosen) o.refusal = refusal(m);
        out.push_back(std::move(o));
    }
    return out;
}

std::optional<std::string> ArmyBuilder::set_selected(Side side, std::size_t unit, const std::string& rule, bool selected) {
    if (!has_roster(side)) return std::string("D-142: a format-1 list records no roster (muster it first)");
    if (auto p = check_unit(side, unit)) return p;
    std::vector<std::string>& sel = list_mut(side).units[unit].selected;
    const auto it = std::find(sel.begin(), sel.end(), rule);
    if ((it != sel.end()) == selected) return std::nullopt;
    if (selected) {
        sel.push_back(rule);
    } else {
        sel.erase(it);
    }
    touched(side);
    return std::nullopt;
}

std::optional<std::string> ArmyBuilder::set_split(Side side, std::size_t unit, bool split) {
    if (!has_roster(side)) return std::string("D-142: a format-1 list records no roster (muster it first)");
    if (auto p = check_unit(side, unit)) return p;
    core::ArmyUnit& u = list_mut(side).units[unit];
    if (u.split == split) return std::nullopt;
    u.split = split;
    touched(side);
    return std::nullopt;
}

std::optional<SelectionOptionView> ArmyBuilder::split_option(Side side, std::size_t unit) const {
    const core::ArmyList& l = list(side);
    if (!l.roster || unit >= l.units.size()) return std::nullopt;
    const core::Datasheet* sheet = sheet_ptr(l.units[unit].unit_file);
    const core::Faction& f = faction(side);
    if (sheet == nullptr || f.loaded.data == nullptr) return std::nullopt;
    const core::RuleRecords* records = f.loaded.records.get();
    const core::RecordMusterSplit* split = core::unit_split_rule(*f.loaded.data, records, l.units[unit].unit_file, *sheet);
    if (split == nullptr) return std::nullopt;
    SelectionOptionView o;
    for (const core::RuleRecord& r : records->records) {
        if (r.muster && r.muster->split && &*r.muster->split == split) o.rule = r.muster->rule;
    }
    o.chosen = l.units[unit].split;
    if (split->equal) {  // M182a (D-201): how the split divides the unit
        o.how = "as equal a number of models as possible in each";
    } else if (!split->types.empty()) {
        std::string types;
        for (std::size_t i = 0; i < split->types.size(); ++i) {
            types += (i == 0 ? "" : i + 1 == split->types.size() ? " and " : ", ") + split->types[i];
        }
        o.how = "its " + types + " models form the second unit";
    }
    if (!o.chosen) {
        core::ArmyList trial = l;
        trial.units[unit].split = true;
        std::vector<const core::Datasheet*> sheets;
        for (const core::ArmyUnit& u : trial.units) sheets.push_back(sheet_ptr(u.unit_file));
        for (const core::ArmyProblem& p : core::split_problems(trial, *f.loaded.data, records, sheets)) {
            if (p.unit == unit) {
                o.refusal = p.reason;
                break;
            }
        }
    }
    return o;
}

std::vector<SelectionOptionView> ArmyBuilder::selection_options(Side side, std::size_t unit) const {
    std::vector<SelectionOptionView> out;
    const core::ArmyList& l = list(side);
    if (!l.roster || unit >= l.units.size()) return out;
    const core::Datasheet* sheet = sheet_ptr(l.units[unit].unit_file);
    if (sheet == nullptr) return out;
    const std::vector<const core::RecordMuster*> muster = core::roster_muster(faction(side), l);
    std::vector<std::string> rules = core::selection_options(muster, *sheet);
    for (const std::string& r : l.units[unit].selected) {
        if (std::find(rules.begin(), rules.end(), r) == rules.end()) rules.push_back(r);
    }
    std::vector<const core::Datasheet*> sheets;
    for (const core::ArmyUnit& u : l.units) sheets.push_back(sheet_ptr(u.unit_file));
    const std::vector<core::ArmyProblem> before = core::selection_problems(l, muster, sheets);
    for (const std::string& r : rules) {
        SelectionOptionView o;
        o.rule = r;
        const std::vector<std::string>& sel = l.units[unit].selected;
        o.chosen = std::find(sel.begin(), sel.end(), r) != sel.end();
        if (!o.chosen) {
            core::ArmyList trial = l;
            trial.units[unit].selected.push_back(r);
            for (const core::ArmyProblem& p : core::selection_problems(trial, muster, sheets)) {
                if (std::find(before.begin(), before.end(), p) == before.end()) {
                    o.refusal = p.reason;
                    break;
                }
            }
        }
        out.push_back(std::move(o));
    }
    return out;
}

std::vector<std::optional<core::Datasheet>> ArmyBuilder::mustered_sheets(Side side, const core::ArmyList& l) const {
    // M162 (D-168): each datasheet with the mark its unit gained (as army_problems reads it); M168 (D-174): and the
    // keywords a detachment rule gives it.
    std::vector<const core::Datasheet*> own;
    for (const core::ArmyUnit& u : l.units) own.push_back(sheet_ptr(u.unit_file));
    const std::vector<const core::RecordMuster*> parts = core::roster_muster(faction(side), l);
    std::vector<std::optional<core::Datasheet>> out;
    out.reserve(l.units.size());
    for (std::size_t i = 0; i < l.units.size(); ++i) {
        if (own[i] == nullptr) {
            out.emplace_back(std::nullopt);
        } else {
            out.emplace_back(core::muster_sheet(*own[i], l.units[i], core::muster_gains(parts, l, i, own)));
        }
    }
    return out;
}

std::optional<std::string> ArmyBuilder::trial_refusal(Side side, const core::ArmyList& trial, std::size_t unit) const {
    const core::Catalogue* c = catalogue(side);
    if (c == nullptr) return std::nullopt;
    const auto muster = [&](const core::ArmyList& l) {
        const std::vector<std::optional<core::Datasheet>> marked = mustered_sheets(side, l);
        std::vector<const core::Datasheet*> sheets;
        for (const std::optional<core::Datasheet>& m : marked) sheets.push_back(m ? &*m : nullptr);
        std::vector<core::ArmyProblem> out = core::muster_problems(l, *c, sheets, core::roster_muster(faction(side), l));
        // M173 (D-180, AS2): the allies' Warlord, enhancements and points (each unit's as army_problems counts them).
        std::vector<int> costs;
        core::CopyCounter earlier;  // M181d (D-203)
        for (std::size_t i = 0; i < l.units.size(); ++i) {
            const core::Datasheet* s = sheet_ptr(l.units[i].unit_file);
            int cost = 0;
            if (s != nullptr && s->list_building) {
                try {
                    cost = core::unit_points(*s, l.units[i], earlier.earlier(s, l.units[i].unit_file),
                                             core::army_catalogue(faction(side))) +
                           core::enhancement_points(l, i, faction(side));
                } catch (const core::DataError&) {
                    cost = 0;
                }
            }
            earlier.add(s, l.units[i].unit_file);
            costs.push_back(cost);
        }
        for (core::ArmyProblem& p : core::inclusion_problems(l, *c, core::roster_muster_parts(faction(side), l), sheets, costs)) {
            out.push_back(std::move(p));
        }
        return out;
    };
    const std::vector<core::ArmyProblem> before = muster(list(side));
    const std::vector<core::ArmyProblem> after = muster(trial);
    // The unit's own new problems first, then any other the choice makes (a second copy of an enhancement, a limit).
    for (const bool own : {true, false}) {
        for (const core::ArmyProblem& p : after) {
            if ((p.unit == unit) != own) continue;
            if (std::find(before.begin(), before.end(), p) == before.end()) return p.reason;
        }
    }
    return std::nullopt;
}

RosterView ArmyBuilder::roster_view(Side side) const {
    RosterView v;
    const core::ArmyList& l = list(side);
    if (!l.roster) return v;
    v.format2 = true;
    v.army_faction = l.roster->army_faction;
    v.disposition = l.roster->disposition;
    v.dp_limit = core::battle_size_dp(l.battle_size);
    v.enhancement_limit = core::battle_size_enhancement_limit(l.battle_size);
    const core::Catalogue* c = catalogue(side);
    if (c != nullptr) {
        v.army_factions = core::army_faction_keywords(*c);
        for (const core::Detachment& d : c->detachments) {
            DetachmentView dv;
            dv.name = d.name;
            dv.dp = d.dp;
            dv.dispositions = d.dispositions;
            dv.three_dp = d.three_dp;
            dv.chosen = std::find(l.roster->detachments.begin(), l.roster->detachments.end(), d.name) !=
                        l.roster->detachments.end();
            const std::vector<core::InventoryRule>& known = roster_rules(side);
            for (const core::NamedText& r : d.rules) {
                dv.rules.push_back(rule_status(known, core::RuleKind::DetachmentRule, r.id, r.name));
            }
            for (const core::StratagemStub& st : d.stratagems) {
                dv.stratagems.push_back(rule_status(known, core::RuleKind::Stratagem, st.wahapedia, st.name));
            }
            dv.enhancements = static_cast<int>(core::enhancements_of(*c, d.name).size());
            if (dv.chosen) v.dp += d.dp;
            v.detachments.push_back(std::move(dv));
        }
        if (const core::MusterRule* rule = core::muster_rule(*c, l.roster->army_faction)) v.muster_rule = rule->rule;
        // M144 (D-146): a muster rule's disposition (Towering Example: Take and Hold) without detachments.
        v.dispositions_given = core::roster_dispositions(*c, l.roster->army_faction,
                                                         std::span<const std::string>(l.roster->detachments));
        std::map<std::string, int> seen;  // 25.04: the second and third of an Upgrade don't count
        for (std::size_t i = 0; i < l.units.size(); ++i) {
            const core::Enhancement* e = core::roster_enhancement(*c, l, i);
            if (!l.units[i].enhancement) continue;
            const int n = ++seen[l.units[i].enhancement->name];
            if (e == nullptr || !e->upgrade || n == 1) ++v.enhancements;
        }
    }
    for (const BuilderProblem& p : problems(side)) {
        if (p.text.rfind("25.03: the detachments cost", 0) == 0) v.dp_over = true;
    }
    if (l.roster->warlord && l.roster->warlord->unit < l.units.size()) {
        v.warlord = unit_label(side, l.roster->warlord->unit) + " (" + l.roster->warlord->model + ")";
    }
    return v;
}

std::vector<WarlordOptionView> ArmyBuilder::warlord_options(Side side) const {
    std::vector<WarlordOptionView> out;
    const core::ArmyList& l = list(side);
    if (!l.roster) return out;
    out.push_back(WarlordOptionView{std::nullopt, {}, "No Warlord", std::nullopt, !l.roster->warlord});
    // M144 (D-146): under a muster rule that waives CHARACTER (Towering Example), any unit with the army faction's
    // keyword (its catalogue link's included) offers its models.
    const core::Catalogue* c = catalogue(side);
    const core::MusterRule* rule = c != nullptr ? core::muster_rule(*c, l.roster->army_faction) : nullptr;
    const bool any_model = rule != nullptr && rule->warlord_without_character;
    // Codex on PR 125 (D-174): CHARACTER read with the keywords the roster gives (a selected CHARACTER, Subterranean
    // Assault's Keywords), as the refusal reads it.
    const std::vector<std::optional<core::Datasheet>> mustered = mustered_sheets(side, l);
    for (std::size_t i = 0; i < l.units.size(); ++i) {
        const core::Datasheet* sheet = mustered[i] ? &*mustered[i] : nullptr;
        if (sheet == nullptr) continue;
        if (any_model) {
            if (!has_keyword(core::offered_faction_keywords(*c, l.units[i].unit_file, *sheet), rule->army_faction)) {
                continue;
            }
        } else if (!has_keyword(sheet->keywords, "Character")) {
            continue;
        }
        std::vector<std::string> types;
        for (const core::ArmyModelGroup& g : l.units[i].models) {
            if (std::find(types.begin(), types.end(), g.type) == types.end()) types.push_back(g.type);
        }
        for (const std::string& type : types) {
            core::ArmyList trial = l;
            trial.roster->warlord = core::ArmyWarlord{i, type};
            const bool chosen = l.roster->warlord == trial.roster->warlord;
            WarlordOptionView o;
            o.unit = i;
            o.model = type;
            o.label = unit_label(side, i) + (types.size() > 1 || type != sheet->name ? " (" + type + ")" : "");
            o.refusal = chosen ? std::nullopt : trial_refusal(side, trial, i);
            o.chosen = chosen;
            out.push_back(std::move(o));
        }
    }
    return out;
}

std::vector<EnhancementOptionView> ArmyBuilder::enhancement_options(Side side, std::size_t unit) const {
    std::vector<EnhancementOptionView> out;
    const core::ArmyList& l = list(side);
    const core::Catalogue* c = catalogue(side);
    if (!l.roster || c == nullptr || unit >= l.units.size()) return out;
    // Codex on PR 125 (D-174): CHARACTER read with the keywords the roster gives (a selected CHARACTER), as the
    // refusal reads it.
    const std::optional<core::Datasheet> sheet = mustered_sheets(side, l)[unit];
    if (!sheet) return out;
    const bool character = has_keyword(sheet->keywords, "Character");
    out.push_back(EnhancementOptionView{std::nullopt, "No enhancement", 0, false, {}, std::nullopt,
                                        !l.units[unit].enhancement, false});
    const std::vector<core::InventoryRule>& known = roster_rules(side);
    std::vector<std::string> types;
    for (const core::ArmyModelGroup& g : l.units[unit].models) {
        if (std::find(types.begin(), types.end(), g.type) == types.end()) types.push_back(g.type);
    }
    for (const std::string& detachment : l.roster->detachments) {
        for (const core::Enhancement* e : core::enhancements_of(*c, detachment)) {
            // A CHARACTER unit's enhancement is on one of its models (25.04); an Upgrade on another unit is the whole
            // unit's (D-141). Other enhancements aren't offered to a non-CHARACTER unit.
            std::vector<std::optional<std::string>> bearers;
            if (character) {
                for (const std::string& t : types) bearers.emplace_back(t);
            } else if (e->upgrade) {
                bearers.emplace_back(std::nullopt);
            }
            for (const std::optional<std::string>& model : bearers) {
                const core::ArmyEnhancement record{e->name, detachment, model};
                core::ArmyList trial = l;
                trial.units[unit].enhancement = record;
                const std::optional<core::ArmyEnhancement>& now = l.units[unit].enhancement;
                const bool chosen = now && now->name == e->name && now->model == model &&
                                    (!now->detachment || *now->detachment == detachment);
                EnhancementOptionView o;
                o.record = record;
                o.label = e->name + " (" + std::to_string(e->points) + " pts" + (e->upgrade ? ", Upgrade" : "") + ")" +
                          (model && types.size() > 1 ? " on " + *model : "") +
                          (l.roster->detachments.size() > 1 ? "  [" + detachment + "]" : "");
                o.points = e->points;
                o.upgrade = e->upgrade;
                o.text = clean_ability_text(e->text);  // the catalogue's markdown dropped (as a datasheet's)
                o.refusal = chosen ? std::nullopt : trial_refusal(side, trial, unit);
                o.chosen = chosen;
                o.applied = rule_status(known, core::RuleKind::Enhancement, e->id, e->name).applied;
                out.push_back(std::move(o));
            }
        }
    }
    return out;
}

CoverageView ArmyBuilder::coverage(Side side) const {
    CoverageView v;
    const core::ArmyList& l = list(side);
    std::vector<std::string> files;
    for (const core::ArmyUnit& u : l.units) {
        if (std::find(files.begin(), files.end(), u.unit_file) != files.end()) continue;
        files.push_back(u.unit_file);
        const SheetInfo& info = sheet_info(u.unit_file);
        for (const std::string& w : info.refused) v.refused_weapons.push_back(info.name + ": " + w);
    }
    // M145 (D-147): the rules not applied, from the side's rules inventory (each once, by kind).
    std::optional<core::SideInventory> inv;
    try {
        inv = inventory(side);
    } catch (const std::exception&) {
        inv.reset();  // a datasheet that can't be resolved: the list's own problems say so
    }
    if (inv) {
        const auto add = [](std::vector<std::string>& to, const std::string& name) {
            if (std::find(to.begin(), to.end(), name) == to.end()) to.push_back(name);
        };
        for (const core::InventoryRule& r : inv->rules) {
            if (r.status != core::RuleStatus::NotApplied) continue;
            switch (r.key.kind) {
                case core::RuleKind::ArmyRule: add(v.army_rules, r.name); break;
                case core::RuleKind::CoreAbility:
                case core::RuleKind::DatasheetAbility:
                case core::RuleKind::WargearAbility: add(v.abilities, r.name); break;
                case core::RuleKind::DetachmentRule: add(v.detachment_rules, r.name); break;
                case core::RuleKind::Enhancement: add(v.enhancements, r.name); break;
                case core::RuleKind::Stratagem: add(v.stratagems, r.name); break;
            }
        }
        v.applied = inv->applied();
    }
    std::vector<std::string> parts;
    if (!v.refused_weapons.empty()) parts.push_back(counted(v.refused_weapons.size(), "weapon refused", "weapons refused"));
    std::vector<std::string> unplayed;
    if (!v.army_rules.empty()) unplayed.push_back(counted(v.army_rules.size(), "army rule", "army rules"));
    if (!v.abilities.empty()) unplayed.push_back(counted(v.abilities.size(), "ability", "abilities"));
    if (!v.detachment_rules.empty()) {
        unplayed.push_back(counted(v.detachment_rules.size(), "detachment rule", "detachment rules"));
    }
    if (!v.enhancements.empty()) unplayed.push_back(counted(v.enhancements.size(), "enhancement", "enhancements"));
    if (!v.stratagems.empty()) unplayed.push_back(counted(v.stratagems.size(), "stratagem", "stratagems"));
    if (!unplayed.empty()) parts.push_back("not applied: " + joined(unplayed));
    v.line = parts.empty() ? std::string("The engine plays all of this list.") : "Coverage: " + joined(parts) + ".";
    // M182a (D-201, M183's check): with the "Army rules" box off the battle plays only the core rules, whatever the
    // records apply.
    if (!army_rules_) {
        v.army_rules_off = true;
        v.line = "Army rules are off: only the core rules, the datasheets' core abilities and the core stratagems are "
                 "played." +
                 (v.refused_weapons.empty() ? std::string()
                                            : " " + counted(v.refused_weapons.size(), "weapon refused.", "weapons refused."));
    }
    return v;
}

void ArmyBuilder::load_mission(const fs::path& scenario_file) { mission_ = core::load_mission_block(scenario_file); }

void ArmyBuilder::load_terrain(const fs::path& scenario_file) { terrain_ = core::load_terrain_block(scenario_file); }

}  // namespace wh40k::client
