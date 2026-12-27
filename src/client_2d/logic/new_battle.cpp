#include "new_battle.hpp"

#include <algorithm>
#include <cstddef>
#include <exception>

#include <nlohmann/json.hpp>

#include "core/data/datasheet.hpp"
#include "core/data/scenario_loader.hpp"

namespace wh40k::client {

using core::Side;

ArmyCard army_card(const ArmyBuilder& b, Side side, Side human) {
    ArmyCard card;
    card.side = side;
    const std::string letter = side == Side::A ? "SIDE A" : "SIDE B";
    switch (b.play_mode()) {
        case GameMode::Hotseat: card.owner = side == Side::A ? "PLAYER 1" : "PLAYER 2"; break;
        case GameMode::VsBot: card.owner = side == human ? "YOU" : "BOT"; break;
        case GameMode::BotVsBot: card.owner = "BOT"; break;
    }
    card.owner += " \u00b7 " + letter;
    const core::ArmyList& list = b.list(side);
    card.title = b.faction(side).name;
    card.list = list.name;
    if (list.roster) {
        for (const std::string& d : list.roster->detachments) card.subtitle += (card.subtitle.empty() ? "" : ", ") + d;
        if (list.roster->disposition) {
            card.subtitle += (card.subtitle.empty() ? "" : " \u00b7 ") +
                             std::string(core::force_disposition_title(*list.roster->disposition));
        }
    }
    if (card.subtitle.empty()) card.subtitle = list.name;
    card.points = b.points(side);
    card.limit = core::battle_size_points(b.battle_size());
    std::optional<std::size_t> warlord;
    if (list.roster && list.roster->warlord) warlord = list.roster->warlord->unit;
    for (std::size_t i = 0; i < list.units.size(); ++i) {
        const std::optional<core::Datasheet> sheet = b.datasheet(side, i);
        ArmyCardRow row{sheet ? sheet->name : b.unit_label(side, i), b.unit_points(side, i)};
        if (const int models = b.models(side, i); models > 1) row.text += " \u00d7" + std::to_string(models);
        if (warlord == i) {
            row.text += " \u00b7 Warlord";
            card.rows.insert(card.rows.begin(), std::move(row));
        } else {
            card.rows.push_back(std::move(row));
        }
    }
    return card;
}

std::vector<std::pair<std::string, std::string>> mission_lines(const ArmyBuilder& b, const core::GameState* map) {
    std::vector<std::pair<std::string, std::string>> out;
    if (const auto& pack = b.mission_pack()) {
        out.emplace_back("Pairing", std::string(core::force_disposition_title(pack->dispositions[0])) + " vs " +
                                        std::string(core::force_disposition_title(pack->dispositions[1])));
        if (map != nullptr && map->deployment_map) out.emplace_back("Deployment", map->deployment_map->name);
        const std::optional<std::size_t> at = b.pack_layout_index();
        out.emplace_back("Layout", at ? std::to_string(*at + 1) + " of " + std::to_string(b.pack_layouts().size()) : "");
        out.emplace_back("Roles", "Decided by a roll-off");
        return out;
    }
    out.emplace_back("Mission", b.mission() != nullptr ? "Objective mission" : "Points destroyed");
    out.emplace_back("Set-up", b.deployment() == core::DeploymentMode::Hand ? "By hand" : "Placed for you");
    out.emplace_back("First turn", b.first_turn() == Side::A ? "Side A" : "Side B");
    return out;
}

std::optional<core::GameState> mission_map(const ArmyBuilder& b) {
    try {
        const core::JsonFileResolver files = [&](const std::string& path) {
            return core::read_json_file(b.data_root() / path);
        };
        if (const auto& pack = b.mission_pack()) return core::layout_preview_state(files(pack->layout), files, pack->layout);
        core::GameState state = core::load_scenario(b.data_root() / kTerrainScenario, b.data_root());
        state.units.clear();
        return state;
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

std::string save_summary(const std::filesystem::path& file) {
    try {
        const nlohmann::json save = core::read_json_file(file);
        const nlohmann::json& state = save.at("state");
        const nlohmann::json& flow = state.at("flow");
        const std::string stage = flow.at("stage").get<std::string>();
        std::string out;
        if (stage == "GameOver" || (state.contains("result") && !state.at("result").is_null())) {
            out = "Finished";
        } else if (flow.at("battle_round").get<int>() < 1 || stage == "Deploy" || stage == "Redeploy" ||
                   stage == "PreBattle" || stage == "DetermineRoles" || stage == "SelectSecondaries" ||
                   stage == "DetermineFirstTurn") {
            out = "Deployment";
        } else {
            out = "Round " + std::to_string(flow.at("battle_round").get<int>());
        }
        int bots = 0;
        if (save.contains("players")) {
            for (const char* side : {"A", "B"}) bots += save.at("players").value(side, "human") == "bot" ? 1 : 0;
        }
        return out + (bots == 0 ? " \u00b7 hotseat" : bots == 1 ? " \u00b7 vs bot" : " \u00b7 bot vs bot");
    } catch (const std::exception&) {
        return {};
    }
}

}  // namespace wh40k::client
