#!/usr/bin/env python3
"""M155 (D-157): the review's measurement of a sentence-form reader. Not run by any test, and not a drafting tool.

The user's answer of 2026-12-08: "Records are written by hand for now. The review measures how many rules a
sentence-form reader would draft." This script is that measurement. A reader of fixed sentence forms: each form is a
regular expression over a rule's normalised text, tagged with the block of D-147 section 2 it drafts and whether that
block exists after M151 ("has") or not yet ("needs: <what>"). The forms were written from the 44 stock records' texts
and D-147's blocks (the training set), given one general pass over Chaos Space Marines' and Tyranids' grammar (unit
phrases, TARGET lists, punctuation), then frozen and run over every rule. The review keeps it as a triage tool: it
sorts the rules not applied by the block each is missing (D-157).

A sentence is read when, once every form's match is cut out of it, no content word is left. A rule is
- "whole": every sentence read, and every form it used has its block (a reader could draft its record);
- "read_block_missing": every sentence read, but a form's block doesn't exist yet (draftable once the block is built);
- "in_part": some sentence read, some not (a draft would be a skeleton to finish by hand);
- "not_at_all": no form matched (beyond boilerplate such as "X model only.").

M170 (D-177): the forms stay frozen; `--as-of m169` re-measures them against the blocks batch 4.2 built (M158-M168b):
a form whose "needs" names a block that exists after M169 counts as "has" (BUILT_BY_M169, checked against the record
format by hand). `--not-applied` reads only the rules whose status is "not_applied" (the batch's own measure).
M183 (D-209): `--as-of m182` adds the blocks batch 4.3 built (BUILT_BY_M182, GRANTABLE_M182).

Usage:
  python3 tools/measure_sentence_forms.py corpus <out.json>         # each inventory rule with its source text, by hash
  python3 tools/measure_sentence_forms.py read [--as-of m151|m169|m182] [--not-applied] <corpus.json> <out_dir> [catalogue ...]
The corpus step reads docs/dev/coverage/army_rules.json, data/units/, data/catalogues/ and docs/wahapedia/.
"""
from __future__ import annotations

import collections
import glob
import html
import json
import re
import sys
from pathlib import Path

HAS = "has"

# ---------------------------------------------------------------------------------------------------------------------
# The corpus: every rule of the inventory with its text, found by the text's hash (D-147: FNV-1a 64 of the source text)


def fnv1a64(text: str) -> str:
    h = 0xcbf29ce484222325
    for b in text.encode("utf-8"):
        h = ((h ^ b) * 0x100000001b3) & 0xFFFFFFFFFFFFFFFF
    return f"fnv1a64:{h:016x}"


def build_corpus(out: str) -> None:
    sys.path.insert(0, str(Path(__file__).resolve().parent)); sys.path.insert(0, "tools")
    import fetch_bsdata as fb  # noqa: E402  (the fetch tool's Wahapedia reader)

    texts: dict = {}

    def add(t):
        if isinstance(t, str) and t:
            texts.setdefault(fnv1a64(t), t)

    def walk(o):
        if isinstance(o, dict):
            for k, v in o.items():
                if k in ("text", "description") and isinstance(v, str):
                    add(v)
                else:
                    walk(v)
        elif isinstance(o, list):
            for x in o:
                walk(x)

    for p in glob.glob("data/units/**/*.json", recursive=True):
        walk(json.load(open(p, encoding="utf-8")))
    cats = {}
    for p in glob.glob("data/catalogues/*.json"):
        cats[Path(p).stem] = json.load(open(p, encoding="utf-8"))
        walk(cats[Path(p).stem])
    for r in fb.wahapedia_records("Stratagems.csv"):
        add(r["description"])
    inv = json.load(open("docs/dev/coverage/army_rules.json", encoding="utf-8"))
    rows = []
    for c in inv["catalogues"]:
        stem = Path(c["catalogue"]).stem
        cat = cats[stem]
        own = {d["id"] for d in cat["datasheets"] if "path" in d and own_folder(stem, d["path"])}
        own_names = {d["name"] for d in cat["datasheets"] if "path" in d and own_folder(stem, d["path"])}
        enh_det = {e["id"]: e.get("detachments", []) for e in cat.get("enhancements", [])}
        strat_det = {s["wahapedia"]: d["name"] for d in cat.get("detachments", []) for s in d.get("stratagems", [])}
        rule_det = {r["id"]: d["name"] for d in cat.get("detachments", []) for r in d.get("rules", []) if "id" in r}
        for r in c["rules"]:
            k = r["key"]
            if k["kind"] in ("datasheet_ability", "wargear_ability"):
                mine = k.get("id") in own
            elif k["kind"] in ("army_rule", "core_ability"):
                mine = bool(set(r.get("units", [])) & own_names)
            else:
                mine = True
            det = None
            if k["kind"] == "enhancement":
                det = ", ".join(enh_det.get(k.get("id"), []))
            elif k["kind"] == "stratagem":
                det = strat_det.get(k.get("id"))
            elif k["kind"] == "detachment_rule":
                det = rule_det.get(k.get("id"))
            rows.append({"catalogue": stem, "kind": k["kind"], "name": r["name"], "key": k, "hash": r["hash"],
                         "status": r["status"], "units": len(r.get("units", [])), "own": mine, "detachment": det,
                         "text": texts.get(r["hash"])})
    json.dump(rows, open(out, "w", encoding="utf-8"))
    print("rules", len(rows), "without text", sum(1 for r in rows if r["text"] is None))


def own_folder(stem: str, path: str) -> bool:
    """A datasheet is the faction's own when its file is in the catalogue's folder or a library of its own name."""
    folder = path.split("/")[2]
    base = stem.split("_", 1)[-1] if stem.startswith(("chaos_", "imperium_", "aeldari_")) else stem
    return folder == stem or folder.startswith(stem) or folder == "library_" + base or base in folder and "library" in folder


# ---------------------------------------------------------------------------------------------------------------------
# Normalisation

def normalise(text: str) -> str:
    t = text.replace("\r", "")
    t = re.sub(r"<br\s*/?>", "\n", t, flags=re.I)
    t = re.sub(r"<[^>]+>", " ", t)
    t = html.unescape(t)
    for a, b in (("’", "'"), ("‘", "'"), ("“", '"'), ("”", '"'), ("″", '"'),
                 ("–", "-"), ("—", "-"), ("‑", "-"), ("‐", "-"), (" ", " "),
                 ("−", "-")):
        t = t.replace(a, b)
    t = re.sub(r"[▪■•●]", "\n- ", t)
    t = re.sub(r"[*^_]+", "", t)
    t = t.lower()
    t = re.sub(r"[ \t]+", " ", t)
    return t.strip()


# ---------------------------------------------------------------------------------------------------------------------
# Phrases

W = r"[a-z0-9'/\-]+"
KWSTOP = r"(?:of|the|for|that|to|within|from|in|and|is|are|a|an|by|on|at|if|this|your|each|which|who|until|has|have|can|its|it|when|while|select|selected|makes?|unit|units|model|models)"
KW = rf"(?:(?!{KWSTOP}\b){W} ){{0,8}}?"                                   # keyword words before "unit" / "model"
EXCL = r"(?: ?\((?:excluding|except|including) [^)]*\))?"
NUM = r"(?:d3\+\d|d6\+\d|2d3|2d6|3d3|\d+|d3|d6|one|two|three|four|five|six)"
DIST = r"(?:\d+(?:\.\d+)?\"|engagement range)"
DET = (r"(?:this|that|your|the|each|every|one|an?|its|any|those|such|these|up to (?:one|two|three|four|\d)|"
       r"one or more|each of those|any of those selected|any of those|those selected|the selected|all|every other)")
UNIT = (rf"(?:{DET} )?(?:other )?(?:friendly |enemy )?{KW}(?:units?|models?){EXCL}"
        rf"(?: (?:in|from) (?:this|that|your|its|the bearer's|your opponent's|any of those selected|any of those|those selected|the selected|each of those) (?:units?|army))?(?: from your army)?"
        rf"(?: with this (?:ability|enhancement|[a-z\-]+))?{EXCL}")
SUBJ = (r"(?:(?:models in |each model in |every model in |one model in )?(?:this|that|your|the bearer's|the selected|"
        r"those selected|each of those|that enemy|the target|this model's|that model's) (?:unit|model|psyker|character|"
        r"units|models)|the bearer|it|they|this psyker)")
PHASE = r"(?:command|movement|shooting|charge|fight)"
WHOSE = r"(?:your|your opponent's|your opponents|the|each|either player's|any|each player's|an?|this|the opponent's)"
ROLLW = (r"(?:hit|wound|damage|saving throw|save|advance|charge|battle-shock|leadership|hazardous|desperate escape|"
         r"deadly demise|feel no pain|psychic|invulnerable saving throw|armour saving throw)")
CHARW = (r"(?:move|toughness|save|wounds|leadership|objective control|attacks|strength|armour penetration|damage|"
         r"ballistic skill|weapon skill|range|bs|ws|s|ap|d|a|t|oc|ld|m)")
CHARS = rf"{CHARW}(?:(?:,| and|, and) {CHARW})*"
WAB = r"\[[a-z\- ]+(?: \d\+?| d3| d6| x)?\]"
TARGETS = (r"(?:a|an|the|that|your|one or more)? ?(?:enemy )?(?:" + KW + r")?(?:unit|model)s?" + EXCL)

# The weapon abilities a record grants after M151 (D-148 decision 8; M151's grants against some targets).
GRANTABLE = {"assault", "heavy", "lance", "ignores cover", "psychic", "lethal hits", "sustained hits",
             "devastating wounds", "twin-linked"}
CORE_WEAPON = GRANTABLE | {"precision", "anti", "melta", "rapid fire", "blast", "torrent", "hazardous", "pistol",
                           "extra attacks", "one shot", "indirect fire", "cleave", "conversion"}


def wab_status(m: re.Match) -> str:
    names = re.findall(r"\[([a-z\- ]+?)(?: \d\+?| d3| d6| x)?\]", m.group(0))
    missing = sorted({re.sub(r"^anti-.*", "anti-x", n) for n in names if n not in GRANTABLE})
    return HAS if not missing else "needs: a grant of [" + ", ".join(missing) + "]"


# Named mechanics of the two factions' army and detachment rules (a reader would take them from the catalogue).
NAMED = (r"(?:a |an |the |your )?(?:(?:dark|desperate) pact|(?:[a-z\-]+ )?(?:vendetta|oath of moment) target|focus of hatred|hated foe|shadow in the warp|hyper-adaptations?|"
         r"synapse range(?: of your army)?|hyper adaptations?|shadow of chaos)")

F: list = []


def form(block: str, pattern: str, status="has"):
    F.append((block, re.compile(pattern), status))


def needs(what: str):
    return "needs: " + what


form("FOD", rf"(?:until the end of the phase, )?(?:each time a model in (?:your|this) unit is destroyed, )?if that model has not fought this phase, roll one d6(?:, adding 1 to the result[^:]*)?|do not remove it from play|(?:that|the) destroyed model can fight after the attacking model's unit has finished making its attacks, and is then removed from play")
form("REM", rf"each time an attack is made with an? {WAB} weapon,?.*$|attacks made with {WAB} weapons are known as [a-z ]+(?:\([^)]*\))?|this ability always takes the form .*$")
# ===== When: conditions (WHL), auras (AUR), triggers (TRG), durations (DUR), limits (LIM), decisions (DEC) ==========
form("WHL", rf"each time you select (?:your|its) {NAMED} as (?:the|a) target of (?:a|its|your unit's|that unit's|the bearer's unit's) charge,?")
form("WHL", rf"while {UNIT} is within {NAMED}:?")
form("WHL", r"if your army faction is [a-z'\- ]+?(?:,|$)")
form("WHL", r"while (?:this|a|the bearer's|that|one or more) (?:\w+ ){0,2}?(?:model|character|bearer)s? (?:is|are) leading (?:a|this|that) unit,?")
form("WHL", r"while (?:this|that|the bearer's) (?:unit|model) is (?:being )?led(?: by [^,]*)?,?")
form("WHL", r"while a (?:character )?(?:model )?(?:\w+ )?is leading this unit,?")
form("WHL", rf"(?:each time|whenever|when) (?:{UNIT}|the bearer|this psyker) makes? (?:an? |its )?(?:ranged |melee |psychic |shooting )?attacks?(?: with (?:a|an|its|that) (?:ranged|melee|[a-z' \-]+) weapon)?,?")
form("WHL", rf"(?:each time|whenever) (?:an? )?(?:model in )?(?:this|that|your) (?:unit|model) targets? an? (?:enemy )?(?:{KW})?unit with an? (?:ranged |melee )?attack,?")
form("WHL", rf"(?:each time|whenever) an? (?:ranged |melee |psychic )?attack (?:made by an? (?:enemy )?model )?(?:is made with an? [a-z \-]+ weapon )?targets? {UNIT}(?: or (?:this|the bearer's) unit)?,?")
form("WHL", rf"(?:that targets|against|if the target of that attack is|if (?:that|the) (?:enemy )?(?:unit|target) is) (?:an? (?:enemy )?unit )?(?:that is )?within range of (?:one or more|an) objective markers?,?")
form("WHL", rf"(?:that targets|against|if the target of that attack is|if (?:that|the) (?:enemy )?(?:unit|target) is) (?:an? (?:enemy )?unit )?(?:that is )?(?:below (?:half-strength|its starting strength)|battle-shocked)(?: (?:and/or|or|and) (?:below (?:half-strength|its starting strength)|battle-shocked))*,?",
     needs("an attack's target condition (below Starting/Half-strength, battle-shocked)"))
form("WHL", rf"(?:that|which) targets? {TARGETS}(?: (?:or|and) {KW}(?:units?|models?))?{EXCL},?")
form("WHL", rf"(?:that|which) targets? (?:your|its|the bearer's) {NAMED},?")
form("WHL", r"if (?:the bearer's|this|your|that|the attacking model's) unit fell back this turn,?")
form("WHL", r"if (?:the bearer's|this|your|that|the attacking model's|it|its) unit (?:made a charge move|advanced|remained stationary|has charged|charged)(?: this turn)?,?",
     needs("a 'this turn' condition (charged, advanced, remained stationary)"))
form("WHL", r"while (?:this|that|the bearer's|the bearer) (?:model|unit)? ?has (?:\d+|one|two|three)[- ]+(?:\d+ )?wounds? remaining,?")
form("WHL", r"(?:if|while) (?:the bearer|this model|it) has fewer than its starting number of wounds remaining,?")
form("WHL", r"(?:if|while) (?:the bearer|this model|this unit|one or more \w+ from your army(?: with this ability)?) (?:is|are) on the battlefield,?")
form("WHL", rf"if (?:this|your|that|the bearer's) unit is within {NAMED},?")
form("WHL", rf"if (?:this|your|that|it) unit is not within engagement range of (?:one or more|any) enemy units,?|if it is not within engagement range of (?:one or more|any) enemy units,?")
form("WHL", rf"(?:if|while) (?:this|your|that|the bearer's|the bearer|it) (?:unit|model)? ?is (?:wholly )?within range of (?:one or more|an) objective markers?(?: you control)?,?|while within range of an objective marker,?",
     needs("a unit's own objective-range condition (14.02) outside an attack's target"))
form("WHL", rf"if (?:your|this|that|the bearer's) unit is (?:a|an) (?:khorne|tzeentch|nurgle|slaanesh|chaos undivided|undivided|[a-z]+) unit,?|if (?:it|your unit) has the (?:khorne|tzeentch|nurgle|slaanesh|[a-z ]+) keyword,?",
     needs("a condition on the unit's own keywords (the Marks: 'if your unit is a KHORNE unit')"))
form("WHL", rf"(?:if|while) (?:this|your|that|the bearer's) unit is (?:below (?:half-strength|its starting strength)|battle-shocked),?",
     needs("a unit's own strength or battle-shock condition"))
form("WHL", rf"if (?:this|that|your|it) ?(?:unit|model)? is within {DIST} of (?:one or more )?{KW}(?:units?|models?)(?: from your army)?,?")
form("AUR", rf"while (?:an?|one or more) (?:friendly |enemy )?{KW}(?:units?|models?){EXCL} (?:from your army )?(?:is|are) within {DIST} of (?:this|the bearer|one or more|that) {KW}(?:models?|units?|bearer)(?: from your army)?(?: with this ability)?,?")
form("AUR", rf"(?:friendly|enemy) {KW}units within {DIST} of (?:this|the bearer's?) (?:model|unit|bearer)")
form("TRG", rf"at the (?:start|end) of {WHOSE} (?:{PHASE} phase|first battle round|battle round|turn|battle)(?: or {WHOSE} {PHASE} phase)?,?")
form("TRG", rf"at the start of (?:any|each|the first|the second|the third|each player's|your|your opponent's) (?:turn|battle round),?")
form("TRG", rf"(?:in|during) {WHOSE} {PHASE} phase(?: or {WHOSE} {PHASE} phase)?,?")
form("TRG", rf"(?:in|at the start of) the battle-shock step of {WHOSE} command phase,?", needs("a trigger at 08.03's Battle-shock step"))
form("TRG", rf"(?:each time|when|just after|after) {UNIT} (?:is|has been) selected to (?:shoot|fight)(?: or (?:shoot|fight))?(?: this phase)?,?")
form("TRG", rf"(?:after|just after) (?:this|that|your|it) ?(?:unit|model)? has shot,?")
form("TRG", rf"(?:each time|when|if|just after) (?:this|that|your|an enemy|an?|the) ?(?:{KW})?(?:unit|model) ends an? (?:normal|advance|fall back|normal, advance or fall back|normal or advance)? ?move(?: within {DIST} of (?:this|your) unit)?,?")
form("TRG", rf"(?:each time|when|if|just after) (?:this|that|your|an enemy|a friendly {KW}) ?(?:unit|model)? ends a charge move,?", needs("an ends_move trigger on a Charge move"))
form("TRG", rf"(?:each time|when|just after) (?:this|that|your|an enemy) ?(?:{KW})?(?:unit|model) (?:has )?fought,?|after resolving its attacks,?", needs("a has_fought trigger"))
form("TRG", rf"(?:each time|when|if|just after) (?:this|the bearer's|that|your) ?(?:{KW})?(?:unit|model|bearer) destroys (?:an? |one or more )?(?:enemy )?{KW}(?:units?|models?)(?: [^,]*)?,?|if one or more enemy units were destroyed by those attacks,?", needs("a destroyed trigger on the rule's own unit's kills"))
form("TRG", rf"(?:each time|when|just after) {NAMED} is destroyed,?")
form("TRG", rf"(?:each time|when|just after) an attack is allocated to (?:this|the bearer|a|that) (?:model|bearer)(?: in (?:your|this|that) unit)?,?")
form("TRG", rf"(?:each time|when|just after) (?:this|the bearer's|that|your|it|its) ?(?:unit|model)? is set up on the battlefield(?: using the deep strike ability| from (?:strategic )?reserves| after disembarking[^,]*)?,?", needs("a set-up trigger (ingress, Deep Strike, disembarking)"))
form("TRG", rf"(?:each time|when|if|just after) (?:this|that|a|the bearer) (?:model|unit)(?: in (?:this|your) unit)? is destroyed(?: by an? (?:melee|ranged) attack)?,?", needs("a destroyed trigger on the rule's own models"))
form("TRG", rf"(?:each time|when|just after) (?:an? )?enemy (?:{KW})?unit{EXCL} (?:within {DIST} of [^,]*? )?(?:falls back|is selected to fall back|declares a charge|is set up|fails a battle-shock test)[^,]*,?", needs("a trigger on an enemy unit's Fall Back, charge declaration, set-up or test"))
form("TRG", rf"(?:each time|when) (?:its|this|a friendly {KW}|that) ?(?:unit)? (?:within {DIST} of (?:that|this) model )?is targeted with (?:a|the) stratagem,?")
form("TRG", rf"(?:each time|when|if) (?:this|that|it|its|your) ?(?:unit)? makes {NAMED},?|(?:that|this) unit makes {NAMED},?")
form("TRG", r"after (?:deployment|both players have deployed their armies),?")
form("DUR", r"until the (?:end|start) of (?:the|your|your next|your opponent's next|that|this|the next) (?:phase|turn|battle|battle round|command phase|fight phase|shooting phase|movement phase)(?:'s fight phase)?,?")
form("DUR", r"until the attacking unit has finished making its attacks,?|for the rest of the battle,?|until the end of the battle,?")
form("LIM", r"\(?once per (?:battle round|battle|turn|phase)(?:,? per (?:unit|model|army))?\)?,?")
form("LIM", rf"{UNIT} cannot be selected for this ability more than once per (?:phase|turn)")
form("DEC", r"(?:you|it|this model|this unit|that unit|one unit from your army with this ability|one model from your army with this ability) can use (?:this ability|it)(?: when)?,?")
form("DEC", rf"(?:it|this unit|that unit) can (?:make|unleash|use) {NAMED}")
form("DEC", rf"you can unleash {NAMED}|you can (?=select|roll|re-roll|return|choose|change|target)")
form("DEC", r"(?:if|when) (?:you|it|they|that unit|your unit) (?:does|do),?|in which case,?|when doing so,?")

# ===== Stratagem WHEN and TARGET (STR) =================================================================================
form("STR", rf"^(?:start of |end of )?(?:{WHOSE} )?(?:{PHASE}|any) phase(?: or (?:{WHOSE} )?{PHASE} phase)?$")
form("STR", rf"(?:just after|after) an enemy unit has (?:selected its targets|shot)")
form("STR", rf"just after an enemy unit ends (?:a|an) (?:normal, advance or fall back|normal|advance|fall back|normal or advance) move")
form("STR", rf"(?:just after|when) {UNIT} (?:has been|is) selected to (?:shoot|fight)")
form("STR", rf"just after {UNIT} has shot")
form("STR", rf"just after {NAMED} is destroyed|just after an enemy unit is destroyed")
form("STR", rf"just before {UNIT} consolidates")
form("STR", rf"just after {UNIT} (?:has )?fought", needs("a has_fought trigger"))
form("STR", rf"just after {UNIT} (?:ends a charge move|has made a charge move)", needs("an ends_move trigger on a Charge move"))
form("STR", rf"just after {UNIT} (?:falls back|fell back|advances|has advanced|is selected to (?:make a normal|advance|fall back)[^,]*)", needs("a trigger on a unit's Advance or Fall Back"))
form("STR", rf"just after {UNIT} destroys (?:an? )?(?:enemy )?{KW}(?:units?|models?)", needs("a destroyed trigger on the rule's own unit's kills"))
form("STR", rf"(?:start|end) of the reinforcements step of {WHOSE} movement phase", needs("a trigger at the Reinforcements step"))
form("STR", rf"just after {UNIT} (?:has )?(?:declared? a charge|selects? (?:its|the) targets? of (?:a|its) charge)", needs("a trigger on a charge declaration"))
form("STR", rf"just after {UNIT} (?:fails|has failed|takes) an? (?:battle-shock|leadership) test", needs("a trigger on a test"))
form("STR", rf"just after an enemy model with the deadly demise ability[^,.]* is destroyed|just after {UNIT} is destroyed", needs("a destroyed trigger on an enemy model's Deadly Demise"))
form("STR", rf"just before {UNIT} makes a surge move", needs("a trigger before a surge move"))
form("STR", rf"^{UNIT}(?: (?:or|and) {UNIT})?(?=\s*\||\s*$)")
form("STR", rf"^(?:{DET} )?(?:other )?[a-z0-9'/\-,() ]+? (?:units?|models?)(?: from your army)?{EXCL}(?: (?:or|and) (?:{DET} )?(?:other )?[a-z0-9'/\-,() ]+? (?:units?|models?)(?: from your army)?{EXCL})?(?=\s*\||\s*$)")
form("STR", r"(?:that|which) (?:has|have) not been selected to (?:shoot|fight)(?: or (?:shoot|fight))? this phase")
form("STR", r"(?:that|which|and) (?:is|are) eligible to (?:shoot|fight)")
form("STR", r"(?:that|which) was selected as the target of one or more of the attacking unit's attacks")
form("STR", rf"(?:and )?(?:that is |is )?not within engagement range of (?:one or more|any) enemy units")
form("STR", rf"(?:that|which) (?:is|are) within {DIST} of (?:that enemy unit|that enemy model|your {NAMED}|{NAMED})")
form("STR", rf"(?:that|which) (?:is|are) within engagement range of (?:one or more enemy units|your {NAMED}|{NAMED}|that enemy unit)")
form("STR", rf"(?:that|which) (?:is|are) within {NAMED}")
form("STR", rf"or one other {KW}units?(?: from your army)?")
form("STR", rf"(?:that|which) (?:is|are) (?:wholly )?within {DIST} of (?:one or more|a|an) [a-z' ]+(?:markers?|models?|units?)",
     needs("a TARGET within range of another thing (markers, other units)"))

# ===== Do: modify (MOD) ===============================================================================================
form("MOD", rf"(?:add|subtract) (?:\d|one) (?:to|from) (?:the |that |those |each of those |all )?{ROLLW}(?: (?:and|or) {ROLLW})* (?:rolls?|tests?)(?: made for (?:that|this|your|the bearer's) (?:unit|model))?(?: as well)?(?: \(to a maximum of [^)]*\))?",
     lambda m: HAS if re.search(r"\b(?:hit|wound|charge)\b", m.group(0)) and not re.search(r"advance|battle-shock|leadership|save|desperate|hazardous", m.group(0)) else needs("a modifier to the " + re.search(ROLLW, m.group(0)).group(0) + " roll"))
form("MOD", rf"(?:add|subtract) (?:\d+|one) (?:to|from) (?:the |that |this |its )?(?:model's |unit's |weapon's )?{CHARS} characteristics?(?: of {UNIT}| of (?:that|the) attack| of (?:melee |ranged )?weapons equipped by (?:models in )?{SUBJ}| of (?:that|this|the bearer's) (?:{KW})?model's (?:melee |ranged )?weapons| of {SUBJ}(?:'s)? (?:melee |ranged )?weapons)?(?: by (?:\d|one))?",
     lambda m: needs("a modifier to W (D-148 decision 6)") if re.search(r"\bwounds\b", m.group(0)) else (needs("a modifier to a weapon's Range") if "range" in m.group(0) else HAS))
form("MOD", rf"(?:improve|worsen) (?:the )?{CHARS}(?: characteristics?)?(?: of {UNIT}| of (?:that|the) attack| of (?:melee |ranged )?weapons equipped by (?:models in )?{SUBJ}| of (?:that|this|the bearer's) (?:{KW})?model's (?:melee |ranged )?weapons| of {SUBJ}(?:'s)? (?:melee |ranged )?weapons)?(?: by (?:\d|one))?")
form("MOD", rf"(?:{SUBJ}(?:'s)? (?:ranged |melee )?attacks )?(?:have|has|gets?) [+-]\d ?(?:s|ap|d|a|t|strength|damage|attacks)(?: and [+-]\d ?(?:s|ap|d|a))?|^[+-]\d (?:s|ap|d|a|bs|ws|attacks|strength)$|(?:have|has) [+-]\d to (?:hit|wound|charge) rolls")
form("MOD", rf"(?:add|subtract) \d\" to (?:the )?(?:move characteristic|range characteristic|move)(?: of [a-z ]*)?")
form("MOD", rf"(?:change|set) the (?:attacks|damage|strength) characteristic of (?:that attack|{UNIT}|[a-z ]*weapons[a-z ]*) to \d+")
form("MOD", rf"halve the (?:objective control|damage|move) characteristic of [^.,]*|halve the damage", needs("halving a value (02.02.01's divide on a model value or D)"))
form("MOD", rf"the damage characteristic of that attack is (?:reduced to|changed to) 0|change the damage characteristic of that attack to 0")
form("MOD", rf"(?:have|has) an? \d\+ invulnerable save(?: against (?:ranged|melee) attacks)?",
     lambda m: HAS if "against" not in m.group(0) else needs("an invulnerable save against one attack type"))
form("MOD", rf"(?:while a friendly {KW}unit is within {DIST} of (?:this model|the bearer), )?that unit is within (?:your army's )?{NAMED}")
form("MOD", rf"(?:the selected units|that unit|those units) (?:are|is) always considered to be within {NAMED}", needs("a selected unit treated as within an aura"))
form("MOD", rf"(?:each time|when) (?:that|this) unit takes a battle-shock test, take that test on 3d6 instead of 2d6|take that test on 3d6")
form("MOD", rf"that {KW}unit is said to be within {NAMED}(?: of that model)?(?: and of your army)?")
form("MOD", rf"{SUBJ}(?:'s)? (?:ranged |melee )?attacks (?:have|has|gain):?(?=\s*\||\s*$)")

# ===== Do: grant (GRT), critical (CRT), cover (CVR), ignore (IGN), reminders (REM) ====================================
form("GRT", rf"(?:that attack|those attacks|{SUBJ}(?:'s)? (?:ranged |melee )?(?:attacks|weapons)|(?:ranged |melee )?weapons equipped by (?:models in )?{SUBJ}|(?:ranged |melee )?weapons equipped by models in (?:any of )?(?:those|the) selected units|[a-z ,\-]+ equipped by models in (?:this|that|your) unit|this model's [a-z \-]+|the bearer's [a-z \-]+|its (?:ranged |melee )?weapons) (?:has|have|gains?) (?:the )?{WAB}(?:(?:,| and|, and|or) {WAB})*(?: abilit(?:y|ies))?", wab_status)
form("GRT", rf"{SUBJ}(?: and its unit)? (?:has|have|gains?) (?:the )?(?:feel no pain \d\+|stealth|fights first)(?: ability)?")
form("GRT", rf"{SUBJ} (?:has|have|gains?) (?:the )?(?:lone operative|deep strike|infiltrators|scouts \d+\"|deadly demise [^ ]+|hover|firing deck \d+|leader)(?: ability)?",
     lambda m: needs("a grant of the core ability " + re.sub(r".*(?:has|have|gains?) (?:the )?", "", m.group(0)).replace(" ability", "")))
form("GRT", rf"{SUBJ} (?:has|have|gains?) (?:the )?(?:{KW})?keyword|^this model has (?:psyker|[a-z]+)$")
form("GRT", rf"select either the {WAB} or {WAB} ability|^{WAB}(?: and {WAB})?$", wab_status)
form("CRT", rf"(?:an|a|each|any) unmodified (?:successful )?(?:hit|wound) roll of \d\+ scores a critical (?:hit|wound)")
form("CRT", rf"(?:on|each time|if) a critical (?:hit|wound)(?: is scored)?,", needs("an effect on a critical hit or wound (beyond [LETHAL HITS] and the like)"))
form("CVR", rf"{SUBJ} (?:has|have) the benefit of cover(?: against [a-z ]+)?")
form("CVR", rf"(?:that|this) (?:enemy )?unit cannot have the benefit of cover", needs("removing the benefit of cover"))
form("IGN", rf"(?:you can )?ignore any or all modifiers to (?:the |that attack's |its |this model's )?[a-z ,]+?(?:characteristics?|rolls?|tests?)(?: and any or all modifiers to (?:the |that attack's |its )?[a-z ,]+?(?:characteristics?|rolls?))?(?: of (?:that|the) (?:weapon|attack))?")

# ===== Do: re-roll (RRL), roll change (RCH) ===========================================================================
form("RRL", rf"(?:you can )?re-roll one {ROLLW}(?: roll| throw)?(?:(?:,|, or| or) one {ROLLW}(?: roll| throw)?)*(?: made for (?:the bearer|this model|the bearer's unit))?")
form("RRL", rf"(?:you can )?re-roll (?:the |a |that |one |each )?(?:{ROLLW})(?:(?:,| and| or|, or) (?:one )?(?:{ROLLW}))* (?:rolls?|throws?)?(?: of 1| 1)?(?: made for (?:the bearer|this unit|the bearer's unit|this model|your unit))?(?: instead| as well)?(?: and you can re-roll the {ROLLW} roll)?",
     lambda m: HAS if not re.search(r"leadership|desperate|hazardous|deadly demise|psychic|feel no pain", m.group(0)) else needs("a re-roll of " + m.group(0)))
form("RRL", rf"(?:you can )?re-roll (?:advance and charge|advance|charge) rolls made for {SUBJ}")
form("RCH", rf"(?:you can )?change the result of (?:one|that) (?:hit |wound |save |advance |charge )?roll to (?:an unmodified )?\d|after a hit roll, a wound roll or a saving throw is made for (?:this|the bearer's?) (?:model|unit|bearer),?")

# ===== Do: tests (TST), mortal wounds (MW), CP, rolls (D6) ===========================================================
form("TST", rf"(?:it |{UNIT}(?: on the battlefield)? )?(?:must |to |first )?(?:first )?take an? (?:battle-shock|leadership) tests?(?: before any effects of {NAMED} are resolved)?(?:,? (?:subtracting|adding) (?:\d|one) (?:from|to) (?:that|the) tests?)?(?: as a result)?")
form("TST", rf"(?:if|when) (?:that|the) test is (?:failed|passed),?|if it (?:fails|passes)(?: that test)?,?|(?:subtracting|adding) (?:\d|one) (?:from|to) the result|each time (?:an? enemy unit|that unit) takes such a battle-shock test,?|subtract (?:\d|one) from that test")
form("TST", rf"(?:must )?take desperate escape tests?", needs("Desperate Escape tests forced by a rule"))
form("MW", rf"(?:{UNIT} |{SUBJ} )?(?:within {DIST} of [a-z ]+ )?suffers? {NUM} mortal wounds?")
form("MW", rf"inflict {NUM} mortal wounds? on {UNIT}|these mortal wounds are inflicted by a psychic attack|this is a psychic attack")
form("CP", r"you gain (?:\d+|one|a) ?cp|gain \d+ ?cp|you gain \d command points?")
form("CP", rf"(?:that|this) stratagem costs? \d+ ?cp less|reduce the cp cost of (?:that|this) (?:use of (?:that|the) )?stratagem by \d ?cp|(?:that|the) use (?:of that stratagem )?is -?\d ?cp")
form("CP", rf"increase the cp cost of [^.]* by \d ?cp", needs("a cost increase on the opponent's stratagem (15.01.01)"))
form("CP", rf"you can target {SUBJ} with the [a-z \-]+ stratagem(?: for 0 ?cp)?[^.]*", needs("a core stratagem's use changed for a unit (cost, once per phase)"))
form("D6", rf"(?:you can )?roll (?:one|a) d6(?: for (?:each|that|every) [a-z ]+?(?: within {DIST} of (?:this|that) (?:model|unit))?)?(?:,? adding \d to the result if [^:,]*)?")
form("D6", rf"for each (?:\d\+|\d)(?: or (?:\d\+|\d))?,?|on (?:a )?(?:\d\+|\d-\d|\d)(?: or (?:\d\+|\d))?,?")

# ===== Do: heal (HEAL), move and eligibility (MOV), fight on death (FOD), select (SEL) ================================
form("HEAL", rf"{UNIT}?(?:{SUBJ} )?regains? (?:up to )?{NUM} lost wounds?|{SUBJ} heals? {NUM} wounds?")
form("HEAL", rf"(?:you can )?returns? (?:up to )?{NUM} destroyed {KW}models? to (?:{UNIT}|each of the selected units|that unit)|(?:one|up to {NUM}) destroyed (?:{KW})?models?{EXCL} (?:is|are) returned to {SUBJ}(?: with (?:its|their) full wounds remaining)?")
form("MOV", rf"(?:each time {SUBJ} consolidates, )?models in it can move an additional \d\" as long as (?:your|its|that) unit can end that move within engagement range of (?:one or more )?enemy units|instead of making that consolidation move, it can make a normal move of up to \d\"")
form("MOV", rf"{SUBJ} can (?:immediately )?make a normal move of up to {NUM}\"?|(?:it )?can make a normal move of up to {NUM}\"?")
form("MOV", rf"{SUBJ} is (?:still )?eligible to (?:shoot|declare a charge|shoot and declare a charge)(?: \(?and declare a charge\)?)? in a turn in which it (?:advanced or fell back|advanced|fell back)")
form("MOV", rf"{SUBJ} can (?:shoot|declare a charge|shoot and declare a charge) (?:in a turn in which it|even if it) (?:advanced or fell back|advanced|fell back)")
form("MOV", rf"select up to (?:one|two|three|\d) {KW}units from your army and redeploy (?:them|all of those units)|(?:you can )?set those units up in strategic reserves(?: if you wish)?(?:, regardless of how many units are already in strategic reserves)?")
form("MOV", rf"{SUBJ} is not eligible to (?:declare a charge|shoot|fight)", needs("an eligibility removed (not eligible to charge or shoot)"))
form("MOV", rf"{SUBJ} must remain stationary", needs("forcing an enemy unit to Remain Stationary"))
form("MOV", rf"(?:add|subtract) \d\" to (?:the distance|pile-in and consolidation moves|pile-in moves)", needs("a modifier to pile-in and consolidation distances"))
form("MOV", rf"(?:it|{SUBJ}) can be set up anywhere on the battlefield that is more than \d+\" horizontally (?:away )?from all enemy (?:units|models)", needs("a set-up permission (Deep Strike-like) from a rule"))
form("MOV", rf"remove {SUBJ} from the battlefield and place it into strategic reserves", needs("a rule that removes a unit into strategic reserves (20.02)"))
form("MOV", rf"{SUBJ} can (?:move|be moved) (?:over|through) [^.]*", needs("a movement permission (over models or terrain)"))
form("SEL", rf"(?:you can )?select (?:one|up to (?:two|three|\d)|that|one other|a new) (?:other )?(?:friendly |enemy )?{KW}units?{EXCL}(?: from (?:your|your opponent's) army)?(?: within {DIST} of (?:and visible to )?(?:this|your|the bearer's|that) (?:model|unit|bearer)(?:'s unit)?(?: and visible to (?:this|your|that) (?:model|unit))?)?(?: that is visible to (?:this|your) (?:model|unit))?(?: hit by one or more of those attacks)?(?: to be (?:your|its) {NAMED})?,?")
form("SEL", rf"select one of the following(?: abilities for that unit's weapons to gain| abilities| effects| to be active [^:]*| hyper-adaptations[^:]*)?:?|do one of the following:?")
form("SEL", rf"(?:that|the selected) (?:enemy )?unit is (?:considered to be )?(?:your|its) {NAMED}|select one {NAMED}|you cannot select the same {NAMED} you selected[^.]*|that {NAMED} is active for those selected units in addition to any other that may be active for your army")

BOILER = [
    re.compile(rf"^{KW}(?:model|unit|character|infantry|psyker)s?(?: or {KW}(?:model|unit))?{EXCL} only\.?$"),
    re.compile(r"^(?:designer's note|example|note)[: ].*$"),
    re.compile(r"^(?:[a-z\-' ]{1,30})$"),  # a heading or an option's name on its own line (two to four words)
]
HEADING = re.compile(r"^(?:\d(?:-\d)? - )?(?:[a-z\-']+ ?){1,4}(?:\((?:aura|psychic|aura, psychic)\))?$")

STOP = set("""and or then the a an that it its this in to of as well instead also each time if one which their
in addition additionally but with for be is are by from at on until all any can so such""".split())


def cut(s: str, used: list) -> str:
    changed = True
    while changed:
        changed = False
        for block, rx, st in F:
            m = rx.search(s)
            if not m or m.end() == m.start():
                continue
            status = st(m) if callable(st) else st
            used.append((block, status, m.group(0)))
            s = s[: m.start()] + " | " + s[m.end():]
            changed = True
    return s


def residue_words(s: str) -> list:
    words = re.findall(r"[a-z0-9\"+\-']+", s)
    return [w for w in words if w not in STOP and not re.fullmatch(r"[\-\"'+]+", w)]


def split_sentences(t: str) -> list:
    out = []
    for line in t.split("\n"):
        line = line.strip(" -\t")
        if not line:
            continue
        for s in re.split(r"(?<=[.;!])\s+|(?<=:)\s+(?=[a-z\[])", line):
            s = s.strip(" .;:-")
            if s:
                out.append(s)
    return out


def stratagem_parts(t: str) -> list:
    parts = re.split(r"\b(when|target|effect|restrictions?):\s*", t)
    out, cur = [], None
    for p in parts:
        if p in ("when", "target", "effect", "restriction", "restrictions"):
            cur = p
            continue
        if cur and p.strip():
            if cur in ("when", "target"):
                out.append((cur, p.strip(" .\n")))
            else:
                out.extend((cur, s) for s in split_sentences(p))
    return out


def read(rule: dict) -> dict:
    t = normalise(rule["text"] or "")
    parts = stratagem_parts(t) if rule["kind"] == "stratagem" else [("text", s) for s in split_sentences(t)]
    sentences = []
    options = "one of the following" in t or "either the" in t or "roll one d6" in t or "d6 table" in t or "select one" in t
    for where, s in parts:
        if BOILER[0].match(s) or BOILER[1].match(s):
            continue
        if options and HEADING.match(s) and where != "when":
            continue  # an option's name (D-153: choose's named options)
        used: list = []
        pieces = [p.strip(" ,.") for p in re.split(r",\s*(?=just after|just before|when a|at the)", s)] if where == "when" else [s]
        left = []
        for p in pieces:
            left += residue_words(cut(p, used))
        sentences.append({"where": where, "text": s, "forms": used, "left": left})
    read_ok = [x for x in sentences if not x["left"] and x["forms"]]
    missing = sorted({st for x in sentences for _, st, _ in x["forms"] if st != HAS})
    if not sentences:
        verdict = "empty"
    elif len(read_ok) == len(sentences):
        verdict = "whole" if not missing else "read_block_missing"
    elif any(x["forms"] for x in sentences):
        verdict = "in_part"
    else:
        verdict = "not_at_all"
    blocks = sorted({b for x in sentences for b, _, _ in x["forms"]})
    share = (sum(len(x["text"]) for x in read_ok) / max(1, sum(len(x["text"]) for x in sentences)))
    return {"verdict": verdict, "blocks": blocks, "missing": missing, "read_share": round(share, 3),
            "sentences": sentences}


# M170 (D-177): the "needs" a form names that batch 4.2 built (M158-M168b), by the record format's parser
# (src/core/state/rule_record.cpp): the conditions (M158), the triggers (M159), reserves, set-up and moves (M160), the
# grants, saves, cover, eligibility and cost changes (M161), the Marks' keyword condition (M162), the Leadership re-roll
# (M164), an aura always reached (M166), Deadly Demise and the surge trigger (M168, M168b).
BUILT_BY_M169 = {
    "an attack's target condition (below Starting/Half-strength, battle-shocked)",
    "a 'this turn' condition (charged, advanced, remained stationary)",
    "a unit's own objective-range condition (14.02) outside an attack's target",
    "a condition on the unit's own keywords (the Marks: 'if your unit is a KHORNE unit')",
    "a unit's own strength or battle-shock condition",
    "a trigger at 08.03's Battle-shock step",
    "an ends_move trigger on a Charge move",
    "a has_fought trigger",
    "a destroyed trigger on the rule's own unit's kills",
    "a set-up trigger (ingress, Deep Strike, disembarking)",
    "a destroyed trigger on the rule's own models",
    "a trigger on an enemy unit's Fall Back, charge declaration, set-up or test",
    "a trigger on a unit's Advance or Fall Back",
    "a trigger at the Reinforcements step",
    "a trigger on a charge declaration",
    "a trigger on a test",
    "a destroyed trigger on an enemy model's Deadly Demise",
    "a trigger before a surge move",
    "a TARGET within range of another thing (markers, other units)",
    "a modifier to W (D-148 decision 6)",
    "halving a value (02.02.01's divide on a model value or D)",
    "an invulnerable save against one attack type",
    "a selected unit treated as within an aura",
    "an effect on a critical hit or wound (beyond [LETHAL HITS] and the like)",
    "removing the benefit of cover",
    "Desperate Escape tests forced by a rule",
    "a cost increase on the opponent's stratagem (15.01.01)",
    "a core stratagem's use changed for a unit (cost, once per phase)",
    "an eligibility removed (not eligible to charge or shoot)",
    "forcing an enemy unit to Remain Stationary",
    "a modifier to pile-in and consolidation distances",
    "a set-up permission (Deep Strike-like) from a rule",
    "a rule that removes a unit into strategic reserves (20.02)",
    "a movement permission (over models or terrain)",
}
# The rolls a record modifies after M169 (M160's Advance roll, M158's tests, M160's Desperate Escape) and re-rolls
# (M164's Leadership); a save, hazard, Feel No Pain or Deadly Demise roll's modifier and a weapon's Range still wait.
MODIFIED_ROLLS_M169 = {"hit", "wound", "charge", "advance", "battle-shock", "leadership", "desperate escape"}
REROLLS_M169 = {"leadership"}
# The weapon and core abilities a record grants after M169 (M161, D-167: G1, G2).
GRANTABLE_M169 = GRANTABLE | {"precision", "hazardous", "anti-x", "indirect fire", "pistol", "close-quarters"}
CORE_GRANTS_M169 = {"feel no pain", "stealth", "fights first", "lone operative", "infiltrators", "scouts", "deep strike"}


# M183 (D-209): what batch 4.3 (M173-M182b) built of the forms' "needs", each checked against the record format's
# parser: [BLAST] and [CLEAVE] granted (M174b, D-189 WA1: `grantable`) and a ranged weapon's Range modified (WA3,
# `ModifiedValue::Range`), and a hazard roll re-rolled or modified (RR1 and the hazard modifier: `RecordRoll::Hazard`,
# `record_hazard_modifier`; a Desperate Escape test is a hazard roll, 09.07, so its re-roll is one too). Still missing
# after M182b: a psychic roll's modifier, [RAPID FIRE], [MELTA], [TORRENT] and [SUPA-HAZARDOUS] granted, Deadly Demise
# granted.
BUILT_BY_M182 = BUILT_BY_M169 | {"a modifier to a weapon's Range"}
GRANTABLE_M182 = GRANTABLE_M169 | {"blast", "cleave"}
MODIFIED_ROLLS_M182 = MODIFIED_ROLLS_M169 | {"hazardous"}
REROLLS_M182 = REROLLS_M169 | {"hazardous", "desperate escape"}


def built_by_m169(status: str, version: str = "m169") -> bool:
    """M170 (D-177): whether a "needs: ..." status names a block that exists after M169 (M183: or after M182b)."""
    need = status[len("needs: "):]
    if need in (BUILT_BY_M182 if version == "m182" else BUILT_BY_M169):
        return True
    m = re.fullmatch(r"a grant of \[(.*)\]", need)
    if m:
        grantable = GRANTABLE_M182 if version == "m182" else GRANTABLE_M169
        return all(n in grantable for n in m.group(1).split(", "))
    m = re.fullmatch(r"a grant of the core ability (.*)", need)
    if m:
        name = re.sub(r"\s+\d.*$|\s+\d+\+.*$", "", m.group(1)).strip(" .")
        return any(name.startswith(g) for g in CORE_GRANTS_M169)
    m = re.fullmatch(r"a modifier to the (.*) roll", need)
    if m:
        return m.group(1) in (MODIFIED_ROLLS_M182 if version == "m182" else MODIFIED_ROLLS_M169)
    m = re.fullmatch(r"a re-roll of (.*)", need)
    if m:
        if version == "m182":
            return any(r in m.group(1) for r in REROLLS_M182) and not re.search(
                r"deadly demise|psychic|feel no pain", m.group(1))
        return any(r in m.group(1) for r in REROLLS_M169) and not re.search(
            r"desperate|hazardous|deadly demise|psychic|feel no pain", m.group(1))
    return False


def as_of(row: dict, version: str) -> dict:
    """The row's verdict with the blocks of `version` ("m151": as M155 measured; "m169": batch 4.2's blocks too; "m182":
    batch 4.3's too)."""
    if version == "m151":
        return row

    def built(status: str, text: str) -> bool:
        # A modifier's "needs" names only the first roll its match names ("add 1 to hit and save rolls" reads "the hit
        # roll"), so every roll the matched text names must be one a record modifies after M169.
        if not built_by_m169(status, version):
            return False
        if status.startswith("needs: a modifier to the ") and status.endswith(" roll"):
            rolls = MODIFIED_ROLLS_M182 if version == "m182" else MODIFIED_ROLLS_M169
            return all(w in rolls for w in re.findall(ROLLW, text))
        return True

    missing = sorted({st for x in row["sentences"] for _, st, text in x["forms"] if st != HAS and not built(st, text)})
    verdict = row["verdict"]
    if verdict == "read_block_missing" and not missing:
        verdict = "whole"
    return dict(row, verdict=verdict, missing=missing)


def run_read(corpus_path: str, out_dir: str, cats: list, version: str = "m151", not_applied: bool = False) -> None:
    corpus = json.load(open(corpus_path, encoding="utf-8"))
    rows, seen = [], {}
    for r in corpus:
        if r["kind"] == "core_ability" or r["status"] == "engine" or not r["text"]:
            continue
        if cats and r["catalogue"] not in cats:
            continue
        if not_applied and r["status"] != "not_applied":
            continue
        if r["hash"] not in seen:
            seen[r["hash"]] = as_of(read(r), version)
        rows.append(dict(r, **seen[r["hash"]]))
    Path(out_dir).mkdir(parents=True, exist_ok=True)
    json.dump(rows, open(f"{out_dir}/reader_rows.json", "w", encoding="utf-8"))
    distinct: dict = {}
    for r in rows:
        distinct.setdefault(r["hash"], r)
    print("distinct texts", len(distinct), dict(collections.Counter(r["verdict"] for r in distinct.values())))
    bykind = collections.defaultdict(collections.Counter)
    for r in distinct.values():
        bykind[r["kind"]][r["verdict"]] += 1
    for k, v in sorted(bykind.items()):
        print(" ", k, dict(v))
    miss = collections.Counter(m for r in distinct.values() for m in r["missing"])
    print("missing blocks:")
    for m, n in miss.most_common(40):
        print(f"  {n:4} {m}")


if __name__ == "__main__":
    if sys.argv[1] == "corpus":
        build_corpus(sys.argv[2])
    else:
        args = sys.argv[2:]
        version = "m151"
        if args[:1] == ["--as-of"]:
            if args[1] not in ("m151", "m169", "m182"):
                sys.exit("--as-of is m151, m169 or m182")
            version, args = args[1], args[2:]
        not_applied = args[:1] == ["--not-applied"]
        if not_applied:
            args = args[1:]
        run_read(args[0], args[1], args[2:], version, not_applied)
