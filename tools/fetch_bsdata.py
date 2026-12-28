#!/usr/bin/env python3
"""Pull a unit datasheet from the BSData wh40k-11e repo (the data New Recruit uses)
and convert it into the engine's unit JSON format.

Usage:
    python tools/fetch_bsdata.py "<catalogue file>" "<unit name>" <out.json> [--ref <git sha>] [--fetched <YYYY-MM-DD>]
    python tools/fetch_bsdata.py --all [--checker <wh40k_datasheet_check>]      (M135, D-137: every catalogue)
    python tools/fetch_bsdata.py --swap <dir> [--checker <wh40k_datasheet_check>]   (M143, D-145: a new catalogue set)
    python tools/fetch_bsdata.py --drift <Wahapedia export dir>                     (M143, D-145: the drift report)

Examples:
    python tools/fetch_bsdata.py "Imperium - Space Marines.json" "Intercessor Squad" data/units/imperium_space_marines/intercessor_squad.json
    python tools/fetch_bsdata.py "Tyranids.json" "Termagants" data/units/tyranids/termagants.json
    python tools/fetch_bsdata.py "Chaos - Chaos Space Marines.json" "Havocs" data/units/chaos_chaos_space_marines/havocs.json

What it reads (D-070): composition from the model types and the groups holding them (champions
counted, single models 1/1); wargear at any depth, skipping the Crusade, Weapon Modifications,
Enhancements and Crusade Relic Upgrades subtrees; weapon profiles behind infoLinks; each profile's
own ranged/melee type; default weapons from min-1 entries and required groups' defaults; round and
"AxBmm" oval bases (null with a warning for anything else); "Hunter: ..." profiles marked with a
"condition"; and characteristic modifiers that depend only on the unit's or model's own identity.

D-105 (M103): an ability's name modifiers ("Deadly Demise" + "D6", "Scouts" + '8"') are applied, and an ability
hidden for the datasheet as fetched (no attached unit, no detachment, its own selections only; e.g. the
Genestealers' Stealth without Chameleonic) is left out. A condition that needs more than the datasheet is reported.

D-109 (M107): a leader's or support's "bodyguards" (after "abilities"): the datasheets its "Leading" / "Supporting"
association can lead (19.01), evaluated with no detachment chosen; omitted when empty.

D-079 adds a "list_building" block after "weapons": points by unit size, the copy surcharge, the copy
limits (default and at Incursion), each model type's fixed weapons, wargear slots (min 1 / max 1
groups, nested ones flattened into composite options) with option points, and the limits per model
and per unit that BSData scopes to the model, the unit, the force or the roster. Limits scoped to
other datasheets, other game modes and the non-weapon subtrees (Mark of Chaos, icons, Warlord, ...)
are dropped. Anything else in scope is warned about, and the datasheet then gets no list_building.
--fetched keeps a file's existing "fetched" date when it is regenerated.

D-137 (M135): --all converts every datasheet every catalogue offers (its root entries and those of the catalogues it
imports root entries from; "[Legends]" and unconditionally hidden entries excluded), each once, into
data/units/<catalogue>/<datasheet>.json in the folder of the catalogue that defines it, read with that catalogue's
links resolved by id; it lists each catalogue's offer in data/catalogues/<catalogue>.json and, with --checker, writes
the coverage report docs/dev/coverage/datasheets.md and .json with the engine's verdict on every file. A datasheet whose
conversion fails is reported and the run goes on.

M137 (D-139): each faction catalogue's file also holds its roster data (25.03, 25.04, 19.01): "detachments" (DP,
force dispositions, rules, tags, the must/cannot-include restrictions, the pairings they change), "enhancements"
(points, detachments, Upgrade, maximum, the bearer's restrictions, the pairings they add), "warlord" (the datasheets that
must or cannot be the Warlord), "allies" and "category_limits" (the caps per battle size); a datasheet with BSData's
Transport profile gets M111's "transport" block (18.01), or "transport_text" where the block can't hold it; --all also
writes docs/dev/coverage/roster_data.md and .json, cross-checked against docs/gdmissions/ and docs/wahapedia/ (read,
never copied).

M143 (D-145): --swap <dir> moves data/bsdata/ to the set in <dir> (source.json and catalogues/): every datasheet or
catalogue file an older file names (JSON under data/ and tests/data/ outside the generated folders), with a frozen
catalogue's own datasheets, is copied to data/frozen/<old commit>/ and the older files are rewritten to name the copies;
everything --all writes is regenerated; with --checker the stock lists are checked on the new data (reported, not
changed); the change list goes to docs/dev/data_changes/<date>_<commit>.md and .json. --drift <dir> writes
docs/dev/coverage/drift.md and .json: what changed between docs/wahapedia/ and the Wahapedia export in <dir>.

Catalogues are read from data/bsdata/catalogues/ (committed: BSData's repos are gone since 2026-11-12); data/bsdata/source.json names the BSData
commit they are, and --ref must match it. The output records the
exact commit it came from, so re-running with --ref <sha> reproduces it.
"""
from __future__ import annotations

import argparse
import contextlib
import copy
import datetime as dt
import difflib
import io
import itertools
import json
import re
import subprocess
import sys
import tempfile
import unicodedata
import urllib.parse
import urllib.request
from pathlib import Path

REPO = "BSData/wh40k-11e"
GAME_SYSTEM = "Warhammer 40,000.json"
ROOT = Path(__file__).resolve().parent.parent
BSDATA = ROOT / "data" / "bsdata"            # committed: the only copy we can rely on (GW copyright)
CATALOGUES = BSDATA / "catalogues"           # one BSData commit's catalogue files, as BSData names them
SOURCE = BSDATA / "source.json"              # which commit CATALOGUES holds, and where it came from


def http_get(url: str) -> bytes:
    req = urllib.request.Request(url, headers={"User-Agent": "vibehammer-fetch"})
    with urllib.request.urlopen(req, timeout=60) as r:
        return r.read()


def resolve_ref(ref: str | None) -> str:
    if ref:
        return ref
    data = json.loads(http_get(f"https://api.github.com/repos/{REPO}/commits/main"))
    return data["sha"]


def local_commit() -> str | None:
    """The BSData commit data/bsdata/catalogues/ holds, or None when there is none yet."""
    if not SOURCE.exists():
        return None
    return json.loads(SOURCE.read_text(encoding="utf-8"))["commit"]


def load_catalogue(name: str, sha: str) -> dict:
    held = local_commit()
    if held is not None and held != sha:
        raise SystemExit(f"data/bsdata/ holds BSData commit {held[:10]}, not {sha[:10]}: "
                         "replace data/bsdata/catalogues/ and source.json with that commit first")
    path = CATALOGUES / name
    if not path.exists():
        path.parent.mkdir(parents=True, exist_ok=True)
        url = f"https://raw.githubusercontent.com/{REPO}/{sha}/{urllib.parse.quote(name)}"
        print(f"downloading {name} @ {sha[:10]}", file=sys.stderr)
        path.write_bytes(http_get(url))
        if held is None:
            SOURCE.write_text(json.dumps({"repo": f"https://github.com/{REPO}", "commit": sha}, indent=2) + "\n",
                              encoding="utf-8")
    doc = json.loads(path.read_text(encoding="utf-8"))
    return doc.get("catalogue") or doc.get("gameSystem") or doc


class Index:
    def __init__(self, cats: list[dict]):
        self.by_id: dict[str, dict] = {}
        self.gainable: dict[str, set[str]] = {}   # M137: gainable_categories' cache
        # M201 (D-231): the game system's own rules (the core and weapon abilities: a catalogue has a gameSystemId, the
        # game system none), told apart from a catalogue's shared rules (Bondsman).
        self.game_system_rules: set[str] = set()
        for c in cats:
            self._walk(c)
            if "gameSystemId" not in c:
                self.game_system_rules |= {r.get("id") for r in c.get("sharedRules", []) or []}

    def _walk(self, o):
        if isinstance(o, dict):
            if "id" in o:
                self.by_id.setdefault(o["id"], o)
            for v in o.values():
                self._walk(v)
        elif isinstance(o, list):
            for v in o:
                self._walk(v)

    def entries_in(self, group: str) -> set[str]:
        """M166 (D-172): the ids of the entries a group of that name holds ("Detachment": an army's detachment choices;
        "Battle Traits": Crusade's)."""
        cache = self.__dict__.setdefault("_entries_in", {})
        if group not in cache:
            ids: set[str] = set()

            def under(o: dict) -> None:   # the group's entries, its subgroups' too
                for k in ("selectionEntries", "entryLinks", "selectionEntryGroups"):
                    for e in o.get(k, []):
                        if k != "selectionEntryGroups":
                            ids.add(e.get("id"))
                            if e.get("targetId"):
                                ids.add(e["targetId"])
                        else:
                            under(e)
            for o in self.by_id.values():
                if isinstance(o, dict) and o.get("name") == group:
                    under(o)
            cache[group] = ids
        return cache[group]

    def detachment_entries(self) -> set[str]:
        return self.entries_in("Detachment")

    def crusade_entries(self) -> set[str]:
        """M185 (D-211): the ids of Crusade's entries (another game mode, never in a matched-play army): those in a
        group named "Crusade" (the shared group every datasheet links: its Battle Scars) and every entry with a cost of
        a Crusade cost type other than 0 (Codex Crusade Relics, Codex Battle Scars)."""
        cache = self.__dict__.setdefault("_crusade", None)
        if cache is None:
            kinds = {o["id"] for o in self.by_id.values() if isinstance(o, dict) and "defaultCostLimit" in o
                     and str(o.get("name", "")).startswith("Crusade")}
            cache: set[str] = set()
            seen: set[str] = set()

            def under(o: dict) -> None:   # the group's entries at any depth, through its links
                for k in ("selectionEntries", "entryLinks", "selectionEntryGroups"):
                    for e in o.get(k, []) or []:
                        if e.get("id") in seen:
                            continue
                        seen.add(e.get("id"))
                        cache.add(e.get("id"))
                        under(e)
                        target = self.by_id.get(e.get("targetId"))
                        if target is not None and target.get("id") not in seen:
                            seen.add(target["id"])
                            cache.add(target["id"])
                            under(target)
            for o in list(self.by_id.values()):
                if isinstance(o, dict) and o.get("name") == "Crusade" and "type" not in o:
                    under(o)   # the "Crusade" selection entry groups (no "type": a group)
            for o in self.by_id.values():
                if isinstance(o, dict) and o.get("type") in ("upgrade", "model", "unit") and o.get("id") and any(
                        c.get("typeId") in kinds and float(c.get("value", 0)) != 0 for c in o.get("costs", [])):
                    cache.add(o["id"])
            self.__dict__["_crusade"] = cache
        return cache

    def category_holders(self, category_id: str) -> set[str]:
        """M181c (D-200): the ids of the top-level datasheets (units and models) of the catalogues read that hold a
        category."""
        cache = self.__dict__.setdefault("_holders", None)
        if cache is None:
            cache = self.__dict__["_holders"] = {}
            for o in self.by_id.values():
                if isinstance(o, dict) and o.get("type") in ("unit", "model") and o.get("id"):
                    for cl in o.get("categoryLinks", []):
                        cache.setdefault(cl.get("targetId"), set()).add(o["id"])
        return cache.get(category_id, set())

    def linked_categories(self) -> set[str]:
        """M181d (D-203): the ids of the categories any entry links to."""
        cache = self.__dict__.setdefault("_linked_cats", None)
        if cache is None:
            cache = self.__dict__["_linked_cats"] = set()
            for o in self.by_id.values():
                if isinstance(o, dict):
                    cache.update(l.get("targetId") for l in o.get("categoryLinks", []) if l.get("targetId"))
        return cache

    def deref(self, node: dict) -> dict:
        """Follow an entryLink/infoLink to its target, keeping the link's constraints."""
        if "targetId" not in node:
            return node
        tgt = self.by_id.get(node["targetId"])
        if tgt is None:
            return node
        merged = dict(tgt)
        merged["constraints"] = node.get("constraints", []) + tgt.get("constraints", [])
        own = [p for p in node.get("profiles", []) if p.get("typeName") == "Unit"]
        if own:
            # M172 (D-179): a link's own Unit profile too (the Wolf Guard Headtakers' Hunting Wolves: the model type's
            # profile is on the link, not on the shared model entry); a link's other profiles stay unread, as before
            merged["profiles"] = tgt.get("profiles", []) + own
        merged["_link_id"] = node.get("id")
        return merged


def constraint(node: dict, kind: str, scope: str = "parent") -> int | None:
    for c in node.get("constraints", []):
        if c.get("type") == kind and c.get("field") == "selections" and c.get("scope") == scope:
            return int(float(c["value"]))
    return None


def children(idx: Index, node: dict, key: str) -> list[dict]:
    out = list(node.get(key, []))
    if key == "selectionEntries":
        out += [idx.deref(l) for l in node.get("entryLinks", [])]
    return [idx.deref(c) for c in out]


class ModContext:
    """M136 (D-138): what a characteristic modifier's conditions may read for the datasheet as fetched: the unit's own
    ancestry (root-entry), the entries it can select (their counts depend on the loadout: unknown), and the index."""

    def __init__(self, idx: "Index", unit: dict):
        self.idx = idx
        self.unit_ancestry = ancestry_of(unit)
        self.selectable: set[str] = set()
        self._walk(unit, 0)

    def _walk(self, node: dict, depth: int) -> None:
        for k in kids(self.idx, node):   # D-070's skipped subtrees (Crusade, Weapon Modifications, ...) left out
            for key in ("id", "_link_id"):
                if k.get(key):
                    self.selectable.add(k[key])
            if depth < 32:
                self._walk(k, depth + 1)


BATTLE_SIZES = {"d62d-db22-4893-4bc0", "baf8-997f-e323-a090", "4204-82d0-908c-a62a"}  # Incursion, Strike Force, Onslaught


def char_condition(c: dict, ancestry: set[str], ctx: ModContext | None) -> bool | None:
    """M136 (D-138): one condition of a characteristic modifier, or None when it can't be known for the datasheet as
    fetched (a count of the loadout's own selections, a battle size, another datasheet in the army)."""
    kind, scope, field, child = c.get("type"), c.get("scope"), c.get("field"), c.get("childId")
    if child in OTHER_FORCES and kind in ("instanceOf", "notInstanceOf"):
        return kind == "notInstanceOf"   # D-079: Boarding Actions and Crusade forces are other game modes
    if kind in ("instanceOf", "notInstanceOf"):
        if scope == "ancestor":
            hit = child in ancestry
        elif scope in ("root-entry", "unit") and ctx is not None:
            hit = child in ctx.unit_ancestry
        else:
            return None
        return hit if kind == "instanceOf" else not hit
    if ctx is None or kind not in COMPARISONS:
        return None
    if field == "associations":
        return COMPARISONS[kind](0, float(c.get("value", 0)))   # D-105: no unit is attached to a datasheet
    if field != "selections" or child in ctx.selectable or child in BATTLE_SIZES:
        return None
    node = ctx.idx.by_id.get(child)
    if not isinstance(node, dict) or is_datasheet(node) or not (
            node.get("type") == "upgrade" or "selectionEntries" in node or "entryLinks" in node):
        return None   # a model count, a category, another datasheet: not known
    return COMPARISONS[kind](0, float(c.get("value", 0)))   # Crusade upgrades, detachments, enhancements: none taken


def char_group(conds: list[dict], groups: list[dict], how: str, ancestry: set[str], ctx: ModContext | None) -> bool | None:
    vals = [char_condition(c, ancestry, ctx) for c in conds]
    vals += [char_group(g.get("conditions", []), g.get("conditionGroups", []), g.get("type", "and"), ancestry, ctx)
             for g in groups]
    if how == "or":
        return True if any(v is True for v in vals) else (None if any(v is None for v in vals) else False)
    return False if any(v is False for v in vals) else (None if any(v is None for v in vals) else True)


_NUMBER_TEXT = re.compile(r'^(-?\d+)(["+]?)$')


def modified_text(text: str, m: dict) -> str | None:
    """M136 (D-138): a characteristic's text after a set, increment, decrement or append; None when it can't be done."""
    kind, value = m.get("type"), m.get("value")
    if kind == "set":
        return "" if value is None else str(value)  # BSData leaves out an empty value: the text is cleared
    if kind in ("increment", "decrement"):
        n = _NUMBER_TEXT.match(text.strip())
        if n is None or value is None:
            return None
        step = int(float(value)) * (1 if kind == "increment" else -1)
        return f"{int(n.group(1)) + step}{n.group(2)}"
    if kind == "append":
        base = text.strip()
        return str(value) if base in ("", "-") else f"{base}{m.get('join', '')}{value}"
    return None


def apply_modifiers(profile: dict, ancestry: set[str], where: str, ctx: ModContext | None = None) -> dict:
    """D-070: BSData changes some characteristics with modifiers, e.g. "set A to 5 when an ancestor
    is a HAVOCS unit" on the shared Astartes chainsword profile. M136 (D-138): a set, increment, decrement or append
    whose conditions are known for the datasheet as fetched (char_condition) is applied; any other modifier of a
    characteristic is reported and left out."""
    mods = profile.get("modifiers", [])
    by_type = {c.get("typeId"): c.get("name") for c in profile.get("characteristics", [])}
    if not any(m.get("field") in by_type for m in mods):
        return profile
    out = dict(profile)
    out["characteristics"] = [dict(c) for c in profile.get("characteristics", [])]
    for m in mods:
        field = m.get("field")
        if field not in by_type:
            continue  # e.g. "hidden": not a characteristic
        hit = None if m.get("repeats") or m.get("type") not in ("set", "increment", "decrement", "append") else \
            char_group(m.get("conditions", []), m.get("conditionGroups", []), "and", ancestry, ctx)
        if hit is None:
            print(f"warning: {where}: profile '{profile.get('name')}': '{m.get('type')}' modifier of "
                  f"{by_type[field]} not applied (its conditions depend on more than the datasheet as fetched)",
                  file=sys.stderr)
            continue
        if hit:
            for c in out["characteristics"]:
                if c.get("typeId") == field:
                    new = modified_text(c.get("$text", ""), m)
                    if new is None:
                        print(f"warning: {where}: profile '{profile.get('name')}': '{m.get('type')}' modifier of "
                              f"{by_type[field]} not applied to '{c.get('$text', '')}'", file=sys.stderr)
                    else:
                        c["$text"] = new
    return out


def chars(profile: dict) -> dict[str, str]:
    return {c["name"]: c.get("$text", "").strip() for c in profile.get("characteristics", [])}


def num(v: str, suffix: str = "") -> int | str | None:
    v = v.strip().replace('"', "").replace("+", "") if suffix else v.strip()
    if v in ("", "-"):
        return None
    try:
        return int(v)
    except ValueError:
        return v  # random values such as "D3" or "D6+1"


# D-070: "32mm" / "28.5mm" are round; "120x92mm" is an oval, length x width (the larger number is
# the length). Anything else ("Hull", "~40mm", "32mm Flying", "Unique", "-") can't be read: None.
_ROUND_BASE = re.compile(r"^(\d+(?:\.\d+)?)\s*mm$")
_OVAL_BASE = re.compile(r"^(\d+(?:\.\d+)?)\s*x\s*(\d+(?:\.\d+)?)\s*mm$")


def _mm(v: str) -> int | float:
    f = float(v)
    return int(f) if f.is_integer() else f


# M115 (D-117): 17.02: a model without a base (BSData's "Hull") plays on a footprint of our own measuring, from this
# table (a model profile's name to its hull's length and width in mm), as an oval of those sizes marked "hull". A "Hull"
# the table doesn't list stays null (the loader refuses it).
HULL_FOOTPRINTS = Path(__file__).resolve().parent / "hull_footprints.json"
_hull_footprints: dict | None = None


def footprint_table(doc: dict) -> dict:
    """M136 (D-138): a table's footprints by model profile name: its "footprints" (name -> sizes) and its "kits" (one
    researched footprint shared by every profile of the same model kit, with its source)."""
    out = dict(doc.get("footprints", {}))
    for kit in doc.get("kits", []):
        for name in kit["profiles"]:
            out[name] = {"length_mm": kit["length_mm"], "width_mm": kit["width_mm"]}
    return out


def hull_footprints() -> dict:
    global _hull_footprints
    if _hull_footprints is None:
        _hull_footprints = footprint_table(json.loads(HULL_FOOTPRINTS.read_text(encoding="utf-8")))
    return _hull_footprints


# M144 (D-146): corrections over BSData. BSData stays the source of data/; a correction overrides one entry, keyed by
# its BSData id, with the value BSData has (`expect`) and its sources. One whose `expect` BSData no longer has (a later
# catalogue set) is stale: not applied, and reported. Datasheet corrections are applied to the catalogue tree as it is
# loaded (CatalogueSet), so every reader sees them; enhancement corrections where an enhancement's record is read.
CORRECTIONS = Path(__file__).resolve().parent / "bsdata_corrections.json"
CORRECTION_KINDS = ("weapon_keywords", "drop_model", "enhancement_points", "enhancement_upgrade",
                    "enhancement_bearer",   # M152 (D-154): an enhancement's bearer (the file's expression form)
                    "datasheet_keywords", "hidden_for_catalogues",   # M157 (D-163): keywords, a link's catalogues
                    "add_model_types",   # M168b (D-175): model types a rule adds in play, missing from BSData
                    "drop_links", "rule_name", "unit_characteristic",   # M172 (D-179)
                    "model_name", "add_enhancements",   # M185 (D-211)
                    "add_datasheet")   # M221 (D-251): a model of a unit given a datasheet of its own
TREE_KINDS = ("weapon_keywords", "drop_model", "datasheet_keywords", "hidden_for_catalogues", "drop_links", "rule_name",
              "unit_characteristic", "model_name", "add_datasheet")
LIST_KINDS = ("datasheet_keywords", "hidden_for_catalogues")   # M157 (D-163): `expect` and `value` are lists of names


class Corrections:
    def __init__(self, doc: dict):
        self.items: list[dict] = []
        seen: set[str] = set()
        for c in doc.get("corrections", []):
            for key in ("id", "entry", "kind", "expect", "value", "sources"):
                if key not in c:
                    raise ValueError(f"correction {c.get('id')}: no '{key}'")
            if c["kind"] not in CORRECTION_KINDS:
                raise ValueError(f"correction {c['id']}: unknown kind '{c['kind']}'")
            if not c["sources"] or not all(isinstance(s, str) and s.strip() for s in c["sources"]):
                raise ValueError(f"correction {c['id']}: every correction cites a source")
            if c["kind"] in ("drop_model", "add_datasheet") and "unit" not in c:
                raise ValueError(f"correction {c['id']}: {c['kind']} names its unit")
            if c["kind"] == "add_datasheet":
                check_added_datasheet(c)
            if c["kind"] in LIST_KINDS and not all(
                    isinstance(v, list) and v and all(isinstance(x, str) and x for x in v)
                    for v in (c["expect"], c["value"])):
                raise ValueError(f"correction {c['id']}: {c['kind']} replaces one list of names with another")
            if c["kind"] == "add_model_types":
                check_added_model_types(c)
            if c["kind"] == "add_enhancements" and not (
                    isinstance(c["expect"], list) and isinstance(c["value"], list) and c["value"] and all(
                        isinstance(v, dict) and isinstance(v.get("wahapedia"), str) and
                        set(v) <= {"wahapedia", "bearer", "unread"} for v in c["value"])):
                raise ValueError(f"correction {c['id']}: add_enhancements expects BSData's enhancement names and adds "
                                 "[{\"wahapedia\": id, \"bearer\": ..., \"unread\": ...}]")
            if c["kind"] == "drop_links" and (c["value"] is not None or not isinstance(c["expect"], str) or not all(
                    isinstance(x, str) and x for x in c.get("in", ["-"]))):
                raise ValueError(f"correction {c['id']}: drop_links expects the target's name, value null and "
                                 "\"in\" a list of entry ids")
            if c["kind"] in ("rule_name", "unit_characteristic", "model_name") and not (
                    isinstance(c["expect"], str) and isinstance(c["value"], str) and c["value"]):
                raise ValueError(f"correction {c['id']}: {c['kind']} replaces one text with another")
            if c["kind"] == "unit_characteristic" and not c.get("characteristic"):
                raise ValueError(f"correction {c['id']}: unit_characteristic names its characteristic")
            if c["id"] in seen:
                raise ValueError(f"correction {c['id']}: twice")
            seen.add(c["id"])
            self.items.append(c)
        self.status: dict[str, dict] = {c["id"]: {"status": "not found"} for c in self.items}

    def of_kind(self, *kinds: str) -> list[dict]:
        return [c for c in self.items if c["kind"] in kinds]

    def find(self, kind: str, entry_id: str | None) -> dict | None:
        return next((c for c in self.items if c["kind"] == kind and c["id"] == entry_id), None)

    def check(self, c: dict, found) -> bool:
        """Whether BSData still has the value the correction replaces; records the correction's status."""
        if found == c["expect"]:
            self.status[c["id"]] = {"status": "applied"}
            return True
        self.status[c["id"]] = {"status": "stale", "found": found}
        print(f"warning: correction {c['id']} ({c['entry']}): BSData has {found!r}, not {c['expect']!r}: stale, not "
              "applied (D-146)", file=sys.stderr)
        return False

    def report(self, *kinds: str) -> list[dict]:
        return [{"id": c["id"], "entry": c["entry"], "kind": c["kind"], "expect": c["expect"], "value": c["value"],
                 "sources": c["sources"], **self.status[c["id"]]} for c in self.of_kind(*(kinds or CORRECTION_KINDS))]


def check_added_model_types(c: dict) -> None:
    """M168b (D-175): an add_model_types correction's form: `expect` the datasheet's model type names (a list), `value`
    {"model_types": [...], "weapons": {...}, "wargear": [...]} in data/units/'s own form, each model type one no army
    musters (min 0, max 0: a rule adds it in play) with a stats line and a base (its weapons the datasheet's or added:
    the engine's loader checks them); "wargear" (for a datasheet with list building) one entry per added model type,
    in order."""
    v = c["value"]
    if not (isinstance(c["expect"], list) and c["expect"] and all(isinstance(x, str) and x for x in c["expect"])):
        raise ValueError(f"correction {c['id']}: add_model_types expects a list of model type names")
    if not isinstance(v, dict) or set(v) - {"model_types", "weapons", "wargear"} or not v.get("model_types"):
        raise ValueError(f"correction {c['id']}: add_model_types adds \"model_types\" (with \"weapons\", \"wargear\")")
    for m in v["model_types"]:
        if m.get("min") != 0 or m.get("max") != 0 or not m.get("stats") or not m.get("base") or not m.get("name"):
            raise ValueError(f"correction {c['id']}: an added model type has a name, min 0, max 0, stats and a base")
    if "wargear" in v and [w.get("model_type") for w in v["wargear"]] != [m["name"] for m in v["model_types"]]:
        raise ValueError(f"correction {c['id']}: \"wargear\" has one entry per added model type, in order")


def check_added_datasheet(c: dict) -> None:
    """M221 (D-251): an add_datasheet correction's form: `id` the Unit profile of a model of the unit `unit` (its id
    is the model's drop_model correction's), `expect` the model's name, `value` {"keywords": [...], "base": "..."}: the
    datasheet's category names in order (as datasheet_keywords names them) and that profile's Base."""
    v = c["value"]
    if not (isinstance(c["expect"], str) and c["expect"] and isinstance(v, dict) and set(v) == {"keywords", "base"}
            and isinstance(v["base"], str) and v["base"] and isinstance(v["keywords"], list) and v["keywords"]
            and all(isinstance(x, str) and x for x in v["keywords"])):
        raise ValueError(f"correction {c['id']}: add_datasheet expects the model's name and adds \"keywords\" (a list "
                         "of names) and \"base\"")


def correct_datasheet(corrections: "Corrections | None", entry_id: str, data: dict | None) -> None:
    """M168b (D-175): add_model_types, applied to a converted datasheet (`entry_id`: its BSData entry): the model types
    a rule adds to the unit in play that BSData's datasheet lacks (the Pink Horrors' Blue and Brimstone Horrors), after
    BSData's own, with the weapons BSData's datasheet doesn't have and, where it has list building, their wargear."""
    if corrections is None or data is None:
        return
    c = corrections.find("add_model_types", entry_id)
    if c is None or not corrections.check(c, [m["name"] for m in data.get("model_types", [])]):
        return
    v = c["value"]
    data["model_types"] = data["model_types"] + [dict(m) for m in v["model_types"]]
    for name, w in v.get("weapons", {}).items():
        data["weapons"].setdefault(name, w)
    if "list_building" in data:
        if "wargear" not in v:
            raise ValueError(f"correction {c['id']}: the datasheet has list building: \"wargear\" is needed")
        data["list_building"]["wargear"] = data["list_building"]["wargear"] + [dict(w) for w in v["wargear"]]


def shipped_corrections() -> Corrections:
    return Corrections(json.loads(CORRECTIONS.read_text(encoding="utf-8")))


def _walk_with_parents(node, parent_list: list | None, out: dict) -> None:
    if isinstance(node, dict):
        if node.get("id"):
            out.setdefault(node["id"], (node, parent_list))
        for v in node.values():
            if isinstance(v, list):
                for x in v:
                    _walk_with_parents(x, v, out)
            elif isinstance(v, dict):
                _walk_with_parents(v, None, out)


def raw_models(node: dict) -> list[dict]:
    """The model entries written inside a unit's own entry (not through links), at any depth."""
    out = []
    for key in ("selectionEntries", "selectionEntryGroups"):
        for e in node.get(key, []):
            if e.get("type") == "model":
                out.append(e)
            out += raw_models(e)
    return out


def catalogue_condition_group(link: dict) -> dict | None:
    """M157 (D-163): the condition group of a link's "hidden" modifier that names primary catalogues (Library - Titans
    hides each Titan's Imperium link for the Chaos catalogues, and its Chaos link for every other): the only group of
    the only such modifier, each condition scoped to the primary catalogue with one type; None otherwise."""
    groups = [g for m in link.get("modifiers", []) or [] if m.get("field") == "hidden" and m.get("type") == "set"
              for g in m.get("conditionGroups", []) or []]
    if len(groups) != 1 or groups[0].get("conditionGroups"):
        return None
    conds = groups[0].get("conditions", []) or []
    if not conds or any(c.get("scope") != "primary-catalogue" or c.get("type") != conds[0].get("type")
                        for c in conds):
        return None
    return groups[0]


def category_ids_by_name(nodes: dict[str, dict]) -> dict[str, str]:
    """M157 (D-163): each category name's id among the catalogues' and the game system's category entries; a name two
    entries share with different ids is left out (a correction can't name it)."""
    found: dict[str, set[str]] = {}
    for node in nodes.values():
        for c in node.get("categoryEntries", []) or []:
            if c.get("name") and c.get("id"):
                found.setdefault(c["name"], set()).add(c["id"])
    return {n: next(iter(ids)) for n, ids in found.items() if len(ids) == 1}


def apply_tree_corrections(nodes: dict[str, dict], corrections: Corrections) -> None:
    """M144 (D-146): the datasheet corrections, applied to the catalogues as loaded.
    - weapon_keywords: a weapon profile's Keywords text (`id`: the profile).
    - drop_model: a model entry (`id`) removed from its unit (`unit`); `expect` is the model's name. A unit left with
      one model type takes that model's categories as its own, as a one-model entry has them (Canis Rex's VEHICLE,
      WALKER, TITANIC, TOWERING).
    - datasheet_keywords (M157, D-163): a datasheet entry's own category links (`id`: the entry; M221, D-251: a
      detachment's too, its tag), by name in order
      ("Faction: X" for a faction keyword, as BSData names them); a name the entry lacks is linked to the category of
      that name.
    - hidden_for_catalogues (M157, D-163): the primary catalogues a link's "hidden" modifier names (`id`: the link;
      `catalogue_condition_group`), by catalogue id in order; each condition keeps the first one's form.
    - add_datasheet (M221, D-251): a model of a unit given a datasheet of its own (`add_datasheet`)."""
    if not corrections.of_kind(*TREE_KINDS):
        return
    by_id: dict[str, tuple[dict, list | None]] = {}
    for node in nodes.values():
        _walk_with_parents(node, None, by_id)
    added = []   # M221 (D-251): each add_datasheet's model, copied before drop_model removes it from its unit
    for c in corrections.of_kind("add_datasheet"):
        unit_ = by_id.get(c["unit"], (None, None))[0]
        models = [m for m in raw_models(unit_ or {}) if any(p.get("id") == c["id"] for p in m.get("profiles", []))]
        if len(models) == 1:
            added.append((c, {k: v for k, v in copy.deepcopy(models[0]).items() if k != "constraints"}))
    for c in corrections.of_kind("weapon_keywords"):
        hit = by_id.get(c["id"])
        if hit is None:
            continue
        chars_ = [ch for ch in hit[0].get("characteristics", []) if ch.get("name") == "Keywords"]
        if not chars_:
            continue
        if corrections.check(c, chars_[0].get("$text", "")):
            chars_[0]["$text"] = c["value"]
    for c in corrections.of_kind("drop_model"):
        unit = by_id.get(c["unit"], (None, None))[0]
        hit = by_id.get(c["id"])
        if unit is None or hit is None or hit[1] is None:
            continue
        model, parent = hit
        if not corrections.check(c, model.get("name")):
            continue
        parent.remove(model)
        left = raw_models(unit)
        if len(left) == 1:
            have = {l.get("targetId") for l in unit.get("categoryLinks", [])}
            unit.setdefault("categoryLinks", []).extend(
                dict(l) for l in left[0].get("categoryLinks", []) if l.get("targetId") not in have)
    category_ids = category_ids_by_name(nodes) if corrections.of_kind("datasheet_keywords") else {}
    for c in corrections.of_kind("datasheet_keywords"):
        hit = by_id.get(c["id"])
        if hit is None:
            continue
        entry = hit[0]
        links = entry.get("categoryLinks", []) or []
        if not corrections.check(c, [l.get("name") for l in links]):
            continue
        by_name = {l.get("name"): l for l in links}
        missing = [n for n in c["value"] if n not in by_name and n not in category_ids]
        if missing:
            raise ValueError(f"correction {c['id']}: no category named {missing}")
        entry["categoryLinks"] = [by_name[n] if n in by_name else
                                  {"name": n, "id": f"{c['id']}:{category_ids[n]}", "primary": False,
                                   "targetId": category_ids[n]} for n in c["value"]]
    for c in corrections.of_kind("drop_links"):
        drop_links(nodes, by_id, c, corrections)
    for c in corrections.of_kind("rule_name"):
        # M172 (D-179): a rule link's name (Lemartes' Feel No Pain: BSData appends its X under a roster condition the
        # datasheet can't evaluate, D-105): its name modifiers replaced by one that sets the corrected name (the
        # ability's name is the rule's, after the link's modifiers)
        hit = by_id.get(c["id"])
        if hit is not None and corrections.check(c, hit[0].get("name")):
            hit[0]["name"] = c["value"]
            hit[0]["modifiers"] = [m for m in hit[0].get("modifiers", []) if m.get("field") != "name"] + [
                {"field": "name", "type": "set", "value": c["value"]}]
    for c in corrections.of_kind("model_name"):
        # M185 (D-211): a model entry's name (`id`: the entry; the Canoptek Tomb Crawlers' second model, which BSData
        # names as the first, so the two 1-1 model types can't be told apart and fail 02.06's count)
        hit = by_id.get(c["id"])
        if hit is not None and hit[0].get("type") == "model" and corrections.check(c, hit[0].get("name")):
            hit[0]["name"] = c["value"]
    for c in corrections.of_kind("unit_characteristic"):
        # M172 (D-179): a Unit profile's characteristic (the Captain on Bike's and Kaius Konorius' bases, "-" in BSData)
        hit = by_id.get(c["id"])
        if hit is None:
            continue
        chars_ = [ch for ch in hit[0].get("characteristics", []) if ch.get("name") == c["characteristic"]]
        if corrections.check(c, chars_[0].get("$text", "") if chars_ else None):
            chars_[0]["$text"] = c["value"]
    for c, model in added:
        add_datasheet(nodes, c, model, corrections)
    for c in corrections.of_kind("hidden_for_catalogues"):
        hit = by_id.get(c["id"])
        if hit is None:
            continue
        group = catalogue_condition_group(hit[0])
        if not corrections.check(c, [x.get("childId") for x in group["conditions"]] if group else None):
            continue
        form = group["conditions"][0]
        group["conditions"] = [{**form, "childId": cid} for cid in c["value"]]


def add_datasheet(nodes: dict[str, dict], c: dict, model: dict, corrections: Corrections) -> None:
    """M221 (D-251): add_datasheet: the model of a unit whose Unit profile is `id` (`model`, copied as the catalogues
    were loaded) becomes a datasheet of its own, a top-level entry of the catalogue that defines the unit, with the
    model entry's id (Sir Hekhtur, whom drop_model takes out of Canis Rex's unit): its category links set by name in
    order (a name it lacks linked to the category of that name, as datasheet_keywords does) and that profile's Base
    set; its constraints (its count in the unit) dropped. No catalogue offers it: the fetch tool writes it
    (CatalogueSet.added) for a rule to set up in play."""
    if not corrections.check(c, model.get("name")):
        return
    home = next((n for n in nodes.values()
                 if any(e.get("id") == c["unit"] for e in n.get("sharedSelectionEntries", []))), None)
    if home is None:
        corrections.status[c["id"]] = {"status": "stale", "found": "no top-level unit"}
        return
    by_name = {l.get("name"): l for l in model.get("categoryLinks", []) or []}
    category_ids = category_ids_by_name(nodes)
    missing = [n for n in c["value"]["keywords"] if n not in by_name and n not in category_ids]
    if missing:
        raise ValueError(f"correction {c['id']}: no category named {missing}")
    model["categoryLinks"] = [by_name[n] if n in by_name else
                              {"name": n, "id": f"{c['id']}:{category_ids[n]}", "primary": False,
                               "targetId": category_ids[n]} for n in c["value"]["keywords"]]
    bases = [ch for p in model.get("profiles", []) if p.get("id") == c["id"]
             for ch in p.get("characteristics", []) if ch.get("name") == "Base"]
    if len(bases) != 1:
        raise ValueError(f"correction {c['id']}: the profile has no Base")
    bases[0]["$text"] = c["value"]["base"]
    home["sharedSelectionEntries"].append(model)
    corrections.status[c["id"]]["datasheet"] = model["id"]


def drop_links(nodes: dict[str, dict], by_id: dict, c: dict, corrections: Corrections) -> None:
    """M172 (D-179): drop_links: every info link to a rule or profile (`id`: the target; `expect`: its name), in the
    catalogues or only inside the entries `"in"` names (by id), removed (the Templar Vows army rule BSData still links
    on 50 datasheets, the Crusader Squad's Attached Unit: both lost in the app's data version 963)."""
    scopes = list(nodes.values()) if "in" not in c else [by_id[e][0] for e in c["in"] if e in by_id]
    found: list[tuple[list, dict]] = []
    seen: set[int] = set()

    def walk(x) -> None:
        if isinstance(x, dict):
            if id(x) in seen:
                return
            seen.add(id(x))
            for l in x.get("infoLinks", []) or []:
                if isinstance(l, dict) and l.get("targetId") == c["id"]:
                    found.append((x["infoLinks"], l))
            for v in x.values():
                if isinstance(v, (list, dict)):
                    walk(v)
        elif isinstance(x, list):
            for y in x:
                walk(y)
    for s in scopes:
        walk(s)
    target = by_id.get(c["id"])
    stale = target is None or not found or "in" in c and len(c["in"]) != len(scopes)
    if not corrections.check(c, None if stale else target[0].get("name")):
        return
    for links, l in found:
        links.remove(l)
    corrections.status[c["id"]]["links"] = len(found)


def correct_bearer(corrections: Corrections | None, rec: dict) -> None:
    """M152 (D-154): an enhancement's bearer (25.04), corrected on its finished record: `expect` is BSData's bearer
    expression (null: BSData names none), `value` the corrected one, from Wahapedia's "X only" line. The record's key
    order is kept (the bearer after "max", before "unread" and "text")."""
    if corrections is None:
        return
    if (c := corrections.find("enhancement_bearer", rec["id"])) and corrections.check(c, rec.get("bearer")):
        rest = {k: rec.pop(k) for k in ("unread", "text") if k in rec}
        rec["bearer"] = c["value"]
        rec.update(rest)


def correct_enhancement(corrections: Corrections | None, rec: dict) -> None:
    """M144 (D-146): an enhancement's points or its Upgrade tag (25.04), corrected on its record."""
    if corrections is None:
        return
    if (c := corrections.find("enhancement_points", rec["id"])) and corrections.check(c, rec["points"]):
        rec["points"] = c["value"]
    if (c := corrections.find("enhancement_upgrade", rec["id"])) and corrections.check(c, bool(rec.get("upgrade"))):
        if c["value"]:
            rec["upgrade"] = True
        else:
            rec.pop("upgrade", None)


def hull_base(name: str, footprints: dict) -> dict | None:
    f = footprints.get(name)
    if f is None:
        return None
    length, width = float(f["length_mm"]), float(f["width_mm"])
    length, width = max(length, width), min(length, width)
    if length == width:
        return {"shape": "round", "diameter_mm": _mm(width), "hull": True}
    return {"shape": "oval", "diameter_mm": _mm(width), "length_mm": _mm(length), "hull": True}


# M136 (D-138): a base text BSData gives no size for: the model has no base of its own size in the data, so it takes a
# footprint from tools/hull_footprints.json like a hull (17.02, D-117), or stays null.
SIZELESS_BASES = {"hull", "-", "unique", ""}
# M136 (D-138): "60mm Flying" is a round base of 60 mm on a flying stand; "~32mm" an approximate round base, read as its
# number; "75x42mm Oval" an oval as "75x42mm".
_BASE_SUFFIX = re.compile(r"\s+(?:flying|oval)$", re.IGNORECASE)


def parse_base(text: str, name: str | None = None, footprints: dict | None = None) -> dict | None:
    t = text.strip()
    if t.lower() in SIZELESS_BASES and name is not None:
        # M115 (D-117): 17.02; M136 (D-138): "-", "Unique" and no base text too
        return hull_base(name, hull_footprints() if footprints is None else footprints)
    t = _BASE_SUFFIX.sub("", t).removeprefix("~").strip()   # M136 (D-138)
    if m := _ROUND_BASE.match(t):
        return {"shape": "round", "diameter_mm": float(m.group(1))}
    if m := _OVAL_BASE.match(t):
        a, b = float(m.group(1)), float(m.group(2))
        length, width = max(a, b), min(a, b)
        if width == length:
            return {"shape": "round", "diameter_mm": width}
        return {"shape": "oval", "diameter_mm": width, "length_mm": length}
    return None


def invulnerable(text: str) -> int | str | None:
    """M136 (D-138): InSv. A starred value ("4+*", "2*") is a save an ability of the datasheet grants under its own
    conditions (against ranged attacks only, until a failed save, ...): datasheet abilities are Phase 4's, so only the
    unconditional part is written ("4* / 6" -> 6), and none when there is no such part."""
    parts = [p.strip() for p in text.split("/")]
    plain = [p for p in parts if p and "*" not in p and "(" not in p]   # "5 (Ranged)": conditional too
    if len(parts) > 1 or "*" in text or "(" in text:
        if len(plain) > 1:
            return text  # two unconditional values: left for the loader to refuse
        return num(plain[0], "+") if plain else None
    return num(text, "+")


def parse_unit_profile(p: dict) -> dict:
    c = chars(p)
    base_text = c.get("Base", "")
    base = parse_base(base_text, p.get("name"))
    if base is not None and base_text.strip().lower() in SIZELESS_BASES:
        print(f"note: '{p.get('name')}': base '{base_text}': footprint from tools/hull_footprints.json (D-138)",
              file=sys.stderr)
    if base is None:
        sizeless = base_text.strip().lower() in SIZELESS_BASES
        hint = (" (17.02: add its footprint to tools/hull_footprints.json)" if sizeless else "")
        print(f"warning: '{p.get('name')}': can't read base '{base_text}'; writing null (the loader refuses it){hint}",
              file=sys.stderr)
    insv = c.get("InSv", "")
    if "*" in insv or "/" in insv or "(" in insv:
        print(f"note: '{p.get('name')}': InSv '{insv}' is conditional; written as its unconditional part (D-138)",
              file=sys.stderr)
    return {
        "stats": {
            "M": num(c.get("M", ""), '"'),
            "T": num(c.get("T", "")),
            "Sv": num(c.get("Sv", ""), "+"),
            "InSv": invulnerable(insv),
            "W": num(c.get("W", "")),
            "Ld": num(c.get("LD", c.get("Ld", "")), "+"),
            "OC": num(c.get("OC", "")),
        },
        "base": base,
    }


WEAPON_TYPES = ("Ranged Weapons", "Melee Weapons")
# D-070: a profile that applies only against some targets, e.g. "➤ Chainfist - Hunter: Monster/Vehicle".
_HUNTER = re.compile(r"\b(Hunter:\s*.+)$")


def parse_weapon_profile(p: dict) -> dict:
    c = chars(p)
    melee = p.get("typeName") == "Melee Weapons"
    kw = [k.strip() for k in c.get("Keywords", "").split(",") if k.strip() and k.strip() != "-"]
    name = re.sub(r"^➤\s*", "", p.get("name", ""))
    out = {
        "name": name,
        "range_in": None if melee else num(c.get("Range", ""), '"'),
        "A": num(c.get("A", "")),
        "skill": skill_value(c.get("WS" if melee else "BS", "")),
        "S": num(c.get("S", "")),
        "AP": ap_value(c.get("AP", ""), name),
        "D": num(c.get("D", "")),
        "abilities": kw,
    }
    if m := _HUNTER.search(name):
        # M136 (D-138): app 04.01.03: a Hunter profile can only target units with the keywords it names
        # ("Smash Hammer - Hunter (Hunter: MONSTER/VEHICLE)" -> ["MONSTER", "VEHICLE"]); D-070's "condition" stays for
        # one whose keywords can't be read.
        keywords = [k.strip().upper() for k in re.split(r"[/,]", m.group(1).removeprefix("Hunter:").strip(" )"))]
        if keywords and all(re.fullmatch(r"[A-Z][A-Z' -]*", k) for k in keywords):
            out["hunter"] = keywords
        else:
            out["condition"] = m.group(1).strip()
    return out


def skill_value(text: str) -> int | str | None:
    v = num(text, "+")
    return "N/A" if isinstance(v, str) and v.lower() == "n/a" else v   # M136 (D-138): "n/a" as "N/A" ([TORRENT])


def ap_value(text: str, name: str) -> int | str | None:
    """M136 (D-138): AP "-" (the Red Terror's gaping maw, in BSData and Wahapedia alike) is no AP modifier: 0."""
    v = num(text)
    if v is None and text.strip() == "-":
        print(f"note: weapon profile '{name}': AP '-' written as 0 (D-138)", file=sys.stderr)
        return 0
    return v


def profile_kind(p: dict) -> str:
    return "melee" if p["typeName"] == "Melee Weapons" else "ranged"


def weapon_shaped(p: dict) -> dict:
    """M201 (D-231): PF1. A profile of a type of its own with a weapon's characteristics (the Necrons' "C'tan Powers":
    Range, A, BS, S, AP, D, Keywords) is a ranged weapon's profile (a melee one with WS), read as one; the entry is the
    weapon, named as the entry (the group: "C'tan Powers"), each profile named as the power."""
    if p.get("typeName") in GAME_SYSTEM_PROFILE_TYPES or not p.get("typeName"):
        return p
    names = {c.get("name") for c in p.get("characteristics", [])}
    for kind, skill in (("Ranged Weapons", "BS"), ("Melee Weapons", "WS")):
        if names == {"Range", "A", skill, "S", "AP", "D", "Keywords"}:
            return {**p, "typeName": kind}
    return p


def weapon_from_entry(idx: Index, entry: dict, ancestry: set[str], ctx: ModContext | None = None) -> tuple[str, dict] | None:
    # D-070: profiles on the entry itself, then profiles reached through infoLinks of type "profile".
    candidates = list(entry.get("profiles", []))
    candidates += [idx.deref(l) for l in entry.get("infoLinks", []) if l.get("type") == "profile"]
    profs = [apply_modifiers(weapon_shaped(p), ancestry, f"weapon '{entry.get('name')}'", ctx)
             for p in candidates if weapon_shaped(p).get("typeName") in WEAPON_TYPES]
    if not profs:
        return None
    kinds = [profile_kind(p) for p in profs]
    parsed = [parse_weapon_profile(p) for p in profs]
    if len(set(kinds)) > 1:
        # D-070: a mixed weapon; every profile carries its own type. The weapon's type stays the
        # first profile's, as before.
        parsed = [{"type": k, **pp} for k, pp in zip(kinds, parsed)]
    return entry["name"], {"type": kinds[0], "profiles": parsed}


# D-070: subtrees that hold no wargear of the datasheet itself (Crusade also holds real weapon
# profiles such as Vortex Grenade, which must not leak into a unit's options).
SKIPPED_SUBTREES = {"crusade", "weapon modifications", "enhancements", "crusade relic upgrades"}


def skipped(node: dict) -> bool:
    return node.get("name", "").strip().lower() in SKIPPED_SUBTREES


def is_group(node: dict) -> bool:
    return node.get("type") not in ("upgrade", "model", "unit")


def kids(idx: Index, node: dict) -> list[dict]:
    return [k for k in children(idx, node, "selectionEntries") + children(idx, node, "selectionEntryGroups")
            if not skipped(k)]


def group_default(idx: Index, group: dict, entries: list[dict]) -> dict | None:
    """The entry a required group starts with: its defaultSelectionEntryId, else its first entry."""
    dflt = group.get("defaultSelectionEntryId")
    if dflt and dflt != "none":
        return next((e for e in entries if dflt in (e.get("id"), e.get("_link_id"))), None)
    return entries[0] if entries else None


def ancestry_of(node: dict) -> set[str]:
    return {node["id"]} | {l["targetId"] for l in node.get("categoryLinks", []) if l.get("targetId")}


def unit_profiles(idx: Index, node: dict) -> list[dict]:
    profiles = node.get("profiles", []) + [idx.deref(l) for l in node.get("infoLinks", [])]
    return [p for p in profiles if p.get("typeName") == "Unit"]


def fallback_unit_profile(idx: Index, model: dict, unit: dict | None, siblings: list[dict]) -> dict | None:
    """M136 (D-138): the Unit profile of a model type that has none of its own. BSData puts some on the unit entry (the
    Bloodletters, Chaos Spawn): the unit's only one; else the one named after the model type; else the one no other
    model type is named after. Failing those, a model type of the same name that has its own (the second E-COG)."""
    own = unit_profiles(idx, unit) if unit is not None else []
    if len(own) == 1:
        return own[0]
    named = [p for p in own if p.get("name") == model.get("name")]
    if len(named) == 1:
        return named[0]
    names = {m.get("name") for m in siblings}
    unclaimed = [p for p in own if p.get("name") not in names]
    if own and len(unclaimed) == 1:
        return unclaimed[0]
    for m in siblings:
        if m is not model and m.get("name") == model.get("name") and unit_profiles(idx, m):
            return unit_profiles(idx, m)[0]
    return None


def hidden_unless_attached(node: dict) -> bool:
    """M201 (D-231): X5. A link BSData hides until a unit is attached ("hidden" set to true while the unit has fewer
    than 1 association of a kind: the COMMAND SQUADs' Feel No Pain 4+, shown only once an Ogryn Bodyguard has joined as
    its Loyal Protector): no unit is attached to a datasheet (D-105), so it is hidden. Only a modifier whose every
    condition counts associations is read; any other stays as before."""
    for m in node.get("modifiers", []) or []:
        conds = m.get("conditions", []) or []
        if (m.get("field") != "hidden" or m.get("type") != "set" or str(m.get("value")).lower() != "true" or not conds
                or m.get("conditionGroups") or m.get("repeats")):
            continue
        if all(c.get("field") == "associations" and c.get("type") in COMPARISONS for c in conds) and \
                all(COMPARISONS[c["type"]](0, float(c.get("value", 0))) for c in conds):
            return True
    return False


def note_entry_abilities(idx: Index, entry: dict, model_name: str, out: list, wargear: bool,
                         carried: bool = False) -> None:
    """M136 (D-138): the abilities a model type's own entry or one of its wargear entries carries (BSData's Abilities
    profiles and rule links on them, not the unit's): written in "entry_abilities" for display, never typed or applied
    (a datasheet ability's effect is Phase 4's; a core ability per model or per wargear needs more than the unit's
    list). One record per ability and wargear, listing the model types it is on. M181d (D-203): `carried`, a non-weapon
    wargear entry every model of the type has (required, outside any choice): the record's "carried" lists those model
    types, so the rules inventory can key its ability (a vox-caster, a medi-pack, a standard)."""
    found = [p for p in entry.get("profiles", []) if p.get("typeName") == "Abilities"]
    weapon = any(weapon_shaped(p).get("typeName") in WEAPON_TYPES for p in entry.get("profiles", []) +
                 [idx.deref(l) for l in entry.get("infoLinks", []) if l.get("type") == "profile"])
    for link in entry.get("infoLinks", []):
        tgt = idx.deref(link)
        # A weapon's rule links explain its keywords ([PISTOL], [HAZARDOUS]): not abilities of the model.
        if tgt.get("typeName") == "Abilities" or (link.get("type") == "rule" and tgt is not link and not weapon):
            found.append({**tgt, "name": tgt.get("name", link.get("name")),
                          "hidden": link.get("hidden") or tgt.get("hidden") or hidden_unless_attached(link)})
    for p in found:
        if p.get("hidden"):
            continue
        text = p.get("description") or chars(p).get("Description", "")
        rec = {"name": p.get("name", ""), "text": text}
        if wargear:
            rec["wargear"] = entry.get("name", "")
        old = next((r for r in out if {k: v for k, v in r.items() if k not in ("model_types", "carried")} == rec), None)
        if old is None:
            old = {**rec, "model_types": [model_name]}
            out.append(old)
        elif model_name not in old["model_types"]:
            old["model_types"].append(model_name)
        if wargear and carried and not weapon and model_name not in old.get("carried", []):
            old.setdefault("carried", []).append(model_name)


def weapon_key(weapons: dict, name: str, data: dict, model_name: str) -> str:
    """M136 (D-138): the key a weapon is written under. A name already taken by different data (a profile changed by a
    modifier for one model type, or two entries of one name) gets the model type's name appended, then a number."""
    if weapons.get(name, data) == data:
        return name
    for key in [f"{name} ({model_name})"] + [f"{name} ({n})" for n in range(2, 100)]:
        if weapons.get(key, data) == data:
            return key
    raise ValueError(f"too many weapons named '{name}'")


def collect_model(idx: Index, model: dict, weapons: dict, unit_ancestry: set[str], unit: dict | None = None,
                  siblings: list[dict] | None = None, renames: dict | None = None,
                  entry_abilities: list | None = None) -> dict:
    ancestry = unit_ancestry | ancestry_of(model)
    ctx = ModContext(idx, unit) if unit is not None else None
    unit_prof = next(iter(unit_profiles(idx, model)), None)
    if unit_prof is None:
        unit_prof = fallback_unit_profile(idx, model, unit, siblings or [])
    if unit_prof:
        unit_prof = apply_modifiers(unit_prof, ancestry, f"model '{model.get('name')}'", ctx)
    info = parse_unit_profile(unit_prof) if unit_prof else {"stats": None, "base": None}
    default, options = [], []

    def record(e: dict, selected: bool, fixed: bool = False) -> None:
        if entry_abilities is not None:
            note_entry_abilities(idx, e, model["name"], entry_abilities, wargear=True, carried=fixed)
        w = weapon_from_entry(idx, e, ancestry, ctx)
        if w:
            key = weapon_key(weapons, w[0], w[1], model["name"])
            if key != w[0]:
                print(f"note: two different weapons named '{w[0]}'; this one is '{key}' (D-138)", file=sys.stderr)
                if renames is not None:
                    renames[(model.get("id"), e.get("id"), e.get("_link_id"))] = key
            weapons.setdefault(key, w[1])
            options.append(key)
            if selected and key not in default:
                default.append(key)

    # D-070: wargear is read at any depth. A node is in the default loadout when its parent is and
    # it is a min-1 entry, or it is the default entry of a required (min-1) group. Groups without a
    # min are plain containers.
    # M181d (D-203): `fixed`, every model of the type has the node: required all the way down, outside any group that
    # holds a choice (an unconditioned min 1 / max 1 entry is not a choice; a modifier on its bounds makes it one)
    def all_modifiers(node: dict) -> list[dict]:
        out = list(node.get("modifiers", []))
        groups = list(node.get("modifierGroups", []))
        while groups:
            g = groups.pop()
            out += g.get("modifiers", [])
            groups += g.get("modifierGroups", [])
        return out

    def required(e: dict) -> bool:
        # deref keeps the link's constraints but not its modifiers: read the link's (and every modifier group's) too
        link = idx.by_id.get(e["_link_id"], {}) if e.get("_link_id") else {}
        ids = {c.get("id") for c in e.get("constraints", [])}
        return (constraint(e, "min") or 0) >= 1 and constraint(e, "max") == constraint(e, "min") and \
            not any(m.get("field") in ids for m in all_modifiers(e) + all_modifiers(link))

    def visit(node: dict, selected: bool, fixed: bool = False) -> None:
        for k in kids(idx, node):
            if k.get("type") == "model":
                continue
            if is_group(k):
                if (constraint(k, "min") or 0) >= 1:
                    entries = [e for e in children(idx, k, "selectionEntries") if not skipped(e)]
                    pick = group_default(idx, k, entries)
                    pick_key = (pick.get("id"), pick.get("_link_id")) if pick else None
                    for e in kids(idx, k):
                        is_pick = (e.get("id"), e.get("_link_id")) == pick_key
                        sel = selected and (is_pick or (constraint(e, "min") or 0) >= 1)
                        if is_group(e):
                            visit({"selectionEntryGroups": [e]}, sel)
                        else:
                            record(e, sel)
                            visit(e, sel)
                else:
                    visit(k, selected)
            else:
                sel = selected and (constraint(k, "min") or 0) >= 1
                fix = fixed and sel and required(k)
                record(k, sel, fix)
                visit(k, sel, fix)

    visit(model, True, True)
    single = model.get("type") == "model" and model.get("_unit_is_model")
    if entry_abilities is not None and not single:
        note_entry_abilities(idx, model, model["name"], entry_abilities, wargear=False)
    most = constraint(model, "max")
    if most is None and unit is not None:
        # M136 (D-138): a maximum BSData scopes to the unit (at most 2 of the special weapon troopers together) is
        # this model type's most too; with none at all, extract_entry derives it from the composition.
        most = next((v for sc in (unit.get("id"), "unit") if sc and (v := constraint(model, "max", sc)) is not None),
                    None)
    return {
        "name": model["name"],
        "min": 1 if single else (constraint(model, "min") or 0),
        "max": 1 if single else most,
        **info,
        "default_weapons": default,
        "weapon_options": sorted(set(options)),
        "_base_text": chars(unit_prof).get("Base", "").strip() if unit_prof else None,
    }


def composition(idx: Index, node: dict) -> tuple[int, int | None]:
    """D-070: how many models a unit may have, from its model types and the groups holding them.
    A group's own min/max bound the sum of what it holds; champions outside the group add to it."""
    lo, hi = 0, 0
    for k in kids(idx, node):
        if k.get("type") == "model":
            kmin, kmax = constraint(k, "min") or 0, constraint(k, "max")
        elif is_group(k):
            kmin, kmax = composition(idx, k)
            gmin, gmax = constraint(k, "min"), constraint(k, "max")
            if gmin is not None:
                kmin = max(kmin, gmin)
            if gmax is not None:
                kmax = gmax if kmax is None else min(kmax, gmax)
        else:
            continue
        lo += kmin
        hi = None if hi is None or kmax is None else hi + kmax
    return lo, hi


def find_models(idx: Index, node: dict, out: list[dict]) -> None:
    for e in children(idx, node, "selectionEntries"):
        if e.get("type") == "model":
            out.append(e)
    # Groups, including groups reached through entryLinks, minus the D-070 skipped subtrees.
    for g in kids(idx, node):
        if is_group(g):
            find_models(idx, g, out)


# ---------------------------------------------------------------------------------------------------
# D-105 (M103): an ability's name modifiers and hidden modifiers. BSData writes a core ability's X as a
# modifier of the rule link's name ("Deadly Demise" + append "D6", "Scouts" + append '8"'), and hides some
# abilities unless a condition holds (the Genestealers' Stealth needs the Chameleonic enhancement and an attached
# leader). Conditions are evaluated for the datasheet as fetched: its own selections, no attached unit, no
# detachment or army. A modifier whose conditions can't be evaluated that way is reported and not applied.
# ---------------------------------------------------------------------------------------------------

COMPARISONS = {
    "lessThan": lambda n, v: n < v, "greaterThan": lambda n, v: n > v,
    "atLeast": lambda n, v: n >= v, "atMost": lambda n, v: n <= v,
    "equalTo": lambda n, v: n == v, "notEqualTo": lambda n, v: n != v,
}


def subtree_ids(idx: Index, node: dict, seen: set[str] | None = None) -> set[str]:
    """Every id and link target in a unit's own entry tree (through entryLinks), for 'is this entry in it at all'."""
    seen = set() if seen is None else seen
    for k in ("id", "targetId", "_link_id"):
        if node.get(k):
            seen.add(node[k])
    for c in children(idx, node, "selectionEntries") + children(idx, node, "selectionEntryGroups"):
        if c.get("id") not in seen or c.get("_link_id") not in seen:
            subtree_ids(idx, c, seen)
    return seen


def eval_condition(c: dict, unit: dict, idx: Index) -> bool | None:
    """One condition on the datasheet as fetched; None when that can't be known from the datasheet alone."""
    kind, scope, field, child = c.get("type"), c.get("scope"), c.get("field"), c.get("childId")
    if child in OTHER_FORCES and kind in ("instanceOf", "notInstanceOf"):
        return kind == "notInstanceOf"  # D-079: Boarding Actions and Crusade forces are other game modes
    if scope not in ("self", "parent"):  # the force, the roster, a detachment: not known for a datasheet
        return None
    if kind in ("instanceOf", "notInstanceOf"):
        hit = child in ancestry_of(unit)
        return hit if kind == "instanceOf" else not hit
    if kind not in COMPARISONS:
        return None
    if field == "associations":
        count = 0  # D-105: no unit is attached to a datasheet (19)
    elif field == "selections":
        if child in subtree_ids(idx, unit):
            return None  # an entry the datasheet can take: its count depends on the loadout
        count = 0  # e.g. an enhancement (Chameleonic) that is no part of the unit's own entries
    else:
        return None
    return COMPARISONS[kind](count, float(c.get("value", 0)))


def eval_group(conds: list[dict], groups: list[dict], how: str, unit: dict, idx: Index) -> bool | None:
    vals = [eval_condition(c, unit, idx) for c in conds]
    vals += [eval_group(g.get("conditions", []), g.get("conditionGroups", []), g.get("type", "and"), unit, idx)
             for g in groups]
    if how == "or":
        return True if any(v is True for v in vals) else (None if any(v is None for v in vals) else False)
    return False if any(v is False for v in vals) else (None if any(v is None for v in vals) else True)


def crusade_count_hides(m: dict, idx: Index) -> bool | None:
    """M185 (D-211): a modifier whose every condition counts selections of Crusade's entries (Index.crusade_entries),
    evaluated with none taken (another game mode: never in a matched-play army); None when a condition counts anything
    else."""
    crusade = idx.crusade_entries()

    def group(conds: list[dict], groups: list[dict], how: str) -> bool | None:
        vals: list[bool | None] = []
        for c in conds:
            if c.get("field") != "selections" or c.get("childId") not in crusade or c.get("type") not in COMPARISONS:
                return None
            vals.append(COMPARISONS[c["type"]](0, float(c.get("value", 0))))
        for g in groups:
            vals.append(group(g.get("conditions", []), g.get("conditionGroups", []), g.get("type", "and")))
        if any(v is None for v in vals) or not vals:
            return None
        return any(vals) if how == "or" else all(vals)
    if m.get("repeats"):
        return None
    return group(m.get("conditions", []), m.get("conditionGroups", []), "and")


def ability_name(node: dict, name: str, unit: dict, idx: Index, unit_name: str) -> str | None:
    """D-105: the ability's name after its name modifiers, or None when it is hidden for this datasheet."""
    where = f"'{unit_name}' ability '{name}'"
    hidden = bool(node.get("hidden"))
    if node.get("modifierGroups"):
        print(f"warning: {where}: modifier groups not evaluated", file=sys.stderr)
    for m in node.get("modifiers", []):
        if m.get("field") not in ("name", "hidden"):
            continue
        applies = eval_group(m.get("conditions", []), m.get("conditionGroups", []), "and", unit, idx)
        if m.get("repeats"):
            applies = None
        if applies is None and m.get("field") == "hidden" and crusade_count_hides(m, idx) is False:
            # M185 (D-211): hidden only once a Crusade entry is taken (the Overlord's Leader with a Battle Scar):
            # another game mode, so in a matched-play army it never applies
            continue
        if applies is None:
            print(f"warning: {where}: '{m.get('field')}' modifier not applied (its conditions depend on more than "
                  f"the datasheet): {m}", file=sys.stderr)
            continue
        if not applies:
            continue
        if m["field"] == "hidden" and m.get("type") == "set":
            hidden = str(m.get("value")).lower() == "true"
        elif m["field"] == "name" and m.get("type") == "append":
            name = f"{name} {m.get('value')}"
        elif m["field"] == "name" and m.get("type") == "set":
            name = str(m.get("value"))
        else:
            print(f"warning: {where}: '{m.get('type')}' modifier of '{m['field']}' not applied", file=sys.stderr)
    if hidden:
        print(f"note: {where} is hidden for this datasheet (D-105) and left out", file=sys.stderr)
        return None
    return name


# D-109 (M107): the bodyguard units a leader or support datasheet can lead (19.01), from BSData's "Leading" /
# "Supporting" associations. Their conditions name the bodyguard datasheets (instanceOf <datasheet>, scope self); each
# such datasheet is evaluated as `self`, the leader as `root-entry`, with no detachment or other selection in the
# force (custom battles have none, D-079). A candidate whose conditions can't be known is left out with a warning.
ATTACHING_ASSOCIATIONS = ("Leading", "Supporting")


def is_datasheet(node: dict | None) -> bool:
    return node is not None and node.get("type") in ("unit", "model") and bool(node.get("name"))


def assoc_condition(c: dict, candidate: dict, leader: dict, idx: Index, selected=None) -> bool | None:
    """`selected` (M137, D-139): (the detachments and enhancements chosen, every detachment and enhancement id); a
    count of one of those, in any scope, is 1 when it is chosen and 0 otherwise. None: D-109's reading."""
    kind, scope, field, child = c.get("type"), c.get("scope"), c.get("field"), c.get("childId")
    if child in OTHER_FORCES and kind in ("instanceOf", "notInstanceOf"):
        return kind == "notInstanceOf"
    if selected is not None and child in selected[1] and kind in COMPARISONS:
        return COMPARISONS[kind](1 if child in selected[0] else 0, float(c.get("value", 0)))
    if selected is None and kind in COMPARISONS and field == "selections" and child in idx.entries_in("Enhancements"):
        # M185 (D-211): an enhancement the leader is given (the Crypteks' Murdermind, counted from the leader itself):
        # the datasheet's own list has none (M137's attachments list the pairings while one is given)
        return COMPARISONS[kind](0, float(c.get("value", 0)))
    if kind in ("instanceOf", "notInstanceOf"):
        if scope == "self":
            whose = candidate
        elif scope == "root-entry":
            whose = leader
        else:
            return None
        hit = child in ancestry_of(whose)
        if selected is not None and not hit and child in gainable_categories(idx, whose):
            return None   # D-139: a category a selection adds (a Mark of Chaos): not known before mustering
        return hit if kind == "instanceOf" else not hit
    if kind in COMPARISONS and field == "selections" and scope in ("force", "roster"):
        if is_datasheet(idx.by_id.get(child)):
            return None  # another datasheet in the army: not known for a datasheet
        return COMPARISONS[kind](0, float(c.get("value", 0)))  # a detachment, an enhancement: none chosen
    return None


def gainable_categories(idx: Index, entry: dict) -> set[str]:
    """M137 (D-139): the categories a selection in a datasheet's entry adds to it (BSData's "add category" modifiers,
    through entry links: a Mark of Chaos), cached on the entry's id."""
    cache = idx.gainable
    if entry["id"] in cache:
        return cache[entry["id"]]
    out: set[str] = set()
    seen: set[str] = set()

    def visit(node: dict, depth: int) -> None:
        if depth > 8 or node.get("id") in seen:
            return
        seen.add(node.get("id"))
        for m in modifiers_of(node):
            if m.get("type") == "add" and m.get("field") == "category":
                out.add(m.get("value"))
        for k in ("selectionEntries", "selectionEntryGroups", "entryLinks"):
            for c in node.get(k, []) or []:
                target = idx.by_id.get(c["targetId"]) if k == "entryLinks" and c.get("targetId") else c
                if target is not None:
                    visit(target, depth + 1)
                if k == "entryLinks":
                    for m in modifiers_of(c):
                        if m.get("type") == "add" and m.get("field") == "category":
                            out.add(m.get("value"))

    for k in ("selectionEntries", "selectionEntryGroups", "entryLinks"):
        for c in entry.get(k, []) or []:
            target = idx.by_id.get(c["targetId"]) if k == "entryLinks" and c.get("targetId") else c
            if target is not None:
                visit(target, 1)
    cache[entry["id"]] = out
    return out


def assoc_group(conds: list[dict], groups: list[dict], how: str, candidate: dict, leader: dict,
                idx: Index, selected=None) -> bool | None:
    vals = [assoc_condition(c, candidate, leader, idx, selected) for c in conds]
    vals += [assoc_group(g.get("conditions", []), g.get("conditionGroups", []), g.get("type", "and"), candidate,
                         leader, idx, selected) for g in groups]
    if how == "or":
        return True if any(v is True for v in vals) else (None if any(v is None for v in vals) else False)
    return False if any(v is False for v in vals) else (None if any(v is None for v in vals) else True)


def assoc_targets(node: dict, out: set[str]) -> None:
    """The ids an association's conditions test the candidate against (instanceOf, scope self): datasheet-name
    categories (app 02.01.01: a datasheet's name is a keyword) or entries."""
    for c in node.get("conditions", []):
        if c.get("type") == "instanceOf" and c.get("scope") == "self" and c.get("childId"):
            out.add(c["childId"])
    for g in node.get("conditionGroups", []):
        assoc_targets(g, out)


def read_bodyguards(idx: Index, cats: list[dict], unit: dict, unit_name: str, selected=None) -> list[str]:
    """D-109: the names of the datasheets this leader or support datasheet can lead, sorted; [] for none. M137
    (D-139): with `selected`, as an army with those detachments and enhancements would read it."""
    found: list[dict] = []

    def visit(node: dict, depth: int) -> None:
        for a in node.get("associations", []) or []:
            if a.get("name") in ATTACHING_ASSOCIATIONS:
                found.append(a)
        if depth < 3:
            for c in children(idx, node, "selectionEntries") + children(idx, node, "selectionEntryGroups"):
                if c.get("type") == "model" or "selectionEntries" in c or "entryLinks" in c:
                    visit(c, depth + 1)

    visit(unit, 0)
    names: set[str] = set()
    for a in found:
        targets: set[str] = set()
        assoc_targets(a, targets)
        candidates = [e for c in cats for e in c.get("sharedSelectionEntries", []) + c.get("selectionEntries", [])
                      if is_datasheet(e) and ancestry_of(e) & targets and e is not unit]
        for cand in candidates:
            ok = assoc_group(a.get("conditions", []), a.get("conditionGroups", []), "and", cand, unit, idx, selected)
            if ok is None:
                print(f"warning: '{unit_name}' {a.get('name')} '{cand['name']}': conditions not evaluated; "
                      "left out (D-109)", file=sys.stderr)
            elif ok:
                names.add(cand["name"])
    return sorted(names)


# ---------------------------------------------------------------------------------------------------
# M137 (D-139): BSData's Transport profile read into M111's "transport" block (18.01, D-113 part 2). The block holds
# one capacity of models with every keyword of a list, minus excluded keywords, with models taking more space by
# keyword (M213, D-243: also one of several keyword sets, exceptions to an exclusion, a Wounds characteristic, one load or
# another, datasheet names and BSData's slips); a text that says more is not guessed: it is written as "transport_text"
# (display only) with the reason.
# ---------------------------------------------------------------------------------------------------
TRANSPORT_PROFILE = "74f8-5443-9d6d-1f1e"   # the game system's "Transport" profile type
_KEYWORD_CACHE: dict[int, tuple[list[dict], dict[str, str]]] = {}


def known_keywords(cats: list[dict]) -> dict[str, str]:
    """Every category name of the catalogues (a "Faction: " prefix dropped), by its lower-case form."""
    key = id(cats)
    if key not in _KEYWORD_CACHE or _KEYWORD_CACHE[key][0] is not cats:   # the list is kept: its id stays its own
        out: dict[str, str] = {}
        for c in cats:
            for e in c.get("categoryEntries", []) or []:
                n = (e.get("name") or "").removeprefix("Faction: ").strip()
                if n:
                    out.setdefault(keyword_key(n), n)
        _KEYWORD_CACHE[key] = (cats, out)
    return _KEYWORD_CACHE[key][1]


def keyword_key(text: str) -> str:
    return re.sub(r"\s+", " ", text.replace("\u2019", "'").replace("\u2011", "-")).strip().lower()


def plain_text(text: str) -> str:
    """BSData's markup (**bold**, ^^keyword^^) and non-breaking spaces dropped, runs of spaces made one."""
    t = text.replace("**", "").replace("^^", "").replace("\u00a0", " ").replace("\u2019", "'")
    t = "\n\n".join(re.sub(r"[ \t]+", " ", p).strip() for p in re.split(r"\n\s*\n", t))
    return re.sub(r" +([.,)])", r"\1", t).strip()


def split_keywords(phrase: str, known: dict[str, str]) -> list[str] | None:
    """A phrase of keywords ("Adeptus Astartes Infantry") as the known keywords it is made of, longest first, or None
    when a word is left over."""
    words = keyword_key(phrase).split(" ")
    out, i = [], 0
    while i < len(words):
        for j in range(len(words), i, -1):
            hit = known.get(" ".join(words[i:j]))
            if hit is not None:
                out.append(hit)
                i = j
                break
        else:
            return None
    return out


_NAME_CACHE: dict[int, tuple[list[dict], dict[str, str]]] = {}


def datasheet_names(cats: list[dict]) -> dict[str, str]:
    """M213 (D-243): every unit and model entry's name of the catalogues, by its lower-case form: a capacity names a
    datasheet as if it were a keyword (app 02.01.01), also where no category has its name (Hernkyn Yaegirs)."""
    key = id(cats)
    if key not in _NAME_CACHE or _NAME_CACHE[key][0] is not cats:
        out: dict[str, str] = {}
        for c in cats:
            for e in (c.get("sharedSelectionEntries", []) or []) + (c.get("selectionEntries", []) or []):
                if e.get("type") in ("unit", "model") and (n := (e.get("name") or "").strip()):
                    out.setdefault(keyword_key(n), n)
        _NAME_CACHE[key] = (cats, out)
    return _NAME_CACHE[key][1]


def loose_keywords(phrase: str, known: dict[str, str], names: dict[str, str]) -> list[str] | None:
    """M213 (D-243): a phrase split_keywords can't read, as keywords and datasheet names, each in the singular or the
    plural whichever the catalogues have ("FLAWLESS BLADE", "BEAST SNAGGAS INFANTRY"), a leading "the" dropped where it
    isn't part of the name ("the TRIUMPH OF SAINT KATHERINE"); None when a word is left over."""
    def word(seg: str) -> str | None:
        forms = [seg, seg + "s"] + ([seg[:-1]] if seg.endswith("s") else [])
        return next((t[f] for f in forms for t in (known, names) if f in t), None)

    words = keyword_key(phrase).split(" ")
    out, i = [], 0
    while i < len(words):
        for j in range(len(words), i, -1):
            hit = word(" ".join(words[i:j]))
            if hit is not None:
                out.append(hit)
                i = j
                break
        else:
            if i == 0 and words[0] == "the" and len(words) > 1:
                i = 1
                continue
            return None
    return out


def keyword_items(text: str, known: dict[str, str], names: dict[str, str] | None = None) -> list[str] | None:
    """A list of single keywords ("TERMINATOR, JUMP PACK or POSSESSED") or None when an item is not one keyword. With
    `names` (M213, D-243): an item no keyword matches may be a datasheet's name (loose_keywords)."""
    out = []
    for item in re.split(r",\s*|\s*/\s*|\s+or\s+|\s+and\s+", text.strip()):
        item = re.sub(r"\s+models?$", "", item.strip(), flags=re.IGNORECASE)
        if not item:
            continue
        kws = split_keywords(item, known)
        if (kws is None or len(kws) != 1) and names is not None:
            kws = loose_keywords(item, known, names)
        if kws is None or len(kws) != 1:
            return None
        out.append(kws[0])
    return out or None


_CAPACITY = re.compile(r"^This (?:model|fortification) has a transport capacity of (\d+) (.+?) models?"
                       r"(?: \(excluding (.+?)\))?$", re.IGNORECASE)
_CANNOT = re.compile(r"^(?:It|This model) cannot transport (.+?)$", re.IGNORECASE)
_EACH = re.compile(r"^Each (.+?) takes? (?:up )?the space of (\d+) models?$", re.IGNORECASE)
# M185 (D-211): "a transport capacity of 1 NECRONS INFANTRY unit" (the Night Scythe) and "of 10 NECRON WARRIOR models and
# 1 NECRONS INFANTRY CHARACTER model" (the Ghost Ark), the second with further sentences too since M213 (the Stormraven).
_CAPACITY_UNITS = re.compile(r"^This model has a transport capacity of (\d+) (.+?) units?\.?$", re.IGNORECASE)
_CAPACITY_AND = re.compile(r"^This model has a transport capacity of (\d+) (.+?) models and (\d+) (.+?) models?\.?$",
                           re.IGNORECASE)
# M213 (D-243): several named units (the Ynnari Raider); one load or another (the Tyrannocyte's one sentence, the Orion
# Assault Dropship's three); a cost's W condition (the Tyrannocyte, the Hierophant); an exclusion with exceptions (the
# Wave Serpent); "models that can FLY" (the Hierophant).
_CAPACITY_NAMED = re.compile(r"^This model has a transport capacity of (\d+) models from the following units: (.+)$",
                             re.IGNORECASE)
_CAPACITY_OR = re.compile(r"^(This model has a transport capacity of \d+ .+? models), or (\d+) (.+?) models?"
                          r"(?: with a Wounds characteristic of (\d+) or less)?$", re.IGNORECASE)
_OR = re.compile(r"^Or (\d+) (.+?) models?$", re.IGNORECASE)
_WHILE_OTHER = re.compile(r"^While transporting \d+ (.+?) units?, this unit also has a transport capacity of (\d+) "
                          r"(.+?) models?$", re.IGNORECASE)
_WOUNDS_OVER = re.compile(r"^(?:(.+?) )?models? with a Wounds characteristic of more than (\d+)$", re.IGNORECASE)
_EXCEPT = re.compile(r"^(.+?) \(excluding (.+?)\)$", re.IGNORECASE)
_THAT_CAN = re.compile(r"^models that can (.+?)$", re.IGNORECASE)
# M213 (D-243): BSData's slips in a capacity's wording, read as Wahapedia's text of the same datasheet has them; the text
# shown stays BSData's.
_CAPACITY_SLIPS = (
    (re.compile(r"\b(Infantry)(models)\b", re.IGNORECASE), r"\1 \2"),               # Emperor's Children's Chaos Rhino
    (re.compile(r"(?<!models) (?=\(excluding )", re.IGNORECASE), " models "),         # Heretic Astartes' Land Raider
    (re.compile(r"\bIn (?=cannot transport)", re.IGNORECASE), "It "),                 # Morkanaut
    (re.compile(r"(?<=models) (?=It cannot transport)", re.IGNORECASE), ". "),        # Gorkanaut
)


def capacity_keywords(phrase: str, known: dict[str, str], names: dict[str, str] | None = None) -> list[str] | None:
    """M185 (D-211): a capacity's phrase as keywords (split_keywords), or one datasheet name in the singular
    ("NECRON WARRIOR" for Necron Warriors: app 02.01.01's name as a keyword). M213 (D-243): with `names`, else as
    loose_keywords reads it."""
    kws = split_keywords(phrase, known)
    if kws is None:
        plural = split_keywords(phrase + "s", known)
        if plural is not None and len(plural) == 1:
            return plural
        if names is not None:
            return loose_keywords(phrase, known, names)
    return kws


def capacity_sets(phrase: str, known: dict[str, str], names: dict[str, str]) -> list[list[str]] | None:
    """M213 (D-243): "SKITARII INFANTRY or TECH-PRIEST INFANTRY" as its keyword sets. A set of one keyword that isn't a
    datasheet's name is refused: it could share the other's words ("HERETIC ASTARTES INFANTRY or MOUNTED")."""
    out = []
    for part in re.split(r"\s+or\s+|\s+and\s+", phrase, flags=re.IGNORECASE):
        kws = capacity_keywords(re.sub(r"\s+models?$", "", part, flags=re.IGNORECASE), known, names)
        if kws is None or (len(kws) == 1 and keyword_key(kws[0]) not in names):
            return None
        out.append(kws)
    return out if len(out) > 1 else None


def parse_transport(text: str, known: dict[str, str], names: dict[str, str] | None = None) -> tuple[dict | None, str]:
    """M137 (D-139): a Transport profile's text as M111's block, or (None, why not). `names`: the datasheets'
    (datasheet_names; M213, D-243)."""
    names = names or {}
    shown = plain_text(text)
    paras = shown.split("\n\n")
    if "transport capacity of" not in paras[0].lower():
        return None, "no capacity in its first paragraph (a passenger's rule)"
    if any("transport capacity" in p.lower() for p in paras[1:]):
        return None, "a second capacity"
    one = paras[0].strip()
    if len(paras) == 1 and (m := _CAPACITY_UNITS.match(one)):  # M185 (D-211)
        kws = split_keywords(m.group(2), known)
        if kws is None:
            return None, f"a keyword not known in '{m.group(2)}'"
        if not 1 <= int(m.group(1)) <= 100:
            return None, "no capacity of 1 to 100 units"
        return {"capacity": int(m.group(1)), "keywords": kws, "units": True, "text": shown}, ""
    for slip, right in _CAPACITY_SLIPS:
        one = slip.sub(right, one)
    block: dict = {"capacity": 0, "keywords": [], "any_of": [], "excluded_keywords": [], "excluded_unless": [], "costs": [],
                   "also": {}, "or": {}}

    def exclude(phrase: str) -> str:
        """An exclusion's phrase into the block; why not, or ""."""
        if m := _THAT_CAN.match(phrase):
            phrase = m.group(1)
        spared = None
        if m := _EXCEPT.match(phrase):  # the exceptions are the last item's (own decision, D-243)
            phrase, spared = m.group(1), keyword_items(m.group(2), known, names)
            if spared is None:
                return f"exceptions that are not a list of keywords: '{m.group(2)}'"
        ex = keyword_items(phrase, known, names)
        if ex is None:
            return f"an exclusion that is not a list of keywords: '{phrase}'"
        if spared is not None:
            block["excluded_unless"].append({"keyword": ex.pop(), "unless": spared})
        block["excluded_keywords"] += ex
        return ""

    def capacity(number: str, phrase: str) -> str:
        """The capacity itself into the block; why not, or ""."""
        if block["capacity"]:
            return "a second capacity"
        if re.search(r"\bor\b|\band\b|,|/|<", phrase, re.IGNORECASE):
            sets = None if re.search(r"[,/<]", phrase) else capacity_sets(phrase, known, names)
            if sets is None:
                return f"alternatives in '{phrase}'"
            block["any_of"] = sets
        else:
            kws = capacity_keywords(phrase, known, names)
            if kws is None:
                return f"a keyword not known in '{phrase}'"
            block["keywords"] = kws
        block["capacity"] = int(number)
        return ""

    def other(number: str, phrase: str, wounds: str | None) -> str:
        """The other load into the block; why not, or ""."""
        kws = capacity_keywords(phrase, known, names)
        if not block["capacity"] or block["or"] or kws is None:
            return f"another load the reader doesn't know: '{phrase}'"
        block["or"] = {"capacity": int(number), "keywords": kws} | ({"wounds_at_most": int(wounds)} if wounds else {})
        return ""

    sentences = [x.strip() for x in re.split(r"(?<=[a-z0-9)])\.(?:\s+|$)", one, flags=re.IGNORECASE) if x.strip()]
    for sentence in sentences:
        sentence = sentence.rstrip(".")
        parts = re.split(r"\s+and each\s+", sentence, flags=re.IGNORECASE)
        parts = [parts[0]] + [f"Each {p}" for p in parts[1:]]
        for part in parts:
            why = ""
            if m := _CAPACITY_NAMED.match(part):  # M213 (D-243)
                units = [names.get(keyword_key(n)) for n in m.group(2).split(",")]
                if block["capacity"] or None in units or len(units) < 2:
                    return None, f"named units the reader doesn't know: '{m.group(2)}'"
                block["capacity"], block["any_of"] = int(m.group(1)), [[n] for n in units]
            elif m := _CAPACITY_AND.match(part):  # M185 (D-211)
                pool = capacity_keywords(m.group(4), known, names)
                why = capacity(m.group(1), m.group(2))
                if not why and pool is None:
                    why = f"a keyword not known in '{m.group(4)}'"
                block["also"] = {"capacity": int(m.group(3)), "keywords": pool}
            elif (m := _CAPACITY_OR.match(part)) and (c := _CAPACITY.match(m.group(1))):  # M213 (D-243)
                why = capacity(c.group(1), c.group(2)) or other(m.group(2), m.group(3), m.group(4))
            elif m := _CAPACITY.match(part):
                why = capacity(m.group(1), m.group(2)) or (exclude(m.group(3)) if m.group(3) else "")
            elif m := _OR.match(part):  # M213 (D-243)
                why = other(m.group(1), m.group(2), None)
            elif m := _WHILE_OTHER.match(part):  # M213 (D-243)
                if not block["or"] or capacity_keywords(m.group(1), known, names) != block["or"]["keywords"] or \
                        capacity_keywords(m.group(3), known, names) != block["keywords"]:
                    why = f"a capacity beside another load the reader doesn't know: '{part[:80]}'"
                else:
                    block["or"]["with"] = int(m.group(2))
            elif m := _CANNOT.match(part):
                why = exclude(m.group(1))
            elif m := _EACH.match(part):
                w = _WOUNDS_OVER.match(m.group(1))  # M213 (D-243)
                phrase = (w.group(1) or "") if w else m.group(1)
                items = keyword_items(phrase, known, names) if phrase else [""]
                if items is None:
                    return None, f"a model taking more space that is not a list of keywords: '{phrase}'"
                block["costs"] += [{"keyword": k, "models": int(m.group(2))} | ({"wounds_over": int(w.group(2))} if w else {})
                                   for k in items]
            else:
                why = f"a sentence the reader doesn't know: '{part[:80]}'"
            if why:
                return None, why
    if not 1 <= block["capacity"] <= 100 or any(p and not 1 <= p["capacity"] <= 100 for p in (block["also"], block["or"])):
        return None, "no capacity of 1 to 100 models"
    if any(not 2 <= c["models"] <= 10 for c in block["costs"]):
        return None, "a model taking the space of more than 10 or fewer than 2 models"
    for k in ("any_of", "excluded_keywords", "excluded_unless", "costs", "also", "or"):
        if not block[k]:
            del block[k]
    block["text"] = shown
    return block, ""


def transport_profiles(idx: Index, unit: dict, model_nodes: list[dict]) -> list[str]:
    """The Capacity text of every Transport profile on the datasheet's entry and its model entries, in order, once; and
    the text of an Abilities profile that states a transport capacity instead (D-139: the Space Marines' Land Raider
    and Drop Pod, the Sororitas Rhino and Immolator, the Banehammer)."""
    out: list[str] = []
    for node in [unit] + [m for m in model_nodes if m is not unit]:
        for p in node.get("profiles", []) + [idx.deref(l) for l in node.get("infoLinks", [])]:
            if p.get("typeId") == TRANSPORT_PROFILE or p.get("typeName") == "Transport":
                text = chars(p).get("Capacity", "").strip()
            elif p.get("typeName") == "Abilities" and \
                    plain_text(chars(p).get("Description", "")).startswith("This model has a transport capacity"):
                text = chars(p).get("Description", "").strip()
            else:
                continue
            if text and text not in out:
                out.append(text)
    return out


def read_transport(idx: Index, cats: list[dict], unit: dict, model_nodes: list[dict], keywords: list[str],
                   comp_max: int | None, unit_name: str) -> dict:
    """M137 (D-139): {"transport": block} or {"transport_text": text} or {} (no Transport profile)."""
    texts = transport_profiles(idx, unit, model_nodes)
    if not texts:
        return {}
    text = "\n\n".join(texts)
    if len(texts) > 1:
        why = "several Transport profiles"
        block = None
    elif not any(k.lower() == "transport" for k in keywords):
        block, why = None, "not a TRANSPORT (a passenger's rule)"
    elif comp_max != 1:
        block, why = None, "a TRANSPORT unit of more than one model (D-113 part 2)"
    else:
        block, why = parse_transport(text, known_keywords(cats), datasheet_names(cats))
    if block is None:
        print(f"note: '{unit_name}': Transport profile not read into a capacity: {why}; written as transport_text "
              "(D-139)", file=sys.stderr)
        return {"transport_text": plain_text(text)}
    return {"transport": block}


# M201 (D-231): PF1. BSData gives some datasheets' abilities a profile type of their own instead of "Abilities": an
# OFFICER's "Orders" line, Commissar Yarrick's "Hero of Hades Hive", Abaddon's "Warmaster", Lion El'Jonson's "Primarch
# of the First Legion", a Chief Librarian's "Psychic Abilities", the Silent King's "Triarch Abilities", ... (D-231
# section 1). Each such profile on the datasheet's own entry or in one of its info groups is one of its abilities, named
# as the profile and with its text characteristics as its text. The game system's own profile types (a unit's, a
# weapon's, Transport's) are not sections; nor is a profile shaped like a weapon (Range, A, BS or WS, S, AP, D), which
# `weapon_shaped` reads as a weapon (the Necrons' "C'tan Powers", D-231 section 3). A profile of another type on a
# detachment, an enhancement or a reference entry is not a datasheet's and isn't read here.
GAME_SYSTEM_PROFILE_TYPES = {"Abilities", "Unit", "Ranged Weapons", "Melee Weapons", "Transport"}
WEAPON_CHARACTERISTICS = {"Range", "A", "BS", "WS", "S", "AP", "D"}


def section_profile(p: dict) -> bool:
    """M201 (D-231): a datasheet's ability under a profile type of its own (PF1)."""
    if p.get("typeName") in GAME_SYSTEM_PROFILE_TYPES or not p.get("typeName"):
        return False
    names = {c.get("name") for c in p.get("characteristics", [])}
    return bool(names) and not (names & WEAPON_CHARACTERISTICS)


def info_group_rule_links(node: dict, unit: dict, idx: Index, unit_name: str) -> list[dict]:
    """M201 (D-231, the PR's review): the rule links inside a datasheet's info groups (recursive, a hidden group left out
    as `info_group_profiles` does) whose rule is a catalogue's shared rule (each Imperial Knight's Bondsman, linked only
    from its Bondsman ability's group), read as the datasheet's own rule links are. A link to a rule of the game system
    (the core and weapon abilities the group's text names: [LETHAL HITS], Leader, Feel No Pain, ...) explains that text,
    as a weapon's rule links do (D-138): not read."""
    out = []
    for g in node.get("infoGroups", []) or []:
        if ability_name(g, g.get("name", ""), unit, idx, unit_name) is None:
            continue
        out += [l for l in g.get("infoLinks", []) or []
                if l.get("type") == "rule" and l.get("targetId") not in idx.game_system_rules]
        out += info_group_rule_links(g, unit, idx, unit_name)
    return out


def info_group_profiles(node: dict, unit: dict, idx: Index, unit_name: str) -> list[dict]:
    """M201 (D-231): PF1's variant (the coordinator's ruling). BSData puts some datasheets' abilities in an info group
    of the datasheet's entry (each Imperial Knight's Bondsman ability, the Leman Russ Punisher's Mow Down the Enemy,
    the Norn Emissary's Unnatural Resistance, Fulgrim's Daemon Prince of Slaanesh, the Jackal Alphus' and Morvenn Vahl's
    Leader, ...): the group's profiles are the datasheet's, read as its own profiles are; a group hidden for this
    datasheet (its "hidden" or a "hidden" modifier, D-105) is left out. The rule links beside them are
    `info_group_rule_links`'."""
    out = []
    for g in node.get("infoGroups", []) or []:
        if ability_name(g, g.get("name", ""), unit, idx, unit_name) is None:
            continue
        out += list(g.get("profiles", []) or [])
        out += info_group_profiles(g, unit, idx, unit_name)
    return out


def profile_text(p: dict) -> str:
    """An ability profile's text: its Description (D-070); M201 (D-231): a section profile's only characteristic
    ("Orders", "Effect", "Descriptions"), or each characteristic as "<name>: <text>" on a line of its own."""
    c = chars(p)
    if "Description" in c or not section_profile(p):
        return c.get("Description", "")
    if len(c) == 1:
        return next(iter(c.values()))
    return "\n".join(f"{k}: {v}" for k, v in c.items())


def extract(unit_name: str, cats: list[dict], idx: Index) -> dict:
    unit = None
    for c in cats:
        for e in c.get("sharedSelectionEntries", []) + c.get("selectionEntries", []):
            if e.get("name") == unit_name and e.get("type") in ("unit", "model"):
                unit = e
                break
        if unit:
            break
    if unit is None:
        sys.exit(f"unit '{unit_name}' not found")
    return extract_entry(unit, cats, idx)


# D-144 follow-up: BSData links the core Feel No Pain rule as "Feel No Pain 5+*" (or a bare "Feel No Pain") and leaves its
# condition, or its X, to one of the datasheet's own abilities (Aegis of the Emperor: "Friendly ADEPTUS CUSTODES units
# with this ability have Feel No Pain 5+ against mortal wounds"). When exactly one line of the datasheet's other ability
# texts is a plain statement that this unit or its models have Feel No Pain X+ (for "X+*": the same X, with a
# condition), optionally against mortal wounds, psychic attacks or both, the link is named after it ("Feel No Pain 5+
# against mortal wounds"), which core reads (parse_unit_ability). Anything else (a bearer's wargear, "while this model is
# leading a unit", one model type only, no statement at all) keeps BSData's name, which core can't read and refuses.
FNP_LINK = re.compile(r"^Feel No Pain(?: ([2-6])\+\*)?$")
FNP_STATEMENT = re.compile(
    r"^(?:friendly (?P<kw>[a-z' -]+?) units with this ability have|this unit has|this model has|models in this unit have)"
    r" (?:the )?feel no pain (?P<x>[2-6])\+(?: ability)?"
    r"(?: against (?P<a>mortal wounds|psychic attacks)(?: and (?P<b>mortal wounds|psychic attacks))?)?\.?$")
FNP_SHORT = re.compile(r"^(?:this unit|this model) has an? (?P<x>[2-6])\+ feel no pain\.?$")
FNP_AGAINST_ORDER = ("mortal wounds", "psychic attacks")


def fnp_statements(abilities: list[dict], keywords: list[str]) -> set[tuple[int, tuple[str, ...]]]:
    """D-144 follow-up: each (X, against) a line of the abilities' texts states for this unit or its models."""
    own = {keyword_key(k) for k in keywords}
    out = set()
    for a in abilities:
        if FNP_LINK.match(a["name"]):
            continue
        for line in plain_text(a.get("text", "")).split("\n"):
            line = re.sub(r"^\s*(?:[-\u2022\u25a0]\s*)", "", line).strip().lower()
            m = FNP_STATEMENT.match(line)
            if m:
                if m.group("kw") is not None and keyword_key(m.group("kw")) not in own:
                    continue  # another keyword's units: not a statement about this one
                against = {g for g in (m.group("a"), m.group("b")) if g}
                out.add((int(m.group("x")), tuple(w for w in FNP_AGAINST_ORDER if w in against)))
                continue
            m = FNP_SHORT.match(line)
            if m:
                out.add((int(m.group("x")), ()))
    return out


def name_feel_no_pain(abilities: list[dict], keywords: list[str], unit_name: str) -> None:
    """D-144 follow-up: names a "Feel No Pain X+*" or bare "Feel No Pain" link from the datasheet's own statement."""
    statements = None
    for a in abilities:
        m = FNP_LINK.match(a["name"]) if a.get("core") else None
        if not m:
            continue
        if statements is None:
            statements = fnp_statements(abilities, keywords)
        star_x = int(m.group(1)) if m.group(1) else None
        fits = sorted(s for s in statements if star_x is None or (s[0] == star_x and s[1]))
        if len(fits) != 1:
            print(f"note: '{unit_name}' ability '{a['name']}': {len(fits)} statements of its X or condition in the "
                  "datasheet's texts; left as it is (the engine refuses it, D-144)", file=sys.stderr)
            continue
        x, against = fits[0]
        name = f"Feel No Pain {x}+" + (" against " + " and ".join(against) if against else "")
        print(f"note: '{unit_name}' ability '{a['name']}' named '{name}' from the datasheet's text (D-144)",
              file=sys.stderr)
        a["name"] = name


def extract_entry(unit: dict, cats: list[dict], idx: Index) -> dict:
    """The unit file of one datasheet entry (M135: --all converts each by its entry, not by name)."""
    unit_name = unit["name"]
    keywords, faction = [], []
    for link in unit.get("categoryLinks", []):
        n = link.get("name", "")
        if n.startswith("Faction: "):
            faction.append(n.removeprefix("Faction: "))
        elif n != unit_name:
            keywords.append(n)

    abilities = []
    for p in unit.get("profiles", []) + info_group_profiles(unit, unit, idx, unit_name):
        if p.get("typeName") == "Abilities" or section_profile(p):
            name = ability_name(p, p["name"], unit, idx, unit_name)
            if name is not None:
                abilities.append({"name": name, "text": profile_text(p)})
    own_links = {l.get("targetId") for l in unit.get("infoLinks", [])}
    group_links = [l for l in info_group_rule_links(unit, unit, idx, unit_name) if l.get("targetId") not in own_links]
    for link in unit.get("infoLinks", []) + list({l.get("targetId"): l for l in group_links}.values()):
        tgt = idx.deref(link)
        # D-070: an infoLink to an Abilities profile (e.g. "Damaged: 1-5 Wounds Remaining") keeps its
        # text in the profile's Description characteristic, not in a rule's description.
        text = tgt.get("description") or profile_text(tgt)
        # D-105 (M103): the link's modifiers give a core ability its X ("Deadly Demise" + "D6") or hide it.
        name = ability_name(link, tgt.get("name", link.get("name")), unit, idx, unit_name)
        if name is not None:
            abilities.append({"name": name, "text": text, "core": True})
    name_feel_no_pain(abilities, faction + keywords, unit_name)  # D-144 follow-up

    weapons: dict[str, dict] = {}
    model_nodes: list[dict] = []
    if unit.get("type") == "model":
        model_nodes = [{**unit, "_unit_is_model": True}]  # D-070: a single model is min 1 / max 1
    else:
        find_models(idx, unit, model_nodes)
    renames: dict = {}
    entry_abilities: list = []
    sized = None
    entries, grouped = None, False
    if not model_nodes and unit.get("type") != "model":
        entries = size_entries(idx, unit)
        if entries is None:
            # M201 (D-231): sizes whose entries hold groups of model types (the Cadian Shock Troops' "1 Shock Trooper
            # Sergeant and 9 Shock Troopers" and "2 ... and 18 ..."), read only where D-203's form reads none
            entries = size_entries(idx, unit, grouped=True)
            grouped = entries is not None
    if entries is not None:
        # M181d (D-203): the unit's sizes as unit-level entries (a Kill Team's "5 models" and "10 models")
        sized = read_sizes(idx, unit, entries, weapons, renames, entry_abilities, grouped)
        if sized is None:
            weapons, renames, entry_abilities = {}, {}, []
    if sized is not None:
        model_nodes, models, (comp_min, comp_max), sized_lb = sized
    else:
        models = [collect_model(idx, m, weapons, ancestry_of(unit), unit, model_nodes, renames, entry_abilities)
                  for m in model_nodes]

    if sized is not None:
        pass
    elif unit.get("type") == "model":
        comp_min, comp_max = 1, 1
    else:
        comp_min, comp_max = composition(idx, unit)
        if comp_min == 0:
            comp_min = None
    for m in models:
        known = [o["base"] for o in models if o is not m and o["base"] is not None]
        if m["base"] is None and m.pop("_base_text", None) == "" and known and all(b == known[0] for b in known):
            # M136 (D-138): a model type whose profile gives no base text at all takes the base every other model type
            # of the unit has (the Sanguinary Guard with an inferno pistol: 40mm like the rest).
            m["base"] = dict(known[0])
            print(f"note: '{unit_name}' model type '{m['name']}': no base text; the unit's other model types' base "
                  "(D-138)", file=sys.stderr)
    for m in models:
        m.pop("_base_text", None)
        if m["max"] is None and comp_max is not None:
            # M136 (D-138): a model type without a maximum of its own (the Bullgryns beside their Bone 'ead): the
            # most the composition leaves it once every other model type has its minimum.
            m["max"] = comp_max - sum(o["min"] for o in models if o is not m)
            print(f"note: '{unit_name}' model type '{m['name']}': no maximum in BSData; {m['max']} from the "
                  "composition (D-138)", file=sys.stderr)
    for m in models:
        if m["max"] is None or m["base"] is None or m["stats"] is None:
            print(f"warning: '{unit_name}' model type '{m['name']}' has a missing max, base or profile; "
                  "the engine's loader will refuse this file", file=sys.stderr)
    if comp_min is None or comp_max is None:
        print(f"warning: '{unit_name}': composition not found; the engine's loader will refuse this file",
              file=sys.stderr)

    out = {
        "name": unit_name,
        "faction_keywords": faction,
        "keywords": keywords,
        "abilities": abilities,
    }
    bodyguards = read_bodyguards(idx, cats, unit, unit_name)
    if bodyguards and not any(a["name"] in ("Leader", "Support") for a in abilities):
        # M136 (D-138): a Leading association without the Leader (24.22) or Support (24.34) rule: BSData's data
        # disagrees with itself; the datasheet loads without bodyguards. (M201, D-231: the Jackal Alphus' and Morvenn
        # Vahl's Leader was in an info group, now read: none at the pin.)
        print(f"warning: '{unit_name}': bodyguards {bodyguards} left out: the datasheet has neither the Leader nor "
              "the Support rule (D-138)", file=sys.stderr)
        bodyguards = []
    if bodyguards:
        out["bodyguards"] = bodyguards  # D-109 (M107): 19.01
    if entry_abilities:
        out["entry_abilities"] = entry_abilities  # M136 (D-138): display only
    out |= read_transport(idx, cats, unit, model_nodes, keywords, comp_max, unit_name)  # M137 (D-139): 18.01
    out |= {
        "composition": {"min_models": comp_min, "max_models": comp_max},
        "model_types": models,
        "weapons": weapons,
    }
    lb = sized_lb if sized is not None else read_list_building(idx, unit, comp_min, comp_max, models, renames)
    if lb is not None:
        out["list_building"] = lb  # D-079
    return out


# ---------------------------------------------------------------------------------------------------
# M181d (D-203): a unit whose sizes are unit-level entries (the Aquila and Decimus Kill Teams' "5 models" and
# "10 models", the Wolf Scouts' "6 Models" and "12 Models"): one group of exactly one choice, each entry holding the
# model types of one size. Each size is read as a unit of its own (the unit with that entry's model types in place of
# the group, its points set where BSData sets them for that entry), then the sizes are merged into one datasheet: the
# model types by name (the same profile and wargear in every size), each one's minimum the least and its maximum the
# most of any size, a size's own maximums below the next size's models, and the sizes' points brackets in turn. The
# merged reading is checked by counting: every unit it allows must be a unit one size's own reading allows (a legal
# subset), and the composition is the least and the most models it allows. Anything else: the datasheet is read as
# before (no model types, no list_building).
# ---------------------------------------------------------------------------------------------------

def size_entries(idx: Index, unit: dict, grouped: bool = False) -> tuple[dict, list[dict]] | None:
    """M181d (D-203): the unit's one unit-level group of sizes and its entries, or None. The group: a choice of exactly
    one (min 1, max 1); each entry: an upgrade without weapons or points holding model entries only (and skipped
    subtrees); nothing else at the unit's level but skipped subtrees.
    M201 (D-231), `grouped`: an entry may hold groups of model types too (and links to them), any depth, each group
    holding model types only (the Cadian Shock Troops' "9 Shock Troopers", a choice of exactly 9 of its model types);
    the unit may hold the entries the list reader skips beside the group (its Warlord and "Enhancements - Upgrades"
    links, read by it as for any unit); and an entry may be hidden in another game mode only (the 20-model entries'
    "hidden" with Boarding Actions: not matched play)."""
    top = kids(idx, unit)
    if grouped:
        top = [k for k in top if not lb_skipped(k.get("name", ""))]
    if len(top) != 1 or not is_group(top[0]):
        return None
    g = top[0]
    if constraint(g, "min") != 1 or constraint(g, "max") != 1 or g.get("modifiers") or g.get("modifierGroups"):
        return None
    entries = kids(idx, g)
    if len(entries) < 2:
        return None
    for e in entries:
        mods = e.get("modifiers") if not grouped else [m for m in e.get("modifiers", []) if not other_mode_hidden(m)]
        if e.get("type") != "upgrade" or e.get("profiles") or e.get("constraints") or mods or \
                e.get("modifierGroups") or any(c.get("typeId") == PTS and float(c.get("value", 0)) != 0
                                               for c in e.get("costs", [])):
            return None
        held = kids(idx, e)
        if grouped:
            if not held or not all(holds_models_only(idx, k, 0) for k in held):
                return None
        elif not held or any(k.get("type") != "model" for k in held) or e.get("selectionEntryGroups"):
            return None
    return g, entries


def other_mode_hidden(m: dict) -> bool:
    """M201 (D-231): a modifier that hides its entry only in another game mode (Boarding Actions, a Crusade force): its
    plain conditions all name one."""
    conds = m.get("conditions", [])
    return m.get("field") == "hidden" and m.get("type") == "set" and m.get("value") in (True, "true") and \
        bool(conds) and not m.get("conditionGroups") and not m.get("repeats") and \
        all(c.get("childId") in OTHER_FORCES and c.get("type") in ("instanceOf", "atLeast") for c in conds)


def holds_models_only(idx: Index, node: dict, depth: int) -> bool:
    """M201 (D-231): a model entry, or a group (not empty) holding only such entries and groups."""
    if node.get("type") == "model":
        return True
    if not is_group(node) or depth > 8:
        return False
    held = kids(idx, node)
    return bool(held) and all(holds_models_only(idx, k, depth + 1) for k in held)


def size_conditioned(m: dict, ids: set) -> str | None:
    """M201 (D-231): the size entry a modifier's one plain condition names as an ancestor of the selection ("instanceOf"
    in scope "ancestor": the Cadian Shock Troops' special weapon troopers' maximum raised by 1 in the 20-model entry),
    or None."""
    conds = m.get("conditions", [])
    if len(conds) != 1 or m.get("conditionGroups") or m.get("repeats"):
        return None
    c = conds[0]
    if c.get("scope") == "ancestor" and c.get("type") == "instanceOf" and c.get("field") == "selections" and \
            c.get("childId") in ids:
        return c["childId"]
    return None


def size_overlay(idx: Index, entry: dict, ids: set) -> tuple[Index, dict]:
    """M201 (D-231): the index and the size entry as they stand with that entry chosen: each modifier conditioned only
    on a size entry being an ancestor (size_conditioned) applied to its own node's constraint where that entry is this
    one (a set, an increment or a decrement of the constraint's value), dropped where it is another (the condition
    can't hold), in the entry's subtree and the shared entries its links reach (patched copies in an overlay of the
    index, used for this size alone). A modifier of another node's constraint is kept, for the list reader to refuse."""
    overlay: dict[str, dict] = {}
    done: set[str] = set()

    def patch(node: dict, depth: int) -> dict:
        if depth > 32:
            return node
        out = node
        mods = node.get("modifiers", [])
        cons = {c.get("id"): c for c in node.get("constraints", [])}
        keep, changed = [], {}
        for m in mods:
            which = size_conditioned(m, ids)
            target = cons.get(m.get("field"))
            if which is None or target is None or m.get("type") not in ("set", "increment", "decrement"):
                keep.append(m)
                continue
            if which != entry.get("id"):
                continue
            c = dict(changed.get(target["id"], target))
            v, by = float(c.get("value", 0)), float(m.get("value", 0))
            c["value"] = by if m["type"] == "set" else v + by if m["type"] == "increment" else v - by
            changed[c["id"]] = c
        if len(keep) != len(mods):
            out = {**node, "modifiers": keep,
                   "constraints": [changed.get(c.get("id"), c) for c in node.get("constraints", [])]}
        for key in ("selectionEntries", "selectionEntryGroups", "entryLinks"):
            if key in node:
                new = [patch(k, depth + 1) for k in node[key]]
                if any(a is not b for a, b in zip(new, node[key])):
                    out = {**out, key: new} if out is not node else {**node, key: new}
        if node.get("targetId") and node["targetId"] not in done:
            done.add(node["targetId"])
            tgt = idx.by_id.get(node["targetId"])
            if tgt is not None:
                new_tgt = patch(tgt, depth + 1)
                if new_tgt is not tgt:
                    overlay[node["targetId"]] = new_tgt
        return out

    patched = patch(entry, 0)
    if not overlay:
        return idx, patched
    new_idx = Index([])
    new_idx.__dict__.update(idx.__dict__)
    new_idx.by_id = {**idx.by_id, **overlay}
    return new_idx, patched


def size_unit(idx: Index, unit: dict, group: dict, entry: dict, entries: list[dict]) -> dict | None:
    """M181d (D-203): the unit as it stands with one size chosen: the group replaced by the entry's model entries, the
    points BSData sets when that entry is chosen as the unit's cost, those it sets for the other entries dropped."""
    ids = {e.get("id") for e in entries}
    out = {k: v for k, v in unit.items() if k not in ("selectionEntries", "selectionEntryGroups", "entryLinks",
                                                      "modifiers", "costs")}
    held = []
    for x in entry.get("selectionEntries", []):
        if x.get("type") == "model" and not unit_profiles(idx, x) and (constraint(x, "min") or 0) == 0 and \
                fallback_unit_profile(idx, x, unit, []) is None:
            # an optional model type with no profile at all (the Wolf Scouts' instigator bolt carbine in "12 Models"):
            # not offered, a legal subset of the size
            print(f"note: D-079: '{unit.get('name')}/{entry.get('name')}/{x.get('name')}': an optional model type "
                  "without a profile, not offered (D-203)", file=sys.stderr)
            continue
        held.append(x)
    dropped = {x.get("id") for x in entry.get("selectionEntries", [])} - {x.get("id") for x in held}
    links = list(entry.get("entryLinks", []))
    if dropped:
        # a count of a model type not offered is 0: its repeats are left out of the modifiers that count it
        held = [without_repeats_of(x, dropped) for x in held]
        links = [without_repeats_of(x, dropped) for x in links]
    out["selectionEntries"] = [x for x in unit.get("selectionEntries", []) if x.get("id") != group.get("id")] + held
    # M201 (D-231): the entry's own groups of model types (none in D-203's form, which size_entries checks)
    out["selectionEntryGroups"] = [x for x in unit.get("selectionEntryGroups", []) if x.get("id") != group.get("id")] \
        + list(entry.get("selectionEntryGroups", []))
    out["entryLinks"] = [x for x in unit.get("entryLinks", []) if x.get("id") != group.get("_link_id")
                         and x.get("targetId") != group.get("id")] + links
    costs = [dict(c) for c in unit.get("costs", [])]
    mods = []
    for m in unit.get("modifiers", []):
        conds = m.get("conditions", [])
        chosen = [c for c in conds if c.get("childId") in ids]
        if not chosen:
            mods.append(m)
            continue
        c = chosen[0]
        if m.get("field") != PTS or m.get("type") != "set" or len(conds) != 1 or \
                m.get("conditionGroups") or m.get("repeats") or c.get("type") != "atLeast" or \
                float(c.get("value", 0)) != 1 or c.get("field") != "selections" or \
                c.get("scope") not in (unit.get("id"), "self", "unit"):
            return None
        if c["childId"] == entry.get("id"):
            for cost in costs:
                if cost.get("typeId") == PTS:
                    cost["value"] = m["value"]
    out["costs"] = costs
    out["modifiers"] = mods
    return out


def without_repeats_of(node: dict, ids: set) -> dict:
    """M181d (D-203): an entry (or link) whose own modifiers' repeats counting any of `ids` are left out; a modifier
    left with no repeat is left out too (it counted only those). Its children are not changed."""
    mods = []
    changed = False
    for m in node.get("modifiers", []):
        reps = m.get("repeats")
        if reps and any(r.get("childId") in ids for r in reps):
            changed = True
            keep = [r for r in reps if r.get("childId") not in ids]
            if keep:
                mods.append({**m, "repeats": keep})
            continue
        mods.append(m)
    return {**node, "modifiers": mods} if changed else node


ENUMERATED_UNITS_CAP = 200000


def enumerate_units(types: list[dict], lo: int, hi: int, limits: list[dict]) -> list[tuple[int, ...]]:
    """M181d (D-203): every unit (models of each type, in `types` order) of lo to hi models within each type's minimum
    and maximum and the limits on model types (unit_limits that count model types). Stops past ENUMERATED_UNITS_CAP
    units: a list longer than the cap is incomplete, and its caller must not read it as every unit."""
    names = [t["name"] for t in types]
    counting = [(l, [names.index(n) for n in (l.get("model_types") or [l["model_type"]])]) for l in limits
                if "model_type" in l or "model_types" in l]
    out: list[tuple[int, ...]] = []

    def rec(i: int, acc: list[int], total: int) -> None:
        if total > hi or len(out) > ENUMERATED_UNITS_CAP:
            return
        if i == len(types):
            if total >= lo and all(sum(acc[j] for j in js) <= limit_size_max(l, total) for l, js in counting):
                out.append(tuple(acc))
            return
        for n in range(types[i]["min"], types[i]["max"] + 1):
            rec(i + 1, acc + [n], total + n)
    rec(0, [], 0)
    return out


def read_sizes(idx: Index, unit: dict, found: tuple[dict, list[dict]], weapons: dict, renames: dict,
               entry_abilities: list, grouped: bool = False):
    """M181d (D-203): the merged model nodes, model types, composition and list_building of a unit whose sizes are
    unit-level entries, or None (with warnings) when the sizes can't be merged as a legal subset. M201 (D-231),
    `grouped`: size_entries' grouped form, each size read with its size_overlay."""
    group, entries = found
    name = unit.get("name", "?")
    sizes = []
    whole = idx
    for e in entries:
        if grouped:
            idx, e = size_overlay(whole, e, {x.get("id") for x in entries})
        u = size_unit(idx, unit, group, e, entries)
        if u is None:
            print(f"warning: D-079: '{name}': a modifier of its size entry '{e.get('name')}' not read (D-203)",
                  file=sys.stderr)
            return None
        nodes: list[dict] = []
        find_models(idx, u, nodes)
        models = [collect_model(idx, m, weapons, ancestry_of(u), u, nodes, renames, entry_abilities) for m in nodes]
        lo, hi = composition(idx, u)
        if any(m["max"] is None for m in models) or not lo:
            print(f"warning: D-079: '{name}/{e.get('name')}': a model type without a maximum (D-203)", file=sys.stderr)
            return None
        for m in models:
            m.pop("_base_text", None)
        lb = read_list_building(idx, u, lo, hi, models, renames, sixth_only=grouped)
        if lb is None:
            print(f"warning: D-079: '{name}/{e.get('name')}': its size has no list_building (D-203)", file=sys.stderr)
            return None
        sizes.append({"entry": e.get("name"), "nodes": nodes, "models": models, "lb": lb, "comp": (lo, hi)})
    return merge_sizes(name, sizes, grouped)


def merge_sizes(name: str, sizes: list[dict], grouped: bool = False):
    """M181d (D-203): see read_sizes. M201 (D-231), `grouped`: the sizes' gaps closed by a limit (gap_limits)."""
    def fail(what: str):
        print(f"warning: D-079: '{name}': {what}; its sizes not merged (D-203)", file=sys.stderr)
        return None
    for sz in sizes:
        units = enumerate_units(sz["models"], *sz["comp"], sz["lb"]["unit_limits"])
        if len(units) > ENUMERATED_UNITS_CAP:
            return fail(f"its size '{sz['entry']}' allows too many units to check")
        if not units:
            return fail(f"its size '{sz['entry']}' allows no unit")
        sz["lo"], sz["hi"] = min(sum(x) for x in units), max(sum(x) for x in units)
        sz["units"] = {tuple(sorted(zip((m["name"] for m in sz["models"]), x))) for x in units}
    sizes.sort(key=lambda sz: sz["lo"])
    if any(a["hi"] >= b["lo"] for a, b in zip(sizes, sizes[1:])):
        return fail("two sizes of the same number of models")
    first = sizes[0]["lb"]
    for sz in sizes[1:]:
        for key in ("max_copies", "copy_surcharge", "allied_points"):
            if (sz["lb"].get(key) if key != "allied_points" else None) != \
                    (first.get(key) if key != "allied_points" else None):
                return fail(f"its sizes' {key} differ")
        if sz["lb"].get("allied_points") or first.get("allied_points"):
            return fail("allied points by size")
    # the model types by name, each the same in every size but its minimum and maximum
    order: list[str] = []
    merged: dict[str, dict] = {}
    wargear: dict[str, dict] = {}
    nodes: dict[str, dict] = {}
    for sz in sizes:
        for m, w, n in zip(sz["models"], sz["lb"]["wargear"], sz["nodes"]):
            if m["name"] not in merged:
                order.append(m["name"])
                merged[m["name"]] = dict(m)
                wargear[m["name"]] = w
                nodes[m["name"]] = n
                continue
            loose = ("min", "max", "default_weapons") if grouped else ("min", "max")
            same = {k: v for k, v in m.items() if k not in loose}
            if same != {k: v for k, v in merged[m["name"]].items() if k not in loose} or \
                    w != wargear[m["name"]]:
                return fail(f"its model type '{m['name']}' differs between sizes")
            if grouped and sorted(m["default_weapons"]) != sorted(merged[m["name"]]["default_weapons"]):
                # M201 (D-231): its default weapons differ between sizes while its wargear is the same (the Death Korps
                # Watchmaster of the 20-model size: its "Chainsword" group's default is the 10-model size's entry, an id
                # not in its own group, so collect_model reads no chainsword): the defaults the wargear's own slots
                # give, where one size's reading agrees with them
                own = sorted(w["fixed"] + [x for sl in w["slots"] for o in sl["options"] if o["name"] == sl["default"]
                                           for x in o["weapons"]])
                agree = [d for d in (m["default_weapons"], merged[m["name"]]["default_weapons"]) if sorted(d) == own]
                if not agree:
                    return fail(f"its model type '{m['name']}' has default weapons that differ between sizes")
                print(f"note: D-079: '{name}/{m['name']}': default weapons {agree[0]}, as its wargear's slots give "
                      "them in every size (D-231)", file=sys.stderr)
                merged[m["name"]]["default_weapons"] = agree[0]
    for t in order:
        counts = [next((m for m in sz["models"] if m["name"] == t), None) for sz in sizes]
        merged[t]["min"] = min(m["min"] if m else 0 for m in counts)
        merged[t]["max"] = max(m["max"] if m else 0 for m in counts)
    # limits: the weapon and option limits the same in every size; the model-type limits each size's below the next
    # size's models (the largest size's as they stand); each model type's own maximum per size likewise
    def plain(l: dict) -> bool:
        return "model_type" not in l and "model_types" not in l
    weapon_limits = [l for l in sizes[0]["lb"]["unit_limits"] if plain(l)]
    limits = list(weapon_limits)
    for i, sz in enumerate(sizes):
        if sorted(map(json.dumps, (l for l in sz["lb"]["unit_limits"] if plain(l)))) != \
                sorted(map(json.dumps, weapon_limits)):
            return fail("its sizes' weapon limits differ")
        last = i == len(sizes) - 1
        nxt = None if last else sizes[i + 1]["lo"]
        for l in sz["lb"]["unit_limits"]:
            if plain(l):
                continue
            if last:
                limits.append(l)
            elif "below_models" in l or "per_models" in l:
                return fail("a size's limit on model types that depends on the unit's size")
            else:
                ns = l.get("model_types") or [l["model_type"]]
                most = sum(merged[x]["max"] for x in ns)
                if l["max"] < most:
                    limits.append({**{k: l[k] for k in ("model_type", "model_types") if k in l}, "max": most,
                                   "below_models": {"models": nxt, "max": l["max"]}})
        if not last:
            for t in order:
                own = next((m["max"] for m in sz["models"] if m["name"] == t), 0)
                if own < merged[t]["max"]:
                    limits.append({"model_type": t, "max": merged[t]["max"],
                                   "below_models": {"models": nxt, "max": own}})
    types = [merged[t] for t in order]
    if grouped:
        limits += gap_limits(order, types, sizes)
    allowed = set().union(*(sz["units"] for sz in sizes))
    units = enumerate_units(types, 0, sum(t["max"] for t in types), limits)
    if len(units) > ENUMERATED_UNITS_CAP:
        # an incomplete list would leave units unchecked: the merged reading could allow one no size allows
        return fail("its merged reading allows too many units to check")
    units = [x for x in units if sum(x) >= sizes[0]["lo"]]
    for x in units:
        size = next((sz for sz in sizes if sz["lo"] <= sum(x) <= sz["hi"]), None)
        if size is None:
            return fail(f"its merged reading allows a unit of {sum(x)} models, no size's")
        own = {m["name"] for m in size["models"]}
        if any(c and n not in own for n, c in zip(order, x)):
            return fail(f"its merged reading allows a model type in a size without it")
        if tuple(sorted((n, c) for n, c in zip(order, x) if n in own)) not in size["units"]:
            return fail(f"its merged reading allows a unit no size allows: {dict(zip(order, x))}")
    reached = {next(sz["entry"] for sz in sizes if sz["lo"] <= sum(x) <= sz["hi"]) for x in units}
    if len(reached) != len(sizes):
        return fail(f"its merged reading reaches only the sizes {sorted(reached)}")
    lo, hi = min(sum(x) for x in units), max(sum(x) for x in units)
    points = [b for sz in sizes for b in sz["lb"]["points"]]
    if any(a["min_models"] >= b["min_models"] for a, b in zip(points, points[1:])) or points[0]["min_models"] != lo:
        return fail(f"its sizes' points {points} don't follow each other")
    lb = {"points": points}
    for key in ("copy_surcharge", "max_copies"):
        if key in first:
            lb[key] = first[key]
    lb["wargear"] = [wargear[t] for t in order]
    lb["unit_limits"] = limits
    print(f"note: D-079: '{name}': its sizes {[sz['entry'] for sz in sizes]} read as one datasheet of {lo}-{hi} "
          f"models (D-203)", file=sys.stderr)
    return [nodes[t] for t in order], types, (lo, hi), lb


def gap_limits(order: list[str], types: list[dict], sizes: list[dict]) -> list[dict]:
    """M201 (D-231): a unit's sizes with a gap between them (the Cadian Shock Troops' 10 and 20 models, a group of
    exactly 9 or 18 troopers in each): for each size but the largest, every model type counted together is at most
    that size's most models below the next size's least, so the merged reading allows no unit of a size between them
    (merge_sizes still checks every unit it allows against the sizes' own readings)."""
    out = []
    for a, b in zip(sizes, sizes[1:]):
        if a["hi"] + 1 < b["lo"]:
            out.append({"model_types": list(order), "max": sum(t["max"] for t in types),
                        "below_models": {"models": b["lo"], "max": a["hi"]}})
    # the largest size's own minimum of a model type above the merged one (its 2 Sergeants against the 10-model size's
    # 1): the engine's limits are maxima, so the other model types together are at most its most models less that
    # minimum from its least models on (below them, as many as they can be)
    top = sizes[-1]
    for t in types:
        own = next((m["min"] for m in top["models"] if m["name"] == t["name"]), 0)
        others = [x for x in order if x != t["name"]]
        if own <= t["min"] or not others:
            continue
        key = {"model_types": others} if len(others) > 1 else {"model_type": others[0]}
        most = sum(x["max"] for x in types if x["name"] != t["name"])
        out.append({**key, "max": top["hi"] - own, "below_models": {"models": top["lo"], "max": most}})
    return out


# ---------------------------------------------------------------------------------------------------
# D-079: list-building data: points by unit size, the copy surcharge, copy limits, wargear slots and
# limits. Anything in scope that matches no pattern below is reported, and the datasheet then gets no
# list_building at all (partial list rules would let a builder accept armies BSData refuses).
# ---------------------------------------------------------------------------------------------------

PTS = "51b2-306e-1021-d207"                    # the "pts" cost type
INCURSION = "d62d-db22-4893-4bc0"              # battle size "1. Incursion (1000 Point limit)"
STRIKE_FORCE = "baf8-997f-e323-a090"           # battle size "2. Strike Force (2000 Point limit)" (M136, D-138)
OTHER_FORCES = {"1d6e-2579-8e7f-1ed4",         # Boarding Actions
                "cac3-71d1-ea4b-795d"}         # Crusade Force
# D-079: subtrees that hold no weapon option of the datasheet; checked to cost 0 and hold no weapon.
NON_WEAPON_SUBTREES = {"mark of chaos", "chaos icon", "unholy patronage upgrade", "warlord", "chaos boons",
                       "weapon upgrades"}
DISPLAY_FIELDS = {"name", "annotation", "category", "info", "add-info", "page"}
SCOPE_KEYWORDS = {"parent", "self", "model", "unit", "force", "roster", "ancestor", "root-entry",
                  "primary-catalogue", "model-or-unit", "upgrade"}


# M166 (D-172): "Enhancements - Upgrades" (an Upgrade enhancement's link on the datasheet, 25.04) is the roster data's,
# skipped by the list reader like "Enhancements" (its abilities stay the datasheet's entry abilities).
LB_ENHANCEMENTS = {"enhancements", "enhancements - upgrades"}


def lb_skipped(name: str) -> bool:
    key = name.strip().lower()
    return key in SKIPPED_SUBTREES or key in NON_WEAPON_SUBTREES or key in LB_ENHANCEMENTS


def crusade_content(node: "LNode") -> bool:
    """M172 (D-179): an upgrade BSData marks "Crusade content" (the Terminator Honours upgrade on 64 Space Marines
    entries): another game mode, skipped like the "Crusade" subtrees once checked to cost no points."""
    return node.type == "upgrade" and any(str(src.get("comment", "")).startswith("Crusade content")
                                          for src in (node.raw, node.link))


def joined(names: list[str]) -> str:
    return names[0] if len(names) == 1 else ", ".join(names[:-1]) + " and " + names[-1]


def flat_conditions(m: dict) -> list[dict]:
    out = list(m.get("conditions", []))
    for g in m.get("conditionGroups", []):
        out += flat_conditions(g)
    return out


class LNode:
    """D-079: an entry or group as reached, with the link that reached it: the link's own constraints,
    modifiers, costs and children count too."""

    def __init__(self, idx: Index, raw: dict, link: dict | None = None):
        self.idx, self.raw, self.link = idx, raw, link or {}
        self.name = raw.get("name", "")
        self.id = raw.get("id")
        self.link_id = self.link.get("id")
        self.cons = self.link.get("constraints", []) + raw.get("constraints", [])
        self.mods = self.link.get("modifiers", []) + raw.get("modifiers", [])
        self.modgroups = self.link.get("modifierGroups", []) + raw.get("modifierGroups", [])
        self.type = raw.get("type")
        self.is_group = self.type not in ("upgrade", "model", "unit")
        self.hidden = bool(raw.get("hidden") or self.link.get("hidden"))
        self.missing = "_missing" in raw   # an entry link whose target isn't in the catalogues

    def pts(self) -> float:
        for src in (self.link, self.raw):  # D-079: an entry link's own pts replace the target's
            for c in src.get("costs", []):
                if c.get("typeId") == PTS:
                    return float(c.get("value", 0))
        return 0.0

    def _resolve(self, l: dict) -> "LNode":
        t = self.idx.by_id.get(l.get("targetId"))
        return LNode(self.idx, t if t is not None else {"name": l.get("name", "?"), "_missing": True}, l)

    def kids(self) -> list["LNode"]:
        out = []
        for key in ("selectionEntries", "selectionEntryGroups"):
            for src in (self.raw, self.link):
                out += [LNode(self.idx, e) for e in src.get(key, [])]
        for src in (self.raw, self.link):
            out += [self._resolve(l) for l in src.get("entryLinks", [])]
        return out

    def bound(self, kind: str) -> int | None:
        for c in self.cons:
            if c.get("type") == kind and c.get("field") == "selections" and c.get("scope") == "parent":
                return int(float(c["value"]))
        return None

    def weapon(self) -> bool:
        cands = list(self.raw.get("profiles", []))
        cands += [self.idx.deref(l) for l in self.raw.get("infoLinks", []) if l.get("type") == "profile"]
        # M201 (D-231): a profile type shaped like a weapon (the C'tan Powers) is a weapon, as in weapon_from_entry.
        return any(weapon_shaped(p).get("typeName") in WEAPON_TYPES for p in cands)


def find_model_lnodes(idx: Index, raw: dict, out: list[LNode]) -> None:
    """The model types in find_models' order (D-070), with the links that reached them."""
    entries = [LNode(idx, e) for e in raw.get("selectionEntries", [])]
    entries += [LNode(idx, idx.by_id[l["targetId"]], l) for l in raw.get("entryLinks", [])
                if l.get("targetId") in idx.by_id]
    groups = [LNode(idx, g) for g in raw.get("selectionEntryGroups", [])]
    for e in entries:
        if e.type == "model":
            out.append(e)
    for g in entries + groups:
        if g.is_group and not skipped(g.raw):
            find_model_lnodes(idx, g.raw, out)


class ListReader:
    def __init__(self, idx: Index, unit: dict, model_nodes: list[LNode], model_types: list[dict],
                 renames: dict | None = None):
        self.idx = idx
        self.renames = renames or {}
        self.unit = LNode(idx, unit)
        self.uid = unit["id"]
        self.single = unit.get("type") == "model"
        self.model_nodes = model_nodes
        self.model_types = model_types
        self.unread: list[str] = []
        self.model_points = False   # M166 (D-172): the points are the model type's own, per model
        self.dropped_cons: set[str] = set()
        self.cost_types = {o["id"] for o in idx.by_id.values()
                           if isinstance(o, dict) and "defaultCostLimit" in o and o.get("id")}
        self.unit_limits: list[dict] = []
        self.per_model: dict[str, list[dict]] = {}
        self.handled: set[int] = set()         # M172 (D-179): modifiers and groups read_pools has read
        self.min_changes: dict[str, int] = {}  # M172 (D-179): model types' minimums lowered, applied on success
        self.dropped: set[str] = set()         # M172 (D-179): entries not offered (an exclusion read strictly)
        # M172 (D-179): read_pools and read_exclusions run only in a second pass, for a datasheet the reader can't read
        # without them, so a datasheet read before M172 is read exactly as before
        self.second_pass = False
        # M181c (D-200): the forms of M181c run only in a third pass, for a datasheet the first two can't read, so every
        # datasheet read before M181c is read exactly as before
        self.third_pass = False
        # M185 (D-211): the forms of M185 run only in a fourth pass, for a datasheet the first three can't read
        self.fourth_pass = False
        self.identical: list[tuple[tuple[str, str], str]] = []   # M185 (D-211): equipped-identically errors, where
        # M181d (D-203): the forms of M181d run only in a fifth pass, for a datasheet the first four can't read, so
        # every datasheet read before M181d is read exactly as before
        self.fifth_pass = False
        # M201 (D-231): the forms of M201 run only in a sixth pass, for a datasheet the first five can't read, so every
        # datasheet read before M201 is read exactly as before
        self.sixth_pass = False
        self.unoffered_teams: set[str] = set()   # M201 (D-231): find_unoffered_teams
        self.carriers: dict[str, set[str]] = {}
        self._index_carriers(self.unit, 0)
        # M181c (D-200): weapons a unit limit counts by name over several entries, with the most a unit of the
        # composition's minimum may carry (by the limit)
        self.by_name: dict[str, int] = {}
        self.comp: tuple[int, int] | None = None
        # M181d (D-203): copy limits a model type's maximum in the army sets (roster_cap)
        self.roster_caps: list[int] = []
        # M181d (D-203): model types not offered (unoffered_model)
        self.unoffered: list[str] = []
        # M181d (D-203): a group's maximum weighted per model type: its cap, its model types and the extra weights
        self.weighted: dict[str, tuple[int, list[str], dict[str, int]]] = {}

    def wname(self, model: LNode, e: LNode) -> str:
        """M136 (D-138): the weapon key collect_model wrote this entry of this model type under."""
        return self.renames.get((model.id, e.id, e.link_id), e.name)

    def fail(self, where: str, what: str) -> None:
        self.unread.append(f"{where}: {what}")

    def _index_carriers(self, node: LNode, depth: int) -> None:
        """Every weapon entry in the unit, by weapon name (a unit limit counts a weapon by name only when
        every carrier of that name is the same BSData entry)."""
        for k in node.kids():
            if lb_skipped(k.name) or crusade_content(k):
                continue
            if k.missing:
                self.fail(f"{self.unit.name}/{k.name}", "an entry link to a missing target")
            if not k.is_group and k.weapon():
                self.carriers.setdefault(k.name, set()).add(k.id)
            if depth < 32:
                self._index_carriers(k, depth + 1)

    # -- scopes and the modifiers that are not list rules --------------------------------------------
    def own_ids(self) -> set[str]:
        return {self.uid} | {m.id for m in self.model_nodes}

    def other_datasheet(self, scope) -> bool:
        if not scope or scope in SCOPE_KEYWORDS or scope in self.own_ids():
            return False
        n = self.idx.by_id.get(scope)
        return isinstance(n, dict) and n.get("type") in ("unit", "model")

    def unit_scope(self, scope) -> bool:
        return scope in (self.uid, "unit")

    def dropped_modifier(self, m: dict, extra=()) -> bool:
        """D-079: other game modes, display, profile changes, Crusade / Enhancements, other datasheets."""
        conds = flat_conditions(m) + list(extra)
        if any(c.get("childId") in OTHER_FORCES for c in conds):
            return True
        f = m.get("field")
        if f in DISPLAY_FIELDS or "affects" in m:
            return True
        if f in self.dropped_cons or f in (self.cost_types - {PTS}):
            return True
        if f in ("error", "warning") and conds and all(self.other_datasheet(c.get("scope")) for c in conds):
            return True
        if self.fifth_pass and self.crusade_variant_condition(m):
            return True
        if self.sixth_pass and self.one_enhancement_error(m):
            return True
        if self.sixth_pass and self.unoffered_teams and self.needs_unoffered_team(m, extra):
            return True
        return False

    def needs_unoffered_team(self, m: dict, extra=()) -> bool:
        """M201 (D-231): a modifier that holds only while an entry unoffered_team leaves out is selected (the Recon
        Squad's "9 Recon Troopers" set to 8, its long-las maximum set to 1 and the error of 2 long-las with the Weapons
        Team): one of the conditions that must all hold is "at least 1" of it. The entry is never selected, so the
        modifier never applies."""
        def needs(conds: list[dict], groups: list[dict]) -> bool:
            if any(c.get("childId") in self.unoffered_teams and c.get("field") == "selections" and
                   (c.get("type") == "atLeast" and float(c.get("value", 0)) >= 1 or
                    c.get("type") == "greaterThan" and float(c.get("value", 0)) >= 0) for c in conds):
                return True
            return any(g.get("type") == "and" and needs(g.get("conditions", []), g.get("conditionGroups", []))
                       for g in groups)
        return not m.get("repeats") and needs(list(m.get("conditions", [])) + list(extra), m.get("conditionGroups", []))

    def find_unoffered_teams(self, node: LNode, depth: int) -> None:
        """M201 (D-231): an optional unit-level upgrade that costs nothing and holds only model entries that are none of
        the datasheet's model types (the Cadian Recon Squad's "Weapons Team": a missile launcher trooper and a laspistol
        trooper taken together, which the datasheet's model types, read from the groups, don't hold). The format can't
        say "both or neither", so it is not offered, a legal subset of the unit (D-179's practice); the modifiers that
        need it (needs_unoffered_team) never apply. Only for an upgrade with no constraint but its own maximum and no
        modifier."""
        if depth > 32:
            return
        types = {mt["name"] for mt in self.model_types} | {n.id for n in self.model_nodes}
        for k in node.kids():
            if lb_skipped(k.name) or crusade_content(k):
                continue
            if k.is_group:
                self.find_unoffered_teams(k, depth + 1)
                continue
            if k.type != "upgrade" or k.hidden or k.pts() != 0 or (k.bound("min") or 0) > 0 or k.weapon() or \
                    k.mods or k.modgroups or any(c.get("type") != "max" for c in k.cons):
                continue
            held = [x for x in k.kids() if not (lb_skipped(x.name) or crusade_content(x))]
            if not held or any(x.type != "model" or x.name in types or x.id in types or x.pts() != 0 for x in held):
                continue
            self.unoffered_teams.add(k.id)
            print(f"note: D-079: '{self.unit.name}/{k.name}': an optional unit-level upgrade of models taken together "
                  f"({joined([x.name for x in held])}), none of them a model type; not offered (D-231)",
                  file=sys.stderr)

    def matched_play(self, m: dict) -> dict:
        """M201 (D-231): a unit modifier whose conditions are one "and" group of plain conditions, some of them that the
        force is not another game mode's ("notInstanceOf" a Crusade force: the Tempestus Scions' Incursion copy limit
        of 2): those always hold in matched play, so the modifier is read with the others as its plain conditions (the
        first pass's dropped_modifier drops any modifier that names another game mode, which would drop this one)."""
        groups = m.get("conditionGroups", [])
        if m.get("conditions") or m.get("repeats") or len(groups) != 1 or m.get("field") == "hidden":
            return m   # a hide of the datasheet is visibility_modifier's, read as before
        g = groups[0]
        conds = g.get("conditions", [])
        if g.get("type") != "and" or g.get("conditionGroups") or g.get("localConditionGroups"):
            return m
        other = [c for c in conds if c.get("childId") in OTHER_FORCES]
        rest = [c for c in conds if c.get("childId") not in OTHER_FORCES]
        if not other or not rest or any(c.get("type") != "notInstanceOf" for c in other):
            return m
        out = {k: v for k, v in m.items() if k != "conditionGroups"}
        out["conditions"] = rest
        print(f"note: D-079: {self.unit.name}: a modifier's conditions that the force is not another game mode's "
              "always hold in matched play (D-231)", file=sys.stderr)
        return out

    def one_enhancement_error(self, m: dict) -> bool:
        """M201 (D-231): an error added when the selection holds 2 or more of the Enhancements cost (the Astra Militarum
        characters' "Can only take 1 Enhancement per character."): its one plain condition counts the Enhancements cost
        type over any child of the selection itself. 25.04's "No unit (including attached units) can have more than one
        enhancement" is the army list's own form (format 2's one "enhancement" per unit, D-141), so the error can never
        hold in a list the engine reads: dropped."""
        if m.get("field") != "error" or m.get("type") != "add" or m.get("conditionGroups") or m.get("repeats"):
            return False
        conds = m.get("conditions", [])
        return len(conds) == 1 and conds[0].get("field") == ENHANCEMENT_COST and conds[0].get("childId") == "any" and \
            conds[0].get("scope") == "self" and conds[0].get("type") == "atLeast" and float(conds[0].get("value", 0)) == 2

    def crusade_variant_condition(self, m: dict) -> bool:
        """M181d (D-203): a modifier that holds only with a Crusade variant of a datasheet in the army (the Emperor's
        Champion's copy limit set to 0, and its error, with "Emperor's Champion (Anointed)" in the roster): the Crusade
        variant is never in a matched play army (D-138 excludes it), so the modifier never applies. Read only when the
        modifier's plain conditions (all of which must hold) include "at least one" of such an entry."""
        if m.get("conditionGroups") or m.get("repeats"):
            return False
        for c in m.get("conditions", []):
            entry = self.idx.by_id.get(c.get("childId"))
            if not isinstance(entry, dict) or entry.get("type") not in ("unit", "model") or \
                    exclusion(None, entry) != "Crusade" or c.get("field") != "selections":
                continue
            v = float(c.get("value", 0))
            if c.get("type") == "atLeast" and v >= 1 or c.get("type") == "greaterThan" and v >= 0:
                print(f"note: D-079: {self.unit.name}: a modifier that needs the Crusade variant "
                      f"'{entry.get('name')}' in the army; never applied (D-203)", file=sys.stderr)
                return True
        return False

    def detachment_group(self, g: dict) -> bool:
        """M166 (D-172): a modifier group each of whose modifiers holds only with a detachment chosen in the force (the
        Tyranid Warriors' "Warrior Bioform Onslaught modifiers": BATTLELINE and their copy limits): that detachment's
        muster rule (M168), not the unit's list."""
        mods = g.get("modifiers", [])
        if not mods or g.get("modifierGroups"):
            return False
        dets = self.idx.detachment_entries()
        return all(any(c.get("childId") in dets and c.get("type") == "atLeast" and c.get("scope") in ("force", "roster")
                       for c in flat_conditions(m) + flat_conditions(g)) for m in mods)

    def check_modgroups(self, node: LNode, where: str, skip: set[int] | frozenset = frozenset()) -> None:
        for g in node.modgroups:
            if id(g) in skip or (self.third_pass and id(g) in self.handled):
                continue
            if self.detachment_group(g):
                print(f"note: D-079: '{where}': a detachment's modifier group, left to its muster rule (D-172)",
                      file=sys.stderr)
                continue
            extra = flat_conditions(g)
            associations = any(c.get("field") == "associations" for c in extra)  # leader attachments
            if g.get("modifierGroups"):
                self.fail(where, "nested modifier groups")
            for m in g.get("modifiers", []):
                if not associations and not self.dropped_modifier(m, extra):
                    self.fail(where, f"modifier {m}")

    def dropped_constraint(self, c: dict) -> bool:
        """Constraints on Crusade / Enhancement cost types and on leader associations."""
        if c.get("field") in (self.cost_types - {PTS}) or c.get("field") == "associations":
            self.dropped_cons.add(c.get("id"))
            return True
        return False

    def skipped_ok(self, node: LNode, where: str) -> bool:
        """D-079: True for a skipped subtree, after checking that it costs no points (Enhancements: only
        when optional) and, for a non-weapon subtree, that it holds no weapon."""
        if self.fourth_pass and self.crusade_gated(node):
            # M185 (D-211): an upgrade shown only once a Crusade entry is taken (the Tachyon Field Phase Inducer upgrade
            # on twelve Necrons CHARACTERs' weapons, shown by its Crusade Relic): another game mode, skipped like
            # Crusade content (it costs no points and gives no weapon)
            print(f"note: D-079: '{where}': shown only with a Crusade entry; skipped (D-211)", file=sys.stderr)
            return True
        if not lb_skipped(node.name) and not crusade_content(node) and not (self.fifth_pass and self.crusade_tied(node)):
            return False
        key = node.name.strip().lower()
        pts, weapons, seen = [], [], set()

        def walk(o):
            if isinstance(o, dict):
                if any(c.get("typeId") == PTS and float(c.get("value", 0)) != 0 for c in o.get("costs", [])) or \
                        any(m.get("field") == PTS for m in o.get("modifiers", [])):
                    pts.append(o.get("name"))
                if "typeName" in o and weapon_shaped(o).get("typeName") in WEAPON_TYPES:  # M201 (D-231)
                    weapons.append(o.get("name"))
                for k, v in o.items():
                    if k == "targetId" and isinstance(v, str) and v in self.idx.by_id:
                        if v not in seen:
                            seen.add(v)
                            walk(self.idx.by_id[v])
                    else:
                        walk(v)
            elif isinstance(o, list):
                for v in o:
                    walk(v)
        walk(node.raw)
        walk(node.link)
        if key in LB_ENHANCEMENTS:
            if (node.bound("min") or 0) > 0:
                self.fail(where, "a required Enhancements group")
        elif pts:
            self.fail(where, f"skipped subtree '{node.name}' costs points ({pts[:3]})")
        if key in NON_WEAPON_SUBTREES and weapons:
            self.fail(where, f"skipped subtree '{node.name}' holds weapons ({weapons[:3]})")
        return True

    def identical_error(self, m: dict) -> tuple[str, str] | None:
        """M185 (D-211): an error added while the unit has at least one of each of two entries ("All models must be
        equipped identically", "All models must have the same weapons"): the two entry ids, or None."""
        groups = m.get("conditionGroups", [])
        if m.get("field") != "error" or m.get("type") != "add" or m.get("conditions") or m.get("repeats") or \
                len(groups) != 1:
            return None
        g = groups[0]
        conds = g.get("conditions", [])
        if g.get("type") != "and" or g.get("conditionGroups") or g.get("localConditionGroups") or len(conds) != 2:
            return None
        if not all(c.get("field") == "selections" and c.get("type") == "atLeast" and float(c.get("value", 0)) == 1
                   and c.get("scope") in (self.uid, "self", "unit") and c.get("childId") for c in conds):
            return None
        return conds[0]["childId"], conds[1]["childId"]

    def crusade_gated(self, node: LNode) -> bool:
        """M185 (D-211): an upgrade with no points, no weapon and no children, hidden while no Crusade entry is taken
        (its one "hidden" modifier counts only Crusade's entries: Index.crusade_entries)."""
        if node.is_group or node.type != "upgrade" or node.pts() != 0 or node.weapon() or node.kids():
            return False
        hide = [m for m in node.mods if m.get("field") == "hidden" and str(m.get("value")).lower() == "true"]
        return len(hide) == 1 and crusade_count_hides(hide[0], self.idx) is True

    # -- the unit ---------------------------------------------------------------------------------
    def read(self, comp_min: int, comp_max: int) -> dict | None:
        u = self.unit
        self.size_range = (comp_min, comp_max)   # M181d (D-203): read by size_gap, before self.comp is set
        base = next((int(float(c["value"])) for c in u.raw.get("costs", []) if c.get("typeId") == PTS), None)
        # M181c (D-200): a unit cost of 0 with its one model type's own cost (the Hellflayers' 80 a model) is read as no
        # unit cost
        per_model = self.per_model_points(comp_min, comp_max) if base is None or (self.third_pass and base == 0) \
            else None
        if per_model is not None:
            # M166 (D-172): no unit cost, its one model type's own (the Carnifexes' 90 a model): a bracket per size.
            base = comp_min * per_model
            self.model_points = True
        elif base is None:
            self.fail(u.name, "no pts cost")
        if self.sixth_pass:
            u.mods = [self.matched_play(m) for m in u.mods]
        if self.sixth_pass and not self.single:
            self.find_unoffered_teams(u, 0)
        copies_id, copies, incursion = None, None, None
        copy_caps: list[int] = []   # M181c (D-200): a second copy limit of the army, read as a cap
        for c in u.cons:
            if self.dropped_constraint(c):
                continue
            # M136 (D-138): an EPIC HERO's "max 1" is scoped to the roster: one army, so the same limit.
            # M164 (D-170): or scoped to the entry's parent (the force it is selected in: Chaos Spawn), counting the
            # unit's own selections only.
            copy_like = (c.get("field") == "selections" and c.get("type") == "max"
                         and (c.get("scope") in ("force", "roster")
                              or (c.get("scope") == "parent" and not c.get("includeChildSelections"))))
            if copy_like and copies_id is None:
                copies_id, copies = c.get("id"), int(float(c["value"]))
            elif copy_like and self.third_pass and c.get("scope") in ("force", "roster"):
                # M181c (D-200): two copy limits, one of the roster and one of the force (the Armigers' 6 and 3): the
                # army is one force, so both bind; the force's is the one its modifiers change, the other a cap
                if c.get("scope") == "force" and any(m.get("field") == c.get("id") for m in u.mods):
                    copy_caps.append(copies)
                    copies_id, copies = c.get("id"), int(float(c["value"]))
                else:
                    copy_caps.append(int(float(c["value"])))
            else:
                self.fail(u.name, f"constraint {c}")
        brackets, surcharge, strike_force = [], None, None
        if per_model is not None:
            brackets = [{"min_models": n, "points": n * per_model} for n in range(comp_min + 1, comp_max + 1)]
        exact: list[int] = []   # M166 (D-172): the "equalTo" brackets below the composition's maximum
        ranged: list[tuple[int, int]] = []   # M181c (D-200): the brackets of a lower and an upper count (from, to)
        allied: tuple[str, int] | None = None   # M181c (D-200): another catalogue's army: its name and the change
        steps: list[tuple[int, int]] = []   # M185 (D-211): (from how many models, the points added)
        multiplied: list[tuple[int, float]] = []   # M181d (D-203): the points multiplied from N models (N, factor)
        allied_set: tuple[str, int] | None = None  # M181d (D-203): another catalogue's army: its name and its points
        # M181d (D-203): points set by counts of the unit's pools of model types (the Wolf Guard Headtakers' 3-6
        # Headtakers and their Hunting Wolves): every points set read together, once the wargear is read
        pool_mods = [m for m in u.mods if m.get("field") == PTS and m.get("type") == "set" and
                     not self.dropped_modifier(m)] if self.fifth_pass else []
        if not any(self.pool_conditions(m, needs_pool=True) for m in pool_mods):
            pool_mods = []
        for m in u.mods:
            if self.dropped_modifier(m) or self.visibility_modifier(m) or any(m is x for x in pool_mods):
                continue
            conds = m.get("conditions", [])
            plain = not m.get("conditionGroups") and not m.get("repeats") and len(conds) == 1
            c = conds[0] if plain else {}
            # M136 (D-138): a size bracket scoped to the unit or to "self" (the same selection); "equalTo" the
            # composition's maximum is the top bracket.
            if (plain and m.get("field") == PTS and m.get("type") == "set"
                    and (c.get("childId") == "model" or self.models_group(c.get("childId")))
                    and c.get("field") == "selections"
                    and (c.get("scope") in (self.uid, "self") or self.third_pass and c.get("scope") == "unit-self")
                    and c.get("type") in ("atLeast", "greaterThan", "equalTo")):
                n = int(float(c["value"])) + (1 if c["type"] == "greaterThan" else 0)
                brackets.append({"min_models": n, "points": int(float(m["value"]))})
                if c["type"] == "equalTo" and n < comp_max:
                    exact.append(n)   # M166 (D-172): read as a bracket when the next one starts at n + 1
            elif self.third_pass and m.get("field") == PTS and m.get("type") in ("increment", "decrement") and \
                    (cat := self.other_army_catalogue(m)) is not None and allied is None:
                # M181c (D-200): the points in an army of another catalogue (the Agents of the Imperium as allies,
                # Wahapedia's "Assigned Agent": the Inquisitor's 55 and 65)
                allied = (cat, int(float(m["value"])) * (1 if m["type"] == "increment" else -1))
            elif self.third_pass and m.get("field") == PTS and m.get("type") == "set" and \
                    (rng := self.bracket_range(m)) is not None:
                # M181c (D-200): a size bracket of an "and" of a lower and an upper count (the Sword Brethren's 250 from
                # 6 to 9 models): read when the next bracket starts where it ends
                brackets.append({"min_models": rng[0], "points": int(float(m["value"]))})
                ranged.append(rng)
            elif self.fourth_pass and plain and m.get("field") == PTS and m.get("type") == "increment" and \
                    c.get("childId") == "model" and c.get("field") == "selections" and \
                    c.get("scope") in (self.uid, "self", "unit-self") and c.get("type") in ("atLeast", "greaterThan"):
                # M185 (D-211): the points stepped up by model count (the Lokhust Heavy Destroyers' 50, +50 from 2
                # models, +65 from 3: Wahapedia's 50, 100 and 165): each step a bracket of the sum so far
                steps.append((int(float(c["value"])) + (1 if c["type"] == "greaterThan" else 0), int(float(m["value"]))))
            elif self.fourth_pass and (pair := self.identical_error(m)) is not None:
                self.identical.append((pair, u.name))
            elif self.fifth_pass and m.get("field") == PTS and m.get("type") == "multiply" and \
                    (n := self.size_count(m)) is not None:
                # M181d (D-203): the unit's points multiplied from a number of models (the Inquisitorial Agents' 50,
                # x 2 from 7 models): a size bracket at that cost
                multiplied.append((n, float(m["value"])))
            elif self.fifth_pass and m.get("field") == PTS and m.get("type") == "set" and \
                    (cat := self.other_army_catalogue(m)) is not None and allied is None and allied_set is None:
                # M181d (D-203): the points set in an army of another catalogue (the Inquisitorial Agents' 60)
                allied_set = (cat, int(float(m["value"])))
            elif self.fifth_pass and m.get("field") == "error" and self.vacuous_association_error(m):
                pass
            elif m.get("field") == PTS and m.get("type") == "increment" and self.surcharge_shape(m):
                k = m["conditionGroups"][0]["localConditionGroups"][0]["value"]
                surcharge = {"earlier_copies": int(float(k)), "points": int(float(m["value"]))}
            elif self.fifth_pass and m.get("field") == PTS and m.get("type") == "increment" and \
                    (keyword := self.shared_surcharge_keyword(m)) is not None:
                # M181d (D-203): a copy surcharge counting a category several datasheets share (the four Soul
                # Grinders): the earlier copies are the units of any datasheet with that keyword
                k = m["conditionGroups"][0]["localConditionGroups"][0]["value"]
                surcharge = {"earlier_copies": int(float(k)), "points": int(float(m["value"])), "keyword": keyword}
            elif (plain and copies_id and m.get("field") == copies_id and m.get("type") == "set"
                    and c.get("childId") == INCURSION and c.get("scope") in ("roster", "force")
                    and c.get("type") == "atLeast" and float(c.get("value", 0)) == 1):
                incursion = int(float(m["value"]))   # M136 (D-138): scoped to the force too
            elif copies_id and m.get("field") == copies_id and m.get("type") == "set" and \
                    self.incursion_unless_detachment(m):
                # M166 (D-172): the Incursion limit unless a detachment is chosen (the Tyranid Warriors' 2, 3 in Warrior
                # Bioform Onslaught, whose muster rule waits for M168): the limit without it, the stricter.
                incursion = int(float(m["value"]))
                print(f"note: D-079: {u.name}: Incursion's copy limit {incursion} read without its detachment's "
                      "exception (D-172)", file=sys.stderr)
            elif copies_id and m.get("field") == copies_id and (m.get("type") == "set" and self.detachment_exception(m)
                                                                 or m.get("type") == "multiply" and self.detachment_only(m)):
                how = "times" if m.get("type") == "multiply" else "of"
                print(f"note: D-079: {u.name}: a copy limit {how} {m.get('value')} with a detachment, left to its "
                      "muster rule (D-172)", file=sys.stderr)
            elif (plain and copies_id and m.get("field") == copies_id and m.get("type") == "set"
                    and c.get("childId") == STRIKE_FORCE and c.get("scope") in ("roster", "force")
                    and c.get("type") == "atLeast" and float(c.get("value", 0)) == 1):
                strike_force = int(float(m["value"]))   # M136 (D-138): 25.03, the default battle size's own limit
            else:
                self.fail(u.name, f"modifier {m}")
        self.check_modgroups(u, u.name)
        if steps:
            if brackets or per_model is not None:
                self.fail(u.name, "points stepped by model count beside other size brackets")
            for n in sorted({n for n, _ in steps}):
                brackets.append({"min_models": n, "points": base + sum(v for k, v in steps if k <= n)})
            print(f"note: D-079: {u.name}: points stepped by model count, read as brackets {brackets} (D-211)",
                  file=sys.stderr)
        if copies is None:
            # M136 (D-138): BSData gives this datasheet no copy limit: 25.03's unit limit from its keywords (3, 2 at
            # Incursion; doubled for BATTLELINE and DEDICATED TRANSPORT; 1 for an EPIC HERO).
            copies, incursion = unit_limit_25_03(u.raw)
            print(f"note: D-079: {u.name}: no copy limit in BSData; 25.03's {copies} ({incursion} at Incursion) "
                  "from its keywords (D-138)", file=sys.stderr)
        if not self.single:
            self.check_unit_children(u)

        self.comp = (comp_min, comp_max)
        if self.second_pass:
            self.read_pools(comp_min, comp_max)
            self.read_exclusions(self.unit, 0)
        if self.third_pass and not self.single:
            self.group_maxima(self.unit, 0)
        if self.fifth_pass:
            self.read_required_together(self.unit, 0)
            self.read_shown_by_count(self.unit, 0)
            if not self.single:
                self.check_group_minima(comp_min)
        wargear = [self.read_model(n, mt) for n, mt in zip(self.model_nodes, self.model_types)]
        for (a, b), where in self.identical:
            # M185 (D-211): "All models must be equipped identically" (Immortals, Lychguard): an error while the unit
            # has both of two options of one slot, so every model of the unit takes the same option there
            found = [s for w in wargear for s in w["slots"]
                     if any(e.id == a or e.link_id == a for o in s["options"] for e in o["_entries"])
                     and any(e.id == b or e.link_id == b for o in s["options"] for e in o["_entries"])]
            if len(found) != 1:
                self.fail(where, f"an equipped-identically error over {a} and {b}, not two options of one slot")
                continue
            found[0]["identical"] = True
            print(f"note: D-079: '{where}': every model takes the same option of slot '{found[0]['name']}' (D-211)",
                  file=sys.stderr)
        if pool_mods:
            priced = self.pool_brackets(pool_mods, base, comp_min, comp_max)
            if priced:
                base, brackets = priced[0]["points"], priced[1:]
        if self.unoffered:
            # M181d (D-203): a model type not offered, its required entry left out by an exclusion: the others must
            # still make up the composition's minimum
            others = sum(mt["max"] for mt in self.model_types if mt["name"] not in self.unoffered)
            if others < comp_min:
                self.fail(u.name, f"without {joined(self.unoffered)} the unit can't have {comp_min} models")
            for name in self.unoffered:
                self.add_unit_limit({"model_type": name, "max": 0})
        if self.fifth_pass and not self.single:
            self.group_minima(comp_min, comp_max)
        if self.fifth_pass:
            self.read_weighted_groups(wargear)
        for name, most in sorted(self.by_name.items()):
            # M181c (D-200): a weapon counted by name over several entries: the unit of the composition's minimum with
            # its defaults carries no more than the limit allows (else the default unit would break it)
            mins = {mt["name"]: mt["min"] for mt in self.model_types}
            carried = sum(mins[w["model_type"]] * (w["fixed"].count(name) + sum(
                o["weapons"].count(name) for s in w["slots"] for o in s["options"] if o["name"] == s["default"]))
                for w in wargear)
            if carried > most:
                self.fail(u.name, f"'{name}' is counted by name and the default unit carries {carried}, more than "
                          f"{most}")
        # M164 (D-170): a bracket for more models than the composition allows can't be reached (Obliterators' 3 models
        # at 360, the unit now 2 models): left out, with a note.
        for b in [b for b in brackets if b["min_models"] > comp_max]:
            print(f"note: D-079: {u.name}: size bracket {b} is above the composition's {comp_max} models; left out "
                  "(D-170)", file=sys.stderr)
        brackets = [b for b in brackets if b["min_models"] <= comp_max]
        for n in exact:
            if not any(b["min_models"] == n + 1 for b in brackets):
                self.fail(u.name, f"an 'equalTo {n}' size bracket with no bracket from {n + 1} models")
        for lo, hi in ranged:
            if hi < comp_max and not any(b["min_models"] == hi + 1 for b in brackets):
                self.fail(u.name, f"a size bracket of {lo}-{hi} models with no bracket from {hi + 1} models")
        points = [{"min_models": comp_min, "points": base}] + sorted(brackets, key=lambda b: b["min_models"])
        below = sorted((b for b in brackets if b["min_models"] < comp_min), key=lambda b: b["min_models"])
        if self.sixth_pass and below and not any(b["min_models"] == comp_min for b in brackets):
            # M201 (D-231): size brackets from fewer models than the composition's minimum (the Cadian Shock Troops'
            # 145 from 11 models, read for its 20-model size): every unit holds the highest of them, so it is the unit's
            # cost from the minimum; the brackets above stand
            if len({b["min_models"] for b in below}) != len(below):
                self.fail(u.name, f"two size brackets from {below[-1]['min_models']} models")
            points = [{"min_models": comp_min, "points": below[-1]["points"]}] + \
                sorted((b for b in brackets if b["min_models"] > comp_min), key=lambda b: b["min_models"])
            print(f"note: D-079: {u.name}: the size bracket {below[-1]} below its {comp_min} models is its cost "
                  "(D-231)", file=sys.stderr)
        elif self.fifth_pass and sum(1 for b in brackets if b["min_models"] == comp_min) == 1:
            # M181d (D-203): a size bracket from the composition's minimum holds for every unit (the Wolf Scouts' 190
            # from 12 models, read for its "12 Models" size): it is the unit's cost
            points = sorted(brackets, key=lambda b: b["min_models"])
            print(f"note: D-079: {u.name}: a size bracket from its {comp_min} models is its cost (D-203)",
                  file=sys.stderr)
        factors = [1.0] * len(points)
        if multiplied:
            points, factors = self.multiplied_brackets(points, multiplied, comp_max)
        if any(a["min_models"] >= b["min_models"] for a, b in zip(points, points[1:])) or \
                points[-1]["min_models"] > comp_max:
            self.fail(u.name, f"size brackets {points} don't fit {comp_min}-{comp_max} models")
        if self.unread:
            return None
        out = {"points": points}
        if allied_set is not None:
            # M181d (D-203): the set points before the multiplier (Wahapedia's "Assigned Agent": 60 and 120), the
            # dearer of the two orders BSData's modifiers could be read in, so a unit is never under-costed
            cat, value = allied_set
            allied_pts = [{"min_models": b["min_models"], "points": int(round(value * f))}
                          for b, f in zip(points, factors)]
            if any(a["points"] < b["points"] for a, b in zip(allied_pts, points)) or any(a["points"] < 1 for a in allied_pts):
                self.fail(u.name, f"allied points {allied_pts} below the unit's own {points}")
                return None
            print(f"note: D-079: {u.name}: points {value} in another catalogue's army, multiplied as the unit's own "
                  "(D-203)", file=sys.stderr)
            out["allied_points"] = {"catalogue": cat, "points": allied_pts}
        if allied is not None:
            cat, delta = allied
            if any(b["points"] + delta < 1 for b in points):
                self.fail(u.name, f"allied points {delta} below 1")
                return None
            out["allied_points"] = {"catalogue": cat,
                                    "points": [{"min_models": b["min_models"], "points": b["points"] + delta}
                                               for b in points]}
        if surcharge:
            out["copy_surcharge"] = surcharge
        if strike_force is not None:
            copies = strike_force   # D-118: "default" is the Strike Force limit (the battle sizes are two)
        if self.roster_caps:
            # M181d (D-203): a model type's maximum in the army caps the copies (roster_cap)
            copy_caps += self.roster_caps
        if copy_caps:
            print(f"note: D-079: {u.name}: copy limits {[copies] + copy_caps}: the least binds (D-200)", file=sys.stderr)
            copies = min([copies] + copy_caps)
            incursion = None if incursion is None else min([incursion] + copy_caps)
        out["max_copies"] = {"default": copies, "incursion": copies if incursion is None else incursion}
        out["wargear"] = wargear
        out["unit_limits"] = self.unit_limits
        return out

    def size_count(self, m: dict) -> int | None:
        """M181d (D-203): a modifier's one plain condition counting the unit's models (at least or more than N): the
        smallest number of models it holds for, or None."""
        conds = m.get("conditions", [])
        if m.get("conditionGroups") or m.get("repeats") or len(conds) != 1:
            return None
        c = conds[0]
        if not ((c.get("childId") == "model" or self.models_group(c.get("childId"))) and c.get("field") == "selections"
                and c.get("scope") in (self.uid, "self", "unit-self") and c.get("type") in ("atLeast", "greaterThan")):
            return None
        return int(float(c["value"])) + (1 if c["type"] == "greaterThan" else 0)

    def multiplied_brackets(self, points: list[dict], multiplied: list[tuple[int, float]],
                            comp_max: int) -> tuple[list[dict], list[float]]:
        """M181d (D-203): the brackets with each multiplier applied from its number of models on (a bracket of its own
        where none starts there); the factor each bracket was multiplied by. One multiplier, on the unit's own points
        only (no other size bracket), else not read."""
        u = self.unit
        if len(multiplied) != 1 or len(points) != 1:
            self.fail(u.name, f"points multiplied {multiplied} beside size brackets {points}")
            return points, [1.0] * len(points)
        n, f = multiplied[0]
        base = points[0]
        if not base["min_models"] < n <= comp_max or f < 1 or float(base["points"] * f) != int(base["points"] * f):
            self.fail(u.name, f"points multiplied by {f} from {n} models don't fit {base}")
            return points, [1.0]
        print(f"note: D-079: {u.name}: points x {f:g} from {n} models, a size bracket (D-203)", file=sys.stderr)
        return [base, {"min_models": n, "points": int(base["points"] * f)}], [1.0, f]

    def vacuous_association_error(self, m: dict) -> bool:
        """M181d (D-203): an error that needs a unit attached to this one (BSData's "associations") of a category no
        datasheet we convert holds (the Inquisitorial Agents' "attach an Inquisitor to include a Daemonhost": only the
        Legends Daemonhost is DAEMONHOST): it can't be raised, so it is no rule of the lists we build."""
        if m.get("type") != "add" or m.get("conditionGroups") or m.get("repeats"):
            return False
        for c in m.get("conditions", []):
            if c.get("field") != "associations" or c.get("type") not in ("atLeast", "greaterThan") or \
                    c.get("scope") != "self":
                continue
            cat = self.idx.by_id.get(c.get("childId"))
            if not isinstance(cat, dict) or cat.get("type") or cat.get("selectionEntries") or cat.get("profiles"):
                continue   # a category entry has none of these
            holders = [self.idx.by_id.get(h) for h in self.idx.category_holders(c["childId"])]
            if holders and all(isinstance(h, dict) and exclusion(None, h) is not None for h in holders):
                print(f"note: D-079: {self.unit.name}: an error needing an attached {cat.get('name')}, which only "
                      "datasheets we don't convert are; dropped (D-203)", file=sys.stderr)
                return True
        return False

    def partial_group_error(self, m: dict, target: LNode, where: str) -> bool:
        """M181d (D-203): 'add error' worded "Max N ... per M models" whose one condition group is "fewer than T of a
        group holding some of the unit's model types and more than K of <target>" (the Inquisitorial Agents' specialists
        and Gun Servitors, by their 5-10 Acolytes): the count is of the group, not the unit, so it is read on the unit's
        size, conservatively: the unit has fewer than T plus the most models outside the group whenever the group has
        fewer than T, so below that many models at most K of <target>, from it the target's own maximum. A legal subset
        (the limit may bind where BSData's doesn't, never the other way)."""
        if m.get("field") != "error" or m.get("type") != "add" or m.get("conditions") or m.get("repeats"):
            return False
        words = re.fullmatch(r"Max (?:(\d+) )?(?:.+ )?per (\d+) models", str(m.get("value", "")))
        groups = m.get("conditionGroups", [])
        if not words or len(groups) != 1:
            return False
        n, per = int(words.group(1) or 1), int(words.group(2))
        g = groups[0]
        conds = g.get("conditions", [])
        if g.get("type") != "and" or g.get("conditionGroups") or g.get("localConditionGroups") or len(conds) != 2:
            return False
        lt = [c for c in conds if c.get("type") == "lessThan" and c.get("field") == "selections"
              and self.unit_like_scope(c.get("scope")) and c.get("childId") not in (None, "model")
              and not self.models_group(c.get("childId")) and self.pool_members(c.get("childId"))]
        gt = [c for c in conds if c.get("type") in ("greaterThan", "atLeast") and c.get("field") == "selections"
              and self.unit_like_scope(c.get("scope")) and c.get("childId") in (target.id, target.link_id)]
        if len(lt) != 1 or len(gt) != 1:
            return False
        t = int(float(lt[0]["value"]))
        k = int(float(gt[0]["value"])) - (1 if gt[0]["type"] == "atLeast" else 0)
        if k != n * ((t - 1) // per):
            return False
        outside = self.most_outside(lt[0]["childId"])
        if outside is None:
            return False
        maxima = {mt["name"]: mt["max"] for mt in self.model_types}
        if target.type == "model":
            limit = {"model_type": target.name, "max": maxima.get(target.name)}
        elif target.is_group and (members := self.pool_members(target.id)):
            most = sum(maxima.get(x) or 0 for x in members)
            if target.bound("max") is not None:
                most = min(most, target.bound("max"))
            limit = {"model_types": members} if len(members) > 1 else {"model_type": members[0]}
            limit["max"] = most
        else:
            return False
        if limit["max"] is None:
            return False
        limit["below_models"] = {"models": t + outside, "max": k}
        self.add_unit_limit(limit)
        print(f"note: D-079: '{where}': at most {k} below {t + outside} models, its error counting {t} of a group "
              f"read on the unit (D-203)", file=sys.stderr)
        return True

    def group_minima(self, comp_min: int, comp_max: int) -> None:
        """M181d (D-203): a unit-level group's own minimum over the model types it holds (the Inquisitorial Agents' "1 - 2
        Gun Servitors") that neither its model types' minimums nor the composition hold (6 Acolytes and no Servitor
        make 6 models): the unit's other model types together at most the unit's size less that minimum, one unit limit
        per size below the composition's maximum (and one at it), so the reading stays a legal subset; exact."""
        mins = {mt["name"]: self.min_changes.get(mt["name"], mt["min"]) or 0 for mt in self.model_types}
        maxima = {mt["name"]: mt["max"] for mt in self.model_types}
        for k in self.unit.kids():
            if not k.is_group or lb_skipped(k.name) or crusade_content(k):
                continue
            members = self.pool_members(k.id)
            lows = [c for c in k.cons if c.get("field") == "selections" and c.get("scope") == "parent"
                    and c.get("type") == "min"]
            if not members or not lows:
                continue
            if any(m.get("field") == c.get("id") and id(m) not in self.handled for c in lows for m in k.mods) or any(
                    m.get("field") == c.get("id") for c in lows for g in k.modgroups for m in g.get("modifiers", [])):
                self.fail(f"{self.unit.name}/{k.name}", "a group's minimum a modifier changes")
                continue
            g = max(int(float(c["value"])) for c in lows)
            outside = self.most_outside(k.id)
            if sum(mins.get(x, 0) for x in members) >= g or (outside is not None and comp_min - outside >= g):
                continue
            others = [mt["name"] for mt in self.model_types if mt["name"] not in members]
            if not others or any(maxima.get(x) is None for x in others):
                self.fail(f"{self.unit.name}/{k.name}", f"a group's minimum of {g} the composition doesn't hold")
                continue
            key = {"model_types": others} if len(others) > 1 else {"model_type": others[0]}
            same = [l for l in self.unit_limits if sorted(l.get("model_types") or [l.get("model_type")]) == sorted(others)]
            most = min([sum(maxima[x] for x in others)] + [l["max"] for l in same if "per_models" not in l])
            for size in range(comp_min, comp_max + 1):
                cap = size - g
                if cap < 0:
                    self.fail(f"{self.unit.name}/{k.name}", f"a group's minimum of {g} above {size} models")
                    break
                if cap >= most or any(all(limit_size_max(l, n) <= cap for n in range(comp_min, size + 1)) for l in same):
                    continue
                if size == comp_max:
                    self.add_unit_limit({**key, "max": cap})
                else:
                    self.add_unit_limit({**key, "max": most, "below_models": {"models": size + 1, "max": cap}})
            print(f"note: D-079: '{self.unit.name}/{k.name}': its minimum of {g}, the other model types at most the "
                  f"unit's size less {g} (D-203)", file=sys.stderr)

    def most_outside(self, group_id) -> int | None:
        """M181d (D-203): the most models the unit can have outside one of its unit-level groups: each other unit-level
        model type's maximum, each other unit-level group's maximum (or its model types' together, the less)."""
        kids = self.unit.kids()
        if not any(group_id in (k.id, k.link_id) for k in kids):
            return None
        maxima = {mt["name"]: mt["max"] for mt in self.model_types}
        total = 0
        for k in kids:
            if group_id in (k.id, k.link_id) or lb_skipped(k.name) or crusade_content(k):
                continue
            if k.type == "model":
                if maxima.get(k.name) is None:
                    return None
                total += maxima[k.name]
            elif k.is_group:
                members = self.pool_members(k.id)
                if not members:
                    continue   # no model types in it (wargear, upgrades)
                most = sum(maxima.get(x) or 0 for x in members)
                if k.bound("max") is not None:
                    most = min(most, k.bound("max"))
                total += most
        return total

    def other_army_catalogue(self, m: dict) -> str | None:
        """M181c (D-200): a modifier conditioned only on the army's primary catalogue not being one catalogue (by id):
        that catalogue's name, or None."""
        conds = m.get("conditions", [])
        if m.get("conditionGroups") or m.get("repeats") or len(conds) != 1:
            return None
        c = conds[0]
        cat = self.idx.by_id.get(c.get("childId"))
        if c.get("scope") != "primary-catalogue" or c.get("type") != "notInstanceOf" or \
                not isinstance(cat, dict) or "sharedSelectionEntries" not in cat and "catalogueLinks" not in cat or \
                not cat.get("name"):
            return None
        return cat["name"]

    def bracket_range(self, m: dict) -> tuple[int, int] | None:
        """M181c (D-200): a points set conditioned on one "and" group of two counts of the unit's models, a lower one
        (at least, more than) and an upper one (fewer than, at most): the models from and to, or None."""
        groups = m.get("conditionGroups", [])
        if m.get("conditions") or m.get("repeats") or len(groups) != 1:
            return None
        g = groups[0]
        conds = g.get("conditions", [])
        if g.get("type") != "and" or g.get("conditionGroups") or g.get("localConditionGroups") or len(conds) != 2:
            return None
        lo = hi = None
        for c in conds:
            if not ((c.get("childId") == "model" or self.models_group(c.get("childId"))) and c.get("field") == "selections"
                    and c.get("scope") in (self.uid, "self", "unit-self")):
                return None
            v = int(float(c.get("value", 0)))
            if c.get("type") in ("atLeast", "greaterThan") and lo is None:
                lo = v + (1 if c["type"] == "greaterThan" else 0)
            elif c.get("type") in ("lessThan", "atMost") and hi is None:
                hi = v - (1 if c["type"] == "lessThan" else 0)
            else:
                return None
        return (lo, hi) if lo is not None and hi is not None and lo <= hi else None

    def find_lnode(self, node_id, node: "LNode | None" = None, depth: int = 0) -> "LNode | None":
        """The entry or group of this unit with BSData id (or link id) `node_id`."""
        node = node or self.unit
        for k in node.kids():
            if node_id in (k.id, k.link_id):
                return k
            if depth < 32 and (found := self.find_lnode(node_id, k, depth + 1)) is not None:
                return found
        return None

    def models_group(self, group_id) -> bool:
        """M172 (D-179): a size bracket counting a group of the unit (the Intercessors of an Intercessor Squad, with
        their child selections) rather than "model": read as a count of models when the group holds every model type
        of the unit and nothing but model types and groups of them."""
        g = self.find_lnode(group_id) if group_id else None
        if g is None or not g.is_group:
            return False
        found: set[str] = set()

        def walk(n: LNode, depth: int) -> bool:
            for k in n.kids():
                if k.type == "model":
                    found.add(k.id)
                elif not k.is_group or depth > 32 or not walk(k, depth + 1):
                    return False
            return True
        return walk(g, 0) and found == {m.id for m in self.model_nodes}

    def pool_members(self, child_id) -> list[str] | None:
        """M172 (D-179): the model types a count of `child_id` counts: one model type, or a group of model types."""
        for n in self.model_nodes:
            if child_id in (n.id, n.link_id):
                return [n.name]
        g = self.find_lnode(child_id) if child_id else None
        if g is None or not g.is_group:
            return None
        out: list[str] = []

        def walk(x: LNode, depth: int) -> bool:
            for k in x.kids():
                if k.type == "model":
                    out.append(k.name)
                elif self.skipped_ok(k, k.name):
                    continue
                elif not k.is_group or depth > 32 or not walk(k, depth + 1):
                    return False
            return True
        return out if walk(g, 0) and out else None

    def pool_counts(self, m: dict, extra_repeats=(), extra_conds=()) -> tuple[list[str], bool] | None:
        """M172 (D-179): what a decrement counts: per selection of model types ("repeats", each one a time) or once when
        at least one is selected (one "atLeast 1" condition); the model types and whether it is per selection."""
        reps = list(m.get("repeats", [])) + list(extra_repeats)
        conds = list(m.get("conditions", [])) + list(extra_conds)
        if m.get("conditionGroups") or float(m.get("value", 0)) != 1 or (reps and conds) or not (reps or conds):
            return None
        names: list[str] = []
        for c in reps or conds:
            if c.get("field") != "selections" or not (self.unit_like_scope(c.get("scope")) or c.get("scope") == "parent"):
                return None
            if reps and (c.get("roundUp") or int(c.get("repeats", 1)) != 1 or float(c.get("value", 0)) != 1):
                return None
            if conds and not (c.get("type") == "atLeast" and float(c.get("value", 0)) == 1):
                return None
            members = self.pool_members(c.get("childId"))
            if members is None:
                return None
            names += [x for x in members if x not in names]
        if conds and len(conds) != 1:
            return None
        return names, bool(reps)

    def read_pools(self, comp_min: int, comp_max: int) -> None:
        """M172 (D-179): a model type's own minimum or maximum decremented by other model types of the unit (the
        Intercessors less one per Intercessor with a grenade launcher: those models take its places), with a floor.
        A maximum: a unit limit on the model types together, left out where the composition's maximum already holds
        it. A minimum: written lowered (by the others' most, or by 1 when it is once), where the composition's minimum
        then holds the rest; else the datasheet is not read."""
        types = {mt["name"]: mt for mt in self.model_types}
        reads: list[tuple[str, dict, dict]] = []
        for node in self.model_nodes:
            mt = types.get(node.name)
            cons = {c.get("id"): c.get("type") for c in node.cons
                    if c.get("field") == "selections" and c.get("scope") == "parent" and c.get("type") in ("min", "max")}
            if mt is None or not cons:
                continue
            found: dict[str, list] = {"min": [], "max": []}
            floors: dict[str, float] = {}
            claimed: list[int] = []
            candidates = [(m, (), ()) for m in node.mods]
            for g in node.modgroups:
                gm = g.get("modifiers", [])
                if g.get("modifierGroups") or g.get("conditionGroups") or g.get("localConditionGroups") or not gm or \
                        not all(m.get("field") in cons and m.get("type") == "decrement" for m in gm):
                    continue
                if any(m.get("repeats") or m.get("conditions") for m in gm):
                    continue
                candidates += [(m, g.get("repeats", []), g.get("conditions", [])) for m in gm]
                claimed.append(id(g))
            ok = True
            for m, reps, conds in candidates:
                f = m.get("field")
                if f not in cons or self.dropped_modifier(m):
                    continue
                if self.third_pass and m.get("type") == "set" and cons[f] == "min" and not reps and not conds and \
                        not any(m.get(x) for x in ("conditions", "repeats", "conditionGroups")) and \
                        0 <= float(m.get("value", 0)) <= float(mt["min"] or 0):
                    # M181c (D-200): an unconditional set of the model type's own minimum (the Scout Squad's boltgun
                    # Scouts, min 4 set to 0): its minimum is the set value, the composition's minimum holding the rest
                    self.min_changes[node.name] = int(float(m.get("value", 0)))
                    self.handled.add(id(m))
                    print(f"note: D-079: '{self.unit.name}/{node.name}': its minimum set to {self.min_changes[node.name]}"
                          " (D-200)", file=sys.stderr)
                    continue
                if m.get("type") == "floor" and not m.get("conditions") and not m.get("repeats"):
                    floors[cons[f]] = float(m.get("value", 0))
                    claimed.append(id(m))
                elif m.get("type") == "decrement":
                    counted = self.pool_counts(m, reps, conds)
                    if counted is None:
                        ok = False
                        continue
                    names, per = counted
                    if not per and sum(types[x]["max"] or 0 for x in names if x in types) <= 1:
                        per = True   # once when at least one is selected, of model types of one model at most
                    found[cons[f]].append((names, per))
                    claimed.append(id(m))
            if not ok or not (found["min"] or found["max"]):
                continue
            reads.append((node.name, found, floors))
            self.handled.update(claimed)
        # The pools' maximums first (written as unit limits, or held by the composition's maximum with the minimums as
        # lowered), then the minimums, held by the composition's minimum less the most the other model types and pools
        # can have.
        lowered = {}
        for name, found, floors in reads:
            mt = types[name]
            decs = found["min"]
            if decs:
                others = sorted({x for names, _ in decs for x in names} - {name})
                less = sum(types[o]["max"] or 0 for o in others) if all(per for _, per in decs) else len(decs)
                lowered[name] = (max(int(floors.get("min", 0)), int(mt["min"]) - less, 0), others)
        mins = {t["name"]: lowered.get(t["name"], (t["min"], None))[0] for t in self.model_types}
        caps: list[tuple[set, int]] = []
        for name, found, floors in reads:
            decs = found["max"]
            if not decs:
                continue
            where = f"{self.unit.name}/{name}"
            others = sorted({x for names, _ in decs for x in names} - {name})
            pool = [name] + others
            cap = int(types[name]["max"])
            if sum(mins[t] for t in mins if t not in pool) + cap >= comp_max:
                print(f"note: D-079: '{where}': its maximum less the {', '.join(others)} is the composition's "
                      "(D-179)", file=sys.stderr)
                caps.append((set(pool), cap))
            elif "max" not in floors and all(per for _, per in decs):
                self.add_unit_limit({"model_types": pool, "max": cap})
                caps.append((set(pool), cap))
            else:
                self.fail(where, f"its maximum decremented by {', '.join(others)} with a floor or once")
        if self.fifth_pass:
            # M181d (D-203): the unit's groups of model types hold their own maximums too (group_maxima writes them)
            caps += self.group_caps()
        for name, (low, others) in lowered.items():
            where = f"{self.unit.name}/{name}"
            pool = {name, *others}
            most, counted = 0, set(pool)
            for members, cap in caps:
                if not members & counted:
                    most += cap
                    counted |= members
            most += sum(t["max"] or 0 for t in self.model_types if t["name"] not in counted)
            if comp_min - most < int(types[name]["min"]):
                self.fail(where, f"its minimum decremented by {', '.join(others)}, which the composition doesn't hold")
                continue
            self.min_changes[name] = low
            print(f"note: D-079: '{where}': its minimum {types[name]['min']} read as {low}, the {', '.join(others)} "
                  "taking its places (D-179)", file=sys.stderr)

    def read_exclusions(self, node: LNode, depth: int) -> None:
        """M172 (D-179): an entry's or group's own maximum (with its minimum, or alone) set to 0 when another entry of the
        unit is selected (a Chaos Lord's ranged weapon gone with paired accursed weapons): read strictly, the other
        entry not offered; when the entry needs the other one ("set to 0 when fewer than 1"), the entry itself not
        offered. Unconditional, the entry is not offered. Either way a legal list (own decision). And a model type's
        maximum set higher under conditions (the Terminators' second heavy weapon at 10 models): read without it, as
        D-172 reads a raise."""
        for k in node.kids():
            if depth < 32 and not lb_skipped(k.name) and not crusade_content(k):
                self.read_exclusions(k, depth + 1)
            cons = {c.get("id"): c for c in k.cons if c.get("field") == "selections" and c.get("type") in ("min", "max")}
            if self.third_pass and k.type != "model" and self.raised_from_zero(k, cons):
                continue
            if self.third_pass and k.type != "model":
                self.removed_by_group(k, cons)
            for m in k.mods:
                c = cons.get(m.get("field"))
                if c is None or m.get("type") != "set" or m.get("repeats") or m.get("conditionGroups") or \
                        self.dropped_modifier(m):
                    continue
                conds = m.get("conditions", [])
                value = float(m.get("value", -1))
                where = f"{self.unit.name}/{k.name}"
                if value == 0 and not conds and c.get("type") == "max" and k.type != "model":
                    self.dropped.add(k.id)   # a model type is not dropped here (its modifier stays unread)
                elif value == 0 and len(conds) == 1 and conds[0].get("field") == "selections" and \
                        float(conds[0].get("value", 0)) == 1 and conds[0].get("type") in ("atLeast", "lessThan") and \
                        self.find_lnode(conds[0].get("childId")) is not None:
                    other = self.find_lnode(conds[0].get("childId"))
                    gone = other if conds[0]["type"] == "atLeast" else k
                    if gone.type == "model":
                        continue
                    if gone is not k and k.id in self.dropped:
                        pass   # this entry is not offered (its mirror's exclusion dropped it): its own never applies
                    else:
                        self.dropped.add(gone.id)
                        print(f"note: D-079: '{where}': '{gone.name}' not offered (an exclusion read strictly, "
                              "D-179)", file=sys.stderr)
                elif len(conds) == 1 and conds[0].get("type") == "atLeast" and \
                        (self.idx.by_id.get(conds[0].get("childId")) or {}).get("type") == "upgrade" and \
                        self.find_lnode(conds[0].get("childId")) is None and \
                        conds[0].get("scope") not in ("force", "roster", "primary-catalogue"):
                    # M172 (D-179): a condition on wargear the unit doesn't have (a stale link): it never holds
                    print(f"note: D-079: '{where}': a modifier on '{conds[0].get('childId')}', which the unit can't "
                          "select; never applied (D-179)", file=sys.stderr)
                elif k.type == "model" and c.get("type") == "max" and conds and value > float(c.get("value", 0)):
                    print(f"note: D-079: '{where}': its maximum raised to {m.get('value')} under conditions; read "
                          "without it (D-179)", file=sys.stderr)
                elif self.fifth_pass and k.type == "model" and c.get("type") == "min" and conds and \
                        0 <= value < float(c.get("value", 0)):
                    # M181d (D-203): a model type's minimum lowered under conditions (the Black Knights with plasma
                    # talons, 2 then 1 with a grenade launcher): read without it, a legal subset (own decision)
                    print(f"note: D-079: '{where}': its minimum lowered to {m.get('value')} under conditions; read "
                          "without it (D-203)", file=sys.stderr)
                else:
                    continue
                self.handled.add(id(m))

    def group_maxima(self, node: "LNode", depth: int) -> None:
        """M181c (D-200): a unit-level group's own maximum over the model types it holds (the Exaction Squad's "Up to 2"
        of four heavy weapon Vigilants, the Purgation Squad's 4 "Heavy Weapons"), which check_unit_children accepts:
        a unit limit on those model types together where their own maximums add up to more, so the third pass's
        reading stays a legal subset. A maximum a modifier changes is not read here (not a legal subset either way)."""
        if depth > 32:
            return
        maxes = {mt["name"]: mt["max"] for mt in self.model_types}
        for k in node.kids():
            if not k.is_group or lb_skipped(k.name) or crusade_content(k):
                continue
            members = self.pool_members(k.id)
            for c in k.cons:
                if not (c.get("field") == "selections" and c.get("scope") == "parent" and c.get("type") == "max"):
                    continue
                if not members or any(m.get("field") == c.get("id") for m in k.mods) or any(
                        m.get("field") == c.get("id") for g in k.modgroups for m in g.get("modifiers", [])):
                    continue
                cap = int(float(c.get("value", 0)))
                if sum(maxes.get(n) if maxes.get(n) is not None else cap + 1 for n in members) <= cap:
                    continue
                if self.comp and sum(self.min_changes.get(mt["name"], mt["min"]) or 0 for mt in self.model_types
                                     if mt["name"] not in members) + cap >= self.comp[1]:
                    continue   # the composition's maximum holds it
                self.add_unit_limit({"model_types": members, "max": cap} if len(set(members)) > 1
                                    else {"model_type": members[0], "max": cap})
            self.group_maxima(k, depth + 1)

    def removed_by_group(self, k: "LNode", cons: dict) -> None:
        """M181c (D-200): a modifier group that, when another entry of the model is selected (one "at least 1"), sets
        this entry's own minimum and maximum to 0 and hides it (the Space Wolves Venerable Dreadnought's Fenrisian great
        axe and blizzard shield replacing its assault cannon and its combat weapon): that other entry is not offered,
        an exclusion read strictly as D-179's, a legal subset (own decision)."""
        for g in k.modgroups:
            conds = flat_conditions(g)
            mods = g.get("modifiers", [])
            if g.get("modifierGroups") or len(conds) != 1 or not mods or any(m.get("conditions") or m.get(
                    "conditionGroups") or m.get("repeats") for m in mods):
                continue
            c = conds[0]
            other = self.find_lnode(c.get("childId"))
            if other is None or other.type == "model" or other.id == k.id or c.get("type") != "atLeast" or \
                    float(c.get("value", 0)) != 1 or c.get("field") != "selections" or (other.bound("min") or 0) > 0:
                continue
            zeroed = {m.get("field") for m in mods if m.get("type") == "set" and float(m.get("value", -1)) == 0}
            if not all((m.get("field") in cons and m.get("field") in zeroed) or
                       (m.get("field") == "hidden" and m.get("value") is True) for m in mods) or \
                    {i for i, x in cons.items() if x.get("scope") == "parent"} - zeroed:
                continue
            self.dropped.add(other.id)
            self.handled.add(id(g))
            print(f"note: D-079: '{self.unit.name}/{k.name}': '{other.name}' not offered (an exclusion read strictly, "
                  "D-200)", file=sys.stderr)

    def raised_from_zero(self, k: "LNode", cons: dict) -> bool:
        """M181c (D-200): an entry whose own maximum is 0 and is raised only under conditions (the Inquisitor's force
        weapon with Psychic gifts): not offered, read without the raise, a legal subset (own decision). True when read."""
        zero = [c for c in cons.values() if c.get("type") == "max" and float(c.get("value", -1)) == 0
                and c.get("scope") == "parent"]
        if len(zero) != 1:
            return False
        mods = [m for m in k.mods if m.get("field") == zero[0].get("id")]
        if not mods or any(m.get("type") not in ("set", "increment") or float(m.get("value", 0)) <= 0
                           or not (m.get("conditions") or m.get("conditionGroups") or m.get("repeats"))
                           for m in mods):
            return False
        self.dropped.add(k.id)
        self.handled.update(id(m) for m in mods)
        print(f"note: D-079: '{self.unit.name}/{k.name}': its maximum 0 raised under conditions; not offered (D-200)",
              file=sys.stderr)
        return True

    def per_model_points(self, comp_min: int, comp_max: int) -> int | None:
        """M166 (D-172): a unit entry with no pts cost whose only model type has one (BSData's Carnifexes, Mucolid
        Spores): that cost per model, when nothing else in the unit costs points."""
        if len(self.model_nodes) != 1 or any(m.get("field") == PTS and not (
                # M181c (D-200): a copy surcharge on the unit is read with it (the Invader ATVs' +10)
                self.third_pass and m.get("type") == "increment" and self.surcharge_shape(m)) for m in self.unit.mods):
            return None
        p = self.model_nodes[0].pts()
        if p <= 0 or any(m.get("field") == PTS for m in self.model_nodes[0].mods):
            return None
        return int(p)

    def incursion_unless_detachment(self, m: dict) -> bool:
        """M166 (D-172): a set conditioned on an "and" of Incursion and a detachment not chosen in the force."""
        return self.size_and_detachment(m, INCURSION, "atLeast", "lessThan")

    def detachment_exception(self, m: dict) -> bool:
        """M166 (D-172): a set conditioned on a battle size and a detachment chosen in the force (the Tyranid Warriors'
        6 and 4 in Warrior Bioform Onslaught): that detachment's muster rule (M168), dropped."""
        return (self.size_and_detachment(m, INCURSION, "atLeast", "atLeast")
                or self.size_and_detachment(m, INCURSION, "lessThan", "atLeast")
                or self.detachment_only(m))

    def detachment_only(self, m: dict) -> bool:
        """M172 (D-179): a set (or a multiply) conditioned only on a detachment chosen (the Outriders' 6 in Darkflight
        Pursuit, the Traitor Guardsmen's limit doubled in Chaos Cult): that detachment's muster rule, dropped as D-172's."""
        conds = m.get("conditions", [])
        return (not m.get("conditionGroups") and not m.get("repeats") and len(conds) == 1
                and conds[0].get("childId") in self.idx.detachment_entries()
                and conds[0].get("scope") in ("roster", "force") and conds[0].get("type") == "atLeast"
                and float(conds[0].get("value", 0)) == 1)

    def size_and_detachment(self, m: dict, size: str, size_type: str, det_type: str) -> bool:
        if m.get("conditions") or m.get("repeats") or len(m.get("conditionGroups", [])) != 1:
            return False
        g = m["conditionGroups"][0]
        conds = g.get("conditions", [])
        if g.get("type") != "and" or g.get("conditionGroups") or g.get("localConditionGroups") or len(conds) != 2:
            return False
        inc = [c for c in conds if c.get("childId") == size and c.get("scope") in ("roster", "force")
               and c.get("type") == size_type and float(c.get("value", 0)) == 1]
        det = [c for c in conds if c.get("childId") in self.idx.detachment_entries() and c.get("scope") == "force"
               and c.get("type") == det_type and float(c.get("value", 0)) == 1]
        return len(inc) == 1 and len(det) == 1

    def detachment_upgrade(self, k: "LNode") -> bool:
        """M166 (D-172): an upgrade hidden unless a detachment is chosen in the force, with no points and no weapon (the
        Trygon's CHARACTER upgrade of Subterranean Assault): that detachment's muster rule (M168), not the unit's list.
        Or hidden unless a Crusade Battle Trait is selected (the Carnifex's Totemic Presence): another game mode."""
        if k.is_group or k.type != "upgrade" or k.pts() != 0 or k.weapon() or k.kids():
            return False
        hide = [m for m in k.mods if m.get("field") == "hidden" and m.get("value") is True]
        if len(hide) != 1:
            return False
        conds = flat_conditions(hide[0])
        if any(c.get("childId") in self.idx.entries_in("Battle Traits") and c.get("type") == "lessThan"
               for c in conds):
            return True
        return any(c.get("childId") in self.idx.detachment_entries() and c.get("type") == "lessThan"
                   for c in conds) and all(c.get("scope") in ("force", "roster") for c in conds)

    def shown_by_detachment(self, k: "LNode") -> bool:
        """M181c (D-200): an entry (no group, model or weapon) hidden by BSData and shown only by modifiers conditioned on
        detachments chosen in the army (each condition "at least 1" of a detachment entry in the roster or force)."""
        if not k.hidden or k.is_group or k.type == "model" or k.weapon():
            return False
        dets = self.idx.detachment_entries()
        shows = [(m, flat_conditions(m)) for m in k.mods if m.get("field") == "hidden" and m.get("value") is False]
        for g in k.modgroups:
            if g.get("modifierGroups"):
                return False
            shows += [(m, flat_conditions(m) + flat_conditions(g)) for m in g.get("modifiers", [])
                      if m.get("field") == "hidden" and m.get("value") is False]
        return bool(shows) and all(conds and all(c.get("childId") in dets and c.get("type") == "atLeast"
                                                 and c.get("scope") in ("roster", "force") for c in conds)
                                   for _, conds in shows)

    def visibility_modifier(self, m: dict) -> bool:
        """M136 (D-138): a hide or show of the datasheet itself that depends on the army or the game mode (Crucible
        characters behind a roster option, Agents behind a primary catalogue, a detachment's units): what a builder
        lists, not a rule of the unit's list."""
        if m.get("field") != "hidden" or m.get("repeats"):
            return False
        conds = flat_conditions(m)
        return bool(conds) and all(c.get("scope") in ("roster", "force", "primary-catalogue") or
                                   self.idx.by_id.get(c.get("scope")) is not None and c.get("scope") not in
                                   self.own_ids() and c.get("type") in ("instanceOf", "notInstanceOf")
                                   for c in conds)

    def surcharge_shape(self, m: dict) -> bool:
        """D-079: +X when at least K selections in the force come before this one and are this datasheet."""
        groups = m.get("conditionGroups", [])
        if m.get("conditions") or m.get("repeats") or len(groups) != 1:
            return False
        g = groups[0]
        locs = g.get("localConditionGroups", [])
        if g.get("conditions") or g.get("conditionGroups") or len(locs) != 1:
            return False
        lg = locs[0]
        lc = lg.get("conditions", [])
        return (lg.get("type") == "atLeast" and lg.get("scope") == "parent" and lg.get("field") == "selections"
                and not lg.get("conditionGroups") and len(lc) == 2
                and any(c.get("type") == "before" and c.get("childId") == "any" for c in lc)
                and any(c.get("type") == "instanceOf" and (c.get("childId") == self.uid or (
                    # M136 (D-138): or the category named after the datasheet (the Fiends' surcharge)
                    c.get("childId") in ancestry_of(self.unit.raw) and c.get("childName") == self.unit.name) or (
                    # M181c (D-200): or a category of the datasheet no other datasheet holds (the War Dog Moirax's
                    # "Moirax"): the same count
                    self.third_pass and c.get("childId") in ancestry_of(self.unit.raw)
                    and self.idx.category_holders(c.get("childId")) == {self.uid}))
                        for c in lc))

    def shared_surcharge_keyword(self, m: dict) -> str | None:
        """M181d (D-203): a copy surcharge whose "instanceOf" counts a category of the datasheet that other datasheets
        hold too (the four Soul Grinders' "Soul Grinder", +15 from the third of any of them): the category's name, a
        keyword of the datasheet, when every category of that name in the catalogues read is this one (so the engine,
        counting the units whose datasheet has the keyword, counts exactly the category's holders). None otherwise."""
        groups = m.get("conditionGroups", [])
        if m.get("conditions") or m.get("repeats") or len(groups) != 1:
            return None
        g = groups[0]
        locs = g.get("localConditionGroups", [])
        if g.get("conditions") or g.get("conditionGroups") or len(locs) != 1:
            return None
        lg = locs[0]
        lc = lg.get("conditions", [])
        if not (lg.get("type") == "atLeast" and lg.get("scope") == "parent" and lg.get("field") == "selections"
                and not lg.get("conditionGroups") and len(lc) == 2
                and any(c.get("type") == "before" and c.get("childId") == "any" for c in lc)):
            return None
        inst = next((c for c in lc if c.get("type") == "instanceOf"), None)
        if inst is None:
            return None
        cat = inst.get("childId")
        link = next((l for l in self.unit.raw.get("categoryLinks", []) if l.get("targetId") == cat), None)
        if link is None or self.idx.category_holders(cat) - {self.uid} == set():
            return None
        name = (link.get("name") or "").strip()
        same_name = {o.get("id") for o in self.idx.by_id.values() if isinstance(o, dict) and "id" in o and
                     o.get("name", "").strip() == name and not o.get("type") and
                     "targetId" not in o and o.get("id") in self.idx.linked_categories()}
        if not name or same_name - {cat} or name == self.unit.name:
            # a category named as the datasheet is no keyword extract_entry writes (the core refuses a surcharge
            # counting a keyword the datasheet doesn't have)
            return None
        return name

    def weighted_group_max(self, m: dict, group: LNode) -> bool:
        """M181d (D-203): a unit-level group's own maximum decremented by 1 per selection of one of its model types (the
        Red Corsairs Raiders' "up to 4" alternate weapons, the power fist and meltagun Raider counting twice): read in
        read_weighted_groups as a unit limit on the weapons that count each model type its weight. True when taken."""
        cap = next((c for c in group.cons if c.get("id") == m.get("field") and c.get("field") == "selections"
                    and c.get("scope") == "parent" and c.get("type") == "max"), None)
        reps = m.get("repeats", [])
        if cap is None or m.get("type") != "decrement" or m.get("conditions") or m.get("conditionGroups") or \
                len(reps) != 1:
            return False
        r = reps[0]
        members = self.pool_members(group.id) or []
        counted = self.pool_members(r.get("childId"))
        if not counted or len(counted) != 1 or counted[0] not in members or r.get("field") != "selections" or \
                float(r.get("value", 0)) != 1 or float(r.get("repeats", 0)) != 1 or r.get("roundUp") or \
                r.get("scope") not in (self.uid, "unit", "parent"):
            return False
        self.weighted.setdefault(group.id, (int(float(cap.get("value", 0))), members, {}))[2][counted[0]] = \
            int(float(m.get("value", 0)))
        self.handled.add(id(m))
        return True

    def read_weighted_groups(self, wargear: list[dict]) -> None:
        """M181d (D-203): weighted_group_max's limits. The weapons counted are those the group's model types carry
        fixed and no other model type nor any option carries; each model type must carry them as many times as its
        weight (1, plus the decrement for the model type counted), so the limit is exactly the group's (own decision:
        refused when no such weapons exist)."""
        for gid, (cap, members, extra) in self.weighted.items():
            weights = {n: 1 + extra.get(n, 0) for n in members}
            in_slots = {w for wg in wargear for s in wg["slots"] for o in s["options"] for w in o["weapons"]}
            outside = {w for wg in wargear if wg["model_type"] not in weights for w in wg["fixed"]}
            names = sorted({w for wg in wargear if wg["model_type"] in weights for w in wg["fixed"]}
                           - in_slots - outside)
            counts = {wg["model_type"]: sum(wg["fixed"].count(w) for w in names) for wg in wargear}
            if not names or any(counts.get(n, 0) != weights.get(n, 0) for n in counts):
                self.fail(self.unit.name, f"a group's maximum {cap} decremented per model type, with no weapons that "
                          "count each model type its weight")
                continue
            self.add_unit_limit({"weapons": names, "max": cap})
            print(f"note: D-079: '{self.unit.name}': a group's maximum {cap} weighted per model type, read as a limit "
                  f"on {names} (D-203)", file=sys.stderr)

    def check_unit_children(self, node: LNode) -> None:
        """Unit-level children: model types, the groups holding them (02.06, D-070), skipped subtrees."""
        for k in node.kids():
            where = f"{self.unit.name}/{k.name}"
            if k.type == "model" or self.skipped_ok(k, where):
                continue
            if not k.is_group:
                if self.unit_upgrade_not_offered(k, where) or \
                        (self.fifth_pass and self.unit_weapon_not_offered(k, where)) or \
                        (self.sixth_pass and k.id in self.unoffered_teams):
                    continue
                self.fail(where, "a unit-level entry")
                continue
            if self.fifth_pass and self.unit_upgrades_not_offered(k, where):
                continue
            for c in k.cons:
                if not (c.get("field") == "selections" and c.get("scope") == "parent"):
                    self.fail(where, f"constraint {c}")
            for m in k.mods:
                if not self.dropped_modifier(m) and not (self.third_pass and self.per_models_error(m, k, None, where)) \
                        and not (self.fifth_pass and (self.partial_group_error(m, k, where)
                                                       or self.size_gap(m, k, where)
                                                       or self.group_cost_modifier(m, k, where)
                                                       or self.weighted_group_max(m, k))) \
                        and not (self.sixth_pass and self.group_max_from_size(m, k)):
                    self.fail(where, f"modifier {m}")
            self.check_modgroups(k, where)
            if not any(x.type == "model" for x in k.kids()) and not (self.fourth_pass and self.holds_models(k)):
                # M185 (D-211): a group whose model types sit in a group inside it, beside a unit-level upgrade (the
                # Skorpekh and Ophydian Destroyers' Unit Composition: the Plasmacyte and "3-6 Destroyers"),
                # or a group of groups (M181d, D-203: the Indomitor Kill Team's "Squad Members")
                self.fail(where, "a unit-level group without model types")
            self.check_unit_children(k)

    def unit_upgrade_not_offered(self, k: LNode, where: str) -> bool:
        """M172 (D-179): an optional unit-level upgrade that costs nothing and is no weapon (Watcher in the Dark, an
        icon, Grapnel Launchers): the unit's list building doesn't offer it, a legal subset of the unit's options."""
        if not self.wargear_entry(k) or k.pts() != 0 or (k.bound("min") or 0) > 0:
            return False
        if any(c.get("field") != "selections" or c.get("type") != "max" for c in k.cons
               if not self.dropped_constraint(c)):
            return False
        # M185 (D-211): in the fourth pass a modifier of its own maximum (the Plasmacyte's 2, 1 below 6 models) changes
        # nothing about a unit that doesn't take it
        own_max = {c.get("id") for c in k.cons if c.get("type") == "max"} if self.fourth_pass else set()
        if any(not self.dropped_modifier(m) and m.get("field") not in own_max for m in k.mods) or \
                k.raw.get("modifierGroups") or k.link.get("modifierGroups"):
            return False
        print(f"note: D-079: '{where}': an optional unit-level upgrade, not offered (D-179)", file=sys.stderr)
        return True

    def holds_models(self, g: LNode, depth: int = 0) -> bool:
        """M185 (D-211): a group with a model type in a group inside it, at any depth."""
        return depth < 8 and any(k.type == "model" or k.is_group and self.holds_models(k, depth + 1) for k in g.kids())

    def unit_weapon_not_offered(self, k: LNode, where: str) -> bool:
        """M181d (D-203): an optional unit-level weapon that costs nothing (the Imperial Navy Breachers' demolition
        charge, "max 1" in the unit): not offered, a legal subset of the unit's options (the unit without it)."""
        if k.is_group or k.type == "model" or not k.weapon() or k.hidden or k.pts() != 0 or (k.bound("min") or 0) > 0:
            return False
        if any(c.get("field") != "selections" or c.get("type") != "max" for c in k.cons
               if not self.dropped_constraint(c)):
            return False
        if any(not self.dropped_modifier(m) for m in k.mods) or k.modgroups:
            return False
        if not all(self.skipped_ok(x, f"{where}/{x.name}") for x in k.kids()):
            return False
        print(f"note: D-079: '{where}': an optional unit-level weapon at no cost, not offered (D-203)", file=sys.stderr)
        return True

    def unit_upgrades_not_offered(self, g: LNode, where: str) -> bool:
        """M181d (D-203): an optional unit-level group holding only costless non-weapon upgrades, none required (the
        Inquisitorial Agents' Tome-skulls): not offered, a legal subset; the errors that limit how many may be taken only
        restrict them."""
        if g.hidden or (g.bound("min") or 0) > 0 or any(c.get("type") == "min" and float(c.get("value", 0)) > 0
                                                         for c in g.cons):
            return False
        if any(not self.dropped_modifier(m) for m in g.mods) or g.modgroups:
            return False
        kids = g.kids()
        if not kids:
            return False
        for k in kids:
            if not self.wargear_entry(k) or k.pts() != 0 or (k.bound("min") or 0) > 0:
                return False
            if any(c.get("type") == "min" and float(c.get("value", 0)) > 0 for c in k.cons):
                return False
            if any(not self.dropped_modifier(m) and m.get("field") != "error" and
                   not (self.sixth_pass and self.lowers_own_max(m, k)) for m in k.mods) or k.modgroups:
                return False
        print(f"note: D-079: '{where}': optional unit-level upgrades at no cost, not offered (D-203)", file=sys.stderr)
        return True

    def size_threshold(self, m: dict) -> int | None:
        """M201 (D-231): the least number of models a modifier's one plain condition holds from, counting the unit's
        models: "at least N", "more than N - 1", or "equal to N" where N is the composition's maximum (no unit has more);
        else None."""
        conds = m.get("conditions", [])
        if len(conds) != 1 or m.get("conditionGroups") or m.get("repeats"):
            return None
        c = conds[0]
        if c.get("childId") != "model" or c.get("field") != "selections" or not self.unit_like_scope(c.get("scope")):
            return None
        v = float(c.get("value", 0)) + self.outside_fixed(c.get("scope"))
        if v != v or v != int(v):
            return None
        n = int(v)
        if c.get("type") == "atLeast":
            return n
        if c.get("type") == "greaterThan":
            return n + 1
        if c.get("type") == "equalTo" and n == self.size_range[1]:
            return n
        return None

    def group_max_from_size(self, m: dict, k: LNode) -> bool:
        """M201 (D-231): a unit-level group's own maximum over the model types it holds set to V from N models (the
        Tempestus Scions' special weapon troopers, 2 and 4 "if the unit contains 10 models"): a unit limit on those model
        types together, V from N models and the group's own maximum below (group_maxima reads the maximum when no
        modifier changes it)."""
        own = [c for c in k.cons if c.get("id") == m.get("field") and c.get("type") == "max"
               and c.get("field") == "selections" and c.get("scope") == "parent"]
        n = self.size_threshold(m)
        members = self.pool_members(k.id)
        if len(own) != 1 or m.get("type") != "set" or n is None or not members or len(set(members)) != len(members):
            return False
        new, old = int(float(m.get("value", 0))), int(float(own[0].get("value", 0)))
        if new < old:
            return False
        key = {"model_types": members} if len(members) > 1 else {"model_type": members[0]}
        self.add_unit_limit({**key, "max": new, "below_models": {"models": n, "max": old}})
        return True

    def lowers_own_max(self, m: dict, k: LNode) -> bool:
        """M201 (D-231): a modifier that sets an entry's own maximum to 0 (the Ratlings' Battlemutt and Demolition Gear
        below 10 models): it only takes the entry away, so for an entry not offered it changes nothing."""
        own = {c.get("id") for c in k.cons if c.get("type") == "max" and c.get("field") == "selections"}
        return m.get("field") in own and m.get("type") == "set" and float(m.get("value", 1)) == 0

    def zero_below_models(self, mod: dict, m: LNode) -> bool:
        """M201 (D-231): a model type's own maximum (scoped to its parent) set to 0 while the unit has fewer than N
        models, its one plain condition (the Ratling w/ tankstopper rifle, "lessThan 10" models in the unit): a unit
        limit of none of the model type below N models, its own maximum from N (below_models_error's limit)."""
        own = {c.get("id") for c in m.cons if c.get("type") == "max" and c.get("field") == "selections"
               and c.get("scope") == "parent"}
        conds = mod.get("conditions", [])
        if mod.get("field") not in own or mod.get("type") != "set" or float(mod.get("value", 1)) != 0 or \
                mod.get("conditionGroups") or mod.get("repeats") or len(conds) != 1:
            return False
        c = conds[0]
        if c.get("childId") != "model" or c.get("field") != "selections" or c.get("type") != "lessThan" or \
                not self.unit_like_scope(c.get("scope")):
            return False
        mt = next((t for t in self.model_types if t["name"] == m.name), None)
        n = float(c.get("value", 0)) + self.outside_fixed(c.get("scope"))
        if mt is None or n != int(n) or int(n) < 1:
            return False
        self.add_unit_limit({"model_type": m.name, "max": mt["max"], "below_models": {"models": int(n), "max": 0}})
        return True

    # -- one model type ---------------------------------------------------------------------------
    def read_model(self, m: LNode, mt: dict) -> dict:
        where = f"{self.unit.name}/{m.name}"
        if not self.single:
            if m.hidden or (m.pts() != 0 and not self.model_points and not (self.fifth_pass and self.own_points(m))):
                self.fail(where, "a hidden model type, or one with its own points")
            for c in m.cons:
                if not self.dropped_constraint(c) and not (
                        c.get("field") == "selections" and c.get("scope") == "parent"
                        and c.get("type") in ("min", "max")) and not (self.fifth_pass and self.roster_cap(m, mt, c)) \
                        and not (self.sixth_pass and self.unit_scoped_type_max(m, mt, c)):
                    self.fail(where, f"constraint {c}")
            own_max = {c.get("id") for c in m.cons if c.get("type") == "max" and c.get("scope") == "parent"}
            for mod in m.mods:
                if id(mod) in self.handled:
                    continue
                if mod.get("field") in own_max and mod.get("type") == "increment" and \
                        float(mod.get("value", 0)) > 0 and not self.dropped_modifier(mod):
                    # M166 (D-172): a model type's maximum raised by another count (the Neurogaunts' second
                    # Nodebeast at 20 Neurogaunts): the composition as read, a legal list without the extra model.
                    print(f"note: D-079: '{where}': its maximum raised by {mod.get('value')} under conditions; read "
                          "without it (D-172)", file=sys.stderr)
                    continue
                if self.fifth_pass and self.lowered_minimum(mod, m, where):
                    continue
                if self.sixth_pass and self.zero_below_models(mod, m):
                    continue
                if not self.dropped_modifier(mod) and not self.model_error_group(mod, m, mt["max"]) \
                        and not self.per_models_error(mod, m, None, where) \
                        and not self.below_models_error(mod, m) \
                        and not (self.fifth_pass and (self.partial_group_error(mod, m, where)
                                                       or self.category_error(mod, where)
                                                       or self.bracketed_error(mod, m, None, where))):
                    self.fail(where, f"modifier {mod}")
            self.check_modgroups(m, where, skip=self.handled)
        fixed, slots, places = [], [], []   # places: per fixed weapon or slot, the entries each choice gives
        self.fixed_wargear = []             # M172 (D-179): non-weapon wargear every model of the type carries
        self.visit(m, m, where, fixed, slots, places)
        if self.fifth_pass and not self.single and not self.model_points and self.own_points(m):
            # M181d (D-203): a model type's own points, on the non-weapon wargear every model of the type carries: a
            # slot of that one option (D-200's form), every model of the type paying it. The core matches a loadout by
            # its weapons, so the type must carry one piece of such wargear and no other slot an option without weapons.
            if len(self.fixed_wargear) != 1 or any(not o["weapons"] for s in slots for o in s["options"]):
                self.fail(where, "points of its own without one piece of non-weapon wargear to carry them")
            else:
                name = self.fixed_wargear.pop()
                slots.append({"name": name, "default": name,
                              "options": [{"name": name, "weapons": [], "wargear": [name], "points": int(m.pts()),
                                           "_entries": []}]})
                places.append([[]])
                print(f"note: D-079: '{where}': {int(m.pts())} points a model of its own, on its '{name}': a slot of one "
                      "option (D-203)", file=sys.stderr)
        n_of_defaults(slots, mt["default_weapons"])
        limits = self.model_limits(m, places)
        weapons = fixed + [w for s in slots for o in s["options"] for w in o["weapons"]]
        for w in weapons:
            if w not in mt["weapon_options"]:
                self.fail(where, f"'{w}' is not one of the model type's weapon options")
        if set(weapons) != set(mt["weapon_options"]):
            print(f"warning: D-079: '{where}': the slots don't cover the weapon options exactly", file=sys.stderr)
        defaults = fixed + [w for s in slots for o in s["options"] if o["name"] == s["default"] for w in o["weapons"]]
        if sorted(defaults) != sorted(mt["default_weapons"]):
            print(f"warning: D-079: '{where}': the slot defaults differ from default_weapons", file=sys.stderr)
        out = {"model_type": m.name, "fixed": fixed}
        if self.fixed_wargear:
            out["fixed_wargear"] = self.fixed_wargear   # M172 (D-179): left out by offer_weapons_only
        return {**out, "slots": slots, "limits": limits}

    def visit(self, model: LNode, node: LNode, where: str, fixed, slots, places) -> None:
        for k in node.kids():
            kw = f"{where}/{k.name}"
            if k.type == "model" or self.skipped_ok(k, kw):
                continue
            if k.id in self.dropped:
                if (k.bound("min") or 0) >= 1 and not (self.fifth_pass and self.unoffered_model(model, node, kw)):
                    self.fail(kw, "a required entry an exclusion would leave out")
                continue
            if self.detachment_upgrade(k):
                print(f"note: D-079: '{kw}': a detachment's upgrade, left to its muster rule (D-172)", file=sys.stderr)
                continue
            if self.third_pass and self.shown_by_detachment(k):
                # M181c (D-200): hidden unless a detachment is chosen (the Officio Assassinorum's upgrades of Veiled Blade
                # Elimination Force, required there at 10-20 points): that detachment's muster rule, not offered here
                print(f"note: D-079: '{kw}': hidden unless a detachment is chosen; left to its muster rule (D-200)",
                      file=sys.stderr)
                continue
            if k.hidden:
                self.fail(kw, "a hidden entry or group")
            elif k.is_group:
                lo, hi = k.bound("min"), k.bound("max")
                self.check_group(k, kw)
                if lo == 1 and hi == 1:
                    slot = self.read_slot(model, k, kw, in_composite=False)
                    if slot:
                        slots.append(slot)
                        places.append([o["_entries"] for o in slot["options"]])
                elif lo is None and hi is None:
                    self.visit(model, k, kw, fixed, slots, places)   # a container, such as "Wargear"
                elif not lo and hi == 1:
                    # M136 (D-138): an optional group (take at most one): a slot whose default is "None".
                    slot = self.read_slot(model, k, kw, in_composite=False)
                    if slot:
                        slot = optional_slot(slot)
                        slots.append(slot)
                        places.append([o["_entries"] for o in slot["options"]])
                elif lo is not None and lo == hi and lo > 1:
                    # M144 (D-146): take exactly N (the Titans' two arm weapons): N slots of the group's options; an
                    # option's own maximum below N binds across them (model_limits).
                    for n in range(int(lo)):
                        slot = self.read_slot(model, k, kw, in_composite=False)
                        if not slot:
                            break
                        slot["name"] = f"{k.name} {n + 1}"
                        slot["_n_of"] = (k.id, int(lo))
                        slots.append(slot)
                        places.append([o["_entries"] for o in slot["options"]])
                else:
                    self.fail(kw, f"a group with min {lo} and max {hi}")
            elif k.weapon() and not k.bound("min") and k.bound("max") == 1 and k.pts() >= 0 and not any(
                    m.get("field") == PTS for m in k.mods):
                # M136 (D-138): an optional weapon (at most one, none by default): a slot of "None" and the weapon.
                self.check_entry(model, k, kw, in_composite=False)
                self.only_skipped_kids(k, kw)
                slot = optional_slot({"name": k.name, "default": k.name, "options": [
                    {"name": k.name, "weapons": [self.wname(model, k)], "wargear": [], "points": int(k.pts()),
                     "_entries": [k]}]})
                slots.append(slot)
                places.append([o["_entries"] for o in slot["options"]])
            elif not k.weapon() and (k.bound("min") or 0) >= 1 and k.bound("max") == 1 and k.pts() == 0 and \
                    self.fixed_parts(model, k, kw, fixed, places):
                pass                       # M172 (D-179): non-weapon wargear, or a composite of parts, every model has
            elif not k.weapon() and not k.bound("min") and k.bound("max") == 1 and k.pts() >= 0 and not any(
                    m.get("field") == PTS for m in k.mods):
                # M172 (D-179): optional non-weapon wargear or an optional composite (at most one, none by default): a
                # slot of "None" and its choices.
                combos, _ = self.option_combos(model, k, kw, in_composite=False)
                if combos:
                    slot = optional_slot({"name": k.name, "default": combos[0][0], "options": [
                        {"name": n, "weapons": w, "wargear": g, "points": p, "_entries": e}
                        for n, w, g, p, e in combos]})
                    slots.append(slot)
                    places.append([o["_entries"] for o in slot["options"]])
            elif self.third_pass and (k.bound("min") or 0) == 1 and k.bound("max") == 1 and k.pts() > 0 and not any(
                    m.get("field") == PTS for m in k.mods) and self.priced_part(model, k, kw, slots, places):
                pass                       # M181c (D-200): a required part with points (a storm shield at 5 points)
            elif self.fifth_pass and k.weapon() and not k.is_group and (k.bound("min") or 0) > 1 and \
                    (k.bound("max") or 0) >= (k.bound("min") or 0) and k.pts() > 0 and \
                    self.priced_count(model, k, kw, slots, places):
                pass                       # M181d (D-203): N required weapons with points (two multi-meltas at 10)
            elif not k.weapon() or (k.bound("min") or 0) < 1 or k.pts() != 0:
                self.fail(kw, "an entry outside a slot that is not a required weapon without points")
            else:
                self.check_entry(model, k, kw, in_composite=False)
                self.only_skipped_kids(k, kw)
                fixed.append(self.wname(model, k))
                places.append([[k]])

    # -- M181d (D-203): weapon option shapes ------------------------------------------------------------
    def hidden_in_slot(self, g: LNode, k: LNode, where: str) -> bool:
        """M181d (D-203): a hidden entry among a slot's choices (the Death Company Dreadnought's second, hidden "Twin heavy
        bolter"): not offered, a legal subset whether a modifier would show it or not. False when it is the slot's
        default (the slot's reading would change)."""
        dflt = g.raw.get("defaultSelectionEntryId")
        if dflt is not None and dflt in (k.id, k.link_id):
            return False
        print(f"note: D-079: '{where}': '{k.name}' is hidden in slot '{g.name}'; not offered (D-203)", file=sys.stderr)
        return True

    def default_elsewhere(self, g: LNode, dflt: str, entries: list[LNode], where: str) -> "LNode | None":
        """M181d (D-203): a slot's default that is no entry of the slot: another link to one of its entries (the
        Lieutenant's Ceramite Fists), an entry of the same name elsewhere (the Inceptor Sergeant's assault bolters, the
        Inceptors' entry), or an entry of another datasheet (the Death Company Dreadnought's Brutalis fists): that entry,
        else the first entry, as D-070 reads no default. Another entry of this datasheet (an option that holds the slot)
        is not read this way. A default only picks the loadout a unit starts with: every
        entry of the slot is a legal choice either way."""
        other = self.idx.by_id.get(dflt)
        if other is None:
            return None
        target = other.get("targetId")
        hit = next((e for e in entries if target is not None and e.id == target), None)
        how = "a link to it"
        if hit is None:
            hit = next((e for e in entries if e.name == other.get("name")), None)
            how = "an entry of its name"
        if hit is None and self.find_lnode(dflt) is None:
            hit, how = entries[0], "no entry of the slot: the first entry"
        if hit is None:
            return None   # an entry of this datasheet that is no choice of the slot (an option holding it)
        print(f"note: D-079: '{where}': slot '{g.name}': its default {dflt} is {how} (D-203)", file=sys.stderr)
        return hit

    def optional_part_not_offered(self, model: LNode, k: LNode, where: str) -> bool:
        """M181d (D-203): an optional part inside an option (min 0, max 1, no points; the Lieutenant's storm shield with
        his neo-volkite pistol): not offered, the option read without it, a legal subset (its minimum is 0)."""
        if k.is_group or (k.bound("min") or 0) != 0 or k.bound("max") != 1 or k.pts() != 0 or \
                any(m.get("field") == PTS for m in k.mods) or not (k.weapon() or self.wargear_entry(k)):
            return False
        unread = len(self.unread)
        self.check_entry(model, k, where, in_composite=True)
        if len(self.unread) > unread:
            del self.unread[unread:]
            return False
        print(f"note: D-079: '{where}': an optional part inside an option; not offered (D-203)", file=sys.stderr)
        return True

    def priced_count(self, model: LNode, k: LNode, where: str, slots: list, places: list) -> bool:
        """M181d (D-203): a weapon outside a slot with points of its own, at least N > 1 and at most M of it (the Black
        Templars' Gladiator Valiant: 2 to 3 multi-meltas at 10 points each, Wahapedia's "per Multi-melta"): a slot of
        one option, the weapon as D-079 writes a fixed weapon of any count, at N times its points; the copies above N
        not offered (a legal subset: BSData's minimum is N)."""
        n, most = k.bound("min"), k.bound("max")
        unread = len(self.unread)
        self.check_entry(model, k, where, in_composite=True)   # its own min and max are the count, read here
        self.only_skipped_kids(k, where)
        if len(self.unread) > unread:
            del self.unread[unread:]
            return False
        name = self.wname(model, k)
        slots.append({"name": k.name, "default": name, "options": [
            {"name": name, "weapons": [name], "wargear": [], "points": int(n * k.pts()), "_entries": [k]}]})
        places.append([[k]])
        print(f"note: D-079: '{where}': {n} required at {int(k.pts())} points each ({int(n * k.pts())} a model); "
              f"{most - n} more not offered (D-203)", file=sys.stderr)
        return True

    def read_required_together(self, node: LNode, depth: int) -> None:
        """M181d (D-203): an entry's minimum set to 1 while another entry of the unit is selected (the Inceptor
        Sergeant's assault bolters when an Inceptor has them, his plasma exterminators likewise: a uniform squad). The
        format has no "same as the squad", so it is read as a legal subset: the other entry, when it is not its slot's
        default, is not offered (the rule never applies); when it is, both slots offer only their defaults (every model
        takes it, and the entry is then always taken), which holds only when the entry is its own slot's default; else
        the datasheet is not read. The modifiers read here are handled."""
        if depth > 32:
            return
        for k in node.kids():
            if lb_skipped(k.name) or crusade_content(k):
                continue
            if k.is_group and k.bound("min") == 1 and k.bound("max") == 1:
                for e in k.kids():
                    if e.is_group or e.type == "model":
                        continue
                    mins = {c.get("id") for c in e.cons if c.get("type") == "min" and c.get("scope") == "parent"
                            and c.get("field") == "selections"}
                    for m in e.mods:
                        conds = m.get("conditions", [])
                        if not (m.get("field") in mins and m.get("type") == "set" and float(m.get("value", 0)) == 1
                                and not m.get("conditionGroups") and not m.get("repeats") and len(conds) == 1):
                            continue
                        c = conds[0]
                        if not (c.get("field") == "selections" and c.get("scope") in (self.uid, "unit")
                                and c.get("type") == "atLeast" and float(c.get("value", 0)) == 1):
                            continue
                        other = self.find_lnode(c.get("childId"))
                        slot = self.slot_holding(other.id if other else None)
                        if other is None or slot is None or other.type == "model":
                            continue
                        where = f"{self.unit.name}/{k.name}/{e.name}"
                        if other.id in self.dropped:
                            pass
                        elif not self.is_slot_default(slot, other):
                            self.dropped.add(other.id)
                            print(f"note: D-079: '{where}': required with '{other.name}', which is not offered "
                                  "(a uniform squad, D-203)", file=sys.stderr)
                        elif self.is_slot_default(k, e):
                            for g in (slot, k):
                                for x in g.kids():
                                    if not x.is_group and not self.is_slot_default(g, x) and x.id not in self.dropped:
                                        self.dropped.add(x.id)
                                        print(f"note: D-079: '{self.unit.name}/{g.name}': '{x.name}' not offered "
                                              "(a uniform squad: every model takes the default, D-203)",
                                              file=sys.stderr)
                        else:
                            self.fail(where, f"required with '{other.name}', its slot's default, but not its own "
                                      "slot's default (D-203)")
                            continue
                        self.handled.add(id(m))
            self.read_required_together(k, depth + 1)

    def slot_holding(self, entry_id, node: "LNode | None" = None, depth: int = 0) -> "LNode | None":
        """M181d (D-203): the min 1 / max 1 group of the unit that holds an entry directly."""
        node = node or self.unit
        if depth > 32 or entry_id is None:
            return None
        for k in node.kids():
            if lb_skipped(k.name) or crusade_content(k):
                continue
            if k.is_group and k.bound("min") == 1 and k.bound("max") == 1 and \
                    any(x.id == entry_id and not x.is_group for x in k.kids()):
                return k
            if (found := self.slot_holding(entry_id, k, depth + 1)) is not None:
                return found
        return None

    def is_slot_default(self, g: LNode, e: LNode) -> bool:
        """M181d (D-203): whether an entry is its slot's default, as read_slot resolves it (a default elsewhere by
        default_elsewhere's rules; none named: the first entry)."""
        entries = [x for x in g.kids() if not x.is_group and not x.hidden and x.id not in self.dropped
                   and not lb_skipped(x.name)]
        if not entries:
            return False
        dflt = g.raw.get("defaultSelectionEntryId")
        if dflt in (None, "none"):
            return entries[0].id == e.id
        hit = next((x for x in entries if dflt in (x.id, x.link_id)), None)
        if hit is None and (other := self.idx.by_id.get(dflt)) is not None:
            hit = next((x for x in entries if other.get("targetId") is not None and x.id == other["targetId"]), None) \
                or next((x for x in entries if x.name == other.get("name")), None) \
                or (entries[0] if self.find_lnode(dflt) is None else None)
        return hit is not None and hit.id == e.id

    def check_group(self, g: LNode, where: str) -> None:
        for c in g.cons:
            if not (c.get("field") == "selections" and c.get("scope") == "parent"):
                self.fail(where, f"constraint {c}")
        for m in g.mods:
            if self.fourth_pass and (pair := self.identical_error(m)) is not None:
                if not any(p == pair for p, _ in self.identical):
                    self.identical.append((pair, where))   # M185 (D-211): read once however often the group is
                continue
            if id(m) not in self.handled and not self.dropped_modifier(m):
                self.fail(where, f"modifier {m}")
        self.check_modgroups(g, where)

    def fixed_parts(self, model: LNode, k: LNode, where: str, fixed: list, places: list) -> bool:
        """M172 (D-179): a required entry outside a slot that is no weapon: non-weapon wargear every model carries
        (a storm shield), or a composite of required parts (a master-crafted power weapon and storm shield). False when
        it isn't one (its parts aren't all required weapons and wargear)."""
        unread = len(self.unread)
        combos, _ = self.option_combos(model, k, where, in_composite=False)
        if len(self.unread) > unread or len(combos) != 1 or combos[0][3] != 0:
            del self.unread[unread:]
            return False
        _, weapons, wargear, _, ents = combos[0]
        fixed.extend(weapons)
        self.fixed_wargear.extend(g for g in wargear if g not in self.fixed_wargear)
        places.append([ents])
        return True

    def priced_part(self, model: LNode, k: LNode, where: str, slots: list, places: list) -> bool:
        """M181c (D-200): a required entry outside a slot with points of its own (the Thunderwolf Cavalry's storm
        shield, 5 points a model, Wahapedia's "per Storm Shield"): a slot of that one option, every model of the type
        taking it and its points. False when it isn't one choice of required weapons and wargear."""
        unread = len(self.unread)
        combos, _ = self.option_combos(model, k, where, in_composite=False)
        if len(self.unread) > unread or len(combos) != 1:
            del self.unread[unread:]
            return False
        name, weapons, wargear, pts, ents = combos[0]
        slots.append({"name": k.name, "default": name, "options": [
            {"name": name, "weapons": weapons, "wargear": wargear, "points": pts, "_entries": ents}]})
        places.append([ents])
        print(f"note: D-079: '{where}': required, {pts} points a model: a slot of one option (D-200)", file=sys.stderr)
        return True

    def only_skipped_kids(self, node: LNode, where: str) -> None:
        for k in node.kids():
            if not self.skipped_ok(k, f"{where}/{k.name}"):
                self.fail(where, f"'{k.name}' inside '{node.name}'")

    def read_slot(self, model: LNode, g: LNode, where: str, in_composite: bool) -> dict | None:
        entries = []
        for k in g.kids():
            if self.skipped_ok(k, f"{where}/{k.name}"):
                continue
            if k.id in self.dropped:
                continue   # M172 (D-179): not offered (read_exclusions)
            if self.fifth_pass and k.hidden and not k.is_group and self.hidden_in_slot(g, k, where):
                continue   # M181d (D-203): a hidden entry of a slot, not offered
            if k.is_group or k.hidden:
                self.fail(where, f"'{k.name}' in slot '{g.name}'")
            else:
                entries.append(k)
        dflt = g.raw.get("defaultSelectionEntryId")
        if dflt in (None, "none"):
            dnode = entries[0] if entries else None   # D-070: BSData names none: the first entry
        else:
            dnode = next((e for e in entries if dflt in (e.id, e.link_id)), None)
            if dnode is None and entries and self.find_lnode(dflt) is not None and self.find_lnode(dflt).id in self.dropped:
                dnode = entries[0]   # M172 (D-179): the default is not offered: the first entry offered
            if dnode is None and entries and not self.idx.by_id.get(dflt):
                # M172 (D-179): a default id no entry of the catalogues has (a stale id): the first entry, as when
                # BSData names none (D-070).
                print(f"note: D-079: '{where}': slot '{g.name}': its default {dflt} is no entry; the first entry "
                      "(D-179)", file=sys.stderr)
                dnode = entries[0]
            if dnode is None and entries and self.fifth_pass:
                dnode = self.default_elsewhere(g, dflt, entries, where)
            if dnode is None:
                self.fail(where, f"slot '{g.name}': its default {dflt} is not one of its entries")
        options, default = [], None
        for e in entries:
            combos, d = self.option_combos(model, e, f"{where}/{e.name}", in_composite)
            for i, (name, weapons, wargear, pts, ents) in enumerate(combos):
                options.append({"name": name, "weapons": weapons, "wargear": wargear, "points": pts, "_entries": ents})
                if e is dnode and i == d:
                    default = name
        names = [o["name"] for o in options]
        if not options or len(set(names)) != len(names):
            self.fail(where, f"slot '{g.name}' has no options, or two of one name")
            return None
        if default is None:
            # M136 (D-138): the default entry gave no option (the Lieutenant's nested slot crashed here before).
            self.fail(where, f"slot '{g.name}': its default entry gives no option")
            return None
        return {"name": g.name, "default": default, "options": options}

    def option_combos(self, model: LNode, e: LNode, where: str, in_composite: bool) -> tuple[list, int]:
        """D-079: an option's choices (name, weapons, points, entries) and which one is its default: one
        weapon; a composite of min-1 weapons; or one choice per combination of nested min 1 / max 1 groups
        (flattened, the first group varying slowest, named by its choices joined)."""
        if any(m.get("field") == PTS for m in e.mods):
            self.fail(where, "a points modifier on an option")
        self.check_entry(model, e, where, in_composite)
        weapons, ents, nested = ([self.wname(model, e)], [e], []) if e.weapon() else ([], [e], [])
        # M172 (D-179): an option that is non-weapon wargear itself (a Relic Shield in place of a pistol)
        wargear = [e.name] if self.wargear_entry(e) else []
        pts = e.pts()
        for k in e.kids():
            kw = f"{where}/{k.name}"
            if self.skipped_ok(k, kw):
                continue
            if k.hidden:
                self.fail(kw, "a hidden entry or group")
            elif k.is_group and k.bound("min") == 1 and k.bound("max") == 1:
                self.check_group(k, kw)
                slot = self.read_slot(model, k, kw, in_composite=True)
                if slot:
                    nested.append(slot)
            elif not k.is_group and k.weapon() and (k.bound("min") or 0) >= 1:
                if any(m.get("field") == PTS for m in k.mods):
                    self.fail(kw, "a points modifier on a composite part")
                self.check_entry(model, k, kw, in_composite=True)
                self.only_skipped_kids(k, kw)
                weapons.append(self.wname(model, k))
                ents.append(k)
                pts += k.pts()
            elif self.wargear_entry(k) and (k.bound("min") or 0) >= 1:
                # M172 (D-179): a non-weapon part of a composite (the Relic Shield of "Thunder Hammer and Relic Shield")
                if any(m.get("field") == PTS for m in k.mods):
                    self.fail(kw, "a points modifier on a composite part")
                self.check_entry(model, k, kw, in_composite=True)
                wargear.append(k.name)
                ents.append(k)
                pts += k.pts()
            elif self.fifth_pass and self.optional_part_not_offered(model, k, kw):
                pass   # M181d (D-203): an optional part without points inside an option, not offered
            else:
                self.fail(kw, f"'{k.name}' inside option '{e.name}'")
        if nested and (weapons or wargear) and not self.fifth_pass:
            self.fail(where, f"option '{e.name}' mixes weapons and nested groups")
            return [], 0
        if not nested:
            if not weapons and not wargear:
                self.fail(where, f"option '{e.name}' gives no weapon")
                return [], 0
            return [(e.name, weapons, wargear, int(pts), ents)], 0
        # M181d (D-203): an option of required parts and nested slots (the Captain's heavy bolt pistol and master-crafted
        # bolter with a choice of melee weapon): each combination of the nested slots, with the parts; named by the
        # option and its choices
        mixed = bool(weapons or wargear)
        def combo_name(names: list[str]) -> str:
            return f"{e.name}: {joined(names)}" if mixed else joined(names)
        combos = []
        for pick in itertools.product(*[s["options"] for s in nested]):
            combos.append((combo_name([p["name"] for p in pick]), weapons + [w for p in pick for w in p["weapons"]],
                           wargear + [g for p in pick for g in p["wargear"]],
                           int(pts) + sum(p["points"] for p in pick), ents + [x for p in pick for x in p["_entries"]]))
        default_name = combo_name([s["default"] for s in nested])
        return combos, next((i for i, c in enumerate(combos) if c[0] == default_name), 0)

    def wargear_entry(self, k: LNode) -> bool:
        """M172 (D-179): non-weapon wargear: an entry (not a group or a model) with no weapon profile and nothing in it
        but skipped subtrees (Weapon Modifications)."""
        if k.is_group or k.type == "model" or k.weapon() or k.hidden:
            return False
        return all(self.skipped_ok(x, f"{k.name}/{x.name}") for x in k.kids())

    # -- constraints and modifiers on a wargear entry --------------------------------------------------
    def check_entry(self, model: LNode, e: LNode, where: str, in_composite: bool) -> None:
        handled = set()
        for c in e.cons:
            handled.add(c.get("id"))
            if self.dropped_constraint(c):
                continue
            scope, kind = c.get("scope"), c.get("type")
            mods = [m for m in e.mods if m.get("field") == c.get("id") and id(m) not in self.handled]
            if c.get("field") != "selections":
                self.fail(where, f"constraint {c}")
            elif kind == "min":
                if not (scope == "parent" or float(c["value"]) == 0):
                    self.fail(where, f"constraint {c}")   # min 1 in scope parent makes a fixed weapon or part
            elif kind != "max":
                self.fail(where, f"constraint {c}")
            elif self.other_datasheet(scope):
                pass                                       # D-079: scoped to another datasheet: dropped
            elif scope == "parent" and in_composite:
                pass                                       # per composite: it holds each part once
            elif scope in ("parent", "model", model.id):
                self.per_model_max(model, e, c, mods, where)
            elif self.unit_scope(scope):
                self.unit_max(e, c, mods, where)
            else:
                self.fail(where, f"constraint {c}")
        for m in e.mods:
            if id(m) in self.handled:
                continue
            if self.fourth_pass and (pair := self.identical_error(m)) is not None:
                if not any(p == pair for p, _ in self.identical):
                    self.identical.append((pair, where))   # M185 (D-211): on an option (Lychguard), once
                continue
            if m.get("field") not in handled and not self.dropped_modifier(m) \
                    and not self.per_models_error(m, e, model, where) \
                    and not (self.fifth_pass and (self.category_error(m, where)
                                                   or self.bracketed_error(m, e, model, where)
                                                   or self.over_count_error(m, e, model))):
                self.fail(where, f"modifier {m}")
        self.check_modgroups(e, where)

    def per_model_max(self, model: LNode, e: LNode, c: dict, mods: list[dict], where: str) -> None:
        value = int(float(c["value"]))
        shared = c.get("shared", True)
        rec = {"key": e.id if shared else e.link_id, "shared": shared, "weapon": self.wname(model, e), "id": e.id,
               "max": value, "excludes": None, "where": where}
        for m in mods:
            conds = flat_conditions(m)
            if m.get("type") == "set" and float(m.get("value", 0)) == -1 and not conds and not m.get("repeats"):
                return                                     # D-079: an unconditional set -1 removes it
            if (m.get("type") == "set" and float(m.get("value", 1)) == 0 and value == 1 and len(conds) == 1
                    and not m.get("conditionGroups") and not m.get("repeats") and rec["excludes"] is None
                    and conds[0].get("type") == "atLeast" and float(conds[0].get("value", 0)) == 1
                    and conds[0].get("scope") == "model" and conds[0].get("field") == "selections"):
                rec["excludes"] = conds[0].get("childId")  # D-079: a mutual exclusion, read with its mirror
            elif not self.dropped_modifier(m):
                self.fail(where, f"modifier {m} on a per-model maximum")
        rec["option"] = not e.weapon()   # M172 (D-179): an option counted by its entry (a composite or wargear)
        self.per_model.setdefault(model.id, []).append(rec)

    def unit_max(self, e: LNode, c: dict, mods: list[dict], where: str) -> None:
        value = int(float(c["value"]))
        if e.weapon():
            if any(k[1] == e.id for k in self.renames):
                self.fail(where, f"'{e.name}' is written under several names (D-138); it can't be counted by name")
                return
            if self.carriers.get(e.name, set()) - {e.id}:
                if not self.third_pass:
                    self.fail(where, f"'{e.name}' comes from several BSData entries; it can't be counted by name")
                    return
                # M181c (D-200): counted by name over every entry that gives it, a legal subset
                self.by_name[e.name] = min(self.by_name.get(e.name, value), value)
            limit = {"weapons": [e.name], "max": value}
        elif self.fifth_pass and (members := self.fixed_carrier_types(e.id)):
            # M181d (D-203): wargear every model of some model types carries and no other has (the Deathwatch Veterans'
            # storm shields): counted by those model types
            limit = {"model_types": members} if len(members) > 1 else {"model_type": members[0]}
            limit["max"] = value
        else:
            limit = {"option": e.name, "max": value}
        live = [m for m in mods if not self.dropped_modifier(m)]
        if len(live) > 1:
            self.fail(where, "several modifiers on a unit maximum")
            return
        for m in live:
            conds = m.get("conditions", [])
            reps = m.get("repeats", [])
            c0 = conds[0] if len(conds) == 1 else {}
            if (m.get("type") == "set" and len(conds) == 1 and not m.get("conditionGroups") and not reps
                    and c0.get("childId") == "model" and c0.get("field") == "selections"
                    and self.unit_scope(c0.get("scope")) and c0.get("type") in ("lessThan", "atLeast")):
                t, new = int(float(c0["value"])), int(float(m["value"]))
                if c0["type"] == "lessThan":
                    limit["below_models"] = {"models": t, "max": new}
                else:
                    limit["max"], limit["below_models"] = new, {"models": t, "max": value}
            elif (m.get("type") == "increment" and not conds and not m.get("conditionGroups") and len(reps) == 1
                    and reps[0].get("childId") == "model" and reps[0].get("field") == "selections"
                    and self.unit_scope(reps[0].get("scope")) and not reps[0].get("roundUp")):
                limit["per_models"] = {"models": int(float(reps[0]["value"])),
                                       "add": int(float(m["value"])) * int(reps[0].get("repeats", 1))}
            elif self.sixth_pass and m.get("type") == "increment" and float(m.get("value", 0)) > 0 and \
                    self.unit_scope(c0.get("scope")) and (t := self.size_threshold(m)) is not None:
                # M201 (D-231): the unit maximum raised by N from a number of models (the Tempestus Scions' flamer, one
                # and one more "if this unit contains 10 models", BSData's "equal to 10", the composition's maximum)
                limit["max"], limit["below_models"] = value + int(float(m["value"])), {"models": t, "max": value}
            else:
                self.fail(where, f"modifier {m} on a unit maximum")
                return
        self.add_unit_limit(limit)

    POOL_TESTS = {"atLeast": lambda n, v: n >= v, "greaterThan": lambda n, v: n > v, "equalTo": lambda n, v: n == v,
                  "lessThan": lambda n, v: n < v, "atMost": lambda n, v: n <= v}

    def pool_conditions(self, m: dict, needs_pool: bool = False) -> list[tuple] | None:
        """M181d (D-203): a points set's conditions (one "and" of them, plain or in one group) as (what, test, value):
        what is "*" (the unit's models) or the model types of a pool it counts. None when one isn't such a count, or
        (needs_pool) when none counts a pool."""
        groups = m.get("conditionGroups", [])
        if m.get("repeats") or len(groups) > 1 or (groups and (groups[0].get("type") != "and" or
                                                              groups[0].get("conditionGroups") or
                                                              groups[0].get("localConditionGroups"))):
            return None
        conds = m.get("conditions", []) + (groups[0].get("conditions", []) if groups else [])
        out = []
        for c in conds:
            if c.get("field") != "selections" or c.get("type") not in self.POOL_TESTS or \
                    not (self.unit_like_scope(c.get("scope")) or c.get("scope") in ("self", self.uid)):
                return None
            if c.get("childId") == "model" or self.models_group(c.get("childId")):
                what = "*"
            elif (members := self.pool_members(c.get("childId"))) is not None:
                what = frozenset(members)
            else:
                return None
            out.append((what, c["type"], int(float(c.get("value", 0))), c.get("childId")))
        if not out or (needs_pool and not any(w != "*" for w, *_ in out)):
            return None
        return out

    def pool_bounds(self, members: frozenset, child_id) -> tuple[int, int]:
        """M181d (D-203): the most and least of a pool BSData allows: its model types' own, within a group's own
        constraints when the pool is a group."""
        types = [t for t in self.model_types if t["name"] in members]
        lo = sum(self.min_changes.get(t["name"], t["min"]) or 0 for t in types)
        hi = sum(t["max"] for t in types)
        g = self.find_lnode(child_id)
        if g is not None and g.is_group:
            for c in g.cons:
                if c.get("field") == "selections" and c.get("scope") == "parent" and c.get("type") in ("min", "max"):
                    v = int(float(c.get("value", 0)))
                    lo, hi = (max(lo, v), hi) if c["type"] == "min" else (lo, min(hi, v))
        return lo, hi

    def pool_brackets(self, mods: list[dict], base: int | None, comp_min: int, comp_max: int) -> list[dict] | None:
        """M181d (D-203): points set by counts of pools of the unit's model types (the Wolf Guard Headtakers: 85 for 3
        Headtakers, 115 with 1-3 Hunting Wolves, 170 for 4-6 Headtakers alone, 230 with Hunting Wolves; BSData's sets
        applied in order, the last that holds counting), which the engine's brackets by the unit's models can't tell
        apart. Read as brackets by the unit's models with at most one unit limit on one pool (a maximum by the unit's
        models, D-079's below_models and per_models) chosen to keep the most unit compositions, so that every unit the
        limit allows is one BSData allows (each pool within its own bounds, the minimums the engine doesn't hold
        among them) and costs what BSData says: a legal subset, never under-costed (own decision). The pools must
        split the model types between them. None (with the reason) when no such limit exists."""
        parsed = [self.pool_conditions(m) for m in mods]
        if base is None or any(p is None for p in parsed):
            self.fail(self.unit.name, "points set by counts this reader can't read")
            return None
        child = {}
        for p in parsed:
            for what, _, _, cid in p:
                if what != "*":
                    child.setdefault(what, cid)
        pools = sorted(child, key=lambda w: sorted(w))
        names = [t["name"] for t in self.model_types]
        if sum(len(x) for x in pools) != len(names) or set().union(*pools) != set(names):
            self.fail(self.unit.name, "points set by counts of pools that don't split the model types")
            return None
        legal = {x: self.pool_bounds(x, child[x]) for x in pools}
        engine = {}
        for x in pools:   # what the engine holds: the model types' own bounds and a unit limit's plain maximum
            types = [t for t in self.model_types if t["name"] in x]
            lo = sum(self.min_changes.get(t["name"], t["min"]) or 0 for t in types)
            hi = sum(t["max"] for t in types)
            for lim in self.unit_limits:
                if set(lim.get("model_types", [lim.get("model_type")])) == set(x) and \
                        "below_models" not in lim and "per_models" not in lim:
                    hi = min(hi, lim["max"])
            engine[x] = (lo, hi)
        configs = [c for c in itertools.product(*(range(engine[x][0], engine[x][1] + 1) for x in pools))
                   if comp_min <= sum(c) <= comp_max]

        def price(c) -> int:
            counts = dict(zip(pools, c))
            out = base
            for m, conds in zip(mods, parsed):
                if all(self.POOL_TESTS[t](sum(c) if w == "*" else counts[w], v) for w, t, v, _ in conds):
                    out = int(float(m["value"]))
            return out
        prices = {c: price(c) for c in configs}
        ok = {c: all(legal[x][0] <= n <= legal[x][1] for x, n in zip(pools, c)) for c in configs}

        def allowed(limit) -> list | None:
            if limit is None:
                keep = configs
            else:
                i, most, below, per = limit
                keep = []
                for c in configs:
                    t = sum(c)
                    cap = most + (per[1] * (t // per[0]) if per else 0)
                    if below and t < below[0]:
                        cap = min(cap, below[1])
                    if c[i] <= cap:
                        keep.append(c)
            by_total: dict[int, int] = {}
            for c in keep:
                if not ok[c] or by_total.setdefault(sum(c), prices[c]) != prices[c]:
                    return None
            return keep if keep else None
        best, best_n = None, -1
        if (k := allowed(None)) is not None:
            best, best_n = (None, k), len(k)
        for i, x in enumerate(pools):
            hi = engine[x][1]
            belows = [None] + [(n, a) for n in range(comp_min + 1, comp_max + 1) for a in range(0, hi + 1)]
            pers = [None] + [(mm, add) for mm in range(1, comp_max + 1) for add in range(1, hi + 1)]
            for per in pers:
                for below in belows:
                    for most in range(0, hi + 1):
                        k = allowed((i, most, below, per))
                        if k is not None and len(k) > best_n:
                            best, best_n = ((i, most, below, per), k), len(k)
        if best is None:
            self.fail(self.unit.name, "points set by counts of pools: no unit limit makes each unit size one price")
            return None
        limit, keep = best
        totals = sorted({sum(c) for c in keep})
        out: list[dict] = []
        for t in totals:
            p = next(prices[c] for c in keep if sum(c) == t)
            if not out or out[-1]["points"] != p:
                out.append({"min_models": t, "points": p})
        out[0]["min_models"] = comp_min
        if limit is not None:
            # the core reads a limit's below_models or its per_models, not both: two limits, the least binding
            i, most, below, per = limit
            x = sorted(pools[i])
            what = {"model_types": x} if len(x) > 1 else {"model_type": x[0]}
            if below:
                self.add_unit_limit({**what, "max": engine[pools[i]][1],
                                     "below_models": {"models": below[0], "max": below[1]}})
            if per or most < engine[pools[i]][1] or not below:
                self.add_unit_limit({**what, "max": most, **({"per_models": {"models": per[0], "add": per[1]}}
                                                            if per else {})})
        lost = len([c for c in configs if ok[c]]) - len(keep)
        print(f"note: D-079: {self.unit.name}: points by the counts of {joined([' + '.join(sorted(x)) for x in pools])}; "
              f"{lost} of the compositions BSData allows not offered, so each unit size has one price (D-203)",
              file=sys.stderr)
        return out

    def unoffered_model(self, model: LNode, node: LNode, where: str) -> bool:
        """M181d (D-203): a required entry of a model type (outside any option) that an exclusion read strictly leaves
        out (the Vanguard Veteran w/ Shield's combat shield, D-179's exclusion keeping every Heavy Bolt Pistol): that
        model type is not offered (a unit limit of 0), the other model types making up the unit, a legal subset. Only
        for a model type of a unit with a minimum of 0."""
        mt = next((t for t in self.model_types if t["name"] == model.name), None)
        if self.single or node is not model or mt is None or self.min_changes.get(mt["name"], mt["min"]) != 0:
            return False
        if mt["name"] not in self.unoffered:
            self.unoffered.append(mt["name"])
            print(f"note: D-079: '{where}': required and not offered; '{model.name}' is not offered (D-203)",
                  file=sys.stderr)
        return True

    def group_cost_modifier(self, m: dict, k: LNode, where: str) -> bool:
        """M181d (D-203): a points modifier on a unit-level group of model types (the Victrix Honour Guard's group,
        +20 with an earlier copy): a BSData group has no cost of its own, so the modifier changes nothing; the unit's
        points are its own entry's (Wahapedia's agree: 120 for the first two copies, not 140 for the second)."""
        if m.get("field") != PTS or not k.is_group or any(c.get("typeId") == PTS for c in
                                                            k.raw.get("costs", []) + k.link.get("costs", [])):
            return False
        print(f"note: D-079: '{where}': a points modifier on a group, which has no cost; changes nothing (D-203)",
              file=sys.stderr)
        return True

    def roster_cap(self, m: LNode, mt: dict, c: dict) -> bool:
        """M181d (D-203): a model type's maximum N in the army (scope "roster", no modifier: the Victrix Honour Guard's
        one Chapter Champion and one Chapter Ancient), which the unit's list can't count across its copies: the unit's
        copy limit capped at N over the model type's most in one unit, so no army holds more, a legal subset (own
        decision: the model type stays on offer). None when it would cap the copies at 0."""
        if c.get("field") != "selections" or c.get("type") != "max" or c.get("scope") != "roster" or \
                any(x.get("field") == c.get("id") for x in m.mods) or \
                any(x.get("field") == c.get("id") for g in m.modgroups for x in g.get("modifiers", [])):
            return False
        n, most = int(float(c.get("value", 0))), mt["max"]
        if most < 1 or n // most < 1:
            return False
        self.roster_caps.append(n // most)
        print(f"note: D-079: '{self.unit.name}/{m.name}': at most {n} in the army; the unit's copies capped at "
              f"{n // most} (D-203)", file=sys.stderr)
        return True

    def unit_scoped_type_max(self, m: LNode, mt: dict, c: dict) -> bool:
        """M201 (D-231): a model type's maximum scoped to the unit's own entry (the Kasrkin's special weapon troopers,
        "max 2" in scope abe4-...: the unit itself), with no maximum of its own scoped to its parent and no modifier of
        it: the most of that model type in the unit, which the composition already reads as the type's maximum (D-138,
        collect_model) and the engine's model_types check. Read only when the two agree."""
        if c.get("field") != "selections" or c.get("type") != "max" or c.get("scope") != self.uid or \
                any(x.get("type") == "max" and x.get("field") == "selections" and x.get("scope") == "parent"
                    for x in m.cons) or \
                any(x.get("field") == c.get("id") for x in m.mods) or \
                any(x.get("field") == c.get("id") for g in m.modgroups for x in g.get("modifiers", [])):
            return False
        return mt["max"] == int(float(c.get("value", 0)))

    def own_points(self, m: LNode) -> bool:
        """M181d (D-203): a model type, not hidden, with points of its own beside the unit's cost (the Wolf Guard
        Terminator w/ storm shield, 5 points a model, Wahapedia's "per Storm Shield"), none of them changed by a
        modifier: read as a slot of one option with those points, so every model of the type pays them."""
        return not m.hidden and m.pts() > 0 and not any(x.get("field") == PTS for x in m.mods) and not any(
            x.get("field") == PTS for g in m.modgroups for x in g.get("modifiers", []))

    def lowered_minimum(self, mod: dict, m: LNode, where: str) -> bool:
        """M181d (D-203): a model type's own minimum lowered under conditions (the Sword Brothers' 4 set to 3 with a Sword
        Brother with twin lightning claws in the unit): read without it, a legal subset (the minimum as written binds
        more), as D-172 reads a maximum raised. A set to a lower value or a decrement, with conditions or repeats."""
        own_min = {c.get("id"): float(c.get("value", 0)) for c in m.cons
                   if c.get("type") == "min" and c.get("scope") == "parent" and c.get("field") == "selections"}
        if mod.get("field") not in own_min or self.dropped_modifier(mod) or not (
                mod.get("conditions") or mod.get("conditionGroups") or mod.get("repeats")):
            return False
        value = float(mod.get("value", 0))
        if not (mod.get("type") == "set" and value < own_min[mod["field"]] or
                mod.get("type") == "decrement" and value > 0):
            return False
        print(f"note: D-079: '{where}': its minimum lowered under conditions; read without it (D-203)", file=sys.stderr)
        return True

    def over_count_error(self, m: dict, target: LNode, model: LNode | None) -> bool:
        """M181d (D-203): 'add error' with one plain condition, more than K (or at least K + 1) of the entry it is on in
        the unit (the Sword Brethren's "Max 2 {this} per 4 models" once more than 4 hand flamers): a unit limit of K on
        that weapon or option, exactly the error."""
        conds = m.get("conditions", [])
        if m.get("field") != "error" or m.get("type") != "add" or m.get("conditionGroups") or m.get("repeats") or \
                len(conds) != 1:
            return False
        c = conds[0]
        if c.get("childId") not in (target.id, target.link_id) or c.get("field") != "selections" or \
                not self.unit_like_scope(c.get("scope")) or c.get("type") not in ("greaterThan", "atLeast"):
            return False
        k = int(float(c.get("value", 0))) - (1 if c["type"] == "atLeast" else 0)
        if k < 0:
            return False
        if target.type == "model":
            limit = {"model_type": target.name}
        elif target.weapon() and model is not None:
            name = self.wname(model, target)
            if any(key[1] == target.id for key in self.renames) or self.carriers.get(name, set()) - {target.id}:
                return False
            limit = {"weapons": [name]}
        elif not target.is_group:
            limit = {"option": target.name}
        else:
            return False
        self.add_unit_limit({**limit, "max": k})
        return True

    def model_error_group(self, m: dict, model: LNode, own_max: int) -> bool:
        """D-079: 'add error' when fewer than T models and more than K of this model type in the unit:
        at most K below T models; from T models the model type's own (02.06) max."""
        if m.get("field") != "error" or m.get("type") != "add" or m.get("conditions") or m.get("repeats"):
            return False
        groups = m.get("conditionGroups", [])
        if len(groups) != 1 or groups[0].get("type") != "and" or groups[0].get("conditionGroups") \
                or groups[0].get("localConditionGroups"):
            return False
        conds = groups[0].get("conditions", [])
        lt = [c for c in conds if c.get("type") == "lessThan" and c.get("childId") == "model"
              and self.unit_scope(c.get("scope")) and c.get("field") == "selections"]
        gt = [c for c in conds if c.get("type") == "greaterThan" and c.get("childId") == model.id
              and self.unit_scope(c.get("scope")) and c.get("field") == "selections"]
        if len(conds) != 2 or len(lt) != 1 or len(gt) != 1:
            return False
        self.add_unit_limit({"model_type": model.name, "max": own_max,
                             "below_models": {"models": int(float(lt[0]["value"])), "max": int(float(gt[0]["value"]))}})
        return True

    def unit_like_scope(self, scope) -> bool:
        """M164 (D-170): the unit itself, by its id, "unit", or an entry or link of the same name (BSData scopes a
        count to the shared entry or to the link that reaches it)."""
        if self.unit_scope(scope) or scope == "unit-self":
            return True
        n = self.idx.by_id.get(scope)
        return isinstance(n, dict) and n.get("name") == self.unit.name and n.get("type") not in ("model", "upgrade")

    def per_models_error(self, m: dict, target: LNode, model: LNode | None, where: str) -> bool:
        """M164 (D-170): 'add error' worded "Max N <x> per M models", its condition groups (one "and", or an "or" of
        them) each "fewer than T models and more than K of <x>" with K = N x ((T - 1) / M): a unit limit of N per M
        models on <x>, the model type or the weapon `target` is. Any other wording or count is not read."""
        if m.get("field") != "error" or m.get("type") != "add" or m.get("conditions") or m.get("repeats"):
            return False
        # M172 (D-179): also "Max {this} per M models" (one) and "Max N per M models"
        words = re.fullmatch(r"Max (?:(\d+) )?(?:.+ )?per (\d+) models", str(m.get("value", "")))
        groups = m.get("conditionGroups", [])
        if not words or len(groups) != 1:
            return False
        n, per = int(words.group(1) or 1), int(words.group(2))
        g = groups[0]
        counted: set = set()
        ands = [g] if g.get("type") == "and" else g.get("conditionGroups", []) if g.get("type") == "or" else []
        if not ands or (g.get("type") == "or" and g.get("conditions")):
            return False
        for a in ands:
            conds = a.get("conditions", [])
            if a.get("type") != "and" or a.get("conditionGroups") or a.get("localConditionGroups") or len(conds) != 2:
                return False
            lt = [c for c in conds if c.get("type") == "lessThan"
                  and (c.get("childId") == "model" or self.models_group(c.get("childId")))
                  and self.unit_like_scope(c.get("scope")) and c.get("field") == "selections"]
            gt = [c for c in conds if c.get("type") in ("greaterThan", "atLeast") and c.get("childId") not in (None, "model")
                  and self.unit_like_scope(c.get("scope")) and c.get("field") == "selections"]
            if len(lt) != 1 or len(gt) != 1:
                return False
            # M172 (D-179): "at least K + 1" is "more than K"
            t = int(float(lt[0]["value"]))
            k = int(float(gt[0]["value"])) - (1 if gt[0]["type"] == "atLeast" else 0)
            if k != n * ((t - 1) // per):
                return False
            counted.add(gt[0]["childId"])
        if counted != {target.id}:
            # M172 (D-179): the condition counts another entry of the unit than the one the error is on (a model
            # type's error counting its plasma pistols): a model type, a group of model types, or a weapon
            node = self.find_lnode(next(iter(counted))) if len(counted) == 1 else None
            members = self.pool_members(next(iter(counted))) if len(counted) == 1 else None
            if node is not None and node.type == "model":
                limit = {"model_type": node.name}
            elif members:
                limit = {"model_types": members} if len(members) > 1 else {"model_type": members[0]}
            elif node is not None and not node.is_group and node.weapon() and not any(
                    key[1] == node.id for key in self.renames) and not self.carriers.get(node.name, set()) - {node.id}:
                limit = {"weapons": [node.name]}
            else:
                return False
        elif target.type == "model":
            limit = {"model_type": target.name}
        elif target.weapon() and model is not None:
            name = self.wname(model, target)
            if any(key[1] == target.id for key in self.renames):
                return False
            if self.carriers.get(name, set()) - {target.id}:
                if not self.third_pass:
                    return False
                # M181c (D-200): a weapon several entries give (the Khorne Berzerkers' plasma pistols): counted by name
                # over all of them, a legal subset (the name's count bounds each entry's), when no model carries one
                # by default (checked once the wargear is read)
                self.by_name[name] = min(self.by_name.get(name, n), n * (self.comp[0] // per) if self.comp else 0)
            limit = {"weapons": [name]}
        elif self.third_pass and target.is_group and (members := self.pool_members(target.id)):
            # M181c (D-200): an error on a group of model types (the Plague Marines' "Special weapons"): those types
            limit = {"model_types": members} if len(members) > 1 else {"model_type": members[0]}
        elif self.fifth_pass and not target.is_group and not target.weapon() and \
                (members := self.fixed_carrier_types(target.id)):
            # M181d (D-203): an error on wargear every model of some model types carries (the Deathwatch Veterans'
            # "Max 2 storm shields per 5 models"): those model types
            limit = {"model_types": members} if len(members) > 1 else {"model_type": members[0]}
        else:
            return False
        limit.update({"max": 0, "per_models": {"models": per, "add": n}})
        self.add_unit_limit(limit)
        return True

    def below_models_error(self, m: dict, target: LNode) -> bool:
        """M172 (D-179): 'add error' worded "Unit must have N models to include a {this}" on a model type, its one
        condition group "fewer than N models and at least 1 of {this}": a unit limit of none of the model type below N
        models (the model type's own maximum from N). The count may be of a group of the unit's model types (the Nemesis
        Claw's "fewer than 9" of its 4-9 Legionaries): the model types outside it, each of a fixed number, make up N."""
        if m.get("field") != "error" or m.get("type") != "add" or m.get("conditions") or m.get("repeats"):
            return False
        words = re.fullmatch(r"Unit must have (\d+) models to include a \{this\}", str(m.get("value", "")))
        groups = m.get("conditionGroups", [])
        if not words or target.type != "model" or len(groups) != 1:
            return False
        g, n = groups[0], int(words.group(1))
        conds = g.get("conditions", [])
        if g.get("type") != "and" or g.get("conditionGroups") or g.get("localConditionGroups") or len(conds) != 2:
            return False
        lt = [c for c in conds if c.get("type") == "lessThan" and c.get("childId") == "model"
              and c.get("field") == "selections" and float(c["value"]) + self.outside_fixed(c.get("scope")) == n]
        has = [c for c in conds if c.get("type") == "atLeast" and c.get("childId") == target.id
               and (self.unit_like_scope(c.get("scope")) or c.get("scope") == "parent") and c.get("field") == "selections" and float(c["value"]) == 1]
        mt = next((t for t in self.model_types if t["name"] == target.name), None)
        if len(lt) != 1 or len(has) != 1 or mt is None:
            return False
        self.add_unit_limit({"model_type": target.name, "max": mt["max"], "below_models": {"models": n, "max": 0}})
        return True

    def outside_fixed(self, scope) -> float:
        """M172 (D-179): for a count scoped to the unit, 0; to a group of its model types, the models outside the group
        when each model type outside it has a fixed number (min = max); otherwise NaN (never equal)."""
        if self.unit_like_scope(scope):
            return 0
        members = self.pool_members(scope)
        if not members:
            return float("nan")
        outside = [t for t in self.model_types if t["name"] not in members]
        if any(t["min"] != t["max"] for t in outside):
            return float("nan")
        return sum(t["min"] for t in outside)

    # -- M181d (D-203): the fifth pass's forms ----------------------------------------------------------
    def entries_in_unit(self) -> list[tuple["LNode", "LNode", "LNode | None"]]:
        """M181d (D-203): every entry and group of the unit's tree as reached (skipped subtrees left out), with its
        parent and the model type it sits under (None above the model types)."""
        out: list = []

        def walk(node: LNode, model: "LNode | None", depth: int) -> None:
            for k in node.kids():
                if lb_skipped(k.name) or crusade_content(k) or depth > 32:
                    continue
                out.append((k, node, model))
                walk(k, k if k.type == "model" else model, depth + 1)
        walk(self.unit, self.unit if self.single else None, 0)
        return out

    def crusade_entry(self, entry_id) -> bool:
        """M181d (D-203): an entry with a cost of another game mode (a Crusade Battle Honour)."""
        n = self.idx.by_id.get(entry_id)
        return isinstance(n, dict) and any(c.get("typeId") in self.cost_types - {PTS} and float(c.get("value", 0)) != 0
                                           for c in n.get("costs", []))

    def crusade_tied(self, node: "LNode") -> bool:
        """M181d (D-203): an optional upgrade without points that only a Crusade entry makes required (the Ravenwing
        Champion's "Archeotech Armament upgrade", its minimum set to 1 with the Archeotech Armament Battle Honour):
        Crusade content, skipped like it, a legal subset (it is optional in every other game)."""
        if node.type != "upgrade" or node.pts() != 0 or any(m.get("field") == PTS for m in node.mods):
            return False
        mins = {c.get("id") for c in node.cons if c.get("type") == "min"}
        if any(c.get("type") == "min" and float(c.get("value", 0)) != 0 for c in node.cons) or \
                any(c.get("type") not in ("min", "max") for c in node.cons):
            return False
        tied = False
        for m in node.mods:
            if m.get("field") in mins:
                conds = flat_conditions(m)
                if not conds or m.get("repeats") or not all(self.crusade_entry(c.get("childId")) for c in conds):
                    return False
                tied = True
            elif not (m.get("field") == "hidden" and m.get("value") is True) and m.get("field") != "category" \
                    and not self.dropped_modifier(m):
                return False
        return tied

    def size_gap(self, m: dict, group: "LNode", where: str) -> bool:
        """M181d (D-203): a group of every model type of the unit whose own minimum is set to V when it holds more than
        T models (the Deathwatch Veterans' 5 or 10, "set to 10 when more than 5"): no unit of T + 1 to V - 1 models, a
        unit limit on all the model types together of T below V models. True when read."""
        mins = {c.get("id"): c for c in group.cons if c.get("type") == "min" and c.get("scope") == "parent"
                and c.get("field") == "selections"}
        maxes = [int(float(c["value"])) for c in group.cons if c.get("type") == "max" and c.get("scope") == "parent"
                 and c.get("field") == "selections"]
        conds = m.get("conditions", [])
        if m.get("field") not in mins or m.get("type") != "set" or m.get("conditionGroups") or m.get("repeats") or \
                len(conds) != 1 or len(maxes) != 1:
            return False
        c = conds[0]
        members = self.pool_members(group.id)
        if not members or set(members) != {mt["name"] for mt in self.model_types} or \
                c.get("field") != "selections" or c.get("type") not in ("greaterThan", "atLeast") or \
                not (c.get("childId") == "model" or self.models_group(c.get("childId"))) or \
                not (c.get("scope") == "parent" or self.unit_like_scope(c.get("scope"))):
            return False
        t = int(float(c["value"])) - (1 if c["type"] == "atLeast" else 0)
        v, hi = int(float(m["value"])), maxes[0]
        if not (self.size_range[0] <= t < v <= hi):
            return False
        limit = {"model_types": members} if len(members) > 1 else {"model_type": members[0]}
        limit.update({"max": hi, "below_models": {"models": v, "max": t}})
        self.add_unit_limit(limit)
        self.handled.add(id(m))
        print(f"note: D-079: '{where}': {t} models or from {v}: a unit limit (D-203)", file=sys.stderr)
        return True

    def counted_limit(self, child_id) -> dict | None:
        """M181d (D-203): what a count of `child_id` in the unit is as a unit limit: a model type, a group of model
        types, or a weapon no other entry gives (by name). None for anything else."""
        node = self.find_lnode(child_id)
        members = self.pool_members(child_id)
        if node is not None and node.type == "model":
            return {"model_type": node.name}
        if members:
            return {"model_types": members} if len(members) > 1 else {"model_type": members[0]}
        if node is not None and not node.is_group and node.weapon() and not any(
                key[1] == node.id for key in self.renames) and not self.carriers.get(node.name, set()) - {node.id}:
            return {"weapons": [node.name]}
        return None

    def bracketed_error(self, m: dict, target: "LNode", model: "LNode | None", where: str) -> bool:
        """M181d (D-203): 'add error' whose condition groups are two size brackets, each "models in a range and more
        than K of <x>" (the Ravenwing grenade launchers: more than 1 below 6 models, more than 2 from 6): a unit limit on
        <x> of K2 from the bracket's start and K1 below it, read from the conditions, not the wording. True when
        read."""
        if m.get("field") != "error" or m.get("type") != "add" or m.get("conditions") or m.get("repeats"):
            return False
        groups = m.get("conditionGroups", [])
        if len(groups) != 1 or groups[0].get("type") != "or" or groups[0].get("conditions"):
            return False
        ands = groups[0].get("conditionGroups", [])
        if len(ands) != 2:
            return False
        brackets, counted = [], set()
        for a in ands:
            conds = a.get("conditions", [])
            if a.get("type") != "and" or a.get("conditionGroups") or a.get("localConditionGroups") or len(conds) != 2:
                return False
            size = [c for c in conds if (c.get("childId") == "model" or self.models_group(c.get("childId")))
                    and self.unit_like_scope(c.get("scope")) and c.get("field") == "selections"]
            more = [c for c in conds if c.get("childId") not in (None, "model") and not self.models_group(c.get("childId"))
                    and c.get("type") in ("greaterThan", "atLeast") and c.get("field") == "selections"
                    and self.unit_like_scope(c.get("scope"))]
            if len(size) != 1 or len(more) != 1:
                return False
            s, x = size[0], more[0]
            v = int(float(s["value"]))
            lo, hi = {"lessThan": (None, v - 1), "atMost": (None, v), "atLeast": (v, None),
                      "greaterThan": (v + 1, None)}.get(s.get("type"), (0, 0))
            if lo == hi == 0:
                return False
            k = int(float(x["value"])) - (1 if x["type"] == "atLeast" else 0)
            brackets.append((lo, hi, k))
            counted.add(x["childId"])
        below = next((b for b in brackets if b[0] is None and b[1] is not None), None)
        above = next((b for b in brackets if b[1] is None and b[0] is not None), None)
        if below is None or above is None or below[1] + 1 != above[0] or len(counted) != 1:
            return False
        limit = self.counted_limit(next(iter(counted)))
        if limit is None:
            return False
        limit.update({"max": above[2], "below_models": {"models": above[0], "max": below[2]}})
        self.add_unit_limit(limit)
        return True

    def category_holders_in_unit(self, cat_id) -> list["LNode"] | None:
        """M181d (D-203): the entries of the unit that carry a category (by their own category links or their link's),
        or None when a modifier could add it to others."""
        out = []
        for k, _, _ in self.entries_in_unit():
            if any(m.get("field") == "category" and m.get("value") == cat_id for m in k.mods) or any(
                    m.get("field") == "category" and m.get("value") == cat_id for g in k.modgroups
                    for m in g.get("modifiers", [])):
                return None
            if any(l.get("targetId") == cat_id for src in (k.raw, k.link) for l in src.get("categoryLinks", []) or []):
                out.append(k)
        return out

    def category_error(self, m: dict, where: str) -> bool:
        """M181d (D-203): 'add error' when the unit holds more than K of a category (the Death Company Marines' "Max 1
        pistol replacement in squad", counting the "Pistol replacement" its hand flamers, inferno and plasma pistols
        carry): a unit limit of K on the weapons that carry it, counted by name where no other entry gives those
        weapons, or on the model types that carry it. True when read."""
        conds = m.get("conditions", [])
        if m.get("field") != "error" or m.get("type") != "add" or m.get("conditionGroups") or m.get("repeats") or \
                len(conds) != 1:
            return False
        c = conds[0]
        cat = self.idx.by_id.get(c.get("childId"))
        if not isinstance(cat, dict) or "type" in cat or c.get("field") != "selections" or \
                not self.unit_like_scope(c.get("scope")) or c.get("type") not in ("greaterThan", "atLeast"):
            return False
        holders = self.category_holders_in_unit(c["childId"])
        if not holders:
            return False
        most = int(float(c["value"])) - (1 if c["type"] == "atLeast" else 0)
        if all(h.type == "model" for h in holders):
            names = [mt["name"] for mt in self.model_types if mt["name"] in {h.name for h in holders}]
            limit = {"model_types": names} if len(names) > 1 else {"model_type": names[0]}
        elif all(not h.is_group and h.type != "model" and h.weapon() for h in holders):
            ids = {h.id for h in holders}
            names = sorted({h.name for h in holders})
            if any(key[1] in ids for key in self.renames) or any(self.carriers.get(n, set()) - ids for n in names):
                return False
            limit = {"weapons": names}
        else:
            return False
        limit["max"] = most
        self.add_unit_limit(limit)
        print(f"note: D-079: '{where}': at most {most} of '{cat.get('name')}' in the unit, a unit limit (D-203)",
              file=sys.stderr)
        return True

    def fixed_carrier_types(self, entry_id) -> list[str] | None:
        """M181d (D-203): the model types that each carry the entry as a required part (one per model, outside any slot),
        when no other place in the unit has it; else None."""
        entries = self.entries_in_unit()
        parent_of = {id(k): parent for k, parent, _ in entries}
        found = set()
        for k, parent, model in entries:
            if k.id != entry_id:
                continue
            p = parent
            while p is not None and p is not model and p.is_group and p.bound("min") is None and \
                    p.bound("max") is None:
                p = parent_of.get(id(p))
            if model is None or p is not model or (k.bound("min") or 0) < 1 or k.bound("max") != 1:
                return None
            found.add(model.name)
        return [mt["name"] for mt in self.model_types if mt["name"] in found] or None

    def group_caps(self) -> list[tuple[set, int]]:
        """M181d (D-203): the unit's groups of model types with their own maximums no modifier changes, smallest first."""
        out = []
        for k, _, _ in self.entries_in_unit():
            if not k.is_group or not (members := self.pool_members(k.id)):
                continue
            for c in k.cons:
                if c.get("field") == "selections" and c.get("scope") == "parent" and c.get("type") == "max" and not any(
                        m.get("field") == c.get("id") for m in k.mods) and not any(
                        m.get("field") == c.get("id") for g in k.modgroups for m in g.get("modifiers", [])):
                    out.append((set(members), int(float(c["value"]))))
        return sorted(out, key=lambda x: (len(x[0]), x[1]))

    def check_group_minima(self, comp_min: int) -> None:
        """M181d (D-203): a group of model types' own minimum (the Fortis Kill Team's 2 Intercessors with plasma
        incinerators) is not written: the fifth pass reads a datasheet only where the composition's minimum holds it,
        the most the model types outside the group can have (their groups' maximums, else their own) leaving it."""
        caps = self.group_caps()
        maxes = {mt["name"]: mt["max"] or 0 for mt in self.model_types}
        for k, _, _ in self.entries_in_unit():
            if not k.is_group or not (members := self.pool_members(k.id)):
                continue
            low = k.bound("min") or 0
            if low <= 0 or any(k.id == x.id for x in self.unit.kids() if x.is_group):
                continue   # a unit-level group's minimum is group_minima's (written as limits, or refused there)
            most, counted = 0, set(members)
            for names, cap in caps:
                if not names & counted:
                    most += cap
                    counted |= names
            most += sum(v for n, v in maxes.items() if n not in counted)
            if comp_min - most < low:
                self.fail(f"{self.unit.name}/{k.name}", f"a group's minimum {low} the composition doesn't hold")

    def always_selected(self, entry_id, models: dict) -> bool:
        """M181d (D-203): an entry every unit has: the one option still offered of a slot (min 1, max 1) of a model type
        with a minimum of at least 1."""
        for k, parent, model in self.entries_in_unit():
            if k.id != entry_id:
                continue
            if model is None or k.id in self.dropped or not parent.is_group or parent.bound("min") != 1 or \
                    parent.bound("max") != 1 or parent is model:
                return False
            if any(x.id != k.id and x.id not in self.dropped and not self.skipped_ok(x, x.name) for x in parent.kids()):
                return False
            if (self.min_changes.get(model.name, models.get(model.name, 0)) or 0) < 1:
                return False
            return True
        return False

    def read_shown_by_count(self, node: "LNode", depth: int) -> None:
        """M181d (D-203): an option hidden while the unit has none of another entry X (the Desolation Sergeant's
        superfrag rocket launcher while no Desolation Marine has one): offered when every unit has X; when X is the
        default of a slot of a model type of a fixed number N, offered with a unit limit of N - 1 on that slot's other
        options, so one model keeps X (own decision); otherwise not offered. A legal subset either way."""
        entries = self.entries_in_unit()
        models = {mt["name"]: mt["min"] for mt in self.model_types}
        fixed = {mt["name"]: mt["min"] for mt in self.model_types if mt["min"] == mt["max"]}
        later = []
        for k, _, _ in entries:
            for m in k.mods:
                conds = m.get("conditions", [])
                if m.get("field") != "hidden" or m.get("value") is not True or m.get("type") != "set" or \
                        m.get("conditionGroups") or m.get("repeats") or len(conds) != 1:
                    continue
                c = conds[0]
                if c.get("type") != "lessThan" or float(c.get("value", 0)) != 1 or c.get("field") != "selections" or \
                        not self.unit_like_scope(c.get("scope")):
                    continue
                self.handled.add(id(m))
                if self.always_selected(c.get("childId"), models):
                    continue
                later.append((k, c.get("childId")))

        def keeper(x):
            """X's entry, slot and the model type of a fixed number it is the default of a slot of, or None."""
            hit = next(((e, p, mdl) for e, p, mdl in entries if e.id == x), None)
            if hit is None or x in self.dropped:
                return None
            e, p, mdl = hit
            if mdl is None or p is mdl or not p.is_group or p.bound("min") != 1 or p.bound("max") != 1 or \
                    p.raw.get("defaultSelectionEntryId") not in (e.id, e.link_id) or fixed.get(mdl.name, 0) < 1:
                return None
            return hit

        kept = []
        for k, x in later:
            if keeper(x) is None:
                if (k.bound("min") or 0) >= 1:
                    self.fail(f"{self.unit.name}/{k.name}", "a required entry hidden while the unit has none of another")
                self.dropped.add(k.id)
                print(f"note: D-079: '{self.unit.name}/{k.name}': hidden while the unit has none of '{x}'; not "
                      "offered (D-203)", file=sys.stderr)
            else:
                kept.append((k, x))
        for k, x in kept:
            where = f"{self.unit.name}/{k.name}"
            e, p, mdl = keeper(x)
            others = [o for o in p.kids() if o.id != x and o.id not in self.dropped and not self.skipped_ok(o, o.name)]
            names = sorted({o.name for o in others})
            ids = {o.id for o in others}
            if others and all(not o.is_group and o.weapon() and not o.kids()
                              and not any(key[1] == o.id for key in self.renames) for o in others) and \
                    not any(self.carriers.get(n, set()) - ids - self.dropped for n in names):
                self.add_unit_limit({"weapons": names, "max": fixed[mdl.name] - 1})
                print(f"note: D-079: '{where}': offered, a '{mdl.name}' keeping '{e.name}' (at most "
                      f"{fixed[mdl.name] - 1} of {names}) (D-203)", file=sys.stderr)
            else:
                if (k.bound("min") or 0) >= 1:
                    self.fail(where, "a required entry hidden while the unit has none of another")
                self.dropped.add(k.id)
                print(f"note: D-079: '{where}': hidden while the unit has none of '{x}'; not offered (D-203)",
                      file=sys.stderr)

    def add_unit_limit(self, limit: dict) -> None:
        order = ("weapons", "option", "model_type", "model_types", "max", "below_models", "per_models")
        limit = {k: limit[k] for k in order if k in limit}
        if self.fifth_pass and "model_types" in limit and any(
                set(u.get("model_types", ())) == set(limit["model_types"])
                and {k: v for k, v in u.items() if k != "model_types"} ==
                {k: v for k, v in limit.items() if k != "model_types"} for u in self.unit_limits):
            return   # M181d (D-203): the same limit read twice, its model types in another order
        if limit not in self.unit_limits:     # read once although BSData repeats it on several links
            self.unit_limits.append(limit)

    def model_limits(self, model: LNode, places: list) -> list[dict]:
        """D-079: per-model maxima, written only where they bind (the fixed weapons and slots could give the
        model more than the maximum); a mutual exclusion and its mirror as one limit over both weapons."""
        recs = self.per_model.get(model.id, [])

        def occurrences(match) -> int:
            return sum(max(sum(1 for x in ents if match(x)) for ents in place) for place in places)

        names = {r["id"]: r["weapon"] for r in recs}
        limits = []
        for r in recs:
            if r["excludes"] is None:
                by_key = occurrences(lambda x: (x.id if r["shared"] else x.link_id) == r["key"])
                if by_key <= r["max"]:
                    continue                                   # implied by the slots
                if r["option"]:
                    self.fail(r["where"], f"a binding maximum on '{r['weapon']}', which is not a weapon")
                    continue
                if not r["shared"] or occurrences(lambda x: x.name == r["weapon"]) != by_key:
                    self.fail(r["where"], f"a binding maximum on '{r['weapon']}' that can't be counted by name")
                    continue
                limits.append({"weapons": [r["weapon"]], "max": r["max"]})
            else:
                other = r["excludes"]
                if r["option"]:
                    self.fail(r["where"], f"an exclusion on '{r['weapon']}', which is not a weapon")
                    continue
                if other not in names or not any(x["excludes"] == r["id"] and x["id"] == other for x in recs):
                    self.fail(r["where"], f"a one-sided exclusion with {other}")
                    continue
                pair = [r["weapon"], names[other]]
                if any(set(l["weapons"]) == set(pair) for l in limits):
                    continue
                if occurrences(lambda x: x.name in pair) > 1:
                    limits.append({"weapons": pair, "max": 1})
        out = []
        for l in limits:   # leave out a limit implied by another (a subset of its weapons, max no smaller)
            if l not in out and not any(set(l["weapons"]) < set(o["weapons"]) and o["max"] <= l["max"]
                                        for o in limits):
                out.append(l)
        return out


def n_of_defaults(slots: list[dict], default_weapons: list[str]) -> None:
    """M144 (D-146): the defaults of a group's N slots: the options whose weapons are the datasheet's default weapons,
    in the group's order, one per slot (a weapon listed twice in the defaults fills two slots); the group's own default
    where they don't fill every slot."""
    groups: dict = {}
    for slot in slots:
        if "_n_of" in slot:
            groups.setdefault(slot["_n_of"][0], []).append(slot)
    for group in groups.values():
        left = list(default_weapons)
        picks = []
        for slot in group:
            pick = next((o["name"] for o in slot["options"]
                         if o["weapons"] and all(left.count(w) >= o["weapons"].count(w) for w in o["weapons"])), None)
            if pick is None:
                break
            for w in next(o for o in slot["options"] if o["name"] == pick)["weapons"]:
                left.remove(w)
            picks.append(pick)
        if len(picks) == len(group):
            for slot, pick in zip(group, picks):
                slot["default"] = pick
    for slot in slots:
        slot.pop("_n_of", None)


NONE_OPTION = "None"   # M136 (D-138): the option of an optional slot that takes nothing


def limit_size_max(limit: dict, models: int) -> int:
    """M181d (D-203): a unit limit's maximum for a unit of `models` models (the engine's limit_max)."""
    below = limit.get("below_models")
    if below and models < below["models"]:
        return below["max"]
    per = limit.get("per_models")
    return limit["max"] + (per["add"] * (models // per["models"]) if per else 0)


def unit_limit_25_03(unit: dict) -> tuple[int, int]:
    """M136 (D-138): 25.03's unit limit (Strike Force, Incursion) for a datasheet's keywords."""
    names = {l.get("name", "").strip().lower() for l in unit.get("categoryLinks", [])}
    if "epic hero" in names:
        return 1, 1
    factor = 2 if names & {"battleline", "dedicated transport"} else 1
    return 3 * factor, 2 * factor


def optional_slot(slot: dict) -> dict:
    """M136 (D-138): a slot of up to one choice: "None" (no weapon, the default: BSData selects nothing) and its
    options."""
    if any(o["name"] == NONE_OPTION for o in slot["options"]):
        raise ValueError(f"slot '{slot['name']}' already has an option named '{NONE_OPTION}'")
    return {"name": slot["name"], "default": NONE_OPTION,
            "options": [{"name": NONE_OPTION, "weapons": [], "points": 0, "_entries": []}] + slot["options"]}


def read_list_building(idx: Index, unit: dict, comp_min, comp_max, model_types: list[dict],
                       renames: dict | None = None, sixth_only: bool = False) -> dict | None:
    """D-079: the datasheet's list_building block, or None (with warnings) when anything in scope is
    unrecognised. M201 (D-231), `sixth_only`: read by the sixth pass alone (a size of size_entries' grouped form, whose
    groups' own maxima only the third pass on reads: group_maxima)."""
    if unit.get("type") == "model":
        nodes = [LNode(idx, unit)]
    else:
        nodes = []
        find_model_lnodes(idx, unit, nodes)
    reader = ListReader(idx, unit, nodes, model_types, renames or {})
    lb = None
    if comp_min is None or comp_max is None or [n.name for n in nodes] != [m["name"] for m in model_types]:
        reader.fail(unit.get("name", "?"), "the model types or the composition were not read")
    elif sixth_only:
        reader.second_pass = reader.third_pass = reader.fourth_pass = True
        reader.fifth_pass = reader.sixth_pass = True
        lb = reader.read(comp_min, comp_max)
    else:
        first = io.StringIO()
        with contextlib.redirect_stderr(first):
            lb = reader.read(comp_min, comp_max)
        if lb is None:
            # M172 (D-179): the second pass, with the unit's pools of model types and its exclusions
            reader = ListReader(idx, unit, nodes, model_types, renames or {})
            reader.second_pass = True
            second = io.StringIO()
            with contextlib.redirect_stderr(second):
                lb = reader.read(comp_min, comp_max)
            if lb is None:
                # M181c (D-200): the third pass, with M181c's forms
                reader = ListReader(idx, unit, nodes, model_types, renames or {})
                reader.second_pass = reader.third_pass = True
                third = io.StringIO()
                with contextlib.redirect_stderr(third):
                    lb = reader.read(comp_min, comp_max)
                if lb is None:
                    # M185 (D-211): the fourth pass, with M185's forms
                    fourth = ListReader(idx, unit, nodes, model_types, renames or {})
                    fourth.second_pass = fourth.third_pass = fourth.fourth_pass = True
                    out4 = io.StringIO()
                    with contextlib.redirect_stderr(out4):
                        lb = fourth.read(comp_min, comp_max)
                    if lb is not None:
                        reader = fourth
                        sys.stderr.write(out4.getvalue())
                    else:
                        # M181d (D-203): the fifth pass, with M181d's forms (and M185's)
                        fifth = ListReader(idx, unit, nodes, model_types, renames or {})
                        fifth.second_pass = fifth.third_pass = fifth.fourth_pass = fifth.fifth_pass = True
                        out5 = io.StringIO()
                        with contextlib.redirect_stderr(out5):
                            lb = fifth.read(comp_min, comp_max)
                        if lb is not None:
                            reader = fifth
                            sys.stderr.write(out5.getvalue())
                        else:
                            # M201 (D-231): the sixth pass, with M201's forms (and every earlier pass's)
                            reader = ListReader(idx, unit, nodes, model_types, renames or {})
                            reader.second_pass = reader.third_pass = reader.fourth_pass = True
                            reader.fifth_pass = reader.sixth_pass = True
                            lb = reader.read(comp_min, comp_max)
                else:
                    sys.stderr.write(third.getvalue())
            else:
                sys.stderr.write(second.getvalue())
        else:
            sys.stderr.write(first.getvalue())
    if lb is None:
        for u in reader.unread:
            print(f"warning: D-079: {u}", file=sys.stderr)
        print(f"warning: D-079: '{unit.get('name')}': no list_building written (unrecognised data above)",
              file=sys.stderr)
        return None
    if not offer_weapons_only(lb, unit.get("name", "?")):
        print(f"warning: D-079: '{unit.get('name')}': no list_building written (unrecognised data above)",
              file=sys.stderr)
        return None
    for mt in model_types:
        if mt["name"] in reader.min_changes:
            # M172 (D-179): read_pools' lowered minimums, only with the list_building they belong to (its pool limits)
            mt["min"] = reader.min_changes[mt["name"]]
    for w in lb["wargear"]:
        for s in w["slots"]:
            for o in s["options"]:
                del o["_entries"]
                if o["points"] == 0:
                    del o["points"]   # D-079: option points only when not 0
    return lb


def offer_weapons_only(lb: dict, name: str) -> bool:
    """M172 (D-179): a model's loadout is its weapons. Non-weapon wargear a model always carries (a storm shield) is left
    out of its list (no choice). An option that gives non-weapon wargear (a Relic Shield, a Shield Dome) keeps it as the
    option's "wargear" when its weapons tell it apart in its slot (the core matches a loadout by weapons); otherwise it
    is not offered, a legal subset of the unit's options, with the limits counting it, and a slot left with nothing but
    "None" is dropped. False when a slot's default can't be told apart."""
    dropped = set()
    for w in lb["wargear"]:
        for g in w.pop("fixed_wargear", []):
            print(f"note: D-079: '{name}/{w['model_type']}': carries '{g}', no weapon; not listed (D-179)",
                  file=sys.stderr)
        slots = []
        for s in w["slots"]:
            def key(o):
                return tuple(sorted(o["weapons"]))
            order = sorted(s["options"], key=lambda o: (o["name"] != s["default"], bool(o.get("wargear"))))
            weapon_keys, gear_keys, keep = set(), set(), set()
            for o in order:
                if not o.get("wargear"):
                    if key(o) in gear_keys:   # a kept default that gives wargear has these weapons too
                        print(f"warning: D-079: {name}/{w['model_type']}: slot '{s['name']}': its default gives the "
                              f"weapons of '{o['name']}' and non-weapon wargear", file=sys.stderr)
                        return False
                    weapon_keys.add(key(o))
                    keep.add(o["name"])
                elif key(o) not in weapon_keys and key(o) not in gear_keys:
                    gear_keys.add(key(o))
                    keep.add(o["name"])
                elif o["name"] == s["default"]:
                    print(f"warning: D-079: {name}/{w['model_type']}: slot '{s['name']}': its default gives the "
                          f"weapons of another option and non-weapon wargear", file=sys.stderr)
                    return False
                else:
                    dropped.add(o["name"])
                    print(f"note: D-079: '{name}/{w['model_type']}': option '{o['name']}' gives non-weapon wargear "
                          f"({joined(o['wargear'])}) and the weapons of another option; not offered (D-179)",
                          file=sys.stderr)
            kept = [o for o in s["options"] if o["name"] in keep]
            for o in kept:
                if not o.get("wargear"):
                    o.pop("wargear", None)
            if [o["name"] for o in kept] != ["None"]:
                slots.append({**s, "options": kept})
        w["slots"] = slots
        w["limits"] = [l for l in w["limits"] if l.get("option") not in dropped]
    options = {o["name"] for w in lb["wargear"] for s in w["slots"] for o in s["options"]}
    if "unit_limits" in lb:
        lb["unit_limits"] = [l for l in lb["unit_limits"] if "option" not in l or l["option"] in options]
    return True


# ---------------------------------------------------------------------------------------------------
# M135 (D-137): --all converts every datasheet every catalogue offers, writes one folder per catalogue that defines a
# datasheet (data/units/<catalogue>/<datasheet>.json), a file per catalogue listing what it offers
# (data/catalogues/<catalogue>.json), and the coverage report (docs/dev/coverage/datasheets.md and .json) with the
# engine's verdict on each file from tools' checker (wh40k_datasheet_check, core's check_datasheet_file).
# ---------------------------------------------------------------------------------------------------

UNITS = ROOT / "data" / "units"
CATALOGUE_FILES = ROOT / "data" / "catalogues"
COVERAGE = ROOT / "docs" / "dev" / "coverage"
DATASHEET_TYPES = ("unit", "model")
GENERATED_NOTE = "Generated by tools/fetch_bsdata.py - do not hand-edit; re-run the tool instead."
MAX_NOTES = 40          # tool notes kept per datasheet in the report (the M136 worklist)
MAX_NOTE_CHARS = 300


def slug(text: str) -> str:
    """D-137: a file or folder name: ASCII lowercase, apostrophes and commas dropped, any other run of characters that
    aren't letters or digits one underscore ("T'au Empire" -> tau_empire, "Warhammer 40,000" -> warhammer_40000)."""
    t = unicodedata.normalize("NFKD", text).encode("ascii", "ignore").decode("ascii").lower()
    t = re.sub(r"['’,]", "", t)
    return re.sub(r"[^a-z0-9]+", "_", t).strip("_") or "unnamed"


def stem_of(path: Path) -> str:
    return path.name.removesuffix(".json")


def exclusion(link: dict | None, entry: dict) -> str | None:
    """D-137: why a datasheet a catalogue lists is left out: "Legends" (BSData names them "[Legends]"), "hidden"
    (hidden unconditionally, on the entry or the catalogue's link: BSData's retired duplicates), or None."""
    names = [entry.get("name", "")] + ([link.get("name", "")] if link else [])
    if any("[Legends]" in n for n in names):
        return "Legends"
    if "crusade variant" in (entry.get("comment") or "").lower():
        return "Crusade"   # M136 (D-138): BSData's Crusade variant of a datasheet (Wolf Guard Headtakers, ...)
    if entry.get("hidden") or (link or {}).get("hidden"):
        return "hidden"
    return None


class CatalogueSet:
    """D-137: every catalogue file of one BSData commit, by file and by catalogue id. A catalogue link resolves by its
    target id (the Chaos catalogues link "Chaos - Daemons Library", committed as "Chaos - Chaos Daemons Library.json",
    the same id), and by its name only when no catalogue has the id."""

    def __init__(self, directory: Path, corrections: "Corrections | None" = None):
        self.nodes: dict[str, dict] = {}        # file stem -> catalogue or gameSystem node
        self.by_id: dict[str, str] = {}         # catalogue id -> file stem
        self.game_system: str | None = None
        for path in sorted(directory.glob("*.json")):
            doc = json.loads(path.read_text(encoding="utf-8"))
            node = doc.get("catalogue") or doc.get("gameSystem")
            if node is None:
                continue
            stem = stem_of(path)
            self.nodes[stem] = node
            if node.get("id"):
                self.by_id.setdefault(node["id"], stem)
            if "gameSystem" in doc:
                self.game_system = stem
        # M144 (D-146): the corrections over BSData (the shipped table unless given), the datasheets' applied here
        self.corrections = shipped_corrections() if corrections is None else corrections
        apply_tree_corrections(self.nodes, self.corrections)
        # M221 (D-251): the datasheets add_datasheet made, written though no catalogue offers them
        self.added: set[str] = {self.corrections.status[c["id"]]["datasheet"]
                                for c in self.corrections.of_kind("add_datasheet")
                                if self.corrections.status[c["id"]]["status"] == "applied"}
        self.defined_in: dict[str, str] = {}    # top-level entry id -> the stem whose file defines it
        for stem, node in self.nodes.items():
            for e in node.get("sharedSelectionEntries", []) + node.get("selectionEntries", []):
                if e.get("id"):
                    self.defined_in.setdefault(e["id"], stem)

    def entry(self, entry_id: str | None) -> dict | None:
        stem = self.defined_in.get(entry_id or "")
        if stem is None:
            return None
        node = self.nodes[stem]
        return next(e for e in node.get("sharedSelectionEntries", []) + node.get("selectionEntries", [])
                    if e.get("id") == entry_id)

    def resolve_link(self, link: dict) -> str | None:
        stem = self.by_id.get(link.get("targetId", ""))
        if stem is None and link.get("name") in self.nodes:
            stem = link["name"]
        return stem

    def is_library(self, stem: str) -> bool:
        return bool(self.nodes[stem].get("library"))

    def faction_catalogues(self) -> list[str]:
        return [s for s in self.nodes if s != self.game_system and not self.is_library(s)]

    def context(self, stem: str) -> list[str]:
        """The catalogues a datasheet of `stem` is read with: itself, its catalogue links breadth first (by id),
        then the game system."""
        out, queue = [stem], [stem]
        while queue:
            for link in self.nodes[queue.pop(0)].get("catalogueLinks", []):
                target = self.resolve_link(link)
                if target is None:
                    print(f"warning: '{stem}': catalogue link '{link.get('name')}' resolves to no file", file=sys.stderr)
                elif target not in out:
                    out.append(target)
                    queue.append(target)
        if self.game_system and self.game_system not in out:
            out.append(self.game_system)
        return out

    def root_entries(self, stem: str) -> list[tuple[dict | None, dict | None, str]]:
        """A catalogue's own top-level datasheets in its order: (link, entry, id); entry None for a link whose target
        isn't in the set."""
        node = self.nodes[stem]
        out = []
        for link in node.get("entryLinks", []):
            target = self.entry(link.get("targetId"))
            if target is None:
                out.append((link, None, link.get("targetId", "?")))
            elif target.get("type") in DATASHEET_TYPES:
                out.append((link, target, target["id"]))
        for e in node.get("selectionEntries", []):
            if e.get("type") in DATASHEET_TYPES:
                out.append((None, e, e["id"]))
        return out

    def offered(self, stem: str) -> list[dict]:
        """D-137: what a catalogue offers: its own top-level datasheets, then through each catalogue link that imports
        root entries the datasheets that catalogue offers (transitively), each once, with "via" naming the catalogue
        whose top-level entry it is."""
        out: list[dict] = []
        seen_ids: set[str] = set()
        seen_cats: set[str] = set()

        def visit(s: str) -> None:
            if s in seen_cats:
                return
            seen_cats.add(s)
            for link, entry, eid in self.root_entries(s):
                if eid in seen_ids:
                    continue
                seen_ids.add(eid)
                out.append({"link": link, "entry": entry, "id": eid, "via": None if s == stem else s})
            for l in self.nodes[s].get("catalogueLinks", []):
                target = self.resolve_link(l)
                if l.get("importRootEntries") and target is not None and target != self.game_system:
                    visit(target)

        visit(stem)
        return out


def assign_paths(cs: CatalogueSet, ids: set[str]) -> dict[str, str]:
    """D-137: data/units/<defining catalogue>/<datasheet>.json, repo-relative. Within a folder, datasheets are taken in
    the defining file's order; a later one whose name gives the same file name gets its BSData id appended."""
    out: dict[str, str] = {}
    for stem, node in cs.nodes.items():
        folder = slug(stem)
        used: set[str] = set()
        for e in node.get("sharedSelectionEntries", []) + node.get("selectionEntries", []):
            if e.get("id") not in ids or e["id"] in out:
                continue
            name = slug(e.get("name", ""))
            if name in used:
                name = f"{name}_{slug(e['id']).replace('_', '')}"
            used.add(name)
            out[e["id"]] = f"data/units/{folder}/{name}.json"
    return out


def capture(fn):
    """Runs fn with stderr captured: (its result or None, the exception text or None, the lines it printed)."""
    err = io.StringIO()
    result, error = None, None
    with contextlib.redirect_stderr(err):
        try:
            result = fn()
        except SystemExit as e:  # extract's "not found" and the like: a failure of this datasheet only
            error = str(e)
        except Exception as e:  # noqa: BLE001 - D-137: a failure is reported per datasheet, the run goes on
            error = f"{type(e).__name__}: {e}"
    return result, error, [l for l in err.getvalue().splitlines() if l.strip()]


def existing_fetched(path: Path) -> str | None:
    try:
        return json.loads(path.read_text(encoding="utf-8"))["source"]["fetched"]
    except (OSError, ValueError, KeyError, TypeError):
        return None


def write_json(path: Path, data) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")


def source_block(sha: str, catalogue_file: str, fetched: str) -> dict:
    return {"repo": f"https://github.com/{REPO}", "commit": sha, "catalogue": catalogue_file, "fetched": fetched,
            "note": GENERATED_NOTE}


def convert_all(cs: CatalogueSet, sha: str, fetched: str, root: Path = ROOT, log=print) -> dict:
    """D-137: converts every datasheet the catalogues offer and writes the datasheets and catalogue files under
    `root`. Returns the run: {"datasheets": {id: record}, "catalogues": {stem: [offered records]}}."""
    offers = {stem: cs.offered(stem) for stem in cs.nodes if stem != cs.game_system}
    wanted = {o["id"] for lst in offers.values() for o in lst if o["entry"] is not None and
              exclusion(o["link"], o["entry"]) is None} | getattr(cs, "added", set())   # M221 (D-251)
    paths = assign_paths(cs, wanted)
    contexts: dict[str, tuple[list[dict], Index]] = {}
    records: dict[str, dict] = {}
    file_factions: dict[str, list[str]] = {}   # M144 (D-146): each written file's faction keywords
    for eid in sorted(wanted, key=lambda i: paths[i]):
        entry = cs.entry(eid)
        stem = cs.defined_in[eid]
        if stem not in contexts:
            cats = [cs.nodes[s] for s in cs.context(stem)]
            contexts[stem] = (cats, Index(cats))
        cats, idx = contexts[stem]
        rel = paths[eid]
        out_path = root / rel
        rec = {"id": eid, "name": entry["name"], "catalogue": stem, "path": rel}
        data, error, notes = capture(lambda: extract_entry(entry, cats, idx))
        correct_datasheet(getattr(cs, "corrections", None), eid, data)   # M168b (D-175)
        rec["notes"] = [n[:MAX_NOTE_CHARS] for n in notes[:MAX_NOTES]]
        if len(notes) > MAX_NOTES:
            rec["notes"].append(f"... and {len(notes) - MAX_NOTES} more")
        if error is not None:
            rec["error"] = error[:MAX_NOTE_CHARS]
            rec["path"] = None
        else:
            date = existing_fetched(out_path) or fetched   # D-137: a regenerated file keeps its date
            write_json(out_path, {"source": source_block(sha, f"{stem}.json", date), **data})
            file_factions[eid] = data.get("faction_keywords", [])
        records[eid] = rec
    # Files of an earlier run no datasheet is written to any more.
    written = {root / r["path"] for r in records.values() if r["path"]}
    for old in sorted((root / "data" / "units").glob("*/*.json")):
        if old not in written and existing_fetched(old) is not None:
            old.unlink()
            log(f"removed {old.relative_to(root)}")
    # M143 (D-145): and catalogue files of a catalogue the set no longer has (a swap can drop one).
    kept = {f"{slug(stem)}.json" for stem in offers}
    for old in sorted((root / "data" / "catalogues").glob("*.json")):
        if old.name not in kept and existing_fetched(old) is not None:
            old.unlink()
            log(f"removed {old.relative_to(root)}")
    roster = roster_data(cs, {"datasheets": records})   # M137 (D-139)
    added = {stem: r.pop("_links", {}) for stem, r in roster.items()}   # M152 (D-154)
    for stem, lst in offers.items():
        node = cs.nodes[stem]
        listing = []
        for o in lst:
            entry = o["entry"]
            item = {"name": (entry or o["link"] or {}).get("name", "?"), "id": o["id"]}
            if o["via"]:
                item["via"] = o["via"]
            why = "no such entry" if entry is None else exclusion(o["link"], entry)
            if why:
                item["excluded"] = why
            elif records[o["id"]]["path"]:
                item["path"] = records[o["id"]]["path"]
                # M144 (D-146): a faction catalogue's own link to a datasheet whose file has no faction keyword (the
                # Titans); a datasheet with its own faction keyword keeps it (the Legion catalogues' Crucible daemons,
                # whose links add their god's Legion). M152 (D-154): an imported one's too, by the link visible for the
                # catalogue (Library - Titans links each Titan twice, Imperium and Chaos: Titanicus Traitoris's swap),
                # and the link's other keywords (IMPERIUM or CHAOS).
                if not cs.is_library(stem) and not file_factions.get(o["id"]):
                    if extra := added.get(stem, {}).get(o["id"]):
                        item.update(extra)
            else:
                item["error"] = records[o["id"]]["error"]
            listing.append(item)
        links = [{"name": l.get("name"), "file": (f"{cs.resolve_link(l)}.json" if cs.resolve_link(l) else None),
                  "import_root_entries": bool(l.get("importRootEntries"))} for l in node.get("catalogueLinks", [])]
        write_json(root / "data" / "catalogues" / f"{slug(stem)}.json", {
            "kind": "vibehammer-catalogue",
            "source": source_block(sha, f"{stem}.json", fetched),
            "name": node.get("name", stem),
            "id": node.get("id"),
            "library": bool(node.get("library")),
            "links": links,
            "datasheets": listing,
            **roster.get(stem, {}),
        })
    return {"datasheets": records, "offers": offers, "roster": roster}


def link_faction_keywords(link: dict | None, have: list[str]) -> list[str]:
    """M144 (D-146): the faction keywords a catalogue's entry link names that `have` lacks (BSData puts the Titans'
    "Faction: Adeptus Titanicus" or "Faction: Titanicus Traitoris" on each catalogue's link, not on the shared entry)."""
    out = []
    for l in (link or {}).get("categoryLinks", []) or []:
        n = l.get("name", "")
        if n.startswith("Faction: ") and (k := n.removeprefix("Faction: ")) not in have and k not in out:
            out.append(k)
    return out


def run_checker(checker: Path, files: list[str], root: Path = ROOT) -> dict[str, dict]:
    """The engine's verdict on each file (wh40k_datasheet_check: core's check_datasheet_file), by repo path."""
    with tempfile.NamedTemporaryFile("w", suffix=".txt", delete=False, encoding="utf-8") as f:
        f.write("\n".join(files) + "\n")
        listing = f.name
    try:
        done = subprocess.run([str(checker), str(root), listing], capture_output=True, text=True, check=True)
    finally:
        Path(listing).unlink(missing_ok=True)
    return json.loads(done.stdout)


WAHAPEDIA = ROOT / "docs" / "wahapedia"
_ORDINAL = re.compile(r"YOUR (\d+)(?:ST|ND|RD|TH)\+?(?: TO (\d+)(?:ST|ND|RD|TH))? UNITS? COSTS?", re.IGNORECASE)
_MODELS = re.compile(r"^(\d+) models?$")


def name_key(name: str) -> str:
    return re.sub(r"[^a-z0-9]+", "", unicodedata.normalize("NFKD", name).encode("ascii", "ignore").decode().lower())


def wahapedia_costs(folder: Path = WAHAPEDIA) -> dict[str, list[dict]]:
    """M136 (D-138): Wahapedia's unit costs (a cross-check only, D-137 section 1), by datasheet name: per non-Legends
    datasheet {"faction", "points": {models: points} of the first copies, "surcharge": {"earlier_copies", "points"}}."""
    sheets: dict[str, tuple[str, str]] = {}
    row = re.compile(r"^(\d{9})\|([^|]*)\|([^|]*)\|([^|]*)\|([^|]*)\|")
    for line in (folder / "Datasheets.csv").read_text(encoding="utf-8-sig").splitlines():
        if (m := row.match(line)) and m.group(5).strip().lower() != "true":
            sheets[m.group(1)] = (m.group(2), m.group(3))
    costs: dict[str, dict] = {}
    tier: dict[str, int] = {}
    for line in (folder / "Datasheets_models_cost.csv").read_text(encoding="utf-8-sig").splitlines()[1:]:
        parts = line.split("|")
        if len(parts) < 4 or parts[0] not in sheets:
            continue
        sid, desc, cost = parts[0], parts[2].strip(), parts[3].strip()
        c = costs.setdefault(sid, {"points": {}, "later": {}, "earlier_copies": None, "block": None, "blocks": {}})
        if "dsHeaderAoI" in desc:
            # M181c (D-200): the Agents of the Imperium's two blocks, in their own detachment and as an Assigned Agent
            c["block"] = "allied" if "Assigned Agent" in desc else "own"
            continue
        if c["block"] and (m := _MODELS.match(desc)) and cost.isdigit():
            c["blocks"].setdefault(c["block"], {})[int(m.group(1))] = int(cost)
        if m := _ORDINAL.match(desc):
            first = int(m.group(1))
            tier[sid] = 0 if first == 1 else 1
            if first > 1:
                c["earlier_copies"] = first - 1
        elif (m := _MODELS.match(desc)) and cost.isdigit():
            (c["points"] if tier.get(sid, 0) == 0 else c["later"])[int(m.group(1))] = int(cost)
    out: dict[str, list[dict]] = {}
    for sid, c in costs.items():
        if not c["points"]:
            continue
        rec = {"faction": sheets[sid][1], "points": c["points"]}
        if set(c["blocks"]) == {"own", "allied"}:
            rec["blocks"] = c["blocks"]
        diffs = {c["later"][n] - p for n, p in c["points"].items() if n in c["later"]}
        if c["earlier_copies"] and len(diffs) == 1:
            rec["surcharge"] = {"earlier_copies": c["earlier_copies"], "points": diffs.pop()}
        out.setdefault(name_key(sheets[sid][0]), []).append(rec)
    return out


def ours_at(points: list[dict], models: int) -> int | None:
    fit = [b["points"] for b in points if b["min_models"] <= models]
    return fit[-1] if fit else None


def points_crosscheck(sheets: list[dict], root: Path = ROOT, folder: Path = WAHAPEDIA) -> dict:
    """M136 (D-138): every datasheet with list_building against Wahapedia's costs: agrees (some Wahapedia datasheet of
    the name has the same points at each of its unit sizes and the same copy surcharge), differs (listed), or has no
    Wahapedia datasheet of its name."""
    if not (folder / "Datasheets_models_cost.csv").exists():
        return {"agree": 0, "differ": [], "not_in_wahapedia": []}
    wh = wahapedia_costs(folder)
    agree, differ, missing = 0, [], []
    for s in sheets:
        if not s.get("engine", {}).get("list_building"):
            continue
        lb = json.loads((root / s["path"]).read_text(encoding="utf-8"))["list_building"]
        # M181d (D-203): a surcharge's keyword (what its copies count) is ours alone
        ours = {"points": lb["points"], "surcharge": {k: v for k, v in lb["copy_surcharge"].items() if k != "keyword"}
                if lb.get("copy_surcharge") else None}
        allied = lb.get("allied_points")
        cands = wh.get(name_key(s["name"]), [])
        if not cands:
            missing.append(s["path"])
            continue

        def same(c: dict) -> bool:
            if allied is not None:
                # M181c (D-200): the points in their own catalogue's army and as allies, against Wahapedia's two blocks
                blocks = c.get("blocks", {})
                return bool(blocks) and c.get("surcharge") == ours["surcharge"] and \
                    all(ours_at(ours["points"], n) == p for n, p in blocks["own"].items()) and \
                    all(ours_at(allied["points"], n) == p for n, p in blocks["allied"].items())
            return all(ours_at(ours["points"], n) == p for n, p in c["points"].items()) and \
                c.get("surcharge") == ours["surcharge"]
        if any(same(c) for c in cands):
            agree += 1
        else:
            differ.append({"path": s["path"], "ours": {str(b["min_models"]): b["points"] for b in ours["points"]} |
                           ({"surcharge": ours["surcharge"]} if ours["surcharge"] else {}) |
                           ({"allied": {str(b["min_models"]): b["points"] for b in allied["points"]}} if allied else {}),
                           "wahapedia": [{"faction": c["faction"], **{str(n): p for n, p in sorted(c["points"].items())},
                                          **({"surcharge": c["surcharge"]} if c.get("surcharge") else {})}
                                         for c in cands]})
    return {"agree": agree, "differ": differ, "not_in_wahapedia": missing}


def coverage_report(cs: CatalogueSet, run: dict, verdicts: dict[str, dict], sha: str,
                    root: Path = ROOT) -> tuple[dict, str]:
    """D-137: the coverage report as JSON and Markdown."""
    records = run["datasheets"]
    rows = []
    for stem in sorted(run["offers"], key=lambda s: (cs.is_library(s), s)):
        lst = run["offers"][stem]
        row = {"catalogue": stem, "library": cs.is_library(stem), "offered": 0, "own": 0, "imported": 0,
               "excluded_legends": 0, "excluded_hidden": 0, "excluded_crusade": 0, "excluded_missing": 0, "converted": 0, "loads": 0, "list_building": 0,
               "not_converted": 0,
               "written_here": sum(1 for r in records.values() if r["catalogue"] == stem and r["path"])}
        for o in lst:
            why = "missing" if o["entry"] is None else exclusion(o["link"], o["entry"])
            if why == "Legends":
                row["excluded_legends"] += 1
                continue
            if why:
                row[{"missing": "excluded_missing", "Crusade": "excluded_crusade"}.get(why, "excluded_hidden")] += 1
                continue
            row["offered"] += 1
            row["imported" if o["via"] else "own"] += 1
            path = records[o["id"]]["path"]
            if not path:
                row["not_converted"] += 1
                continue
            row["converted"] += 1
            v = verdicts[path]
            row["loads"] += 1 if v["loads"] else 0
            row["list_building"] += 1 if v.get("list_building") else 0
        rows.append(row)
    sheets = []
    for rec in sorted(records.values(), key=lambda r: (r["path"] or "~", r["catalogue"], r["name"], r["id"])):
        item = {k: rec[k] for k in ("path", "name", "id", "catalogue") if k in rec}
        if rec.get("error"):
            item["error"] = rec["error"]
        else:
            item["engine"] = verdicts[rec["path"]]
        item["notes"] = rec["notes"]
        sheets.append(item)
    excluded = []
    seen = set()
    for stem in sorted(run["offers"]):
        for o in run["offers"][stem]:
            if o["via"] or o["id"] in seen:
                continue
            why = "missing" if o["entry"] is None else exclusion(o["link"], o["entry"])
            if why:
                seen.add(o["id"])
                excluded.append({"name": (o["entry"] or o["link"] or {}).get("name", "?"), "id": o["id"],
                                 "catalogue": stem, "reason": why})
    converted = [s for s in sheets if "engine" in s]
    totals = {
        "datasheets": len(sheets),
        "converted": len(converted),
        "loads": sum(1 for s in converted if s["engine"]["loads"]),
        "list_building": sum(1 for s in converted if s["engine"].get("list_building")),
        "not_converted": len(sheets) - len(converted),
        "excluded_legends": sum(1 for e in excluded if e["reason"] == "Legends"),
        "excluded_hidden": sum(1 for e in excluded if e["reason"] == "hidden"),
        "excluded_crusade": sum(1 for e in excluded if e["reason"] == "Crusade"),
        "excluded_missing": sum(1 for e in excluded if e["reason"] == "missing"),
        "refused_profiles": sum(len(s["engine"].get("refused_profiles", [])) for s in converted),
        "unreadable_abilities": sum(len(s["engine"].get("unreadable_abilities", [])) for s in converted),
    }
    # M136 (D-138): a load failure is a data absence (BSData has no size or no profile for a model) or a gap of ours;
    # a datasheet that loads without list_building names the first thing D-079's reader didn't recognise.
    for s in converted:
        e = s["engine"]
        if not e["loads"]:
            why = data_absence(e.get("problem", ""), s["notes"])
            if why:
                s["absence"] = why
        elif not e.get("list_building"):
            s["list_building_reason"] = list_building_reason(s["notes"])
        size = sizeless_state(s["notes"])
        if size:
            s["sizeless"] = size
    totals["data_absences"] = sum(1 for s in converted if "absence" in s)
    totals["gaps"] = totals["converted"] - totals["loads"] - totals["data_absences"]
    totals["sizeless"] = {k: sum(1 for s in converted if s.get("sizeless") == k) for k in ("sourced", "unsourced")}
    totals["without_list_building_reported"] = sum(1 for s in converted if "list_building_reason" in s)
    cross = points_crosscheck(converted, root)
    totals["points_crosscheck"] = {"agree": cross["agree"], "differ": len(cross["differ"]),
                                   "not_in_wahapedia": len(cross["not_in_wahapedia"])}
    report = {"kind": "vibehammer-datasheet-coverage", "commit": sha,
              "note": "Generated by tools/fetch_bsdata.py --all (D-137, D-138) - do not hand-edit.",
              "totals": totals, "catalogues": rows, "datasheets": sheets, "excluded": excluded,
              "points_crosscheck": cross,
              "corrections": cs.corrections.report(*TREE_KINDS, "add_model_types")   # M168b (D-175)
              if getattr(cs, "corrections", None) else []}
    return report, coverage_markdown(report)


def corrections_markdown(rows: list[dict]) -> list[str]:
    """M144 (D-146): a report's "Corrections over BSData" section."""
    out = ["", "## Corrections over BSData (M144, D-146)", "",
           "From `tools/bsdata_corrections.json`: each overrides one BSData entry with its sources; a stale one (BSData "
           "no longer has the value it replaces) is not applied.", "",
           "| Entry | Kind | BSData | Corrected | Status | Sources |", "|---|---|---|---|---|---|"]
    for c in rows:
        status = c["status"] if c["status"] != "stale" else f"stale (BSData has {c.get('found')!r})"
        value = c["value"]
        if c["kind"] == "add_model_types":   # M168b (D-175): the model types added, by name
            value = c["expect"] + [m["name"] for m in value["model_types"]]
        out.append(f"| {md_cell(c['entry'])} (`{c['id']}`) | {c['kind']} | {md_cell(json.dumps(c['expect']))} | "
                   f"{md_cell(json.dumps(value))} | {status} | {md_cell('; '.join(c['sources']))} |")
    if not rows:
        out.append("| (none) | | | | | |")
    return out


def coverage_markdown(r: dict) -> str:
    t = r["totals"]
    out = [
        "# Datasheet coverage",
        "",
        f"Generated by `tools/fetch_bsdata.py --all` (M135, D-137) from BSData commit `{r['commit'][:10]}`"
        " (`data/bsdata/source.json`); do not hand-edit. The engine's verdicts come from `wh40k_datasheet_check`"
        " (core's `check_datasheet_file`); `D137_Datasheets` checks every file against `datasheets.json`.",
        "",
        "## Totals",
        "",
        f"- Datasheets (distinct, written once in the folder of the catalogue that defines them): {t['datasheets']}",
        f"- Converted: {t['converted']}; not converted: {t['not_converted']}",
        f"- Loaded by the engine: {t['loads']}; with `list_building`: {t['list_building']}",
        f"- Excluded: {t['excluded_legends']} Legends, {t['excluded_hidden']} hidden, {t['excluded_crusade']} Crusade "
        "variants; links to no entry: "
        f"{t['excluded_missing']}",
        f"- Refused weapon profiles: {t['refused_profiles']}; unreadable core abilities: {t['unreadable_abilities']}",
        "",
        "## Per catalogue",
        "",
        "What each catalogue offers: its own top-level datasheets and those it imports through its catalogue links "
        "(a datasheet shared through a library counts in every catalogue that offers it). \"Written here\" counts the "
        "datasheet files in the catalogue's own folder, `data/units/<catalogue>/` (each datasheet is written once, in "
        "the folder of the catalogue that defines it).",
        "",
        "| Catalogue | Offered | Own | Imported | Converted | Loads | `list_building` | Not converted "
        "| Excluded: Legends | Excluded: hidden | Written here |",
        "|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|",
    ]
    for row in r["catalogues"]:
        name = row["catalogue"] + (" (library)" if row["library"] else "")
        out.append(f"| {name} | {row['offered']} | {row['own']} | {row['imported']} | {row['converted']} | "
                   f"{row['loads']} | {row['list_building']} | {row['not_converted']} | {row['excluded_legends']} | "
                   f"{row['excluded_hidden']} | {row['written_here']} |")
    conv = [s for s in r["datasheets"] if "engine" in s]
    failed = [s for s in r["datasheets"] if "error" in s]
    out += ["", "## Not converted", ""]
    out += [f"- {s['name']} ({s['catalogue']}, `{s['id']}`): {s['error']}" for s in failed] or ["None."]
    out += ["", "## Not loaded by the engine", "",
            "| Datasheet | Reason |", "|---|---|"]
    rows = [f"| `{s['path']}` | {md_cell(s['engine'].get('problem', ''))} |" for s in conv if not s["engine"]["loads"]]
    out += rows or ["| (none) | |"]
    reasons: dict[str, int] = {}
    for s in conv:
        if not s["engine"]["loads"]:
            key = reason_kind(s["engine"].get("problem", ""), s["notes"])
            reasons[key] = reasons.get(key, 0) + 1
    out += ["", "By kind:", ""] + [f"- {k}: {v}" for k, v in sorted(reasons.items(), key=lambda kv: (-kv[1], kv[0]))]
    out += ["", f"Data absences (M136, D-138): {t['data_absences']}; gaps of ours: {t['gaps']}. Models BSData gives no "
            f"base size for (\"Hull\", \"-\", \"Unique\", none): {t['sizeless']['sourced'] + t['sizeless']['unsourced']} "
            f"datasheets, {t['sizeless']['sourced']} with a sourced footprint in `tools/hull_footprints.json` (each "
            f"marked for the user's spot-check), {t['sizeless']['unsourced']} unsourced (flagged above, they don't load)."]
    out += ["", "## Loads without `list_building` (D-079, M136)", "",
            f"{t['without_list_building_reported']} datasheets load without list data; each names the first thing "
            "D-079's reader doesn't recognise (`list_building_reason` in `datasheets.json`). By kind:", ""]
    lb_kinds: dict[str, int] = {}
    for s in conv:
        if "list_building_reason" in s:
            k = lb_reason_kind(s["list_building_reason"])
            lb_kinds[k] = lb_kinds.get(k, 0) + 1
    out += [f"- {md_cell(k)}: {v}" for k, v in sorted(lb_kinds.items(), key=lambda kv: (-kv[1], kv[0]))]
    pc = r["points_crosscheck"]
    out += ["", "## Points against Wahapedia (M136, D-138)", "",
            "Every datasheet with `list_building` against `docs/wahapedia/Datasheets_models_cost.csv` (a cross-check "
            "only; BSData's points are written): the points at each unit size Wahapedia lists and the copy surcharge.",
            "", f"- Agree: {pc['agree']}; differ: {len(pc['differ'])}; no Wahapedia datasheet of the name: "
            f"{len(pc['not_in_wahapedia'])}", ""]
    if pc["differ"]:
        out += ["| Datasheet | Ours | Wahapedia |", "|---|---|---|"]
        out += [f"| `{d['path']}` | {md_cell(json.dumps(d['ours']))} | {md_cell(json.dumps(d['wahapedia']))} |"
                for d in pc["differ"]]
    if pc["not_in_wahapedia"]:
        out += ["", "Not in Wahapedia: " + ", ".join(f"`{p}`" for p in pc["not_in_wahapedia"])]
    out += ["", "## Refused weapon profiles (D-071)", "", "| Datasheet | Weapon | Profile | Reason |", "|---|---|---|---|"]
    rows = [f"| `{s['path']}` | {md_cell(p['weapon'])} | {md_cell(p['profile'])} | {md_cell(p['reason'])} |"
            for s in conv for p in s["engine"].get("refused_profiles", [])]
    out += rows or ["| (none) | | | |"]
    out += ["", "## Unreadable core abilities (D-105)", "", "| Datasheet | Ability |", "|---|---|"]
    rows = [f"| `{s['path']}` | {md_cell(a)} |" for s in conv for a in s["engine"].get("unreadable_abilities", [])]
    out += rows or ["| (none) | |"]
    out += ["", "## Datasheets the stand-ins stood for", "",
            "The sweep tests of D-071, D-102, D-105, D-115, D-116 and D-117 claim things of the eleven datasheets of "
            "M134 only; over every datasheet the claims are these columns (`flags` in `datasheets.json`).", "",
            "| Flag | Datasheets |", "|---|---:|"]
    flags: dict[str, int] = {}
    for s in conv:
        for f in s["engine"].get("flags", []):
            flags[f] = flags.get(f, 0) + 1
    out += [f"| {k} | {v} |" for k, v in sorted(flags.items())] or ["| (none) | 0 |"]
    out += ["", "## Excluded", "", "| Datasheet | Catalogue | Reason |", "|---|---|---|"]
    out += [f"| {md_cell(e['name'])} | {e['catalogue']} | {e['reason']} |" for e in r["excluded"]
            if e["reason"] != "Legends"]
    out += ["", f"And {t['excluded_legends']} Legends datasheets (listed in `datasheets.json`)."]
    out += corrections_markdown(r.get("corrections", []))
    return "\n".join(out) + "\n"


def data_absence(problem: str, notes: list[str]) -> str | None:
    """M136 (D-138): the data BSData lacks for a datasheet that doesn't load, or None for a gap of ours."""
    if "base is null" in problem and any("can't read base" in n and "hull_footprints" in n for n in notes):
        return "no sourced footprint: BSData gives no base size (17.02, D-117, D-138)"
    if "missing field 'T'" in problem and any("has a missing max, base or profile" in n for n in notes):
        return "a model type with no Unit profile in BSData (D-138)"
    # M201 (D-231): a ranged weapon BSData gives no numeric Range ("N/A": the Deathstrike's missile, which targets a
    # marker, M210).
    if "ranged weapon needs a numeric range_in" in problem:
        return "a ranged weapon with no numeric Range in BSData (D-231: M210)"
    return None


def list_building_reason(notes: list[str]) -> str:
    """M136 (D-138): the first data D-079's reader didn't recognise."""
    for n in notes:
        if n.startswith("warning: D-079: ") and "no list_building written" not in n and "slots don't cover" not in n \
                and "slot defaults differ" not in n:
            return n.removeprefix("warning: D-079: ")
    return "no list_building (D-079)"


def sizeless_state(notes: list[str]) -> str | None:
    # A model type with no base text that took its siblings' base (extract_entry) is not left unsourced.
    unread = sum("can't read base ''" in n and "hull_footprints" in n for n in notes)
    unread -= sum("no base text; the unit's other model types' base" in n for n in notes)
    if unread > 0 or any("can't read base '" in n and "can't read base ''" not in n and "hull_footprints" in n
                         for n in notes):
        return "unsourced"
    if any("footprint from tools/hull_footprints.json" in n for n in notes):
        return "sourced"
    return None


def md_cell(text: str) -> str:
    return str(text).replace("|", "\\|").replace("\n", " ")


def lb_reason_kind(reason: str) -> str:
    """M136 (D-138): a list_building reason without names and BSData's dictionaries, for the report's tally."""
    text = re.sub(r"^[^:]*: ", "", reason, count=1)
    if m := re.match(r"(modifier|constraint) (\{.*)", text):
        f = re.search(r"'field': '([^']*)'", m.group(2))
        t = re.search(r"'type': '([^']*)'", m.group(2))
        field = f.group(1) if f else "?"
        field = "pts" if field == PTS else ("another cost or constraint" if re.match(r"^[0-9a-f]{3,4}-", field) else field)
        return f"a {m.group(1)} ('{t.group(1) if t else '?'}' of {field})"
    return re.sub(r"\d+", "N", re.sub(r"'[^']*'", "'…'", text))[:120]


def reason_kind(problem: str, notes: list[str]) -> str:
    """D-137: a load failure's kind for the report's tally: the loader's reason without the datasheet's and model
    type's names, and for a base the fetch tool couldn't read, the base text BSData gives."""
    text = re.sub(r"^datasheet '.*?'(?: (?:model type|weapon|profile) '.*?')*: ", "", problem)
    if "base is null" in text:
        bases = sorted({m.group(1) for n in notes if (m := re.search(r"can't read base '(.*?)'", n))})
        if bases == ["Hull"]:
            return "a model without a base (BSData's \"Hull\") and no footprint in tools/hull_footprints.json (D-117)"
        shown = ", ".join(f'"{re.sub(r"[0-9]+", "N", b)}"' for b in bases) or "none given"
        return f"a base the fetch tool doesn't read (D-070): {shown}"
    if m := re.match(r"field '(.*?)' must be an integer", text):
        return f"field '{m.group(1)}' is not a number"
    return text[:160]


# ---------------------------------------------------------------------------------------------------
# M137 (D-139): the roster data of each faction catalogue (app 25.03, 25.04; 19.01; the Companion's step 1): its
# detachments, enhancements, Warlord rules, allies and their caps, and the pairings a detachment or an enhancement
# adds, written into data/catalogues/<catalogue>.json; cross-checked against docs/gdmissions/ and docs/wahapedia/ in
# docs/dev/coverage/roster_data.md and .json. BSData's conditions are evaluated for one army (RosterContext): what the
# army is not known to hold is never guessed.
# ---------------------------------------------------------------------------------------------------
DP_COST = "82ae-1066-5107-6ae0"                # the "Detachment Points" cost type
ENHANCEMENT_COST = "f759-1bc4-cb3a-f0d2"       # the "Enhancements" cost type
ONSLAUGHT = "4204-82d0-908c-a62a"              # battle size "3. Onslaught" (hidden)
ARMY_ROSTER = "bb9d-299a-ed60-2d8a"            # the matched-play force entry
WARLORD_CATEGORY = "5c0e-4c31-d51b-e470"
CHARACTER_CATEGORY = "9cfd-1c32-585f-7d5c"
THREE_DP_CATEGORY = "7d80-2de5-816e-9d2b"      # "3DP Detachment" (25.03: an Incursion army's only detachment)
DISPOSITIONS = {"1cc1-f11a-4e8f-1bcc": "take_and_hold", "6fe0-3dbe-f7e0-10bb": "purge_the_foe",
                "b4a7-5083-fe94-4d24": "reconnaissance", "0936-9767-1cc7-52ae": "priority_assets",
                "ecf8-cf72-7d5b-1b5b": "disruption"}   # core's file names (force_disposition.hpp)
DISPOSITION_ORDER = list(DISPOSITIONS.values())
BATTLE_SIZES = {"incursion": INCURSION, "strike_force": STRIKE_FORCE}
BEARER_SCOPES = {"ancestor", "root-entry", "parent", "unit", "model", "model-or-unit", "self"}


def neg(x):
    """The negation of a condition value: a bool, None (unknown) or an expression on the bearer."""
    if x is None or isinstance(x, bool):
        return None if x is None else not x
    if "not" in x:
        return x["not"]
    if "all" in x:
        return {"any": [neg(y) for y in x["all"]]}
    if "any" in x:
        return {"all": [neg(y) for y in x["any"]]}
    return {"not": x}


def combine(vals: list, how: str):
    """BSData's and/or over condition values (bool, None, expressions)."""
    exprs: list[dict] = []
    for v in vals:
        if isinstance(v, dict) and v not in exprs:
            exprs.append(v)   # the same keyword tested by three conditions is one term
    if how == "or":
        if any(v is True for v in vals):
            return True
        if any(v is None for v in vals):
            return None
        return False if not exprs else (exprs[0] if len(exprs) == 1 else {"any": exprs})
    if any(v is False for v in vals):
        return False
    if any(v is None for v in vals):
        return None
    return True if not exprs else (exprs[0] if len(exprs) == 1 else {"all": exprs})


class RosterData:
    """Everything the roster readers share: every catalogue's nodes by id, the detachments, the enhancements and
    where they sit, the forces and the configuration entries of the game system."""

    def __init__(self, cs: CatalogueSet):
        self.cs = cs
        self.idx = Index([cs.nodes[s] for s in cs.nodes])
        self.cat_id = {s: n.get("id") for s, n in cs.nodes.items()}
        self.detachments: dict[str, dict] = {}
        self.enhancements: dict[str, dict] = {}
        self.enhancement_links: dict[str, list[list[dict]]] = {}   # an enhancement's chains through entry links
        self.forces: set[str] = set(OTHER_FORCES) | {ARMY_ROSTER}
        self.config: set[str] = set()
        self.categories: dict[str, dict] = {}
        # M145 (D-147): the stratagem stubs by detachment name key (empty without docs/wahapedia/)
        self.stratagems = stratagem_stubs() if (WAHAPEDIA / "Stratagems.csv").exists() else {}
        for stem, node in cs.nodes.items():
            for c in node.get("categoryEntries", []) or []:
                self.categories.setdefault(c["id"], c)
            self._walk(node, [], stem)
        gs = cs.nodes.get(cs.game_system or "", {})
        self._forces(gs)
        for e in gs.get("sharedSelectionEntries", []) + gs.get("selectionEntries", []):
            if e.get("type") == "upgrade":
                self._config(e)
        for node in cs.nodes.values():
            for root in node.get("entryLinks", []) + node.get("selectionEntries", []):
                target = self.idx.by_id.get(root.get("targetId", "")) if "targetId" in root else root
                if target is not None and target.get("type") == "upgrade":
                    self._config(target)   # the roster's configuration: Show/Hide Options, Crusade Faction, ...

    def _forces(self, node: dict) -> None:
        for f in node.get("forceEntries", []) or []:
            self.forces.add(f["id"])
            self._forces(f)

    def _config(self, node: dict) -> None:
        if node.get("id") not in BATTLE_SIZES.values() and node.get("id") != ONSLAUGHT:
            self.config.add(node.get("id"))
        for k in ("selectionEntries", "selectionEntryGroups"):
            for c in node.get(k, []) or []:
                self._config(c)

    def _walk(self, node: dict, chain: list[dict], stem: str, in_group: bool = False) -> None:
        # an entry link's own child entries too (the Hunting Warpack's two enhancements), never its target
        for key in ("sharedSelectionEntries", "selectionEntries", "sharedSelectionEntryGroups", "selectionEntryGroups",
                    "entryLinks"):
            for c in node.get(key, []) or []:
                here = chain + [c]
                if (c.get("name") or "").lower().startswith("crusade"):
                    self._config(c)   # Crusade's selections (another game mode): never in a matched-play army
                for cost_type, table in ((DP_COST, self.detachments), (ENHANCEMENT_COST, self.enhancements)):
                    if cost_of(c, cost_type) and c["id"] not in table:
                        table[c["id"]] = {"node": c, "chain": here, "stem": stem}
                target = self.idx.by_id.get(c["targetId"]) if key == "entryLinks" and c.get("targetId") else None
                if target is not None and cost_of(target, ENHANCEMENT_COST):
                    self.enhancement_links.setdefault(target["id"], []).append(here + [target])
                if in_group and c.get("type") == "upgrade" and c["id"] not in self.enhancements:
                    # D-139: an entry of an "Enhancements" group without the Enhancements cost (Agents of the
                    # Imperium's): an enhancement all the same, marked "uncosted"
                    self.enhancements[c["id"]] = {"node": c, "chain": here, "stem": stem, "uncosted": True}
                group = "type" not in c and c.get("name") == "Enhancements"
                self._walk(c, here, stem, in_group or group)

    def name_of(self, eid: str | None) -> str:
        node = self.idx.by_id.get(eid or "")
        return (node or {}).get("name") or (eid or "?")


def cost_of(node: dict, cost_type: str) -> float:
    for c in node.get("costs", []) or []:
        if c.get("typeId") == cost_type:
            return float(c.get("value") or 0)
    return 0.0


class RosterContext:
    """M137 (D-139): BSData's conditions evaluated for one army: its primary catalogue, its battle size, the detachments
    and enhancements chosen; matched play (the Army Roster force, no Crusade or Boarding Actions), the configuration
    toggles off. `datasheet`: the entry a bearer-scoped condition reads (its own id and categories); `symbolic`: such a
    condition becomes an expression on the bearer instead (an enhancement's restrictions). Anything else is unknown."""

    def __init__(self, rd: RosterData, primary: str, size: str = "strike_force", chosen=frozenset(),
                 datasheet: dict | None = None, symbolic: bool = False, alone: bool = False):
        self.rd, self.primary, self.size, self.chosen = rd, primary, size, frozenset(chosen)
        self.datasheet, self.symbolic = datasheet, symbolic
        self.alone = alone   # no other datasheet counted (the Warlord rules: 25.04's "one of them")

    def count(self, child: str) -> int | None:
        if child in BATTLE_SIZES.values() or child == ONSLAUGHT:
            return 1 if child == BATTLE_SIZES[self.size] else 0
        if child in self.rd.forces:
            return 1 if child == ARMY_ROSTER else 0
        if child in self.chosen:
            return 1
        if child in self.rd.detachments or child in self.rd.enhancements or child in self.rd.config:
            return 0
        if self.alone and (child in self.rd.categories or is_datasheet(self.rd.idx.by_id.get(child))):
            return 1 if self.datasheet is not None and child in ancestry_of(self.datasheet) else 0
        return None

    def literal(self, child: str):
        """A bearer fact: has the keyword (a category) or is the datasheet or model (an entry)."""
        if self.datasheet is not None:
            return child in ancestry_of(self.datasheet)
        if not self.symbolic:
            return None
        cat = self.rd.categories.get(child)
        if cat is not None:
            return {"keyword": cat.get("name", "?").removeprefix("Faction: ")}
        node = self.rd.idx.by_id.get(child)
        if node is None:
            return None
        return {"datasheet" if is_datasheet(node) else "model": node.get("name", "?")}

    def condition(self, c: dict):
        kind, scope, child = c.get("type"), c.get("scope"), c.get("childId") or ""
        value = float(c.get("value", 0) or 0)
        if scope == "primary-catalogue":
            if kind in ("instanceOf", "notInstanceOf"):
                hit = child == self.rd.cat_id.get(self.primary)
                return hit if kind == "instanceOf" else not hit
            return None
        n = self.count(child)
        if n is not None:
            if kind == "instanceOf":
                return n >= 1
            if kind == "notInstanceOf":
                return n < 1
            return COMPARISONS[kind](n, value) if kind in COMPARISONS else None
        if scope in BEARER_SCOPES and c.get("field", "selections") == "selections":
            if kind in ("instanceOf", "notInstanceOf"):
                lit = self.literal(child)
                return lit if kind == "instanceOf" else neg(lit)
            if kind in ("lessThan", "atLeast", "greaterThan") and child in self.rd.categories:
                has = {"lessThan": value <= 1, "atLeast": value <= 1, "greaterThan": value < 1}[kind]
                if not has:
                    return None
                lit = self.literal(child)
                return lit if kind != "lessThan" else neg(lit)
        return None

    def group(self, conds: list[dict], groups: list[dict], how: str = "and"):
        vals = [self.condition(c) for c in conds]
        vals += [self.group(g.get("conditions", []), g.get("conditionGroups", []), g.get("type", "and")) for g in groups]
        return combine(vals, how)

    def applies(self, m: dict):
        if m.get("repeats"):
            return None
        return self.group(m.get("conditions", []), m.get("conditionGroups", []), "and")

    def hidden(self, nodes: list[dict]):
        """Whether a chain of nodes (a link, its entry, the groups around it) is hidden: True, False, None or an
        expression on the bearer that hides it."""
        state = False
        for node in nodes:
            if node.get("hidden"):
                return True
            for m in modifiers_of(node):
                if m.get("field") != "hidden" or m.get("type") != "set":
                    continue
                c = self.applies(m)
                if str(m.get("value")).lower() == "true":
                    state = combine([state, c], "or")
                else:
                    state = combine([state, neg(c)], "and")
        return state

    def constraint_value(self, node: dict, constraint_: dict) -> float | None:
        """A constraint's value after the node's modifiers of it; None when a modifier's conditions are unknown."""
        v = float(constraint_.get("value", 0))
        for m in modifiers_of(node):
            if m.get("field") != constraint_.get("id"):
                continue
            c = self.applies(m)
            if c is False:
                continue
            if c is not True:
                return None
            x = float(m.get("value", 0))
            v = {"set": x, "increment": v + x, "decrement": v - x, "multiply": v * x}.get(m.get("type"), None)
            if v is None:
                return None
        return v


def modifiers_of(node: dict) -> list[dict]:
    """A node's modifiers, those of its modifier groups included (their conditions and'ed in)."""
    out = list(node.get("modifiers", []) or [])
    for g in node.get("modifierGroups", []) or []:
        for m in modifiers_of(g):
            out.append({**m, "conditions": m.get("conditions", []) + g.get("conditions", []),
                        "conditionGroups": m.get("conditionGroups", []) + g.get("conditionGroups", [])})
    return out


def referenced(nodes: list[dict], ids) -> list[str]:
    """The ids of `ids` that a chain's modifiers' conditions name, in order, once."""
    out: list[str] = []

    def visit(x: dict) -> None:
        for c in x.get("conditions", []) or []:
            if c.get("childId") in ids and c["childId"] not in out:
                out.append(c["childId"])
        for g in x.get("conditionGroups", []) or []:
            visit(g)
    for n in nodes:
        for m in modifiers_of(n):
            visit(m)
        for a in n.get("associations", []) or []:
            visit(a)
    return out


def rule_texts(rd: RosterData, node: dict, ids: bool = False) -> list[dict]:
    """A detachment's or enhancement's rules for display: its rules, rule links and ability profiles. M145 (D-147):
    with `ids`, each with its BSData id (the rule's, the profile's or the link's target's): a detachment rule's key."""
    out = []

    def add(name: str, rid: str, text: str) -> None:
        out.append({"name": name, "id": rid, "text": text} if ids and rid else {"name": name, "text": text})
    for r in node.get("rules", []) or []:
        add(r.get("name", ""), r.get("id", ""), r.get("description", ""))
    for p in node.get("profiles", []) or []:
        if p.get("typeName") == "Abilities":
            add(p.get("name", ""), p.get("id", ""), chars(p).get("Description", ""))
    for l in node.get("infoLinks", []) or []:
        t = rd.idx.by_id.get(l.get("targetId", ""))
        if t is None:
            continue
        # M201 (D-231): a linked profile's text read as a datasheet's copy of it is (profile_text: a section
        # profile's characteristics), so a detachment's rule and the datasheets' links to it share one text and hash.
        text = t.get("description") or profile_text(t)
        add(l.get("name") or t.get("name", ""), t.get("id", ""), text)
    return [r for i, r in enumerate(out) if r not in out[:i]]


def fnv1a64(text: str) -> str:
    """M145 (D-147): a source text's hash, FNV-1a 64 over its UTF-8 bytes exactly as stored (core's fnv1a64 is the
    same function)."""
    h = 0xcbf29ce484222325
    for b in text.encode("utf-8"):
        h = ((h ^ b) * 0x100000001b3) & 0xFFFFFFFFFFFFFFFF
    return f"fnv1a64:{h:016x}"


def wahapedia_records(name: str, folder: Path = WAHAPEDIA) -> list[dict]:
    """M145 (D-147): wahapedia_rows for a file whose text fields can hold line breaks (Stratagems.csv): a record ends
    once it has every column."""
    text = (folder / name).read_text(encoding="utf-8-sig")
    lines = text.split("\n")
    head = lines[0].split("|")
    out, buf = [], None
    for line in lines[1:]:
        buf = line if buf is None else buf + "\n" + line
        if buf.count("|") >= len(head) - 1:
            if buf.strip():
                out.append(dict(zip(head, buf.split("|"))))
            buf = None
    return out


def stratagem_stubs(folder: Path = WAHAPEDIA) -> dict[str, list[dict]]:
    """M145 (D-147): each matched-play Wahapedia detachment's stratagems as stubs (the id, name, CP, type and the
    text's hash; never the text), by the detachment's name key (D-139's matching). Wahapedia's order."""
    dets = {r["id"]: r for r in wahapedia_rows("Detachments.csv", folder) if r.get("dp", "").strip()}
    out: dict[str, list[dict]] = {}
    for r in wahapedia_records("Stratagems.csv", folder):
        det = dets.get(r.get("detachment_id", ""))
        if det is None:
            continue
        kind = r["type"].split("\u2013")[-1].strip() if "\u2013" in r["type"] else ""
        kind = re.sub(r"\s*Stratagem$", "", kind)
        out.setdefault(name_key(det["name"]), []).append(
            {"wahapedia": r["id"], "name": r["name"], "cp": int(r["cp_cost"]), "type": kind,
             "hash": fnv1a64(r["description"])})
    return out


def subtree_chains(rd: RosterData, node: dict, chain: list[dict], ids: dict, out: list, depth: int = 0) -> None:
    """Every (chain, id) under a node whose entry is one of `ids`, through entry links (the link and its target both
    in the chain)."""
    if depth > 8:
        return
    for key in ("selectionEntries", "selectionEntryGroups", "entryLinks"):
        for c in node.get(key, []) or []:
            here = chain + [c]
            target = c
            if "targetId" in c:
                target = rd.idx.by_id.get(c["targetId"])
                if target is None:
                    continue
                here = here + [target]
            if target.get("id") in ids:
                out.append((here, target["id"]))
                continue
            subtree_chains(rd, target, here, ids, out, depth + 1)


def catalogue_roots(cs: CatalogueSet, stem: str) -> list[tuple[str, dict]]:
    """A faction catalogue's root entries and those of the catalogues it imports root entries from (D-137), each with
    the catalogue whose root it is."""
    out, seen = [], set()

    def visit(s: str) -> None:
        if s in seen:
            return
        seen.add(s)
        node = cs.nodes[s]
        out.extend((s, e) for e in node.get("entryLinks", []) + node.get("selectionEntries", []))
        for l in node.get("catalogueLinks", []):
            t = cs.resolve_link(l)
            if l.get("importRootEntries") and t is not None and t != cs.game_system:
                visit(t)
    visit(stem)
    return out


def read_detachments(rd: RosterData, stem: str) -> list[dict]:
    """M137 (D-139): the detachments a faction catalogue offers (app 25.04: those available to the army faction): every
    entry with a DP cost under its root upgrades, not hidden for it; BSData's order."""
    found = detachment_chains(rd, [(stem, e) for e in rd.cs.nodes[stem].get("entryLinks", []) +
                                   rd.cs.nodes[stem].get("selectionEntries", [])])
    if not found:
        # A catalogue without detachments of its own (a Space Marine chapter) takes those of a catalogue it imports
        # whose detachments' conditions name it (D-139): none names the Titanicus catalogues.
        me = rd.cat_id.get(stem)
        for other in dict.fromkeys(s for s, _ in catalogue_roots(rd.cs, stem) if s != stem):
            theirs = detachment_chains(rd, [(other, e) for e in rd.cs.nodes[other].get("entryLinks", []) +
                                            rd.cs.nodes[other].get("selectionEntries", [])])
            if any(c.get("childId") == me for chain, _ in theirs for n in chain for m in modifiers_of(n)
                   for c in flat_conditions(m)):
                found += theirs
    out, seen = [], set()
    for chain, did in found:
        if did in seen:
            continue
        ctx = RosterContext(rd, stem)
        h = ctx.hidden(chain)
        if h is True or isinstance(h, dict):
            continue
        seen.add(did)
        node = rd.detachments[did]["node"]
        base = cost_of(node, DP_COST)
        dp = ctx_cost(ctx, node, DP_COST)
        cats_ = [l.get("targetId") for l in node.get("categoryLinks", [])]
        rec = {"name": node["name"], "id": did, "dp": int(dp) if dp is not None else None,
               "dispositions": sorted({DISPOSITIONS[c] for c in cats_ if c in DISPOSITIONS},
                                      key=DISPOSITION_ORDER.index)}
        if dp is None or dp != base:
            rec["dp_bsdata"] = int(base)   # a DP cost modifier keyed on the army (a chapter's override)
        if THREE_DP_CATEGORY in cats_:
            rec["three_dp"] = True
        tags = []
        for c in cats_:
            if c in DISPOSITIONS or c == THREE_DP_CATEGORY:
                continue
            entry = rd.categories.get(c, {})
            limit = next((x.get("value") for x in entry.get("constraints", []) if x.get("type") == "max"), None)
            tags.append({"name": entry.get("name", rd.name_of(c))} | ({"max": int(limit)} if limit is not None else {}))
        if tags:
            rec["tags"] = tags
        if h is None:
            rec["unread"] = "whether it is available depends on more than the army's catalogue (D-139)"
        rec["rules"] = rule_texts(rd, node, ids=True)
        stubs = rd.stratagems.get(name_key(node["name"]))
        if stubs:
            rec["stratagems"] = stubs   # M145 (D-147)
        out.append(rec)
    return out


def detachment_chains(rd: RosterData, roots: list[tuple[str, dict]]) -> list:
    found: list = []
    for _, root in roots:
        target = rd.idx.by_id.get(root.get("targetId", "")) if "targetId" in root else root
        if target is None or target.get("type") in DATASHEET_TYPES:
            continue
        chain = [root] + ([target] if target is not root else [])
        if target.get("id") in rd.detachments:
            found.append((chain, target["id"]))
        else:
            subtree_chains(rd, target, chain, rd.detachments, found)
    return found


def ctx_cost(ctx: RosterContext, node: dict, cost_type: str) -> float | None:
    v = cost_of(node, cost_type)
    for m in modifiers_of(node):
        if m.get("field") != cost_type or m.get("type") not in ("set", "increment", "decrement"):
            continue
        c = ctx.applies(m)
        if c is False:
            continue
        if c is not True:
            return None
        x = float(m.get("value", 0))
        v = {"set": x, "increment": v + x, "decrement": v - x}[m["type"]]
    return v


def offered_datasheets(cs: CatalogueSet, stem: str, written: dict[str, str]) -> list[dict]:
    """The datasheets a catalogue offers and converted (D-137), with the link it offers each through."""
    out = []
    for o in cs.offered(stem):
        if o["entry"] is None or exclusion(o["link"], o["entry"]) is not None or o["id"] not in written:
            continue
        out.append({**o, "path": written[o["id"]]})
    return out


def detachment_restrictions(rd: RosterData, stem: str, dets: list[dict], sheets: list[dict]) -> None:
    """25.04's "must include / cannot include" as BSData writes them: a datasheet hidden only with the detachment
    (cannot include), one hidden only without it (only with it), and BSData's error modifiers naming it."""
    ids = {d["id"] for d in dets}
    by_id = {d["id"]: d for d in dets}
    for s in sheets:
        chain = [n for n in (s["link"], s["entry"]) if n is not None]
        named = [d for d in referenced(chain, ids)]
        if not named:
            continue
        base = RosterContext(rd, stem, datasheet=s["entry"]).hidden(chain)
        for did in named:
            with_ = RosterContext(rd, stem, chosen={did}, datasheet=s["entry"]).hidden(chain)
            if base is False and with_ is True:
                by_id[did].setdefault("cannot_include", []).append(s["entry"]["name"])
            elif base is True and with_ is False:
                by_id[did].setdefault("only_with", []).append(s["entry"]["name"])
    for c in rd.cs.context(stem):
        for node, _ in walk_nodes(rd.cs.nodes[c]):
            for m in modifiers_of(node):
                if m.get("type") != "add" or m.get("field") != "error":
                    continue
                for did in referenced([{"modifiers": [m]}], ids):
                    e = {"text": str(m.get("value", "")), "on": node.get("name", "?")}
                    if node.get("id") == did and (owners := error_warlord_in(rd, m, did, sheets)):
                        e["warlord_in"] = owners   # M144 (D-146): the error's condition read by datasheet ids
                    if e not in by_id[did].setdefault("errors", []):
                        by_id[did]["errors"].append(e)
    for d in dets:
        for k in ("cannot_include", "only_with"):
            if k in d:
                d[k] = sorted(set(d[k]))


def _flat_conditions(m: dict) -> list[dict] | None:
    """A modifier's conditions when they are all one "and" (its own and its "and" groups'); None otherwise."""
    out = list(m.get("conditions", []) or [])
    for g in m.get("conditionGroups", []) or []:
        if g.get("type") != "and" or g.get("conditionGroups"):
            return None
        out += g.get("conditions", []) or []
    return out


def is_warlord_node(rd: RosterData, n: dict) -> bool:
    target = rd.idx.by_id.get(n.get("targetId")) if n.get("targetId") else None
    for x in (n, target):
        if x is not None and (x.get("name") == "Warlord" or
                              any(l.get("targetId") == WARLORD_CATEGORY for l in x.get("categoryLinks", []) or [])):
            return True
    return False


def error_warlord_in(rd: RosterData, m: dict, did: str, sheets: list[dict]) -> list[str] | None:
    """M144 (D-146): a detachment's error whose condition is "the detachment is chosen and none of these Warlord
    entries is selected" (Devoted of Ynnead's): the datasheets whose Warlord entries it names, by id; None when the
    condition has any other form (the error then stands whenever the detachment is chosen)."""
    conds = _flat_conditions(m)
    if not conds:
        return None
    owner: dict[str, str] = {}
    for s in sheets:
        for n, _ in walk_nodes(s["entry"]):
            if n.get("id") and n is not s["entry"] and is_warlord_node(rd, n):
                owner.setdefault(n["id"], s["entry"]["id"])
    out: list[str] = []
    for c in conds:
        if c.get("childId") == did and c.get("type") in ("atLeast", "instanceOf") and c.get("value") == 1:
            continue
        if (c.get("type") == "lessThan" and c.get("value") == 1 and c.get("field") == "selections"
                and c.get("childId") in owner):
            if owner[c["childId"]] not in out:
                out.append(owner[c["childId"]])
            continue
        return None
    return out or None


def walk_nodes(o, parent=None):
    if isinstance(o, dict):
        yield o, parent
        for v in o.values():
            if isinstance(v, (dict, list)):
                yield from walk_nodes(v, o)
    elif isinstance(o, list):
        for v in o:
            yield from walk_nodes(v, parent)


def bearer_text(x) -> str:
    if "keyword" in x:
        return x["keyword"].upper()
    if "datasheet" in x or "model" in x:
        return x.get("datasheet") or x.get("model")
    if "not" in x:
        return f"not {bearer_text(x['not'])}"
    if "any" in x:
        return "(" + " or ".join(bearer_text(y) for y in x["any"]) + ")"
    return "(" + " and ".join(bearer_text(y) for y in x["all"]) + ")"


def read_enhancements(rd: RosterData, stem: str, dets: list[dict]) -> list[dict]:
    """M137 (D-139): the enhancements of a faction catalogue's detachments (25.04): each enhancement visible with one of
    them chosen; its points, detachments, Upgrade, maximum, the bearer's restrictions, its text."""
    det_ids = [d["id"] for d in dets]
    names = {d["id"]: d["name"] for d in dets}
    out = []
    for eid, info in rd.enhancements.items():
        node = info["node"]
        found, bearer, unread = [], None, None
        # where it sits, and every group that links it (Space Marines' Beacon Angelis, linked from two detachments')
        for chain in [info["chain"]] + rd.enhancement_links.get(eid, []):
            named = set(referenced(chain, set(rd.detachments)))
            for did in det_ids:
                if did not in named or names[did] in found:
                    continue
                h = RosterContext(rd, stem, chosen={did}, symbolic=True).hidden(chain)
                if h is True:
                    continue
                if h is None:
                    unread = "its hide depends on more than the bearer's keywords and the detachment (D-139)"
                found.append(names[did])
                if isinstance(h, dict):
                    bearer = neg(h)
        order_of = list(names.values())
        found.sort(key=order_of.index)
        if not found:
            continue
        rec = {"name": node["name"], "id": eid, "points": int(cost_of(node, PTS)), "detachments": found}
        if info.get("uncosted"):
            rec["uncosted"] = True
        if any(m.get("type") == "divide" and m.get("field") == ENHANCEMENT_COST for m in modifiers_of(node)):
            rec["upgrade"] = True
        correct_enhancement(getattr(rd.cs, "corrections", None), rec)   # M144 (D-146)
        most = next((int(c["value"]) for c in node.get("constraints", []) if c.get("type") == "max"
                     and c.get("scope") == "roster"), None)
        if most is not None:
            rec["max"] = most
        if bearer is not None:
            rec["bearer"] = bearer
        if unread:
            rec["unread"] = unread
        rec["text"] = "\n\n".join(r["text"] for r in rule_texts(rd, node) if r["text"])
        correct_bearer(getattr(rd.cs, "corrections", None), rec)   # M152 (D-154)
        out.append(rec)
    out += added_enhancements(getattr(rd.cs, "corrections", None), dets, out)   # M185 (D-211)
    order = {d: i for i, d in enumerate(names.values())}
    return sorted(out, key=lambda r: (order[r["detachments"][0]], r["name"], r["id"]))


def added_enhancements(corrections: "Corrections | None", dets: list[dict], read: list[dict],
                       folder: Path | None = None) -> list[dict]:
    """M185 (D-211): add_enhancements: a detachment's enhancements BSData lacks (`id`: the detachment; `expect`: the
    names BSData gives it), each from Wahapedia's export by its id (`value`: [{"wahapedia": id, "bearer": ...,
    "unread": ...}]): its name, cost and description exactly as the export has them (the description is the text
    whose hash the inventory keys), with the bearer written in the catalogue file's form (Wahapedia's "X only" line)."""
    if corrections is None:
        return []
    out: list[dict] = []
    rows = None
    for d in dets:
        c = corrections.find("add_enhancements", d["id"])
        if c is None or not corrections.check(c, [r["name"] for r in read if d["name"] in r["detachments"]]):
            continue
        if rows is None:
            rows = {r["id"]: r for r in wahapedia_rows("Enhancements.csv", folder or WAHAPEDIA)}
        for v in c["value"]:
            w = rows.get(v["wahapedia"])
            if w is None:
                raise ValueError(f"correction {c['id']}: no Wahapedia enhancement {v['wahapedia']}")
            if w["detachment"] != d["name"]:
                raise ValueError(f"correction {c['id']}: Wahapedia's {w['name']} is {w['detachment']}'s, not "
                                 f"{d['name']}'s")
            rec = {"name": w["name"], "id": f"wahapedia:{v['wahapedia']}", "points": int(w["cost"]),
                   "detachments": [d["name"]]}
            if w.get("upgrade") == "true":
                rec["upgrade"] = True
            if "bearer" in v:
                rec["bearer"] = v["bearer"]
            if v.get("unread"):
                rec["unread"] = v["unread"]
            rec["text"] = w["description"]
            out.append(rec)
    return out


def warlord_nodes(rd: RosterData, entry: dict) -> list[list[dict]]:
    """The chains to every Warlord entry inside a datasheet's entry."""
    found: list = []
    ids = {i for i, n in rd.idx.by_id.items() if n.get("type") == "upgrade" and
           (n.get("name") == "Warlord" or any(l.get("targetId") == WARLORD_CATEGORY for l in n.get("categoryLinks", [])))}
    subtree_chains(rd, entry, [], ids, found)
    return [c for c, _ in found]


def read_warlord(rd: RosterData, stem: str, sheets: list[dict]) -> list[dict]:
    """M137 (D-139): 25.04's Warlord rules of a catalogue's CHARACTER datasheets: "must" (its Warlord entry has a
    minimum of 1 for this army), "cannot" (no Warlord entry, or one always hidden), or "unknown" (BSData's conditions
    depend on more than the army's catalogue and battle size); a datasheet that can be the Warlord is not listed."""
    out = []
    for s in sheets:
        entry = s["entry"]
        if CHARACTER_CATEGORY not in ancestry_of(entry):
            continue
        chains = warlord_nodes(rd, entry)
        ctx = RosterContext(rd, stem, datasheet=entry, alone=True)
        rule, why = "cannot", "no Warlord entry"
        states = []
        for chain in chains:
            h = ctx.hidden(chain)
            least = 0.0
            for n in chain[-2:]:
                for c in n.get("constraints", []) or []:
                    if c.get("type") == "min" and c.get("scope") == "parent":
                        v = ctx.constraint_value(n, c)
                        least = None if v is None or least is None else max(least, v)
            states.append((h, least))
        if states:
            visible = [l for h, l in states if h is False]
            if any(h is None or isinstance(h, dict) for h, _ in states):
                rule, why = "unknown", "its Warlord entry's hide depends on the army's other units"
            elif not visible:
                rule, why = "cannot", "its Warlord entry is hidden"
            elif any(l is None for l in visible):
                rule, why = "unknown", "its Warlord entry's minimum depends on the army's other units"
            elif any(l >= 1 for l in visible):
                rule, why = "must", "its Warlord entry has a minimum of 1"
            else:
                continue
        out.append({"datasheet": entry["name"], "path": s["path"], "rule": rule, "why": why})
    return out


_UNREAD_CANDIDATE = re.compile(r"^warning: '.*?' \S+ '(.*)': conditions not evaluated", re.MULTILINE)


def read_attachments(rd: RosterData, stem: str, sheets: list[dict], dets: list[dict], enhs: list[dict]) -> None:
    """M137 (D-139): 19.01's pairings while a detachment or an enhancement is chosen: a leader's Leading / Supporting
    association re-read with that selection chosen (D-109's Pactbound branch). Written on the selection when they
    differ from the datasheet's own "bodyguards": the leader's whole list while it is chosen, and the candidates whose
    conditions can't be known (left out: never lead on a guess)."""
    known = set(rd.detachments) | set(rd.enhancements)
    targets = {d["id"]: d for d in dets} | {e["id"]: e for e in enhs}
    contexts: dict[str, tuple[list[dict], Index]] = {}
    for s in sheets:
        entry = s["entry"]
        assoc_nodes: list[dict] = []
        collect_associations(rd.idx, entry, assoc_nodes, 0)
        named = [i for i in referenced(assoc_nodes, known) if i in targets]
        if not named:
            continue
        home = rd.cs.defined_in[entry["id"]]
        if home not in contexts:
            cats = [rd.cs.nodes[c] for c in rd.cs.context(home)]
            contexts[home] = (cats, Index(cats))
        cats, idx = contexts[home]
        with contextlib.redirect_stderr(io.StringIO()):
            own = read_bodyguards(idx, cats, entry, entry["name"])
        for i in named:
            err = io.StringIO()
            with contextlib.redirect_stderr(err):
                with_ = read_bodyguards(idx, cats, entry, entry["name"], (frozenset({i}), known))
            unread = sorted(set(_UNREAD_CANDIDATE.findall(err.getvalue())))
            if with_ != own or unread:
                rec = {"leader": entry["name"], "bodyguards": with_}
                if unread:
                    rec["unread"] = unread
                targets[i].setdefault("attachments", []).append(rec)


def collect_associations(idx: Index, node: dict, out: list, depth: int) -> None:
    if node.get("associations"):
        out.append({"associations": node["associations"]})
    if depth < 3:
        for c in children(idx, node, "selectionEntries") + children(idx, node, "selectionEntryGroups"):
            if c.get("type") == "model" or "selectionEntries" in c or "entryLinks" in c:
                collect_associations(idx, c, out, depth + 1)


def carriers(rd: RosterData, stem: str, sheets: list[dict], category: str) -> list[dict]:
    """The offered datasheets that carry a category for this army: a category link, or a modifier adding it."""
    out = []
    for s in sheets:
        chain = [n for n in (s["link"], s["entry"]) if n is not None]
        has = any(l.get("targetId") == category for n in chain for l in n.get("categoryLinks", []))
        if not has:
            ctx = RosterContext(rd, stem, datasheet=s["entry"])
            has = any(m.get("type") in ("add", "set-primary") and m.get("field") == "category" and
                      m.get("value") == category and ctx.applies(m) is True for n in chain for m in modifiers_of(n))
        if has:
            out.append(s)
    return out


# M152 (D-154): the category limits whose caps depend on the army's other units (D-139 section 8's "unknown"), read as
# steps over counts of the army's units: BSData's comparisons and core's names for them.
COUNT_TESTS = {"atLeast": "at_least", "atMost": "at_most", "lessThan": "less_than", "greaterThan": "greater_than",
               "equalTo": "equal_to", "notEqualTo": "not_equal_to"}
ARMY_SCOPES = ("force", "roster")   # one army is one force of the roster


class ArmyContext(RosterContext):
    """M152 (D-154): RosterContext for a category limit's modifiers, where a count of a category's units in the army
    (force or roster scope, selections) becomes a term on the army: {"count": [the offered datasheets that carry the
    category], "<test>": n}. Anything else it doesn't know stays unknown (None)."""

    def __init__(self, rd: RosterData, primary: str, size: str, sheets: list[dict]):
        super().__init__(rd, primary, size)
        self.sheets = sheets
        self._names: dict[str, list[str]] = {}

    def names(self, category: str) -> list[str]:
        if category not in self._names:
            self._names[category] = sorted({s["entry"]["name"] for s in carriers(self.rd, self.primary, self.sheets,
                                                                                    category)})
        return self._names[category]

    def army_count(self, c: dict) -> bool:
        return (c.get("scope") in ARMY_SCOPES and c.get("field", "selections") == "selections"
                and c.get("childId") in self.rd.categories and not c.get("percentValue"))

    def condition(self, c: dict):
        v = super().condition(c)
        if v is not None or not self.army_count(c):
            return v
        kind, value = c.get("type"), float(c.get("value", 0) or 0)
        if kind in ("instanceOf", "notInstanceOf"):
            kind, value = ("atLeast" if kind == "instanceOf" else "lessThan"), 1.0
        if kind not in COUNT_TESTS or not value.is_integer():
            return None
        return {"count": self.names(c["childId"]), COUNT_TESTS[kind]: int(value)}


def cap_steps(ctx: ArmyContext, holder: dict, con: dict) -> list[dict] | None:
    """M152 (D-154): a constraint's value as steps over the army: {"set": its value}, then each of the holder's
    modifiers of it in order ({"set" | "increment" | "decrement": n}, with "if": a condition on the army's counts, and
    "per": {"count", "every", "times"} for a repeat), the ones known false left out; a negative value is no cap. None
    when a modifier can't be read so."""
    base = float(con.get("value", 0))
    if not base.is_integer():
        return None
    steps: list[dict] = [{"set": int(base)}]
    for m in modifiers_of(holder):
        if m.get("field") != con.get("id"):
            continue
        op, value = m.get("type"), float(m.get("value", 0) or 0)
        if op not in ("set", "increment", "decrement") or not value.is_integer():
            return None
        when = ctx.group(m.get("conditions", []), m.get("conditionGroups", []), "and")
        if when is None:
            return None
        if when is False:
            continue
        step: dict = {op: int(value)}
        if when is not True:
            step["if"] = when
        if m.get("repeats"):
            if len(m["repeats"]) != 1 or op == "set":
                return None
            r = m["repeats"][0]
            every, times = float(r.get("value", 1) or 0), float(r.get("repeats", 1) or 0)
            if not ctx.army_count(r) or every < 1 or not every.is_integer() or not times.is_integer():
                return None
            step["per"] = {"count": ctx.names(r["childId"]), "every": int(every), "times": int(times)}
            if r.get("roundUp"):
                step["per"]["round_up"] = True
        steps.append(step)
    return steps


def read_allies(rd: RosterData, stem: str, sheets: list[dict], dets: list[dict]) -> tuple[list[dict], list[dict]]:
    """M137 (D-139): the catalogues a faction catalogue imports datasheets from (D-137's via) with their counts, and the
    category limits in its catalogues that cover its datasheets (points or units, per battle size; with a detachment
    that changes them). A limit on one datasheet's own category is its unit limit (25.03, list_building), left out."""
    allies: dict[str, int] = {}
    for s in sheets:
        if s["via"]:
            allies[s["via"]] = allies.get(s["via"], 0) + 1
    det_ids = {d["id"]: d["name"] for d in dets}
    limits = []
    seen = set()
    for c in rd.cs.context(stem):
        node = rd.cs.nodes[c]
        holders = [(e, e) for e in node.get("categoryEntries", []) or []]
        for f in node.get("forceEntries", []) or []:
            if f.get("id") == ARMY_ROSTER:
                holders += [(l, rd.categories.get(l.get("targetId"), {})) for l in f.get("categoryLinks", [])]
        for holder, cat in holders:
            cid = cat.get("id")
            for con in holder.get("constraints", []) or []:
                if con.get("type") != "max" or con.get("scope") not in ("force", "roster") or (cid, con["id"]) in seen:
                    continue
                per = "points" if con.get("field") == PTS else ("units" if con.get("field") == "selections" else None)
                if per is None:
                    continue
                covered = carriers(rd, stem, sheets, cid)
                if not covered:
                    continue
                if len(covered) == 1 and covered[0]["entry"]["name"] == cat.get("name"):
                    continue
                seen.add((cid, con["id"]))
                values = {size: RosterContext(rd, stem, size).constraint_value(holder, con) for size in BATTLE_SIZES}
                rec = {"category": cat.get("name", "?"), "per": per}
                rec |= {size: (None if v is None else (None if v < 0 else int(v))) for size, v in values.items()}
                if any(v is None for v in values.values()):
                    rec["unknown"] = "a modifier's conditions depend on the army's other units (D-139)"
                variants = {}
                for did in referenced([holder], det_ids):
                    alt = {size: RosterContext(rd, stem, size, {did}).constraint_value(holder, con) for size in BATTLE_SIZES}
                    alt = {k: (None if v is None or v < 0 else int(v)) for k, v in alt.items()}
                    if alt != {k: rec[k] for k in BATTLE_SIZES}:
                        variants[det_ids[did]] = alt
                if variants:
                    rec["with_detachment"] = variants
                if "unknown" in rec and not variants and not referenced([holder], det_ids):
                    # M152 (D-154): a cap that depends on the army's other units, read where every condition is a
                    # count of a category's units in the army (or known now): the steps per battle size.
                    army = {size: ArmyContext(rd, stem, size, sheets) for size in BATTLE_SIZES}
                    steps = {size: cap_steps(ctx, holder, con) for size, ctx in army.items()}
                    if all(v is not None for v in steps.values()):
                        del rec["unknown"]
                        rec["conditional"] = steps
                if all(rec[k] is None for k in BATTLE_SIZES) and not variants and "unknown" not in rec \
                        and "conditional" not in rec:
                    continue   # no limit for this army
                rec["datasheets"] = sorted({s["entry"]["name"] for s in covered})
                rec["imported"] = sum(1 for s in covered if s["via"])
                limits.append(rec)
    return [{"catalogue": k, "datasheets": v} for k, v in allies.items()], limits


def roster_data(cs: CatalogueSet, run: dict) -> dict[str, dict]:
    """M137 (D-139): every faction catalogue's roster data, by file stem. M152 (D-154): with its ally rules (typed from
    Wahapedia) and, under "_links", what its links add to its datasheets (written on the catalogue's datasheets)."""
    rd = RosterData(cs)
    typed = typed_ally_rules(rd)
    written = {i: r["path"] for i, r in run["datasheets"].items() if r.get("path")}
    out = {}
    for stem in cs.faction_catalogues():
        sheets = offered_datasheets(cs, stem, written)
        dets = read_detachments(rd, stem)
        detachment_restrictions(rd, stem, dets, sheets)
        enhs = read_enhancements(rd, stem, dets)
        read_attachments(rd, stem, sheets, dets, enhs)
        allies, limits = read_allies(rd, stem, sheets, dets)
        warlord = read_warlord(rd, stem, sheets)
        links = {s["id"]: k for s in sheets if (k := link_keywords(rd, stem, s))}   # M152 (D-154)
        out[stem] = {"detachments": dets, "enhancements": enhs, "warlord": warlord,
                     "allies": allies, "category_limits": limits, **army_rules(cs.nodes[stem])}
        if allowed := ally_rules(rd, stem, sheets, warlord, links, typed):   # M152 (D-154)
            out[stem]["muster_rules"] = out[stem].get("muster_rules", []) + allowed
        out[stem]["_links"] = links   # convert_all writes them on the catalogue's datasheets, then drops the key
    return out


def entry_categories(rd: RosterData, node: dict | None) -> list[str]:
    """The category names a node's own category links name, in order."""
    out = []
    for l in (node or {}).get("categoryLinks", []) or []:
        n = l.get("name") or rd.categories.get(l.get("targetId", ""), {}).get("name", "")
        if n and n not in out:
            out.append(n)
    return out


def visible_link(rd: RosterData, stem: str, s: dict) -> dict | None:
    """M152 (D-154): the link a catalogue offers a datasheet through: its own, or for one imported from another
    catalogue (`via`) the one of that catalogue's root links to the entry that is not hidden for this army (Library -
    Titans links each Titan twice, an IMPERIUM link hidden for the Chaos catalogues and a CHAOS one for the others);
    None when not exactly one is."""
    if not s.get("via"):
        return s.get("link")
    links = [l for l in rd.cs.nodes[s["via"]].get("entryLinks", []) or [] if l.get("targetId") == s["id"]]
    if len(links) <= 1:
        return links[0] if links else None
    shown = [l for l in links if RosterContext(rd, stem).hidden([l]) is False]
    return shown[0] if len(shown) == 1 else None


def link_keywords(rd: RosterData, stem: str, s: dict) -> dict | None:
    """M144 (D-146), M152 (D-154): what the catalogue's link adds to a datasheet whose entry has no faction keyword (the
    Titans): its faction keywords, and its other keywords (IMPERIUM or CHAOS: Titanicus Traitoris's keyword swap, as
    BSData gives it) the entry lacks; a link's "Allies: ..." category and a category holding a limit (Titanic Support)
    are no keywords. Imported datasheets too (by their visible link: the allied Titans). None when it adds none."""
    own = entry_categories(rd, s["entry"])
    if any(n.startswith("Faction: ") for n in own):
        return None   # D-146: a datasheet with its own faction keyword keeps it (the Crucible daemons)
    link_ = visible_link(rd, stem, s)
    factions, keywords = [], []
    for n in entry_categories(rd, link_):
        if n in own or n.startswith("Allies: ") or n == s["entry"].get("name"):
            continue
        cat = next((c for c in rd.categories.values() if c.get("name") == n), {})
        if cat.get("constraints"):
            continue
        if n.startswith("Faction: "):
            factions.append(n.removeprefix("Faction: "))
        else:
            keywords.append(n)
    if not factions:
        return None
    return {"faction_keywords": factions, **({"keywords": keywords} if keywords else {})}


# M152 (D-154): the allies' muster rules BSData encodes no text for (only their caps), typed from Wahapedia's
# Abilities.csv by their exact sentence form: Titanic Support (000008534), Freeblades (000008461), Dreadblades
# (000008514), and Titanicus Traitoris (000008535), the keyword swap on the Titanicus army rules card.
ALLY_RULE_IDS = ("000008534", "000008461", "000008514")
KEYWORD_SWAP_ID = "000008535"
_ALLY_RULE = re.compile(
    r"If every model in your army has the (?P<every>[\w' ]+?) keyword, you can include (?P<what>.+?) in your army, "
    r"even if (?:it does|they do) not have the Faction keyword you selected in the Select Army Faction step\."
    r"(?P<rest>(?: None of these models can be your WARLORD, and they cannot be given Enhancements\.)?)")
_ALLY_OPTION = re.compile(r"(?:up to )?(?P<n>\d+|one|two|three) (?P<kw>[\w' ]+?) models?")
_KEYWORD_SWAP = re.compile(
    r"You can use the (?P<from>[\w' ]+?) datasheets in this document to represent (?P<to>[\w' ]+?) models if you "
    r"wish\. To do so, on those datasheets and on this Army Rules card, replace all instances of the (?P<a>[\w' ]+?) "
    r"keyword with (?P<b>[\w' ]+?), and replace all instances of the (?P<c>[\w' ]+?) Faction keyword with "
    r"(?P<d>[\w' ]+?)\. For the purposes of points values, use those published for the equivalent (?P=from) models\.")
NUMBER_WORDS = {"one": 1, "two": 2, "three": 3}


def ally_rule_text(text: str) -> str:
    """A Wahapedia text as the sentence forms read it: no markup, plain spaces and apostrophes."""
    return re.sub(r"\s+", " ", strip_html(text).replace("\u2019", "'").replace("\u00a0", " ")).strip()


def type_ally_rule(row: dict, known: dict[str, str], factions: set[str]) -> dict | None:
    """M152 (D-154): one ally rule's typed record from its Wahapedia row, or None when its text is not the form read:
    the keyword every model must have, the allied faction keyword, the options ("either A or B": the models of one
    of them, each with its keywords and how many), and "None of these models can be your WARLORD, and they cannot be
    given Enhancements"."""
    m = _ALLY_RULE.fullmatch(ally_rule_text(row.get("description", "")))
    if not m:
        return None
    every = split_keywords(m.group("every"), known)
    what = m.group("what").removeprefix("either ")
    parts = re.split(r" or ", what)
    options, faction = [], None
    for part in parts:
        o = _ALLY_OPTION.fullmatch(part)
        kws = split_keywords(o.group("kw"), known) if o else None
        if not kws:
            return None
        named = [k for k in kws if k in factions]
        if len(named) > 1 or (named and faction not in (None, named[0])):
            return None
        faction = named[0] if named else faction
        n = o.group("n")
        options.append({"keywords": [k for k in kws if k not in factions],
                        "models": int(n) if n.isdigit() else NUMBER_WORDS[n]})
    if not every or len(every) != 1 or faction is None:
        return None
    allies = {"faction": faction, "every_model": every[0], "options": options}
    if m.group("rest"):
        allies |= {"not_warlord": True, "no_enhancements": True}
    return {"rule": row["name"], "source": f"wahapedia:{row['id']}", "hash": fnv1a64(row.get("description", "")),
            "allies": allies}


def swap_ally_rule(rule: dict, row: dict, known: dict[str, str]) -> dict | None:
    """M152 (D-154): Titanicus Traitoris (000008535): "on this Army Rules card, replace all instances of the IMPERIUM
    keyword with CHAOS, and ... the ADEPTUS TITANICUS Faction keyword with TITANICUS TRAITORIS" (the card: its
    faction's rules, Titanic Support among them). The swapped rule, or None when the text is not that form."""
    m = _KEYWORD_SWAP.fullmatch(ally_rule_text(row.get("description", "")))
    if not m:
        return None
    swap = {}
    for a, b in (("a", "b"), ("c", "d")):
        ka, kb = split_keywords(m.group(a), known), split_keywords(m.group(b), known)
        if not ka or not kb or len(ka) != 1 or len(kb) != 1:
            return None
        swap[ka[0]] = kb[0]
    allies = dict(rule["allies"])
    allies["faction"] = swap.get(allies["faction"], allies["faction"])
    allies["every_model"] = swap.get(allies["every_model"], allies["every_model"])
    allies["options"] = [{**o, "keywords": [swap.get(k, k) for k in o["keywords"]]} for o in allies["options"]]
    return {**rule, "allies": allies,
            "swap": {"rule": row["name"], "source": f"wahapedia:{row['id']}", "hash": fnv1a64(row.get("description", ""))}}


def typed_ally_rules(rd: RosterData, folder: Path = WAHAPEDIA) -> list[dict]:
    """M152 (D-154): the ally rules from Wahapedia's Abilities.csv, each typed, and each rule of the swap's faction
    swapped too (Titanic Support for TITANICUS TRAITORIS). An ally rule whose text is not the form read is reported."""
    if not (folder / "Abilities.csv").exists():
        return []
    rows = {r["id"]: r for r in wahapedia_rows("Abilities.csv", folder)}
    known = {keyword_key(c["name"].removeprefix("Faction: ")): c["name"].removeprefix("Faction: ")
             for c in rd.categories.values() if c.get("name")}
    factions = {c["name"].removeprefix("Faction: ") for c in rd.categories.values()
                if (c.get("name") or "").startswith("Faction: ")}
    out = []
    swap_row = rows.get(KEYWORD_SWAP_ID)
    for rid in ALLY_RULE_IDS:
        row = rows.get(rid)
        rule = type_ally_rule(row, known, factions) if row else None
        if rule is None:
            print(f"warning: Wahapedia ability {rid}: not the ally rule form read (D-154); not typed", file=sys.stderr)
            continue
        out.append(rule)
        if swap_row is not None and swap_row.get("faction_id") == row.get("faction_id"):
            swapped = swap_ally_rule(rule, swap_row, known)
            if swapped is None:
                print(f"warning: Wahapedia ability {KEYWORD_SWAP_ID}: not the keyword swap form read (D-154)",
                      file=sys.stderr)
            else:
                out.append(swapped)
    return out


def ally_rules(rd: RosterData, stem: str, sheets: list[dict], warlord: list[dict], links: dict, typed: list[dict]
               ) -> list[dict]:
    """M152 (D-154): the ally rules of a faction catalogue: each typed rule whose allied faction keyword is that of a
    datasheet it offers through another catalogue (its entry's or its visible link's, `links`), and not one of its own
    army factions (the faction keywords of the CHARACTER datasheets it offers that may be the Warlord, as D-140 derives
    them: an Imperial Knights army's knights are no allies)."""
    cannot = {w["datasheet"] for w in warlord if w["rule"] == "cannot"}
    own, allied = set(), set()
    for s in sheets:
        cats = entry_categories(rd, s["entry"])
        fk = [n.removeprefix("Faction: ") for n in cats if n.startswith("Faction: ")]
        fk += links.get(s["id"], {}).get("faction_keywords", [])
        if "Character" in cats and s["entry"]["name"] not in cannot:
            own.update(fk)
        if s.get("via"):
            allied.update(fk)
    allied -= own
    return [r for r in typed if r["allies"]["faction"] in allied]


# M144 (D-146): Towering Example, exactly as both Titanicus catalogues write it (the keyword captured).
_TOWERING_EXAMPLE = re.compile(
    r"When mustering your army, if your Army Faction is \*\*\^\^(?P<k>[^^*]+)\^\^\*\*, ignore the Select Detachment "
    r"Rules step\. In the Select Warlord step, select one \*\*\^\^(?P=k)\^\^\*\* model from your army to be your "
    r"\*\*\^\^Warlord\^\^\*\*, even though that model does not have the \*\*\^\^Character\^\^\*\* keyword\. Your "
    r"army has the Take and Hold force disposition\.")


def army_rules(node: dict) -> dict:
    """M144 (D-146): a faction catalogue's own rules, for display ("army_rules", written only when it has some), and the
    one that changes mustering typed ("muster_rules"): Towering Example in its exact sentence form; any other text
    stays display only (never guessed)."""
    rules = [{"name": r.get("name", ""), "id": r.get("id", ""), "text": r.get("description", "")}
             for r in node.get("rules", []) or []]
    out: dict = {}
    if rules:
        out["army_rules"] = rules
    muster = []
    for r in rules:
        if m := _TOWERING_EXAMPLE.fullmatch(r["text"].strip()):
            muster.append({"rule": r["name"], "army_faction": m.group("k"), "no_detachments": True,
                           "warlord_without_character": True, "disposition": "take_and_hold"})
    if muster:
        out["muster_rules"] = muster
    return out


# M137 (D-139): the roster data's cross-check against docs/gdmissions/ and docs/wahapedia/ (read only, never copied).
GDMISSIONS = ROOT / "docs" / "gdmissions"
DISPOSITION_NAMES = {"take and hold": "take_and_hold", "purge the foe": "purge_the_foe",
                     "reconnaissance": "reconnaissance", "priority assets": "priority_assets", "disruption": "disruption"}
_CAPACITY_NUMBER = re.compile(r"transport capacity of (\d+)", re.IGNORECASE)
_WARLORD_TEXT = re.compile(r"(must|cannot|can't)\s+be\s+(?:selected as\s+)?your\s+warlord", re.IGNORECASE)


def wahapedia_rows(name: str, folder: Path = WAHAPEDIA) -> list[dict]:
    text = (folder / name).read_text(encoding="utf-8-sig")
    lines = text.split("\n")
    head = lines[0].split("|")
    out = []
    for line in lines[1:]:
        if line.strip():
            out.append(dict(zip(head, line.split("|"))))
    return out


def strip_html(text: str) -> str:
    return re.sub(r"<[^>]+>", "", text or "")


def dispositions_of(text: str, sep: str) -> list[str]:
    return sorted(DISPOSITION_NAMES[t.strip().lower()] for t in text.split(sep) if t.strip())


def gdmissions_detachments(folder: Path = GDMISSIONS) -> dict[str, list[dict]]:
    """The site's DP table (docs/gdmissions/detachments.md), by detachment name key."""
    out: dict[str, list[dict]] = {}
    section = ""
    for line in (folder / "detachments.md").read_text(encoding="utf-8").splitlines():
        if line.startswith("### "):
            section = line[4:].strip()
        cells = [c.strip() for c in line.strip().strip("|").split("|")] if line.startswith("|") else []
        if len(cells) == 3 and cells[2].isdigit():
            name = re.sub(r"\\x([0-9a-fA-F]{2})", lambda m: chr(int(m.group(1), 16)), cells[0])   # the scrape's escapes
            out.setdefault(name_key(name), []).append(
                {"faction": section, "dp": int(cells[2]), "dispositions": dispositions_of(cells[1], "/")})
    return out


def unique_by_id(roster: dict, key: str) -> list[dict]:
    seen: dict[str, dict] = {}
    for stem in sorted(roster):
        for rec in roster[stem][key]:
            row = seen.setdefault(rec["id"], {**rec, "catalogues": []})
            row["catalogues"].append(stem)
            if key == "enhancements":   # one entry, offered for a different detachment in another catalogue
                row["detachments"] = row["detachments"] + [d for d in rec["detachments"] if d not in row["detachments"]]
    return list(seen.values())


def costed_enhancements(cs: CatalogueSet) -> dict:
    """BSData's entries with the Enhancements cost, in every catalogue (the plan's 791), and the entry links that carry
    it themselves (each read as an enhancement of its own)."""
    entries: set[str] = set()
    links: set[str] = set()

    def walk(node: dict) -> None:
        for k in ("sharedSelectionEntries", "selectionEntries", "sharedSelectionEntryGroups", "selectionEntryGroups",
                  "entryLinks"):
            for c in node.get(k, []) or []:
                if cost_of(c, ENHANCEMENT_COST):
                    (links if "targetId" in c else entries).add(c["id"])
                walk(c)
    for node in cs.nodes.values():
        walk(node)
    return {"entries": len(entries), "links": len(links)}


def detachment_crosscheck(roster: dict, gdm: dict, folder: Path) -> dict:
    wah: dict[str, list[dict]] = {}
    for row in wahapedia_rows("Detachments.csv", folder):
        if row.get("dp", "").strip():
            wah.setdefault(name_key(row["name"]), []).append(
                {"id": row["id"], "name": row["name"], "dp": int(row["dp"]),
                 "dispositions": dispositions_of(row["force_disposition"], ",")})
    dets = unique_by_id(roster, "detachments")
    rows, agree = [], 0
    matched_wah: set[str] = set()
    for d in sorted(dets, key=lambda x: (x["catalogues"][0], x["name"])):
        ours = {"dp": d["dp"], "dispositions": sorted(d["dispositions"])}
        g = gdm.get(name_key(d["name"]), [])
        w = wah.get(name_key(d["name"]), [])
        matched_wah |= {x["id"] for x in w}
        g_ok = any(x["dp"] == ours["dp"] and x["dispositions"] == ours["dispositions"] for x in g)
        w_ok = any(x["dp"] == ours["dp"] and x["dispositions"] == ours["dispositions"] for x in w)
        if g_ok and w_ok:
            agree += 1
            continue
        rows.append({"name": d["name"], "catalogue": d["catalogues"][0], "ours": ours,
                     "gdmissions": [{"dp": x["dp"], "dispositions": x["dispositions"]} for x in g] or None,
                     "wahapedia": [{"dp": x["dp"], "dispositions": x["dispositions"]} for x in w] or None})
    wah_only = sorted(x["name"] for lst in wah.values() for x in lst if x["id"] not in matched_wah)
    chapter = []
    by_id = {r["id"]: r for r in wahapedia_rows("Detachments.csv", folder)}
    for row in wahapedia_rows("Detachments_chapter_dp.csv", folder):
        det = by_id.get(row["detachment_id"], {})
        stem = next((s for s in roster if s.split(" - ")[-1] == row["keyword"]), None)   # the chapter's catalogue
        ours = next((x for x in roster.get(stem, {}).get("detachments", [])
                     if name_key(x["name"]) == name_key(det.get("name", ""))), None)
        chapter.append({"detachment": det.get("name"), "chapter": row["keyword"], "wahapedia_dp": int(row["dp"]),
                        "catalogue": stem, "ours": (ours or {}).get("dp")})
    return {"read": len(dets), "agree": agree, "differences": rows, "wahapedia_only": wah_only,
            "wahapedia": sum(len(v) for v in wah.values()), "chapter_overrides": chapter}


def enhancement_key(name: str) -> str:
    """A name key without the labels the two sources add to some names: "(Aura)", "(Upgrade)", "(one per army)"."""
    return name_key(re.sub(r"\((?:aura|upgrade|one per army)\)", "", name, flags=re.IGNORECASE))


def enhancement_pairs(roster: dict, folder: Path) -> dict:
    """M137 (D-139): our enhancements matched to Wahapedia's (its detachments with DP): by name in the same
    detachment, then by a close name ("Incandeum", "Incandaeum"). M152 (D-154): factored out for the bearers' cross-check.
    {"enhs": ours, "wah": Wahapedia's rows, "pairs": [(row, ours, detachment, close)], "unmatched": [(row, detachment,
    its detachment is ours)]}."""
    dets = {r["id"]: r for r in wahapedia_rows("Detachments.csv", folder) if r.get("dp", "").strip()}
    wah = [r for r in wahapedia_rows("Enhancements.csv", folder) if r.get("detachment_id") in dets]
    enhs = unique_by_id(roster, "enhancements")
    ours_by = {}
    for e in enhs:
        for d in e["detachments"]:
            ours_by.setdefault((enhancement_key(e["name"]), name_key(d)), e)
    our_det_keys = {name_key(d["name"]) for s in roster.values() for d in s["detachments"]}
    matched: set[str] = set()
    pairs, unmatched, missing = [], [], []
    for w in wah:
        det = dets[w["detachment_id"]]["name"]
        e = ours_by.get((enhancement_key(w["name"]), name_key(det)))
        if e is None:
            unmatched.append(w)
            continue
        matched.add(e["id"])
        pairs.append((w, e, det, False))
    for w in unmatched:   # then a close name in the same detachment (a spelling: "Incandeum", "Incandaeum")
        det = dets[w["detachment_id"]]["name"]
        key = enhancement_key(w["name"]).removeprefix("the")
        best = max(((difflib.SequenceMatcher(None, key, enhancement_key(e["name"]).removeprefix("the")).ratio(), e)
                    for e in enhs if e["id"] not in matched and name_key(det) in map(name_key, e["detachments"])),
                   key=lambda x: x[0], default=(0.0, None))
        e = best[1]
        if e is None or (best[0] < 0.75 and key not in enhancement_key(e["name"])):
            missing.append((w, det, name_key(det) in our_det_keys))
            continue
        matched.add(e["id"])
        pairs.append((w, e, det, True))
    return {"enhs": enhs, "wah": wah, "pairs": pairs, "unmatched": missing, "matched": matched}


def enhancement_crosscheck(roster: dict, folder: Path) -> dict:
    found = enhancement_pairs(roster, folder)
    enhs, wah, matched = found["enhs"], found["wah"], found["matched"]
    points_diff, upgrade_diff, missing_det, missing_enh, names_differ = [], [], [], [], []

    def compare(w: dict, e: dict, det: str) -> None:
        cost = int(w["cost"]) if w["cost"].strip().isdigit() else None
        if cost != e["points"]:
            points_diff.append({"name": e["name"], "detachment": det, "ours": e["points"], "wahapedia": cost})
        if (w["upgrade"].strip().lower() == "true") != bool(e.get("upgrade")):
            upgrade_diff.append({"name": e["name"], "detachment": det, "ours": bool(e.get("upgrade")),
                                 "wahapedia": w["upgrade"].strip().lower() == "true"})
    for w, e, det, close in found["pairs"]:
        if close:
            names_differ.append({"wahapedia": w["name"], "ours": e["name"], "detachment": det})
        compare(w, e, det)
    for w, det, ours in found["unmatched"]:
        (missing_enh if ours else missing_det).append(f"{w['name']} ({det})")
    ours_only = sorted(f"{e['name']} ({', '.join(e['detachments'])})" for e in enhs if e["id"] not in matched)
    return {"read": len(enhs), "uncosted": sum(1 for e in enhs if e.get("uncosted")),
            "upgrade": sum(1 for e in enhs if e.get("upgrade")), "wahapedia": len(wah), "matched": len(matched),
            "names_differ": names_differ, "points_differ": points_diff, "upgrade_differs": upgrade_diff,
            "wahapedia_only_detachment_absent": sorted(missing_det), "wahapedia_only": sorted(missing_enh),
            "ours_only": ours_only}


# M152 (D-154): the enhancements' bearers against Wahapedia's "X only" line (the first sentence of its text).
_ONLY_LINE = re.compile(r"(?P<who>[^.]+?) only(?: \((?P<ex>excluding [^)]*)\))?\.")


def wahapedia_bearer(description: str, known: dict[str, str]) -> tuple[str | None, dict | None]:
    """M152 (D-154): an enhancement's Wahapedia "X only" line and the bearer expression it reads as (the catalogue
    file's form: keywords; " or " alternatives; "(excluding A and B models)"), or (line, None) when the line says more
    (wargear, an ability, "A/B") and (None, None) when there is no such line."""
    text = ally_rule_text(description).replace("\u2011", "-")
    m = _ONLY_LINE.match(text)
    if not m:
        return None, None
    line, who, ex = m.group(0), m.group("who"), m.group("ex")
    if inner := re.fullmatch(r"(.*?) \((excluding [^)]*)\)", who):
        who, ex = inner.group(1), inner.group(2)
    who = re.sub(r"\s+(?:models?|units?)$", "", who.strip(), flags=re.IGNORECASE)

    def words(text_: str) -> list[str] | None:   # a phrase's keywords; a plural ("Monsters") as its singular
        kws = split_keywords(text_, known)
        if kws is None and text_.lower().endswith("s"):
            kws = split_keywords(text_[:-1], known)
        return kws or None

    def conj(kws: list[str]) -> dict:
        return {"keyword": kws[0]} if len(kws) == 1 else {"all": [{"keyword": k} for k in kws]}

    def phrase(text_: str) -> list[dict] | None:
        """A phrase's alternatives: "A/B" is A or B, with the words a multi-keyword end shares ("Adeptus Custodes
        Infantry/Mounted" is ADEPTUS CUSTODES with INFANTRY or MOUNTED; "INFANTRY/MOUNTED THOUSAND SONS PSYKER" the
        other way round)."""
        parts = [words(p.strip()) for p in text_.split("/")]
        if any(p is None for p in parts):
            return None
        if len(parts) > 1 and len(parts[0]) > 1 and all(len(p) == 1 for p in parts[1:]):
            return [conj(parts[0])] + [conj(parts[0][:-1] + p) for p in parts[1:]]
        if len(parts) > 1 and len(parts[-1]) > 1 and all(len(p) == 1 for p in parts[:-1]):
            return [conj(p + parts[-1][1:]) for p in parts[:-1]] + [conj(parts[-1])]
        return [conj(p) for p in parts]
    alts = []
    for a in re.split(r",\s*|\s+or\s+", who):
        got = phrase(a)
        if got is None:
            return line, None
        alts += got
    if not alts:
        return line, None
    expr = alts[0] if len(alts) == 1 else {"any": alts}
    if ex:
        terms = []
        for i in re.split(r",\s*|\s+and\s+|\s+or\s+", ex.removeprefix("excluding ")):
            i = re.sub(r"\s+(?:models?|units?)$", "", i.strip(), flags=re.IGNORECASE)
            got = phrase(i) if i else []
            if got is None:
                return line, None
            terms += got
        if not terms:
            return line, None
        expr = {"all": [expr, {"not": terms[0] if len(terms) == 1 else {"any": terms}}]}
    return line, expr


def bearer_allows_facts(expr: dict, facts: dict) -> bool:
    """A bearer expression on a datasheet's facts (core's bearer_allows, for the cross-check): keywords and faction
    keywords with its name (app 02.01.01), the datasheet, any of its model types."""
    if "keyword" in expr:
        return keyword_key(expr["keyword"]) in facts["keywords"]
    if "datasheet" in expr:
        return expr["datasheet"] == facts["name"]
    if "model" in expr:
        return expr["model"] in facts["models"]
    if "all" in expr:
        return all(bearer_allows_facts(x, facts) for x in expr["all"])
    if "any" in expr:
        return any(bearer_allows_facts(x, facts) for x in expr["any"])
    return not bearer_allows_facts(expr["not"], facts)


def bearer_crosscheck(roster: dict, root: Path, folder: Path) -> dict:
    """M152 (D-154): each enhancement's bearer (BSData's, or a correction's) against Wahapedia's "X only" line, compared
    by what each allows among the datasheets its catalogues offer (CHARACTER units without EPIC HERO, every unit for an
    Upgrade: 25.04): the differences, the lines not read, and the Wahapedia-only enhancements' lines (BSData ties them
    to a datasheet or a selection, D-139)."""
    found = enhancement_pairs(roster, folder)
    facts_of: dict[str, dict] = {}

    def facts(path: str) -> dict:
        if path not in facts_of:
            d = json.loads((root / path).read_text(encoding="utf-8"))
            kws = {keyword_key(k) for k in d.get("keywords", []) + d.get("faction_keywords", []) + [d["name"]]}
            facts_of[path] = {"name": d["name"], "keywords": kws, "models": {m["name"] for m in d.get("model_types", [])}}
        return facts_of[path]
    known: dict[str, str] = {}
    offered: dict[str, list[str]] = {}
    counts: dict[str, dict[str, int]] = {}
    for stem in roster:   # the catalogue files convert_all wrote: each datasheet with what its link adds
        listing = json.loads((root / "data" / "catalogues" / f"{slug(stem)}.json").read_text(encoding="utf-8"))
        offered[stem] = []
        for item in listing["datasheets"]:
            if not item.get("path"):
                continue
            f = facts(item["path"])
            key = f"{item['path']}|{stem}"
            extra = item.get("faction_keywords", []) + item.get("keywords", [])
            facts_of[key] = {**f, "keywords": f["keywords"] | {keyword_key(k) for k in extra}}
            offered[stem].append(key)
            d = json.loads((root / item["path"]).read_text(encoding="utf-8"))
            for k in d.get("keywords", []) + d.get("faction_keywords", []) + [d["name"]] + extra:
                known.setdefault(keyword_key(k), k)
            if not item.get("via") and keyword_key("Character") in facts_of[key]["keywords"]:
                for k in d.get("faction_keywords", []) + item.get("faction_keywords", []):
                    counts.setdefault(stem, {}).setdefault(keyword_key(k), 0)
                    counts[stem][keyword_key(k)] += 1
    # The army's own datasheets: those with the faction keyword the most of the catalogue's own CHARACTER datasheets
    # have (core's first army faction keyword, D-140); BSData's bearers leave it out (allied units take none).
    army = {stem: max(sorted(c), key=lambda k: c[k]) for stem, c in counts.items()}
    corrected = {c["id"] for c in json.loads(CORRECTIONS.read_text(encoding="utf-8"))["corrections"]
                 if c["kind"] == "enhancement_bearer"}
    compared, agree, differ, unread, nobearer = 0, 0, [], [], []
    for w, e, det, _close in found["pairs"]:
        line, theirs = wahapedia_bearer(w.get("description", ""), known)
        ours = e.get("bearer")
        row = {"name": e["name"], "id": e["id"], "detachment": det, "wahapedia": line, "ours": bearer_text(ours),
               "corrected": e["id"] in corrected}
        if line is None:
            if ours is not None:
                nobearer.append(row)
            continue
        if theirs is None:
            unread.append(row)
            continue
        compared += 1
        only_ours, only_theirs = set(), set()
        for stem in e["catalogues"]:
            for path in offered.get(stem, []):
                f = facts(path)
                kw = f["keywords"]
                if army.get(stem) not in kw or keyword_key("Epic Hero") in kw or (not e.get("upgrade") and keyword_key("Character") not in kw):
                    continue
                a = ours is None or bearer_allows_facts(ours, f)
                b = bearer_allows_facts(theirs, f)
                if a and not b:
                    only_ours.add(f["name"])
                elif b and not a:
                    only_theirs.add(f["name"])
        if only_ours or only_theirs:
            differ.append({**row, "only_ours": sorted(only_ours), "only_wahapedia": sorted(only_theirs)})
        else:
            agree += 1
    wah_only = []
    for w, det, ours_det in found["unmatched"]:
        if ours_det:
            line, _ = wahapedia_bearer(w.get("description", ""), known)
            wah_only.append({"name": w["name"], "detachment": det, "wahapedia": line})
    return {"compared": compared, "agree": agree, "differ": differ, "not_read": unread,
            "no_line": nobearer, "wahapedia_only": sorted(wah_only, key=lambda x: (x["name"], x["detachment"])),
            "corrected": len(corrected), "without_bearer": sum(1 for x in found["enhs"] if "bearer" not in x)}


def pairing_crosscheck(roster: dict, folder: Path) -> dict:
    dets = {r["id"] for r in wahapedia_rows("Detachments.csv", folder) if r.get("dp", "").strip()}
    enhs = unique_by_id(roster, "enhancements")
    by_name = {enhancement_key(e["name"]): e for e in enhs}
    rows = []
    for w in wahapedia_rows("Enhancements.csv", folder):
        if w.get("detachment_id") not in dets or not (w.get("support_leader") or "").strip():
            continue
        named = sorted({strip_html(a) for a in re.findall(r'<a class="kwbOne"[^>]*>(.*?)</a>', w["support_leader"])})
        e = by_name.get(enhancement_key(w["name"]))
        ours = sorted({b for a in (e or {}).get("attachments", []) for b in a["bodyguards"]})
        lost = [n for n in named if name_key(n) not in {name_key(b) for b in ours}]
        rows.append({"enhancement": w["name"], "wahapedia": named, "ours": ours, "agrees": e is not None and not lost})
    dets_with = [{"detachment": d["name"], "leaders": len(d["attachments"]),
                  "unread": sum(1 for a in d["attachments"] if a.get("unread"))}
                 for d in unique_by_id(roster, "detachments") if d.get("attachments")]
    return {"enhancements": rows, "enhancement_pairings": sum(len(e.get("attachments", [])) for e in enhs),
            "detachments": dets_with}


def transport_crosscheck(run: dict, root: Path, folder: Path) -> dict:
    sources = {r["id"]: r["name"] for r in wahapedia_rows("Source.csv", folder)}
    wah = {}
    for row in wahapedia_rows("Datasheets.csv", folder):
        if strip_html(row.get("transport", "")).strip() and "Legends" not in sources.get(row.get("source_id"), ""):
            m = _CAPACITY_NUMBER.search(strip_html(row["transport"]))
            w = wah.setdefault(name_key(row["name"]), {"name": row["name"], "capacities": [], "rows": 0})
            w["rows"] += 1
            if m and int(m.group(1)) not in w["capacities"]:
                w["capacities"].append(int(m.group(1)))
    ours = []
    for rec in sorted(run["datasheets"].values(), key=lambda r: r["path"] or ""):
        if not rec["path"]:
            continue
        data = json.loads((root / rec["path"]).read_text(encoding="utf-8"))
        if "transport" in data or "transport_text" in data:
            block = data.get("transport")
            m = _CAPACITY_NUMBER.search(data.get("transport_text", ""))
            ours.append({"name": rec["name"], "path": rec["path"], "block": block is not None,
                         "capacity": block["capacity"] if block else (int(m.group(1)) if m else None)})
    rows = []
    for o in ours:
        w = wah.get(name_key(o["name"]))
        o["wahapedia"] = sorted(w["capacities"]) if w else None
        o["agrees"] = w is not None and (o["capacity"] in w["capacities"] or (not w["capacities"] and
                                                                              o["capacity"] is None))
        rows.append(o)
    ours_keys = {name_key(o["name"]) for o in ours}
    return {"read": len(ours), "blocks": sum(1 for o in ours if o["block"]),
            "wahapedia": sum(w["rows"] for w in wah.values()), "wahapedia_names": len(wah),
            "names": len(ours_keys),
            "datasheets": rows, "wahapedia_only": sorted(v["name"] for k, v in wah.items() if k not in ours_keys)}


def warlord_crosscheck(roster: dict, run: dict, folder: Path) -> dict:
    """Per datasheet: must if a catalogue says so; cannot if every faction catalogue that offers it says so (a hidden
    Warlord entry in some catalogues only is an ally's, counted apart)."""
    sheets = {r["id"]: r for r in wahapedia_rows("Datasheets.csv", folder)}
    sources = {r["id"]: r["name"] for r in wahapedia_rows("Source.csv", folder)}
    wah: dict[str, tuple[str, str]] = {}
    for a in wahapedia_rows("Datasheets_abilities.csv", folder):
        m = _WARLORD_TEXT.search(strip_html(a.get("description", "")))
        sheet = sheets.get(a["datasheet_id"])
        if m and sheet and "Legends" not in sources.get(sheet.get("source_id"), ""):
            wah[name_key(sheet["name"])] = (sheet["name"], "must" if m.group(1).lower() == "must" else "cannot")
    path_of = {i: r["path"] for i, r in run["datasheets"].items() if r.get("path")}
    offered: dict[str, set[str]] = {}
    for stem in roster:
        for o in run["offers"].get(stem, []):
            if o["id"] in path_of:
                offered.setdefault(path_of[o["id"]], set()).add(stem)
    rules: dict[str, dict[str, dict]] = {}
    for stem in sorted(roster):
        for w in roster[stem]["warlord"]:
            rules.setdefault(w["path"], {})[stem] = w
    ours: dict[str, dict] = {}
    allies_only = 0
    for path, by_stem in rules.items():
        must = next((w for w in by_stem.values() if w["rule"] == "must"), None)
        if must is not None:
            ours[path] = must
        elif set(by_stem) >= offered.get(path, set()):
            ours[path] = next(iter(by_stem.values()))
        else:
            allies_only += 1
    by_key = {name_key(w["datasheet"]): w for w in ours.values()}
    rows = []
    for k, (name, rule) in sorted(wah.items()):
        o = by_key.get(k)
        rows.append({"datasheet": o["datasheet"] if o else name, "wahapedia": rule, "ours": o["rule"] if o else None,
                     "why": o["why"] if o else None})
    extra = sorted((w["datasheet"], w["rule"], w["why"]) for k, w in by_key.items() if k not in wah)
    return {"must": sum(1 for w in ours.values() if w["rule"] == "must"),
            "cannot": sum(1 for w in ours.values() if w["rule"] == "cannot"),
            "unknown": sum(1 for w in ours.values() if w["rule"] not in ("must", "cannot")),
            "allies_only": allies_only,
            "wahapedia": rows, "ours_only": [{"datasheet": d, "rule": r, "why": y} for d, r, y in extra]}


def roster_report(cs: CatalogueSet, run: dict, sha: str, root: Path = ROOT, folder: Path = WAHAPEDIA,
                  gdm_folder: Path = GDMISSIONS) -> tuple[dict, str]:
    """M137 (D-139): docs/dev/coverage/roster_data.json and .md."""
    roster = run["roster"]
    report = {
        "kind": "vibehammer-roster-data-report", "commit": sha,
        "catalogues": [{"catalogue": stem, "detachments": len(r["detachments"]), "enhancements": len(r["enhancements"]),
                        "warlord_must": sum(1 for w in r["warlord"] if w["rule"] == "must"),
                        "warlord_cannot": sum(1 for w in r["warlord"] if w["rule"] == "cannot"),
                        "allies": len(r["allies"]), "category_limits": len(r["category_limits"])}
                       for stem, r in sorted(roster.items())],
        "detachments": detachment_crosscheck(roster, gdmissions_detachments(gdm_folder), folder),
        "enhancements": {"costed_in_bsdata": costed_enhancements(cs), **enhancement_crosscheck(roster, folder)},
        "bearers": bearer_crosscheck(roster, root, folder),
        "pairings": pairing_crosscheck(roster, folder),
        "transports": transport_crosscheck(run, root, folder),
        "warlord": warlord_crosscheck(roster, run, folder),
        "allies": [{"catalogue": stem, "allies": r["allies"], "category_limits": [
            {k: (True if k == "conditional" else v) for k, v in c.items() if k != "datasheets"}
            for c in r["category_limits"]]}
            for stem, r in sorted(roster.items())],
        "corrections": cs.corrections.report("enhancement_points", "enhancement_upgrade", "enhancement_bearer",
                                             "add_enhancements")   # M185 (D-211)
        if getattr(cs, "corrections", None) else [],
    }
    return report, roster_markdown(report)


def bearer_text(expr: dict | None) -> str:
    if expr is None:
        return "any"
    if "keyword" in expr:
        return expr["keyword"].upper()
    if "datasheet" in expr:
        return f"datasheet {expr['datasheet']}"
    if "model" in expr:
        return f"model {expr['model']}"
    if "not" in expr:
        return f"not {bearer_text(expr['not'])}"
    joint = " and " if "all" in expr else " or "
    return "(" + joint.join(bearer_text(x) for x in expr.get("all", expr.get("any", []))) + ")"


def bearers_markdown(b: dict | None) -> list[str]:
    """M152 (D-154): the bearers' cross-check section."""
    if not b:
        return []
    out = ["", "## Enhancement bearers (25.04; M152, D-154)", "",
           f"Every enhancement has a bearer condition: BSData's, or for {b['corrected']} one corrected from Wahapedia's "
           "\"X only\" line (`tools/bsdata_corrections.json`, kind `enhancement_bearer`); "
           f"{b['without_bearer']} have none. Each matched enhancement's bearer against its Wahapedia line, compared by "
           "what each allows among its catalogues' datasheets with the army's faction keyword (the one most of the "
           "catalogue's own CHARACTER datasheets have; BSData's bearers leave it out), CHARACTER units without EPIC "
           f"HERO (every unit for an Upgrade): {b['compared']} compared, {b['agree']} agree, {len(b['differ'])} differ "
           f"(below), {len(b['not_read'])} Wahapedia lines not read (wargear, an ability, a name that is no keyword), "
           f"{len(b['no_line'])} without an \"X only\" line. BSData's bearers are not changed for these: a "
           "difference is often the detachment's own restriction (a chapter, a Legion) that Wahapedia states elsewhere.",
           "", "| Enhancement | Detachment | Wahapedia | Ours | Ours only | Wahapedia only |", "|---|---|---|---|---|---|"]
    for x in b["differ"]:
        def names(v: list[str]) -> str:
            return ", ".join(v[:6]) + (f" (+{len(v) - 6})" if len(v) > 6 else "") or "-"
        out.append(f"| {md_cell(x['name'])} | {md_cell(x['detachment'])} | {md_cell(x['wahapedia'])} | "
                   f"{md_cell(x['ours'])} | {md_cell(names(x['only_ours']))} | "
                   f"{md_cell(names(x['only_wahapedia']))} |")
    out += ["", f"Wahapedia lines not read ({len(b['not_read'])}):", ""]
    out += [f"- {x['name']} ({x['detachment']}): \"{x['wahapedia']}\"; ours {x['ours']}"
            for x in b["not_read"]] or ["None."]
    out += ["", f"No \"X only\" line ({len(b['no_line'])}):", ""]
    out += [f"- {x['name']} ({x['detachment']}): ours {x['ours']}" for x in b["no_line"]] or ["None."]
    out += ["", f"The Wahapedia-only enhancements of a detachment we read ({len(b['wahapedia_only'])}; BSData ties "
            "them to a datasheet or a selection, above), with their lines:", ""]
    out += [f"- {x['name']} ({x['detachment']}): \"{x['wahapedia'] or 'no X only line'}\""
            for x in b["wahapedia_only"]] or ["None."]
    return out


def roster_markdown(r: dict) -> str:
    d, e, p, t, w = r["detachments"], r["enhancements"], r["pairings"], r["transports"], r["warlord"]
    out = [
        "# Roster data coverage",
        "",
        f"Generated by `tools/fetch_bsdata.py --all` (M137, D-139) from BSData commit `{r['commit'][:10]}`; do not "
        "hand-edit. BSData is the only source of `data/`: `docs/gdmissions/` and `docs/wahapedia/` are read here as "
        "cross-checks only. `D139_RosterData` checks the catalogue files against `roster_data.json`.",
        "",
        "## Per catalogue",
        "",
        "| Catalogue | Detachments | Enhancements | Must be Warlord | Cannot be Warlord | Allies | Category limits |",
        "|---|---:|---:|---:|---:|---:|---:|",
    ]
    out += [f"| {c['catalogue']} | {c['detachments']} | {c['enhancements']} | {c['warlord_must']} | "
            f"{c['warlord_cannot']} | {c['allies']} | {c['category_limits']} |" for c in r["catalogues"]]
    out += ["", "## Detachments (25.03)", "",
            f"{d['read']} distinct detachments read (a Space Marine chapter offers Space Marines' as well as its own); "
            f"Wahapedia lists {d['wahapedia']} with DP. {d['agree']} agree with both gdmissions and Wahapedia on DP and "
            f"force dispositions; the others:", ""]
    out += [f"- {x['name']} ({x['catalogue']}): ours {x['ours']['dp']} DP {', '.join(x['ours']['dispositions'])}; "
            f"gdmissions {fmt_dp(x['gdmissions'])}; Wahapedia {fmt_dp(x['wahapedia'])}" for x in d["differences"]] or \
        ["None."]
    out += ["", "Wahapedia detachments with DP that BSData has no detachment of that name for:", ""]
    out += [f"- {n}" for n in d["wahapedia_only"]] or ["None."]
    out += ["", "Wahapedia's chapter DP overrides (`Detachments_chapter_dp.csv`): BSData has none, so the chapter "
            "pays the detachment's own DP (gdmissions agrees with BSData):", ""]
    out += [f"- {c['detachment']} for {c['chapter']}: Wahapedia {c['wahapedia_dp']} DP, ours {c['ours']} DP "
            f"(in {c['catalogue']})"
            for c in d["chapter_overrides"]] or ["None."]
    out += ["", "## Enhancements (25.04)", "",
            f"BSData has {e['costed_in_bsdata']['entries']} entries with the Enhancements cost, and "
            f"{e['costed_in_bsdata']['links']} entry links that carry it (each an enhancement of its own detachment); "
            f"{e['read']} distinct enhancements "
            f"are read for the faction catalogues' detachments ({e['uncosted']} of them in an \"Enhancements\" group "
            f"without that cost, marked `uncosted`; {e['upgrade']} Upgrades). Wahapedia lists {e['wahapedia']} for its "
            f"detachments with DP: {e['wahapedia'] - len(e['wahapedia_only']) - len(e['wahapedia_only_detachment_absent'])}"
            f" of them match one of ours in the same detachment ({e['matched']} of ours: one entry can serve two "
            f"detachments), {len(e['names_differ'])} by a close name; the other "
            f"{len(e['wahapedia_only']) + len(e['wahapedia_only_detachment_absent'])} are listed below. Close names:",
            ""]
    out += [f"- {x['wahapedia']} (Wahapedia), {x['ours']} (ours): {x['detachment']}" for x in e["names_differ"]] or \
        ["None."]
    out += ["", f"Points that differ ({len(e['points_differ'])}):", ""]
    out += [f"- {x['name']} ({x['detachment']}): ours {x['ours']}, Wahapedia {x['wahapedia']}"
            for x in e["points_differ"]] or ["None."]
    out += ["", f"Upgrade that differs ({len(e['upgrade_differs'])}):", ""]
    out += [f"- {x['name']} ({x['detachment']}): ours {x['ours']}, Wahapedia {x['wahapedia']}"
            for x in e["upgrade_differs"]] or ["None."]
    out += ["", f"Wahapedia only, its detachment not in BSData ({len(e['wahapedia_only_detachment_absent'])}):", ""]
    out += [f"- {x}" for x in e["wahapedia_only_detachment_absent"]] or ["None."]
    out += ["", f"Wahapedia only, its detachment read ({len(e['wahapedia_only'])}). BSData puts these on the bearer's "
            "datasheet as an option (the Assassins' Veiled Blade, the C'tan's Pantheon of Woe) or behind a selection "
            "the detachment's rule makes (Contagion Engines' \"Contagion Engine\"), so no condition ties them to their "
            "detachment:", ""]
    out += [f"- {x}" for x in e["wahapedia_only"]] or ["None."]
    out += ["", f"Ours only ({len(e['ours_only'])}):", ""]
    out += [f"- {x}" for x in e["ours_only"]] or ["None."]
    out += bearers_markdown(r.get("bearers"))
    out += ["", "## Pairings (19.01)", "",
            f"{p['enhancement_pairings']} leader lists an enhancement changes. Wahapedia's `support_leader` column "
            "against ours (the bodyguards the bearer can lead):", ""]
    out += [f"- {x['enhancement']}: Wahapedia {', '.join(x['wahapedia'])}; "
            f"{'agrees' if x['agrees'] else 'ours: ' + (', '.join(x['ours']) or 'none')}" for x in p["enhancements"]]
    out += ["", "Detachments that change a leader's list:", ""]
    out += [f"- {x['detachment']}: {x['leaders']} leaders ({x['unread']} with candidates whose conditions can't be "
            "known before mustering, left out)" for x in p["detachments"]] or ["None."]
    agree = sum(1 for x in t["datasheets"] if x["agrees"])
    out += ["", "## Transports (18.01)", "",
            f"{t['read']} datasheets state a transport capacity in BSData: {t['blocks']} as M111's `transport` block, "
            f"{t['read'] - t['blocks']} as `transport_text` (an Abilities profile that states a capacity counts: "
            f"D-139). They have {t['names']} distinct names (the five legions' Chaos Land Raiders and Rhinos are "
            f"separate datasheets). Wahapedia has {t['wahapedia']} non-Legends transport rows under "
            f"{t['wahapedia_names']} distinct names (a datasheet listed in several factions is a row in each); "
            f"{agree} of ours agree with a capacity Wahapedia gives that name.", "",
            "| Datasheet | Block | Capacity | Wahapedia |", "|---|---|---:|---:|"]
    out += [f"| {x['name']} | {'yes' if x['block'] else 'text'} | {fmt_cap(x['capacity'], '-')} | "
            f"{', '.join(map(str, x['wahapedia'] or [])) or '-'} |" for x in t["datasheets"]]
    out += ["", f"Wahapedia's transports BSData states no capacity for ({len(t['wahapedia_only'])}):", ""]
    out += [f"- {x}" for x in t["wahapedia_only"]] or ["None."]
    out += ["", "## Warlord (25.04)", "",
            f"Datasheets (distinct): {w['must']} must be the Warlord, {w['cannot']} cannot in every faction catalogue "
            f"that offers them, {w['unknown']} unknown; {w['allies_only']} more cannot only where they are allies (each "
            "catalogue's file lists them). Wahapedia's \"must / cannot be your WARLORD\" abilities (non-Legends) "
            "against ours:", ""]
    out += [f"- {x['datasheet']}: Wahapedia {x['wahapedia']}, ours {x['ours'] or 'no rule'}"
            + (f" ({x['why']})" if x["why"] else "") for x in w["wahapedia"]]
    out += ["", "Ours only:", ""]
    out += [f"- {x['datasheet']}: {x['rule']} ({x['why']})" for x in w["ours_only"]] or ["None."]
    out += ["", "## Allies and category limits (25.03)", "",
            "| Catalogue | Allies (catalogue: datasheets) | Limits (category: per, Incursion, Strike Force) |",
            "|---|---|---|"]
    for a in r["allies"]:
        allies = "; ".join(f"{x['catalogue']}: {x['datasheets']}" for x in a["allies"]) or "-"
        limits = "; ".join(f"{c['category']}: {c['per']}, {fmt_cap(c['incursion'])}, {fmt_cap(c['strike_force'])}"
                           + "".join(f" (with {k}: {fmt_cap(v['incursion'])}, {fmt_cap(v['strike_force'])})"
                                     for k, v in (c.get("with_detachment") or {}).items())
                           + (" (unknown)" if c.get("unknown") else "")
                           + (" (conditional: on the army's units, M152)" if c.get("conditional") else "")
                           for c in a["category_limits"]) or "-"
        out.append(f"| {a['catalogue']} | {md_cell(allies)} | {md_cell(limits)} |")
    out += corrections_markdown(r.get("corrections", []))
    return "\n".join(out) + "\n"


def fmt_dp(rows) -> str:
    if not rows:
        return "none"
    return "; ".join(f"{x['dp']} DP {', '.join(x['dispositions'])}" for x in rows)


def fmt_cap(v, none: str = "no cap") -> str:
    return none if v is None else str(v)


# ---------------------------------------------------------------------------------------------------------------------
# M143 (D-145): data updates without BSData: --swap <dir> (a new catalogue set in, the older files' datasheets frozen at
# the old pin, everything regenerated, the change list and the stock lists' checks) and --drift <export dir> (what has
# moved in Wahapedia's export since the one the cross-checks read).

FROZEN = "data/frozen"                                          # data/frozen/<old commit, 12>/{units,catalogues}/...
GENERATED = ("data/units/", "data/catalogues/", "data/bsdata/", "data/frozen/")
PATH_TOKEN = re.compile(r'"(data/(?:units|catalogues)/[^"\\]+\.json)"')
DATA_CHANGES = Path("docs") / "dev" / "data_changes"


def older_files(root: Path) -> list[Path]:
    """D-145: the files a swap keeps at the old pin: every JSON file under data/ and tests/data/ outside the generated
    folders (scenarios, army lists, data/factions.json, the test fixtures). Saved replays hold their states, not paths."""
    out = []
    for base in ("data", "tests/data"):
        for p in sorted((root / base).rglob("*.json")):
            rel = p.relative_to(root).as_posix()
            if not rel.startswith(GENERATED):
                out.append(p)
    return out


def frozen_path(path: str, sha: str) -> str:
    """data/units/x/y.json at commit sha -> data/frozen/<sha, 12>/units/x/y.json (core's unfrozen_path reads it back)."""
    return f"{FROZEN}/{sha[:12]}/{path.removeprefix('data/')}"


def unfrozen(path: str) -> str:
    m = re.match(r"^data/frozen/[^/]+/(.+)$", path)
    return f"data/{m.group(1)}" if m else path


def rewrite_paths(text: str, mapping: dict[str, str]) -> str:
    """Each JSON string that is exactly a path of `mapping` becomes its image; nothing else in the text changes."""
    return PATH_TOKEN.sub(lambda m: f'"{mapping.get(m.group(1), m.group(1))}"', text)


FROZEN_TOKEN = re.compile(r'"data/frozen/[^/"]+/((?:units|catalogues)/[^"\\]+\.json)"')


def unfreeze_paths(text: str) -> str:
    """The inverse of the rewrite: each frozen path becomes the path it was copied from (core's unfrozen_path)."""
    return FROZEN_TOKEN.sub(lambda m: f'"data/{m.group(1)}"', text)


def frozen_set(root: Path) -> tuple[list[str], dict[str, list[str]], list[str]]:
    """D-145: what a swap freezes: every datasheet or catalogue file an older file names, and every file a named
    catalogue names (its datasheets, its Warlord rules), transitively. Returns (paths, {path: the older files naming
    it}, the named paths that are no file: an old flat alias, read through core's table, is left live)."""
    named: dict[str, list[str]] = {}
    for f in older_files(root):
        for tok in sorted(set(PATH_TOKEN.findall(f.read_text(encoding="utf-8")))):
            named.setdefault(tok, []).append(f.relative_to(root).as_posix())
    wanted, queue = set(named), sorted(named)
    while queue:
        p = queue.pop()
        if p.startswith("data/catalogues/") and (root / p).is_file():
            for tok in PATH_TOKEN.findall((root / p).read_text(encoding="utf-8")):
                if tok not in wanted:
                    wanted.add(tok)
                    queue.append(tok)
    missing = sorted(p for p in wanted if not (root / p).is_file())
    return sorted(p for p in wanted if (root / p).is_file()), named, missing


def freeze(root: Path, sha: str, paths: list[str]) -> dict[str, str]:
    """Copies each path to its frozen path at `sha`, its own frozen paths rewritten; a copy already there is kept (the
    same pin frozen before). Returns {path: frozen path}."""
    mapping = {p: frozen_path(p, sha) for p in paths}
    for p in paths:
        dst = root / mapping[p]
        if dst.exists():
            continue
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_bytes(rewrite_paths((root / p).read_bytes().decode("utf-8"), mapping).encode("utf-8"))
    return mapping


def rewrite_older_files(root: Path, mapping: dict[str, str]) -> list[str]:
    """Rewrites every older file to name the frozen copies; returns the files changed."""
    changed = []
    for f in older_files(root):
        text = f.read_bytes().decode("utf-8")
        new = rewrite_paths(text, mapping)
        if new != text:
            f.write_bytes(new.encode("utf-8"))
            changed.append(f.relative_to(root).as_posix())
    return changed


def snapshot(root: Path) -> dict:
    """The generated data as it stands: datasheets by BSData id (path, name, the file without its source block), the
    detachments and enhancements by id (D-139's records, merged over the catalogues that offer them)."""
    sheets: dict[str, dict] = {}
    dets: dict[str, dict] = {}
    enhs: dict[str, dict] = {}
    for f in sorted((root / "data" / "catalogues").glob("*.json")):
        c = json.loads(f.read_text(encoding="utf-8"))
        for d in c.get("datasheets", []):
            if d.get("path") and d["id"] not in sheets and (root / d["path"]).is_file():
                data = json.loads((root / d["path"]).read_text(encoding="utf-8"))
                data.pop("source", None)
                sheets[d["id"]] = {"path": d["path"], "name": d["name"], "data": data}
        for d in c.get("detachments", []):
            dets.setdefault(d["id"], {"name": d["name"], "dp": d.get("dp"),
                                      "dispositions": sorted(d.get("dispositions", [])), "catalogue": c["name"]})
        for e in c.get("enhancements", []):
            rec = enhs.setdefault(e["id"], {"name": e["name"], "points": e.get("points"), "detachments": [],
                                            "catalogue": c["name"]})
            rec["detachments"] = sorted(set(rec["detachments"]) | set(e.get("detachments", [])))
    commit = None
    src = root / "data" / "bsdata" / "source.json"
    if src.exists():
        commit = json.loads(src.read_text(encoding="utf-8")).get("commit")
    return {"commit": commit, "datasheets": sheets, "detachments": dets, "enhancements": enhs}


def _fmt(v) -> str:
    return "-" if v is None else json.dumps(v, ensure_ascii=False) if isinstance(v, (dict, list)) else str(v)


def profile_changes(b: dict, a: dict) -> list[str]:
    """Each model type's characteristics and base, and each weapon profile, that differ: "Termagants: M 6 -> 7"."""
    out = []
    bm = {m["name"]: m for m in b.get("model_types") or []}
    am = {m["name"]: m for m in a.get("model_types") or []}
    for n in sorted(bm.keys() - am.keys()):
        out.append(f"model type removed: {n}")
    for n in sorted(am.keys() - bm.keys()):
        out.append(f"model type added: {n}")
    for n in sorted(bm.keys() & am.keys()):
        bs, as_ = bm[n].get("stats") or {}, am[n].get("stats") or {}
        for k in [k for k in bs if k in as_] + [k for k in as_ if k not in bs]:
            if bs.get(k) != as_.get(k):
                out.append(f"{n}: {k} {_fmt(bs.get(k))} -> {_fmt(as_.get(k))}")
        if bm[n].get("base") != am[n].get("base"):
            out.append(f"{n}: base {_fmt(bm[n].get('base'))} -> {_fmt(am[n].get('base'))}")
    bw, aw = b.get("weapons") or {}, a.get("weapons") or {}
    for n in sorted(bw.keys() - aw.keys()):
        out.append(f"weapon removed: {n}")
    for n in sorted(aw.keys() - bw.keys()):
        out.append(f"weapon added: {n}")
    for n in sorted(bw.keys() & aw.keys()):
        bp = {p["name"]: p for p in bw[n].get("profiles") or []}
        ap = {p["name"]: p for p in aw[n].get("profiles") or []}
        for pn in sorted(bp.keys() ^ ap.keys()):
            out.append(f"{n}: profile {'removed' if pn in bp else 'added'}: {pn}")
        for pn in sorted(bp.keys() & ap.keys()):
            for k in [k for k in bp[pn] if k != "name"] + [k for k in ap[pn] if k not in bp[pn]]:
                if bp[pn].get(k) != ap[pn].get(k):
                    out.append(f"{n} ({pn}): {k} {_fmt(bp[pn].get(k))} -> {_fmt(ap[pn].get(k))}")
    return out


def datasheet_changes(b: dict, a: dict) -> dict:
    """What changed in one datasheet file (its source block left out): points, profiles, keywords, abilities, and the
    names of any other top-level field that differs."""
    out: dict = {}
    bl, al = b.get("list_building") or {}, a.get("list_building") or {}
    if (bl.get("points"), bl.get("copy_surcharge")) != (al.get("points"), al.get("copy_surcharge")):
        def pts(lb: dict) -> str:
            s = ", ".join(f"{x['min_models']}+: {x['points']}" for x in lb.get("points") or []) or "none"
            return s + (f" (surcharge {_fmt(lb['copy_surcharge'])})" if lb.get("copy_surcharge") else "")
        out["points"] = f"{pts(bl)} -> {pts(al)}"
    if prof := profile_changes(b, a):
        out["profiles"] = prof
    kw = []
    for key in ("faction_keywords", "keywords"):
        bk, ak = set(b.get(key) or []), set(a.get(key) or [])
        kw += [f"+{k}" for k in sorted(ak - bk)] + [f"-{k}" for k in sorted(bk - ak)]
    if kw:
        out["keywords"] = kw
    ba = {x["name"]: x.get("text") for x in b.get("abilities") or []}
    aa = {x["name"]: x.get("text") for x in a.get("abilities") or []}
    ab = [f"+{n}" for n in sorted(aa.keys() - ba.keys())] + [f"-{n}" for n in sorted(ba.keys() - aa.keys())] + \
         [f"{n}: text changed" for n in sorted(ba.keys() & aa.keys()) if ba[n] != aa[n]]
    if ab:
        out["abilities"] = ab
    seen = {"model_types", "weapons", "faction_keywords", "keywords", "abilities", "list_building"}
    other = sorted(k for k in b.keys() | a.keys() if k not in seen and b.get(k) != a.get(k))

    def rest(lb: dict) -> dict:
        return {k: v for k, v in lb.items() if k not in ("points", "copy_surcharge")}
    if rest(bl) != rest(al):
        other.append("list_building")
    if other:
        out["other"] = other
    return out


def data_changes(before: dict, after: dict) -> dict:
    """D-145: the change list between two snapshots."""
    bs, as_ = before["datasheets"], after["datasheets"]
    added = sorted(({"name": as_[i]["name"], "path": as_[i]["path"], "id": i} for i in as_.keys() - bs.keys()),
                   key=lambda r: r["path"])
    removed = sorted(({"name": bs[i]["name"], "path": bs[i]["path"], "id": i} for i in bs.keys() - as_.keys()),
                     key=lambda r: r["path"])
    renamed, changed = [], []
    for i in sorted(bs.keys() & as_.keys(), key=lambda i: as_[i]["path"]):
        b, a = bs[i], as_[i]
        if (b["path"], b["name"]) != (a["path"], a["name"]):
            renamed.append({"id": i, "before": {"name": b["name"], "path": b["path"]},
                            "after": {"name": a["name"], "path": a["path"]}})
        if ch := datasheet_changes(b["data"], a["data"]):
            changed.append({"name": a["name"], "path": a["path"], "id": i, **ch})

    def keyed(old: dict, new: dict, fields: tuple[str, ...]) -> dict:
        rows = {"added": sorted(new[i]["name"] for i in new.keys() - old.keys()),
                "removed": sorted(old[i]["name"] for i in old.keys() - new.keys()), "changed": []}
        for i in sorted(old.keys() & new.keys(), key=lambda i: new[i]["name"]):
            diffs = {f: {"before": old[i].get(f), "after": new[i].get(f)} for f in fields if old[i].get(f) != new[i].get(f)}
            if diffs:
                rows["changed"].append({"name": new[i]["name"], **diffs})
        return rows
    return {"kind": "vibehammer-data-changes", "before": before["commit"], "after": after["commit"],
            "datasheets": {"before": len(bs), "after": len(as_), "added": added, "removed": removed,
                           "renamed": renamed, "changed": changed},
            "detachments": keyed(before["detachments"], after["detachments"], ("name", "dp", "dispositions")),
            "enhancements": keyed(before["enhancements"], after["enhancements"], ("name", "points", "detachments"))}


def changes_markdown(c: dict) -> str:
    d, det, enh = c["datasheets"], c["detachments"], c["enhancements"]
    count = {k: sum(1 for r in d["changed"] if k in r) for k in ("points", "profiles", "keywords", "abilities", "other")}
    out = [
        f"# Data changes: BSData {(c['before'] or '?')[:7]} -> {(c['after'] or '?')[:7]}",
        "",
        f"Generated by `tools/fetch_bsdata.py --swap` (M143, D-145) on {c.get('date', '?')}: what the swap changed in the "
        "generated data (`data/units/`, `data/catalogues/`). Do not hand-edit.",
        "",
        f"- Datasheets: {d['before']} -> {d['after']}; {len(d['added'])} added, {len(d['removed'])} removed, "
        f"{len(d['renamed'])} renamed or moved, {len(d['changed'])} changed (points {count['points']}, profiles "
        f"{count['profiles']}, keywords {count['keywords']}, abilities {count['abilities']}, other fields "
        f"{count['other']}).",
        f"- Detachments: {len(det['added'])} added, {len(det['removed'])} removed, {len(det['changed'])} changed.",
        f"- Enhancements: {len(enh['added'])} added, {len(enh['removed'])} removed, {len(enh['changed'])} changed.",
    ]
    lists = c.get("stock_lists")
    if lists is None:
        out.append("- Stock lists: not checked (no `--checker`).")
    else:
        bad = [p for p, r in lists.items() if r.get("error") or r.get("problems")]
        out.append(f"- Stock lists: {len(lists) - len(bad)} of {len(lists)} legal on the new data"
                   + (f"; **{len(bad)} made illegal** (reported, not changed: they play the frozen copies)." if bad else "."))
    stale = c.get("corrections")
    if stale is not None:
        out.append(f"- Corrections over BSData (D-146): {len(stale)} not applied at the new set"
                   + (" (listed below: review each against its sources)." if stale else "."))
    fz = c.get("frozen")
    if fz is not None:
        out.append(f"- Frozen at {(c['before'] or '?')[:12]}: {fz['files']} files under `{fz['dir']}`, named by "
                   f"{len(fz['rewritten'])} older files (rewritten)" +
                   (f"; {len(fz['missing'])} named paths are no file (left as they are)" if fz["missing"] else "") + ".")
    out += ["", "## Datasheets added", ""]
    out += [f"- {r['name']} (`{r['path']}`)" for r in d["added"]] or ["None."]
    out += ["", "## Datasheets removed", ""]
    out += [f"- {r['name']} (`{r['path']}`)" for r in d["removed"]] or ["None."]
    out += ["", "## Datasheets renamed or moved", ""]
    out += [f"- {r['before']['name']} (`{r['before']['path']}`) -> {r['after']['name']} (`{r['after']['path']}`)"
            for r in d["renamed"]] or ["None."]
    out += ["", "## Datasheets changed", ""]
    if not d["changed"]:
        out.append("None.")
    for r in d["changed"]:
        out.append(f"- **{r['name']}** (`{r['path']}`)")
        if "points" in r:
            out.append(f"  - points: {r['points']}")
        for k in ("profiles", "keywords", "abilities", "other"):
            if k in r:
                out.append(f"  - {k}: {md_cell('; '.join(r[k]))}")
    for title, rows in (("Detachments", det), ("Enhancements", enh)):
        out += ["", f"## {title}", ""]
        out.append(f"- Added: {', '.join(rows['added']) or 'none'}")
        out.append(f"- Removed: {', '.join(rows['removed']) or 'none'}")
        for r in rows["changed"]:
            parts = [f"{k} {_fmt(v['before'])} -> {_fmt(v['after'])}" for k, v in r.items() if k != "name"]
            out.append(f"- {r['name']}: {'; '.join(parts)}")
    if lists is not None:
        out += ["", "## Stock lists on the new data", ""]
        for p, r in sorted(lists.items()):
            if r.get("error"):
                out.append(f"- `{p}`: does not load: {r['error']}")
            elif r.get("problems"):
                out.append(f"- `{p}`: {len(r['problems'])} problems")
                out += [f"  - {('unit ' + str(x['unit']) + ': ') if 'unit' in x else ''}{x['reason']}" for x in r["problems"]]
            else:
                out.append(f"- `{p}`: legal")
    if stale:
        out += ["", "## Corrections not applied (D-146)", ""]
        out += [f"- {c['entry']} (`{c['id']}`, {c['kind']}): {c['status']}"
                + (f", BSData has {_fmt(c.get('found'))} where the correction expects {_fmt(c['expect'])}"
                   if c["status"] == "stale" else "") for c in stale]
    if fz is not None and fz["rewritten"]:
        out += ["", "## Older files now naming frozen copies", ""]
        out += [f"- `{p}`" for p in fz["rewritten"]]
    return "\n".join(out) + "\n"


def run_checker_mode(checker: Path, mode: str, files: list[str], root: Path) -> dict[str, dict]:
    """wh40k_datasheet_check --lists / --states (D-145)."""
    with tempfile.NamedTemporaryFile("w", suffix=".txt", delete=False, encoding="utf-8") as f:
        f.write("\n".join(files) + "\n")
        listing = f.name
    try:
        done = subprocess.run([str(checker), mode, str(root), listing], capture_output=True, text=True, check=True)
    finally:
        Path(listing).unlink(missing_ok=True)
    return json.loads(done.stdout)


def check_new_set(new_dir: Path, held: str | None) -> dict:
    """The set a swap takes: <dir>/source.json naming a commit other than the one held, and <dir>/catalogues/ with the
    game system. Refused (SystemExit) otherwise, before anything is changed."""
    src = new_dir / "source.json"
    cats = new_dir / "catalogues"
    if not src.is_file() or not cats.is_dir():
        raise SystemExit(f"--swap: {new_dir} needs source.json and catalogues/ (laid out as data/bsdata/)")
    meta = json.loads(src.read_text(encoding="utf-8"))
    commit = meta.get("commit")
    if not isinstance(commit, str) or not re.fullmatch(r"[0-9a-f]{7,40}", commit):
        raise SystemExit("--swap: source.json names no commit (a git sha)")
    if commit == held:
        raise SystemExit(f"--swap: data/bsdata/ already holds commit {commit[:10]}")
    if not (cats / GAME_SYSTEM).is_file():
        raise SystemExit(f"--swap: {cats} has no game system ('{GAME_SYSTEM}')")
    if not any(p.name != GAME_SYSTEM for p in cats.glob("*.json")):
        raise SystemExit(f"--swap: {cats} has no catalogue")
    return meta


def swap(new_dir: Path, root: Path = ROOT, checker: Path | None = None, date: str | None = None,
         log=print) -> tuple[Path, dict]:
    """D-145: moves the repo at `root` to the catalogue set in `new_dir`. Returns the change list's path and data."""
    bsdata = root / "data" / "bsdata"
    held = json.loads((bsdata / "source.json").read_text(encoding="utf-8"))["commit"]
    meta = check_new_set(new_dir, held)
    date = date or dt.date.today().isoformat()
    before = snapshot(root)                                                # (1)
    paths, named, missing = frozen_set(root)                               # (2)
    mapping = freeze(root, held, paths)
    log(f"froze {len(paths)} files at {held[:12]} under {FROZEN}/{held[:12]}/")
    for p in sorted((bsdata / "catalogues").glob("*.json")):               # (3)
        p.unlink()
    for p in sorted((new_dir / "catalogues").glob("*.json")):
        (bsdata / "catalogues" / p.name).write_bytes(p.read_bytes())
    (bsdata / "source.json").write_bytes((new_dir / "source.json").read_bytes())
    run = regenerate(root, checker, log)
    stock = None                                                           # (4)
    if checker is not None:
        files = sorted(p.relative_to(root).as_posix() for p in (root / "data" / "armies").glob("*.json"))
        stock = run_checker_mode(checker, "--lists", files, root)
        for r in stock.values():   # repo-relative, as every path in the change list
            if "error" in r:
                r["error"] = r["error"].replace(f"{root.as_posix()}/", "")
    rewritten = rewrite_older_files(root, mapping)                         # (5)
    changes = data_changes(before, snapshot(root))                         # (6)
    changes["date"] = date
    changes["stock_lists"] = stock
    # M144 (D-146): the corrections not applied at the new set (stale: BSData changed the value; not found: the entry)
    changes["corrections"] = [c for c in run.get("corrections", []) if c["status"] != "applied"]
    changes["frozen"] = {"dir": f"{FROZEN}/{held[:12]}", "files": len(paths), "rewritten": rewritten,
                         "missing": missing, "named_by": {p: named[p] for p in sorted(named) if p in mapping}}
    out = root / DATA_CHANGES / f"{date}_{meta['commit'][:7]}.md"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(changes_markdown(changes), encoding="utf-8", newline="\n")
    write_json(out.with_suffix(".json"), changes)
    log(f"wrote {out.relative_to(root)}")
    return out, changes


# --- the drift report -------------------------------------------------------------------------------------------------

_DATASHEET_ROW = re.compile(r"^(\d{9})\|([^|]*)\|([^|]*)\|([^|]*)\|")


def export_date(folder: Path) -> str | None:
    f = folder / "Last_update.csv"
    if not f.exists():
        return None
    rows = [l for l in f.read_text(encoding="utf-8-sig").splitlines()[1:] if l.strip()]
    return rows[0].split("|")[0].strip() if rows else None


def wahapedia_export(folder: Path) -> dict:
    """D-145: what the drift report compares in one Wahapedia export: non-Legends datasheets (by id: name, faction,
    points by unit size), the matched-play detachments (DP and dispositions), the chapter DP overrides and the
    enhancements of those detachments (points)."""
    legends = {r["id"] for r in wahapedia_rows("Source.csv", folder) if "legends" in r.get("name", "").lower()}
    sheets: dict[str, dict] = {}
    for line in (folder / "Datasheets.csv").read_text(encoding="utf-8-sig").splitlines():
        if (m := _DATASHEET_ROW.match(line)) and m.group(4) not in legends:
            sheets[m.group(1)] = {"name": m.group(2), "faction": m.group(3), "points": {}}
    for line in (folder / "Datasheets_models_cost.csv").read_text(encoding="utf-8-sig").splitlines()[1:]:
        parts = line.split("|")
        if len(parts) >= 4 and parts[0] in sheets and parts[3].strip():
            sheets[parts[0]]["points"][parts[2].strip()] = parts[3].strip()
    dets = {}
    for r in wahapedia_rows("Detachments.csv", folder):
        if r.get("dp", "").strip():
            dets[r["id"]] = {"name": r["name"], "faction": r.get("faction_id", ""), "dp": int(r["dp"]),
                             "dispositions": dispositions_of(r.get("force_disposition", ""), ",")}
    chapter = {f"{r['detachment_id']}|{r['keyword']}": int(r["dp"])
               for r in wahapedia_rows("Detachments_chapter_dp.csv", folder) if r.get("dp", "").strip()}
    enhs = {}
    for r in wahapedia_rows("Enhancements.csv", folder):
        if r.get("detachment_id") in dets:
            cost = r.get("cost", "").strip()
            enhs[r["id"]] = {"name": r["name"], "detachment": dets[r["detachment_id"]]["name"],
                             "points": int(cost) if cost.isdigit() else None}
    files = {p.name: p.read_bytes() for p in sorted(folder.glob("*.csv")) if p.name != "Last_update.csv"}
    return {"date": export_date(folder), "datasheets": sheets, "detachments": dets, "chapter_dp": chapter,
            "enhancements": enhs, "files": files}


def ours_at_pin(root: Path = ROOT) -> dict:
    """Our values at the pin by name key: datasheet points (unit size -> points), detachments (DP, dispositions),
    enhancements (points, by name and detachment)."""
    snap = snapshot(root)
    sheets: dict[str, dict] = {}
    for s in snap["datasheets"].values():
        lb = s["data"].get("list_building") or {}
        sheets.setdefault(name_key(s["name"]), {"name": s["name"], "points": lb.get("points")})
    dets = {name_key(d["name"]): d for d in snap["detachments"].values()}
    enhs = {}
    for e in snap["enhancements"].values():
        for d in e["detachments"]:
            enhs.setdefault((enhancement_key(e["name"]), name_key(d)), e)
    chapter = {}   # (detachment name key, the catalogue's last name part: a chapter) -> its DP there
    for f in sorted((root / "data" / "catalogues").glob("*.json")):
        c = json.loads(f.read_text(encoding="utf-8"))
        for d in c.get("detachments", []):
            chapter.setdefault((name_key(d["name"]), c["name"].split(" - ")[-1]), d.get("dp"))
    return {"commit": snap["commit"], "datasheets": sheets, "detachments": dets, "enhancements": enhs,
            "chapter_dp": chapter}


def _points_text(points: dict | list | None) -> str:
    if not points:
        return "-"
    if isinstance(points, list):
        return ", ".join(f"{b['min_models']}+: {b['points']}" for b in points)
    return ", ".join(f"{k}: {v}" for k, v in points.items())


def drift(base: dict, latest: dict, ours: dict) -> dict:
    """D-145: what changed between two Wahapedia exports, each item with our value at the pin and whether ours is the
    old or the new (or neither)."""
    bs, ls = base["datasheets"], latest["datasheets"]

    def ours_sheet(name: str) -> dict | None:
        return ours["datasheets"].get(name_key(name))
    points = []
    for i in sorted(bs.keys() & ls.keys(), key=lambda i: (ls[i]["faction"], ls[i]["name"])):
        if bs[i]["points"] != ls[i]["points"]:
            o = ours_sheet(ls[i]["name"])
            points.append({"name": ls[i]["name"], "faction": ls[i]["faction"], "before": bs[i]["points"],
                           "after": ls[i]["points"], "ours": _points_text(o["points"]) if o else None})
    added = [{"name": ls[i]["name"], "faction": ls[i]["faction"], "ours": ours_sheet(ls[i]["name"]) is not None}
             for i in sorted(ls.keys() - bs.keys(), key=lambda i: (ls[i]["faction"], ls[i]["name"]))]
    removed = [{"name": bs[i]["name"], "faction": bs[i]["faction"], "ours": ours_sheet(bs[i]["name"]) is not None}
               for i in sorted(bs.keys() - ls.keys(), key=lambda i: (bs[i]["faction"], bs[i]["name"]))]
    bd, ld = base["detachments"], latest["detachments"]
    det_changed = []
    for i in sorted(bd.keys() & ld.keys(), key=lambda i: ld[i]["name"]):
        if (bd[i]["dp"], bd[i]["dispositions"]) != (ld[i]["dp"], ld[i]["dispositions"]):
            o = ours["detachments"].get(name_key(ld[i]["name"]))
            det_changed.append({"name": ld[i]["name"], "faction": ld[i]["faction"],
                                "before": {"dp": bd[i]["dp"], "dispositions": bd[i]["dispositions"]},
                                "after": {"dp": ld[i]["dp"], "dispositions": ld[i]["dispositions"]},
                                "ours": {"dp": o["dp"], "dispositions": o["dispositions"]} if o else None})
    det_added = sorted(ld[i]["name"] for i in ld.keys() - bd.keys())
    det_removed = sorted(bd[i]["name"] for i in bd.keys() - ld.keys())
    names = {i: d["name"] for i, d in {**bd, **ld}.items()}
    chapter = [{"detachment": names.get(k.split("|")[0], k.split("|")[0]), "chapter": k.split("|")[1],
                "before": base["chapter_dp"].get(k), "after": latest["chapter_dp"].get(k),
                "ours": ours.get("chapter_dp", {}).get((name_key(names.get(k.split("|")[0], "")), k.split("|")[1]))}
               for k in sorted(base["chapter_dp"].keys() | latest["chapter_dp"].keys())
               if base["chapter_dp"].get(k) != latest["chapter_dp"].get(k)]
    be, le = base["enhancements"], latest["enhancements"]

    def ours_enh(e: dict) -> dict | None:
        return ours["enhancements"].get((enhancement_key(e["name"]), name_key(e["detachment"])))
    enh_changed = []
    for i in sorted(be.keys() & le.keys(), key=lambda i: (le[i]["detachment"], le[i]["name"])):
        if (be[i]["points"], be[i]["name"]) != (le[i]["points"], le[i]["name"]):
            o = ours_enh(le[i]) or ours_enh(be[i])
            enh_changed.append({"name": le[i]["name"], "detachment": le[i]["detachment"],
                                "before": be[i]["points"], "after": le[i]["points"],
                                **({"renamed_from": be[i]["name"]} if be[i]["name"] != le[i]["name"] else {}),
                                "ours": o["points"] if o else None})
    enh_added = [{"name": le[i]["name"], "detachment": le[i]["detachment"], "points": le[i]["points"],
                  "ours": ours_enh(le[i]) is not None}
                 for i in sorted(le.keys() - be.keys(), key=lambda i: (le[i]["detachment"], le[i]["name"]))]
    enh_removed = [{"name": be[i]["name"], "detachment": be[i]["detachment"], "points": be[i]["points"],
                    "ours": ours_enh(be[i]) is not None}
                   for i in sorted(be.keys() - le.keys(), key=lambda i: (be[i]["detachment"], be[i]["name"]))]
    files = sorted(n for n in base["files"].keys() | latest["files"].keys()
                   if base["files"].get(n) != latest["files"].get(n))
    return {"kind": "vibehammer-drift-report", "pin": ours["commit"], "baseline": base["date"],
            "latest": latest["date"], "files_changed": files,
            "datasheets": {"baseline": len(bs), "latest": len(ls), "added": added, "removed": removed},
            "points": points,
            "detachments": {"baseline": len(bd), "latest": len(ld), "changed": det_changed, "added": det_added,
                            "removed": det_removed, "chapter_dp": chapter},
            "enhancements": {"baseline": len(be), "latest": len(le), "changed": enh_changed, "added": enh_added,
                             "removed": enh_removed}}


def drift_markdown(r: dict, source: str) -> str:
    d, det, enh = r["datasheets"], r["detachments"], r["enhancements"]
    same = r["baseline"] == r["latest"]
    out = [
        "# Drift since the pin: Wahapedia's latest export",
        "",
        f"Generated by `tools/fetch_bsdata.py --drift <export dir>` (M143, D-145); do not hand-edit. Our data is BSData "
        f"`{(r['pin'] or '?')[:7]}` (`data/bsdata/source.json`), cross-checked in M136-M137 against Wahapedia's export "
        f"of {r['baseline']} (`docs/wahapedia/`, the baseline). This report lists what changed in Wahapedia between "
        f"that export and {source} of {r['latest']}: the game's data that has moved since the pin, and for each item "
        "our value at the pin. Wahapedia is a third-party transcription (a cross-check only, D-137); nothing here is "
        "written into `data/`.",
        "",
    ]
    if same:
        out += ["The latest export is the baseline: no drift to report.", ""]
    out += [
        "| | Baseline | Latest | Changed | Added | Removed |",
        "|---|---|---|---|---|---|",
        f"| Datasheets (non-Legends) | {d['baseline']} | {d['latest']} | points {len(r['points'])} | {len(d['added'])} "
        f"| {len(d['removed'])} |",
        f"| Detachments (matched play) | {det['baseline']} | {det['latest']} | {len(det['changed'])} | "
        f"{len(det['added'])} | {len(det['removed'])} |",
        f"| Chapter DP overrides | | | {len(det['chapter_dp'])} | | |",
        f"| Enhancements | {enh['baseline']} | {enh['latest']} | {len(enh['changed'])} | {len(enh['added'])} | "
        f"{len(enh['removed'])} |",
        "",
        f"Export files that differ: {', '.join(f'`{n}`' for n in r['files_changed']) or 'none'}. Only the numbers "
        "above are compared; the rest of a difference is text (abilities, wargear options, rules, leader lists), "
        "which Phase 4 reads.",
        "",
        "## Points",
        "",
    ]
    if r["points"]:
        out += ["| Datasheet | Faction | Baseline | Latest | Ours at the pin |", "|---|---|---|---|---|"]
        out += [f"| {md_cell(p['name'])} | {p['faction']} | {_points_text(p['before'])} | {_points_text(p['after'])} | "
                f"{p['ours'] or 'not ours'} |" for p in r["points"]]
    else:
        out.append("No datasheet's points changed.")
    for title, rows in (("Datasheets added", d["added"]), ("Datasheets removed", d["removed"])):
        out += ["", f"## {title}", ""]
        out += [f"- {x['name']} ({x['faction']}){'; we have a datasheet of the name' if x['ours'] else ''}"
                for x in rows] or ["None."]
    out += ["", "## Detachments", ""]
    out += [f"- {x['name']} ({x['faction']}): {fmt_dp([x['before']])} -> {fmt_dp([x['after']])}; ours "
            f"{fmt_dp([x['ours']]) if x['ours'] else 'none'}" for x in det["changed"]]
    out.append(f"- Added: {', '.join(det['added']) or 'none'}")
    out.append(f"- Removed: {', '.join(det['removed']) or 'none'}")
    for c in det["chapter_dp"]:
        out.append(f"- Chapter DP override, {c['detachment']} for {c['chapter']}: {_fmt(c['before'])} -> "
                   f"{_fmt(c['after']) if c['after'] is not None else 'no override'}; ours {_fmt(c['ours'])} DP")
    out += ["", "## Enhancements", ""]
    out += [f"- {x['name']} ({x['detachment']}): {_fmt(x['before'])} -> {_fmt(x['after'])} points"
            + (f" (was named {x['renamed_from']})" if x.get("renamed_from") else "")
            + f"; ours {_fmt(x['ours']) if x['ours'] is not None else 'none'}" for x in enh["changed"]]
    out += [f"- Added: {x['name']} ({x['detachment']}, {_fmt(x['points'])} points)"
            f"{'; ours has it' if x['ours'] else ''}" for x in enh["added"]]
    out += [f"- Removed: {x['name']} ({x['detachment']}, {_fmt(x['points'])} points)"
            f"{'; ours has it' if x['ours'] else ''}" for x in enh["removed"]]
    if not (enh["changed"] or enh["added"] or enh["removed"]):
        out.append("None.")
    return "\n".join(out) + "\n"


def write_drift(latest_dir: Path, root: Path = ROOT, base_dir: Path = WAHAPEDIA, source: str | None = None) -> dict:
    """D-145: docs/dev/coverage/drift.md and .json under `root`."""
    report = drift(wahapedia_export(base_dir), wahapedia_export(latest_dir), ours_at_pin(root))
    coverage = root / "docs" / "dev" / "coverage"
    write_json(coverage / "drift.json", report)
    (coverage / "drift.md").write_text(drift_markdown(report, source or "Wahapedia's export"), encoding="utf-8",
                                       newline="\n")
    return report


def regenerate(root: Path, checker: Path | None, log=print) -> dict:
    """--all on the repo at `root` (M143, D-145: a swap regenerates a copy in its tests): the datasheets, the catalogue
    files, the roster report and, with `checker`, the coverage report. Returns convert_all's run."""
    source = root / "data" / "bsdata" / "source.json"
    if not source.exists():
        raise SystemExit("data/bsdata/source.json is missing: --all reads the committed catalogues only")
    meta = json.loads(source.read_text(encoding="utf-8"))
    sha = meta["commit"]
    fetched = meta.get("fetched") or dt.date.today().isoformat()
    coverage = root / "docs" / "dev" / "coverage"
    cs = CatalogueSet(root / "data" / "bsdata" / "catalogues")
    run = convert_all(cs, sha, fetched, root, log)
    recs = run["datasheets"].values()
    run["corrections"] = cs.corrections.report()   # M144 (D-146): after convert_all has read every entry
    log(f"converted {sum(1 for r in recs if r['path'])} of {len(run['datasheets'])} datasheets "
        f"({sum(1 for r in recs if not r['path'])} failed)")
    roster_json, roster_md = roster_report(cs, run, sha, root)   # M137 (D-139): needs no checker
    write_json(coverage / "roster_data.json", roster_json)
    (coverage / "roster_data.md").write_text(roster_md, encoding="utf-8", newline="\n")
    d, e, t = roster_json["detachments"], roster_json["enhancements"], roster_json["transports"]
    log(f"roster: {d['read']} detachments ({d['agree']} agree), {e['read']} enhancements, "
        f"{t['read']} transports ({t['blocks']} blocks)")
    if checker is None:
        print("no --checker: the coverage report was not written", file=sys.stderr)
        return run
    files = sorted(r["path"] for r in recs if r["path"])
    verdicts = run_checker(checker, files, root)
    report, md = coverage_report(cs, run, verdicts, sha, root)
    write_json(coverage / "datasheets.json", report)
    (coverage / "datasheets.md").write_text(md, encoding="utf-8", newline="\n")
    t = report["totals"]
    log(f"report: {t['converted']} converted, {t['loads']} load, {t['list_building']} with list_building")
    rules_json, rules_md = army_rules_report(checker, sha, root)   # M145 (D-147)
    write_json(coverage / "army_rules.json", rules_json)
    (coverage / "army_rules.md").write_text(rules_md, encoding="utf-8", newline="\n")
    t = rules_json["totals"]
    log(f"army rules: {t['rules']} rules, {t['engine']} by the engine, {t['record']} by records, "
        f"{t['not_applied']} not applied, {t.get('not_in_play', 0)} not in play")
    return run


# M145 (D-147): the army rules coverage report: every rule each faction catalogue offers, from core's
# catalogue_inventory (wh40k_datasheet_check --rules), with its status. D147_ArmyRulesReport checks it.
ARMY_RULE_KINDS = ["army_rule", "datasheet_ability", "wargear_ability", "detachment_rule", "enhancement", "stratagem",
                   "core_ability"]
ARMY_RULE_STATUSES = ["engine", "record", "hand_written", "not_applied", "not_in_play"]  # M167 (D-173): not in play


def army_rules_report(checker: Path, sha: str, root: Path = ROOT) -> tuple[dict, str]:
    files = []
    for f in sorted((root / "data" / "catalogues").glob("*.json")):
        if not json.loads(f.read_text(encoding="utf-8")).get("library"):
            files.append(f.relative_to(root).as_posix())
    found = run_checker_mode(checker, "--rules", files, root)
    catalogues, totals = [], {"rules": 0, **{s: 0 for s in ARMY_RULE_STATUSES}, "stale": 0, "not_selectable": 0,
                              "empty_links": 0}
    for f in files:
        r = found[f]
        if "error" in r:
            catalogues.append({"catalogue": f, "error": r["error"]})
            continue
        by_kind = {k: {s: 0 for s in ARMY_RULE_STATUSES} for k in ARMY_RULE_KINDS}
        for rule in r["rules"]:
            by_kind[rule["key"]["kind"]][rule["status"]] += 1
            totals[rule["status"]] += 1
            totals["rules"] += 1
            if "stale" in rule["reason"]:
                totals["stale"] += 1
        totals["not_selectable"] += r["not_selectable"]
        totals["empty_links"] += r["empty_links"]
        catalogues.append({"catalogue": f, "by_kind": by_kind, "not_selectable": r["not_selectable"],
                           "empty_links": r["empty_links"], "rules": r["rules"]})
    data = {"kind": "vibehammer-army-rules-report", "bsdata_commit": sha, "totals": totals, "catalogues": catalogues}
    md = ["# Army rules coverage", "",
          "Generated by `tools/fetch_bsdata.py --all --checker <wh40k_datasheet_check>` (M145, D-147) from core's rules",
          "inventory (`catalogue_inventory`, `wh40k_datasheet_check --rules`); checked by `D147_ArmyRulesReport`. Do not",
          "hand-edit. Every rule each faction catalogue offers beyond the core rules: its army rules, its datasheets' and",
          "wargear's abilities, its detachments' rules, its enhancements and its detachments' stratagems (Wahapedia's,",
          "as stubs), and whether it is applied: by the engine (a core ability, a detachment entry that repeats a core",
          "weapon ability), by a record (M146 onwards), by hand-written code, or not; or not in play, a rule that acts",
          "only in an army of another faction (M167, D-173). The full list with each rule's key and hash is",
          "`army_rules.json`.", "",
          f"BSData commit: `{sha}`.", "",
          "## Totals", "",
          "| Rules | By the engine | By records | Hand-written | Not applied | Not in play | Stale | Entry abilities not "
          "selectable | Empty rule links |",
          "|---|---|---|---|---|---|---|---|---|",
          f"| {totals['rules']} | {totals['engine']} | {totals['record']} | {totals['hand_written']} | "
          f"{totals['not_applied']} | {totals['not_in_play']} | {totals['stale']} | {totals['not_selectable']} | "
          f"{totals['empty_links']} |", "",
          "Entry abilities not selectable: abilities on wargear entries list building can't select (marks, armour,",
          "upgrades, Crusade boons; D-147 6.3), counted and not listed. Empty rule links: links without text.", "",
          "## By faction", "",
          "Applied / rules, by kind (the rules not in play counted in neither).", "",
          "| Catalogue | Army rules | Datasheet abilities | Wargear abilities | Detachment rules | Enhancements | "
          "Stratagems | Core abilities |",
          "|---|---|---|---|---|---|---|---|"]
    for c in catalogues:
        if "error" in c:
            md.append(f"| `{c['catalogue']}` | error: {md_cell(c['error'])} |||||||")
            continue
        cells = []
        for k in ARMY_RULE_KINDS:
            n = sum(c["by_kind"][k].values()) - c["by_kind"][k]["not_in_play"]
            cells.append(f"{n - c['by_kind'][k]['not_applied']} / {n}")
        md.append(f"| `{c['catalogue']}` | " + " | ".join(cells) + " |")
    return data, "\n".join(md) + "\n"


def run_all(args) -> None:
    sha = local_commit()
    if sha is None:
        raise SystemExit("data/bsdata/source.json is missing: --all reads the committed catalogues only")
    if args.ref and args.ref != sha:
        raise SystemExit(f"--ref {args.ref[:10]} is not data/bsdata/'s commit {sha[:10]}")
    regenerate(ROOT, args.checker)


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("catalogue", nargs="?")
    ap.add_argument("unit", nargs="?")
    ap.add_argument("out", type=Path, nargs="?")
    ap.add_argument("--all", action="store_true",
                    help="M135 (D-137): convert every datasheet of every catalogue in data/bsdata/ and write the report")
    ap.add_argument("--checker", type=Path,
                    help="with --all: the wh40k_datasheet_check executable, for the engine's verdicts in the report")
    ap.add_argument("--ref", help="git commit sha of BSData/wh40k-11e (default: latest main)")
    ap.add_argument("--fetched", type=dt.date.fromisoformat,
                    help="date to record as source.fetched, e.g. the file's existing one (default: today)")
    ap.add_argument("--swap", type=Path, metavar="DIR",
                    help="M143 (D-145): move data/bsdata/ to the catalogue set in DIR (source.json and catalogues/), "
                         "freeze what older files name, regenerate everything and write the change list")
    ap.add_argument("--drift", type=Path, metavar="DIR",
                    help="M143 (D-145): write docs/dev/coverage/drift.md against the Wahapedia export in DIR "
                         "(tools/fetch_wahapedia.py --out DIR)")
    ap.add_argument("--root", type=Path, default=ROOT, help="with --swap or --drift: the repo to work on (tests)")
    ap.add_argument("--date", type=dt.date.fromisoformat, help="with --swap: the change list's date (default: today)")
    a = ap.parse_args()
    if a.swap:
        swap(a.swap, a.root.resolve(), a.checker, a.date.isoformat() if a.date else None)
        return
    if a.drift:
        r = write_drift(a.drift, a.root.resolve(), source="Wahapedia's export")
        print(f"drift: {r['baseline']} -> {r['latest']}: points {len(r['points'])}, datasheets "
              f"+{len(r['datasheets']['added'])} -{len(r['datasheets']['removed'])}, detachments "
              f"{len(r['detachments']['changed'])} changed, enhancements {len(r['enhancements']['changed'])} changed "
              f"+{len(r['enhancements']['added'])} -{len(r['enhancements']['removed'])}")
        return
    if a.all:
        run_all(a)
        return
    if a.catalogue is None or a.unit is None or a.out is None:
        ap.error("give a catalogue, a unit and an output file, or --all")

    sha = resolve_ref(a.ref)
    load_catalogue(a.catalogue, sha)   # checks the commit
    # D-137 (M135): the catalogue's links resolve by id, breadth first, as --all reads them.
    cs = CatalogueSet(CATALOGUES)
    cats = [cs.nodes[s] for s in cs.context(stem_of(Path(a.catalogue)))]
    idx = Index(cats)

    data = {
        "source": {
            "repo": f"https://github.com/{REPO}",
            "commit": sha,
            "catalogue": a.catalogue,
            "fetched": (a.fetched or dt.date.today()).isoformat(),
            "note": "Generated by tools/fetch_bsdata.py - do not hand-edit; re-run the tool instead.",
        },
        **extract(a.unit, cats, idx),
    }
    a.out.parent.mkdir(parents=True, exist_ok=True)
    a.out.write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")
    print(f"wrote {a.out} ({len(data['model_types'])} model types, {len(data['weapons'])} weapons)")


if __name__ == "__main__":
    main()
