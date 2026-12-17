// SPDX-License-Identifier: Apache-2.0
#include "ai/edge_alignment.h"

#include "core/resample.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace noise::ai {
namespace {

constexpr int kStep = 16;
constexpr int kRadius = 2;
constexpr int kMaxWindows = 1024;
constexpr int kMinSamples = 128;
constexpr double kMinContrast = 8;
constexpr double kMinScore = 0.94;
constexpr double kMinGain = 0.04;
constexpr double kMinSeparation = 0.02;
constexpr double kMinEdgeImprovement = 0.10;

struct Sample {
    double value;
    const std::uint8_t* pixel;
};

double grey(const std::uint8_t* p) {
    return (p[0] + 2 * p[1] + p[2]) * 0.25;
}

// Compare every shift on exactly the same pixels. Neither side of a
// correspondence may sample the replacement, even at the search limit.
bool clear(const Mask& mask, const Image& patch, int x, int y) {
    for (int j = y - kRadius; j <= y + kRadius; ++j) {
        const auto row = mask.row(j);
        const auto* p = patch.at(x - kRadius, j);
        for (int i = x - kRadius; i <= x + kRadius; ++i, p += kChannels) {
            if (row[static_cast<std::size_t>(i)] || p[3] != 255) {
                return false;
            }
        }
    }
    return true;
}

Vec2 measure(const Image& patch, const Image& context, const Mask& mask, int cx, int cy) {
    const auto [w, h] = patch.size();
    std::vector<Sample> samples;
    double sum = 0, squares = 0;
    for (int y = std::max(kRadius, cy - kStep); y < std::min(h - kRadius, cy + kStep); ++y) {
        for (int x = std::max(kRadius, cx - kStep); x < std::min(w - kRadius, cx + kStep); ++x) {
            if (mask.coverage(x, y) || context.at(x, y)[3] != 255 || !clear(mask, patch, x, y)) {
                continue;
            }
            const double value = grey(context.at(x, y));
            samples.push_back({value, patch.at(x, y)});
            sum += value;
            squares += value * value;
        }
    }
    const double n = static_cast<double>(samples.size());
    if (n < kMinSamples || squares - sum * sum / n < kMinContrast * kMinContrast * n) {
        return {};
    }
    double best = 0, second = 0, identity = 0;
    Vec2 shift;
    for (int dy = -kRadius; dy <= kRadius; ++dy) {
        for (int dx = -kRadius; dx <= kRadius; ++dx) {
            double b = 0, bb = 0, ab = 0;
            for (const auto& s : samples) {
                const double value = grey(s.pixel + (dy * w + dx) * kChannels);
                b += value;
                bb += value * value;
                ab += s.value * value;
            }
            const double variance = bb - b * b / n;
            const double score = variance < kMinContrast * kMinContrast * n ? 0 :
                (ab - sum * b / n) / std::sqrt((squares - sum * sum / n) * variance);
            if (!dx && !dy) {
                identity = score;
            }
            if (score > best) {
                second = best;
                best = score;
                shift = {double(dx), double(dy)};
            } else {
                second = std::max(second, score);
            }
        }
    }
    if (best < kMinScore || best - identity < kMinGain || best - second < kMinSeparation) {
        return {};
    }
    return shift;
}

struct Node {
    bool boundary = false;
    Vec2 vote{};
    Vec2 offset{};
};

struct Grid {
    int cols, rows;
    std::vector<Node> nodes;

    explicit Grid(Extent size)
        : cols((size.w + kStep - 1) / kStep + 1), rows((size.h + kStep - 1) / kStep + 1),
          nodes(static_cast<std::size_t>(rows) * static_cast<std::size_t>(cols)) {}

    Node& at(int i, int j) { return nodes[static_cast<std::size_t>(j * cols + i)]; }
};

bool moved(Vec2 shift) {
    return shift.x != 0 || shift.y != 0;
}

Vec2 lerp(Vec2 a, Vec2 b, double t) {
    return {std::lerp(a.x, b.x, t), std::lerp(a.y, b.y, t)};
}

int supported_shifts(Grid& grid, const Image& patch, const Image& context, const Mask& selection) {
    int windows = 0;
    for (const auto& run : selection.boundary()) {
        const bool horizontal = run.side == MaskSide::up || run.side == MaskSide::down;
        for (int p = run.from; p < run.to; ++p) {
            const int i = ((horizontal ? p : run.fixed) + kStep / 2) / kStep;
            const int j = ((horizontal ? run.fixed : p) + kStep / 2) / kStep;
            if (!grid.at(i, j).boundary) {
                grid.at(i, j).boundary = true;
                if (++windows > kMaxWindows) {
                    return 0;
                }
            }
        }
    }
    for (int j = 0; j < grid.rows; ++j) {
        for (int i = 0; i < grid.cols; ++i) {
            if (grid.at(i, j).boundary) {
                grid.at(i, j).vote = measure(patch, context, selection, i * kStep, j * kStep);
            }
        }
    }
    // A single peak cannot move pixels. Adjacent windows must
    // pick the same displacement; unsupported nodes anchor the identity.
    int supported = 0;
    for (int j = 0; j < grid.rows; ++j) {
        for (int i = 0; i < grid.cols; ++i) {
            const auto vote = grid.at(i, j).vote;
            if (!moved(vote)) {
                continue;
            }
            int agree = 0;
            for (int y = std::max(0, j - 1); y <= std::min(grid.rows - 1, j + 1); ++y) {
                for (int x = std::max(0, i - 1); x <= std::min(grid.cols - 1, i + 1); ++x) {
                    const auto other = grid.at(x, y).vote;
                    agree += other.x == vote.x && other.y == vote.y;
                }
            }
            if (agree >= 2) {
                grid.at(i, j).offset = vote;
                ++supported;
            }
        }
    }
    return supported;
}

}  // namespace

int align_edge(Image& patch, const Image& context, const Mask& selection) {
    if (patch.empty() || patch.size() != context.size() || patch.size() != selection.size()) {
        return 0;
    }
    Grid grid(selection.size());
    const int supported = supported_shifts(grid, patch, context, selection);
    if (!supported) {
        return 0;
    }
    Image candidate = patch;
    const auto [w, h] = patch.size();
    double before = 0, after = 0;
    for (int j = 0; j + 1 < grid.rows; ++j) {
        for (int i = 0; i + 1 < grid.cols; ++i) {
            const Vec2 a = grid.at(i, j).offset, b = grid.at(i + 1, j).offset;
            const Vec2 c = grid.at(i, j + 1).offset, d = grid.at(i + 1, j + 1).offset;
            if (!moved(a) && !moved(b) && !moved(c) && !moved(d)) {
                continue;
            }
            for (int y = j * kStep; y < std::min(h, (j + 1) * kStep); ++y) {
                const double v = double(y % kStep) / kStep;
                for (int x = i * kStep; x < std::min(w, (i + 1) * kStep); ++x) {
                    const Vec2 shift = lerp(lerp(a, c, v), lerp(b, d, v), double(x % kStep) / kStep);
                    if (!moved(shift) || !sample_opaque_lanczos3(
                            patch, {x + shift.x, y + shift.y}, candidate.at(x, y))) {
                        continue;
                    }
                    if (!selection.coverage(x, y) && context.at(x, y)[3] == 255) {
                        const double want = grey(context.at(x, y));
                        before += std::abs(want - grey(patch.at(x, y)));
                        after += std::abs(want - grey(candidate.at(x, y)));
                    }
                }
            }
        }
    }
    // Score the interpolated result, not just the integer peaks.
    if (after >= before * (1 - kMinEdgeImprovement)) {
        return 0;
    }
    patch = std::move(candidate);
    return supported;
}

}  // namespace noise::ai
