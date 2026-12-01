// SPDX-License-Identifier: Apache-2.0
#include "app/ui_tutorial_art.h"

namespace noise::app::tutorial_art {
namespace {

constexpr Box kGeometryDialog{498, 42, 214, 246};
constexpr Box kCropRegion{152, 100, 242, 130};
constexpr const char* kOriginalSize = "1024 x 576";
constexpr const char* kLargerSize = "2048 x 1152";

void geometry_panel(const Painter& p, const ui_theme::Palette& c, const char* name) {
    p.fill(kGeometryDialog, color(c.raised), 4);
    p.border(kGeometryDialog, color(c.border_strong), 4);
    p.text(509, 53, name, color(c.text), 16);
    p.line(506, 74, 704, 74, color(c.border), 1);
}

void field(const Painter& p, const ui_theme::Palette& c, float y,
           const char* name, const char* value, bool selected) {
    p.text(509, y + 6, name, color(c.text_secondary), 12);
    label(p, {582, y, 117, 25}, value, c, selected);
}

void dimensions(const Painter& p, const ui_theme::Palette& c, bool enlarged) {
    field(p, c, 82, "Width", enlarged ? "2048" : "1024", enlarged);
    field(p, c, 113, "Height", enlarged ? "1152" : "576", enlarged);
    checkbox(p, c, 509, 147, "Keep aspect ratio", true, false);
}

void version_card(const Painter& p, const ui_theme::Palette& c, bool enlarged, bool opened, bool generative) {
    p.fill(kInspector, color(c.base), 2);
    p.text(510, 52, "Layers", color(c.text), 15);
    label(p, {509, 77, 193, 29}, enlarged ? (generative ? "Change (2048 x 1152)" : "Upscale (2048 x 1152)") : "Original (1024 x 576)", c, true);
    p.icon(Icon::Layers, 680, 84, 15, color(c.text));
    if (opened) {
        label(p, {509, 109, 193, 28}, "Original (1024 x 576)", c, !enlarged);
        label(p, {509, 139, 193, 28}, generative ? "Change (2048 x 1152)" : "Upscale (2048 x 1152)", c, enlarged);
    } else {
        layer_card(p, {509, 118, 193, 64}, enlarged ? (generative ? "Change" : "Upscale") : "Original", c, true, true, false);
    }
}

void checker(const Painter& p, const ui_theme::Palette& c, Box b) {
    constexpr float tile = 14.0f;
    p.clip(b);
    for (int y = 0; static_cast<float>(y) * tile < b.h; ++y) {
        for (int x = 0; static_cast<float>(x) * tile < b.w; ++x) {
            p.fill({b.x + static_cast<float>(x) * tile, b.y + static_cast<float>(y) * tile,
                    tile, tile}, color((x + y) % 2 == 0 ? c.surface : c.raised), 0);
        }
    }
    p.unclip();
}

void canvas_size_panel(const Painter& p, const ui_theme::Palette& c, bool grown) {
    geometry_panel(p, c, "Canvas Size");
    field(p, c, 82, "Width", grown ? "1324" : "1024", grown);
    field(p, c, 113, "Height", "576", false);
    p.text(510, 153, "Anchor", color(c.text_secondary), 12);
    for (int i = 0; i < 9; ++i) {
        const float x = 588 + static_cast<float>(i % 3) * 21;
        const float y = 145 + static_cast<float>(i / 3) * 20;
        p.fill({x, y, 19, 18}, color(i == 5 ? c.accent : c.surface), 2);
        p.border({x, y, 19, 18}, color(c.border_strong), 2);
    }
    checkbox(p, c, 510, 213, "Select added area for AI Fill", true, false);
    label(p, {510, 244, 191, 30}, "Resize & Fill...", c, grown);
}

} // namespace

void framing_scene(const Painter& p, const ui_theme::Palette& c, float t) {
    editor_chrome(p, c, Icon::SquareDashed);
    // One fixed full scene, clipped to the original frame until the new strip is filled.
    constexpr Box original{126, 56, 344, 212};
    const float growth = 58 * ramp(t, 0.16f, 0.40f);
    const Box extended{original.x - growth, original.y, original.w + growth, original.h};
    const bool filled = t > 0.85f;
    p.clip(filled ? extended : original);
    landscape(p, kArtwork, {});
    p.unclip();
    if (growth > 0 && !filled) checker(p, c, {extended.x, extended.y, growth, extended.h});
    p.border(extended, color(c.accent), 1);
    if (t < 0.48f) canvas_size_panel(p, c, t > 0.16f);
    else layers(p, c, filled ? "Fill" : nullptr, true);
    if (t < 0.13f) menu_item(p, c, DemoMenu::image, "Image", "Canvas Size...", 178);
    else if (t < 0.48f) cursor(p, t < 0.3f ? 637 : 603, t < 0.3f ? 96 : 257, color(c.accent));
    if (t >= 0.48f && !filled) {
        marked(p, {extended.x, extended.y, growth, extended.h}, 1.0f, c);
        prompt_box(p, c, {160, 155, 302, 110}, "Fill (prompt)", "Extend the lake and mountains", "", t > 0.68f);
        if (t > 0.68f) cursor(p, 200, 243, color(c.accent));
    }
    caption(p, c, filled ? "3 / The new strip is filled; the original framing and scale remain" :
                   t >= 0.48f ? "2 / The added area is marked. Describe the extension and Run" :
                   "1 / Grow the width, anchor right, then Resize & Fill...");
}

void crop_scene(const Painter& p, const ui_theme::Palette& c, float t) {
    editor_chrome(p, c, Icon::SquareDashed);
    const bool done = t >= 0.76f;
    if (done) {
        const float z = 1.56f;
        constexpr Box result{86, 66, 378, 203};
        p.clip(result);
        const Box source{result.x - (kCropRegion.x - kArtwork.x) * z,
                         result.y - (kCropRegion.y - kArtwork.y) * z,
                         kArtwork.w * z, kArtwork.h * z};
        landscape(p, source, {});
        p.unclip();
        p.border(result, color(c.border_strong), 1);
    } else {
        landscape(p, kArtwork, {});
        marked(p, kCropRegion, t * 1.8f, c);
        if (t >= 0.30f) {
            constexpr ImU32 shade = IM_COL32(0, 0, 0, 125);
            p.fill({kArtwork.x, kArtwork.y, kArtwork.w, kCropRegion.y - kArtwork.y}, shade, 0);
            p.fill({kArtwork.x, kCropRegion.y + kCropRegion.h, kArtwork.w,
                    kArtwork.y + kArtwork.h - kCropRegion.y - kCropRegion.h}, shade, 0);
            p.fill({kArtwork.x, kCropRegion.y, kCropRegion.x - kArtwork.x, kCropRegion.h}, shade, 0);
            p.fill({kCropRegion.x + kCropRegion.w, kCropRegion.y,
                    kArtwork.x + kArtwork.w - kCropRegion.x - kCropRegion.w, kCropRegion.h}, shade, 0);
        }
    }
    if (done) {
        layers(p, c, nullptr, true);
        label(p, {510, 155, 192, 29}, "Cropped frame", c, true);
        caption(p, c, "3 / The image is cropped. Fit Image shows the new composition");
        return;
    }
    geometry_panel(p, c, "Crop");
    field(p, c, 81, "X", "214", false);
    field(p, c, 111, "Y", "120", false);
    field(p, c, 141, "Width", "616", false);
    field(p, c, 171, "Height", "332", false);
    label(p, {510, 205, 190, 27}, "Crop to Rectangle", c, false);
    label(p, {510, 239, 190, 29}, "Crop to Selection", c, t > 0.45f);
    if (t > 0.35f && t < 0.49f) menu_item(p, c, DemoMenu::image, "Image", "Crop...", 128);
    else if (t > 0.49f && !done) cursor(p, 601, 253, color(c.accent));
    caption(p, c, t > 0.35f ? "2 / Image > Crop... > Crop to Selection" : "1 / Mark the rectangle to keep");
}

void resize_scene(const Painter& p, const ui_theme::Palette& c, float t) {
    editor_chrome(p, c, Icon::Move);
    const bool done = t >= 0.78f;
    landscape(p, kArtwork, {true, true, false});
    geometry_panel(p, c, "Image Size");
    dimensions(p, c, t > 0.24f);
    checkbox(p, c, 509, 184, "Entire layer stack", t > 0.42f, t > 0.42f && t < 0.61f);
    label(p, {509, 221, 193, 31}, "Resize (Lanczos3)", c, t >= 0.61f);
    if (t < 0.17f) menu_item(p, c, DemoMenu::image, "Image", "Image Size...", 155);
    else if (!done) cursor(p, t < 0.42f ? 633 : t < 0.61f ? 517 : 606,
                           t < 0.42f ? 96 : t < 0.61f ? 191 : 236, color(c.accent));
    if (done) {
        p.fill(kInspector, color(c.base), 2);
        layers(p, c, "Change", true);
        label(p, {510, 223, 192, 29}, kLargerSize, c, true);
        p.border(kArtwork, color(c.success), 2);
    }
    caption(p, c, done ? "3 / Larger pixel dimensions, same composition, layers still editable" :
                   t > 0.42f ? "2 / Entire layer stack preserves layers; click Resize (Lanczos3)" :
                   "1 / Image Size: choose dimensions and keep the aspect ratio");
}

void upscale_scene(const Painter& p, const ui_theme::Palette& c, float t) {
    editor_chrome(p, c, Icon::Move);
    const bool result = t > 0.65f;
    const bool original = t > 0.86f && t < 0.94f;
    landscape(p, kArtwork, {true, true, false});
    if (!result) {
        geometry_panel(p, c, "Upscale");
        dimensions(p, c, t > 0.18f);
        p.text(510, 178, "AI Upscaler", color(c.text_secondary), 12);
        label(p, {509, 196, 193, 27}, "Available model (example)", c, t > 0.30f);
        label(p, {509, 236, 193, 30}, "Upscale (AI)", c, t > 0.45f);
        if (t < 0.14f) menu_item(p, c, DemoMenu::image, "Image", "Upscale...", 155);
        else cursor(p, 605, t < 0.45f ? 209 : 250, color(c.accent));
    } else {
        version_card(p, c, !original, t > 0.76f && t < 0.94f, false);
        label(p, {78, 70, 127, 27}, original ? kOriginalSize : kLargerSize, c, true);
        if (t > 0.76f && t < 0.94f) cursor(p, 601, t < 0.86f ? 123 : 153, color(c.accent));
    }
    caption(p, c, result ? "3 / Switch resolution versions in Layers; the original is retained" :
                   t > 0.45f ? "2 / Upscale (AI) runs the selected upscaler" :
                   "1 / Choose a larger size and an available AI Upscaler");
}

void next_edit_size_scene(const Painter& p, const ui_theme::Palette& c, float t) {
    editor_chrome(p, c, Icon::Lasso);
    const bool done = t >= 0.85f;
    landscape(p, kArtwork, {true, done, false});
    if (t < 0.40f) {
        geometry_panel(p, c, "Upscale / Next AI Edit");
        field(p, c, 81, "Width", "2048", true);
        field(p, c, 111, "Height", "1152", true);
        p.line(508, 145, 702, 145, color(c.border), 1);
        p.text(509, 152, "Next AI Edit", color(c.text), 14);
        checkbox(p, c, 509, 177, "Use this size for the next AI edit", t > 0.15f, true);
        label(p, {509, 211, 193, 30}, "Set Next Edit Size", c, t > 0.22f);
        cursor(p, t < 0.22f ? 516 : 607, t < 0.22f ? 184 : 226, color(c.accent));
    } else if (!done) {
        layers(p, c, nullptr, true);
        label(p, {510, 157, 192, 31}, "Next AI edit: 2048 x 1152", c, true);
        marked(p, kCabinMark, ramp(t, 0.4f, 0.56f), c);
        if (t < 0.60f) floating_verbs(p, c, 122, 245, TutorialScene::change);
        else prompt_box(p, c, {122, 158, 300, 110}, "Change (instruction)", "Make the cabin blue", "", true);
    } else {
        version_card(p, c, true, false, true);
        label(p, {78, 70, 127, 27}, kLargerSize, c, true);
    }
    caption(p, c, done ? "3 / One full-image generative edit at a new resolution; original retained" :
                   t >= 0.40f ? "2 / Mark a subject and run the next AI edit" :
                   "1 / Set Next Edit Size in the Upscale dialog");
}

} // namespace noise::app::tutorial_art
