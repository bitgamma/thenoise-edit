// SPDX-License-Identifier: Apache-2.0
#include "ai/compose.h"

#include "ai/colour_match.h"
#include "ai/edge_alignment.h"
#include "core/blur.h"
#include "core/register.h"
#include "core/resample.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace noise::ai {
namespace {

// A measurement in a message a person reads: enough digits to compare against a threshold, none to
// pretend at.
std::string px(double value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.2f", value);
    return text;
}

// A crop edge is locked only where there are pixels outside it that never went into the request.
// At a canvas edge there are none, and locking there would open a strip of unpasted original in the
// middle of the picture to protect nothing.
struct LockBand {
    int px = 0;
    bool left = false;
    bool right = false;
    bool up = false;
    bool down = false;

    bool holds(int x, int y, Rect crop) const {
        if (px <= 0) {
            return false;
        }
        return (left && x - crop.x < px) || (right && crop.right() - x <= px) ||
               (up && y - crop.y < px) || (down && crop.bottom() - y <= px);
    }
};

LockBand lock_band(Rect crop, Extent canvas, int px) {
    return LockBand{px, crop.x > 0, crop.right() < canvas.w, crop.y > 0, crop.bottom() < canvas.h};
}

// The coverage the blend will use, in the crop's own coordinates: the selection softened by the
// feather, then emptied in the lock band. This is the only thing that says how far a write reaches;
// a second mask for "how far the destination may be written" used to be multiplied in here and went
// with the destination that needed it - an answer now always lands on its own empty layer, where
// every pixel exists.
//
// The feather is computed over the crop and not the canvas because the selection cannot reach past
// the crop - the plan grew the crop around its bounds - so a crop-sized blur sees exactly the same
// coverage and costs the crop.
Mask paste_coverage(const Mask& selection, const Image& reference, Rect crop,
                    int feather_px, int lock_band_px) {
    Mask soft = feathered_mask(selection, feather_px);
    const LockBand band = lock_band(crop, reference.size(), lock_band_px);
    for (int y = 0; y < crop.h; ++y) {
        auto row = soft.row(y);
        for (int x = 0; x < crop.w; ++x) {
            auto& value = row[static_cast<std::size_t>(x)];
            const int px = crop.x + x;
            const int py = crop.y + y;
            if (band.holds(px, py, crop)) {
                value = kMaskOut;
            } else if (reference.at(px, py)[3] == 0) {
                value = std::max(value, selection.coverage(x, y));
            }
        }
    }
    return soft;
}

int difference_at(const Image& patch, const Image& context, int x, int y) {
    const auto* a = patch.at(x, y);
    const auto* b = context.at(x, y);
    return std::max({std::abs(a[0] - b[0]), std::abs(a[1] - b[1]), std::abs(a[2] - b[2])});
}

int edge_feather(const Image& patch, const Image& context, const Mask& selection,
                 const Mask& soft, int radius) {
    constexpr int kMinFringe = 64;
    constexpr double kNearMatch = 3;
    constexpr double kDominance = 2;
    constexpr int kNeighbours[][2]{{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    int edges = 0, tight = 0;
    double inside = 0, outside = 0;
    int count = 0;
    double error = 0;
    for (int y = 0; y < patch.size().h; ++y) {
        for (int x = 0; x < patch.size().w; ++x) {
            if (!soft.coverage(x, y)) {
                continue;
            }
            if (patch.at(x, y)[3] != 255 || context.at(x, y)[3] != 255) {
                return radius;
            }
            if (selection.coverage(x, y)) {
                continue;
            }
            ++count;
            const double difference = difference_at(patch, context, x, y);
            error += difference;
            // Compare changes *across* the cut. A replacement set back from
            // it is not evidence for a hard edge, even within the blur radius.
            for (const auto& [dx, dy] : kNeighbours) {
                const int u = x + dx, v = y + dy;
                const int selected = selection.coverage(u, v);
                if (!selected || !soft.coverage(u, v)) {
                    continue;
                }
                const int change = difference_at(patch, context, u, v);
                ++edges;
                inside += change;
                outside += difference;
                const double visible = double(change * selected) / kMaskIn;
                tight += visible > kDominance * std::max(kNearMatch, difference);
            }
        }
    }
    // A pin-sized edit may not have 64 fringe pixels even with ample context.
    // Require a matching fringe at least as large as the edit in that case.
    const bool near = error <= kNearMatch * count;
    if (count == 0 || (count < kMinFringe &&
                       (!near || static_cast<std::size_t>(count) < selection.covered()))) {
        return radius;
    }
    // A large change confined to the inside is evidence of a tight edit.
    // Conversely, don't import a repainted neighbour across a matching cut.
    if (error == 0 || tight > edges / 2 ||
        (inside <= kNearMatch * edges && outside > kDominance * kNearMatch * edges)) {
        return 0;
    }
    return near ? 1 : radius;
}

// The same coverage in document pixels, which is what `restrict_to` indexes.
Mask in_document(const Mask& crop_coverage, Extent canvas, Rect crop) {
    std::vector<std::uint8_t> plane(static_cast<std::size_t>(canvas.w) *
                                        static_cast<std::size_t>(canvas.h),
                                    kMaskOut);
    for (int y = 0; y < crop.h; ++y) {
        std::copy(crop_coverage.row(y).begin(), crop_coverage.row(y).end(),
                  plane.begin() + static_cast<std::ptrdiff_t>(
                                      (static_cast<std::size_t>(crop.y + y) *
                                       static_cast<std::size_t>(canvas.w)) +
                                      static_cast<std::size_t>(crop.x)));
    }
    return Mask::from_plane(canvas, std::move(plane)).value();
}

}  // namespace

double mean_thickness_px(const Mask& coverage) {
    double perimeter = 0.0;
    for (const MaskRun& run : coverage.boundary()) {
        perimeter += static_cast<double>(run.to - run.from);
    }
    if (perimeter <= 0.0) {
        return 0.0;  // nothing covered has no width
    }
    return 2.0 * coverage.area() / perimeter;
}

int auto_feather_radius(const Mask& coverage) {
    const int radius =
        static_cast<int>(std::lround(mean_thickness_px(coverage) / kAutoFeatherThicknessDivisor));
    return std::clamp(radius, kAutoFeatherMinPx, kAutoFeatherMaxPx);
}

namespace {
ComposeReport compose_impl(Image& target, Mask* layer_mask, const Image& reference,
                           const Image& result, const RegionPlan& plan, const Mask& coverage,
                           const CompositePolicy& policy) {
    ComposeReport report;
    report.result_dims = result.size();
    report.answered_as_requested = result.size() == plan.requested;

    if (result.empty()) {
        report.refusal = "the answer is empty; the plan asked for " + describe(plan.requested);
        return report;
    }
    if (target.empty()) {
        report.refusal = "the image being composed into is empty";
        return report;
    }
    if (reference.size() != target.size()) {
        report.refusal = "the reference is " + describe(reference.size()) + " and the destination is " +
                         describe(target.size()) + "; drift is measured pixel against pixel, so they "
                         "must be the same size";
        return report;
    }
    if (!plan.crop.inside(target.size())) {
        report.refusal = "plan crop " + describe(plan.crop) + " is not inside the " +
                         describe(target.size()) + " image it is being landed on";
        return report;
    }
    if (!coverage.sized()) {
        report.refusal =
            "the coverage mask has no pixels: nothing was selected, so nothing is composed";
        return report;
    }
    if (coverage.size() != target.size()) {
        report.refusal = "the coverage mask is " + describe(coverage.size()) + " and the image is " +
                         describe(target.size()) + "; both are document pixels and must agree";
        return report;
    }
    if (intersect(coverage.bounds(), plan.crop).empty()) {
        report.refusal = "the coverage mask, which covers " + describe(coverage.bounds()) +
                         ", reaches nowhere inside the plan crop " + describe(plan.crop);
        return report;
    }

    const Rect crop = plan.crop;
    report.area = crop;
    report.feather_px = policy.feather_px.has_value()
                            ? std::max(0, policy.feather_px.value())
                            : auto_feather_radius(coverage);

    // Two different originals: what the answer is blended onto (the destination's own pixels) and what
    // it has to match in colour (the document it was compiled from). They are only the same image when
    // the answer lands on the layer it came from, which is no longer what happens.
    const Image original = target.region(crop);
    const Image context = reference.region(crop);
    const Mask selection = coverage.region(crop);
    Mask crop_mask = paste_coverage(selection, reference, crop, report.feather_px, policy.lock_band_px);

    Image patch = resample_lanczos3(result, Extent{crop.w, crop.h});

    // The engine re-renders the pixels it was told to keep, at its own scale. What that scale is comes
    // from the ring the answer has to agree with: the feather is its own soft weight, and the region
    // the model was asked to change carries no weight because it changed there on purpose. Landing by
    // a map that does not hold is worse than not landing by one, so the map has to beat doing nothing
    // on the very pixels it was measured on.
    // Feather and crop locks may reduce coverage *inside* the edit. That
    // doesn't turn a pixel sent for replacement into registration evidence.
    Mask locked = crop_mask;
    for (int y = 0; y < crop.h; ++y) {
        auto row = locked.row(y);
        const auto selected = selection.row(y);
        for (std::size_t x = 0; x < row.size(); ++x) {
            row[x] = selected[x] ? kMaskOut : static_cast<std::uint8_t>(kMaskIn - row[x]);
        }
    }
    const AlignmentMeasurement fit = measure_alignment(context, patch, locked);
    report.alignment_scatter_px = fit.scatter_px;
    report.alignment_cells_used = fit.cells_used;
    report.alignment_cells_total = fit.cells_total;
    report.surround_disagreement_px =
        alignment_disagreement(context, patch, locked).value_or(0.0);
    report.surround_disagreement_landed_px = report.surround_disagreement_px;
    if (!fit.measured) {
        report.alignment_note = "not measured: " + fit.refusal;
    } else {
        // Both fits the cells support, and the surround picks between them: the trimmed one where the
        // cells that refused the first were local warp, the whole one where they were leverage.
        const Alignment proposals[] = {fit.alignment, fit.robust};
        const Landing landing = best_landing(context, patch, locked, proposals);
        report.surround_disagreement_landed_px = landing.disagreement;
        // Cells that scatter by more than the whole window they were searched in are not describing one
        // map at all. Anything narrower is not a refusal: whether a map is worth landing is what the
        // locked surround below answers, and a scatter threshold cannot answer it - a real photograph
        // with local misregistration inside a global drift carries both at once.
        if (fit.scatter_px > kAlignmentTranslationSpanPx) {
            report.alignment_note =
                "measured and refused: the cells disagree with a single map by " + px(fit.scatter_px) +
                " px, further apart than the " + std::to_string(kAlignmentTranslationSpanPx) +
                " px window they were searched in, so no map describes them";
        } else if (report.surround_disagreement_px - landing.disagreement <
                   std::max(kAlignmentMinSurroundPx,
                            report.surround_disagreement_px * kAlignmentMinSurroundGain)) {
            report.alignment_note = "measured and refused: landing by it takes the surround from " +
                                    px(report.surround_disagreement_px) + " to " +
                                    px(landing.disagreement) +
                                    ", which is not enough to call a map";
        } else {
            patch = resample_lanczos3_affine(patch, landing.alignment);
            report.alignment = landing.alignment;
            report.alignment_applied = !alignment_is_identity(landing.alignment);
            report.alignment_note =
                (report.alignment_applied ? "measured, " : "measured and refused, ") + landing.note;
        }
    }

    if (policy.colour_match) {
        locked.invert();
        report.colour_corrected = colour_match_drift(patch, context, locked);
    }

    if (crop.w >= kAlignmentMinFramePx && crop.h >= kAlignmentMinFramePx &&
        report.surround_disagreement_px >= kAlignmentMinSurroundPx) {
        const int supported = align_edge(patch, context, selection);
        if (supported) {
            report.alignment_note += "; residual edge shifts at " + std::to_string(supported) + " places";
        }
    }
    if (!policy.feather_px) {
        const int radius = edge_feather(patch, context, selection, crop_mask, report.feather_px);
        if (radius != report.feather_px) {
            report.feather_px = radius;
            crop_mask = paste_coverage(selection, reference, crop, radius, policy.lock_band_px);
        }
    }

    report.coverage = in_document(crop_mask, target.size(), crop);
    target.blit(patch, crop.x, crop.y);
    if (layer_mask != nullptr) {
        *layer_mask = report.coverage;
    } else {
        restrict_to(report.coverage, crop, original, crop, target);
    }

    for (int y = 0; y < crop.h; ++y) {
        for (int x = 0; x < crop.w; ++x) {
            if (crop_mask.coverage(x, y) > 0 &&
                std::memcmp(target.at(crop.x + x, crop.y + y), original.at(x, y), kChannels) != 0) {
                ++report.pixels_changed;
            }
        }
    }
    report.composed = true;
    return report;
}
}  // namespace

ComposeReport compose_result(Image& target, const Image& reference, const Image& result,
                             const RegionPlan& plan, const Mask& coverage,
                             const CompositePolicy& policy) {
    return compose_impl(target, nullptr, reference, result, plan, coverage, policy);
}

ComposeReport compose_editable_result(Image& target, Mask& layer_mask,
                                     const Image& reference, const Image& result,
                                     const RegionPlan& plan, const Mask& coverage,
                                     const CompositePolicy& policy) {
    return compose_impl(target, &layer_mask, reference, result, plan, coverage, policy);
}

}  // namespace noise::ai
