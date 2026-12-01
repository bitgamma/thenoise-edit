// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "app/tutorial.h"
#include "app/ui_icons.h"
#include "app/ui_theme.h"

#include "imgui.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace noise::app::tutorial_art {

using ui_icons::Icon;
inline constexpr float kSceneWidth = 720.0f;
inline constexpr float kSceneHeight = 310.0f;
inline constexpr float kStroke = 1.4f;
inline constexpr ImU32 kSkyTop = IM_COL32(50, 76, 100, 255);
inline constexpr ImU32 kSkyBottom = IM_COL32(246, 190, 133, 255);
inline constexpr ImU32 kLake = IM_COL32(47, 105, 117, 255);
inline constexpr ImU32 kMountainFar = IM_COL32(108, 126, 140, 255);
inline constexpr ImU32 kMountainNear = IM_COL32(64, 87, 100, 255);
inline constexpr ImU32 kPine = IM_COL32(33, 64, 60, 255);
inline constexpr ImU32 kSnow = IM_COL32(230, 223, 208, 255);
inline constexpr ImU32 kCabinWarm = IM_COL32(189, 98, 56, 255);
inline constexpr ImU32 kCabinBlue = IM_COL32(62, 143, 180, 255);
inline constexpr ImU32 kSun = IM_COL32(255, 222, 154, 255);
inline constexpr ImU32 kWhite = IM_COL32(255, 255, 255, 255);
inline constexpr ImU32 kDark = IM_COL32(25, 38, 42, 255);

struct Box { float x, y, w, h; };
inline constexpr Box kCanvas{50, 42, 438, 246};
inline constexpr Box kArtwork{68, 56, 402, 212};
inline constexpr Box kInspector{498, 42, 214, 246};
inline constexpr Box kTreeMark{343, 93, 82, 147};
inline constexpr Box kCabinMark{181, 111, 111, 98};
inline constexpr Box kBoatMark{100, 190, 80, 57};

inline ImU32 color(ImVec4 value) { return ImGui::ColorConvertFloat4ToU32(value); }

inline float ramp(float t, float begin, float end) {
    const float x = std::clamp((t - begin) / (end - begin), 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}

struct Painter {
    ImDrawList* draw;
    ImVec2 origin;
    float scale;

    ImVec2 p(float x, float y) const { return {origin.x + x * scale, origin.y + y * scale}; }
    void fill(Box b, ImU32 ink, float rounding) const {
        draw->AddRectFilled(p(b.x, b.y), p(b.x + b.w, b.y + b.h), ink, rounding * scale);
    }
    void border(Box b, ImU32 ink, float rounding) const {
        draw->AddRect(p(b.x, b.y), p(b.x + b.w, b.y + b.h), ink, rounding * scale, 0,
                      kStroke * scale);
    }
    void line(float x, float y, float x2, float y2, ImU32 ink, float width) const {
        draw->AddLine(p(x, y), p(x2, y2), ink, width * scale);
    }
    void circle(float x, float y, float r, ImU32 ink) const {
        draw->AddCircleFilled(p(x, y), r * scale, ink);
    }
    void ring(float x, float y, float r, ImU32 ink) const {
        draw->AddCircle(p(x, y), r * scale, ink, 0, kStroke * scale);
    }
    void tri(float x, float y, float x2, float y2, float x3, float y3, ImU32 ink) const {
        draw->AddTriangleFilled(p(x, y), p(x2, y2), p(x3, y3), ink);
    }
    void text(float x, float y, const char* words, ImU32 ink, float size) const {
        draw->AddText(ImGui::GetFont(), size * scale, p(x, y), ink, words);
    }
    void clip(Box b) const { draw->PushClipRect(p(b.x, b.y), p(b.x + b.w, b.y + b.h), true); }
    void unclip() const { draw->PopClipRect(); }
    void icon(Icon image, float x, float y, float size, ImU32 ink) const {
        ui_icons::draw(image, p(x, y), size * scale, ink);
    }
};

inline void pine(const Painter& p, float x, float y, float h, ImU32 ink) {
    p.fill({x - h * 0.025f, y - h * 0.15f, h * 0.05f, h * 0.15f}, kDark, 0);
    for (int i = 0; i < 3; ++i) {
        const float f = static_cast<float>(i);
        const float cy = y - h + f * h * 0.23f;
        const float w = h * (0.17f + f * 0.04f);
        p.tri(x, cy, x - w, cy + h * 0.52f, x + w, cy + h * 0.52f, ink);
    }
}

inline void sailboat(const Painter& p, float x, float y, float size, bool blended) {
    const ImU32 sail = blended ? kSnow : kWhite;
    p.tri(x - size, y, x + size, y, x + size * 0.55f, y + size * 0.3f, kDark);
    p.tri(x - size, y, x + size * 0.55f, y + size * 0.3f,
          x - size * 0.55f, y + size * 0.3f, kDark);
    p.line(x, y, x, y - size * 1.8f, kDark, 1.4f);
    p.tri(x - 1, y - size * 1.65f, x - size * 0.85f, y - 3, x - 1, y - 3, sail);
    p.tri(x + 2, y - size * 1.45f, x + size * 0.85f, y - 3, x + 2, y - 3, kSun);
    if (blended) {
        p.line(x - size, y + size * 0.65f, x + size, y + size * 0.65f, kSnow, 1.2f);
        p.line(x - size * 0.6f, y + size * 0.9f, x + size * 0.35f, y + size * 0.9f, kSun, 1);
    }
}

struct Art {
    bool tree = true;
    bool blue = false;
    bool boat = false;
    bool scratch = false;
    float blue_amount = 1.0f;
};

inline void landscape(const Painter& p, Box b, Art art) {
    // The sample is vector artwork, not a document, texture or inference result.
    const Painter a{p.draw, p.p(b.x, b.y), p.scale * b.w / kArtwork.w};
    const float h = b.h * kArtwork.w / b.w;
    a.clip({0, 0, kArtwork.w, h});
    a.draw->AddRectFilledMultiColor(a.p(0, 0), a.p(kArtwork.w, 130),
                                    kSkyTop, kSkyTop, kSkyBottom, kSkyBottom);
    a.circle(306, 50, 23, kSun);
    a.tri(0, 133, 84, 28, 180, 133, kMountainFar);
    a.tri(83, 28, 58, 60, 91, 51, kSnow);
    a.tri(96, 133, 205, 17, 330, 133, kMountainNear);
    a.tri(205, 17, 158, 67, 200, 52, kSnow);
    a.tri(205, 17, 200, 52, 248, 57, kSnow);
    a.tri(245, 133, 352, 48, 449, 133, kMountainFar);
    a.fill({0, 125, kArtwork.w, 87}, kLake, 0);
    a.draw->AddRectFilledMultiColor(a.p(0, 125), a.p(kArtwork.w, 212),
        IM_COL32(102, 143, 143, 255), IM_COL32(102, 143, 143, 255), kLake, kLake);
    for (int i = 0; i < 8; ++i) {
        const float y = 136 + static_cast<float>(i) * 9.0f;
        const float w = 17 + static_cast<float>(i) * 3.0f;
        a.line(306 - w, y, 306 + w, y, IM_COL32(221, 193, 148, 135), 1.5f);
    }
    a.tri(0, 125, 153, 125, 0, 174, kPine);
    a.tri(114, 125, 270, 125, 193, 152, kPine);
    a.tri(335, 124, 402, 115, 402, 181, kPine);
    pine(a, 35, 155, 79, kPine);
    pine(a, 65, 143, 52, kPine);
    pine(a, 382, 160, 49, kPine);
    const ImVec4 warm = ImGui::ColorConvertU32ToFloat4(kCabinWarm);
    const ImVec4 blue = ImGui::ColorConvertU32ToFloat4(kCabinBlue);
    const float mix = art.blue ? std::clamp(art.blue_amount, 0.0f, 1.0f) : 0.0f;
    a.fill({129, 94, 70, 43}, color({warm.x + (blue.x - warm.x) * mix,
        warm.y + (blue.y - warm.y) * mix, warm.z + (blue.z - warm.z) * mix, 1}), 1);
    a.tri(120, 97, 165, 63, 209, 97, kDark);
    a.fill({139, 107, 12, 12}, kSun, 0);
    a.fill({178, 107, 12, 12}, kSun, 0);
    a.fill({159, 111, 12, 26}, kDark, 0);
    a.line(129, 137, 199, 137, kDark, 2);
    if (art.tree) pine(a, 315, 175, 136, kPine);
    if (art.boat) sailboat(a, 72, 179, 17, true);
    if (art.scratch) {
        a.line(92, 175, 118, 162, kSnow, 3);
        a.line(118, 162, 130, 170, kSnow, 3);
    }
    a.unclip();
}

inline void label(const Painter& p, Box b, const char* words, const ui_theme::Palette& c,
           bool selected) {
    p.fill(b, color(selected ? c.accent_soft : c.surface), 4);
    p.border(b, color(selected ? c.accent : c.border), 4);
    p.clip(b);
    const float padding = std::min(8.0f, b.w * 0.16f);
    const float measured = ImGui::CalcTextSize(words).x / ImGui::GetFontSize();
    const float font = measured > 0 ? std::min(13.0f, (b.w - 2 * padding) / measured) : 13.0f;
    p.text(b.x + padding, b.y + (b.h - font) * 0.5f, words, color(c.text),
           std::max(1.0f, font));
    p.unclip();
}

inline void cursor(const Painter& p, float x, float y, ImU32 accent) {
    p.ring(x, y, 10, accent);
    p.tri(x, y, x + 5, y + 19, x + 15, y + 12, kDark);
    p.tri(x + 1, y + 1, x + 5, y + 16, x + 12, y + 11, kWhite);
}

inline void marked(const Painter& p, Box b, float t, const ui_theme::Palette& c) {
    const float amount = ramp(t, 0.0f, 0.28f);
    if (amount <= 0.0f) return;
    b.w *= amount;
    b.h *= amount;
    ImVec4 wash = c.accent;
    wash.w = 0.18f;
    p.fill(b, color(wash), 1);
    p.border(b, kDark, 1);
    constexpr float dash = 6.0f;
    for (float x = 0; x < b.w; x += dash * 2) {
        const float end = std::min(x + dash, b.w);
        p.line(b.x + x, b.y, b.x + end, b.y, kWhite, 1.5f);
        p.line(b.x + x, b.y + b.h, b.x + end, b.y + b.h, kWhite, 1.5f);
    }
    for (float y = 0; y < b.h; y += dash * 2) {
        const float end = std::min(y + dash, b.h);
        p.line(b.x, b.y + y, b.x, b.y + end, kWhite, 1.5f);
        p.line(b.x + b.w, b.y + y, b.x + b.w, b.y + end, kWhite, 1.5f);
    }
    if (amount < 1.0f) cursor(p, b.x + b.w, b.y + b.h, color(c.accent));
}

inline void layer_card(const Painter& p, Box b, const char* name, const ui_theme::Palette& c,
                bool selected, bool visible, bool mask) {
    p.fill(b, color(selected ? c.card_selected : c.card), 4);
    p.border(b, color(selected ? c.accent : c.card_border), 4);
    const ImU32 ink = color(c.text);
    p.icon(visible ? Icon::Eye : Icon::EyeOff, b.x + 8, b.y + 8, 15, ink);
    p.text(b.x + 29, b.y + 8, name, ink, 12);
    p.fill({b.x + 8, b.y + 29, 48, 25}, kSkyBottom, 1);
    p.tri(b.x + 8, b.y + 54, b.x + 31, b.y + 31, b.x + 56, b.y + 54, kMountainNear);
    if (mask) {
        p.fill({b.x + 62, b.y + 29, 43, 25}, kDark, 1);
        p.circle(b.x + 83, b.y + 41, 10, kWhite);
    }
    p.line(b.x + 117, b.y + 42, b.x + b.w - 10, b.y + 42, color(c.border_strong), 3);
    p.circle(b.x + b.w - 17, b.y + 42, 4, color(c.accent));
}

inline constexpr std::array<float, 8> kMenuX{13, 57, 99, 155, 206, 260, 305, 375};
enum class DemoMenu { file, edit, image, layer, select, view, window, help };

inline void editor_chrome(const Painter& p, const ui_theme::Palette& c, Icon active) {
    p.fill({0, 0, kSceneWidth, kSceneHeight}, color(c.panel), 6);
    p.border({0, 0, kSceneWidth, kSceneHeight}, color(c.border_strong), 6);
    constexpr std::array<const char*, 8> menus{"File", "Edit", "Image", "Layer", "Select", "View", "Window", "Help"};
    for (std::size_t i = 0; i < menus.size(); ++i) {
        p.text(kMenuX[i], 10, menus[i], color(c.text), 14);
    }
    p.text(620, 10, "DEMO", color(c.accent), 14);
    p.line(0, 34, kSceneWidth, 34, color(c.border), 1);
    p.fill(kCanvas, color(c.canvas_backdrop), 2);
    p.fill(kInspector, color(c.base), 2);
    constexpr std::array tools{Icon::Move, Icon::SquareDashed, Icon::CircleDashed,
        Icon::Lasso, Icon::MarkAdd, Icon::MarkRemove, Icon::Paintbrush, Icon::Eraser};
    for (std::size_t i = 0; i < tools.size(); ++i) {
        const float y = 45 + static_cast<float>(i) * 29;
        if (tools[i] == active) {
            p.fill({8, y, 34, 27}, color(c.accent_soft), 3);
            p.border({8, y, 34, 27}, color(c.accent), 3);
        }
        p.icon(tools[i], 15, y + 4, 20, color(c.text));
    }
    p.text(60, 292, "sample.noise", color(c.text_secondary), 12);
    p.text(510, 292, "Illustrated example", color(c.text_secondary), 12);
}

inline void layers(const Painter& p, const ui_theme::Palette& c, const char* edit, bool visible) {
    p.text(510, 52, "Layers", color(c.text), 15);
    p.text(566, 53, "AI Workspace", color(c.text_secondary), 12);
    p.line(509, 70, 554, 70, color(c.accent), 2);
    if (edit != nullptr) layer_card(p, {507, 76, 196, 64}, edit, c, true, visible, true);
    layer_card(p, {507, edit ? 146.0f : 76.0f, 196, 64}, "Original", c, edit == nullptr, true, false);
}

inline constexpr Box kWorkspaceCanvas{50, 42, 376, 246};
inline constexpr Box kWorkspaceArt{58, 65, 360, 190};
inline constexpr Box kWorkspacePanel{435, 42, 277, 246};
inline constexpr Box kScratchMark{150, 210, 62, 33};

inline Box workspace_mark(Box b) {
    const float ratio = kWorkspaceArt.w / kArtwork.w;
    return {kWorkspaceArt.x + (b.x - kArtwork.x) * ratio,
            kWorkspaceArt.y + (b.y - kArtwork.y) * ratio, b.w * ratio, b.h * ratio};
}

inline void workspace_chrome(const Painter& p, const ui_theme::Palette& c, Icon active, Art art) {
    editor_chrome(p, c, active);
    p.fill({46, 36, kSceneWidth - 47, 253}, color(c.panel), 0);
    p.fill(kWorkspaceCanvas, color(c.canvas_backdrop), 2);
    p.fill(kWorkspacePanel, color(c.base), 2);
    p.text(444, 49, "Layers", color(c.text_secondary), 13);
    p.text(502, 49, "AI Workspace", color(c.text), 14);
    p.text(624, 49, "Log", color(c.text_secondary), 13);
    p.line(498, 68, 601, 68, color(c.accent), 2);
    landscape(p, kWorkspaceArt, art);
}

inline void caption(const Painter& p, const ui_theme::Palette& c, const char* text) {
    p.fill({48, 289, 665, 20}, color(c.panel), 0);
    p.text(58, 293, text, color(c.text), 13);
}

inline void menu_item(const Painter& p, const ui_theme::Palette& c, DemoMenu menu,
                      const char* name, const char* item, float width) {
    const float x = kMenuX[static_cast<std::size_t>(menu)];
    const float left = std::min(x - 5, kSceneWidth - width - 8);
    const float menu_width = ImGui::CalcTextSize(name).x * 14 / ImGui::GetFontSize() + 10;
    p.fill({x - 5, 5, menu_width, 25}, color(c.accent_soft), 2);
    p.text(x, 10, name, color(c.text), 14);
    p.fill({left, 32, width, 35}, color(c.raised), 3);
    p.border({left, 32, width, 35}, color(c.border_strong), 3);
    label(p, {left + 4, 36, width - 8, 27}, item, c, true);
    cursor(p, left + width * 0.65f, 50, color(c.accent));
}

inline void checkbox(const Painter& p, const ui_theme::Palette& c, float x, float y,
                     const char* name, bool checked, bool focus) {
    p.fill({x, y, 15, 15}, color(c.surface), 2);
    p.border({x, y, 15, 15}, color(focus ? c.accent : c.border_strong), 2);
    if (checked) p.icon(Icon::Check, x + 1, y + 1, 13, color(c.accent));
    const float measured = ImGui::CalcTextSize(name).x / ImGui::GetFontSize();
    const float space = kSceneWidth - 16 - x - 22;
    const float font = measured > 0 ? std::clamp(space / measured, 1.0f, 12.0f) : 12.0f;
    p.text(x + 22, y + (15 - font) * 0.5f, name, color(c.text), font);
}

inline void prompt_box(const Painter& p, const ui_theme::Palette& c, Box b,
                       const char* title, const char* first, const char* second, bool run) {
    p.fill(b, color(c.raised), 4);
    p.border(b, color(c.border_strong), 4);
    p.text(b.x + 10, b.y + 7, title, color(c.text), 14);
    p.fill({b.x + 10, b.y + 27, b.w - 20, 42}, color(c.base), 3);
    p.text(b.x + 16, b.y + 32, first, color(c.text), 13);
    p.text(b.x + 16, b.y + 48, second, color(c.text), 13);
    label(p, {b.x + 10, b.y + 76, 65, 24}, "Run", c, run);
    label(p, {b.x + 80, b.y + 76, 73, 24}, "Cancel", c, false);
}

inline void floating_verbs(const Painter& p, const ui_theme::Palette& c, float x, float y,
                           TutorialScene active) {
    constexpr std::array<const char*, 4> names{"Heal", "Remove", "Fill", "Change"};
    constexpr std::array scenes{TutorialScene::heal, TutorialScene::remove,
                                TutorialScene::fill, TutorialScene::change};
    constexpr float button_width = 67;
    constexpr float gap = 4;
    p.fill({x - 4, y - 4, button_width * 4 + gap * 3 + 8, 36}, color(c.floating), 4);
    p.border({x - 4, y - 4, button_width * 4 + gap * 3 + 8, 36}, color(c.floating_border), 4);
    for (std::size_t i = 0; i < names.size(); ++i) {
        label(p, {x + static_cast<float>(i) * (button_width + gap), y, button_width, 28},
              names[i], c, scenes[i] == active);
    }
}

void server_connection_scene(const Painter& p, const ui_theme::Palette& c, float t);
void ai_workspace_scene(const Painter& p, const ui_theme::Palette& c, float t);
void ai_edit_scene(const Painter& p, const ui_theme::Palette& c, TutorialScene scene, float t);
void blend_scene(const Painter& p, const ui_theme::Palette& c, float t);
void references_scene(const Painter& p, const ui_theme::Palette& c, float t);
void reference_sources_scene(const Painter& p, const ui_theme::Palette& c, float t);
void reference_edit_scene(const Painter& p, const ui_theme::Palette& c, float t);
void ai_jobs_scene(const Painter& p, const ui_theme::Palette& c, float t);
void framing_scene(const Painter& p, const ui_theme::Palette& c, float t);
void crop_scene(const Painter& p, const ui_theme::Palette& c, float t);
void resize_scene(const Painter& p, const ui_theme::Palette& c, float t);
void upscale_scene(const Painter& p, const ui_theme::Palette& c, float t);
void next_edit_size_scene(const Painter& p, const ui_theme::Palette& c, float t);

} // namespace noise::app::tutorial_art
