// SPDX-License-Identifier: Apache-2.0
#include "app/ui_internal.h"

#include "app/ui_theme.h"
#include "app/ui_tutorial_scene.h"

#include <algorithm>
#include <cstdio>
#include <string>

namespace noise::app {
namespace {

using nlohmann::json;
constexpr const char* kTutorialPopup = "Tutorial";
constexpr float kTourWidth = 820.0f;
constexpr float kTourHeight = 650.0f;
constexpr float kMaxSceneHeight = 320.0f;
constexpr float kViewportMargin = 16.0f;
constexpr float kProgressHeight = 5.0f;
constexpr float kProgressGap = 3.0f;
constexpr float kHeadingScale = 1.35f;
constexpr double kMaxFrameSeconds = 0.1;

void tutorial_action(CommandTable& commands, const char* action) {
    commands.invoke("ui.tutorial", json{{"action", action}});
}

ScreenRect item_rect() {
    const ImVec2 min = ImGui::GetItemRectMin();
    const ImVec2 max = ImGui::GetItemRectMax();
    return {min.x, min.y, max.x - min.x, max.y - min.y};
}

void draw_chapter_picker(const Tutorial& tour, CommandTable& commands, TutorialControls& controls) {
    const auto chapters = tutorial_chapters();
    char preview[128];
    std::snprintf(preview, sizeof(preview), "%02zu / %02zu  -  %s",
                  tour.chapter() + 1, chapters.size(), chapters[tour.chapter()].title);
    ImGui::SetNextItemWidth(-1.0f);
    const bool opened = ImGui::BeginCombo("##tutorial_chapter", preview);
    controls.picker = item_rect();
    if (!opened) return;
    for (std::size_t i = 0; i < chapters.size(); ++i) {
        char label[128];
        std::snprintf(label, sizeof(label), "%02zu  %s", i + 1, chapters[i].title);
        if (ImGui::Selectable(label, i == tour.chapter())) {
            commands.invoke("ui.tutorial", json{{"action", "seek"}, {"chapter", i + 1}});
        }
        if (i == tour.chapter()) ImGui::SetItemDefaultFocus();
    }
    ImGui::EndCombo();
}

void draw_progress(const Tutorial& tour, const ui_theme::Palette& c) {
    const auto count = tutorial_chapters().size();
    const float width = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const float gap = std::min(kProgressGap, width / (2 * static_cast<float>(count)));
    const float segment = (width - gap * static_cast<float>(count - 1)) / static_cast<float>(count);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    for (std::size_t i = 0; i < count; ++i) {
        const float x = origin.x + static_cast<float>(i) * (segment + gap);
        const ImVec2 start(x, origin.y);
        const ImVec2 end(x + segment, origin.y + kProgressHeight);
        draw->AddRectFilled(start, end, ImGui::ColorConvertFloat4ToU32(c.border_strong), 2);
        const float filled = i < tour.chapter() ? 1.0f : i == tour.chapter()
            ? static_cast<float>(tour.progress()) : 0.0f;
        if (filled > 0) {
            draw->AddRectFilled(start, ImVec2(x + segment * filled, end.y),
                                ImGui::ColorConvertFloat4ToU32(c.accent), 2);
        }
    }
    ImGui::Dummy(ImVec2(width, kProgressHeight));
}

void draw_chapter_body(const Tutorial& tour, const ui_theme::Palette& c, io::Theme theme,
                       TutorialControls& controls) {
    const TutorialChapter& chapter = tutorial_chapters()[tour.chapter()];
    const float available = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const float width = tutorial_scene_width(available, kMaxSceneHeight);
    const float inset = (available - width) * 0.5f;
    if (inset > 0) ImGui::Indent(inset);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * kHeadingScale);
    ImGui::TextWrapped("%s", chapter.title);
    controls.heading = item_rect();
    ImGui::PopFont();
    ImGui::PushStyleColor(ImGuiCol_Text, c.accent_hover);
    ImGui::TextWrapped("%s", chapter.location);
    ImGui::PopStyleColor();
    ImGui::Spacing();
    const std::string tip = std::string("Tip: ") + chapter.tip;
    draw_tutorial_scene(chapter.scene, tour.progress(), theme, width);
    controls.scene = item_rect();
    ImGui::Spacing();
    ImGui::TextWrapped("%s", chapter.instruction);
    controls.instruction = item_rect();
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, c.text_secondary);
    ImGui::TextWrapped("%s", tip.c_str());
    ImGui::PopStyleColor();
    ImGui::PopTextWrapPos();
    if (inset > 0) ImGui::Unindent(inset);
}

void draw_controls(const Tutorial& tour, CommandTable& commands, const ui_theme::Palette& c,
                   TutorialControls& controls) {
    draw_progress(tour, c);
    const double duration = tutorial_chapters()[tour.chapter()].seconds;
    float elapsed = static_cast<float>(tour.elapsed());
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::SliderFloat("##tutorial_position", &elapsed, 0.0f,
                           static_cast<float>(duration), "%.1f s")) {
        commands.invoke("ui.tutorial", json{{"action", "scrub"},
                                             {"progress", static_cast<double>(elapsed) / duration}});
    }
    controls.scrub = item_rect();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Scrub this chapter (pauses playback)");
    const bool last = tour.chapter() + 1 == tutorial_chapters().size();
    const bool playing = tour.playback() == TutorialPlayback::tour;
    const bool demo = tour.playback() == TutorialPlayback::chapter;
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    const float width = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const float third = std::max(1.0f, (width - 2 * gap) / 3);
    ImGui::BeginDisabled(tour.chapter() == 0);
    if (ImGui::Button("Previous", ImVec2(third, 0))) tutorial_action(commands, "previous");
    controls.previous = item_rect();
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, c.accent_soft);
    ImGui::PushStyleColor(ImGuiCol_Border, c.accent);
    if (ImGui::Button(playing ? "Pause tour" : tour.at_end() ? "Play again" : "Play tour",
                      ImVec2(third, 0))) {
        tutorial_action(commands, playing ? "pause" : "play");
    }
    controls.play = item_rect();
    ImGui::PopStyleColor(2);
    ImGui::SameLine();
    if (ImGui::Button(last ? "Finish" : "Next", ImVec2(third, 0))) {
        tutorial_action(commands, last ? "close" : "next");
    }
    controls.next = item_rect();
    const float half = std::max(1.0f, (width - gap) / 2);
    if (ImGui::Button(demo ? "Pause demo" : "Replay step", ImVec2(half, 0))) {
        tutorial_action(commands, demo ? "pause" : "replay");
    }
    controls.replay = item_rect();
    ImGui::SameLine();
    if (ImGui::Button("Close tutorial", ImVec2(half, 0))) tutorial_action(commands, "close");
    controls.close = item_rect();
}

void draw_tutorial_content(AppState& state, CommandTable& commands) {
    const auto& c = ui_theme::palette(state.ui_theme);
    Tutorial& tour = state.tutorial;
    if (!ImGui::IsWindowAppearing()) {
        tour.advance(std::min(static_cast<double>(ImGui::GetIO().DeltaTime), kMaxFrameSeconds));
    }
    ImGui::PushStyleColor(ImGuiCol_Text, c.text_secondary);
    ImGui::TextWrapped("GUIDED TOUR  /  Illustrated examples, no live edits");
    ImGui::PopStyleColor();
    draw_chapter_picker(tour, commands, state.tutorial_controls);
    const float footer = 3 * ImGui::GetFrameHeight() + kProgressHeight +
                         5 * ImGui::GetStyle().ItemSpacing.y;
    static std::size_t last_chapter = tutorial_chapters().size();
    const bool new_chapter = last_chapter != tour.chapter() || ImGui::IsWindowAppearing();
    if (ImGui::BeginChild("##tutorial_body", ImVec2(0, -footer), ImGuiChildFlags_None)) {
        if (new_chapter) ImGui::SetScrollY(0.0f);
        draw_chapter_body(tour, c, state.ui_theme, state.tutorial_controls);
    }
    ImGui::EndChild();
    last_chapter = tour.chapter();
    draw_controls(tour, commands, c, state.tutorial_controls);
}

} // namespace

void draw_tutorial(AppState& state, CommandTable& commands) {
    if (!state.tutorial.is_open() && !ImGui::IsPopupOpen(kTutorialPopup)) return;
    if (state.tutorial.is_open() && !ImGui::IsPopupOpen(kTutorialPopup)) {
        ImGui::OpenPopup(kTutorialPopup);
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 size(std::max(1.0f, std::min(kTourWidth, viewport->WorkSize.x - 2 * kViewportMargin)),
                      std::max(1.0f, std::min(kTourHeight, viewport->WorkSize.y - 2 * kViewportMargin)));
    ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    ImGui::SetNextWindowPos({viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
                            viewport->WorkPos.y + viewport->WorkSize.y * 0.5f},
                           ImGuiCond_Always, {0.5f, 0.5f});
    const auto& c = ui_theme::palette(state.ui_theme);
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, c.modal_dim);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 12));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 6));
    bool keep_open = true;
    if (ImGui::BeginPopupModal(kTutorialPopup, &keep_open,
                              ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking |
                              ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                              ImGuiWindowFlags_NoMove)) {
        if (state.tutorial.is_open()) {
            const ImVec2 pos = ImGui::GetWindowPos();
            const ImVec2 extent = ImGui::GetWindowSize();
            state.tutorial_controls.window = {pos.x, pos.y, extent.x, extent.y};
            draw_tutorial_content(state, commands);
        }
        if (!state.tutorial.is_open()) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (!keep_open) tutorial_action(commands, "close");
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
}

} // namespace noise::app
