#include "head_to_head.hpp"

#include <cstdio>

namespace wh40k::client {

namespace {

std::string one_decimal(double v) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.1f", v);
    return text;
}

std::string kill(const Exchange& e) {
    if (!e.possible) return "nothing in reach";
    // One model with several wounds: "0.0 of 1" says nothing its wounds don't.
    if (e.target_models == 1 && e.target_wounds > 1) {
        return one_decimal(e.damage) + " of " + std::to_string(e.target_wounds) + " wounds";
    }
    std::string text = one_decimal(e.models_destroyed) + " of " + std::to_string(e.target_models);
    if (e.target_wounds > e.target_models) text += " (" + one_decimal(e.damage) + " wounds)";
    return text;
}

// "you kill 3.1 of 10", or "you deal 1.3 of 8 wounds" to one big model.
std::string harm(const std::string& who, const Exchange& e) {
    const bool wounds = e.possible && e.target_models == 1 && e.target_wounds > 1;
    return who + (wounds ? " deal " : " kill ") + kill(e);
}

// "they kill 1.0 of 5 back", or "they can't hit back".
std::string back(const std::string& who, const Exchange& e) {
    return e.possible ? harm(who, e) + " back" : who + " can't hit back";
}

// The net value of a trade for your unit: what they lose less what you lose.
double net(const Exchange& gain, const Exchange& loss) {
    return (gain.possible ? gain.value : 0.0) - (loss.possible ? loss.value : 0.0);
}

constexpr double kTie = 0.5;  // within half a point (or half a percent): no trade is said to be better

}  // namespace

std::string head_to_head_verdict(const HeadToHead& h) {
    const bool any = h.you_shoot.possible || h.they_shoot.possible || h.you_charge.possible || h.they_charge.possible;
    if (!any) return "Neither can hurt the other from here";
    const double shoot = net(h.you_shoot, h.they_shoot);
    const double charge = net(h.you_charge, h.they_hit_back);
    const bool can_shoot = h.you_shoot.possible;
    const bool can_charge = h.you_charge.possible;
    if ((!can_shoot || shoot <= kTie) && (!can_charge || charge <= kTie)) {
        return "Keep your distance: they come out ahead in every trade";
    }
    if (can_charge && (!can_shoot || charge > shoot + kTie)) return "Charge them: you come out ahead in melee";
    if (can_charge && charge > kTie) return "Shoot them first; a charge pays too";
    return "Shoot them, don't charge";
}

std::vector<std::string> head_to_head_lines(const HeadToHead& h) {
    std::vector<std::string> out;
    out.push_back("Shooting: " + harm("you", h.you_shoot) + "; " + harm("they", h.they_shoot));
    out.push_back("You charge: " + harm("you", h.you_charge) + "; " + back("they", h.they_hit_back));
    out.push_back("They charge: " + harm("they", h.they_charge) + "; " + back("you", h.you_hit_back));
    return out;
}

std::string unit_scores_line(const UnitScores& s) {
    const auto score = [](const std::optional<int>& v) { return v ? std::to_string(*v) + "/10" : std::string("-"); };
    return "Shooting " + score(s.shooting) + "  \u00b7  Melee " + score(s.melee) + "  \u00b7  Toughness " +
           std::to_string(s.toughness) + "/10";
}

std::string unit_scores_explained() {
    return "Rough scores out of 10, from the odds the bot uses. Shooting and Melee: how much of a typical target the unit "
           "is expected to destroy in one round (10: a whole one), averaged over 10 light infantry, 5 elite infantry "
           "and a battle tank. Toughness: how much of the unit is expected to be left after one round from 10 riflemen, "
           "5 heavy weapons and 10 elite fighters (10: all of it). Shooting assumes 12\" range, no cover and no move. "
           "For two real units, hover an enemy unit for the head-to-head.";
}

}  // namespace wh40k::client
