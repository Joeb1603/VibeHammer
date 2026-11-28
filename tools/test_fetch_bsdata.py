#!/usr/bin/env python3
"""M103 (D-105): unit tests for tools/fetch_bsdata.py's ability name modifiers and hidden conditions.

Synthetic BSData nodes only (no download, no cache), so CTest can run it anywhere Python 3 is found:
    python tools/test_fetch_bsdata.py
"""
from __future__ import annotations

import contextlib
import importlib.util
import io
import sys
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


if __name__ == "__main__":
    sys.exit(0 if unittest.main(exit=False, verbosity=1).result.wasSuccessful() else 1)
