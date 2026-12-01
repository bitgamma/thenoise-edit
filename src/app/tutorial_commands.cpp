// SPDX-License-Identifier: Apache-2.0
#include "app/tutorial.h"

#include "core/command.h"

#include <cstdint>
#include <string>

namespace noise::app {
namespace {

using nlohmann::json;

const char* playback_name(TutorialPlayback playback) {
    switch (playback) {
        case TutorialPlayback::paused: return "paused";
        case TutorialPlayback::chapter: return "chapter";
        case TutorialPlayback::tour: return "tour";
    }
    return "unknown";
}

json tutorial_view(const Tutorial& tutorial) {
    const auto chapters = tutorial_chapters();
    return json{{"open", tutorial.is_open()}, {"chapter", tutorial.chapter() + 1},
                {"count", chapters.size()}, {"title", chapters[tutorial.chapter()].title},
                {"playback", playback_name(tutorial.playback())},
                {"elapsed", tutorial.elapsed()}, {"progress", tutorial.progress()},
                {"finished", tutorial.at_end()}};
}

CommandResult tutorial_command(Tutorial& tutorial, const json& args) {
    if (args.empty()) return command_ok(tutorial_view(tutorial));
    if (!args.contains("action") || !args.at("action").is_string()) {
        return command_error("ui.tutorial: expected string 'action'");
    }
    const std::string action = args.at("action").get<std::string>();
    if (action != "seek" && args.contains("chapter")) {
        return command_error("ui.tutorial: 'chapter' is only valid with seek");
    }
    if (action != "scrub" && args.contains("progress")) {
        return command_error("ui.tutorial: 'progress' is only valid with scrub");
    }
    bool applied = true;
    if (action == "open") tutorial.open();
    else if (action == "close") tutorial.close();
    else if (action == "previous") applied = tutorial.previous();
    else if (action == "next") applied = tutorial.next();
    else if (action == "play") applied = tutorial.play();
    else if (action == "pause") applied = tutorial.pause();
    else if (action == "replay") applied = tutorial.replay();
    else if (action == "scrub") {
        if (!args.contains("progress") || !args.at("progress").is_number() ||
            !tutorial.scrub(args.at("progress").get<double>())) {
            return command_error("ui.tutorial: scrub requires an open tutorial and progress in [0, 1]");
        }
    } else if (action == "seek") {
        const auto chapter = args.contains("chapter") && args.at("chapter").is_number_integer()
            ? args.at("chapter").get<std::uint64_t>() : std::uint64_t{0};
        if (chapter < 1 || chapter > tutorial_chapters().size()) {
            return command_error("ui.tutorial: 'chapter' must be a valid one-based chapter number");
        }
        applied = tutorial.seek(static_cast<std::size_t>(chapter - 1));
    } else {
        return command_error("ui.tutorial: unknown action '" + action + "'");
    }
    if (!applied) return command_error("ui.tutorial: cannot " + action + " in current state");
    return command_ok(tutorial_view(tutorial));
}

} // namespace

void register_tutorial_commands(Tutorial& tutorial, CommandTable& commands) {
    commands.add("ui.tutorial", "Read or control the guided tutorial", {}, {"action", "chapter", "progress"},
                 [&tutorial](const json& args) { return tutorial_command(tutorial, args); });
}

} // namespace noise::app
