# VibeHammer: Warhammer 40,000 11th Edition Rules Engine

A deterministic C++20 rules engine for Warhammer 40k 11th Edition, with a 2D top-down Windows client.
V1 (M0–M13): Intercessor Squad vs Termagants, hotseat on a 24"x24" board, following the real core rules.
Since then: a bot opponent (D-054; one level since M85, D-085), the 60"x44" Strike scenario (D-064), the 44"x60"
rosters scenario with oval bases and a points result (D-074, D-076), custom battles with an army builder and
hand deployment (D-079, D-081, D-082), army-level teamwork for the bot (D-083), and objectives with a mission of our
own, scored in VP (14.02, D-084), which the bot plays for since M87 (D-086), and 2D terrain (13, D-087–D-089: areas
and features, cover, Hidden, obscuring and solid walls) on the objective battlefield, the default scenario since M88,
which the bot plays for cover since M89 (D-090). M90 added Objective Consolidation and [IGNORES COVER] (D-091), M91
the bot's terrain and objective play in every phase behind weight keys, off by default (none measured better, D-092),
M92 the app-only rules audit (D-093): the scraped app text in `docs/gdmissions/` overrides the AI-sourced wording, and
M93 its open items (D-094): per-weapon new targets in the client, 40 mm objective markers (14.01.01) on the objective
scenario, and Gone to Ground in the bot's move score behind a key, off by default. M94 made every dice roll a decision
of its roller's (D-095): the engine stops at each, a human presses Roll on its card (dice pop-ups on), the game session
makes the rest, and saves and replays record each roll as a step (format 2). M95 added reaction windows and the first
stratagems (D-096): a side that can use a stratagem there is asked just after one of its rolls (Command Re-roll, 15.02)
or just before a battle-shock roll (Insane Bravery, 15.04), spending CP (15.01); a random D is rolled per attack, and
saves and replays record each answer (format 3). The bot plays Command Re-roll by default (it measured better) and
Insane Bravery behind a key, off. M96 added the opponent-turn stratagems (D-097), in windows that follow no roll: Fire
Overwatch with snap shooting at the end of the opponent's Movement phase (15.08, 15.09), Heroic Intervention at the end
of their Charge phase (15.11), Counteroffensive just after one of their units has fought (15.12); objective control is
determined on entering a phase's end (14.02.01), and saves and replays record the new answers (format 4). The bot plays
Fire Overwatch by default (it measured better), Heroic Intervention and Counteroffensive behind keys, off. M97 added the
own-turn stratagems that end in mortal wounds (D-099): Explosives at the Shoot step (15.05) and Crushing Impact just
after a charge move (15.06), each with a step that selects a model and an enemy unit, its roll and its mortal wounds
(06.02), the enemy's first; saves and replays record the new window (format 5). The bot plays both behind keys, off
(neither measured better). M98 picks that model and enemy unit on the board, and the bot's charge planning prices
Crushing Impact behind its key, through a read-only forecast of a window's refusal (D-100). M99 started the roadmap's
Phase 1 (finish the core rules), a batch the user asked Claude to work through without questions (`PLAN.md`; each
milestone's own decisions are marked in its decision file): [ANTI-X Y+], [DEVASTATING WOUNDS], [MELTA X] and [LANCE]
(D-101), where a critical wound's mortal wounds are inflicted on one model after the batch's normal damage (06.02).
M100 added [LETHAL HITS], [PSYCHIC], [CLEAVE X], [ONE SHOT] (a model's own weapon is spent once selected) and the
keyword-conditioned abilities of 24.01 (D-102); no weapon on the datasheets in `data/units/` is refused any more.
M101 added Indirect Shooting (10.07) for [INDIRECT FIRE] weapons, a fifth shooting type, and [PRECISION], a decision of
the attacker's at the start of the Allocation Order step (D-103); with it every weapon ability of section 24 is in.
M102 took the weapon leftovers (D-104): a random X ([SUSTAINED HITS D3] rolled per critical hit once the hit rolls stand,
[RAPID FIRE D3] per weapon with its A), a melee weapon's random A rolled after Select Weapons and before Select Targets,
and 24.23's choice with [DEVASTATING WOUNDS] as a decision of the attacker's; no profile is refused for a core ability.
M103 made the unit core abilities data (D-105): the fetch tool reads their X from BSData's name modifiers ("Deadly
Demise D3", "Scouts 8\"") and drops an ability hidden for the bare datasheet (Chameleonic Stealth), and core parses each
core ability's name into a typed ability beside its text, with 24.02's duplicated abilities as queries; none is applied.
M104 applied the first two (D-106): Feel No Pain (24.12), a D6 per wound a model would lose as its player's RollDice
step, and Deadly Demise (24.08), a destroyed model's D6 once the attacking unit's attacks are resolved (app 05.04.04)
and on a 6 the mortal wounds on every unit within 6"; an unreadable instance is refused at load. Saves and replays keep
format 5. M105 applied three more (D-107): Stealth (24.33, the benefit of cover against every ranged attack), Lone
Operative (24.24, not visible to enemy models beyond X" and no [INDIRECT FIRE] target from there; the highest X, app
24.24.01, bounded to 9"-30", app 02.02.01) and Fights First from a datasheet (24.13, in 12.04's Fights First step with
a charger's); no datasheet of ours has any of the three. M106 added the Resolve Pre-battle Abilities step after
deployment (D-108): each unit with Scouts X" (24.31) wholly within its zone can make a scout move of up to X" ending more
than 8" from every enemy unit (24.32), the players alternating one unit at a time from the first-turn player (FAQ Q54),
and Infiltrators (24.20) lets a unit be set up anywhere more than 8" from the enemy zone and units; the Genestealers'
Scouts 8" meet the step, so saves and replays are format 6 (older files skip the scout moves). The bot makes scout
moves by default when its side takes the first turn (`scout`, it measured better) and places Infiltrators behind a
key, off (`infiltrate`). M107 added Leader, Support and attached units (D-109): before the battle a leader or support
unit is attached to a bodyguard unit its datasheet lists (BSData's, read by the fetch tool into `"bodyguards"`), in the
army builder or a scenario's `"attached_to"`, and plays as one unit (`Unit::attached`): the bodyguard's T (19.02), the
leader's own CHARACTER group last (05.03) and [PRECISION]'s pick, keywords and core abilities per model (19.03, 19.04),
D-076's points per part; saves and replays keep format 6. The bot attaches its list's free leaders before a custom
battle by default (`attach`, it measured better). M108 added actions (16.01, D-110): an action is data (its card in
`GameState::actions`, a scenario's `"actions"` block; no shipped scenario has one, so the tests use test-only actions),
started at the Shoot step as its player's decision (`StartAction`, beside the Shoot templates), completed immediately or
in the End of Turn step, and not completed after a move (excluding pile-in and consolidation moves), leaving the
battlefield or battle-shock; 10.04-10.07 and 15.09 After Shooting bar starting one until the end of the phase; saves
and replays keep format 6; the bot performs none. M109 made 14.03 Secured Objectives more than state (D-111): a rule
that secures is data (`GameState::secure_rules`, a scenario's `"secure_rules"` block: "at the end of your <phase>
phase, if this unit is controlling an objective, that objective is secured", by keywords and an army's side; no shipped
scenario has one, so the tests use test-only rules), applied just after that phase's control check (14.02.01, FAQ
Q19), and a secured objective is lost when the opponent's level of control is greater at the end of a phase; saves and
replays keep format 6; the bot reads secured objectives behind a key, off (`secured`). M110 added strategic reserves
(20, D-112): a scenario's or army list's unit placed in reserves with the army (`"reserves"`, at most 50% of the
scenario's `"points_limit"`) is not on the battlefield (`GameState::reserves`) and from battle round 2 makes an ingress
move in its player's Move Units step, a set-up (`DeployUnit`) wholly within 6" of the battlefield edges, more than 8"
from the enemy and not in the opponent's zone before battle round 3 (24.09 Deep Strike: anywhere more than 8" away), or
stays; those left at the end of battle round 3 are destroyed; 15.07 Rapid Ingress in the End of Movement window, 24.31
Scouts' set-up from reserves, [HEAVY]'s set-up clause; saves and replays keep format 6. The bot brings its reserves in
by the move score, and places Deep Strike units in reserves (`reserves`) and plays Rapid Ingress (`rapid_ingress`)
behind keys, both off (neither measured better). M111 added transports (18) with Firing Deck (24.14, D-113): a
datasheet's `"transport"` block gives a one-model TRANSPORT its capacity (no datasheet of ours has one, so the tests use a
test-only stand-in, `tests/data/units/m111_stand_in_transport.json`); a scenario's or list's unit starts embarked
(`"embarked_in"`, `GameState::embarked`, not on the battlefield); a unit embarks just after a normal, advance or
fall-back move (the `Embark` decision); the Move Units step waits for embarked units, which stay or make a disembark
move (`StartDisembark`: Rapid after the transport's normal or ingress move, Tactical then a normal or advance move,
Combat with hazard rolls), a set-up (`DisembarkSetUp`); a destroyed transport's units make an emergency disembark once
the attacks are resolved and before its Deadly Demise (`EmergencyDisembark`); Firing Deck lends embarked models'
weapons to the transport model for its attacks; transports go into strategic reserves with their passengers; a
DEDICATED TRANSPORT carrying Scouts units makes a scout move. Saves and replays keep format 6. The bot disembarks at
once and never embarks; riding (`ride`) is behind a key, off. M112 added the last core stratagems (D-114): Epic
Challenge (15.03) in a window just after a friendly unit is selected to fight (a CHARACTER model selected with it, its
melee weapons with [PRECISION] until the end of the phase) and Smokescreen (15.10) at the start of the opponent's
Shooting phase (the benefit of cover against attacks at the SMOKE unit, or at a unit one of whose models it stops being
fully visible; no datasheet of ours has SMOKE, so the tests use a stand-in, `tests/data/units/m112_stand_in_smoke.json`);
saves and replays are format 7 (older files decline both windows). The bot plays both behind keys, off
(`epic_challenge`, `smokescreen`). M113 added flying and surging in 2D (D-115): a FLYING unit (one with a FLY model)
selected to make a normal, advance or fall-back move, or that declares a charge (a heroic one too), first declares whether
it takes to the skies (21.03, `TakeToTheSkies`, before its roll: FAQ Q57); if it does the move's maximum distance is 2"
less (24.17 Hover: not; FAQ Q59: a charge's targets within the reduced distance) and each FLY model passes every model and
terrain feature, still not ending on one (heights stay `TODO(z)`); a rule that allows a surge move is data
(`GameState::surge_rules`, a scenario's `"surge_rules"` block, the app's "when an enemy unit has shot" form; none shipped),
offered once the shooting unit's attacks are resolved (`SurgeMove`), at the closest enemy unit after its distance roll
(`RollKind::Surge`), each moved model ending closer to it (21.02). No datasheet of ours has FLY, Hover or a surge
ability, so the tests use a stand-in (`tests/data/units/m113_stand_in_fly.json`); saves and replays keep format 7. The
bot always takes to the skies with Hover; `take_to_the_skies` and `surge` are keys, off. M114 added aircraft (23,
D-116): an AIRCRAFT unit is placed in strategic reserves with the army (23.01, refused otherwise), makes only an ingress
move (or stays in reserves), and at the end of its opponent's turn goes back into strategic reserves as a repositioned
unit (20.02, `Unit::repositioned`: not destroyed at the end of battle round 3; never at the end of the final turn); every
move passes AIRCRAFT models; a pile-in, consolidation or surge move of a unit that can't FLY ignores AIRCRAFT units when
selecting enemy units and the closest; a unit engaged solely with AIRCRAFT units can make a normal or advance move; no
charge by AIRCRAFT, and charges at them and melee between them only with FLYING units and models (23.04); units in
reserves make their battle-shock rolls (app 01.02.04). No datasheet of ours is AIRCRAFT, so the tests use a stand-in
(`tests/data/units/m114_stand_in_aircraft.json`); saves and replays keep format 7. The bot places AIRCRAFT units in
reserves and brings them in (rules knowledge, no key). M115 added FRAME and Super-Heavy Walker (17.02, 24.35, D-117): a
model without a base (BSData's "Hull") plays on a footprint from the fetch tool's table `tools/hull_footprints.json` (an
oval of the hull's length and width, `Base::hull`; the 2D engine already measures every model to its footprint, which
is 17.02's measuring); a Super-Heavy Walker unit's normal, advance or fall-back move passes every model but TITANIC ones
and every terrain feature 4" or less in height, and before it the unit can gain MOBILE (`GainMobile`; through every
dense feature), with a D6 when the move ends (`RollKind::Mobile`: on a 1 battle-shocked). No datasheet of ours has either,
so the tests use a stand-in (`tests/data/units/m115_stand_in_walker.json`); saves and replays keep format 7; the bot
never gains MOBILE. M116 added Strike Force (25.03, D-118): an army list is built for one battle size
(`ArmyList::battle_size`: Incursion 1000 points or Strike Force 2000, with 25.03's unit limits from BSData's two force
limits, 1 for an EPIC HERO), both lists of a custom battle share it (same battlefield, zones, mission and terrain),
stock Strike Force lists (`data/armies/*_strike_force.json`), the builder's battle size, random armies and the arena's
`--battle-size`; the bot's decision times are measured at 2,000 points. M117 ended Phase 1 with the coverage check
(D-119): every one of the 156 rule numbers has tests named after it (a test checks it: `D119_Coverage`) or a decision
saying why not (22.01-22.04, datasheet abilities: Phase 4; 22.05 Plunging Fire and 23.03, out with the z axis by the
user's answer of 2026-11-20); the gaps it found are filled with tests, and the app's 24.39 Damaged (-1 to every attack's
hit rolls of a damaged model) is applied; no datasheet of ours has it, so saves and replays keep format 7 and the bot
plays it through the engine. M118 started Phase 2 (the mission system, a batch like Phase 1) with battlefield roles and
the mission file (D-120): six deployment maps measured from the mission pack's layouts (`data/deployments/`: the
Attacker's and Defender's edges, zones of any shape as convex parts minus circle cut-outs, the territory line); a
scenario names one (`"deployment_map"`, `"attacker"`, hand deployment only) and the queries in
`core/state/battlefield_roles.hpp` read zones, territories, No Man's Land, table quarters, the centre and home, central
and expansion objectives (D-009 throughout); set-up, Scouts, Infiltrators and ingress read the map's zones; mission files
(`data/missions/`, `house_d084.json`) carry a name and typed objectives; every older file is byte for byte the same.
M119 added the mission state (D-121), kept only by a mission with `"mission_state": true` (`Mission::state`): the cards'
tags (a name on an objective, a terrain area or a unit, an owner and a lifetime: the battle, the end of the turn or the
start of the owner's next turn), operation markers attached to an objective or a terrain area, and the turn history
(control and the units' places at the start of the turn; units and models destroyed this turn and the previous one, by
which unit and where; units that left the battlefield; actions completed; CHARACTER models lost); four events; no shipped
scenario keeps it, so every older file is byte for byte the same and the bot reads none of it. M120 added the cards'
actions (D-122) as data on 16.01's action card: the card's player, a subject (an objective, a terrain area or an enemy
unit) selected at the start (`StartAction::subject`) with its conditions, "a different objective each", completion
conditions checked in the End of Turn step, Sensor Sweep's restriction, and effects that add a tag or place or remove an
operation marker (the marker chosen at completion, `RemoveOperationMarker`); new fields are written only when set, so
every older file is byte for byte the same; the bot starts none. M121 added the scoring language (D-123): a mission card
is data (`Mission::cards`: blocks scored in some battle rounds at one trigger, rows counting from a fixed vocabulary
with filters, a test and VP, combined by the Companion's `or`, `cumulative` and "up to"; `"vp_caps"` per source),
scored where 07.02, 07.03 and 08.05 put mission rules (the turn's player first, one `MissionVpScored` per row); D-084 is
a card per side built from its block and scores as before; no shipped mission has a card, so every older file is byte
for byte the same; the bot reads none. M122 added the cards' rules beyond scoring (D-124): a card's `"rules"` (selections
at the start of the battle, the start and the end of your turn, from the union of scoring-language counts with a
minimum, a maximum and an "otherwise", one per tagged friendly unit where the card says so, each its player's
`SelectCardItems` decision; "each time a friendly unit destroys a unit" and "ends a move"), making M119's tags and
operation markers; no shipped mission has a card, so every older file is byte for byte the same; the bot answers with
the first listed. M123 started the primary cards (D-125): a card is a data file (`data/missions/primaries/<deck>/`: its
deck, the opposing disposition, its blocks, rules and actions; card structure only), a mission file names each side's
with `"primaries"` (a pair of the matrix); the Take and Hold and Purge the Foe decks' ten cards are in, each row tested.
M124 added the Reconnaissance and Priority Assets decks (D-126): ten cards with their eight actions (M120's definitions,
an effect label of our own), each row tested; no engine change. M125 added the Disruption deck (D-127): all 25
primary cards are in, each pair of the matrix loads, and a pair whose cards have the same action (Sensor Sweep) shares
it. M126 added the mission sequence (D-128): a mission-pack scenario (`"mission_pack"`: the matrix
`data/missions/matrix.json`, each side's force disposition, a layout file) gets each side's primary from the matrix and
the battlefield, objectives and terrain from the layout; the game starts with a roll-off for the Attacker and Defender
(`Stage::DetermineRoles`, each player's own `RollDice{RollOff}`, the winner's `ChooseAttacker`), the Defender deploys
first (a TITANIC unit skips its player's next set-up), a roll-off decides the first turn (`Stage::DetermineFirstTurn`),
five battle rounds are played out with no wipe-out end, and most VP wins, equal VP a draw; saves and replays are format 8
(format 7 reads as 8 with the same steps); the bot makes itself the Attacker (the first listed answer; D-136). M127
added the secondary missions' engine (D-129): a mission-pack game's mission file names a deck (`"secondary_deck"`,
secondary card files: Fixed and Tactical blocks, WHEN DRAWN, rules, actions); step 6 (`Stage::SelectSecondaries`) has
each player choose Tactical or two Fixed cards (`ChooseSecondaryMissions`, Side A first, revealed together); a Tactical
player draws two cards at the start of their Command phase (each `RollDice{SecondaryDraw}`, a uniform pick from D6s),
with WHEN DRAWN's redraws and selections, and can swap one for 1CP once per battle at the end of it; at the end of each
turn achieving a card and the turn player's discards (1CP) are `ResolveSecondary` decisions, the turn's player first,
Fixed cards scored as they stand (20 VP each at most); seven test cards play it until M128; every older file is byte for
byte the same; the bot takes the first listed answer (D-136: choosing well is roadmap Phase 5). M128 added the 18
secondary cards (D-130): card files in `data/missions/secondaries/`, the deck of `data/missions/mission_pack.json` (every mission-pack game plays
them; the M126 fixture keeps M126's mission through frozen copies), each row tested (`MC_<Card>`); the scoring language
gained what they read: units by starting strength, CHARACTER models and W, `also` embarked or not destroyed, within X"
of a battlefield edge, the set `opposite_edges`, `not_controlled_by`, a tag `about_within_range`, CHARACTER models lost
`during_battle`, and card rules the opponent selects (`opponent_selects`) or made for each objective
(`for_each_objective`, `objective` on `SelectCardItems`); every older file is byte for byte the same. M129 added terrain objectives
of any convex shape and the terrain editor (D-131): an objective may be a polygon (`ObjectiveArea::shape`, a layout's
or mission file's `"polygon_in"`: a baseplate, 14.01), measured by every rule that measures an objective (14.02,
12.08's 3" and its reach); `layout_preview_state` builds a layout file as a state with no units; the client's
`--layout-editor <file>` (with `--reference <png>`) edits a layout's areas, features and objectives over its image
and saves it; every older file is byte for byte the same, and the bot keeps a circle round a polygon objective. M130
added the Take and Hold matchups' 15 layouts (D-132): measured from the site's images (baseplates on the labelled dots,
each the same turned 180 degrees about the centre, ruin walls dense 5" high, obstacles light, each objective its plate)
into `data/layouts/`, listed in the matrix's `"layouts"` (the M128 fixture keeps a frozen matrix without them). M131
added the next 15 (Purge the Foe's matchups and Reconnaissance's mirror, D-133), M132 the last 15 (D-134): every pairing
of force dispositions has its three layouts. M133 added the client for missions (D-135): a custom battle on the mission
pack (`mission_pack_battle_scenario`: the two lists under a `"mission_pack"` block, each side's disposition and one of
the matchup's layouts in the builder, `--mission-pack`), the sidebar's Mission panel (both primaries and each secondary
card with VP per battle round, the secondary choice hidden from both until revealed together, the hand and deck), the
cards in our own words from their structure, pickers for the secondary choice and a card rule's selection, and
operation markers and tags on the board; every older file is byte for byte the same. M134 ended Phase 2 with the bot
for missions (D-136): a read-only scoring forecast in core (`core/rules/scoring_forecast.hpp`: the scorings after a
turn, the VP the active cards would score there, each objective's worth), read by the bot's objective terms, army plan,
approach and shooting in a mission-pack game (`mission_forecast`, on by default: it measured better), and the arena over the
matrix (`--mission-pack`, `--matrix 1`); every other game plays as before (the identity set). M135
started Phase 3 (mustering any army, a batch like Phases 1 and 2) with every faction's datasheets (D-137):
`tools/fetch_bsdata.py --all` converts every datasheet every catalogue offers (Legends and hidden entries excluded) into
`data/units/<catalogue>/<datasheet>.json`, once, in the folder of the catalogue that defines it, lists each
catalogue's offer in `data/catalogues/`, and writes the coverage report (`docs/dev/coverage/datasheets.md`) with the
engine's verdict on each file (`core/data/datasheet_check.hpp`, the `wh40k_datasheet_check` tool; `D137_Datasheets`
checks it); the eleven datasheets of before moved into their folders byte for byte, and their old flat paths still load
through a fixed alias table (`core/data/unit_files.hpp`). M136 filled the fetch tool's gaps (D-138): 968 of 1,086
datasheets load (each other one a data absence the report names: a hull without a sourced footprint, a model type
without a profile), 509 with `list_building` (each other one with its reason in the report); unit profiles and
characteristic modifiers read as fetched, "Hunter: X/Y" profiles as `WeaponProfile::hunter` (app 04.01.03, checked by
`hunter_problem` when shooting and fighting), abilities on model and wargear entries as display-only
`"entry_abilities"`, flying, "~" and oval bases, the hull table by kit (`tools/hull_footprints.json`: one sourced kit,
awaiting the user's spot-check), optional wargear as slots with a `"None"` option, and the points cross-checked against
`docs/wahapedia/`. M137 added the roster data (D-139): `--all` writes into each faction catalogue's file its
detachments (DP, force dispositions, rules for display, `only_with` / `cannot_include` restrictions), enhancements
(points, detachments, Upgrade, the bearer's keywords and datasheets), the Warlord rules (`must` / `cannot`), allies and
their caps per battle size, and the pairings a detachment or enhancement changes (19.01), all read through a roster
context that never guesses (`"unread"`); transport capacities go into M111's `"transport"` block (or display-only
`"transport_text"`); the cross-check against gdmissions and Wahapedia is `docs/dev/coverage/roster_data.md`
(`D139_RosterData`); core reads none of it until M138. M138 read it into core (D-140, `core/data/catalogue.hpp`), and
M139 checks an army list against it (D-141): army list format 2 is a roster (`ArmyList::roster`: the army faction,
detachments, the force disposition, the Warlord, an enhancement per unit), `army_problems` checks it by 25.01-25.04 and
the Companion's step 1 against the faction's catalogue (`data/factions.json`'s `"catalogue"`, `core/data/muster.hpp`),
the Warlord model has the WARLORD keyword and a model its enhancement (`Model::warlord`, `Model::enhancement`, written
only when set; no rule reads them yet); the stock lists are format 2, and format-1 lists keep D-079's checks and play as
before. M140 made the army builder for every faction (D-142): each of the 36 faction catalogues is a faction
(`core/data/faction_index.hpp`: by alliance, the Space Marine chapters under Space Marines; `data/factions.json` kept,
its two with their ids, the rest by file stem, loaded the first time a list needs one), a list's roster edited in the
builder (army faction, detachments with DP, the disposition the pack follows, the Warlord, enhancements, each choice
refused by core's muster checks), a format-1 list kept until "Muster as a roster", a searchable, filterable add-unit list
with the datasheets the engine can't load or the roster can't take greyed out with the reason, and a coverage line per
list (refused weapons, abilities, detachment rules and enhancements not implemented). M141 imports a roster exported by
New Recruit or BattleScribe (D-143): a `.ros` (XML), a `.rosz` (a zip holding one) or New Recruit's JSON export, read by
our own XML reader and RFC 1951 inflater in core (no new dependency), matched by BSData ids into a format-2 list of the
faction whose catalogue the export's force names (datasheets, detachments, enhancements; model types and wargear by name;
the game system's battle sizes, dispositions and Warlord), anything unmatched listed with its entry, the list checked by
`army_problems` like a hand-built one; the builder's Import and the arena's `--army-a <export>`. The fixtures are
synthetic rosters built from our catalogues (`tests/data/rosters/`): no real export has been checked yet. The bot's
Command Re-roll price of a random A now counts any number of dice (a Gorkanaut's 3D6 had thrown). M142 has the bot
muster any army (D-144): random legal format-2 rosters of any faction at either battle size (`random_roster_army`:
detachments within DP, a disposition, the army faction, the Warlord, units of the units available, enhancements, support
units attached, DEDICATED TRANSPORTs carrying a unit, AIRCRAFT in reserves; each checked by `army_problems`), the
arena's random rosters of any pair of factions (`--faction-a`/`-b`, `--mission-pack roster`) and the soak (`--soak 1`:
every faction's random Strike Force roster built, saved, loaded and played bot against bot on the house mission and the
pack). Format-1 `--random-armies 1` is unchanged. A datasheet whose unit `build_game_state` refuses (an unreadable core
ability, e.g. "Feel No Pain 5+*") is left out of random rosters for Phase 4, so Adeptus Custodes can't be drawn yet; the
two Titanicus catalogues can't be mustered (no detachment). M143 ended Phase 3 with data updates (D-145):
`tools/fetch_bsdata.py --swap <dir>` moves `data/bsdata/` to a new catalogue set, freezes what older files (scenarios,
army lists, `data/factions.json`, test fixtures) name at the old pin in `data/frozen/<commit>/` and rewrites them to
name the copies (core's `unfrozen_path` reads a copy as its live file where a path is an identity), regenerates
everything, checks the stock lists on the new data (reported, not changed) and writes the change list
(`docs/dev/data_changes/`); `--drift <export>` writes `docs/dev/coverage/drift.md` against Wahapedia's latest export;
no real swap yet (no catalogue source). M144, a fix-up before Phase 4 (D-146), added a sourced corrections table
over BSData (`tools/bsdata_corrections.json`, applied by the fetch tool where it reads each entry, each correction with
its sources and BSData's `expect`, a stale one reported and not applied: Canis Rex one model at 415, the Captain with
Jump Pack's chainsword [SUSTAINED HITS 1], Prescient Flash 25, three Upgrade tags), mustered both Titanicus catalogues
by Towering Example (a catalogue's typed `"muster_rules"`: no detachment, a Warlord without CHARACTER, Take and Hold;
the Titans' faction keyword from the catalogue's link, `offered_faction_keywords`; a weapon group "min N, max N" read as
N slots; all four Titans' footprints from Warhammer Warband, awaiting the user's spot-check; a Titanicus army
is drawn at Strike Force only), checks Devoted of Ynnead's Warlord by datasheet ids (`"warlord_in"`), notes BSData's
unknown category limits as "legality unverified" (`unverified_limits`: never a problem, shown in the builder, the soak
and the arena), and cites 25.04's two halves (the catalogue's offer covers both). M145 started Phase 4 (army rules as data, batch 4.1
in `PLAN.md`) with the effect layer's design (D-147: the survey of the stock lists' rules, the blocks and the record
format M146 reads), one modifier pipeline (app 02.02.01's order and limits, 02.02.02, D-011's caps;
`core/rules/modifier_pipeline.hpp`) that every characteristic, roll and weapon ability now goes through, with every game
byte for byte as before (the identity set), and the rules inventory (`core/data/rules_inventory.hpp`: each army rule,
datasheet and wargear ability, detachment rule, enhancement and stratagem of a side with its source key, FNV-1a 64 hash
and whether it is applied; stratagems as Wahapedia stubs the fetch tool writes into the catalogues), carried by a game
with army rules on (`GameState::army_rules`: the builder's "Army rules" checkbox, on by default, and the arena's
`--army-rules 1`), shown in a pre-game notice and on the datasheet window's labels, and counted in
`docs/dev/coverage/army_rules.md`. M146 added the record kernel and passive effects (D-148): a rule's record
(`data/rules/<catalogue>/*.json`, read strictly; a key of a later milestone refused, a stale record not applied) is
copied into a game with army rules on (`GameState::army_rules` is `Shared<ArmyRulesState>`: one immutable value for every
copy, compared by value) and attached when it is built (22.02 per part with the army faction, 22.04 to the bearers,
19.04 while led, an enhancement to its model, a detachment rule to the army); its effects hold always, while led or as
an aura (22.01), and its blocks (`modify`, `grant`, `critical`, `cover`, `ignore_modifiers`, `roll_change`) reach every
reader through the state forms of M145's queries; seven of the stock lists' rules are applied (Synapse whole, with
battle-shock tests on 3D6; Onslaught, Guardian Organism, Stabilisation Talons, Synaptic Linchpin, Conduit of Chaos,
Touched by the Warp), and 22.05 Plunging Fire's TOWERING clause with 23.03 is a core source (army rules off too); saves
and replays keep format 8. M147 added re-rolls and roll changes (D-149): the blocks `reroll` (the 1s, any or one die of
a hit, wound, save, damage, advance, charge or battle-shock roll; a roll of dice added together re-rolled whole, app
01.05.02) and `roll_change`'s `set` (app 01.05.08), an effect's `"decision": "optional"` and once-per `"limit"` (app
01.03.01: `GameState::rule_uses`, written only when set), and the target's `within_objective_range` (14.02); a
mandatory re-roll of 1s is the roller's own `RollDice{Reroll}` (D-095), before [TWIN-LINKED]'s choice and the window,
and an optional one or a set is `UseRule` in D-096's window just after the roll (declining first); no die is re-rolled
twice, by Command Re-roll, Twin-linked or a record; Veterans of the Long War, Vanguard Predator, Mark of Legend and
Perfectly Adapted are applied (11 of the 43); the bot declines every optional use until M154; saves and replays keep
format 8. M148 added triggered effects (D-150): a record effect `"when": {"on": ...}` (the start of a battle round, the
start or end of a turn or phase, 08.04's Command-phase rules, selected to shoot or fight, has shot, destroyed, an attack
allocated, another rule used) runs steps in order, each its player's decision or a roll (D-095): a Leadership or
Battle-shock test with record-sourced modifiers (app 01.06.01, 01.07.02), mortal wounds through 06.02's steps (22.03's
psychic attacks), a selection kept under a name, a choice (`ChooseRuleOption`, `SelectRuleTargets`), a D6 for CP and CP
gained; the rules a trigger triggers are queued in app 01.03.02's order, a player's mandatory ones then a window of
their optional ones (`UseRule` beside the stratagems, declining first); persisting effects and selections are one
lifetime mechanism (`GameState::rule_effects`, app 01.02.02), once-per limits cover every optional use (app 01.03.01),
and Resilient Organism's D set to 0 is final (app 02.02.01); 22 of the 43 are applied (Dark Pacts, Shadow in the Warp,
Focus of Hatred, Empyric Wellspring, Chance for Glory, Despoilers, Death Scream, Resilient Organism, Eye of Abaddon,
Warmaster's Gift, Adaptive Biology), healing moves to M149 and Hyper Adaptations to M151; the bot declines optional uses
(until M154) and takes the first listed selection or choice; saves and replays keep format 8. M149 added faction stratagems as data
(D-151): the `Stratagem` type is an id (the core ten keep 0-9 and their JSON names; a faction stratagem is 256 plus its
record's index, JSON `"record:N"`); a stratagem record has its `"cp"`, `"when"` (M148's triggers plus `shoot_step` and
`targets_selected`, `WindowTiming::AfterTargetsSelected`) and `"target"` (a unit filter: the trigger's unit, a target of
the attacks, not selected to shoot, eligible to fight, up to N within an aura or one other), offered beside the core ten
in D-096's window (declining first) or at the Shoot decision, a window opened only for a side that can use one; 15.01's
limits hold for every stratagem (CP, once per phase, one per unit per phase, no battle-shocked target; app 15.01.02);
app 15.01.01's cost changes (Lord of Chaos, Will of the Hive Mind) are optional answers (`UseStratagem::discount`), never
below 0CP, once per battle round for the army, core stratagems too; healing (app 02.02.04: `HealWound`, then a destroyed
non-CHARACTER model revived with 1 wound) and returning models (app 01.02.03: `ReturnModel` one at a time, full W, in
coherency, never beyond Starting Strength, `StopReturningModels` first); Fleshy Curse's D6 table is data (psychic mortal
wounds, 22.03); 33 of the 43 are applied (Lord of Chaos, Will of the Hive Mind, Let the Galaxy Burn, Contemptuous
Disregard, Endless Ire, Infernal Vigour, Fleshy Curse, Wreathed in Warpflame, Adrenal Surge, Rapid Regeneration, Endless
Swarm), Predatory Imperative moves to M151; the client words the cards from their structure; the bot declines faction
stratagems and cost changes until M154 and answers a heal's or a return's decision with the first listed; saves and
replays keep format 8. M150 added moves out of sequence and eligibility (D-152): the trigger `ends_move` (a Movement
phase move or set-up ending, once its After Moving decisions are made; `WindowTiming::AfterMoveEnded`), a rule's Normal
move of up to X" or D6" (the step `move`: a `MoveInProgress` with `rule_move_in`, app 03.01.04, through the movement
sub-machine; app 09.05.01's one Normal move a phase, `made_normal_move` with records in play; app 07.02.01: a rule's
move fires no `ends_move`), Overrun's `consolidation` block at the Consolidate decision (+3" ending engaged, or a Normal
move instead: `StartConsolidation::normal_move`), the `eligible` block read by 10.02 and 11.02, a Charge roll modifier
at a `charge_target`, Fights First granted (12.04), and redeploying after deployment (app 03.02.03: `Stage::Redeploy`,
the trigger `deployed`, `decision::Redeploy`, into strategic reserves where the rule says); 39 of the 43 are applied
(Skulking Horrors, Millennia of Experience, Bringers of Despair, Overrun, Eager for Vengeance, Alien Cunning), Black
Crusade moves to M151; the bot declines (until M154) and stops redeploying at once; saves and replays keep format 8. M151 completed
the stock lists (D-153): a record's `{"hand_written": name}` block names a rule core implements behind the record
interface (the inventory's `HandWritten`), a weapon ability granted for attacks against some targets (`grant`'s
`"attacks"`), `choose`'s named options with `"as"` and `"unlike"`, app 05.03.02's attack pools (Hive Predators' [PRECISION]
pool, resolved first), app 05.04.05's fight on death (Death Frenzy: a D6 per model destroyed in the Fight step,
`RollDice{FightOnDeath}`; on a 4+ back in play and its unit forced to fight next, then removed), Black Crusade's
[DEVASTATING WOUNDS] until its unit has inflicted 6 wounds with it, and a wounds-remaining condition (the Tyrannofex's
Damaged): every rule of the four stock lists is applied (44 records); the bot declines (until M154) and takes the first listed
option; a replay with army rules on (`tests/replays/m151_army_rules.json`); saves and replays keep format 8. M152 added the
muster rules (D-154): the allies rules typed from Wahapedia's text (Titanic Support, Freeblades, Dreadblades and
Titanicus Traitoris's keyword swap; `MusterRule::allies`: every model's keyword, the options in models, not the Warlord,
no enhancements), BSData's 101 unknown category limits read from its conditions as caps on the army's units
(`CategoryLimit::conditional`; none unknown), and the 116 bearer-less enhancements corrected from Wahapedia's "X only"
line (kind `enhancement_bearer`) with BSData's other bearers cross-checked in `roster_data.md`; `army_problems` checks
them ("25.04 (D-154): ") and random rosters respect them; play is byte for byte as before. M153 made the client for
army rules (D-155): with army rules on, a cards window beside a human's decision words every stratagem and rule it is
about (core stratagems in our own words), the headline names a rule instead of its index, each record modifier and
re-roll is shown with its source on the dice cards and the attack previews (core's `selection_attack_values`), the
datasheet window lists the rules in effect, auras are drawn on the board (22.01) with the units in them marked, and the
sidebar's Stratagems panel lists a side's stratagems, usable now or why not (15.01); with army rules off the client
shows exactly what it showed before, and play is byte for byte as before. M154 made the bot play army rules (D-156): its
odds, threat ranges and snapshots read the records in play (`OddsCache::set_records`: the records' attack effects,
granted abilities, cover and A, Feel No Pain, the real app 24.39 Damaged, the state forms of T, Sv and M, a mandatory
re-roll of 1s), and one chooser (`normal/rule_chooser.hpp`) answers every record's optional use, faction stratagem and
15.01.01 cost change, and a triggered rule's choice or selection, by simulating each legal answer to the end of the
phase on a scratch copy with the bot's own dice and taking the best when it beats the policy's own; keys in
`MoveWeights` by D-092's keep rule on the stock lists with army rules on: `army_rule_odds` (+36), `rule_uses` (+30) and
`faction_stratagems` (+32) on, `stratagem_discounts` and `rule_choices` (+0 each) off; with army rules off the bot plays
byte for byte as before. M155 reviewed batch 4.1 (D-157,
`docs/dev/reviews/2026-12-10_phase4_batch41_review.md`): the coverage table regenerated unchanged, the soak run with
army rules on for every faction, and the user's sentence-form reader measured (`tools/measure_sentence_forms.py`, run by
no test): it would draft about one rule in seven whole, one draft in five of those wrong, so records stay hand-written
and the reader is kept to sort the rules not applied by the block each is missing; it proposes batch 4.2 (the rest of
Chaos Space Marines and Tyranids, block first), planned with the user on 2026-12-14 (`PLAN.md`: M157-M170, the allied units included). M156 (playtest
item 6, D-162) made the bot play for the mission: the arena counts idle unit-turns (a unit at the end of its own turn
more than 12" from every enemy unit and objective that neither shot nor fought; summary and `--per-game`), and two
`MoveWeights` keys, on by default by the user's priority (an active opponent over a statistically stronger one, not
D-092's margin): `purpose` (a unit with no group, area set or lone approach heads for the closer of its closest enemy
unit and the nearest objective with VP its side doesn't control) and `aggression` (its own losses and survival term x (1
- aggression): the Aggressive preset); tests pin older bots with `wh40k::test::without_m156`. M157 started batch 4.2
with its survey and design (D-163, approved by the user): the 549 rule texts not applied in the Chaos Space Marines and
Tyranids catalogues (594 keys, the allied units' included) read by hand into the new block cases each needs and the
milestone that writes its record (`docs/dev/coverage/batch42_survey.{md,json}`, `D163_Survey`: the batch's checklist),
the case vocabulary M158-M161 build (D-163 section 2), the long tail (M168) and the rules that are no record (9 allied
rules not in play in a Chaos Space Marines army; Crucible); two correction kinds over BSData (`datasheet_keywords`,
`hidden_for_catalogues`) for the keyword gaps (IMPERIUM, CHAOS) and the Titans Emperor's Children was offered as
IMPERIUM; and the arena's matrix keeps the stock lists' rosters with army rules on (`ai::pack_stock_list`,
`MissionPackChoice::disposition_free`, arena only). M158 added conditions, subjects and durations to the record
format (D-164): the unit's state as parts of a unit filter (`"strength"`, `"battle_shocked"`, `"this_turn"`,
`"this_phase"`, `"objective"`, `"opponent_zone"`, `"edge"`, `"near"`, `"in_aura"`, `"models"`, `"any_of"`), the
attack's own conditions (`"psychic"`, `"closest"`, `"hidden"`, `"s_greater_than_t"`), an effect's `"while"` and
`"models"`, an aura's `"models"`, a step's `"if"` / `"unless"`, `"who": "selected"`, Battle-shock and Leadership test
modifiers (`"battle_shock_test"`, `"tests"`), a roll step's `"modifiers"`, five lifetimes and `"until_has_shot"`, a
choice's `"once_each"`, and `"datasheets"` (one record for several); no stock record uses them yet, so every game plays
as before. M159 added triggers and their steps (D-165): `has_fought` (with `"if": {"destroyed": ...}`, those attacks'
victims), `destroys_unit` / `destroys_model` (a `"victim"` of keywords), `model_destroyed` (every model but the last),
`destroyed` measured to the last model, `set_up` (`"how"`: reserves, Deep Strike, disembark), `declares_charge`,
`ends_charge_move`, `selected_to_move`, `reinforcements_step` (the start of Move Units, app 09.02.03), `test_taken`,
`targeted` (`"by"`) and a rule's own test read by `rule_used`; the steps `pool`, a roll, a test or mortal wounds for each
unit of a filter (`"from": "trigger"`, `"engaged"`, `"own"`), the heal forms, `"if_test"`, a table's rows of blocks,
`end_battle_shock` and a selection hit by [PSYCHIC] attacks; the blocks `battle_shock_step` (08.03 widened by an aura) and
the fight-on-death variants; no stock record uses them yet, so every game plays as before. M160 added reserves, set-up
and moves (D-166): the step `to_reserves` (20.02: a repositioned unit, its turn flags kept), the blocks `set_up` (from the
first battle round, only by Deep Strike, the battle round one higher, Deep Strike more than N" away; `arrival_rules`),
`deny_set_up` (enemy units from Reserves not within N"), `"modify"`'s `advance` and a `charge` without a charge target
(their detrimental modifiers ignored by `ignore_modifiers`), `advance` (no roll and +N" instead, or `forbidden`: an aura on
enemy units), `move_through` (enemy models and terrain features by move type, taller ones with 24.35's D6, Desperate
Escape passed), `surge` (a rule's surge move after an enemy unit has shot, through 21.02), `pile_in` and consolidation's
`set`, `enemy_fall_back` (app 09.07.01's Desperate Escape forced, its hazard rolls modified), a move step's D3+3",
`instead`, `engaged: fall_back` and `toward: trigger`, and a roll's `remain_stationary`; no stock record uses them yet, so
every game plays as before. M161 added grants, stratagems and objectives (D-167): core abilities granted (Lone
Operative, Infiltrators, Scouts X", Deep Strike; Lone Operative, Stealth and Fights First while a battle condition holds,
`GrantedRule::effect`), weapon abilities granted ([PRECISION], [HAZARDOUS], [ANTI-X Y+], [INDIRECT FIRE], [PISTOL],
[SUSTAINED HITS D3]) and weapons by name or without an ability, Sv and InSv against ranged or melee attacks (read at
05.03's groups), `no_cover`, `ineligible` (10.02, 11.02), `targetable_within`, D and OC halved (`DiceExpr`'s `/N`), AP on
a Critical Wound (its own attack pool, resolved first), W added at build, riders on another rule (every option, its test
modified, re-rolled or passed, a mortal wound more), a rule lost, Fire Overwatch's hits and its use forbidden
(`overwatch`), 15.01.01's `free`, `stratagems`, `regardless` and the opponent's `+N`CP, a TARGET's `away_in`, and the step
`secure` (14.03); no stock record uses them yet, so every game plays as before. M162 wrote the first records of batch
4.2 (D-168): the Marks of Chaos and the Pactbound Zealots, Renegade Warband, Renegade Raiders, Dread Talons, Nightmare
Hunt, Murdertalon Raiders and Devotees of Destruction detachments (66 records in `data/rules/chaos_chaos_space_marines/`,
each tested as `AR_<Rule>`; Eye of the Gods waits for M168, Screaming Descent for M165), with the forms they needed: a
rule used this phase (`"used"`, `UnitPhaseFlags::rules_used` / `rules_passed`), a Dark Pact's option, the detection range
modified (13.09), a stratagem's WHEN at either selection, a destroys_unit WHEN's victim, a TARGET hit by the attacks or
eligible to fight this phase (`StratagemWindow::victim` / `hit`), a stratagem's re-rolls and riders, a detachment rule's
aura measured from every unit of its side, and app 02.01.01's
datasheet name as a keyword in the records' filters and the muster checks; the Marks of Chaos are list building too (a
detachment rule's `"muster"`, format 2's unit `"mark"`, `mark_problems`, the builder's Mark picker, the importer, random
rosters, embarking only with a shared mark); a replay with a marked unit (`tests/replays/m162_marks_of_chaos.json`);
saves and replays keep format 8. M163 wrote the Chaos Space Marines' detachments, part 2 (D-169): Deceptors, Fellhammer
Siege-host, Chaos Cult, Soulforged Warpack, Creations of Bile, Huron's Marauders, Warpstrike Champions and Cult of the
Arkifane (76 records, each tested as `AR_<Rule>`; Crown of Worms waits for M164, To the Favoured the Spoils for M165,
Creations of Bile's and Masters of Misdirection's rules and five stratagems for M168), with the forms they needed: a
block gated by its effect's passed test (`"if_test"`, `RecordEffect::block_if_passed`), the filter parts `"none_of"`,
`"all_of"`, `"visible_to"` and `"has_ability"`, keywords granted by a passive `"while"` of keywords, to the rule's unit
or by a stratagem for the battle, a Charge roll's modifier per unit (`"per"`, `"max"`) and against the units charging
(`"against"`, `"not_cumulative": "negative"`), a charge after a Rapid Disembark, `attack_allocated` for the bearer's unit,
a rider in an aura, a TARGET of up to N units without an aura, and a selection of up to N units by battle size
(`ArmyRulesState::strike_force`, written only when a record reads it; `SelectRuleTargets::up_to`); a replay with a
Desperate Pact (`tests/replays/m163_chaos_cult.json`); saves and replays keep format 8.
M164 wrote the Chaos Space Marines' datasheet abilities (D-170): 85 records (the datasheets' and their wargear's
abilities, the hull datasheets' too, the Crucible's champions, Karanak's Pack Leader, the bodyguard sentences as the
hand-written `bodyguard_lists`; Brutal Example, Malign Sacrifice, Raider's Due, Mutated Bodyguard and Crown of Worms
wait for M168), each tested as `AR_<Rule>`, with the forms they needed: `"led"` and `"chosen"` filter parts, a unit that
destroyed a unit this phase (`UnitPhaseFlags::destroyed_unit`), a trigger's `"if": {"unit": ...}`, `"who": "trigger"`
(the unit that targeted the rule's model), `"units": "self"` on ends_move, a selection's `"once_each"`, a Leadership
re-roll, a step's `"if_option"`, D halved as an attack is allocated (`record_damage_adjust`), an optional rule just
after another rule (`WindowTiming::AfterRuleUsed`) and `"armed"` models, and a support unit leads too (19.01); four
sourced hull footprints (awaiting the user's spot-check) and list building for Chaos Spawn, Obliterators and Chosen; a
replay with Unholy Bloodshed (`tests/replays/m164_unholy_bloodshed.json`); saves and replays keep format 8.
M165 wrote the Tyranids' detachments (D-171): Ambush Predators, Assimilation Swarm, Crusher Stampede, Subterranean
Assault, Synaptic Nexus, Talons of the Norn Queen, Unending Swarm, Vanguard Onslaught and Warrior Bioform Onslaught (65
records in `data/rules/tyranids/`, each tested as `AR_<Rule>`; 17 texts wait for M168, with the Chaos Space Marines'
Screaming Descent and To the Favoured the Spoils), with the forms they needed: a Command phase rule made for each unit
of a filter (`"when": {"on": "command_phase", "units": ...}`), a TARGET in Strategic Reserves (`"in_reserves"`), up to N
units of a kind or one other (`"count": {"up_to": N, "units": ...}`), a selection of the attacks' targets (`"targets"`),
a stratagem's `"hit"` selection on its has_shot WHEN, a block gated by a failed test (`"if_test": {"passed": false}`), a
stratagem's choice for one unit, another rule's aura range and a keyword for any lifetime from a stratagem, the benefit
of cover from a triggered effect, Ignore Modifiers and a set-up permission in a stratagem, and the inert hand-written
`"core_definition"` and `"rule_listed"`; saves and replays keep format 8. M166 wrote the Tyranids' datasheet
abilities and shared rules (D-172): 62 records in `data/rules/tyranids/` (Paroxysm, Floating Death, Aerial Seeding,
Singular Purpose, Neurocytes, Protean Purpose, Swallow Whole and Terror from the Deep wait for M168; the Crucible stays
out), each tested as `AR_<Rule>`, with the forms they needed: [HARPOONED] (the Norn Assimilator's harpoon: a MONSTER or
VEHICLE unit hit this turn, `UnitTurnFlags::harpooned`, then a charge declared with it, `DeclareCharge::harpooned`: +2
to the roll and the move ending engaged with it), an army's rider on another rule (`"army": true`, Psychic Terror),
always within an aura (`always_in_aura`, Neuroloids), a rule triggered when selected to fight or targeted, the
hand-written `"warlord_listed"` and `"army_rule_copy"` (the Hyperadapted Raveners' Shadow in the Warp), and an aura's
invulnerable save keeping a better one; three hull footprints (awaiting the user's spot-check) and a fetch-tool pass
that gives 61 datasheets list building (17 Tyranid ones); a replay with a harpooned charge
(`tests/replays/m166_harpooned.json`); saves and replays keep format 8. M167 wrote the allied units' rules in the
Chaos Space Marines catalogue (D-173): 139 records in `data/rules/chaos_chaos_space_marines/` for the Chaos Daemons,
Chaos Knights, Titans and Unaligned Forces datasheets a Chaos Space Marines army can take (each tested as `AR_<Rule>`;
Executioner, Exploding Horrors, Horrible Fascination, Shadow Form and Unrestrained Terror wait for M168), three gap records (the Soul
Grinders' Damaged, Murderlust, Xirat'p's Sorcerous Barrages), with the forms they needed: a rule not in play
(`"not_in_play"`, the inventory's status `not_in_play`: the nine rules of D-163 section 4 and six Chaos Daemons
detachment rules BSData links as shared rules), a shared rule that is each datasheet's own (`"any_army_faction"`), a
stated cost multiplied (Striding Colossus, `stated_cost`), the units hit by attacks made with named weapons
(`"select"`'s `"weapons"`), an enemy unit engaged with friendly units and the enemy unit selected to fight as the
subject, a core ability granted to the unit while led, and a step measured from the whole attached unit (`"from": "unit"`); saves
and replays keep format 8. M168 wrote the long tail, part 1 (D-174): 43 records (19 new Chaos Space Marines texts, 21
Tyranid ones, Head Taker, Terrifying Assault and Feed the Swarm re-read) for the texts M157 and D-168 to D-173 left
waiting that fit the record format, each tested as `AR_<Rule>`, with the forms they needed: Feel No Pain read through
the state (`unit_feel_no_pain(state, ...)`; granted, or as a Psychic Attack is allocated), [BLAST]'s fewer than five, a
selection shared by name (`"once_each": "named"`, `"selected_up_to"`), a stratagem's aura, `"in_aura"` not from some
sources, the chosen objective, the destroyer, the `deadly_demise` trigger with an automatic Deadly Demise, retaliation
(`"retaliate"` counting dice, an effect run once the attacking unit's attacks are resolved), mortal wounds on the rule's
own model, option dice, a surge move step, destroying one's own models, a tally, and a detachment rule's muster parts
(keywords, a Warlord allowed, selections noted on format 2's unit `"selected"` and written into the game as the unit's
`"gains"`; the builder's "Selected by" checkboxes); by the coordinator's ruling the 32 heavy texts (new units, Tunnel
markers, out-of-phase charges and shooting, moving over, Split and swaps, models set back up, ...) and the Pink
Horrors' profile correction are M168b's; saves and replays keep format 8. M168b wrote the long tail, part 2
(D-175): the 32 heavy texts (18 Chaos Space Marines, 14 Tyranids), each tested as `AR_<Rule>`, with the forms they
needed: a unit added to the army by a rule (`place_unit`: a datasheet's new unit, a destroyed unit's copy in Strategic
Reserves, its own unit set up again near another marker, or a subject from Reserves; set up by its player's
`SetUpByRule` decision from the templates built with the game, `ArmyRulesState::templates`), markers (`place_marker`,
`GameState::markers`, the `PlaceMarker` decision; a set-up permission near one and a marker's removal), a detonation
(Floating Death), models added to a unit (Split, `ArmyRulesState::model_templates`), a model set back up at the end of
the phase (Chirurgeon: `RollDice{SetBackUp}`), a datasheet switched (Horrors are Pink), a Leader attached in play
(Falsehood), datasheet abilities lent (Soul Link), a rule's shooting and charge out of phase (Guns Blazing's `RuleShoot`
decision, Merciless Pursuit), attacks cancelled or dropped, an arrival denied, the enemy units a move passed over, close
quarters (Siege Shield) and the Fortifications' hand-written rules, a stratagem once per battle, a WHEN's battle rounds,
a source's `"also_hashes"`; the inventory adds the datasheets a record places to the side's list, so their rules are in
play; the Pink and Blue Horrors' missing model types come from the corrections table (kind `add_model_types`); nothing
is "not applied" in the two catalogues but the Crucible's two; saves and replays keep format 8. M169 made the client and
the bot for batch 4.2 (D-176): every record shipped and test-only worded without raw JSON (`M169_Cards`), a rule's
shooting offered only at its target on the board, the two slips of the user's answer 9 fixed (a window offering only a
rule declines with "Decline"; a loaded save's melee pre-roll card says "fighting", army rules off too), the bot's
answers to D-175's decisions behind `rule_positions` (a rule's set-up scored as an ingress arrival, a marker farthest
from the enemy, a rule's surge move made) and the chooser's playouts to the end of the turn behind `chooser_turn` (they
shoot, `playout_shot`, and stop at the next turn's Movement phase, `turn_playout_over`), both on by the user's priority
(D-162) with `stratagem_discounts` (`rule_choices` stays off), the loop guard reading rule uses, and a game saved at a
rule's set-up decision loads; saves and replays keep format 8. M170
reviewed batch 4.2 (D-177, `docs/dev/reviews/2026-12-20_phase4_batch42_review.md`): the coverage table regenerated
unchanged (nothing "not applied" in the two catalogues but the Crucible's two), a bot game with each of the 27
detachments and the soak with army rules on all clean, the reader re-measured against batch 4.2's blocks (`--as-of
m169`: 16% of Space Marines' rules drafted whole, so still no drafting tool), the bot's slowest decisions found (the
chooser's turn playouts in reaction windows); it proposes batch 4.3 (Space Marines with the chapters, M171-M183),
planned from the coordinator's rulings (`PLAN.md`). M171
started batch 4.3 with its survey and design (D-178, approved by the coordinator): the 587 rule texts not applied in the
twelve Space Marines catalogues (the allied Agents of the Imperium and Imperial Knights units' included) and the 22 of
the 11 datasheets that don't load, read by hand into the new block cases each needs and the milestone that writes its
record (`docs/dev/coverage/batch43_survey.{md,json}`, `D178_Survey`: the batch's checklist; M174 split into M174 and
M174b), the case vocabulary M173-M174b build (D-178 section 2), the long tail (M181), the coordinator's five rulings
(M172 drops BSData's stale Templar Vows and Crusader Squad links and corrects Lemartes' Feel No Pain; options BSData
leaves out come from Wahapedia), the Crucible's records (`"not_in_play": {"crucible": true}`: not in play in every army,
"D-178: out: Crucible content"), and GCC 13's `-O3` false positive fixed (the reserves limit by reference). M172
wrote batch 4.3's datasheets (D-179): the fetch tool's new list-building forms (Crusade content skipped, a stale slot
default, size brackets over a group, a model-type pool and strict exclusions in a second pass, a copy limit raised with
a detachment, "N models to include", a link's own profile, non-weapon wargear) give 139 more datasheets list building
(739); an option's non-weapon wargear is display only (`WargearOption::wargear`; options told apart by weapons) and a
unit limit can count several model types (`"model_types"`); eight hulls' sourced footprints (awaiting the user's
spot-check) and two base corrections make 8 of the 11 datasheets load; three correction kinds (`drop_links`: 113
Templar Vows links and the Crusader Squad's Attached Unit; `rule_name`: Lemartes' Feel No Pain 6+;
`unit_characteristic`: the bases); a core ability without X followed by a word ("Leader of Astartes") is the
datasheet's own; and the V1 scenarios play a frozen copy of the Intercessor Squad as M171 left it
(`data/frozen/0f9035541630/`, D-145's mechanism), so every replay and arena line is as before. M173 added Combat
Doctrines and the army's selections (D-180): a doctrine's definition is a record effect `{"doctrine": name, "do":
[blocks]}` whose blocks hold for a unit while the doctrine is active for it; the step `"doctrine"` makes doctrines
active for the effect's lifetime (its player's choice of those left, `"all"`, a used rule's by `"copy"`,
`"in_addition"`) for the rule's unit, a TARGET, a selection or a filter's units, one per unit; `"select"` counts once
against each doctrine's once per battle and `"doctrine_extra"` gives extra selections (a matching); `"doctrine_active"`
and `"doctrine_never"` make one always or never active; a filter's `"doctrine"` is "if the X doctrine is active for your
unit" and `"army_includes"` "if your army includes a X unit"; a `rule_used` rule with friendly `"units"` hears another
friendly unit's use; the muster parts `"cannot_include"` (the chapters' restriction) and `"allies"` (Deathwatch Allies:
points, Warlord, enhancements) in `army_problems`, the builder's add-unit list, random rosters and the importer, and a
datasheet ability's selection that `"leads"`; no shipped record uses them yet (tests on `tests/data/rules/d180_*.json`),
so every game plays as before; saves and replays keep format 8. M156b (the second playtest, D-182) improved the bot's
objective play in mission-pack games behind four `MoveWeights` keys, each measured alone against the current bot: a
card's selection by forecast (`card_picks`, `normal/card_picks.hpp`), the cards that count units by where they stand in
the move score (`card_positions`, `CardPositions`), the VP an area denies in the area sets (`hold_denial`) and a shooting
unit charging only when the charge pays more (`shooter_charge`), the first two on (+13 of 400, +3.6 VP a game), the
last two on since M156c by the user's standard (D-186: a bot change is judged by how the bot plays, the arena only a
guard against clearly weaker or slower, replacing D-092's keep rule); tests pin the older bot with
`wh40k::test::without_d182`. M156d (the third playtest, D-188) reads the cards further through `CardReading`
(`normal/mission_values.hpp`, on `ArmyPlan::reading`): a set building up (`set_build`, `objective_values_with_sets`),
the end of the battle's scorings (`late_cards`, `ForecastPoints::end`) and a unit alone on an objective worth VP kept out
of the attack groups (`keep_holders`), all on. D-194 has the bot's units of five models or more stand in two ranks over one long line
(`ranks`, the move score's shape term, `normal/formation_shape.hpp`, and two-rank candidates on areas, beside partners
and in terrain), on at 0.05; tests pin the older bot with `wh40k::test::without_d194`. D-293 (the fourth playtest) has the bot play a mission-pack game for its VP (the user's
measure: VP scored, not win rate): it performs the mission's actions (`mission_actions`, `normal/mission_actions.hpp`),
counts its cards' VP for destroying a unit (`kill_cards`, core's `kill_values`), and plays such a game at full aggression
with the objective a charge ends on counted (`mission_aggression`, `mission_charge`, through `mission_weights`);
`charge_aggression` weighs its charges' own losses as its move score does; `wh40k::test::without_d293`. D-296 has such a
game's pile-ins and consolidations count the objectives too (`mission_fight`, on); `wh40k::test::without_d296`. The whole-codebase review's fixes (D-183): write a file the player keeps through
`write_text_file` (`core/data/text_file.hpp`), look a datasheet up in a catalogue with `offered_at` / `offered_by_path`
(a frozen path is the file it was copied from), and use `point_around` for a point round a centre, never the standard
library's sine and cosine. M174 added psychic levels, tokens, terrain and the other conditions (D-187): a psyker level
and a psychic limit (passive blocks), a psychic ability (an optional use of `"psychic_level"` N whose first step is its
psychic roll, battle-shocked on a 1; the levels used per battle round in `Unit::psychic_levels`), the filter parts
`"terrain_area"`, `"entrenched"` (an `"entrenched"` block), `"hidden"`, `"equipped_with"`, `"objective_state"` and
near's `"toughness_at_least_own"`, the events `"set_up"`, `"moved_over_3in"`, `"normal_move"`, `"remained_stationary"`
and `"destroyed_model"`, a terrain feature selected (`"select_feature"`), a has_shot effect that keeps its unit hidden
(`"keep_hidden"`), a token set up anywhere for its unit (`place_marker`'s `"anywhere"` and `"own"`) read by Rapid
Ingress's cost change (`"marker"`: set up within its range, the token removed), an objective's state with a stratagem's
reaction and a secure step's selection, S less than (or at most) T, A per unit within range, a redeploy of up to D3
units, Sv and InSv against Psychic Attacks or some attackers (`SaveAgainst`), the lifetime to the end of the opponent's
next Movement phase and the trigger `selects_charge_targets` with a TARGET's `"charge_target"`; no shipped record uses
them yet (tests on `tests/data/rules/d187_*.json`), so every game plays as before; saves and replays keep format 8.
M174b added moves, transports, actions and weapons (D-189): a surge move to the closest objective instead of a surge
target, a rule's move that must end within range of an objective, MOBILE granted when a unit is selected to move or
declares a charge, the objective consolidation mode regardless of its restrictions, no Fall Back; a TRANSPORT's assault
and shock disembarks (the app's 18.06 and 18.07), a disembark within the set-up distance, a rule's embark and disembark,
transport spaces, a leader embarking where its bodyguard can, no embarking, a rule heard while embarked and measured
from its TRANSPORT; actions started while advanced, fallen back, engaged or battle-shocked, and shooting after one; a
leader's bodyguard list widened; weapon abilities removed, [BLAST] and [CLEAVE] granted, [RAPID FIRE] at full range,
weapons by name, "other" or one of several abilities, a Range modifier, a weapon added; re-rolls of a random A and of
hazard rolls, 1s and 2s re-rolled, a hazard modifier; stratagems that can't target a unit, Explosives' range and a
rule's snap or normal shooting; no shipped record uses them yet (tests on `tests/data/rules/d189_*.json`), so every game
plays as before; saves and replays keep format 8. M175 wrote the shared detachments (D-191): Gladius Task Force and
the fifteen 1-DP forces' rules, enhancements and stratagems (108 records in `data/rules/imperium_space_marines/`, read
for every chapter's catalogue by their keys, each tested as `AR_<Rule>`; Tactical Focus waits for M181, Thief of Secrets
for M177), with the forms they needed: a rule's Normal move of up to M (`MoveInProgress::rule_normal`), a fight on death
that stays with its unit (`"with_unit"`), a TARGET that lost models to the attacks (`"lost_models"`), a stratagem's
roll change, 15.12's EFFECT as a step (`"fight_next"`), an end-of-phase rule made for each unit in a state, and an
attack's target within N" of the attacking unit; saves and replays keep format 8. M176 wrote the chapters'
detachments, part 1 (D-192): the Black Templars', Blood Angels', Dark Angels' and Space Wolves' twelve detachments (90
records in `data/rules/imperium_{black_templars,blood_angels,dark_angels,space_wolves,imperial_fists}/`, each tested as
`AR_<Rule>`; DEVOUT PUSH and Singular Will wait for M181), the chapters' restriction as D-180's `"cannot_include"`, with
the forms they needed: a has_shot TARGET the attacks targeted (`StratagemWindow::targets`), an army's choice read for
every unit, a choice of the objective markers alone, a model set back up with N wounds (`SetBackUpEntry::wounds`), a
selection of every unit of a filter (`"count": "all"`), a TARGET its falling-back enemy unit was engaged with
(`"fell_back_from"`, `EndedMove::left`), a fight on death's modifier read where its unit stands, a reserves
stratagem's charge bar, a destroyed WHEN's enemy destroyer (`"by_enemy"`) and its unit measured from its last model, and a stratagem use not counted against once
per phase (`"uncounted"`); saves and replays keep format 8. M177 wrote the chapters' detachments, part 2 (D-193): the
Ultramarines', Imperial Fists', Iron Hands', Raven Guard's, Salamanders', White Scars' and Deathwatch's seven
detachments with Thief of Secrets (66 records in `data/rules/imperium_{ultramarines,imperial_fists,iron_hands,
raven_guard,salamanders,white_scars,deathwatch}/`, each tested as `AR_<Rule>`; Adept of the Omnissiah waits for M181),
with the forms they needed: a unit that was eligible to fight this phase (`"this_phase": ["eligible_to_fight"]`), a cost
change of named faction stratagems whatever their target (`"cp"`'s `"wahapedia"` and `"any_target"`) and a stratagem's
core ability granted under a `"while"` of keywords alone, and (the records' review) an aura measured from the bearer's
whole unit (`"from": "unit"`); saves and replays keep format 8. M178 wrote the Space Marines' shared abilities (D-195):
115 records in `data/rules/imperium_space_marines/` and the Ultramarines' folder (100 datasheet abilities, 16 army
rules with Combat Doctrines, 2 wargear abilities; five rows wait for datasheets that don't load), each tested as
`AR_<Rule>`, with the forms they needed: a Rapid Disembark's charge for some disembarking units (`"disembarking"`), a
triggered modifier against the rule's own unit, a selection's Ignore Modifiers, a once-per limit shared by two effects
(`"limit_as"`), a cost change that only waives once per phase, a triggered roll change and the inert hand-written
`"transport_listed"`; saves and replays keep format 8. M179 wrote the chapters' datasheet abilities (D-196): 145 records in
`data/rules/imperium_<chapter>/` for the ten chapter catalogues' own datasheets (Storm Shield has no key; Force of
Untamed Destruction and Supreme Commander are the catalogues' Warlord rules, the inert `"warlord_listed"`), each tested
as `AR_<Rule>`, with the forms they needed: a surge move if hit, an `ends_move` WHEN's `"fell_back_from"`, a destroyed
unit `"within_in"` N" of the rule's unit, a test that makes its unit remain stationary on a failure, a selection
`"in_reserves"`, a muster's `"at_most"`, an attack's target near friendly units and a fight on death in a friendly
aura; `army_problems` counts a model's transport spaces from the records (`roster_transport_spaces`); saves and replays
keep format 8. M180 wrote the allied units' rules (D-197): 81 records in
`data/rules/imperium_agents_of_the_imperium/` and `data/rules/imperium_imperial_knights_library/` for the Agents of
the Imperium and Imperial Knights library datasheets the Space Marines catalogues offer (Power of the Rosette,
Tox-cycler and Thundershock wait for M181; Code Chivalric is not in play), each tested as `AR_<Rule>`, with the forms
they needed: Command Re-roll for 0CP regardless of its other uses this phase (Cherub), a wargear ability not in play,
the inert hand-written `"limit_listed"` (an allowance BSData's category limits count) and `army_problems` letting a
leader with Authority of the Inquisition embark where its bodyguard can (`roster_embarks_as_bodyguard`; the bot's
attach plan never relies on it); saves and replays keep format 8. M181 wrote the long tail, part 1 (D-198; the
coordinator's ruling split D-178's long tail into M181, M181b and M181c): 12 records (Tactical Focus, DEVOUT PUSH,
Singular Will, Adept of the Omnissiah, Power of the Rosette, Tox-cycler, Thundershock, Dead-shot, Spy Network, Selfless
Protector, Death Vision of Sanguinius, Master of Wolves), each tested as `AR_<Rule>`, with the forms they needed: a
pile-in or consolidation move of up to D3+3" rolled as the move starts (`RollDice{FightMove}`, a stratagem's
`pile_in_step` WHEN, the lifetime `"fight_move"`), a rule heard when another friendly unit is targeted, a D6 for CP when
a stratagem targets the unit, an addition bounded on D, `"hit_with"`, the units a named weapon targeted and the units
within range of one as it was targeted, `opponent_gains_cp`, the hand-written `selfless_protector`, Lone Operative lost
by a triggered effect, a rule heard when its own model was destroyed (`"destroyed": "self"`, `"if_engaged_with"`) and a
choice of one option kept under a name; and three fixes to earlier records: the 39 WHENs `["shooting", "fight"]`
qualified by the Shooting phase's player, Kraken Rounds and Point-Blank Brutality at the Shoot step, and four cost
changes made `"uncounted"`; a replay with DEVOUT PUSH's rolled pile-in move (`tests/replays/m181_devout_push.json`);
saves and replays keep format 8. M181c gave the last datasheets list building (D-200): the
fetch tool's third pass (for a datasheet the first two can't read, so every earlier reading stands; a legal subset of
the options), with two copy limits, a bracket of two counts, an upgrade a detachment shows, a model type's minimum set,
a required part with points, an entry that removes a slot and weapons counted by name; an allied unit's points in
another catalogue's army (`ListBuilding::allied`, the file's `"allied_points"`, `unit_points(..., army_catalogue)`; the
Agents of the Imperium's Assigned Agent costs); 781 datasheets with list building; the Drop Pod and Invader ATVs still
wait for a sourced footprint; a query reads an active Combat Doctrine only as its own `pre` picks it (the soak found
M178's doctrines crashing Explosives' range). M181b wrote the long tail, part 2 (D-199): Combat Embarkation (both
Repulsors), Miraculous Savior, Primarch of the First Legion, Acrobatic Escape, Old Greymanes, Let Loose the Wolves,
Captain of the Honour Guard and Assigned Agents (the inert hand-written `"muster_listed"`), each tested as `AR_<Rule>`,
with the forms they needed: an embark of a charge target within the rule's TRANSPORT and the charging unit's new charge
targets, a repositioned unit's arrival in the first battle round and a forced one, a rule's Fall Back move of up to D6",
a set-up engaged with the selected unit, a choice of up to N options, an aura's Feel No Pain (read through the state),
a TARGET that destroyed the WHEN's unit (Death Begets Vengeance now targets the enemy destroyer), a unit split in the Declare Battle Formations step (format 2's unit
`"split"`, the scenario's, the builder's checkbox) and a Leader made Support while the army includes a unit (format 2's
roles, the scenario's `"role": "support"`; Cato Sicarius' profile named Leader by the corrections table); D-192's known
limits: the window a core stratagem's effect closed opens again once the effect is resolved (saves and replays are
format 9; older files decline it), a destroyed WHEN's last model for every part that reads models, and the Stratagems
panel reading the open window's moment; and four keys M178 left (copies of shared records). M182a made the client for
batch 4.3 (D-201): a choice's options in words (option sets, "up to N"), an allied unit's price and a split's division
in the builder, Combat Doctrines and psychic levels in the datasheet window and the sidebar, the "Attached to" control
reading the roster's roles and bodyguards, and M183's check of the client's player-facing text against what the engine
applies (D-201 section 5). M182b made the bot for batch 4.3 (D-202; the coordinator split M182 into M182a, the client,
and M182b, the bot): a rule's move or a rolled pile-in or consolidation that can't stand is committed "not made" (core's
read-only `commit_not_made`), never reset again and again; batch 4.3's positional answers behind `rule_answers` (normal
shooting beside snap, an assault disembark, a token set up anywhere, a surge move to an objective, objective and feature
choices, a Combat Doctrine by what it gives its units); the attach plan attaching a Leader the army makes Support; and
the chooser weighing the Pile In decision (`pile_in_chooser`: DEVOUT PUSH), making the fight moves in its playouts
(`playout_moves`), counting units off the battlefield (`playout_offboard`) and bounded by a budget in unit-steps
(`chooser_budget`, the PLAN's ruling 6); with army rules off every game plays as before; saves and replays keep format
9. M181d (D-203) put abilities on non-weapon wargear in play for the models that carry them (the fetch tool's
`"carried"`, the inventory keying an option's wargear, Thunderhawk Cluster Bombs) and read the last 31 Space Marines
datasheets' list building in a fifth pass of the fetch tool (each form a legal subset; a copy surcharge counting a
shared keyword, `CopyCounter`), with the Drop Pod's sourced footprint and records. M184 started batch 4.4 (Necrons) with its survey and design
(D-210, approved by the coordinator): the 214 texts left
(`docs/dev/coverage/batch44_survey.{md,json}`, `D210_Survey`) by case and milestone, each engine milestone writing its
own rows' records, the forms shared with Astra Militarum's batch built once (its M201, M203 and M204), and the
Crucible's Implacable Resistance out. M183 reviewed batch 4.3 (D-209, `docs/dev/reviews/2026-12-26_phase4_batch43_review.md`): every batch 4.3 card
read against its source text, the records right and about twenty of the cards' phrases that misread a record's
condition fixed in `stratagem_picks.cpp` (`D209_Cards`), the coverage regenerated unchanged, the reader re-measured
(`--as-of m182`; still no drafting tool). M187 (D-213) wrote the Necrons datasheet and wargear
abilities with no new form: 53 records in `data/rules/necrons/` from D-210's drafts, each tested in play
(`tests/support/m187_fixtures.hpp` builds the Necrons battles); five rows wait for an engine form or M185's data. M200 started batch 4.5 (Astra Militarum, run alongside batch 4.4 and the Knights)
with its survey and design (D-230, approved by the coordinator): the 260 texts left (the inventory's, the 31 unloaded
hulls', BSData's skipped Orders profiles and non-weapon wargear's) by case and record milestone
(`docs/dev/coverage/batch45_survey.{md,json}`, `D230_Survey`), Orders a form beside Combat Doctrines (M202), and the
Crucible's three records. M202 added Astra Militarum's Orders (D-232, beside D-180's doctrines, not doctrines): an Order
is a record effect `{"order": name, "do": [blocks]}` that holds for a unit while the Order affects it, an OFFICER's
`"order_allowance"` the Orders it can issue each battle round and to which units, the step `"issue_order"` its player's
choice of an OFFICER, an Order and a unit ("issue no more Orders" last), and blocks that widen the count, range, units
and Orders, issue an Order to other units too, and set a unit's Orders at once, how long they last and which come with
them; no shipped record uses them until M207 (tests on `tests/data/rules/d232_*.json`), so every game plays as before;
the bot issues the Order that fits what each unit is about to do (`orders`, on); saves and replays keep format 9.
M205 wrote the eleven detachments' records (D-235): 60 texts today's blocks express
(`data/rules/imperium_astra_militarum/`, each tested as `AR_<Rule>`), no new form. M220 surveyed batch 4.6, the
Knights (D-250): 186 texts of the Imperial Knights and Chaos
Knights catalogues by case and record milestone (`docs/dev/coverage/batch46_survey.{md,json}`, `D250_Survey`), the cases
(Oaths, Dread, Bondsman, the defensive line, Malefic Surge) for M222-M224, and the sibling batches' shared forms, each
built once. M221 gave the Knights their data (D-251): the
four Acastus Knights load on a sourced hull footprint (awaiting the user's spot-check), with records for the texts they
bring into the finished catalogues; Sir Hekhtur has a datasheet of his own (the correction kind `add_datasheet`: a
unit's model made a top-level datasheet, written though no catalogue offers it); and corrections for the Chaos
Magaera's faction keyword, two bearers, Hunting Warpack's WAR DOGS tag, the Tech-Priests' Feel No Pain and the Knight
Defender's Bondsman name. M225 wrote the Chaos Knights' records that need no new form (D-255): 40 records in
`data/rules/chaos_chaos_knights/` (the eight detachments' rules, enhancements and stratagems), each tested as
`AR_<Rule>`. M226 (batch 4.6, D-256) wrote the Imperial Knights' texts with no new form: 49 records in
`data/rules/imperium_imperial_knights/` and `data/rules/imperium_adeptus_mechanicus/` (Doctrina Imperatives and Baffling
Data Screed not in play, 22.02; Magos Questoris waits for M228's Sacristan Pledge); no engine change. M201 (batch 4.5,
D-231) reads the BSData profile types the fetch tool skipped (PF1), for every faction: a datasheet's own profile type
(Orders, a psychic or aura section, Bondsman) as an ability, profiles inside info groups, and a weapon-shaped type as a
weapon (C'tan Powers); the keys it adds to finished catalogues have records (the inert `"section_listed"`, the
Bondsman abilities not in play outside an Imperial Knights army, Unnatural Resistance); four hull kits' footprints (the
Leman Russ, Baneblade, Chimera and Taurox, awaiting the user's spot-check) and the fetch tool's sixth list-building pass
(twelve infantry datasheets).
M186 wrote the Necrons detachments' texts with no new case (D-212): 69 records in
`data/rules/necrons/` (the four army rules left, and eleven detachments' rules, stratagems and enhancements; each tested
as `AR_<Rule>`, `D212_Survey`), and `load_rule_records` reads a record file whole (content after its JSON refused, the
coordinator's ruling); saves and replays keep format 9.
M185 made the Necrons datasheets' data (D-211): the Triarch
Stalker's footprint (the Seraptek Heavy Construct and the Convergence of Dominion stay data absences), the fetch tool's
fourth list-building pass (run only where the third fails: Crusade-only upgrades skipped, points stepped by model
count, `WargearSlot::identical` for models equipped identically, a nested group of models; 21 datasheets), two
transport forms (`TransportCapacity::units`, a capacity of units; `also`, a second pool counted on its own through
`TransportLoad`; a capacity's keyword may be a datasheet's name, app 02.01.01), the Transcendent C'tan's enhancement bar
as a datasheet ability's muster part (`"no_enhancements"`, `unit_no_enhancements`), the corrections `model_name` and
`add_enhancements` (Pantheon of Woe's four bindings from Wahapedia), TRIARCH on the Triarch Praetorians, and the six
records of its rows.
M203 (batch 4.5, D-233) added conditions, attacks and stratagems to the record format: cover from named models (a screen),
a unit that was charged, disembarked from this TRANSPORT, with a model of W N+, wholly within N" of an edge or of
units, by its WARLORD's keywords or the stratagems that targeted it this phase; ends_any_move by move type measured
from the whole unit; attacks within half range (always, by a block), with or without cover, of a fixed D, or of a
model whose closest eligible target is the unit; close quarters for every ranged weapon or by ability; a combined
TARGET (`"also"`), an effect's steps once for all its targets, only one target, stratagems on a Battle-shocked unit,
a rule's shooting at the selected unit or any target with some models and weapons; OC modified instead of 0; a rule
granted by another; a muster selection of any number or exactly N; no shipped record uses them (tests on
`tests/data/rules/d233_*.json`), so every game plays as before; saves and replays keep format 9.
M188 wrote Reanimation Protocols and heals (D-214): 11 records
in `data/rules/necrons/` (the army rule, REANIMATION CRYPTS, ENDLESS SERVITUDE, POTENTIALITY SYPHON, SYNERGISTIC
EMPOWERMENT, Technomancer, Their Number is Legion, Nanoscarab Reanimation Beam, Matter Absorption, Recursive Reanimation,
Nanoscarab Projector), each tested in play as `AR_<Rule>`, with the forms they needed: an activation (a triggered effect's
`"activation"`, the `activate` step, heard as a rule use), its changes (`on_activation`: dice added, a number added, a
re-roll, an optional use), an activation in Strategic Reserves, a heal of the mortal wounds inflicted and a model
selected (`select_model`); saves and replays keep format 9.
M206 wrote the Astra Militarum army rules' and datasheet abilities' records (D-236): 51 records in
`data/rules/imperium_astra_militarum/` for 50 texts (the Engine Speaker too), each tested as `AR_<Rule>`, with four
forms: a triggered core ability of the rule's unit for its entry's lifetime (Covert Stealth Team's Deep Strike), a
`model_destroyed` rule of friendly units measured to where the model was (Vengeance for the Omnissiah), a selected
model's name (`select_model`'s `"as"`: Omnissiah's Blessing, read by Engine Speaker) and "this unit" of a "while" or an
ends_move trigger measured whole (Cadia Stands!, Screening Line); Airborne Insertion moved to M208 (EM1). M207 wrote the
Astra Militarum Orders records (D-237): 48 records in `data/rules/imperium_astra_militarum/` (Voice of Command, the
OFFICERs' Orders lines, and the abilities, wargear, detachment rules, enhancements and stratagems about Orders), each
tested as `AR_<Rule>`, with the smaller forms they needed (this phase's set-ups and Normal moves, a selection that
becomes the effect's subject, shooting that hits only on unmodified 6s, a TRANSPORT disembarked from nearby, a TARGET of
any number, an embarked OFFICER's Command phase), and a window set aside for a rule waits for the shooting or surge move
the rule allowed; a replay with an Order (`tests/replays/m207_orders.json`); saves and replays keep format 9.
M204 (batch 4.5,
D-234) added death, transports and rolls: a Deadly Demise succeeding on an N+ (its own, a destroying weapon's, a
stratagem's for its TARGETs with modifiers) or dropped by a destroy_model step, a model kept in play to shoot once the
attacks are resolved (`"shoot_on_death"`), D3 wounds when set back up, transport spaces within a TRANSPORT of a filter
with Firing Deck counts and embarking as if INFANTRY, OC per models embarked, a rule's embark within N" of a TRANSPORT,
a disembark after an Advance, a secure from the TRANSPORT, a roll's successes by battle size, a pool per target model
and an ingress within N" of an edge (tests on `tests/data/rules/d234_*.json`); saves and replays keep format 9.
M208 (batch 4.5, D-238) wrote the records of M203's and M204's cases: 33 in `data/rules/imperium_astra_militarum/`
(Embarking, datasheet abilities, detachment rules, enhancements and stratagems), each tested as `AR_<Rule>`, with the
smaller forms they needed (a TRANSPORT's passengers disembark, a stratagem's lasting trigger, a muster keyword while the
WARLORD is of a kind, a selection per option or by a roll's successes, a charge move among a move trigger's kinds, a
destroyed rule that selects the destroyer), and the benefit of cover judged again as attacks set aside for a window begin;
a replay with a charge target that embarks (`tests/replays/m208_hasty_extraction.json`); saves and replays keep format 9.
M213 (batch 4.5, D-243) gave the 21 loading datasheets with display-only capacities (`"transport_text"`) a `"transport"`
block: one of several keyword sets or named units (`any_of`), an exclusion with exceptions (`excluded_unless`), a cost by
W (`wounds_over`) and one load or another (`or`), with datasheet names read in costs too (app 02.01.01); saves and replays
keep format 9.
M209 (batch 4.5, D-239) wrote the Astra Militarum hulls' and non-weapon wargear's records: 42 in
`data/rules/imperium_astra_militarum/` (the tanks', TRANSPORTs' and squads' abilities; ten rows wait for a hull's sourced
footprint, Brute Shield for its option), each tested as `AR_<Rule>`, with seven small forms (10.06's penalty alone, a rule
just after a named weapon's targets are selected with the units that join them, friendly models near a roll, one embarked
OFFICER per Command phase, two models of a type, a TRANSPORT's own selection, an embark within N"); a replay with Tremor
Quake (`tests/replays/m209_tremor_quake.json`); saves and replays keep format 9.
M210 (batch 4.5, D-240) wrote the Astra Militarum long tail: five records (the two Loyal Protector texts, Unit
Composition, CALLOUS SACRIFICE, Deathstrike Missile), each tested as `AR_<Rule>`, so nothing is "not applied" in that
catalogue; with a unit that joins another and counts as part of it (one form with the Necrons' retinues), a bodyguard unit
two Leader units can lead, enemy units targeted while engaged with a unit that pays a model for the wounds they lose, a
target marker placed and moved, and [PLASMA WARHEAD], a weapon that selects no target, with which the Deathstrike loads
(the Aegis Defence Line is out with the z axis); a replay (`tests/replays/m210_long_tail.json`); saves and replays keep
format 9.
M211a (batch 4.5, D-241; M211 split into M211a, the bot, and M211b, the client) taught the bot the batch's forms behind
three keys, all on: a target marker placed and moved where next turn's missile is worth most, the missile counted at every
unit within 6" (our own against it) and held for a better spot, its unit kept still and the others out of its reach
(`target_marker`), M203's attack facts and the records' dice in its odds (`attack_facts`), and a stratagem that lets engaged
units be targeted weighed with the shot it unlocks (`unlock_targets`); and it fixed the soak's fallbacks (several OFFICERs
taken for a loop, [TWIN-LINKED] after a re-roll, a Move rolled as the unit is selected). With army rules off every game
plays as before; saves and replays keep format 9.
M211b (batch 4.5, D-244) made the client for the batch: issuing an Order has a panel of its own (each Order once with its
effect and a button per unit), Orders show in the datasheet window, the units' tags and the stratagem drawer's "ORDERS"
section, the Deathstrike's marker shows its 6" and the units in it, our own in red, while it is placed, aimed or stands,
the forecast lists every unit the missile hits with our own as losses (never the default choice), and the builder joins a
Loyal Protector as it is added; the batch's 242 cards were read against their texts (25 phrases fixed, other factions'
cards too), and eight OFFICERs' "Orders" records corrected: in an attached unit the Orders are the OFFICER's own model's
(`"who": "this_model"`; four replays regenerated on purpose). The engine's code is unchanged.
M212 reviewed batch 4.5 (D-242, `docs/dev/reviews/2026-12-28_phase4_batch45_review.md`): the coverage regenerated
unchanged (nothing "not applied" in the Astra Militarum catalogue but the Crucible's), a bot game with each of the eleven
detachments on both missions and the soak with army rules on clean, the reader re-measured (still no drafting tool), and
every faction's records swept for a rule that belongs to one model: Syll'esske's Delightful Agonies corrected. The bot
uses a rule that issues Orders without weighing the window's other rules first (`is_free_orders_answer`,
`normal/orders.hpp`): they were weighed again for each OFFICER, minutes in a large army's Command phase. A passenger that
must disembark (Aerial Seeding) and has no legal set-up stays embarked instead of being asked for ever.
M214 (D-245) cut the bot's waiting time with every answer as it was: in M212's 22 games at 2,000 points the longest wait went
from 33 seconds to 1.7 and all the thinking from 102 minutes to 7.5. The army rules have an index (`ArmyRulesState::index`), so
a query reads only the effects with the blocks it asks for; the bot remembers lines of sight and contact spots on its own
copies of a state (`GameState::memos`, never part of the state); a simulated turn lists only the answers it reads
(`LegalAnswers`); and "within X\"" is settled by the bounding circles first (`bases_within`). Next is M189 (D-215).
The finished
milestones are in `docs/plan_archive.md`.

The milestone plan is in `PLAN.md`. Before starting work, read the current milestone's section there and stay
inside its scope. For post-V1 work, first add a milestone to `PLAN.md` with its rules and acceptance criteria
(see "Later (post-V1)"), agree it with the user, then work inside it.

## Repository layout

```
CLAUDE.md                 this file
AGENTS.md                 Codex's review rules for pull requests (since 2026-12-11)
README.md                 overview for people visiting the repo (play, build, layout)
PLAN.md                   current and upcoming milestones, with acceptance criteria
docs/plan_archive.md      the finished milestones M0–M154, verbatim
docs/roadmap.md           long-range map: what a full game with any army on any mission still needs, by phase
docs/rules/               verbatim 11th ed Core Rules, one file per section (GW copyright)
  00_index.md             rule number -> file lookup (all 156 rule numbers)
docs/datasheets/          the two New Recruit army rosters behind rosters_44x60.json (GW copyright)
docs/gdmissions/          gdmissions.app's 11th ed pages as Markdown: core rules incl. app-only entries, missions, layouts,
                          detachments, changelogs (third-party, unverified; GW copyright)
  00_index.md             what is in each file
docs/wahapedia/           Wahapedia's 11th ed data export (CSV): datasheets, faction and detachment rules, enhancements,
                          stratagems (third-party, unverified; GW copyright); 00_index.md describes it
docs/decisions.md         index of rule interpretations and design decisions (D-001 ...), cited in code
docs/decisions/D-NNN.md   one file per decision
docs/dev/                 reference: replays, client flags, bot arena, packaging, data regeneration, the compiler cache
  coverage/               the generated datasheet coverage report (M135, D-137), the roster data's cross-check
                          (M137, D-139), the drift report against Wahapedia's latest export (M143, D-145) and the
                          army rules coverage report (M145, D-147)
  data_changes/           a swap's change list, one per swap (M143, D-145; none yet)
  reviews/                the batch reviews: Phase 3's (2026-12-07), batch 4.1's (M155, D-157), batch 4.2's (M170,
                          D-177), batch 4.3's (M183, D-209) and batch 4.5's (M212, D-242)
data/units/<catalogue>/*.json  unit datasheets generated from BSData, one folder per defining catalogue (do not
                          hand-edit; M135, D-137)
data/catalogues/*.json    what each BSData catalogue offers, by path, and a faction's roster data (generated; M135,
                          D-137; M137, D-139)
data/frozen/<commit>/     frozen copies of the datasheets and catalogues older files name, at an old pin (written by
                          --swap; M143, D-145); since M172 the V1 Intercessor Squad as M171 left it (D-179)
data/bsdata/              BSData's wh40k-11e catalogues at the pinned commit, read by the fetch tool; source.json names
                          the commit and the mirror (BSData's repos were removed 2026-11-12; GW copyright)
data/scenarios/*.json     battlefield size, deployment, armies, loadouts
data/deployments/*.json   the mission pack's six deployment maps: edges, zones of any shape, territory line (M118, D-120)
data/missions/*.json      mission files: D-084's block with a name and typed objectives (M118, D-120)
data/missions/primaries/  the primary mission cards, one file each under its deck's folder (M123-M125, D-125)
data/missions/secondaries/  the 18 secondary mission cards, one file each (M128, D-130)
data/layouts/*.json       the mission pack's layouts, measured from the site's images (M130-M132, D-132)
data/missions/matrix.json the mission pack: its mission file, each disposition's primary against each, the matchups'
                          layouts (M126, D-128); data/missions/mission_pack.json is the mission it plays
data/rules/<catalogue>/*.json  the army rules' records, hand-written: structure only, with the source key and its text's
                          hash (M146, D-148)
data/factions.json        the custom battles' factions and their datasheets (D-079)
data/bot_scenarios/*.json  the bot's test scenarios and, in positions/, the game states they start from (D-294)
data/fonts/               the client's fonts (Barlow, Barlow Condensed, JetBrains Mono; SIL OFL 1.1, licences beside them; D-190)
data/armies/*.json        the factions' stock army lists for custom battles (units and loadouts only; D-079), Incursion and
                          Strike Force (M116, D-118), and the matched Incursion pair the game's builder starts on (D-297)
tools/extract_rules.py    PDF -> docs/rules/   (needs pdftotext on PATH)
tools/fetch_bsdata.py     BSData wh40k-11e -> data/units/ (`--all`: every catalogue, the catalogue files, the report)
tools/hull_footprints.json  the footprints of models without a base ("Hull"), by kit with a source, read by the fetch
                          tool (M115, D-117; M136, D-138)
tools/bsdata_corrections.json  corrections over BSData, each keyed by a BSData id with BSData's value, the correction
                          and its sources, applied by the fetch tool (M144, D-146)
tools/test_fetch_bsdata.py  its unit tests on synthetic BSData nodes (CTest D105_FetchTool, when Python 3 is found)
tools/fetch_wahapedia.py  Wahapedia's 11th ed data export -> docs/wahapedia/
tools/measure_sentence_forms.py  the review's measurement of a sentence-form reader over the rules not applied, and
                          their triage by missing block (M155, D-157; `--as-of m169`, M170, D-177; run by no test)
tools/package.ps1         Release build -> VibeHammer.zip for sending the game to someone
tools/build_cache.sh      the compiler cache carried between cloud containers through the project files (2026-12-24)
src/core/                 wh40k_core: headless rules library
src/tools/                wh40k_datasheet_check: the engine's verdict on datasheet files, for the coverage report
src/client_2d/            wh40k_client_2d: raylib + Dear ImGui executable (hotseat play + replay viewer)
  app.hpp, app_*.cpp      the window's App class (app.hpp) and its methods by area; main.cpp only starts it
  logic/                  wh40k_client_logic: the client's raylib-free code (GameSession, editors) (D-024)
src/ai/                   wh40k_ai: the bot opponent, headless (D-054); wh40k_bot_arena exe (bot vs bot stats); wh40k_bot_scenarios exe
                          (set positions against a hard-coded opponent, D-294)
tests/                    wh40k_tests: GoogleTest for wh40k_core, run via CTest
  client/                 wh40k_client_tests: GoogleTest for wh40k_client_logic
  ai/                     wh40k_ai_tests: GoogleTest for wh40k_ai
  replays/*.json          saved replays; each must replay cleanly (regression tests, D-014)
  data/scenarios/*.json   test-only fixture scenarios (roster units on smaller boards, custom battles, M118's maps; not in
                          the client's list)
  data/missions/*.json    test-only mission files (M118)
  data/layouts/*.json     test-only layout files (M126)
  data/armies/*.json      test-only army lists (custom battles of the M73 and M77 replays)
  data/rosters/           synthetic New Recruit / BattleScribe roster exports and their generator (M141, D-143)
  data/units/*.json       test-only datasheets (M111's stand-in TRANSPORTs, M112's stand-in SMOKE unit, M113's stand-in
                          FLY unit, M114's stand-in AIRCRAFT, M115's stand-in Super-Heavy Walker without a base: no
                          datasheet in data/units/ is any of them)
  data/rules/*.json       test-only army rule records (M146, D-148: stand-in ids, one stale; M147 d149_*, M148 d150_*,
                          M149 d151_mend, M158 d164_*, M159 d165_*, M160 d166_*,
                          M161 d167_*, M166 d172_*, M168b d175_*; M162's and M163's records are the catalogue's own)
  data/legacy/            format-1 replays and an M93 save: the fixtures of D-095's migration to format 2
```

## Build and test (Windows, VS 2026 Community, CMake 4.x)

Use the presets in `CMakePresets.json` (created in milestone M1):

```powershell
cmake --preset default                       # configure (Visual Studio 18 2026 generator, x64)
cmake --build --preset debug                 # build all targets
ctest --preset debug                         # run all tests
ctest --preset debug -R AttackSequence       # run a subset
.\build\default\src\client_2d\Debug\wh40k_client_2d.exe
```

The presets are Windows-only. On Linux (e.g. cloud sessions) configure with Ninja and GCC instead; raylib
needs the X11/GL dev packages (libxrandr, libxinerama, libxcursor, libxi, libgl1-mesa):

```bash
cmake -S . -B build/linux -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build/linux && (cd build/linux && ctest)
```
Build with `-j4` in a 4-core cloud container (a full Release build peaks at about 5 GB since D-290). A Linux build
compiles through ccache when it is on `PATH` (`cmake/Ccache.cmake`, `WH40K_CCACHE`) and links with lld
(`cmake/FastLinker.cmake`, `WH40K_LLD`: GNU ld runs out of memory on the Debug test programs in a cloud container). In a
cloud session run `tools/build_cache.sh restore` before configuring and `tools/build_cache.sh save` after a build: it
carries the cache between containers through the project's shared folder (`docs/dev/compiler_cache.md`). The Windows
builds are unchanged.
The three test targets precompile the headers their files share (`cmake/TestPch.cmake`, option `WH40K_TEST_PCH`, on;
about 10% off their build on GCC and MSVC). A test file can then compile without an include it needs: configure with
`-DWH40K_TEST_PCH=OFF` to check a file's own includes.
GCC's `-Wshadow=local` stands in for MSVC's shadowing warnings, but not every MSVC warning has a GCC twin (an unused
generic-lambda parameter, C4100), and MSVC's front end rejects some code GCC accepts (v0.4.0's release found a test
file with a qualified name in a lambda's default argument). The `Windows build` workflow (`.github/workflows/windows.yml`)
checks every change with MSVC (since 2026-12-24; the repository is public, so its runners are free): on every pull
request and push to `main` that changes anything but documentation (the files under `docs/` the tests read count as
code) it builds every target (the engine, the client, the tools and the three test programs) and runs every test: eight
jobs side by side each compile a share of the object files through a compiler cache kept between runs, then one job
merges their caches, builds every target, links and runs every test (a change to a header most files include still
recompiles most files). It starts by itself when the pull request is opened, so it runs alongside Codex's
review. Its result arrives with the pull request's CI events (`subscribe_pr_activity`). A pull request merges only once
it is green on the latest head, as it merges only once Codex is clean: a red run is fixed on the branch first (read the
failing job's log, `gh api repos/{owner}/{repo}/actions/jobs/<job id>/logs`; fix the code, never the check), and a
run that failed for a reason outside the code (a runner or download failure) is re-run once
(`rerun-failed-jobs`). If it goes red on `main`, the next thread fixes it before its own work. While working, avoid
what MSVC flags and GCC doesn't (shadowing, unused parameters, narrowing conversions). The Release workflow builds with
the Visual Studio generator, as the zip ships, and runs every test itself.
Regenerating `tests/replays/` (on purpose only) and the rules for saved replays: `docs/dev/replays.md`.

- Packaging (`tools\package.ps1`), GitHub
  releases and regenerating `docs/rules/` and `data/units/` (`tools/extract_rules.py`, `tools/fetch_bsdata.py`, the
  pinned BSData sha) are in `docs/dev/release_and_data.md`.
- Dependencies come from CMake `FetchContent` pinned to exact tags: raylib, Dear ImGui, rlImGui, nlohmann_json, GoogleTest.
- Treat warnings as errors in `wh40k_core` (`/W4 /WX /permissive-`). Don't silence a warning to get a build through.
- A change is not done until it builds and `ctest` passes. Report test failures as they are; never skip, delete or weaken a test to get to green.
  Exception: a change that touches only `.md` files needs no build or `ctest` (no build step or test reads them), except
  `docs/rules/00_index.md`, which `D119_Coverage` reads (M117).

## Rules: the source of truth

- **Before implementing or changing any game mechanic, look up its rule number in `docs/rules/00_index.md` and read that section file.** Don't implement from memory: 11th edition differs from 10th in many details (e.g. 2" engagement range, allocation groups, consolidation modes, Bolt Rifle firing modes).
- The rules text is verbatim pdftotext output. Sidebars, diagrams and example captions can appear out of order. Rule text is the authority, and examples only illustrate it.
- In section 05, the dice-face tables (hit, wound and save) were transcribed from page images. Everything else is raw extraction.
- If a rule is ambiguous, or `docs/rules/` disagrees with what you expected, **stop and ask**. Don't guess. Record the decision as a new `docs/decisions/D-NNN.md`, with the rule number, and add its line to the index in `docs/decisions.md`.
- Cite rule numbers in code and tests: `// 05.04 Inflict Damage: lowest save roll first` and `TEST(R05_04_InflictDamage, ResolvesLowestRollFirst)`.
- **Known gaps (app-only rules):** the PDF names some rules under "See also" without including their text, because they live in the Warhammer 40,000 app. The ones V1 touches are: Modifying Dice Rolls, Modifying Damage, Modified Characteristics, Characteristic Modifiers, Random Characteristics, Multiple Weapon Profiles (D-001), Target No Longer Eligible or Viable, Closest Model/Unit (M3, M10), Within/Wholly Within (M3, M8), Multiple Battle-shock Rolls (M7, M11), Re-rolls and Rules Sequencing. "Destroyed" is partly covered: the Rules Appendix (`05_reference/25_rules_appendix.md`) has a DESTROYED entry; use that text. Starting Strength/Half-strength, Different Move Characteristics and fight-phase passing are also in the appendix. Never invent the app-only rules. When a milestone needs one, first check `docs/decisions.md`: wording the user supplied is already recorded for Within/Wholly Within (D-009), Closest Model/Unit (D-010), Modifying Dice Rolls and Re-rolls (D-011), Target No Longer Eligible or Viable (D-012), Multiple Battle-shock Rolls (D-015) and Random Characteristics (D-069). That wording is AI-sourced and not verified against the app, so treat it as a working assumption. Since M92 (D-093) the user's ruling is that the app text scraped into `docs/gdmissions/core_rules/` (its *APP* entries) overrides that wording: D-012 is replaced (re-targeting), and D-093 lists what agreed, what changed and what the app adds; cite those app-only rules through D-093. For any other app-only rule, ask the user for the wording and record it in `docs/decisions.md`.
- If `docs/rules/` is missing, ask the user to run `python tools/extract_rules.py`. Don't reconstruct rules from memory.

## Architecture (non-negotiable)

### Library split
- `wh40k_core` is a pure C++20 static library. **It must never include raylib, ImGui, Windows or any rendering/IO-device headers.** It depends only on the standard library and nlohmann_json.
- `wh40k_client_2d` links `wh40k_client_logic` (which links `wh40k_core`) and owns everything visual. It **never mutates `GameState`**. Every game change goes through `GameSession::submit`, which calls `validate_action` before `apply_action`. The client may call core's read-only queries for display and editor choices (`shot_options`, `melee_options`, `max_move_distance_mm`, `move_end_problems`, `check_save_roll`, ...) but contains no rules logic (D-024).
- `wh40k_client_logic` must not include raylib, ImGui or OS headers (checked on every build, like core).
- `wh40k_ai` (the bot, D-054) links `wh40k_client_logic` and must not include raylib, ImGui or OS headers. The bot is a player, not the rules: in a live game it acts only through `GameSession::submit`, and legality comes only from the engine. Only `src/ai/simulator.cpp` may call `apply_action`, on a scratch copy with the bot's own dice, so the bot never sees the real future rolls.
- `wh40k_tests` links only `wh40k_core`. `wh40k_client_tests` links `wh40k_client_logic`. `wh40k_ai_tests` links `wh40k_ai`.

### Two sides
- There are exactly two sides: `enum class Side : uint8_t { A, B };`. Every unit belongs to a side.
- Rules use "active player / opposing player" (01.03). Model that as `Side active_side()`, which changes while a unit is selected to move, shoot or fight. Don't hard-code "the player whose turn it is" where the rule says active player.
- Multi-seat play is out of scope. Don't add seat or player abstractions to core. The client may let the bot (D-054) control a side; which sides are bots is client state, never part of `GameState`.

### Engine API (the only way in or out)
```cpp
// All free functions or members of a stateless Engine; GameState is a plain value type.
std::vector<GameAction> legal_actions(const GameState&, Side);          // what this side may do now
ValidationResult        validate_action(const GameState&, Side, const GameAction&); // ok + rule-cited reasons
std::vector<GameEvent>  apply_action(GameState&, Side, const GameAction&);          // precondition: validated
std::vector<GameEvent>  start_game(GameState&);                                     // NotStarted -> first decision
Side                    active_side(const GameState&);                              // 01.03
// apply_action/start_game also have DiceSource& overloads so engine tests can use ScriptedDice.
// apply_action also has a (..., DiceSource&, GameState& backup) overload that reuses a scratch rollback copy (M54, D-068).
// D-095 (M94): every dice roll is a RollDice decision for its roller. apply_action/start_game answer each one inline,
// from the same dice (as before M94); apply_action_paced/start_game_paced (the same overloads) stop at it, as
// GameSession and format-2 replays play. Answering every RollDice after a paced action gives exactly the inline result.
bool                    roll_pending(const GameState&);                             // a RollDice is pending
std::optional<RollDiceInfo> roll_dice_info(const GameState&);                       // what it rolls, for display
// D-096 (M95): a reaction window is a UseStratagems decision for the side that can use a stratagem there, answered by
// DeclineStratagems (listed first) or UseStratagem. apply_action/start_game decline every window inline (so inline play
// is M94's); the paced overloads stop at it. D-097 (M96): windows that follow no roll (EndOfPhase, AfterAttacks) too;
// Fire Overwatch's unit then answers a SnapShoot decision with a Shoot of type Snap. D-099 (M97): UseStratagem also
// answers the Shoot decision (15.05 Explosives, after the Shoot templates), and an AfterChargeMove window offers 15.06
// Crushing Impact; each starts FlowState::effect: SelectModelAndEnemy, its RollDice, then OrderCasualties (06.02).
// D-103 (M101): SelectPrecisionGroup is the attacker's decision at the start of 05.03 for a [PRECISION] batch; a Shoot
// of type Indirect is 10.07. D-104 (M102): ChooseAutomaticWounds is the attacker's 24.23 choice ([LETHAL HITS] with
// [DEVASTATING WOUNDS]); SelectRandomAttackWeapons answers DeclareMeleeAttacks first, then RollDice{MeleeAttacks} rolls
// a melee weapon's random A before the Fight declaration; RollDice{SustainedHits} rolls a random [SUSTAINED HITS] X.
// D-108 (M106): Stage::PreBattle (after deployment) holds PreBattleAbilities decisions, answered by SkipScoutMove or
// StartScoutMove (then MoveModels with MoveType::Scout); inline play stops there too (a player's choice, not a roll).
// D-114 (M112): two more window timings, AfterSelectedToFight (15.03 Epic Challenge, its UseStratagem naming the
// CHARACTER model) and StartOfPhase (15.10 Smokescreen, at the start of the opponent's Shooting phase).
// D-149 (M147): a record's mandatory re-roll of 1s is its roller's RollDice{Reroll} just after the roll; a record's
// optional re-roll or roll change is UseRule{record, effect, block, dice}, answering the AfterRoll window's
// UseStratagems (inline play declines it, as every window).
// D-150 (M148): a record's triggered rules: a trigger's optional rules are UseRule{record, effect, 0, {}, unit} in a
// window of that moment (AfterSelectedToShoot, CommandAbilities, AttackAllocated, StartOfTurn, ...; declined inline);
// ChooseRuleOption and SelectRuleTargets are player decisions (inline play stops there); the rules' rolls (RuleTest,
// RuleMortalWounds, RuleRoll) are RollDice answered inline.
// D-151 (M149): a faction stratagem is UseStratagem{record_stratagem(i), unit, ..., also, discount} in the window of its
// WHEN (or at the Shoot decision for "your Shooting phase"; declined inline); HealWound and ReturnModel are player
// decisions (inline play stops there; StopReturningModels answers an optional ReturnModel).
// D-152 (M150): a rule's Normal move is UseRule / UseStratagem in an AfterMoveEnded window (or at the Consolidate
// decision: UseStratagem, and StartConsolidation{normal_move}), then the movement sub-machine's MoveModels with
// MoveInProgress::rule_move_in; Redeploy answers decision::Redeploy in Stage::Redeploy (inline play stops there).
// D-153 (M151): a fight on death's D6 is RollDice{FightOnDeath} (the destroyed model's player, answered inline); its unit
// then answers 12.08's ForcedFight.
// D-199 (M181b): a window a core stratagem's effect closed opens again once the effect is resolved
// (StratagemWindow::reopened); replays and saves are format 9, and formats 3-8 decline it.
bool                    window_pending(const GameState&);                           // a window is pending
std::optional<WindowInfo> window_info(const GameState&);                            // what it offers, for display and the bot
std::optional<std::string> forecast_stratagem_problem(const GameState&, Side, Stratagem, WindowTiming,
                                                      std::optional<UnitId>, UnitId, ...); // D-100: a window's refusal, were it opened now
```
- `GameState` holds a **`PendingDecision`** describing whose input the engine is waiting for, and of what kind (choose unit to move, choose move type, place model, select targets, order allocation groups, pick model to remove, pile-in, pass, make a dice roll, ...). Every action answers the current pending decision. Reactive decisions belong to the opposing side (allocation order, model removal, save rolls, etc.) and flow through this same mechanism.
- `GameAction` and `GameEvent` are `std::variant`s of small serializable structs. Events drive UI animation and the dice/combat log, and they carry rule numbers.
- `ValidationResult` reasons cite rules, e.g. `"03.03: model 4 is more than 2\" from every other model in its unit"`.

### Determinism and state
- `GameState` is a value type: copyable, comparable (`operator==`), and fully JSON-serializable with nlohmann (`to_json`/`from_json`). Round-trip tests are mandatory for every new state field.
- All randomness goes through a `DiceSource` interface. Production uses a seeded PRNG whose seed and position live in `GameState`. Tests use `ScriptedDice` with exact rolls, which is how every combat test is written.
- Never use `std::rand`, `std::random_device`, wall-clock time, unordered-container iteration order, or pointer values in game logic.
- Replays: an initial `GameState` plus a list of `(Side, GameAction)` must reproduce the final state exactly. Saved replays in `tests/replays/` are regression tests.

### Geometry
- Units: `float` millimetres internally. `constexpr float MM_PER_INCH = 25.4f;`. Convert at the boundary: data files use inches, the UI shows inches.
- Positions are 2D (x, y) on the battlefield plane. Terrain is 2D too (D-087, M88): areas and features are footprints
  (convex polygons or circles, `geometry/terrain_shape.hpp`) with no floors, so `z` stays 0 and vertical rules ("5\"
  vertically", 13.06 Moving Vertically, Plunging Fire) are not modelled (`TODO(z)`). Without terrain every terrain
  check is skipped, so old scenarios play exactly as before.
- Distances are measured edge-to-edge between bases (01.04): `center_distance - r1 - r2`, clamped at 0.
- Bases are `struct Base { BaseShape shape; float diameter_mm; float length_mm; }`, round or oval (D-074). An oval
  model has a `facing_deg` (stored modulo 180, omitted from JSON at 0), and a move's path vertices can carry facings.
  Use the shape helpers (`geometry/` in core, `logic/base_shape` in the client, `src/ai/bounds.hpp` in the bot), and
  don't assume circles anywhere else. Round-to-round results must stay bit-identical to the circle code.
- **Tolerance policy:** all "within X" checks use `dist <= X + EPS` and all "more than X" checks use `dist > X + EPS`, with `constexpr float EPS_MM = 0.01f;`. Base contact means `dist <= EPS_MM`. Use the helpers in `geometry/`. Never compare raw floats in rules code.
- Moves are lists of straight-line segments (03.01). Distance moved is the sum of segment lengths, and rotation is free. Validate the path against enemy bases and battlefield edges, not only the end point.

### "If possible" rules
Charge, pile-in and consolidation rules contain "if possible" and "as close as possible" clauses. For V1, enforce the hard constraints (end closer, end engaged, distance limits, coherency) and leave "if possible" optimality to the player. Mark each such spot with `// TODO(if-possible): <rule>` so it can be tightened later.

## Code conventions

- C++20. Use `std::variant`/`std::visit` for actions and events. A variant of many alternatives that many files copy
  (the events, actions, decisions, abilities, record blocks and steps) is declared with `WH40K_VARIANT_COMPILED_ONCE`
  (`core/types/compiled_once.hpp`) and defined in one .cpp, so its copy and move code is compiled once (D-290); its
  alternatives' list is the `<Name>Variant` alias. `GameState`'s special members are defaulted in `game_state.cpp`. Use `std::optional` instead of sentinel values. Use strong ID types (`struct UnitId { uint32_t v; }`) instead of raw ints.
- Namespaces: `wh40k::core`, `wh40k::client`.
- Files: `snake_case.hpp/.cpp`. Types: `PascalCase`. Functions and variables: `snake_case`. Constants: `kPascalCase` or `UPPER_CASE` for unit-conversion constants.
- No exceptions for rule violations. Those go in `ValidationResult`. Exceptions are only for programmer errors and corrupt data files.
- No globals or singletons in core.
- Keep functions small and rule-shaped: one function per rule step where practical (`make_hit_rolls`, `make_wound_rolls`, `create_allocation_groups` ...).
- Unit-specific abilities (Bolter Discipline, Synapse, etc.) were **out of scope for V1**. Since M146 (D-148) a rule is
  applied only through its record in `data/rules/` (or, from M151, a hand-written rule behind the record interface),
  whole or not at all; any other is loaded, its text displayed, and listed as not applied.
- Unit core abilities (24.08 Deadly Demise, 24.12 Feel No Pain, 24.31 Scouts, ...) are typed from their names since M103
  (`AbilityText::ability`, `model/unit_ability.hpp`; queries in `rules/core_abilities.hpp`; D-105). Feel No Pain and
  Deadly Demise are applied since M104 (D-106; `engine/unit_abilities.cpp`), Stealth, Lone Operative and Fights First
  since M105 (D-107; the queries in `rules/core_abilities.hpp`), Scouts and Infiltrators since M106 (D-108;
  `engine/pre_battle.cpp`, `state/pre_battle.hpp`, `state/deployment.cpp`), Leader and Support since M107 (D-109:
  attached units, `model/attached.hpp`, `data/attachment.hpp`), Deep Strike since M110 (D-112: `state/reserves.hpp`,
  `engine/reserves.cpp`), Firing Deck since M111 (D-113: `state/transports.hpp`, `engine/transports.cpp`), Hover since
  M113 (D-115: `rules/flying.hpp`), Super-Heavy Walker since M115 (D-117: `rules/super_heavy_walker.hpp`), and the
  app's Damaged since M117 (D-119: `is_damaged`, in `select_weapon_target`): every core ability is applied; a rule that
  needs one must refuse
  an unreadable instance (`unit_ability::Unknown`) rather than ignore it. In an attached unit each model has its own
  datasheet's keywords and core abilities (`model_has_keyword`, `model_abilities`, `every_model_has`): read them
  through those queries, never `Unit::keywords` / `Unit::abilities` alone (they are the bodyguard's).
- Actions (16.01, M108, D-110): `core/state/unit_actions.hpp` (the card), `core/rules/unit_actions.hpp` (eligibility,
  STARTS / UNITS / USE LIMIT), `engine/unit_actions.cpp` (start, completion, the ends after a move or a battle-shock).
  Effects beyond the completion record, and the missions' own clauses, wait for Phase 2's missions.
- Secured objectives (14.03, M109, D-111): `core/state/securing.hpp` (a rule that secures), `core/rules/securing.hpp`
  (`objectives_to_secure`), `engine/objectives.cpp` (securing after the end-of-phase control check; the loss in
  `update_objective_control`). The factions' own securing rules wait for Phase 3.
- Strategic reserves (20, M110, D-112): `GameState::reserves` (not on the battlefield, as `undeployed`: no query sees
  them; read them through `find_in_reserves`), `core/state/reserves.hpp` (the queries; the set-up's rules are
  `set_up_problem_details`, which reads where the unit is), `engine/reserves.cpp` (the ingress move as a `DeployUnit`
  answering Move Units or 15.07's `IngressMove`, the end of battle round 3). A scenario or list places units with
  `"reserves"` (and `"points_limit"`); repositioned units (20.02) wait for a rule that removes a unit.
- Transports (18, M111, D-113): `GameState::embarked` (`EmbarkedUnit{transport, unit}`, not on the battlefield, as
  `reserves`: read them through `find_embarked`, `embarked_units`, `find_unit_anywhere`), `core/model/transport.hpp`
  (the datasheet's capacity block, `Unit::transport`), `core/state/transports.hpp` (capacity, embarking, the disembark
  modes, the proposals, Firing Deck's weapons; the set-up's rules are `set_up_problem_details`, which reads where the
  unit is), `engine/transports.cpp` (embarking, the disembark move, the emergency disembark queued by
  `model_destroyed` and resolved before deadly demises, Firing Deck's weapons on the transport model). The fetch
  tool reads BSData's Transport text into the block (D-139, D-211, D-243).
- Flying and surging (21, M113, D-115): `core/rules/flying.hpp` (FLYING units and models, Hover, the 2", which models
  fly through), `core/state/surging.hpp` (a rule that allows a surge move, the watch and the offers),
  `core/rules/surging.hpp` (the triggers, eligibility, the surge targets, After Moving), `engine/movement.cpp` (the
  declaration, the distance, the paths, `move_reach`), `engine/charge.cpp` (the declaration before the charge roll),
  `engine/surging.cpp` (watching a unit's shooting, the offers, the roll, the end of the move).
- Aircraft (23, M114, D-116): `core/rules/aircraft.hpp` (AIRCRAFT units and models, the moves they may make, the units a
  pile-in, consolidation or surge move ignores, engaged solely with AIRCRAFT units, who may charge and fight whom),
  `engine/reserves.cpp` (`place_aircraft_in_reserves` on leaving the End of Turn step; 20.03's repositioned units),
  the loader and `data/army_list.cpp` (23.01). Plunging Fire (23.03, 22.05) waits for the z axis.
- FRAME and Super-Heavy Walker (17.02, 24.35, M115, D-117): `core/rules/super_heavy_walker.hpp` (who walks super-heavy,
  what the move passes, FRAME models), `engine/movement.cpp` (the GainMobile declaration, the paths, `move_reach`, the
  D6 after the commit). A hull's footprint is data (`tools/hull_footprints.json`); a rectangle is `TODO(hull-rectangle)`.
- Battlefield roles (M118, D-120): `core/geometry/region.hpp` (zones of any shape: convex pieces, D-009's within, wholly
  within and distance), `core/state/deployment_map.hpp` (`GameState::deployment_map` and `attacker`; its geometry derived,
  ignored by `==` and JSON), `core/state/battlefield_roles.hpp` (roles, edges, `zone_of`, territories, No Man's Land,
  quarters, the centre, objectives by kind). Read a side's zone through `zone_of` (or `battlefield_edge_of`), never
  `SideInfo::deployment_zone` alone: it is absent on a map; a strip is measured exactly as before M118.
- Mission state (M119, D-121): `core/state/mission_state.hpp` (tags, operation markers, the turn history; in
  `Mission::state`, only with `"mission_state": true`), `core/state/mission_queries.hpp` (`battle_turn`, the tag and
  marker queries, the history's: destroyed this or the previous turn, by whom, started within range, left the
  battlefield, actions completed; the data check), `core/engine/mission_state.hpp` (the mutators M120+ call:
  `add_tag`, `remove_tag`, `place_operation_marker`, `remove_operation_marker`) and `engine/mission_state.cpp` (the
  recording hooks: the start of each turn, every model and unit destroyed through `detail::unit_destroyed` (never push
  `UnitDestroyed` directly), embarking, 23.02, completed actions, the lifetimes' ends).
- Mission actions (M120, D-122): the card's fields on `ActionDefinition` (`core/state/unit_actions.hpp`: subject, its
  conditions, `different_subject`, `completes_if`, `restriction`, the effects), `core/rules/unit_actions.hpp`
  (`action_subjects`, `start_action_problem` with a subject, `completion_problem`, the D-122 data check),
  `engine/unit_actions.cpp` (one `StartAction` per subject, the effects through M119's mutators, the
  `RemoveOperationMarker` decision in the End of Turn step).
- Scoring (M121, D-123): `core/state/scoring.hpp` (the card, its blocks, rows, tests, counts and filters; `VpCaps`),
  `core/rules/scoring.hpp` (`count_items`, `evaluate_block`, `block_due`, `house_scoring_card`, `check_scoring_data`),
  `engine/scoring.cpp` (`detail::score_mission` at the start and end of the Command phase, the End of Turn step, the end
  of the last battle round and of the battle; the caps), `serialization/scoring_json.cpp` (strict, defaults omitted).
  A new count is a set or filter there, never code per card.
- Card rules (M122, D-124): `core/state/card_rules.hpp` (`CardRule` in `ScoringCard::rules`, `SelectionDue` in
  `Mission::selections_due`), `core/rules/card_rules.hpp` (`card_selection`: the candidates and how many; the data check
  is `check_scoring_data`'s), `engine/card_rules.cpp` (queued in `turn_phases.cpp`'s Start of Battle Round, Start of Turn
  and End of Turn steps; the `SelectCardItems` decision; the "each time" hooks after a committed move, an ingress, a
  disembark and `detail::unit_destroyed`).
- Primary cards (M123, D-125): `core/state/force_disposition.hpp` (the five dispositions), `core/data/primary_cards.hpp`
  (a card file: `parse_primary_card`, `attach_primary_card`), the scenario loader's `"primaries"`; the cards in
  `data/missions/primaries/`, each row tested as `MC_<Card>_*`; a card's actions are M120's definitions with an effect
  label of our own (D-126: Reconnaissance and Priority Assets; D-127: Disruption, all 25 in).
- The mission sequence (M126, D-128): `core/state/mission_pack.hpp` (`MissionPack` in `Mission::pack`, `RollOff` in
  `FlowState::roll_off`, `is_mission_pack`), `engine/mission_sequence.cpp` (the roll-offs, `ChooseAttacker`), the
  stages' wiring in `advance.cpp` / `turn_phases.cpp` (Stage::DetermineRoles, Deploy, DetermineFirstTurn, PreBattle),
  `side_to_deploy`'s pack branch (`state/deployment.cpp`), the loader's `parse_mission_matrix`, `parse_layout_file` and
  `expand_mission_pack` (`data/scenario_loader.cpp`). A layout file is `"kind": "vibehammer-layout"`.
- Secondary missions (M127, D-129): `core/state/secondary.hpp` (`Secondaries` in `Mission::secondaries`: the deck, each
  player's `SecondaryHand`, the dues of the step), `core/data/secondary_cards.hpp` (a card file, `attach_secondary_deck`),
  `core/rules/secondaries.hpp` (the active cards, WHEN DRAWN's conditions, the card a deck card becomes, the data check),
  `engine/secondaries.cpp` (step 6, the draws, WHEN DRAWN, the swap, achieving and discarding), `end_of_turn_rules`
  (`turn_phases.cpp`: with a deck the End of Turn step's rules run before its secondary decisions). A secondary card a
  player holds is a `ScoringCard` of kind Secondary; one no longer active keeps its entry (`ScoringCard::active`). The
  18 cards (M128, D-130) are `data/missions/secondaries/`, each row tested as `MC_<Card>_*`.
- Polygon objectives and the terrain editor (M129, D-131): `ObjectiveArea::shape` and `objective_from_polygon`
  (`core/state/mission.hpp`), measured by `objective_gap_mm` and `objective_shape` (`core/state/objectives.hpp`),
  12.08's reach as `MoveReach::required_any_terrain` (`engine/movement.cpp`), `layout_preview_state`
  (`core/data/scenario_loader.hpp`); the editor's document `client_2d/logic/layout_editor.hpp` (`LayoutEditor`, no
  raylib) and its screen `client_2d/layout_editor_screen.cpp` (flags in `docs/dev/client_flags.md`).
- The client for missions (M133, D-135): `mission_pack_battle_scenario` and `MissionPackChoice`
  (`core/data/army_list.hpp`); in `client_2d/logic/`: the builder's pack (`ArmyBuilder::use_mission_pack`,
  `set_disposition`, `set_pack_layout`), `card_text.hpp` (a card in words, from its structure only: no card text is
  stored), `mission_view.hpp` (the Mission panel's view, the board's marks, tag and hover lines), `mission_picks.hpp`
  (the secondary choice and a card rule's checklist, checked with `validate_action`); the screens
  `client_2d/mission_panel.cpp`, `board_view.cpp`'s `draw_mission_marks`, `decision_panel.cpp`'s `draw_mission_picks`.
- The bot for missions (M134, D-136): `core/rules/scoring_forecast.hpp` (`scorings_after_turn`, `forecast_vp`,
  `objective_values`: read-only, one scratch copy), `ai/normal/mission_values.hpp` (`cards_on`, `card_values`: the four
  timed values per objective, `area_vps`), read by `objectives.cpp`, `army_plan.cpp`, `move_score.cpp` and
  `shooting.cpp`; the arena's `mission_pack_battle_state` and `matrix_choice` (`ai/arena.hpp`).
- The roster data (M138, D-140): `core/data/catalogue.hpp` (`Catalogue`: a `data/catalogues/` file read strictly and
  written back exactly; its derived army faction keywords; `available_dispositions`, `available_units`,
  `enhancements_of`, `enhancement_bearer_problem`, `bodyguards_with`, `warlord_rule`). An enhancement's name is not
  unique in a catalogue: look it up with its detachment. `Datasheet::transport_text` is display only (no capacity).
- Muster Armies (M139, D-141): `ArmyRoster` and `ArmyEnhancement` (`core/data/army_list.hpp`; format 2, strict),
  `core/data/muster.hpp` (`muster_problems`, `roster_enhancement`, `roster_bodyguards`), `roster_unit_limit`,
  `army_points(list, faction, resolve)` (enhancements counted), `disposition_problem` (a mission-pack battle's
  disposition); the scenario's unit `"warlord"`, `"enhancement"` and `"bodyguards"` (`scenario_loader.cpp`). Problems keep
  the builder's citation form (`NN.NN: `, `NN.NN (D-NNN): `, `D-NNN: `). The arena and the builder's starting lists play
  the stock lists without their rosters (every pairing of the matrix) until M140/M142.
- The builder for every faction (M140, D-142): `core/data/faction_index.hpp` (`faction_index`, `catalogue_faction`);
  in `client_2d/logic/army_builder.hpp`: `faction_choices`, `ensure_faction`, `start_roster`, the roster's setters
  (`set_army_faction`, `set_detachment`, `set_roster_disposition`, `set_warlord`, `set_enhancement`) and views
  (`roster_view`, `warlord_options`, `enhancement_options`), `add_list(side, AddUnitFilter)`, `coverage`; per-datasheet
  facts are read once per builder. The screen's flags `--open-add` and `--open-detachments` (`docs/dev/client_flags.md`).
- Roster import (M141, D-143): `core/data/xml_reader.hpp` (XML into BSData's JSON convention), `core/data/zip_reader.hpp`
  (`inflate_raw`, `read_zip`, `crc32`), `core/data/roster_export.hpp` (`parse_roster_export`: bytes to `RosterExport`),
  `core/data/roster_import.hpp` (`import_roster`: `RosterImport`'s list and unmatched entries; the game system's pinned
  ids); core reads no export file. `client_2d/logic/roster_file.hpp` reads the file and finds the faction
  (`FactionIndexEntry::bsdata_id`); the builder's `import_roster` / `load` and the arena's `--army-a` use it. Fixtures:
  `tests/data/rosters/` (`make_fixtures.py` rebuilds them).
- Random rosters and the soak (M142, D-144): `core/data/random_roster.hpp` (`random_roster_army`, the pool and why a
  datasheet is left out: `random_roster_pool`, `random_roster_exclusions`, `unmusterable_reason`, `undrawable_reason`),
  `core/data/random_unit.hpp` (D-079's SplitMix64 and random unit, shared with `random_army`),
  `refused_ability_problem` (`core/data/scenario_loader.hpp`: `build_game_state`'s check of unreadable core abilities);
  the arena's `random_rosters_battle` / `random_rosters_pack_battle` (`ai/arena.hpp`) and `ai/soak.hpp` (`run_soak`).
- The modifier pipeline (M145, D-147): `core/rules/modifier_pipeline.hpp` (`Modifier` with its source, `apply_modifiers`,
  02.02.01's order and limits, `apply_distance_modifiers`, `apply_dice_modifiers`, `roll_modifiers` and D-011's caps,
  02.02.02's `IgnoreModifiers`), `core/rules/characteristics.hpp` (`model_move`, `model_toughness`, `model_save`, ...,
  and their value helpers: read a model's characteristics through them, never `Model::characteristics` in play),
  `core/rules/weapon_abilities.hpp` (`weapon_abilities(unit, model, profile)`: a profile's own abilities and the granted
  ones; read them through it at attack time, never `has<ability::...>` on the profile alone), `attack_values` in
  `core/rules/attacks.hpp` (an attack's modifiers by source, read by the engine, the bot's odds and the client's
  previews). A new modifier is a source there, never a hand-written adjustment.
- The rules inventory (M145, D-147): `core/state/army_rules.hpp` (`RuleKey`, `InventoryRule`, `ArmyRulesState`),
  `core/data/rules_inventory.hpp` (`side_inventory`, `catalogue_inventory`, `add_army_rules`, `fnv1a64`), the
  catalogues' `"stratagems"` stubs and rule `"id"`s (`Detachment::stratagems`), `wh40k_datasheet_check --rules` and the
  report `docs/dev/coverage/army_rules.{md,json}` (written by `fetch_bsdata.py --all`, checked by
  `D147_ArmyRulesReport`); in the client `pregame_notice.hpp` and `datasheet_view`'s labels.
- The record kernel (M146, D-148): `core/state/rule_record.hpp` (`RuleRecord`, `RecordEffect` with `RecordWhen` and
  `RecordWho`, the `RecordBlock` variant, `parse_rule_record`: strict, `later()` names the milestone of a refused key),
  `core/data/rule_records.hpp` (`load_rule_records`, `LoadedCatalogue::records`), `core/state/shared.hpp` (`Shared<T>`),
  `core/data/record_attachments.hpp` (`attach_records`, `RecordAttachment`; called by `build_game_state`; a core ability
  or keyword granted is written into `Model::granted`), `core/rules/record_effects.hpp` (`records_in_play`,
  `record_characteristic_effects`, `record_attack_effects` decided when a batch is gathered, `add_record_weapon_abilities`,
  `record_cover`, `battle_shock_dice`), the inventory's `apply_records`. Read a characteristic, a weapon's abilities, a
  unit's toughness or Ld through the forms that take the state (`model_toughness(state, unit, model)`,
  `weapon_abilities(state, ...)`, `target_toughness(state, ...)`, `leadership_target(state, ...)`); the unit-only forms
  don't see records. A record's mutable state (uses, selections, durations) goes in a plain field (`GameState::rule_uses`,
  `rule_effects`), never in `ArmyRulesState`.
- Re-rolls and roll changes (M147, D-149): `RecordReroll`, `RecordSetRoll`, `RecordEffect::optional` and `limit`
  (`core/state/rule_record.hpp`), `RuleUse`, `RuleLimit` and `RuleBlockRef` (`core/state/rule_uses.hpp`;
  `GameState::rule_uses`), `record_roll_rules` and the attack's `roll_rules` (`AttackProfile::roll_rules`, decided when
  the batch is gathered; `core/rules/record_effects.hpp`), `unit_within_range_of_objective`
  (`core/state/objectives.hpp`), `engine/stratagems.cpp` (`after_roll`: the mandatory re-rolls' `RollDice{Reroll}`, then
  `park_twin_linked_rerolls`, then the window; `UseRule`; `RollChangedByRule`; `end_rule_uses`), `WindowInfo::rule_options`
  and `RollDiceInfo::reroll_*` for display. A die re-rolled or set is in `StratagemWindow::rerolled` / `set_dice` (and
  `PendingWoundRerolls::rerolled`): never re-roll one again. A once-per use goes in `rule_uses`, never in
  `ArmyRulesState`.
- Triggered effects (M148, D-150): `RecordOn`, the steps (`RecordTest`, `RecordMortalWounds`, `RecordSelect`,
  `RecordChoose`, `RecordRollStep`, `RecordCp`), `RecordEffect::trigger`, `steps`, `block_option`, `lifetime`
  (`core/state/rule_record.hpp`); `ActiveRuleEffect`, `RuleLifetime` and `TriggeredRule` (`core/state/rule_uses.hpp`;
  `GameState::rule_effects`: every persisting effect and selection, ended by `end_rule_effects`); `QueuedRule`,
  `RuleResolution`, `DeferredShooting` (`core/state/triggered_rules.hpp`; `FlowState::rule_queue`, `rule_running`,
  `deferred_shooting`); `engine/triggered_rules.cpp` (`fire_trigger`: 01.03.02's queue; `start_rule`, each step's
  decision or roll, `finish_rule` firing `rule_used`; the attack-allocated window); the trigger sites in
  `turn_phases.cpp` (`fire_moment`), `shooting.cpp`, `fight.cpp`, `attack_flow.cpp` (has shot, allocation) and
  `mission_state.cpp` (destroyed). A selection is read by name (`{"selected": name}`), never a per-rule field: a new
  rule that selects or reads one (M149's Endless Ire, M150's Eager for Vengeance) reuses it. A trigger site fires only
  with records in play (`records_in_play`), so the off path is unchanged.
- Faction stratagems (M149, D-151): the id (`core/state/stratagems.hpp`: `is_core_stratagem`, `record_stratagem`,
  `stratagem_record`; JSON `"record:N"`), `RecordStratagem` and `RecordTarget` (`core/state/rule_record.hpp`; also
  `RecordHeal`, a roll step's `table`, `RecordEffect::stratagem_cost` and `if_in_aura`), `core/rules/record_stratagems.hpp`
  (`faction_stratagems`, `stratagem_label`, `stratagem_base_cost`, `faction_stratagem_problem`, `faction_target_sets`,
  `can_use_faction_stratagem`, 15.01.01's `stratagem_discounts` / `discounted_cost` / `best_discount`),
  `engine/stratagems.cpp` (the answers, the use, its `RuleUse`), `engine/triggered_rules.cpp` (the windows,
  `start_faction_stratagem`), `engine/healing.cpp` (app 02.02.04 / 01.02.03; `Unit::destroyed_models`, kept only while
  its side has a heal record), `returned_model_problem` (`state/deployment.hpp`); the client's `stratagem_card`
  (`client_2d/logic/stratagem_picks.hpp`). Read a stratagem's name and cost through `stratagem_label` and
  `stratagem_base_cost` (the core-only `stratagem_name` / `stratagem_cost` don't know a record); loop the core ten with
  `kAllStratagems` and a side's own with `faction_stratagems`.
- Out of sequence, and eligibility (M150, D-152): the trigger `ends_move` (`FlowState::ended_move`, `note_move_ended`
  at a Movement phase commit, an ingress or a disembark; `fire_move_ended` once `move_end_decision_pending` is false),
  a rule's move (`RecordMoveStep`, `begin_rule_move`, `MoveInProgress::rule_move_in`, `rule_move_problem` in
  `core/rules/record_effects.hpp`; `revert_move` keeps it), Overrun (`RecordConsolidation`, `record_consolidation`,
  `normal_move_instead_problem` and `rule_move_instead_of_consolidation` in `engine/fight.cpp`, `at_consolidate_step`
  in `engine/stratagems.cpp`), eligibility (`RecordEligible`, `record_eligible_after`, read by `unit_shoot_problem`,
  `shooting_type_problem`, `declare_charge_problem`), the Charge roll's modifier (`record_charge_bonus`,
  `detail::charge_roll_for`), and redeploying (`engine/redeploy.cpp`: `after_deployment`, `Stage::Redeploy`,
  `decision::Redeploy`, `RuleResolution::redeployed` / `redeploying`). A new rule move reuses the `move` step; never
  start a `MoveInProgress` for a rule by hand.
- The long tail (M151, D-153): hand-written rules (`RecordHandWritten`, `hand_written_block` in
  `core/rules/record_effects.cpp`: `kHivePredators`, `kBlackCrusade`; `RuleStatus::HandWritten`), target-conditioned
  grants (`RecordGrant::attacks`, read by `record_attack_effects`; `add_record_weapon_abilities` skips them), app
  05.03.02's pools (`AttackProfile::precision_on_critical_hit`, `AttackFlow::precision_hits` / `pools`,
  `split_precision_pool` and `start_pool` in `engine/attack_flow.cpp`), app 05.04.05 (`RecordFightOnDeath`,
  `record_fight_on_death`, `FlowState::fights_on_death` / `fighting_dead`, `queue_fight_on_death`,
  `make_fight_on_death_roll`, `remove_fighting_dead` in `engine/unit_abilities.cpp`), Black Crusade's count
  (`ActiveRuleEffect::wounds`, `AttackProfile::devastating_count`, `resolve_devastating`), `choose`'s `"unlike"`
  (`excluded_option`) and one choice per stratagem use (`shared_option`, `engine/triggered_rules.cpp`), and
  `RecordWhen::WoundsRemaining`. A new rule no block fits is a hand-written block with a name, never code keyed on a
  rule's name elsewhere.
- Muster rules (M152, D-154): `MusterRule`'s allies form (`AllyAllowance`; `ally_rules`, never `muster_rule`, which is
  Towering Example's), `offered_keywords` (a datasheet's keywords with its link's), `CategoryLimit::conditional` read
  through `category_limit_cap(limit, size, detachments, army)` (the army's datasheet names), `ally_units` /
  `ally_problems` (`core/data/muster.hpp`); the fetch tool's `type_ally_rule`, `cap_steps`, `correct_bearer` and
  `bearer_crosscheck`. A new allies rule is a typed sentence form, never text the engine reads.
- The client for army rules (M153, D-155): core's read-only `selection_attack_values` (`core/rules/attacks.hpp`: the
  values a batch's profile is built from), `record_charge_modifiers`, `battle_shock_dice_records`, `auras_in_play` and
  `records_in_effect` (`core/rules/record_effects.hpp`); in `client_2d/logic/`: `army_rules_view.hpp` (modifiers with
  their sources, the attack, charge and battle-shock lines, the datasheet's lines, `aura_views` / `aura_circles` /
  `aura_tooltip`, `stratagem_list`), `stratagem_picks.hpp` (`core_stratagem_card`, `rule_card`, `decision_cards`),
  `decision_headline` (`action_text.hpp`), `RingKind::Aura`, `--open-stratagems`. Every view returns nothing without
  records in play; a new block needs its words in `rule_block_words` / `block_words` (`M153_Cards` fails on raw JSON).
- The bot for army rules (M154, D-156): `analysis::OddsCache::set_records` and `records_view(state, key)` (null without
  records in play or with `army_rule_odds` 0: the datasheets' values, as before), read by `snapshot_of`, `threat_ranges`,
  `unit_ranged_volley` / `unit_melee_volley` (`records_pick`: `record_attack_effects` through `attack_values`,
  `record_weapon_attacks`, `record_cover`, `is_damaged`), `hazard_model_equivalents` and
  `mortal_wound_model_equivalents` (`unit_feel_no_pain`); `normal/rule_chooser.hpp` (`chooser_applies`,
  `chooser_answers`, `simulated_value`, `playout_value`, `choose_rule_answer`, hooked after the policy in
  `normal_policy`), `Simulator::step_paced` / `reseed`, `fallback.hpp`'s `preferred_answer` (the playouts' answers);
  `Bot::decide` keeps a class of army-rules answers only with its key on. A new record needs no bot code: the chooser
  values its answers by playing them out (never by a rule's name); a positional answer (a heal's model, a return's
  set-up, a redeploy, a rule's move) is not weighed.
- Conditions, subjects and durations (M158, D-164): the filter's state parts in `RecordUnitFilter` and the attack's in
  `RecordAttackFilter` (`core/state/rule_record.hpp`), read by `state_holds` / `attack_matches` / `against_matches` in
  `core/rules/record_effects.cpp` (with `while_holds`, `effect_models_hold`, the aura's `models` in `source_reaches`,
  and `entry_holds` for `"selected"`); `record_test_modifiers` (read by `make_battle_shock_roll` and the test step); a
  step's condition `step_skipped`, a roll step's `roll_step_modifier`, `"once_each"`'s `option_spent` and the lifetimes'
  `end_rule_effects` / `arm_rule_effects` / `end_unit_rule_effects` (`engine/triggered_rules.cpp`, called from
  `turn_phases.cpp` and `attack_flow.cpp`); `UnitTurnFlags::deep_struck` and `UnitPhaseFlags::targeted` are recorded
  only with records in play. A new condition is a filter part there, never code keyed on a rule's name.
- Triggers and their steps (M159, D-165): the triggers in `RecordTrigger` and their keys in `RecordOn`
  (`core/state/rule_record.hpp`: `victim`, `destroyed_units` / `destroyed_models`, `how`, `battle_shock_tests`, `passed`,
  `result_at_least`, `by`), the steps `RecordPool`, `RecordEndBattleShock`, a step's `RecordUnits` / `RecordFrom` and
  `RecordEffect::step_gate`, the blocks `RecordBattleShockStep` and `RecordFightOnDeath`'s variants; the trigger sites
  (`attack_flow.cpp`'s has fought, `model_destroyed_triggers` / `unit_destroyed_triggers`, `fire_targeted`, `test_taken`
  in `engine/triggered_rules.cpp`; `reserves.cpp`, `transports.cpp`, `charge.cpp`, `movement.cpp`, `turn_phases.cpp`,
  `command.cpp`), the matching (`unit_trigger_holds`, `either_trigger_holds`, `measured_from`; `TriggeredRule::about` is
  the unit a trigger is about, read by `"trigger"`), `battle_shock_step_rule` and `record_fight_on_death`
  (`core/rules/record_effects.hpp`), `set_up_listed` (`core/rules/record_stratagems.hpp`). Every site fires only when a
  record in play has its trigger (`trigger_in_play`). A new trigger is a `RecordTrigger` with its site and its window
  timing, never code keyed on a rule's name.
- Reserves, set-up and moves (M160, D-166): the blocks `RecordSetUpPermission`, `RecordDenySetUp`, `RecordAdvance`,
  `RecordMoveThrough`, `RecordSurge`, `RecordPileIn`, `RecordEnemyFallBack` and the step `RecordToReserves`
  (`core/state/rule_record.hpp`; `check_m160_blocks`), read by `record_set_up_permissions`, `record_set_up_denials`,
  `record_roll_effects`, `record_advance_instead`, `record_advance_forbidden`, `record_move_pass`, `record_surges`,
  `record_fight_move_distance`, `record_enemy_fall_back`, `desperate_escape_dice` / `desperate_escape_modifier` and
  `advance_roll_total` (`core/rules/record_effects.hpp`); `arrival_rules` (`core/state/reserves.hpp`, read by
  `engine/reserves.cpp` and `state/deployment.cpp`'s set-up checks), `remove_into_reserves` (`engine/reserves.cpp`),
  `begin_rule_fall_back` and `remain_stationary_instead` (`engine/movement.cpp`), `SurgeOffer::record`
  (`engine/surging.cpp`, `surge_offer_distance`). A new set-up or move rule is one of these blocks, never code keyed on a
  rule's name.
- Grants, stratagems and objectives (M161, D-167): `GrantedRule::effect` (a conditional grant, `grant_holds_now`) and
  the state forms of the core ability queries (`lone_operative_mm(state, unit)`, `has_stealth(state, ...)`,
  `is_fights_first_unit(state, ...)`, `has_indirect_fire_weapon(state, ...)`, `may_shoot_indirect`); the blocks
  `RecordNoCover`, `RecordIneligible`, `RecordTargetableWithin`, `RecordRider`, `RecordLoseRule`, `RecordOverwatch`, the
  step `RecordSecure`, `RecordAttackFilter`'s `weapons` / `without` / `critical_wound` and the cost change's
  `cost_free` / `cost_stratagems` / `cost_regardless` / `cost_opponent` (`core/state/rule_record.hpp`;
  `check_m161_blocks`), read by `record_denies_cover`, `record_ineligible`, `record_targetable_problem`,
  `record_overwatch_forbidden`, `record_riders` (`core/rules/record_effects.hpp`), `stratagem_increases`
  (`core/rules/record_stratagems.hpp`), `model_save` / `model_invuln_save` with a `WeaponKind`
  (`create_allocation_groups(state, target, kind)`), `AttackProfile::critical_wound_ap` (`split_pools` in
  `engine/attack_flow.cpp`), `lose_rules` and `add_wounds` (`core/data/record_attachments.cpp`). A new grant, save or
  cost change is one of these forms, never code keyed on a rule's name.
- The Marks of Chaos and M162's forms (D-168): `RecordMarks` (a detachment rule's `"muster"`, `RuleRecord::marks`) read
  by `roster_marks`, `mark_options`, `marked_sheet`, `unit_marks` and `mark_problems` (`core/data/muster.hpp`), and in
  play by `record_marks` (`embark_problem`); `ArmyUnit::mark` (format 2, the scenario's unit `"mark"`: a keyword);
  `RecordUnitFilter::used` (`UnitPhaseFlags::rules_used` / `rules_passed`, recorded by `note_rule_used` only when
  `RuleRecord::reads_used`), `RecordOn::option`, `RecordTarget::hit` / `was_eligible_to_fight` with
  `StratagemWindow::victim` / `hit` (`StratagemMoment`), `ModifiedValue::DetectionRange` (read by
  `detection_range_mm`), and `record_keyword` (app 02.01.01: a datasheet name is a keyword of the records' filters,
  never of `has_keyword`). A new muster rule of a detachment is a `"muster"` part, never code keyed on its name.
- M163's forms (D-169): `RecordUnitFilter`'s `none_of`, `all_of`, `visible_to` and `has_ability` (read by `state_holds`
  and `keywords_match` in `core/rules/record_effects.cpp`), `RecordModify`'s `per`, `per_max`, `charge_against` and
  `alone_negative` (read by `record_charge_modifiers`), `RecordEligible::charge_after_rapid_disembark`
  (`record_charges_after_rapid_disembark`, read in `engine/transports.cpp`), `RecordEffect::block_if_passed` (the entry's
  option set by the test step in `engine/triggered_rules.cpp`), `RecordSelect::count_strike_force` / `up_to` with
  `ArmyRulesState::strike_force` (set by `add_army_rules`). A new condition or count is one of these parts, never code
  keyed on a rule's name.
- M164's forms (D-170): `RecordUnitFilter`'s `led`, `chosen_as` / `chosen_option` and `armed_with` / `armed_at_least`
  (read by `state_holds` and `model_matches`), `RecordEvent::DestroyedUnit` (`RuleRecord::reads_destroyed_unit`),
  `RecordOn::unit_if`, `self` and `on_battlefield`, `RecordWho::Trigger` (the trigger's `about` unit),
  `RecordSelect::once_each` (`select_candidates`), `RecordRoll::Leadership` (`record_leadership_reroll`, read by the rule
  test step, a Battle-shock test's too), `RecordEffect::step_option` with `RuleResolution::chosen`, `cumulative` and
  `limit_army` (`use_of`, `begin_effect`), an allocated attack's D modifier (`record_allocated_damage`,
  `record_damage_adjust`, passed to `inflict_damage` as its `DamageAdjust`), `WindowTiming::AfterRuleUsed`, and the
  hand-written `kBodyguardLists`. A new condition, subject or trigger key is one of these parts, never code keyed on a
  rule's name.
- M165's forms (D-171): `RecordOn::units` on a command_phase rule (made for each unit of its side that matches, in
  `triggered_rules`), `RecordTarget::in_reserves` and `up_to_units` (read by `faction_stratagem_problem` and
  `faction_target_sets`; a target in reserves found by `find_in_reserves`), `RecordSelect::targets`
  (`selected_attack_targets`), `RecordEffect::block_if_failed`, a stratagem's AuraRange modify (read by the aura's range
  for the TARGET's models), a stratagem's keyword grant ended with its entry (`strip_ended_grants`), and the inert
  hand-written names (`inert_hand_written`). A new target or selection is one of these parts, never code keyed on a
  rule's name.
- M166's forms (D-172): `ability::Harpooned` (`UnitTurnFlags::harpooned`, marked in `engine/attack_flow.cpp`;
  `harpoon_targets` / `harpoon_problem` in `core/rules/charge.hpp`; `DeclareCharge::harpooned` and
  `ChargeInProgress::harpooned` in `engine/charge.cpp`), `RecordRider::army` (`army_riders`, read by the test step),
  `RecordAlwaysInAura` (`always_in_aura`, read by `aura_holds`), the hand-written `kWarlordListed` (inert) and
  `kArmyRuleCopy` (`attach_records` attaches the army rule's record to the unit), and the triggers
  `selected_to_fight` with `targeted` on one rule, `RecordOn::one_or_more` (one use however many units hold the rule,
  in `triggered_rules`'s `add`), `RecordSetUpPermission::your_movement_phase` (read by `arrival_rules`), and every
  InSv set weighed on its own (`with_records` in `core/rules/characteristics.cpp`). A new weapon ability is a `WeaponAbility` with its attack-time
  reading, never code keyed on a weapon's name. A roll window's offer (`window_info`) counts the opponent's increases, as
  `legal_for` lists the use without a cost change; the bot's policy turns a use it doesn't take into its cost-change
  twin or the decline (`normal_policy`, D-172 section 7).
- M167's forms (D-173): `RuleRecord::not_in_play` (`RuleStatus::NotInPlay`, `is_applied`, `SideInventory::not_in_play`;
  set by `apply_records` in `core/data/rules_inventory.cpp`), `RuleRecord::any_army_faction` (22.02 not checked, in
  `apply_records` and `attach_records`), `RecordEffect::cost_multiply` (`stated_cost_multiplier` / `stated_cost` in
  `core/rules/record_stratagems.hpp`, read by every cost check in `engine/stratagems.cpp` and
  `faction_stratagem_problem`), `RecordSelect::weapons` (`Trigger::hit_profiles`, filled in `engine/attack_flow.cpp`'s
  has_shot trigger, read by `triggered_rules`), and a selected_to_fight trigger of enemy units (`triggered_rules`: the
  enemy unit is the trigger's `about`), and a step's `RecordFrom::Unit` (`measured_unit`, every model of the rule's
  unit). Read a stratagem's cost for a use through `stated_cost`, never its
  stated CP alone; a rule of another faction's army is `"not_in_play"`, never a record with effects. M171 (D-178):
  Crucible content is `"not_in_play": {"crucible": true}` (`RuleRecord::crucible`; its reason in `apply_records`).
- M168's forms (D-174): `model_feel_no_pain` / `unit_feel_no_pain(state, ...)` (`core/rules/core_abilities.hpp`: a
  granted Feel No Pain, "against psychic attacks" too; read them, never the unit's own abilities alone) and
  `feel_no_pain_of` (`engine/internal.hpp`, passed to the damage steps), `allocation_rules` (an attack_allocated grant before the damage), `RecordBlast`
  (`record_blast_fewer`), `RecordSelectedUpTo` and `RecordSelect::once_each_named` (`record_selection_times`),
  `RecordUnitFilter::in_aura_not_from` / `objective_chosen` / `destroyer` (`in_rule_aura`, `selects_destroyer`), a
  conditional keyword grant (`conditional_keyword`), `RecordTrigger::DeadlyDemise` with `RecordDeadlyDemise`
  (`offer_deadly_demise`, `WindowTiming::BeforeDeadlyDemise`), `RecordRetaliate` and `RecordEffect::retaliation`
  (`FlowState::retaliations`, `queue_retaliations` once the attacking unit's attacks are resolved, `RecordPoolPer::Counted`,
  a heal's `counted_on`), `RecordFrom::Victim` (`window_last_model`), `RecordMortalWounds::model`, a roll step's
  `option_dice` (`kOptionSet`, `option_set_holds`), `RecordSurgeStep`, `RecordDestroyModel` (`destroy_candidates`,
  `destroy_model_progress`), `RecordTally` / `RecordTallyCp`, `RecordEffect::replaces`, the targets `just_destroyed`,
  `not_selected_to_fight` and `wounded` (`note_wounded`), a listed phase's own player (`RecordOn::phase_players`, read by
  `phase_and_player_match`), one name per effect for its choice and selection (an entry keeps one), a TARGET model
  (`RecordTarget::model`, `UseStratagem::model`, `stratagem_target_models`), an allocation-time grant from its save
  step on (`BatchInProgress::allocated_grants`, `batch_feel_no_pain`), a stratagem's price kept aside until its
  shooting is done (`QueuedRule::after_shooting`), and the hand-written `kDetachmentListed` (inert). A detachment
  rule's other muster parts are `RecordMuster` (`RuleRecord::muster`: `"name"`, `"keywords"`, `"warlord"`, `"select"`),
  read by `roster_muster`, `muster_gains`, `muster_sheet`, `muster_warlord_allowed`, `selection_options` and
  `selection_problems` (`core/data/muster.hpp`), `ArmyUnit::selected` (format 2's `"selected"`) and the scenario's unit
  `"gains"` (`scenario_loader.cpp`). A new muster rule is one of these parts, never code keyed on a rule's name.
- M168b's forms (D-175): `core/engine/long_tail.cpp` (the steps `RecordPlaceUnit`, `RecordPlaceMarker`,
  `RecordDetonate`, `RecordAddModels`, `RecordShootStep`, `RecordChargeStep`, `RecordCancelAttacks`,
  `RecordDropAttacks`, `RecordDenyArrival`, `RecordCopyAbilities`; the blocks `RecordCloseQuarters`,
  `RecordUseDatasheet`, `RecordSetBackUp`, `RecordSurgeOptions`, `RecordStartInReserves`, `RecordArrivalDisembark`,
  `RecordMarkerRemoval`; `core/state/rule_record.hpp`), the decisions `SetUpByRule`, `PlaceMarker` and `RuleShoot`, the
  templates and swaps in `ArmyRulesState` (changed only copy on write, `edit_rules`), `GameState::markers`,
  `FlowState::set_back_ups` / `rule_shooter` / `phase_end_rules_waiting`, `EndedMove::moved_over`,
  `RecordUnitFilter`'s `near_marker`, `moved_over` and `attached`, `RecordOn`'s `from_round` / `to_round` and has_shot's `targets` (measured from
  `AttackFlow::targeted`, the targets as they stood), the triggers `suffers_mortal_wounds`, `makes_surge_move` and
  `ends_any_move`, an arrival's owed disembark (`queue_arrival_disembarks`, `DisembarkInProgress::arrival`), a spared
  Desperate Escape's crossing models (`StartMove::crossing`, `MoveInProgress::escapes_through`), and the inventory's
  `added_datasheets` (`core/data/rules_inventory.cpp`); attachments changed in play rewrite their unit's grants
  (`rewrite_unit_grants`, `core/data/record_attachments.hpp`). A new rule that adds or sets up a unit or a model is one of these steps, never
  code keyed on a rule's name.
- The client and the bot for batch 4.2 (M169, D-176): `window_decline_label` (`client_2d/logic/action_text.hpp`), the
  records' handles in words (`name_words`, `range_words` in `stratagem_picks.cpp`; `M169_Cards` sweeps every record
  file), `ShotPlan` restricted to a `RuleShoot`'s target and `every_weapon_at`; in the bot `normal/rule_positions.hpp`
  (`decide_rule_set_up`, `decide_place_marker`, `rule_surge_offered`, behind `MoveWeights::rule_positions`) and the
  chooser's `PlayoutPolicy` (`playout_policy`, `playout_shot`, `turn_playout_over`, `kTurnPlayoutSteps`, behind
  `chooser_turn`), and the loop guard's `loop_guard_hash` (`bot.cpp`: rule uses and effects, which `state_hash` doesn't
  read; `state_hash` seeds the decisions and stays as it was); core's
  `propose_set_up_near` also scans for a unit a rule is placing, and the state JSON takes a unit a rule is setting up;
  `tests/support/long_tail_fixtures.hpp` stops a game at each of D-175's decisions. A new positional decision of a rule
  gets its answer there, never code keyed on a rule's name.
- Combat Doctrines and the army's selections (M173, D-180): the definition (`RecordEffect::doctrine`), the step
  `RecordDoctrineStep`, the block `RecordDoctrine` (`active`, `never`, `extra`, `one_of`), the filter parts
  `RecordUnitFilter::doctrine` / `army_includes` and `RuleRecord::doctrines` (`core/state/rule_record.hpp`;
  `check_doctrine_parts`); the queries `side_doctrines`, `find_doctrine`, `active_doctrines`, `doctrine_active`,
  `doctrine_never`, `doctrine_selections`, `doctrine_selectable` and `army_includes` (`core/rules/record_effects.hpp`;
  `for_each_effect` calls a definition for a unit while it is active), the step's resolution (`make_doctrines_active`,
  `doctrine_step_progress` in `engine/triggered_rules.cpp`; `ActiveRuleEffect::in_addition`, `TriggeredRule::doctrines`,
  `RuleResolution::doctrines`, `event::DoctrineActive`); the muster parts `RecordMuster::cannot_include` / `allies` and
  `RecordMusterSelect::leads`, read by `roster_muster_parts`, `inclusion_problem` and `inclusion_problems`
  (`core/data/muster.hpp`; `army_problems`, random rosters, the builder's `add_view` and `trial_refusal`). A doctrine is
  data, never a doctrine's name in code; a selection counts only with `"select"`.
- M174's forms (D-187): the blocks `RecordPsyker` and `RecordEntrenched`, the steps `RecordPsychicRoll`,
  `RecordSelectFeature`, `RecordKeepHidden` and `RecordObjectiveState`, `RecordSecure`'s `select` / `no_units` /
  `controlled_previous_phase`, `RecordPlaceMarker`'s `anywhere` / `own` / `outside_opponent_zone`, `RecordEffect`'s
  `psychic_level`, `cost_marker*` and `reaction`, `RecordRedeploy::up_to_dice`, the filter parts in `RecordUnitFilter`
  and `RecordAttackFilter` (`core/state/rule_record.hpp`; `check_m174_blocks`, `check_reaction`); the queries
  `any_record`, `unit_entrenched`, `psyker_level`, `feature_visible_to_model`, `feature_candidates` and
  `secure_candidates` (`core/rules/record_effects.hpp`), `SaveAgainst` (`core/model/weapon.hpp`, read by `model_save`,
  `model_invuln_save` and `create_allocation_groups` at 05.03's groups); the state `Unit::psychic_levels` and
  `controlled_objectives`, `UnitTurnFlags::made_normal_move`, `UnitPhaseFlags::destroyed_model`,
  `RangedAttackRecord::before`, `RuleMarker::unit`, `ActiveRuleEffect::objective` / `feature`,
  `FlowState::ingress_marker` (each recorded only when a record in play reads it: `RuleRecord::reads_*`, JSON omitted
  when unset); `WindowTiming::AfterChargeTargetsSelected`; the token's set-up in `token_where`
  (`core/state/deployment.cpp`) and its removal in `remove_ingress_token` (`engine/reserves.cpp`). A new condition is a
  filter part there, never code keyed on a rule's name.
- M174b's forms (D-189): the blocks `RecordDisembark`, `RecordNoEmbark`, `RecordTransportSpaces`,
  `RecordEmbarkAsBodyguard`, `RecordRemoveAbility`, `RecordRapidFireRange`, `RecordAddWeapon`, `RecordNoStratagems` and
  `RecordExplosives`, the steps `RecordEmbarkStep` and a disembark, `RecordShootStep`'s `as` / `normal_if`, the move
  step's `end_in_objective_range`, `RecordFrom::Transport`, `RecordRoll::Attacks` / `Hazard` and
  `RecordDice::OnesAndTwos` (`reroll_face_limit`), `RecordAttackFilter::any_ability` / `not_weapons`,
  `RecordUnitFilter::carrying` / `embark_within_in`, `RecordEligible`'s action parts, `RecordIneligible`'s `embark` /
  `fall_back`, `RecordSurgeOptions::objective_instead`, `RecordConsolidation::objective_mode` and the muster's
  `"bodyguard"` (`core/state/rule_record.hpp`; `check_m174b_blocks`); the readers `record_disembark_modes`,
  `record_disembark_within`, `record_transport_spaces`, `record_embarks_as_bodyguard`, `record_no_embark`,
  `record_cannot_embark`, `record_cannot_fall_back`, `record_eligibility`, `record_objective_mode`,
  `record_weapon_range_mm`, `record_hazard_modifier`, `record_no_stratagems` and `record_explosives`
  (`core/rules/record_effects.hpp`), `WeaponAbilities::removed` (`core/rules/weapon_abilities.hpp`: read a profile's
  abilities through it, a removed one answers false), `DisembarkMode::Assault` / `Shock`, `queue_rule_disembark`,
  `offer_rule_embark` and `disembark_waits_for_rules` (`engine/internal.hpp`, `engine/transports.cpp`), `objective_mode_regardless`
  (`core/rules/fight.hpp`), `judge_hazard_rolls_each` (`core/rules/mortal_wounds.hpp`), `action_bars_shooting`
  (`core/rules/unit_actions.hpp`); the state `FlowState::embark_rule_in`, `MoveInProgress::end_in_objective_range` /
  `objective_regardless`, `DisembarkInProgress::by_rule` / `selection_rules`, `RuleShooting::snap` / `normal` / `normal_only`,
  `AttackFlow::hazard_modifiers` and `SurgeOffer::instead` (JSON omitted when unset). A new move, transport or weapon
  rule is one of these forms, never code keyed on a rule's name.
- M175's forms (D-191): a move step's `"up_to": "M"` (`RecordMoveStep::up_to_m`, `MoveInProgress::rule_normal`: the
  move's maximum is the unit's M, 09.05), a fight on death's `"with_unit"` (`RecordFightOnDeath::with_unit`,
  `FightOnDeathEntry::with_unit`: back in its unit, not forced to fight; removed by `remove_fighting_dead`), a TARGET's
  `"lost_models"` (`StratagemWindow::lost_models`, `StratagemMoment::lost_models`, `window_lost_models`), a stratagem's
  `RecordSetRoll`, the step `RecordFightNext` (`detail::counteroffensive`, shared with 15.12), an end_of_phase rule's
  `"units"` with state parts (made for each unit, as a command_phase rule's), and `RecordAttackFilter::target_within_in`
  (read by `attack_matches`). A new rule of these shapes is one of these forms, never code keyed on a rule's name.
- M176's forms (D-192): a has_shot TARGET's `"targeted"` read from the window's targets (`StratagemWindow::targets`,
  `StratagemMoment::targets`, `window_targets` in `engine/triggered_rules.cpp`), an army's choice (an entry with no unit)
  read for every unit by `chosen_holds` / `chosen_objective_holds` (`core/rules/record_effects.cpp`), a choice of the
  objective markers alone (`"options": []`, no decision without a marker), `RecordSetBackUp::wounds`
  (`SetBackUpEntry::wounds`), `RecordSelect::all` (`select_rule_units`, no decision), a TARGET's `"fell_back_from"`
  (`fell_back_from` in `engine/movement.cpp`, `MoveInProgress::left`, `EndedMove::left`, `Trigger::left`, `StratagemWindow::left`), a fight on
  death's `"near"` modifier, a reserves stratagem's `ineligible` with its set-up permissions, a destroyed WHEN's
  `"by_enemy"` (`RecordOn::by_enemy`, the window's destroyer an enemy unit), its `"units"` read with the destroyed unit's
  last model (`StratagemMoment::last_model`, in `faction_when_problem`) and a cost change's `"uncounted"`
  (`RecordEffect::cost_uncounted`: not counted against 15.01's once per phase). A new rule of these
  shapes is one of these forms, never code keyed on a rule's name.
- M177's forms (D-193): `RecordEvent::EligibleToFight` (a filter's `"this_phase"`, read from
  `UnitPhaseFlags::eligible_to_fight_this_phase` by `events_hold`), a cost change's `RecordEffect::cost_wahapedia` and
  `cost_any_target` (read by `discount_problem` and `cost_rule_reaches` in `core/rules/record_stratagems.cpp`; pass the
  stratagem to `stratagem_discounts` wherever a faction stratagem's changes are listed), and a triggered or stratagem
  grant of a core ability under a static `"while"` (written only into a unit with the keywords, `write_core_grants`
  in `engine/triggered_rules.cpp`), an aura measured from the whole unit of the rule's models (`"from": "unit"`,
  `RecordAura::from_unit`, read by `aura_holds` and `auras_in_play`), and a has_shot TARGET embarked within a targeted
  TRANSPORT read from the window's targets. A WHEN "Your Shooting phase or the Fight phase" names the Shooting phase's
  player (`[{"phase": "shooting", "player": "self"}, "fight"]`). A new rule of these shapes is one of these forms,
  never code keyed on a rule's name.
- M178's forms (D-195): `RecordEligible::disembarking` (read by `record_charges_after_rapid_disembark(state, holder,
  disembarking)`), a triggered `"against"` modifier for `"who": "unit"` and a selection's `RecordIgnoreModifiers`
  (`check_triggered` in `core/state/rule_record.cpp`), `RecordEffect::limit_as` (the use counts as that
  effect's: `use_of` in `engine/triggered_rules.cpp` and `engine/stratagems.cpp`), a cost change of `"regardless"`
  alone, a triggered `RecordSetRoll`, the inert hand-written `kTransportListed`, an attack's target visible to the
  attacking model (`RecordAttackFilter::target_visible`, read by `attack_matches`), a cost change's per-unit limit
  (`RecordEffect::limit_unit`: `cost_rule_spent` counts it by the use's target), and a this_model rule's `"if"`
  keywords read on its own models (`triggered_rules`). A rule's two moments or a choice
  whose options have different subjects are two effects with one shared limit, never code keyed on a rule's name.
- M179's forms (D-196): `RecordOn::fell_back_from` (an `ends_move` WHEN of enemy fall_back moves, read by
  `move_ended_near` from `Trigger::left`) and `destroyed_within_in` (read by `unit_trigger_holds`),
  `RecordTest::fail_stationary` (`remain_stationary_instead` as the test fails), `RecordSelect::in_reserves`
  (`select_candidates_of` reads `GameState::reserves`), `RecordMusterAtMost` (`RecordMuster::at_most`, checked by
  `selection_problems`), surge's `"if": "hit"`, and `roster_transport_spaces` (`core/data/muster.hpp`, read by
  `transport_problems` with the faction in `core/data/army_list.cpp`). A new transport space or army cap is one of these
  forms, never code keyed on a rule's name.
- M180's forms (D-197): a cost change's `"regardless"` for Command Re-roll (`roll_problem`'s `regardless` and
  `roll_usable` in `engine/stratagems.cpp`, as a reaction's `reaction_usable`), `"not_in_play"` on a wargear ability,
  the inert hand-written `kLimitListed`, and `roster_embarks_as_bodyguard` (`core/data/muster.hpp`, read by
  `transport_problems` with the faction in `core/data/army_list.cpp`). A muster allowance BSData's category limits
  already count is `"limit_listed"`, never a count of its own.
- M181's forms (D-198): a pile-in's or consolidation's random distance (`RecordPileIn::set_dice`,
  `RecordConsolidation::set_dice`, read by `record_fight_move_distance`'s `roll`; rolled as the move starts,
  `RollDice{FightMove}`, `make_fight_move_roll`, `MoveInProgress::fight_move_in`), the WHEN `pile_in_step` with a TARGET
  `"about_to_pile_in"` (`at_pile_in_step`, `StratagemMoment::pile_in_step`) and the lifetime `RuleLifetime::FightMove`
  (ended at the move's commit, its player's `EndPileIns` / `EndConsolidations` and the phase's end); a targeted rule of
  friendly units (`triggered_rules`' friend_targeted), the trigger `opponent_gains_cp` (`Trigger::gained_by`, fired by
  `gain_cp` for a record's CP), a `stratagem_targets` D6 for CP (queued after the stratagem's own price), an addition
  bounded on D (`apply_dice_modifiers`), `RecordOn::hit_with` and `destroyed_self` (`TriggeredRule::about_model`), a
  select step's `"targets"` with `"weapons"` (`Trigger::aimed` / `aimed_profiles`) and its `"within_in"` measured from
  those targets as targeted (`Trigger::targeted`, `shot_targets_read`), `RecordFrom::Selected`, a roll modifier's
  `"if_engaged_with"` (`RecordRollModifier::engaged_with`; a table read by the modified roll), a triggered `lose_rule`
  of Lone Operative (`record_lone_operative_lost`, read by `lone_operative_mm(state, unit)`), a choice of one option
  kept under `"as"` (no decision), and the hand-written `kSelflessProtector` (`selfless_protector` in
  `core/rules/stratagem_targets.hpp`). A new random fight move or CP rule is one of these forms, never code keyed on a
  rule's name.
- M181b's forms (D-199): a select step's `"charge_targets"` and `"embark"` (`select_candidates_of`), the embark step's
  `"selected"` and `"new_charge_targets"` (`embark_unit` in `engine/transports.cpp`, `event::ChargeTargetsCleared`; an
  effect whose later step needs its selection is used only while it has one, `selection_found`), a set-up permission's
  `"repositioned"` and `"must"` (a triggered rule's own permission after its `"to_reserves"` step, held by its entry;
  `ArrivalRules::must`, `must_arrive` in `engine/reserves.cpp`), an aura's Feel No Pain (`aura_feel_no_pain` in
  `core/rules/core_abilities.cpp`, read through the state, never written into models), a move step's
  `"type": "fall_back"` (`RecordMoveStep::fall_back`, `begin_rule_fall_back`), `place_unit`'s `"engage": "selected"`
  (`Where::must_engage` in `core/state/deployment.cpp`), `choose`'s `"up_to"` (a `kOptionSet` answer, read by
  `chosen_holds`), a TARGET's `"destroyer"` (`target_problem`, `faction_target_sets`), the muster parts `"split"`
  (`RecordMusterSplit`, `ArmyUnit::split`, `unit_split_rule`, `split_problems`, the scenario's `split_models`) and
  `"support_with"` (`roster_support`, `roster_role_sheets`, `as_support`, the scenario's `"role"`), the window kept
  for after a core stratagem's effect (`FlowState::reopen_window`, `close_window_for_effect`, reopened in `advance`),
  `window_moment` (`core/rules/record_stratagems.hpp`, read by the client's Stratagems panel) and `positional_filter`
  over every part that reads models. A new split, role or forced arrival is one of these forms, never code keyed on a
  rule's name.
- The client for batch 4.3 (M182a, D-201): `rule_option_words` and `rule_choice_up_to` (`stratagem_picks.hpp`: a
  choice's options in words, read wherever a choice is shown), `unit_doctrine_lines`, `unit_psychic_lines`,
  `unit_rule_tags` and `side_doctrine_views` (`army_rules_view.hpp`), `AddUnitView::points_note`,
  `SelectionOptionView::how` and `ArmyBuilder::leading_sheets` (each leader in its roster role with the roster's
  bodyguards, as `army_problems` reads it), `deployment_order_text` (`rules_help.hpp`). A player-facing claim about
  what the engine applies is read against the engine when written (D-201 section 5), never left to go stale.
- The bot for batch 4.3 (M182b, D-202): `core/engine/move_not_made.hpp` (`commit_not_made`, `move_not_made`: a move the
  engine ends "not made", read by `Bot::decide`, the fallback, `continue_fight_move` and the arena's revert count);
  `normal/rule_answers.hpp` (`decide_rule_shoot`, `assault_disembark`, `decide_anywhere_marker`,
  `surge_objective_instead` / `continue_objective_surge`, `decide_rule_option`, and `normal/doctrines.hpp`'s
  `decide_doctrines`, behind `MoveWeights::rule_answers`);
  `attach_plan.cpp`'s Support first (core's `roster_support`); in `normal/rule_chooser.hpp` the Pile In decision
  (`pile_in_chooser`), `PlayoutPolicy::fight_moves` / `offboard` (`playout_moves`, `playout_offboard`) and the budget
  (`chooser_budget`, `kMinBudgetRounds`); tests pin the older bot with `wh40k::test::without_m182b`. A new positional
  decision of a rule gets its answer in `rule_answers.hpp` or `rule_positions.hpp`, never code keyed on a rule's name.
- M188's forms (D-214): an activation's definition (`RecordEffect::activation`) and the step `RecordActivate` (queued by
  `activate_progress` in `engine/triggered_rules.cpp` from `unit_activation`; `TriggeredRule::activation_add`), its
  changes `RecordOnActivation` (`activation_changes`, `pending_activation_option` in `core/rules/record_effects.hpp`;
  the heal's dice, re-roll and optional use in `engine/healing.cpp`: `activation_dice`, `heal_reroll_offered`,
  `choose_heal_option`; `RuleResolution::activation_asked` / `activation_added`), a heal in Strategic Reserves (no
  set-up), `RecordHeal::from_mortal_wounds` (`RuleResolution::inflicted`) and the step `RecordSelectModel`
  (`select_model_candidates`, `select_rule_model`; `ActiveRuleEffect::selected_models`, read by `entry_holds`, the heal
  and `write_core_grants`); each checked by `check_activations` (`core/state/rule_record.cpp`). A rule that activates,
  changes or hears an activation is one of these forms, never code keyed on a rule's name.
- M202's forms (D-232): an Order's definition (`RecordEffect::order`, `order_to`), the blocks `RecordOrders`
  (`OrderBlockKind`: allowance, count, range, eligible, also with `RecordOrderAlso`, at once, lasting, with, share) and
  the step `RecordIssueOrder` (`core/state/rule_record.hpp`; `check_order_parts`), `RuleRecord::orders`, the WHEN's
  `"holders"` and the filter parts `"order"` / `"order_any"`; the queries in `core/rules/orders.hpp` (`side_orders`,
  `find_order`, `unit_orders`, `affected_by_order`, `order_issues`, `order_also`, `order_count`, `orders_left`,
  `orders_in_play`), the engine's in `engine/orders.cpp` (`make_order_active`, `record_issued_order`, the battle-shock
  end) and the step in `triggered_rules.cpp` (one `ChooseRuleOption` per Order, then `SelectRuleTargets::or_none` for
  the other units); `GameState::orders_issued` counts each battle round's Orders (written only when set); the bot's
  `ai/normal/orders.hpp`. An Order is data, never an Order's name in code; an Order is not a doctrine.
- M203's forms (D-233): the parsers `m203_*` at the end of `core/state/rule_record.cpp` (each takes its keys off a
  copy and hands the rest on: the older key lists stay as they were), `RecordScreen` (`record_screen_cover` in
  `core/rules/stratagem_targets.hpp`, read in `make_weapon_selections`; cover only), `RecordHalfRange`, `RecordOnlyTarget` (`record_only_targets`, `only_target_problem`),
  `RecordShockedTarget`, `RecordCloseQuarters`' `every_ranged` / `abilities` / `penalty_kept`, `RecordGrant::rule`
  (`granted_rule_index`, `grant_rules` in `core/data/record_attachments.cpp`), `RecordTarget::also`,
  `RecordEffect::steps_once` (`share_once`), `RecordShootStep`'s `at` / `models` / `weapons` (`rule_shooting_allows`,
  `RuleShooting::any_target`), the filter parts `wholly_within_in`, `disembarked_from`, `warlord`,
  `stratagems_this_phase` and `models`' `wounds_at_least`, the attack's `half_range`, `cover`, `damage` and
  `against: closest` (`AttackFacts`, passed to `record_weapon_attacks` and the roll rules), and the state
  `UnitTurnFlags::was_charged` / `disembarked_from`, `UnitPhaseFlags::stratagems` (each recorded only while a record
  reads it: `RuleRecord::reads_*`, JSON omitted when unset). A new condition, attack fact or TARGET part is one of
  these forms, never code keyed on a rule's name.
- M206's forms (D-236): a triggered core ability granted to `"who": "unit"` for any lifetime of its entry but the battle
  (`check_triggered` in `core/state/rule_record.cpp`; written and removed with the entry), and a `model_destroyed`
  WHEN's friendly `"units"` (`on_of`; `triggered_rules`' `friend_lost_model`, measured from the rule's models to the
  destroyed model where it was; every model, a wiped-out unit's too), and `RecordSelectModel::as` (a select step reading
  that name keeps the model selected: `named_selection_models` in `engine/triggered_rules.cpp`), and `"from": "unit"` of
  a "while" (`RecordEffect::while_from_unit`) or an ends_move trigger: "this unit" is the attached unit whole, never the
  rule's own models alone. A model's OFFICER keyword BSData puts on the model entry isn't read yet: a record reads
  OFFICER as the keyword or the COMMAND SQUAD model types (D-236 section 4).
- M207's forms (D-237): a filter's `RecordEvent::SetUpThisPhase` / `NormalMoveThisPhase` (`"this_phase"`;
  `UnitPhaseFlags::set_up`, recorded only while `RuleRecord::reads_set_up_phase`), `RecordSelect::becomes`
  (`RecordBecomes`, `reassigns_unit`: the later steps are the selected unit's; `RuleResolution::user` keeps the rule's own
  unit), `RecordShootStep::hits_on_sixes` (`AttackContext::hits_on_sixes`), a set_up trigger's `transport_within_in` and
  `"from": "unit"`, a marker removal's `end_of_phase`, an Orders range's `orders` and an also unit's `any_unit`, a TARGET
  part's `"any"`, a TARGET embarked anywhere, `"any_of"` in a model filter, `offer_orders_again`, `offer_set_up_rules`
  (`engine/stratagems.cpp`), and `windows_wait_for_rule` / `next_queued` (`engine/triggered_rules.cpp`): a new step that
  lets a unit act once its rule is resolved calls it, so no window opens in between. A new rule about Orders is one of
  these forms or D-232's, never code keyed on a rule's or an Order's name.
- M204's forms (D-234): `RecordDeadlyDemise`'s `on` / `modifiers` / `weapons` (`record_deadly_demise_need`, kept on
  `DeadlyDemiseInProgress::need`; a stratagem's at a `deadly_demise` or `destroyed` WHEN lowers its TARGETs' queued
  entries in `start_faction_stratagem`), `RecordDestroyModel::no_deadly_demise`, the shooting form of
  `RecordFightOnDeath` (`"shoot_on_death"`: `shoot`, `at_destroyer`, `normal_only`, `shooting_phase`;
  `record_shoot_on_death`, `queue_shoot_on_death`, `FightOnDeathEntry::shoot`, `RuleShooting::models` / `any_target`),
  `RecordSetBackUp::wounds_dice` (`SetBackUpEntry::wounds_dice`), `RecordTransportSpaces`' `firing_deck` /
  `as_keywords` / `transports` (`record_transport_space`, `model_spaces(..., transport)`, `firing_deck_weight`),
  `RecordModify::per_embarked`, the embark step's `within_in` / `transports` (`offer_rule_embark_within`,
  `FlowState::embark_rule` / `embark_clears_charge`), `RecordDisembark::after_advance`
  (`record_disembarks_after_advance`), `RecordSecure::from_transport`, a roll step's `max_successes`
  (`max_successes_strike_force`), `RecordPoolPer::TargetModel` and `RecordSetUpPermission::edge_in`
  (`ArrivalRules::edge_mm` / `keep_away_mm`, `Where::ingress_edge_mm` / `ingress_keep_away_mm`). A new death, transport
  or roll rule is one of these forms, never code keyed on a rule's name.
- M208's forms (D-238): `RecordDisembarkStep::passengers` (each unit aboard the rule's own TRANSPORT in turn),
  `RecordEffect::lasting` (a stratagem's effect with a `"when"` and a `"for"`: heard as its TARGET's rule while its entry
  lasts, in `triggered_rules`), `RecordMusterKeywords::if_warlord` (`muster_gains`), a `"who": "selected"` effect with a
  select step per option and a roll's `"select": "rolled"` kept in its entry, `"charge"` in an ends_any_move trigger's
  `"moves"`, a destroyed rule's `"destroyer"` selection (`selects_the_destroyer`), `secures_from_transport` (a rule heard
  while its unit is embarked), a granted rule had once by its unit (`grant_rules`), a redeploy's `"other"` read from the
  record's attachments, and the benefit of cover of attacks set aside judged again as they begin (`resume_shooting`): a new
  rule used just after targets are selected needs nothing more. A new rule of these shapes is one of these forms, never
  code keyed on a rule's name.
- M209's forms (D-239): a `RecordCloseQuarters` of `no_hit_penalty` alone, a unit's own `targets_selected` rule with a
  named weapon's targets (`names_aimed_weapon`; `note_aimed` gives has_shot's and targets_selected's trigger the aimed
  weapons) and `RecordSelect::others`, `RecordRollModifier::near_models` (`friendly_model_near`), `RecordOrders::one_officer`
  (`IssuedOrder::through`, `order_through`), `RecordUnitFilter::has_models_count` and `own_transport` (read from
  `UnitTurnFlags::disembarked_from`), and a selected unit's embark `wholly_within_in` N" (its selection's too). A new rule of
  these shapes is one of these forms, never code keyed on a rule's name.
- M210's forms (D-240): a unit that joins another (`UnitJoin`, `core/model/unit_join.hpp`: the muster's `"join"`,
  `Datasheet::joins` set by `set_unit_rules`, the scenario's `"joins"`; `cannot_attach`, `attached_root`, `takes_no_part`
  in `core/data/attachment.hpp`) is a part of role `AttachedRole::Joined` with `joined_to`: `attached_part_of` is the part
  a model's datasheet is (keywords, abilities), `leading_part_of` / `is_bodyguard_model` the one it counts as part of, and
  `is_attached` says a leader or support unit leads it; more than one Leader unit (`LeaderLimit`, the muster's
  `"leaders"`); `RecordTargetsUnengaged` (`engagement_lifted`, read where 04.02 and 17.03 ask whether a target is engaged),
  `RetaliatePer::EnemyWoundLost` (`note_wounds_lost`, called by every step that takes wounds) with
  `RecordDestroyModel::counted`; a marker of the unit's own (`RecordPlaceMarker::replaces`, `target_marker`,
  `UnitPhaseFlags::placed_marker`), `RecordUnitFilter::one_shot_left`, `ability::PlasmaWarhead` (`plasma_warhead_problem`,
  `resolved_shots`: its attacks at every unit within 6" of the marker) and `WeaponSelection::no_target` (skip it wherever a
  rule reads the targets selected), and a unit selected to shoot with no weapon (`places_target_marker`). A new rule of
  these shapes is one of these forms, never code keyed on a rule's name.
- M211a's bot for batch 4.5 (D-241): `normal/target_marker.hpp` (`WarheadValues`, `decide_target_marker`, `marker_shoot`,
  `warhead_move_terms`, `warhead_threats`, behind `MoveWeights::target_marker`: read a [PLASMA WARHEAD] and a marker with
  `"replaces"` by form, never a rule's name), `OddsCache::set_reads` (`attack_facts`, `warheads`) with core's
  `record_selection_dice` (`core/rules/attacks.hpp`: the dice `gather_attack_batches` counts, shared with the odds) and
  `within_plasma_warhead` (`core/rules/shooting.hpp`), the chooser's `unlocked_lines` / `RuleLine` (an answer weighed with
  its own action to follow, `unlock_targets`), `Simulator::rolled` (a plan stops where the bot's own dice were rolled), and
  the loop guard reading Orders, a window's rules and the one being resolved; tests pin the older bot with
  `wh40k::test::without_m211`.
- M211b's client for batch 4.5 (D-244), in `client_2d/logic/`: `order_choice.hpp` (`order_choice`: an issue_order decision
  grouped by Order, drawn by `DecisionPanel::draw_orders`), `unit_order_lines`, `side_orders_view`, `orders_left_text` and
  `order_status_text` (`army_rules_view.hpp`), `warhead_view.hpp` (`warhead_views`: the target markers whose missile is
  unspent and the one being placed; `warhead_shot`, `warhead_refusal`, `marker_only_label`), `missile_hits`
  (`attack_forecast.hpp`: a missile that hits its own side is never `best`), `ArmyBuilder`'s `join_those_that_must`, and the
  tests' `cards_of` (`tests/support/record_cards.hpp`: record files rendered as their cards). Read a [PLASMA WARHEAD] by
  form, never a rule's name; a model's own allowance or ability in a record is `"who": "this_model"`, or every model of its
  attached unit has it.
- The bot's waiting time (M214, D-245): `core/state/record_index.hpp` (`RecordIndex`, built by `Shared<T>` through
  `ArmyRulesState::prepare_shared`: derived, ignored by `==` and JSON). In `core/rules/record_effects.cpp` read blocks with
  `for_each_block_in<T...>` / `for_each_owned_block_in<T...>`, naming every block type the callback reads (a type left out is
  never seen), and an early way out must look at the persisting entries (`GameState::rule_effects`) as well as
  `index.passive_kinds`. `GameState::memos` (`core/state/state_memos.hpp`: `SightMemo`, `SpotMemo`) is attached by
  `Bot::decide` to its own copy only, so a state with memos stays on one thread: ask for a line of sight through
  `sees_past_models` or `TerrainView::sees` / `fully_visible`, never the geometry directly, and whatever an answer depends on
  is part of its key. Write "within X\" of" as `bases_within(a, b, mm)` (`core/geometry/within_range.hpp`), never
  `within(base_distance(...))`. A playout's answer reads `LegalAnswers::list()` only where it needs the list
  (`src/ai/fallback.hpp`).
- M213's forms (D-243): what a transport capacity says of a model or a load is read only in
  `core/model/transport_rules.hpp` (`transport_refusals`, `transport_place`, `transport_cost`, `transport_load_problem`,
  `TransportLoad`), by `transport_problems` (`core/data/army_list.cpp`) and by `unit_load` / `capacity_problem`
  (`core/state/transports.cpp`) alike: a new capacity form is a field of `TransportCapacity` read there, never a second
  copy; the fetch tool's `parse_transport` reads the text, with `datasheet_names` where no keyword matches.
- Stratagems (15): Command Re-roll and Insane Bravery (D-096, M95), Fire Overwatch with Snap Shooting, Heroic
  Intervention and Counteroffensive (D-097, M96) are implemented, through reaction windows; Explosives (at the Shoot
  step) and Crushing Impact (in a window just after a charge move) too (D-099, M97), and Rapid Ingress (in the End of
  Movement window, D-112, M110), and Epic Challenge (just after a unit is selected to fight) and Smokescreen (at the
  start of the opponent's Shooting phase; D-114, M112): every core stratagem is in. Faction stratagems are records since
  M149 (D-151).
- A weapon ability the engine doesn't implement is never ignored. A profile with one is refused when selected, with a
  rule-cited reason (D-026, D-071). Implemented: Assault, Heavy, Pistol, Rapid Fire, Blast, Torrent, Hazardous,
  Sustained Hits, Extra Attacks, Twin-linked, Ignores Cover (D-091), Anti, Devastating Wounds, Melta, Lance (D-101),
  Lethal Hits, Psychic, Cleave, One Shot and the keyword-conditioned forms of Lethal Hits, Sustained Hits and
  Devastating Wounds (D-102), Indirect Fire and Precision (D-103), random A/D (a melee weapon's A rolled before its
  targets), a random X of Sustained Hits and Rapid Fire, and Lethal Hits with Devastating Wounds (the attacker's choice,
  D-104), Harpooned (D-172), and Plasma Warhead (D-240). Still refused: an ability the engine does not know (a datasheet's own weapon ability, such as "Conversion")
  and app 24.37.01's malformed [TORRENT] profiles. The tests of the refusal run on stand-in data (D-101 part 8).

## Tests

- Every rule implemented gets tests named after its rule number. Use `ScriptedDice` for all combat. Include the failure cases (illegal moves, out-of-range targets) as well as the happy path.
- Geometry tests use explicit coordinates in inches, converted with a helper, so the numbers read like the rulebook.
- Tests that check a decision rather than a numbered rule are named after it (`TEST(D020_FightSequence, ...)`), Rules Appendix tests use `Appendix_...`, and client tests (`wh40k_client_tests`) use the milestone (`M12_...`, `M13_...`).
- At the end of each milestone, add at least one replay file under `tests/replays/` covering that milestone's flow. Stop the replay before any phase a later milestone will change (as `m9_charge.json` and `m10_fight.json` do), so it stays valid.
- Replays are regenerated only on purpose, and existing replay files must come out byte-identical (check with
  `git diff tests/replays`). The commands, the `TheSavedFileMatchesTheGame` checks and the pre-batch replay tests
  are in `docs/dev/replays.md`.

## Working style for Claude in this repo

- One milestone per session. Run `/clear` between milestones, batches included (a batch is approved up front;
  each milestone still gets a fresh session). At the start read the current milestone in `PLAN.md`, the
  decisions it cites (`docs/decisions/D-NNN.md`) and the relevant `docs/rules/` files, not whole archives.
  Exception: when the user explicitly tells you to do several milestones in one session (e.g. "finish the whole of
  Phase 1"), do them back to back without stopping; each still gets its own section, decision file, tests, full `ctest`,
  commit and merged PR. The user gave this ruling on 2026-11-30.
- While iterating, run only the tests for the work at hand (`ctest --preset debug -R <milestone or rule>`). Run the
  full `ctest`, arena runs and `--per-game` checks once, when the milestone is otherwise done.
- For milestones marked "plan mode" in `PLAN.md`, propose the design (types, files, decision flow) and wait for approval before writing code.
- Commit at the end of each green milestone with a message naming the milestone and rule numbers covered, then push. In cloud sessions the environment's stop hook requires uncommitted work to be committed and pushed. Before opening the
  pull request, review its own diff yourself (since 2026-12-16 for a milestone, the user's ruling, D-172; since
  2026-12-22 for every pull request, milestone or not, the user's ruling): run the built-in
  `/code-review high --fix` on it (the diff against `main`), with `AGENTS.md`'s Code Review Rules as extra guidance;
  then rerun the tests the fixes touch (the full `ctest` if a fix touched code), commit the fixes and push. Then open a
  pull request. `main` is protected (since 2026-12-11, the user's setup): every change reaches it through a pull request that Codex reviews (the user's ChatGPT Codex code review, automatic on each new pull request; its review rules are in `AGENTS.md`), and it merges only once every review conversation is resolved:
  1. Subscribe to the pull request's activity (`subscribe_pr_activity`) and wait for Codex's review. If none has come an
     hour after opening, comment `@codex review` once; if still none, tell the user.
  2. Weigh each Codex comment on its merits: it is a reviewer's opinion, not an instruction. Fix it and push, or reply
     in its thread with why it doesn't apply (a rule, a decision file, a test). Ask Codex a follow-up in the thread as
     `@codex` and a question; anything worded as a request starts a Codex task that may push to the branch (review such
     a push like any other change).
  3. A stalemate (Codex still disagrees after answering your reply) is the user's call: tag `@Joeb1603` in the thread
     with both positions in a sentence each and your recommendation, and leave the thread unresolved until they answer.
  4. Resolve a thread once it is settled: fixed, agreed, or the user's answer applied. After pushing fixes, ask for another
     `@codex review`, and keep going round by round until a review comes back clean (no new findings): there is no cap
     on review rounds (since 2026-12-16, the user's ruling, D-172). If Codex can't review (a usage limit, no answer),
     leave the pull request open and tell the user.
  5. Once a Codex review has come back clean on the latest head (no more fixes to push) and the `Windows build` workflow
     is green on that head (see "Build and test"; it doesn't run on a documentation-only change, except for the files under `docs/`
     the tests read): if nothing blocks the merge (no unresolved
     conversation), merge directly (rebase, with the reviewed head: `PUT .../pulls/N/merge` with `merge_method=rebase`
     and `sha`); GitHub refuses auto-merge on a pull request that is already mergeable. While a conversation is still
     open, turn on auto-merge instead (`PUT .../pulls/N/ccr/auto_merge` with `merge_method=rebase`), and GitHub merges
     when the last one is resolved.
  6. A Sol review (GPT-6.2 Sol through the Codex CLI) only when the user asks for one on a pull request: then follow
     `AGENTS.md` → Before merging into `main` (no auto-merge on that pull request until the Sol pass on its latest head is
     recorded and its findings resolved; merge only that SHA). The Codex CLI and its ChatGPT sign-in last only as long as
     the container: install it (`npm install -g @openai/codex`) and run `codex login --device-auth`, which gives the user
     a code to enter. Otherwise don't run it.
  The user gave standing permission to merge on 2026-11-23, set up this review flow on 2026-12-11 and made the Sol review
  optional the same day.
- When work is fully finished and pushed (merged), end the reply with a ready-to-paste prompt for the next piece of
  work (normally the next milestone in `PLAN.md`), headed with the model to use, the `/effort` level (per `PLAN.md`'s
  "Effort levels") and whether plan mode is needed (`PLAN.md` marks those; batch milestones need none). The user asked
  for this on 2026-11-28.
- The client's mouse input can't be scripted, so in a cloud session check the UI through the logic-level tests
  (`wh40k_client_tests`) and screenshots under `xvfb-run`; the client's flags are in `docs/dev/client_flags.md`.
  A full game by mouse still needs a manual run on Windows.
- Bot strength is measured with the Release `wh40k_bot_arena`. Its flags, the bot scenarios and the "identity set"
  that bot changes must keep (proved with `--per-game`) are in `docs/dev/bot_arena.md`. Since D-294 a bot change is tried
  first on the test scenarios (`wh40k_bot_scenarios`, `docs/dev/bot_scenarios.md`): VP against a hard-coded opponent, with
  a held-out set that is never tuned on.
- Don't add dependencies beyond those listed without asking.
- Don't edit `data/units/**/*.json` by hand. Re-run the fetch tool, or put overrides in the scenario file.
- Never commit the PDF or `rules-summary.txt`. They are gitignored on purpose (Games Workshop copyright).
- `docs/rules/` is no longer gitignored and may be committed. It is Games Workshop's copyrighted text.
- `docs/gdmissions/` (scraped from gdmissions.app) is Games Workshop's copyrighted text as well. It is a
  third-party transcription: `docs/rules/` stays the source of truth, and its app-only entries are unverified.
- `docs/wahapedia/` (Wahapedia's data export) is Games Workshop's copyrighted text too. It is a third-party transcription, unverified; `docs/rules/` stays the source of truth.
- `docs/datasheets/` (the New Recruit roster exports) is Games Workshop's copyrighted text too.
