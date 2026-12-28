#!/usr/bin/env python3
"""M103 (D-105): unit tests for tools/fetch_bsdata.py's ability name modifiers and hidden conditions; M107 (D-109):
the bodyguard lists read from BSData's Leading / Supporting associations; M115 (D-117): hull footprints (17.02);
M135 (D-137): --all's lister, its failure capture and its folders; M136 (D-138): the datasheet gaps (bases, profiles,
characteristic modifiers, Hunter profiles, weapon names, entry abilities, list_building's new shapes, the cross-check);
M137 (D-139): the roster data (detachments, enhancements, the Warlord rules, the pairings a detachment changes, allies
and their caps, transport capacities) and its cross-check's readers. M143 (D-145): --swap on a synthetic modified
catalogue set in a copy of the repo's data (D145_Swap; D145_SwapStates with the engine's checker, its own CTest), and
the drift report's readers on synthetic exports (D145_Drift). M144 (D-146): the corrections over BSData
(D146_Corrections), Towering Example, the link faction keywords, warlord_in and the N-of weapon groups (D146_*).
M157 (D-163): the corrections of a datasheet's keywords and of the catalogues a link is hidden for (D163_Corrections).

Synthetic BSData nodes only (no download, no cache), so CTest can run it anywhere Python 3 is found:
    python tools/test_fetch_bsdata.py
"""
from __future__ import annotations

import contextlib
import copy
import hashlib
import importlib.util
import io
import json
import os
import shutil
import sys
import tempfile
import unittest
from pathlib import Path

_SPEC = importlib.util.spec_from_file_location("fetch_bsdata", Path(__file__).resolve().parent / "fetch_bsdata.py")
fb = importlib.util.module_from_spec(_SPEC)
_SPEC.loader.exec_module(fb)

CHAMELEONIC = "2b0d-6060-7697-47a0"   # an enhancement, no part of the unit's own entries
BOARDING_ACTIONS = "1d6e-2579-8e7f-1ed4"

UNIT = {
    "id": "unit-1", "name": "Genestealers", "type": "unit",
    "categoryLinks": [{"targetId": "cat-infantry", "name": "Infantry"}],
    "selectionEntries": [{"id": "opt-1", "name": "Acid maw", "type": "upgrade"}],
}


def name_of(node: dict, name: str) -> tuple[str | None, str]:
    """ability_name's result, and what it printed to stderr."""
    err = io.StringIO()
    with contextlib.redirect_stderr(err):
        out = fb.ability_name(node, name, UNIT, fb.Index([UNIT]), "Genestealers")
    return out, err.getvalue()


def cond(**kw) -> dict:
    return {"field": "selections", "scope": "self", "type": "lessThan", "value": 1, **kw}


class R24_08_DeadlyDemise(unittest.TestCase):
    def test_the_x_is_appended_from_the_name_modifier(self):
        link = {"modifiers": [{"field": "name", "type": "append", "value": "D6"}]}
        self.assertEqual(name_of(link, "Deadly Demise"), ("Deadly Demise D6", ""))

    def test_without_a_modifier_the_name_is_unchanged(self):
        self.assertEqual(name_of({}, "Deadly Demise"), ("Deadly Demise", ""))


class R24_12_FeelNoPain(unittest.TestCase):
    def test_the_x_is_appended(self):
        link = {"modifiers": [{"field": "name", "type": "append", "value": "5+"}]}
        self.assertEqual(name_of(link, "Feel No Pain")[0], "Feel No Pain 5+")

    def test_a_set_modifier_replaces_the_name(self):
        link = {"modifiers": [{"field": "name", "type": "set", "value": "Feel No Pain 6+"}]}
        self.assertEqual(name_of(link, "Feel No Pain")[0], "Feel No Pain 6+")


class R24_31_Scouts(unittest.TestCase):
    def test_the_x_is_appended_with_its_inch_mark(self):
        link = {"modifiers": [{"field": "name", "type": "append", "value": '8"'}]}
        self.assertEqual(name_of(link, "Scouts")[0], 'Scouts 8"')


class R24_14_FiringDeck(unittest.TestCase):
    def test_the_x_is_appended(self):
        link = {"modifiers": [{"field": "name", "type": "append", "value": "2"}]}
        self.assertEqual(name_of(link, "Firing Deck")[0], "Firing Deck 2")


class R24_24_LoneOperative(unittest.TestCase):
    def test_the_plain_form_has_no_modifier(self):
        self.assertEqual(name_of({}, "Lone Operative"), ("Lone Operative", ""))


class D105_Conditions(unittest.TestCase):
    def test_a_name_modifier_whose_condition_fails_is_not_applied(self):
        # "D6 when the unit has an entry it lacks" (the Macro Organism's form): an entry outside the unit counts 0.
        link = {"modifiers": [{"field": "name", "type": "append", "value": "D6",
                               "conditions": [cond(childId=CHAMELEONIC, type="atLeast")]}]}
        self.assertEqual(name_of(link, "Deadly Demise")[0], "Deadly Demise")

    def test_a_name_modifier_on_an_unknowable_condition_is_reported_and_not_applied(self):
        link = {"modifiers": [{"field": "name", "type": "append", "value": "D6",
                               "conditions": [cond(childId="opt-1", type="atLeast")]}]}  # depends on the loadout
        name, err = name_of(link, "Deadly Demise")
        self.assertEqual(name, "Deadly Demise")
        self.assertIn("not applied", err)

    def test_chameleonic_stealth_is_hidden_without_the_enhancement_or_an_attached_unit(self):
        # D-070: the Genestealers' Stealth, hidden unless Chameleonic is taken and a leader is attached.
        link = {"modifiers": [{"field": "hidden", "type": "set", "value": True, "conditionGroups": [
            {"type": "or", "conditions": [cond(childId=CHAMELEONIC),
                                          cond(field="associations", childId="any")]}]}]}
        name, err = name_of(link, "Stealth")
        self.assertIsNone(name)
        self.assertIn("hidden", err)

    def test_an_and_group_with_one_false_condition_does_not_hide(self):
        link = {"modifiers": [{"field": "hidden", "type": "set", "value": True, "conditionGroups": [
            {"type": "and", "conditions": [cond(childId=CHAMELEONIC),
                                           cond(field="associations", childId="any", type="atLeast")]}]}]}
        self.assertEqual(name_of(link, "Stealth")[0], "Stealth")

    def test_a_force_condition_is_reported_and_the_ability_kept(self):
        # "Deep Strike, hidden unless the army has the Ambush Predators detachment": not known for a datasheet.
        link = {"modifiers": [{"field": "hidden", "type": "set", "value": True,
                               "conditions": [cond(scope="force", childId="cf1b-eb18-c465-27a5")]}]}
        name, err = name_of(link, "Deep Strike")
        self.assertEqual(name, "Deep Strike")
        self.assertIn("not applied", err)

    def test_other_game_modes_never_apply(self):
        # D-079: hidden in a Boarding Actions force: not this game, so shown.
        link = {"modifiers": [{"field": "hidden", "type": "set", "value": True,
                               "conditions": [cond(scope="force", childId=BOARDING_ACTIONS, type="instanceOf")]}]}
        self.assertEqual(name_of(link, "Skulking Horrors"), ("Skulking Horrors", ""))

    def test_instance_of_the_units_own_category(self):
        link = {"modifiers": [{"field": "name", "type": "append", "value": "1",
                               "conditions": [cond(childId="cat-infantry", type="instanceOf")]}]}
        self.assertEqual(name_of(link, "Deadly Demise")[0], "Deadly Demise 1")

    def test_a_repeating_modifier_is_reported(self):
        link = {"modifiers": [{"field": "name", "type": "append", "value": "1", "repeats": [{"value": 1}]}]}
        name, err = name_of(link, "Firing Deck")
        self.assertEqual(name, "Firing Deck")
        self.assertIn("not applied", err)

    def test_an_unconditionally_hidden_link_is_left_out(self):
        self.assertIsNone(name_of({"hidden": True}, "Stealth")[0])

    def test_other_fields_are_ignored(self):
        link = {"modifiers": [{"field": "page", "type": "set", "value": "12"}]}
        self.assertEqual(name_of(link, "Leader"), ("Leader", ""))


# ---- D-109 (M107): the bodyguards a leader can lead (19.01) ----

DETACHMENT = "det-1"  # an upgrade entry (a detachment): never chosen in a custom battle
BODYGUARDS = [
    {"id": "ds-legionaries", "name": "Legionaries", "type": "unit", "categoryLinks": [{"targetId": "cat-legionaries"}]},
    {"id": "ds-chosen", "name": "Chosen", "type": "unit", "categoryLinks": [{"targetId": "cat-chosen"}]},
    {"id": "ds-havocs", "name": "Havocs", "type": "unit", "categoryLinks": [{"targetId": "cat-havocs"}]},
    {"id": DETACHMENT, "name": "Pactbound Zealots", "type": "upgrade"},
]


def lead(*groups: dict, name: str = "Leading") -> dict:
    return {"id": "lord", "name": "Chaos Lord", "type": "model",
            "associations": [{"name": name, "label": "Leader", "conditionGroups": list(groups)}]}


def self_is(*cats: str) -> dict:
    return {"type": "or", "conditions": [{"type": "instanceOf", "scope": "self", "field": "selections",
                                           "childId": c, "value": 1} for c in cats]}


def bodyguards(leader: dict) -> tuple[list[str], str]:
    cat = {"sharedSelectionEntries": [leader, *BODYGUARDS]}
    err = io.StringIO()
    with contextlib.redirect_stderr(err):
        out = fb.read_bodyguards(fb.Index([cat]), [cat], leader, leader["name"])
    return out, err.getvalue()


class R19_01_FormingAttachedUnits(unittest.TestCase):
    def test_the_bodyguards_are_the_datasheets_the_conditions_name_sorted(self):
        self.assertEqual(bodyguards(lead(self_is("cat-legionaries", "cat-chosen"))), (["Chosen", "Legionaries"], ""))

    def test_a_support_units_supporting_association_counts_too(self):
        self.assertEqual(bodyguards(lead(self_is("cat-havocs"), name="Supporting"))[0], ["Havocs"])

    def test_other_associations_lead_nothing(self):
        self.assertEqual(bodyguards(lead(self_is("cat-havocs"), name="Chaos Icon"))[0], [])

    def test_a_detachment_branch_is_false_without_the_detachment(self):
        without = {"type": "and", "conditions": [{"type": "lessThan", "scope": "force", "field": "selections",
                                                  "childId": DETACHMENT, "value": 1}],
                   "conditionGroups": [self_is("cat-legionaries")]}
        with_it = {"type": "and", "conditions": [{"type": "atLeast", "scope": "force", "field": "selections",
                                                  "childId": DETACHMENT, "value": 1}],
                   "conditionGroups": [self_is("cat-havocs")]}
        self.assertEqual(bodyguards(lead({"type": "or", "conditionGroups": [without, with_it]})), (["Legionaries"], ""))

    def test_a_condition_on_another_datasheet_in_the_army_is_left_out_with_a_warning(self):
        other = {"type": "and", "conditions": [{"type": "atLeast", "scope": "force", "field": "selections",
                                                "childId": "ds-chosen", "value": 1}],
                 "conditionGroups": [self_is("cat-havocs")]}
        names, err = bodyguards(lead(other))
        self.assertEqual(names, [])
        self.assertIn("D-109", err)

    def test_no_association_no_bodyguards(self):
        self.assertEqual(bodyguards({"id": "x", "name": "Havocs", "type": "unit"}), ([], ""))


class R17_02_Frame(unittest.TestCase):
    """M115 (D-117): a model without a base ("Hull") plays on the footprint table's oval, marked "hull"."""

    TABLE = {"Stand-in Tank": {"length_mm": 120, "width_mm": 90}, "Stand-in Drum": {"length_mm": 60, "width_mm": 60}}

    def test_a_listed_hull_is_an_oval_marked_hull(self):
        self.assertEqual(fb.parse_base("Hull", "Stand-in Tank", self.TABLE),
                         {"shape": "oval", "diameter_mm": 90, "length_mm": 120, "hull": True})
        self.assertEqual(fb.parse_base("hull", "Stand-in Drum", self.TABLE),
                         {"shape": "round", "diameter_mm": 60, "hull": True})

    def test_an_unlisted_hull_stays_unread(self):
        self.assertIsNone(fb.parse_base("Hull", "Stand-in Other", self.TABLE))
        self.assertIsNone(fb.parse_base("Hull"))  # no name: as before (D-070)

    def test_bases_with_a_size_are_unchanged(self):
        self.assertEqual(fb.parse_base("32mm", "Stand-in Tank", self.TABLE), {"shape": "round", "diameter_mm": 32.0})
        self.assertEqual(fb.parse_base("120x92mm", "Stand-in Tank", self.TABLE),
                         {"shape": "oval", "diameter_mm": 92, "length_mm": 120})

    def test_the_shipped_table_loads(self):
        self.assertIsInstance(fb.hull_footprints(), dict)

    def test_the_profile_warns_with_the_table_named(self):
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            info = fb.parse_unit_profile({"name": "Unlisted Hull", "characteristics": [{"name": "Base", "$text": "Hull"}]})
        self.assertIsNone(info["base"])
        self.assertIn("tools/hull_footprints.json", err.getvalue())


# ---- D-137 (M135): --all over a synthetic catalogue set ----

GAME_SYSTEM = {"gameSystem": {"id": "gs", "name": "Game", "sharedSelectionEntries": [
    {"id": "gs-unbound", "name": "Unbound Thing", "type": "unit"}],
    "entryLinks": [{"id": "gsl-1", "name": "Unbound Thing", "targetId": "gs-unbound", "type": "selectionEntry"}]}}


def unit(eid: str, name: str, **kw) -> dict:
    return {"id": eid, "name": name, "type": "unit", **kw}


def link(lid: str, target: str, **kw) -> dict:
    return {"id": lid, "name": "?", "targetId": target, "type": "selectionEntry", **kw}


LIBRARY = {"catalogue": {"id": "lib-id", "name": "Chaos - Daemons Library", "library": True,
                         "sharedSelectionEntries": [unit("d-1", "Bloodletters"), unit("d-2", "Daemon Prince")],
                         "entryLinks": [link("ll-1", "d-1")]}}
FACTION = {"catalogue": {
    "id": "fac-id", "name": "Chaos - Space Marines", "library": False,
    # BSData names the library "Chaos - Daemons Library"; its file is "Chaos - Chaos Daemons Library.json": by id.
    "catalogueLinks": [{"name": "Chaos - Daemons Library", "targetId": "lib-id", "importRootEntries": True}],
    "sharedSelectionEntries": [
        unit("u-1", "Legionaries"), unit("u-2", "Chaos Lord [Legends]"), unit("u-3", "Old Squad", hidden=True),
        unit("u-4", "Broken", categoryLinks=[None]), unit("u-5", "Legionaries"),
        {"id": "up-1", "name": "Detachment", "type": "upgrade"}],
    "entryLinks": [link("l-1", "u-1"), link("l-2", "u-2"), link("l-3", "u-3"), link("l-4", "u-4"), link("l-5", "u-5"),
                   link("l-6", "d-2"), link("l-7", "up-1"), link("l-8", "nowhere")]}}


def catalogue_set(tmp: Path) -> "fb.CatalogueSet":
    folder = tmp / "catalogues"
    folder.mkdir()
    for name, doc in (("Warhammer 40,000", GAME_SYSTEM), ("Chaos - Chaos Daemons Library", LIBRARY),
                      ("Chaos - Space Marines", FACTION)):
        (folder / f"{name}.json").write_text(json.dumps(doc), encoding="utf-8")
    return fb.CatalogueSet(folder)


class D137_Lister(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.cs = catalogue_set(Path(self.tmp.name))

    def tearDown(self):
        self.tmp.cleanup()

    def test_a_catalogue_link_resolves_by_id_whatever_the_file_is_called(self):
        self.assertEqual(self.cs.context("Chaos - Space Marines"),
                         ["Chaos - Space Marines", "Chaos - Chaos Daemons Library", "Warhammer 40,000"])

    def test_the_faction_catalogues_are_neither_libraries_nor_the_game_system(self):
        self.assertEqual(self.cs.faction_catalogues(), ["Chaos - Space Marines"])
        self.assertEqual(self.cs.game_system, "Warhammer 40,000")

    def test_a_catalogue_offers_its_own_datasheets_then_the_imported_root_entries(self):
        offered = [(o["id"], o["via"]) for o in self.cs.offered("Chaos - Space Marines")]
        # Upgrades are no datasheets; a link to no entry is listed (as missing); d-2 is the faction's own link.
        self.assertEqual(offered, [("u-1", None), ("u-2", None), ("u-3", None), ("u-4", None), ("u-5", None),
                                   ("d-2", None), ("nowhere", None), ("d-1", "Chaos - Chaos Daemons Library")])

    def test_legends_and_unconditionally_hidden_datasheets_are_excluded(self):
        self.assertEqual(fb.exclusion(None, unit("x", "Chaos Lord [Legends]")), "Legends")
        self.assertEqual(fb.exclusion({"name": "X [Legends]"}, unit("x", "X")), "Legends")
        self.assertEqual(fb.exclusion(None, unit("x", "X", hidden=True)), "hidden")
        self.assertEqual(fb.exclusion({"hidden": True}, unit("x", "X")), "hidden")
        # A conditional hide (Boarding Actions, a detachment) is no exclusion.
        self.assertIsNone(fb.exclusion(None, unit("x", "X", modifiers=[{"field": "hidden", "type": "set",
                                                                         "value": True}])))


class D137_Folders(unittest.TestCase):
    def test_names_become_file_names(self):
        self.assertEqual(fb.slug("Imperium - Space Marines"), "imperium_space_marines")
        self.assertEqual(fb.slug("T'au Empire"), "tau_empire")
        self.assertEqual(fb.slug("Warhammer 40,000"), "warhammer_40000")
        self.assertEqual(fb.slug("Screamer-killer"), "screamer_killer")
        self.assertEqual(fb.slug("Kâhl"), "kahl")
        self.assertEqual(fb.slug("Archtormentor [Crucible]"), "archtormentor_crucible")

    def test_each_datasheet_is_written_once_in_its_defining_catalogues_folder(self):
        with tempfile.TemporaryDirectory() as t:
            tmp = Path(t)
            cs = catalogue_set(tmp)
            paths = fb.assign_paths(cs, {"u-1", "u-5", "d-1", "d-2"})
            self.assertEqual(paths["u-1"], "data/units/chaos_space_marines/legionaries.json")
            self.assertEqual(paths["u-5"], "data/units/chaos_space_marines/legionaries_u5.json")  # the same name
            self.assertEqual(paths["d-1"], "data/units/chaos_chaos_daemons_library/bloodletters.json")
            self.assertEqual(paths["d-2"], "data/units/chaos_chaos_daemons_library/daemon_prince.json")


class D137_Run(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.cs = catalogue_set(self.root)
        with contextlib.redirect_stderr(io.StringIO()):
            self.run_ = fb.convert_all(self.cs, "sha1", "2026-12-06", self.root, log=lambda *_: None)

    def tearDown(self):
        self.tmp.cleanup()

    def test_a_failure_is_reported_for_its_datasheet_and_the_run_goes_on(self):
        recs = self.run_["datasheets"]
        self.assertIsNone(recs["u-4"]["path"])
        self.assertIn("AttributeError", recs["u-4"]["error"])
        self.assertTrue((self.root / recs["u-1"]["path"]).exists())
        self.assertTrue((self.root / recs["d-1"]["path"]).exists())

    def test_the_excluded_and_the_game_systems_datasheets_are_not_converted(self):
        self.assertEqual(sorted(self.run_["datasheets"]), ["d-1", "d-2", "u-1", "u-4", "u-5"])

    def test_the_file_records_the_pin_and_its_defining_catalogue(self):
        d = json.loads((self.root / "data/units/chaos_chaos_daemons_library/bloodletters.json").read_text("utf-8"))
        self.assertEqual(d["source"]["commit"], "sha1")
        self.assertEqual(d["source"]["catalogue"], "Chaos - Chaos Daemons Library.json")
        self.assertEqual(d["source"]["fetched"], "2026-12-06")
        self.assertEqual(d["name"], "Bloodletters")

    def test_a_regenerated_file_keeps_its_fetched_date(self):
        path = self.root / "data/units/chaos_space_marines/legionaries.json"
        d = json.loads(path.read_text("utf-8"))
        d["source"]["fetched"] = "2026-11-08"
        path.write_text(json.dumps(d), encoding="utf-8")
        with contextlib.redirect_stderr(io.StringIO()):
            fb.convert_all(self.cs, "sha1", "2026-12-06", self.root, log=lambda *_: None)
        self.assertEqual(json.loads(path.read_text("utf-8"))["source"]["fetched"], "2026-11-08")

    def test_the_catalogue_file_lists_what_it_offers_by_path(self):
        c = json.loads((self.root / "data/catalogues/chaos_space_marines.json").read_text("utf-8"))
        self.assertEqual(c["kind"], "vibehammer-catalogue")
        self.assertEqual(c["links"], [{"name": "Chaos - Daemons Library", "file": "Chaos - Chaos Daemons Library.json",
                                       "import_root_entries": True}])
        by_id = {x["id"]: x for x in c["datasheets"]}
        self.assertEqual(by_id["u-1"]["path"], "data/units/chaos_space_marines/legionaries.json")
        self.assertEqual(by_id["u-2"]["excluded"], "Legends")
        self.assertEqual(by_id["u-3"]["excluded"], "hidden")
        self.assertIn("error", by_id["u-4"])
        self.assertEqual(by_id["d-1"]["via"], "Chaos - Chaos Daemons Library")
        self.assertEqual(by_id["nowhere"]["excluded"], "no such entry")

    def test_the_report_counts_per_catalogue(self):
        verdicts = {r["path"]: {"loads": r["id"] != "d-2", "list_building": False}
                    for r in self.run_["datasheets"].values() if r["path"]}
        report, md = fb.coverage_report(self.cs, self.run_, verdicts, "sha1")
        row = next(r for r in report["catalogues"] if r["catalogue"] == "Chaos - Space Marines")
        self.assertEqual((row["offered"], row["own"], row["imported"], row["converted"], row["loads"],
                          row["not_converted"], row["excluded_legends"], row["excluded_hidden"], row["written_here"]),
                         (5, 4, 1, 4, 3, 1, 1, 1, 2))
        self.assertEqual(row["excluded_missing"], 1)
        self.assertEqual(report["totals"]["datasheets"], 5)
        self.assertEqual(report["totals"]["not_converted"], 1)
        self.assertIn("| Chaos - Space Marines | 5 | 4 | 1 | 4 | 3 | 0 | 1 | 1 | 1 | 2 |", md)
        self.assertIn("Broken", md)

    def test_a_load_failures_kind_names_the_base_text(self):
        problem = "datasheet 'Rhino' model type 'Rhino': D-070: base is null (the fetch tool could not read it)"
        notes = ["warning: 'Rhino': can't read base 'Hull'; writing null (the loader refuses it)"]
        self.assertIn("Hull", fb.reason_kind(problem, notes))
        self.assertEqual(fb.reason_kind("datasheet 'Emperor's Champion' model type 'X': missing field 'T'", []),
                         "missing field 'T'")


# ---- D-138 (M136): the datasheet gaps ----

PTS = fb.PTS


def profile(name: str, **chars_) -> dict:
    return {"name": name, "typeName": "Unit",
            "characteristics": [{"name": k, "$text": v} for k, v in chars_.items()]}


STATS = dict(M='6"', T="4", Sv="3+", W="2", LD="6+", OC="1")


def weapon_entry(eid: str, name: str, *, lo=1, hi=1, pts=0, prof_name=None, **kw) -> dict:
    cons = [{"id": f"{eid}-max", "type": "max", "field": "selections", "scope": "parent", "value": hi}]
    if lo:
        cons.append({"id": f"{eid}-min", "type": "min", "field": "selections", "scope": "parent", "value": lo})
    return {"id": eid, "name": name, "type": "upgrade", "constraints": cons,
            "costs": [{"typeId": PTS, "value": pts}] if pts else [],
            "profiles": [{"name": prof_name or name, "typeName": "Melee Weapons", "characteristics": [
                {"name": "Range", "$text": "Melee"}, {"name": "A", "$text": "3"}, {"name": "WS", "$text": "3+"},
                {"name": "S", "$text": "4"}, {"name": "AP", "$text": "0"}, {"name": "D", "$text": "1"},
                {"name": "Keywords", "$text": "-"}]}], **kw}


def convert(unit_: dict, *extra: dict) -> tuple[dict, str]:
    err = io.StringIO()
    with contextlib.redirect_stderr(err):
        out = fb.extract_entry(unit_, [{"sharedSelectionEntries": [unit_, *extra]}],
                               fb.Index([{"sharedSelectionEntries": [unit_, *extra]}]))
    return out, err.getvalue()


def hero(*wargear: dict, **kw) -> dict:
    """A one-model datasheet with an EPIC HERO's roster-scoped copy limit and 100 points."""
    return {"id": "hero", "name": "Hero", "type": "model",
            "constraints": [{"id": "hero-copies", "type": "max", "field": "selections", "scope": "roster", "value": 1}],
            "costs": [{"typeId": PTS, "value": 100}],
            "profiles": [profile("Hero", **STATS, InSv="4+", Base="40mm")], "selectionEntries": list(wargear), **kw}


class D138_Bases(unittest.TestCase):
    TABLE = {"Stand-in Tank": {"length_mm": 120, "width_mm": 90}}

    def test_flying_approximate_and_oval_bases_are_read(self):
        self.assertEqual(fb.parse_base("60mm Flying"), {"shape": "round", "diameter_mm": 60.0})
        self.assertEqual(fb.parse_base("32mm flying"), {"shape": "round", "diameter_mm": 32.0})
        self.assertEqual(fb.parse_base("~32mm"), {"shape": "round", "diameter_mm": 32.0})
        self.assertEqual(fb.parse_base("~105x70mm"), {"shape": "oval", "diameter_mm": 70.0, "length_mm": 105.0})
        self.assertEqual(fb.parse_base("75x42mm Oval"), {"shape": "oval", "diameter_mm": 42.0, "length_mm": 75.0})

    def test_a_base_without_a_size_takes_the_footprint_table_like_a_hull(self):
        for text in ("-", "Unique", ""):
            self.assertEqual(fb.parse_base(text, "Stand-in Tank", self.TABLE),
                             {"shape": "oval", "diameter_mm": 90, "length_mm": 120, "hull": True})
            self.assertIsNone(fb.parse_base(text, "Unlisted", self.TABLE))

    def test_a_kit_gives_every_profile_it_lists_its_footprint(self):
        table = fb.footprint_table({"kits": [{"kit": "K", "length_mm": 115, "width_mm": 75, "source": "s",
                                              "spot_check": True, "profiles": ["Rhino", "Chaos Rhino"]}],
                                    "footprints": {"Drum": {"length_mm": 60, "width_mm": 60}}})
        self.assertEqual(sorted(table), ["Chaos Rhino", "Drum", "Rhino"])
        self.assertEqual(table["Chaos Rhino"], {"length_mm": 115, "width_mm": 75})

    def test_every_shipped_kit_cites_a_source_and_awaits_the_spot_check(self):
        doc = json.loads(fb.HULL_FOOTPRINTS.read_text(encoding="utf-8"))
        for kit in doc["kits"]:
            self.assertTrue(kit["source"].strip(), kit["kit"])
            self.assertIs(kit["spot_check"], True, kit["kit"])
            self.assertTrue(kit["profiles"], kit["kit"])
            self.assertGreater(kit["length_mm"], 0)
            self.assertGreater(kit["width_mm"], 0)

    def test_a_model_type_without_base_text_takes_the_units_other_base(self):
        unit_ = unit("u", "Guard", selectionEntries=[
            {"id": "m1", "name": "Guard", "type": "model", "profiles": [profile("Guard", **STATS, Base="40mm")],
             "constraints": [{"type": "max", "field": "selections", "scope": "parent", "value": 4}]},
            {"id": "m2", "name": "Guard w/ Pistol", "type": "model", "profiles": [profile("Guard w/ Pistol", **STATS)],
             "constraints": [{"type": "max", "field": "selections", "scope": "parent", "value": 1}]}])
        out, _ = convert(unit_)
        self.assertEqual(out["model_types"][1]["base"], {"shape": "round", "diameter_mm": 40.0})


class D138_Profiles(unittest.TestCase):
    def test_a_conditional_invulnerable_save_keeps_its_unconditional_part(self):
        self.assertIsNone(fb.invulnerable("4+*"))
        self.assertIsNone(fb.invulnerable("2*"))
        self.assertIsNone(fb.invulnerable("5 (Ranged)"))
        self.assertEqual(fb.invulnerable("4* / 6"), 6)
        self.assertEqual(fb.invulnerable("4+"), 4)
        self.assertIsNone(fb.invulnerable("-"))

    def test_skill_na_and_ap_dash(self):
        self.assertEqual(fb.skill_value("n/a"), "N/A")
        self.assertEqual(fb.skill_value("3+"), 3)
        with contextlib.redirect_stderr(io.StringIO()):
            self.assertEqual(fb.ap_value("-", "Gaping maw"), 0)
        self.assertEqual(fb.ap_value("-2", "X"), -2)

    def test_a_model_type_without_a_profile_takes_the_units(self):
        unit_ = unit("u", "Bloodletters", profiles=[profile("Bloodletters", **STATS, Base="25mm")], selectionEntries=[
            {"id": "m1", "name": "Bloodletter", "type": "model",
             "constraints": [{"type": "min", "field": "selections", "scope": "parent", "value": 9},
                             {"type": "max", "field": "selections", "scope": "parent", "value": 9}]},
            {"id": "m2", "name": "Bloodreaper", "type": "model",
             "constraints": [{"type": "min", "field": "selections", "scope": "parent", "value": 1},
                             {"type": "max", "field": "selections", "scope": "parent", "value": 1}]}])
        out, _ = convert(unit_)
        self.assertEqual([m["stats"]["T"] for m in out["model_types"]], [4, 4])
        self.assertEqual(out["model_types"][0]["base"], {"shape": "round", "diameter_mm": 25.0})

    def test_of_several_unit_profiles_the_one_named_after_the_model_type_or_the_one_left(self):
        idx = fb.Index([])
        unit_ = {"profiles": [profile("Hounds"), profile("Farstalkers & Kill-broker")]}
        hound, kroot = {"name": "Hounds"}, {"name": "Kroot"}
        self.assertEqual(fb.fallback_unit_profile(idx, hound, unit_, [hound, kroot])["name"], "Hounds")
        self.assertEqual(fb.fallback_unit_profile(idx, kroot, unit_, [hound, kroot])["name"],
                         "Farstalkers & Kill-broker")
        self.assertIsNone(fb.fallback_unit_profile(idx, kroot, {"profiles": []}, [kroot]))

    def test_a_model_type_without_a_maximum_gets_one_from_the_unit_scope_or_the_composition(self):
        unit_ = unit("u", "Bullgryns", selectionEntries=[{"id": "g", "name": "Models", "constraints": [
            {"type": "min", "field": "selections", "scope": "parent", "value": 3},
            {"type": "max", "field": "selections", "scope": "parent", "value": 6}], "selectionEntries": [
            {"id": "m1", "name": "Bullgryn", "type": "model", "profiles": [profile("Bullgryn", **STATS, Base="50mm")]},
            {"id": "m2", "name": "Bone 'ead", "type": "model", "profiles": [profile("Bone 'ead", **STATS, Base="50mm")],
             "constraints": [{"type": "min", "field": "selections", "scope": "parent", "value": 1},
                             {"type": "max", "field": "selections", "scope": "parent", "value": 1}]},
            {"id": "m3", "name": "Flamer", "type": "model", "profiles": [profile("Flamer", **STATS, Base="50mm")],
             "constraints": [{"type": "max", "field": "selections", "scope": "u", "value": 2}]}]}])
        out, err = convert(unit_)
        self.assertEqual([m["max"] for m in out["model_types"]], [5, 1, 2])
        self.assertIn("from the composition", err)

    def test_bodyguards_without_the_leader_rule_are_left_out(self):
        bodyguard = unit("bg", "Jackals", categoryLinks=[{"targetId": "cat-jackals", "name": "Jackals"}])
        leader = unit("ld", "Alphus", associations=[{"name": "Leading", "conditions": [
            {"type": "instanceOf", "scope": "self", "childId": "cat-jackals"}]}])
        out, err = convert(leader, bodyguard)
        self.assertNotIn("bodyguards", out)
        self.assertIn("neither the Leader nor the Support rule", err)


class D138_CharacteristicModifiers(unittest.TestCase):
    PROF = {"name": "Force weapon", "typeName": "Melee Weapons", "characteristics": [
        {"name": "A", "typeId": "a", "$text": "4"}, {"name": "Keywords", "typeId": "k", "$text": "Psychic"}]}

    def apply(self, *mods: dict, unit_=None) -> tuple[dict, str]:
        err = io.StringIO()
        unit_ = unit_ or unit("u", "Sorcerer", categoryLinks=[{"targetId": "cat-tzeentch"}],
                              selectionEntries=[{"id": "opt", "name": "Familiar", "type": "upgrade"}],
                              entryLinks=[])
        crusade = {"id": "crusade-up", "name": "Master-worked", "type": "upgrade"}
        idx = fb.Index([{"sharedSelectionEntries": [unit_, crusade]}])
        with contextlib.redirect_stderr(err):
            out = fb.apply_modifiers({**self.PROF, "modifiers": list(mods)}, {"u", "cat-tzeentch"}, "w",
                                     fb.ModContext(idx, unit_))
        return {c["name"]: c["$text"] for c in out["characteristics"]}, err.getvalue()

    def test_an_or_group_of_ancestors_is_applied(self):
        got, _ = self.apply({"field": "a", "type": "set", "value": 5, "conditionGroups": [{"type": "or", "conditions": [
            cond(type="instanceOf", scope="ancestor", childId="cat-nurgle"),
            cond(type="instanceOf", scope="ancestor", childId="cat-tzeentch")]}]})
        self.assertEqual(got["A"], "5")

    def test_increment_and_append_are_applied(self):
        got, _ = self.apply({"field": "a", "type": "increment", "value": 1,
                             "conditions": [cond(type="instanceOf", scope="root-entry", childId="cat-tzeentch")]},
                            {"field": "k", "type": "append", "join": ", ", "value": "Lethal Hits",
                             "conditions": [cond(type="notInstanceOf", scope="ancestor", childId="cat-nurgle")]})
        self.assertEqual(got, {"A": "5", "Keywords": "Psychic, Lethal Hits"})

    def test_a_set_without_a_value_clears_the_text(self):
        # The Flawless Champion's duelling sabre: BSData leaves out an empty value, so Precision is cleared, not "None".
        got, _ = self.apply({"field": "k", "type": "set",
                             "conditions": [cond(type="instanceOf", scope="ancestor", childId="cat-tzeentch")]})
        self.assertEqual(got["Keywords"], "")

    def test_a_crusade_upgrade_or_an_enhancement_not_taken_is_known(self):
        got, err = self.apply({"field": "a", "type": "increment", "value": 1, "conditions": [
            cond(type="atLeast", scope="self", field="selections", childId="crusade-up", value=1)]})
        self.assertEqual((got["A"], err), ("4", ""))

    def test_a_count_of_the_loadout_is_not_known_and_is_reported(self):
        got, err = self.apply({"field": "a", "type": "increment", "value": 1, "conditions": [
            cond(type="atLeast", scope="self", field="selections", childId="opt", value=1)]})
        self.assertEqual(got["A"], "4")
        self.assertIn("not applied", err)

    def test_other_game_modes_are_known(self):
        got, _ = self.apply({"field": "a", "type": "set", "value": 9, "conditions": [
            cond(type="instanceOf", scope="force", childId=BOARDING_ACTIONS)]})
        self.assertEqual(got["A"], "4")


class D138_Weapons(unittest.TestCase):
    def test_a_hunter_profile_names_its_keywords(self):
        p = fb.parse_weapon_profile({"name": "➤ Smash Hammer - Hunter (Hunter: MONSTER/VEHICLE)",
                                     "typeName": "Melee Weapons", "characteristics": []})
        self.assertEqual(p["hunter"], ["MONSTER", "VEHICLE"])
        self.assertNotIn("condition", p)
        p = fb.parse_weapon_profile({"name": "Chainfist - Hunter: Monster/Vehicle", "typeName": "Melee Weapons",
                                     "characteristics": []})
        self.assertEqual(p["hunter"], ["MONSTER", "VEHICLE"])

    def test_a_weapon_name_taken_by_different_data_gets_the_model_types_name(self):
        weapons = {"Slugga": {"A": 1}}
        self.assertEqual(fb.weapon_key(weapons, "Slugga", {"A": 1}, "Boy"), "Slugga")
        self.assertEqual(fb.weapon_key(weapons, "Slugga", {"A": 2}, "Nob"), "Slugga (Nob)")
        weapons["Slugga (Nob)"] = {"A": 2}
        self.assertEqual(fb.weapon_key(weapons, "Slugga", {"A": 3}, "Nob"), "Slugga (2)")

    def test_two_model_types_with_different_data_write_both(self):
        a = weapon_entry("w1", "Slugga")
        b = weapon_entry("w2", "Slugga")
        b["profiles"][0]["characteristics"][1]["$text"] = "2"
        unit_ = unit("u", "Boyz", selectionEntries=[
            {"id": "m1", "name": "Boy", "type": "model", "profiles": [profile("Boy", **STATS, Base="32mm")],
             "selectionEntries": [a], "constraints": [{"type": "max", "field": "selections", "scope": "parent",
                                                       "value": 9}]},
            {"id": "m2", "name": "Nob", "type": "model", "profiles": [profile("Nob", **STATS, Base="32mm")],
             "selectionEntries": [b], "constraints": [{"type": "max", "field": "selections", "scope": "parent",
                                                       "value": 1}]}])
        out, _ = convert(unit_)
        self.assertEqual(sorted(out["weapons"]), ["Slugga", "Slugga (Nob)"])
        self.assertEqual(out["model_types"][1]["default_weapons"], ["Slugga (Nob)"])


class D138_EntryAbilities(unittest.TestCase):
    def test_model_and_wargear_abilities_are_written_for_display(self):
        shield = {"id": "sh", "name": "Storm shield", "type": "upgrade", "profiles": [
            {"name": "Storm shield", "typeName": "Abilities", "characteristics": [
                {"name": "Description", "$text": "The bearer has a 4+ invulnerable save."}]}]}
        unit_ = unit("u", "Squad", selectionEntries=[
            {"id": "m1", "name": "Sergeant", "type": "model", "profiles": [
                profile("Sergeant", **STATS, Base="32mm"),
                {"name": "Squad Leader", "typeName": "Abilities", "characteristics": [
                    {"name": "Description", "$text": "Leads."}]}],
             "selectionEntries": [shield],
             "constraints": [{"type": "max", "field": "selections", "scope": "parent", "value": 1}]}])
        out, _ = convert(unit_)
        self.assertEqual(out["entry_abilities"], [
            {"name": "Storm shield", "text": "The bearer has a 4+ invulnerable save.", "wargear": "Storm shield",
             "model_types": ["Sergeant"]},
            {"name": "Squad Leader", "text": "Leads.", "model_types": ["Sergeant"]}])
        self.assertEqual(out["abilities"], [])


class D203_CarriedWargear(unittest.TestCase):
    """M181d (D-203): a non-weapon wargear entry every model of a type has (required all the way down, outside any
    choice) names that type under "carried"; an optional one, or one in a choice, doesn't."""

    @staticmethod
    def ability(eid: str, name: str, lo: int, hi: int) -> dict:
        return {"id": eid, "name": name, "type": "upgrade", "profiles": [
            {"name": name, "typeName": "Abilities", "characteristics": [{"name": "Description", "$text": "Helps."}]}],
            "constraints": [{"id": eid + "-min", "type": "min", "field": "selections", "scope": "parent",
                             "value": lo},
                            {"id": eid + "-max", "type": "max", "field": "selections", "scope": "parent",
                             "value": hi}]}

    def convert_with(self, *entries: dict) -> list:
        unit_ = unit("u", "Squad", selectionEntries=[
            {"id": "m1", "name": "Trooper", "type": "model", "profiles": [profile("Trooper", **STATS, Base="32mm")],
             "selectionEntries": list(entries),
             "constraints": [{"type": "max", "field": "selections", "scope": "parent", "value": 5}]}])
        out, _ = convert(unit_)
        return out["entry_abilities"]

    def test_a_required_entry_is_carried(self):
        got = self.convert_with(self.ability("vx", "Vox-caster", 1, 1))
        self.assertEqual(got[0]["carried"], ["Trooper"])

    def test_an_optional_entry_is_not(self):
        got = self.convert_with(self.ability("vx", "Vox-caster", 0, 1))
        self.assertNotIn("carried", got[0])

    def test_two_model_types_carrying_it_share_one_record(self):
        def trooper(mid: str, name: str) -> dict:
            return {"id": mid, "name": name, "type": "model", "profiles": [profile(name, **STATS, Base="32mm")],
                    "selectionEntries": [self.ability("vx-" + mid, "Vox-caster", 1, 1)],
                    "constraints": [{"type": "max", "field": "selections", "scope": "parent", "value": 5}]}
        out, _ = convert(unit("u", "Squad", selectionEntries=[trooper("m1", "Trooper"), trooper("m2", "Sergeant")]))
        got = [a for a in out["entry_abilities"] if a["name"] == "Vox-caster"]
        self.assertEqual(len(got), 1)
        self.assertEqual(got[0]["model_types"], ["Trooper", "Sergeant"])
        self.assertEqual(got[0]["carried"], ["Trooper", "Sergeant"])

    def test_a_modified_bound_is_a_choice(self):
        e = self.ability("vx", "Vox-caster", 1, 1)
        e["modifiers"] = [{"type": "set", "field": "vx-max", "value": 2}]
        got = self.convert_with(e)
        self.assertNotIn("carried", got[0])

    def test_a_bound_modified_in_a_modifier_group_is_a_choice(self):
        e = self.ability("vx", "Vox-caster", 1, 1)
        e["modifierGroups"] = [{"modifiers": [{"type": "set", "field": "vx-min", "value": 0}]}]
        got = self.convert_with(e)
        self.assertNotIn("carried", got[0])

    def test_a_bound_modified_on_the_entry_link_is_a_choice(self):
        # The link's constraints with a modifier on the link (deref keeps the constraints, not the modifiers).
        target = {"id": "vx", "name": "Vox-caster", "type": "upgrade", "profiles": [
            {"name": "Vox-caster", "typeName": "Abilities",
             "characteristics": [{"name": "Description", "$text": "Helps."}]}]}
        unit_ = unit("u", "Squad", selectionEntries=[
            {"id": "m1", "name": "Trooper", "type": "model", "profiles": [profile("Trooper", **STATS, Base="32mm")],
             "entryLinks": [{"id": "vl", "name": "Vox-caster", "targetId": "vx", "type": "selectionEntry",
                             "constraints": [{"id": "vl-min", "type": "min", "field": "selections",
                                              "scope": "parent", "value": 1},
                                             {"id": "vl-max", "type": "max", "field": "selections",
                                              "scope": "parent", "value": 1}],
                             "modifiers": [{"type": "set", "field": "vl-max", "value": 2}]}],
             "constraints": [{"type": "max", "field": "selections", "scope": "parent", "value": 5}]}])
        out, _ = convert(unit_, target)
        got = [a for a in out["entry_abilities"] if a["name"] == "Vox-caster"]
        self.assertEqual(len(got), 1)
        self.assertNotIn("carried", got[0])
        # Without the link's modifier it is carried (the test reaches the link).
        del unit_["selectionEntries"][0]["entryLinks"][0]["modifiers"]
        out, _ = convert(unit_, target)
        got = [a for a in out["entry_abilities"] if a["name"] == "Vox-caster"]
        self.assertEqual(got[0]["carried"], ["Trooper"])

    def test_an_entry_in_a_group_is_not(self):
        group = {"id": "g", "name": "Kit", "type": "selectionEntryGroup",
                 "selectionEntries": [self.ability("vx", "Vox-caster", 1, 1)],
                 "constraints": [{"type": "min", "field": "selections", "scope": "parent", "value": 1}]}
        unit_ = unit("u", "Squad", selectionEntries=[
            {"id": "m1", "name": "Trooper", "type": "model", "profiles": [profile("Trooper", **STATS, Base="32mm")],
             "selectionEntryGroups": [group],
             "constraints": [{"type": "max", "field": "selections", "scope": "parent", "value": 5}]}])
        out, _ = convert(unit_)
        self.assertTrue(all("carried" not in a for a in out["entry_abilities"]))


class D138_ListBuilding(unittest.TestCase):
    def test_an_epic_heros_roster_scoped_limit_and_an_optional_weapon(self):
        out, err = convert(hero(weapon_entry("w1", "Sword"), weapon_entry("w2", "Pistol", lo=0, pts=5)))
        lb = out["list_building"]
        self.assertEqual(lb["max_copies"], {"default": 1, "incursion": 1})
        self.assertEqual(lb["wargear"][0]["fixed"], ["Sword"])
        self.assertEqual(lb["wargear"][0]["slots"], [{"name": "Pistol", "default": "None", "options": [
            {"name": "None", "weapons": []}, {"name": "Pistol", "weapons": ["Pistol"], "points": 5}]}])

    def test_an_optional_group_is_a_slot_with_none(self):
        group = {"id": "g", "name": "Pintle weapon", "constraints": [
            {"type": "max", "field": "selections", "scope": "parent", "value": 1}],
            "selectionEntries": [weapon_entry("w1", "Storm bolter", lo=0), weapon_entry("w2", "Combi-weapon", lo=0)]}
        out, _ = convert(hero(selectionEntryGroups=[group]))
        slot = out["list_building"]["wargear"][0]["slots"][0]
        self.assertEqual(slot["default"], "None")
        self.assertEqual([o["name"] for o in slot["options"]], ["None", "Storm bolter", "Combi-weapon"])

    def test_battle_size_modifiers_on_the_copy_limit(self):
        def size(battle: str, value: int) -> dict:
            return {"field": "hero-copies", "type": "set", "value": value, "conditions": [
                {"childId": battle, "field": "selections", "scope": "force", "type": "atLeast", "value": 1}]}
        out, _ = convert(hero(modifiers=[size(fb.INCURSION, 2), size(fb.STRIKE_FORCE, 3)]))
        self.assertEqual(out["list_building"]["max_copies"], {"default": 3, "incursion": 2})

    def test_a_visibility_modifier_is_no_list_rule(self):
        hide = {"field": "hidden", "type": "set", "value": True, "conditions": [
            {"childId": "show-crucible", "field": "selections", "scope": "roster", "type": "lessThan", "value": 1}]}
        out, err = convert(hero(modifiers=[hide]))
        self.assertIn("list_building", out, err)

    def test_a_nested_slot_whose_default_gives_nothing_is_reported_not_a_crash(self):
        # M172 (D-179): a default that is an entry, but not of this slot (a default no entry has reads as the first)
        inner = {"id": "inner", "name": "Replace", "defaultSelectionEntryId": "pack", "constraints": [
            {"type": "min", "field": "selections", "scope": "parent", "value": 1},
            {"type": "max", "field": "selections", "scope": "parent", "value": 1}],
            "selectionEntries": [weapon_entry("w3", "Bolter", lo=0)]}
        outer = {"id": "outer", "name": "Loadout", "constraints": [
            {"type": "min", "field": "selections", "scope": "parent", "value": 1},
            {"type": "max", "field": "selections", "scope": "parent", "value": 1}],
            "selectionEntries": [{"id": "pack", "name": "Pack", "type": "upgrade", "selectionEntryGroups": [inner]}]}
        out, err = convert(hero(selectionEntryGroups=[outer]))
        self.assertNotIn("list_building", out)
        self.assertIn("no list_building written", err)


class D138_Report(unittest.TestCase):
    def test_a_crusade_variant_is_excluded(self):
        self.assertEqual(fb.exclusion(None, unit("x", "Headtakers", comment="Crusade variant")), "Crusade")
        self.assertIsNone(fb.exclusion(None, unit("x", "Spore Mines", comment="Reference version")))

    def test_absences_reasons_and_sizeless_states(self):
        hull = ["warning: 'Rhino': can't read base 'Hull'; writing null (the loader refuses it) (17.02: add its "
                "footprint to tools/hull_footprints.json)"]
        self.assertIn("no sourced footprint", fb.data_absence("... D-070: base is null ...", hull))
        self.assertIsNone(fb.data_absence("field 'AP' must be an integer", []))
        self.assertIn("no numeric Range", fb.data_absence(
            "datasheet 'Deathstrike' weapon 'Deathstrike Missile' profile 'Deathstrike Missile': ranged weapon needs a "
            "numeric range_in", []))
        self.assertEqual(fb.sizeless_state(hull), "unsourced")
        self.assertEqual(fb.sizeless_state(["note: 'Rhino': base 'Hull': footprint from tools/hull_footprints.json"]),
                         "sourced")
        empty = ["warning: 'Guard': can't read base ''; writing null (the loader refuses it) (17.02: add its footprint "
                 "to tools/hull_footprints.json)",
                 "note: 'Guard' model type 'Guard w/ Pistol': no base text; the unit's other model types' base (D-138)"]
        self.assertIsNone(fb.sizeless_state(empty))  # taken from its siblings, not a hull
        self.assertEqual(fb.sizeless_state(empty[:1]), "unsourced")
        self.assertEqual(fb.list_building_reason(["warning: D-079: X: no copy limit",
                                                  "warning: D-079: 'X': no list_building written (...)"]),
                         "X: no copy limit")

    def test_points_are_cross_checked_against_wahapedia(self):
        with tempfile.TemporaryDirectory() as t:
            root = Path(t)
            folder = root / "wh"
            folder.mkdir()
            (folder / "Datasheets.csv").write_text(
                "id|name|faction_id|source_id|legend|role|\n000000001|Havocs|CSM|1||Infantry|\n"
                "000000002|Old Thing|CSM|1|true|Infantry|\n", encoding="utf-8")
            (folder / "Datasheets_models_cost.csv").write_text(
                "datasheet_id|line|description|cost|\n000000001|1|YOUR 1ST TO 2ND UNITS COST||\n"
                "000000001|2|5 models|125|\n000000001|3|YOUR 3RD+ UNIT COSTS||\n000000001|4|5 models|135|\n",
                encoding="utf-8")
            for name, pts in (("havocs", 125), ("havocs_b", 120), ("old", 50)):
                (root / f"{name}.json").write_text(json.dumps({"list_building": {
                    "points": [{"min_models": 5, "points": pts}],
                    "copy_surcharge": {"earlier_copies": 2, "points": 10}}}), encoding="utf-8")
            sheets = [{"path": "havocs.json", "name": "Havocs", "engine": {"list_building": True}},
                      {"path": "havocs_b.json", "name": "Havocs", "engine": {"list_building": True}},
                      {"path": "old.json", "name": "Old Thing", "engine": {"list_building": True}}]
            got = fb.points_crosscheck(sheets, root, folder)
        self.assertEqual(got["agree"], 1)
        self.assertEqual([d["path"] for d in got["differ"]], ["havocs_b.json"])
        self.assertEqual(got["not_in_wahapedia"], ["old.json"])   # a Legends datasheet is no match


# ---- D-139 (M137): the roster data ----

KEYWORDS = [{"categoryEntries": [{"id": f"k-{i}", "name": n} for i, n in enumerate(
    ("Faction: Heretic Astartes", "Infantry", "Jump Pack", "Terminator", "Obliterator", "Transport"))]}]


def cost(type_id: str, value: float) -> dict:
    return {"name": "?", "typeId": type_id, "value": value}


def hide_unless(child: str, scope: str = "force") -> dict:
    return {"type": "set", "field": "hidden", "value": True,
            "conditions": [{"type": "lessThan", "scope": scope, "field": "selections", "childId": child, "value": 1}]}


def hide_if_not(child: str, scope: str) -> dict:
    return {"type": "set", "field": "hidden", "value": True,
            "conditions": [{"type": "notInstanceOf", "scope": scope, "field": "selections", "childId": child,
                            "value": 1}]}


def roster_set(tmp: Path) -> tuple["fb.CatalogueSet", dict]:
    """A game system, an ally library and a faction catalogue with two detachments (and one hidden for it), three
    enhancements, a Warlord entry, a leader whose list a detachment changes, and an ally cap per battle size."""
    character, warlord_cat = fb.CHARACTER_CATEGORY, fb.WARLORD_CATEGORY
    game = {"gameSystem": {"id": "gs", "name": "Game", "categoryEntries": [
        {"id": "1cc1-f11a-4e8f-1bcc", "name": "Take and Hold"}, {"id": "6fe0-3dbe-f7e0-10bb", "name": "Purge the Foe"},
        {"id": character, "name": "Character"}, {"id": warlord_cat, "name": "Warlord"},
        {"id": "cat-legion", "name": "Faction: Legion"}, {"id": "cat-ally", "name": "Faction: Allies", "constraints": [
            {"id": "con-ally", "type": "max", "scope": "roster", "field": fb.PTS, "value": 500}],
         "modifiers": [{"type": "set", "field": "con-ally", "value": 250, "conditions": [
             {"type": "instanceOf", "scope": "roster", "field": "selections", "childId": fb.INCURSION, "value": 1}]}]}],
        "forceEntries": [{"id": fb.ARMY_ROSTER, "name": "Army Roster"}]}}
    library = {"catalogue": {"id": "lib-r", "name": "Allies Library", "library": True, "sharedSelectionEntries": [
        unit("ally-1", "Daemon", categoryLinks=[{"targetId": "cat-ally"}])], "entryLinks": [link("al-1", "ally-1")]}}
    warlord = {"id": "wl", "name": "Warlord", "type": "upgrade", "categoryLinks": [{"targetId": warlord_cat}]}
    char = [{"targetId": character}, {"targetId": "cat-legion"}]
    leading = {"name": "Leading", "conditionGroups": [{"type": "or", "conditionGroups": [
        {"type": "and", "conditions": [{"type": "lessThan", "scope": "force", "field": "selections",
                                         "childId": "det-a", "value": 1}], "conditionGroups": [self_is("squad")]},
        {"type": "and", "conditions": [{"type": "atLeast", "scope": "force", "field": "selections",
                                         "childId": "det-a", "value": 1}],
         "conditionGroups": [self_is("squad", "elite")]}]}]}
    faction = {"catalogue": {
        "id": "fac-r", "name": "Chaos - Legion", "library": False,
        "catalogueLinks": [{"name": "Allies Library", "targetId": "lib-r", "importRootEntries": True}],
        "sharedSelectionEntries": [
            warlord,
            unit("abaddon", "Abaddon", categoryLinks=char, entryLinks=[link("wl-1", "wl", constraints=[
                {"id": "min-1", "type": "min", "scope": "parent", "field": "selections", "value": 1}])]),
            unit("lord", "Lord", categoryLinks=char, entryLinks=[link("wl-2", "wl")], associations=[leading]),
            unit("shard", "Shard", categoryLinks=char),
            unit("squad", "Squad", categoryLinks=[{"targetId": "cat-legion"}]),
            unit("elite", "Elite", categoryLinks=[{"targetId": "cat-legion"}]),
            {"id": "det-root", "name": "Detachment", "type": "upgrade", "selectionEntries": [
                {"id": "det-a", "name": "Raiders", "type": "upgrade", "costs": [cost(fb.DP_COST, 1)],
                 "categoryLinks": [{"targetId": "1cc1-f11a-4e8f-1bcc"}],
                 "rules": [{"name": "Raid", "description": "Raid text."}]},
                {"id": "det-b", "name": "Siege", "type": "upgrade", "costs": [cost(fb.DP_COST, 3)],
                 "categoryLinks": [{"targetId": "1cc1-f11a-4e8f-1bcc"}, {"targetId": "6fe0-3dbe-f7e0-10bb"}]},
                {"id": "det-c", "name": "Elsewhere", "type": "upgrade", "costs": [cost(fb.DP_COST, 1)],
                 "modifiers": [hide_if_not("other-catalogue", "primary-catalogue")]}]},
            {"id": "enh-root", "name": "Enhancements", "type": "upgrade", "selectionEntryGroups": [
                {"id": "enh-group", "name": "Enhancements", "selectionEntries": [
                    {"id": "enh-1", "name": "Blade", "type": "upgrade",
                     "costs": [cost(fb.PTS, 15), cost(fb.ENHANCEMENT_COST, 1)],
                     "modifiers": [hide_unless("det-a"), hide_if_not("cat-legion", "ancestor")]},
                    {"id": "enh-2", "name": "Crown", "type": "upgrade",
                     "costs": [cost(fb.PTS, 20), cost(fb.ENHANCEMENT_COST, 1)],
                     "constraints": [{"id": "max-1", "type": "max", "scope": "roster", "value": 1}],
                     "modifiers": [hide_unless("det-b"),
                                   {"type": "divide", "field": fb.ENHANCEMENT_COST, "value": 2}]},
                    {"id": "enh-3", "name": "Relic", "type": "upgrade", "costs": [cost(fb.PTS, 10)],
                     "modifiers": [hide_unless("det-a")]}]}]}],
        "entryLinks": [link(f"fl-{i}", t) for i, t in enumerate(
            ("abaddon", "lord", "shard", "squad", "elite", "det-root", "enh-root"))]}}
    folder = tmp / "catalogues"
    folder.mkdir()
    for name, doc in (("Warhammer 40,000", game), ("Allies Library", library), ("Chaos - Legion", faction)):
        (folder / f"{name}.json").write_text(json.dumps(doc), encoding="utf-8")
    cs = fb.CatalogueSet(folder)
    run = {"datasheets": {i: {"path": f"data/units/{i}.json"}
                          for i in ("abaddon", "lord", "shard", "squad", "elite", "ally-1")}}
    with contextlib.redirect_stderr(io.StringIO()):
        return cs, fb.roster_data(cs, run)["Chaos - Legion"]


class D139_Roster(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.cs, cls.r = roster_set(Path(cls.tmp.name))

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def test_a_detachment_has_its_dp_dispositions_and_rules(self):
        dets = {d["name"]: d for d in self.r["detachments"]}
        self.assertEqual(sorted(dets), ["Raiders", "Siege"])   # Elsewhere is hidden for this catalogue
        self.assertEqual((dets["Raiders"]["dp"], dets["Raiders"]["dispositions"]), (1, ["take_and_hold"]))
        self.assertEqual(dets["Raiders"]["rules"], [{"name": "Raid", "text": "Raid text."}])
        self.assertEqual((dets["Siege"]["dp"], dets["Siege"]["dispositions"]), (3, ["take_and_hold", "purge_the_foe"]))

    def test_an_enhancement_has_its_detachment_points_and_bearer(self):
        enh = {e["name"]: e for e in self.r["enhancements"]}
        self.assertEqual((enh["Blade"]["points"], enh["Blade"]["detachments"]), (15, ["Raiders"]))
        self.assertEqual(enh["Blade"]["bearer"], {"keyword": "Legion"})
        self.assertNotIn("upgrade", enh["Blade"])

    def test_an_upgrade_is_marked_with_its_maximum(self):
        crown = next(e for e in self.r["enhancements"] if e["name"] == "Crown")
        self.assertEqual((crown["detachments"], crown["upgrade"], crown["max"]), (["Siege"], True, 1))

    def test_an_entry_of_an_enhancements_group_without_the_cost_is_read_as_uncosted(self):
        relic = next(e for e in self.r["enhancements"] if e["name"] == "Relic")
        self.assertEqual((relic["detachments"], relic.get("uncosted")), (["Raiders"], True))

    def test_the_warlord_rules(self):
        rules = {w["datasheet"]: (w["rule"], w["why"]) for w in self.r["warlord"]}
        self.assertEqual(rules, {"Abaddon": ("must", "its Warlord entry has a minimum of 1"),
                                 "Shard": ("cannot", "no Warlord entry")})   # the Lord can be: not listed

    def test_a_detachment_that_changes_a_leaders_list(self):
        raiders = next(d for d in self.r["detachments"] if d["name"] == "Raiders")
        self.assertEqual(raiders["attachments"], [{"leader": "Lord", "bodyguards": ["Elite", "Squad"]}])
        siege = next(d for d in self.r["detachments"] if d["name"] == "Siege")
        self.assertNotIn("attachments", siege)

    def test_allies_and_their_cap_per_battle_size(self):
        self.assertEqual(self.r["allies"], [{"catalogue": "Allies Library", "datasheets": 1}])
        cap = next(c for c in self.r["category_limits"] if c["category"] == "Faction: Allies")
        self.assertEqual((cap["per"], cap["incursion"], cap["strike_force"], cap["datasheets"], cap["imported"]),
                         ("points", 250, 500, ["Daemon"], 1))


class D139_Transport(unittest.TestCase):
    def setUp(self):
        self.known = fb.known_keywords(KEYWORDS)

    def test_capacity_keywords_exclusions_and_costs(self):
        block, why = fb.parse_transport(
            "This model has a transport capacity of 12 ^^**Heretic Astartes Infantry**^^ models. It cannot transport "
            "^^**Jump Pack**^^ or ^^**Obliterator**^^ models. Each ^^**Terminator**^^ model takes up the space of 2 "
            "models.", self.known)
        self.assertEqual(why, "")
        self.assertEqual((block["capacity"], block["keywords"], block["excluded_keywords"], block["costs"]),
                         (12, ["Heretic Astartes", "Infantry"], ["Jump Pack", "Obliterator"],
                          [{"keyword": "Terminator", "models": 2}]))

    def test_a_text_the_block_cant_hold_is_refused_with_its_reason(self):
        block, why = fb.parse_transport("This model has a transport capacity of 6 models from the following units: "
                                        "Foo.", self.known)
        self.assertIsNone(block)
        self.assertIn("doesn't know", why)

    def test_an_abilities_profile_that_states_a_capacity_counts(self):
        node = {"id": "u", "name": "Drop Pod", "profiles": [
            {"name": "Transport", "typeName": "Abilities", "characteristics": [
                {"name": "Description", "$text": "This model has a transport capacity of 12 Infantry models."}]},
            {"name": "Deep Strike", "typeName": "Abilities", "characteristics": [
                {"name": "Description", "$text": "It can be set up anywhere."}]}]}
        self.assertEqual(fb.transport_profiles(fb.Index([node]), node, []),
                         ["This model has a transport capacity of 12 Infantry models."])


class D139_Report(unittest.TestCase):
    def test_the_gdmissions_table_is_read_with_its_escapes(self):
        with tempfile.TemporaryDirectory() as t:
            folder = Path(t)
            (folder / "detachments.md").write_text(
                "### Votann\n\n| Detachment | Force disposition | DP |\n|---|---|---|\n"
                "| D\\xealve Assault Shift | Purge the Foe | 2 |\n| Twin | Take and Hold / Priority Assets | 3 |\n",
                encoding="utf-8")
            got = fb.gdmissions_detachments(folder)
        self.assertEqual(got[fb.name_key("Dêlve Assault Shift")],
                         [{"faction": "Votann", "dp": 2, "dispositions": ["purge_the_foe"]}])
        self.assertEqual(got["twin"][0]["dispositions"], ["priority_assets", "take_and_hold"])

    def test_enhancement_names_match_without_the_sources_labels(self):
        self.assertEqual(fb.enhancement_key("No Escape (Aura)"), fb.enhancement_key("No Escape"))
        self.assertEqual(fb.enhancement_key("Augury Uplink (one per army)"), fb.enhancement_key("Augury Uplink"))
        self.assertEqual(fb.enhancement_key("Artificer Sarcophagus (Upgrade)"),
                         fb.enhancement_key("Artificer Sarcophagus"))


# --- M143 (D-145): the swap and the drift report ---------------------------------------------------------------------

NEW_COMMIT = "1111111111111111111111111111111111111111"
SWAP_SET = ("Warhammer 40,000.json", "Tyranids.json", "Library - Tyranids.json", "Unaligned Forces.json", "Orks.json")


def tree_digest(root: Path) -> dict[str, str]:
    return {p.relative_to(root).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest()
            for p in sorted(root.rglob("*")) if p.is_file()}


def repo_copy(tmp: Path) -> Path:
    """The repo's data and test data (not the catalogues: a swap replaces them), as a swap's working copy."""
    root = tmp / "repo"
    shutil.copytree(fb.ROOT / "data", root / "data", ignore=lambda d, names: ["bsdata"] if Path(d) == fb.ROOT / "data" else [])
    shutil.copytree(fb.ROOT / "tests" / "data", root / "tests" / "data")
    (root / "data" / "bsdata" / "catalogues").mkdir(parents=True)
    shutil.copy(fb.SOURCE, root / "data" / "bsdata" / "source.json")
    return root


def walk_dicts(o):
    if isinstance(o, dict):
        yield o
        for v in o.values():
            yield from walk_dicts(v)
    elif isinstance(o, list):
        for v in o:
            yield from walk_dicts(v)


def synthetic_set(tmp: Path) -> Path:
    """A copy of the Tyranids and Orks catalogues, their link and the game system with four edits: Termagants' points +5, the
    Fleshborer's S 5 -> 6, Pyrovores removed, and a copy of the Haruspex added as "Haruspex Test" (new ids)."""
    new = tmp / "new"
    (new / "catalogues").mkdir(parents=True)
    docs = {n: json.loads((fb.CATALOGUES / n).read_text(encoding="utf-8")) for n in SWAP_SET}
    tyr = docs["Tyranids.json"]["catalogue"]
    shared = tyr["sharedSelectionEntries"]
    terma = next(e for e in shared if e["name"] == "Termagants")
    for node in walk_dicts(terma):
        for c in node.get("costs", []):
            if c.get("name") == "pts" and c.get("value"):
                c["value"] = c["value"] + 5
    for doc in docs.values():
        for node in walk_dicts(doc):
            if node.get("name") == "Fleshborer" and node.get("typeName") == "Ranged Weapons":
                for ch in node.get("characteristics", []):
                    if ch.get("name") == "S":
                        ch["$text"] = "6"
    pyro = next(e for e in shared if e["name"] == "Pyrovores")
    shared.remove(pyro)
    tyr["entryLinks"] = [l for l in tyr["entryLinks"] if l.get("targetId") != pyro["id"]]
    added = copy.deepcopy(next(e for e in shared if e["name"] == "Haruspex"))
    for node in walk_dicts(added):
        if "id" in node:
            node["id"] = node["id"] + "-m143"
    added["name"] = "Haruspex Test"
    shared.append(added)
    tyr["entryLinks"].append({"id": "link-m143", "name": "Haruspex Test", "hidden": False, "targetId": added["id"],
                              "type": "selectionEntry"})
    for n, doc in docs.items():
        (new / "catalogues" / n).write_text(json.dumps(doc), encoding="utf-8")
    (new / "source.json").write_text(json.dumps({"repo": "https://example.invalid/wh40k-11e", "commit": NEW_COMMIT,
                                                 "fetched": "2026-12-07"}), encoding="utf-8")
    return new


def quiet_swap(new: Path, root: Path, checker: Path | None):
    err = io.StringIO()
    with contextlib.redirect_stderr(err):
        return fb.swap(new, root, checker, "2026-12-07", log=lambda *_: None)


class D145_SwapParts(unittest.TestCase):
    """The swap's parts on a small synthetic repo."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        files = {
            "data/units/a/one.json": '{"name": "One"}\n',
            "data/units/a/two.json": '{"name": "Two"}\n',
            "data/units/b/three.json": '{"name": "Three"}\n',
            "data/catalogues/a.json": '{"kind": "vibehammer-catalogue", "datasheets": [\n  {"path": "data/units/a/one.json"},'
                                      '\n  {"path": "data/units/a/two.json"}\n]}\n',
            "data/scenarios/s.json": '{"unit_file": "data/units/b/three.json", "note": "data/units/b/three.json x"}\n',
            "data/factions.json": '{"catalogue": "data/catalogues/a.json", "flat": "data/units/old.json"}\n',
            "tests/data/units/stand_in.json": '{"name": "Stand-in"}\n',
        }
        for rel, text in files.items():
            (self.root / rel).parent.mkdir(parents=True, exist_ok=True)
            (self.root / rel).write_text(text, encoding="utf-8")

    def tearDown(self):
        self.tmp.cleanup()

    def test_older_files_are_the_json_files_outside_the_generated_folders(self):
        self.assertEqual([p.relative_to(self.root).as_posix() for p in fb.older_files(self.root)],
                         ["data/factions.json", "data/scenarios/s.json", "tests/data/units/stand_in.json"])

    def test_the_frozen_set_is_what_older_files_name_with_the_named_catalogues_files(self):
        paths, named, missing = fb.frozen_set(self.root)
        self.assertEqual(paths, ["data/catalogues/a.json", "data/units/a/one.json", "data/units/a/two.json",
                                 "data/units/b/three.json"])
        self.assertEqual(named["data/units/b/three.json"], ["data/scenarios/s.json"])
        self.assertEqual(missing, ["data/units/old.json"])   # an old flat path: core's alias table reads it, left live

    def test_freezing_copies_and_rewriting_changes_only_the_path_tokens(self):
        paths, _, _ = fb.frozen_set(self.root)
        mapping = fb.freeze(self.root, "0f9035541630ae6d", paths)
        self.assertEqual(mapping["data/units/a/one.json"], "data/frozen/0f9035541630/units/a/one.json")
        cat = (self.root / "data/frozen/0f9035541630/catalogues/a.json").read_text(encoding="utf-8")
        self.assertIn('"data/frozen/0f9035541630/units/a/two.json"', cat)
        before = {p: (self.root / p).read_text(encoding="utf-8") for p in ("data/scenarios/s.json", "data/factions.json")}
        changed = fb.rewrite_older_files(self.root, mapping)
        self.assertEqual(changed, ["data/factions.json", "data/scenarios/s.json"])
        s = (self.root / "data/scenarios/s.json").read_text(encoding="utf-8")
        self.assertEqual(s, '{"unit_file": "data/frozen/0f9035541630/units/b/three.json", '
                            '"note": "data/units/b/three.json x"}\n')   # only an exact path string is a path
        for p, text in before.items():
            self.assertEqual(fb.unfreeze_paths((self.root / p).read_text(encoding="utf-8")), text)
        self.assertEqual(fb.unfreeze_paths(cat), (self.root / "data/catalogues/a.json").read_text(encoding="utf-8"))
        # A second freeze at the same pin keeps the copies; the older files name nothing live of the set any more.
        self.assertEqual(fb.frozen_set(self.root)[0], [])

    def test_a_refused_swap_changes_nothing(self):
        (self.root / "data/bsdata").mkdir(parents=True)
        (self.root / "data/bsdata/source.json").write_text('{"commit": "0f9035541630ae6d"}', encoding="utf-8")
        before = tree_digest(self.root)
        new = self.root.parent / (self.root.name + "_new")
        (new / "catalogues").mkdir(parents=True)
        try:
            cases = [
                ('{"commit": "0f9035541630ae6d"}', True, "already holds"),     # the same commit
                ('{"commit": "abcdef1234567"}', False, "no game system"),
                ('{"commit": "not a sha"}', True, "names no commit"),
            ]
            for source, game_system, why in cases:
                (new / "source.json").write_text(source, encoding="utf-8")
                gs = new / "catalogues" / fb.GAME_SYSTEM
                if game_system:
                    gs.write_text("{}", encoding="utf-8")
                elif gs.exists():
                    gs.unlink()
                with self.assertRaises(SystemExit) as e:
                    quiet_swap(new, self.root, None)
                self.assertIn(why, str(e.exception))
                self.assertEqual(tree_digest(self.root), before)
        finally:
            shutil.rmtree(new)

    def test_the_change_list_names_each_kind_of_change(self):
        b = {"model_types": [{"name": "M", "stats": {"M": 6, "T": 3}, "base": {"diameter_mm": 32}}],
             "weapons": {"Gun": {"type": "ranged", "profiles": [{"name": "Gun", "S": 5, "AP": 0}]}},
             "keywords": ["Infantry"], "faction_keywords": ["X"], "abilities": [{"name": "A", "text": "a"}],
             "list_building": {"points": [{"min_models": 5, "points": 80}], "max_copies": {"default": 3}},
             "composition": {"min_models": 5}}
        a = copy.deepcopy(b)
        a["model_types"][0]["stats"]["M"] = 7
        a["weapons"]["Gun"]["profiles"][0]["S"] = 6
        a["weapons"]["Knife"] = {"type": "melee", "profiles": []}
        a["keywords"] = ["Infantry", "Grenades"]
        a["abilities"] = [{"name": "A", "text": "b"}, {"name": "B", "text": ""}]
        a["list_building"]["points"][0]["points"] = 85
        ch = fb.datasheet_changes(b, a)
        self.assertEqual(ch["points"], "5+: 80 -> 5+: 85")
        self.assertEqual(ch["profiles"], ["M: M 6 -> 7", "weapon added: Knife", "Gun (Gun): S 5 -> 6"])
        self.assertEqual(ch["keywords"], ["+Grenades"])
        self.assertEqual(ch["abilities"], ["+B", "A: text changed"])
        self.assertNotIn("other", ch)
        a["list_building"]["max_copies"]["default"] = 2
        a["composition"]["min_models"] = 10
        self.assertEqual(fb.datasheet_changes(b, a)["other"], ["composition", "list_building"])
        self.assertEqual(fb.datasheet_changes(b, copy.deepcopy(b)), {})

        def snap(sheets, dets, enhs):
            return {"commit": None, "datasheets": sheets, "detachments": dets, "enhancements": enhs}
        before = snap({"1": {"path": "p1", "name": "One", "data": b}, "2": {"path": "p2", "name": "Two", "data": b}},
                      {"d": {"name": "Det", "dp": 1, "dispositions": ["x"]}},
                      {"e": {"name": "Enh", "points": 10, "detachments": ["Det"]},
                       "f": {"name": "Gone", "points": 5, "detachments": ["Det"]}})
        after = snap({"1": {"path": "p1b", "name": "One", "data": a}, "3": {"path": "p3", "name": "Three", "data": b}},
                     {"d": {"name": "Det", "dp": 2, "dispositions": ["x"]}},
                     {"e": {"name": "Enh", "points": 15, "detachments": ["Det"]}})
        c = fb.data_changes(before, after)
        self.assertEqual([r["name"] for r in c["datasheets"]["added"]], ["Three"])
        self.assertEqual([r["name"] for r in c["datasheets"]["removed"]], ["Two"])
        self.assertEqual(c["datasheets"]["renamed"][0]["after"]["path"], "p1b")
        self.assertEqual(c["detachments"]["changed"], [{"name": "Det", "dp": {"before": 1, "after": 2}}])
        self.assertEqual(c["enhancements"]["changed"], [{"name": "Enh", "points": {"before": 10, "after": 15}}])
        self.assertEqual(c["enhancements"]["removed"], ["Gone"])
        md = fb.changes_markdown({**c, "date": "2026-12-07", "stock_lists": {"l.json": {"problems": [{"reason": "25.03: x"}]}},
                                  "frozen": None})
        self.assertIn("1 made illegal", md)
        self.assertIn("25.03: x", md)


class D145_Swap(unittest.TestCase):
    """--swap on a synthetic modified catalogue set in a copy of the repo's data (no checker: D145_SwapStates has it)."""

    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        tmp = Path(cls.tmp.name)
        cls.root = repo_copy(tmp)
        cls.new = synthetic_set(tmp)
        cls.older = {p.relative_to(cls.root).as_posix(): p.read_bytes() for p in fb.older_files(cls.root)}
        # M172 (D-179): the copies data/frozen/ already holds (the V1 Intercessor Squad as M171 played it), kept by a swap.
        cls.kept = {p.relative_to(cls.root).as_posix(): p.read_bytes() for p in (cls.root / fb.FROZEN).rglob("*.json")}
        cls.out, cls.changes = quiet_swap(cls.new, cls.root, None)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def changed(self, name: str) -> dict:
        return next(r for r in self.changes["datasheets"]["changed"] if r["name"] == name)

    def test_the_new_set_is_in_data_bsdata(self):
        self.assertEqual(json.loads((self.root / "data/bsdata/source.json").read_text())["commit"], NEW_COMMIT)
        self.assertEqual(sorted(p.name for p in (self.root / "data/bsdata/catalogues").glob("*.json")), sorted(SWAP_SET))
        sheet = json.loads((self.root / "data/units/tyranids/termagants.json").read_text(encoding="utf-8"))
        self.assertEqual(sheet["source"]["commit"], NEW_COMMIT)

    def test_the_change_list_names_each_edit(self):
        self.assertEqual(self.out, self.root / "docs/dev/data_changes/2026-12-07_1111111.md")
        self.assertIn("points", self.changed("Termagants"))
        self.assertIn("Fleshborer (Fleshborer): S 5 -> 6", self.changed("Termagants")["profiles"])
        removed = {r["name"] for r in self.changes["datasheets"]["removed"]}
        self.assertIn("Pyrovores", removed)
        self.assertIn("Legionaries", removed)   # the catalogues the set lacks: every other faction's datasheets
        self.assertEqual([r["name"] for r in self.changes["datasheets"]["added"]], ["Haruspex Test"])
        self.assertNotIn("Haruspex", {r["name"] for r in self.changes["datasheets"]["changed"]})
        md = self.out.read_text(encoding="utf-8")
        for text in ("Haruspex Test", "Pyrovores", "Fleshborer (Fleshborer): S 5 -> 6", "Stock lists: not checked"):
            self.assertIn(text, md)
        self.assertEqual(json.loads(self.out.with_suffix(".json").read_text(encoding="utf-8"))["after"], NEW_COMMIT)

    def test_every_older_file_reads_back_byte_for_byte_once_unfrozen(self):
        for rel, data in self.older.items():
            now = (self.root / rel).read_bytes()
            # M172 (D-179): an older file that already named a frozen copy reads back as it did, unfrozen too.
            self.assertEqual(fb.unfreeze_paths(now.decode("utf-8")), fb.unfreeze_paths(data.decode("utf-8")), rel)
        self.assertIn("data/factions.json", self.changes["frozen"]["rewritten"])
        self.assertIn("data/armies/tyranids_strike_force.json", self.changes["frozen"]["rewritten"])
        self.assertIn("tests/data/scenarios/m107_attached_24x24.json", self.changes["frozen"]["rewritten"])

    def test_the_frozen_copies_are_the_old_files_with_their_paths_rewritten(self):
        frozen = sorted((self.root / "data/frozen/0f9035541630").rglob("*.json"))
        self.assertEqual(len(frozen), self.changes["frozen"]["files"] + len(self.kept))
        rels = {p.relative_to(self.root / "data/frozen/0f9035541630").as_posix() for p in frozen}
        for must in ("units/tyranids/termagants.json", "units/chaos_chaos_space_marines/legionaries.json",
                     "units/imperium_space_marines/intercessor_squad.json", "units/orks/gorkanaut.json",
                     "catalogues/tyranids.json", "catalogues/chaos_chaos_space_marines.json",
                     "units/tyranids/pyrovores.json"):   # a frozen catalogue's own datasheets too
            self.assertIn(must, rels)
        for p in frozen:
            rel = p.relative_to(self.root).as_posix()
            if rel in self.kept:   # a copy already there is kept byte for byte (D-145)
                self.assertEqual(p.read_bytes(), self.kept[rel], p)
                continue
            orig = fb.ROOT / "data" / p.relative_to(self.root / "data/frozen/0f9035541630")
            self.assertEqual(fb.unfreeze_paths(p.read_text(encoding="utf-8")), orig.read_text(encoding="utf-8"), p)
        self.assertEqual(self.changes["frozen"]["missing"], [])

    def test_the_older_files_name_nothing_live_but_what_the_new_set_has(self):
        # Every older file now names frozen copies only: the generated folders can change at the next swap.
        paths, _, _ = fb.frozen_set(self.root)
        self.assertEqual(paths, [])


@unittest.skipUnless(os.environ.get("WH40K_DATASHEET_CHECK"), "the D145_SwapStates CTest gives the checker")
class D145_SwapStates(unittest.TestCase):
    """After a swap every scenario builds the state it built before and every army list has the problems it had: the
    replays and the identity set read the same data (D-145); the stock lists are checked on the new data."""

    @classmethod
    def setUpClass(cls):
        cls.checker = Path(os.environ["WH40K_DATASHEET_CHECK"])
        cls.tmp = tempfile.TemporaryDirectory()
        tmp = Path(cls.tmp.name)
        cls.root = repo_copy(tmp)
        cls.out, cls.changes = quiet_swap(synthetic_set(tmp), cls.root, cls.checker)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def test_every_scenario_builds_the_same_state(self):
        files = sorted(p.relative_to(fb.ROOT).as_posix() for d in ("data/scenarios", "tests/data/scenarios")
                       for p in (fb.ROOT / d).glob("*.json"))
        self.assertGreater(len(files), 40)
        before = fb.run_checker_mode(self.checker, "--states", files, fb.ROOT)
        after = fb.run_checker_mode(self.checker, "--states", files, self.root)
        for f in files:
            self.assertNotIn("error", before[f], f)
            self.assertEqual(after[f], before[f], f)

    def test_every_army_list_has_the_problems_it_had(self):
        files = sorted(p.relative_to(fb.ROOT).as_posix() for d in ("data/armies", "tests/data/armies")
                       for p in (fb.ROOT / d).glob("*.json"))
        before = fb.run_checker_mode(self.checker, "--lists", files, fb.ROOT)
        after = fb.run_checker_mode(self.checker, "--lists", files, self.root)
        self.assertEqual(after, before)
        self.assertTrue(all(r == {"problems": []} for r in before.values()), before)

    def test_the_stock_lists_were_checked_on_the_new_data(self):
        lists = self.changes["stock_lists"]
        self.assertEqual(sorted(lists), sorted(p.relative_to(fb.ROOT).as_posix()
                                               for p in (fb.ROOT / "data/armies").glob("*.json")))
        # The Chaos lists' catalogue is gone from the set; the Tyranid lists' points moved with Termagants (+5 a unit).
        for f in ("data/armies/chaos_space_marines_incursion.json", "data/armies/chaos_space_marines_strike_force.json"):
            self.assertTrue(lists[f].get("error") or lists[f].get("problems"), f)
        md = self.out.read_text(encoding="utf-8")
        self.assertIn("made illegal", md)
        self.assertTrue((self.root / "docs/dev/coverage/datasheets.md").exists())


def write_export(folder: Path, files: dict[str, list[str]]) -> Path:
    folder.mkdir(parents=True, exist_ok=True)
    for name, lines in files.items():
        (folder / name).write_text("﻿" + "\n".join(lines) + "\n", encoding="utf-8")
    return folder


def export(date: str, terma: str, extra_sheet: bool, det_dp: str, chapter: bool, enh_cost: str, enh_extra: bool) -> dict:
    return {
        "Source.csv": ["id|name|type|", "000000001|Codex: Tyranids|Codex|", "000000002|Legends: Tyranids|Datasheet|"],
        "Datasheets.csv": ["id|name|faction_id|source_id|legend|",
                           "000000010|Termagants|TYR|000000001||", "000000011|Old Bug|TYR|000000002||"]
                          + (["000000012|New Bug|TYR|000000001||"] if extra_sheet else ["000000013|Gone Bug|TYR|000000001||"]),
        "Datasheets_models_cost.csv": ["datasheet_id|line|description|cost|", "000000010|1|10 models|" + terma,
                                       "000000011|1|1 model|50|"],
        "Detachments.csv": ["id|faction_id|name|legend|type|dp|force_disposition|",
                            f"000000100|TYR|Invasion Fleet|||{det_dp}|Take and Hold|", "000000101|TYR|Boarding Swarm|||||"],
        "Detachments_chapter_dp.csv": ["detachment_id|keyword|dp|"] + (["000000100|Blood Angels|2|"] if chapter else []),
        "Enhancements.csv": ["faction_id|name|id|cost|detachment|detachment_id|upgrade|",
                             f"TYR|Adaptive Biology|000001|{enh_cost}|Invasion Fleet|000000100|false|"]
                            + (["TYR|New Gland|000002|10|Invasion Fleet|000000100|false|"] if enh_extra else []),
        "Last_update.csv": ["last_update|", f"{date}|"],
    }


class D145_Drift(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        tmp = Path(self.tmp.name)
        self.base = fb.wahapedia_export(write_export(tmp / "base", export("2026-11-23 01:43:36", "55", False, "3", True,
                                                                         "25", False)))
        self.latest = fb.wahapedia_export(write_export(tmp / "latest", export("2026-12-04 20:51:58", "60", True, "2",
                                                                             False, "30", True)))
        self.ours = {"commit": "0f9035541630", "datasheets": {fb.name_key("Termagants"): {
                         "name": "Termagants", "points": [{"min_models": 10, "points": 55}]}},
                     "detachments": {fb.name_key("Invasion Fleet"): {"dp": 3, "dispositions": ["take_and_hold"]}},
                     "enhancements": {(fb.enhancement_key("Adaptive Biology"), fb.name_key("Invasion Fleet")):
                                      {"points": 25}},
                     "chapter_dp": {(fb.name_key("Invasion Fleet"), "Blood Angels"): 3}}

    def tearDown(self):
        self.tmp.cleanup()

    def test_an_export_reads_non_legends_datasheets_matched_play_detachments_and_their_enhancements(self):
        self.assertEqual(self.base["date"], "2026-11-23 01:43:36")
        self.assertEqual(sorted(s["name"] for s in self.base["datasheets"].values()), ["Gone Bug", "Termagants"])
        self.assertEqual(self.base["datasheets"]["000000010"]["points"], {"10 models": "55"})
        self.assertEqual(list(self.base["detachments"]), ["000000100"])   # Boarding Swarm has no DP: not matched play
        self.assertEqual(self.base["detachments"]["000000100"]["dispositions"], ["take_and_hold"])
        self.assertEqual(self.base["chapter_dp"], {"000000100|Blood Angels": 2})
        self.assertEqual(self.base["enhancements"]["000001"]["points"], 25)

    def test_the_drift_lists_each_change_with_our_value(self):
        r = fb.drift(self.base, self.latest, self.ours)
        self.assertEqual(r["points"], [{"name": "Termagants", "faction": "TYR", "before": {"10 models": "55"},
                                        "after": {"10 models": "60"}, "ours": "10+: 55"}])
        self.assertEqual([x["name"] for x in r["datasheets"]["added"]], ["New Bug"])
        self.assertEqual([x["name"] for x in r["datasheets"]["removed"]], ["Gone Bug"])
        det = r["detachments"]["changed"]
        self.assertEqual(det[0]["before"]["dp"], 3)
        self.assertEqual(det[0]["after"]["dp"], 2)
        self.assertEqual(det[0]["ours"]["dp"], 3)
        self.assertEqual(r["detachments"]["chapter_dp"], [{"detachment": "Invasion Fleet", "chapter": "Blood Angels",
                                                           "before": 2, "after": None, "ours": 3}])
        self.assertEqual(r["enhancements"]["changed"], [{"name": "Adaptive Biology", "detachment": "Invasion Fleet",
                                                         "before": 25, "after": 30, "ours": 25}])
        self.assertEqual([x["name"] for x in r["enhancements"]["added"]], ["New Gland"])
        self.assertIn("Datasheets.csv", r["files_changed"])
        md = fb.drift_markdown(r, "a test export")
        for text in ("| Termagants | TYR | 10 models: 55 | 10 models: 60 | 10+: 55 |", "New Bug", "Gone Bug",
                     "Invasion Fleet (TYR): 3 DP take_and_hold -> 2 DP take_and_hold; ours 3 DP take_and_hold",
                     "Blood Angels: 2 -> no override; ours 3 DP", "Adaptive Biology (Invasion Fleet): 25 -> 30 points"):
            self.assertIn(text, md)

    def test_the_same_export_twice_is_no_drift(self):
        r = fb.drift(self.base, self.base, self.ours)
        self.assertEqual((r["points"], r["datasheets"]["added"], r["detachments"]["changed"], r["enhancements"]["changed"],
                          r["files_changed"]), ([], [], [], [], []))
        self.assertIn("no drift to report", fb.drift_markdown(r, "x"))

    def test_the_report_is_written_from_the_two_exports_and_our_data(self):
        out = Path(self.tmp.name) / "repo"
        r = fb.write_drift(Path(self.tmp.name) / "latest", out, Path(self.tmp.name) / "base")
        self.assertEqual(r["latest"], "2026-12-04 20:51:58")
        self.assertTrue((out / "docs/dev/coverage/drift.md").exists())
        self.assertEqual(json.loads((out / "docs/dev/coverage/drift.json").read_text())["kind"], "vibehammer-drift-report")



# ---- D-146 (M144): corrections over BSData ----

def correction(kind: str, cid: str, expect, value, **kw) -> dict:
    return {"id": cid, "entry": f"test {cid}", "kind": kind, "expect": expect, "value": value,
            "sources": ["a test source"], **kw}


def knight_unit() -> dict:
    """A unit of two model types: a knight (with the vehicle categories on its model entry) and a rider."""
    knight = {"id": "m-knight", "name": "Knight", "type": "model",
              "categoryLinks": [{"targetId": "cat-vehicle", "name": "Vehicle"}, {"targetId": "cat-titanic"}],
              "constraints": [{"type": "min", "field": "selections", "scope": "parent", "value": 1},
                              {"type": "max", "field": "selections", "scope": "parent", "value": 1}],
              "profiles": [profile("Knight", **STATS, Base="170 x 109mm")],
              "selectionEntries": [weapon_entry("w-lance", "Lance")]}
    rider = {"id": "m-rider", "name": "Rider", "type": "model",
             "constraints": [{"type": "min", "field": "selections", "scope": "parent", "value": 1},
                             {"type": "max", "field": "selections", "scope": "parent", "value": 1}],
             "profiles": [profile("Rider", **STATS, Base="25mm")],
             "selectionEntries": [weapon_entry("w-pistol", "Pistol")]}
    return unit("u-knight", "Knight Unit", categoryLinks=[{"targetId": "cat-hero", "name": "Hero"}],
                costs=[{"typeId": PTS, "value": 415}], selectionEntries=[knight, rider])


class D146_Corrections(unittest.TestCase):
    def quiet(self):
        return contextlib.redirect_stderr(io.StringIO())

    def test_every_correction_cites_a_source_and_has_a_known_kind(self):
        for bad in ({**correction("weapon_keywords", "x", "a", "b"), "sources": []},
                    {**correction("weapon_keywords", "x", "a", "b"), "sources": [" "]},
                    correction("points", "x", 1, 2),
                    correction("drop_model", "x", "Rider", None)):   # names no unit
            with self.assertRaises(ValueError):
                fb.Corrections({"corrections": [bad]})
        with self.assertRaises(ValueError):
            fb.Corrections({"corrections": [correction("weapon_keywords", "x", "a", "b")] * 2})

    def test_a_weapon_profiles_keywords_are_corrected(self):
        u = hero(weapon_entry("w1", "Sword"))
        kw = u["selectionEntries"][0]["profiles"][0]["characteristics"][-1]
        kw["$text"] = "Sustained Hits"
        u["selectionEntries"][0]["profiles"][0]["id"] = "p-sword"
        c = fb.Corrections({"corrections": [correction("weapon_keywords", "p-sword", "Sustained Hits",
                                                       "Sustained Hits 1")]})
        fb.apply_tree_corrections({"f": {"sharedSelectionEntries": [u]}}, c)
        self.assertEqual(kw["$text"], "Sustained Hits 1")
        self.assertEqual(c.status["p-sword"], {"status": "applied"})
        out, _ = convert(u)
        self.assertEqual(out["weapons"]["Sword"]["profiles"][0]["abilities"], ["Sustained Hits 1"])

    def test_a_stale_correction_is_not_applied_and_is_reported(self):
        u = hero(weapon_entry("w1", "Sword"))
        u["selectionEntries"][0]["profiles"][0]["id"] = "p-sword"
        c = fb.Corrections({"corrections": [correction("weapon_keywords", "p-sword", "Sustained Hits",
                                                       "Sustained Hits 1"),
                                            correction("weapon_keywords", "p-gone", "Lance", "Lance, Melta 2")]})
        with self.quiet() as err:
            fb.apply_tree_corrections({"f": {"sharedSelectionEntries": [u]}}, c)
        kw = u["selectionEntries"][0]["profiles"][0]["characteristics"][-1]["$text"]
        self.assertEqual(kw, "-")    # BSData's value now: not the one the correction replaces
        self.assertEqual(c.status["p-sword"], {"status": "stale", "found": "-"})
        self.assertEqual(c.status["p-gone"], {"status": "not found"})
        self.assertIn("stale, not applied", err.getvalue())
        rows = {r["id"]: r for r in c.report()}
        self.assertEqual(rows["p-sword"]["status"], "stale")
        md = "\n".join(fb.corrections_markdown(c.report()))
        self.assertIn("stale (BSData has '-')", md)
        self.assertIn("a test source", md)

    def test_a_dropped_model_leaves_the_unit_one_model_with_its_categories(self):
        u = knight_unit()
        before, _ = convert(knight_unit())
        self.assertEqual(before["composition"], {"min_models": 2, "max_models": 2})
        c = fb.Corrections({"corrections": [correction("drop_model", "m-rider", "Rider", None, unit="u-knight")]})
        fb.apply_tree_corrections({"f": {"sharedSelectionEntries": [u]}}, c)
        self.assertEqual(c.status["m-rider"], {"status": "applied"})
        out, _ = convert(u)
        self.assertEqual(out["composition"], {"min_models": 1, "max_models": 1})
        self.assertEqual([m["name"] for m in out.get("model_types", [{"name": "Knight"}])], ["Knight"])
        self.assertNotIn("Pistol", out["weapons"])
        self.assertIn("Vehicle", out["keywords"])
        self.assertIn("Hero", out["keywords"])

    def test_a_dropped_model_of_another_name_is_stale(self):
        u = knight_unit()
        c = fb.Corrections({"corrections": [correction("drop_model", "m-rider", "Sir Rider", None, unit="u-knight")]})
        with self.quiet():
            fb.apply_tree_corrections({"f": {"sharedSelectionEntries": [u]}}, c)
        self.assertEqual(c.status["m-rider"], {"status": "stale", "found": "Rider"})
        self.assertEqual(len(u["selectionEntries"]), 2)

    def test_an_enhancements_points_and_upgrade_tag(self):
        c = fb.Corrections({"corrections": [correction("enhancement_points", "e1", 20, 25),
                                            correction("enhancement_upgrade", "e2", False, True),
                                            correction("enhancement_points", "e3", 20, 25)]})
        e1, e2, e3 = {"id": "e1", "points": 20}, {"id": "e2", "points": 10}, {"id": "e3", "points": 30}
        with self.quiet():
            for rec in (e1, e2, e3):
                fb.correct_enhancement(c, rec)
        self.assertEqual(e1["points"], 25)
        self.assertTrue(e2["upgrade"])
        self.assertEqual(e3["points"], 30)
        self.assertEqual([c.status[i]["status"] for i in ("e1", "e2", "e3")], ["applied", "applied", "stale"])

    def test_the_shipped_table_cites_sources_and_matches_bsdata_at_the_pin(self):
        shipped = fb.shipped_corrections()
        # M152 (D-154): and 116 enhancement bearers; M157 (D-163): 12 more; M168b (D-175): the Horrors' model types;
        # M172 (D-179): the two stale links, Lemartes' Feel No Pain and two bases; M181b (D-199): Cato Sicarius' Leader;
        # M185 (D-211): the Tomb Crawlers' model name, TRIARCH and Pantheon of Woe's bindings; M221 (D-251): Sir Hekhtur's
        # datasheet, the Magaera's faction, two bearers, a tag, the Tech-Priests' links and the Knight Defender's Bondsman
        # name (with M201's (D-231) Primaris Psyker, whose stale Feel No Pain link the same entry drops); M201 (D-231):
        # the Tech-Priest Enginseer's Lone Operative link
        self.assertEqual(len(shipped.items), 153)
        for c in shipped.items:
            self.assertTrue(c["sources"], c["id"])
        # The reports --all writes record each correction's status at the pin (D137_Datasheets and D139_RosterData
        # check the reports against the data): every one is applied.
        coverage = fb.ROOT / "docs" / "dev" / "coverage"
        rows = (json.loads((coverage / "datasheets.json").read_text(encoding="utf-8"))["corrections"]
                + json.loads((coverage / "roster_data.json").read_text(encoding="utf-8"))["corrections"])
        self.assertEqual(sorted(r["id"] for r in rows), sorted(c["id"] for c in shipped.items))
        self.assertEqual({r["status"] for r in rows}, {"applied"})
        # The datasheet corrections, directly on the pinned catalogues.
        cs = fb.CatalogueSet(fb.ROOT / "data" / "bsdata" / "catalogues")
        self.assertEqual({r["status"] for r in cs.corrections.report(*fb.TREE_KINDS)}, {"applied"})


# ---- D-163 (M157): a datasheet's keywords and the catalogues a link is hidden for ----

CATEGORY_ENTRIES = {"id": "gs", "categoryEntries": [{"id": "cat-char", "name": "Character"}, {"id": "cat-imp", "name": "Imperium"},
                                               {"id": "cat-fac", "name": "Faction: Order"}]}


def hidden_link(lid: str, kind: str, *catalogues: str, groups: int = 1) -> dict:
    """A link hidden by the primary catalogue (Library - Titans' form): `kind` notInstanceOf (an "and" group: hidden
    for every other catalogue) or instanceOf (an "or" group: hidden for these)."""
    group = {"type": "and" if kind == "notInstanceOf" else "or",
             "conditions": [{"childId": c, "field": "selections", "scope": "primary-catalogue", "shared": True,
                             "type": kind, "value": 1} for c in catalogues]}
    return link(lid, "u-titan", modifiers=[{"field": "hidden", "type": "set", "value": True,
                                            "conditionGroups": [copy.deepcopy(group) for _ in range(groups)]}])


class D163_Corrections(unittest.TestCase):
    def quiet(self):
        return contextlib.redirect_stderr(io.StringIO())

    def test_the_new_kinds_replace_one_list_of_names_with_another(self):
        for kind in ("datasheet_keywords", "hidden_for_catalogues"):
            for expect, value in ((["a"], "b"), ("a", ["b"]), ([], ["b"]), (["a"], [""]), (["a"], [1])):
                with self.assertRaises(ValueError):
                    fb.Corrections({"corrections": [correction(kind, "x", expect, value)]})
            fb.Corrections({"corrections": [correction(kind, "x", ["a"], ["a", "b"])]})

    def test_a_datasheets_keywords_are_corrected_by_category_name(self):
        u = hero(categoryLinks=[{"id": "l1", "targetId": "cat-char", "name": "Character"}])
        before, _ = convert(copy.deepcopy(u))
        self.assertEqual(before["keywords"], ["Character"])
        c = fb.Corrections({"corrections": [correction("datasheet_keywords", "hero", ["Character"],
                                                       ["Faction: Order", "Character", "Imperium"])]})
        fb.apply_tree_corrections({"gs": CATEGORY_ENTRIES, "f": {"sharedSelectionEntries": [u]}}, c)
        self.assertEqual(c.status["hero"], {"status": "applied"})
        self.assertEqual([l["targetId"] for l in u["categoryLinks"]], ["cat-fac", "cat-char", "cat-imp"])
        self.assertEqual(u["categoryLinks"][1]["id"], "l1")   # BSData's own link kept
        out, _ = convert(u)
        self.assertEqual(out["faction_keywords"], ["Order"])
        self.assertEqual(out["keywords"], ["Character", "Imperium"])

    def test_a_stale_keyword_correction_is_not_applied(self):
        u = hero(categoryLinks=[{"id": "l1", "targetId": "cat-char", "name": "Character"}])
        c = fb.Corrections({"corrections": [correction("datasheet_keywords", "hero", ["Character", "Psyker"],
                                                       ["Character", "Psyker", "Imperium"])]})
        with self.quiet() as err:
            fb.apply_tree_corrections({"gs": CATEGORY_ENTRIES, "f": {"sharedSelectionEntries": [u]}}, c)
        self.assertEqual(c.status["hero"], {"status": "stale", "found": ["Character"]})
        self.assertEqual([l["name"] for l in u["categoryLinks"]], ["Character"])
        self.assertIn("stale, not applied", err.getvalue())

    def test_a_keyword_no_category_has_is_refused(self):
        u = hero(categoryLinks=[{"id": "l1", "targetId": "cat-char", "name": "Character"}])
        c = fb.Corrections({"corrections": [correction("datasheet_keywords", "hero", ["Character"], ["Character", "Nowhere"])]})
        with self.assertRaises(ValueError):
            fb.apply_tree_corrections({"gs": CATEGORY_ENTRIES, "f": {"sharedSelectionEntries": [u]}}, c)

    def test_a_link_is_hidden_for_one_more_catalogue_in_its_own_form(self):
        chaos = hidden_link("l-chaos", "notInstanceOf", "cat-a", "cat-b")
        imperium = hidden_link("l-imp", "instanceOf", "cat-a", "cat-b")
        c = fb.Corrections({"corrections": [
            correction("hidden_for_catalogues", "l-chaos", ["cat-a", "cat-b"], ["cat-a", "cat-b", "cat-c"]),
            correction("hidden_for_catalogues", "l-imp", ["cat-a", "cat-b"], ["cat-a", "cat-b", "cat-c"])]})
        fb.apply_tree_corrections({"lib": {"entryLinks": [chaos, imperium]}}, c)
        self.assertEqual({c.status[i]["status"] for i in ("l-chaos", "l-imp")}, {"applied"})
        for l, kind in ((chaos, "notInstanceOf"), (imperium, "instanceOf")):
            conds = fb.catalogue_condition_group(l)["conditions"]
            self.assertEqual([x["childId"] for x in conds], ["cat-a", "cat-b", "cat-c"])
            self.assertEqual({x["type"] for x in conds}, {kind})
            self.assertEqual({x["scope"] for x in conds}, {"primary-catalogue"})

    def test_a_link_of_another_form_is_stale(self):
        two = hidden_link("l-two", "instanceOf", "cat-a", groups=2)
        other = hidden_link("l-other", "instanceOf", "cat-x")
        c = fb.Corrections({"corrections": [
            correction("hidden_for_catalogues", "l-two", ["cat-a"], ["cat-a", "cat-c"]),
            correction("hidden_for_catalogues", "l-other", ["cat-a"], ["cat-a", "cat-c"])]})
        with self.quiet():
            fb.apply_tree_corrections({"lib": {"entryLinks": [two, other]}}, c)
        self.assertEqual(c.status["l-two"], {"status": "stale", "found": None})
        self.assertEqual(c.status["l-other"], {"status": "stale", "found": ["cat-x"]})

    def test_the_pinned_titans_and_keywords(self):
        cs = fb.CatalogueSet(fb.ROOT / "data" / "bsdata" / "catalogues")
        names = {i: [l["name"] for l in cs.entry(i)["categoryLinks"]]
                 for i in ("ab35-2c36-9389-d1d5", "3a3c-2481-fcc6-41cb", "f69d-2171-5f95-9c88", "ec6e-d1d6-f7c6-d008")}
        self.assertIn("Imperium", names["ab35-2c36-9389-d1d5"])   # Chief Librarian Mephiston
        self.assertIn("Imperium", names["3a3c-2481-fcc6-41cb"])   # Kaius Konorius
        self.assertTrue({"Chaos", "Infantry", "Grenades"} <= set(names["f69d-2171-5f95-9c88"]))   # Traitor Enforcer
        self.assertIn("Chaos", names["ec6e-d1d6-f7c6-d008"])      # Chaos Cerastus Knight Acheron
        emperors_children = "03fe-a162-4c02-f07b"
        titans = next(n for n in cs.nodes.values() if n.get("name") == "Library - Titans")
        for l in titans["entryLinks"]:
            ids = [x["childId"] for x in fb.catalogue_condition_group(l)["conditions"]]
            self.assertIn(emperors_children, ids, l["name"])


# ---- D-146 (M144): Towering Example, link faction keywords, warlord_in, N-of weapon groups ----

TOWERING = ("When mustering your army, if your Army Faction is **^^Adeptus Titanicus^^**, ignore the Select Detachment "
            "Rules step. In the Select Warlord step, select one **^^Adeptus Titanicus^^** model from your army to be "
            "your **^^Warlord^^**, even though that model does not have the **^^Character^^** keyword. Your army has the "
            "Take and Hold force disposition.")


class D175_AddedModelTypes(unittest.TestCase):
    """M168b (D-175): add_model_types: model types a rule adds in play (Split's Blue and Brimstone Horrors), missing
    from BSData's datasheet, added to the converted datasheet with their weapons (and wargear where it has list
    building)."""
    ADDED = {"name": "Imp", "min": 0, "max": 0, "stats": {"M": 6, "T": 3, "Sv": 7, "InSv": 4, "W": 1, "Ld": 8, "OC": 1},
             "base": {"shape": "round", "diameter_mm": 25.0}, "default_weapons": ["Flame"], "weapon_options": ["Flame"]}
    FLAME = {"type": "ranged", "profiles": [{"name": "Flame", "range_in": 18, "A": 2, "skill": 5, "S": 2, "AP": -1,
                                             "D": 1, "abilities": ["Pistol", "Psychic"]}]}

    def quiet(self):
        return contextlib.redirect_stderr(io.StringIO())

    def value(self, **kw):
        return {"model_types": [dict(self.ADDED)], "weapons": {"Flame": self.FLAME}, **kw}

    def test_the_form_is_checked(self):
        for expect, value in ((["Hero"], {"model_types": []}),
                              ("Hero", self.value()),
                              (["Hero"], {"model_types": [{**self.ADDED, "max": 1}]}),   # mustered: not a rule's
                              (["Hero"], {"model_types": [{**self.ADDED, "stats": None}]}),
                              (["Hero"], {**self.value(), "points": 5}),
                              (["Hero"], self.value(wargear=[{"model_type": "Other"}]))):
            with self.assertRaises(ValueError):
                fb.Corrections({"corrections": [correction("add_model_types", "hero", expect, value)]})
        fb.Corrections({"corrections": [correction("add_model_types", "hero", ["Hero"], self.value())]})

    def test_model_types_and_weapons_are_added_after_bsdatas(self):
        out, _ = convert(hero(weapon_entry("w1", "Sword")))
        out.pop("list_building", None)   # a datasheet without list building: no wargear needed
        c = fb.Corrections({"corrections": [correction("add_model_types", "hero", ["Hero"],
                                                       self.value(weapons={"Flame": self.FLAME, "Sword": {}}))]})
        fb.correct_datasheet(c, "hero", out)
        self.assertEqual(c.status["hero"], {"status": "applied"})
        self.assertEqual([m["name"] for m in out["model_types"]], ["Hero", "Imp"])
        self.assertEqual(out["model_types"][1], self.ADDED)
        self.assertEqual(out["weapons"]["Flame"], self.FLAME)
        self.assertNotEqual(out["weapons"]["Sword"], {})   # BSData's own weapon kept
        rows = {r["id"]: r for r in c.report("add_model_types")}
        self.assertEqual(rows["hero"]["status"], "applied")
        md = "\n".join(fb.corrections_markdown(c.report("add_model_types")))
        self.assertIn('| ["Hero", "Imp"] |', md)
        self.assertNotIn("Pistol", md)   # the model types by name, not their data

    def test_wargear_is_added_where_the_datasheet_has_list_building(self):
        out, _ = convert(hero(weapon_entry("w1", "Sword")))
        self.assertIn("list_building", out)
        c = fb.Corrections({"corrections": [correction("add_model_types", "hero", ["Hero"], self.value())]})
        with self.assertRaises(ValueError):   # no "wargear" for a datasheet with list building
            fb.correct_datasheet(c, "hero", copy.deepcopy(out))
        imp = {"model_type": "Imp", "fixed": ["Flame"], "slots": [], "limits": []}
        c = fb.Corrections({"corrections": [correction("add_model_types", "hero", ["Hero"], self.value(wargear=[imp]))]})
        fb.correct_datasheet(c, "hero", out)
        self.assertEqual([w["model_type"] for w in out["list_building"]["wargear"]], ["Hero", "Imp"])

    def test_a_stale_correction_is_not_applied(self):
        out, _ = convert(hero(weapon_entry("w1", "Sword")))
        before = copy.deepcopy(out)
        c = fb.Corrections({"corrections": [correction("add_model_types", "hero", ["Hero", "Imp"], self.value())]})
        with self.quiet() as err:
            fb.correct_datasheet(c, "hero", out)
        self.assertEqual(out, before)
        self.assertEqual(c.status["hero"], {"status": "stale", "found": ["Hero"]})
        self.assertIn("stale, not applied", err.getvalue())

    def test_the_horrors_corrections_are_shipped(self):
        c = fb.shipped_corrections()
        pink = c.find("add_model_types", "e7b8-aa40-6da7-778e")
        blue = c.find("add_model_types", "b795-b936-ad61-e407")
        self.assertEqual([m["name"] for m in pink["value"]["model_types"]], ["Blue Horror", "Brimstone Horror"])
        self.assertEqual([m["name"] for m in blue["value"]["model_types"]], ["Brimstone Horror"])


class D146_ToweringExample(unittest.TestCase):
    def test_the_exact_sentence_form_is_typed_with_its_keyword(self):
        out = fb.army_rules({"rules": [{"id": "r1", "name": "Towering Example", "description": TOWERING}]})
        self.assertEqual(out["army_rules"], [{"name": "Towering Example", "id": "r1", "text": TOWERING}])
        self.assertEqual(out["muster_rules"], [{"rule": "Towering Example", "army_faction": "Adeptus Titanicus",
                                                "no_detachments": True, "warlord_without_character": True,
                                                "disposition": "take_and_hold"}])
        traitoris = TOWERING.replace("Adeptus Titanicus", "Titanicus Traitoris")
        self.assertEqual(fb.army_rules({"rules": [{"id": "r2", "name": "Towering Example", "description": traitoris}]})
                         ["muster_rules"][0]["army_faction"], "Titanicus Traitoris")

    def test_any_other_text_stays_display_only(self):
        for text in (TOWERING.replace("Take and Hold", "Purge the Foe"),
                     TOWERING.replace("**^^Adeptus Titanicus^^** model", "**^^Imperium^^** model"),
                     "Waaagh! text."):
            out = fb.army_rules({"rules": [{"id": "r", "name": "Rule", "description": text}]})
            self.assertEqual(len(out["army_rules"]), 1)
            self.assertNotIn("muster_rules", out)
        self.assertEqual(fb.army_rules({}), {})   # no rules: neither key is written

    def test_a_catalogues_link_adds_the_faction_keywords_its_file_lacks(self):
        link_ = {"categoryLinks": [{"name": "Faction: Adeptus Titanicus"}, {"name": "Imperium"},
                                   {"name": "Faction: Imperium"}]}
        self.assertEqual(fb.link_faction_keywords(link_, ["Imperium"]), ["Adeptus Titanicus"])
        self.assertEqual(fb.link_faction_keywords(link_, ["Imperium", "Adeptus Titanicus"]), [])
        self.assertEqual(fb.link_faction_keywords(None, []), [])


class D146_WarlordIn(unittest.TestCase):
    def setUp(self):
        warlord = {"id": "wl", "name": "Warlord", "type": "upgrade"}
        self.queen = unit("queen", "Queen", entryLinks=[link("wl-q", "wl")])
        self.avatar = unit("avatar", "Avatar", entryLinks=[link("wl-a", "wl")])
        self.rd = type("RD", (), {"idx": type("Idx", (), {"by_id": {"wl": warlord}})()})()
        self.sheets = [{"entry": self.queen}, {"entry": self.avatar}, {"entry": unit("other", "Other")}]

    @staticmethod
    def error(*extra: dict) -> dict:
        lt = [{"type": "lessThan", "field": "selections", "scope": "roster", "childId": c, "value": 1}
              for c in ("wl-q", "wl-a")]
        return {"type": "add", "field": "error", "value": "You must select the Queen or the Avatar as Warlord",
                "conditions": [{"type": "atLeast", "field": "selections", "scope": "parent", "childId": "det",
                                "value": 1}],
                "conditionGroups": [{"type": "and", "conditions": lt + list(extra)}]}

    def test_none_of_these_warlord_entries_is_read_as_the_datasheets_ids(self):
        self.assertEqual(fb.error_warlord_in(self.rd, self.error(), "det", self.sheets), ["queen", "avatar"])

    def test_any_other_condition_leaves_it_unread(self):
        other = {"type": "lessThan", "field": "selections", "scope": "roster", "childId": "elsewhere", "value": 1}
        self.assertIsNone(fb.error_warlord_in(self.rd, self.error(other), "det", self.sheets))
        ored = self.error()
        ored["conditionGroups"][0]["type"] = "or"
        self.assertIsNone(fb.error_warlord_in(self.rd, ored, "det", self.sheets))


class D146_NOfGroups(unittest.TestCase):
    def test_a_group_of_exactly_two_is_two_slots_with_an_options_own_maximum(self):
        arms = {"id": "arms", "name": "Arms", "constraints": [
            {"type": "min", "field": "selections", "scope": "parent", "value": 2},
            {"type": "max", "field": "selections", "scope": "parent", "value": 2}],
            "selectionEntries": [weapon_entry("w1", "Cannon", lo=0, hi=2), weapon_entry("w2", "Fist", lo=0, hi=1),
                                 weapon_entry("w3", "Blaster", lo=0, hi=2)]}
        out, err = convert(hero(selectionEntryGroups=[arms]))
        self.assertIn("list_building", out, err)
        wargear = out["list_building"]["wargear"][0]
        self.assertEqual([s["name"] for s in wargear["slots"]], ["Arms 1", "Arms 2"])
        for slot in wargear["slots"]:
            self.assertEqual([o["name"] for o in slot["options"]], ["Cannon", "Fist", "Blaster"])
        self.assertEqual(wargear["limits"], [{"weapons": ["Fist"], "max": 1}])

    def test_the_slots_defaults_are_the_datasheets_default_weapons_in_order(self):
        slots = [{"name": f"Arms {n}", "default": "A", "_n_of": ("g", 2), "options": [
            {"name": "A", "weapons": ["A"]}, {"name": "B", "weapons": ["B"]}, {"name": "C", "weapons": ["C"]}]}
            for n in (1, 2)]
        fb.n_of_defaults(slots, ["Feet", "B", "C"])
        self.assertEqual([s["default"] for s in slots], ["B", "C"])
        self.assertTrue(all("_n_of" not in s for s in slots))
        twice = [{"name": f"Arms {n}", "default": "A", "_n_of": ("g", 2), "options": [
            {"name": "A", "weapons": ["A"]}, {"name": "B", "weapons": ["B"]}]} for n in (1, 2)]
        fb.n_of_defaults(twice, ["B", "B"])
        self.assertEqual([s["default"] for s in twice], ["B", "B"])


class D147_StratagemStubs(unittest.TestCase):
    def test_the_hash_is_fnv1a64_with_cores_vectors(self):
        self.assertEqual(fb.fnv1a64(""), "fnv1a64:cbf29ce484222325")
        self.assertEqual(fb.fnv1a64("a"), "fnv1a64:af63dc4c8601ec8c")
        self.assertEqual(fb.fnv1a64("foobar"), "fnv1a64:85944171f73967e8")

    def write(self, folder: Path) -> None:
        (folder / "Detachments.csv").write_text(
            "id|faction_id|name|legend|type|dp|\n"
            "1|TYR|Invasion Fleet|x|Army|1|\n"
            "2|TYR|Crusade Fleet|x|Army||\n", encoding="utf-8")
        (folder / "Stratagems.csv").write_text(
            "faction_id|name|id|type|cp_cost|legend|turn|phase|detachment|detachment_id|description|\n"
            "TYR|Swarm|10|Invasion Fleet \u2013 Battle Tactic Stratagem|1|flavour|Your|Any|Invasion Fleet|1|line one\n"
            "line two|\n"
            "TYR|Crusade Only|11|Crusade Fleet \u2013 Strategic Ploy Stratagem|2|f|Your|Any|Crusade Fleet|2|text|\n"
            "TYR|Core One|12|Core \u2013 Strategic Ploy Stratagem|1|f|Your|Any|||text|\n", encoding="utf-8")

    def test_a_record_spans_line_breaks(self):
        with tempfile.TemporaryDirectory() as t:
            self.write(Path(t))
            rows = fb.wahapedia_records("Stratagems.csv", Path(t))
        self.assertEqual(len(rows), 3)
        self.assertEqual(rows[0]["description"], "line one\nline two")

    def test_stubs_hold_structure_and_the_hash_only_for_matched_play_detachments(self):
        with tempfile.TemporaryDirectory() as t:
            self.write(Path(t))
            stubs = fb.stratagem_stubs(Path(t))
        self.assertEqual(list(stubs), [fb.name_key("Invasion Fleet")])
        self.assertEqual(stubs[fb.name_key("Invasion Fleet")],
                         [{"wahapedia": "10", "name": "Swarm", "cp": 1, "type": "Battle Tactic",
                           "hash": fb.fnv1a64("line one\nline two")}])


# ---- D-154 (M152): muster rules: allies rules, conditional caps, enhancement bearers ----

FREEBLADES = ("If every model in your army has the IMPERIUM keyword, you can include either one Titanic Imperial Knights "
              "model or up to three Armiger models in your army, even if they do not have the Faction keyword you "
              "selected in the Select Army Faction step. None of these models can be your WARLORD, and they cannot be "
              "given Enhancements.")
TITANIC = ("If every model in your army has the IMPERIUM keyword, you can include 1 ADEPTUS TITANICUS model in your "
           "army, even if it does not have the Faction keyword you selected in the Select Army Faction step.")
SWAP = ("You can use the ADEPTUS TITANICUS datasheets in this document to represent TITANICUS TRAITORIS models if you "
        "wish. To do so, on those datasheets and on this Army Rules card, replace all instances of the IMPERIUM keyword "
        "with CHAOS, and replace all instances of the ADEPTUS TITANICUS Faction keyword with TITANICUS TRAITORIS. For "
        "the purposes of points values, use those published for the equivalent ADEPTUS TITANICUS models.")
ALLY_KNOWN = {fb.keyword_key(k): k for k in ("Imperium", "Chaos", "Titanic", "Armiger", "Imperial Knights",
                                              "Adeptus Titanicus", "Titanicus Traitoris")}
ALLY_FACTIONS = {"Imperial Knights", "Adeptus Titanicus", "Titanicus Traitoris"}


class D154_AlliesRules(unittest.TestCase):
    def test_an_allies_rule_is_typed_with_its_options_and_restrictions(self):
        r = fb.type_ally_rule({"id": "000008461", "name": "Freeblades", "description": FREEBLADES}, ALLY_KNOWN,
                              ALLY_FACTIONS)
        self.assertEqual(r, {"rule": "Freeblades", "source": "wahapedia:000008461", "hash": fb.fnv1a64(FREEBLADES),
                             "allies": {"faction": "Imperial Knights", "every_model": "Imperium",
                                        "options": [{"keywords": ["Titanic"], "models": 1},
                                                    {"keywords": ["Armiger"], "models": 3}],
                                        "not_warlord": True, "no_enhancements": True}})

    def test_titanic_support_and_the_traitoris_swap(self):
        r = fb.type_ally_rule({"id": "000008534", "name": "Titanic Support", "description": TITANIC}, ALLY_KNOWN,
                              ALLY_FACTIONS)
        self.assertEqual(r["allies"], {"faction": "Adeptus Titanicus", "every_model": "Imperium",
                                       "options": [{"keywords": [], "models": 1}]})
        s = fb.swap_ally_rule(r, {"id": "000008535", "name": "Titanicus Traitoris", "description": SWAP}, ALLY_KNOWN)
        self.assertEqual(s["allies"], {"faction": "Titanicus Traitoris", "every_model": "Chaos",
                                       "options": [{"keywords": [], "models": 1}]})
        self.assertEqual(s["swap"], {"rule": "Titanicus Traitoris", "source": "wahapedia:000008535",
                                     "hash": fb.fnv1a64(SWAP)})
        self.assertEqual(s["rule"], "Titanic Support")

    def test_any_other_text_is_not_typed(self):
        for text in (FREEBLADES.replace("IMPERIUM", "IMPERIUM or CHAOS"), TITANIC.replace("1 ADEPTUS", "1 ODD"),
                     TITANIC + " And something else."):
            self.assertIsNone(fb.type_ally_rule({"id": "x", "name": "X", "description": text}, ALLY_KNOWN,
                                                ALLY_FACTIONS), text)
        self.assertIsNone(fb.swap_ally_rule({"allies": {}}, {"id": "x", "name": "X", "description": "Other."},
                                            ALLY_KNOWN))


class D154_ConditionalCaps(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.cs, _ = roster_set(Path(cls.tmp.name))
        rd = fb.RosterData(cls.cs)
        written = {i: f"data/units/{i}.json" for i in ("abaddon", "lord", "shard", "squad", "elite", "ally-1")}
        cls.sheets = fb.offered_datasheets(cls.cs, "Chaos - Legion", written)
        cls.ctx = {size: fb.ArmyContext(rd, "Chaos - Legion", size, cls.sheets) for size in ("incursion", "strike_force")}

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def count(self, kind: str, n: int, child: str = "cat-legion") -> dict:
        return {"type": kind, "scope": "force", "field": "selections", "childId": child, "value": n}

    def test_a_cap_on_the_armys_units_is_steps_in_order(self):
        con = {"id": "c1", "type": "max", "value": -1}
        holder = {"modifiers": [
            {"type": "set", "field": "c1", "value": 1, "conditions": [self.count("atLeast", 2)]},
            {"type": "set", "field": "c1", "value": 2,
             "conditions": [{"type": "instanceOf", "scope": "roster", "field": "selections", "childId": fb.INCURSION,
                             "value": 1}]},
            {"type": "increment", "field": "c1", "value": 1,
             "repeats": [{"value": 3, "repeats": 1, "field": "selections", "scope": "force", "childId": "cat-legion",
                          "roundUp": True}]},
            {"type": "set", "field": "other", "value": 9}]}
        legion = ["Abaddon", "Elite", "Lord", "Shard", "Squad"]
        self.assertEqual(fb.cap_steps(self.ctx["strike_force"], holder, con), [
            {"set": -1}, {"set": 1, "if": {"count": legion, "at_least": 2}},
            {"increment": 1, "per": {"count": legion, "every": 3, "times": 1, "round_up": True}}])
        self.assertEqual(fb.cap_steps(self.ctx["incursion"], holder, con)[2], {"set": 2})   # the battle size, known

    def test_what_is_not_a_count_of_the_army_stays_unknown(self):
        con = {"id": "c1", "type": "max", "value": 1}
        for m in ({"type": "set", "field": "c1", "value": 1, "conditions": [
                      {**self.count("atLeast", 1), "percentValue": True}]},
                  {"type": "multiply", "field": "c1", "value": 2},
                  {"type": "set", "field": "c1", "value": 1.5}):
            self.assertIsNone(fb.cap_steps(self.ctx["strike_force"], {"modifiers": [m]}, con), m)


class D154_Bearers(unittest.TestCase):
    def test_a_bearer_is_corrected_and_a_stale_one_reported(self):
        c = fb.Corrections({"corrections": [correction("enhancement_bearer", "e1", None, {"keyword": "Grey Knights"}),
                                            correction("enhancement_bearer", "e2", None, {"keyword": "Necrons"})]})
        e1 = {"id": "e1", "points": 20, "max": 1, "text": "GREY KNIGHTS model only."}
        e2 = {"id": "e2", "points": 20, "bearer": {"keyword": "Character"}, "text": "t"}
        with contextlib.redirect_stderr(io.StringIO()) as err:
            fb.correct_bearer(c, e1)
            fb.correct_bearer(c, e2)
        self.assertEqual(list(e1), ["id", "points", "max", "bearer", "text"])
        self.assertEqual(e1["bearer"], {"keyword": "Grey Knights"})
        self.assertEqual(e2["bearer"], {"keyword": "Character"})   # BSData now has one: not replaced
        self.assertEqual(c.status["e1"], {"status": "applied"})
        self.assertEqual(c.status["e2"]["status"], "stale")
        self.assertIn("stale, not applied", err.getvalue())

    def test_wahapedias_x_only_line_reads_as_a_bearer(self):
        known = {fb.keyword_key(k): k for k in ("Adeptus Astartes", "Infantry", "Mounted", "Terminator", "Big Mek",
                                                 "Warboss", "Tyranids", "Monster", "Dedicated Transport", "Fly")}
        cases = {
            "TERMINATOR SQUAD unit only.": None,   # no such keyword here: read as None (the line, unread)
            "<b>ADEPTUS ASTARTES INFANTRY</b> model only. Text.":
                {"all": [{"keyword": "Adeptus Astartes"}, {"keyword": "Infantry"}]},
            "Adeptus Astartes Infantry/Mounted model only (excluding Terminator models).":
                {"all": [{"any": [{"all": [{"keyword": "Adeptus Astartes"}, {"keyword": "Infantry"}]},
                                  {"all": [{"keyword": "Adeptus Astartes"}, {"keyword": "Mounted"}]}]},
                         {"not": {"keyword": "Terminator"}}]},
            "Big Mek/Warboss Infantry model only.":
                {"any": [{"all": [{"keyword": "Big Mek"}, {"keyword": "Infantry"}]},
                         {"all": [{"keyword": "Warboss"}, {"keyword": "Infantry"}]}]},
            "TYRANIDS model only (excluding Monsters models).":
                {"all": [{"keyword": "Tyranids"}, {"not": {"keyword": "Monster"}}]},
        }
        for text, want in cases.items():
            line, got = fb.wahapedia_bearer(text, known)
            self.assertTrue(line.endswith("only.") or line.endswith(").") , text)
            self.assertEqual(got, want, text)
        self.assertEqual(fb.wahapedia_bearer("Each time this model fights.", known), (None, None))
        line, got = fb.wahapedia_bearer("TYRANIDS model with the Deep Strike ability only.", known)
        self.assertIsNone(got)   # an ability: not read


class D170_ListBuilding(unittest.TestCase):
    """M164 (D-170): the forms the Chaos Space Marines' datasheets without list building needed."""

    @staticmethod
    def squad(*model_kw: dict, unit_kw: dict | None = None) -> dict:
        """A unit of 5-10 models: a Sergeant and up to 9 Marines, 100 points, 200 from 6 models."""
        marine = {"id": "m2", "name": "Marine", "type": "model", "profiles": [profile("Marine", **STATS, Base="32mm")],
                  "selectionEntries": [weapon_entry("w1", "Boltgun")],
                  "constraints": [{"type": "min", "field": "selections", "scope": "parent", "value": 4},
                                  {"type": "max", "field": "selections", "scope": "parent", "value": 9}]}
        for kw in model_kw:
            marine = {**marine, **kw}
        sergeant = {"id": "m1", "name": "Sergeant", "type": "model",
                    "profiles": [profile("Sergeant", **STATS, Base="32mm")],
                    "selectionEntries": [weapon_entry("w0", "Chainsword")],
                    "constraints": [{"type": "min", "field": "selections", "scope": "parent", "value": 1},
                                    {"type": "max", "field": "selections", "scope": "parent", "value": 1}]}
        bracket = {"field": PTS, "type": "set", "value": 200, "conditions": [
            {"childId": "model", "field": "selections", "scope": "u", "type": "atLeast", "value": 6}]}
        return unit("u", "Squad", costs=[{"typeId": PTS, "value": 100}], modifiers=[bracket],
                    selectionEntries=[sergeant, marine], **(unit_kw or {}))

    @staticmethod
    def per_five(child: str, *pairs: tuple[int, int], text: str = "Max 1 {this} per 5 models") -> dict:
        ands = [{"type": "and", "conditions": [
            {"childId": "model", "field": "selections", "scope": "u", "type": "lessThan", "value": t},
            {"childId": child, "field": "selections", "scope": "u", "type": "greaterThan", "value": k}]}
            for t, k in pairs]
        group = ands[0] if len(ands) == 1 else {"type": "or", "conditionGroups": ands}
        return {"field": "error", "type": "add", "value": text, "conditionGroups": [group]}

    def test_an_error_worded_per_m_models_is_a_unit_limit_per_models(self):
        plasma = weapon_entry("w9", "Plasma gun", lo=0)
        plasma["modifiers"] = [self.per_five("w9", (10, 1))]
        out, err = convert(self.squad({"selectionEntries": [weapon_entry("w1", "Boltgun"), plasma]}))
        self.assertIn("list_building", out, err)
        self.assertIn({"weapons": ["Plasma gun"], "max": 0, "per_models": {"models": 5, "add": 1}},
                      out["list_building"]["unit_limits"])

    def test_an_or_of_steps_on_a_model_type_is_read_when_every_step_agrees(self):
        out, err = convert(self.squad({"modifiers": [self.per_five("m2", (10, 1), (15, 2))]}))
        self.assertIn("list_building", out, err)
        self.assertIn({"model_type": "Marine", "max": 0, "per_models": {"models": 5, "add": 1}},
                      out["list_building"]["unit_limits"])

    def test_a_step_that_disagrees_with_the_wording_or_other_wording_is_not_read(self):
        for modifier in (self.per_five("w9", (10, 2)), self.per_five("w9", (10, 1), text="Unit must have 10 models")):
            plasma = weapon_entry("w9", "Plasma gun", lo=0)
            plasma["modifiers"] = [modifier]
            out, err = convert(self.squad({"selectionEntries": [weapon_entry("w1", "Boltgun"), plasma]}))
            self.assertNotIn("list_building", out)
            self.assertIn("no list_building written", err)

    def test_a_copy_limit_scoped_to_the_parent_counts_the_unit_itself(self):
        copies = {"id": "u-copies", "type": "max", "field": "selections", "scope": "parent", "value": 3}
        out, err = convert(self.squad(unit_kw={"constraints": [copies]}))
        self.assertIn("list_building", out, err)
        self.assertEqual(out["list_building"]["max_copies"]["default"], 3)
        copies["includeChildSelections"] = True
        out, err = convert(self.squad(unit_kw={"constraints": [copies]}))
        self.assertNotIn("list_building", out)

    def test_a_bracket_above_the_composition_is_left_out_with_a_note(self):
        unreachable = {"field": PTS, "type": "set", "value": 400, "conditions": [
            {"childId": "model", "field": "selections", "scope": "u", "type": "atLeast", "value": 11}]}
        squad = self.squad()
        squad["modifiers"] = squad["modifiers"] + [unreachable]
        out, err = convert(squad)
        self.assertIn("list_building", out, err)
        self.assertEqual(out["list_building"]["points"], [{"min_models": 5, "points": 100},
                                                          {"min_models": 6, "points": 200}])
        self.assertIn("left out (D-170)", err)


class D172_ListBuilding(unittest.TestCase):
    """M166 (D-172): the forms the Tyranids' datasheets without list building needed."""

    DETACHMENTS = {"id": "det-group", "name": "Detachment", "type": "upgrade",
                   "selectionEntries": [{"id": "det-x", "name": "Some Onslaught", "type": "upgrade"}]}

    @staticmethod
    def beasts(cost: int = 90, **unit_kw) -> dict:
        """A unit of 1-2 Beasts with no unit cost, the model type costing points."""
        beast = {"id": "b1", "name": "Beast", "type": "model", "costs": [{"typeId": PTS, "value": cost}],
                 "profiles": [profile("Beast", **STATS, Base="60mm")], "selectionEntries": [weapon_entry("w1", "Claws")],
                 "constraints": [{"type": "min", "field": "selections", "scope": "parent", "value": 1},
                                 {"type": "max", "field": "selections", "scope": "parent", "value": 2}]}
        copies = {"id": "u-copies", "type": "max", "field": "selections", "scope": "roster", "value": 3}
        return unit("u", "Beasts", constraints=[copies], selectionEntries=[beast], **unit_kw)

    def test_a_model_types_own_points_are_a_bracket_per_size(self):
        out, err = convert(self.beasts())
        self.assertIn("list_building", out, err)
        self.assertEqual(out["list_building"]["points"], [{"min_models": 1, "points": 90},
                                                          {"min_models": 2, "points": 180}])

    def test_an_equal_to_bracket_below_the_maximum_needs_the_next_one(self):
        def bracket(kind: str, n: int, pts: int) -> dict:
            return {"field": PTS, "type": "set", "value": pts, "conditions": [
                {"childId": "model", "field": "selections", "scope": "u", "type": kind, "value": n}]}
        squad = D170_ListBuilding.squad()
        squad["modifiers"] = [bracket("equalTo", 6, 120), bracket("atLeast", 7, 200)]
        out, err = convert(squad)
        self.assertIn("list_building", out, err)
        self.assertEqual(out["list_building"]["points"], [{"min_models": 5, "points": 100},
                                                          {"min_models": 6, "points": 120},
                                                          {"min_models": 7, "points": 200}])
        squad["modifiers"] = [bracket("equalTo", 6, 120)]
        out, err = convert(squad)
        self.assertNotIn("list_building", out)
        self.assertIn("'equalTo 6' size bracket", err)

    def test_an_upgrade_enhancements_link_is_the_roster_datas(self):
        group = {"id": "g-enh", "name": "Enhancements - Upgrades", "selectionEntries": [
            {"id": "e1", "name": "Adrenal Glands", "type": "upgrade", "costs": [{"typeId": PTS, "value": 10}]}]}
        out, err = convert(self.beasts(selectionEntryGroups=[group]))
        self.assertIn("list_building", out, err)
        self.assertNotIn("Adrenal Glands", json.dumps(out["list_building"]))

    def test_a_detachments_upgrade_is_left_to_its_muster_rule(self):
        hide = {"field": "hidden", "type": "set", "value": True, "conditions": [
            {"childId": "det-x", "field": "selections", "scope": "force", "type": "lessThan", "value": 1}]}
        upgrade = {"id": "up", "name": "Character", "type": "upgrade", "modifiers": [hide]}
        beasts = self.beasts()
        beast = beasts["selectionEntries"][0]
        beast["selectionEntries"] = beast["selectionEntries"] + [upgrade]
        out, err = convert(beasts, self.DETACHMENTS)
        self.assertIn("list_building", out, err)
        self.assertIn("a detachment's upgrade, left to its muster rule (D-172)", err)

    def test_the_incursion_limit_unless_a_detachment_is_read_without_its_exception(self):
        def cond(child: str, kind: str) -> dict:
            return {"childId": child, "field": "selections", "scope": "force", "type": kind, "value": 1}
        unless = {"field": "u-copies", "type": "set", "value": 2, "conditionGroups": [
            {"type": "and", "conditions": [cond(fb.INCURSION, "atLeast"), cond("det-x", "lessThan")]}]}
        exception = {"field": "u-copies", "type": "set", "value": 6, "conditionGroups": [
            {"type": "and", "conditions": [cond(fb.INCURSION, "lessThan"), cond("det-x", "atLeast")]}]}
        out, err = convert(self.beasts(modifiers=[unless, exception]), self.DETACHMENTS)
        self.assertIn("list_building", out, err)
        self.assertEqual(out["list_building"]["max_copies"], {"default": 3, "incursion": 2})
        self.assertIn("read without its detachment's exception (D-172)", err)
        self.assertIn("left to its muster rule (D-172)", err)


# ---- D-179 (M172): the Space Marines datasheets' forms ----

def slot_group(gid: str, name: str, *entries: dict, lo=1, hi=1, default=None) -> dict:
    g = {"id": gid, "name": name, "constraints": [
        {"type": "min", "field": "selections", "scope": "parent", "value": lo},
        {"type": "max", "field": "selections", "scope": "parent", "value": hi}], "selectionEntries": list(entries)}
    if default:
        g["defaultSelectionEntryId"] = default
    return g


def gear(eid: str, name: str, *, lo=0, hi=1, pts=0, **kw) -> dict:
    """A non-weapon upgrade (no weapon profile)."""
    cons = [{"id": f"{eid}-max", "type": "max", "field": "selections", "scope": "parent", "value": hi}]
    if lo:
        cons.append({"id": f"{eid}-min", "type": "min", "field": "selections", "scope": "parent", "value": lo})
    return {"id": eid, "name": name, "type": "upgrade", "constraints": cons,
            "costs": [{"typeId": PTS, "value": pts}] if pts else [], **kw}


class D179_ListBuilding(unittest.TestCase):
    def test_crusade_content_is_skipped(self):
        honours = {"id": "th", "name": "Terminator Honours", "type": "upgrade", "comment": "Crusade content"}
        out, err = convert(hero(weapon_entry("w1", "Sword"), honours))
        self.assertIn("list_building", out, err)
        self.assertNotIn("Terminator Honours", json.dumps(out["list_building"]))

    def test_a_non_weapon_option_told_apart_by_its_weapons_is_offered_with_its_wargear(self):
        g = slot_group("g", "Weapon", weapon_entry("w1", "Bolter", lo=0), gear("rs", "Relic Shield"),
                       gear("bn", "Banner"), default="w1")
        out, err = convert(hero(g))
        self.assertIn("list_building", out, err)
        slot = out["list_building"]["wargear"][0]["slots"][0]
        self.assertEqual(slot["options"], [{"name": "Bolter", "weapons": ["Bolter"]},
                                           {"name": "Relic Shield", "weapons": [], "wargear": ["Relic Shield"]}])
        self.assertIn("option 'Banner' gives non-weapon wargear (Banner) and the weapons of another option; not "
                      "offered (D-179)", err)

    def test_non_weapon_wargear_every_model_carries_is_not_listed(self):
        out, err = convert(hero(weapon_entry("w1", "Sword"), gear("ss", "Storm Shield", lo=1)))
        self.assertIn("list_building", out, err)
        w = out["list_building"]["wargear"][0]
        self.assertEqual(w["fixed"], ["Sword"])
        self.assertNotIn("fixed_wargear", w)
        self.assertIn("carries 'Storm Shield', no weapon; not listed (D-179)", err)

    def test_an_optional_unit_level_upgrade_is_not_offered(self):
        beast = {"id": "b1", "name": "Beast", "type": "model", "profiles": [profile("Beast", **STATS, Base="60mm")],
                 "selectionEntries": [weapon_entry("w1", "Claws")],
                 "constraints": [{"type": "min", "field": "selections", "scope": "parent", "value": 2},
                                 {"type": "max", "field": "selections", "scope": "parent", "value": 2}]}
        copies = {"id": "u-copies", "type": "max", "field": "selections", "scope": "roster", "value": 3}
        u = unit("u", "Beasts", constraints=[copies], costs=[{"typeId": PTS, "value": 50}],
                 selectionEntries=[beast, gear("icon", "Icon")])
        out, err = convert(u)
        self.assertIn("list_building", out, err)
        self.assertIn("an optional unit-level upgrade, not offered (D-179)", err)

    def test_a_copy_limit_raised_by_a_detachment_alone_is_left_to_its_muster_rule(self):
        raised = {"field": "u-copies", "type": "set", "value": 6, "conditions": [
            {"childId": "det-x", "field": "selections", "scope": "roster", "type": "atLeast", "value": 1}]}
        out, err = convert(D172_ListBuilding.beasts(modifiers=[raised]), D172_ListBuilding.DETACHMENTS)
        self.assertIn("list_building", out, err)
        self.assertEqual(out["list_building"]["max_copies"]["default"], 3)

    def test_a_copy_limit_doubled_with_a_detachment_is_left_to_its_muster_rule(self):
        doubled = {"field": "u-copies", "type": "multiply", "value": 2, "conditions": [
            {"childId": "det-x", "field": "selections", "scope": "roster", "type": "atLeast", "value": 1}]}
        out, err = convert(D172_ListBuilding.beasts(modifiers=[doubled]), D172_ListBuilding.DETACHMENTS)
        self.assertIn("list_building", out, err)
        self.assertEqual(out["list_building"]["max_copies"]["default"], 3)
        self.assertIn("a copy limit times 2 with a detachment", err)

    def test_a_model_type_only_from_n_models_is_a_unit_limit_below_n(self):
        def model(eid: str, name: str, lo: int, hi: int, **kw) -> dict:
            return {"id": eid, "name": name, "type": "model", "profiles": [profile(name, **STATS, Base="32mm")],
                    "selectionEntries": [weapon_entry(f"{eid}-w", "Claws")],
                    "constraints": [{"type": "min", "field": "selections", "scope": "parent", "value": lo},
                                    {"type": "max", "field": "selections", "scope": "parent", "value": hi}], **kw}
        error = {"field": "error", "type": "add", "value": "Unit must have 10 models to include a {this}",
                 "conditionGroups": [{"type": "and", "conditions": [
                     {"childId": "model", "field": "selections", "scope": "g-legion", "type": "lessThan", "value": 9},
                     {"childId": "m-heavy", "field": "selections", "scope": "parent", "type": "atLeast", "value": 1}]}]}
        legion = {"id": "g-legion", "name": "4-9 Legionaries", "selectionEntries": [
            model("m-leg", "Legionary", 3, 9), model("m-heavy", "Heavy Legionary", 0, 1, modifiers=[error])]}
        copies = {"id": "u-copies", "type": "max", "field": "selections", "scope": "roster", "value": 3}
        bracket = {"field": PTS, "type": "set", "value": 160, "conditions": [
            {"childId": "model", "field": "selections", "scope": "u", "type": "atLeast", "value": 6}]}
        u = unit("u", "Claw", constraints=[copies], costs=[{"typeId": PTS, "value": 85}], modifiers=[bracket],
                 selectionEntries=[model("m-champ", "Champion", 1, 1)], selectionEntryGroups=[legion])
        out, err = convert(u)
        self.assertIn("list_building", out, err)
        self.assertIn({"model_type": "Heavy Legionary", "max": 1, "below_models": {"models": 10, "max": 0}},
                      out["list_building"]["unit_limits"])

    def test_a_links_own_unit_profile_is_the_model_types(self):
        wolf = {"id": "wolf", "name": "Wolf", "type": "model", "selectionEntries": [weapon_entry("w1", "Teeth")]}
        hound = link("l-wolf", "wolf", constraints=[{"type": "min", "field": "selections", "scope": "parent", "value": 1},
                                                    {"type": "max", "field": "selections", "scope": "parent", "value": 1}],
                     profiles=[profile("Wolf", **STATS, Base="60x35.5mm")])
        u = unit("u", "Pack", costs=[{"typeId": PTS, "value": 50}], entryLinks=[hound])
        out, err = convert(u, wolf)
        self.assertEqual(out["model_types"][0]["stats"]["T"], 4, err)
        self.assertEqual(out["model_types"][0]["base"], {"shape": "oval", "diameter_mm": 35.5, "length_mm": 60.0})


class D179_Corrections(unittest.TestCase):
    def quiet(self):
        return contextlib.redirect_stderr(io.StringIO())

    def tree(self) -> dict:
        rule = {"id": "r-vows", "name": "Vows"}
        a = unit("u-a", "Squad A", infoLinks=[{"id": "la", "targetId": "r-vows", "type": "rule", "name": "Vows"}])
        b = unit("u-b", "Squad B", infoLinks=[{"id": "lb", "targetId": "r-vows", "type": "rule", "name": "Vows"},
                                              {"id": "fnp", "targetId": "r-fnp", "type": "rule", "name": "Feel No Pain",
                                               "modifiers": [{"field": "name", "type": "append", "value": "6+"}]}],
                 profiles=[profile("Squad B", **STATS, Base="-")])
        return {"f": {"sharedRules": [rule, {"id": "r-fnp", "name": "Feel No Pain"}], "sharedSelectionEntries": [a, b],
                      "infoLinks": [{"id": "lc", "targetId": "r-vows", "type": "rule", "name": "Vows"}]}}

    def test_drop_links_removes_every_link_to_its_target(self):
        nodes = self.tree()
        c = fb.Corrections({"corrections": [correction("drop_links", "r-vows", "Vows", None)]})
        with self.quiet():
            fb.apply_tree_corrections(nodes, c)
        self.assertEqual(c.status["r-vows"], {"status": "applied", "links": 3})
        self.assertNotIn("r-vows", json.dumps([e.get("infoLinks") for e in nodes["f"]["sharedSelectionEntries"]]))

    def test_drop_links_in_some_entries_only(self):
        nodes = self.tree()
        c = fb.Corrections({"corrections": [correction("drop_links", "r-vows", "Vows", None, **{"in": ["u-a"]})]})
        with self.quiet():
            fb.apply_tree_corrections(nodes, c)
        a, b = nodes["f"]["sharedSelectionEntries"]
        self.assertEqual(a["infoLinks"], [])
        self.assertEqual([l["id"] for l in b["infoLinks"]], ["lb", "fnp"])

    def test_drop_links_of_another_target_name_is_stale(self):
        nodes = self.tree()
        c = fb.Corrections({"corrections": [correction("drop_links", "r-vows", "Oaths", None)]})
        with self.quiet():
            fb.apply_tree_corrections(nodes, c)
        self.assertEqual(c.status["r-vows"]["status"], "stale")
        self.assertEqual(len(nodes["f"]["infoLinks"]), 1)

    def test_a_rule_name_and_a_unit_characteristic(self):
        nodes = self.tree()
        c = fb.Corrections({"corrections": [correction("rule_name", "fnp", "Feel No Pain", "Feel No Pain 6+"),
                                            correction("unit_characteristic", "u-b-prof", "-", "40mm",
                                                       characteristic="Base")]})
        nodes["f"]["sharedSelectionEntries"][1]["profiles"][0]["id"] = "u-b-prof"
        with self.quiet():
            fb.apply_tree_corrections(nodes, c)
        b = nodes["f"]["sharedSelectionEntries"][1]
        self.assertEqual(b["infoLinks"][1]["name"], "Feel No Pain 6+")
        self.assertEqual(b["infoLinks"][1]["modifiers"], [{"field": "name", "type": "set", "value": "Feel No Pain 6+"}])
        self.assertEqual(fb.chars(b["profiles"][0])["Base"], "40mm")
        self.assertEqual({v["status"] for v in c.status.values()}, {"applied"})

    def test_the_new_kinds_are_checked(self):
        for bad in (correction("drop_links", "x", "Vows", "y"), correction("rule_name", "x", "A", ""),
                    correction("unit_characteristic", "x", "-", "40mm")):   # names no characteristic
            with self.assertRaises(ValueError):
                fb.Corrections({"corrections": [bad]})


# ---- D-251 (M221): a model of a unit given a datasheet of its own ----

class D251_Corrections(unittest.TestCase):
    def quiet(self):
        return contextlib.redirect_stderr(io.StringIO())

    def tree(self) -> dict:
        u = knight_unit()
        u["selectionEntries"][1]["profiles"][0]["id"] = "p-rider"
        u["selectionEntries"][1]["categoryLinks"] = [{"targetId": "cat-inf", "name": "Infantry"}]
        return {"lib": {"sharedSelectionEntries": [u],
                        "categoryEntries": [{"id": "cat-inf", "name": "Infantry"}, {"id": "cat-imp", "name": "Imperium"},
                                            {"id": "cat-fac", "name": "Faction: Order"}]}}

    def added(self, base: str = "25mm", expect: str = "Rider") -> dict:
        return correction("add_datasheet", "p-rider", expect, {"keywords": ["Infantry", "Imperium", "Faction: Order"],
                                                               "base": base}, unit="u-knight")

    def test_the_dropped_rider_gets_a_datasheet_of_its_own(self):
        nodes = self.tree()
        c = fb.Corrections({"corrections": [correction("drop_model", "m-rider", "Rider", None, unit="u-knight"),
                                            self.added()]})
        with self.quiet():
            fb.apply_tree_corrections(nodes, c)
        self.assertEqual(c.status["p-rider"], {"status": "applied", "datasheet": "m-rider"})
        knight, rider = nodes["lib"]["sharedSelectionEntries"]
        self.assertEqual([m["id"] for m in fb.raw_models(knight)], ["m-knight"])   # drop_model as before
        self.assertEqual(rider["id"], "m-rider")
        self.assertNotIn("constraints", rider)   # its count in Canis Rex's unit, not a datasheet's
        out, _ = convert(rider)
        self.assertEqual(out["name"], "Rider")
        self.assertEqual(out["faction_keywords"], ["Order"])
        self.assertEqual(out["keywords"], ["Infantry", "Imperium"])
        self.assertEqual(out["model_types"][0]["base"], {"shape": "round", "diameter_mm": 25.0})
        self.assertIn("Pistol", out["weapons"])

    def test_the_catalogue_set_writes_it_though_no_catalogue_offers_it(self):
        with tempfile.TemporaryDirectory() as d:
            nodes = self.tree()
            path = Path(d) / "Lib.json"
            path.write_text(json.dumps({"catalogue": {"id": "lib", "name": "Lib", "library": True,
                                                      **nodes["lib"]}}), encoding="utf-8")
            c = fb.Corrections({"corrections": [correction("drop_model", "m-rider", "Rider", None, unit="u-knight"),
                                                self.added()]})
            with self.quiet():
                cs = fb.CatalogueSet(Path(d), c)
            self.assertEqual(cs.added, {"m-rider"})
            self.assertEqual(cs.defined_in["m-rider"], "Lib")
            self.assertEqual(cs.offered("Lib"), [])

    def test_a_stale_add_datasheet_is_not_applied(self):
        nodes = self.tree()
        c = fb.Corrections({"corrections": [self.added(expect="Sir Rider")]})
        with self.quiet():
            fb.apply_tree_corrections(nodes, c)
        self.assertEqual(c.status["p-rider"], {"status": "stale", "found": "Rider"})
        self.assertEqual(len(nodes["lib"]["sharedSelectionEntries"]), 1)

    def test_the_new_kind_is_checked(self):
        for bad in (correction("add_datasheet", "x", "Rider", {"keywords": ["A"], "base": "25mm"}),   # no unit
                    correction("add_datasheet", "x", "Rider", {"keywords": [], "base": "25mm"}, unit="u"),
                    correction("add_datasheet", "x", "Rider", {"keywords": ["A"]}, unit="u"),
                    correction("add_datasheet", "x", "", {"keywords": ["A"], "base": "25mm"}, unit="u")):
            with self.assertRaises(ValueError):
                fb.Corrections({"corrections": [bad]})

    def test_sir_hekhtur_at_the_pin(self):
        cs = fb.CatalogueSet(fb.ROOT / "data" / "bsdata" / "catalogues")
        self.assertEqual(cs.added, {"a41b-81a0-ca89-75c1"})
        stem = cs.defined_in["a41b-81a0-ca89-75c1"]
        self.assertEqual(stem, "Imperium - Imperial Knights - Library")
        cats = [cs.nodes[s] for s in cs.context(stem)]
        with self.quiet():
            out = fb.extract_entry(cs.entry("a41b-81a0-ca89-75c1"), cats, fb.Index(cats))
        # docs/wahapedia/ datasheet 000002770: M 6", T 3, Sv 4+, W 3, Ld 5+, OC 1, a 25mm base, INFANTRY EPIC HERO
        self.assertEqual(out["faction_keywords"], ["Imperial Knights"])
        self.assertEqual(out["keywords"], ["Infantry", "Character", "Epic Hero", "Imperium"])
        self.assertEqual(out["model_types"][0]["stats"],
                         {"M": 6, "T": 3, "Sv": 4, "InSv": None, "W": 3, "Ld": 5, "OC": 1})
        self.assertEqual(out["model_types"][0]["base"], {"shape": "round", "diameter_mm": 25.0})
        self.assertEqual(sorted(out["weapons"]), ["Close combat weapon", "Hekhtur's pistol"])
        self.assertEqual([a["name"] for a in out["abilities"]], ["Using Sir Hekhtur", "Lone Operative"])
        self.assertNotIn("list_building", out)   # no cost of his own: he comes with Canis Rex


# ---- D-200 (M181c): the Space Marines datasheets' last forms ----

class D200_ListBuilding(unittest.TestCase):
    """M181c (D-200): the forms read in the third pass, for a datasheet the first two passes can't read."""

    squad = staticmethod(D170_ListBuilding.squad)

    def test_two_copy_limits_the_least_binds(self):
        caps = [{"id": "u-roster", "type": "max", "field": "selections", "scope": "roster", "value": 6},
                {"id": "u-force", "type": "max", "field": "selections", "scope": "force", "value": 3}]
        out, err = convert(self.squad(unit_kw={"constraints": caps}))
        self.assertIn("list_building", out, err)
        self.assertEqual(out["list_building"]["max_copies"]["default"], 3)
        self.assertIn("the least binds (D-200)", err)

    def test_a_groups_own_maximum_over_model_types_is_a_unit_limit(self):
        # Self-review (Claude's review of PR 169): a group of model types with a maximum below theirs together (the
        # Exaction Squad's "Up to 2") is written as a unit limit, so the third pass's reading stays a legal subset.
        caps = [{"id": "u-roster", "type": "max", "field": "selections", "scope": "roster", "value": 6},
                {"id": "u-force", "type": "max", "field": "selections", "scope": "force", "value": 3}]

        def special(mid: str, name: str, wid: str, weapon: str) -> dict:
            return {"id": mid, "name": name, "type": "model", "profiles": [profile(name, **STATS, Base="32mm")],
                    "selectionEntries": [weapon_entry(wid, weapon)],
                    "constraints": [{"type": "max", "field": "selections", "scope": "parent", "value": 1}]}
        group = {"id": "g1", "name": "Up to 1", "selectionEntries": [
            special("m3", "Marine w/ meltagun", "w3", "Meltagun"), special("m4", "Marine w/ plasma gun", "w4", "Plasma gun")],
            "constraints": [{"type": "max", "field": "selections", "scope": "parent", "value": 1}]}
        out, err = convert(self.squad(unit_kw={"constraints": caps, "selectionEntryGroups": [group]}))
        self.assertIn("list_building", out, err)
        self.assertIn({"model_types": ["Marine w/ meltagun", "Marine w/ plasma gun"], "max": 1},
                      out["list_building"]["unit_limits"])

    def test_a_size_bracket_of_a_lower_and_an_upper_count(self):
        def count(kind: str, n: int) -> dict:
            return {"childId": "model", "field": "selections", "scope": "u", "type": kind, "value": n}
        squad = self.squad()
        squad["modifiers"] = [
            {"field": PTS, "type": "set", "value": 150, "conditionGroups": [
                {"type": "and", "conditions": [count("greaterThan", 5), count("lessThan", 9)]}]},
            {"field": PTS, "type": "set", "value": 250, "conditions": [count("atLeast", 9)]}]
        out, err = convert(squad)
        self.assertIn("list_building", out, err)
        self.assertEqual(out["list_building"]["points"], [{"min_models": 5, "points": 100},
                                                          {"min_models": 6, "points": 150},
                                                          {"min_models": 9, "points": 250}])
        # a bracket that ends with no bracket after it: not read
        squad["modifiers"] = squad["modifiers"][:1]
        out, err = convert(squad)
        self.assertNotIn("list_building", out)
        self.assertIn("a size bracket of 6-8 models with no bracket from 9 models", err)

    def test_the_points_in_another_catalogues_army(self):
        other = {"id": "cat-aoi", "name": "Imperium - Agents of the Imperium", "sharedSelectionEntries": []}
        allied = {"field": PTS, "type": "increment", "value": 10, "conditions": [
            {"childId": "cat-aoi", "field": "selections", "scope": "primary-catalogue", "type": "notInstanceOf",
             "value": 1}]}
        unit_ = hero(weapon_entry("w1", "Sword"), modifiers=[allied])
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            out = fb.extract_entry(unit_, [{"sharedSelectionEntries": [unit_]}, other],
                                   fb.Index([{"sharedSelectionEntries": [unit_]}, other]))
        self.assertIn("list_building", out, err.getvalue())
        self.assertEqual(out["list_building"]["points"], [{"min_models": 1, "points": 100}])
        self.assertEqual(out["list_building"]["allied_points"], {
            "catalogue": "Imperium - Agents of the Imperium", "points": [{"min_models": 1, "points": 110}]})

    def test_an_entry_raised_from_a_maximum_of_0_is_not_offered(self):
        raise_ = {"field": "fw-max", "type": "set", "value": 1, "conditions": [
            {"childId": "gift", "field": "selections", "scope": "parent", "type": "atLeast", "value": 1}]}
        fw = weapon_entry("fw", "Force weapon", lo=0, hi=0, modifiers=[raise_])
        out, err = convert(hero(weapon_entry("w1", "Sword"), fw))
        self.assertIn("list_building", out, err)
        self.assertNotIn("Force weapon", json.dumps(out["list_building"]))
        self.assertIn("its maximum 0 raised under conditions; not offered (D-200)", err)

    def test_an_upgrade_shown_only_by_a_detachment_is_left_to_its_muster_rule(self):
        show = {"type": "and", "conditions": [
            {"childId": "det-x", "field": "selections", "scope": "roster", "type": "atLeast", "value": 1}],
            "modifiers": [{"field": "hidden", "type": "set", "value": False},
                          {"field": "biotech-min", "type": "set", "value": 1}]}
        biotech = gear("biotech", "Biotech", pts=15, hidden=True, modifierGroups=[show])
        u = hero(weapon_entry("w1", "Sword"), biotech)
        dets = D172_ListBuilding.DETACHMENTS
        out, err = convert(u, dets)
        self.assertIn("list_building", out, err)
        self.assertNotIn("Biotech", json.dumps(out["list_building"]))
        self.assertIn("hidden unless a detachment is chosen; left to its muster rule (D-200)", err)

    def test_a_model_types_own_minimum_set_unconditionally(self):
        squad = self.squad({"constraints": [
            {"id": "m2-min", "type": "min", "field": "selections", "scope": "parent", "value": 4},
            {"id": "m2-max", "type": "max", "field": "selections", "scope": "parent", "value": 9}],
            "modifiers": [{"field": "m2-min", "type": "set", "value": 0}]})
        out, err = convert(squad)
        self.assertIn("list_building", out, err)
        self.assertEqual([(m["name"], m["min"]) for m in out["model_types"]], [("Sergeant", 1), ("Marine", 0)])
        self.assertIn("its minimum set to 0 (D-200)", err)

    def test_a_required_part_with_points_is_a_slot_of_one_option(self):
        out, err = convert(hero(weapon_entry("w1", "Sword"), gear("ss", "Storm shield", lo=1, pts=5)))
        self.assertIn("list_building", out, err)
        w = out["list_building"]["wargear"][0]
        self.assertEqual(w["fixed"], ["Sword"])
        self.assertEqual(w["slots"], [{"name": "Storm shield", "default": "Storm shield", "options": [
            {"name": "Storm shield", "weapons": [], "wargear": ["Storm shield"], "points": 5}]}])

    def test_an_entry_that_removes_another_slot_is_not_offered(self):
        zero = {"type": "and", "conditions": [
            {"childId": "axe", "field": "selections", "scope": "hero", "type": "atLeast", "value": 1}],
            "modifiers": [{"field": "cannon-slot-max", "type": "set", "value": 0},
                          {"field": "cannon-slot-min", "type": "set", "value": 0},
                          {"field": "hidden", "type": "set", "value": True}]}
        cannon = {"id": "cannon", "name": "Main weapon", "modifierGroups": [zero], "constraints": [
            {"id": "cannon-slot-min", "type": "min", "field": "selections", "scope": "parent", "value": 1},
            {"id": "cannon-slot-max", "type": "max", "field": "selections", "scope": "parent", "value": 1}],
            "selectionEntries": [weapon_entry("c1", "Cannon", lo=0), weapon_entry("c2", "Lascannon", lo=0)]}
        axe = {"id": "axe", "name": "Great axe and shield", "type": "upgrade", "constraints": [
            {"type": "max", "field": "selections", "scope": "parent", "value": 1}],
            "selectionEntries": [weapon_entry("ax", "Great axe"), gear("bs", "Blizzard shield", lo=1)]}
        out, err = convert(hero(weapon_entry("w1", "Fist"), axe, selectionEntryGroups=[cannon]))
        self.assertIn("list_building", out, err)
        self.assertNotIn("Great axe", json.dumps(out["list_building"]))
        self.assertIn("'Great axe and shield' not offered (an exclusion read strictly, D-200)", err)

    def test_allied_points_are_cross_checked_against_wahapedias_two_blocks(self):
        with tempfile.TemporaryDirectory() as t:
            root = Path(t)
            folder = root / "wh"
            folder.mkdir()
            (folder / "Datasheets.csv").write_text(
                "id|name|faction_id|source_id|legend|role|\n000000001|Inquisitor|AoI|1||Character|\n", encoding="utf-8")
            head = '<div class="dsHeaderAoI">{}</div>'
            (folder / "Datasheets_models_cost.csv").write_text(
                "datasheet_id|line|description|cost|\n"
                f"000000001|1|{head.format('AGENTS OF THE IMPERIUM Detachment')}||\n000000001|2|YOUR UNIT COSTS||\n"
                f"000000001|3|1 model|55|\n000000001|4|{head.format('Assigned Agent')}||\n"
                "000000001|5|YOUR UNIT COSTS||\n000000001|6|1 model|65|\n", encoding="utf-8")
            for name, allied in (("right", 65), ("wrong", 60)):
                (root / f"{name}.json").write_text(json.dumps({"list_building": {
                    "points": [{"min_models": 1, "points": 55}],
                    "allied_points": {"catalogue": "Imperium - Agents of the Imperium",
                                      "points": [{"min_models": 1, "points": allied}]}}}), encoding="utf-8")
            sheets = [{"path": f"{n}.json", "name": "Inquisitor", "engine": {"list_building": True}}
                      for n in ("right", "wrong")]
            got = fb.points_crosscheck(sheets, root, folder)
        self.assertEqual(got["agree"], 1)
        self.assertEqual([(d["path"], d["ours"]["allied"]) for d in got["differ"]], [("wrong.json", {"1": 60})])

    def test_a_form_of_the_third_pass_leaves_an_earlier_read_unchanged(self):
        # a datasheet the first pass reads is read by it: the third pass never runs
        out, err = convert(hero(weapon_entry("w1", "Sword")))
        self.assertIn("list_building", out, err)
        self.assertNotIn("D-200", err)


# ---- D-211 (M185): the Necrons datasheets' forms ----

class D211_ListBuilding(unittest.TestCase):
    """M185 (D-211): the forms read in the fourth pass, for a datasheet the first three passes can't read."""

    squad = staticmethod(D170_ListBuilding.squad)

    @staticmethod
    def crusade_holder() -> dict:
        """A datasheet holding a "Crusade" group with a relic, as every datasheet links Crusade's Battle Scars."""
        return {"id": "holder", "name": "Holder", "type": "unit", "selectionEntryGroups": [
            {"id": "crusade-g", "name": "Crusade", "selectionEntries": [{"id": "relic", "name": "Relic", "type": "upgrade"}]}]}

    def test_an_upgrade_shown_only_with_a_crusade_entry_is_skipped(self):
        hide = {"field": "hidden", "type": "set", "value": True, "conditions": [
            {"childId": "relic", "field": "selections", "scope": "roster", "type": "equalTo", "value": 0}]}
        upg = {"id": "tach", "name": "Tachyon upgrade", "type": "upgrade", "modifiers": [hide],
               "constraints": [{"type": "max", "field": "selections", "scope": "parent", "value": 1}]}
        out, err = convert(hero(weapon_entry("w1", "Sword"), upg), self.crusade_holder())
        self.assertIn("list_building", out, err)
        self.assertNotIn("Tachyon", json.dumps(out["list_building"]))
        self.assertIn("shown only with a Crusade entry; skipped (D-211)", err)

    def test_a_crusade_count_is_evaluated_with_none_taken(self):
        idx = fb.Index([{"sharedSelectionEntries": [self.crusade_holder()]}])
        none = {"field": "hidden", "type": "set", "value": True, "conditions": [
            {"childId": "relic", "field": "selections", "scope": "roster", "type": "atLeast", "value": 1}]}
        self.assertIs(fb.crusade_count_hides(none, idx), False)
        other = {"field": "hidden", "type": "set", "value": True, "conditions": [
            {"childId": "anything", "field": "selections", "scope": "roster", "type": "atLeast", "value": 1}]}
        self.assertIsNone(fb.crusade_count_hides(other, idx))

    def test_equipped_identically_marks_the_slot_of_both_options(self):
        g = slot_group("wg", "Weapons", weapon_entry("ga", "Gauss blaster", lo=0),
                       weapon_entry("tc", "Tesla carbine", lo=0), default="ga")
        same = {"field": "error", "type": "add", "value": "All models must be equipped identically", "conditionGroups": [
            {"type": "and", "conditions": [
                {"childId": "ga", "field": "selections", "scope": "u", "type": "atLeast", "value": 1},
                {"childId": "tc", "field": "selections", "scope": "u", "type": "atLeast", "value": 1}]}]}
        s = self.squad({"selectionEntries": [], "selectionEntryGroups": [g]})
        s["modifiers"] = s["modifiers"] + [same]
        out, err = convert(s)
        self.assertIn("list_building", out, err)
        marine = out["list_building"]["wargear"][1]
        self.assertEqual((marine["model_type"], marine["slots"][0]["name"], marine["slots"][0].get("identical")),
                         ("Marine", "Weapons", True))
        self.assertIn("every model takes the same option of slot 'Weapons' (D-211)", err)

    def test_points_stepped_by_model_count_are_brackets(self):
        s = self.squad()
        s["modifiers"] = [{"field": PTS, "type": "increment", "value": v, "conditions": [
            {"childId": "model", "field": "selections", "scope": "u", "type": "atLeast", "value": n}]}
            for n, v in ((7, 50), (9, 65))]
        out, err = convert(s)
        self.assertIn("list_building", out, err)
        self.assertEqual(out["list_building"]["points"], [{"min_models": 5, "points": 100},
                                                          {"min_models": 7, "points": 150},
                                                          {"min_models": 9, "points": 215}])
        self.assertIn("points stepped by model count", err)

    def test_a_form_of_the_fourth_pass_leaves_an_earlier_read_unchanged(self):
        out, err = convert(hero(weapon_entry("w1", "Sword")))
        self.assertIn("list_building", out, err)
        self.assertNotIn("D-211", err)


class D211_Transport(unittest.TestCase):
    def setUp(self):
        self.known = fb.known_keywords(KEYWORDS)

    def test_a_capacity_of_units(self):
        block, why = fb.parse_transport("This model has a transport capacity of 1 ^^**Heretic Astartes Infantry**^^ "
                                        "unit.", self.known)
        self.assertEqual(why, "")
        self.assertEqual((block["capacity"], block["keywords"], block["units"]), (1, ["Heretic Astartes", "Infantry"], True))

    def test_a_second_pool_of_models(self):
        block, why = fb.parse_transport("This model has a transport capacity of 10 ^^**Infantry**^^ models and 1 "
                                        "^^**Heretic Astartes Infantry**^^ model.", self.known)
        self.assertEqual(why, "")
        self.assertEqual((block["capacity"], block["keywords"], block["also"]),
                         (10, ["Infantry"], {"capacity": 1, "keywords": ["Heretic Astartes", "Infantry"]}))

    def test_a_datasheet_name_in_the_singular(self):
        known = {**self.known, "necron warriors": "Necron Warriors"}
        self.assertEqual(fb.capacity_keywords("NECRON WARRIOR", known), ["Necron Warriors"])
        self.assertIsNone(fb.capacity_keywords("UNHEARD OF", known))


class D243_Transport(unittest.TestCase):
    """M213 (D-243): the capacities M111's block couldn't hold, and the reader's words for them."""
    KNOWN = {k.lower(): k for k in ("Infantry", "Mounted", "Skitarii", "Tech-Priest", "Jump Pack", "Terminator", "Ynnari",
                                    "Asuryani", "Yvraine", "Monster", "Tyranids", "Fly", "Beast Snagga", "Orks",
                                    "Mega Armour", "Dreadnought", "Adeptus Custodes", "Heretic Astartes", "Grey Knights")}
    NAMES = {n.lower(): n for n in ("Flawless Blades", "Hernkyn Yaegirs", "Yvraine", "The Visarch", "Obliterators",
                                    "Venerable Dreadnought", "Triumph of Saint Katherine", "Ghazghkull Thraka",
                                    "Inquisitorial Agents")}

    def read(self, text):
        block, why = fb.parse_transport("This model has a transport capacity of " + text, self.KNOWN, self.NAMES)
        self.assertEqual(why, "", text)
        self.assertTrue(block.pop("text").startswith("This model has"))
        return block

    def refused(self, text):
        block, why = fb.parse_transport("This model has a transport capacity of " + text, self.KNOWN, self.NAMES)
        self.assertIsNone(block, text)
        return why

    def test_one_of_several_keyword_sets(self):
        self.assertEqual(self.read("11 Skitarii Infantry or Tech-priest Infantry models. It cannot transport Jump Pack models."),
                         {"capacity": 11, "keywords": [], "any_of": [["Skitarii", "Infantry"], ["Tech-Priest", "Infantry"]],
                          "excluded_keywords": ["Jump Pack"]})
        self.assertEqual(self.read("13 Skitarii Infantry and Inquisitorial Agent models.")["any_of"],
                         [["Skitarii", "Infantry"], ["Inquisitorial Agents"]])
        # One keyword that names no datasheet could share the other's words: not guessed.
        self.assertIn("alternatives", self.refused("6 Heretic Astartes Infantry or Mounted models."))
        self.assertIn("alternatives", self.refused("6 Skitarii Infantry or Unheard Of models."))

    def test_named_units(self):
        self.assertEqual(self.read("6 models from the following units: The Visarch, Yvraine.\n\nBefore the battle, a unit is "
                                   "split into two units."),
                         {"capacity": 6, "keywords": [], "any_of": [["The Visarch"], ["Yvraine"]]})
        self.assertIn("doesn't know", self.refused("6 models from the following units: Yvraine, Unheard Of."))

    def test_an_exclusion_with_exceptions_is_the_last_items(self):
        block = self.read("6 Infantry models. It cannot transport JUMP PACK models or YNNARI models (excluding ASURYANI, "
                          "YVRAINE and THE VISARCH models).")
        self.assertEqual(block["excluded_keywords"], ["Jump Pack"])
        self.assertEqual(block["excluded_unless"], [{"keyword": "Ynnari", "unless": ["Asuryani", "Yvraine", "The Visarch"]}])
        self.assertIn("exceptions", self.refused("6 Infantry models. It cannot transport YNNARI models (excluding UNHEARD OF "
                                                 "models)."))

    def test_a_wounds_condition(self):
        block = self.read("20 Tyranids Infantry models, or 1 Tyranids Monster model with a Wounds characteristic of 12 or less. "
                          "Each Infantry model with a Wounds characteristic of more than 1 takes up the space of 3 models.")
        self.assertEqual(block["costs"], [{"keyword": "Infantry", "models": 3, "wounds_over": 1}])
        self.assertEqual(block["or"], {"capacity": 1, "keywords": ["Tyranids", "Monster"], "wounds_at_most": 12})
        block = self.read("20 Tyranids Infantry models. Each model with a Wounds characteristic of more than 1 takes up the space "
                          "of 3 models. This model cannot transport models that can FLY.")
        self.assertEqual(block["costs"], [{"keyword": "", "models": 3, "wounds_over": 1}])
        self.assertEqual(block["excluded_keywords"], ["Fly"])

    def test_another_load_with_a_capacity_beside_it(self):
        text = ("12 Adeptus Custodes Infantry models. Or 1 Dreadnought models. While transporting 1 Dreadnought unit, this unit "
                "also has a transport capacity of 6 Adeptus Custodes Infantry models.")
        self.assertEqual(self.read(text), {"capacity": 12, "keywords": ["Adeptus Custodes", "Infantry"],
                                           "or": {"capacity": 1, "keywords": ["Dreadnought"], "with": 6}})
        self.assertIn("beside another load", self.refused(text.replace("6 Adeptus Custodes", "6 Orks")))
        self.assertIn("beside another load", self.refused(text.replace(" Or 1 Dreadnought models.", "")))

    def test_a_second_pool_with_costs(self):
        self.assertEqual(self.read("12 Grey Knights Infantry models and 1 Grey Knights Venerable Dreadnought model. Each "
                                   "Terminator model takes up the space of 2 models."),
                         {"capacity": 12, "keywords": ["Grey Knights", "Infantry"], "costs": [{"keyword": "Terminator", "models": 2}],
                          "also": {"capacity": 1, "keywords": ["Grey Knights", "Venerable Dreadnought"]}})

    def test_datasheet_names_and_bsdatas_slips(self):
        self.assertEqual(self.read("5 Hernkyn Yaegir models."), {"capacity": 5, "keywords": ["Hernkyn Yaegirs"]})
        self.assertEqual(self.read("22 BEAST SNAGGAS INFANTRY models.")["keywords"], ["Beast Snagga", "Infantry"])
        self.assertEqual(self.read("12 Orks Infantrymodels (excluding Terminator and Flawless Blade models)."),
                         {"capacity": 12, "keywords": ["Orks", "Infantry"], "excluded_keywords": ["Terminator", "Flawless Blades"]})
        self.assertEqual(self.read("12 Heretic Astartes Infantry (excluding Obliterator and Jump Pack models)."),
                         {"capacity": 12, "keywords": ["Heretic Astartes", "Infantry"],
                          "excluded_keywords": ["Obliterators", "Jump Pack"]})
        self.assertEqual(self.read("12 Infantry models. It cannot transport Jump Pack models or the TRIUMPH OF SAINT KATHERINE.")
                         ["excluded_keywords"], ["Jump Pack", "Triumph of Saint Katherine"])
        orks = {"capacity": 12, "keywords": ["Orks", "Infantry"], "excluded_keywords": ["Ghazghkull Thraka"],
                "costs": [{"keyword": "Mega Armour", "models": 2}, {"keyword": "Jump Pack", "models": 2}]}
        rest = "cannot transport GHAZGHKULL THRAKA models. Each MEGA ARMOUR/JUMP PACK model takes up the space of 2 models."
        self.assertEqual(self.read("12 ORKS INFANTRY models It " + rest), orks)
        self.assertEqual(self.read("12 ORKS INFANTRY models. In " + rest), orks)

    def test_what_the_reader_doesnt_know_is_still_refused(self):
        self.assertIn("doesn't know", self.refused("11 Infantry models. If this model is equipped with a platform, it has room."))
        self.assertIn("not known", self.refused("11 Unheard Of models."))

    def test_the_names_are_the_units_and_models(self):
        cats = [{"sharedSelectionEntries": [{"type": "unit", "name": "Yaegirs"}, {"type": "upgrade", "name": "Sword"}],
                 "selectionEntries": [{"type": "model", "name": "Skatros"}]}]
        self.assertEqual(fb.datasheet_names(cats), {"yaegirs": "Yaegirs", "skatros": "Skatros"})


class D211_Corrections(unittest.TestCase):
    def test_a_model_name(self):
        nodes = {"f": {"sharedSelectionEntries": [unit("u", "Crawlers", selectionEntries=[
            {"id": "m1", "name": "Crawler w/ gun", "type": "model"},
            {"id": "m2", "name": "Crawler w/ gun", "type": "model"}])]}}
        c = fb.Corrections({"corrections": [correction("model_name", "m2", "Crawler w/ gun", "Crawler w/ gun or isolator")]})
        with contextlib.redirect_stderr(io.StringIO()):
            fb.apply_tree_corrections(nodes, c)
        names = [m["name"] for m in nodes["f"]["sharedSelectionEntries"][0]["selectionEntries"]]
        self.assertEqual(names, ["Crawler w/ gun", "Crawler w/ gun or isolator"])
        self.assertEqual(c.status["m2"]["status"], "applied")

    def test_enhancements_added_from_wahapedia(self):
        with tempfile.TemporaryDirectory() as t:
            folder = Path(t)
            (folder / "Enhancements.csv").write_text(
                "faction_id|name|id|cost|detachment|detachment_id|upgrade|legend|description|support_leader|\n"
                "NEC|Binding|000000001|45|Woe|000000009|false|Lore.|Shard model only. Text.||\n", encoding="utf-8")
            c = fb.Corrections({"corrections": [correction("add_enhancements", "det-woe", [], [
                {"wahapedia": "000000001", "bearer": {"datasheet": "Shard"}}])]})
            with contextlib.redirect_stderr(io.StringIO()):
                got = fb.added_enhancements(c, [{"id": "det-woe", "name": "Woe"}], [], folder)
        self.assertEqual(got, [{"name": "Binding", "id": "wahapedia:000000001", "points": 45, "detachments": ["Woe"],
                                "bearer": {"datasheet": "Shard"}, "text": "Shard model only. Text."}])

    def test_the_new_kinds_are_checked(self):
        for bad in (correction("model_name", "x", "A", ""),
                    correction("add_enhancements", "x", [], [{"name": "no wahapedia id"}])):
            with self.assertRaises(ValueError):
                fb.Corrections({"corrections": [bad]})


def section(name: str, type_name: str, **chars_) -> dict:
    """M201 (D-231): a profile of a type of its own (PF1)."""
    return {"name": name, "typeName": type_name,
            "characteristics": [{"name": k, "$text": v} for k, v in chars_.items()]}


class D231_ProfileTypes(unittest.TestCase):
    def test_a_section_profile_on_the_datasheet_is_one_of_its_abilities(self):
        out, err = convert(hero(weapon_entry("w1", "Sword"), profiles=[
            profile("Hero", **STATS, InSv="4+", Base="40mm"),
            section("Orders", "Orders", Orders="This model can issue 1 Order per battle round."),
            section("Aura of Dread (Aura)", "Warmaster", Effect="While a friendly unit is within 6\"..."),
            section("Table", "Deed", Description="Gain 1CP.", D6="1 or 2")]))
        names = {a["name"]: a["text"] for a in out["abilities"]}
        self.assertEqual(names["Orders"], "This model can issue 1 Order per battle round.", err)
        self.assertEqual(names["Aura of Dread (Aura)"], "While a friendly unit is within 6\"...")
        self.assertEqual(names["Table"], "Gain 1CP.")   # a Description is the text, as an Abilities profile's
        self.assertFalse(any("core" in a for a in out["abilities"]))

    def test_a_section_profile_of_several_characteristics_lists_each(self):
        p = section("Calistus", "Martial Ka'tah", When="Fight phase.", Effect="+1 to hit.")
        self.assertTrue(fb.section_profile(p))
        self.assertEqual(fb.profile_text(p), "When: Fight phase.\nEffect: +1 to hit.")

    def test_the_game_systems_own_profile_types_are_not_sections(self):
        for t in ("Unit", "Transport", "Ranged Weapons", "Melee Weapons"):
            self.assertFalse(fb.section_profile(section("x", t, Capacity="6")))
        self.assertEqual(fb.profile_text(section("x", "Transport", Capacity="6")), "")

    def test_an_info_groups_profiles_are_abilities_and_its_catalogues_rule_links_too(self):
        group = {"name": "Duty (Bondsman)", "profiles": [section("Duty (Bondsman)", "Abilities", Description="Bonded.")],
                 "infoLinks": [{"id": "l1", "name": "Sustained Hits", "type": "rule", "targetId": "sh"},
                               {"id": "l2", "name": "Bondsman", "type": "rule", "targetId": "bo"}]}
        hidden = {"name": "Gone", "hidden": True, "profiles": [section("Gone", "Abilities", Description="No."),
                  ], "infoLinks": [{"id": "l3", "name": "Secret", "type": "rule", "targetId": "se"}]}
        unit_ = hero(weapon_entry("w1", "Sword"), infoGroups=[group, hidden])
        game_system = {"sharedRules": [{"id": "sh", "name": "Sustained Hits", "description": "Core."}]}
        catalogue = {"gameSystemId": "gs", "sharedSelectionEntries": [unit_],
                     "sharedRules": [{"id": "bo", "name": "Bondsman", "description": "Select an Armiger."},
                                     {"id": "se", "name": "Secret", "description": "No."}]}
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            out = fb.extract_entry(unit_, [catalogue, game_system], fb.Index([catalogue, game_system]))
        names = {a["name"]: a for a in out["abilities"]}
        self.assertIn("Duty (Bondsman)", names, err.getvalue())
        self.assertNotIn("Gone", names)
        self.assertNotIn("Secret", names)                 # a hidden group's links are left out with it
        self.assertNotIn("Sustained Hits", names)         # the game system's rule: the text's keyword, not read
        self.assertEqual(names["Bondsman"], {"name": "Bondsman", "text": "Select an Armiger.", "core": True})

    def test_a_leader_in_an_info_group_is_read(self):
        group = {"name": "Leader", "profiles": [section("Leader", "Abilities", Description="Attach to: Guards.")]}
        out, _ = convert(hero(weapon_entry("w1", "Sword"), infoGroups=[group]))
        self.assertIn("Leader", [a["name"] for a in out["abilities"]])

    def test_a_weapon_shaped_profile_type_is_a_weapons_profile(self):
        power = section("Cosmic fire", "C'tan Powers", Range='18"', A="3D6", BS="N/A", S="6", AP="-2", D="1",
                        Keywords="Torrent")
        powers = {"id": "ct", "name": "C'tan Powers", "type": "upgrade", "profiles": [power], "constraints": [
            {"id": "ct-min", "type": "min", "field": "selections", "scope": "parent", "value": 1},
            {"id": "ct-max", "type": "max", "field": "selections", "scope": "parent", "value": 1}]}
        out, err = convert(hero(weapon_entry("w1", "Sword"), powers))
        w = out["weapons"]["C'tan Powers"]
        self.assertEqual(w["type"], "ranged", err)
        self.assertEqual(w["profiles"][0]["name"], "Cosmic fire")
        self.assertEqual(w["profiles"][0]["range_in"], 18)
        self.assertFalse(fb.section_profile(power))
        self.assertIn("C'tan Powers", out["model_types"][0]["default_weapons"])


# ---- M181d (D-203), group A: unit-level entries ----

def d203_model(mid: str, name: str, lo: int, hi: int, *wargear: dict, profiled: bool = True, **kw) -> dict:
    cons = [{"id": f"{mid}-max", "type": "max", "field": "selections", "scope": "parent", "value": hi}]
    if lo:
        cons.append({"id": f"{mid}-min", "type": "min", "field": "selections", "scope": "parent", "value": lo})
    return {"id": mid, "name": name, "type": "model", "constraints": cons,
            "profiles": [profile(name, **STATS, Base="32mm")] if profiled else [],
            "selectionEntries": list(wargear) or [weapon_entry(f"{mid}-w", "Boltgun")], **kw}


def d203_group(gid: str, name: str, lo: int | None, hi: int | None, *entries: dict, **kw) -> dict:
    cons = []
    if lo is not None:
        cons.append({"id": f"{gid}-min", "type": "min", "field": "selections", "scope": "parent", "value": lo})
    if hi is not None:
        cons.append({"id": f"{gid}-max", "type": "max", "field": "selections", "scope": "parent", "value": hi})
    return {"id": gid, "name": name, "constraints": cons, "selectionEntries": list(entries), **kw}


def d203_unit(*kids: dict, groups=(), pts: int = 100, **kw) -> dict:
    return unit("u", "Squad", costs=[{"typeId": PTS, "value": pts}], selectionEntries=list(kids),
                selectionEntryGroups=list(groups), **kw)


def d203_limit_max(limit: dict, n: int) -> int:
    return fb.limit_size_max(limit, n)


class D203_UnitLevelEntries(unittest.TestCase):
    """M181d (D-203): group A's forms, read in the fifth pass (a unit's sizes as entries, read in the extraction)."""

    def test_an_optional_unit_level_weapon_at_no_cost_is_not_offered(self):
        charge = weapon_entry("dc", "Demolition charge", lo=0)
        out, err = convert(d203_unit(d203_model("m1", "Sergeant", 1, 1), d203_model("m2", "Trooper", 4, 4), charge))
        self.assertIn("list_building", out, err)
        self.assertNotIn("Demolition charge", json.dumps(out["list_building"]))
        self.assertIn("an optional unit-level weapon at no cost, not offered (D-203)", err)
        # one with points, or required, is still not read
        for bad in (weapon_entry("dc", "Demolition charge", lo=0, pts=5), weapon_entry("dc", "Demolition charge")):
            out, err = convert(d203_unit(d203_model("m1", "Sergeant", 1, 1), d203_model("m2", "Trooper", 4, 4), bad))
            self.assertNotIn("list_building", out)

    def test_optional_unit_level_upgrades_at_no_cost_are_not_offered(self):
        skull = gear("ts", "Tome-skull", hi=2, modifiers=[{"field": "error", "type": "add", "value": "Max 1 per 5"}])
        out, err = convert(d203_unit(d203_model("m1", "Sergeant", 1, 1), d203_model("m2", "Trooper", 4, 4),
                                     groups=[d203_group("g-ts", "Tome-skulls", None, None, skull)]))
        self.assertIn("list_building", out, err)
        self.assertNotIn("Tome-skull", json.dumps(out["list_building"]))
        self.assertIn("optional unit-level upgrades at no cost, not offered (D-203)", err)
        # a required one is not
        out, err = convert(d203_unit(d203_model("m1", "Sergeant", 1, 1), d203_model("m2", "Trooper", 4, 4),
                                     groups=[d203_group("g-ts", "Tome-skulls", 1, None, gear("ts", "Tome-skull"))]))
        self.assertNotIn("list_building", out)

    def test_a_unit_level_group_of_groups_of_model_types(self):
        inner_a = d203_group("ga", "Melta", None, None, d203_model("ma", "Melta trooper", 3, 3))
        inner_b = d203_group("gb", "Bolter", None, None, d203_model("mb", "Bolter trooper", 2, 2))
        squad = d203_group("gs", "Squad Members", 5, 5, selectionEntryGroups=[inner_a, inner_b])
        out, err = convert(d203_unit(groups=[squad]))
        self.assertIn("list_building", out, err)
        self.assertEqual(out["composition"], {"min_models": 5, "max_models": 5})
        self.assertEqual([(m["name"], m["min"], m["max"]) for m in out["model_types"]],
                         [("Melta trooper", 3, 3), ("Bolter trooper", 2, 2)])
        # an optional costless weapon beside its groups is not offered; a required one can't be read
        squad["selectionEntries"] = [weapon_entry("w9", "Lascannon", lo=0)]
        out, err = convert(d203_unit(groups=[squad]))
        self.assertIn("list_building", out, err)
        self.assertIn("'Squad/Lascannon': an optional unit-level weapon at no cost, not offered (D-203)", err)
        squad["selectionEntries"] = [weapon_entry("w9", "Lascannon", lo=1)]
        out, err = convert(d203_unit(groups=[squad]))
        self.assertNotIn("list_building", out)

    def per_group_error(self, child: str, acolytes_below: int = 10) -> dict:
        return {"field": "error", "type": "add", "value": "Max 1 {this} per 5 models", "conditionGroups": [
            {"type": "and", "conditions": [
                {"childId": "g-aco", "field": "selections", "scope": "u", "type": "lessThan", "value": acolytes_below},
                {"childId": child, "field": "selections", "scope": "u", "type": "greaterThan", "value": 1}]}]}

    def retinue(self, *, servitor_min: int = 1, specialist_error: bool = True) -> dict:
        specialist = d203_model("m-sp", "Agent w/ plasma pistol", 0, 2,
                                modifiers=[self.per_group_error("m-sp")] if specialist_error else [])
        acolytes = d203_group("g-aco", "5 - 10 Acolytes", 5, 10, d203_model("m-ag", "Agent", 2, 10), specialist)
        servitors = d203_group("g-srv", "1 - 2 Gun Servitors", servitor_min, 2, d203_model("m-sv", "Servitor", 0, 2),
                               modifiers=[self.per_group_error("g-srv")])
        return d203_unit(groups=[acolytes, servitors], pts=50)

    def allowed(self, out: dict) -> set:
        types = out["model_types"]
        lb = out["list_building"]
        units = fb.enumerate_units(types, out["composition"]["min_models"], out["composition"]["max_models"],
                                   lb["unit_limits"])
        return {dict(zip([t["name"] for t in types], x))["Agent w/ plasma pistol"] * 100 +
                dict(zip([t["name"] for t in types], x))["Servitor"] * 10 + sum(x) * 1000 +
                dict(zip([t["name"] for t in types], x))["Agent"] for x in units}

    def test_an_error_counting_a_group_of_some_model_types_is_read_on_the_units_size(self):
        out, err = convert(self.retinue())
        self.assertIn("list_building", out, err)
        lims = out["list_building"]["unit_limits"]
        self.assertIn({"model_type": "Agent w/ plasma pistol", "max": 2, "below_models": {"models": 12, "max": 1}}, lims)
        self.assertIn({"model_type": "Servitor", "max": 2, "below_models": {"models": 12, "max": 1}}, lims)
        self.assertIn("its error counting 10 of a group read on the unit (D-203)", err)
        # every unit the reading allows is one BSData allows: fewer than 10 Acolytes, at most 1 of each
        types = [t["name"] for t in out["model_types"]]
        for x in fb.enumerate_units(out["model_types"], 6, 12, lims):
            c = dict(zip(types, x))
            acolytes = c["Agent"] + c["Agent w/ plasma pistol"]
            self.assertTrue(5 <= acolytes <= 10 and 1 <= c["Servitor"] <= 2, c)
            if acolytes < 10:
                self.assertLessEqual(max(c["Agent w/ plasma pistol"], c["Servitor"]), 1, c)

    def test_a_groups_minimum_the_composition_doesnt_hold(self):
        out, err = convert(self.retinue(specialist_error=False))
        self.assertIn("list_building", out, err)
        self.assertIn("'Squad/1 - 2 Gun Servitors': its minimum of 1, the other model types at most the unit's size "
                      "less 1 (D-203)", err)
        types = [t["name"] for t in out["model_types"]]
        units = [dict(zip(types, x)) for x in fb.enumerate_units(out["model_types"], 6, 12,
                                                                  out["list_building"]["unit_limits"])]
        self.assertTrue(units)
        self.assertTrue(all(u["Servitor"] >= 1 for u in units))
        self.assertIn({"Agent": 5, "Agent w/ plasma pistol": 0, "Servitor": 1}, units)
        self.assertIn({"Agent": 8, "Agent w/ plasma pistol": 2, "Servitor": 2}, units)

    def test_points_multiplied_from_n_models_and_set_in_another_army(self):
        other = {"id": "cat-aoi", "name": "Imperium - Agents of the Imperium", "sharedSelectionEntries": []}
        squad = d203_unit(d203_model("m1", "Sergeant", 1, 1), d203_model("m2", "Trooper", 5, 9), pts=50)
        squad["modifiers"] = [
            {"field": PTS, "type": "multiply", "value": 2, "conditions": [
                {"childId": "model", "field": "selections", "scope": "u", "type": "atLeast", "value": 7}]},
            {"field": PTS, "type": "set", "value": 60, "conditions": [
                {"childId": "cat-aoi", "field": "selections", "scope": "primary-catalogue", "type": "notInstanceOf",
                 "value": 1}]}]
        out, err = convert(squad, other)
        self.assertIn("list_building", out, err)
        lb = out["list_building"]
        self.assertEqual(lb["points"], [{"min_models": 6, "points": 50}, {"min_models": 7, "points": 100}])
        self.assertEqual(lb["allied_points"], {"catalogue": "Imperium - Agents of the Imperium", "points": [
            {"min_models": 6, "points": 60}, {"min_models": 7, "points": 120}]})
        # a multiplier beside another size bracket is not read
        squad["modifiers"].append({"field": PTS, "type": "set", "value": 90, "conditions": [
            {"childId": "model", "field": "selections", "scope": "u", "type": "atLeast", "value": 9}]})
        out, err = convert(squad, other)
        self.assertNotIn("list_building", out)

    def test_an_error_needing_an_attached_unit_no_converted_datasheet_is_is_dropped(self):
        category = {"id": "cat-dh", "name": "Daemonhost"}
        legends = {"id": "dh", "name": "Daemonhost [Legends]", "type": "unit",
                   "categoryLinks": [{"id": "cl", "targetId": "cat-dh", "name": "Daemonhost"}]}
        error = {"field": "error", "type": "add", "value": "You must attach an Inquisitor to include a Daemonhost",
                 "conditions": [{"childId": "cat-dh", "field": "associations", "scope": "self", "type": "atLeast",
                                 "value": 1},
                                {"childId": "cat-inq", "field": "associations", "scope": "self", "type": "lessThan",
                                 "value": 1}]}
        squad = d203_unit(d203_model("m1", "Sergeant", 1, 1), d203_model("m2", "Trooper", 4, 4), modifiers=[error])
        out, err = convert(squad, category, legends)
        self.assertIn("list_building", out, err)
        self.assertIn("an error needing an attached Daemonhost, which only datasheets we don't convert are", err)
        # a Daemonhost we convert keeps the error a rule: not read
        legends["name"] = "Daemonhost"
        out, err = convert(squad, category, legends)
        self.assertNotIn("list_building", out)

    def sizes(self, *, gunner_profiled: bool = True) -> dict:
        five = {"id": "s5", "name": "5 models", "type": "upgrade", "selectionEntries": [
            d203_model("m1", "Sergeant", 1, 1), d203_model("m2", "Marine", 4, 4)]}
        ten = {"id": "s10", "name": "10 models", "type": "upgrade", "selectionEntries": [
            d203_model("m1b", "Sergeant", 1, 1), d203_model("m2", "Marine", 8, 8),
            d203_model("m3", "Gunner", 0 if not gunner_profiled else 1, 1, profiled=gunner_profiled)]}
        group = d203_group("g-size", "Unit composition", 1, 1, five, ten)
        squad = d203_unit(groups=[group], pts=110)
        squad["modifiers"] = [{"field": PTS, "type": "set", "value": 210, "conditions": [
            {"childId": "s10", "field": "selections", "scope": "u", "type": "atLeast", "value": 1}]}]
        return squad

    def test_a_units_sizes_as_unit_level_entries(self):
        out, err = convert(self.sizes())
        self.assertIn("list_building", out, err)
        self.assertIn("its sizes ['5 models', '10 models'] read as one datasheet of 5-10 models (D-203)", err)
        self.assertEqual(out["composition"], {"min_models": 5, "max_models": 10})
        self.assertEqual([(m["name"], m["min"], m["max"]) for m in out["model_types"]],
                         [("Sergeant", 1, 1), ("Marine", 4, 8), ("Gunner", 0, 1)])
        lb = out["list_building"]
        self.assertEqual(lb["points"], [{"min_models": 5, "points": 110}, {"min_models": 10, "points": 210}])
        units = fb.enumerate_units(out["model_types"], 5, 10, lb["unit_limits"])
        self.assertEqual(sorted(units), [(1, 4, 0), (1, 8, 1)])

    def test_a_size_bracket_from_the_compositions_minimum_is_its_cost(self):
        squad = self.sizes()
        squad["modifiers"] = [{"field": PTS, "type": "set", "value": 210, "conditions": [
            {"childId": "model", "field": "selections", "scope": "u", "type": "atLeast", "value": 10}]}]
        out, err = convert(squad)
        self.assertIn("list_building", out, err)
        self.assertEqual(out["list_building"]["points"],
                         [{"min_models": 5, "points": 110}, {"min_models": 10, "points": 210}])
        self.assertIn("a size bracket from its 10 models is its cost (D-203)", err)

    def test_an_optional_model_type_without_a_profile_is_not_offered_in_its_size(self):
        out, err = convert(self.sizes(gunner_profiled=False))
        self.assertIn("list_building", out, err)
        self.assertEqual([m["name"] for m in out["model_types"]], ["Sergeant", "Marine"])
        self.assertIn("'Squad/10 models/Gunner': an optional model type without a profile, not offered (D-203)", err)

    def test_sizes_whose_model_types_differ_are_read_as_before(self):
        squad = self.sizes()
        ten = squad["selectionEntryGroups"][0]["selectionEntries"][1]
        ten["selectionEntries"][1]["selectionEntries"] = [weapon_entry("w-x", "Flamer")]   # another Marine
        out, err = convert(squad)
        self.assertNotIn("list_building", out)
        self.assertEqual(out["model_types"], [])
        self.assertIn("its model type 'Marine' differs between sizes; its sizes not merged (D-203)", err)

    def test_a_form_of_the_fifth_pass_leaves_an_earlier_read_unchanged(self):
        out, err = convert(d203_unit(d203_model("m1", "Sergeant", 1, 1), d203_model("m2", "Trooper", 4, 4)))
        self.assertIn("list_building", out, err)
        self.assertNotIn("D-203", err)



# ---- M181d (D-203), group B: weapon option shapes ----

def slot_group(gid: str, name: str, *entries: dict, default: str | None = None) -> dict:
    """A min 1 / max 1 group of entries (a wargear slot), its default named by id when given."""
    g = {"id": gid, "name": name, "constraints": [
        {"id": f"{gid}-min", "type": "min", "field": "selections", "scope": "parent", "value": 1},
        {"id": f"{gid}-max", "type": "max", "field": "selections", "scope": "parent", "value": 1}],
        "selectionEntries": list(entries)}
    if default is not None:
        g["defaultSelectionEntryId"] = default
    return g


def slot_options(out: dict, model: int = 0) -> list[tuple[str, list[str]]]:
    return [(o["name"], o["weapons"]) for s in out["list_building"]["wargear"][model]["slots"] for o in s["options"]]


class D203_WeaponOptionShapes(unittest.TestCase):
    """M181d (D-203): the forms read in the fifth pass, for a datasheet the first four passes can't read."""

    def test_an_option_of_parts_and_a_nested_slot_is_each_combination(self):
        mixed = {"id": "o1", "name": "Pistol, Bolter, Melee", "type": "upgrade",
                 "selectionEntries": [weapon_entry("p", "Pistol"), weapon_entry("b", "Bolter")],
                 "selectionEntryGroups": [slot_group("mel", "Melee", weapon_entry("f", "Fist", lo=0),
                                                     weapon_entry("s", "Sword", lo=0), default="s")]}
        other = weapon_entry("a", "Axe", lo=0)
        out, err = convert(hero(selectionEntryGroups=[slot_group("wg", "Wargear", mixed, other, default="o1")]))
        self.assertIn("list_building", out, err)
        self.assertEqual(slot_options(out), [("Pistol, Bolter, Melee: Fist", ["Pistol", "Bolter", "Fist"]),
                                             ("Pistol, Bolter, Melee: Sword", ["Pistol", "Bolter", "Sword"]),
                                             ("Axe", ["Axe"])])
        self.assertEqual(out["list_building"]["wargear"][0]["slots"][0]["default"], "Pistol, Bolter, Melee: Sword")

    def test_a_default_that_is_another_link_to_an_entry_of_the_slot(self):
        elsewhere = unit("other", "Other", entryLinks=[{"id": "lnk", "targetId": "s", "type": "selectionEntry"}])
        g = slot_group("wg", "Wargear", weapon_entry("f", "Fist", lo=0), weapon_entry("s", "Sword", lo=0),
                       default="lnk")
        out, err = convert(hero(selectionEntryGroups=[g]), elsewhere)
        self.assertIn("list_building", out, err)
        self.assertEqual(out["list_building"]["wargear"][0]["slots"][0]["default"], "Sword")
        self.assertIn("its default lnk is a link to it (D-203)", err)

    def test_a_default_that_is_an_entry_of_its_name_elsewhere(self):
        elsewhere = unit("other", "Other", selectionEntries=[weapon_entry("s2", "Sword")])
        g = slot_group("wg", "Wargear", weapon_entry("f", "Fist", lo=0), weapon_entry("s", "Sword", lo=0),
                       default="s2")
        out, err = convert(hero(selectionEntryGroups=[g]), elsewhere)
        self.assertIn("list_building", out, err)
        self.assertEqual(out["list_building"]["wargear"][0]["slots"][0]["default"], "Sword")

    def test_a_default_of_another_datasheet_is_the_first_entry(self):
        elsewhere = unit("other", "Other", selectionEntries=[weapon_entry("h", "Hammer")])
        g = slot_group("wg", "Wargear", weapon_entry("f", "Fist", lo=0), weapon_entry("s", "Sword", lo=0),
                       default="h")
        out, err = convert(hero(selectionEntryGroups=[g]), elsewhere)
        self.assertIn("list_building", out, err)
        self.assertEqual(out["list_building"]["wargear"][0]["slots"][0]["default"], "Fist")
        self.assertIn("is no entry of the slot: the first entry (D-203)", err)

    def test_a_hidden_entry_of_a_slot_is_not_offered(self):
        g = slot_group("wg", "Wargear", weapon_entry("f", "Fist", lo=0), weapon_entry("x", "Axe", lo=0, hidden=True),
                       default="f")
        out, err = convert(hero(selectionEntryGroups=[g]))
        self.assertIn("list_building", out, err)
        self.assertEqual(slot_options(out), [("Fist", ["Fist"])])
        self.assertIn("'Axe' is hidden in slot 'Wargear'; not offered (D-203)", err)

    def test_a_hidden_default_is_not_read_this_way(self):
        g = slot_group("wg", "Wargear", weapon_entry("f", "Fist", lo=0), weapon_entry("x", "Axe", lo=0, hidden=True),
                       default="x")
        out, err = convert(hero(selectionEntryGroups=[g]))
        self.assertNotIn("list_building", out, err)

    def test_an_optional_part_inside_an_option_is_not_offered(self):
        opt = {"id": "o1", "name": "Pistol and Sword", "type": "upgrade",
               "selectionEntries": [gear("ss", "Storm shield"), weapon_entry("p", "Pistol"), weapon_entry("s", "Sword")]}
        g = slot_group("wg", "Wargear", opt, weapon_entry("a", "Axe", lo=0), default="o1")
        out, err = convert(hero(selectionEntryGroups=[g]))
        self.assertIn("list_building", out, err)
        self.assertNotIn("Storm shield", json.dumps(out["list_building"]))
        self.assertEqual(slot_options(out), [("Pistol and Sword", ["Pistol", "Sword"]), ("Axe", ["Axe"])])
        self.assertIn("an optional part inside an option; not offered (D-203)", err)

    def test_n_required_weapons_with_points_are_a_slot_of_one_option(self):
        out, err = convert(hero(weapon_entry("w1", "Lascannon"), weapon_entry("mm", "Multi-melta", lo=2, hi=3, pts=10)))
        self.assertIn("list_building", out, err)
        w = out["list_building"]["wargear"][0]
        self.assertEqual(w["fixed"], ["Lascannon"])
        self.assertEqual(w["slots"], [{"name": "Multi-melta", "default": "Multi-melta", "options": [
            {"name": "Multi-melta", "weapons": ["Multi-melta"], "points": 20}]}])
        self.assertIn("2 required at 10 points each (20 a model); 1 more not offered (D-203)", err)

    def squad_of(self, marine_default: str) -> dict:
        def follow(eid: str, name: str, other: str) -> dict:
            e = weapon_entry(eid, name, lo=0)
            e["constraints"].append({"id": f"{eid}-min", "type": "min", "field": "selections", "scope": "parent",
                                     "value": 0})
            e["modifiers"] = [{"field": f"{eid}-min", "type": "set", "value": 1, "conditions": [
                {"childId": other, "field": "selections", "scope": "u", "type": "atLeast", "value": 1}]}]
            return e
        squad = D170_ListBuilding.squad({"selectionEntries": [], "selectionEntryGroups": [
            slot_group("mg", "Weapon", weapon_entry("mb", "Bolters", lo=0), weapon_entry("mp", "Plasma", lo=0),
                       default=marine_default)]})
        sergeant = squad["selectionEntries"][0]
        sergeant["selectionEntries"] = []
        sergeant["selectionEntryGroups"] = [
            slot_group("sg", "Weapon", follow("sb", "Bolters", "mb"), follow("sp", "Plasma", "mp"), default="mb")]
        return squad

    def test_a_uniform_squad_takes_its_defaults(self):
        out, err = convert(self.squad_of("mb"))
        self.assertIn("list_building", out, err)
        self.assertEqual(slot_options(out, 0), [("Bolters", ["Bolters"])])
        self.assertEqual(slot_options(out, 1), [("Bolters", ["Bolters"])])
        self.assertIn("a uniform squad: every model takes the default, D-203", err)

    def test_a_uniform_squad_whose_follower_is_not_its_default_is_not_read(self):
        # the Marines' default is Plasma: the Sergeant's Bolters, its slot's default, would be required with Bolters,
        # which is then not offered; the Sergeant's Plasma, required with the Marines' Plasma, is not its default
        out, err = convert(self.squad_of("mp"))
        self.assertNotIn("list_building", out, err)

    def test_a_form_of_the_fifth_pass_leaves_an_earlier_read_unchanged(self):
        g = slot_group("wg", "Wargear", weapon_entry("f", "Fist", lo=0), weapon_entry("s", "Sword", lo=0), default="s")
        out, err = convert(hero(selectionEntryGroups=[g]))
        self.assertIn("list_building", out, err)
        self.assertNotIn("D-203", err)


# ---- M181d (D-203), group C: errors and squad rules ----

def d203c_model(mid: str, name: str, lo: int, hi: int, *entries: dict, **kw) -> dict:
    return {"id": mid, "name": name, "type": "model", "profiles": [profile(name, **STATS, Base="32mm")],
            "selectionEntries": list(entries),
            "constraints": [{"id": f"{mid}-min", "type": "min", "field": "selections", "scope": "parent", "value": lo},
                            {"id": f"{mid}-max", "type": "max", "field": "selections", "scope": "parent", "value": hi}],
            **kw}


def d203c_slot(gid: str, name: str, default: str, *entries: dict) -> dict:
    return {"id": gid, "name": name, "defaultSelectionEntryId": default, "selectionEntries": list(entries),
            "constraints": [{"type": "min", "field": "selections", "scope": "parent", "value": 1},
                            {"type": "max", "field": "selections", "scope": "parent", "value": 1}]}


def d203c_unit(*children: dict, groups=(), mods=()) -> dict:
    return unit("u", "Squad", costs=[{"typeId": PTS, "value": 100}], selectionEntries=list(children),
                selectionEntryGroups=list(groups), modifiers=list(mods))


def d203c_category_error(cat: str, at_least: int, text: str = "Max 1 swap in squad") -> dict:
    return {"field": "error", "type": "add", "value": text, "conditions": [
        {"childId": cat, "field": "selections", "scope": "u", "type": "atLeast", "value": at_least}]}


D203C_CATEGORY = {"id": "cat", "name": "Pistol replacement", "hidden": True}


class D203_ListBuilding(unittest.TestCase):
    """M181d (D-203): the fifth pass's forms of errors and squad-wide rules."""

    def lb(self, unit_: dict, *extra: dict) -> tuple[dict, str]:
        """The list building read, and only by the fifth pass: without it, none."""
        out, err = convert(unit_, *extra)
        self.assertIn("list_building", out, err)
        read = fb.ListReader.read

        def no_fifth(reader, *args):
            return None if reader.fifth_pass else read(reader, *args)
        fb.ListReader.read = no_fifth
        try:
            earlier, _ = convert(unit_, *extra)
        finally:
            fb.ListReader.read = read
        self.assertNotIn("list_building", earlier)
        return out["list_building"], err

    @staticmethod
    def sergeant_with_brackets() -> dict:
        """A Sergeant whose own Grenade launcher has an error of two size brackets: read by the fifth pass alone."""
        brackets = {"field": "error", "type": "add", "value": "Max 1 Grenade launcher per 3 models", "conditionGroups": [
            {"type": "or", "conditionGroups": [
                {"type": "and", "conditions": [
                    {"childId": "model", "field": "selections", "scope": "unit", "type": "lessThan", "value": 6},
                    {"childId": "gl", "field": "selections", "scope": "unit", "type": "greaterThan", "value": 1}]},
                {"type": "and", "conditions": [
                    {"childId": "model", "field": "selections", "scope": "unit", "type": "atLeast", "value": 6},
                    {"childId": "gl", "field": "selections", "scope": "unit", "type": "greaterThan", "value": 2}]}]}]}
        return d203c_model("m1", "Sergeant", 1, 1, weapon_entry("gl", "Grenade launcher"), modifiers=[brackets])

    def slot_options(self, lb: dict, model: str) -> list[str]:
        w = next(x for x in lb["wargear"] if x["model_type"] == model)
        return [o["name"] for s in w["slots"] for o in s["options"]]

    def shown_by_count(self, marines: int) -> tuple[dict, str]:
        def hidden_unless(eid: str, name: str, other: str) -> dict:
            e = weapon_entry(eid, name, lo=0)
            e["modifiers"] = [{"field": "hidden", "type": "set", "value": True, "conditions": [
                {"childId": other, "field": "selections", "scope": "u", "type": "lessThan", "value": 1}]}]
            return e
        marine = d203c_model("m2", "Marine", marines, 4, selectionEntryGroups=[d203c_slot(
            "g2", "Launcher", "a2", weapon_entry("a2", "Frag launcher", lo=0), weapon_entry("b2", "Krak launcher", lo=0))])
        sergeant = d203c_model("m1", "Sergeant", 1, 1, selectionEntryGroups=[d203c_slot(
            "g1", "Launcher", "a1", hidden_unless("a1", "Frag launcher", "a2"), hidden_unless("b1", "Krak launcher", "b2"),
            weapon_entry("c1", "Vengor", lo=0, pts=5))])
        return self.lb(d203c_unit(sergeant, marine))

    def test_an_option_hidden_by_another_models_count_keeps_one_model_with_it(self):
        lb, err = self.shown_by_count(4)
        self.assertEqual(self.slot_options(lb, "Sergeant"), ["Frag launcher", "Vengor"])
        self.assertEqual(self.slot_options(lb, "Marine"), ["Frag launcher", "Krak launcher"])
        self.assertIn({"weapons": ["Krak launcher"], "max": 3}, lb["unit_limits"])

    def test_an_option_hidden_by_a_model_type_of_no_fixed_number_is_not_offered(self):
        lb, err = self.shown_by_count(2)
        self.assertEqual(self.slot_options(lb, "Sergeant"), ["Vengor"])
        self.assertEqual(lb["unit_limits"], [])

    def test_an_error_counting_a_category_is_a_unit_limit_on_its_weapons(self):
        cat = {"categoryLinks": [{"id": "cl", "name": "Pistol replacement", "targetId": "cat", "primary": False}]}
        pistols = d203c_slot("g2", "Pistol", "hp", weapon_entry("hp", "Heavy pistol", lo=0),
                            weapon_entry("pp", "Plasma pistol", lo=0, **cat),
                            weapon_entry("ip", "Inferno pistol", lo=0, **cat))
        marine = d203c_model("m2", "Marine", 4, 9, selectionEntryGroups=[pistols],
                            modifiers=[d203c_category_error("cat", 2)])
        lb, err = self.lb(d203c_unit(d203c_model("m1", "Sergeant", 1, 1, weapon_entry("w0", "Sword")), marine),
                          D203C_CATEGORY)
        self.assertIn({"weapons": ["Inferno pistol", "Plasma pistol"], "max": 1}, lb["unit_limits"])

    def test_an_error_counting_a_category_another_entry_gives_by_name_is_not_read(self):
        cat = {"categoryLinks": [{"id": "cl", "name": "Pistol replacement", "targetId": "cat", "primary": False}]}
        pistols = d203c_slot("g2", "Pistol", "hp", weapon_entry("hp", "Heavy pistol", lo=0),
                            weapon_entry("pp", "Plasma pistol", lo=0, **cat))
        marine = d203c_model("m2", "Marine", 4, 9, selectionEntryGroups=[pistols],
                            modifiers=[d203c_category_error("cat", 2)])
        sergeant = d203c_model("m1", "Sergeant", 1, 1, weapon_entry("p0", "Plasma pistol"))
        out, err = convert(d203c_unit(sergeant, marine), D203C_CATEGORY)
        self.assertNotIn("list_building", out)

    def test_a_models_error_of_two_size_brackets_is_read_from_its_conditions(self):
        marine = d203c_model("m2", "Marine", 4, 5, weapon_entry("w1", "Boltgun"))
        lb, err = self.lb(d203c_unit(self.sergeant_with_brackets(), marine))
        self.assertEqual(lb["unit_limits"], [{"weapons": ["Grenade launcher"], "max": 2,
                                              "below_models": {"models": 6, "max": 1}}])

    def test_a_group_of_every_model_set_to_its_maximum_above_t_allows_t_or_the_maximum(self):
        gap = {"field": "g-min", "type": "set", "value": 10, "conditions": [
            {"childId": "model", "field": "selections", "scope": "parent", "type": "greaterThan", "value": 5}]}
        group = {"id": "g", "name": "Squad Loadout", "modifiers": [gap], "selectionEntries": [
            d203c_model("m1", "Sergeant", 0, 1, weapon_entry("w0", "Sword")),
            d203c_model("m2", "Marine", 0, 10, weapon_entry("w1", "Boltgun"))], "constraints": [
            {"id": "g-min", "type": "min", "field": "selections", "scope": "parent", "value": 5},
            {"id": "g-max", "type": "max", "field": "selections", "scope": "parent", "value": 10}]}
        lb, err = self.lb(d203c_unit(groups=[group]))
        self.assertIn({"model_types": ["Sergeant", "Marine"], "max": 10, "below_models": {"models": 10, "max": 5}},
                      lb["unit_limits"])

    def test_wargear_every_model_of_some_types_carries_is_counted_by_those_types(self):
        def shield() -> dict:
            g = gear("ss", "Storm shield", lo=1)
            g["constraints"].append({"type": "max", "field": "selections", "scope": "u", "value": 2})
            g["modifiers"] = [D170_ListBuilding.per_five("ss", (10, 1), text="Max 1 {this}s per 5 models")]
            return g
        lb, err = self.lb(d203c_unit(d203c_model("m1", "Shield Sergeant", 0, 1, weapon_entry("w0", "Sword"), shield()),
                                    d203c_model("m2", "Shield Marine", 0, 4, weapon_entry("w1", "Axe"), shield()),
                                    d203c_model("m3", "Marine", 5, 10, weapon_entry("gl", "Grenade launcher"),
                                               modifiers=self.sergeant_with_brackets()["modifiers"])))
        both = ["Shield Sergeant", "Shield Marine"]
        self.assertIn({"model_types": both, "max": 2}, lb["unit_limits"])
        self.assertIn({"model_types": both, "max": 0, "per_models": {"models": 5, "add": 1}}, lb["unit_limits"])

    @staticmethod
    def pools(fixed_z: bool) -> dict:
        """A Sergeant, 2 of X or Y (Y less one with an X), 1 of V or W and Z."""
        y = d203c_model("y", "Y", 2, 2, weapon_entry("w3", "Rifle"))
        y["modifierGroups"] = [{"type": "and", "conditions": [
            {"childId": "x", "field": "selections", "scope": "unit", "type": "atLeast", "value": 1}],
            "modifiers": [{"field": "y-min", "type": "decrement", "value": 1},
                          {"field": "y-max", "type": "decrement", "value": 1}]}]

        def group(gid: str, n: int, *models: dict) -> dict:
            return {"id": gid, "name": gid, "selectionEntries": list(models), "constraints": [
                {"type": "min", "field": "selections", "scope": "parent", "value": n},
                {"type": "max", "field": "selections", "scope": "parent", "value": n}]}
        return d203c_unit(D203_ListBuilding.sergeant_with_brackets(),
                         d203c_model("z", "Z", 1 if fixed_z else 0, 1, weapon_entry("w6", "Gun")),
                         groups=[group("P", 2, d203c_model("x", "X", 0, 1, weapon_entry("w2", "Melta")), y),
                                 group("R", 1, d203c_model("v", "V", 0, 1, weapon_entry("w4", "Missile")),
                                       d203c_model("w", "W", 0, 1, weapon_entry("w5", "Lascannon")))])

    def test_a_lowered_minimum_is_held_by_the_groups_maximums(self):
        lb, err = self.lb(self.pools(True))
        limits = [(set(l["model_types"]), l["max"]) for l in lb["unit_limits"] if "model_types" in l]
        self.assertIn(({"X", "Y"}, 2), limits)
        self.assertIn(({"V", "W"}, 1), limits)
        self.assertEqual(len(limits), len({(frozenset(m), n) for m, n in limits}))

    def test_a_unit_level_groups_minimum_the_composition_doesnt_hold_is_group_minimas(self):
        # Z of 0-1: a unit of the Sergeant, 2 of the pool and Z holds no V or W, against R's minimum of 1; a unit-level
        # group's minimum is group A's form (group_minima): the other model types at most the unit's size less 1
        cat = {"categoryLinks": [{"id": "cl", "name": "Pistol replacement", "targetId": "cat", "primary": False}]}
        u = d203c_unit(d203c_model("m1", "Sergeant", 1, 1, weapon_entry("w0", "Sword", **cat),
                                 modifiers=[d203c_category_error("cat", 2)]),
                      d203c_model("z", "Z", 0, 1, weapon_entry("w6", "Gun")),
                      groups=[{"id": "R", "name": "R", "selectionEntries": [
                          d203c_model("v", "V", 0, 1, weapon_entry("w4", "Missile")),
                          d203c_model("w", "W", 0, 1, weapon_entry("w5", "Lascannon"))], "constraints": [
                          {"type": "min", "field": "selections", "scope": "parent", "value": 1},
                          {"type": "max", "field": "selections", "scope": "parent", "value": 1}]}])
        out, err = convert(u, D203C_CATEGORY)
        self.assertIn("list_building", out, err)
        self.assertIn({"model_types": ["Sergeant", "Z"], "max": 2, "below_models": {"models": 3, "max": 1}},
                      out["list_building"]["unit_limits"])
        self.assertIn("its minimum of 1, the other model types at most the unit's size less 1 (D-203)", err)
        held = d203c_unit(*u["selectionEntries"][:1], d203c_model("z", "Z", 1, 1, weapon_entry("w6", "Gun")),
                         groups=u["selectionEntryGroups"])
        out, err = convert(held, D203C_CATEGORY)
        self.assertIn("list_building", out, err)

    def test_an_upgrade_only_a_crusade_entry_requires_is_skipped(self):
        honour = {"id": "bh", "name": "Archeotech Armament", "type": "upgrade",
                  "costs": [{"typeId": PTS, "value": 0}, {"typeId": "crusade-pts", "value": 1}]}
        crusade_type = {"id": "crusade-pts", "name": "Crusade Points", "defaultCostLimit": -1}
        upgrade = {"id": "aa", "name": "Archeotech Armament upgrade", "type": "upgrade", "constraints": [
            {"id": "aa-min", "type": "min", "field": "selections", "scope": "root-entry", "value": 0},
            {"type": "max", "field": "selections", "scope": "roster", "value": 1}], "modifiers": [
            {"field": "aa-min", "type": "set", "value": 1, "conditions": [
                {"childId": "bh", "field": "selections", "scope": "model-or-unit", "type": "atLeast", "value": 1}]},
            {"field": "category", "type": "add", "scope": "upgrade", "value": "bh-cat"},
            # hidden by more than the Crusade entry, so M185's crusade_gated (the fourth pass) can't read it
            {"field": "hidden", "type": "set", "value": True, "conditionGroups": [{"type": "or", "conditions": [
                {"childId": "bh", "field": "selections", "scope": "root-entry", "type": "lessThan", "value": 1},
                {"childId": "bh-cat", "field": "selections", "scope": "upgrade", "type": "notInstanceOf", "value": 1}
            ]}]}]}
        pistol = weapon_entry("w0", "Bolt pistol", selectionEntries=[upgrade])
        lb, err = self.lb(hero(pistol), honour, crusade_type)
        self.assertEqual(lb["wargear"][0]["fixed"], ["Bolt pistol"])

    def test_a_model_types_minimum_lowered_under_conditions_is_read_without_it(self):
        marine = d203c_model("m2", "Marine", 4, 9, weapon_entry("w1", "Boltgun"), modifiers=[
            {"field": "m2-min", "type": "set", "value": 3, "conditions": [
                {"childId": "m3", "field": "selections", "scope": "u", "type": "atLeast", "value": 1}]}])
        lb, err = self.lb(d203c_unit(d203c_model("m1", "Sergeant", 1, 1, weapon_entry("w0", "Sword")), marine,
                                    d203c_model("m3", "Gunner", 0, 1, weapon_entry("w2", "Plasma"))))
        self.assertIn("its minimum lowered to 3 under conditions; read without it (D-203)", err)

    def test_a_datasheet_an_earlier_pass_reads_never_reaches_the_fifth(self):
        out, err = convert(D170_ListBuilding.squad())
        self.assertIn("list_building", out, err)
        self.assertNotIn("D-203", err)


# ---- M181d (D-203), group D: points and roster limits ----
class D203_PointsAndRosterLimits(unittest.TestCase):
    """M181d (D-203): the forms read in the fifth pass, for a datasheet the first four passes can't read."""

    squad = staticmethod(D170_ListBuilding.squad)

    @staticmethod
    def crusade_variant() -> dict:
        return {"id": "anointed", "name": "Hero (Anointed)", "type": "model", "comment": "Crusade variant of Hero"}

    def test_a_modifier_that_needs_a_crusade_variant_in_the_army_never_applies(self):
        needs = {"childId": "anointed", "field": "selections", "scope": "roster", "type": "atLeast", "value": 1}
        mods = [{"field": "hero-copies", "type": "set", "value": 0, "conditions": [needs]},
                {"field": "error", "type": "add", "value": "Cannot have both", "conditions": [
                    needs, {**needs, "childId": "hero"}]}]
        out, err = convert(hero(weapon_entry("w1", "Sword"), modifiers=mods), self.crusade_variant())
        self.assertIn("list_building", out, err)
        self.assertEqual(out["list_building"]["max_copies"], {"default": 1, "incursion": 1})
        self.assertIn("needs the Crusade variant 'Hero (Anointed)' in the army; never applied (D-203)", err)
        # the same modifier on an entry that is no Crusade variant: not read
        other = {**self.crusade_variant(), "comment": ""}
        out, err = convert(hero(weapon_entry("w1", "Sword"), modifiers=mods), other)
        self.assertNotIn("list_building", out)

    def test_a_model_types_minimum_lowered_under_conditions_is_read_without_it(self):
        lower = {"field": "m2-min", "type": "set", "value": 3, "conditions": [
            {"childId": "w0", "field": "selections", "scope": "u", "type": "atLeast", "value": 1}]}
        squad = self.squad({"constraints": [
            {"id": "m2-min", "type": "min", "field": "selections", "scope": "parent", "value": 4},
            {"id": "m2-max", "type": "max", "field": "selections", "scope": "parent", "value": 9}],
            "modifiers": [lower]})
        out, err = convert(squad)
        self.assertIn("list_building", out, err)
        self.assertEqual([(m["name"], m["min"]) for m in out["model_types"]], [("Sergeant", 1), ("Marine", 4)])
        self.assertRegex(err, r"its minimum lowered (to \d+ )?under conditions; read without it \(D-203\)")

    def test_an_error_on_more_than_k_in_the_unit_is_a_unit_limit_of_k(self):
        error = {"field": "error", "type": "add", "value": "Max 2 {this} per 4 models", "conditions": [
            {"childId": "w2", "field": "selections", "scope": "u", "type": "greaterThan", "value": 2}]}
        flamer = weapon_entry("w2", "Hand flamer", lo=0, modifiers=[error])
        out, err = convert(self.squad({"selectionEntries": [weapon_entry("w1", "Boltgun"), flamer]}))
        self.assertIn("list_building", out, err)
        self.assertIn({"weapons": ["Hand flamer"], "max": 2}, out["list_building"]["unit_limits"])

    def test_a_model_types_own_points_are_a_slot_of_one_option_on_its_wargear(self):
        shield = {"selectionEntries": [weapon_entry("w1", "Boltgun"), gear("ss", "Storm shield", lo=1)],
                  "costs": [{"typeId": PTS, "value": 5}]}
        out, err = convert(self.squad(shield))
        self.assertIn("list_building", out, err)
        marine = out["list_building"]["wargear"][1]
        self.assertEqual(marine["slots"], [{"name": "Storm shield", "default": "Storm shield", "options": [
            {"name": "Storm shield", "weapons": [], "wargear": ["Storm shield"], "points": 5}]}])
        self.assertIn("5 points a model of its own, on its 'Storm shield': a slot of one option (D-203)", err)
        # with no non-weapon wargear to carry the points: not read
        out, err = convert(self.squad({"costs": [{"typeId": PTS, "value": 5}]}))
        self.assertNotIn("list_building", out)
        self.assertIn("points of its own without one piece of non-weapon wargear to carry them", err)

    def test_a_model_types_maximum_in_the_army_caps_the_units_copies(self):
        champion = {"id": "m3", "name": "Champion", "type": "model", "profiles": [profile("Champion", **STATS,
                                                                                         Base="32mm")],
                    "selectionEntries": [weapon_entry("w3", "Blade")],
                    "constraints": [{"type": "max", "field": "selections", "scope": "parent", "value": 1},
                                    {"type": "max", "field": "selections", "scope": "roster", "value": 1}]}
        squad = self.squad()
        squad["selectionEntries"].append(champion)
        out, err = convert(squad)
        self.assertIn("list_building", out, err)
        self.assertEqual(out["list_building"]["max_copies"], {"default": 1, "incursion": 1})
        self.assertIn("'Squad/Champion': at most 1 in the army; the unit's copies capped at 1 (D-203)", err)

    def test_a_points_modifier_on_a_group_changes_nothing(self):
        squad = self.squad()
        sergeant, marine = squad["selectionEntries"]
        extra = {"field": PTS, "type": "increment", "value": 20, "conditions": [
            {"childId": "u", "field": "selections", "scope": "roster", "type": "atLeast", "value": 2}]}
        squad["selectionEntries"] = [sergeant]
        squad["selectionEntryGroups"] = [{"id": "g", "name": "Marines", "selectionEntries": [marine],
                                          "modifiers": [extra]}]
        out, err = convert(squad)
        self.assertIn("list_building", out, err)
        self.assertEqual(out["list_building"]["points"], [{"min_models": 5, "points": 100},
                                                          {"min_models": 6, "points": 200}])
        self.assertIn("a points modifier on a group, which has no cost; changes nothing (D-203)", err)

    def test_a_model_type_whose_required_entry_is_not_offered_is_not_offered(self):
        gone = gear("cs", "Combat shield", lo=1)
        gone["modifiers"] = [{"field": "cs-max", "type": "set", "value": 0}]
        shield = {"id": "m3", "name": "Marine w/ shield", "type": "model",
                  "profiles": [profile("Marine w/ shield", **STATS, Base="32mm")],
                  "selectionEntries": [weapon_entry("w3", "Sword"), gone],
                  "constraints": [{"type": "max", "field": "selections", "scope": "parent", "value": 9}]}
        squad = self.squad()
        squad["selectionEntries"].append(shield)
        out, err = convert(squad)
        self.assertIn("list_building", out, err)
        self.assertIn({"model_type": "Marine w/ shield", "max": 0}, out["list_building"]["unit_limits"])
        self.assertIn("'Marine w/ shield' is not offered (D-203)", err)

    @staticmethod
    def pooled(*sets: tuple[int, list]) -> dict:
        """2-3 Headtakers (a group of two model types, 0-3 each) and 0-3 Wolves, 50 points; each (points, counts) a set
        on counts of the group ("hg") and the Wolves ("wolf")."""
        def model(mid: str, name: str) -> dict:
            return {"id": mid, "name": name, "type": "model", "profiles": [profile(name, **STATS, Base="32mm")],
                    "selectionEntries": [weapon_entry(f"w-{mid}", "Axe")],
                    "constraints": [{"type": "max", "field": "selections", "scope": "parent", "value": 3}]}
        group = {"id": "hg", "name": "2-3 Headtakers", "selectionEntries": [model("h1", "Headtaker"),
                                                                            model("h2", "Headtaker w/ shield")],
                 "constraints": [{"type": "min", "field": "selections", "scope": "parent", "value": 2},
                                 {"type": "max", "field": "selections", "scope": "parent", "value": 3}]}
        mods = [{"field": PTS, "type": "set", "value": pts, "conditionGroups": [{"type": "and", "conditions": [
            {"childId": child, "field": "selections", "scope": "u", "type": kind, "value": n}
            for child, kind, n in counts]}]} for pts, counts in sets]
        return unit("u", "Headtakers", costs=[{"typeId": PTS, "value": 50}], modifiers=mods,
                    selectionEntryGroups=[group], selectionEntries=[model("wolf", "Wolf")])

    def test_points_by_two_pools_counts_keep_one_price_per_unit_size(self):
        out, err = convert(self.pooled((80, [("hg", "atLeast", 3), ("wolf", "equalTo", 0)]),
                                       (70, [("hg", "equalTo", 2), ("wolf", "atLeast", 1)]),
                                       (120, [("hg", "atLeast", 3), ("wolf", "atLeast", 1)])))
        self.assertIn("list_building", out, err)
        lb = out["list_building"]
        # 2 Headtakers 50, 3 alone 80, 3 with Wolves 120; 2 with Wolves (70) not offered: 3 alone and 2 with a Wolf
        # are both 3 models, at two prices
        self.assertEqual(lb["points"], [{"min_models": 2, "points": 50}, {"min_models": 3, "points": 80},
                                        {"min_models": 5, "points": 120}])
        self.assertIn({"model_types": ["Headtaker", "Headtaker w/ shield"], "max": 3}, lb["unit_limits"])
        self.assertIn("so each unit size has one price (D-203)", err)
        # every unit the limits allow is one BSData allows, at BSData's price
        def cap(lim, n):
            return lim["below_models"]["max"] if "below_models" in lim and n < lim["below_models"]["models"] \
                else lim["max"] + (lim["per_models"]["add"] * (n // lim["per_models"]["models"])
                                   if "per_models" in lim else 0)
        allowed = []
        for h in range(0, 7):
            for w in range(0, 4):
                n = h + w
                if not 2 <= n <= 6 or any(cap(lim, n) < (w if lim.get("model_type") == "Wolf" else h)
                                          for lim in lb["unit_limits"]):
                    continue
                allowed.append((h, w))
                self.assertTrue(2 <= h <= 3, (h, w))
                price = 120 if h >= 3 and w >= 1 else 80 if h >= 3 else 70 if w >= 1 else 50
                self.assertEqual(fb.ours_at(lb["points"], n), price, (h, w))
        self.assertEqual(allowed, [(2, 0), (3, 0), (3, 2), (3, 3)])

    def test_points_by_the_count_of_a_units_only_model_type_are_brackets(self):
        marine = {"id": "m2", "name": "Marine", "type": "model", "profiles": [profile("Marine", **STATS, Base="32mm")],
                  "selectionEntries": [weapon_entry("w1", "Flail")],
                  "constraints": [{"type": "min", "field": "selections", "scope": "parent", "value": 3},
                                  {"type": "max", "field": "selections", "scope": "parent", "value": 10}]}
        bracket = {"field": PTS, "type": "set", "value": 140, "conditions": [
            {"childId": "m2", "field": "selections", "scope": "u", "type": "atLeast", "value": 4}]}
        out, err = convert(unit("u", "Flagellants", costs=[{"typeId": PTS, "value": 50}], modifiers=[bracket],
                                selectionEntries=[marine]))
        self.assertIn("list_building", out, err)
        self.assertEqual(out["list_building"]["points"], [{"min_models": 3, "points": 50},
                                                          {"min_models": 4, "points": 140}])
        self.assertEqual(out["list_building"]["unit_limits"], [])

    def test_points_by_counts_of_pools_that_dont_split_the_model_types_are_not_read(self):
        out, err = convert(self.pooled((80, [("h1", "atLeast", 3)])))
        self.assertNotIn("list_building", out)
        self.assertIn("pools that don't split the model types", err)

    def test_a_form_of_the_fifth_pass_leaves_an_earlier_read_unchanged(self):
        out, err = convert(hero(weapon_entry("w1", "Sword")))
        self.assertIn("list_building", out, err)
        self.assertNotIn("D-203", err)


# ---- M181d (D-203), group E: Chaos ----

class D203_SharedSurcharge(unittest.TestCase):
    """M181d (D-203): a copy surcharge counting a category several datasheets share (the four Soul Grinders)."""

    @staticmethod
    def grinder(gid: str, name: str, cat: str = "cat-sg", cat_name: str = "Soul Grinder") -> dict:
        surcharge = {"field": PTS, "type": "increment", "value": 15, "conditionGroups": [{
            "type": "and", "localConditionGroups": [{
                "field": "selections", "repeats": 1, "scope": "parent", "type": "atLeast", "value": 2,
                "conditions": [
                    {"childId": "any", "field": "selections", "scope": "self", "type": "before", "value": 1},
                    {"childId": cat, "childName": cat_name, "field": "selections", "scope": "self",
                     "type": "instanceOf", "value": 1}]}]}]}
        return {"id": gid, "name": name, "type": "model",
                "constraints": [{"id": f"{gid}-copies", "type": "max", "field": "selections", "scope": "force",
                                 "value": 3}],
                "costs": [{"typeId": PTS, "value": 180}], "modifiers": [surcharge],
                "categoryLinks": [{"id": f"{gid}-cl", "name": cat_name, "targetId": cat, "primary": False}],
                "profiles": [profile(name, **STATS, Base="100mm")], "selectionEntries": [weapon_entry("w1", "Claw")]}

    CATEGORY = {"categoryEntries": [{"id": "cat-sg", "name": "Soul Grinder"}]}

    def convert_with(self, unit_: dict, *others: dict) -> tuple[dict, str]:
        cats = [{"sharedSelectionEntries": [unit_, *others]}, self.CATEGORY]
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            out = fb.extract_entry(unit_, cats, fb.Index(cats))
        return out, err.getvalue()

    def test_a_surcharge_counting_a_shared_category_counts_its_keyword(self):
        out, err = self.convert_with(self.grinder("kh", "Khorne Grinder"), self.grinder("ng", "Nurgle Grinder"))
        self.assertIn("list_building", out, err)
        self.assertEqual(out["list_building"]["copy_surcharge"],
                         {"earlier_copies": 2, "points": 15, "keyword": "Soul Grinder"})
        self.assertIn("Soul Grinder", out["keywords"])

    def test_a_category_of_its_own_keeps_the_datasheets_count(self):
        # one holder: the third pass's form (D-200) reads it, without a keyword
        out, err = self.convert_with(self.grinder("kh", "Khorne Grinder"))
        self.assertIn("list_building", out, err)
        self.assertEqual(out["list_building"]["copy_surcharge"], {"earlier_copies": 2, "points": 15})

    def test_a_category_whose_name_another_category_has_is_refused(self):
        twin = {"categoryEntries": [{"id": "cat-sg", "name": "Soul Grinder"}, {"id": "cat-x", "name": "Soul Grinder"}]}
        other = self.grinder("ng", "Nurgle Grinder")
        other["categoryLinks"].append({"id": "x-cl", "name": "Soul Grinder", "targetId": "cat-x"})
        unit_ = self.grinder("kh", "Khorne Grinder")
        cats = [{"sharedSelectionEntries": [unit_, other]}, twin]
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            out = fb.extract_entry(unit_, cats, fb.Index(cats))
        self.assertNotIn("list_building", out)

    def test_the_cross_check_compares_a_surcharge_without_its_keyword(self):
        with tempfile.TemporaryDirectory() as t:
            root = Path(t)
            folder = root / "wh"
            folder.mkdir()
            (folder / "Datasheets.csv").write_text(
                "id|name|faction_id|source_id|legend|role|\n000000001|Grinder|CD|1||Vehicle|\n", encoding="utf-8")
            (folder / "Datasheets_models_cost.csv").write_text(
                "datasheet_id|line|description|cost|\n000000001|1|YOUR 1ST TO 2ND UNITS COST||\n"
                "000000001|2|1 model|180|\n000000001|3|YOUR 3RD+ UNIT COSTS||\n000000001|4|1 model|195|\n",
                encoding="utf-8")
            (root / "g.json").write_text(json.dumps({"list_building": {
                "points": [{"min_models": 1, "points": 180}],
                "copy_surcharge": {"earlier_copies": 2, "points": 15, "keyword": "Soul Grinder"}}}), encoding="utf-8")
            got = fb.points_crosscheck([{"path": "g.json", "name": "Grinder", "engine": {"list_building": True}}],
                                       root, folder)
        self.assertEqual((got["agree"], got["differ"]), (1, []))


class D203_WeightedGroupMaximum(unittest.TestCase):
    """M181d (D-203): a group's maximum decremented per selection of one of its model types (the Red Corsairs
    Raiders' alternate weapons, the power fist and meltagun Raider counting twice)."""

    @staticmethod
    def special(mid: str, name: str, *weapons: tuple[str, str]) -> dict:
        return {"id": mid, "name": name, "type": "model", "profiles": [profile(name, **STATS, Base="32mm")],
                "selectionEntries": [weapon_entry(w, n) for w, n in weapons],
                "constraints": [{"type": "max", "field": "selections", "scope": "parent", "value": 2}]}

    def squad(self, both_weapons=(("w3", "Meltagun"), ("w4", "Power fist"))) -> dict:
        decrement = {"field": "g1-max", "type": "decrement", "value": 1, "repeats": [
            {"childId": "m5", "field": "selections", "repeats": 1, "roundUp": False, "scope": "u", "value": 1}]}
        group = {"id": "g1", "name": "Alternate weapons", "modifiers": [decrement], "selectionEntries": [
            self.special("m3", "Marine w/ meltagun", ("w3", "Meltagun")),
            self.special("m4", "Marine w/ power fist", ("w4", "Power fist")),
            self.special("m5", "Marine w/ both", *both_weapons)],
            "constraints": [{"id": "g1-max", "type": "max", "field": "selections", "scope": "parent", "value": 3}]}
        return D170_ListBuilding.squad(unit_kw={"selectionEntryGroups": [group]})

    def test_a_group_maximum_weighted_per_model_type_is_a_limit_on_their_weapons(self):
        out, err = convert(self.squad())
        self.assertIn("list_building", out, err)
        self.assertIn({"weapons": ["Meltagun", "Power fist"], "max": 3}, out["list_building"]["unit_limits"])
        self.assertNotIn({"model_types": ["Marine w/ meltagun", "Marine w/ power fist", "Marine w/ both"], "max": 3},
                         out["list_building"]["unit_limits"])
        self.assertIn("weighted per model type", err)

    def test_no_weapons_that_count_each_model_type_its_weight_is_refused(self):
        # the model type counted twice carries one of the weapons: no weapons weigh it 2
        out, err = convert(self.squad(both_weapons=(("w3", "Meltagun"),)))
        self.assertNotIn("list_building", out)
        self.assertIn("with no weapons that count each model type its weight", err)



# ---- M201 (D-231): the Astra Militarum's infantry ----

class D231_ListBuilding(unittest.TestCase):
    """M201 (D-231): the sixth pass's forms, read only for a datasheet the first five passes can't read."""

    @staticmethod
    def size_cond(kind: str, value: int, scope: str = "unit") -> dict:
        return {"childId": "model", "field": "selections", "scope": scope, "type": kind, "value": value}

    def test_one_enhancement_per_character_is_the_army_lists_own_form(self):
        error = {"field": "error", "type": "add", "value": "Can only take 1 Enhancement per character.",
                 "conditions": [{"childId": "any", "field": fb.ENHANCEMENT_COST, "scope": "self", "type": "atLeast",
                                 "value": 2, "includeChildSelections": True}]}
        out, err = convert(hero(modifiers=[error]))
        self.assertIn("list_building", out, err)
        # another count of the Enhancements cost is a rule the list must still read: not dropped
        error["conditions"][0]["value"] = 3
        out, err = convert(hero(modifiers=[error]))
        self.assertNotIn("list_building", out)

    def test_a_model_types_maximum_scoped_to_the_unit_is_its_maximum(self):
        out, err = convert(self.kasrkin())
        self.assertIn("list_building", out, err)
        self.assertEqual([(m["name"], m["max"]) for m in out["model_types"]][2:], [("Gunner", 2), ("Melta", 2)])
        self.assertIn({"model_types": ["Gunner", "Melta"], "max": 3}, out["list_building"]["unit_limits"])
        # with a modifier of it, it is not read
        squad = self.kasrkin()
        squad["selectionEntryGroups"][0]["selectionEntries"][0]["modifiers"] = [
            {"field": "m3-max", "type": "set", "value": 1, "conditions": [self.size_cond("lessThan", 10)]}]
        out, err = convert(squad)
        self.assertNotIn("list_building", out)

    def kasrkin(self, **unit_kw) -> dict:
        """A Sergeant, 2-9 Troopers and up to 3 special weapon troopers, at most 2 of each type (scoped to the unit)."""
        gunners = []
        for mid, name in (("m3", "Gunner"), ("m4", "Melta")):
            g = d203_model(mid, name, 0, 2)
            g["constraints"] = [{"id": f"{mid}-max", "type": "max", "field": "selections", "scope": "u", "value": 2}]
            gunners.append(g)
        return d203_unit(d203_model("m1", "Sergeant", 1, 1), d203_model("m2", "Trooper", 2, 9),
                         groups=[d203_group("g-sp", "Specials", None, 3, *gunners)], **unit_kw)

    # -- sizes whose entries hold groups of model types --
    def grouped_sizes(self, *, raise_special: bool = True, bracket: int = 10) -> dict:
        special = d203_model("sp", "Gunner", 0, 1, weapon_entry("sp-w", "Flamer"))
        if raise_special:   # one more Gunner in the 20-model size, as an "ancestor" condition on the shared entry
            special["modifiers"] = [{"field": "sp-max", "type": "increment", "value": 1, "conditions": [
                {"childId": "s20", "field": "selections", "scope": "ancestor", "type": "instanceOf", "value": 1}]}]
        specials = {"id": "g-sp", "name": "Special weapons", "type": "selectionEntryGroup",
                    "selectionEntries": [special]}

        def size(sid: str, n: int) -> dict:
            troopers = d203_group(f"{sid}-t", f"{n - n // 10} Troopers", n - n // 10, n - n // 10,
                                  d203_model(f"{sid}-m", "Trooper", n - n // 10 - n // 10, n - n // 10),
                                  entryLinks=[{"id": f"{sid}-l", "name": "Special weapons", "targetId": "g-sp",
                                               "type": "selectionEntryGroup",
                                               "constraints": [{"id": f"{sid}-lmax", "type": "max",
                                                                "field": "selections", "scope": "parent",
                                                                "value": n // 10}]}])
            sergeants = d203_model(f"{sid}-s", "Sergeant", n // 10, n // 10)
            return {"id": sid, "name": f"{n} models", "type": "upgrade", "selectionEntries": [sergeants],
                    "selectionEntryGroups": [troopers]}
        ten, twenty = size("s10", 10), size("s20", 20)
        twenty["modifiers"] = [{"field": "hidden", "type": "set", "value": True, "conditions": [
            {"childId": sorted(fb.OTHER_FORCES)[0], "field": "selections", "scope": "force", "type": "instanceOf",
             "value": 1}]}]
        group = d203_group("g-size", "Unit Composition", 1, 1, ten, twenty)
        squad = d203_unit(groups=[group], pts=70)
        squad["modifiers"] = [{"field": PTS, "type": "set", "value": 145, "conditions": [
            self.size_cond("greaterThan", bracket, "u")]}]
        squad["entryLinks"] = [{"id": "wl", "name": "Warlord", "targetId": "warlord", "type": "selectionEntry"}]
        return squad, specials, {"id": "warlord", "name": "Warlord", "type": "upgrade"}

    def test_sizes_whose_entries_hold_groups_of_model_types(self):
        squad, specials, warlord = self.grouped_sizes()
        out, err = convert(squad, specials, warlord)
        self.assertIn("list_building", out, err)
        self.assertIn("its sizes ['10 models', '20 models'] read as one datasheet of 10-20 models (D-203)", err)
        self.assertEqual(out["composition"], {"min_models": 10, "max_models": 20})
        lb = out["list_building"]
        # the bracket from 11 models is the 20-model size's cost (below its minimum)
        self.assertEqual(lb["points"], [{"min_models": 10, "points": 70}, {"min_models": 20, "points": 145}])
        self.assertIn("the size bracket {'min_models': 11, 'points': 145} below its 20 models is its cost (D-231)", err)
        # every unit allowed is one of a size: 10 or 20 models, the 20's two Sergeants and its second Gunner
        units = fb.enumerate_units(out["model_types"], 10, 20, lb["unit_limits"])
        names = [m["name"] for m in out["model_types"]]
        got = sorted(tuple(sorted(zip(names, u))) for u in units)
        self.assertEqual(got, sorted([
            (("Gunner", 0), ("Sergeant", 1), ("Trooper", 9)), (("Gunner", 1), ("Sergeant", 1), ("Trooper", 8)),
            (("Gunner", 0), ("Sergeant", 2), ("Trooper", 18)), (("Gunner", 1), ("Sergeant", 2), ("Trooper", 17)),
            (("Gunner", 2), ("Sergeant", 2), ("Trooper", 16))]))

    def test_an_ancestor_condition_holds_only_in_its_own_size(self):
        squad, specials, warlord = self.grouped_sizes(raise_special=False)
        out, err = convert(squad, specials, warlord)
        self.assertIn("list_building", out, err)
        self.assertEqual(next(m["max"] for m in out["model_types"] if m["name"] == "Gunner"), 1)

    def test_the_grouped_form_leaves_d203s_sizes_as_they_were(self):
        sizes = D203_UnitLevelEntries().sizes()
        out, err = convert(sizes)
        self.assertIn("list_building", out, err)
        self.assertNotIn("D-231", err)
        self.assertIsNotNone(fb.size_entries(fb.Index([{"sharedSelectionEntries": [sizes]}]), sizes))

    def test_a_size_entry_hidden_other_than_by_another_game_mode_is_not_read(self):
        squad, specials, warlord = self.grouped_sizes()
        twenty = squad["selectionEntryGroups"][0]["selectionEntries"][1]
        twenty["modifiers"][0]["conditions"][0]["childId"] = "some-detachment"
        out, err = convert(squad, specials, warlord)
        self.assertNotIn("list_building", out)
        self.assertEqual(out["model_types"], [])

    def test_default_weapons_that_differ_between_sizes_are_the_wargears(self):
        squad, specials, warlord = self.grouped_sizes()
        # the 20-model size's Sergeant's pistol group names the 10-model size's entry as its default (BSData's copy)
        for sid, default in (("s10", "s10-p1"), ("s20", "s10-p1")):
            entry = next(e for e in squad["selectionEntryGroups"][0]["selectionEntries"] if e["id"] == sid)
            sergeant = entry["selectionEntries"][0]
            sergeant["selectionEntries"] = [weapon_entry(f"{sid}-sw", "Chainsword")]
            sergeant["selectionEntryGroups"] = [{
                "id": f"{sid}-pg", "name": "Pistol", "defaultSelectionEntryId": default,
                "constraints": [{"id": f"{sid}-pmin", "type": "min", "field": "selections", "scope": "parent",
                                 "value": 1},
                                {"id": f"{sid}-pmax", "type": "max", "field": "selections", "scope": "parent",
                                 "value": 1}],
                "selectionEntries": [weapon_entry(f"{sid}-p1", "Laspistol", lo=0),
                                     weapon_entry(f"{sid}-p2", "Bolt pistol", lo=0)]}]
        out, err = convert(squad, specials, warlord)
        self.assertIn("list_building", out, err)
        sergeant = next(m for m in out["model_types"] if m["name"] == "Sergeant")
        self.assertEqual(sorted(sergeant["default_weapons"]), ["Chainsword", "Laspistol"])
        self.assertIn("as its wargear's slots give them in every size (D-231)", err)

    # -- an optional upgrade of models taken together --
    def recon(self, team_kw: dict | None = None) -> dict:
        team = {"id": "team", "name": "Weapons Team", "type": "upgrade",
                "constraints": [{"id": "team-max", "type": "max", "field": "selections", "scope": "parent", "value": 1}],
                "selectionEntries": [d203_model("t1", "Trooper w/ Missile launcher", 1, 1),
                                     d203_model("t2", "Trooper w/ Laspistol", 1, 1)], **(team_kw or {})}
        needs_team = {"childId": "team", "field": "selections", "scope": "parent", "type": "atLeast", "value": 1}
        longlas = d203_model("m3", "Trooper w/ Long-las", 0, 2, weapon_entry("ll", "Long-las"))
        longlas["modifiers"] = [{"field": "m3-max", "type": "set", "value": 1, "conditions": [needs_team]},
                                {"field": "error", "type": "add", "value": "Not 2 long-las and a team",
                                 "conditionGroups": [{"type": "and", "conditions": [needs_team, {
                                     "childId": "m3", "field": "selections", "scope": "parent", "type": "atLeast",
                                     "value": 2}]}]}]
        troopers = d203_group("g9", "9 Troopers", 9, 9, d203_model("m2", "Trooper", 7, 9), longlas, team,
                              modifiers=[{"field": "g9-max", "type": "set", "value": 8, "conditions": [needs_team]},
                                         {"field": "g9-min", "type": "set", "value": 8, "conditions": [needs_team]}])
        return d203_unit(d203_model("m1", "Sergeant", 1, 1), groups=[troopers])

    def test_an_optional_upgrade_of_models_that_are_no_model_type_is_not_offered(self):
        out, err = convert(self.recon())
        self.assertIn("list_building", out, err)
        self.assertEqual([m["name"] for m in out["model_types"]], ["Sergeant", "Trooper", "Trooper w/ Long-las"])
        self.assertNotIn("Missile launcher", json.dumps(out["list_building"]))
        self.assertIn("an optional unit-level upgrade of models taken together (Trooper w/ Missile launcher and "
                      "Trooper w/ Laspistol), none of them a model type; not offered (D-231)", err)
        # with points it is not
        out, err = convert(self.recon({"costs": [{"typeId": PTS, "value": 10}]}))
        self.assertNotIn("list_building", out)

    # -- maxima by the unit's size --
    def test_a_model_types_maximum_set_to_0_below_n_models(self):
        sniper = d203_model("m3", "Trooper w/ Sniper", 0, 1)
        sniper["modifiers"] = [{"field": "m3-max", "type": "set", "value": 0,
                                "conditions": [self.size_cond("lessThan", 10)]}]
        out, err = convert(d203_unit(groups=[d203_group("g5", "5-10", None, 10, d203_model("m2", "Trooper", 5, 10),
                                                        sniper)]))
        self.assertIn("list_building", out, err)
        self.assertIn({"model_type": "Trooper w/ Sniper", "max": 1, "below_models": {"models": 10, "max": 0}},
                      out["list_building"]["unit_limits"])

    def test_unit_level_upgrades_taken_away_below_n_models_are_not_offered(self):
        mutt = gear("mutt", "Battlemutt", modifiers=[{"field": "mutt-max", "type": "set", "value": 0,
                                                      "conditions": [self.size_cond("lessThan", 10)]}])
        out, err = convert(d203_unit(groups=[d203_group("g5", "5-10", None, 10, d203_model("m2", "Trooper", 5, 10)),
                                             d203_group("g-w", "Wargear Options", None, None, mutt)]))
        self.assertIn("list_building", out, err)
        self.assertNotIn("Battlemutt", json.dumps(out["list_building"]))
        # one that raises its maximum is not
        mutt["modifiers"][0]["value"] = 2
        out, err = convert(d203_unit(groups=[d203_group("g5", "5-10", None, 10, d203_model("m2", "Trooper", 5, 10)),
                                             d203_group("g-w", "Wargear Options", None, None, mutt)]))
        self.assertNotIn("list_building", out)

    def scions(self, group_mod: dict | None, weapon_mod: dict | None) -> dict:
        flamer = weapon_entry("fl", "Flamer")
        flamer["constraints"] = flamer.get("constraints", []) + [
            {"id": "fl-umax", "type": "max", "field": "selections", "scope": "unit", "value": 1}]
        if weapon_mod:
            flamer["modifiers"] = [weapon_mod]
        specials = d203_group("g-sp", "Special weapons", None, 2, d203_model("m3", "Scion w/ Flamer", 0, 2, flamer),
                              d203_model("m4", "Scion w/ Melta", 0, 2, weapon_entry("me", "Meltagun")),
                              modifiers=[group_mod] if group_mod else [])
        body = d203_group("g4", "4-9 Scions", 4, 9, d203_model("m2", "Scion", 0, 9), selectionEntryGroups=[specials])
        return d203_unit(d203_model("m1", "Tempestor", 1, 1), groups=[body])

    def test_a_groups_maximum_and_a_weapons_unit_maximum_raised_at_n_models(self):
        group_mod = {"field": "g-sp-max", "type": "set", "value": 4, "conditions": [self.size_cond("atLeast", 10)]}
        weapon_mod = {"field": "fl-umax", "type": "increment", "value": 1,
                      "conditions": [self.size_cond("equalTo", 10)]}
        out, err = convert(self.scions(group_mod, weapon_mod))
        self.assertIn("list_building", out, err)
        limits = out["list_building"]["unit_limits"]
        self.assertIn({"model_types": ["Scion w/ Flamer", "Scion w/ Melta"], "max": 4,
                       "below_models": {"models": 10, "max": 2}}, limits)
        self.assertIn({"weapons": ["Flamer"], "max": 2, "below_models": {"models": 10, "max": 1}}, limits)
        # "equal to" a count below the composition's maximum is not "from" it: not read
        weapon_mod["conditions"] = [self.size_cond("equalTo", 9)]
        out, err = convert(self.scions(group_mod, weapon_mod))
        self.assertNotIn("list_building", out)
        # a group's maximum lowered is not read either
        out, err = convert(self.scions(dict(group_mod, value=1), None))
        self.assertNotIn("list_building", out)

    def test_a_condition_that_the_force_is_not_another_game_modes_holds(self):
        incursion = {"field": "u-copies", "type": "set", "value": 2, "conditionGroups": [{"type": "and", "conditions": [
            {"childId": fb.INCURSION, "field": "selections", "scope": "roster", "type": "atLeast", "value": 1},
            {"childId": sorted(fb.OTHER_FORCES)[0], "field": "selections", "scope": "force", "type": "notInstanceOf",
             "value": 1}]}]}
        copies = {"id": "u-copies", "type": "max", "field": "selections", "scope": "force", "value": 3}
        # the sixth pass reads it only for a datasheet the first five can't read: Gunners scoped to the unit
        out, err = convert(self.kasrkin(constraints=[copies], modifiers=[incursion]))
        self.assertIn("list_building", out, err)
        self.assertEqual(out["list_building"]["max_copies"], {"default": 3, "incursion": 2})
        self.assertIn("always hold in matched play (D-231)", err)

    def test_a_form_of_the_sixth_pass_leaves_an_earlier_read_unchanged(self):
        out, err = convert(d203_unit(d203_model("m1", "Sergeant", 1, 1), d203_model("m2", "Trooper", 4, 4)))
        self.assertIn("list_building", out, err)
        self.assertNotIn("D-231", err)

if __name__ == "__main__":
    sys.exit(0 if unittest.main(exit=False, verbosity=1).result.wasSuccessful() else 1)
