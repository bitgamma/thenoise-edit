// SPDX-License-Identifier: Apache-2.0
#include "ai/colour_match.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace noise::ai {
namespace {

constexpr int kSampleSide = 128;
constexpr int kMinFitPairs = 128;
constexpr double kMinGain = 0.5;
constexpr double kMaxGain = 2.0;
constexpr double kMaxRamp = 32.0;
constexpr double kDetailLimit = 14.0;
constexpr double kMinDetailCorrelation = 0.70;
constexpr double kMinImprovement = 0.10;
constexpr double kStrongImprovement = 3;
constexpr double kMinLevels = 0.4;
constexpr double kMaxTypicalError = 16;
constexpr double kMinCorrelation = 0.90;
constexpr double kFlatVariance = 4;

double position(int i, int length) {
    return (2.0 * i + 1 - length) / length;
}

double detail(const Image& image, int x, int y, int c) {
    const auto* p = image.at(x, y);
    if (x == 0 || y == 0 || x + 1 == image.size().w || y + 1 == image.size().h ||
        p[3] != 255 || p[-kChannels + 3] != 255 || p[kChannels + 3] != 255 ||
        image.at(x, y - 1)[3] != 255 || image.at(x, y + 1)[3] != 255) {
        return 0;
    }
    return p[c] - 0.25 * (p[c - kChannels] + p[c + kChannels] +
                          image.at(x, y - 1)[c] + image.at(x, y + 1)[c]);
}

struct Pair {
    double x, y;
    double value, difference;
    double high, reference_high;
};

struct Correction {
    double offset = 0;
    double gain = 0;
    double dx = 0;
    double dy = 0;
    double sharpness = 0;

    double predict(double x, double y, double value, double high) const {
        return offset + gain * value + dx * x + dy * y +
               std::clamp(sharpness * high, -kDetailLimit, kDetailLimit);
    }
};

// Fit the difference, not the colour of the replacement. Regularising
// towards zero leaves unsupported directions (e.g. a flat sky) unchanged.
using Row = std::array<double, 6>;
using Equations = std::array<Row, 5>;

Correction solve(Equations& sums, bool bound) {
    const double weight = sums[0][0];
    if (weight == 0) {
        return {};
    }
    const Row means = sums[0];
    constexpr double kRidge[]{0, 4, 0.001, 0.001, 4};
    for (std::size_t i = 0; i < sums.size(); ++i) {
        sums[i][i] += weight * kRidge[i];
        const double pivot = sums[i][i];
        for (double& v : sums[i]) {
            v /= pivot;
        }
        for (std::size_t j = 0; j < sums.size(); ++j) {
            if (j != i) {
                const double factor = sums[j][i];
                for (std::size_t k = i; k < sums[j].size(); ++k) {
                    sums[j][k] -= factor * sums[i][k];
                }
            }
        }
    }
    if (!bound) {
        return {sums[0].back(), sums[1].back(), sums[2].back(), sums[3].back(), sums[4].back()};
    }
    Correction fit;
    fit.gain = std::clamp(sums[1].back(), kMinGain - 1, kMaxGain - 1);
    if (fit.gain == sums[1].back()) {
        fit.dx = std::clamp(sums[2].back(), -kMaxRamp, kMaxRamp);
        fit.dy = std::clamp(sums[3].back(), -kMaxRamp, kMaxRamp);
        // On a checkerboard the high-pass signal is twice the amplitude.
        fit.sharpness = std::clamp(sums[4].back(), (kMinGain - 1 - fit.gain) / 2,
                                   (kMaxGain - 1 - fit.gain) / 2);
    }
    fit.offset = (means.back() - fit.gain * means[1] - fit.dx * means[2] -
                  fit.dy * means[3] - fit.sharpness * means[4]) / weight;
    return fit;
}

Correction estimate(const std::vector<Pair>& pairs) {
    double sum = 0, energy = 0, product = 0, high = 0, reference = 0, delta = 0;
    for (std::size_t i = 0; i < pairs.size(); i += 2) {
        const Pair& p = pairs[i];
        sum += p.value;
        delta += p.difference;
        energy += p.value * p.value;
        high += p.high * p.high;
        reference += p.reference_high * p.reference_high;
        product += p.high * p.reference_high;
    }
    const double n = static_cast<double>((pairs.size() + 1) / 2);
    if (energy - sum * sum / n < kFlatVariance * n) {
        return Correction{delta / n};
    }
    // Displaced edges are not evidence for blurring the answer.
    const bool texture = product > kMinDetailCorrelation * std::sqrt(high * reference);
    Correction fit;
    // Reweight by residual, so a repainted object in the surround cannot
    // set the contrast of the whole edit. Odd samples never enter the fit.
    constexpr double kScales[]{32, 12, 5, 3};
    for (std::size_t pass = 0; pass < std::size(kScales); ++pass) {
        const double scale = kScales[pass];
        Equations sums{};
        for (std::size_t i = 0; i < pairs.size(); i += 2) {
            const Pair& p = pairs[i];
            const double residual = p.difference - fit.predict(p.x, p.y, p.value, p.high);
            const double w = 1 / (1 + residual * residual / (scale * scale));
            const Row row{1, p.value, p.x, p.y, texture ? p.high : 0, p.difference};
            for (std::size_t j = 0; j < sums.size(); ++j) {
                for (std::size_t k = 0; k < row.size(); ++k) {
                    sums[j][k] += w * w * row[j] * row[k];
                }
            }
        }
        // A gain exceeding the safety cap isn't evidence against the
        // brighter half of the samples. Clamp only the final prediction.
        fit = solve(sums, pass + 1 == std::size(kScales));
    }
    return fit;
}

using Model = std::array<Correction, 3>;
using Samples = std::array<std::vector<Pair>, 3>;

bool improves(const Samples& samples, const Model& model) {
    double before = 0, after = 0;
    const double n = static_cast<double>(samples.front().size() / 2);
    for (std::size_t c = 0; c < samples.size(); ++c) {
        double a = 0, b = 0, aa = 0, bb = 0, ab = 0;
        int close = 0;
        for (std::size_t i = 1; i < samples[c].size(); i += 2) {
            const Pair& p = samples[c][i];
            const double change = model[c].predict(p.x, p.y, p.value, p.high);
            before += std::abs(p.difference);
            after += std::abs(p.difference - change);
            close += std::abs(p.difference - change) < kMaxTypicalError;
            const double target = p.value + p.difference;
            a += p.value;
            b += target;
            aa += p.value * p.value;
            bb += target * target;
            ab += p.value * target;
        }
        // Regressing an unrelated picture towards its mean can also lower
        // absolute error. If residuals remain large require shared structure.
        const double variance = aa - a * a / n;
        if ((close < n / 2 || model[c].gain <= kMinGain - 1) && variance >= kFlatVariance * n &&
            ab - a * b / n <= kMinCorrelation * std::sqrt(variance * std::max(0.0, bb - b * b / n))) {
            return false;
        }
    }
    return before - after >= std::clamp(kMinImprovement * before, kMinLevels * 3 * n,
                                       kStrongImprovement * 3 * n);
}

Samples sample(const Image& patch, const Image& original, const Mask& reach) {
    Samples samples;
    const auto [w, h] = patch.size();
    const int sx = (w + kSampleSide - 1) / kSampleSide;
    const int sy = (h + kSampleSide - 1) / kSampleSide;
    // Jitter within each tile: a fixed stride aliases blinds and woven fabric.
    unsigned state = 1;
    for (int v = 0; v < h; v += sy) {
        for (int u = 0; u < w; u += sx) {
            state = state * 1664525u + 1013904223u;
            const int x = u + static_cast<int>((state >> 16) % static_cast<unsigned>(std::min(w - u, sx)));
            const int y = v + static_cast<int>((state & 65535u) % static_cast<unsigned>(std::min(h - v, sy)));
            const auto* a = patch.at(x, y);
            const auto* b = original.at(x, y);
            if (reach.coverage(x, y) || !a[3] || !b[3]) {
                continue;
            }
            const bool inside = !reach.coverage(x - 1, y) && !reach.coverage(x + 1, y) &&
                                !reach.coverage(x, y - 1) && !reach.coverage(x, y + 1);
            for (int c = 0; c < 3; ++c) {
                samples[static_cast<std::size_t>(c)].push_back(
                    {position(x, w), position(y, h), double(a[c]), double(b[c] - a[c]),
                     inside ? detail(patch, x, y, c) : 0, inside ? detail(original, x, y, c) : 0});
            }
        }
    }
    // Interleaving alone can put every dark stripe in the training half.
    for (std::size_t i = samples.front().size(); i > 1; --i) {
        state = state * 1664525u + 1013904223u;
        for (auto& channel : samples) {
            std::swap(channel[i - 1], channel[state % i]);
        }
    }
    return samples;
}

}  // namespace

bool colour_match_drift(Image& patch, const Image& original, const Mask& reach) {
    if (patch.empty() || patch.size() != original.size() || patch.size() != reach.size()) {
        return false;
    }
    const Samples pairs = sample(patch, original, reach);
    if (pairs.front().size() < kMinFitPairs) {
        return false;
    }
    Model model;
    for (std::size_t c = 0; c < model.size(); ++c) {
        model[c] = estimate(pairs[c]);
    }
    if (!improves(pairs, model)) {
        return false;
    }
    const bool sharpen = std::any_of(model.begin(), model.end(), [](const Correction& fit) {
        return fit.sharpness != 0;
    });
    const Image input = sharpen ? patch : Image{};
    const auto [w, h] = patch.size();
    bool corrected = false;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            auto* p = patch.at(x, y);
            if (!p[3]) {
                continue;
            }
            for (int c = 0; c < 3; ++c) {
                const auto& fit = model[static_cast<std::size_t>(c)];
                const double high = sharpen ? detail(input, x, y, c) : 0;
                const double change = fit.predict(position(x, w), position(y, h), p[c], high);
                const auto value = static_cast<std::uint8_t>(
                    std::clamp(std::lround(p[c] + change), 0L, 255L));
                corrected |= p[c] != value;
                p[c] = value;
            }
        }
    }
    return corrected;
}

}  // namespace noise::ai
