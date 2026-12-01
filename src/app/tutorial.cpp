// SPDX-License-Identifier: Apache-2.0
#include "app/tutorial.h"

#include <array>
#include <cmath>

namespace noise::app {
namespace {

constexpr std::array kChapters{
    TutorialChapter{TutorialScene::start, "Start with an idea", "File > New... / Open...",
        "Choose a canvas size and style. Add a prompt to create an image, or leave it empty for a blank canvas. Open a file to edit an existing image.",
        "Recent files and Browse files... are available from Welcome.", 8.0},
    TutorialChapter{TutorialScene::workspace, "Find your way around", "Canvas / Tools / Layers / AI Workspace",
        "Scroll over the canvas to zoom, right-drag to pan, and use View > Fit Image to reset the view. The tool rail is on the left; Layers and Tool Settings are on the right.",
        "Use the dock tabs to switch panels. Window > AI Workspace brings the AI tab forward.", 8.0},
    TutorialChapter{TutorialScene::server_connection, "Connect to TheNoise Server", "Native editor > Window > AI Workspace",
        "Open Server settings from Welcome or AI Workspace. Enter the URL of a running TheNoise server (Lemonade), and its API key if required. Press Save & Connect; a green dot confirms the connection.",
        "The URL is remembered, the key stays in this session. Use Connect to retry; normal editing also works offline. AI requires the native editor.", 14.0},
    TutorialChapter{TutorialScene::ai_workspace, "Generate an image", "Window > AI Workspace > Generate image",
        "With a connected server and a document open, scroll to Generate image, write a prompt, choose an available style and aspect ratio, then press Generate.",
        "If generation is unavailable, check the connection and the available models. Normal editing works offline.", 10.0},
    TutorialChapter{TutorialScene::selection, "Mark exactly what to change", "Tools > Rectangle / Ellipse / Lasso",
        "Draw around the subject. Cover and Un-cover refine the mark with a brush. With Lasso, Shift adds and Alt subtracts. Select > None clears the mark.",
        "The floating Heal / Remove / Fill / Change bar acts on the temporary mark, not a layer mask.", 9.0},
    TutorialChapter{TutorialScene::paint, "Paint and erase", "Layers > Tool Settings / Tools > Brush / Eraser",
        "Add a layer and paint on its pixels. Expand Tool Settings below Layers to adjust size, hardness, opacity, flow and color. Eraser removes pixels from the active layer.",
        "Use Move to reposition a layer. Keep paint separate from the original.", 8.0},
    TutorialChapter{TutorialScene::heal, "Repair a small blemish", "Marked area > Heal",
        "Mark a scratch or seam with a little surrounding texture and press Heal in the floating bar. No prompt is needed.",
        "Heal reconstructs the marked texture. For taking out an entire object, use Remove instead.", 7.0},
    TutorialChapter{TutorialScene::remove, "Remove an unwanted object", "Marked area > Remove",
        "Mark the unwanted tree, including its edges, and press Remove in the floating bar. The AI reconstructs the background; no prompt is needed.",
        "Local results land on a new layer. Outside the marked area and feather, pixels stay unchanged.", 8.0},
    TutorialChapter{TutorialScene::change, "Change one thing", "Marked area > Change > Run",
        "Mark the cabin, click Change in the floating bar, type 'Make the cabin blue' in the prompt box, then press Run.",
        "Describe the desired change; the rest of the picture stays protected in a normal local edit.", 9.0},
    TutorialChapter{TutorialScene::fill, "Add something new", "Marked area > Fill > Run",
        "Mark the space where something should appear. Click Fill, describe it (for example 'A small sailboat'), and press Run.",
        "Leave a little surrounding space for a natural fit; the result remains editable.", 8.0},
    TutorialChapter{TutorialScene::blend, "Bring an image into the scene", "File > Insert Image as Layer... / AI Workspace > Blend",
        "Insert an image as a layer (or drop it on the canvas). Move it into place and use Scale layer on its card. With that layer active, open AI Workspace, scroll to Layer AI and press Blend.",
        "Blend harmonizes the pasted layer with its surroundings and does not ask for a prompt.", 10.0},
    TutorialChapter{TutorialScene::references, "Add an AI reference image", "Window > AI Workspace > AI References > Add images",
        "Open AI Workspace. Under AI References, click Add images and choose a PNG, JPEG or WebP file. The thumbnail appears as Image 2; Image 1 is your working document.",
        "On desktop, drop files on AI References to add more. Unlike a drop on the canvas, this does not create layers.", 11.0},
    TutorialChapter{TutorialScene::reference_sources, "Organize reference images", "AI Workspace > AI References > + From layer",
        "Use + From layer to reference a document layer, or add another file. The arrow buttons reorder the images; the trash button removes a reference, not a document layer.",
        "Layer references track the source while it exists. References are session-only. Image numbers follow their current order.", 10.0},
    TutorialChapter{TutorialScene::reference_edit, "Use Image 2 in a local edit", "AI Workspace + marked area > Change > Run",
        "Mark the cabin, open Change and type 'Match the cabin in Image 2.' Before Run, check Send additional references in AI Workspace and verify the included count.",
        "Change and Fill include references by default; Heal, Remove and Blend do not. Recheck after switching verbs; an unsupported endpoint cannot send them.", 13.0},
    TutorialChapter{TutorialScene::ai_jobs, "Check, run and monitor AI jobs", "AI Workspace / Status / Layers",
        "Check model and request size in AI Workspace. A Generate or Blend model switch may ask for Run anyway. Watch working status and use Cancel to stop a running request.",
        "If a request fails, read the status or Log and fix the cause. Successful edits appear as layers; Undo can remove them.", 10.0},
    TutorialChapter{TutorialScene::layers, "Keep edits reversible", "Layers / Edit > Undo / Redo",
        "Select a layer, toggle its eye to compare, adjust opacity or blend mode, and reorder layers with the arrows. Edit > Undo and Redo step through editing history.",
        "Merge Down and Flatten Image combine layers. Save a layered .noise document first if you need to keep them separate.", 9.0},
    TutorialChapter{TutorialScene::mask, "Fine-tune a layer mask", "Layers > Mask / Layer > Mask > Adjust Layer Edge...",
        "Add a mask (or use Select > To Layer Mask). Click the mask thumbnail: Brush reveals, Eraser hides without deleting color. Adjust Grow / shrink and Feather.",
        "Select > From Layer Mask reuses a mask as a mark. Click the pixel thumbnail to paint color again.", 10.0},
    TutorialChapter{TutorialScene::framing, "Extend the scene", "Image > Canvas Size... > Resize & Fill...",
        "Increase the canvas width or height and select an anchor to keep the original in place. Resize & Fill... marks the added area and opens the Fill prompt; press Run to extend the scene.",
        "Canvas Size changes the frame, not the scale of the original pixels.", 10.0},
    TutorialChapter{TutorialScene::crop, "Crop to a new composition", "Image > Crop... / Rotate",
        "Mark the desired rectangle, then choose Crop to Selection. Or enter X, Y, Width and Height and press Crop to Rectangle. Image > Rotate turns the canvas by 90 degrees.",
        "Crop trims the frame without AI. Undo restores the previous geometry.", 8.0},
    TutorialChapter{TutorialScene::resize, "Resize without AI", "Image > Image Size...",
        "Enter target dimensions, keep the aspect ratio if desired, then choose Resize (Lanczos3). Enable Entire layer stack to keep individual layers editable at the new size.",
        "Unlike Canvas Size, Image Size resamples pixels. Without Entire layer stack it creates a resized composite version.", 8.0},
    TutorialChapter{TutorialScene::upscale, "Upscale and compare resolutions", "Image > Upscale... / Layers",
        "Choose a larger size, select an available AI Upscaler and press Upscale (AI). The model's native scale limits the size it can produce.",
        "Switch between the original and the new resolution in the version selector at the top of Layers. This is not a layer visibility toggle.", 10.0},
    TutorialChapter{TutorialScene::next_edit_size, "Combine an edit with a larger size", "Image > Upscale... > Next AI Edit",
        "Set a larger target, enable Use this size for the next AI edit, and press Set Next Edit Size. Then mark a region and run Change, Fill, Remove or Heal.",
        "This is a full-image generative edit at a new resolution, not a pixel-locked local edit. The original resolution remains available. Clear Next Edit Size cancels the setup.", 10.0},
    TutorialChapter{TutorialScene::export_image, "Save your work", "File > Save / Save As... / Export Image...",
        "Save a .noise document to keep its layers, masks and versions. Export PNG, JPEG or WebP to share a flat image.",
        "The tutorial is always available from Help. No example changes your document.", 7.0},
};

} // namespace

std::span<const TutorialChapter> tutorial_chapters() { return kChapters; }

double Tutorial::progress() const { return elapsed_ / kChapters[chapter_].seconds; }

bool Tutorial::at_end() const {
    return chapter_ + 1 == kChapters.size() && progress() >= 1.0;
}

void Tutorial::open() {
    if (open_) return;
    open_ = true;
    chapter_ = 0;
    elapsed_ = 0.0;
    playback_ = TutorialPlayback::chapter;
}

void Tutorial::close() {
    open_ = false;
    playback_ = TutorialPlayback::paused;
}

bool Tutorial::seek(std::size_t chapter) {
    if (!open_ || chapter >= kChapters.size()) return false;
    chapter_ = chapter;
    elapsed_ = 0.0;
    playback_ = TutorialPlayback::chapter;
    return true;
}

bool Tutorial::previous() { return chapter_ > 0 && seek(chapter_ - 1); }
bool Tutorial::next() { return seek(chapter_ + 1); }

bool Tutorial::play() {
    if (!open_) return false;
    if (at_end()) {
        chapter_ = 0;
        elapsed_ = 0.0;
    } else if (progress() >= 1.0) {
        elapsed_ = 0.0;
    }
    playback_ = TutorialPlayback::tour;
    return true;
}

bool Tutorial::replay() { return seek(chapter_); }

bool Tutorial::pause() {
    if (!open_) return false;
    playback_ = TutorialPlayback::paused;
    return true;
}

bool Tutorial::scrub(double progress) {
    if (!open_ || !std::isfinite(progress) || progress < 0.0 || progress > 1.0) return false;
    elapsed_ = progress * kChapters[chapter_].seconds;
    playback_ = TutorialPlayback::paused;
    return true;
}

void Tutorial::advance(double seconds) {
    if (!open_ || playback_ == TutorialPlayback::paused ||
        !std::isfinite(seconds) || seconds <= 0.0) return;
    while (seconds > 0.0) {
        const double remaining = kChapters[chapter_].seconds - elapsed_;
        if (seconds < remaining) {
            elapsed_ += seconds;
            return;
        }
        seconds -= remaining;
        elapsed_ = kChapters[chapter_].seconds;
        if (playback_ == TutorialPlayback::chapter || chapter_ + 1 == kChapters.size()) {
            playback_ = TutorialPlayback::paused;
            return;
        }
        ++chapter_;
        elapsed_ = 0.0;
    }
}

} // namespace noise::app
