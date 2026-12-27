#include "start_screen.hpp"

#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>

#include "app.hpp"
#include "casualty_order.hpp"
#include "theme.hpp"

namespace wh40k::client {
namespace {

namespace fs = std::filesystem;
namespace theme = app::theme;
using core::Side;

const ImVec4& side_ink(Side side) { return side == Side::A ? theme::kSideA : theme::kSideB; }
ImU32 ink(const ImVec4& c, float alpha = 1.0f) { return ImGui::GetColorU32(ImVec4(c.x, c.y, c.z, c.w * alpha)); }

std::string file_label(const std::string& path) { return fs::path(path).stem().string(); }

// "22 Dec 2026", the day a file was last written (UTC), or "" when unknown.
std::string day_label(fs::file_time_type t) {
    if (t == fs::file_time_type::min()) return "";
    // Through the two clocks' now, not to_sys or clock_cast: MSVC's file_clock has no to_sys, and its clock_cast goes
    // through utc_clock, whose leap seconds load the time zone database (an exception where it can't be loaded).
    const auto sys = std::chrono::system_clock::now() +
                     std::chrono::duration_cast<std::chrono::system_clock::duration>(t - fs::file_time_type::clock::now());
    const std::chrono::year_month_day ymd{std::chrono::floor<std::chrono::days>(sys)};
    static constexpr const char* kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                              "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    const unsigned m = static_cast<unsigned>(ymd.month());
    if (!ymd.ok() || m < 1 || m > 12) return "";
    return std::to_string(static_cast<unsigned>(ymd.day())) + " " + kMonths[m - 1] + " " +
           std::to_string(static_cast<int>(ymd.year()));
}

template <typename E, std::size_t N>
void enum_combo(const char* label, E& value, const E (&values)[N], const char* (*name)(E)) {
    if (!ImGui::BeginCombo(label, name(value))) return;
    for (const E v : values) {
        if (ImGui::Selectable(name(v), v == value)) value = v;
    }
    ImGui::EndCombo();
}

// A text ending at the right edge of the line, at the given height.
void text_right(const std::string& text, float right, float y, const ImVec4& colour) {
    ImGui::GetWindowDrawList()->AddText(ImVec2(right - ImGui::CalcTextSize(text.c_str()).x, y), ink(colour), text.c_str());
}

// A text that acts as a button: "CHANGE \u203a".
bool link(const char* id, const std::string& text, const ImVec4& colour) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const ImVec2 size = ImGui::CalcTextSize(text.c_str());
    const bool pressed = ImGui::InvisibleButton(id, size);
    const bool over = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddText(at, ink(over ? theme::kText : colour), text.c_str());
    if (over) dl->AddLine(ImVec2(at.x, at.y + size.y), ImVec2(at.x + size.x, at.y + size.y), ink(theme::kText));
    return pressed;
}

// One choice of a row of joined boxes ("Incursion \u00b7 1000 | Strike Force \u00b7 2000"). True when picked.
bool segment(const char* text, bool chosen, bool first) {
    if (!first) ImGui::SameLine(0.0f, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_Button, chosen ? theme::kHover : theme::kBg);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, theme::kHover);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, theme::kRaised);
    ImGui::PushStyleColor(ImGuiCol_Border, theme::kLine);
    ImGui::PushStyleColor(ImGuiCol_Text, chosen ? theme::kText : theme::kTextDim);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    const float em = ImGui::GetFontSize();
    const bool pressed = ImGui::Button(text, ImVec2(ImGui::CalcTextSize(text).x + em * 1.8f, em * 2.1f));
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(5);
    return pressed && !chosen;
}

float segment_width(const char* text) { return ImGui::CalcTextSize(text).x + ImGui::GetFontSize() * 1.8f; }

// A setting with its switch on the right, a few words beside its name and the rest on hover.
bool toggle(const char* name, const char* note, bool& value, const char* help) {
    const float em = ImGui::GetFontSize();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    const float h = std::round(em * 2.1f);
    const bool pressed = ImGui::InvisibleButton(name, ImVec2(w, h));
    const bool over = ImGui::IsItemHovered();
    theme::item_tooltip("%s", help);
    if (pressed) value = !value;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float text_y = at.y + (h - em) * 0.5f;
    dl->AddText(ImVec2(at.x, text_y), ink(theme::kText), name);
    const float sw = em * 2.0f;
    const float sh = em * 1.05f;
    const ImVec2 s0(at.x + w - sw, at.y + (h - sh) * 0.5f);
    const float note_x = at.x + ImGui::CalcTextSize(name).x + em;
    if (note[0] != '\0' && note_x + ImGui::CalcTextSize(note).x < s0.x - em * 0.5f) {
        dl->AddText(ImVec2(note_x, text_y), ink(theme::kTextDim), note);
    }
    dl->AddRectFilled(s0, ImVec2(s0.x + sw, s0.y + sh), ink(value ? theme::kAmber : over ? theme::kHover : theme::kLine),
                      sh * 0.5f);
    const float cx = value ? s0.x + sw - sh * 0.5f : s0.x + sh * 0.5f;
    dl->AddCircleFilled(ImVec2(cx, s0.y + sh * 0.5f), sh * 0.38f, ink(value ? theme::kBg : theme::kTextDim));
    dl->AddLine(ImVec2(at.x, at.y + h), ImVec2(at.x + w, at.y + h), ink(theme::kLine, 0.6f));
    return pressed;
}

// Opens a card: a bordered child on the panel colour. End it with end_card.
void begin_card(const char* id, const ImVec2& size) {
    const float em = ImGui::GetFontSize();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, theme::kPanel);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(em * 1.4f, em * 1.1f));
    ImGui::BeginChild(id, size, ImGuiChildFlags_Borders);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}
void end_card() { ImGui::EndChild(); }

// The battlefield in small: its deployment zones, territory line, terrain and objectives, fitted into `box`.
void draw_map(const core::GameState& s, const ImVec2& at, const ImVec2& box) {
    const core::Battlefield& f = s.battlefield;
    const float k = std::min(box.x / f.width_mm, box.y / f.depth_mm);
    const ImVec2 o(at.x, at.y + (box.y - f.depth_mm * k) * 0.5f);
    const ImVec2 end(o.x + f.width_mm * k, o.y + f.depth_mm * k);
    const auto to = [&](const core::Position& p) { return ImVec2(o.x + p.x * k, end.y - p.y * k); };
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(o, end, IM_COL32(47, 50, 44, 255));
    const auto shape = [&](const core::TerrainShape& t, ImU32 fill, ImU32 line) {
        if (t.is_circle()) {
            const float r = t.diameter_mm * 0.5f * k;
            if (fill != 0) dl->AddCircleFilled(to(t.centre), r, fill);
            if (line != 0) dl->AddCircle(to(t.centre), r, line);
            return;
        }
        std::vector<ImVec2> pts;
        for (const core::Position& p : t.vertices) pts.push_back(to(p));
        // Clockwise on screen, as ImGui's fills want: y is turned over.
        std::reverse(pts.begin(), pts.end());
        if (fill != 0) dl->AddConvexPolyFilled(pts.data(), static_cast<int>(pts.size()), fill);
        if (line != 0) dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), line, ImDrawFlags_Closed, 1.0f);
    };
    dl->PushClipRect(o, end, true);
    if (s.deployment_map) {
        const auto zone = [&](const core::ZoneShape& z, const ImVec4& colour) {
            for (const core::TerrainShape& p : z.parts) shape(p, ink(colour, 0.38f), 0);
            for (const core::TerrainShape& c : z.cutouts) shape(c, IM_COL32(47, 50, 44, 255), 0);
        };
        zone(s.deployment_map->attacker_zone, theme::kSideA);
        zone(s.deployment_map->defender_zone, theme::kSideB);
        const ImVec2 a = to(s.deployment_map->territory_line[0]);
        const ImVec2 b = to(s.deployment_map->territory_line[1]);
        constexpr int kDashes = 24;
        for (int i = 0; i < kDashes; i += 2) {
            const float t0 = static_cast<float>(i) / kDashes;
            const float t1 = static_cast<float>(i + 1) / kDashes;
            dl->AddLine(ImVec2(a.x + (b.x - a.x) * t0, a.y + (b.y - a.y) * t0),
                        ImVec2(a.x + (b.x - a.x) * t1, a.y + (b.y - a.y) * t1), ink(theme::kTextDim, 0.8f), 1.5f);
        }
    } else {
        for (const Side side : {Side::A, Side::B}) {
            const auto& zone = s.side(side).deployment_zone;
            if (!zone) continue;
            const core::Rect r = core::zone_rect(f, *zone);
            dl->AddRectFilled(to({r.min_x, r.max_y}), to({r.max_x, r.min_y}), ink(side_ink(side), 0.38f));
        }
    }
    for (const core::TerrainArea& area : s.terrain) shape(area.shape, ink(theme::kTextDim, 0.16f), ink(theme::kTextDim, 0.5f));
    if (s.mission) {
        for (const core::ObjectiveArea& ob : s.mission->objectives) {
            const float r = std::max(3.0f, ImGui::GetFontSize() * 0.24f);
            dl->AddCircleFilled(to(ob.centre), r, ink(theme::kBg));
            dl->AddCircle(to(ob.centre), r, ink(theme::kText), 0, 1.5f);
        }
    }
    dl->PopClipRect();
    dl->AddRect(o, end, ink(theme::kLine));
}

}  // namespace

void StartScreen::refresh(const fs::path& data_root, const fs::path& save) {
    const std::string selected = replay_index_ < replays_.size() ? replays_[replay_index_] : std::string();
    scenarios_ = list_start_scenarios(data_root);
    infos_.clear();
    for (const std::string& path : scenarios_) infos_.push_back(scenario_info(resolve_data_path(data_root, path)));
    saved_lists_ = list_json_files(data_root, "armies").size();
    save_summary_ = save_summary(save);
    note_.clear();
    views_.reset();
    replays_ = list_replays(data_root);
    // The exported games too (the client's export folder, "replays/", beside the examples in tests/replays).
    for (std::string& r : list_json_files(data_root, "replays")) replays_.push_back(std::move(r));
    // Look A (D-190, part 4): the newest first, so a game just saved is at the top rather than among the examples.
    std::vector<std::pair<fs::file_time_type, std::string>> dated;
    for (const std::string& r : replays_) {
        std::error_code ec;
        const fs::file_time_type t = fs::last_write_time(resolve_data_path(data_root, r), ec);
        dated.emplace_back(ec ? fs::file_time_type::min() : t, r);
    }
    std::stable_sort(dated.begin(), dated.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    replay_dates_.clear();
    for (std::size_t i = 0; i < dated.size(); ++i) {
        replays_[i] = dated[i].second;
        replay_dates_.push_back(day_label(dated[i].first));
    }
    // Keep the chosen replay; the first time, the full game.
    const std::string want = selected.empty() ? "tests/replays/m11_full_game.json" : selected;
    const auto it = std::find(replays_.begin(), replays_.end(), want);
    replay_index_ = it == replays_.end() ? 0 : static_cast<std::size_t>(it - replays_.begin());
}

void StartScreen::sync_views(const ArmyBuilder& b, Side human) {
    const bool same = views_ && views_->armies[0] == b.list(Side::A) && views_->armies[1] == b.list(Side::B) &&
                      views_->pack == b.mission_pack() && views_->mode == b.play_mode() && views_->human == human &&
                      views_->size == b.battle_size();
    if (same) return;
    const bool map_kept = views_ && views_->pack == b.mission_pack();
    std::optional<core::GameState> map = map_kept ? std::move(views_->map) : mission_map(b);
    views_ = Views{{b.list(Side::A), b.list(Side::B)},
                   b.mission_pack(),
                   b.play_mode(),
                   human,
                   b.battle_size(),
                   {army_card(b, Side::A, human), army_card(b, Side::B, human)},
                   std::move(map)};
}

StartRequest StartScreen::draw(AppSettings& s, const StartContext& ctx) {
    // A settings file from before the old test boards left the list may still name one: start from the default.
    if (hidden_scenario(s.scenario)) s.scenario = kTerrainScenario;
    StartRequest out;
    const ImGuiIO& io = ImGui::GetIO();
    const float em = ImGui::GetFontSize();
    const float rail = std::clamp(io.DisplaySize.x * 0.25f, em * 15.0f, em * 26.0f);
    // A scroll bar where the window is too small for the UI scale, so the last row (Start battle, Quit) stays in reach.
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoMove |
                                        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;
    // Up and Down move along the rail; Enter does the page's main action (each page's amber button).
    const bool free_keys = !io.WantTextInput && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup) && !ImGui::IsAnyItemActive();
    enter_ = free_keys && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false));
    if (free_keys) {
        constexpr int kPages = static_cast<int>(Page::Settings) + 1;
        int step = 0;
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) step = 1;
        if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) step = kPages - 1;
        if (step != 0) {
            page_ = static_cast<Page>((static_cast<int>(page_) + step) % kPages);
            if (page_ == Page::Continue && !ctx.save_exists) {
                page_ = static_cast<Page>((static_cast<int>(page_) + step) % kPages);
            }
        }
    }

    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(rail, io.DisplaySize.y));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::kPanel);
    ImGui::Begin("##rail", nullptr, kFlags);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    draw_rail(ctx, rail, out);
    ImGui::End();

    ImGui::SetNextWindowPos(ImVec2(rail, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(io.DisplaySize.x - rail, io.DisplaySize.y));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(em * 3.0f, em * 2.4f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::kBg);
    ImGui::Begin("##page", nullptr, kFlags);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    switch (page_) {
        case Page::Continue: draw_continue(ctx, out); break;
        case Page::NewBattle: draw_new_battle(s, ctx, out); break;
        case Page::Builder: draw_builder_page(ctx, out); break;
        case Page::Scenarios: draw_scenarios(s, out); break;
        case Page::Replays: draw_replays(out); break;
        case Page::Settings: draw_settings(s); break;
    }
    if (!ctx.message.empty()) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(theme::kBad, "%s", ctx.message.c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::End();
    ImGui::PopStyleVar();
    return out;
}

void StartScreen::draw_rail(const StartContext& ctx, float width, StartRequest& out) {
    const float em = ImGui::GetFontSize();
    const float pad = em * 2.4f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float height = ImGui::GetWindowHeight();
    dl->AddLine(ImVec2(width - 1.0f, 0.0f), ImVec2(width - 1.0f, height), ink(theme::kLine));
    ImGui::SetCursorPos(ImVec2(pad, em * 3.0f));
    {
        // The name spaced out, as large as the rail has room for.
        const char* letters = "VIBEHAMMER";
        const theme::FontScope font(theme::fonts().heading, 2.5f);
        const float gap = em * 0.22f;
        ImVec2 at = ImGui::GetCursorScreenPos();
        for (const char* c = letters; *c != '\0'; ++c) {
            dl->AddText(at, ink(theme::kText), c, c + 1);
            at.x += ImGui::CalcTextSize(c, c + 1).x + gap;
        }
        ImGui::Dummy(ImVec2(at.x - ImGui::GetCursorScreenPos().x, ImGui::GetFontSize()));
    }
    ImGui::SetCursorPosX(pad);
    ImGui::TextColored(theme::kTextDim, "11th edition rules engine");
    theme::item_tooltip("Version %s", ctx.version.c_str());

    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + em * 2.0f);
    const float row = em * 3.1f;
    // A row of the rail: true when clicked. Its note stands on the right, in the dim colour.
    const auto item = [&](const char* name, const std::string& note, bool selected, bool enabled, bool quiet) {
        ImGui::SetCursorPosX(0.0f);
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImGui::BeginDisabled(!enabled);
        const bool pressed = ImGui::InvisibleButton(name, ImVec2(width - 1.0f, row));
        ImGui::EndDisabled();
        const bool over = enabled && ImGui::IsItemHovered();
        if (selected || over) dl->AddRectFilled(at, ImVec2(at.x + width - 1.0f, at.y + row), ink(theme::kRaised));
        if (selected) dl->AddRectFilled(at, ImVec2(at.x + em * 0.22f, at.y + row), ink(theme::kAmber));
        {
            const theme::FontScope font(theme::fonts().heading, 1.4f);
            const float h = ImGui::GetFontSize();
            const ImVec4& colour = !enabled ? theme::kLine : quiet && !selected && !over ? theme::kTextDim : theme::kText;
            dl->AddText(ImVec2(at.x + pad, at.y + (row - h) * 0.5f), ink(colour), name);
        }
        text_right(note, at.x + width - pad, at.y + (row - em) * 0.5f, theme::kTextDim);
        return pressed;
    };
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    if (item("Continue", ctx.save_exists ? save_summary_ : "no saved game", page_ == Page::Continue, ctx.save_exists, false)) {
        out.kind = StartRequest::Kind::ContinueSaved;
    }
    if (item("New battle", "", page_ == Page::NewBattle, true, false)) page_ = Page::NewBattle;
    const std::string lists = saved_lists_ == 0 ? "" : std::to_string(saved_lists_) + (saved_lists_ == 1 ? " saved list" : " saved lists");
    if (item("Army builder", lists, page_ == Page::Builder, true, false)) out.kind = StartRequest::Kind::CustomBattle;
    if (item("Scenarios", "", page_ == Page::Scenarios, true, false)) page_ = Page::Scenarios;
    if (item("Watch a replay", "", page_ == Page::Replays, true, false)) page_ = Page::Replays;
    if (item("Settings", "", page_ == Page::Settings, true, true)) page_ = Page::Settings;
    if (item("Quit", "", false, true, true)) out.kind = StartRequest::Kind::Quit;
    ImGui::PopStyleVar();

    ImGui::SetCursorPos(ImVec2(pad, std::max(ImGui::GetCursorPosY() + em, height - em * 3.0f)));
    ImGui::TextColored(theme::kTextDim, "Up, Down and Enter");
    ImGui::SameLine();
    const std::string controls = "F1 controls";
    ImGui::SetCursorPosX(width - pad - ImGui::CalcTextSize(controls.c_str()).x);
    if (link("##controls", controls, theme::kTextDim)) out.kind = StartRequest::Kind::Controls;
}

bool StartScreen::page_action(const std::string& label, bool enabled, float width) {
    ImGui::BeginDisabled(!enabled);
    const bool pressed = theme::main_button(label, "Enter", ImVec2(width, ImGui::GetFontSize() * 2.9f));
    ImGui::EndDisabled();
    return enabled && (pressed || enter_);
}

void StartScreen::draw_continue(const StartContext& ctx, StartRequest& out) {
    const float em = ImGui::GetFontSize();
    theme::heading("Continue", 2.3f);
    ImGui::Dummy(ImVec2(0.0f, em));
    ImGui::TextUnformatted(save_summary_.empty() ? "Your saved game" : save_summary_.c_str());
    ImGui::TextColored(theme::kTextDim, "%s", ctx.save_label.c_str());
    ImGui::Dummy(ImVec2(0.0f, em));
    if (page_action("Continue", ctx.save_exists, em * 14.0f)) out.kind = StartRequest::Kind::ContinueSaved;
}

void StartScreen::draw_builder_page(const StartContext& ctx, StartRequest& out) {
    const float em = ImGui::GetFontSize();
    theme::heading("Army builder", 2.3f);
    ImGui::Dummy(ImVec2(0.0f, em));
    ImGui::PushTextWrapPos(em * 40.0f);
    ImGui::TextUnformatted("Build both armies from any faction, or import a New Recruit or BattleScribe roster.");
    ImGui::PopTextWrapPos();
    ImGui::Dummy(ImVec2(0.0f, em));
    if (page_action("Open", ctx.builder != nullptr, em * 14.0f)) out.kind = StartRequest::Kind::CustomBattle;
}

void StartScreen::draw_new_battle(AppSettings& s, const StartContext& ctx, StartRequest& out) {
    const float em = ImGui::GetFontSize();
    const float top = ImGui::GetCursorPosY();
    const float w = ImGui::GetContentRegionAvail().x;
    const float right = ImGui::GetCursorPosX() + w;
    theme::heading("New battle", 2.3f);
    if (ctx.builder == nullptr) return;
    ArmyBuilder& b = *ctx.builder;

    // The battle size (25.03) and who plays, at the right of the title.
    const std::pair<core::BattleSize, std::string> sizes[] = {
        {core::BattleSize::Incursion, "Incursion \u00b7 " + std::to_string(core::battle_size_points(core::BattleSize::Incursion))},
        {core::BattleSize::StrikeForce,
         "Strike Force \u00b7 " + std::to_string(core::battle_size_points(core::BattleSize::StrikeForce))}};
    constexpr std::pair<GameMode, const char*> kModes[] = {
        {GameMode::VsBot, "vs Bot"}, {GameMode::Hotseat, "Hotseat"}, {GameMode::BotVsBot, "Bot vs bot"}};
    constexpr const char* kModeHelp[] = {"You play one side, the bot plays the other.",
                                         "Two players at one computer, each acting when the panel names their side.",
                                         "The bot plays both sides."};
    float total = em * 1.2f;
    for (const auto& [size, label] : sizes) total += segment_width(label.c_str());
    for (const auto& [mode, label] : kModes) total += segment_width(label);
    ImGui::SetCursorPos(ImVec2(right - total, top + em * 0.1f));
    for (std::size_t i = 0; i < 2; ++i) {
        if (segment(sizes[i].second.c_str(), b.battle_size() == sizes[i].first, i == 0)) b.set_battle_size(sizes[i].first);
        theme::item_tooltip("Both armies are built for one battle size. A side still on its stock list takes the stock "
                            "list for the size.");
    }
    ImGui::SameLine(0.0f, em * 1.2f);
    for (std::size_t i = 0; i < 3; ++i) {
        if (segment(kModes[i].second, b.play_mode() == kModes[i].first, i == 0)) b.set_play_mode(kModes[i].first);
        theme::item_tooltip("%s", kModeHelp[i]);
    }

    sync_views(b, s.human_side);
    const float foot = em * 2.9f;
    const float gap = em * 1.4f;
    const float lower = em * 13.2f;
    const float cards_y = top + em * 4.2f;
    const float bottom = ImGui::GetWindowHeight() - em * 2.4f - 1.0f;  // a pixel spare: no scroll bar from rounding
    const float message = ctx.message.empty() && note_.empty() ? 0.0f : em * 1.6f;
    const float cards_h = std::max(em * 12.0f, bottom - foot - gap * 2.0f - lower - message - cards_y);
    const float left = right - w;
    const float vs = em * 3.8f;
    const float card_w = (w - vs) * 0.5f;
    ImGui::SetCursorPos(ImVec2(left, cards_y));
    draw_army(b, Side::A, s, ImVec2(card_w, cards_h), out);
    {
        const theme::FontScope font(theme::fonts().heading, 1.3f);
        const ImVec2 t = ImGui::CalcTextSize("VS");
        ImGui::SetCursorPos(ImVec2(left + card_w + (vs - t.x) * 0.5f, cards_y + (cards_h - t.y) * 0.5f));
        ImGui::TextColored(theme::kTextDim, "VS");
    }
    ImGui::SetCursorPos(ImVec2(left + card_w + vs, cards_y));
    draw_army(b, Side::B, s, ImVec2(card_w, cards_h), out);

    const float lower_y = cards_y + cards_h + gap;
    const float mission_w = (w - gap) * 0.565f;
    ImGui::SetCursorPos(ImVec2(left, lower_y));
    draw_mission(b, ImVec2(mission_w, lower));
    ImGui::SetCursorPos(ImVec2(left + mission_w + gap, lower_y));
    begin_card("##options", ImVec2(w - gap - mission_w, lower));
    draw_play_options(s);
    end_card();

    // The foot: whether the lists can be played, then the two buttons.
    const std::optional<std::string> problem = b.start_problem();
    const float foot_y = lower_y + lower + gap + message;
    const float start_w = em * 12.5f;
    const float edit_w = em * 7.5f;
    const std::string line = problem ? plain_first(*problem) : "Both lists are legal";
    const float line_room = w - start_w - edit_w - em * 4.0f;
    const std::string shown = app::fit_one_line(line, line_room);
    const float line_x = left + w - start_w - edit_w - em * 2.4f - ImGui::CalcTextSize(shown.c_str()).x;
    ImGui::SetCursorPos(ImVec2(line_x, foot_y + (foot - em) * 0.5f));
    if (!problem) {  // a tick, drawn: the fonts have none
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const ImVec2 tick[] = {ImVec2(at.x - em * 1.05f, at.y + em * 0.6f), ImVec2(at.x - em * 0.8f, at.y + em * 0.85f),
                               ImVec2(at.x - em * 0.35f, at.y + em * 0.3f)};
        ImGui::GetWindowDrawList()->AddPolyline(tick, 3, ink(theme::kGood), ImDrawFlags_None, 1.8f);
    }
    ImGui::TextColored(problem ? theme::kBad : theme::kGood, "%s", shown.c_str());
    if (problem) theme::item_tooltip("%s", problem->c_str());
    ImGui::SetCursorPos(ImVec2(left + w - start_w - em * 0.8f - edit_w, foot_y));
    if (theme::quiet_button("Edit lists", ImVec2(edit_w, foot))) out.kind = StartRequest::Kind::CustomBattle;
    ImGui::SetCursorPos(ImVec2(left + w - start_w, foot_y));
    if (page_action("Start battle", !problem, start_w)) out.kind = StartRequest::Kind::StartBattle;
    if (problem) theme::item_tooltip("%s", problem->c_str());
    if (!note_.empty()) {
        ImGui::SetCursorPos(ImVec2(left, foot_y - message - gap * 0.5f));
        ImGui::TextColored(theme::kBad, "%s", app::fit_one_line(plain_first(note_), w).c_str());
        theme::item_tooltip("%s", note_.c_str());
    }
    ImGui::SetCursorPos(ImVec2(left, foot_y - message - gap * 0.5f));  // the start's own message, drawn by the caller
}

void StartScreen::draw_army(ArmyBuilder& b, Side side, AppSettings& s, const ImVec2& size, StartRequest& out) {
    const float em = ImGui::GetFontSize();
    const ArmyCard& card = views_->cards[core::side_index(side)];
    const ImVec4& colour = side_ink(side);
    ImGui::PushID(static_cast<int>(core::side_index(side)));
    begin_card("##army", size);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetWindowPos();
    dl->AddRectFilled(p0, ImVec2(p0.x + size.x, p0.y + std::max(3.0f, em * 0.2f)), ink(colour));
    const float w = ImGui::GetContentRegionAvail().x;
    const float x = ImGui::GetCursorPosX();
    theme::section(card.owner.c_str());
    {
        const theme::FontScope font(theme::fonts().heading, 0.95f);
        const std::string change = "CHANGE \u203a";
        ImGui::SameLine();
        ImGui::SetCursorPosX(x + w - ImGui::CalcTextSize(change.c_str()).x);
        if (link("##change", change, colour)) ImGui::OpenPopup("change");
    }
    draw_change(b, side, s, out);
    theme::heading(app::fit_one_line(card.title, w * 0.6f).c_str(), 1.7f);
    theme::item_tooltip("%s\nList: %s", card.title.c_str(), card.list.c_str());
    ImGui::TextColored(theme::kTextDim, "%s", app::fit_one_line(card.subtitle, w).c_str());
    theme::item_tooltip("%s", card.subtitle.c_str());
    ImGui::Dummy(ImVec2(0.0f, em * 0.25f));
    {
        // The points against the battle size's (25.03).
        const theme::FontScope font(theme::fonts().mono, 0.95f);
        const std::string points = std::to_string(card.points) + " / " + std::to_string(card.limit);
        const bool over = card.points > card.limit;
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float h = ImGui::GetFontSize();
        const float bar = w - ImGui::CalcTextSize(points.c_str()).x - em * 0.8f;
        const float share = std::min(1.0f, static_cast<float>(card.points) / static_cast<float>(std::max(1, card.limit)));
        const float y0 = at.y + h * 0.5f - em * 0.18f;
        dl->AddRectFilled(ImVec2(at.x, y0), ImVec2(at.x + bar, y0 + em * 0.36f), ink(theme::kLine));
        dl->AddRectFilled(ImVec2(at.x, y0), ImVec2(at.x + bar * share, y0 + em * 0.36f), ink(over ? theme::kBad : colour));
        text_right(points, at.x + w, at.y, over ? theme::kBad : theme::kTextDim);
        ImGui::Dummy(ImVec2(w, h));
    }
    ImGui::Dummy(ImVec2(0.0f, em * 0.25f));
    // As many units as fit; the rest behind "+ N more units", named on hover.
    const float row = std::round(em * 1.85f);
    const float room = ImGui::GetContentRegionAvail().y;
    std::size_t fit = static_cast<std::size_t>(std::max(0.0f, std::floor(room / row)));
    if (card.rows.size() > fit) fit = static_cast<std::size_t>(std::max(0.0f, std::floor((room - em * 1.3f) / row)));
    fit = std::min(fit, card.rows.size());
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    for (std::size_t i = 0; i < fit; ++i) {
        const ArmyCardRow& r = card.rows[i];
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float y = at.y + (row - em) * 0.5f;
        dl->AddText(ImVec2(at.x, y), ink(theme::kText), app::fit_one_line(r.text, w - em * 3.5f).c_str());
        {
            const theme::FontScope font(theme::fonts().mono, 0.95f);
            text_right(std::to_string(r.points), at.x + w, y, theme::kTextDim);
        }
        dl->AddLine(ImVec2(at.x, at.y + row), ImVec2(at.x + w, at.y + row), ink(theme::kLine, 0.6f));
        ImGui::Dummy(ImVec2(w, row));
    }
    ImGui::PopStyleVar();
    if (fit < card.rows.size()) {
        const std::size_t more = card.rows.size() - fit;
        ImGui::TextColored(theme::kTextDim, "+ %d more %s", static_cast<int>(more), more == 1 ? "unit" : "units");
        if (theme::begin_item_tooltip()) {
            for (std::size_t i = fit; i < card.rows.size(); ++i) {
                ImGui::Text("%s  %d", card.rows[i].text.c_str(), card.rows[i].points);
            }
            ImGui::EndTooltip();
        }
    } else if (card.rows.empty()) {
        ImGui::TextColored(theme::kTextDim, "No units yet: Change \u203a, Edit in the army builder.");
    }
    end_card();
    ImGui::PopID();
}

void StartScreen::draw_change(ArmyBuilder& b, Side side, AppSettings& s, StartRequest& out) {
    const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowSizeConstraints(ImVec2(em * 25.0f, 0.0f), ImVec2(em * 34.0f, em * 30.0f));
    if (!ImGui::BeginPopup("change")) return;
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();
    const auto refused = [&](const std::optional<std::string>& refusal) { note_ = refusal.value_or(std::string()); };
    if (b.play_mode() == GameMode::VsBot && s.human_side != side) {
        if (ImGui::Selectable("Play this side")) s.human_side = side;
        ImGui::Separator();
    }
    if (ImGui::Selectable("Edit in the army builder")) out.kind = StartRequest::Kind::CustomBattle;
    theme::section("LISTS");
    const std::vector<ArmyFile> files = b.army_files(side);
    if (files.empty()) ImGui::TextColored(theme::kTextDim, "No saved list of this faction");
    for (const ArmyFile& f : files) {
        ImGui::PushID(f.path.c_str());
        // The file beside the name: a faction's stock lists for the two battle sizes have the same name.
        text_right(file_label(f.path), ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x,
                   ImGui::GetCursorScreenPos().y, theme::kTextDim);
        if (ImGui::Selectable(f.name.c_str(), b.source(side) == f.path)) {
            refused(b.load(side, resolve_data_path(b.data_root(), f.path)));
        }
        ImGui::PopID();
    }
    theme::section("FACTION");
    std::string alliance = "-";
    for (const FactionChoice& f : b.faction_choices()) {
        if (f.alliance != alliance) {
            alliance = f.alliance;
            ImGui::SeparatorText(alliance.empty() ? "Other" : alliance.c_str());
        }
        if (f.chapter) ImGui::Indent(em * 1.2f);
        if (ImGui::Selectable(f.name.c_str(), f.id == b.list(side).faction)) refused(b.set_faction(side, f.id));
        theme::item_tooltip("%s%s", f.stock ? "Has stock lists." : "Starts on an empty roster, to build in the army builder.",
                            b.list(core::opponent(side)).faction == f.id ? " The other side plays it: the two armies swap."
                                                                         : "");
        if (f.chapter) ImGui::Unindent(em * 1.2f);
    }
    ImGui::EndPopup();
}

void StartScreen::draw_mission(ArmyBuilder& b, const ImVec2& size) {
    const float em = ImGui::GetFontSize();
    begin_card("##mission", size);
    const float w = ImGui::GetContentRegionAvail().x;
    const float x = ImGui::GetCursorPosX();
    theme::section("MISSION");
    {
        const theme::FontScope font(theme::fonts().heading, 0.95f);
        const std::string change = "CHANGE \u203a";
        ImGui::SameLine();
        ImGui::SetCursorPosX(x + w - ImGui::CalcTextSize(change.c_str()).x);
        if (link("##change", change, theme::kTextDim)) ImGui::OpenPopup("mission");
    }
    draw_mission_change(b);
    const float y = ImGui::GetCursorPosY();
    ImVec2 box(std::min(w * 0.36f, em * 14.0f), ImGui::GetContentRegionAvail().y);
    if (views_->map) {
        const core::Battlefield& f = views_->map->battlefield;
        box.x = std::min(box.x, box.y * f.width_mm / f.depth_mm);
        draw_map(*views_->map, ImGui::GetCursorScreenPos(), box);
        ImGui::Dummy(box);
        theme::item_tooltip("%s", b.mission_pack() ? "The two deployment zones, terrain and objectives. A roll-off decides who "
                                                     "is the Attacker, and so which zone is whose."
                                                   : "The two deployment zones, terrain and objectives.");
    }
    const float label_x = x + (views_->map ? box.x + em * 1.2f : 0.0f);
    const float value_x = label_x + em * 6.6f;
    float line_y = y + em * 0.5f;
    for (const auto& [label, value] : mission_lines(b, views_->map ? &*views_->map : nullptr)) {
        ImGui::SetCursorPos(ImVec2(label_x, line_y));
        ImGui::TextColored(theme::kTextDim, "%s", label.c_str());
        ImGui::SetCursorPos(ImVec2(value_x, line_y));
        const std::string shown = app::fit_one_line(value, x + w - value_x);
        ImGui::TextColored(label == "Roles" ? theme::kTextDim : theme::kText, "%s", shown.c_str());
        if (shown != value) theme::item_tooltip("%s", value.c_str());
        if (label == "Pairing") {
            theme::item_tooltip("%s\nPrimary missions: %s (side A), %s (side B).", value.c_str(),
                                b.pack_primary(Side::A).c_str(), b.pack_primary(Side::B).c_str());
        }
        if (label == "Layout") {
            const std::size_t n = b.pack_layouts().size();
            const std::optional<std::size_t> at = b.pack_layout_index();
            if (n > 1) {
                ImGui::SameLine(0.0f, em * 0.5f);
                if (link("##shuffle", "Shuffle", theme::kAmber)) {
                    // Another of the matchup's layouts; which one doesn't matter to the game's dice.
                    const std::size_t turn = 1 + static_cast<std::size_t>(ImGui::GetFrameCount()) % (n - 1);
                    note_ = b.set_pack_layout((at.value_or(0) + turn) % n).value_or(std::string());
                }
            }
        }
        line_y += em * 2.0f;
    }
    end_card();
}

void StartScreen::draw_mission_change(ArmyBuilder& b) {
    const float em = ImGui::GetFontSize();
    if (!ImGui::BeginPopup("mission")) return;
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();
    const auto refused = [&](const std::optional<std::string>& refusal) { note_ = refusal.value_or(std::string()); };
    ImGui::BeginDisabled(!b.pack_available());
    if (ImGui::RadioButton("Mission pack", b.mission_pack().has_value())) refused(b.use_mission_pack());
    ImGui::EndDisabled();
    theme::item_tooltip("Each side's force disposition gives its primary mission; secondary missions; the most VP after "
                        "five battle rounds wins.");
    if (ImGui::RadioButton(b.mission() != nullptr ? "Objective mission" : "Points destroyed", !b.mission_pack())) {
        refused(b.set_mission_pack(std::nullopt));
    }
    theme::item_tooltip("%s", b.mission() != nullptr
                                  ? "The house objective mission: VP for objectives and kills, then points destroyed."
                                  : "Decided on points destroyed.");
    ImGui::Separator();
    if (b.mission_pack()) {
        for (const Side side : {Side::A, Side::B}) {
            const core::ForceDisposition own = b.mission_pack()->dispositions[core::side_index(side)];
            ImGui::PushID(static_cast<int>(core::side_index(side)));
            ImGui::SetNextItemWidth(em * 12.0f);
            if (ImGui::BeginCombo(side == Side::A ? "Side A's disposition" : "Side B's disposition",
                                  std::string(core::force_disposition_title(own)).c_str())) {
                for (const core::ForceDisposition d : core::kForceDispositions) {
                    // D-142: a roster records its disposition (the Companion's step 1), and the pack follows it.
                    if (ImGui::Selectable(std::string(core::force_disposition_title(d)).c_str(), d == own)) {
                        refused(b.has_roster(side) ? b.set_roster_disposition(side, d) : b.set_disposition(side, d));
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::PopID();
        }
        const std::vector<LayoutOption> layouts = b.pack_layouts();
        const std::optional<std::size_t> at = b.pack_layout_index();
        for (std::size_t i = 0; i < layouts.size(); ++i) {
            if (i > 0) ImGui::SameLine();
            const std::string label = "Layout " + std::to_string(i + 1);
            if (ImGui::RadioButton(label.c_str(), at == i)) refused(b.set_pack_layout(i));
            theme::item_tooltip("%s", layouts[i].name.c_str());
        }
    } else {
        ImGui::TextUnformatted("First turn:");
        for (const Side side : {Side::A, Side::B}) {
            ImGui::SameLine();
            if (ImGui::RadioButton(side == Side::A ? "Side A" : "Side B", b.first_turn() == side)) b.set_first_turn(side);
        }
        ImGui::TextUnformatted("Set-up:");
        ImGui::SameLine();
        if (ImGui::RadioButton("Placed for you", b.deployment() == core::DeploymentMode::Auto)) {
            b.set_deployment(core::DeploymentMode::Auto);
        }
        ImGui::SameLine();
        if (ImGui::RadioButton("By hand", b.deployment() == core::DeploymentMode::Hand)) {
            b.set_deployment(core::DeploymentMode::Hand);
        }
        theme::item_tooltip("The sides take turns setting up one unit at a time, the side taking the second turn first.");
    }
    ImGui::EndPopup();
}

void StartScreen::draw_play_options(AppSettings& s) {
    theme::section("PLAY OPTIONS");
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    toggle("Army rules", "faction and unit rules", s.army_rules,
           "Play the armies with their army rules, detachment rules, enhancements, stratagems and datasheet and wargear "
           "abilities. The notice before the game says which are applied. Off: only the core rules.");
    toggle("Show dice pop-ups", "press Roll for your rolls", s.show_dice,
           "On: you make your own rolls with the dice card's Roll button. Off: your rolls are made for you, as the bot's "
           "always are.");
    toggle("Wait for me on the bot's dice", "", s.wait_on_bot_dice,
           "Against the bot, each of its rolls stays on screen until you press Continue (Enter or Space), so you can see "
           "what it rolled; also with the dice pop-ups off. Off: its dice go on by themselves at the bot's speed.");
    toggle("Explain the bot's phases", "", s.phase_notices,
           "At the start of each of the bot's phases, a short note on what happens in it and what you may be asked to roll, "
           "with OK.");
    ImGui::PopStyleVar();
}

void StartScreen::draw_scenarios(AppSettings& s, StartRequest& out) {
    const float em = ImGui::GetFontSize();
    theme::heading("Scenarios", 2.3f);
    ImGui::TextColored(theme::kTextDim, "Ready-made battles, set up and ready to play.");
    ImGui::Dummy(ImVec2(0.0f, em * 0.8f));
    const float w = std::min(ImGui::GetContentRegionAvail().x, em * 62.0f);
    const float foot = em * 2.9f;
    std::size_t chosen = 0;
    ImGui::BeginChild("##scenarios", ImVec2(w, -(foot + em * 5.5f)));
    for (std::size_t i = 0; i < scenarios_.size(); ++i) {
        const bool selected = scenarios_[i] == s.scenario;
        if (selected) chosen = i;
        const std::string label = infos_[i].name + "##" + scenarios_[i];
        if (ImGui::Selectable(label.c_str(), selected, 0, ImVec2(0.0f, em * 1.8f))) s.scenario = scenarios_[i];
        theme::item_tooltip("%s vs %s (%s)", infos_[i].sides[0].c_str(), infos_[i].sides[1].c_str(),
                            file_label(scenarios_[i]).c_str());
    }
    ImGui::EndChild();
    ImGui::Dummy(ImVec2(0.0f, em * 0.4f));
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(theme::kTextDim, "You play");
    for (const Side side : {Side::A, Side::B}) {
        ImGui::SameLine();
        const std::string label = (chosen < infos_.size() ? infos_[chosen].sides[core::side_index(side)] : std::string()) +
                                  (side == Side::A ? "##a" : "##b");
        if (ImGui::RadioButton(label.c_str(), s.human_side == side)) s.human_side = side;
    }
    ImGui::SameLine(0.0f, em * 2.0f);
    ImGui::Checkbox("Army rules", &s.army_rules);
    theme::item_tooltip("Play the scenario's armies with their army rules. A scenario whose armies aren't stock army lists "
                        "plays without them.");
    ImGui::Dummy(ImVec2(0.0f, em * 0.4f));
    if (page_action("Play vs bot", !scenarios_.empty(), em * 14.0f)) out = {StartRequest::Kind::Play, GameMode::VsBot, {}};
    ImGui::SameLine();
    if (theme::quiet_button("Hotseat", ImVec2(em * 8.0f, foot))) out = {StartRequest::Kind::Play, GameMode::Hotseat, {}};
    theme::item_tooltip("Two players at one computer, each acting when the panel names their side.");
    ImGui::SameLine();
    if (theme::quiet_button("Watch bot vs bot", ImVec2(em * 12.0f, foot))) {
        out = {StartRequest::Kind::Play, GameMode::BotVsBot, {}};
    }
}

void StartScreen::draw_replays(StartRequest& out) {
    const float em = ImGui::GetFontSize();
    theme::heading("Watch a replay", 2.3f);
    ImGui::TextColored(theme::kTextDim, "Games you exported and the examples, the newest first.");
    ImGui::Dummy(ImVec2(0.0f, em * 0.8f));
    const float w = std::min(ImGui::GetContentRegionAvail().x, em * 62.0f);
    bool watch = false;
    ImGui::BeginChild("##replays", ImVec2(w, -em * 4.6f));
    for (std::size_t i = 0; i < replays_.size(); ++i) {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float row_w = ImGui::GetContentRegionAvail().x;
        const std::string label = file_label(replays_[i]) + "##" + replays_[i];
        if (ImGui::Selectable(label.c_str(), i == replay_index_, ImGuiSelectableFlags_AllowDoubleClick)) {
            replay_index_ = i;
            watch = ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
        }
        if (i < replay_dates_.size()) text_right(replay_dates_[i], at.x + row_w - em * 0.4f, at.y, theme::kTextDim);
    }
    ImGui::EndChild();
    ImGui::Dummy(ImVec2(0.0f, em * 0.4f));
    if ((page_action("Watch", !replays_.empty(), em * 14.0f) || watch) && replay_index_ < replays_.size()) {
        out = StartRequest{StartRequest::Kind::WatchReplay, GameMode::Hotseat, replays_[replay_index_]};
    }
}

void StartScreen::draw_settings(AppSettings& s) {
    const float em = ImGui::GetFontSize();
    const float field = em * 13.0f;
    theme::heading("Settings", 2.3f);
    ImGui::Dummy(ImVec2(0.0f, em * 0.8f));
    ImGui::BeginChild("##settings", ImVec2(std::min(ImGui::GetContentRegionAvail().x, em * 46.0f), 0.0f));
    draw_play_options(s);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    toggle("Offer stratagems", "", s.offer_stratagems,
           "Ask you whenever you can use a stratagem or a rule of your army. Off: they are declined for you.");
    toggle("Skip steps with nothing to do", "", s.skip_empty_steps,
           "When ending the step or passing is the only thing a side can do, do it for them.");
    toggle("Fix illegal moves", "", s.fix_moves,
           "A model dropped where it can't go goes to the nearest spot it can, shown while dragging.");
    const std::string casualties = std::string("The defending side's allocation order and casualty order take their "
                                               "defaults. The default casualty order: ") + kDefaultCasualtyOrderText;
    toggle("Allocate damage automatically", "", s.auto_allocate, casualties.c_str());
    toggle("Warn before ending shooting with shots left", "", s.warn_end_shooting,
           "Asks once more when you end the step while a unit could still shoot.");
    ImGui::PopStyleVar();
    ImGui::Dummy(ImVec2(0.0f, em * 0.8f));
    // D-085 (M85): one bot, so no level to choose.
    constexpr BotSpeed kSpeeds[] = {BotSpeed::Slow, BotSpeed::Normal, BotSpeed::Fast, BotSpeed::Instant};
    ImGui::SetNextItemWidth(field);
    enum_combo("Bot speed", s.bot_speed, kSpeeds, &bot_speed_name);
    theme::item_tooltip("How long the bot pauses between its actions, so you can follow them.");
    // D-038: the scale changes only when the slider is let go, so the slider doesn't resize under the mouse.
    if (!scale_active_) scale_percent_ = static_cast<int>(std::lround(s.ui_scale * 100.0f));
    ImGui::SetNextItemWidth(field);
    ImGui::SliderInt("UI scale", &scale_percent_, static_cast<int>(kMinUiScale * 100.0f),
                     static_cast<int>(kMaxUiScale * 100.0f), "%d%%");
    scale_active_ = ImGui::IsItemActive();
    if (ImGui::IsItemDeactivatedAfterEdit()) s.ui_scale = static_cast<float>(scale_percent_) / 100.0f;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Dice seed:");
    ImGui::SameLine();
    if (ImGui::RadioButton("Random", !s.fixed_seed)) s.fixed_seed = false;
    ImGui::SameLine();
    if (ImGui::RadioButton("Fixed", s.fixed_seed)) s.fixed_seed = true;
    ImGui::SameLine();
    ImGui::BeginDisabled(!s.fixed_seed);
    ImGui::SetNextItemWidth(em * 8.0f);
    ImGui::InputScalar("##seed", ImGuiDataType_U64, &s.seed);
    ImGui::EndDisabled();
    theme::item_tooltip("Random: each new game gets a random seed. Fixed: every new game uses this seed.");
    ImGui::EndChild();
}

}  // namespace wh40k::client
