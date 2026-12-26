# The bot's test scenarios (D-294)

A scenario puts the bot in a set position against a hard-coded opponent and scores what it does: the VP it gains a
turn, then the VP it concedes, then whether it did what a sensible player would have (its checks). Use them to try a
change of the bot before the arena (`bot_arena.md`), and to tune its weights. In the arena both sides are the bot, so
neither punishes a mistake both make; here the opponent never changes, whatever is done to the bot.

```bash
cmake --build build/rel --target wh40k_bot_scenarios
build/rel/src/ai/wh40k_bot_scenarios                       # every scenario, 4 dice seeds each: about 3 minutes on 4 cores
build/rel/src/ai/wh40k_bot_scenarios --only centre_open,good_charge --seeds 8
```

The table has a line per scenario, each check's count under it, and the mean of each set. `hold` and `charge` are the VP
a script gets on the bot's side: `hold` sits on objectives and does the mission's actions, `charge` runs at the enemy.
The bot should beat both; where it doesn't, it is missing something simple. `--scripts 0` leaves them out.

## Before and after

- **Settings:** `--weights key=value,...` plays those weights (the arena's keys), and `--against default` prints the
  change from the default bot.
- **Code:** `--save before.json` with the old build, then `--compare before.json` with the new one (the same `--seeds`).

A change is "better" when the mean VP gained rises by more than twice its error and by no less than the VP conceded.
The error is the dice's only: it says nothing about positions that aren't in the suite.

## Tuning

`--tune "objective=1/2/3;aggression=0.4/0.8"` tries each value in turn on the **tuning** scenarios, keeps the best that
is better by the rule above, and then plays the result on the **held-out** ones. It prints the weights and changes
nothing. Every value costs a run of the tuning set, so try a few keys at a time. A setting that gains on the tuning
scenarios and not on the held-out ones fits those positions, not the game: don't take it. Never tune on a held-out
scenario, and don't move one to the tuning set because the bot does badly in it; write a tuning scenario that asks the
same question of another position. The suite can't tell whether the bot is fun to play against: that is Joe's games.

## Writing one

`data/bot_scenarios/<file>.json`; unknown keys, units, objectives and cards are refused.

| key | what |
| --- | --- |
| `name`, `asks` | its title, and the question it puts to the bot |
| `set` | `"tuning"` or `"held_out"`; the two sets share no position |
| `position` | a file of `data/bot_scenarios/positions/`: a game at the start of the bot's Move Units step |
| `bot` | the bot's side, `"A"` or `"B"` |
| `remove` | units taken off the battlefield |
| `move` | `{"unit": 2, "to_in": [19.6, 27.8]}`: the unit's centre there, its formation kept; refused on another unit, a wall or an obstacle |
| `hand` | the bot's active secondary cards, instead of the position's (not one that selects something when drawn) |
| `opponent` | `"style"`: `stay`, `hold` or `charge` (`src/ai/scripted_player.hpp`); `"actions": true`: it does the mission's actions; `"orders"`: a unit's own style, with an `objective` to hold or a `target` to charge |
| `turns` | the bot's turns played, this one counted; 0: to the end of the battle |
| `checks` | `{"controls": "<objective>"}`, `{"scores": "<card>"}`, `{"charges": <unit>}` or `"any"`, `{"destroys": <unit>}` |

The run ends at the Move Units step of the bot's next turn, so what it holds then has scored. After `remove` or `move`
the objectives are controlled by who stands on them.

A position comes from a replay exported by the client, or from a game of two bots:

```bash
wh40k_bot_scenarios --position game.json --round 2 --side A --out data/bot_scenarios/positions/game_r2A.json
wh40k_bot_scenarios --position-battle take_and_hold,disruption,2 --army-a data/armies/tyranids_incursion.json \
    --army-b data/armies/chaos_space_marines_incursion.json --seed 11 --round 2 --side A --out <file>
wh40k_bot_scenarios --show <position file>     # its units with their ids and places, the cards, the objectives
```

A position is a saved game state: when a change of the engine's state format or of the rule records makes one stop
loading or playing, make it again with the same command (`from` in the file says where it came from).
