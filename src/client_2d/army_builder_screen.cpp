#include "army_builder_screen.hpp"

#include <imgui.h>
#include <imgui_internal.h>  // ImHashStr: the combo popup's id, to open a slot's combo for --open-slot screenshots

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "unit_style.hpp"
#include "theme.hpp"

namespace wh40k::client {
namespace {

using core::Side;

const ImVec4 kTitleColour(1.0f, 0.85f, 0.4f, 1.0f);
const ImVec4 kErrorColour(1.0f, 0.5f, 0.45f, 1.0f);
const ImVec4 kOkColour(0.55f, 0.9f, 0.55f, 1.0f);
const ImVec4 kUnverifiedColour(1.0f, 0.75f, 0.3f, 1.0f);  // M144 (D-146): amber, a note that doesn't block

ImVec4 to_imvec(Rgb c) { return ImVec4(c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, 1.0f); }

const char* side_title(Side side) { return side == Side::A ? "Side A (south edge)" : "Side B (north edge)"; }
const char* side_name(Side side) { return side == Side::A ? "Side A" : "Side B"; }

// D-065: the unit's shade and number as the board will draw them (its position in the list; no number for a lone
// unit), then SameLine.
void swatch(Side side, std::size_t index, std::size_t side_units) {
    const float em = ImGui::GetTextLineHeight();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const Rgb tint = side_shade(side, static_cast<int>(index) + 1);
    dl->AddRectFilled(p, ImVec2(p.x + em, p.y + em), ImGui::GetColorU32(to_imvec(tint)), 2.0f);
    if (side_units > 1) {
        const std::string label = std::to_string(index + 1);
        const ImVec2 t = ImGui::CalcTextSize(label.c_str());
        const ImVec2 at(p.x + (em - t.x) * 0.5f, p.y + (em - t.y) * 0.5f);
        dl->AddText(ImVec2(at.x + 1.0f, at.y + 1.0f), IM_COL32(0, 0, 0, 255), label.c_str());
        dl->AddText(at, IM_COL32(255, 255, 255, 255), label.c_str());
    }
    ImGui::Dummy(ImVec2(em, em));
    ImGui::SameLine();
}

// "Legionaries 2" (D-065's numbered name: the datasheet name and its position; the name alone for a lone unit).
std::string unit_label(const ArmyBuilder& b, Side side, std::size_t unit) { return b.unit_label(side, unit); }

// M107 (D-109): the unit list's name, with the number of the unit an attached leader or support unit leads ("Chaos Lord
// 2 (leads 1)"; the column is narrow).
std::string list_label(const ArmyBuilder& b, Side side, std::size_t unit) {
    std::string out = unit_label(b, side, unit);
    const std::optional<std::size_t> to = b.list(side).units[unit].attached_to;
    if (to && *to < b.list(side).units.size()) out += " (leads " + std::to_string(*to + 1) + ")";
    return out;
}

std::string option_label(const OptionView& o) {
    return o.points != 0 ? o.name + " (+" + std::to_string(o.points) + " pts)" : o.name;
}

// The problems of one unit among its side's.
std::vector<std::string> of_unit(const std::vector<BuilderProblem>& all, std::size_t unit) {
    std::vector<std::string> out;
    for (const BuilderProblem& p : all) {
        if (p.unit == unit) out.push_back(p.text);
    }
    return out;
}

}  // namespace

void ArmyBuilderScreen::open(ArmyBuilder& builder) {
    builder.refresh_files();
    message_.clear();
    name_active_ = {false, false};
}

void ArmyBuilderScreen::note(const std::optional<std::string>& refusal) {
    message_ = refusal ? plain_first(*refusal) : std::string();  // a done edit clears the last refusal
}

BuilderRequest ArmyBuilderScreen::draw(ArmyBuilder& b, AppSettings& s, const std::string& status) {
    for (const Side side : {Side::A, Side::B}) problems_[core::side_index(side)] = b.problems(side);
    const ImGuiIO& io = ImGui::GetIO();
    const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(io.DisplaySize);
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                                        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
                                        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoBringToFrontOnFocus |
                                        ImGuiWindowFlags_NoScrollbar;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(em * 1.0f, em * 0.7f));
    ImGui::Begin("##builder", nullptr, kFlags);
    ImGui::PopStyleVar();

    BuilderRequest out;
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 2.0f);
    ImGui::TextColored(kTitleColour, "Custom battle");
    ImGui::PopFont();
    ImGui::SameLine(0.0f, em * 1.5f);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + em * 0.55f);
    if (b.mission_pack()) {
        // M133 (D-135): the mission pack's sequence.
        ImGui::TextDisabled("%s: up to %d points a side on the mission pack: roll-offs for the roles and the first "
                            "turn, set up by hand, primary and secondary missions, %d battle rounds, the most VP wins.",
                            std::string(core::battle_size_name(b.battle_size())).c_str(),
                            core::battle_size_points(b.battle_size()), core::kCustomBattleRounds);
    } else {
        ImGui::TextDisabled("%s: up to %d points a side. 44\" x 60\", 12\" zones on the south (A) and north (B) "
                            "edges, %d battle rounds, %s%s.",
                            std::string(core::battle_size_name(b.battle_size())).c_str(),
                            core::battle_size_points(b.battle_size()), core::kCustomBattleRounds,
                            b.mission() != nullptr
                                ? "the objective mission: VP for objectives and kills, then points destroyed"
                                : "decided on points destroyed",
                            b.terrain() != nullptr ? "; fought over terrain: ruins, barricades and craters" : "");
    }

    // The three columns over everything but the battle options at the bottom (M133: four rows with the mission's).
    const float bottom = ImGui::GetFrameHeightWithSpacing() * 4.0f + ImGui::GetStyle().ItemSpacing.y * 4.0f + em;
    const float height = std::max(em * 12.0f, ImGui::GetContentRegionAvail().y - bottom);
    constexpr ImGuiTableFlags kTable = ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp;
    if (ImGui::BeginTable("##columns", 3, kTable, ImVec2(0.0f, height))) {
        ImGui::TableSetupColumn("A", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("editor", ImGuiTableColumnFlags_WidthStretch, 1.15f);
        ImGui::TableSetupColumn("B", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableNextRow();
        for (const int column : {0, 1, 2}) {
            ImGui::TableNextColumn();
            ImGui::PushID(column);
            ImGui::BeginChild("##column", ImVec2(0.0f, height - ImGui::GetStyle().CellPadding.y * 2.0f));
            if (column == 1) {
                draw_editor(b, out);
            } else {
                draw_side(b, column == 0 ? Side::A : Side::B, out);
            }
            ImGui::EndChild();
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    draw_battle_options(b, s, out);
    const std::string& line = !status.empty() ? status : message_;
    if (!line.empty()) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(kErrorColour, "%s", line.c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::End();
    return out;
}

void ArmyBuilderScreen::draw_side(ArmyBuilder& b, Side side, BuilderRequest& /*out*/) {
    const std::size_t si = core::side_index(side);
    const float em = ImGui::GetFontSize();
    const core::ArmyList& list = b.list(side);
    const std::vector<BuilderProblem>& problems = problems_[si];

    // M133 (D-135): on the mission pack the roles decide the edges (step 5), so no edge is named.
    ImGui::TextColored(to_imvec(look_rgb(side)), "%s", b.mission_pack() ? side_name(side) : side_title(side));
    if (b.edited(side)) {
        ImGui::SameLine();
        ImGui::TextDisabled("(edited)");
    }
    if (!b.source(side).empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", std::filesystem::path(b.source(side)).filename().string().c_str());
        app::theme::item_tooltip("Loaded from or saved to %s", b.source(side).c_str());
    }

    // Faction (D-079: two different factions; M140, D-142: every faction catalogue).
    const float label_w = em * 4.2f;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Faction");
    ImGui::SameLine(label_w);
    draw_faction_combo(b, side);

    // The army's name (saved lists are named after it).
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Name");
    ImGui::SameLine(label_w);
    if (!name_active_[si]) std::snprintf(names_[si].data(), names_[si].size(), "%s", list.name.c_str());
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputText("##name", names_[si].data(), names_[si].size())) note(b.rename(side, names_[si].data()));
    name_active_[si] = ImGui::IsItemActive();

    // Points.
    const int points = b.points(side);
    const int limit = core::battle_size_points(b.battle_size());  // M116 (D-118): 25.03
    const bool over = points > limit;
    char bar[64];
    std::snprintf(bar, sizeof(bar), "%d / %d pts", points, limit);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Points");
    ImGui::SameLine(label_w);
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, over ? ImVec4(0.8f, 0.25f, 0.2f, 1.0f) : ImVec4(0.3f, 0.6f, 0.35f, 1.0f));
    ImGui::ProgressBar(std::min(1.0f, static_cast<float>(points) / static_cast<float>(limit)),
                       ImVec2(-(ImGui::CalcTextSize("0000 / 0000 pts").x + ImGui::GetStyle().ItemSpacing.x), 0.0f), "");
    ImGui::PopStyleColor();
    ImGui::SameLine();
    if (over) {
        ImGui::TextColored(kErrorColour, "%s", bar);
        app::theme::item_tooltip("Over the %s limit of %d points.",
                              std::string(core::battle_size_name(b.battle_size())).c_str(), limit);
    } else {
        ImGui::TextUnformatted(bar);
    }

    draw_roster(b, side);  // M140 (D-142): 25.01-25.04

    // The units, with the add-unit list under them.
    ImGui::SeparatorText("Units");
    const float frame = ImGui::GetFrameHeightWithSpacing();
    // The problems get the room they need (about two lines each, at most 7.5 em), the units the rest: a 768-pixel window
    // showed four units over an empty problems box.
    const float problems_h =
        std::clamp(em * (1.5f + 2.2f * static_cast<float>(problems.size())), frame * 2.0f,
                   std::max(frame * 2.0f, em * 7.5f));
    // Under the units: the Add unit button, the Problems title, the problems, three rows (report, coverage, files) and
    // the import's and the unverified lines when shown (the smaller problems box no longer has room for them).
    const std::vector<BuilderProblem> unverified = b.unverified(side);  // M144 (D-146)
    const float report_rows = (b.import_report(side) ? 1.0f : 0.0f) +    // M141 (D-143): the import's line
                              (unverified.empty() ? 0.0f : 1.0f);         // M144 (D-146): the unverified line
    const float units_h =
        std::max(frame * 3.0f, ImGui::GetContentRegionAvail().y - problems_h - frame * (5.2f + report_rows));
    ImGui::BeginChild("##units", ImVec2(0.0f, units_h), ImGuiChildFlags_Borders);
    constexpr ImGuiTableFlags kUnits = ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit;
    std::optional<std::pair<int, std::size_t>> action;  // (0 edit, 1 copy, 2 remove, unit)
    if (ImGui::BeginTable("##unit_table", 4, kUnits)) {
        ImGui::TableSetupColumn("unit", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("models", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("pts", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("buttons", ImGuiTableColumnFlags_WidthFixed);
        for (std::size_t i = 0; i < list.units.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            swatch(side, i, list.units.size());
            const std::vector<std::string> own = of_unit(problems, i);
            const bool selected = b.selected_side() == side && b.selected_unit() == i;
            std::string label = (own.empty() ? "" : "! ") + list_label(b, side, i);
            // M140 (D-142): the Warlord and an enhancement, as the roster records them.
            if (list.roster && list.roster->warlord && list.roster->warlord->unit == i) label += " [Warlord]";
            if (list.units[i].enhancement) label += " +" + list.units[i].enhancement->name;
            if (!own.empty()) ImGui::PushStyleColor(ImGuiCol_Text, kErrorColour);
            if (ImGui::Selectable(label.c_str(), selected)) action = std::pair{0, i};
            if (!own.empty()) {
                ImGui::PopStyleColor();
                app::theme::item_tooltip("%s", plain_first(own.front()).c_str());
            }
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%d", b.models(side, i));
            app::theme::item_tooltip("Models");
            ImGui::TableNextColumn();
            ImGui::Text("%d", b.unit_points(side, i));
            app::theme::item_tooltip("Points");
            ImGui::TableNextColumn();
            if (ImGui::SmallButton("Edit")) action = std::pair{0, i};
            ImGui::SameLine();
            if (ImGui::SmallButton("Copy")) action = std::pair{1, i};
            app::theme::item_tooltip("Add a copy of this unit, with the same models and wargear.");
            ImGui::SameLine();
            if (ImGui::SmallButton("Remove")) action = std::pair{2, i};
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (list.units.empty()) ImGui::TextDisabled("No units yet: add some below.");
    ImGui::EndChild();
    if (action) {
        switch (action->first) {
            case 0: b.select(side, action->second); break;
            case 1: note(b.duplicate_unit(side, action->second)); break;
            default: note(b.remove_unit(side, action->second)); break;
        }
    }

    draw_add_unit(b, side);  // M140 (D-142): searchable, filterable

    // Problems (rule-cited; the plain words first).
    ImGui::SeparatorText(problems.empty() ? "Problems: none" : "Problems");
    // Under it: the coverage line (M140) and the Load / Save / Reset row (report_rows: the lines counted above).
    ImGui::BeginChild("##problems", ImVec2(0.0f, std::max(frame * 2.0f, ImGui::GetContentRegionAvail().y -
                                                                            frame * (3.0f + report_rows))));
    ImGui::PushTextWrapPos(0.0f);
    if (problems.empty()) ImGui::TextColored(kOkColour, "Ready to play.");
    for (const BuilderProblem& p : problems) {
        const std::string text = (p.unit ? unit_label(b, side, *p.unit) + ": " : std::string()) + plain_first(p.text);
        ImGui::Bullet();
        ImGui::TextColored(kErrorColour, "%s", text.c_str());
        if (p.unit && ImGui::IsItemClicked()) b.select(side, p.unit);
    }
    ImGui::PopTextWrapPos();
    ImGui::EndChild();

    // M144 (D-146): 25.04's restrictions that can't be checked: a note, Start stays enabled.
    if (!unverified.empty()) {
        ImGui::TextColored(kUnverifiedColour, "Legality unverified: %zu %s (hover)", unverified.size(),
                           unverified.size() == 1 ? "limit" : "limits");
        if (app::theme::begin_item_tooltip()) {
            ImGui::PushTextWrapPos(em * 34.0f);
            ImGui::TextUnformatted("BSData marks these category limits unknown: their cap depends on the army's other "
                                   "units, so the engine can't check them. The list can still be played.");
            for (const BuilderProblem& p : unverified) {
                ImGui::Bullet();
                ImGui::TextWrapped("%s", ((p.unit ? unit_label(b, side, *p.unit) + ": " : std::string()) +
                                          plain_first(p.text)).c_str());
            }
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    }

    // M140 (D-142): what of the list the engine doesn't play yet (the rules without a record, D-148).
    {
        const CoverageView c = b.coverage(side);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("%s", c.line.c_str());
        ImGui::PopTextWrapPos();
        if (app::theme::begin_item_tooltip()) {
            ImGui::PushTextWrapPos(em * 34.0f);
            ImGui::TextUnformatted("What the engine doesn't play yet. Refused weapons can't be taken; the "
                                   "rules below have no record yet, so a battle with army rules on lists them in its "
                                   "pre-game notice and on the datasheets but doesn't apply them.");
            if (c.army_rules_off) {  // M182a (D-201)
                ImGui::TextUnformatted("The \"Army rules\" box is off, so this battle applies none of the army "
                                       "rules, whether or not they have a record.");
            }
            ImGui::Text("%d rules applied (by the engine or a record) with army rules on.", c.applied);
            const auto section = [](const char* title, const std::vector<std::string>& items) {
                if (items.empty()) return;
                ImGui::SeparatorText(title);
                std::string all;
                for (const std::string& x : items) all += (all.empty() ? "" : ", ") + x;
                ImGui::TextUnformatted(all.c_str());
            };
            section("Weapons refused", c.refused_weapons);
            section("Army rules not applied", c.army_rules);
            section("Abilities not applied", c.abilities);
            section("Detachment rules not applied", c.detachment_rules);
            section("Enhancements (points count, effects not applied)", c.enhancements);
            section("Stratagems not applied", c.stratagems);
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    }

    draw_import_report(b, side);  // M141 (D-143)

    // Load, Import, Save, Reset.
    const std::vector<ArmyFile> files = b.army_files(side);
    ImGui::SetNextItemWidth(em * 7.0f);
    if (ImGui::BeginCombo("##load", "Load...", ImGuiComboFlags_HeightLarge)) {
        for (const ArmyFile& f : files) {
            const std::string label = std::string(f.stock ? "Stock: " : "") + f.name + "  (" +
                                      std::filesystem::path(f.path).filename().string() + ")";
            if (ImGui::Selectable(label.c_str(), b.source(side) == f.path)) {
                const auto refused = b.load(side, f.path);
                message_ = refused ? plain_first(*refused) : "Loaded " + f.path + " for " + side_name(side) + ".";
            }
            app::theme::item_tooltip("%s", f.path.c_str());
        }
        if (files.empty()) ImGui::TextDisabled("No %s lists", b.faction(side).name.c_str());
        ImGui::EndCombo();
    }
    app::theme::item_tooltip("Load a %s list: the stock lists in data/armies and yours in armies/.",
                          b.faction(side).name.c_str());
    ImGui::SameLine();
    draw_import(b, side);
    ImGui::SameLine();
    const auto save = [&] {
        const auto refused = b.save_user(side);
        message_ = refused ? plain_first(*refused) : std::string("Saved ") + side_name(side) + "'s list to " +
                                                         b.user_army_path(side).generic_string() + ".";
    };
    if (ImGui::Button("Save")) {
        if (b.save_user_replaces(side)) {
            ImGui::OpenPopup("Replace the saved list?");  // D-183: another list of the same name
        } else {
            save();
        }
    }
    app::theme::item_tooltip("Save this list to %s (named after the army; the stock lists are never overwritten).",
                          b.user_army_path(side).generic_string().c_str());
    if (ImGui::BeginPopupModal("Replace the saved list?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Another list named \"%s\" is already saved (%s).", b.list(side).name.c_str(),
                    b.user_army_path(side).filename().string().c_str());
        ImGui::TextUnformatted("Replace it? To keep both, cancel and rename this army.");
        ImGui::Spacing();
        if (ImGui::Button("Replace")) {
            save();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    const bool has_stock = !b.faction(side).default_army.empty();  // M140 (D-142): a catalogue faction has none
    if (ImGui::Button(has_stock ? "Reset to stock" : "New list")) b.reset_to_stock(side);
    if (has_stock) {
        app::theme::item_tooltip("Go back to the %s stock list (no roster: Muster it to edit detachments and the Warlord).",
                              b.faction(side).name.c_str());
    } else {
        app::theme::item_tooltip("Start again from an empty %s roster.", b.faction(side).name.c_str());
    }
}

// M141 (D-143): Import: a roster exported by New Recruit or BattleScribe, from rosters/ under the data folder or a typed
// path. The imported list replaces the side's (its faction and the battle size the export's).
void ArmyBuilderScreen::draw_import(ArmyBuilder& b, Side side) {
    const float em = ImGui::GetFontSize();
    const std::size_t si = core::side_index(side);
    const auto run = [&](const std::string& path) {
        const auto refused = b.import_roster(side, path);
        if (refused) {
            message_ = plain_first(*refused);
            return;
        }
        const std::optional<ImportReport>& r = b.import_report(side);
        const std::size_t missed = r ? r->unmatched.size() : 0;
        const std::size_t unverified = b.unverified(side).size();  // M144 (D-146)
        message_ = "Imported " + path + " for " + side_name(side) +
                   (missed == 0 ? std::string(": every entry matched.")
                                : ": " + std::to_string(missed) + (missed == 1 ? " entry" : " entries") +
                                      " not imported (hover the import line).") +
                   (unverified == 0 ? std::string()
                                    : " Legality unverified: " + std::to_string(unverified) +
                                          (unverified == 1 ? " limit" : " limits") + " (hover the amber line).");
    };
    ImGui::SetNextItemWidth(em * 7.0f);
    if (ImGui::BeginCombo("##import", "Import...", ImGuiComboFlags_HeightLarge)) {
        const std::vector<std::string> files = b.roster_files();
        for (const std::string& f : files) {
            if (ImGui::Selectable(std::filesystem::path(f).filename().string().c_str())) run(f);
            app::theme::item_tooltip("%s", f.c_str());
        }
        if (files.empty()) ImGui::TextDisabled("No exports in %s", (b.data_root() / "rosters").generic_string().c_str());
        ImGui::Separator();
        ImGui::SetNextItemWidth(em * 18.0f);
        ImGui::InputTextWithHint("##import_path", "Path to a .rosz, .ros or .json", import_path_[si].data(),
                                 import_path_[si].size());
        ImGui::SameLine();
        if (ImGui::Button("Import") && import_path_[si][0] != '\0') {
            run(import_path_[si].data());
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndCombo();
    }
    app::theme::item_tooltip("Import a roster exported by New Recruit or BattleScribe (.rosz, .ros, or New Recruit's JSON): "
                          "the files in rosters/ under the data folder, or a path. Units, loadouts, detachments, the "
                          "disposition, the Warlord and enhancements are matched by their BSData ids; attachments, "
                          "reserves and transports are set here afterwards.");
}

// M141 (D-143): what the side's last import couldn't place, and the export's points against the list's: one line, the
// entries in its tooltip.
void ArmyBuilderScreen::draw_import_report(ArmyBuilder& b, Side side) {
    const std::optional<ImportReport>& r = b.import_report(side);
    if (!r) return;
    const float em = ImGui::GetFontSize();
    const bool points_differ = r->export_points && *r->export_points != b.points(side);
    std::string line = "Imported " + std::filesystem::path(r->file).filename().string() + ": ";
    if (r->unmatched.empty()) {
        line += "every entry matched";
    } else {
        line += std::to_string(r->unmatched.size()) + (r->unmatched.size() == 1 ? " entry" : " entries") +
                " not imported";
    }
    if (points_differ) line += ", points differ";
    line += r->unmatched.empty() && !points_differ ? "." : " (hover).";
    if (r->unmatched.empty() && !points_differ) {
        ImGui::TextDisabled("%s", line.c_str());
    } else {
        ImGui::TextColored(kErrorColour, "%s", line.c_str());
    }
    if (app::theme::begin_item_tooltip(40.0f)) {
        ImGui::PushTextWrapPos(em * 40.0f);
        ImGui::Text("%s (%s), matched by BSData ids.", r->file.c_str(),
                    std::string(core::roster_format_name(r->format)).c_str());
        if (points_differ) {
            ImGui::Text("The export counts %d pts, the engine %d.", *r->export_points, b.points(side));
        }
        if (!r->unmatched.empty()) ImGui::SeparatorText("Not imported");
        for (const core::RosterUnmatched& u : r->unmatched) {
            ImGui::Bullet();
            ImGui::TextWrapped("%s: %s", u.entry.c_str(), plain_first(u.reason).c_str());
        }
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

void ArmyBuilderScreen::draw_editor(ArmyBuilder& b, BuilderRequest& out) {
    const float em = ImGui::GetFontSize();
    ImGui::TextColored(kTitleColour, "Unit editor");
    // Look A (D-190, part 4): the column is never empty while a list has a unit: with nothing selected, the selected
    // side's first unit (or the other side's) is shown.
    if (const std::optional<std::size_t> s = b.selected_unit(); !s || *s >= b.list(b.selected_side()).units.size()) {
        for (const Side first : {b.selected_side(), core::opponent(b.selected_side())}) {
            if (!b.list(first).units.empty()) {
                b.select(first, 0);
                break;
            }
        }
    }
    const std::optional<std::size_t> sel = b.selected_unit();
    const Side side = b.selected_side();
    if (!sel || *sel >= b.list(side).units.size()) {
        ImGui::Spacing();
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("Click Edit (or a unit's name) to change its models and wargear. Each model type has a "
                            "count within the datasheet's limits; each loadout has one option per wargear "
                            "slot. Options with a weapon the engine can't play yet are greyed out, and so are "
                            "model types with no playable loadout.");
        ImGui::PopTextWrapPos();
        return;
    }
    const std::size_t unit = *sel;
    const std::size_t si = core::side_index(side);
    swatch(side, unit, b.list(side).units.size());
    ImGui::TextColored(to_imvec(look_rgb(side)), "%s", unit_label(b, side, unit).c_str());
    ImGui::SameLine();
    const int models = b.models(side, unit);
    ImGui::TextDisabled("%s, %d model%s, %d pts", side_name(side), models, models == 1 ? "" : "s", b.unit_points(side, unit));
    if (const std::string ally = b.points_note(side, unit); !ally.empty()) {  // M182a (D-201): D-200's allied price
        app::theme::item_tooltip("It %s.", ally.c_str());
    }
    if (ImGui::Button("Datasheet")) out.datasheet = std::pair{side, unit};
    app::theme::item_tooltip("The unit's datasheet: profiles, weapons, abilities and keywords.");
    // No Close button: the column always shows a unit while a list has one (D-190, part 4), so closing would only
    // reselect the first unit.
    const std::vector<std::string> own = of_unit(problems_[si], unit);
    ImGui::PushTextWrapPos(0.0f);
    for (const std::string& p : own) {
        ImGui::Bullet();
        ImGui::TextColored(kErrorColour, "%s", plain_first(p).c_str());
    }
    ImGui::PopTextWrapPos();

    // M107 (D-109): a leader or support unit's bodyguard (19.01, the Muster Armies step).
    const std::vector<AttachOptionView> attach = b.attach_options(side, unit);
    if (!attach.empty()) {
        std::string preview = "Not attached";
        for (const AttachOptionView& o : attach) {
            if (o.chosen) preview = o.label;
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Attached to");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(em * 14.0f);
        if (ImGui::BeginCombo("##attach", preview.c_str())) {
            for (const AttachOptionView& o : attach) {
                ImGui::BeginDisabled(o.refusal.has_value());
                if (ImGui::Selectable(o.label.c_str(), o.chosen)) note(b.set_attachment(side, unit, o.bodyguard));
                ImGui::EndDisabled();
                if (o.refusal) app::theme::item_tooltip("%s", plain_first(*o.refusal).c_str());
            }
            ImGui::EndCombo();
        }
        app::theme::item_tooltip("Leader / Support: before the battle this unit can lead one of the units "
                              "its datasheet lists, forming one attached unit with it. Each bodyguard unit can "
                              "have one leader and one support unit.");
    }

    draw_enhancement(b, side, unit);  // M140 (D-142): 25.04
    draw_mark(b, side, unit);         // M162 (D-168): the Marks of Chaos
    draw_selections(b, side, unit);   // M168 (D-174): a detachment rule's muster selection

    // M111 (D-113): 18.01: the TRANSPORT the unit starts embarked within (only with a TRANSPORT in the list).
    const std::vector<AttachOptionView> embark = b.embark_options(side, unit);
    if (!embark.empty()) {
        std::string preview = "Not embarked";
        for (const AttachOptionView& o : embark) {
            if (o.chosen) preview = o.label;
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Embarked in");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(em * 14.0f);
        if (ImGui::BeginCombo("##embark", preview.c_str())) {
            for (const AttachOptionView& o : embark) {
                ImGui::BeginDisabled(o.refusal.has_value());
                if (ImGui::Selectable(o.label.c_str(), o.chosen)) note(b.set_embarked_in(side, unit, o.bodyguard));
                ImGui::EndDisabled();
                if (o.refusal) app::theme::item_tooltip("%s", plain_first(*o.refusal).c_str());
            }
            ImGui::EndCombo();
        }
        app::theme::item_tooltip("Transports: the unit starts the battle embarked within this TRANSPORT, not on the "
                              "battlefield; it disembarks in its Movement phase. Its models must be eligible and fit the "
                              "transport capacity left.");
    }

    // M110 (D-112): 20.01: placed in strategic reserves in the Declare Battle Formations step (an attached unit goes with
    // its bodyguard).
    {
        const bool attached = b.list(side).units[unit].attached_to.has_value();
        bool reserves = b.in_reserves(side, unit);
        ImGui::BeginDisabled(attached);
        if (ImGui::Checkbox("Strategic reserves", &reserves)) note(b.set_reserves(side, unit, reserves));
        ImGui::EndDisabled();
        app::theme::item_tooltip("%s", attached ? "An attached unit goes into strategic reserves with its bodyguard unit: "
                                               "mark the bodyguard."
                                             : "Strategic reserves: not set up during deployment; it arrives by "
                                               "an ingress move from battle round 2 (wholly within 6\" of a battlefield "
                                               "edge, more than 8\" from the enemy; Deep Strike anywhere more than 8\" "
                                               "away), or is destroyed at the end of battle round 3. At most 50% of the "
                                               "points limit in reserves.");
    }

    const std::optional<core::Datasheet> sheet = b.datasheet(side, unit);
    if (sheet) {
        ImGui::SeparatorText(("Models: " + std::to_string(b.models(side, unit)) + " (unit size " +
                              std::to_string(sheet->min_models) + "-" + std::to_string(sheet->max_models) + ")")
                                 .c_str());
    }
    ImGui::BeginChild("##editor_body", ImVec2(0.0f, 0.0f));
    const std::vector<GroupView> groups = b.groups(side, unit);
    const std::vector<ModelTypeView> types = b.model_types(side, unit);
    for (std::size_t t = 0; t < types.size(); ++t) {
        const ModelTypeView& tv = types[t];
        ImGui::PushID(static_cast<int>(t));
        int type_groups = 0;
        for (const GroupView& g : groups) type_groups += g.type == tv.name ? 1 : 0;
        if (tv.unavailable && tv.count == 0) {
            ImGui::TextDisabled("%s  (unavailable)", tv.name.c_str());
            app::theme::item_tooltip("%s", plain_first(*tv.unavailable).c_str());
            ImGui::PopID();
            continue;
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(tv.name.c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("%d of %d-%d", tv.count, tv.min, tv.max);
        app::theme::item_tooltip("Models of this type in the unit, and the datasheet's range.");
        if (tv.count == 0) {
            ImGui::SameLine();
            if (ImGui::SmallButton("+ Add")) note(b.add_model_type(side, unit, tv.name));
            app::theme::item_tooltip("Add a '%s' model with its default wargear.", tv.name.c_str());
        }
        for (std::size_t gi = 0; gi < groups.size(); ++gi) {
            if (groups[gi].type == tv.name) draw_group(b, side, unit, gi, groups[gi], tv, type_groups);
        }
        ImGui::Spacing();
        ImGui::PopID();
    }
    (void)em;
    ImGui::EndChild();
}

void ArmyBuilderScreen::draw_group(ArmyBuilder& b, Side side, std::size_t unit, std::size_t group, const GroupView& g,
                                   const ModelTypeView& type, int type_groups) {
    const float em = ImGui::GetFontSize();
    ImGui::PushID(static_cast<int>(group) + 1000);
    ImGui::Indent(em * 1.0f);
    // The count stepper (02.06: within the type's range and the unit's maximum).
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("x");
    ImGui::SameLine();
    if (ImGui::ArrowButton("##less", ImGuiDir_Left)) note(b.set_count(side, unit, group, g.count - 1));
    ImGui::SameLine();
    ImGui::Text("%2d", g.count);
    ImGui::SameLine();
    if (ImGui::ArrowButton("##more", ImGuiDir_Right)) note(b.set_count(side, unit, group, g.count + 1));
    if (type.has_options && type.max > 1) {
        ImGui::SameLine();
        ImGui::BeginDisabled(g.count < 2);
        if (ImGui::SmallButton("+ another loadout")) note(b.split_group(side, unit, group));
        ImGui::EndDisabled();
        app::theme::item_tooltip("Give some of these models different wargear: one model moves to a new loadout of its "
                              "own (raise its count with the arrows).");
    }
    if (type_groups > 1) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Merge")) note(b.merge_group(side, unit, group));
        app::theme::item_tooltip("These models join the other '%s' loadout.", g.type.c_str());
    }
    if (type_groups > 1 || type.count - g.count >= type.min) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Remove")) note(b.remove_group(side, unit, group));
        app::theme::item_tooltip("Remove these models from the unit.");
    }
    if (!g.fits) {
        ImGui::TextColored(kErrorColour, "These weapons don't fit the datasheet's options.");
    }
    if (g.slots.empty()) {
        std::string weapons;
        for (const std::string& w : g.weapons) weapons += (weapons.empty() ? "" : ", ") + w;
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("%s", weapons.c_str());
        ImGui::PopTextWrapPos();
    }
    for (std::size_t s = 0; s < g.slots.size(); ++s) {
        const SlotView& slot = g.slots[s];
        ImGui::PushID(static_cast<int>(s));
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(slot.name.c_str());
        // The combo beside its slot's name, or under it when the name is too long for the label column.
        const float label_w = em * 10.0f;
        const bool indented = ImGui::GetItemRectSize().x + ImGui::GetStyle().ItemSpacing.x >= label_w - em * 1.0f;
        if (indented) {
            ImGui::Indent(em * 1.0f);
        } else {
            ImGui::SameLine(label_w);
        }
        ImGui::SetNextItemWidth(-FLT_MIN);
        const std::string preview = slot.chosen ? option_label(slot.options[*slot.chosen]) : std::string("(doesn't fit)");
        if (open_slot_ && b.selected_unit() == unit && open_slot_->first == group && open_slot_->second == s) {
            ImGui::OpenPopup(ImHashStr("##ComboPopup", 0, ImGui::GetID("##slot")));  // --open-slot (screenshots)
            open_slot_.reset();
        }
        if (ImGui::BeginCombo("##slot", preview.c_str(), ImGuiComboFlags_HeightLarge)) {
            for (std::size_t o = 0; o < slot.options.size(); ++o) {
                const OptionView& ov = slot.options[o];
                ImGui::BeginDisabled(ov.refusal.has_value());
                if (ImGui::Selectable(option_label(ov).c_str(), slot.chosen == o)) {
                    note(b.set_option(side, unit, group, s, o));
                }
                ImGui::EndDisabled();
                if (ov.refusal) app::theme::item_tooltip("%s", plain_first(*ov.refusal).c_str());
            }
            ImGui::EndCombo();
        }
        if (indented) ImGui::Unindent(em * 1.0f);
        ImGui::PopID();
    }
    ImGui::Unindent(em * 1.0f);
    ImGui::PopID();
}

void ArmyBuilderScreen::draw_battle_options(ArmyBuilder& b, AppSettings& s, BuilderRequest& out) {
    const float em = ImGui::GetFontSize();
    const float gap = em * 2.0f;
    ImGui::Separator();
    draw_mission_options(b);  // M133 (D-135)
    // Row 1: battle size, first turn, deployment, bot level.
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Battle size:");  // M116 (D-118): 25.03
    for (const core::BattleSize size : {core::BattleSize::Incursion, core::BattleSize::StrikeForce}) {
        ImGui::SameLine();
        const std::string label = std::string(core::battle_size_name(size)) + " (" +
                                  std::to_string(core::battle_size_points(size)) + ")";
        if (ImGui::RadioButton(label.c_str(), b.battle_size() == size)) b.set_battle_size(size);
    }
    app::theme::item_tooltip("Both armies are built for one battle size: its points total and its unit limit (2 at "
                          "Incursion, 3 at Strike Force; double for BATTLELINE and DEDICATED TRANSPORT, 1 for an EPIC HERO), Detachment Points "
                          "(2, 3) and enhancements (2, 4). A side still on its stock list takes the stock list for the "
                          "size.");
    ImGui::SameLine(0.0f, gap);
    // M133 (D-135): on the mission pack a roll-off decides the first turn and the armies are set up by hand (D-128).
    ImGui::BeginDisabled(b.mission_pack().has_value());
    ImGui::TextUnformatted("First turn:");
    for (const Side side : {Side::A, Side::B}) {
        ImGui::SameLine();
        if (ImGui::RadioButton(side_name(side), b.first_turn() == side)) b.set_first_turn(side);
    }
    ImGui::SameLine(0.0f, gap);
    ImGui::TextUnformatted("Deployment:");
    ImGui::SameLine();
    if (ImGui::RadioButton("Auto-place", b.deployment() == core::DeploymentMode::Auto)) {
        b.set_deployment(core::DeploymentMode::Auto);
    }
    app::theme::item_tooltip("Every unit starts where the auto-layout puts it: in list order, across its zone.");
    ImGui::SameLine();
    if (ImGui::RadioButton("Place by hand", b.deployment() == core::DeploymentMode::Hand)) {
        b.set_deployment(core::DeploymentMode::Hand);
    }
    // M76 (D-082 part 2): placing by hand is the board's placement editor now.
    app::theme::item_tooltip("The sides take turns setting up one unit at a time, the side taking the second turn first; "
                          "once one side is done, the other sets up the rest. Drag each unit into place in "
                          "your deployment zone, or auto-place it.");
    ImGui::EndDisabled();

    // Row 2: how it is played, then Back and Start.
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Play:");
    const std::pair<GameMode, const char*> modes[] = {
        {GameMode::Hotseat, "Hotseat"}, {GameMode::VsBot, "Vs bot"}, {GameMode::BotVsBot, "Bot vs bot"}};
    for (const auto& [mode, label] : modes) {
        ImGui::SameLine();
        if (ImGui::RadioButton(label, b.play_mode() == mode)) b.set_play_mode(mode);
    }
    ImGui::SameLine(0.0f, gap);
    ImGui::BeginDisabled(b.play_mode() != GameMode::VsBot);
    ImGui::TextUnformatted("You play:");
    for (const Side side : {Side::A, Side::B}) {
        ImGui::SameLine();
        const std::string label = std::string(side_name(side)) + "##you";
        if (ImGui::RadioButton(label.c_str(), s.human_side == side)) s.human_side = side;
    }
    ImGui::EndDisabled();

    // M145 (D-147): the battle carries each side's rules inventory, for the pre-game notice and the datasheet labels.
    ImGui::SameLine(0.0f, gap);
    bool army_rules = b.army_rules();
    if (ImGui::Checkbox("Army rules", &army_rules)) b.set_army_rules(army_rules);
    app::theme::item_tooltip("On: the battle lists each side's army rules, detachment rules, enhancements, datasheet and "
                          "wargear abilities and stratagems, and applies those that have a record: the pre-game "
                          "notice says which are applied. Off: only the core rules are played, and nothing is listed.");

    const std::optional<std::string> problem = b.start_problem();
    const float start_w = em * 8.0f;
    const float back_w = em * 5.0f;
    ImGui::SameLine(std::max(ImGui::GetCursorPosX() + gap,
                             ImGui::GetWindowContentRegionMax().x - start_w - back_w - ImGui::GetStyle().ItemSpacing.x));
    if (ImGui::Button("Back", ImVec2(back_w, 0.0f))) out.kind = BuilderRequest::Kind::Back;
    app::theme::item_tooltip("Back to the start screen (this setup is kept).");
    ImGui::SameLine();
    ImGui::BeginDisabled(problem.has_value());
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.2f, 0.45f, 0.25f, 1.0f));
    if (ImGui::Button("Start", ImVec2(start_w, 0.0f))) out.kind = BuilderRequest::Kind::Start;
    ImGui::PopStyleColor();
    ImGui::EndDisabled();
    if (problem) {
        app::theme::item_tooltip("%s", problem->c_str());
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(kErrorColour, "Can't start yet. %s", problem->c_str());
        ImGui::PopTextWrapPos();
    } else {
        ImGui::TextColored(kOkColour, "Both armies are ready.");
    }
}

// M133 (D-135): the battle's mission: the objective mission (D-084, as before) or the mission pack: each side's force
// disposition (the Tournament Companion's step 1), its primary mission from the matrix (step 2) and one of the matchup's
// three layouts (step 3).
void ArmyBuilderScreen::draw_mission_options(ArmyBuilder& b) {
    const float em = ImGui::GetFontSize();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Mission:");
    ImGui::SameLine();
    if (ImGui::RadioButton(b.mission() != nullptr ? "Objective mission" : "Points destroyed", !b.mission_pack())) {
        note(b.set_mission_pack(std::nullopt));
    }
    app::theme::item_tooltip("%s", b.mission() != nullptr
                                    ? "The house objective mission: VP for objectives and kills, then points destroyed"
                                      ", on the 44\" x 60\" battlefield with 12\" zones."
                                    : "Decided on points destroyed.");
    ImGui::SameLine();
    ImGui::BeginDisabled(!b.pack_available());
    if (ImGui::RadioButton("Mission pack", b.mission_pack().has_value())) note(b.use_mission_pack());
    ImGui::EndDisabled();
    app::theme::item_tooltip("The mission pack: each side picks a force disposition, which gives its primary "
                          "mission against the other's; one of the matchup's three layouts; secondary missions; the "
                          "most VP after five battle rounds wins.");
    if (!b.mission_pack()) return;
    const core::MissionPackChoice pack = *b.mission_pack();
    for (const Side side : {Side::A, Side::B}) {
        ImGui::SameLine(0.0f, em * 1.2f);
        ImGui::TextColored(to_imvec(look_rgb(side)), "%s:", side_name(side));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(em * 9.0f);
        ImGui::PushID(static_cast<int>(core::side_index(side)));
        const core::ForceDisposition own = pack.dispositions[core::side_index(side)];
        if (ImGui::BeginCombo("##disposition", std::string(core::force_disposition_title(own)).c_str())) {
            for (const core::ForceDisposition d : core::kForceDispositions) {
                // M140 (D-142): a roster records its disposition (the Companion's step 1), and the pack follows it.
                if (ImGui::Selectable(std::string(core::force_disposition_title(d)).c_str(), d == own)) {
                    note(b.has_roster(side) ? b.set_roster_disposition(side, d) : b.set_disposition(side, d));
                }
            }
            ImGui::EndCombo();
        }
        ImGui::PopID();
        app::theme::item_tooltip("%s's force disposition. Its primary mission: %s.", side_name(side),
                              b.pack_primary(side).c_str());
    }
    ImGui::SameLine(0.0f, em * 1.2f);
    ImGui::TextUnformatted("Layout:");
    ImGui::SameLine();
    const std::vector<LayoutOption> layouts = b.pack_layouts();
    const std::optional<std::size_t> chosen = b.pack_layout_index();
    // "Take and Hold Mirror: Layout 1" shows as "Layout 1": the matchup is the two dispositions'.
    const auto short_name = [](const std::string& name) {
        const std::size_t colon = name.rfind(": ");
        return colon == std::string::npos ? name : name.substr(colon + 2);
    };
    ImGui::SetNextItemWidth(em * 7.0f);
    if (ImGui::BeginCombo("##layout", chosen ? short_name(layouts[*chosen].name).c_str() : pack.layout.c_str())) {
        for (std::size_t i = 0; i < layouts.size(); ++i) {
            if (ImGui::Selectable(short_name(layouts[i].name).c_str(), chosen == i)) note(b.set_pack_layout(i));
            app::theme::item_tooltip("%s", layouts[i].name.c_str());
        }
        ImGui::EndCombo();
    }
    app::theme::item_tooltip("%s (%s): the matchup's layouts in the matrix give the battlefield, deployment zones, "
                          "objectives and terrain.",
                          chosen ? layouts[*chosen].name.c_str() : "", pack.layout.c_str());
    ImGui::SameLine(0.0f, em * 1.2f);
    ImGui::TextDisabled("Primaries: %s (A), %s (B)", b.pack_primary(Side::A).c_str(), b.pack_primary(Side::B).c_str());
}

// ---- M140 (D-142): every faction, the roster, the add-unit list, the enhancement ----

void ArmyBuilderScreen::open_add(Side side, std::string search) {
    open_add_ = side;
    std::snprintf(search_[core::side_index(side)].data(), search_[core::side_index(side)].size(), "%s", search.c_str());
}

void ArmyBuilderScreen::draw_faction_combo(ArmyBuilder& b, Side side) {
    const float em = ImGui::GetFontSize();
    const core::ArmyList& list = b.list(side);
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (!ImGui::BeginCombo("##faction", b.faction(side).name.c_str(), ImGuiComboFlags_HeightLargest)) return;
    std::string alliance = "-";
    for (const FactionChoice& f : b.faction_choices()) {
        if (f.alliance != alliance) {
            alliance = f.alliance;
            ImGui::SeparatorText(alliance.empty() ? "Other" : alliance.c_str());
        }
        if (f.chapter) ImGui::Indent(em * 1.2f);
        const bool other = b.list(core::opponent(side)).faction == f.id;
        if (ImGui::Selectable(f.name.c_str(), f.id == list.faction)) note(b.set_faction(side, f.id));
        if (app::theme::begin_item_tooltip()) {
            ImGui::Text("%d datasheets, %d detachments%s.", f.datasheets, f.detachments,
                        f.stock ? "; stock lists" : "; starts on an empty roster");
            if (other) {
                ImGui::Text("%s plays %s: picking it swaps the two armies (a custom battle needs two different "
                            "factions).",
                            side_name(core::opponent(side)), f.name.c_str());
            }
            ImGui::EndTooltip();
        }
        if (f.chapter) ImGui::Unindent(em * 1.2f);
    }
    ImGui::EndCombo();
}

void ArmyBuilderScreen::draw_roster(ArmyBuilder& b, Side side) {
    const float em = ImGui::GetFontSize();
    const float label_w = em * 4.2f;
    const RosterView r = b.roster_view(side);
    ImGui::SeparatorText("Roster");
    if (!r.format2) {
        if (ImGui::SmallButton("Muster as a roster")) note(b.start_roster(side));
        app::theme::item_tooltip("Make it an army roster: an army faction, detachments, a Warlord and "
                              "enhancements, checked against the faction's catalogue. An unedited stock list takes its "
                              "stock roster.");
        ImGui::SameLine();
        ImGui::TextDisabled("Format 1: no detachments");
        return;
    }
    // Army faction (25.02) and the detachments (25.04) with their DP (25.03).
    if (r.army_factions.size() > 1) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Army kw");
        ImGui::SameLine(label_w);
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::BeginCombo("##army_faction", r.army_faction.empty() ? "(none)" : r.army_faction.c_str())) {
            for (const std::string& k : r.army_factions) {
                if (ImGui::Selectable(k.c_str(), k == r.army_faction)) {
                    note(b.set_army_faction(side, k));
                    if (message_.empty()) message_ = b.take_notice();  // a disposition changed with it
                }
            }
            ImGui::EndCombo();
        }
        app::theme::item_tooltip("The faction keyword noted as the army faction.");
    }
    std::string chosen;
    for (const DetachmentView& d : r.detachments) {
        if (d.chosen) chosen += (chosen.empty() ? "" : ", ") + d.name;
    }
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Detachm.");
    ImGui::SameLine(label_w);
    char dp[32];
    if (r.dp > r.dp_limit && !r.dp_over) {
        std::snprintf(dp, sizeof(dp), "%d DP alone", r.dp);  // 25.03: a 3DP detachment, an Incursion army's only one
    } else {
        std::snprintf(dp, sizeof(dp), "%d / %d DP", r.dp, r.dp_limit);
    }
    const float dp_w = ImGui::CalcTextSize(dp).x + ImGui::GetStyle().ItemSpacing.x;
    ImGui::SetNextItemWidth(-dp_w);
    if (open_detachments_ == side) {
        ImGui::OpenPopup(ImHashStr("##ComboPopup", 0, ImGui::GetID("##detachments")));  // --open-detachments
        open_detachments_.reset();
    }
    if (chosen.empty()) chosen = r.muster_rule.empty() ? "(none chosen)" : "(none: " + r.muster_rule + ")";  // D-146
    if (ImGui::BeginCombo("##detachments", chosen.c_str(),
                          ImGuiComboFlags_HeightLargest)) {
        for (const DetachmentView& d : r.detachments) {
            bool on = d.chosen;
            std::string dispositions;
            for (const core::ForceDisposition f : d.dispositions) {
                dispositions += (dispositions.empty() ? "" : ", ") + std::string(core::force_disposition_title(f));
            }
            const std::string label = d.name + "  (" + std::to_string(d.dp) + " DP" + (d.three_dp ? ", 3DP" : "") + ")";
            if (ImGui::Checkbox(label.c_str(), &on)) {
                note(b.set_detachment(side, d.name, on));
                if (message_.empty()) message_ = b.take_notice();  // a disposition changed with it
            }
            if (app::theme::begin_item_tooltip()) {
                ImGui::PushTextWrapPos(em * 30.0f);
                ImGui::Text("%s: %d DP. Force dispositions: %s. %d enhancements.", d.name.c_str(), d.dp,
                            dispositions.empty() ? "none" : dispositions.c_str(), d.enhancements);
                // Each rule and stratagem with whether a battle with army rules on applies it (the rules inventory).
                const auto statuses = [](const char* title, const std::vector<RuleStatusView>& items) {
                    if (items.empty()) return;
                    std::string applied;
                    std::string waiting;
                    for (const RuleStatusView& x : items) {
                        std::string& to = x.applied ? applied : waiting;
                        to += (to.empty() ? "" : ", ") + x.name;
                    }
                    if (!applied.empty()) ImGui::Text("%s applied: %s", title, applied.c_str());
                    if (!waiting.empty()) ImGui::TextDisabled("%s not applied yet: %s", title, waiting.c_str());
                };
                statuses("Rules", d.rules);
                statuses("Stratagems", d.stratagems);
                if (!b.army_rules()) {  // M182a (D-201)
                    ImGui::TextDisabled("Army rules are off for this battle, so none of these is played.");
                }
                if (d.three_dp) ImGui::TextDisabled("A 3DP detachment can be an Incursion army's only detachment.");
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
            }
        }
        ImGui::EndCombo();
    }
    app::theme::item_tooltip("The detachments, from the faction's; their DP within the battle size's (2 at "
                          "Incursion, 3 at Strike Force; a 3DP detachment alone at Incursion).");
    ImGui::SameLine();
    if (r.dp_over) {
        ImGui::TextColored(kErrorColour, "%s", dp);
    } else {
        ImGui::TextUnformatted(dp);
    }
    // The force disposition (the Companion's step 1) and the Warlord (25.04).
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Dispos.");
    ImGui::SameLine(label_w);
    ImGui::SetNextItemWidth(em * 8.5f);
    const std::string disposition =
        r.disposition ? std::string(core::force_disposition_title(*r.disposition)) : std::string("(none)");
    if (ImGui::BeginCombo("##roster_disposition", disposition.c_str())) {
        if (ImGui::Selectable("(none)", !r.disposition)) note(b.set_roster_disposition(side, std::nullopt));
        for (const core::ForceDisposition d : core::kForceDispositions) {
            const bool given = std::find(r.dispositions_given.begin(), r.dispositions_given.end(), d) !=
                               r.dispositions_given.end();
            ImGui::BeginDisabled(!given);
            if (ImGui::Selectable(std::string(core::force_disposition_title(d)).c_str(), r.disposition == d)) {
                note(b.set_roster_disposition(side, d));
            }
            ImGui::EndDisabled();
            if (!given && r.muster_rule.empty()) {
                app::theme::item_tooltip("None of the chosen detachments gives it (the Companion's step 1).");
            } else if (!given) {
                app::theme::item_tooltip("%s gives the army its force disposition.", r.muster_rule.c_str());
            }
        }
        ImGui::EndCombo();
    }
    app::theme::item_tooltip("The force disposition the roster records (the Tournament Companion's step 1): one the "
                          "detachments give. On the mission pack it is this side's.");
    ImGui::SameLine();
    ImGui::TextUnformatted("Warlord");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::BeginCombo("##warlord", r.warlord.empty() ? "(none)" : r.warlord.c_str(), ImGuiComboFlags_HeightLarge)) {
        for (const WarlordOptionView& o : b.warlord_options(side)) {
            ImGui::PushID(o.label.c_str());
            ImGui::BeginDisabled(o.refusal.has_value());
            if (ImGui::Selectable(o.label.c_str(), o.chosen)) note(b.set_warlord(side, o.unit, o.model));
            ImGui::EndDisabled();
            if (o.refusal) app::theme::item_tooltip("%s", plain_first(*o.refusal).c_str());
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    app::theme::item_tooltip("One CHARACTER model of a CHARACTER unit with the army faction keyword is your "
                          "Warlord (the WARLORD keyword in the game). Under Towering Example any ADEPTUS TITANICUS "
                          "model.");
    ImGui::TextDisabled("Enhancements: %d / %d", r.enhancements, r.enhancement_limit);
    app::theme::item_tooltip("Given in the unit editor: only CHARACTER units (Upgrades: any unit), no EPIC HERO, one per "
                          "unit, each once (an Upgrade up to three times; the second and third don't count).");
}

void ArmyBuilderScreen::draw_add_unit(ArmyBuilder& b, Side side) {
    const float em = ImGui::GetFontSize();
    const std::size_t si = core::side_index(side);
    if (ImGui::Button("Add unit...", ImVec2(-FLT_MIN, 0.0f)) || open_add_ == side) {
        ImGui::OpenPopup("##add_popup");
        open_add_.reset();
    }
    app::theme::item_tooltip("A datasheet of the faction: search it by name or keyword, filter it by a unit type. Its "
                          "points from its smallest unit, and its copies out of those allowed.");
    // Above the button (it sits low in the column), as wide as the column.
    const ImVec2 button = ImGui::GetItemRectMin();
    ImGui::SetNextWindowPos(button, ImGuiCond_Appearing, ImVec2(0.0f, 1.0f));
    ImGui::SetNextWindowSize(ImVec2(std::max(em * 28.0f, ImGui::GetItemRectSize().x), 0.0f), ImGuiCond_Appearing);
    if (!ImGui::BeginPopup("##add_popup")) return;
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(em * 12.0f);
    // Typing replaces the last search (its text selected as the popup opens).
    ImGui::InputTextWithHint("##search", "Search name or keyword", search_[si].data(), search_[si].size(),
                             ImGuiInputTextFlags_AutoSelectAll);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(em * 9.0f);
    if (ImGui::BeginCombo("##kw", filter_keyword_[si].empty() ? "Any type" : filter_keyword_[si].c_str())) {
        if (ImGui::Selectable("Any type", filter_keyword_[si].empty())) filter_keyword_[si].clear();
        for (const std::string& k : b.add_filter_keywords(side)) {
            if (ImGui::Selectable(k.c_str(), k == filter_keyword_[si])) filter_keyword_[si] = k;
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::Checkbox("Can add", &playable_only_[si]);
    app::theme::item_tooltip("Hide the datasheets that can't be added now (and why: hover a greyed one).");
    const std::vector<AddUnitView> all = b.add_list(side, AddUnitFilter{search_[si].data(), filter_keyword_[si], false});
    const auto addable = std::count_if(all.begin(), all.end(), [](const AddUnitView& v) { return !v.refusal; });
    ImGui::TextDisabled("%d of %d can be added; greyed ones say why", static_cast<int>(addable),
                        static_cast<int>(all.size()));
    // The list fits between the window's top and the button the popup opens above (a 768-pixel window would push
    // the search box off the screen with a fixed height).
    const ImGuiStyle& style = ImGui::GetStyle();
    const float header = ImGui::GetFrameHeightWithSpacing() + ImGui::GetTextLineHeightWithSpacing() +
                         style.WindowPadding.y * 2.0f + style.ItemSpacing.y + em;
    const float list_height = std::clamp(button.y - header, em * 8.0f, em * 26.0f);
    ImGui::BeginChild("##add_list", ImVec2(0.0f, list_height), ImGuiChildFlags_Borders);
    constexpr ImGuiTableFlags kAdd = ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit;
    if (ImGui::BeginTable("##add_table", 3, kAdd)) {
        ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("pts", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("copies", ImGuiTableColumnFlags_WidthFixed);
        for (std::size_t i = 0; i < all.size(); ++i) {
            const AddUnitView& v = all[i];
            if (playable_only_[si] && v.refusal) continue;
            ImGui::PushID(static_cast<int>(i));
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            const std::string label = (v.loads ? "" : "x ") + v.name;
            ImGui::BeginDisabled(v.refusal.has_value());
            if (ImGui::Selectable(label.c_str(), false, ImGuiSelectableFlags_SpanAllColumns)) {
                note(b.add_unit(side, v.unit_file));
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndDisabled();
            if (app::theme::begin_item_tooltip()) {
                ImGui::PushTextWrapPos(em * 30.0f);
                if (v.refusal) ImGui::TextColored(kErrorColour, "%s", plain_first(*v.refusal).c_str());
                if (!v.coverage.empty()) ImGui::TextDisabled("Engine coverage: %s.", v.coverage.c_str());
                if (!v.points_note.empty()) ImGui::TextDisabled("Points: %s.", v.points_note.c_str());  // M182a
                std::string kw;
                for (const std::string& k : v.keywords) kw += (kw.empty() ? "" : ", ") + k;
                ImGui::TextDisabled("%s", kw.c_str());
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
            }
            ImGui::TableNextColumn();
            if (v.points > 0) {
                ImGui::TextDisabled("%d pts%s", v.points, v.points_note.empty() ? "" : " (ally)");  // M182a (D-201)
                if (!v.points_note.empty()) app::theme::item_tooltip("%s.", v.points_note.c_str());
            } else {
                ImGui::TextDisabled("-");
            }
            ImGui::TableNextColumn();
            if (v.limit > 0) {
                ImGui::TextDisabled("%d/%d", v.copies, v.limit);
            } else {
                ImGui::TextDisabled(" ");
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (all.empty()) ImGui::TextDisabled("No datasheet matches.");
    ImGui::EndChild();
    ImGui::EndPopup();
}

void ArmyBuilderScreen::draw_enhancement(ArmyBuilder& b, Side side, std::size_t unit) {
    const float em = ImGui::GetFontSize();
    const std::vector<EnhancementOptionView> options = b.enhancement_options(side, unit);
    if (options.size() < 2 && !b.list(side).units[unit].enhancement) return;  // a format-1 list, or none offered
    std::string preview = "No enhancement";
    for (const EnhancementOptionView& o : options) {
        if (o.chosen) preview = o.label;
    }
    if (const auto& rec = b.list(side).units[unit].enhancement;
        rec && std::none_of(options.begin(), options.end(), [](const EnhancementOptionView& o) { return o.chosen; })) {
        preview = rec->name + " (not offered)";
    }
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Enhancement");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(em * 16.0f);
    if (ImGui::BeginCombo("##enhancement", preview.c_str(), ImGuiComboFlags_HeightLarge)) {
        for (const EnhancementOptionView& o : options) {
            ImGui::PushID(o.label.c_str());
            ImGui::BeginDisabled(o.refusal.has_value());
            if (ImGui::Selectable(o.label.c_str(), o.chosen)) note(b.set_enhancement(side, unit, o.record));
            ImGui::EndDisabled();
            if ((o.refusal || !o.text.empty()) && app::theme::begin_item_tooltip()) {
                ImGui::PushTextWrapPos(em * 30.0f);
                if (o.refusal) ImGui::TextColored(kErrorColour, "%s", plain_first(*o.refusal).c_str());
                if (!o.text.empty()) ImGui::TextDisabled("%s", o.text.c_str());
                if (o.record) {
                    ImGui::TextDisabled("%s", o.applied
                                                  ? "Its points count, and its effect is applied with army rules on."
                                                  : "Its points count; its effect is not applied yet.");
                }
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    app::theme::item_tooltip("An enhancement of a chosen detachment: its points are added to the unit's.");
}

void ArmyBuilderScreen::draw_selections(ArmyBuilder& b, Side side, std::size_t unit) {
    const float em = ImGui::GetFontSize();
    if (const std::optional<SelectionOptionView> s = b.split_option(side, unit)) {
        // M181b (D-199, LS1): the unit split in two in the Declare Battle Formations step.
        ImGui::PushID("split");
        bool chosen = s->chosen;
        ImGui::BeginDisabled(s->refusal.has_value());
        if (ImGui::Checkbox(("Split by " + s->rule).c_str(), &chosen)) note(b.set_split(side, unit, chosen));
        ImGui::EndDisabled();
        if (s->refusal && app::theme::begin_item_tooltip()) {
            ImGui::PushTextWrapPos(em * 30.0f);
            ImGui::TextColored(kErrorColour, "%s", plain_first(*s->refusal).c_str());
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        } else {
            // M182a (D-201): how it divides the unit.
            app::theme::item_tooltip("Split into two units in the Declare Battle Formations step%s%s, each with its own "
                                  "Starting Strength (its leaders stay with the first).",
                                  s->how.empty() ? "" : ": ", s->how.c_str());
        }
        ImGui::PopID();
    }
    for (const SelectionOptionView& o : b.selection_options(side, unit)) {
        ImGui::PushID(o.rule.c_str());
        bool chosen = o.chosen;
        ImGui::BeginDisabled(o.refusal.has_value());
        if (ImGui::Checkbox(("Selected by " + o.rule).c_str(), &chosen)) note(b.set_selected(side, unit, o.rule, chosen));
        ImGui::EndDisabled();
        if (o.refusal && app::theme::begin_item_tooltip()) {
            ImGui::PushTextWrapPos(em * 30.0f);
            ImGui::TextColored(kErrorColour, "%s", plain_first(*o.refusal).c_str());
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        } else {
            app::theme::item_tooltip("A detachment rule's selection when mustering, noted on the roster.");
        }
        ImGui::PopID();
    }
}

void ArmyBuilderScreen::draw_mark(ArmyBuilder& b, Side side, std::size_t unit) {
    const float em = ImGui::GetFontSize();
    const std::vector<MarkOptionView> options = b.mark_options(side, unit);
    if (options.empty()) return;  // no detachment's rule gives one, or the unit gains none
    std::string preview = "No mark";
    for (const MarkOptionView& o : options) {
        if (o.chosen) preview = o.label;
    }
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Mark");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(em * 16.0f);
    if (ImGui::BeginCombo("##mark", preview.c_str())) {
        for (const MarkOptionView& o : options) {
            ImGui::PushID(o.label.c_str());
            ImGui::BeginDisabled(o.refusal.has_value());
            if (ImGui::Selectable(o.label.c_str(), o.chosen)) note(b.set_mark(side, unit, o.mark));
            ImGui::EndDisabled();
            if (o.refusal && app::theme::begin_item_tooltip()) {
                ImGui::PushTextWrapPos(em * 30.0f);
                ImGui::TextColored(kErrorColour, "%s", plain_first(*o.refusal).c_str());
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    app::theme::item_tooltip("The Marks of Chaos: the keyword this unit gains, noted on the roster.");
}

}  // namespace wh40k::client
