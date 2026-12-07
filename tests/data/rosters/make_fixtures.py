#!/usr/bin/env python3
"""M141 (D-143): builds the synthetic roster exports of tests/data/rosters/ from our own catalogues.

No real New Recruit or BattleScribe export was in docs/datasheets/ (only HTML printouts), so these stand in for one
(PLAN.md "Open for the user": check a real .rosz). Each is written in BattleScribe's roster schema (rosterSchema 2.03:
roster > forces > force > selections > selection, with entryId, entryGroupId, number, type, costs and categories), the
form BattleScribe and New Recruit write, with the BSData ids of data/bsdata/ (the pinned commit) and data/catalogues/.

    python3 tests/data/rosters/make_fixtures.py      (from the repository root; rewrites every fixture)

Writes:
  m141_legal_strike_force.ros / .rosz (deflated) / _stored.rosz (stored) / .json (New Recruit's JSON form, D-143)
      the stock Chaos Space Marines Strike Force list (data/armies/chaos_space_marines_strike_force.json) as a roster:
      two detachments, Take and Hold, a Chaos Lord as Warlord, two enhancements;
  m141_mismatches.ros   one entry of each kind the import can't place (D-143), and a configuration toggle it ignores;
  m141_onslaught.ros    the Onslaught battle size (not played: M116);
  m141_illegal.ros      every entry matched, the list illegal (25.03, 25.04): army_problems reports it;
  m141_unknown_catalogue.ros  a force of a catalogue we don't have;
  m141_orks_incursion.rosz    M140's legal Orks list (tests/data/armies/m141_orks.json): a catalogue faction.
"""

import io
import json
import pathlib
import zipfile
import zlib
from xml.sax.saxutils import escape, quoteattr

ROOT = pathlib.Path(__file__).resolve().parents[3]
OUT = ROOT / "tests" / "data" / "rosters"

GAME_SYSTEM_ID = "sys-352e-adc2-7639-d6a9"
PTS = "51b2-306e-1021-d207"
DP = "82ae-1066-5107-6ae0"
ENHANCEMENT_COST = "f759-1bc4-cb3a-f0d2"
ARMY_ROSTER = "bb9d-299a-ed60-2d8a"
CONFIGURATION = "4ac9-fd30-1e3d-b249"
WARLORD_CATEGORY = "5c0e-4c31-d51b-e470"
CSM_FILE = "Chaos - Chaos Space Marines.json"


def load_bsdata():
    nodes = {}
    for f in sorted((ROOT / "data" / "bsdata" / "catalogues").glob("*.json")):
        doc = json.loads(f.read_text(encoding="utf-8"))
        nodes[f.name] = doc.get("catalogue") or doc.get("gameSystem")
    return nodes


BSDATA = load_bsdata()
GS = BSDATA["Warhammer 40,000.json"]
GAME_SYSTEM_ID = GS["id"]
BY_ID = {}


def index(node):
    if isinstance(node, dict):
        if "id" in node and isinstance(node["id"], str):
            BY_ID.setdefault(node["id"], node)
        for v in node.values():
            index(v)
    elif isinstance(node, list):
        for v in node:
            index(v)


for n in BSDATA.values():
    index(n)

def catalogue(file):
    c = json.loads((ROOT / "data" / "catalogues" / file).read_text(encoding="utf-8"))
    return c, BSDATA[c["source"]["catalogue"]]


CSM, CSM_BS = catalogue("chaos_chaos_space_marines.json")
ORKS, ORKS_BS = catalogue("orks.json")
CAT = [CSM, CSM_BS]  # the catalogue the roster being built is of
STOCK = json.loads((ROOT / "data" / "armies" / "chaos_space_marines_strike_force.json").read_text(encoding="utf-8"))

_next = [0]


def new_id():
    _next[0] += 1
    return f"r141-{_next[0]:04x}-0000-0000"


def kids(node):
    """The child entries of a BSData node, entry links resolved: (link or None, entry)."""
    out = []
    for key in ("selectionEntries", "selectionEntryGroups", "entryLinks"):
        for c in node.get(key, []) or []:
            if key == "entryLinks":
                t = BY_ID.get(c.get("targetId"))
                if t is not None:
                    out.append((c, t))
            else:
                out.append((None, c))
    return out


def find_entry(node, name, want_type=None, depth=0):
    """The entry of that name below `node` (depth first): its entryId chain."""
    if depth > 8:
        return None
    for link, e in kids(node):
        if e.get("name", "").lower() == name.lower() and (want_type is None or e.get("type") == want_type):
            return f"{link['id']}::{e['id']}" if link else e["id"]
    for _, e in kids(node):
        got = find_entry(e, name, want_type, depth + 1)
        if got:
            return got
    return None


def synthetic_id(name):
    """A made-up id for an entry not found in BSData (the import matches models and wargear by name, D-143)."""
    return f"f141-{zlib.crc32(name.encode('utf-8')):08x}"


def root_entry(datasheet_id):
    for l in CAT[1].get("entryLinks", []):
        if l.get("targetId") == datasheet_id:
            return f"{l['id']}::{datasheet_id}", BY_ID[datasheet_id]
    return datasheet_id, BY_ID.get(datasheet_id)


def sel(name, entry_id, type_, number=1, children=(), costs=(), categories=(), group=None, rules=None):
    s = {"id": new_id(), "name": name, "entryId": entry_id, "number": number, "type": type_}
    if group:
        s["entryGroupId"] = group
    s["rules"] = rules or []
    s["selections"] = list(children)
    s["costs"] = list(costs) or [{"name": "pts", "typeId": PTS, "value": 0}]
    s["categories"] = list(categories)
    return s


def cost(value, name="pts", type_id=PTS):
    return {"name": name, "typeId": type_id, "value": value}


def cat(name, entry_id="", primary=False):
    return {"id": new_id(), "name": name, "entryId": entry_id, "primary": primary}


COPIES = {}


def unit_points(sheet, models, path):
    """D-079: the size bracket plus the copy surcharge (no option of these loadouts costs points)."""
    lb = sheet["list_building"]
    pts = lb["points"][0]["points"]
    for b in lb["points"]:
        if models >= b["min_models"]:
            pts = b["points"]
    earlier = COPIES.get(path, 0)
    COPIES[path] = earlier + 1
    surcharge = lb.get("copy_surcharge")
    if surcharge and earlier >= surcharge["earlier_copies"]:
        pts += surcharge["points"]
    return pts


def weapon_sel(entry, weapon, count):
    eid = find_entry(entry, weapon) or synthetic_id(weapon)
    return sel(weapon, eid, "upgrade", count)


def unit_selection(u, extra=(), warlord=False, enhancement=None, name=None):
    path = u["unit_file"]
    sheet = json.loads((ROOT / path).read_text(encoding="utf-8"))
    entry = next(d for d in CAT[0]["datasheets"] if d.get("path") == path)
    eid, node = root_entry(entry["id"])
    models = sum(g["count"] for g in u["models"])
    pts = unit_points(sheet, models, path)
    single = len(sheet["model_types"]) == 1 and sheet["composition"]["max_models"] == 1
    children = []
    marks = []
    if warlord:
        marks.append(sel("Warlord", find_entry(node, "Warlord") or "caa-f869-3cbd-b48e", "upgrade",
                         categories=[cat("Warlord", WARLORD_CATEGORY)]))
    if enhancement:
        e = next(x for x in CAT[0]["enhancements"] if x["name"] == enhancement)
        group = find_entry(node, "Enhancements")
        marks.append(sel(e["name"], e["id"], "upgrade", costs=[cost(e["points"])], group=group))
        pts += e["points"]
    cats = [cat(k) for k in sheet["keywords"]] + [cat("Faction: " + k) for k in sheet["faction_keywords"]]
    if single:
        g = u["models"][0]
        children = [weapon_sel(node, w, 1) for w in g["weapons"]] + marks
        return sel(name or sheet["name"], eid, "model", 1, children + list(extra), [cost(pts)], cats), pts
    for g in u["models"]:
        m_id = find_entry(node, g["type"], "model") or synthetic_id(g["type"])
        weapons = [weapon_sel(node, w, g["count"]) for w in g["weapons"]]
        children.append(sel(g["type"], m_id, "model", g["count"], weapons))
    return sel(name or sheet["name"], eid, "unit", 1, children + marks + list(extra), [cost(pts)], cats), pts


def detachment_container():
    """The catalogue's root "Detachment" entry (its link and target)."""
    for l in CAT[1].get("entryLinks", []):
        if l.get("name") == "Detachment":
            return f"{l['id']}::{l['targetId']}"
    return "f141-detachment"


def config_selections(size_id="baf8-997f-e323-a090", size_name="2. Strike Force (2000 Point limit)",
                      disposition=("a271-bfab-1b97-c55d", "Take and Hold"), detachments=()):
    out = [sel("Battle Size", "7380-3e40-6ed6-b7cc::564e-fbc6-5266-3ea4", "upgrade",
               children=[sel(size_name, f"7380-3e40-6ed6-b7cc::564e-fbc6-5266-3ea4::{size_id}", "upgrade",
                             group="b960-4789-a3a6-59cb")],
               categories=[cat("Configuration", CONFIGURATION, True)])]
    if disposition:
        out.append(sel("Force Disposition", "8bc8-6bfe-78bd-2480::2f69-9148-45b4-86a8", "upgrade",
                       children=[sel(disposition[1], f"9c70-af87-0c32-afcf::{disposition[0]}", "upgrade",
                                     group="9c70-af87-0c32-afcf")],
                       categories=[cat("Configuration", CONFIGURATION, True)]))
    dets = []
    for name in detachments:
        d = next((x for x in CAT[0]["detachments"] if x["name"] == name), None)
        did = d["id"] if d else "dead-beef-0000-0d01"
        dets.append(sel(name, f"{detachment_container()}::{did}", "upgrade",
                        costs=[cost(0), cost(d["dp"] if d else 1, "Detachment Points", DP)]))
    out.append(sel("Detachment", detachment_container(), "upgrade", children=dets,
                   categories=[cat("Configuration", CONFIGURATION, True)]))
    return out


def force(selections, catalogue_id=None, catalogue_name=None):
    return {"id": new_id(), "name": "Army Roster", "entryId": ARMY_ROSTER,
            "catalogueId": catalogue_id or CAT[0]["id"], "catalogueRevision": "1",
            "catalogueName": catalogue_name or CAT[0]["name"],
            "selections": selections, "publications": [],
            "categories": [cat("Configuration", CONFIGURATION), cat("Character", "9cfd-1c32-585f-7d5c")]}


def roster(name, forces, points):
    return {"id": new_id(), "name": name, "battleScribeVersion": "2.03", "generatedBy": "https://newrecruit.eu",
            "gameSystemId": GAME_SYSTEM_ID, "gameSystemName": "Warhammer 40,000 11th Edition", "gameSystemRevision": "1",
            "xmlns": "http://www.battlescribe.net/schema/rosterSchema",
            "costs": [cost(points)], "costLimits": [{"name": "pts", "typeId": PTS, "value": 2000}],
            "forces": forces}


# ---- The XML (BattleScribe's element names) ----

CONTAINERS = {"selections": "selection", "costs": "cost", "categories": "category", "forces": "force",
              "costLimits": "costLimit", "publications": "publication", "rules": "rule", "profiles": "profile",
              "characteristics": "characteristic"}


def attr(v):
    if isinstance(v, bool):
        return "true" if v else "false"
    return str(v)


def to_xml(tag, obj, indent=""):
    attrs = "".join(f" {k}={quoteattr(attr(v))}" for k, v in obj.items()
                    if not isinstance(v, (list, dict)) and k != "$text")
    inner = []
    for k, v in obj.items():
        if isinstance(v, list):
            if not v:
                inner.append(f"{indent}  <{k}/>")
                continue
            inner.append(f"{indent}  <{k}>")
            for item in v:
                inner.append(to_xml(CONTAINERS[k], item, indent + "    "))
            inner.append(f"{indent}  </{k}>")
        elif isinstance(v, dict):
            inner.append(to_xml(k, v, indent + "  "))
    text = obj.get("$text")
    if text is not None and not inner:
        return f"{indent}<{tag}{attrs}>{escape(text)}</{tag}>"
    if not inner:
        return f"{indent}<{tag}{attrs}/>"
    return f"{indent}<{tag}{attrs}>\n" + "\n".join(inner) + f"\n{indent}</{tag}>"


def xml_document(r):
    return '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n' + to_xml("roster", r) + "\n"


def write(name, data):
    (OUT / name).write_bytes(data if isinstance(data, bytes) else data.encode("utf-8"))


def zipped(inner_name, text, method):
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w", compression=method) as z:
        info = zipfile.ZipInfo(inner_name, date_time=(2026, 12, 7, 0, 0, 0))
        info.compress_type = method
        z.writestr(info, text.encode("utf-8"))
    return buf.getvalue()


def legal():
    COPIES.clear()
    units = []
    total = 0
    lords = 0
    for u in STOCK["units"]:
        warlord = enhancement = None
        if u["unit_file"].endswith("chaos_lord.json"):
            lords += 1
            warlord = lords == 1
            enhancement = "Warmaster's Gift" if lords == 1 else "Mark of Legend"
        s, pts = unit_selection(u, warlord=bool(warlord), enhancement=enhancement)
        if lords == 1 and warlord:
            # a rule with an entity and a profile with characteristics (text the reader must handle)
            s["rules"] = [{"id": new_id(), "name": "Warlord", "hidden": "false",
                           "description": {"$text": "This model is your WARLORD & leads the army."}}]
        units.append(s)
        total += pts
    sels = config_selections(detachments=STOCK["detachments"]) + units
    return roster("Black Legion Strike Force", [force(sels)], total)


def mismatches():
    lord = next(u for u in STOCK["units"] if u["unit_file"].endswith("chaos_lord.json"))
    legionaries = STOCK["units"][0]
    extra_lord = [sel("Warmaster's Gift", "9a33-6b21-25e3-b5ac", "upgrade", costs=[cost(15)]),
                  sel("Eye of Abaddon", "b06a-cbc9-6820-6a93", "upgrade", costs=[cost(15)]),
                  sel("Gift of the Banana", "dead-beef-0000-0e01", "upgrade")]
    lord1, _ = unit_selection(lord, extra=extra_lord, warlord=True)
    lord2, _ = unit_selection(lord, warlord=True)
    leg, _ = unit_selection(legionaries)
    leg["selections"][1]["selections"].append(sel("Banana gun", "dead-beef-0000-0b01", "upgrade", 9))
    leg["selections"].append(sel("Legionary w/ banana", "dead-beef-0000-0a01", "model", 1))
    legends = next(d for d in CSM["datasheets"] if d.get("excluded") == "Legends")
    sels = config_selections(detachments=["Veterans of the Long War", "Detachment of Bananas"])
    sels += [
        sel("Show Legends", "9ed-cbf4-bfe5-90bf", "upgrade", categories=[cat("Configuration", CONFIGURATION, True)]),
        sel("Unknown Squad", "dead-beef-0000-0001", "unit", 1, [sel("Unknown Trooper", "dead-beef-0000-0002", "model", 5)]),
        sel(legends["name"], legends["id"], "model", 1),
        sel("Eye of Abaddon", "b06a-cbc9-6820-6a93", "upgrade", costs=[cost(15)]),
        lord1, lord2, leg,
    ]
    daemons = force([sel("Bloodletters", "dead-beef-0000-0003", "unit")], "d265-877b-e03d-30ca",
                     "Chaos - Chaos Daemons")
    return roster("Mismatches", [force(sels), daemons], 0)


def onslaught():
    COPIES.clear()
    sels = config_selections("4204-82d0-908c-a62a", "3. Onslaught (3000 Point limit)",
                             detachments=["Veterans of the Long War"])
    lord, pts = unit_selection(STOCK["units"][1], warlord=True)
    return roster("Onslaught", [force(sels + [lord])], pts)


def illegal():
    # Matched, but: the Warlord a non-CHARACTER unit (25.04), an enhancement from a detachment not selected (25.04),
    # four Chaos Lords (25.03: three at Strike Force).
    COPIES.clear()
    lord = next(u for u in STOCK["units"] if u["unit_file"].endswith("chaos_lord.json"))
    sels = config_selections(detachments=["Veterans of the Long War"])
    leg, total = unit_selection(STOCK["units"][0], warlord=True)
    sels.append(leg)
    for k in range(4):
        s, pts = unit_selection(lord, enhancement="Touched by the Warp" if k == 0 else None)
        sels.append(s)
        total += pts
    return roster("Illegal", [force(sels)], total)


def orks():
    """M140's legal Orks list (tests/data/armies/m141_orks.json): a faction catalogue beside data/factions.json's two,
    at Incursion, with an enhancement."""
    CAT[:] = [ORKS, ORKS_BS]
    COPIES.clear()
    army = json.loads((ROOT / "tests" / "data" / "armies" / "m141_orks.json").read_text(encoding="utf-8"))
    units = []
    total = 0
    for k, u in enumerate(army["units"]):
        e = u.get("enhancement")
        s, pts = unit_selection(u, warlord=k == army["warlord"]["unit"], enhancement=e["name"] if e else None)
        units.append(s)
        total += pts
    sels = config_selections("d62d-db22-4893-4bc0", "1. Incursion (1000 Point limit)",
                             detachments=army["detachments"]) + units
    r = roster("Orks Incursion", [force(sels)], total)
    CAT[:] = [CSM, CSM_BS]
    return r


def main():
    write("m141_orks_incursion.rosz", zipped("Orks Incursion.ros", xml_document(orks()), zipfile.ZIP_DEFLATED))
    r = legal()
    text = xml_document(r)
    write("m141_legal_strike_force.ros", text)
    write("m141_legal_strike_force.rosz", zipped("Black Legion Strike Force.ros", text, zipfile.ZIP_DEFLATED))
    write("m141_legal_strike_force_stored.rosz", zipped("Black Legion Strike Force.ros", text, zipfile.ZIP_STORED))
    write("m141_legal_strike_force.json", json.dumps({"roster": r}, indent=1, ensure_ascii=False) + "\n")
    write("m141_mismatches.ros", xml_document(mismatches()))
    write("m141_onslaught.ros", xml_document(onslaught()))
    write("m141_illegal.ros", xml_document(illegal()))
    unknown = roster("Unknown catalogue", [force([], "0000-0000-0000-0000", "Squats")], 0)
    write("m141_unknown_catalogue.ros", xml_document(unknown))


if __name__ == "__main__":
    main()
