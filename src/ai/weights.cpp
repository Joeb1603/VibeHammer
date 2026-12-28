#include "weights.hpp"

#include <sstream>
#include <stdexcept>

namespace wh40k::ai {

void apply_weights(const std::string& text, normal::MoveWeights& w) {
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
        } else if (key == "attack_facts" || key == "target_marker" || key == "unlock_targets") {  // M211 (D-241): 0 or 1
            if (d != 0.0 && d != 1.0) throw std::invalid_argument(key + " is 0 or 1");
            (key == "attack_facts" ? w.attack_facts : key == "target_marker" ? w.target_marker : w.unlock_targets) = d;
        } else if (key == "orders") {  // M202 (D-232): 0 or 1
            if (d != 0.0 && d != 1.0) throw std::invalid_argument(key + " is 0 or 1");
            w.orders = d;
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
        } else if (key == "mission_actions") {  // D-293: 0 or more
            if (!(d >= 0.0)) throw std::invalid_argument("mission_actions is 0 or more");
            w.mission_actions = d;
        } else if (key == "mission_aggression" || key == "mission_charge" || key == "mission_fight") {  // D-293, D-296: 0 to 1
            if (!(d >= 0.0 && d <= 1.0)) throw std::invalid_argument(key + " is 0 to 1");
            (key == "mission_aggression" ? w.mission_aggression : key == "mission_charge" ? w.mission_charge : w.mission_fight) = d;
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

}  // namespace wh40k::ai
