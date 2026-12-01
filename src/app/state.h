// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "app/ai_intent.h"
#include "app/ai_session.h"
#include "app/ants.h"
#include "app/ai_verbs.h"
#include "app/new_document.h"
#include "app/pointer.h"
#include "app/selection_edit.h"
#include "app/tutorial.h"

#include "core/brush.h"
#include "core/document.h"
#include "io/zip.h"
#include "core/geom.h"
#include "core/image.h"
#include "io/config.h"
#include "platform/file_dialog.h"

#include <array>
#include <cstdio>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <optional>
#include <string>
#include <vector>

namespace noise {

// The one home for view-navigation constants: nothing else may restate them.
struct ViewPolicy {
    double min_fit_fraction;
    double max_scale;
    double wheel_step;
    int fit_margin_px;
    int overpan_px;
};
inline constexpr ViewPolicy kViewPolicy{0.05, 64.0, 1.10, 16, 48};
inline constexpr double kDefaultLayerPanelUpperRatio = 0.46;

inline constexpr const char* kAppVersion = "0.0.0-m0";
inline constexpr const char* kWindowTitle = "noise-edit";

// A rectangle in framebuffer pixels. Not `Rect`: that one counts document pixels, and these two are
// compared against different things all day.
struct ScreenRect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;

    bool empty() const { return w <= 0.0f || h <= 0.0f; }
};

// One layer's card in the panel: the bordered box that owns its controls, and every control's box, so a
// driver presses what the app drew instead of remembering a layout. The rects are reported whether or not
// the control can be pressed, and no two of them may overlap - the item ImGui submitted first for a point
// is the one that gets it, so an overlapping control is a dead one.
struct LayerCard {
    int index = 0;
    std::string name;
    bool active = false;
    bool visible = true;
    bool editing_pixels = false;
    bool editing_mask = false;
    ScreenRect box{};
    ScreenRect visibility{};
    ScreenRect title{};
    // The layer's own pictures, where the card drew them. Empty when there was nothing to draw, which
    // is what makes "the thumbnail is the layer" a claim a driver can check rather than assume.
    ScreenRect picture{};
    ScreenRect mask_picture{};
    ScreenRect move_up{};
    ScreenRect move_down{};
    ScreenRect merge{};
    ScreenRect opacity{};
    ScreenRect mode{};
    // `Scale` on the card's own row, or the field it becomes while a factor is being typed into it. There
    // is no `can_scale`: whether a factor fits is a question about the picture's bounds, and answering it
    // per card per frame would scan every layer's pixels to light a button. The command answers it, with
    // the largest factor that does fit, when the number is offered.
    ScreenRect scale{};
    bool can_move_up = false;
    bool can_move_down = false;
    bool can_merge = false;
    // The card's name is being typed rather than shown. The field stands in place of the name, so the box
    // alone cannot tell a driver whether the card is showing a name or waiting for one.
    bool renaming = false;
    // And the same for the factor: the button and the field share one box.
    bool scaling = false;
};

// An edge slider always represents a position relative to one unchanged mask. Keeping that
// mask per layer makes +10 followed by -10 exact, including after another layer was selected.
struct EdgeAdjustment {
    Mask baseline;
    std::uint64_t known_revision = 0;
    int shift = 0;
    int feather = 0;
    int default_feather = 0;
    int shift_min = -50;
    int shift_max = 50;
    int feather_min = 0;
    int feather_max = 50;
    int drag_start_shift = 0;
    int drag_start_feather = 0;
};

// Canvas form values are only applied through commands. Edge slider state is session-local;
// the actual mask always lives on its layer, even after changing layers or saving the document.
struct ImageSizeForm {
    bool whole_stack = false;
    Extent source{};
    std::uint64_t source_revision = 0;
    int width = 0;
    int height = 0;
    bool lock_aspect = true;
    bool use_for_next_edit = false;
    std::string model;
    std::string resize_error;
    std::string upscale_error;
    std::string deferred_error;
};

struct DeferredUpscale {
    Extent source{};
    Extent target{};
    std::uint64_t document_epoch = 0;
};

struct CanvasForm {
    Extent source{};
    std::uint64_t source_revision = 0;
    int width = 0;
    int height = 0;
    int anchor = 4;
    bool mark_added = true;
    Rect crop{};
    std::uint64_t edge_epoch = 0;
    std::unordered_map<std::uint64_t, EdgeAdjustment> edge_adjustments;
    std::uint64_t edge_preview_layer = 0;
    std::string error;
    std::string edge_error;
};

// A card's inline field: its pending name or scale factor belongs to the panel, not the document.
struct InlineField {
    std::uint64_t layer = 0;  // 0: no card holds a field
    bool just_opened = false;
    std::array<char, kLayerNameMaxChars + 1> text{};
};

// The row of controls pinned below the cards: the ones that answer to the stack rather than to a layer.
// Their boxes are reported so a driver presses the button instead of the command it stands in for - the
// claim being that the panel works, not that the command table does. `list` is the scrolling region they
// are pinned against: a card outside it is a card a person has to wheel to.
struct LayerPanelControls {
    ScreenRect list{};
    ScreenRect add{};
    ScreenRect remove{};
    ScreenRect flatten{};
    // The mask section's two doorways, published because clicking them is the only way to test the
    // frame they live in: `Remove` changes the state the same frame's own text is drawn from.
    ScreenRect mask_add{};
    ScreenRect mask_remove{};
    bool can_flatten = false;
    bool has_mask = false;
};

// The gesture the pointer is making, if any. The walk carries the dab spacing across events
// and the scratch holds the stroke's coverage, which is what lets a gesture painted frame by
// frame land on the same bytes as the same path painted in one go.
struct PointerStroke {
    bool active = false;
    Vec2 last{};
    std::size_t dabs = 0;
    DabWalk walk{0.0, false};
    StrokeScratch scratch;
    // Which of the layer's two planes this press writes, taken when the button went down. Held here
    // rather than read per event because the held-aside bytes are one plane's: a target switched
    // mid-drag would otherwise leave a gesture writing coverage into a snapshot of colour.
    LayerPlane plane = LayerPlane::pixels;
};

// The gesture the pointer is making with the move tool. The snapshot is the active layer as it was
// when the button went down, and every event redraws from it rather than from what the last event
// left behind: a gesture fed in point by point then lands on the same bytes as the same offset
// applied once, which is what makes it testable the way a stroke is. `placed` is where the content
// sat after the previous event, which is the half of the next dirty rectangle that has to be
// vacated as well as the half that has to be filled.
struct PointerMove {
    bool active = false;
    Vec2 origin{};
    int dx = 0;
    int dy = 0;
    std::size_t steps = 0;
    Image snapshot;
    Rect content{};
};

// The gesture the pointer is making with the selection tool. `path` and `rect` stay in document
// coordinates, so changing the view while tracing cannot change the shape being selected.
struct PointerSelection {
    bool active = false;
    Vec2 origin{};
    Rect rect{};
    SelectionGesture gesture = SelectionGesture::rectangle;
    MaskOp mode = kDefaultSelectionMode;
    std::vector<Vec2> path;
    Rect mask_bounds{};
};

struct ToolPaletteButton {
    std::string id;
    ScreenRect screen{};
};

struct TutorialControls {
    ScreenRect window{}, scene{}, heading{}, instruction{}, picker{}, previous{}, next{}, play{}, replay{}, close{}, scrub{};
};

struct AppState {
    Document doc;
    io::Theme ui_theme = io::Theme::dark;
    app::Tutorial tutorial;
    TutorialControls tutorial_controls;
    // The brush the next stroke uses, and the one the last stroke ran with: the status bar
    // and the wire read this, so a screenshot can be reproduced from the state alone.
    Brush brush = kBrushDefaults;
    Rgba8 color = kDefaultColor;
    std::string tool = kDefaultTool;
    // Selected layer plane. Cover/Un-cover and selection tools always edit the marked area; only
    // Brush/Eraser use this plane. The panel makes it explicit via the two thumbnails.
    LayerPlane edit_plane = LayerPlane::pixels;
    bool mask_overlay_visible = true;
    // How marked coverage is drawn: boundary, wash, or both.
    app::CoverageView coverage_view = app::CoverageView::both;
    // What the pointer overlay drew last frame, and the probe's force switch for the brush ring.
    app::PointerView pointer{};
    std::optional<bool> footprint_forced{};
    // The verb whose words the bar's popup is holding, if one is open. A verb that asks for nothing is
    // never in here: its button runs, and a popup for it would be an empty box.
    std::optional<app::VerbId> ask_verb;
    app::SelectionEdit selection_edit;
    // An ask to leave that unsaved work is holding. It is state rather than a dialog the window
    // remembers, so the wire sees the question and answers it the same way the button does.
    bool quit_pending = false;
    PointerStroke stroke;
    PointerMove move;
    PointerSelection select;
    ViewTransform view{{0, 0}, 1.0, {0.0, 0.0}};
    // Members of the .noise file that was opened which this build does not define, written
    // back unchanged on save so opening a newer file cannot delete what we cannot show.
    std::vector<io::ZipEntry> carried;
    // Where the app writes: captures, the wire endpoint file, the imgui layout. Set once
    // by the host so nothing in the command layer reaches for an ambient directory.
    std::string runtime_dir;
    // The AI path's tables, server and queue. `open_ai_session` fills it once the host has set
    // `runtime_dir`; every AI command reads it and nothing else constructs one.
    app::AiSession ai;
    // What the "Edit selection" panel is asking for. State rather than widget values: the panel and
    // `ai.intent` read one thing, so a screenshot, a wire reply and a click cannot disagree.
    app::AiIntent ai_intent;
    // The canvas content area, published by the host every frame it draws.
    Extent viewport{1, 1};
    // False until the host has published `viewport` once: before that the only extent on
    // hand is the framebuffer, and a fit measured against it latches the wrong scale.
    bool viewport_published = false;
    Extent framebuffer{1, 1};
    // Top-left of the canvas content area inside the framebuffer. View coordinates are
    // relative to it, so a capture needs it to place an image rect on screen.
    Vec2 canvas_origin{};
    // Where the verb bar was drawn this frame, in framebuffer pixels, width zero when there was no
    // mark to anchor it to. Published for the wire: a driver clicks the bar by reading this back
    // rather than by measuring a screenshot.
    ScreenRect verb_bar{};
    // Where the layers panel drew this frame: the panel's own box and one card per layer, top card
    // first, each with the box its visibility control occupies. A driver clicks what the app reports
    // rather than a coordinate it remembered from a screenshot.
    ScreenRect tool_palette_window{};
    ScreenRect tool_options_window{};
    std::vector<ToolPaletteButton> tool_option_controls{};
    std::vector<ToolPaletteButton> tool_palette_buttons{};
    ScreenRect ai_prompt_input{};
    ScreenRect ai_aspect_picker{};
    ScreenRect ai_style_picker{};
    std::vector<ToolPaletteButton> ai_aspect_options{};
    std::vector<ToolPaletteButton> ai_style_options{};
    ScreenRect layers_window{};
    bool layers_focus_requested = false;
    bool ai_workspace_open = true;
    bool ai_workspace_focus_requested = false;
    bool ai_workspace_visible = false;
    bool ai_workspace_docked = false;
    bool ai_workspace_settings_dirty = false;
    bool ai_workspace_placement_initialized = false;
    bool server_settings_open = false;
    ScreenRect ai_workspace_window{};
    // The panel's picture cache, read out of it each frame it draws: how many thumbnails it has had to
    // resample since the run started.
    std::uint64_t layer_thumb_rebuilds = 0;
    std::vector<LayerCard> layer_cards{};
    LayerPanelControls layer_panel{};
    double layer_panel_upper_ratio = kDefaultLayerPanelUpperRatio;
    bool layer_panel_settings_dirty = false;
    InlineField renaming{};
    InlineField scaling{};
    CanvasForm canvas_form{};
    ImageSizeForm image_size_form{};
    std::optional<DeferredUpscale> deferred_upscale;
    ScreenRect ai_references_rect{};
    std::uint64_t reference_thumb_rebuilds = 0;
    // And the same for the phrase box the bar opens, so a driver can read the box's own rect rather
    // than deriving it from the bar's.
    ScreenRect verb_ask{};
    std::uint16_t wire_port = 0;
    // Bumped once per presented frame: a wire client waits on it so captures and
    // assertions land on a frame the app actually drew.
    std::uint64_t frame = 0;
    // Published by the host each frame, in the units the queue stamps jobs with. A widget that says
    // "6 s" reads this rather than calling a clock, so a test can pin the sentence.
    double now = 0.0;
    // How many times an upload has been prepped and PNG-encoded this run. Reading the AI action must not
    // move it; `ai.preview` and a run must. It is a number rather than a log line because the claim
    // "choosing not to run costs nothing" has to be assertable.
    std::uint64_t upload_encodes = 0;
    // Bumped when a *different* document becomes the open one (`doc.new`, `doc.open`). A job carries the
    // epoch it was queued under and its answer lands only in that document: "the answer lands by
    // itself" cannot mean "into whatever file is open when the model finally answers", and it must not
    // mean "twice".
    std::uint64_t document_epoch = 0;
    // Wall time of the last presented frame, as the compositor reported it.
    double frame_ms = 0.0;
    // A fit asked for before there was a canvas to measure against waits here; the host
    // applies it on the first frame whose viewport can hold the document.
    bool fit_pending = false;
    // Vertices the last frame's UI demanded, against the ceiling it was staged into.
    // Past the ceiling ImGui drops draw commands, so this is what to read when the screen
    // is missing pieces rather than broken.
    app::AntOverlay ants;
    std::uint64_t ui_vertices = 0;
    std::uint64_t ui_vertex_limit = 0;

    // The dialog between a launch and a document: New, and at launch also Open with the recent files.
    // State rather than an ImGui popup flag, so `app.state` says whether the app is waiting for a
    // person and a driver can put the door there or take it away.
    app::FrontDoor front_door = app::FrontDoor::closed;
    app::NewDocumentForm new_document;

    // A picker request may originate in the UI or debug-wire thread. The native
    // ImGui dialog consumes it on the frame thread; the browser uses its JS callback.
    std::mutex pick_mutex;
    bool pick_running = false;
    std::string pick_title;
    std::optional<platform::PickResult> pick_answer;
    // Which file set an open pick belongs to, whether its answer still needs routing, and what to say
    // about it where the buttons are. The pick's own record rather than the widget's, so a pick asked
    // for over the wire is not silently dropped.
    std::string pick_set;
    bool pick_needs_route = false;
    std::string pick_note;
#ifndef __EMSCRIPTEN__
    std::optional<platform::PickRequest> pick_request;
#endif

    // True while the pointer is inside a gesture of any tool. The host ends the gesture on the
    // button release through this, so a new tool has one place to be counted in and cannot leave
    // the button held by being forgotten in a condition elsewhere.
    bool gesturing() const { return stroke.active || move.active || select.active; }

    bool editing_mask() const {
        return !doc.empty() && edit_plane == LayerPlane::mask && active_layer().mask.has_value();
    }

    bool painting_mask() const {
        return editing_mask() && tool_action(tool) == ToolAction::paint;
    }

    void reconcile_edit_plane() {
        if (edit_plane == LayerPlane::mask && !editing_mask()) {
            edit_plane = LayerPlane::pixels;
        }
    }

    // The layer a write, a mask or a refusal is about.
    const Layer& active_layer() const {
        return doc.layer(static_cast<std::size_t>(doc.active()));
    }
};

// Whether a card is holding a field someone is typing into. ImGui's own "capture the keyboard" flag is
// one frame behind on the frame a field is re-armed - which is the frame a person presses Escape on after
// a refusal - and a key that slips past this gate is the app's quit key while a name or a factor is half
// typed. Both gates are asked, because either one alone lets the key through.
inline bool typing_in_layer_field(const AppState& state) {
    return state.renaming.layer != 0 || state.scaling.layer != 0;
}

// Open `field` on `index`'s card with `seed` in it, and close it rather than opening it on a card that is
// not in the stack. One seeding rule, because two doors that each decided what a field starts with would
// disagree about a value nobody has typed yet.
inline void begin_layer_field(InlineField& field, const Layer& layer, const char* seed) {
    field.layer = layer.id;
    field.just_opened = true;
    std::snprintf(field.text.data(), field.text.size(), "%s", seed);
}

// The layer `index` means in the open document, or nothing when there is no document or the index is
// outside the stack: a field that opened on a card that is not there would rename, or scale, the wrong
// picture.
inline const Layer* card_layer(const AppState& state, int index) {
    if (state.doc.empty() || index < 0 ||
        static_cast<std::size_t>(index) >= state.doc.layers().size()) {
        return nullptr;
    }
    return &state.doc.layer(static_cast<std::size_t>(index));
}

// Put the name field on `index`'s card, seeded with what the layer is called. The card's double-click and
// `layer.rename.begin` - so `F2`, so the wire - both come through here.
inline void begin_layer_rename(AppState& state, int index) {
    state.renaming = InlineField{};
    if (const Layer* const layer = card_layer(state, index)) {
        begin_layer_field(state.renaming, *layer, layer->name.c_str());
    }
}

// Put the factor field on `index`'s card, seeded with the size the picture already is. The `Scale` button
// is the only door into it: a factor is a number, and `F2` belongs to the name.
inline void begin_layer_scale(AppState& state, int index) {
    state.scaling = InlineField{};
    if (const Layer* const layer = card_layer(state, index)) {
        begin_layer_field(state.scaling, *layer, "1");
    }
}

}
