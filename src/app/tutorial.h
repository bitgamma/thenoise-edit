// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <span>

namespace noise {
class CommandTable;
}

namespace noise::app {

enum class TutorialScene {
    start, workspace, server_connection, ai_workspace, selection, paint, heal, remove, change, fill, blend,
    references, reference_sources, reference_edit, ai_jobs, layers, mask, framing,
    crop, resize, upscale, next_edit_size, export_image,
};

struct TutorialChapter {
    TutorialScene scene;
    const char* title;
    const char* location;
    const char* instruction;
    const char* tip;
    double seconds;
};

std::span<const TutorialChapter> tutorial_chapters();

enum class TutorialPlayback { paused, chapter, tour };

// A presentation clock, independent of the document, job queue and editor tools.
class Tutorial {
public:
    bool is_open() const { return open_; }
    std::size_t chapter() const { return chapter_; }
    TutorialPlayback playback() const { return playback_; }
    double progress() const;
    double elapsed() const { return elapsed_; }
    bool at_end() const;

    void open();
    void close();
    bool seek(std::size_t chapter);
    bool previous();
    bool next();
    bool play();
    bool replay();
    bool pause();
    bool scrub(double progress);
    void advance(double seconds);

private:
    bool open_ = false;
    std::size_t chapter_ = 0;
    TutorialPlayback playback_ = TutorialPlayback::paused;
    double elapsed_ = 0.0;
};

void register_tutorial_commands(Tutorial& tutorial, CommandTable& commands);

} // namespace noise::app
