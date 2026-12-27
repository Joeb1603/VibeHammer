// App's army builder and start screen. D-024: the client reads core and changes the game only through GameSession.

#include "app.hpp"

namespace wh40k::client::app {

bool App::ensure_builder() {
    if (builder_) return true;
    try {
        builder_.emplace(kRepoRoot, true);  // D-185 (item 1): the stock rosters
        give_mission(*builder_);  // D-084 (M86)
        builder_->apply(settings_.custom_battle);
        if (!settings_.first_battle_set) {
            // D-190 part 35: the first battle offered is the mockup's, against the bot on the mission pack (a battle set
            // up before is kept).
            if (settings_.custom_battle == CustomBattleSettings{}) {
                builder_->set_play_mode(GameMode::VsBot);
                if (builder_->pack_available()) (void)builder_->use_mission_pack();
            }
            settings_.first_battle_set = true;
        }
        builder_->set_army_rules(settings_.army_rules);  // D-190 part 32: one switch for every new game
        return true;
    } catch (const std::exception& e) {
        status_ = std::string("Could not open the army builder: ") + e.what();
        return false;
    }
}

void App::open_builder() {
    if (!ensure_builder()) return;
    open_menu();  // the game is discarded, as for the start screen
    mode_ = Mode::Builder;
    builder_screen_.open(*builder_);
    preview_.reset();
}

void App::start_custom_battle() {
    status_.clear();
    custom_setup_ = builder_->setup();
    bot_sides_ = bot_sides_for(builder_->play_mode(), settings_.human_side);
    // M107 (D-109): a bot side's Muster Armies step: its list's free leader and support units attached
    // (ai::attach_leaders, the bot's `attach` key).
    for (std::size_t i = 0; i < 2; ++i) {
        core::ArmyList& list = custom_setup_->armies[i];
        const core::Faction* f = core::find_faction(builder_->factions(), list.faction);
        // M114 (D-116): 23.01: a bot side's AIRCRAFT units into strategic reserves (rules knowledge).
        if (bot_sides_[i]) list = ai::place_aircraft(list, builder_->resolver());
        if (bot_sides_[i] && driver_.config().attaches() && f != nullptr) {
            list = ai::attach_leaders(list, *f, builder_->resolver());
        }
        // M110 (D-112): then its Deep Strike units into strategic reserves (the bot's `reserves` key).
        if (bot_sides_[i] && driver_.config().places_reserves() && f != nullptr) {
            list = ai::place_reserves(list, *f, builder_->resolver());
        }
    }
    new_game();
    if (mode_ != Mode::Play) custom_setup_.reset();
}

void App::draw_builder() {
    const BuilderRequest r = builder_screen_.draw(*builder_, status_, preview_.has_value());
    settings_.custom_battle = builder_->settings();  // M75: the builder opens on its last setup
    if (r.datasheet) {
        preview_ = builder_->preview_unit(r.datasheet->first, r.datasheet->second);
        if (!preview_) builder_screen_.set_message("The datasheet can be shown once the unit's own problems are fixed.");
    }
    if (preview_) draw_preview();
    if (r.kind == BuilderRequest::Kind::Done) {
        open_menu();
        start_screen_.show_new_battle();  // the lists as they are now
    }
}

void App::draw_preview() {
    // M145 (D-147): labelled from the side's rules inventory when the battle will carry it.
    std::optional<core::ArmyRulesState> rules;
    if (builder_->army_rules()) {
        try {
            rules.emplace();
            rules->sides[core::side_index(preview_->side)] = builder_->inventory(preview_->side);
        } catch (const std::exception&) {
            rules.reset();
        }
    }
    SheetNotes notes;
    notes.colour = to_imvec(side_color(preview_->side));
    notes.scores = scores_of(*preview_);
    if (!draw_sheet_panel(datasheet_view(*preview_, rules ? &*rules : nullptr), notes)) preview_.reset();
}

void App::open_menu() {
    mode_ = Mode::Menu;
    custom_setup_.reset();  // M75: the builder's Start sets it again
    session_.reset();  // the current game is discarded (the Files section can save it first)
    timeline_ = Timeline{};
    ++generation_;
    ++game_generation_;  // D-181 (item 9): a new game, not an undo
    panel_.reset();
    reasons_.clear();
    drag_.reset();
    reset_deployment_editor();  // M76
    measure_.reset();
    open_sheet_.reset();
    stratagems_open_ = false;
    dice_.clear();
    before_dice_.reset();
    undo_groups_.clear();
    victory_pending_ = false;
    end_warning_.reset();
    leaving_.reset();
    kept_steps_.clear();
    menu_.clear();
    board_ = BoardInteraction();
    board_key_.reset();
    clear_selection();
    bot_sides_ = {false, false};
    driver_.invalidate();  // M39: any bot decision in progress is dropped
    bot_log_.clear();      // M45
    watch_.reset();
    status_.clear();  // the start screen shows only what goes wrong there
    start_screen_.refresh(kRepoRoot, save_path_);
}

void App::draw_menu() {
    StartContext ctx;
    ctx.data_root = kRepoRoot;
    std::error_code ec;
    ctx.save_exists = fs::is_regular_file(save_path_, ec);
    ctx.save_label = save_path_;
    ctx.version = std::string(core::engine_version());
    // D-190 part 32: the "New battle" page plays the army builder's battle.
    if ((builder_ || status_.empty()) && ensure_builder()) ctx.builder = &*builder_;
    ctx.message = status_;
    const StartRequest r = start_screen_.draw(settings_, ctx);
    if (builder_) {
        settings_.custom_battle = builder_->settings();
        builder_->set_army_rules(settings_.army_rules);  // one switch: any page of the start screen can have changed it
    }
    if (IsKeyPressed(KEY_F1)) controls_open_ = !controls_open_;
    if (controls_open_) draw_controls_window();
    switch (r.kind) {
        case StartRequest::Kind::None: break;
        case StartRequest::Kind::CustomBattle: open_builder(); break;  // M75
        case StartRequest::Kind::Play:
            scenario_override_.reset();  // the start screen's scenario from now on
            custom_setup_.reset();       // M75
            bot_sides_ = bot_sides_for(r.mode, settings_.human_side);
            new_game();
            break;
        case StartRequest::Kind::ContinueSaved:
            load_game();  // M39: with the save's players block (an old save loads as hotseat)
            break;
        case StartRequest::Kind::WatchReplay:
            std::snprintf(path_, sizeof(path_), "%s", resolve_data_path(kRepoRoot, r.replay).string().c_str());
            load_replay(path_);
            break;
        case StartRequest::Kind::StartBattle: start_custom_battle(); break;
        case StartRequest::Kind::Controls: controls_open_ = !controls_open_; break;
        case StartRequest::Kind::Quit: quit_ = true; break;
    }
}

}  // namespace wh40k::client::app
