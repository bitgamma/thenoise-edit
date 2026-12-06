# Edit drift: what a Qwen-Image-2.1 answer does to the pixels it was told to keep

Measured 2026-12-06 against the dev box (`$THENOISE_URL`, `recipe: thenoise`), 4 image requests,
ad-hoc script (`/tmp/drift_probe.py`, not committed). `Qwen-Image-2.1-Turbo-INT8` was already
resident and is what the `edit` role resolves to, so no model was swapped. The server address is
deliberately absent — printed at runtime, never written down (`AGENTS.md` §7). Timings are records
from one shared machine and rotate with it; nothing here asserts model *output*.

## Why

Region editing lands the answer over a pixel-locked surround, so anything the model does to the
*context* inside the crop shows as a seam at the mask edge. The report to explain: edits come back
misaligned with the document. The question is whether the misalignment has a closed form, and
whether a global transform is enough to reconcile it.

## Method

A synthetic calibration frame (chirps in both axes, hard non-periodic markers, one hard diagonal,
per-pixel noise) as the document; a centred rectangle selected; recipe `inpaint-remove`; upload and
answer compared at request scale, weighted by a Hann window with the coverage box zeroed — the
region the model was told to change is excluded from every number, so what is measured is only what
it did to pixels it was told to keep.

The reconciliation candidate is a **global similarity fit restricted to scale-per-axis plus
translation** (no rotation, no affine), estimated by masked weighted-SSD: for each trial scale, the
optimal translation comes from an FFT cross-correlation of the weighted images, refined by a
parabola. The estimator is validated before use, on synthetic pairs with known ground truth, with
the edited hole present: it recovers scale to ±0.002 and translation to ±0.5 px, and drives the
context residual to the noise floor. Two metrics, over the context only: median absolute luma
difference, and structure NCC (correlation of gradient magnitudes after σ=2 smoothing) — controls:
identical images 1.000, an image deliberately mis-scaled by 3% 0.39–0.55.

"today" is what `compose_result` does now: Lanczos-stretch the answer onto the crop.

One confound worth recording for whoever repeats this: `inpaint-remove` means what it says, so the
"no-op" edit is not a no-op — the model removes the frame's hard diagonal inside the mask. That is
why the fit is always scored outside the coverage box, and why the numbers describe the locked
surround only and never the edited area.

## What the box answers

| doc | crop / asked | answered | asked→answered |
|---|---|---|---|
| 1280×896 | 880×656 | 896×672 | 1.018 × 1.024 |
| 1280×896 | 880×656 | 896×672 | 1.018 × 1.024 |
| 2048×1152 | 1312×736 | 1312×736 | exact |
| 640×480 | 448×336 | 448×352 | 1.000 × 1.048 |

The engine does not always answer at the size it was asked for: it adds a 16 px step to one or both
axes. `size` is sent exactly as compiled (`ai/provider`), so this is the engine's own grid, and our
stretch onto the crop is therefore an aspect change we introduce ourselves. The landing report
already says so — `compose.answered_as_requested` is false for three of these four and the wire and
job record carry it — so nothing new was needed to see this, only to look. Timings at these sizes:
6 s (448×336), 13 s (880×656), 22 s (1312×736).

## What the answer does to the locked context

Median absolute luma difference over the context, and structure NCC:

| case | today | + global fit | + fit and photometric | fit found (sx, sy, dx, dy) | structure NCC today → fit |
|---|---|---|---|---|---|
| c0 880×656 | 10.8 | 5.1 | 4.0 | 1.000, 1.020, +0.6, −0.1 | 0.42 → 0.83 |
| c1 same geometry, other seed | 14.4 | 10.8 | 4.2 | 1.000, 1.030, +0.6, −0.3 | 0.51 → 0.81 |
| c2 1312×736 | 11.0 | 6.3 | 4.0 | 1.000, 1.020, +0.4, +0.1 | 0.29 → 0.74 |
| c3 448×336 | 16.6 | 11.7 | 11.9 | 1.020, 0.976, +0.0, −0.8 | 0.10 → 0.41 |

Pixels differing by more than 16 levels: 32–51% today → 0.9–1.2% after fit plus photometric in the
three larger cases; c3 stays at 35%.

Controls, so the numbers above are not self-serving:

* **The fitted scale is geometry, not palette.** Refitting after removing gain and offset per
  channel gives the identical answer on c0 and c2 (1.000 × 1.020, agreeing to 0.0000), and in the
  smoothed structure domain the residual goes 9.6 → 2.6 and 9.4 → 2.2.
* **Translation is not the problem.** It is ≤ 0.9 px in every case, and applying translation alone
  changes the residual by ≤ 0.3 levels. The whole win is the per-axis scale: scale alone is as good
  as scale-plus-translation (5.3 vs 5.1, 6.4 vs 6.3, 11.7 vs 11.7).
* **The fit does not invent wins.** Fitted against a target rotated by 1.5° — which this 4-DOF
  model cannot correct — it improves 21.0 → 17.9 and returns scale (1.000, 0.990), i.e. it reports
  "nothing global here" rather than a confident lie.
* **It is not trustworthy on a small crop.** On c3 the raw fit and the photometric-free fit
  disagree in y (0.976 vs 1.076) and the residual barely moves. With a 256×192 hole in a 448×336
  crop, too little context survives the weighting to constrain a scale.

## Verdict

* **The model is spatially anchored.** The model the `edit` role resolves to today held the
  calibration frame in place to under a pixel of translation, and its context kept real
  correspondence with the upload (structure NCC 0.74–0.83 once reconciled) rather than being a fresh
  generation of a similar scene. Whatever its training, the answer is geometrically tied to the
  image it was given; what it does is re-render that image at a slightly different *scale* (and its
  own palette).
* **The drift is a global anisotropic scale of 0–3%, mostly in y, and it is not a constant.**
  Two seeds on identical geometry gave 1.020 and 1.030; a case where asked and answered dims matched
  exactly still needed 1.020 in y, and the small crop went the other way. So there is no per-model
  number to bake into `roles.json`, and the asked→answered dimension ratio is not it either (c2
  answered at exactly the asked size and still drifted). Predicting it is a per-request
  measurement, not a lookup.
* **A 4-DOF masked fit reconciles most of it.** Context residual 11–14 → 4 luma levels, >16-level
  pixels 32–51% → ~1%, structure NCC 0.29–0.51 → 0.74–0.83 against a 0.39–0.55 control floor. What
  no transform can take back is the leftover: VAE round-trip softness, the model's own palette, and
  the content it was asked to change. That floor is ~4 levels of median difference, which is what
  a correctly reconciled composite still costs.
* **Rotation and higher-order warps are not needed**, and dense optical flow is a trap: with
  unbounded degrees of freedom it will happily "reconcile" a wrong answer and it destroys the sharp
  surround it lands on.
* **A fit must be gated, not trusted.** c3 shows a configuration where the estimate is unstable and
  would land the answer worse than identity. Accept a fit only when it reduces the weighted residual
  by a clear margin, otherwise land as today and record that it was refused.

Looked at, not just measured: both landings were composited back onto the document inside the
feathered coverage and zoomed 3x. The two are not separable by eye on this frame at that scale — the
checker field is low-contrast and the residual is dominated by grain — so the claim rests on the
numbers above, not on the picture. A real document with sharp edges near the selection border is
where the difference would be visible, and that is the shot to take once the fit exists in the app
rather than in a scratch script.

## Consequences for the design

Landing an answer needs one more step between `resample_lanczos3` and the blit in
`ai/compose.cpp`: estimate the global map from the context ring — which is already sitting there as
`context`, the reference crop — then land through its inverse. Four numbers plus a residual and an
accepted flag per job, which is a debug-wire addition (`alignment {…}` in the job record) before it
is anything else. The seam it fixes is the one at the coverage boundary: a 2% scale error is worth
~5 px of displacement 250 px from the crop centre, and `feather: "auto"` gives this geometry a
radius at the `kAutoFeatherMaxPx` ceiling (8 px), so the displaced edge is smeared across the whole
blend rather than landing on itself. That is what reads as "misaligned with the document".

The role table is not an escape hatch today. Cross-checking `assets/roles.json` against `GET /models`
on the same box: every other entry in the `edit` preference is either absent from the box entirely
(`Qwen-Image-2.1-Turbo`, `Flux-2-Klein-9B-TheNoise-KV-INT8`, `Qwen-Image-Edit-2511-4steps`) or
present but not downloaded (both `Flux-2-Klein` entries, ~30 GB class). Reordering the preference to
an edit-trained model is therefore a download decision, not an edit of a JSON file. Meanwhile
`H3-Image` is `edit`-labelled *and* downloaded on this box and appears nowhere in our `edit`
preference, so it is the only free second arm for the same measurement — and the fact that a
resident-ready edit model is invisible to the role table is its own finding, independent of drift.

Not yet decided (`docs/PLAN.md`): implement the fit in `core/register` now, or first repeat this
measurement against `H3-Image` (a swap of a model that is already downloaded, restored afterwards)
to see whether the ~2% y-scale is a property of the model this role currently resolves to rather
than of the pipeline. If an edit-trained model answers at ~1.00 scale, the fit becomes a safety net
instead of a necessity and the model preference is the cheaper fix; if it drifts the same way, the
fit is structural and gets implemented whatever the model.

## What landed on this measurement

`core/register` measures the map, `ai/compose` decides whether to land by it. Three cells per axis,
one in the middle of each third of the frame, plus the frame centre; a cell is `kAlignmentCellPx` where
the crop affords it and smaller below, and a frame that cannot fit three cells down an axis is refused
by name. Both axes are needed on each axis because a slope measured over two positions is a slope that
nothing can contradict.

The gates as they then stood: cells had to agree with one map to `kAlignmentMaxScatterPx` = 2.0 px, and
landing had to take the locked surround's disagreement down by both `kAlignmentMinSurroundGain` = 10% and
`kAlignmentMinSurroundPx` = 0.5 levels. On the four cases above: c0 (13.8 → 10.6) and c1 (17.5 → 13.0)
land; c2 is refused for scatter (3.8 px) and c3 for scatter (2.5 px) — the same instability the quadrant
numbers showed for the small crop. The absolute floor is there because 10% of a surround that already
agrees is nothing, and a correct answer would otherwise be resampled to fix a drift that is not present.
Two of four refused for scatter looked like the estimator being careful. On a real photograph it was the
gate that was wrong, not the data: it refused a map the surround comparison scores as a clear win, and it
is gone — see [2026-12-06-real-photo-landing.md](2026-12-06-real-photo-landing.md).

**Which axes land is decided separately** (`best_landing`): the measured map, the x axis alone, the y
axis alone, and doing nothing are all scored by the same surround disagreement and the best is kept,
ties to doing nothing. This is not decoration: on a fixture whose x direction is a smooth sweep - a
gradient, a sky, a wall in fog - the x slope comes out of noise and can be 0.038 wrong while the map as
a whole still *improves* the total, because a wrong x pulls the y residual around. An axis with nothing
to localise against must not be allowed to move the document.

### Accuracy on real photographs, measured by injecting known maps

The strongest check here: take the recorded upload, warp it by a map whose value is known, and measure.
The truth column is the inverse of what was applied, since the measurement returns the map that lands
the answer back on the document.

| applied | truth | measured | scatter | locked surround |
|---|---|---|---|---|
| scale 1.000/1.020 | 1.0000/0.9804 | 1.0002/0.9813 | 0.16 | 12.41 → 1.97 |
| scale 1.020/1.000 | 0.9804/1.0000 | 0.9873/1.0002 | 1.23 | 14.22 → 6.74 |
| scale 1.000/1.020, shift 0.7/-0.1 | 1.0000/0.9844 | 1.0004/0.9844 | 0.80 | 12.58 → 4.83 |
| scale 1.020/1.020 | 0.9804/0.9804 | 0.9898/0.9883 | 1.23 | 18.04 → 8.83 |

Worst error 0.009 of scale, worst shift error 2 px at the frame edge on a 880×656 crop, and the surround
always improves. The same four cases measured on the *answers* give 1.0122/1.0114, 1.0102/1.0178,
0.9963/1.0118 and 1.0114/0.9827, against the Python estimator's 1.000/1.020 - inside that estimator's
own 0.01 search step, which is the only statement about the two agreeing that can honestly be made from
these two tools.

### Rejected on measurement, recorded so nobody re-tries them

* **Low-pass both frames before correlating** (σ 1.6 px, weight-normalised so the redrawn region could
  not bleed into a locked cell). It looked right - the global map lives in the low frequencies and a
  parabola across a near-Nyquist peak measures texture. It put the recovered scale 0.011 out on the
  compose fixture: a true 0.9615 came back as 0.9727. The reason is the normalisation next to a weight
  discontinuity: pixels near the boundary of the locked region get their value from one side, which
  displaces content laterally, and the two frames are not displaced identically because one of them has
  moved. Removed.
* **Coarse-to-fine**, a whole-frame pass at 1/2 and 1/4 resolution to anchor the cells against a
  neighbouring correlation lobe. A quarter- or half-resolution frame cannot resolve a few per cent of
  scale: it measured about half of what a 4% drift is, and because the cells were then searched within
  ±8 px of it, the recovered scale was pulled toward 1 (a true 1.038 came back as 1.027 on the compose
  fixture, and 0.9615 as 0.9738). What stands between a wrong lobe and the document is the surround test
  in `ai/compose`, not a prior.

Kept from the same search: **a peak on the border of a cell's search window is not a measurement.** It
was accepted before, and with it a 3072×2304 case whose true shift was 5.9 px came back as 2.9 - the
window's edge read as the picture.

### Known limits, unfixed

* Locally periodic texture - a woven cloth, a screen, a brick wall, and the chirp in this probe's own
  calibration image - can give a cell a neighbouring lobe with a *higher* score than the true one. With
  a mask 40 px wider than the app uses, one column of cells on the chirp chose a −12 px lobe at score
  0.73 and the recovered scale was 0.011 out on both axes. The mitigation would have to be a prior, and
  priors are above; the honest protection is that the surround test then usually finds the map does not
  pay for itself, which is a probabilistic guard, not a proof.
* A crop whose surround is a thin frame leaves cells straddling the boundary of the region the model
  redrew. Those cells' evidence is one-sided and their shifts are the least reliable thing in the
  estimate; they are gated by mass and score, not excluded.

### What it costs

Recorded, never asserted, through an ad-hoc harness over synthetic detail:

| crop | measure | choose axes | land | total |
|---|---|---|---|---|
| 880×656 | 0.25 s | 0.07 s | 0.01 s | **0.34 s** |
| 3072×2304 | 0.43 s | 0.41 s | 0.18 s | **1.01 s** |
| 6000×4000 | 0.67 s | 0.61 s | 0.55 s | **1.83 s** |

At `-O2`, on the dev box. The default Debug build is roughly 3× the same, which is what the tests run
in: 1.05 s for the 880×656 crop, 5.5 s for 3072×2304. Everything is bounded by the capped analysis
plane and the fixed lattice of sample places rather than by the document, which is why the 6000-px crop
is not 6× the 880-px one. A job already waits 6-22 s on the server for the answer.
