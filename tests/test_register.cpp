// SPDX-License-Identifier: Apache-2.0
//
// Measuring how an answer has to be moved to sit back on the pixels it was made from. The claim
// under test is never "the estimator returns a number" but "the number is the map that was applied":
// a drift measured wrong is a composite warped the wrong way, which is worse than no measurement.

#include "test.h"

#include "core/image.h"
#include "core/mask.h"
#include "core/register.h"
#include "core/resample.h"

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

using namespace noise;

namespace {

constexpr Extent kFrame{640, 480};

// Structure in every cell the grid can produce: blocks, a diagonal, a swept frequency. A smooth
// gradient alone would let a wrong scale look right in most cells, which is exactly the bug class
// this file has to catch.
// Structure at a fixed pixel scale: the features stay the same size however big the frame is, so a
// large frame is not a soft, upsampled one.
Image content(Extent size) {
    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(size.w) *
                                   static_cast<std::size_t>(size.h) * kChannels);
    for (int y = 0; y < size.h; ++y) {
        for (int x = 0; x < size.w; ++x) {
            const int block = ((x / 37) + (y / 29)) & 1;
            const int diagonal = std::abs(x - y * 4 / 5) % 64 < 4 ? 240 : 0;
            const int sweep = 110 + static_cast<int>(80.0 * std::sin(x * (0.02 + y * 0.00025)) *
                                                         std::cos(y * 0.031));
            const std::size_t i = (static_cast<std::size_t>(y) * static_cast<std::size_t>(size.w) +
                                   static_cast<std::size_t>(x)) *
                                  kChannels;
            std::uint8_t* p = &rgba[i];
            p[0] = static_cast<std::uint8_t>(block ? sweep : 255 - sweep);
            p[1] = static_cast<std::uint8_t>((sweep + diagonal) / 2);
            p[2] = static_cast<std::uint8_t>(block ? 255 - diagonal : diagonal);
            p[3] = 255;
        }
    }
    return Image::from_rgba(size, rgba);
}

Mask locked_all() {
    Mask locked(kFrame);
    locked.fill(kMaskIn);
    return locked;
}

// The map that undoes `applied`: the frame centre stays put under a scale, so the inverse is
// (1/scale, -shift/scale) in the same parameterisation.
Alignment inverse_of(const Alignment& applied) {
    return Alignment{1.0 / applied.scale_x, 1.0 / applied.scale_y, -applied.shift_x / applied.scale_x,
                     -applied.shift_y / applied.scale_y};
}

void test_a_known_map_is_measured_back() {
    const Image context = content(kFrame);
    const Mask locked = locked_all();
    for (const Alignment& applied : {Alignment{1.02, 0.98, 3.0, -2.0},
                                     Alignment{0.97, 1.03, -4.0, 5.0},
                                     Alignment{1.0, 1.02, 0.0, 2.0},
                                     Alignment{1.03, 1.0, 1.0, 0.0}}) {
        const Image answer = resample_lanczos3_affine(context, applied);
        const AlignmentMeasurement got = measure_alignment(context, answer, locked);
        const Alignment want = inverse_of(applied);
        CHECK(got.measured);
        CHECK(got.refusal.empty());
        CHECK_NEAR(got.alignment.scale_x, want.scale_x, 0.004);
        CHECK_NEAR(got.alignment.scale_y, want.scale_y, 0.004);
        CHECK_NEAR(got.alignment.shift_x, want.shift_x, 0.6);
        CHECK_NEAR(got.alignment.shift_y, want.shift_y, 0.6);
        CHECK(got.scatter_px < 0.6);
        CHECK(got.cells_used >= 3);
        // Landing through the measured map has to be better than not landing at all, or the
        // convention is the other way round and every composite would be warped twice as far wrong.
        const double before = *alignment_disagreement(context, answer, locked);
        const double after = *alignment_disagreement(
            context, resample_lanczos3_affine(answer, got.alignment), locked);
        CHECK(after < before / 4.0);
    }
}

void test_no_drift_is_measured_as_none() {
    const Image context = content(kFrame);
    const AlignmentMeasurement got = measure_alignment(context, context, locked_all());
    CHECK(got.measured);
    // A bug in the sign, the axis or the centre of the map is orders of magnitude wider than this
    // band; the band itself is the estimator's sub-pixel floor, not an exact zero. The shift floor is
    // half a pixel: cells disagree by about that much and the fit splits the difference, which a
    // resample cannot show - and nothing lands by a map that does not improve the surround anyway.
    CHECK_NEAR(got.alignment.scale_x, 1.0, 0.002);
    CHECK_NEAR(got.alignment.scale_y, 1.0, 0.002);
    CHECK_NEAR(got.alignment.shift_x, 0.0, 0.5);
    CHECK_NEAR(got.alignment.shift_y, 0.0, 0.5);
    CHECK_NEAR(*alignment_disagreement(context, context, locked_all()), 0.0, 1e-9);
}

void test_the_region_that_was_redrawn_does_not_move_the_fit() {
    const Image context = content(kFrame);
    const Alignment applied{1.04, 1.04, 6.0, -4.0};
    Image answer = resample_lanczos3_affine(context, applied);
    const Rect redrawn{240, 180, 160, 120};
    for (int y = redrawn.y; y < redrawn.bottom(); ++y) {
        for (int x = redrawn.x; x < redrawn.right(); ++x) {
            std::uint8_t* p = answer.at(x, y);
            p[0] = 255 - p[0];
            p[1] = 255 - p[1];
            p[2] = 0;
        }
    }

    Mask locked = locked_all();
    locked.op(redrawn, MaskOp::subtract);

    const AlignmentMeasurement ignoring = measure_alignment(context, answer, locked);
    const Alignment want = inverse_of(applied);
    CHECK(ignoring.measured);
    CHECK_NEAR(ignoring.alignment.scale_x, want.scale_x, 0.004);
    CHECK_NEAR(ignoring.alignment.scale_y, want.scale_y, 0.004);
    CHECK_NEAR(ignoring.alignment.shift_x, want.shift_x, 0.6);
    CHECK_NEAR(ignoring.alignment.shift_y, want.shift_y, 0.6);
    // The peaks measured are capped by the buckets, not by how large the surround is: that is what
    // keeps a 6000-px crop as cheap as a 600-px one.
    CHECK(ignoring.cells_used <=
          kAlignmentBucketsPerAxis * kAlignmentBucketsPerAxis);
}

void test_a_refusal_names_the_count_that_failed() {
    const Image context = content(kFrame);

    Mask unlocked(kFrame);
    unlocked.fill(kMaskOut);
    const AlignmentMeasurement nothing = measure_alignment(context, context, unlocked);
    CHECK(!nothing.measured);
    CHECK(nothing.refusal.find("nothing is locked") != std::string::npos);

    const AlignmentMeasurement short_answer =
        measure_alignment(context, resample_lanczos3(context, Extent{320, 240}), locked_all());
    CHECK(!short_answer.measured);
    CHECK(short_answer.refusal.find("640x480") != std::string::npos);
    CHECK(short_answer.refusal.find("320x240") != std::string::npos);

    // Unrelated picture: no cell should be allowed to place it, and the refusal says how many tried.
    std::vector<std::uint8_t> other(
        static_cast<std::size_t>(kFrame.w) * kFrame.h * kChannels, 0);
    for (int y = 0; y < kFrame.h; ++y) {
        for (int x = 0; x < kFrame.w; ++x) {
            const int v = ((x / 13) * 7 + (y / 11) * 31) % 256;
            const std::size_t i = (static_cast<std::size_t>(y) * static_cast<std::size_t>(kFrame.w) +
                                   static_cast<std::size_t>(x)) *
                                  kChannels;
            std::uint8_t* p = &other[i];
            p[0] = static_cast<std::uint8_t>(v);
            p[1] = static_cast<std::uint8_t>(255 - v);
            p[2] = static_cast<std::uint8_t>(v / 3);
            p[3] = 255;
        }
    }
    const AlignmentMeasurement unrelated =
        measure_alignment(context, Image::from_rgba(kFrame, other), locked_all());
    CHECK(!unrelated.measured);
    CHECK(unrelated.refusal.find("places") != std::string::npos);

    const Image small = resample_lanczos3(context, Extent{64, 48});
    Mask small_lock(Extent{64, 48});
    small_lock.fill(kMaskIn);
    const AlignmentMeasurement tiny = measure_alignment(small, small, small_lock);
    CHECK(!tiny.measured);
    CHECK(tiny.refusal.find("64x48") != std::string::npos);
}

void test_disagreement_is_a_yardstick_and_says_when_it_has_none() {
    const Image context = content(kFrame);
    const Mask locked = locked_all();
    const Image shifted = resample_lanczos3_affine(context, Alignment{1.02, 1.02, 4.0, 4.0});

    CHECK(*alignment_disagreement(context, context, locked) == 0.0);
    CHECK(*alignment_disagreement(context, shifted, locked) > 1.0);

    Mask unlocked(kFrame);
    unlocked.fill(kMaskOut);
    CHECK(!alignment_disagreement(context, shifted, unlocked).has_value());
    CHECK(!alignment_disagreement(context, shifted, Mask{}).has_value());
    CHECK(!alignment_disagreement(Image{}, context, locked).has_value());
}

// A canvas larger than `kAlignmentAnalysisMaxDimension` is measured on a reduced copy, and the map
// comes back in the full-size frame's pixels. The conversion is where that goes wrong, and a factor
// lost there would land every big document out of place while the small ones stayed correct.
void test_a_reduced_analysis_plane_still_reports_full_size_pixels() {
    const Extent size{kAlignmentAnalysisMaxDimension * 2, kAlignmentAnalysisMaxDimension * 3 / 2};
    const Image context = content(size);
    Mask full(size);
    full.fill(kMaskIn);
    const Alignment applied{1.02, 1.03, 6.0, -5.0};
    const Image answer = resample_lanczos3_affine(context, applied);

    const AlignmentMeasurement got = measure_alignment(context, answer, full);
    CHECK(got.measured);
    CHECK(got.analysis_scale < 1.0);
    CHECK(got.cells_used >= 3);
    // Looser than the full-resolution case, and knowingly: measuring on a reduced plane was seen to
    // cost up to 0.006 of scale. What must not happen is the shift coming back in reduced pixels.
    CHECK_NEAR(got.alignment.scale_x, 1.0 / applied.scale_x, 0.01);
    CHECK_NEAR(got.alignment.scale_y, 1.0 / applied.scale_y, 0.01);
    CHECK_NEAR(got.alignment.shift_x, -applied.shift_x / applied.scale_x, 1.5);
    CHECK_NEAR(got.alignment.shift_y, -applied.shift_y / applied.scale_y, 1.5);

    const double before = *alignment_disagreement(context, answer, full);
    const double after = *alignment_disagreement(
        context, resample_lanczos3_affine(answer, got.alignment), full);
    CHECK(after < before / 2.0);

    // A displacement in analysis pixels is only half the displacement the
    // document needs. Scoring both without converting picks the wrong map.
    const Alignment correct = inverse_of(applied);
    Alignment half = correct;
    half.shift_x /= 2;
    half.shift_y /= 2;
    const Alignment proposals[]{half, correct};
    const auto landed = best_landing(context, answer, full, proposals);
    CHECK_EQ(landed.alignment.shift_x, correct.shift_x);
    CHECK_EQ(landed.alignment.shift_y, correct.shift_y);
}

// A measured map is only a claim per axis. Given a map whose x is wrong and whose y is right, the
// landing has to keep the axis that pays and drop the one that does not - a full map applied because
// the measurement said so is the failure this exists to prevent.
void test_an_axis_that_does_not_pay_is_left_out_of_the_landing() {
    const Image context = content(kFrame);
    Mask full(kFrame);
    full.fill(kMaskIn);
    const Alignment drift{1.0, 1.03, 0.0, 0.0};
    const Image answer = resample_lanczos3_affine(context, drift);

    const AlignmentMeasurement measured = measure_alignment(context, answer, full);
    const Alignment fits[] = {measured.alignment, measured.robust};
    const Landing honest = best_landing(context, answer, locked_all(), fits);
    CHECK(honest.note.find("landed by") != std::string::npos);
    CHECK_NEAR(honest.alignment.scale_y, 1.0 / drift.scale_y, 0.006);

    const Alignment bogus{0.90, 1.0 / drift.scale_y, 0.0, 0.0};
    const Alignment one[] = {bogus};
    const Landing kept = best_landing(context, answer, locked_all(), one);
    CHECK_EQ(kept.alignment.scale_x, 1.0);
    CHECK_NEAR(kept.alignment.scale_y, 1.0 / drift.scale_y, 0.006);
    CHECK(kept.note.find("the y axis") != std::string::npos);
    CHECK(kept.disagreement <
          *alignment_disagreement(context, resample_lanczos3_affine(answer, bogus), locked_all()));

    const Alignment identity[] = {Alignment{}};
    const Landing nothing = best_landing(context, context, locked_all(), identity);
    CHECK_EQ(alignment_is_identity(nothing.alignment), true);
    CHECK_EQ(nothing.disagreement, 0.0);
}

// A big edit leaves the surround as an L: locked on three sides, nothing where the model worked. Places
// laid out as slices of the frame spend most of their number inside the redrawn region, where no pixel is
// locked, and refuse a measurement that is plainly there - which is what an ordinary photo edit is.
void test_the_surround_left_by_a_big_edit_is_measured_not_refused() {
    const Image context = content(kFrame);
    const Alignment applied{1.03, 1.02, -4.0, 2.0};
    const Image answer = resample_lanczos3_affine(context, applied);
    Mask locked(kFrame);
    locked.fill(kMaskIn);
    locked.op(Rect{0, 40, 480, 400}, MaskOp::subtract);

    const AlignmentMeasurement got = measure_alignment(context, answer, locked);
    const Alignment want = inverse_of(applied);
    CHECK(got.measured);
    CHECK(got.cells_used >= 4);
    // Looser than the full-surround case, and knowingly: an L leaves the x scale measured over the
    // narrow strip to one side of the edit, so its leverage is what it is. What has to hold is that the
    // map is measured at all and lands the surround markedly closer - a frame refused here, or landed
    // the wrong way, is the bug.
    CHECK_NEAR(got.alignment.scale_x, want.scale_x, 0.01);
    CHECK_NEAR(got.alignment.scale_y, want.scale_y, 0.006);
    CHECK_NEAR(got.alignment.shift_x, want.shift_x, 1.5);
    CHECK_NEAR(got.alignment.shift_y, want.shift_y, 0.8);

    const double before = *alignment_disagreement(context, answer, locked);
    const Alignment offered[] = {got.alignment, got.robust};
    const Landing landed = best_landing(context, answer, locked, offered);
    CHECK(landed.disagreement < before / 2.0);
}

// A small selection leaves a thin band of surround. Cells small enough to fit in that band are what
// makes a crop this size measurable at all; with cells sized for a large frame there is nowhere for one
// to sit and the crop is never measured, however clear the drift.
void test_a_small_crop_with_a_thin_band_of_surround_is_measured() {
    const Extent size{384, 336};
    const Image context = content(size);
    const Alignment applied{1.04, 1.04, 3.0, -2.0};
    const Image answer = resample_lanczos3_affine(context, applied);
    Mask locked(size);
    locked.fill(kMaskIn);
    locked.op(Rect{72, 64, 240, 208}, MaskOp::subtract);

    const AlignmentMeasurement got = measure_alignment(context, answer, locked);
    const Alignment want = inverse_of(applied);
    CHECK(got.measured);
    CHECK(got.cells_used >= 4);
    CHECK_NEAR(got.alignment.scale_x, want.scale_x, 0.012);
    CHECK_NEAR(got.alignment.shift_x, want.shift_x, 1.2);
    CHECK(*alignment_disagreement(context, answer, locked) >
          *alignment_disagreement(context, resample_lanczos3_affine(answer, got.alignment), locked));
}

// Two fits are offered and the surround picks, so a robust fit that threw away the wrong cells cannot
// win its way in by being offered, and cannot lose the good fit by being offered second. The order of
// the proposals is part of the claim: the surround decides, not the list.
void test_the_surround_picks_the_better_fit_whichever_order_it_is_offered() {
    const Image context = content(kFrame);
    const Alignment drift{1.0, 1.03, 0.0, 0.0};
    const Image answer = resample_lanczos3_affine(context, drift);
    const Alignment good = measure_alignment(context, answer, locked_all()).alignment;
    const Alignment terrible{1.12, 0.90, 20.0, -18.0};

    const Alignment good_first[] = {good, terrible};
    const Alignment terrible_first[] = {terrible, good};
    const Landing first = best_landing(context, answer, locked_all(), good_first);
    const Landing second = best_landing(context, answer, locked_all(), terrible_first);
    CHECK_NEAR(first.disagreement, second.disagreement, 1e-9);
    CHECK_NEAR(first.alignment.scale_x, second.alignment.scale_x, 1e-9);
    CHECK_NEAR(first.alignment.scale_y, second.alignment.scale_y, 1e-9);
    CHECK_NEAR(first.alignment.shift_y, second.alignment.shift_y, 1e-9);
    // The good map's y axis is what pays; the terrible proposal's x axis - a 12% scale and 20 px of
    // shift on a frame that has neither - is dropped rather than landed because it was in the list.
    CHECK_EQ(first.alignment.scale_x, 1.0);
    CHECK_NEAR(first.alignment.scale_y, 1.0 / drift.scale_y, 0.006);
    CHECK_NEAR(first.alignment.shift_y, 0.0, 0.8);
    CHECK(first.note.find("the y axis") != std::string::npos);
    CHECK(first.disagreement < *alignment_disagreement(context, answer, locked_all()));
}

}  // namespace

int main() {
    test_a_known_map_is_measured_back();
    test_no_drift_is_measured_as_none();
    test_the_region_that_was_redrawn_does_not_move_the_fit();
    test_a_refusal_names_the_count_that_failed();
    test_disagreement_is_a_yardstick_and_says_when_it_has_none();
    test_a_reduced_analysis_plane_still_reports_full_size_pixels();
    test_an_axis_that_does_not_pay_is_left_out_of_the_landing();
    test_the_surround_left_by_a_big_edit_is_measured_not_refused();
    test_a_small_crop_with_a_thin_band_of_surround_is_measured();
    test_the_surround_picks_the_better_fit_whichever_order_it_is_offered();
    return noise::test::summary(__FILE__);
}
