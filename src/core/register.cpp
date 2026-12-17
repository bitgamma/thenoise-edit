// SPDX-License-Identifier: Apache-2.0
#include "core/register.h"

#include "core/resample.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>
#include <string>

namespace noise {
namespace {

constexpr float kLumaR = 0.299f;
constexpr float kLumaG = 0.587f;
constexpr float kLumaB = 0.114f;
constexpr double kPi = 3.14159265358979323846;

std::size_t at(int x, int y, int stride) {
    return static_cast<std::size_t>(y) * static_cast<std::size_t>(stride) +
           static_cast<std::size_t>(x);
}

int next_power_of_two(int n) {
    int p = 1;
    while (p < n) {
        p <<= 1;
    }
    return p;
}

// A complex sample as two floats: the plane is a padded cell and 8 bytes is a different allocation
// than 16.
struct Reim {
    float re = 0.0f;
    float im = 0.0f;
};

Reim operator*(const Reim& a, const Reim& b) {
    return {a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re};
}

// Radix-2 Cooley-Tukey along one line of a plane; `stride` lets the same walk do a row and a column.
void fft_line(std::vector<Reim>& plane, std::size_t first, std::size_t stride, std::size_t n,
              bool inverse) {
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) {
            j ^= bit;
        }
        j ^= bit;
        if (i < j) {
            std::swap(plane[first + i * stride], plane[first + j * stride]);
        }
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        const double angle = 2.0 * kPi * (inverse ? 1.0 : -1.0) / static_cast<double>(len);
        const Reim step{static_cast<float>(std::cos(angle)), static_cast<float>(std::sin(angle))};
        for (std::size_t i = 0; i < n; i += len) {
            Reim w{1.0f, 0.0f};
            for (std::size_t k = 0; k < len / 2; ++k) {
                const Reim u = plane[first + (i + k) * stride];
                const Reim v = plane[first + (i + k + len / 2) * stride] * w;
                plane[first + (i + k) * stride] = {u.re + v.re, u.im + v.im};
                plane[first + (i + k + len / 2) * stride] = {u.re - v.re, u.im - v.im};
                w = w * step;
            }
        }
    }
    if (inverse) {
        const float gain = 1.0f / static_cast<float>(n);
        for (std::size_t i = 0; i < n; ++i) {
            Reim& c = plane[first + i * stride];
            c.re *= gain;
            c.im *= gain;
        }
    }
}

void fft2(std::vector<Reim>& plane, int w, int h, bool inverse) {
    const std::size_t width = static_cast<std::size_t>(w);
    for (int y = 0; y < h; ++y) {
        fft_line(plane, static_cast<std::size_t>(y) * width, 1, width, inverse);
    }
    for (int x = 0; x < w; ++x) {
        fft_line(plane, static_cast<std::size_t>(x), width, static_cast<std::size_t>(h), inverse);
    }
}

// Luma and the locked weight of a frame, kept apart: which pixels count is said once, and every sum
// below multiplies by it exactly once.
struct Frame {
    int w = 0;
    int h = 0;
    std::vector<float> luma{};
    std::vector<float> weight{};
    double locked_mass = 0.0;
};

Frame frame_of(const Image& image, const Mask& locked) {
    Frame f;
    f.w = image.size().w;
    f.h = image.size().h;
    const std::size_t pixels = static_cast<std::size_t>(f.w) * static_cast<std::size_t>(f.h);
    f.luma.assign(pixels, 0.0f);
    f.weight.assign(pixels, 0.0f);
    for (int y = 0; y < f.h; ++y) {
        for (int x = 0; x < f.w; ++x) {
            const std::uint8_t* p = image.at(x, y);
            const float weight = static_cast<float>(locked.coverage(x, y)) / 255.0f;
            const std::size_t i = at(x, y, f.w);
            f.weight[i] = weight;
            f.luma[i] = kLumaR * static_cast<float>(p[0]) + kLumaG * static_cast<float>(p[1]) +
                        kLumaB * static_cast<float>(p[2]);
            f.locked_mass += weight;
        }
    }
    return f;
}

// The sums a weighted correlation needs at every shift t, over a padded cell: sum w·answer(p-t),
// sum w·answer(p-t)² and sum w·context·answer(p-t). Both variances travel with the shift, or a cell
// would look like a match wherever the answer happens to be bright.
struct PlaneShifts {
    int pad_w = 0;
    int pad_h = 0;
    std::vector<double> match{};
    std::vector<double> lock{};
    std::vector<double> energy{};

    double operator()(const std::vector<double>& plane, int tx, int ty) const {
        const int x = (tx + pad_w) % pad_w;
        const int y = (ty + pad_h) % pad_h;
        return plane[at(x, y, pad_w)];
    }
};

PlaneShifts cell_shift_sums(const Frame& context, const Frame& answer,
                            const std::vector<float>& taper, int x0, int y0, int cw, int ch,
                            int span) {
    PlaneShifts sums;
    sums.pad_w = next_power_of_two(cw + 2 * span + 1);
    sums.pad_h = next_power_of_two(ch + 2 * span + 1);
    const std::size_t samples = static_cast<std::size_t>(sums.pad_w) * static_cast<std::size_t>(sums.pad_h);

    std::vector<Reim> source(samples);
    std::vector<Reim> weight_fft(samples);
    std::vector<Reim> weighted_context_fft(samples);
    std::vector<Reim> product(samples);

    auto load = [&](int margin, auto value) {
        std::fill(source.begin(), source.end(), Reim{0.0f, 0.0f});
        for (int y = -margin; y < ch + margin; ++y) {
            for (int x = -margin; x < cw + margin; ++x) {
                const int u = x < 0 ? x + sums.pad_w : x;
                const int v = y < 0 ? y + sums.pad_h : y;
                source[at(u, v, sums.pad_w)] = {static_cast<float>(value(x, y)), 0.0f};
            }
        }
        fft2(source, sums.pad_w, sums.pad_h, false);
    };
    // correlate(a, b)(t) = sum_p a(p) b(p-t) is the inverse transform of F(a)·conj(F(b)), and
    // `source` holds F(b) here.
    auto write = [&](const std::vector<Reim>& fa, std::vector<double>& out) {
        for (std::size_t i = 0; i < samples; ++i) {
            product[i] = {source[i].re * fa[i].re + source[i].im * fa[i].im,
                          source[i].re * fa[i].im - source[i].im * fa[i].re};
        }
        fft2(product, sums.pad_w, sums.pad_h, true);
        out.assign(samples, 0.0);
        for (std::size_t i = 0; i < samples; ++i) {
            out[i] = product[i].re;
        }
    };

    load(0, [&](int x, int y) {
        return context.weight[at(x0 + x, y0 + y, context.w)] * taper[at(x, y, cw)];
    });
    weight_fft = source;
    load(0, [&](int x, int y) {
        const std::size_t i = at(x0 + x, y0 + y, context.w);
        return context.weight[i] * taper[at(x, y, cw)] * context.luma[i];
    });
    weighted_context_fft = source;
    // w(p) is already in both fixed transforms. Moving a second copy of
    // the mask and taper with the answer correlates the windows themselves.
    // The cell inset guarantees real answer samples throughout this halo.
    load(span, [&](int x, int y) {
        return answer.luma[at(x0 + x, y0 + y, answer.w)];
    });
    write(weight_fft, sums.lock);
    write(weighted_context_fft, sums.match);
    load(span, [&](int x, int y) {
        const double v = answer.luma[at(x0 + x, y0 + y, answer.w)];
        return v * v;
    });
    write(weight_fft, sums.energy);
    return sums;
}

// The frame the analysis runs on. A map is global, so measuring and scoring it on a capped copy costs
// accuracy and does not change what is decided; the map itself stays in the document's pixels.
struct AnalysisPlane {
    Image context{};
    Image answer{};
    Mask locked{};
    double scale = 1.0;
};

AnalysisPlane analysis_plane(const Image& context, const Image& answer, const Mask& locked) {
    AnalysisPlane plane;
    const int longest = std::max(context.size().w, context.size().h);
    if (longest <= kAlignmentAnalysisMaxDimension) {
        plane.context = context;
        plane.answer = answer;
        plane.locked = locked;
        return plane;
    }
    plane.scale = static_cast<double>(kAlignmentAnalysisMaxDimension) / static_cast<double>(longest);
    const Extent reduced{static_cast<int>(context.size().w * plane.scale),
                         static_cast<int>(context.size().h * plane.scale)};
    plane.context = resample_lanczos3(context, reduced);
    plane.answer = resample_lanczos3(answer, reduced);
    plane.locked = resample_coverage_linear(locked, reduced);
    return plane;
}

struct CellPeak {
    double dx = 0.0;
    double dy = 0.0;
    double cx = 0.0;
    double cy = 0.0;
    double score = 0.0;
};

// The best shift of one cell and how much of a match it is. A cell with no contrast, or one the
// answer simply redrew, is reported rather than guessed: the fit downstream counts on `score` being
// a statement about the picture and not about the search.
CellPeak cell_peak(const Frame& context, const Frame& answer, const std::vector<float>& taper,
                   int x0, int y0, int cw, int ch, int span) {
    double mass = 0.0;
    double moment_x = 0.0;
    double moment_y = 0.0;
    double signal = 0.0;
    double energy = 0.0;
    for (int y = 0; y < ch; ++y) {
        for (int x = 0; x < cw; ++x) {
            const std::size_t i = at(x0 + x, y0 + y, context.w);
            const double w = context.weight[i] * taper[at(x, y, cw)];
            const double s = context.luma[i];
            mass += w;
            moment_x += w * x;
            moment_y += w * y;
            signal += w * s;
            energy += w * s * s;
        }
    }
    if (mass <= 0.0) {
        return {};
    }
    const double context_variance = energy - signal * signal / mass;
    if (context_variance <= kAlignmentMinCellContrast * kAlignmentMinCellContrast) {
        return {};
    }

    const PlaneShifts sums = cell_shift_sums(context, answer, taper, x0, y0, cw, ch, span);
    const int side = 2 * span + 1;
    const std::size_t cells = static_cast<std::size_t>(side) *
                          static_cast<std::size_t>(side);
    std::vector<double> surface(cells, -2.0);
    for (int ty = -span; ty <= span; ++ty) {
        for (int tx = -span; tx <= span; ++tx) {
            const double lock = sums(sums.lock, tx, ty);
            const double answer_variance = sums(sums.energy, tx, ty) - lock * lock / mass;
            if (answer_variance <= 0.0) {
                continue;
            }
            const double covariance = sums(sums.match, tx, ty) - signal * lock / mass;
            surface[at(tx + span, ty + span, side)] =
                covariance / std::sqrt(context_variance * answer_variance);
        }
    }

    int best_x = span;
    int best_y = span;
    double best = -2.0;
    for (std::size_t i = 0; i < cells; ++i) {
        if (surface[i] > best) {
            best = surface[i];
            best_x = static_cast<int>(i % static_cast<std::size_t>(side));
            best_y = static_cast<int>(i / static_cast<std::size_t>(side));
        }
    }

    auto parabola = [](double left, double centre, double right) {
        const double curvature = left - 2.0 * centre + right;
        if (std::abs(curvature) < 1e-9) {
            return 0.0;
        }
        return std::clamp(0.5 * (left - right) / curvature, -1.0, 1.0);
    };
    // Each axis is refined along its own line of the surface, and only when the peak is not sitting
    // on the wall of the search window, where a parabola would be fitting the window's edge.
    const std::size_t row = static_cast<std::size_t>(best_y);
    const std::size_t column = static_cast<std::size_t>(best_x);
    const std::size_t size_side = static_cast<std::size_t>(side);
    const double sub_x = best_x > 0 && best_x + 1 < side
                             ? parabola(surface[row * size_side + column - 1],
                                        surface[row * size_side + column],
                                        surface[row * size_side + column + 1])
                             : 0.0;
    const double sub_y = best_y > 0 && best_y + 1 < side
                             ? parabola(surface[(row - 1) * size_side + column],
                                        surface[row * size_side + column],
                                        surface[(row + 1) * size_side + column])
                             : 0.0;

    // A peak on the border of the search window is not a measurement: the true one is outside it, and
    // the value reported would be a statement about the window.
    if (best_x == 0 || best_y == 0 || best_x + 1 == side || best_y + 1 == side) {
        return {};
    }

    CellPeak peak;
    peak.dx = static_cast<double>(best_x - span) + sub_x;
    peak.dy = static_cast<double>(best_y - span) + sub_y;
    // The fixed weights locate the measurement, not the lattice centre.
    // In a narrow surround even the centre can be inside the edit.
    peak.cx = x0 + moment_x / mass;
    peak.cy = y0 + moment_y / mass;
    peak.score = best;
    return peak;
}

struct Line {
    double intercept = 0.0;
    double slope = 0.0;
    double rms = 0.0;
};

// A weighted straight line, and its second self: the same fit after the cells more than twice the
// median residual from it have been dropped, three times over, which reaches a fixed set on every frame
// measured here. One cell sitting on texture the answer genuinely redrew must not drag the estimate of
// the whole frame; how far the two fits can diverge on a photograph, and which one the surround prefers,
// is `docs/probes/2026-12-06-real-photo-landing.md`.
struct Fit {
    Line all{};
    Line trimmed{};
};

Fit fit_lines(const std::vector<double>& u, const std::vector<double>& v,
              const std::vector<double>& weight) {
    const std::size_t n = u.size();
    Fit fit;
    if (n < 2) {
        return fit;
    }
    auto solve = [&](const std::vector<double>& keep) {
        double sw = 0.0;
        double su = 0.0;
        double suu = 0.0;
        double sv = 0.0;
        double suv = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            const double w = weight[i] * keep[i];
            sw += w;
            su += w * u[i];
            suu += w * u[i] * u[i];
            sv += w * v[i];
            suv += w * u[i] * v[i];
        }
        const double determinant = sw * suu - su * su;
        if (sw <= 0.0 || std::abs(determinant) < 1e-12) {
            return Line{};
        }
        Line line;
        line.slope = (sw * suv - su * sv) / determinant;
        line.intercept = (sv - line.slope * su) / sw;
        return line;
    };
    auto residuals = [&](const Line& line) {
        double weighted = 0.0;
        double total = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            const double d = v[i] - (line.intercept + line.slope * u[i]);
            weighted += weight[i] * d * d;
            total += weight[i];
        }
        return total > 0.0 ? std::sqrt(weighted / total) : 0.0;
    };

    std::vector<double> keep(n, 1.0);
    fit.all = solve(keep);
    fit.trimmed = fit.all;
    std::vector<double> absolute(n);
    for (std::size_t pass = 0; pass < 3; ++pass) {
        for (std::size_t i = 0; i < n; ++i) {
            absolute[i] = std::abs(v[i] - (fit.trimmed.intercept + fit.trimmed.slope * u[i]));
        }
        std::vector<double> sorted = absolute;
        std::nth_element(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(n / 2),
                         sorted.end());
        const double median = std::max(sorted[n / 2], 0.2);
        std::size_t left = 0;
        for (std::size_t i = 0; i < n; ++i) {
            keep[i] = absolute[i] <= 2.0 * median ? 1.0 : 0.0;
            left += keep[i] != 0.0 ? 1u : 0u;
        }
        if (left < 3) {
            break;
        }
        fit.trimmed = solve(keep);
    }
    fit.all.rms = residuals(fit.all);
    fit.trimmed.rms = residuals(fit.trimmed);
    return fit;
}

// How far a cell's shift can be, given where it sits: the further from the centre, the more of the
// search is scale rather than translation. It is also how far a cell must stand clear of the frame's
// edge, because content beyond that edge is not in the answer at all and a peak there measures the
// resampler's edge handling instead of the picture.
int search_span(double u_x, double u_y) {
    return kAlignmentTranslationSpanPx +
           static_cast<int>(std::ceil(kAlignmentMaxScaleError * std::hypot(u_x, u_y)));
}

// Where cells may sit along one axis, `inset` clear of the frame at both ends and stepped between. The
// extremes are a scale's lever arm, so anchoring the lattice at the inset rather than at the frame corner
// keeps them: starting at the corner cost a fifth of the measured scale on a 640x480 frame.
std::vector<int> lattice_starts(int len, int cell, int inset) {
    std::vector<int> starts;
    const int last = len - inset - cell;
    if (last < inset) {
        return starts;
    }
    for (int s = inset; s < last; s += cell) {
        starts.push_back(s);
    }
    starts.push_back(last);
    return starts;
}

// A lattice place, judged on what the document offers there before any peak is searched: how much of it
// is locked, and how much luma range the document holds for the answer to be recognised against.
struct Place {
    int x0 = 0;
    int y0 = 0;
    double cx = 0.0;
    double cy = 0.0;
    double quality = 0.0;
};

std::vector<Place> candidate_places(const Frame& context, const std::vector<float>& taper, int cell_w,
                                   int cell_h, int inset) {
    std::vector<Place> all;
    const std::vector<int> starts_y = lattice_starts(context.h, cell_h, inset);
    for (int y0 : starts_y) {
        for (int x0 : lattice_starts(context.w, cell_w, inset)) {
            double mass = 0.0;
            double taper_mass = 0.0;
            double signal = 0.0;
            double energy = 0.0;
            for (int y = 0; y < cell_h; ++y) {
                for (int x = 0; x < cell_w; ++x) {
                    const double t = taper[at(x, y, cell_w)];
                    const std::size_t i = at(x0 + x, y0 + y, context.w);
                    const double w = context.weight[i] * t;
                    const double s = context.luma[i];
                    mass += w;
                    taper_mass += t;
                    signal += w * s;
                    energy += w * s * s;
                }
            }
            if (taper_mass <= 0.0 || mass < kAlignmentMinCellMass * taper_mass) {
                continue;
            }
            const double variance = energy - signal * signal / mass;
            if (variance <= kAlignmentMinCellContrast * kAlignmentMinCellContrast) {
                continue;
            }
            all.push_back(Place{x0, y0, x0 + cell_w / 2.0, y0 + cell_h / 2.0,
                                mass * std::sqrt(variance)});
        }
    }
    return all;
}

// The best candidate in each bucket of the plane, so the votes come from all of the surround and not
// from whichever part of it happens to be busiest. A fit needs places at different distances from the
// centre; a cluster of them says nothing about a scale.
std::vector<Place> spread_across(const std::vector<Place>& all, int w, int h) {
    const int side = kAlignmentBucketsPerAxis;
    std::vector<Place> best(static_cast<std::size_t>(side) * static_cast<std::size_t>(side), Place{});
    for (const Place& p : all) {
        const int bx = std::clamp(static_cast<int>(p.cx * side / w), 0, side - 1);
        const int by = std::clamp(static_cast<int>(p.cy * side / h), 0, side - 1);
        Place& slot = best[at(bx, by, side)];
        if (p.quality > slot.quality) {
            slot = p;
        }
    }
    std::vector<Place> chosen;
    for (const Place& p : best) {
        if (p.quality > 0.0) {
            chosen.push_back(p);
        }
    }
    return chosen;
}

// One raised cosine across the cell. A hard edge where two cells meet is a feature no shift can
// explain, so the evidence is faded to nothing before the border reaches it.
std::vector<float> taper_of(int cw, int ch) {
    auto ramp = [](int n) {
        std::vector<double> edge(static_cast<std::size_t>(n), 1.0);
        const int width = std::max(1, std::min(n / 4, kAlignmentCellPx / 4));
        for (int i = 0; i < width; ++i) {
            const double w =
                0.5 - 0.5 * std::cos(kPi * static_cast<double>(i) / static_cast<double>(width));
            edge[static_cast<std::size_t>(i)] = w;
            edge[static_cast<std::size_t>(n - 1 - i)] = w;
        }
        return edge;
    };
    const std::vector<double> vertical = ramp(ch);
    const std::vector<double> horizontal = ramp(cw);
    std::vector<float> out(static_cast<std::size_t>(cw) * static_cast<std::size_t>(ch), 1.0f);
    for (int y = 0; y < ch; ++y) {
        for (int x = 0; x < cw; ++x) {
            out[at(x, y, cw)] = static_cast<float>(vertical[static_cast<std::size_t>(y)] *
                                                   horizontal[static_cast<std::size_t>(x)]);
        }
    }
    return out;
}

}  // namespace

AlignmentMeasurement measure_alignment(const Image& context, const Image& answer,
                                       const Mask& locked) {
    AlignmentMeasurement result;
    if (context.empty() || answer.empty() || !locked.sized()) {
        result.refusal = "context " + (context.empty() ? "empty" : describe(context.size())) +
                         ", answer " + (answer.empty() ? "empty" : describe(answer.size())) +
                         ", locked mask " +
                         (locked.sized() ? describe(locked.size()) : "unsized");
        return result;
    }
    if (answer.size() != context.size() || locked.size() != context.size()) {
        result.refusal = "context " + describe(context.size()) + ", answer " +
                         describe(answer.size()) + ", locked mask " + describe(locked.size()) +
                         ": a scale is measured pixel against pixel, so all three must agree";
        return result;
    }

    const AnalysisPlane analysis = analysis_plane(context, answer, locked);
    const double plane = analysis.scale;
    Frame context_frame = frame_of(analysis.context, analysis.locked);
    Frame answer_frame = frame_of(analysis.answer, analysis.locked);
    if (context_frame.locked_mass <= 0.0) {
        result.refusal = "nothing is locked: the surround has no pixels to measure against";
        return result;
    }
    if (context.size().w < kAlignmentMinFramePx || context.size().h < kAlignmentMinFramePx) {
        result.refusal = "the region is " + describe(context.size()) + ", under the " +
                         std::to_string(kAlignmentMinFramePx) +
                         "px that a lattice of cells this size needs";
        return result;
    }

    result.analysis_scale = plane;

    struct Vote {
        double u_x = 0.0;
        double u_y = 0.0;
        double dx = 0.0;
        double dy = 0.0;
        double weight = 0.0;
    };
    std::vector<Vote> placed;

    const int cell = std::clamp(std::min(context_frame.w, context_frame.h) / kAlignmentCellDivisor,
                                kAlignmentMinCellPx, kAlignmentCellPx);
    const std::vector<float> taper = taper_of(cell, cell);
    const int inset = search_span(context_frame.w / 2.0, context_frame.h / 2.0);
    const std::vector<Place> candidates = candidate_places(context_frame, taper, cell, cell, inset);
    result.cells_total = static_cast<int>(candidates.size());
    const double centre_x = (context_frame.w - 1) / 2.0;
    const double centre_y = (context_frame.h - 1) / 2.0;
    for (const Place& place : spread_across(candidates, context_frame.w, context_frame.h)) {
        const double u_x = place.cx - centre_x;
        const double u_y = place.cy - centre_y;
        const int span = search_span(u_x, u_y);
        const CellPeak peak =
            cell_peak(context_frame, answer_frame, taper, place.x0, place.y0, cell, cell, span);
        if (peak.score < kAlignmentMinCellScore) {
            continue;
        }
        placed.push_back(Vote{peak.cx - centre_x, peak.cy - centre_y, peak.dx, peak.dy,
                              place.quality * peak.score});
    }

    result.cells_used = static_cast<int>(placed.size());
    if (placed.size() < 3) {
        result.refusal = "only " + std::to_string(result.cells_used) + " of " +
                         std::to_string(result.cells_total) +
                         " places the document offered were recognisable in the answer; a fit from "
                         "fewer would be a guess about the whole frame";
        return result;
    }

    std::vector<double> ux;
    std::vector<double> uy;
    std::vector<double> dx;
    std::vector<double> dy;
    std::vector<double> weight;
    for (const Vote& v : placed) {
        ux.push_back(v.u_x);
        uy.push_back(v.u_y);
        dx.push_back(v.dx);
        dy.push_back(v.dy);
        weight.push_back(v.weight);
    }
    const Fit fx = fit_lines(ux, dx, weight);
    const Fit fy = fit_lines(uy, dy, weight);
    result.alignment = Alignment{1.0 + fx.all.slope, 1.0 + fy.all.slope, fx.all.intercept / plane,
                                 fy.all.intercept / plane};
    result.robust = Alignment{1.0 + fx.trimmed.slope, 1.0 + fy.trimmed.slope,
                              fx.trimmed.intercept / plane, fy.trimmed.intercept / plane};

    result.scatter_px = std::max(fx.all.rms, fy.all.rms) / plane;
    result.measured = true;
    return result;
}

Landing best_landing(const Image& context, const Image& answer, const Mask& locked,
                     std::span<const Alignment> proposals) {
    Landing landing{};
    // Scored on the analysis plane: which proposal pays is a global question, and answering it at
    // document size would cost a resample of the document for each number.
    const AnalysisPlane analysis = analysis_plane(context, answer, locked);
    const Image landed_none = analysis.answer;
    double best_score =
        alignment_disagreement(analysis.context, landed_none, analysis.locked).value_or(0.0);
    const Alignment nothing{};
    Alignment best = nothing;
    std::string note = "nothing: the surround agrees no better under any map offered";
    // Each proposal is offered whole and axis by axis. A map is applied to a document, so an axis that
    // does not pay for itself is not a free detail: texture that cannot be localised in one direction
    // leaves that direction's slope determined by noise, and a noise-driven slope can still lower the
    // disagreement overall by pulling the other axis's residual around.
    const int axes[] = {1, 2, 3};
    for (const Alignment& proposal : proposals) {
        if (alignment_is_identity(proposal)) {
            continue;
        }
        for (const int mask : axes) {
            const Alignment candidate{
                (mask & 1) != 0 ? proposal.scale_x : 1.0,
                (mask & 2) != 0 ? proposal.scale_y : 1.0,
                (mask & 1) != 0 ? proposal.shift_x : 0.0,
                (mask & 2) != 0 ? proposal.shift_y : 0.0,
            };
            if (alignment_is_identity(candidate)) {
                continue;
            }
            Alignment scoring = candidate;
            scoring.shift_x *= analysis.scale;
            scoring.shift_y *= analysis.scale;
            // A narrow strip can leave almost no lever arm for one axis.
            // Never extrapolate its slope past the displacement searched
            // for at the frame edge, even if it fits that strip perfectly.
            const auto supported = [](int length, double scale, double shift) {
                const double half = length / 2.0;
                return scale > 0 && std::abs(scale - 1) * half + std::abs(shift) <=
                       search_span(half, 0);
            };
            if (!supported(analysis.answer.size().w, scoring.scale_x, scoring.shift_x) ||
                !supported(analysis.answer.size().h, scoring.scale_y, scoring.shift_y)) {
                continue;
            }
            const Image landed = resample_lanczos3_affine(analysis.answer, scoring);
            const double score =
                alignment_disagreement(analysis.context, landed, analysis.locked).value_or(0.0);
            if (score < best_score) {
                best_score = score;
                best = candidate;
                note = std::string("landed by ") + (mask == 3 ? "both axes"
                                            : mask == 1 ? "the x axis"
                                                        : "the y axis") +
                       " of the map " + describe(proposal);
            }
        }
    }
    landing.alignment = best;
    landing.disagreement = best_score;
    landing.note = note;
    return landing;
}

std::optional<double> alignment_disagreement(const Image& context, const Image& answer,
                                             const Mask& locked) {
    if (context.empty() || answer.empty() || !locked.sized()) {
        return std::nullopt;
    }
    if (answer.size() != context.size() || locked.size() != context.size()) {
        return std::nullopt;
    }
    const AnalysisPlane analysis = analysis_plane(context, answer, locked);
    if (analysis.scale < 1.0) {
        return alignment_disagreement(analysis.context, analysis.answer, analysis.locked);
    }
    const Frame context_frame = frame_of(context, locked);
    if (context_frame.locked_mass <= 0.0) {
        return std::nullopt;
    }
    const Frame answer_frame = frame_of(answer, locked);
    double total = 0.0;
    for (std::size_t i = 0; i < context_frame.luma.size(); ++i) {
        total += context_frame.weight[i] * std::abs(context_frame.luma[i] - answer_frame.luma[i]);
    }
    return total / context_frame.locked_mass;
}

}  // namespace noise
