#pragma once

// M139 (D-141): app 25 Muster Armies as validation. A format-2 army list (ArmyList::roster) records an army faction
// (25.02), its battle size (25.03), detachments, a Warlord and enhancements (25.04) and a force disposition (the
// Tournament Companion's step 1); muster_problems checks them against the faction's catalogue (M138, D-140: its
// detachments, enhancements, Warlord rules, units available and category limits), each problem rule-cited. It is part of
// army_problems for a format-2 list; a format-1 list keeps D-079's checks. M144 (D-146): a catalogue's muster rule
// (Towering Example), the Ynnead Warlord by datasheet ids, and unverified_limits' notes. Read-only and deterministic.

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/data/army_list.hpp"
#include "core/data/catalogue.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/rule_records.hpp"

namespace wh40k::core {

// 25.04: the catalogue's enhancement the list's unit `i` is given: of the record's detachment when it names one (and
// that detachment is selected), else the one of that name among the roster's detachments' enhancements. nullptr when
// the unit has none, the list is format 1, or it can't be found or is ambiguous (enhancement_record_problem says why).
[[nodiscard]] const Enhancement* roster_enhancement(const Catalogue& c, const ArmyList& list, std::size_t i);
// Why roster_enhancement finds none for a unit that has a record, rule-cited; nullopt when it finds one.
[[nodiscard]] std::optional<std::string> enhancement_record_problem(const Catalogue& c, const ArmyList& list,
                                                                    std::size_t i);

// 19.01 with the roster (D-139 section 5, D-140): the bodyguard datasheets the list's unit `i` (a leader or support
// unit, `sheet`) can lead with the roster's detachments and its own enhancement chosen (bodyguards_with).
// M162 (D-168): with `marks` (a muster rule that has attached units share a mark, roster_marks) a detachment's pairing
// that BSData conditions on a mark the fetch tool can't read (AttachmentOverride::unread) offers those bodyguards too:
// mark_problems checks the shared mark.
// M174b (D-189, AT1): with `records`, a datasheet ability's "bodyguard" muster part ("If a MINISTORUM PRIEST or
// INQUISITOR model from your army with the Leader ability can be attached to a SISTERS OF BATTLE SQUAD, it can be
// attached to this unit instead": Attached Unit) widens the list with that ability's datasheets.
[[nodiscard]] std::vector<std::string> roster_bodyguards(const Catalogue& c, const ArmyList& list, std::size_t i,
                                                         const Datasheet& sheet, const RecordMarks* marks = nullptr,
                                                         const RuleRecords* records = nullptr);

// M162 (D-168): the Marks of Chaos (a detachment rule record's "muster": {"marks": ...}): the rule of one of the roster's
// detachments (by its rules' ids in `records`), nullptr without one (or for a format-1 list).
[[nodiscard]] const RecordMarks* roster_marks(const Catalogue& c, const RuleRecords* records, const ArmyList& list);
[[nodiscard]] const RecordMarks* roster_marks(const Faction& faction, const ArmyList& list);
// Whether a unit of this datasheet must gain a mark (one of `marks.units` without one of the marks), the marks it can
// gain (none of `forbidden`'s for it), and the marks it has (its datasheet's and the one it gained), in the rule's order.
[[nodiscard]] bool needs_mark(const RecordMarks& marks, const Datasheet& sheet);
[[nodiscard]] std::vector<std::string> mark_options(const RecordMarks& marks, const Datasheet& sheet);
// The datasheet as the unit has it: with the mark it gained among its keywords (an enhancement's bearer "TZEENTCH").
[[nodiscard]] Datasheet marked_sheet(const Datasheet& sheet, const ArmyUnit& unit);
[[nodiscard]] std::vector<std::string> unit_marks(const RecordMarks& marks, const Datasheet& sheet, const ArmyUnit& unit);
// The list's problems with its marks, rule-cited "25.04 (D-168): ": each unit that must gain one has one it can gain, no
// other unit has one, and (with "same_mark") a CHARACTER or EPIC HERO unit attached to a unit (19.01) and a unit
// embarked within a TRANSPORT (18.01) share one. Without `marks` only the marks given (a unit can't gain one).
[[nodiscard]] std::vector<ArmyProblem> mark_problems(const ArmyList& list, const RecordMarks* marks,
                                                     std::span<const Datasheet* const> sheets);

// M168 (D-174): the roster's detachment rules' other muster parts (a record's "muster": "keywords", "warlord",
// "select"), in the roster's order; empty for a format-1 list or without records.
// M173 (D-180, AS4): then the selections of the datasheet abilities of the list's units (a datasheet ability record's
// "muster": "select"), each once, in record order.
[[nodiscard]] std::vector<const RecordMuster*> roster_muster(const Catalogue& c, const RuleRecords* records,
                                                             const ArmyList& list);
[[nodiscard]] std::vector<const RecordMuster*> roster_muster(const Faction& faction, const ArmyList& list);
// What the list's unit `i` gains from them: the keywords of the parts its datasheet matches, and the keywords and core
// abilities of the selections it is in (ArmyUnit::selected); with "attached", a CHARACTER unit that is no EPIC HERO
// attached to a selected unit (19.01) gains the selection's core abilities too. `rules` names the rules it gains from.
// M173 (D-180, AS4): with "leads", a selected unit gains them only while leading a unit (attached to it, 19.01), and
// that bodyguard unit gains them too.
struct MusterGains {
    std::vector<std::string> keywords;
    std::vector<std::string> abilities;
    std::vector<std::string> rules;
    [[nodiscard]] bool empty() const { return keywords.empty() && abilities.empty(); }
};
[[nodiscard]] MusterGains muster_gains(std::span<const RecordMuster* const> muster, const ArmyList& list, std::size_t i,
                                       std::span<const Datasheet* const> sheets);
// The datasheet with the keywords the unit gains (marked_sheet's mark and muster_gains'): 25.03's BATTLELINE limit,
// a selected CHARACTER as the Warlord or an enhancement's bearer.
[[nodiscard]] Datasheet muster_sheet(const Datasheet& sheet, const ArmyUnit& unit, const MusterGains& gains);
// Whether a rule lets a unit of the datasheet be the WARLORD although its own rule says it cannot (Vanguard Prime).
[[nodiscard]] bool muster_warlord_allowed(std::span<const RecordMuster* const> muster, const Datasheet& sheet);
// The rules whose selection a unit of the datasheet can be in (the builder's choice), by name.
[[nodiscard]] std::vector<std::string> selection_options(std::span<const RecordMuster* const> muster,
                                                         const Datasheet& sheet);
// M173 (D-180): a muster part's filter (keywords and datasheet names, app 02.01.01) matches the datasheet.
[[nodiscard]] bool muster_filter_matches(const RecordUnitFilter& filter, const Datasheet& sheet);
// M173 (D-180): the roster's detachment rules' muster parts with the detachment each is of ("this detachment": AS2's
// enhancements), in the roster's order (roster_muster's detachment part).
struct MusterPart {
    const RecordMuster* muster = nullptr;
    std::string detachment;
};
[[nodiscard]] std::vector<MusterPart> roster_muster_parts(const Catalogue& c, const RuleRecords* records,
                                                          const ArmyList& list);
[[nodiscard]] std::vector<MusterPart> roster_muster_parts(const Faction& faction, const ArmyList& list);
// M173 (D-180, AS1, AS2): why a unit of the datasheet can't be included: the "cannot_include" part it matches (the
// chapters' restriction), unless an "allies" part of another detachment rule includes it ("You can include Deathwatch
// units in your army, even though they do not have the same Chapter faction keyword"); nullopt when it can be.
[[nodiscard]] std::optional<std::string> inclusion_problem(std::span<const MusterPart> parts, const Datasheet& sheet);
// The list's problems with them, rule-cited "25.04 (D-180): ": each unit included (inclusion_problem), each "allies"
// part's units together at most its points (`points[i]`: unit i's points, its enhancement's included), none of them the
// WARLORD's unit with "not_warlord", and an enhancement given to a unit of its "enhancements" units only from its own
// detachment.
[[nodiscard]] std::vector<ArmyProblem> inclusion_problems(const ArmyList& list, const Catalogue& c,
                                                          std::span<const MusterPart> parts,
                                                          std::span<const Datasheet* const> sheets,
                                                          std::span<const int> points);
// M179 (D-196, F7; D-189, TP2): the transport capacity each model of type `model_type` of the list's unit `unit` (its
// datasheet `sheet`) takes up by a record's "transport_spaces" (the highest where several hold), read from its
// datasheet's abilities and the army rules it lists; nullopt: none (the TRANSPORT's own count).
[[nodiscard]] std::optional<int> roster_transport_spaces(const Catalogue& c, const RuleRecords* records,
                                                         const ArmyUnit& unit, const Datasheet& sheet,
                                                         const std::string& model_type);
// M180 (D-197; D-189, TP2): the list's unit `unit` (its datasheet `sheet`) has a record's "embark_as_bodyguard" (Authority
// of the Inquisition), read from its datasheet's abilities and the army rules it lists, as roster_transport_spaces: while
// leading a unit it is eligible to embark within any TRANSPORT its bodyguard unit can.
[[nodiscard]] bool roster_embarks_as_bodyguard(const Catalogue& c, const RuleRecords* records, const ArmyUnit& unit,
                                               const Datasheet& sheet);
// M181b (D-199, LS1): the "split" muster part of the datasheet's own abilities or the army rules it lists (Old Greymanes,
// Let Loose the Wolves) for a unit of datasheet `sheet` at `unit_file`; nullptr: none (the unit can't be split).
[[nodiscard]] const RecordMusterSplit* unit_split_rule(const Catalogue& c, const RuleRecords* records,
                                                       const std::string& unit_file, const Datasheet& sheet);
// M181b (D-199, LS1): the list's problems with its splits, rule-cited "25.04 (D-199): ": a unit split has a "split" part
// (unit_split_rule) and makes two units of one or more models each.
[[nodiscard]] std::vector<ArmyProblem> split_problems(const ArmyList& list, const Catalogue& c,
                                                      const RuleRecords* records, std::span<const Datasheet* const> sheets);
// M181b (D-199, LS2): whether the list's unit `i` (datasheet `sheet`) has a datasheet ability's "support_with" part whose
// filter a unit of the list matches (`sheets`: the list's datasheets, nullptr for one not resolved): its Leader ability is
// then the Support ability (Captain of the Honour Guard). False for a format-1 list or without records.
[[nodiscard]] bool roster_support(const Catalogue& c, const RuleRecords* records, const ArmyList& list, std::size_t i,
                                  const Datasheet& sheet, std::span<const Datasheet* const> sheets);
// M185 (D-211, X11): whether a unit of datasheet `sheet` at `unit_file` has a datasheet ability's "no_enhancements" part
// (its units can't be given Enhancements: the Transcendent C'tan); false without records.
[[nodiscard]] bool unit_no_enhancements(const Catalogue& c, const RuleRecords* records, const std::string& unit_file,
                                        const Datasheet& sheet);
// The list's problems with it, rule-cited "25.04 (D-211): ": a unit with "no_enhancements" given one.
[[nodiscard]] std::vector<ArmyProblem> no_enhancement_problems(const ArmyList& list, const Catalogue& c,
                                                               const RuleRecords* records,
                                                               std::span<const Datasheet* const> sheets);
// M210 (D-240): sets the datasheet's `joins` and `leaders` (Loyal Protector, Unit Composition) from its datasheet
// abilities' and army rules' muster parts; unchanged without them.
void set_unit_rules(const Catalogue& c, const RuleRecords* records, const std::string& unit_file, Datasheet& sheet);
// The list's datasheets with roster_support's swap made (as_support) and set_unit_rules' rules set, each a copy;
// `sheets[i]` nullptr stays an empty datasheet.
[[nodiscard]] std::vector<Datasheet> roster_role_sheets(const Catalogue& c, const RuleRecords* records,
                                                        const ArmyList& list, std::span<const Datasheet* const> sheets);

// The list's problems with its selections, rule-cited "25.04 (D-174): ": a unit is selected only by a rule of the
// roster's detachments whose selection its datasheet matches, and each selection takes at most its number for the
// battle size (units, or models with "models").
[[nodiscard]] std::vector<ArmyProblem> selection_problems(const ArmyList& list,
                                                          std::span<const RecordMuster* const> muster,
                                                          std::span<const Datasheet* const> sheets);

// The roster's own checks of a format-2 list against the catalogue: 25.01 (what the roster must record), 25.02 (the
// army faction), 25.03 (DP, the enhancement limit, unit limits), 25.04 (detachments and their restrictions, units
// available and category limits, the Warlord, enhancements) and the Companion's step 1 (a recorded disposition is one
// the detachments give). `sheets[i]` is unit i's datasheet (nullptr when it can't be resolved; army_problems reports
// it). Points, attachments, reserves, transports and the layout are army_problems' own. Unit-level problems name the
// unit. Empty for a format-1 list.
// M168 (D-174): `muster` (roster_muster) lets a datasheet be the WARLORD (muster_warlord_allowed).
[[nodiscard]] std::vector<ArmyProblem> muster_problems(const ArmyList& list, const Catalogue& c,
                                                       std::span<const Datasheet* const> sheets,
                                                       std::span<const RecordMuster* const> muster = {});

// M152 (D-154): an allies rule (Titanic Support, Freeblades, Dreadblades): does a unit of the datasheet at `unit_file`
// come under it in an army of this catalogue with this army faction (the rule's faction keyword, not the army's);
// the list's units that do; and the rules' problems alone (muster_problems has them too), rule-cited "25.04 (D-154)".
[[nodiscard]] bool ally_unit(const Catalogue& c, const MusterRule& rule, std::string_view army_faction,
                             std::string_view unit_file, const Datasheet& sheet);
[[nodiscard]] std::vector<std::size_t> ally_units(const ArmyList& list, const Catalogue& c,
                                                  std::span<const Datasheet* const> sheets, const MusterRule& rule);
[[nodiscard]] std::vector<ArmyProblem> ally_problems(const ArmyList& list, const Catalogue& c,
                                                     std::span<const Datasheet* const> sheets);

// M144 (D-146): 25.04's "all restrictions" that can't be checked: one note per category limit BSData marks unknown (its
// cap depends on the army's other units, D-139 section 8) that covers a unit of the list, naming the first such unit:
// "legality unverified". Not part of army_problems: a note never blocks a list or a game. Empty for a format-1 list.
[[nodiscard]] std::vector<ArmyProblem> unverified_limits(const ArmyList& list, const Catalogue& c,
                                                         std::span<const Datasheet* const> sheets);
// The same, resolving the list's datasheets (one that can't be resolved counts for nothing) against the faction's
// catalogue; empty without one.
[[nodiscard]] std::vector<ArmyProblem> unverified_limits(const ArmyList& list, const Faction& faction,
                                                         const DatasheetResolver& resolve);

// The Companion's step 1 (D-141; D-146 with a muster rule): why an army whose dispositions are `given` can't play
// `disposition`, in plain words (D-190 part 41), for the roster's own check and the mission pack's.
[[nodiscard]] std::string disposition_not_given(const MusterRule* rule, const std::vector<ForceDisposition>& given,
                                                ForceDisposition disposition);

}  // namespace wh40k::core
