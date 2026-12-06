#!/usr/bin/env python3
"""M103 (D-105): unit tests for tools/fetch_bsdata.py's ability name modifiers and hidden conditions; M107 (D-109):
the bodyguard lists read from BSData's Leading / Supporting associations; M115 (D-117): hull footprints (17.02);
M135 (D-137): --all's lister, its failure capture and its folders.

Synthetic BSData nodes only (no download, no cache), so CTest can run it anywhere Python 3 is found:
    python tools/test_fetch_bsdata.py
"""
from __future__ import annotations

import contextlib
import importlib.util
import io
import json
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


if __name__ == "__main__":
    sys.exit(0 if unittest.main(exit=False, verbosity=1).result.wasSuccessful() else 1)
