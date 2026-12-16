// SPDX-License-Identifier: Apache-2.0
#include "core/resample.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <vector>

namespace noise {
namespace {

constexpr double kLanczosRadius = 3.0;
constexpr double kPi = 3.14159265358979323846;

double sinc(double x) {
    if (x == 0.0) {
        return 1.0;
    }
    const double px = kPi * x;
    return std::sin(px) / px;
}

double lanczos3(double x) {
    if (x == 0.0) {
        return 1.0;
    }
    if (x <= -kLanczosRadius || x >= kLanczosRadius) {
        return 0.0;
    }
    return sinc(x) * sinc(x / kLanczosRadius);
}

// The taps one axis contributes to each output index. `taps` is the same for every index so the
// weights are a flat table, and the window slides instead of changing size.
struct Axis {
    int taps = 0;
    std::vector<int> from{};      // one per output index, clamped into the source
    std::vector<float> weights{};  // out_len * taps, each row summing to 1
};

// Where an output pixel looks in the source: `centre(out) = out * slope + offset`. A plain resample
// and an aligned one differ only by this, so they share the filter rather than carrying two.
Axis build_axis_mapped(int in_len, int out_len, double slope, double offset) {
    Axis axis;
    // Widening the support when reducing is the whole difference between a resample and an alias:
    // a source sampled more coarsely than its own detail has to be averaged over the whole span.
    const double stretch = std::max(1.0, std::abs(slope));
    const double width = kLanczosRadius * stretch;
    axis.taps = std::min(in_len, static_cast<int>(std::ceil(2.0 * width)) + 1);
    axis.from.resize(static_cast<std::size_t>(out_len));
    axis.weights.resize(static_cast<std::size_t>(out_len) * static_cast<std::size_t>(axis.taps));
    for (int out = 0; out < out_len; ++out) {
        const double centre = static_cast<double>(out) * slope + offset;
        const int start =
            std::clamp(static_cast<int>(std::ceil(centre - width)), 0, in_len - axis.taps);
        axis.from[static_cast<std::size_t>(out)] = start;
        double sum = 0.0;
        for (int t = 0; t < axis.taps; ++t) {
            const double w =
                lanczos3((static_cast<double>(start + t) - centre) / stretch);
            axis.weights[static_cast<std::size_t>(out) * static_cast<std::size_t>(axis.taps) +
                         static_cast<std::size_t>(t)] = static_cast<float>(w);
            sum += w;
        }
        // A window truncated by the border still has to add up to one, or a resample would darken
        // the edge of every picture it touches.
        if (sum <= 0.0) {
            const int nearest = std::clamp(static_cast<int>(std::lround(centre)), 0, in_len - 1);
            for (int t = 0; t < axis.taps; ++t) {
                axis.weights[static_cast<std::size_t>(out) * static_cast<std::size_t>(axis.taps) +
                             static_cast<std::size_t>(t)] =
                    start + t == nearest ? 1.0f : 0.0f;
            }
        } else if (sum != 1.0) {
            for (int t = 0; t < axis.taps; ++t) {
                axis.weights[static_cast<std::size_t>(out) * static_cast<std::size_t>(axis.taps) +
                             static_cast<std::size_t>(t)] /= static_cast<float>(sum);
            }
        }
    }
    return axis;
}

Axis build_axis(int in_len, int out_len) {
    const double slope = static_cast<double>(in_len) / static_cast<double>(out_len);
    return build_axis_mapped(in_len, out_len, slope, 0.5 * slope - 0.5);
}

// Sampling position `in((o - c - shift) / scale + c)`, so the frame centre stays put under a scale.
Axis build_axis_affine(int len, double scale, double shift) {
    const double centre = (len - 1) / 2.0;
    return build_axis_mapped(len, len, 1.0 / scale,
                             centre - (centre + shift) / scale);
}

// Premultiplied samples, row-major, one float per channel: the filter is linear and has to be, so
// the values it mixes have to be the ones that add up. Float rather than double because the plane is
// crop-sized and 32 bytes a pixel is a different order of allocation than 16.
std::vector<float> premultiply(const Image& src) {
    std::vector<float> plane(static_cast<std::size_t>(src.size().w) *
                             static_cast<std::size_t>(src.size().h) * kChannels);
    for (int y = 0; y < src.size().h; ++y) {
        for (int x = 0; x < src.size().w; ++x) {
            const std::uint8_t* p = src.at(x, y);
            const double amount = static_cast<double>(p[3]) / 255.0;
            float* to = plane.data() + (static_cast<std::size_t>(y) *
                                            static_cast<std::size_t>(src.size().w) +
                                        static_cast<std::size_t>(x)) *
                                           kChannels;
            for (int c = 0; c < 3; ++c) {
                to[static_cast<std::size_t>(c)] = static_cast<float>(static_cast<double>(p[c]) * amount);
            }
            to[3] = static_cast<float>(p[3]);
        }
    }
    return plane;
}

std::uint8_t byte_from_unit(double value) {
    return static_cast<std::uint8_t>(std::clamp(std::lround(value), 0L, 255L));
}

// Two separable passes over premultiplied samples; the axes say the output size, so the plain and
// the aligned entry point below are the same filter.
Image filter_axes(const Image& src, const Axis& horizontal, const Axis& vertical) {
    const Extent size{static_cast<int>(horizontal.from.size()),
                      static_cast<int>(vertical.from.size())};
    const std::size_t taps_x = static_cast<std::size_t>(horizontal.taps);

    // Across first: the intermediate is source-tall and destination-wide, and the pass down writes
    // straight into the result, so the plane of floats is the only large buffer beyond the images.
    std::vector<float> wide = premultiply(src);
    std::vector<float> across(static_cast<std::size_t>(src.size().h) *
                              static_cast<std::size_t>(size.w) * kChannels);
    for (int y = 0; y < src.size().h; ++y) {
        const std::size_t row = static_cast<std::size_t>(y) * static_cast<std::size_t>(src.size().w);
        for (int x = 0; x < size.w; ++x) {
            const std::size_t w = static_cast<std::size_t>(x) * taps_x;
            const float* weight = horizontal.weights.data() + w;
            const int from = horizontal.from[static_cast<std::size_t>(x)];
            float* to = across.data() +
                        (static_cast<std::size_t>(y) * static_cast<std::size_t>(size.w) +
                         static_cast<std::size_t>(x)) *
                            kChannels;
            for (int t = 0; t < horizontal.taps; ++t) {
                const float* sample = wide.data() +
                                      (row + static_cast<std::size_t>(from + t)) * kChannels;
                for (int c = 0; c < kChannels; ++c) {
                    to[static_cast<std::size_t>(c)] +=
                        weight[static_cast<std::size_t>(t)] * sample[static_cast<std::size_t>(c)];
                }
            }
        }
    }

    Image out = Image::filled(size, 0, 0, 0, 0);
    const std::size_t stride = static_cast<std::size_t>(size.w) * kChannels;
    for (int y = 0; y < size.h; ++y) {
        const int from = vertical.from[static_cast<std::size_t>(y)];
        const float* weight = vertical.weights.data() +
                              static_cast<std::size_t>(y) * static_cast<std::size_t>(vertical.taps);
        for (int x = 0; x < size.w; ++x) {
            float mixed[kChannels] = {0.0f, 0.0f, 0.0f, 0.0f};
            for (int t = 0; t < vertical.taps; ++t) {
                const float* sample =
                    across.data() +
                    (static_cast<std::size_t>(from + t)) * stride +
                    static_cast<std::size_t>(x) * kChannels;
                for (int c = 0; c < kChannels; ++c) {
                    mixed[c] += weight[static_cast<std::size_t>(t)] * sample[static_cast<std::size_t>(c)];
                }
            }
            std::uint8_t* to = out.at(x, y);
            to[3] = byte_from_unit(static_cast<double>(mixed[3]));
            if (to[3] == 0) {
                // No amount left means no colour to carry, and dividing by what the filter left
                // behind would invent one: weights that are arithmetic noise against a transparent
                // pixel still multiply the neighbours' colours. The divisor below is the alpha that
                // is actually stored, so a pixel is never self-inconsistent by a step.
                std::memcpy(to, kEmptyPixel, kChannels);
                continue;
            }
            const double amount = static_cast<double>(to[3]) / 255.0;
            for (int c = 0; c < 3; ++c) {
                to[c] = byte_from_unit(static_cast<double>(mixed[c]) / amount);
            }
        }
    }
    return out;
}

}  // namespace

Image resample_lanczos3(const Image& src, Extent size) {
    if (src.empty() || size.w <= 0 || size.h <= 0) {
        return Image{};
    }
    return filter_axes(src, build_axis(src.size().w, size.w), build_axis(src.size().h, size.h));
}

Image resample_lanczos3_affine(const Image& src, const Alignment& alignment) {
    if (src.empty()) {
        return Image{};
    }
    return filter_axes(src, build_axis_affine(src.size().w, alignment.scale_x, alignment.shift_x),
                       build_axis_affine(src.size().h, alignment.scale_y, alignment.shift_y));
}

bool sample_opaque_lanczos3(const Image& src, Vec2 point, std::uint8_t* out) {
    constexpr int taps = 2 * kResampleRadiusPx;
    const int left = static_cast<int>(std::floor(point.x)) - kResampleRadiusPx + 1;
    const int top = static_cast<int>(std::floor(point.y)) - kResampleRadiusPx + 1;
    if (!Rect{left, top, taps, taps}.inside(src.size())) {
        return false;
    }
    double wx[taps];
    for (int i = 0; i < taps; ++i) {
        wx[i] = lanczos3(left + i - point.x);
    }
    double rgb[3]{};
    double total = 0;
    for (int j = 0; j < taps; ++j) {
        const double wy = lanczos3(top + j - point.y);
        const auto* p = src.at(left, top + j);
        for (int i = 0; i < taps; ++i, p += kChannels) {
            if (p[3] != 255) {
                return false;
            }
            const double weight = wx[i] * wy;
            total += weight;
            for (int c = 0; c < 3; ++c) {
                rgb[c] += weight * p[c];
            }
        }
    }
    for (int c = 0; c < 3; ++c) {
        out[c] = byte_from_unit(rgb[c] / total);
    }
    out[3] = 255;
    return true;
}

Mask resample_coverage_lanczos3(const Mask& src, Extent size) {
    if (!src.sized() || size.w <= 0 || size.h <= 0) {
        return Mask{};
    }
    const Axis horizontal = build_axis(src.size().w, size.w);
    const Axis vertical = build_axis(src.size().h, size.h);
    const std::size_t taps_x = static_cast<std::size_t>(horizontal.taps);

    std::vector<float> across(static_cast<std::size_t>(src.size().h) *
                              static_cast<std::size_t>(size.w),
                              0.0f);
    for (int y = 0; y < src.size().h; ++y) {
        for (int x = 0; x < size.w; ++x) {
            const float* weight =
                horizontal.weights.data() + static_cast<std::size_t>(x) * taps_x;
            const int from = horizontal.from[static_cast<std::size_t>(x)];
            float sum = 0.0f;
            for (int t = 0; t < horizontal.taps; ++t) {
                sum += weight[static_cast<std::size_t>(t)] *
                       static_cast<float>(src.coverage(from + t, y));
            }
            across[static_cast<std::size_t>(y) * static_cast<std::size_t>(size.w) +
                   static_cast<std::size_t>(x)] = sum;
        }
    }

    Mask out(size);
    for (int y = 0; y < size.h; ++y) {
        const int from = vertical.from[static_cast<std::size_t>(y)];
        const float* weight = vertical.weights.data() +
                              static_cast<std::size_t>(y) * static_cast<std::size_t>(vertical.taps);
        for (int x = 0; x < size.w; ++x) {
            float sum = 0.0f;
            for (int t = 0; t < vertical.taps; ++t) {
                sum += weight[static_cast<std::size_t>(t)] *
                       across[static_cast<std::size_t>(from + t) *
                                   static_cast<std::size_t>(size.w) +
                               static_cast<std::size_t>(x)];
            }
            out.row(y)[static_cast<std::size_t>(x)] = byte_from_unit(sum);
        }
    }
    return out;
}

}  // namespace noise

namespace noise {
Mask resample_coverage_linear(const Mask& src, Extent target) {
    if (!src.sized() || target.w <= 0 || target.h <= 0) {
        return Mask{};
    }
    Mask out(target);
    const double sx = static_cast<double>(src.size().w) / target.w;
    const double sy = static_cast<double>(src.size().h) / target.h;
    for (int y = 0; y < target.h; ++y) {
        const double py = (y + 0.5) * sy - 0.5;
        const int y0 = static_cast<int>(std::floor(py));
        const double fy = std::clamp(py - y0, 0.0, 1.0);
        for (int x = 0; x < target.w; ++x) {
            const double px = (x + 0.5) * sx - 0.5;
            const int x0 = static_cast<int>(std::floor(px));
            const double fx = std::clamp(px - x0, 0.0, 1.0);
            const auto at = [&](int ox, int oy) {
                return static_cast<double>(src.coverage(
                    std::clamp(ox, 0, src.size().w - 1),
                    std::clamp(oy, 0, src.size().h - 1)));
            };
            const double a = at(x0, y0) * (1.0 - fx) + at(x0 + 1, y0) * fx;
            const double b = at(x0, y0 + 1) * (1.0 - fx) + at(x0 + 1, y0 + 1) * fx;
            out.row(y)[static_cast<std::size_t>(x)] = static_cast<std::uint8_t>(
                std::clamp(std::lround(a * (1.0 - fy) + b * fy), 0L, 255L));
        }
    }
    return out;
}
}  // namespace noise
