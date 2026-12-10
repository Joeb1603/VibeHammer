#pragma once

// M138 (D-140): a faction catalogue's roster data in core. The fetch tool writes one file per BSData catalogue,
// data/catalogues/<catalogue>.json (M135, D-137: the datasheets it offers; M137, D-139: a faction catalogue's
// detachments, enhancements, Warlord rules, allies and category limits). This reads it, exactly (an unknown field is
// a data error, and to_json writes the file's form back), and answers the roster questions of app 25.02-25.04 and the
// Tournament Companion's step 1: the dispositions a choice of detachments gives, the units available to the army
// faction, the enhancements of a detachment and whom they may be given to, and the Warlord rules. Read-only and
// deterministic; checking an army list against it is M139's.

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/army_list.hpp"
#include "core/data/datasheet.hpp"
#include "core/state/force_disposition.hpp"

namespace wh40k::core {

// ---- The file (D-137, D-139) ----

struct CatalogueSource {  // where the file came from: BSData's repo, the pinned commit, the BSData file, when, a note
    std::string repo;
    std::string commit;
    std::string catalogue;
    std::string fetched;
    std::string note;
    friend bool operator==(const CatalogueSource&, const CatalogueSource&) = default;
};

struct CatalogueLink {  // a BSData catalogue link (by the linked catalogue's name and file)
    std::string name;
    std::string file;
    bool import_root_entries = false;
    friend bool operator==(const CatalogueLink&, const CatalogueLink&) = default;
};

// D-137: a datasheet the catalogue offers: converted ("path"), or left out ("excluded": Legends, hidden, ...) or failed
// ("error"); "via" names the catalogue whose root entry it is when it comes through a link.
struct CatalogueDatasheet {
    std::string name;
    std::string id;  // BSData's
    std::optional<std::string> path;
    std::optional<std::string> via;
    std::optional<std::string> excluded;
    std::optional<std::string> error;
    // M144 (D-146): faction keywords this catalogue's entry link adds to the datasheet's file (the Titans' "Adeptus
    // Titanicus" or "Titanicus Traitoris"); omitted from JSON when empty. Read through offered_faction_keywords.
    std::vector<std::string> faction_keywords;
    // M152 (D-154): other keywords the link adds (IMPERIUM or CHAOS on the Titans: Titanicus Traitoris's swap as BSData
    // gives it); omitted from JSON when empty. Read through offered_keywords.
    std::vector<std::string> keywords;
    friend bool operator==(const CatalogueDatasheet&, const CatalogueDatasheet&) = default;
};

struct NamedText {  // a detachment rule: its name and text, for display (Phase 4 applies them)
    std::string name;
    std::string text;
    // M145 (D-147): its BSData id (the rule's, the profile's or the linked rule's): the key of a detachment rule's
    // record. Omitted from JSON when empty.
    std::string id;
    friend bool operator==(const NamedText&, const NamedText&) = default;
};

// M145 (D-147): a detachment's stratagem, generated from Wahapedia's export by the fetch tool (matched by the
// detachment's name, D-139): its id, name, CP, type and its text's hash, never the text.
struct StratagemStub {
    std::string wahapedia;  // Wahapedia's id, e.g. "000008961006"
    std::string name;
    int cp = 0;
    std::string type;  // "Battle Tactic", "Epic Deed", "Strategic Ploy", or empty
    std::string hash;  // "fnv1a64:..." of the text
    friend bool operator==(const StratagemStub&, const StratagemStub&) = default;
};

struct DetachmentTag {  // D-139: "cannot be taken with another <name> detachment" when max is 1
    std::string name;
    std::optional<int> max;
    friend bool operator==(const DetachmentTag&, const DetachmentTag&) = default;
};

struct DetachmentError {  // D-139: BSData's "add error" modifier that names the detachment: its text, on what
    std::string text;
    std::string on;
    // M144 (D-146): an error on the detachment itself whose condition is "none of these datasheets' Warlord entries is
    // selected" (Devoted of Ynnead's): those datasheets' BSData ids; it is met when the Warlord's unit is one of them.
    // Omitted from JSON when empty: such an error then stands whenever the detachment is chosen.
    std::vector<std::string> warlord_in;
    friend bool operator==(const DetachmentError&, const DetachmentError&) = default;
};

// 19.01 (D-139 section 5): while the selection is chosen, `leader` can lead exactly `bodyguards` (the whole list: it
// replaces the datasheet's own); `unread` are candidates whose conditions can't be known before mustering.
struct AttachmentOverride {
    std::string leader;
    std::vector<std::string> bodyguards;
    std::vector<std::string> unread;  // omitted from JSON when empty
    friend bool operator==(const AttachmentOverride&, const AttachmentOverride&) = default;
};

// 25.03 / 25.04 / the Companion's step 1 (D-139 section 3).
struct Detachment {
    std::string name;
    std::string id;
    int dp = 0;                      // as this catalogue pays it
    std::optional<int> dp_bsdata;    // the entry's own cost, when it differs
    std::vector<ForceDisposition> dispositions;
    bool three_dp = false;           // BSData's "3DP Detachment" (25.03: an Incursion army's only detachment)
    std::vector<DetachmentTag> tags;
    std::vector<NamedText> rules;
    std::vector<StratagemStub> stratagems;    // M145 (D-147): omitted from JSON when empty
    std::vector<std::string> only_with;       // datasheets available only with this detachment
    std::vector<std::string> cannot_include;  // datasheets this detachment rules out
    std::vector<DetachmentError> errors;
    std::vector<AttachmentOverride> attachments;
    friend bool operator==(const Detachment&, const Detachment&) = default;
};

// D-139 section 4: whom an enhancement may be given to, as an expression on the bearer: it has the keyword (02.05;
// app 02.01.01: its datasheet name is one too), is that datasheet, or is a model of that type; all / any / not.
struct BearerCondition {
    enum class Kind : std::uint8_t { Keyword, Datasheet, Model, All, Any, Not };
    Kind kind = Kind::Keyword;
    std::string name;                     // Keyword, Datasheet, Model
    std::vector<BearerCondition> terms;   // All, Any; Not has one
    friend bool operator==(const BearerCondition&, const BearerCondition&) = default;
};

// 25.04 (D-139 section 4).
struct Enhancement {
    std::string name;
    std::string id;
    int points = 0;
    std::vector<std::string> detachments;     // the catalogue's detachments that offer it
    bool uncosted = false;                    // no "Enhancements" cost in BSData (Agents of the Imperium's)
    bool upgrade = false;                     // 25.04 Upgrades
    std::optional<int> max;                   // a roster maximum
    std::optional<BearerCondition> bearer;    // absent: any bearer 25.04 allows
    std::string text;
    std::vector<AttachmentOverride> attachments;
    std::optional<std::string> unread;        // why its restrictions are not wholly read
    friend bool operator==(const Enhancement&, const Enhancement&) = default;
};

// 25.04: "Some units have a rule on their datasheet stating that they must be your WARLORD"; "Rules that state that a
// model cannot be your WARLORD take precedence". May: neither (a datasheet the file doesn't list).
enum class WarlordRule : std::uint8_t { May, Must, Cannot };

struct WarlordEntry {
    std::string datasheet;
    std::string path;
    WarlordRule rule = WarlordRule::Cannot;  // Must or Cannot in a file
    std::string why;
    friend bool operator==(const WarlordEntry&, const WarlordEntry&) = default;
};

struct CatalogueAlly {  // D-139 section 8: a catalogue whose datasheets this one imports, and how many
    std::string catalogue;
    int datasheets = 0;
    friend bool operator==(const CatalogueAlly&, const CatalogueAlly&) = default;
};

enum class LimitPer : std::uint8_t { Units, Points };

struct DetachmentLimit {  // a category limit while a detachment is chosen
    std::string detachment;
    std::optional<int> incursion;
    std::optional<int> strike_force;
    friend bool operator==(const DetachmentLimit&, const DetachmentLimit&) = default;
};

// M152 (D-154): a condition on the army's units, read from BSData's conditions on a category limit's modifiers: the
// number of the army's units whose datasheet is one of `count` passes `test` against `value`; all / any / not.
enum class CountTest : std::uint8_t { AtLeast, AtMost, LessThan, GreaterThan, EqualTo, NotEqualTo };
struct ArmyCondition {
    enum class Kind : std::uint8_t { Count, All, Any, Not };
    Kind kind = Kind::Count;
    std::vector<std::string> count;     // Count: datasheet names
    CountTest test = CountTest::AtLeast;
    int value = 0;
    std::vector<ArmyCondition> terms;   // All, Any; Not has one
    friend bool operator==(const ArmyCondition&, const ArmyCondition&) = default;
};

// M152 (D-154): BSData's repeat on a modifier: the step's value once per `every` of the army's units whose datasheet
// is one of `count` (`times` each; a part rounded up with round_up).
struct CapRepeat {
    std::vector<std::string> count;
    int every = 1;
    int times = 1;
    bool round_up = false;
    friend bool operator==(const CapRepeat&, const CapRepeat&) = default;
};

// M152 (D-154): one step of a conditional cap: set, increment or decrement by `value` (when `when` holds; per `per`).
struct CapStep {
    enum class Op : std::uint8_t { Set, Increment, Decrement };
    Op op = Op::Set;
    int value = 0;
    std::optional<ArmyCondition> when;
    std::optional<CapRepeat> per;
    friend bool operator==(const CapStep&, const CapStep&) = default;
};

// M152 (D-154): a cap that depends on the army's units: steps per battle size, applied in order (a negative result: no
// cap). Replaces D-139's `unknown` for the 101 limits BSData's conditions give.
struct ConditionalCap {
    std::vector<CapStep> incursion;
    std::vector<CapStep> strike_force;
    friend bool operator==(const ConditionalCap&, const ConditionalCap&) = default;
};

// D-139 section 8: a category maximum over offered datasheets, per battle size (nullopt: no cap).
struct CategoryLimit {
    std::string category;
    LimitPer per = LimitPer::Units;
    std::optional<int> incursion;
    std::optional<int> strike_force;
    std::vector<DetachmentLimit> with_detachment;
    std::optional<std::string> unknown;  // why a modifier can't be read before mustering
    std::optional<ConditionalCap> conditional;  // M152 (D-154): the cap on the army's units (incursion/strike_force null)
    std::vector<std::string> datasheets;
    int imported = 0;
    friend bool operator==(const CategoryLimit&, const CategoryLimit&) = default;
};

// M144 (D-146): a faction catalogue's own rule, for display (Phase 4 applies them; Towering Example is also typed).
struct ArmyRule {
    std::string name;
    std::string id;  // BSData's
    std::string text;
    friend bool operator==(const ArmyRule&, const ArmyRule&) = default;
};

// M144 (D-146): a catalogue rule that changes mustering, typed by the fetch tool from its exact text: Towering Example
// ("When mustering your army, if your Army Faction is <K>, ignore the Select Detachment Rules step. In the Select
// Warlord step, select one <K> model from your army to be your WARLORD, even though that model does not have the
// CHARACTER keyword. Your army has the Take and Hold force disposition.").
//
// M152 (D-154): or an allies rule, typed by the fetch tool from Wahapedia's text (BSData has only its caps): Titanic
// Support, Freeblades and Dreadblades: "If every model in your army has the <every_model> keyword, you can include
// [either] <option> [or <option>] in your army, even if they do not have the Faction keyword you selected in the Select
// Army Faction step. [None of these models can be your WARLORD, and they cannot be given Enhancements.]"
struct AllyOption {  // up to `models` models with every one of `keywords` (none: any model of the faction)
    std::vector<std::string> keywords;
    int models = 0;
    friend bool operator==(const AllyOption&, const AllyOption&) = default;
};
struct AllyAllowance {
    std::string faction;      // the allied units' faction keyword ("Imperial Knights")
    std::string every_model;  // "If every model in your army has the <K> keyword"
    std::vector<AllyOption> options;  // "either ... or ..."
    bool not_warlord = false;      // "None of these models can be your WARLORD"
    bool no_enhancements = false;  // "they cannot be given Enhancements"
    friend bool operator==(const AllyAllowance&, const AllyAllowance&) = default;
};
struct RuleSource {  // a Wahapedia rule: its name, its row ("wahapedia:<id>") and its text's hash (D-147's fnv1a64)
    std::string rule;
    std::string source;
    std::string hash;
    friend bool operator==(const RuleSource&, const RuleSource&) = default;
};
struct MusterRule {
    std::string rule;                 // its name
    std::string army_faction;         // <K>: the rule applies when the roster's army faction is this keyword
    bool no_detachments = false;      // "ignore the Select Detachment Rules step"
    bool warlord_without_character = false;  // the Warlord is any <K> model
    ForceDisposition disposition = ForceDisposition::TakeAndHold;  // "Your army has the ... force disposition"
    // M152 (D-154): an allies rule (army_faction empty, the flags false): its source, and Titanicus Traitoris's swap
    // ("replace all instances of the IMPERIUM keyword with CHAOS ... on this Army Rules card") where it applies.
    std::optional<RuleSource> source;
    std::optional<AllyAllowance> allies;
    std::optional<RuleSource> swap;
    friend bool operator==(const MusterRule&, const MusterRule&) = default;
};

// D-140: what load_catalogue reads beside the file (each offered datasheet's keywords, the army faction keywords).
// Derived: not written by to_json and ignored by ==, as GameState's deployment-map geometry (D-120).
struct DatasheetKeywords {
    std::string name;
    std::vector<std::string> faction_keywords;
    std::vector<std::string> keywords;
};
struct CatalogueDerived {
    bool loaded = false;
    std::vector<std::string> army_faction_keywords;   // 25.02's choices (D-140)
    std::map<std::string, DatasheetKeywords> by_path;  // every offered datasheet with a path
    friend bool operator==(const CatalogueDerived&, const CatalogueDerived&) { return true; }
};

// A catalogue file ("kind": "vibehammer-catalogue"). A library has no roster data (D-139 section 1).
struct Catalogue {
    CatalogueSource source;
    std::string name;
    std::string id;
    bool library = false;
    std::vector<CatalogueLink> links;
    std::vector<CatalogueDatasheet> datasheets;
    std::vector<Detachment> detachments;
    std::vector<Enhancement> enhancements;
    std::vector<WarlordEntry> warlord;
    std::vector<CatalogueAlly> allies;
    std::vector<CategoryLimit> category_limits;
    std::vector<ArmyRule> army_rules;      // M144 (D-146): omitted from JSON when empty
    std::vector<MusterRule> muster_rules;  // M144 (D-146): omitted from JSON when empty
    CatalogueDerived derived;
    friend bool operator==(const Catalogue&, const Catalogue&) = default;
};

void to_json(nlohmann::json& j, const BearerCondition& v);
void from_json(const nlohmann::json& j, BearerCondition& v);
void to_json(nlohmann::json& j, const Catalogue& v);  // the file's form (derived left out)
void from_json(const nlohmann::json& j, Catalogue& v);  // strict: throws DataError on an unknown field or bad data

// Parses a catalogue file's JSON (no derived data). Throws DataError, naming `where`.
[[nodiscard]] Catalogue parse_catalogue(const nlohmann::json& j, const std::string& where = "catalogue");
// Reads <repo_root>/<file> (repo-relative, e.g. "data/catalogues/orks.json") and, for a faction catalogue, the derived
// data from each offered datasheet file's keywords. Throws DataError on a missing or malformed file.
[[nodiscard]] Catalogue load_catalogue(const std::filesystem::path& repo_root, const std::string& file);
// Every file under <repo_root>/data/catalogues/, repo-relative and sorted.
[[nodiscard]] std::vector<std::string> catalogue_files(const std::filesystem::path& repo_root);
// Every catalogue of catalogue_files, loaded; `factions_only` leaves the libraries out.
[[nodiscard]] std::vector<Catalogue> load_catalogues(const std::filesystem::path& repo_root, bool factions_only = true);
[[nodiscard]] const Catalogue* find_catalogue(const std::vector<Catalogue>& catalogues, std::string_view name);

// ---- Queries (25.02-25.04, the Companion's step 1) ----

[[nodiscard]] const Detachment* find_detachment(const Catalogue& c, std::string_view name);
// An enhancement's name is not unique in a catalogue (D-140: Chaos Space Marines' Warp-fuelled Thrusters is one of two
// detachments, with different restrictions): the one of `detachment`, or the first of that name when it is empty.
[[nodiscard]] const Enhancement* find_enhancement(const Catalogue& c, std::string_view name,
                                                  std::string_view detachment = {});
[[nodiscard]] const CatalogueDatasheet* find_offered(const Catalogue& c, std::string_view name);

// 25.02 (D-140): the faction keywords an army of this catalogue can note as its army faction: a muster rule's (M144,
// D-146: Towering Example's), then those of the CHARACTER datasheets it offers that may be its Warlord, most first.
// Empty before load_catalogue's derived data, or when none.
[[nodiscard]] const std::vector<std::string>& army_faction_keywords(const Catalogue& c);

// M144 (D-146): the muster rule that applies to an army of this catalogue whose army faction is `army_faction`
// (case-insensitive); nullptr when none does. Towering Example's form only (M152: allies rules are ally_rules').
[[nodiscard]] const MusterRule* muster_rule(const Catalogue& c, std::string_view army_faction);

// M144 (D-146): a datasheet's faction keywords in an army of this catalogue: its file's (`sheet`) and those the
// catalogue's link adds to the offered datasheet at `unit_file` (repo-relative; an old flat path or a frozen copy is read
// as its datasheet), each once.
[[nodiscard]] std::vector<std::string> offered_faction_keywords(const Catalogue& c, std::string_view unit_file,
                                                                const Datasheet& sheet);
// M152 (D-154): every keyword of a datasheet in an army of this catalogue: its file's keywords and faction keywords and
// those the catalogue's link adds (offered_faction_keywords, CatalogueDatasheet::keywords), each once.
[[nodiscard]] std::vector<std::string> offered_keywords(const Catalogue& c, std::string_view unit_file,
                                                        const Datasheet& sheet);
// M152 (D-154): the catalogue's allies rules (Titanic Support, Freeblades, Dreadblades), in the file's order.
[[nodiscard]] std::vector<const MusterRule*> ally_rules(const Catalogue& c);
// The offered datasheet at `unit_file`, read as offered_faction_keywords reads it; nullptr when not offered.
[[nodiscard]] const CatalogueDatasheet* offered_at(const Catalogue& c, std::string_view unit_file);

// The Companion's step 1: the force dispositions the named detachments give, in kForceDispositions order. A name that
// is not one of the catalogue's detachments gives none (M139 reports it). With a muster rule (M144, D-146) see
// roster_dispositions.
[[nodiscard]] std::vector<ForceDisposition> available_dispositions(const Catalogue& c,
                                                                   std::span<const std::string> detachments);
// M144 (D-146): the force dispositions an army of this catalogue with this army faction and these detachments has: the
// muster rule's alone ("Your army has the Take and Hold force disposition") when one applies, else
// available_dispositions.
[[nodiscard]] std::vector<ForceDisposition> roster_dispositions(const Catalogue& c, std::string_view army_faction,
                                                                std::span<const std::string> detachments);

// 25.04 "units available to your army faction" (D-139, D-140): why the offered datasheet can't be taken with these
// detachments (excluded or not converted; only with a detachment not chosen; ruled out by a chosen one), rule-cited;
// nullopt when it can. Category limits and unit limits are the list's (M139).
[[nodiscard]] std::optional<std::string> unit_availability_problem(const Catalogue& c,
                                                                   std::span<const std::string> detachments,
                                                                   const CatalogueDatasheet& sheet);
// The offered datasheets with no unit_availability_problem, in the file's order.
[[nodiscard]] std::vector<const CatalogueDatasheet*> available_units(const Catalogue& c,
                                                                     std::span<const std::string> detachments);
// D-139 section 8: a category limit's cap at `size`, a chosen detachment's where it changes it; nullopt: no cap. A
// conditional limit (M152) has none here: see the form with the army's units.
[[nodiscard]] std::optional<int> category_limit_cap(const CategoryLimit& limit, BattleSize size,
                                                    std::span<const std::string> detachments);
// M152 (D-154): the same with the army's units (`army`: each unit's datasheet name): a conditional limit's steps on
// them (a negative result: no cap), else the form above.
[[nodiscard]] std::optional<int> category_limit_cap(const CategoryLimit& limit, BattleSize size,
                                                    std::span<const std::string> detachments,
                                                    std::span<const std::string> army);
[[nodiscard]] bool army_condition_holds(const ArmyCondition& condition, std::span<const std::string> army);

// 25.04 "the enhancements ... from the detachments you selected": the catalogue's enhancements of `detachment`, or of
// any of `detachments` (each once), in the file's order.
[[nodiscard]] std::vector<const Enhancement*> enhancements_of(const Catalogue& c, std::string_view detachment);
[[nodiscard]] std::vector<const Enhancement*> enhancements_of(const Catalogue& c,
                                                              std::span<const std::string> detachments);

// What a bearer condition reads of a model: its datasheet's name (a keyword too: app 02.01.01), keywords and faction
// keywords (02.05), and its model type.
struct BearerFacts {
    std::string datasheet;
    std::string model_type;
    std::vector<std::string> keywords;  // keywords and faction keywords
};
[[nodiscard]] BearerFacts bearer_facts(const Datasheet& sheet, std::string_view model_type);
[[nodiscard]] bool bearer_allows(const BearerCondition& condition, const BearerFacts& facts);
[[nodiscard]] std::string bearer_text(const BearerCondition& condition);  // "(Canoness or Palatine)"
// 25.04: the enhancement's own restriction on its bearer (D-139's `bearer`), rule-cited; nullopt when the model may
// bear it. 25.04's own conditions (a CHARACTER, no EPIC HERO, Upgrades) are M139's list checks.
[[nodiscard]] std::optional<std::string> enhancement_bearer_problem(const Enhancement& e, const Datasheet& sheet,
                                                                    std::string_view model_type);

// 19.01 (D-139 section 5): the bodyguard datasheets `leader` can lead with these detachments and this enhancement (on
// one of its models; nullptr: none) chosen: the enhancement's override, else a chosen detachment's, else the
// datasheet's own "bodyguards" (D-109). An override replaces the list.
[[nodiscard]] std::vector<std::string> bodyguards_with(const Catalogue& c, std::span<const std::string> detachments,
                                                       const Enhancement* enhancement, const Datasheet& leader);

// 25.04: the Warlord rule of the datasheet at `unit_file` (repo-relative; an old flat path is read as its new one) in
// an army of this catalogue: Must, Cannot, or May when the file lists neither.
[[nodiscard]] WarlordRule warlord_rule(const Catalogue& c, std::string_view unit_file);
[[nodiscard]] std::string_view warlord_rule_name(WarlordRule rule) noexcept;  // "may", "must", "cannot"

}  // namespace wh40k::core
