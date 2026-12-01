// SPDX-License-Identifier: Apache-2.0
#include "app/tutorial.h"
#include "test.h"

#include <limits>
#include <set>
#include <string_view>

using namespace noise::app;

namespace {

void manual_navigation() {
    Tutorial tour;
    CHECK(!tour.next());
    CHECK(!tour.play());
    tour.open();
    CHECK(tour.is_open());
    CHECK(!tour.previous());
    CHECK_EQ(tour.chapter(), std::size_t{0});
    tour.advance(tutorial_chapters()[0].seconds * 2.0);
    CHECK_EQ(tour.chapter(), std::size_t{0});
    CHECK_EQ(tour.progress(), 1.0);
    CHECK(tour.playback() == TutorialPlayback::paused);
    CHECK(tour.next());
    CHECK_EQ(tour.chapter(), std::size_t{1});
    CHECK_EQ(tour.progress(), 0.0);
    CHECK(tour.previous());
    CHECK_EQ(tour.chapter(), std::size_t{0});
    CHECK(!tour.seek(tutorial_chapters().size()));
    CHECK_EQ(tour.chapter(), std::size_t{0});
    tour.advance(0.5);
    const double held = tour.elapsed();
    tour.open();
    CHECK_EQ(tour.elapsed(), held);
    CHECK(tour.pause());
    tour.advance(100.0);
    CHECK_EQ(tour.elapsed(), held);
    CHECK(tour.replay());
    CHECK_EQ(tour.elapsed(), 0.0);
    tour.close();
    tour.advance(100.0);
    CHECK(!tour.is_open());
    CHECK_EQ(tour.elapsed(), 0.0);
    CHECK(!tour.seek(1));
    tour.open();
    CHECK_EQ(tour.chapter(), std::size_t{0});
}

void autoplay() {
    Tutorial tour;
    tour.open();
    CHECK(tour.play());
    tour.advance(tutorial_chapters()[0].seconds + 0.75);
    CHECK_EQ(tour.chapter(), std::size_t{1});
    CHECK_NEAR(tour.elapsed(), 0.75, 1e-12);
    CHECK(tour.pause());
    tour.advance(999.0);
    CHECK_NEAR(tour.elapsed(), 0.75, 1e-12);
    CHECK(tour.play());
    tour.advance(0.25);
    CHECK_NEAR(tour.elapsed(), 1.0, 1e-12);
    CHECK(tour.next());
    CHECK(tour.playback() == TutorialPlayback::chapter);
    tour.advance(999.0);
    CHECK_EQ(tour.chapter(), std::size_t{2});
    CHECK_EQ(tour.progress(), 1.0);
    CHECK(tour.play());
    CHECK_EQ(tour.progress(), 0.0);
    tour.advance(10000.0);
    CHECK(tour.at_end());
    CHECK_EQ(tour.chapter(), tutorial_chapters().size() - 1);
    CHECK(tour.playback() == TutorialPlayback::paused);
    CHECK(!tour.next());
    CHECK(tour.play());
    CHECK_EQ(tour.chapter(), std::size_t{0});
    CHECK_EQ(tour.progress(), 0.0);
    tour.advance(-1.0);
    tour.advance(std::numeric_limits<double>::quiet_NaN());
    tour.advance(std::numeric_limits<double>::infinity());
    CHECK_EQ(tour.elapsed(), 0.0);
}

void frame_partition() {
    Tutorial a, b;
    a.open(); b.open();
    CHECK(a.play()); CHECK(b.play());
    a.advance(17.25);
    for (int i = 0; i < 69; ++i) b.advance(0.25);
    CHECK_EQ(a.chapter(), b.chapter());
    CHECK_NEAR(a.elapsed(), b.elapsed(), 1e-12);
}

void scrub_and_chapter_catalog() {
    Tutorial tour;
    CHECK(!tour.scrub(0.5));
    tour.open();
    const auto chapters = tutorial_chapters();
    std::set<TutorialScene> scenes;
    std::set<std::string_view> titles;
    for (std::size_t i = 0; i < chapters.size(); ++i) {
        CHECK(scenes.insert(chapters[i].scene).second);
        CHECK(titles.insert(chapters[i].title).second);
        CHECK(chapters[i].seconds > 0);
        CHECK(tour.seek(i));
        CHECK(tour.scrub(0.625));
        CHECK_NEAR(tour.elapsed(), chapters[i].seconds * 0.625, 1e-12);
        CHECK(tour.playback() == TutorialPlayback::paused);
        tour.advance(chapters[i].seconds * 2);
        CHECK_EQ(tour.chapter(), i);
        CHECK_NEAR(tour.progress(), 0.625, 1e-12);
        CHECK(!tour.scrub(-0.1));
        CHECK(!tour.scrub(1.1));
        CHECK(!tour.scrub(std::numeric_limits<double>::quiet_NaN()));
        CHECK(!tour.scrub(std::numeric_limits<double>::infinity()));
        CHECK_NEAR(tour.progress(), 0.625, 1e-12);
        CHECK(tour.scrub(0.0));
        CHECK_EQ(tour.progress(), 0.0);
        CHECK(tour.scrub(1.0));
        CHECK_EQ(tour.progress(), 1.0);
        CHECK_EQ(tour.at_end(), i + 1 == chapters.size());
    }
    CHECK(tour.seek(0));
    CHECK(tour.scrub(0.5));
    CHECK(tour.play());
    tour.advance(chapters[0].seconds * 0.5 + 0.25);
    CHECK_EQ(tour.chapter(), std::size_t{1});
    CHECK_NEAR(tour.elapsed(), 0.25, 1e-12);
    tour.close();
    CHECK(!tour.scrub(0.25));
}

} // namespace

int main() {
    manual_navigation();
    autoplay();
    frame_partition();
    scrub_and_chapter_catalog();
    return noise::test::summary("tutorial");
}
