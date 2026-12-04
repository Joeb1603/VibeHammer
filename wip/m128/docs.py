import os, sys, json, shutil
os.chdir('/home/user/VibeHammer')
SP = '/tmp/claude-0/-home-user-VibeHammer/04826785-87d2-53ac-bc87-ec8f04406fb1/scratchpad/m128/'

def edit(path, old, new, count=1):
    s = open(path).read()
    n = s.count(old)
    if n != count:
        print(f'FAIL {path}: found {n}: {old[:70]!r}')
        sys.exit(1)
    open(path, 'w').write(s.replace(old, new))

# Data: the cards, the deck, the frozen fixtures, the new fixtures, the test.
os.makedirs('data/missions/secondaries', exist_ok=True)
for f in sorted(os.listdir(SP + 'secondaries')):
    shutil.copy(SP + 'secondaries/' + f, 'data/missions/secondaries/' + f)
for root, _, files in os.walk(SP + 'files'):
    for f in files:
        src = os.path.join(root, f)
        dst = os.path.relpath(src, SP + 'files')
        shutil.copy(src, dst)
DECK = ["A Grievous Blow", "A Tempting Target", "Assassination", "Beacon", "Behind Enemy Lines", "Bring It Down",
        "Burden of Trust", "Centre Ground", "Cleanse", "Defend Stronghold", "Display of Might", "Engage on All Fronts",
        "Forward Position", "No Prisoners", "Outflank", "Overwhelming Force", "Plunder", "Secure No Man's Land"]
def file_of(n):
    return ''.join('_' if c == ' ' else c.lower() for c in n if c != "'") + '.json'
mp = json.load(open('data/missions/mission_pack.json'))
mp['rule'] = 'D-128, D-130'
mp['source'] = mp['source'].replace("(primary and secondary missions 45 VP each, up to 15 VP per battle round)",
    "(primary and secondary missions 45 VP each, up to 15 VP per battle round, 20 VP per Fixed secondary card)")
mp['source'] += '; the secondary deck is the 18 cards of data/missions/secondaries/ (M128, D-130)'
mp['vp_caps']['fixed_card'] = 20
mp['secondary_deck'] = ['data/missions/secondaries/' + file_of(n) for n in DECK]
for n in DECK:
    assert os.path.exists('data/missions/secondaries/' + file_of(n)), n
open('data/missions/mission_pack.json', 'w').write(json.dumps(mp, indent=2) + '\n')
edit('tests/data/scenarios/m126_mission_pack.json', '"matrix": "data/missions/matrix.json"',
     '"matrix": "tests/data/missions/m126_matrix.json"')

# The M126 test reads the frozen copies (D-130).
T = 'tests/m126_mission_sequence_test.cpp'
edit(T, '''constexpr const char* kMatrix = "data/missions/matrix.json";''',
'''// M128 (D-130): the fixture plays frozen copies of the matrix and the mission as M126 left them (no secondary deck).
constexpr const char* kMatrix = "tests/data/missions/m126_matrix.json";
constexpr const char* kMissionFile = "tests/data/missions/m126_mission_pack.json";
constexpr const char* kRealMatrix = "data/missions/matrix.json";''')
edit(T, '''    const MissionMatrix m = parse_mission_matrix(read_json_file(repo_root() / kMatrix), kMatrix);
    EXPECT_EQ(m.mission, "data/missions/mission_pack.json");''', '''    const MissionMatrix m = parse_mission_matrix(read_json_file(repo_root() / kRealMatrix), kRealMatrix);
    EXPECT_EQ(m.mission, "data/missions/mission_pack.json");
    // The frozen copy (D-130) is the same matrix playing M126's mission.
    const MissionMatrix frozen = parse_mission_matrix(read_json_file(repo_root() / kMatrix), kMatrix);
    EXPECT_EQ(frozen.mission, kMissionFile);
    EXPECT_EQ(frozen.primaries, m.primaries);''')
s = open(T).read()
n = s.count('"data/missions/mission_pack.json", mission')
print('mission refs', n)
edit(T, '''        Json mission = read_json_file(repo_root() / "data/missions/mission_pack.json");''',
'''        Json mission = read_json_file(repo_root() / kMissionFile);''')
edit(T, '''{{"data/missions/mission_pack.json", mission}}''', '''{{kMissionFile, mission}}''', n)

# PLAN.md progress line for M128 is ticked by hand later; the section goes in through archive.py.
# CLAUDE.md
edit('CLAUDE.md', '''byte the same; the bot takes the first listed answer until M134. The finished milestones are in
`docs/plan_archive.md`.''', '''byte the same; the bot takes the first listed answer until M134. M128 added the 18 secondary cards (D-130):
card files in `data/missions/secondaries/`, the deck of `data/missions/mission_pack.json` (every mission-pack game plays
them; the M126 fixture keeps M126's mission through frozen copies), each row tested (`MC_<Card>`); the scoring language
gained what they read: units by starting strength, CHARACTER models and W, `also` embarked or not destroyed, within X"
of a battlefield edge, the set `opposite_edges`, `not_controlled_by`, a tag `about_within_range`, CHARACTER models lost
`during_battle`, and card rules the opponent selects (`opponent_selects`) or made for each objective
(`for_each_objective`, `objective` on `SelectCardItems`); every older file is byte for byte the same. The finished
milestones are in `docs/plan_archive.md`.''')
edit('CLAUDE.md', '''  player holds is a `ScoringCard` of kind Secondary; one no longer active keeps its entry (`ScoringCard::active`).''',
'''  player holds is a `ScoringCard` of kind Secondary; one no longer active keeps its entry (`ScoringCard::active`). The
  18 cards (M128, D-130) are `data/missions/secondaries/`, each row tested as `MC_<Card>_*`.''')
edit('CLAUDE.md', '''data/missions/primaries/  the primary mission cards, one file each under its deck's folder (M123-M125, D-125)''',
'''data/missions/primaries/  the primary mission cards, one file each under its deck's folder (M123-M125, D-125)
data/missions/secondaries/  the 18 secondary mission cards, one file each (M128, D-130)''')

edit('docs/roadmap.md', '''   (secret, then revealed), each draw a roll, WHEN DRAWN, the 1CP swap, achieving and discarding at the end of each turn
   as decisions, the caps.*''', '''   (secret, then revealed), each draw a roll, WHEN DRAWN, the 1CP swap, achieving and discarding at the end of each turn
   as decisions, the caps. M128 (D-130): the 18 cards, the mission pack's deck, each row tested.*''')
edit('docs/dev/replays.md', '''./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D129_Replay.DISABLED_RegenerateM127Replay''',
'''./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D129_Replay.DISABLED_RegenerateM127Replay
# and m128_secondaries.json (step 6 and Side A's first draws from the 18 cards on M128's pack scenario, seed 128) (M128):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D130_Replay.DISABLED_RegenerateM128Replay''')
edit('docs/dev/replays.md', '''  armies set up, the first turn, Side A's two draws and the end of its Command phase; it stops as Side A's Movement
  phase starts.''', '''  armies set up, the first turn, Side A's two draws and the end of its Command phase; it stops as Side A's Movement
  phase starts.
- M128 (D-130): no format change (a `SelectCardItems` answer or decision may carry `objective`, omitted when absent).
  `tests/data/scenarios/m126_mission_pack.json` now names frozen copies of M126's matrix and mission (no secondary deck),
  so `m126_mission_pack.json` is unchanged. New: `m128_secondaries.json` (`D130_Replay`, scenario form:
  `tests/data/scenarios/m128_secondaries.json`, seed 128, format 8): steps 5 and 6 (both players Tactical), the armies
  set up, the first turn, Side A's two draws from the 18 cards and the end of its Command phase; it stops as Side A's
  Movement phase starts.''')
s = open('docs/decisions.md').read()
i = s.index('- [D-129](decisions/D-129.md)')
j = s.index('\n', i)
s = s[:j + 1] + "- [D-130](decisions/D-130.md): the 18 secondary cards as card files and the mission pack's deck; the scoring language's additions for them (units by starting strength, CHARACTER models and W, embarked or not destroyed, within X\" of an edge and opposite edges, objectives not controlled by a player, a tag about a unit within range, CHARACTER models lost during the battle, a selection for each objective or by the opponent) (M128)\n" + s[j + 1:]
open('docs/decisions.md', 'w').write(s)
shutil.copy(SP + 'D-130.md', 'docs/decisions/D-130.md')
print('docs ok')
edit('tests/CMakeLists.txt', '''    m127_secondaries_test.cpp)''', '''    m127_secondaries_test.cpp
    m128_secondary_cards_test.cpp)''')
print('cmake ok')
