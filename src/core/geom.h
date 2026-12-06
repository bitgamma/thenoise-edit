// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace noise {

// Pixel extent: an image size or a viewport size, distinguished by parameter name.
struct Extent {
    int w = 0;
    int h = 0;
};

struct Vec2 {
    double x = 0.0;
    double y = 0.0;
};


// Half-open pixel region [x, x+w) x [y, y+h).
struct Rect {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;

    int right() const { return x + w; }
    int bottom() const { return y + h; }
    bool empty() const { return w <= 0 || h <= 0; }
    bool contains(int px, int py) const { return px >= x && px < right() && py >= y && py < bottom(); }
    // Half-open containment inside an image or viewport of `bounds`.
    bool inside(Extent bounds) const {
        return x >= 0 && y >= 0 && right() <= bounds.w && bottom() <= bounds.h;
    }
};

// "1024x768" and "(12,8) 64x64", because every refusal that names a size names it this way.
std::string describe(Extent size);
std::string describe(Rect rect);

inline std::size_t area(Rect rect) {
    return rect.empty() ? 0u : static_cast<std::size_t>(rect.w) * static_cast<std::size_t>(rect.h);
}

// A frame ratio (`16:9`), not a size: what a ratio becomes on a canvas is the region compiler's
// decision, and keeping the two apart is what stops a preset from restating the size policy.
struct AspectRatio {
    int w = 1;
    int h = 1;
};

// Per-axis scale about the frame centre, then a shift. The map that takes a point in the destination
// to the source it samples: `in((o - c - shift) / scale + c)`, `c` being the centre of that axis.
struct Alignment {
    double scale_x = 1.0;
    double scale_y = 1.0;
    double shift_x = 0.0;
    double shift_y = 0.0;
};

// The map as it reads in a log or a refusal: scales first, then the shift in frame pixels.
std::string describe(const Alignment& alignment);

inline bool alignment_is_identity(const Alignment& a) {
    return a.scale_x == 1.0 && a.scale_y == 1.0 && a.shift_x == 0.0 && a.shift_y == 0.0;
}

// The only way text becomes a ratio. "16x9", "4:3 " and "0:1" are refused rather than repaired, so a
// preset cannot silently become a ratio nobody chose.
std::optional<AspectRatio> aspect_from_name(const std::string& name);
std::string aspect_name(AspectRatio ratio);
// "1:1, 3:4, 4:3" - from a list, so a refusal can only ever offer the names that were offered.
std::string aspect_names(const std::vector<AspectRatio>& ratios);

inline bool operator==(Extent a, Extent b) { return a.w == b.w && a.h == b.h; }
inline bool operator==(const Rect& a, const Rect& b) {
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}
inline bool operator==(AspectRatio a, AspectRatio b) { return a.w == b.w && a.h == b.h; }

// The side of a covered pixel where coverage stops. A boundary is a shared edge between a covered
// pixel and an uncovered one, so it is only fully described once the side is known: the pixel alone
// says where the boundary is, the side says which way it faces and therefore which axis it runs
// along.
enum class MaskSide { up, down, left, right };

// Every side, in the order a boundary is scanned. A `switch` over `MaskSide` that forgets one is a
// build error; this table is for the loops that walk all four.
inline constexpr MaskSide kMaskSides[]{MaskSide::up, MaskSide::down, MaskSide::left,
                                       MaskSide::right};

// One straight stretch of boundary, half-open like every other region here: `from` is included, `to`
// is not. `fixed` is the row for a horizontal side and the column for a vertical one, and the run
// extends along the other axis. The edge itself sits at `fixed` on the up and left sides and at
// `fixed + 1` on the down and right ones, which is where coverage ends.
struct MaskRun {
    MaskSide side = MaskSide::up;
    int fixed = 0;
    int from = 0;
    int to = 0;
};

inline bool operator==(const MaskRun& a, const MaskRun& b) {
    return a.side == b.side && a.fixed == b.fixed && a.from == b.from && a.to == b.to;
}

// Canvas (world) -> viewport transform: view = (world - origin) * scale.
struct ViewTransform {
    Extent image{};
    double scale = 1.0;
    Vec2 origin{};  // world coordinate at the viewport's top-left corner

    Vec2 world_to_view(Vec2 p) const;
    Vec2 view_to_world(Vec2 p) const;
    double image_width() const;
    double image_height() const;
};

struct ViewLimits {
    double min_scale = 0.0;
    double max_scale = 0.0;
};

ViewLimits scale_limits(Extent image, Extent viewport, double min_fraction, double max_scale);
double clamp_scale(double scale, ViewLimits limits);

// Zooms by factor keeping the world point currently under view_anchor pinned to that
// anchor. The anchor is in viewport coordinates. Origin clamping is a separate step:
// composing it here would silently break the anchor property near the image edges.
ViewTransform zoom_at(ViewTransform view, Vec2 view_anchor, double factor, ViewLimits limits);

// Scale that places the whole image inside the viewport with the given margin, centred.
ViewTransform fit_view(Extent image, Extent viewport, int margin_px, double max_scale);

// Clamps origin so the image cannot be panned more than overpan_px (screen pixels, hence
// scale-independent) past a viewport edge. On an axis where the image is smaller than the
// viewport that bound is unsatisfiable and centring is the only sane fallback.
ViewTransform clamp_origin(ViewTransform view, Extent viewport, int overpan_px);

Rect intersect(Rect a, Rect b);

// The smallest rectangle holding both; either one empty yields the other.
Rect unite(Rect a, Rect b);

// Intersection with [0, bounds). Empty when the rect lies wholly outside; the position of
// an empty result is not meaningful, only `empty()` is.
Rect clamp_rect(Rect r, Extent bounds);

// How much a growing buffer's area at least doubles when it has to grow at all.
inline constexpr double kBufferGrowthFactor = 2.0;

// The rectangle a buffer takes on to hold `want` inside `bounds` while keeping `current`: the
// union, expanded about its centre until it is `factor` times `current`'s area. Returning `want`
// exactly would make every extension a reallocation and a copy of everything accumulated so far,
// which is how a pointer stroke came to cost what the whole stroke had already covered; growing
// by a factor makes the copy work amortised instead. `current` when it already covers `want`,
// and `want` clamped when there is nothing to grow from. The canvas caps the expansion, so the
// factor is best-effort near an edge; the result always contains `current` and `want`, given a
// `current` inside `bounds`.
Rect grown_rect(Rect current, Rect want, Extent bounds, double factor);

}
