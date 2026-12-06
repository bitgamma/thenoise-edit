// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/geom.h"
#include "core/image.h"
#include "core/mask.h"

#include <optional>
#include <string>

namespace noise {

// Measurement bounds, named once. A cell this size resolves a 1% scale as about a pixel and a half of
// local shift, which is what the sub-pixel estimate is good for.
inline constexpr int kAlignmentCellPx = 128;
// A cell 128 px across can sit on locally periodic texture - a woven cloth, a screen, a brick wall, and
// in the live probe's calibration image a chirp - whose neighbouring correlation lobe is as strong as
// the true one, with a score high enough to survive any threshold. A coarse pass over a window big
// enough to average the period out was tried as a prior for this and rejected: at the sizes a region
// crop is, a quarter- or half-resolution frame cannot resolve a few per cent of scale, and anchoring
// the cells to that prior pulled the recovered scale toward 1 (a true 1.038 came back as 1.027). What
// stands between a wrong lobe and the document is the surround test in `ai/compose`, not this.
// Nine places, one centred in each of three slices per axis, with one at the centre of the frame: a
// scale is a slope and two cells make a slope that nothing can contradict, and a lattice that straddles
// the centre instead of sampling it has to extrapolate the translation from the ends of the fit. An odd
// count is what puts a cell at the centre. Sampling places rather than tiling is also what keeps a
// 6000-px crop as cheap as a 600-px one, whatever the crop.
inline constexpr int kAlignmentSamplesPerAxis = 3;
// Below this a cell holds too little structure to place. A frame that cannot fit `kAlignmentSamplesPerAxis`
// of them down an axis is refused rather than fitted on noise, so the smallest crop this measures is
// three of these.
inline constexpr int kAlignmentMinCellPx = 48;
// The smallest frame this measures at all: one that fits the lattice.
inline constexpr int kAlignmentMinFramePx = kAlignmentSamplesPerAxis * kAlignmentMinCellPx;
// How far a cell's local shift is searched beyond what the scale bound already predicts.
inline constexpr int kAlignmentTranslationSpanPx = 8;
// The largest per-axis scale error a cell is searched for. The drift measured on the dev box reached
// 3%; this is that with a margin, and it is also what bounds the correlation plane's size, so widening
// it is expensive. A drift wider than this is not found, which the gates then refuse rather than land.
inline constexpr double kAlignmentMaxScaleError = 0.04;
// A cell must correlate this well, hold this much luma range, and have this much of its area locked to
// be allowed to vote.
inline constexpr double kAlignmentMinCellScore = 0.30;
inline constexpr double kAlignmentMinCellContrast = 4.0;
inline constexpr double kAlignmentMinCellMass = 0.25;
// Above this the measurement runs on a reduced copy. The map is global, so it costs accuracy and does
// not change what is measured; the reported map stays in the full frame's pixels.
inline constexpr int kAlignmentAnalysisMaxDimension = 1536;

// How one image has to be resampled to line up with another: a scale about the frame centre, then a
// shift, in crop pixels. There is no rotation - see `measure_alignment`.
//
// Which direction it points is set by `resample_lanczos3_affine`: output pixel p takes the source at
// `((p - centre) / scale + centre - shift)`. So landing an answer that arrived drifted by `drift` means
// applying the map that inverts it.
//
// A shift of (4, -3) on a crop 512 wide is a displacement of 4 output pixels, not of 4/512 of it; the
// caller that resamples the whole document by the same map has to scale it by the ratio of the two
// frames. Nothing here can tell those two callers apart, so nothing silently converts.
struct AlignmentMeasurement {
    bool measured = false;
    // Why not, naming the counts that decided it. Empty when measured.
    std::string refusal;
    Alignment alignment{};
    // The worst distance between a cell's own shift and the one the fitted map predicts for it.
    double scatter_px = 0.0;
    int cells_used = 0;
    int cells_total = 0;
    // What the measurement was taken at: 1.0 when the analysis plane is the frame itself.
    double analysis_scale = 1.0;
};

// The global map that places `answer` back on `context`, where `locked` (same extent as `context`) is
// the surround the answer must agree with and the only region measured - the pixels the model was free
// to redraw carry no evidence about where they belong. `context` and `answer` describe the same pixels
// and must be the same size: a scale is measured pixel against pixel, so a size mismatch is refused
// with all three sizes named rather than resampled here.
//
// Refuses rather than guessing: too little locked surround for a cell to sit in, or too few cells that
// are both locked enough and recognisable in the answer.
AlignmentMeasurement measure_alignment(const Image& context, const Image& answer, const Mask& locked);

// Which of a measured map's axes are worth landing by, and by how much. A map is applied to a
// document, so an axis that does not pay for itself is not a free detail: texture that cannot be
// localised in one direction - a smooth gradient, a clear sky, a wall in fog - leaves that direction's
// slope determined by noise, and a noise-driven slope can still lower the disagreement overall by
// pulling the other axis's residual around.
struct Landing {
    Alignment alignment{};
    // The locked surround's disagreement after landing by `alignment`, which is what was compared.
    double disagreement = 0.0;
    // Which axes survived, in words, naming what was dropped and what it was measured at.
    std::string note;
};

// Tries the measured map, each axis on its own, and doing nothing, and keeps whichever leaves the
// locked surround nearest the document. Ties go to doing nothing.
Landing best_landing(const Image& context, const Image& answer, const Mask& locked,
                     const Alignment& measured);

// Mean disagreement between two images over the locked pixels, in luma levels, as a yardstick for
// whether a map is worth applying: it is computed once before and once after, and both sides of that
// comparison mean the same thing at any document size because both are taken on the analysis plane.
// Nullopt when the locked pixels hold too little signal to compare.
std::optional<double> alignment_disagreement(const Image& context, const Image& answer,
                                             const Mask& locked);

}  // namespace noise
