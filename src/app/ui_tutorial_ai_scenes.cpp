// SPDX-License-Identifier: Apache-2.0
#include "app/ui_tutorial_art.h"

#include <cstdio>

namespace noise::app::tutorial_art {
namespace {

constexpr float kPanelX = kWorkspacePanel.x + 10;
constexpr float kPanelW = kWorkspacePanel.w - 20;
constexpr Box kPrompt{90, 150, 305, 110};
constexpr const char* kSendReferences = "Send additional references";
constexpr const char* kIncluded = "1 additional image follows Image 1";
constexpr const char* kReferenceFile = "blue-cabin.png";

void reference_heading(const Painter& p, const ui_theme::Palette& c) {
    p.text(kPanelX, 76, "AI References", color(c.text), 15);
    p.text(635, 78, "session only", color(c.text_secondary), 11);
    p.line(kPanelX, 97, kPanelX + kPanelW, 97, color(c.border), 1);
    p.text(kPanelX, 104, "[1]", color(c.accent), 14);
    p.text(kPanelX + 28, 104, "sample.noise", color(c.text), 14);
    p.text(kPanelX + 149, 106, "Base", color(c.text_secondary), 12);
}

void cabin_thumb(const Painter& p, Box b, bool blue) {
    p.fill(b, kSkyBottom, 2);
    p.fill({b.x, b.y + b.h * 0.72f, b.w, b.h * 0.28f}, kPine, 0);
    p.fill({b.x + b.w * 0.24f, b.y + b.h * 0.38f, b.w * 0.52f, b.h * 0.48f},
           blue ? kCabinBlue : kCabinWarm, 1);
    p.tri(b.x + b.w * 0.15f, b.y + b.h * 0.39f, b.x + b.w * 0.5f, b.y + b.h * 0.06f,
          b.x + b.w * 0.85f, b.y + b.h * 0.39f, kDark);
    p.fill({b.x + b.w * 0.32f, b.y + b.h * 0.52f, b.w * 0.13f, b.h * 0.18f}, kSun, 0);
    p.fill({b.x + b.w * 0.60f, b.y + b.h * 0.52f, b.w * 0.09f, b.h * 0.34f}, kDark, 0);
}

void reference_row(const Painter& p, const ui_theme::Palette& c, float y, const char* number,
                   const char* name, bool blue, bool selected) {
    const Box row{kPanelX, y, kPanelW, 53};
    p.fill(row, color(c.surface), 3);
    if (selected) p.border(row, color(c.accent), 3);
    cabin_thumb(p, {row.x + 5, y + 5, 65, 43}, blue);
    p.text(row.x + 78, y + 6, number, color(c.accent), 13);
    p.text(row.x + 102, y + 6, name, color(c.text), 13);
    p.icon(Icon::ArrowUp, row.x + 82, y + 27, 16, color(c.text));
    p.icon(Icon::ArrowDown, row.x + 112, y + 27, 16, color(c.text));
    p.icon(Icon::Trash, row.x + 147, y + 27, 16, color(c.text));
}

void reference_buttons(const Painter& p, const ui_theme::Palette& c, float y, bool focus) {
    label(p, {kPanelX, y, 112, 21}, "Add images", c, focus);
    label(p, {kPanelX, y + 23, 146, 21}, "Choose a layer", c, false);
    p.text(kPanelX + 153, y + 27, "+ From layer", color(c.text), 12);
}

void one_reference(const Painter& p, const ui_theme::Palette& c, bool checked, bool focus) {
    reference_heading(p, c);
    reference_row(p, c, 125, "[2]", kReferenceFile, true, focus);
    checkbox(p, c, kPanelX, 185, kSendReferences, checked, focus);
    p.text(kPanelX, 206, checked ? kIncluded : "1 configured reference will not be sent",
           color(checked ? c.success : c.text_secondary), 12);
    p.text(kPanelX, 226, "Drop more files here", color(c.text_secondary), 12);
    reference_buttons(p, c, 242, false);
}

void file_picker(const Painter& p, const ui_theme::Palette& c, bool selected) {
    constexpr Box box{79, 63, 326, 202};
    p.fill(box, color(c.raised), 4);
    p.border(box, color(c.border_strong), 4);
    p.text(90, 74, "Add AI reference images", color(c.text), 16);
    p.text(91, 100, "Pictures / References", color(c.text_secondary), 12);
    p.line(89, 119, 394, 119, color(c.border), 1);
    p.fill({90, 127, 304, 70}, color(selected ? c.accent_soft : c.base), 3);
    cabin_thumb(p, {97, 134, 83, 55}, true);
    p.text(189, 145, kReferenceFile, color(c.text), 15);
    p.text(189, 166, "PNG image", color(c.text_secondary), 12);
    label(p, {220, 226, 80, 27}, "Open", c, selected);
    label(p, {308, 226, 86, 27}, "Cancel", c, false);
    cursor(p, selected ? 257 : 247, selected ? 239 : 155, color(c.accent));
}

void job_status(const Painter& p, const ui_theme::Palette& c, const char* verb,
                const char* work, bool working) {
    p.text(kPanelX, 77, verb, color(c.text), 14);
    p.text(kPanelX, 98, working ? work : "Model ready", color(c.text_secondary), 12);
    if (working) label(p, {kPanelX + 176, 92, 81, 25}, "Cancel", c, false);
}

void connection_header(const Painter& p, const ui_theme::Palette& c, bool configured,
                       bool connected) {
    p.text(kPanelX, 76, "TheNoise Server", color(c.text), 14);
    p.circle(kPanelX + 129, 83, 4, color(connected ? c.success : c.text_disabled));
    p.text(kPanelX + 141, 76, connected ? "Connected" : "Offline",
           color(connected ? c.success : c.text_disabled), 13);
    p.text(kPanelX, 96, configured ? "<configured server URL>" : "No server configured",
           color(c.text_secondary), 12);
}

void connection_setup(const Painter& p, const ui_theme::Palette& c, bool submit) {
    constexpr Box dialog{124, 48, 472, 233};
    p.fill(dialog, color(c.raised), 5);
    p.border(dialog, color(c.border_strong), 5);
    p.text(140, 59, "Server settings", color(c.text), 17);
    p.line(135, 85, 585, 85, color(c.border), 1);
    p.text(140, 95, "Server URL", color(c.text), 14);
    p.fill({140, 113, 440, 29}, color(c.base), 3);
    p.border({140, 113, 440, 29}, color(submit ? c.border : c.accent), 3);
    p.text(150, 121, "http(s)://<server address>", color(c.text), 14);
    p.text(140, 151, "API key (optional)", color(c.text), 14);
    p.fill({140, 169, 440, 29}, color(c.base), 3);
    p.text(150, 177, submit ? "********" : "Enter key if required", color(c.text_secondary), 14);
    p.text(140, 208, "URL saved locally; API key stays in this session.", color(c.text_secondary), 13);
    label(p, {140, 238, 148, 29}, "Save & Connect", c, submit);
    label(p, {298, 238, 86, 29}, "Cancel", c, false);
    cursor(p, submit ? 211 : 301, submit ? 252 : 127, color(c.accent));
}

void generate_controls(const Painter& p, const ui_theme::Palette& c, float t) {
    p.text(kPanelX, 130, "Generate image", color(c.text), 15);
    p.text(kPanelX, 151, "Prompt", color(c.text_secondary), 12);
    p.fill({kPanelX, 168, kPanelW, 37}, color(c.surface), 3);
    if (t > 0.35f) p.text(kPanelX + 7, 180, "A blue cabin by an alpine lake", color(c.text), 13);
    label(p, {kPanelX, 211, 135, 25}, "Style: illustration", c, t > 0.44f && t < 0.60f);
    label(p, {kPanelX + 141, 211, 116, 25}, "Aspect: 16:9", c, false);
    label(p, {kPanelX, 246, 115, 28}, "Generate", c, t > 0.61f);
}

} // namespace

void server_connection_scene(const Painter& p, const ui_theme::Palette& c, float t) {
    if (t < 0.18f) {
        editor_chrome(p, c, Icon::Move);
        landscape(p, kArtwork, {});
        layers(p, c, nullptr, true);
        menu_item(p, c, DemoMenu::window, "Window", "AI Workspace", 185);
        caption(p, c, "1 / Open AI Workspace, or use Server settings from Welcome");
        return;
    }
    workspace_chrome(p, c, Icon::Move, {});
    const bool connected = t >= 0.80f;
    connection_header(p, c, connected, connected);
    label(p, {kPanelX, 115, 145, 26}, "Server settings...", c, !connected);
    if (t < 0.37f) {
        cursor(p, kPanelX + 68, 128, color(c.accent));
        caption(p, c, "2 / Click Server settings... to configure the connection");
    } else if (!connected) {
        const bool submit = t >= 0.60f;
        connection_setup(p, c, submit);
        caption(p, c, submit ? "4 / Enter the optional key and press Save & Connect" :
                              "3 / Enter your running TheNoise server URL");
    } else {
        p.text(kPanelX, 156, "AI: Remove", color(c.text), 14);
        p.text(kPanelX, 176, "The editor remembers the server URL.", color(c.text_secondary), 12);
        caption(p, c, "5 / Green confirms the connection; Connect retries if offline");
    }
}

void ai_workspace_scene(const Painter& p, const ui_theme::Palette& c, float t) {
    workspace_chrome(p, c, Icon::Move, {true, t > 0.84f, false});
    connection_header(p, c, true, true);
    const bool working = t > 0.71f && t < 0.84f;
    p.text(kPanelX, 114, working ? "working: new-image" : "AI: Generate", color(c.text_secondary), 12);
    if (working) label(p, {kPanelX + 176, 108, 81, 21}, "Cancel", c, false);
    if (t < 0.84f) generate_controls(p, c, t);
    else {
        p.icon(Icon::CircleCheck, kPanelX, 141, 23, color(c.success));
        p.text(kPanelX + 32, 145, "Generated image", color(c.text), 15);
        p.text(kPanelX, 178, "See the result in Layers", color(c.text_secondary), 13);
    }
    if (t > 0.35f && t < 0.71f) cursor(p, kPanelX + 54, t < 0.61f ? 180 : 260, color(c.accent));
    caption(p, c, t < 0.71f ? "1 / Enter a prompt, choose style and aspect, then Generate" :
                   t < 0.84f ? "2 / Wait for the request to finish" : "3 / The generated image is now in the document");
}

void ai_edit_scene(const Painter& p, const ui_theme::Palette& c, TutorialScene scene, float t) {
    const bool heal = scene == TutorialScene::heal;
    const bool remove = scene == TutorialScene::remove;
    const bool change = scene == TutorialScene::change;
    const bool words = !heal && !remove;
    const bool working = t >= 0.64f && t < 0.82f;
    const bool done = t >= 0.82f;
    const char* verb = heal ? "Heal" : remove ? "Remove" : change ? "Change" : "Fill";
    const Box mark = heal ? kScratchMark : remove ? kTreeMark : change ? kCabinMark : kBoatMark;
    editor_chrome(p, c, Icon::SquareDashed);
    landscape(p, kArtwork, {!remove || !done, change && done, !heal && !remove && !change && done, heal && !done});
    layers(p, c, done ? verb : nullptr, true);
    if (!done) marked(p, mark, t, c);
    if (t >= 0.28f && t < (words ? 0.44f : 0.64f)) {
        const float bar_y = std::max(49.0f, mark.y - 40);
        floating_verbs(p, c, 122, bar_y, scene);
        const float button = heal ? 0.0f : remove ? 1.0f : change ? 3.0f : 2.0f;
        cursor(p, 155 + button * 71, bar_y + 14, color(c.accent));
    }
    if (words && t >= 0.44f && t < 0.64f) {
        const bool typed = t > 0.51f;
        prompt_box(p, c, {122, 158, 300, 110}, change ? "Change (instruction)" : "Fill (prompt)",
                   typed ? (change ? "Make the cabin blue" : "A small sailboat") : "", "", typed);
        cursor(p, 165, typed ? 246 : 194, color(c.accent));
    }
    if (working) label(p, {510, 223, 192, 31}, "AI working...", c, true);
    if (done) {
        p.border(mark, color(c.success), 3);
        label(p, {510, 223, 192, 31}, "Result on new layer", c, true);
    }
    caption(p, c, done ? "3 / Compare the result; the original layer is still there" : working ?
                   "3 / Working... the example result will land on a new layer" : words && t >= 0.44f ?
                   "2 / Describe the change in the floating prompt, then Run" :
                   "1 / Mark the area; choose the action in the floating bar");
}

void blend_scene(const Painter& p, const ui_theme::Palette& c, float t) {
    if (t < 0.48f) {
        editor_chrome(p, c, Icon::Move);
        landscape(p, kArtwork, {});
        layers(p, c, "Imported image", true);
        const float x = 280 - 140 * ramp(t, 0.10f, 0.44f);
        const float y = 124 + 101 * ramp(t, 0.10f, 0.44f);
        p.fill({x - 30, y - 40, 60, 53}, kSkyBottom, 1);
        sailboat(p, x, y, 18, false);
        p.border({x - 30, y - 40, 60, 53}, color(c.accent), 1);
        if (t < 0.10f) menu_item(p, c, DemoMenu::file, "File", "Insert Image as Layer...", 200);
        else cursor(p, x + 15, y + 9, color(c.accent));
        p.icon(Icon::Scaling, 681, 112, 16, color(c.accent));
        caption(p, c, "1 / Insert, move and scale the image as a document layer");
        return;
    }
    const bool done = t > 0.83f;
    workspace_chrome(p, c, Icon::Move, {true, false, done});
    if (!done) {
        const Box b = workspace_mark({110, 185, 60, 53});
        p.fill(b, kSkyBottom, 1);
        sailboat(p, b.x + b.w * 0.5f, b.y + b.h * 0.77f, 15, false);
    }
    job_status(p, c, "AI: Blend", "working: blend", t > 0.72f && !done);
    p.text(kPanelX, 137, "Layer AI", color(c.text), 15);
    label(p, {kPanelX, 161, 130, 30}, "Blend", c, t < 0.72f);
    if (t < 0.72f) cursor(p, kPanelX + 67, 176, color(c.accent));
    if (done) {
        p.icon(Icon::CircleCheck, kPanelX, 209, 20, color(c.success));
        p.text(kPanelX + 27, 211, "Blended into the scene", color(c.text), 14);
    }
    caption(p, c, done ? "3 / The imported object is harmonized with its surroundings" :
                   "2 / With the imported layer active, choose Blend in AI Workspace");
}

void references_scene(const Painter& p, const ui_theme::Palette& c, float t) {
    if (t < 0.16f) {
        editor_chrome(p, c, Icon::Move);
        landscape(p, kArtwork, {});
        layers(p, c, nullptr, true);
        menu_item(p, c, DemoMenu::window, "Window", "AI Workspace", 185);
        caption(p, c, "1 / Open Window > AI Workspace");
        return;
    }
    workspace_chrome(p, c, Icon::Move, {});
    if (t < 0.64f) {
        reference_heading(p, c);
        p.text(kPanelX, 134, "No additional images - drop files here", color(c.text_secondary), 12);
        reference_buttons(p, c, 161, true);
        if (t < 0.31f) cursor(p, kPanelX + 54, 174, color(c.accent));
        else file_picker(p, c, t > 0.49f);
        caption(p, c, t < 0.31f ? "2 / Under AI References, click Add images" :
                       "3 / Choose the reference file and click Open");
        return;
    }
    if (t > 0.78f && t < 0.93f) {
        reference_heading(p, c);
        p.text(kPanelX, 134, "No additional images - drop files here", color(c.text_secondary), 12);
        reference_buttons(p, c, 161, false);
        const float x = 170 + 290 * ramp(t, 0.78f, 0.92f);
        p.fill({x, 132, 135, 34}, color(c.raised), 3);
        p.border({x, 132, 135, 34}, color(c.accent), 3);
        p.icon(Icon::Image, x + 5, 140, 17, color(c.accent));
        p.text(x + 28, 143, kReferenceFile, color(c.text), 12);
        cursor(p, x + 76, 146, color(c.accent));
        p.border({kPanelX - 4, 100, kPanelW + 8, 122}, color(c.accent), 3);
        caption(p, c, "Alternative (desktop): drop the same file onto AI References");
    } else {
        one_reference(p, c, false, true);
        p.border({kPanelX, 125, kPanelW, 53}, color(c.accent), 3);
        caption(p, c, "4 / Image 2 is a reference. The document and its layers are unchanged.");
    }
}

void reference_sources_scene(const Painter& p, const ui_theme::Palette& c, float t) {
    workspace_chrome(p, c, Icon::Move, {});
    reference_heading(p, c);
    const bool added = t >= 0.34f;
    const bool reordered = t >= 0.65f;
    const bool removed = t >= 0.86f;
    if (!added) {
        reference_row(p, c, 125, "[2]", kReferenceFile, true, false);
        reference_buttons(p, c, 188, false);
        if (t >= 0.14f) label(p, {kPanelX, 234, 146, 28}, "Original (layer)", c, true);
        cursor(p, kPanelX + 75, t < 0.14f ? 221 : 247, color(c.accent));
    } else {
        reference_row(p, c, 125, "[2]", reordered && !removed ? "Original" : kReferenceFile,
                      !reordered || removed, reordered);
        if (!removed) reference_row(p, c, 183, "[3]", reordered ? kReferenceFile : "Original", reordered, !reordered);
        if (t < 0.65f) cursor(p, kPanelX + 90, 215, color(c.accent));
        else if (!removed) cursor(p, kPanelX + 155, 159, color(c.accent));
        p.text(kPanelX, 252, removed ? "1 reference remains" : "Drop more files here", color(c.text_secondary), 12);
    }
    caption(p, c, !added ? "1 / + From layer adds a reference to an existing layer" : !reordered ?
                   "2 / Move Image 3 up to make it Image 2" : !removed ?
                   "3 / Trash removes the layer reference, not the document layer" : "4 / Blue cabin is Image 2 again; the number follows the order");
}

void reference_edit_scene(const Painter& p, const ui_theme::Palette& c, float t) {
    const bool done = t >= 0.86f;
    if (done) {
        editor_chrome(p, c, Icon::SquareDashed);
        landscape(p, kArtwork, {true, true, false});
        layers(p, c, "Change", true);
        p.border(kCabinMark, color(c.success), 2);
        caption(p, c, "5 / Switch to Layers: the cabin matches Image 2; the original remains");
        return;
    }
    workspace_chrome(p, c, Icon::SquareDashed, {});
    const bool change_selected = t >= 0.36f;
    one_reference(p, c, change_selected, t >= 0.55f && t < 0.70f);
    marked(p, workspace_mark(kCabinMark), t, c);
    if (t >= 0.20f && !change_selected) {
        floating_verbs(p, c, 96, 72, TutorialScene::change);
        cursor(p, 344, 86, color(c.accent));
    }
    if (change_selected && t < 0.77f) {
        const bool typed = t >= 0.47f;
        prompt_box(p, c, kPrompt, "Change (instruction)", typed ? "Match the cabin in Image 2." : "", "", t >= 0.70f);
        if (t < 0.55f) cursor(p, 128, 194, color(c.accent));
        else if (t < 0.70f) cursor(p, kPanelX + 9, 192, color(c.accent));
        else cursor(p, kPrompt.x + 42, kPrompt.y + 88, color(c.accent));
    } else if (t >= 0.77f) {
        label(p, {100, 254, 236, 27}, "AI working...", c, true);
        p.fill({kWorkspacePanel.x, 70, kWorkspacePanel.w, 51}, color(c.base), 2);
        p.text(kPanelX, 77, "AI: Change", color(c.text), 14);
        p.text(kPanelX, 98, "working: inpaint-replace", color(c.text_secondary), 12);
        label(p, {kPanelX + 176, 92, 81, 25}, "Cancel", c, false);
    }
    caption(p, c, t < 0.20f ? "1 / Mark only the cabin; keep AI Workspace visible" :
                   t < 0.36f ? "2 / Click Change in the floating selection bar" :
                   t < 0.55f ? "3 / Tell the AI what to borrow from Image 2" :
                   t < 0.70f ? "4 / Verify Send additional references and the included count" :
                   "4 / Click Run in the floating prompt");
}

void ai_jobs_scene(const Painter& p, const ui_theme::Palette& c, float t) {
    if (t > 0.83f) {
        editor_chrome(p, c, Icon::Move);
        landscape(p, kArtwork, {true, true, false});
        layers(p, c, "Generated image", true);
        caption(p, c, "4 / The result is a layer; Undo can remove the generated image");
        return;
    }
    workspace_chrome(p, c, Icon::Move, {});
    p.text(kPanelX, 77, "AI: Generate", color(c.text), 14);
    p.text(kPanelX, 98, "Example model | 1024 x 576", color(c.text_secondary), 12);
    p.text(kPanelX, 117, "~30 s (example estimate)", color(c.text_secondary), 12);
    if (t < 0.25f) {
        p.border({kPanelX - 4, 73, kPanelW + 8, 63}, color(c.accent), 3);
        caption(p, c, "1 / Review the requested size, model and estimated time");
    } else if (t < 0.48f) {
        p.fill({79, 117, 330, 119}, color(c.raised), 4);
        p.border({79, 117, 330, 119}, color(c.border_strong), 4);
        p.text(91, 129, "Switch model?", color(c.text), 17);
        p.text(91, 155, "The server is running another model.", color(c.text_secondary), 13);
        label(p, {91, 193, 128, 28}, "Run anyway", c, true);
        label(p, {227, 193, 91, 28}, "Cancel", c, false);
        cursor(p, 155, 207, color(c.accent));
        caption(p, c, "2 / If asked, confirm the model switch or Cancel");
    } else {
        char elapsed[64];
        std::snprintf(elapsed, sizeof(elapsed), "working: new-image  %d s",
                      static_cast<int>(30 * ramp(t, 0.48f, 0.83f)));
        p.text(kPanelX, 152, elapsed, color(c.text), 12);
        label(p, {kPanelX + 176, 146, 81, 27}, "Cancel", c, true);
        p.text(kPanelX, 190, "Elapsed time, not a percent-complete estimate", color(c.text_secondary), 11);
        caption(p, c, "3 / Watch the status; Cancel stops a running request");
    }
}

} // namespace noise::app::tutorial_art
