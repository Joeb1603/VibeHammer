// App's army builder and start screen. D-024: the client reads core and changes the game only through GameSession.

#include "app.hpp"

namespace wh40k::client::app {

bool App::ensure_builder() {
    if (builder_) return true;
    try {
        builder_.emplace(kRepoRoot, true);  // D-185 (item 1): the stock rosters
        give_mission(*builder_);  // D-084 (M86)
        builder_->apply(settings_.custom_battle);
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

void App::draw_builder() {
    const BuilderRequest r = builder_screen_.draw(*builder_, settings_, status_);
    settings_.custom_battle = builder_->settings();  // M75: the builder opens on its last setup
    if (r.datasheet) {
        preview_ = builder_->preview_unit(r.datasheet->first, r.datasheet->second);
        if (!preview_) builder_screen_.set_message("The datasheet can be shown once the unit's own problems are fixed.");
    }
    if (preview_) draw_preview();
    switch (r.kind) {
        case BuilderRequest::Kind::None: break;
        case BuilderRequest::Kind::Back: open_menu(); break;
        case BuilderRequest::Kind::Start:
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
            new_game();  // on failure the builder stays open with the reason
            if (mode_ != Mode::Play) custom_setup_.reset();
            break;
    }
}

void App::draw_preview() {
    const ImGuiIO& io = ImGui::GetIO();
    const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.45f), ImGuiCond_Appearing,
                            ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(std::min(em * 44.0f, io.DisplaySize.x * 0.9f), std::min(em * 30.0f, io.DisplaySize.y * 0.8f)),
                             ImGuiCond_Appearing);
    const ImVec4 colour = to_imvec(side_color(preview_->side));
    ImGui::PushStyleColor(ImGuiCol_TitleBg, ImVec4(colour.x * 0.6f, colour.y * 0.6f, colour.z * 0.6f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_TitleBgActive, colour);
    bool open = true;
    const std::string title = "Datasheet: " + preview_->name + "##builder_sheet";
    const bool visible = ImGui::Begin(title.c_str(), &open, ImGuiWindowFlags_NoCollapse);
    ImGui::PopStyleColor(2);
    if (visible) {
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
        draw_datasheet(datasheet_view(*preview_, rules ? &*rules : nullptr), {}, {}, scores_of(*preview_));
    }
    ImGui::End();
    if (!open) preview_.reset();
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
    open_sheets_.clear();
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
    start_screen_.refresh(kRepoRoot);
}

void App::draw_menu() {
    StartContext ctx;
    ctx.data_root = kRepoRoot;
    std::error_code ec;
    ctx.save_exists = fs::is_regular_file(save_path_, ec);
    ctx.save_label = save_path_;
    ctx.message = status_;
    ctx.version = std::string(core::engine_version());
    const StartRequest r = start_screen_.draw(settings_, ctx);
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
        case StartRequest::Kind::Quit: quit_ = true; break;
    }
}

}  // namespace wh40k::client::app
