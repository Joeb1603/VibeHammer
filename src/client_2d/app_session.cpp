// App's session: new games and the settings, dice and reaction windows, saving and loading, replays and the command-
// line hooks. D-024: the client reads core and changes the game only through GameSession.

#include <chrono>

#include "app.hpp"
#include "scenario_army_rules.hpp"

namespace wh40k::client::app {

App::App(AppSettings settings, bool persist, std::optional<std::string> scenario_override, bool menu, BotSides bots,
         std::optional<LoadedGame> loaded, LaunchCustom custom)
    : settings_(std::move(settings)), saved_settings_(settings_), persist_(persist), bot_sides_(bots) {
    builder_ = std::move(custom.builder);  // M75
    if (builder_) settings_.army_rules = builder_->army_rules();  // D-190 part 32: one switch (--army-rules sets it)
    if (scenario_override) scenario_override_ = fs::path(*scenario_override);
    std::snprintf(path_, sizeof(path_), "%s", (kReplayDir / "m11_full_game.json").string().c_str());
    std::snprintf(save_path_, sizeof(save_path_), "%s", kSavePath.string().c_str());
    if (menu) {
        open_menu();
    } else if (loaded) {
        start_loaded(std::move(*loaded), "the --load save");  // M61
    } else if (custom.open_builder) {
        open_builder();  // M75: --builder 1
    } else if (custom.start && builder_) {
        custom_setup_ = builder_->setup();  // M75: --army-a, --army-b, --first, --deploy
        new_game();
    } else {
        new_game();
    }
}

void App::save_settings_if_changed() {
    if (!persist_ || settings_ == saved_settings_) return;
    saved_settings_ = settings_;  // tried once per change, so a read-only folder doesn't retry every frame
    if (!save_settings(settings_path(), settings_)) {
        status_ = "Could not save the settings to " + settings_path().string();
    }
}

std::uint64_t App::random_seed() {
    std::random_device device;
    return static_cast<std::uint64_t>(device() % 1000000000u);
}

void App::new_game() {
    try {
        // M13: the dice seed is chosen at game start (shown and editable in the panel). D-038: a new
        // random one each game unless "Fixed seed" is ticked.
        if (!settings_.fixed_seed) settings_.seed = random_seed();
        if (custom_setup_ && builder_) {
            // M75 (D-082): a custom battle is rebuilt from its setup (the two lists, first turn, deployment).
            const core::GameState initial =
                custom_battle_state(*custom_setup_, builder_->factions(), builder_->resolver(), builder_->mission(),
                                    builder_->terrain(), builder_->data_root());  // M133: a pack's files
            start_session(GameSession::new_game(initial, settings_.seed, auto_roll_sides(), auto_decline_sides()));
            notice_open_ = persist_;  // M145 (D-147): the pre-game notice, on an interactive start
            status_ = "New game: " + initial.scenario_name + ", seed " + std::to_string(settings_.seed) + ". " +
                      players_text();
            auto_actions_as_group();  // D-036
            kept_steps_ = session_->history();  // D-183: nothing played yet
            return;
        }
        const fs::path scenario = scenario_path();
        // D-185 (item 1): a scenario of stock army lists is played with army rules, unless the player turned them off.
        if (settings_.army_rules && !scenario_factions_) scenario_factions_ = core::load_factions(kRepoRoot);
        const core::GameState initial =
            settings_.army_rules ? load_scenario_game(scenario, kRepoRoot, true, *scenario_factions_)
                                 : core::load_scenario(scenario, kRepoRoot);
        start_session(GameSession::new_game(initial, settings_.seed, auto_roll_sides(), auto_decline_sides()));
        notice_open_ = persist_;  // M145 (D-147)
        status_ = "New game: " + scenario_info(scenario).name + ", seed " + std::to_string(settings_.seed) + ". " +
                  players_text();
        auto_actions_as_group();  // D-036
        kept_steps_ = session_->history();  // D-183: nothing played yet
    } catch (const std::exception& e) {
        status_ = std::string("Could not load the scenario: ") + e.what();
    }
}

fs::path App::scenario_path() const {
    return scenario_override_ ? *scenario_override_ : resolve_data_path(kRepoRoot, settings_.scenario);
}

std::string App::players_text() const {
    if (!bot_sides_[0] && !bot_sides_[1]) return "Hotseat: each side acts when the panel names it.";
    if (bot_sides_[0] && bot_sides_[1]) return "Bot vs bot.";
    const core::Side bot = bot_sides_[0] ? core::Side::A : core::Side::B;
    return "The bot plays " + side_name(bot) + ".";
}

void App::start_session(GameSession session) {
    session_.emplace(std::move(session));
    kept_steps_ = session_->history();  // D-183: a loaded game is as its file
    leaving_.reset();
    mode_ = Mode::Play;
    panel_.reset();  // the editors belong to the old session
    ++generation_;
    ++game_generation_;  // D-181 (item 9): a new game, not an undo
    reasons_.clear();
    drag_.reset();
    reset_deployment_editor();  // M76: the placement and "Auto-place the rest" belong to the old game
    quiet_windows_.clear();     // D-282: the old game's windows
    open_sheet_.reset();  // D-034
    stratagems_open_ = false;  // D-190 part 28: the old game's drawer, and its side
    notice_open_ = false;  // M145 (D-147): opened again by a new game only
    fit_pending_ = true;
    scroll_log_ = true;
    // D-033: no pop-ups for rolls made before this session started (a load, or the game start).
    dice_.clear();
    before_dice_.reset();
    dice_seen_ = session_->log().size();
    undo_groups_.clear();  // D-039
    victory_pending_ = false;  // D-038: only a game that ends while it is played shows the pop-up
    end_warning_.reset();
    // M39 (D-054): the bot starts afresh on the new game.
    driver_.set_config(ai::BotConfig{});
    driver_.invalidate();
    watch_.reset();  // M45
    bot_reason_.clear();
    bot_log_.clear();
    sync_auto_answers();  // D-095, D-096: a loaded game may be waiting for a roll or a window
}

std::array<bool, 2> App::auto_roll_sides() const {
    return {bot_sides_[0] || !settings_.show_dice, bot_sides_[1] || !settings_.show_dice};
}

std::array<bool, 2> App::auto_decline_sides() const {
    const bool bot_declines = !driver_.config().plays_stratagems();
    return {bot_sides_[0] ? bot_declines : !settings_.offer_stratagems,
            bot_sides_[1] ? bot_declines : !settings_.offer_stratagems};
}

void App::sync_auto_answers() {
    if (!session_) return;
    const std::array<bool, 2> rolls = auto_roll_sides();
    const std::array<bool, 2> declines = auto_decline_sides();
    for (const core::Side side : {core::Side::A, core::Side::B}) {
        session_->set_auto_roll(side, rolls[core::side_index(side)]);
        session_->set_auto_decline(side, declines[core::side_index(side)]);
        // D-097 (M96): a bot's session also declines the windows that offer only stratagems its config doesn't play.
        session_->set_declined_stratagems(side, bot_sides_[core::side_index(side)]
                                                    ? driver_.config().declined_stratagems()
                                                    : std::vector<core::Stratagem>{});
        // D-108 (M106): a bot that makes no scout move has its scout moves skipped by the session.
        session_->set_auto_skip_scouts(side, bot_sides_[core::side_index(side)] &&
                                                 !driver_.config().plays_scouts(side, session_->state().first_turn));
    }
    if (core::roll_pending(session_->state()) && session_->auto_roll(session_->pending()->side)) {
        const auto& d = std::get<core::decision::RollDice>(session_->pending()->kind);
        submit_one(core::action::RollDice{d.roll, d.unit});  // the session makes any that follow
    } else if (session_->declines_window()) {
        submit_one(core::action::DeclineStratagems{});
    } else if (session_->skips_scout_move()) {
        submit_one(*core::unrecorded_pre_battle_answer(session_->state()));  // D-108
    }
}

bool App::human_window_waiting() const {
    return mode_ == Mode::Play && session_ && core::window_pending(session_->state()) &&
           !session_->declines_window() && !bot_sides_[core::side_index(session_->pending()->side)];
}

const std::optional<core::WindowInfo>& App::window_now() const {
    // D-282: core's window_info walks every unit a stratagem could target (Fire Overwatch: each one's snap shots, about
    // 0.1 s in a Debug build), and the board asks whether a window waits many times a frame: once per step.
    const std::pair<std::size_t, std::uint64_t> key{session_->history().size(), generation_};
    if (window_now_key_ != key) {
        window_now_key_ = key;
        window_now_ = core::window_info(session_->state());
    }
    return window_now_;
}

bool App::window_prompt_up() const {
    if (!settings_.show_dice || !human_window_waiting() || dice_.active()) return false;
    const std::optional<core::WindowInfo>& w = window_now();
    return w && w->timing == core::WindowTiming::BeforeRoll;
}

std::optional<DiceCard> App::window_prompt_card() const {
    if (!window_prompt_up()) return std::nullopt;
    return window_prompt(session_->state(), session_->log());
}

bool App::card_has_window(const DiceCard& card) const {
    return dice_.current() == &card && dice_.showing_last() && human_window_waiting() &&
           is_window_card(session_->state(), card);
}

StratagemPicks* App::card_window_picks() {
    const DiceCard* card = dice_.current();
    if (card == nullptr || !card_has_window(*card)) return nullptr;
    return take_cli_picks(panel_.stratagem_picks(*session_));
}

const DiceCard* App::window_popup_card() {
    if (dice_.active() || !human_window_waiting()) return nullptr;
    const std::pair<std::size_t, std::uint64_t> key{session_->history().size(), generation_};
    if (window_card_key_ != key) {
        window_card_key_ = key;
        window_card_ = window_card(session_->state(), session_->log());
    }
    return window_card_ ? &*window_card_ : nullptr;
}

StratagemPicks* App::take_cli_picks(StratagemPicks* picks) {
    if (picks == nullptr) return nullptr;
    for (const std::size_t i : cli_dice_picks_) picks->click(i);
    cli_dice_picks_.clear();
    return picks;
}

void App::submit_window_answer(const core::GameAction& answer) {
    if (std::holds_alternative<core::action::DeclineStratagems>(answer)) {
        if (submit_one(answer)) run_auto_actions_now();
    } else {
        submit(answer);
    }
}

bool App::human_roll_waiting() const {
    return mode_ == Mode::Play && session_ && core::roll_pending(session_->state()) &&
           !session_->auto_roll(session_->pending()->side) && !bot_sides_[core::side_index(session_->pending()->side)];
}

std::optional<DiceCard> App::roll_prompt_card() const {
    if (!human_roll_waiting() || dice_.active()) return std::nullopt;
    return roll_prompt(session_->state(), session_->log());
}

void App::submit_roll(const core::GameAction& roll) {
    if (!submit_one(roll)) return;
    dice_.start_rolling();
    run_auto_actions_now();
}

void App::cli_dice(int mode) {
    if (mode <= 0) dice_.clear();
    if (mode >= 2) dice_.reveal();
}

void App::save_game() {
    if (!session_) return;
    try {
        // A first save goes to a folder that may not exist yet (saves/ beside the game).
        if (const fs::path path = save_path_; path.has_parent_path()) fs::create_directories(path.parent_path());
        save_game_file(save_path_, *session_, SavePlayers{bot_sides_});  // M39: and its players
        kept_steps_ = session_->history();  // D-183
        status_ = std::string("Saved to ") + save_path_;
    } catch (const std::exception& e) {
        status_ = std::string("Could not save: ") + e.what();
    }
}

void App::load_game() {
    try {
        start_loaded(load_game_file(save_path_), save_path_);
    } catch (const std::exception& e) {
        status_ = std::string("Could not load the save: ") + e.what();
    }
}

void App::start_loaded(LoadedGame loaded, const std::string& from) {
    custom_setup_.reset();  // M75: "New game" after a load starts the scenario, as before
    bot_sides_ = loaded.players.bots;
    start_session(std::move(loaded.session));
    status_ = "Loaded " + from + " (seed " + std::to_string(session_->seed()) + "). " + players_text();
}

void App::export_replay() {
    if (!session_) return;
    try {
        // D-190 part 39: a file of its own each time ("2026-12-27 Chaos Space Marines vs Tyranids.json"), unless the Menu
        // names one: a second export overwrote the first.
        fs::path path = export_path_;
        if (path.empty()) {
            const std::chrono::year_month_day ymd{std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now())};
            char day[32] = {};
            std::snprintf(day, sizeof(day), "%04d-%02u-%02u", static_cast<int>(ymd.year()),
                          static_cast<unsigned>(ymd.month()), static_cast<unsigned>(ymd.day()));
            const std::string stem = replay_file_stem(day, session_->state().side(core::Side::A).name,
                                                      session_->state().side(core::Side::B).name);
            path = kReplayFolder / (stem + ".json");
            for (int n = 2; fs::exists(path); ++n) path = kReplayFolder / (stem + " " + std::to_string(n) + ".json");
        }
        if (path.has_parent_path()) fs::create_directories(path.parent_path());
        core::save_replay(session_->to_replay("Exported from VibeHammer: " +
                                              std::to_string(session_->history().size()) + " steps, seed " +
                                              std::to_string(session_->seed()) + "."),
                          path);
        status_ = path.parent_path() == kReplayFolder
                      ? "Replay saved in the game's replays folder: " + path.filename().string()
                      : "Replay saved to " + path.string();
    } catch (const std::exception& e) {
        status_ = std::string("Could not export the replay: ") + e.what();
    }
}

bool App::load_replay(const fs::path& requested) {
    fs::path path = requested;
    if (!fs::exists(path) && fs::exists(kRepoRoot / path)) path = kRepoRoot / path;
    try {
        const core::Replay replay = core::load_replay(path);
        timeline_ = Timeline::from_replay(replay, kRepoRoot, "Replay: " + path.filename().string());
        custom_setup_.reset();  // M75: "New game" from a replay starts the scenario, as before
        ++generation_;
        ++game_generation_;  // D-181 (item 9): a new game, not an undo
        frame_ = 0;
        stratagems_open_ = false;
        mode_ = Mode::Replay;
        replay_playing_ = false;
        status_ = replay.description;
        fit_pending_ = true;
        scroll_log_ = true;
        return true;
    } catch (const std::exception& e) {
        status_ = std::string("Could not load replay: ") + e.what();
        return false;
    }
}

void App::go_to(std::size_t frame) {
    if (timeline_.size() == 0) return;
    frame_ = std::min(frame, timeline_.size() - 1);
    scroll_log_ = true;
}

void App::auto_steps(int n) {
    for (int i = 0; i < n && mode_ == Mode::Play && session_ && session_->pending() && !bot_deciding(); ++i) {
        const DecisionView view = make_decision_view(session_->legal_offered());  // D-099: as the panel shows them
        if (view.buttons.empty()) break;
        if (std::holds_alternative<core::action::RollDice>(view.buttons.front())) {
            submit_roll(view.buttons.front());  // D-095: as the Roll button on the pre-roll card
        } else if (std::holds_alternative<core::action::DeclineStratagems>(view.buttons.front())) {
            submit_window_answer(view.buttons.front());  // D-096: as "Keep the roll" on the rolled card
        } else {
            submit(view.buttons.front());
        }
    }
}

void App::bot_steps(int n) {
    int taken = 0;
    for (int i = 0; i < n && mode_ == Mode::Play && session_ && bot_deciding(); ++i) {
        const ai::BotChoice c = driver_.decide_now(session_->state(), session_->pending()->side);
        if (!submit_bot(c)) break;
        ++taken;
    }
    // M45: package.ps1's second smoke test checks the bot really acted.
    if (n > 0) std::printf("bot-steps: %d of %d bot actions taken\n", taken, n);
}

void App::open_slot(std::optional<std::pair<std::size_t, std::size_t>> slot) {
    if (slot) builder_screen_.open_slot(slot->first, slot->second);
}

void App::open_notice(bool open) {
    if (open && mode_ == Mode::Play) notice_open_ = true;
}

void App::open_stratagems(std::optional<core::Side> side) {
    if (!side) return;
    stratagems_open_ = has_view() && static_cast<bool>(state().army_rules);
    stratagems_side_ = *side;
}

void App::open_builder_lists(const std::optional<std::pair<core::Side, std::string>>& add,
                             std::optional<core::Side> detachments) {
    if (add) builder_screen_.open_add(add->first, add->second);
    if (detachments) builder_screen_.open_detachments(*detachments);
}

void App::select(std::optional<unsigned> unit, std::optional<unsigned> model) {
    if (mode_ == Mode::Builder && builder_ && unit && *unit >= 1) {
        // M75: the builder's unit with that id in the battle (side A's units first).
        const std::size_t a = builder_->list(core::Side::A).units.size();
        const std::size_t i = *unit - 1;
        if (i < a) {
            builder_->select(core::Side::A, i);
        } else {
            builder_->select(core::Side::B, i - a);
        }
        return;
    }
    if (unit) selected_unit_ = core::UnitId{*unit};
    if (model) selected_model_ = core::ModelId{*model};
}

void App::apply_scale() {
    const float s = ui_scale();
    if (s == applied_scale_) return;
    if (applied_scale_ == 0.0f) base_style_ = ImGui::GetStyle();
    ImGuiStyle& style = ImGui::GetStyle();
    style = base_style_;
    style.ScaleAllSizes(s);
    style.FontSizeBase = kFontSize;
    style.FontScaleDpi = s;
    applied_scale_ = s;
    fit_pending_ = true;
}

}  // namespace wh40k::client::app
