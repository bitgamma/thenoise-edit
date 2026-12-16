// SPDX-License-Identifier: Apache-2.0
#include "test.h"

#include "ai/compose.h"
#include "core/blend.h"
#include "core/resample.h"
#include "io/png.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {
using namespace noise;
using namespace noise::ai;

constexpr Extent kSize{320, 256};
constexpr Rect kBox{88, 64, 144, 128};
constexpr Rect kSubject{136, 108, 48, 40};
constexpr CompositePolicy kHard{0, true, 6};

std::uint8_t byte(double n) {
    return static_cast<std::uint8_t>(std::clamp(std::lround(n), 0L, 255L));
}

int grain(int x, int y) {
    unsigned n = static_cast<unsigned>(x) * 0x9e3779b9u + static_cast<unsigned>(y) * 0x7f4a7c15u;
    n = (n ^ (n >> 16)) * 0x85ebca6bu;
    return static_cast<int>(n >> 28) - 8;
}

// Staggered mortar lines, a diagonal shadow, shutters, uneven lighting and grain.
Image facade() {
    Image image = Image::filled(kSize, 0, 0, 0, 255);
    for (int y = 0; y < kSize.h; ++y) {
        for (int x = 0; x < kSize.w; ++x) {
            const int row = y / 13;
            const int u = x + 17 * (row % 2);
            const bool shutter = x % 101 < 36 && y % 104 > 30;
            const bool mortar = y % 13 == 0 || u % 35 < 2;
            const double light = 24 * std::sin(x * 0.047 + y * 0.021) + grain(x, y) +
                                 (x + 2 * y < 350 ? 32 : -14);
            const int brick = mortar ? 165 : 103 + 3 * grain(u / 35, row);
            auto* p = image.at(x, y);
            p[0] = byte(light + (shutter ? 64 + (y % 4) * 30 : brick + 28));
            p[1] = byte(light + (shutter ? 75 + (y % 4) * 30 : brick));
            p[2] = byte(light + (shutter ? 92 + (y % 4) * 30 : brick - 12));
        }
    }
    return image;
}

// Uneven illumination and a continuum of feature sizes without a grid.
Image mottled_surface() {
    Image image = Image::filled(kSize, 0, 0, 0, 255);
    for (int y = 0; y < kSize.h; ++y) {
        for (int x = 0; x < kSize.w; ++x) {
            double tone = 118 + 22 * std::cos(y * 0.018) + 0.6 * grain(x, y);
            for (int s : {2, 5, 11, 23, 47}) {
                const double u = double(x % s) / s;
                const double v = double(y % s) / s;
                const int i = x / s + s, j = y / s;
                const double a = std::lerp(grain(i, j), grain(i + 1, j), u);
                const double b = std::lerp(grain(i, j + 1), grain(i + 1, j + 1), u);
                tone += std::sqrt(s) * std::lerp(a, b, v);
            }
            auto* p = image.at(x, y);
            p[0] = byte(tone + 14);
            p[1] = byte(0.85 * tone + 24);
            p[2] = byte(0.66 * tone + 38 + 9 * std::sin(x * 0.07));
        }
    }
    return image;
}

Image replace(const Image& scene, Rect subject) {
    Image image = scene;
    for (int y = subject.y; y < subject.bottom(); ++y) {
        for (int x = subject.x; x < subject.right(); ++x) {
            auto* p = image.at(x, y);
            p[0] = byte(42 + (x % 5) * 9);
            p[1] = byte(173 + (y % 3) * 12);
            p[2] = 138;
        }
    }
    return image;
}

Image cast(Image image, bool spatial) {
    for (int y = 0; y < kSize.h; ++y) {
        for (int x = 0; x < kSize.w; ++x) {
            auto* p = image.at(x, y);
            const double drift = spatial ? 0.12 * (x - 160) - 0.09 * (y - 128) : 0;
            p[0] = byte(0.81 * p[0] + 11 + drift);
            p[1] = byte(0.88 * p[1] + 24 + drift);
            p[2] = byte(0.94 * p[2] + 19 + drift * 0.5);
        }
    }
    return image;
}

Image soften(const Image& in) {
    Image image = in;
    for (int y = 1; y < kSize.h - 1; ++y) {
        for (int x = 1; x < kSize.w - 1; ++x) {
            for (int c = 0; c < 3; ++c) {
                const int sum = in.at(x - 1, y)[c] + in.at(x + 1, y)[c] +
                                in.at(x, y - 1)[c] + in.at(x, y + 1)[c];
                image.at(x, y)[c] = byte(0.6 * in.at(x, y)[c] + 0.1 * sum);
            }
        }
    }
    return image;
}

Image bend(const Image& in) {
    Image image = in;
    for (int y = 0; y < kSize.h; ++y) {
        const double dx = 2 * std::sin(y * 6.283185307 / kSize.h);
        for (int x = 2; x < kSize.w - 2; ++x) {
            const int i = std::min(1, static_cast<int>(std::floor(dx)));
            const double f = dx - i;
            for (int c = 0; c < 3; ++c) {
                image.at(x, y)[c] = byte((1 - f) * in.at(x + i, y)[c] +
                                         f * in.at(x + i + 1, y)[c]);
            }
        }
    }
    return image;
}

struct Error {
    bool exact = false;
    double shoulder = 0;
    double jump = 0;
    double gradient = 0;
    double detail = 0;
    double subject = 0;
    double displacement = 0;
    int outside = 0;
    int partial = 0;
};

// The bend is horizontal and largest on the top and bottom cuts. Recover
// residual phase there, independently of any map the compositor reports.
double displacement(const Image& truth, const Image& out, Rect box) {
    double total = 0;
    int blocks = 0;
    constexpr int width = 16;
    for (int y : {box.y, box.bottom() - 4}) {
        for (int x = box.x + 4; x + width <= box.right() - 4; x += width) {
            int lowest = 255 * width * 4 * 3 + 1;
            int shift = 0;
            for (int dx : {0, -1, 1, -2, 2, -3, 3}) {
                int error = 0;
                for (int j = y; j < y + 4; ++j) {
                    for (int i = x; i < x + width; ++i) {
                        for (int c = 0; c < 3; ++c) {
                            error += std::abs(out.at(i, j)[c] - truth.at(i + dx, j)[c]);
                        }
                    }
                }
                if (error < lowest) {
                    lowest = error;
                    shift = dx;
                }
            }
            total += std::abs(shift);
            ++blocks;
        }
    }
    return total / blocks;
}

// Compare the derivative across the cut to the true derivative, not to zero:
// a real edge through the selection must survive, not win points for blurring.
Error measure(const Image& scene, const Image& truth, const Image& out, const Mask& mask, Rect box) {
    Error e;
    double levels = 0, gradients = 0, edges = 0, detail = 0;
    int leaks = 0;
    for (int y = 0; y < kSize.h; ++y) {
        for (int x = 0; x < kSize.w; ++x) {
            const auto m = mask.coverage(x, y);
            const bool changed = std::memcmp(out.at(x, y), scene.at(x, y), kChannels) != 0;
            leaks += m == 0 && changed;
            e.outside += !box.contains(x, y) && changed;
            e.partial += m != 0 && m != 255;
            const int d = std::min({x - box.x, y - box.y, box.right() - x - 1, box.bottom() - y - 1});
            for (int c = 0; c < 3; ++c) {
                const int error = out.at(x, y)[c] - truth.at(x, y)[c];
                if (kSubject.contains(x, y)) {
                    e.subject += std::abs(error);
                }
                if (d < 0 || d >= 10) {
                    continue;
                }
                e.shoulder += std::abs(error);
                ++levels;
                for (const int sign : {-1, 1}) {
                    for (const bool vertical : {false, true}) {
                        const int u = x + (vertical ? 0 : sign);
                        const int v = y + (vertical ? sign : 0);
                        const int want = truth.at(u, v)[c] - truth.at(x, y)[c];
                        const int got = out.at(u, v)[c] - out.at(x, y)[c];
                        if (!box.contains(u, v)) {
                            e.jump += std::abs(got - want);
                            ++edges;
                        } else {
                            e.gradient += std::abs(got - want);
                            e.detail += std::abs(got);
                            detail += std::abs(want);
                            ++gradients;
                        }
                    }
                }
            }
        }
    }
    CHECK_EQ(leaks, 0);
    e.exact = std::memcmp(out.data(), truth.data(), out.bytes()) == 0;
    e.shoulder /= levels;
    e.jump /= edges;
    e.subject /= 3 * static_cast<double>(area(kSubject));
    e.gradient /= gradients;
    e.detail /= std::max(1.0, detail);
    e.displacement = displacement(truth, out, box);
    return e;
}

Error run(const char* label, const Image& scene, const Image& truth, const Image& answer,
          Rect box, CompositePolicy policy, bool global, const std::string& directory) {
    Mask selection(kSize);
    selection.op(box, MaskOp::replace);
    const RegionPlan plan{box, {0, 0, kSize.w, kSize.h}, kSize};
    Image out = scene;
    const auto report = compose_result(out, scene, answer, plan, selection, policy);
    REQUIRE(report.composed);
    CHECK_EQ(report.alignment_applied, global);
    const auto e = measure(scene, truth, out, report.coverage, box);
    std::printf("%-14s shoulder %.3f jump %.3f gradient %.3f detail %.3f edit %.3f "
                "shift %.3f outside %d partial %d\n", label, e.shoulder, e.jump, e.gradient,
                e.detail, e.subject, e.displacement, e.outside, e.partial);
    if (policy.feather_px == 0) {
        CHECK(report.coverage == selection);
    }
    if (!directory.empty()) {
        Image strip = Image::filled({3 * kSize.w, kSize.h}, 0, 0, 0, 255);
        strip.blit(answer, 0, 0);
        strip.blit(out, kSize.w, 0);
        strip.blit(truth, 2 * kSize.w, 0);
        std::string error;
        REQUIRE(io::save_png(directory + "/" + label + ".png", strip, error));
    }
    return e;
}

void cases(const Image& scene, const std::string& directory, bool photo) {
    const Image truth = replace(scene, kSubject);
    const auto check = [&](const char* name, const Image& answer) {
        return run(name, scene, truth, answer, kBox, kHard, false, directory);
    };
    const auto perfect = check("perfect", truth);
    CHECK(perfect.exact);
    const auto uniform = check("contrast", cast(truth, false));
    const auto ramp = check("ramp", cast(truth, true));
    const auto automatic = run("ramp-auto", scene, truth, cast(truth, true), kBox,
                               kCompositePolicy, false, directory);
    Image polluted = cast(truth, false);
    const std::uint8_t sign[]{235, 32, 160, 255};
    polluted.fill_rect({0, 6, 46, 197}, sign);
    const auto outlier = check("contaminated", polluted);
    const auto soft = check("soft", soften(truth));
    Image noisy = truth;
    for (int y = 0; y < kSize.h; ++y) {
        for (int x = 0; x < kSize.w; ++x) {
            auto* p = noisy.at(x, y);
            for (int c = 0; c < 3; ++c) {
                p[c] = byte(p[c] + 2 * grain(x + 57, y));
            }
        }
    }
    const auto noise = check("grain", noisy);
    const auto local = check("bend", bend(truth));
    const auto blended = run("bend-auto", scene, truth, bend(truth), kBox,
                             kCompositePolicy, false, directory);
    const Image tight = replace(scene, kBox);
    const auto edge = run("tight", scene, tight, tight, kBox, kCompositePolicy, false, directory);
    if (photo) {
        return;
    }
    for (const auto& e : {uniform, ramp, outlier}) {
        CHECK(e.shoulder < 1.5);
        CHECK(e.jump < 2);
        CHECK(e.subject < 3);
        CHECK_NEAR(e.detail, 1.0, 0.04);
    }
    CHECK(automatic.partial > 0 && automatic.partial < 3000);
    CHECK(automatic.outside < 600);
    CHECK(soft.gradient < 3);
    CHECK(soft.detail > 0.87 && soft.detail < 1.05);
    CHECK(noise.shoulder < 7.5);
    CHECK_NEAR(noise.detail, 1.0, 0.10);
    CHECK(noise.subject < 7);
    CHECK(local.jump < 8);
    CHECK(local.gradient < 8);
    CHECK(local.displacement < 1);
    CHECK(local.detail > 0.90);
    CHECK(blended.shoulder < 5);
    CHECK(blended.partial <= 13000);
    CHECK(blended.outside < 4100);
    CHECK_EQ(edge.partial, 0);
    CHECK_EQ(edge.outside, 0);
    CHECK(edge.exact);
    const auto global = run("global", scene, truth,
                            resample_lanczos3_affine(truth, {1.021, 0.98, 3, -2}),
                            kBox, kHard, true, directory);
    CHECK(global.shoulder < 9);
    CHECK(global.subject < 9);
    CHECK(global.detail > 0.85);
    const Image flat = Image::filled(kSize, 135, 135, 135, 255);
    const Image changed = replace(flat, kSubject);
    const auto thin = run("thin", flat, changed, changed, {2, 2, 316, 252}, kHard, false, directory);
    CHECK(thin.exact);
    Image wrong = scene;
    for (int y = 0; y < kSize.h; ++y) {
        for (int x = 0; x < kSize.w; ++x) {
            std::memcpy(wrong.at(x, y), scene.at(kSize.w - x - 1, kSize.h - y - 1), kChannels);
        }
    }
    // Here success means refusing to invent a fit, not hiding a wrong answer.
    Image uncorrected = scene;
    uncorrected.blit(wrong.region(kBox), kBox.x, kBox.y);
    const auto refused = run("wrong", scene, uncorrected, wrong, kBox, kHard, false, directory);
    CHECK(refused.exact);
}

void mixed_cases(const std::string& directory) {
    constexpr Rect box{79, 61, 158, 135};
    const auto scene = mottled_surface();
    const auto truth = replace(scene, kSubject);
    const auto returned = cast(soften(truth), true);
    const auto combined = run("combined", scene, truth, returned, box, kHard, false, directory);
    CHECK(combined.shoulder < 3);
    CHECK(combined.subject < 4);
    CHECK(combined.detail > 0.70);
    const auto warped = run("mixed", scene, truth, bend(returned), box, kHard, false, directory);
    CHECK(warped.jump < 5);
    CHECK(warped.subject < 7);
    CHECK(warped.displacement < 1.25);
    CHECK(warped.detail > 0.65);
    const auto drift = run("translated", scene, truth,
                           resample_lanczos3_affine(truth, {1, 1, -4, 3}),
                           box, kHard, true, directory);
    CHECK(drift.shoulder < 3);
    CHECK(drift.subject < 4);
    CHECK(drift.displacement < 0.25);
}

void tight_edges() {
    const auto scene = mottled_surface();
    for (const Rect box : {Rect{101, 86, 1, 1}, Rect{101, 86, 5, 5}, kBox}) {
        Mask selection(kSize);
        selection.op(box, MaskOp::replace);
        auto truth = replace(scene, box);
        if (box == kBox) {
            selection.op(kSubject, MaskOp::subtract);
            truth.blit(scene.region(kSubject), kSubject.x, kSubject.y);
        }
        const auto plan = plan_region(kSize, selection, {0.35, 64, 16}).value();
        auto answer = truth;
        for (int y = 0; y < kSize.h; ++y) {
            for (int x = 0; x < kSize.w; ++x) {
                if (!selection.coverage(x, y)) {
                    const int noise = box == kBox ? grain(x + 57, y) : ((x + y) % 2 ? 1 : -1);
                    answer.at(x, y)[0] = byte(scene.at(x, y)[0] + noise);
                }
            }
        }
        const auto crop = answer.region(plan.crop);
        auto out = scene;
        const auto report = compose_result(out, scene, crop, plan, selection, kCompositePolicy);
        REQUIRE(report.composed);
        CHECK(!report.colour_corrected);
        CHECK(!report.alignment_applied);
        CHECK(report.coverage == selection);
        CHECK_EQ(std::memcmp(out.data(), truth.data(), out.bytes()), 0);

        out = scene;
        const auto manual = compose_result(out, scene, crop, plan, selection, {2, true, 6});
        CHECK_EQ(manual.feather_px, 2);
        CHECK(manual.coverage.coverage(box.x, box.y) < kMaskIn);
        CHECK(manual.coverage.coverage(box.x - 1, box.y) > 0);
    }
}

void neighbouring_object() {
    const auto scene = facade();
    const auto truth = replace(scene, kSubject);
    Image answer = truth;
    const std::uint8_t paint[]{32, 208, 196, 255};
    answer.fill_rect({kBox.x - 40, kBox.y, 40, kBox.h}, paint);
    Mask selection(kSize);
    selection.op(kBox, MaskOp::replace);
    const RegionPlan plan{kBox, {0, 0, kSize.w, kSize.h}, kSize};
    auto layer = Image::filled(kSize, 0, 0, 0, 0);
    Mask visible;
    const auto report = compose_editable_result(layer, visible, scene, answer, plan, selection,
                                                kCompositePolicy);
    REQUIRE(report.composed);
    CHECK(visible == selection);
    CHECK_EQ(std::memcmp(layer.data(), answer.data(), layer.bytes()), 0);
}

void partial_marks() {
    const auto scene = facade();
    const Rect stroke{0, 28, 96, 4};
    const Rect dot{36, 47, 4, 4};
    constexpr std::uint8_t opacity = 160;
    Mask selection(kSize);
    REQUIRE(selection.op(stroke, std::vector<std::uint8_t>(area(stroke), opacity), MaskOp::replace));
    selection.op(dot, MaskOp::add);
    const auto plan = plan_region(kSize, selection, {0.35, 64, 16}).value();
    auto answer = replace(replace(scene, stroke), dot);
    for (int y = 0; y < kSize.h; ++y) {
        for (int x = 0; x < kSize.w; ++x) {
            if (!selection.coverage(x, y)) {
                answer.at(x, y)[1] ^= 1;
            }
        }
    }
    const auto crop = answer.region(plan.crop);
    auto layer = Image::filled(kSize, 0, 0, 0, 0);
    Mask visible;
    const auto report = compose_editable_result(layer, visible, scene, crop, plan, selection,
                                                kCompositePolicy);
    REQUIRE(report.composed);
    CHECK(visible == selection);
    Image masked;
    scale_by_coverage(visible, plan.crop, layer, masked);
    auto out = scene;
    blend_layer(out, masked, plan.crop, BlendMode::normal, 1);
    CHECK_EQ(std::memcmp(out.at(dot.x, dot.y), answer.at(dot.x, dot.y), kChannels), 0);
    CHECK_NEAR(out.at(stroke.x, stroke.y)[1],
               std::lerp(double(scene.at(stroke.x, stroke.y)[1]),
                         double(answer.at(stroke.x, stroke.y)[1]), double(opacity) / kMaskIn), 0.5);
}

}  // namespace

int main(int argc, char** argv) {
    const std::string directory = argc > 1 ? argv[1] : "";
    if (argc > 2) {
        std::string error;
        const auto photo = noise::io::load_png(argv[2], error);
        REQUIRE(!photo.empty());
        cases(noise::resample_lanczos3(photo, kSize), directory, true);
    } else {
        cases(facade(), directory, false);
        mixed_cases(directory);
        tight_edges();
        neighbouring_object();
        partial_marks();
    }
    return noise::test::summary(__FILE__);
}
