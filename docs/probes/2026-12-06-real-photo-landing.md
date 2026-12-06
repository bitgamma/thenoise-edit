# 2026-12-06 — a real photograph refused its map, and what the seam is made of

**Server spends: one image, at the start, and nothing after it.** The document (1792×2368, one answer
layer under a hand-edited mask, coverage 13.5% of the frame) carried a landed layer but not the raw answer
the job had received, and without the raw answer the *measurement* stage of a landing cannot be replayed —
`compose` sees an answer already resampled onto the crop. So one `change` request went out over a copy of
the document, on the region read off that mask: crop 1792×1616 asked, 1792×1632 answered, 69 s. Its upload
and answer were kept, and every number below comes off those bytes or off the saved document, with no
further request — `ai.compose {image, apply: false}` replays a landing over the current selection through
the same `compose_result` a job uses (region compile, feather, alignment, colour match) and reproduces that
crop exactly, `[0, 710, 1792, 1616]`. That replay path is worth knowing: it is how a landing refusal
becomes an offline case, and the live tier is not the only tier that sees real photographs.

Which numbers belong to what matters here. **The refusal, the fix and the before/after landing are from the
captured pair** — same document, same region, same recipe and model, a different request than the user's.
**The drift field, the softness and the tonal offset are measured on the user's own landed layer.** Their
job's raw answer is gone, so "that edit refused" is inferred: the build was the one carrying the de-drift
path, and its landed pixels carry a 3–5 px displacement no correction was applied to.

## The refusal, and the number that contradicted it (captured pair)

Before, verbatim from `composite.alignment`:

```
applied=False  cells 6/9  scatter 4.77
note: measured and refused: the cells disagree with a single map by 4.77 px,
      so this is not one scale and one shift
```

…alongside, in the same object: `surround_disagreement_px 13.74`, `…_landed_px 11.90`. The scatter gate
decided a question the surround comparison had already answered the other way — landing would have taken
the locked ring 13% closer, and the veto refused it on a threshold set from calibration targets where cell
agreement came out under 0.5 px. A real photograph carries local misregistration inside a global drift; a
scatter gate tight enough to be meaningful on a target refuses the ordinary case.

After (lattice anchored at the legal inset on both ends, `kAlignmentBucketsPerAxis` = 6, two fits offered
to the surround, scatter reduced to a floor at `kAlignmentTranslationSpanPx`):

```
applied=True  cells 22/90  scatter 7.68
map scale 1.0048/1.0013 shift 4.04/-1.02
surround 13.74 -> 11.09        note: measured, landed by both axes
```

## What the drift actually was, measured independently of the estimator (the user's landed layer)

684 sample cells inside the landed coverage, 517 with a confident match (NCC > 0.6), displacement of the
answer's content relative to the document:

| distance from the mask boundary | dx | spread | dy | answer / document gradient energy |
|---|---|---|---|---|
| 24–64 px | −4.39 | 2.06 | +0.45 | 0.84 |
| 64–128 px | −3.60 | 2.53 | +0.42 | 0.82 |
| 128–300 px | −2.77 | 2.49 | +0.31 | 0.78 |

A single affine through the field: `scale x 0.9979, scale y 0.9984, translation −4.96/+0.79 px`, with a
**residual of 2.46 px against a raw spread of 2.50 px** — the affine explains the drift and essentially
none of the variation. That is the load-bearing number of this probe: a global map is the right tool for
the 3–5 px and the wrong tool for the rest, and it confirms from the other direction why a scatter
threshold could not be the gate. The fit recovered by the app (scale ~1.001–1.005, shift +4/−1) matches
this in sign and order of magnitude, which is the cross-check that the estimator is measuring the picture
and not the search.

Also measured, on the same pixels: the answer is **16–22% softer** than the document where the document
has structure, and the per-cell mean luma offset against the document runs 6–8 levels of 255. Shifting the
answer by the measured field raises the local mean |∂I/∂x| from 10.15 to 10.59 against the document's
11.72 — alignment recovers a little sharpness by removing the blur of a misregistration, and none of the
detail the model did not render.

So the seam a person sees after a correct landing is, in order of size: local misregistration no global
map can reach, a detail (sharpness) step, and a tonal offset. None of the three is the global drift, which
is now corrected.

## Rejected on measurement

- **Raising the locked-fraction gate** `kAlignmentMinCellMass` from 0.25 to 0.95: identical result on the
  photograph at every step (the places that win are deep in the surround, where the cell is fully locked),
  and on a thin-surround probe it discarded the good places and landed *worse* — 8.63 levels at 0.95
  against 6.16 at 0.70. The intuition that a partly-locked cell is contaminated is wrong here because every
  sum in the correlation is already weighted by the lock mask; an unlocked pixel contributes nothing.
- **Using each cell's locked-mass centroid as its moment arm** instead of its centre. Same answer to two
  decimal places on every frame tried, including the thin-surround one. Reverted rather than shipped as an
  unmeasured refinement with a comment claiming a benefit.
- **Scoring two lattice phases.** The spread across a half-cell lattice offset is real on this photograph —
  landed disagreement between 9.2 and 11.8 levels for the same bytes — and it is uncomfortable. But the fix
  doubles the measurement pass for a choice the surround is already equipped to arbitrate, so what ships is
  the second (trimmed) fit, which is offered and scored like any other proposal. Closing this properly
  means measuring whether the disagreement metric ranks phases reliably, on more than one image.
- **More buckets** was *accepted*: 4 → 6 took the photograph from 12 cells to 23, scatter 2.6 → 2.3 px and
  landed disagreement 9.7 → 9.2 levels on a hard-edged mask, and cost nothing on the synthetic frames.

## Still open

A small selection with a thin surround is still refused — one 384×336 crop offered 1 usable place out of 11,
and a 1200×1024 replay refused on the surround gain (81.3 → 80.0). Whether such a band can be measured at
all is unmeasured. The cheapest untried win against the seam is photometric, not geometric: a low-frequency
tonal match across the coverage, which cannot move a pixel and so cannot reconcile a wrong answer.
