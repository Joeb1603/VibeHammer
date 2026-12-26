// wh40k_bot_arena (M39, D-054): bot vs bot games, headless. Run it in Release for strength numbers.
//
// Usage: wh40k_bot_arena [--games N] [--scenario <file>] [--seed <first>] [--step-cap N] [--trace <seed>]
//                        [--weights key=value,...] [--weights-a key=value,...] [--weights-b key=value,...]
//   Plays N games (default 200) with seeds first, first + 1, ... (default 1), the bot on both sides (D-085, M85: one
//   bot; --a / --b and the levels are gone). The scenario is relative to the repo root (default
//   data/scenarios/v1_skirmish.json). Exits 1 if any action was rejected, any move was reverted, or a game
//   didn't finish within the step cap (default 5000); 2 for a bad flag. --trace plays the one game with that
//   seed and prints every bot decision, its reason and (M44) its time instead. --weights (for tuning) overrides the
//   move score's weights (normal::MoveWeights, normal/move_score.hpp) for both sides, --weights-a / --weights-b for one
//   side (applied in the order given): delay, survival, edge, coherency, approach, cohesion, follow, approach_alone,
//   objective, objective_approach, objective_fire (M87, D-086; all 0: a mission game plays exactly as before M87),
//   cover (M89, D-090; 0 to 1, another value exits 2; 0: a game with terrain plays exactly as before M89),
//   plan_terrain and aim_terrain (M91, D-092; 0 to 1), hold_fire (0 or 1), objective_charge and objective_fight (0 or
//   more); all five 0: plays exactly as M90. gone_to_ground (M93, D-094; 0 or 1, default 0): 13.11.01 in the move
//   score's reply; 0 plays the M92 bot's estimate. secured (M109, D-111; 0 or 1): the objective terms read secured
//   objectives (14.03); it changes nothing in a scenario with no rule that secures objectives. purpose (M156, D-162; 0
//   or more) and aggression (0 to 1): the heading of a unit with nowhere to go, and the Aggressive preset.
//   --per-game 1 (M54, to show that an optimisation changes no play) prints one line per
//   game instead of the totals: its result, its counts and FNV-1a
//   hashes of the accepted actions, the final state (JSON) and the bot decisions' trace lines (reasons, no times),
//   then the decision times and the run's wall time.
// M72 (D-079 part 2), custom battles instead of --scenario: --army-a <file> / --army-b <file> (army lists, relative to
//   the repo root; a side not given plays the default army of the other faction), --random-armies 1 (each game a
//   random legal Chaos Space Marines army for side A and Tyranid army for side B, drawn from the game's seed) and
//   --first A|B (the side with the first turn: the custom battle's, default A; with a scenario, it overrides the
//   scenario's). Without these flags the arena runs exactly as before.
//   M141 (D-143): --army-a / --army-b also take a roster exported by New Recruit or BattleScribe (a .ros, a .rosz or
//   New Recruit's JSON, told by its extension or first bytes): imported into a format-2 list of the export's faction (any
//   faction catalogue, added to the arena's), what it couldn't place printed to stderr; the list must be legal.
// M74 (D-081): --deploy hand|auto (default auto), for --army-a / --army-b / --random-armies only: hand has the bots
//   set the units up in the deployment step (alternating, the side taking the second turn first); auto places them
//   by the auto-layout as before. With a scenario (which fixes its own deployment) it exits 2.
// M145 (D-147): --army-rules 0|1 (default 0), with --army-a / --army-b / --random-armies / --mission-pack / --soak: the
//   battles carry each side's rules inventory (GameState::army_rules), as the builder's "Army rules" checkbox does. M146
//   (D-148): with the records of the rules they apply, which change play (M154, D-156: the bot plays them).
// M116 (D-118): --battle-size incursion|strike_force (default incursion), for --army-a / --army-b / --random-armies only:
//   the random armies' battle size (25.03: 1000 or 2000 points and the unit limits), and a side not given takes the
//   other faction's stock list for that size.
// M87 (D-086): --mission <scenario file>, for --army-a / --army-b / --random-armies only: the scenario whose mission block
//   the battles play (default data/scenarios/incursion_objectives_44x60.json, M86); for tuning the mission's numbers.
//   M118 (D-120): or a mission file (data/missions/, e.g. house_d084.json). With --scenario it exits 2.
// M88 (D-087): --terrain <scenario file>, for --army-a / --army-b / --random-armies only: the scenario whose terrain
//   block the battles are fought over (e.g. data/scenarios/incursion_terrain_44x60.json; its areas may link to the
//   mission's objectives). Without it, a bare battlefield as before. With --scenario it exits 2.
// M134 (D-136): --mission-pack <a>,<b>[,<layout 1-3>] plays the custom battle (the stock lists at --battle-size, or
//   --army-a / --army-b) on the mission pack: Side A's and Side B's force dispositions and the matchup's layout (default
//   1); --matrix 1 instead plays game n (from 0) on the matrix's pairing n mod 25 and its layout (n / 25) mod 3, so 75
//   games cover every pairing on each of its layouts. Neither with --scenario, --random-armies, --first, --deploy,
//   --mission or --terrain (the pack has its own roll-offs, set-up, mission and layout).
// M142 (D-144): --faction-a <id|any> / --faction-b <id|any>, with --random-armies 1: each game a random legal roster
//   (format 2, core::random_roster_army) of that faction for the side (an id of the faction index, e.g. orks or
//   imperium_blood_angels; "any": a musterable faction per game, from its seed; a side not given plays any); without
//   them --random-armies 1 is D-079's two factions exactly as before. --mission-pack roster[,<layout 1-3>] plays those
//   rosters on the mission pack with the dispositions they record (the matchup's layout, default seed mod 3 + 1).
//   --soak 1: the soak (ai/soak.hpp): for every faction a random roster (--battle-size, default strike_force) built,
//   written to --soak-dir (default <temp>/vibehammer_soak), read back and played against the next faction's on the
//   house mission and on the pack; --games N rounds (default 1), --soak-only <id,...>, --soak-missions house|pack|both.
//   Exits 1 unless every row is clean.
// M143 (D-145): --root <dir>: the repo whose data/ the arena reads (default the source tree it was built from), e.g. a
//   copy after a data swap (tools/fetch_bsdata.py --swap); relative file arguments are tried in the working directory
//   first, so run it from that copy. Without it the arena runs exactly as before.
// M106 (D-108): --stand-in <unit name>=<ability> (repeatable): every unit of that name (set up or waiting to be) gets
//   that core ability as a stand-in (e.g. "Genestealers=Infiltrators"), for measuring a bot key no datasheet exercises.
//   Without it the arena runs exactly as before. M113 (D-115): "<unit name>=keyword:<KEYWORD>" gives the unit's datasheet
//   (every model) that keyword instead (e.g. "Termagants=keyword:Fly"), for a keyword no datasheet has.

#include <algorithm>
#include <cstdio>
#include <exception>
#include <sstream>
#include <filesystem>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "arena.hpp"
#include "core/data/muster.hpp"
#include "roster_file.hpp"
#include "soak.hpp"
#include "core/data/army_list.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/model/unit.hpp"

namespace {

namespace fs = std::filesystem;
using wh40k::ai::BotConfig;

// "delay=0.4,follow=0.2": the move score's weights (D-085, M85 tuning).
void apply_weights(const std::string& text, wh40k::ai::normal::MoveWeights& w) {
    std::stringstream in(text);
    std::string item;
    while (std::getline(in, item, ',')) {
        const std::size_t eq = item.find('=');
        if (eq == std::string::npos) throw std::invalid_argument("expected key=value");
        const std::string key = item.substr(0, eq);
        const std::string value = item.substr(eq + 1);
        const double d = std::stod(value);
        if (key == "delay") {
            w.delay = d;
        } else if (key == "survival") {
            w.survival = d;
        } else if (key == "edge") {
            w.edge = d;
        } else if (key == "coherency") {
            w.coherency = d;
        } else if (key == "approach") {  // D-083 part 2 (M80)
            w.approach = d;
        } else if (key == "cohesion") {
            w.cohesion = d;
        } else if (key == "follow") {
            w.follow = d;
        } else if (key == "approach_alone") {  // D-083 part 5 (M83)
            w.approach_alone = d;
        } else if (key == "objective") {  // M87 (D-086)
            w.objective = d;
        } else if (key == "objective_approach") {
            w.objective_approach = d;
        } else if (key == "objective_fire") {
            w.objective_fire = d;
        } else if (key == "cover") {  // M89 (D-090): 0 to 1
            if (!(d >= 0.0 && d <= 1.0)) throw std::invalid_argument("cover is 0 to 1");
            w.cover = d;
        } else if (key == "plan_terrain" || key == "aim_terrain") {  // M91 (D-092): 0 to 1
            if (!(d >= 0.0 && d <= 1.0)) throw std::invalid_argument(key + " is 0 to 1");
            (key == "plan_terrain" ? w.plan_terrain : w.aim_terrain) = d;
        } else if (key == "hold_fire") {  // M91: 0 or 1
            if (d != 0.0 && d != 1.0) throw std::invalid_argument("hold_fire is 0 or 1");
            w.hold_fire = d;
        } else if (key == "command_reroll" || key == "insane_bravery") {  // M95 (D-096): 0 or 1
            if (d != 0.0 && d != 1.0) throw std::invalid_argument(key + " is 0 or 1");
            (key == "command_reroll" ? w.command_reroll : w.insane_bravery) = d;
        } else if (key == "fire_overwatch" || key == "heroic_intervention" || key == "counteroffensive") {  // M96 (D-097)
            if (d != 0.0 && d != 1.0) throw std::invalid_argument(key + " is 0 or 1");
            (key == "fire_overwatch" ? w.fire_overwatch
                                     : key == "heroic_intervention" ? w.heroic_intervention : w.counteroffensive) = d;
        } else if (key == "explosives" || key == "crushing_impact") {  // M97 (D-099): 0 or 1
            if (d != 0.0 && d != 1.0) throw std::invalid_argument(key + " is 0 or 1");
            (key == "explosives" ? w.explosives : w.crushing_impact) = d;
        } else if (key == "deadly_demise") {  // M104 (D-106): 0 or 1
            if (d != 0.0 && d != 1.0) throw std::invalid_argument("deadly_demise is 0 or 1");
            w.deadly_demise = d;
        } else if (key == "scout" || key == "infiltrate") {  // M106 (D-108): 0 or 1
            if (d != 0.0 && d != 1.0) throw std::invalid_argument(key + " is 0 or 1");
            (key == "scout" ? w.scout : w.infiltrate) = d;
        } else if (key == "attach") {  // M107 (D-109): 0 or 1
            if (d != 0.0 && d != 1.0) throw std::invalid_argument("attach is 0 or 1");
            w.attach = d;
        } else if (key == "mission_forecast") {  // M134 (D-136): 0 or 1
            if (d != 0.0 && d != 1.0) throw std::invalid_argument("mission_forecast is 0 or 1");
            w.mission_forecast = d;
        } else if (key == "secured") {  // M109 (D-111): 0 or 1
            if (d != 0.0 && d != 1.0) throw std::invalid_argument("secured is 0 or 1");
            w.secured = d;
        } else if (key == "reserves" || key == "rapid_ingress") {  // M110 (D-112): 0 or 1
            if (d != 0.0 && d != 1.0) throw std::invalid_argument(key + " is 0 or 1");
            (key == "reserves" ? w.reserves : w.rapid_ingress) = d;
        } else if (key == "ride") {  // M111 (D-113): 0 or 1
            if (d != 0.0 && d != 1.0) throw std::invalid_argument("ride is 0 or 1");
            w.ride = d;
        } else if (key == "epic_challenge" || key == "smokescreen") {  // M112 (D-114): 0 or 1
            if (d != 0.0 && d != 1.0) throw std::invalid_argument(key + " is 0 or 1");
            (key == "epic_challenge" ? w.epic_challenge : w.smokescreen) = d;
        } else if (key == "take_to_the_skies" || key == "surge") {  // M113 (D-115): 0 or 1
            if (d != 0.0 && d != 1.0) throw std::invalid_argument(key + " is 0 or 1");
            (key == "take_to_the_skies" ? w.take_to_the_skies : w.surge) = d;
        } else if (key == "army_rule_odds" || key == "rule_uses" || key == "faction_stratagems" ||
                   key == "stratagem_discounts" || key == "rule_choices") {  // M154 (D-156): 0 or 1
            if (d != 0.0 && d != 1.0) throw std::invalid_argument(key + " is 0 or 1");
            if (key == "army_rule_odds") w.army_rule_odds = d;
            if (key == "rule_uses") w.rule_uses = d;
            if (key == "faction_stratagems") w.faction_stratagems = d;
            if (key == "stratagem_discounts") w.stratagem_discounts = d;
            if (key == "rule_choices") w.rule_choices = d;
        } else if (key == "chooser_turn" || key == "rule_positions") {  // M169 (D-176): 0 or 1
            if (d != 0.0 && d != 1.0) throw std::invalid_argument(key + " is 0 or 1");
            (key == "chooser_turn" ? w.chooser_turn : w.rule_positions) = d;
        } else if (key == "rule_answers" || key == "playout_moves" || key == "playout_offboard" ||
                   key == "pile_in_chooser") {  // M182b (D-202): 0 or 1
            if (d != 0.0 && d != 1.0) throw std::invalid_argument(key + " is 0 or 1");
            if (key == "rule_answers") w.rule_answers = d;
            if (key == "playout_moves") w.playout_moves = d;
            if (key == "playout_offboard") w.playout_offboard = d;
            if (key == "pile_in_chooser") w.pile_in_chooser = d;
        } else if (key == "chooser_budget") {  // M182b (D-202): 0 or more, whole unit-steps
            if (!(d >= 0.0) || d != static_cast<double>(static_cast<long long>(d))) {
                throw std::invalid_argument("chooser_budget is a whole number, 0 or more");
            }
            w.chooser_budget = d;
        } else if (key == "rule_samples") {  // M154 (D-156): 1 or more, whole
            if (!(d >= 1.0) || d != static_cast<double>(static_cast<int>(d))) {
                throw std::invalid_argument("rule_samples is a whole number, 1 or more");
            }
            w.rule_samples = d;
        } else if (key == "card_picks" || key == "shooter_charge") {  // D-182: 0 or 1
            if (d != 0.0 && d != 1.0) throw std::invalid_argument(key + " is 0 or 1");
            (key == "card_picks" ? w.card_picks : w.shooter_charge) = d;
        } else if (key == "card_positions" || key == "hold_denial") {  // D-182: 0 or more
            if (!(d >= 0.0)) throw std::invalid_argument(key + " is 0 or more");
            (key == "card_positions" ? w.card_positions : w.hold_denial) = d;
        } else if (key == "set_build" || key == "late_cards") {  // D-188: 0 or more
            if (!(d >= 0.0)) throw std::invalid_argument(key + " is 0 or more");
            (key == "set_build" ? w.set_build : w.late_cards) = d;
        } else if (key == "ranks") {  // D-194: 0 or more
            if (!(d >= 0.0)) throw std::invalid_argument("ranks is 0 or more");
            w.ranks = d;
        } else if (key == "charge_aggression") {  // D-293: 0 to 1
            if (!(d >= 0.0 && d <= 1.0)) throw std::invalid_argument("charge_aggression is 0 to 1");
            w.charge_aggression = d;
        } else if (key == "kill_cards") {  // D-293: 0 or more
            if (!(d >= 0.0)) throw std::invalid_argument("kill_cards is 0 or more");
            w.kill_cards = d;
        } else if (key == "discard_cards") {  // D-293: 0 or 1
            if (d != 0.0 && d != 1.0) throw std::invalid_argument("discard_cards is 0 or 1");
            w.discard_cards = d;
        } else if (key == "keep_holders") {  // D-188: 0 or 1
            if (d != 0.0 && d != 1.0) throw std::invalid_argument("keep_holders is 0 or 1");
            w.keep_holders = d;
        } else if (key == "purpose") {  // M156 (D-162): 0 or more
            if (!(d >= 0.0)) throw std::invalid_argument("purpose is 0 or more");
            w.purpose = d;
        } else if (key == "aggression") {  // M156 (D-162): 0 to 1
            if (!(d >= 0.0 && d <= 1.0)) throw std::invalid_argument("aggression is 0 to 1");
            w.aggression = d;
        } else if (key == "gone_to_ground") {  // M93 (D-094): 0 or 1
            if (d != 0.0 && d != 1.0) throw std::invalid_argument("gone_to_ground is 0 or 1");
            w.gone_to_ground = d;
        } else if (key == "objective_charge" || key == "objective_fight") {  // M91: 0 or more
            if (!(d >= 0.0)) throw std::invalid_argument(key + " is 0 or more");
            (key == "objective_charge" ? w.objective_charge : w.objective_fight) = d;
        } else {
            throw std::invalid_argument("unknown weight");
        }
    }
}

// For the header line: the weights given for a side, or "default".
std::string weights_name(const std::string& text) { return text.empty() ? "default" : "weights " + text; }

}  // namespace

int main(int argc, char** argv) {
    int games = 200;
    BotConfig a;
    BotConfig b;
    std::string scenario = "data/scenarios/v1_skirmish.json";
    std::uint64_t seed = 1;
    std::size_t step_cap = 5000;
    std::optional<std::uint64_t> trace;
    std::string weights_a;  // as given, for the header line
    std::string weights_b;
    bool per_game = false;
    bool scenario_given = false;
    std::optional<std::string> army_a;  // M72
    std::optional<std::string> army_b;
    std::optional<wh40k::core::Side> first;
    bool random_armies = false;
    std::optional<wh40k::core::BattleSize> battle_size;  // M116 (D-118): --battle-size
    bool army_rules = false;                             // M145 (D-147): --army-rules
    std::optional<wh40k::core::DeploymentMode> deploy;  // M74 (D-081)
    std::optional<std::string> mission;                 // M87 (D-086)
    std::optional<std::string> terrain;                 // M88 (D-087)
    std::optional<std::string> root_dir;                // M143 (D-145)
    std::vector<std::pair<std::string, std::string>> stand_ins;  // M106 (D-108): unit name, ability
    std::optional<wh40k::core::MissionPackChoice> pack;  // M134 (D-136): --mission-pack
    std::optional<int> pack_layout;                      // its layout, 1-3
    bool matrix = false;                                 // --matrix 1
    std::array<std::optional<std::string>, 2> roster_factions;  // M142 (D-144): --faction-a / --faction-b
    bool pack_rosters = false;                           // --mission-pack roster[,layout]
    bool soak = false;                                   // --soak 1
    bool games_given = false;
    std::optional<std::string> soak_dir;
    std::vector<std::string> soak_only;
    std::string soak_missions = "both";
    for (int i = 1; i < argc; i += 2) {
        const std::string key = argv[i];
        if (i + 1 >= argc) {
            std::fprintf(stderr, "wh40k_bot_arena: %s needs a value\n", key.c_str());
            return 2;
        }
        const std::string value = argv[i + 1];
        try {
            if (key == "--games") {
                games_given = true;
                games = std::stoi(value);
                if (games < 0) throw std::invalid_argument("negative");
            } else if (key == "--scenario") {
                scenario = value;
                scenario_given = true;
            } else if (key == "--army-a") {
                army_a = value;
            } else if (key == "--army-b") {
                army_b = value;
            } else if (key == "--first") {
                if (value != "A" && value != "B") throw std::invalid_argument("not A or B");
                first = value == "A" ? wh40k::core::Side::A : wh40k::core::Side::B;
            } else if (key == "--deploy") {
                if (value != "hand" && value != "auto") throw std::invalid_argument("not hand or auto");
                deploy = value == "hand" ? wh40k::core::DeploymentMode::Hand : wh40k::core::DeploymentMode::Auto;
            } else if (key == "--mission") {
                mission = value;
            } else if (key == "--terrain") {
                terrain = value;
            } else if (key == "--army-rules") {
                // M145 (D-147): the battles carry each side's rules inventory; M146 (D-148): and its records.
                if (value != "0" && value != "1") throw std::invalid_argument("not 0 or 1");
                army_rules = value == "1";
            } else if (key == "--battle-size") {
                // M116 (D-118): 25.03, for --random-armies and the stock lists of --army-a / --army-b.
                battle_size = wh40k::core::battle_size_from_json_name(value);
                if (!battle_size) throw std::invalid_argument("not incursion or strike_force");
            } else if (key == "--faction-a" || key == "--faction-b") {
                if (value.empty()) throw std::invalid_argument("empty");
                roster_factions[key == "--faction-a" ? 0 : 1] = value;  // M142 (D-144)
            } else if (key == "--soak") {
                const int v = std::stoi(value);
                if (v != 0 && v != 1) throw std::invalid_argument("not 0 or 1");
                soak = v == 1;
            } else if (key == "--root") {
                if (value.empty()) throw std::invalid_argument("empty");
                root_dir = value;  // M143 (D-145)
            } else if (key == "--soak-dir") {
                soak_dir = value;
            } else if (key == "--soak-only") {
                for (std::size_t start = 0; start <= value.size();) {
                    const std::size_t comma = std::min(value.find(',', start), value.size());
                    if (comma > start) soak_only.push_back(value.substr(start, comma - start));
                    start = comma + 1;
                }
            } else if (key == "--soak-missions") {
                if (value != "house" && value != "pack" && value != "both") throw std::invalid_argument("house|pack|both");
                soak_missions = value;
            } else if (key == "--mission-pack" && (value == "roster" || value.rfind("roster,", 0) == 0)) {
                // M142 (D-144): the random rosters on the pack, with the dispositions they record.
                pack_rosters = true;
                pack_layout = value == "roster" ? 0 : std::stoi(value.substr(7));
                if (*pack_layout < 1 && value != "roster") throw std::invalid_argument("layout 1-3");
                if (*pack_layout > 3) throw std::invalid_argument("layout 1-3");
            } else if (key == "--mission-pack") {
                // M134 (D-136): <disposition A>,<disposition B>[,<layout 1-3>].
                std::vector<std::string> parts;
                for (std::size_t start = 0; start <= value.size();) {
                    const std::size_t comma = std::min(value.find(',', start), value.size());
                    parts.push_back(value.substr(start, comma - start));
                    start = comma + 1;
                }
                if (parts.size() < 2 || parts.size() > 3) throw std::invalid_argument("a,b[,layout]");
                wh40k::core::MissionPackChoice p;
                for (std::size_t k = 0; k < 2; ++k) {
                    const auto d = wh40k::core::force_disposition_from_name(parts[k]);
                    if (!d) throw std::invalid_argument("not a force disposition");
                    p.dispositions[k] = *d;
                }
                pack_layout = parts.size() == 3 ? std::stoi(parts[2]) : 1;
                if (*pack_layout < 1 || *pack_layout > 3) throw std::invalid_argument("layout 1-3");
                pack = p;
            } else if (key == "--matrix") {
                const int v = std::stoi(value);
                if (v != 0 && v != 1) throw std::invalid_argument("not 0 or 1");
                matrix = v == 1;
            } else if (key == "--random-armies") {
                const int v = std::stoi(value);
                if (v != 0 && v != 1) throw std::invalid_argument("not 0 or 1");
                random_armies = v == 1;
            } else if (key == "--stand-in") {
                const std::size_t eq = value.find('=');
                if (eq == std::string::npos || eq == 0 || eq + 1 == value.size()) throw std::invalid_argument("name=ability");
                stand_ins.emplace_back(value.substr(0, eq), value.substr(eq + 1));
            } else if (key == "--seed") {
                seed = std::stoull(value);
            } else if (key == "--trace") {
                trace = std::stoull(value);
            } else if (key == "--step-cap") {
                step_cap = static_cast<std::size_t>(std::stoul(value));
            } else if (key == "--per-game") {
                per_game = std::stoi(value) != 0;
            } else if (key == "--weights") {
                apply_weights(value, a.move);
                apply_weights(value, b.move);
                weights_a += (weights_a.empty() ? "" : ",") + value;
                weights_b += (weights_b.empty() ? "" : ",") + value;
            } else if (key == "--weights-a") {
                apply_weights(value, a.move);
                weights_a += (weights_a.empty() ? "" : ",") + value;
            } else if (key == "--weights-b") {
                apply_weights(value, b.move);
                weights_b += (weights_b.empty() ? "" : ",") + value;
            } else {
                throw std::invalid_argument("unknown flag");
            }
        } catch (const std::exception&) {
            std::fprintf(stderr, "wh40k_bot_arena: invalid value for %s: '%s'\n", key.c_str(), value.c_str());
            return 2;
        }
    }
    const bool armies = army_a.has_value() || army_b.has_value();
    const bool rosters = roster_factions[0].has_value() || roster_factions[1].has_value() || pack_rosters;  // M142
    if (soak && (scenario_given || armies || random_armies || rosters || pack || matrix || first || deploy || mission ||
                 terrain || trace || per_game || !stand_ins.empty())) {
        std::fprintf(stderr, "wh40k_bot_arena: --soak 1 takes only --games, --seed, --battle-size, --step-cap, the weights "
                             "and the --soak-* flags (M142, D-144)\n");
        return 2;
    }
    if (rosters && !random_armies) {
        std::fprintf(stderr, "wh40k_bot_arena: --faction-a, --faction-b and --mission-pack roster need --random-armies 1 "
                             "(M142, D-144)\n");
        return 2;
    }
    if (pack_rosters && (matrix || first || deploy || mission || terrain)) {
        std::fprintf(stderr, "wh40k_bot_arena: --mission-pack roster can't be combined with --matrix, --first, --deploy, "
                             "--mission or --terrain (M142, D-144)\n");
        return 2;
    }
    const bool on_pack = pack.has_value() || matrix;  // M134 (D-136)
    if (pack && matrix) {
        std::fprintf(stderr, "wh40k_bot_arena: --mission-pack can't be combined with --matrix\n");
        return 2;
    }
    if (on_pack && (scenario_given || random_armies || first || deploy || mission || terrain)) {
        std::fprintf(stderr, "wh40k_bot_arena: --mission-pack and --matrix can't be combined with --scenario, "
                             "--random-armies, --first, --deploy, --mission or --terrain (M134, D-136)\n");
        return 2;
    }
    if ((armies || random_armies) && scenario_given) {
        std::fprintf(stderr, "wh40k_bot_arena: --scenario can't be combined with --army-a, --army-b or --random-armies\n");
        return 2;
    }
    if (armies && random_armies) {
        std::fprintf(stderr, "wh40k_bot_arena: --random-armies can't be combined with --army-a or --army-b\n");
        return 2;
    }
    if (army_rules && !(armies || random_armies || on_pack || soak)) {
        std::fprintf(stderr, "wh40k_bot_arena: --army-rules needs --army-a, --army-b, --random-armies, --mission-pack "
                             "or --soak (M145, D-147: a scenario file carries its own)\n");
        return 2;
    }
    if (battle_size && !(army_a || army_b || random_armies || on_pack || soak)) {
        std::fprintf(stderr, "wh40k_bot_arena: --battle-size needs --army-a, --army-b or --random-armies (M116, D-118)\n");
        return 2;
    }
    if (deploy && !armies && !random_armies) {
        std::fprintf(stderr, "wh40k_bot_arena: --deploy needs --army-a, --army-b or --random-armies (a scenario fixes "
                             "its own deployment)\n");
        return 2;
    }
    if (mission && !armies && !random_armies) {
        std::fprintf(stderr, "wh40k_bot_arena: --mission needs --army-a, --army-b or --random-armies (a scenario has its "
                             "own mission)\n");
        return 2;
    }
    if (terrain && !armies && !random_armies) {
        std::fprintf(stderr, "wh40k_bot_arena: --terrain needs --army-a, --army-b or --random-armies (a scenario has its "
                             "own terrain)\n");
        return 2;
    }
    const wh40k::core::DeploymentMode deploy_mode = deploy.value_or(wh40k::core::DeploymentMode::Auto);
    try {
        const fs::path root(root_dir ? fs::path(*root_dir) : fs::path(WH40K_REPO_ROOT));
        const auto in_repo = [&root](const std::string& name) {
            fs::path file(name);
            if (!fs::exists(file)) file = root / name;
            return file;
        };
        // M141 (D-143): an army file, or a roster export imported (its faction added to the source's).
        const auto read_list = [&root, &in_repo](const std::string& name, wh40k::ai::ArmySource& source) {
            const fs::path file = in_repo(name);
            if (!wh40k::client::is_roster_export(file)) {
                wh40k::core::ArmyList list = wh40k::core::load_army(file);
                // M144 (D-146): a list of a faction data/factions.json doesn't hold (one the builder saved for any
                // faction, M140): the catalogue factions are added to the source's.
                if (wh40k::core::find_faction(source.factions, list.faction) == nullptr) {
                    (void)wh40k::ai::add_catalogue_factions(source, root);
                }
                return list;
            }
            wh40k::core::RosterImport r =
                wh40k::client::import_roster_file(file, root, source.factions, source.resolve);
            for (const std::string& line : wh40k::client::unmatched_lines(r)) {
                std::fprintf(stderr, "wh40k_bot_arena: %s: not imported: %s\n", name.c_str(), line.c_str());
            }
            return std::move(r.list);
        };
        if (soak) {
            // M142 (D-144): the soak.
            wh40k::ai::ArmySource source = wh40k::ai::load_army_source(root);
            source.army_rules = army_rules;  // M145 (D-147)
            wh40k::ai::SoakOptions options;
            options.seed = seed;
            options.rounds = games_given ? games : 1;
            options.size = battle_size.value_or(wh40k::core::BattleSize::StrikeForce);
            options.dir = soak_dir ? fs::path(*soak_dir) : fs::temp_directory_path() / "vibehammer_soak";
            options.only = soak_only;
            options.house = soak_missions != "pack";
            options.pack = soak_missions != "house";
            options.step_cap = step_cap;
            options.a = a;
            options.b = b;
            std::printf("soak: %d round(s) from seed %llu, %s, army files in %s\n", options.rounds,
                        static_cast<unsigned long long>(seed), std::string(wh40k::core::battle_size_name(options.size)).c_str(),
                        options.dir.string().c_str());
            const wh40k::ai::SoakReport r = wh40k::ai::run_soak(source, root, options);
            std::printf("%s", r.text.c_str());
            return r.clean() ? 0 : 1;
        }
        wh40k::ai::ScenarioForSeed scenario_for;
        if (on_pack) {
            // M134 (D-136): the custom battle on the mission pack: the lists given, or each faction's stock list.
            namespace core = wh40k::core;
            wh40k::ai::ArmySource pack_source = wh40k::ai::load_army_source(root);
            pack_source.army_rules = army_rules;  // M145 (D-147)
            const auto source = std::make_shared<wh40k::ai::ArmySource>(std::move(pack_source));
            std::optional<core::ArmyList> lists[2];
            if (army_a) lists[0] = read_list(*army_a, *source);
            if (army_b) lists[1] = read_list(*army_b, *source);
            const bool sf = battle_size == core::BattleSize::StrikeForce;
            std::array<bool, 2> free_disposition{false, false};  // M157 (D-163): the stock lists' sides
            for (std::size_t side = 0; side < 2; ++side) {
                if (lists[side]) continue;
                // Neither given: the Chaos Space Marines (A) against the other faction (B), as the army battles; one
                // given: the other side plays another faction's stock list.
                const std::string avoid = lists[1 - side] ? lists[1 - side]->faction : std::string();
                const std::string want = lists[1 - side] ? std::string() : std::string("chaos_space_marines");
                for (const core::Faction& f : source->factions) {
                    if (lists[side] || f.id == avoid || (!want.empty() && f.id != want)) continue;
                    // M139 (D-141): the stock list's units without its roster (format 1, a free disposition), so every
                    // pairing of the matrix can be played; the bot's own format-2 lists are M142's. M157 (D-163): with
                    // army rules on, its roster kept, the pairing's disposition overriding the roster's (answer 11).
                    lists[side] = wh40k::ai::pack_stock_list(
                        core::load_army(root / (sf && !f.strike_force_army.empty() ? f.strike_force_army : f.default_army)),
                        army_rules, free_disposition[side]);
                }
                if (!lists[side]) throw core::DataError("D-079: no faction for side " + std::to_string(side));
            }
            const auto matrix_file = std::make_shared<core::MissionMatrix>(core::parse_mission_matrix(
                core::read_json_file(root / "data/missions/matrix.json"), "data/missions/matrix.json"));
            if (pack) {
                const std::vector<std::string>* layouts =
                    core::matchup_layouts(*matrix_file, pack->dispositions[0], pack->dispositions[1]);
                if (layouts == nullptr || static_cast<std::size_t>(*pack_layout) > layouts->size()) {
                    throw core::DataError("D-136: the matrix lists no such layout for the pairing");
                }
                pack->layout = (*layouts)[static_cast<std::size_t>(*pack_layout - 1)];
                pack->disposition_free = free_disposition;
            }
            const std::array<bool, 2> attach{a.attaches(), b.attaches()};
            const std::array<bool, 2> reserves{a.places_reserves(), b.places_reserves()};
            const core::ArmyList la = *lists[0];
            const core::ArmyList lb = *lists[1];
            scenario = "army " + la.name + " vs " + lb.name + " on the mission pack (D-128), " +
                       (pack ? std::string(core::force_disposition_title(pack->dispositions[0])) + " vs " +
                                   std::string(core::force_disposition_title(pack->dispositions[1])) + ", " + pack->layout
                             : std::string("the matrix: game n on pairing n mod 25, layout (n / 25) mod 3"));
            if (pack) {
                const core::GameState state =
                    wh40k::ai::mission_pack_battle_state(*source, root, la, lb, *pack, attach, reserves);
                scenario_for = [state](std::uint64_t) { return state; };
            } else {
                const std::uint64_t first_seed = seed;
                scenario_for = [source, root, la, lb, matrix_file, attach, reserves, first_seed,
                                free_disposition](std::uint64_t s) {
                    core::MissionPackChoice choice =
                        wh40k::ai::matrix_choice(*matrix_file, static_cast<std::size_t>(s - first_seed));
                    choice.disposition_free = free_disposition;
                    return wh40k::ai::mission_pack_battle_state(*source, root, la, lb, choice, attach, reserves);
                };
            }
        } else if (armies || random_armies) {
            namespace core = wh40k::core;
            auto loaded = wh40k::ai::load_army_source(root);
            loaded.army_rules = army_rules;  // M145 (D-147)
            // M86 (D-084): custom and random battles play the objective scenario's mission, as in the client.
            // M87 (D-086): --mission names another scenario to read the block from. M93 (D-094): with --terrain and no
            // --mission, the terrain scenario's own (its objectives are its terrain areas; the objective scenario's are
            // markers, 14.01.01, which no terrain area can be).
            loaded.mission = core::load_mission_block(
                mission ? in_repo(*mission)
                        : (terrain ? in_repo(*terrain) : root / "data/scenarios/incursion_objectives_44x60.json"));
            // M88 (D-087): --terrain names a scenario to read a "terrain" block from (its areas may link to the
            // mission's objectives by name). Without it, a bare battlefield as before.
            if (terrain) loaded.terrain = core::load_terrain_block(in_repo(*terrain));
            const auto source = std::make_shared<wh40k::ai::ArmySource>(std::move(loaded));
            const core::Side first_turn = first.value_or(core::Side::A);
            if (random_armies && rosters) {
                // M142 (D-144): random rosters of any faction, on the house mission or (--mission-pack roster) the pack.
                const auto ids = std::make_shared<const std::vector<std::string>>(
                    wh40k::ai::add_catalogue_factions(*source, root));
                const std::array<std::string, 2> wanted{roster_factions[0].value_or("any"),
                                                        roster_factions[1].value_or("any")};
                for (const std::string& w : wanted) {
                    if (w != "any" && core::find_faction(source->factions, w) == nullptr) {
                        throw core::DataError("D-144: unknown faction '" + w + "'");
                    }
                }
                const std::array<bool, 2> attach{a.attaches(), b.attaches()};
                const std::array<bool, 2> reserves{a.places_reserves(), b.places_reserves()};
                const core::BattleSize size = battle_size.value_or(core::BattleSize::Incursion);
                scenario = "random rosters (D-144), " + wanted[0] + " vs " + wanted[1] + ", " +
                           std::string(core::battle_size_name(size));
                if (pack_rosters) {
                    const auto matrix_file = std::make_shared<core::MissionMatrix>(core::parse_mission_matrix(
                        core::read_json_file(root / "data/missions/matrix.json"), "data/missions/matrix.json"));
                    const int layout = pack_layout.value_or(0);
                    scenario += ", on the mission pack with the rosters' dispositions (D-128)";
                    scenario_for = [source, root, matrix_file, ids, wanted, layout, attach, reserves, size](std::uint64_t s) {
                        return wh40k::ai::random_rosters_pack_battle(*source, root, *matrix_file, *ids, wanted, s, layout,
                                                                     attach, reserves, size);
                    };
                } else {
                    scenario_for = [source, ids, wanted, first_turn, deploy_mode, attach, reserves, size](std::uint64_t s) {
                        return wh40k::ai::random_rosters_battle(*source, *ids, wanted, s, first_turn, deploy_mode, attach,
                                                                reserves, size);
                    };
                }
            } else if (random_armies) {
                scenario = "random armies (D-079)";
                const std::array<bool, 2> attach{a.attaches(), b.attaches()};  // M107 (D-109)
                const std::array<bool, 2> reserves{a.places_reserves(), b.places_reserves()};  // M110 (D-112)
                const core::BattleSize size = battle_size.value_or(core::BattleSize::Incursion);
                if (size != core::BattleSize::Incursion) scenario += ", " + std::string(core::battle_size_name(size));
                scenario_for = [source, first_turn, deploy_mode, attach, reserves, size](std::uint64_t s) {
                    return wh40k::ai::random_armies_battle(*source, s, first_turn, deploy_mode, attach, reserves, size);
                };
            } else {
                std::optional<core::ArmyList> lists[2];
                if (army_a) lists[0] = read_list(*army_a, *source);
                if (army_b) lists[1] = read_list(*army_b, *source);
                for (std::size_t side = 0; side < 2; ++side) {  // a side not given: the other faction's default army
                    if (lists[side]) continue;
                    const std::string& given = lists[1 - side]->faction;
                    for (const core::Faction& f : source->factions) {
                        if (f.id != given && !lists[side]) {
                            // M116 (D-118): at Strike Force, the faction's stock Strike Force list.
                            const bool sf = battle_size == core::BattleSize::StrikeForce && !f.strike_force_army.empty();
                            lists[side] = core::load_army(root / (sf ? f.strike_force_army : f.default_army));
                        }
                    }
                    if (!lists[side]) throw core::DataError("D-079: no faction other than '" + given + "'");
                }
                scenario = "army " + lists[0]->name + " vs " + lists[1]->name;
                for (std::size_t side = 0; side < 2; ++side) {
                    // M144 (D-146): a roster's category limits that can't be checked (notes, never problems).
                    const core::Faction* f = core::find_faction(source->factions, lists[side]->faction);
                    if (f == nullptr) continue;
                    for (const core::ArmyProblem& p : core::unverified_limits(*lists[side], *f, source->resolve)) {
                        std::fprintf(stderr, "wh40k_bot_arena: side %c: %s\n", side == 0 ? 'A' : 'B', p.reason.c_str());
                    }
                }
                const core::GameState state =
                    wh40k::ai::custom_battle_state(*source, *lists[0], *lists[1], first_turn, deploy_mode,
                                                   {a.attaches(), b.attaches()},  // M107 (D-109)
                                                   {a.places_reserves(), b.places_reserves()});  // M110 (D-112)
                scenario_for = [state](std::uint64_t) { return state; };
            }
            if (deploy_mode == core::DeploymentMode::Hand) scenario += ", deployment by hand (D-081)";
            if (terrain) scenario += ", terrain from " + *terrain + " (D-087)";
        } else {
            wh40k::core::GameState state = wh40k::core::load_scenario(in_repo(scenario), root);
            if (first) state.first_turn = *first;
            scenario_for = [state](std::uint64_t) { return state; };
        }
        if (!stand_ins.empty()) {
            // M106 (D-108): the stand-in abilities, on every unit of each name.
            scenario_for = [inner = scenario_for, stand_ins](std::uint64_t s) {
                wh40k::core::GameState gs = inner(s);
                const auto give = [&stand_ins](wh40k::core::Unit& u) {
                    for (const auto& [name, ability] : stand_ins) {
                        if (u.name != name) continue;
                        if (ability.rfind("keyword:", 0) == 0) {
                            u.keywords.push_back(ability.substr(8));  // M113 (D-115): a stand-in keyword
                        } else {
                            u.abilities.push_back(wh40k::core::make_ability_text(ability, "stand-in"));
                        }
                    }
                };
                for (std::vector<wh40k::core::Unit>* list : {&gs.units, &gs.undeployed, &gs.reserves}) {
                    for (wh40k::core::Unit& u : *list) give(u);
                }
                for (wh40k::core::EmbarkedUnit& e : gs.embarked) give(e.unit);  // M111 (D-113)
                return gs;
            };
            for (const auto& [name, ability] : stand_ins) scenario += ", " + name + " with " + ability + " (stand-in)";
        }
        const wh40k::core::GameState initial = scenario_for(trace ? *trace : seed);
        if (trace) {
            std::vector<std::string> lines;
            std::vector<double> ms;
            const wh40k::ai::GameRecord g = wh40k::ai::play_bot_game(initial, *trace, a, b, step_cap, &ms, &lines);
            for (std::size_t i = 0; i < lines.size(); ++i) {
                // M44: each decision's time too (Release: the 500 ms p95 budget).
                std::printf("%s [%.1f ms]\n", lines[i].c_str(), i < ms.size() ? ms[i] : 0.0);
            }
            std::printf("finished %d, winner %s, round %d, surviving A %d B %d, wounds lost A %d B %d\n",
                        g.finished ? 1 : 0, g.winner ? (*g.winner == wh40k::core::Side::A ? "A" : "B") : "none",
                        g.end_round, g.surviving_models[0], g.surviving_models[1], g.wounds_lost[0], g.wounds_lost[1]);
            for (const std::string& p : g.problems) std::printf("problem: %s\n", p.c_str());
            return 0;
        }
        std::printf("arena: %d games, A %s vs B %s, %s, seeds %llu..%llu\n", games, weights_name(weights_a).c_str(),
                    weights_name(weights_b).c_str(), scenario.c_str(), static_cast<unsigned long long>(seed),
                    static_cast<unsigned long long>(seed + static_cast<std::uint64_t>(games > 0 ? games - 1 : 0)));
        if (per_game) {
            const wh40k::ai::PerGameReport r = wh40k::ai::run_per_game(scenario_for, games, seed, a, b, step_cap);
            std::printf("%s", r.text.c_str());
            return r.clean ? 0 : 1;
        }
        const wh40k::ai::ArenaResult r = wh40k::ai::run_arena(scenario_for, games, seed, a, b, step_cap);
        std::printf("%s", wh40k::ai::format_arena(r, initial).c_str());
        return r.clean() ? 0 : 1;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "wh40k_bot_arena: %s\n", e.what());
        return 2;
    }
}
