// SPDX-License-Identifier: Apache-2.0
#include "app/tutorial.h"
#include "core/command.h"
#include "test.h"

#include <cstdint>
#include <limits>

using namespace noise;
using namespace noise::app;
using nlohmann::json;

int main() {
    Tutorial tour;
    CommandTable commands;
    register_tutorial_commands(tour, commands);
    const auto call = [&commands](const json& args) { return commands.invoke("ui.tutorial", args); };
    CHECK(call(json::object()).value.at("open") == false);
    CHECK(!call(json{{"action", "play"}}).ok);
    CHECK_OK(call(json{{"action", "open"}}));
    const json initial = call(json::object()).value;
    CHECK(initial.at("chapter") == 1);
    CHECK(!call(json{{"action", "unknown"}}).ok);
    CHECK(!call(json{{"action", "next"}, {"chapter", 1}}).ok);
    CHECK(!call(json{{"chapter", 2}}).ok);
    CHECK(!call(json{{"action", "seek"}, {"chapter", 0}}).ok);
    CHECK(!call(json{{"action", "seek"}, {"chapter", -1}}).ok);
    CHECK(!call(json{{"action", "seek"}, {"chapter", 1.5}}).ok);
    CHECK(!call(json{{"action", "seek"}, {"chapter", std::numeric_limits<std::uint64_t>::max()}}).ok);
    CHECK(call(json::object()).value == initial);
    CHECK_OK(call(json{{"action", "seek"}, {"chapter", 2}}));
    CHECK(call(json::object()).value.at("chapter") == 2);
    CHECK_OK(call(json{{"action", "play"}}));
    tour.advance(0.5);
    CHECK_OK(call(json{{"action", "pause"}}));
    const json paused = call(json::object()).value;
    tour.advance(50.0);
    CHECK(call(json::object()).value == paused);
    CHECK(paused.at("elapsed") == 0.5);
    CHECK_OK(call(json{{"action", "scrub"}, {"progress", 0.625}}));
    const json scrubbed = call(json::object()).value;
    CHECK(scrubbed.at("progress") == 0.625);
    CHECK(scrubbed.at("playback") == "paused");
    CHECK(scrubbed.at("chapter") == 2);
    CHECK(!call(json{{"action", "scrub"}}).ok);
    CHECK(!call(json{{"action", "scrub"}, {"progress", "0.5"}}).ok);
    CHECK(!call(json{{"action", "scrub"}, {"progress", true}}).ok);
    CHECK(!call(json{{"action", "scrub"}, {"progress", -0.5}}).ok);
    CHECK(!call(json{{"action", "scrub"}, {"progress", 1.01}}).ok);
    CHECK(!call(json{{"action", "next"}, {"progress", 0.5}}).ok);
    CHECK(!call(json{{"action", "scrub"}, {"progress", 0.5}, {"chapter", 1}}).ok);
    CHECK(call(json::object()).value == scrubbed);
    tour.advance(20.0);
    CHECK(call(json::object()).value == scrubbed);
    CHECK_OK(call(json{{"action", "close"}}));
    CHECK(call(json::object()).value.at("open") == false);
    CHECK_OK(call(json{{"action", "open"}}));
    CHECK(call(json::object()).value == initial);
    return noise::test::summary("tutorial_commands");
}
