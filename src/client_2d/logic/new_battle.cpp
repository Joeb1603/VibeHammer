#include "new_battle.hpp"

#include <algorithm>
#include <array>
#include <cctype>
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

ReplayCard replay_card(const std::filesystem::path& root, const std::string& file) {
    ReplayCard card;
    std::string stem = std::filesystem::path(file).stem().string();
    card.title = stem;
    // "m89_cover_bot_game" -> "Cover bot game": an example's milestone means nothing to a player.
    const std::size_t bar = stem.find('_');
    if (bar != std::string::npos && bar > 1 && stem[0] == 'm' && std::isdigit(static_cast<unsigned char>(stem[1])) != 0) {
        stem.erase(0, bar + 1);
    }
    std::replace(stem.begin(), stem.end(), '_', ' ');
    if (!stem.empty()) stem[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(stem[0])));
    card.topic = stem;
    try {
        const nlohmann::json replay = core::read_json_file(resolve_data_path(root, file));
        card.about = replay.value("description", std::string());
        std::array<std::string, 2> names{"Side A", "Side B"};
        const nlohmann::json& initial = replay.at("initial");
        if (initial.contains("state")) {
            const nlohmann::json& sides = initial.at("state").at("sides");
            for (std::size_t i = 0; i < 2; ++i) names[i] = sides.at(i).at("name").get<std::string>();
        } else {
            names = scenario_info(resolve_data_path(root, initial.at("scenario").get<std::string>())).sides;
        }
        for (std::string& n : names) {  // "Tyranids (showcase)"
            if (const std::size_t at = n.find(" ("); at != std::string::npos && at > 0) n.erase(at);
        }
        card.title = names[0] + " vs " + names[1];
        const nlohmann::json expect = replay.value("expect", nlohmann::json::object());
        const std::string stage = expect.value("stage", std::string());
        const int round = expect.value("battle_round", 0);
        if (stage == "GameOver") {
            const auto result = expect.find("result");
            const bool won = result != expect.end() && result->is_object() && result->contains("winner") &&
                             result->at("winner").is_string();
            card.state = won ? "Finished, " + names[result->at("winner").get<std::string>() == "A" ? 0 : 1] + " won"
                             : "Finished, a draw";
        } else if (!stage.empty()) {
            card.state = round < 1 ? "Deployment" : "Round " + std::to_string(round);
        }
    } catch (const std::exception&) {
        // Unreadable: what was found so far.
    }
    return card;
}

namespace {

// The length of the citation at `at`, "D-141" or "25.04" ("24.24.01"); 0: none.
std::size_t citation_at(const std::string& text, std::size_t at) {
    const auto digits = [&](std::size_t from, std::size_t n) {
        if (from + n > text.size()) return false;
        return std::all_of(text.begin() + static_cast<std::ptrdiff_t>(from), text.begin() + static_cast<std::ptrdiff_t>(from + n),
                           [](char c) { return c >= '0' && c <= '9'; });
    };
    if (text.compare(at, 2, "D-") == 0) return digits(at + 2, 3) ? 5 : 0;
    if (!digits(at, 2)) return 0;
    std::size_t n = 2;
    while (at + n < text.size() && text[at + n] == '.' && digits(at + n + 1, 2)) n += 3;
    return n > 2 ? n : 0;
}

// The citations inside a reason's brackets: " (D-139)" goes, "(25.04: each once)" keeps its words.
void drop_inner_citations(std::string& text) {
    for (std::size_t open = text.find('('); open != std::string::npos; open = text.find('(', open + 1)) {
        const std::size_t n = citation_at(text, open + 1);
        if (n == 0) continue;
        const std::size_t after = open + 1 + n;
        if (text.compare(after, 2, ": ") == 0) {
            text.erase(open + 1, n + 2);
        } else if (open > 0 && text[open - 1] == ' ' && after < text.size() - 1 && text[after] == ')') {
            text.erase(open - 1, n + 3);
            open -= 2;  // the next search starts where the bracket was
        }
    }
}

}  // namespace

std::string problem_line(const std::string& problem) {
    std::string text = plain_first(problem);
    drop_inner_citations(text);
    if (text.empty() || text.back() != ')') return text;
    // The bracket the last one closes: plain_first nests a rule's decision, "Too many (25.04 (D-141))".
    std::size_t open = text.size();
    int depth = 0;
    do {
        --open;
        if (text[open] == ')') ++depth;
        if (text[open] == '(') --depth;
    } while (depth > 0 && open > 0);
    if (depth != 0 || open < 2 || text[open - 1] != ' ') return text;
    const std::string cite = text.substr(open + 1, text.size() - open - 2);
    const auto digit = [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; };
    const bool only = std::all_of(cite.begin(), cite.end(), [&](char c) {
        return digit(c) || c == '.' || c == ',' || c == '-' || c == 'D' || c == ' ' || c == '(' || c == ')';
    });
    const bool decision = cite.rfind("D-", 0) == 0;                                                // "D-079"
    const bool rule = cite.size() >= 5 && digit(cite[0]) && digit(cite[1]) && cite[2] == '.';  // "25.03", "25.04 (D-141)"
    if (only && (decision || rule)) text.erase(open - 1);
    return text;
}

std::string size_change_note(const ArmyBuilder& builder, core::BattleSize before, Side loaded,
                             const core::ArmyList& other) {
    if (builder.battle_size() == before) return {};
    const std::string size(core::battle_size_name(builder.battle_size()));
    const Side opposite = core::opponent(loaded);
    std::string note = "Now " + std::string(size.front() == 'I' ? "an " : "a ") + size + " battle (" +
                       std::to_string(core::battle_size_points(builder.battle_size())) + " points).";
    const std::string name = builder.faction(opposite).name;
    if (builder.list(opposite).units != other.units) return note + " " + name + " changed to their " + size + " list.";
    return note + " " + name + " kept their list.";
}

}  // namespace wh40k::client
