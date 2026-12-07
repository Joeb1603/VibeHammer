#!/usr/bin/env python3
"""M103 (D-105): unit tests for tools/fetch_bsdata.py's ability name modifiers and hidden conditions; M107 (D-109):
the bodyguard lists read from BSData's Leading / Supporting associations; M115 (D-117): hull footprints (17.02);
M135 (D-137): --all's lister, its failure capture and its folders; M136 (D-138): the datasheet gaps (bases, profiles,
characteristic modifiers, Hunter profiles, weapon names, entry abilities, list_building's new shapes, the cross-check);
M137 (D-139): the roster data (detachments, enhancements, the Warlord rules, the pairings a detachment changes, allies
and their caps, transport capacities) and its cross-check's readers.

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
        inner = {"id": "inner", "name": "Replace", "defaultSelectionEntryId": "nowhere", "constraints": [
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


if __name__ == "__main__":
    sys.exit(0 if unittest.main(exit=False, verbosity=1).result.wasSuccessful() else 1)
