// SPDX-License-Identifier: Apache-2.0
#include "app/ui_tutorial_scene.h"

#include "app/ui_tutorial_art.h"

#include "imgui.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace noise::app {
namespace {

using namespace tutorial_art;

void start_scene(const Painter& p, const ui_theme::Palette& c, float t) {
    p.fill({0, 0, kSceneWidth, kSceneHeight}, color(c.panel), 6);
    p.border({0, 0, kSceneWidth, kSceneHeight}, color(c.border_strong), 6);
    p.text(22, 16, "Welcome to TheNoise-Edit", color(c.text), 21);
    p.text(23, 45, "New image", color(c.text_secondary), 13);
    label(p, {22, 67, 140, 31}, "16:9  Landscape", c, true);
    label(p, {169, 67, 140, 31}, "Custom size", c, false);
    label(p, {22, 106, 287, 31}, "Style: illustration", c, true);
    p.fill({22, 145, 287, 64}, color(c.base), 4);
    p.border({22, 145, 287, 64}, color(c.border_strong), 4);
    p.text(31, 153, "Prompt (optional)", color(c.text_secondary), 12);
    if (t > 0.15f) p.text(31, 174, "A cabin by a mountain lake", color(c.text), 14);
    label(p, {22, 226, 140, 32}, "Create Image", c, t > 0.35f);
    label(p, {169, 226, 140, 32}, "Browse files...", c, false);
    p.fill({331, 50, 368, 220}, color(c.base), 5);
    p.clip({341, 60, 348, 183});
    if (t > 0.45f) landscape(p, {341, 60, 348, 183}, {});
    else p.text(355, 143, "Your canvas", color(c.text_secondary), 20);
    p.unclip();
    p.text(341, 249, t > 0.45f ? "Example result" : "Blank or generated", color(c.text_secondary), 13);
    if (t > 0.25f && t < 0.45f) cursor(p, 95, 242, color(c.accent));
}

void workspace_scene(const Painter& p, const ui_theme::Palette& c, float t) {
    editor_chrome(p, c, Icon::Move);
    const float z = 1.0f + 0.23f * ramp(t, 0.1f, 0.45f) * (1.0f - ramp(t, 0.72f, 0.94f));
    p.clip(kCanvas);
    landscape(p, {kArtwork.x - (z - 1) * 190, kArtwork.y - (z - 1) * 70,
                  kArtwork.w * z, kArtwork.h * z}, {});
    p.unclip();
    layers(p, c, nullptr, true);
    label(p, {510, 155, 192, 34}, "Window > AI Workspace", c, t > 0.6f);
    label(p, {510, 198, 192, 34}, "View > Fit Image", c, t > 0.78f);
    if (t < 0.65f) cursor(p, 205 + 95 * ramp(t, 0.15f, 0.65f), 150, color(c.accent));
}

void selection_scene(const Painter& p, const ui_theme::Palette& c, float t) {
    const Icon tool = t < 0.35f ? Icon::SquareDashed : t < 0.60f ? Icon::Lasso :
                      t < 0.78f ? Icon::MarkAdd : Icon::MarkRemove;
    editor_chrome(p, c, tool);
    landscape(p, kArtwork, {});
    layers(p, c, nullptr, true);
    if (t < 0.35f) {
        marked(p, kTreeMark, t * 1.5f, c);
    } else {
        const std::array<ImVec2, 7> path{{{379, 91}, {402, 130}, {413, 171},
                                             {417, 230}, {349, 240}, {351, 173}, {362, 119}}};
        const float amount = ramp(t, 0.35f, 0.57f);
        const float segments = amount * static_cast<float>(path.size());
        ImVec4 wash = c.accent;
        wash.w = 0.18f;
        if (amount >= 1.0f) {
            for (std::size_t i = 1; i + 1 < path.size(); ++i) {
                p.tri(path[0].x, path[0].y, path[i].x, path[i].y,
                      path[i + 1].x, path[i + 1].y, color(wash));
            }
        }
        for (std::size_t i = 0; i < path.size(); ++i) {
            const float length = std::clamp(segments - static_cast<float>(i), 0.0f, 1.0f);
            if (length <= 0.0f) break;
            const ImVec2 a = path[i], b = path[(i + 1) % path.size()];
            const float x = a.x + (b.x - a.x) * length, y = a.y + (b.y - a.y) * length;
            p.line(a.x, a.y, x, y, kDark, 3);
            p.line(a.x, a.y, x, y, kWhite, 1.4f);
            if (length < 1.0f) cursor(p, x, y, color(c.accent));
        }
        if (t > 0.60f) {
            const bool add = t < 0.78f;
            const float x = add ? 407 : 359;
            const float y = 172 + 40 * ramp(t, add ? 0.60f : 0.78f, add ? 0.78f : 0.98f);
            if (add) p.circle(x, y, 16, color(wash));
            p.ring(x, y, 16, color(c.accent_hover));
            p.icon(add ? Icon::Plus : Icon::Minus, x - 7, y - 7, 14, kWhite);
            p.text(510, 155, add ? "Cover: add area" : "Un-cover: subtract area", color(c.text), 13);
            p.text(510, 178, "Lasso: Shift / Alt", color(c.text_secondary), 12);
        }
    }
    if (t > 0.21f && t < 0.35f) floating_verbs(p, c, 170, 52, TutorialScene::selection);
    caption(p, c, t < 0.35f ? "1 / Drag a rectangle; the AI actions appear next to the mark" :
                   t < 0.60f ? "2 / Trace a freehand mark with Lasso (Shift adds, Alt subtracts)" :
                   "3 / Refine with Cover (+) and Un-cover (-). Select > None clears it.");
}

void paint_scene(const Painter& p, const ui_theme::Palette& c, float t) {
    editor_chrome(p, c, t < 0.70f ? Icon::Paintbrush : Icon::Eraser);
    landscape(p, kArtwork, {});
    layers(p, c, "Paint", true);
    const float path = ramp(t, 0.08f, 0.55f);
    const float erase = ramp(t, 0.70f, 0.93f);
    constexpr int samples = 28;
    for (int i = 0; i < samples; ++i) {
        const float f = static_cast<float>(i) / static_cast<float>(samples - 1);
        if (f > path || f < erase * 0.45f) continue;
        p.circle(125 + f * 115, 89 + std::sin(f * 3.14f) * 12, 4, kSun);
    }
    const float cursor_t = erase > 0.0f ? erase * 0.45f : path;
    cursor(p, 125 + cursor_t * 115, 89 + std::sin(cursor_t * 3.14f) * 12, color(c.accent));
    p.text(510, 218, "Tool Settings", color(c.text), 14);
    p.text(510, 239, "Size", color(c.text_secondary), 12);
    p.line(550, 246, 686, 246, color(c.border_strong), 3);
    p.circle(580, 246, 5, color(c.accent));
    p.text(510, 262, "Color", color(c.text_secondary), 12);
    p.fill({550, 260, 28, 16}, kSun, 2);
    caption(p, c, erase > 0.0f ? "2 / Eraser removes paint from this layer, leaving the original below" :
                   "1 / Add a layer, expand Tool Settings, and paint on its pixels");
}

void layers_scene(const Painter& p, const ui_theme::Palette& c, float t) {
    const bool visible = t < 0.23f || t > 0.43f;
    const float opacity = 1.0f - 0.65f * ramp(t, 0.47f, 0.65f) * (1.0f - ramp(t, 0.68f, 0.80f));
    const bool undone = t > 0.83f && t < 0.94f;
    editor_chrome(p, c, Icon::Move);
    landscape(p, kArtwork, {true, visible && !undone, false, false, opacity});
    layers(p, c, undone ? nullptr : "Change", visible);
    if (!undone) {
        p.line(624, 118, 693, 118, color(c.border_strong), 3);
        p.circle(624 + 69 * opacity, 118, 4, color(c.accent));
        p.icon(Icon::ArrowUp, 663, 82, 13, color(c.text));
        p.icon(Icon::ArrowDown, 686, 82, 13, color(c.text));
    }
    if (t < 0.43f) cursor(p, 522, 91, color(c.accent));
    else if (t < 0.80f) cursor(p, 624 + 69 * opacity, 118, color(c.accent));
    else menu_item(p, c, DemoMenu::edit, "Edit", undone ? "Undo" : "Redo", 116);
    caption(p, c, t < 0.43f ? "1 / Toggle the eye to compare an edit with the original" :
                   t < 0.80f ? "2 / Adjust opacity or use arrows and blend modes to compose layers" :
                   "3 / Edit > Undo / Redo traverses the editing history");
}

void mask_scene(const Painter& p, const ui_theme::Palette& c, float t) {
    const bool erase = t >= 0.19f && t < 0.51f;
    editor_chrome(p, c, erase ? Icon::Eraser : Icon::Paintbrush);
    landscape(p, kArtwork, {true, true, false});
    layers(p, c, "Change", true);
    const float hidden = ramp(t, 0.19f, 0.47f) * (1.0f - ramp(t, 0.51f, 0.76f));
    constexpr float cabin_left = kArtwork.x + 129;
    constexpr float cabin_top = kArtwork.y + 94;
    constexpr float cabin_width = 70;
    constexpr float cabin_height = 43;
    if (hidden > 0.0f) {
        p.clip({cabin_left, cabin_top, cabin_width * hidden, cabin_height});
        landscape(p, kArtwork, {});
        p.unclip();
    }
    p.border({569, 105, 43, 25}, color(c.accent), 2);
    p.fill({571, 107, 39, 21}, kDark, 1);
    p.fill({571 + 39 * hidden, 107, 39 * (1.0f - hidden), 21}, kWhite, 1);
    if (t < 0.19f) cursor(p, 590, 117, color(c.accent));
    else if (t < 0.76f) {
        const float x = cabin_left + cabin_width * hidden;
        p.ring(x, cabin_top + cabin_height * 0.5f, 20, color(c.accent));
        cursor(p, x, cabin_top + cabin_height * 0.5f, color(c.accent));
    }
    if (t >= 0.76f) {
        const float f = ramp(t, 0.76f, 0.96f);
        p.text(510, 218, "Adjust Layer Edge...", color(c.text), 13);
        p.text(510, 237, "Feather", color(c.text_secondary), 12);
        p.line(568, 248, 695, 248, color(c.border_strong), 4);
        p.line(568, 248, 568 + f * 127, 248, color(c.accent), 4);
        p.circle(568 + f * 127, 248, 5, color(c.accent_hover));
        // The soft boundary reveals the underlying original gradually, rather than deleting pixels.
        constexpr int strips = 5;
        constexpr float strip_width = 4;
        for (int i = 0; i < strips; ++i) {
            const float a = static_cast<float>(i) / static_cast<float>(strips);
            p.clip({cabin_left + static_cast<float>(i) * strip_width, cabin_top,
                    strip_width, cabin_height});
            landscape(p, kArtwork, {true, true, false, false, 1.0f - f * (1.0f - a)});
            p.unclip();
        }
        for (int i = 0; i < 8; ++i) {
            const float a = static_cast<float>(i) / 8;
            const float left = 571 + a * 39;
            const float shade = std::clamp(a / std::max(0.01f, f * 0.65f), 0.0f, 1.0f);
            p.fill({left, 107, 39.0f / 8, 21}, color({shade, shade, shade, 1}), 0);
        }
        cursor(p, 568 + f * 127, 248, color(c.accent));
    }
    caption(p, c, t < 0.19f ? "1 / Select the mask thumbnail, not the pixel thumbnail" :
                   t < 0.51f ? "2 / Eraser hides part of the blue layer, revealing the original" :
                   t < 0.76f ? "3 / Brush reveals the blue layer again" :
                   "4 / Layer > Mask > Adjust Layer Edge...: soften the mask with Feather");
}

void export_scene(const Painter& p, const ui_theme::Palette& c, float t) {
    editor_chrome(p, c, Icon::Move);
    landscape(p, kArtwork, {false, true, true});
    p.text(510, 52, "Keep or share", color(c.text), 15);
    p.icon(Icon::Save, 516, 82, 30, color(c.accent));
    p.text(559, 81, "Save .noise", color(c.text), 15);
    p.text(559, 101, "Layers + masks", color(c.text_secondary), 12);
    p.line(510, 133, 700, 133, color(c.border), 1);
    p.icon(Icon::FileOutput, 516, 151, 30, color(c.accent));
    p.text(559, 150, "Export Image", color(c.text), 15);
    p.text(559, 171, "PNG / JPEG / WebP", color(c.text_secondary), 12);
    if (t > 0.28f) p.icon(Icon::CircleCheck, 680, 83, 17, color(c.success));
    if (t > 0.67f) p.icon(Icon::CircleCheck, 680, 151, 17, color(c.success));
    label(p, {510, 219, 192, 32}, "Ready to create", c, t > 0.67f);
}

} // namespace

float tutorial_scene_width(float available_width, float max_height) {
    return std::max(1.0f, std::min(available_width, max_height * kSceneWidth / kSceneHeight));
}

void draw_tutorial_scene(TutorialScene scene, double progress, io::Theme theme, float width) {
    const float scale = width / kSceneWidth;
    const Painter p{ImGui::GetWindowDrawList(), ImGui::GetCursorScreenPos(), scale};
    const auto& c = ui_theme::palette(theme);
    const float t = static_cast<float>(std::clamp(progress, 0.0, 1.0));
    ImGui::Dummy(ImVec2(width, kSceneHeight * scale));
    p.clip({0, 0, kSceneWidth, kSceneHeight});
    switch (scene) {
        case TutorialScene::start: start_scene(p, c, t); break;
        case TutorialScene::workspace: workspace_scene(p, c, t); break;
        case TutorialScene::server_connection: server_connection_scene(p, c, t); break;
        case TutorialScene::ai_workspace: ai_workspace_scene(p, c, t); break;
        case TutorialScene::selection: selection_scene(p, c, t); break;
        case TutorialScene::paint: paint_scene(p, c, t); break;
        case TutorialScene::heal:
        case TutorialScene::remove:
        case TutorialScene::change:
        case TutorialScene::fill: ai_edit_scene(p, c, scene, t); break;
        case TutorialScene::blend: blend_scene(p, c, t); break;
        case TutorialScene::references: references_scene(p, c, t); break;
        case TutorialScene::reference_sources: reference_sources_scene(p, c, t); break;
        case TutorialScene::reference_edit: reference_edit_scene(p, c, t); break;
        case TutorialScene::ai_jobs: ai_jobs_scene(p, c, t); break;
        case TutorialScene::layers: layers_scene(p, c, t); break;
        case TutorialScene::mask: mask_scene(p, c, t); break;
        case TutorialScene::framing: framing_scene(p, c, t); break;
        case TutorialScene::crop: crop_scene(p, c, t); break;
        case TutorialScene::resize: resize_scene(p, c, t); break;
        case TutorialScene::upscale: upscale_scene(p, c, t); break;
        case TutorialScene::next_edit_size: next_edit_size_scene(p, c, t); break;
        case TutorialScene::export_image: export_scene(p, c, t); break;
    }
    p.unclip();
}

} // namespace noise::app
