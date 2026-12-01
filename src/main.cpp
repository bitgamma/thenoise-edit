// SPDX-License-Identifier: Apache-2.0
#include "app/ai_session.h"
#include "app/commands.h"
#include "app/file_commands.h"
#ifndef __EMSCRIPTEN__
#include "app/ui_file_dialog.h"
#endif
#include "app/shortcuts.h"
#include "app/state.h"
#include "app/ui.h"
#include "core/log.h"
#include "dbg/wire.h"
#include "gfx/checker.h"
#include "gfx/renderer.h"
#include "io/png.h"
#include "io/config.h"
#include "platform/platform.h"
#include "platform/window_chrome.h"
#include "platform/paths.h"
#ifdef __EMSCRIPTEN__
#include "platform/web.h"
#include <emscripten/emscripten.h>
#endif

#include "imgui.h"
#include "sokol_app.h"
#include "sokol_gfx.h"
#include "sokol_glue.h"
#include "sokol_imgui.h"
#include "sokol_log.h"

#include <nlohmann/json.hpp>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace {

using namespace noise;
using nlohmann::json;

constexpr int kDefaultWidth = 1280;
constexpr int kDefaultHeight = 800;
constexpr float kUiFontSizePx = 15.0f;
constexpr const char* kUiFontRelativePath = "fonts/NotoSans-Regular.ttf";
constexpr const char* kBrandLogoRelativePath = "branding/thenoise-edit-logo.png";
constexpr const char* kWireAddress = "127.0.0.1";
constexpr ImWchar kUiGlyphRanges[] = {
    0x0020, 0x024f,
    0x0370, 0x052f,
    0x2000, 0x206f,
    0x20a0, 0x20cf,
    0x2100, 0x214f,
    0x2190, 0x21ff,
    0x2200, 0x22ff,
    0,
};

std::optional<std::string> value_after(const std::string& arg, const std::string& prefix) {
    if (arg.rfind(prefix, 0) != 0) {
        return std::nullopt;
    }
    return arg.substr(prefix.size());
}

struct Args {
    int width = kDefaultWidth;
    int height = kDefaultHeight;
    std::uint16_t wire_port = 0;
#ifdef __EMSCRIPTEN__
    bool wire_enabled = false;
#else
    bool wire_enabled = true;
#endif
    bool start_dialog = true;
    std::string open_path;
};

[[noreturn]] void usage(int exit_code) {
    std::printf(
        "usage: noise-edit [options] [file.png]\n"
        "  --width=N          window width  (default %d)\n"
        "  --height=N         window height (default %d)\n"
        "  --debug-wire=N     debug wire port, 0 picks a free one (default 0)\n"
        "  --no-debug-wire    do not open the debug wire\n"
        "  --no-start-dialog  launch into an empty canvas instead of asking for a file\n",
        kDefaultWidth, kDefaultHeight);
    std::exit(exit_code);
}

Args parse_args(int argc, char** argv) {
    Args args;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--help") {
            usage(0);
        } else if (arg == "--no-debug-wire") {
            args.wire_enabled = false;
        } else if (arg == "--no-start-dialog") {
            args.start_dialog = false;
        } else if (const auto port = value_after(arg, "--debug-wire=")) {
            args.wire_port = static_cast<std::uint16_t>(std::atoi(port->c_str()));
        } else if (const auto width = value_after(arg, "--width=")) {
            args.width = std::atoi(width->c_str());
        } else if (const auto height = value_after(arg, "--height=")) {
            args.height = std::atoi(height->c_str());
        } else if (!arg.empty() && arg[0] != '-') {
            args.open_path = arg;
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", arg.c_str());
            usage(2);
        }
    }
    return args;
}

struct Runtime {
    AppState state;
    gfx::Texture canvas_texture;
    gfx::Texture brand_logo;
    bool client_titlebar = false;
    gfx::Checker checker;
    app::CoverageTint coverage_tint;
    app::CoverageTint mask_tint;
    app::LayerThumbs layer_thumbs;
    app::ReferenceThumbs reference_thumbs;
    CommandTable commands;
    dbg::DebugWire wire{commands};
    Args args;
    std::vector<unsigned char> ui_font_data;
};

Runtime g;

void publish_endpoint() {
    const std::filesystem::path file = std::filesystem::path(g.state.runtime_dir) / "wire-port";
    std::ofstream out(file, std::ios::trunc);
    if (!out) {
        log::error("cannot publish debug wire port to " + file.string() +
                   "; drivers must read it from the log");
        return;
    }
    out << g.wire.port() << "\n";
    log::info("debug wire endpoint written to " + file.string());
}

dbg::WireConfig config_for(std::uint16_t port) {
    dbg::WireConfig config;
    config.bind_address = kWireAddress;
    config.port = port;
    return config;
}

// ImGui stores the pointer rather than the text, so the string must outlive setup.
std::string& ini_path() {
    static std::string path;
    return path;
}

void load_ui_font() {
    const std::filesystem::path font_path =
        platform::path_from_utf8(g.state.ai.resource_dir) / kUiFontRelativePath;
    std::ifstream file(font_path, std::ios::binary | std::ios::ate);
    if (file) {
        const std::streamoff size = file.tellg();
        if (size > 0 && size <= std::numeric_limits<int>::max()) {
            g.ui_font_data.resize(static_cast<std::size_t>(size));
            file.seekg(0);
            file.read(reinterpret_cast<char*>(g.ui_font_data.data()),
                      static_cast<std::streamsize>(size));
            if (!file) g.ui_font_data.clear();
        }
    }

    ImGuiIO& io = ImGui::GetIO();
    if (!g.ui_font_data.empty()) {
        ImFontConfig config{};
        config.FontDataOwnedByAtlas = false;
        ImFont* font = io.Fonts->AddFontFromMemoryTTF(
            g.ui_font_data.data(), static_cast<int>(g.ui_font_data.size()), kUiFontSizePx,
            &config, kUiGlyphRanges);
        if (font != nullptr && io.Fonts->Build() && font->IsLoaded()) {
            io.FontDefault = font;
            log::info("loaded Noto Sans UI font '" + platform::path_to_utf8(font_path) +
                      "' at " + std::to_string(kUiFontSizePx) + " ImGui px");
            return;
        }
    }
    if (io.FontDefault == nullptr) {
        log::error("UI font '" + platform::path_to_utf8(font_path) +
                   "' could not be loaded; using the Dear ImGui default font");
        io.FontDefault = io.Fonts->AddFontDefault();
    }
}

void init(void) {
    gfx::init();
    const std::filesystem::path logo_path =
        platform::path_from_utf8(g.state.ai.resource_dir) / kBrandLogoRelativePath;
    std::string logo_error;
    const Image brand = io::load_png(platform::path_to_utf8(logo_path), logo_error);
    if (!brand.empty()) {
        g.brand_logo.sync(brand, 1);
    } else {
        log::warn("could not load UI logo '" + platform::path_to_utf8(logo_path) +
                  "': " + logo_error);
    }
#if defined(__linux__) && !defined(__EMSCRIPTEN__)
    g.client_titlebar = platform::enable_client_titlebar(sapp_x11_get_display(),
                                                         sapp_x11_get_window());
#endif

    const sg_swapchain swapchain = sglue_swapchain();
    g.checker.init();

    simgui_desc_t simgui{};
    simgui.max_vertices = app::kUiVertexLimit;
    simgui.color_format = swapchain.color_format;
    simgui.depth_format = swapchain.depth_format;
    simgui.sample_count = swapchain.sample_count;
    ini_path() = (std::filesystem::path(g.state.runtime_dir) / "imgui.ini").string();
    simgui.ini_filename = ini_path().c_str();
    simgui.no_default_font = true;
    simgui.logger.func = slog_func;
    simgui_setup(&simgui);
    app::register_layer_panel_settings(g.state.layer_panel_upper_ratio);
    app::register_ai_workspace_settings(g.state.ai_workspace_open,
                                        g.state.ai_workspace_placement_initialized);
    load_ui_font();
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    g.state.ui_theme = io::load_theme();
#ifdef __EMSCRIPTEN__
    platform::set_browser_theme(g.state.ui_theme == io::Theme::light);
#endif

    g.state.framebuffer = Extent{sapp_width(), sapp_height()};
    g.state.viewport = g.state.framebuffer;
    g.state.ui_vertex_limit = app::kUiVertexLimit;

    if (g.args.wire_enabled) {
        std::string error;
        if (!g.wire.start(config_for(g.args.wire_port), error)) {
            log::error("debug wire failed to start: " + error);
        } else {
            g.state.wire_port = g.wire.port();
            publish_endpoint();
        }
    }
    const app::HostHooks hooks{&gfx::read_framebuffer, &sapp_quit};
    app::register_commands(g.state, g.commands, g.wire, hooks);
    app::register_ui_commands(g.state, g.commands);
#ifdef __EMSCRIPTEN__
    platform::enable_browser_drop();
#endif

    // The same path the UI and the wire take, so an image named on the command line
    // gets the view fit, the log line and the error mapping like any other open.
    if (!g.args.open_path.empty()) {
        const CommandResult opened =
            g.commands.invoke("doc.open", json{{"path", g.args.open_path}});
        if (!opened.ok) {
            log::error("startup load failed: " + opened.error);
        }
    }
    // A person who opened the editor with an idea, and no file, is asked what they want rather than
    // handed an empty canvas and left to find the door. A file on the command line answers the same
    // question, and `--no-start-dialog` is how a driver says it already did.
    if (g.args.open_path.empty() && g.args.start_dialog) {
        g.state.front_door = app::FrontDoor::welcome;
    }
}

// Which file, and whether it has unsaved work: the question a person asks the title bar just before
// they close the window.
inline constexpr int kMaxDroppedFiles = 8;
inline constexpr int kDroppedPathBytes = 4096;

std::string document_title() {
    std::string name = "untitled";
    if (!g.state.doc.path().empty()) {
        const std::filesystem::path file = platform::path_from_utf8(g.state.doc.path());
        name = platform::path_to_utf8(file.filename());
    }
    if (!g.state.doc.empty() && g.state.doc.dirty()) {
        name += " *";
    }
    return name;
}

void frame(void) {
#ifdef __EMSCRIPTEN__
    static io::Theme last_theme = g.state.ui_theme;
    if (last_theme != g.state.ui_theme) {
        last_theme = g.state.ui_theme;
        platform::set_browser_theme(last_theme == io::Theme::light);
    }
#endif
    g.state.framebuffer = Extent{sapp_width(), sapp_height()};
    static std::string title;
    if (const std::string wanted = document_title() + " - " + kWindowTitle; wanted != title) {
        title = wanted;
        sapp_set_window_title(title.c_str());
    }
    ++g.state.frame;
    g.state.frame_ms = sapp_frame_duration() * 1000.0;


    simgui_frame_desc_t frame_desc{};
    g.state.now = platform::now_seconds();
    frame_desc.width = sapp_width();
    frame_desc.height = sapp_height();
    frame_desc.delta_time = sapp_frame_duration();
    frame_desc.dpi_scale = sapp_dpi_scale();
    simgui_new_frame(&frame_desc);

    // Pick results are routed on the frame thread before a queued native dialog opens.
    app::pump_picked_files(g.state, g.commands);
    app::draw_ui(g.state, g.commands, g.canvas_texture, g.checker, g.coverage_tint, g.mask_tint,
                 g.layer_thumbs, g.reference_thumbs, g.brand_logo, g.client_titlebar,
                 document_title());
#ifndef __EMSCRIPTEN__
    app::draw_native_file_dialog(g.state);
#endif
    const app::PointerRequest request = app::pointer_request(g.state.pointer);
    // sokol_imgui applies ImGui's own cursor request at new-frame, before the canvas has decided what
    // it needs, so this is the frame's last word - and only over the canvas, so a text field in a panel
    // keeps its I-beam and a button keeps its hand.
    // Visibility is stated every frame: sokol_imgui re-applies ImGui's *shape* at new-frame and never
    // re-shows a cursor the app hid, so a cursor hidden by a brush would otherwise stay hidden over the
    // whole window for the rest of the session.
    sapp_show_mouse(request != app::PointerRequest::hidden);
    switch (request) {
        case app::PointerRequest::leave_alone:
            break;
        case app::PointerRequest::arrow:
            sapp_show_mouse(true);
            sapp_set_mouse_cursor(SAPP_MOUSECURSOR_ARROW);
            break;
        case app::PointerRequest::crosshair:
            sapp_show_mouse(true);
            sapp_set_mouse_cursor(SAPP_MOUSECURSOR_CROSSHAIR);
            break;
        case app::PointerRequest::move:
            sapp_show_mouse(true);
            sapp_set_mouse_cursor(SAPP_MOUSECURSOR_RESIZE_ALL);
            break;
        case app::PointerRequest::hidden:
            // The footprint ring is on screen where the cursor was: two markers of the landing point
            // disagree by the height of an arrow.
            sapp_show_mouse(false);
            break;
    }
    if (g.client_titlebar) {
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        const int direction = platform::client_edge_resize_direction(
            mouse.x, mouse.y, sapp_width(), sapp_height());
        if (direction >= 0) {
            sapp_show_mouse(true);
            switch (direction) {
                case 0: case 4:
                    sapp_set_mouse_cursor(SAPP_MOUSECURSOR_RESIZE_NWSE); break;
                case 2: case 6:
                    sapp_set_mouse_cursor(SAPP_MOUSECURSOR_RESIZE_NESW); break;
                case 1: case 5:
                    sapp_set_mouse_cursor(SAPP_MOUSECURSOR_RESIZE_NS); break;
                case 3: case 7:
                    sapp_set_mouse_cursor(SAPP_MOUSECURSOR_RESIZE_EW); break;
            }
        }
    }
    // The UI has now measured the canvas for this frame, so a fit that was waiting for a
    // real viewport can be applied before the commands this frame's wire poll serves.
    // DockBuilder applies its initial split after the first submitted canvas; a fit against that old
    // width spills past the settled central dock.
    static Extent previous_viewport{};
    if (previous_viewport == g.state.viewport) {
        g.state.viewport_published = true;
    }
    previous_viewport = g.state.viewport;
    app::apply_pending_fit(g.state);
    // flush() must run outside the UI pass; draw() inside it.
    simgui_flush();
    g.state.ui_vertices = static_cast<std::uint64_t>(ImGui::GetDrawData()->TotalVtxCount);

    sg_pass_action action{};
    action.colors[0].load_action = SG_LOADACTION_CLEAR;
    action.colors[0].clear_value = {0.10f, 0.10f, 0.11f, 1.0f};
    sg_pass pass{};
    pass.action = action;
    pass.swapchain = sglue_swapchain();
    sg_begin_pass(&pass);
    simgui_draw();

    // Polled inside the pass so capture commands read a fully drawn framebuffer.
    g.wire.poll();

    sg_end_pass();
    sg_commit();

    // The handshake `$THENOISE_URL` configures, once, after a frame has been presented so the window is
    // on screen before anything can block on a socket. The host owns it rather than the panel, because
    // which dock tab happens to be front is not an answer to "is there a server", and one attempt is the
    // whole cost when the machine is switched off - `server.connect` records that it was asked.
    if (!g.state.ai.connect_attempted) {
        const CommandResult handshake = g.commands.invoke("server.connect", json::object());
        if (!handshake.ok) {
            log::warn("startup handshake: " + handshake.error);
        }
    }
}

// Commands run through the table here too, so a key that reaches a command which cannot
// run - quit with no hook, save with no path - is a log line and not a silence.
void invoke_command(const std::string& id, const json& args, const std::string& why) {
    const CommandResult result = g.commands.invoke(id, args);
    if (!result.ok) {
        log::error(why + " (" + id + "): " + result.error);
    }
}

void event(const sapp_event* ev) {
    if (g.client_titlebar && ev->type == SAPP_EVENTTYPE_MOUSE_DOWN &&
        ev->mouse_button == SAPP_MOUSEBUTTON_LEFT &&
        platform::begin_client_edge_resize(ev->mouse_x, ev->mouse_y, sapp_width(),
                                           sapp_height())) {
        return;
    }
    // ImGui is offered every event, but its return value mixes keyboard and mouse capture
    // and the pointer is always over UI chrome, so acting on it would drop every key
    // before a shortcut could see it.
    simgui_handle_event(ev);
    if (g.state.tutorial.is_open()) {
        if (ev->type == SAPP_EVENTTYPE_QUIT_REQUESTED) {
            invoke_command("ui.tutorial", json{{"action", "close"}}, "close the tutorial");
        } else {
            if (ev->type == SAPP_EVENTTYPE_KEY_DOWN &&
                ev->key_code == SAPP_KEYCODE_ESCAPE && !ev->key_repeat) {
                invoke_command("ui.tutorial", json{{"action", "close"}}, "close the tutorial");
            }
            return;
        }
    }
    if (g.state.server_settings_open && ev->type != SAPP_EVENTTYPE_QUIT_REQUESTED) {
        if (ev->type == SAPP_EVENTTYPE_KEY_DOWN && ev->key_code == SAPP_KEYCODE_ESCAPE &&
            !ev->key_repeat) {
            g.state.server_settings_open = false;
        }
        return;
    }
    // A file dropped on the window is the desktop handing over a path, and the only honest answer is
    // to put the picture under the pointer. XDND is sokol's job; the placement and the layer are the
    // same command a wire client or a future picker calls.
    if (ev->type == SAPP_EVENTTYPE_FILES_DROPPED) {
        const ScreenRect& target = g.state.ai_references_rect;
        const bool over_references = !target.empty() &&
                                     ev->mouse_x >= target.x && ev->mouse_y >= target.y &&
                                     ev->mouse_x < target.x + target.w &&
                                     ev->mouse_y < target.y + target.h;
        if (over_references) {
            json paths = json::array();
            for (int i = 0; i < sapp_get_num_dropped_files(); ++i) {
                paths.push_back(sapp_get_dropped_file_path(i));
            }
            invoke_command("ai.references.add", json{{"paths", paths}}, "dropped AI reference");
            return;
        }
        const Vec2 at = g.state.view.view_to_world(
            {static_cast<double>(ev->mouse_x) - g.state.canvas_origin.x,
             static_cast<double>(ev->mouse_y) - g.state.canvas_origin.y});
        for (int i = 0; i < sapp_get_num_dropped_files(); ++i) {
            invoke_command("layer.import",
                           json{{"path", sapp_get_dropped_file_path(i)},
                                {"at", json::array({at.x, at.y})}},
                           "dropped file");
        }
        return;
    }
    if (ev->type == SAPP_EVENTTYPE_QUIT_REQUESTED) {
        const CommandResult asked = g.commands.invoke("app.quit", json::object());
        if (!asked.ok) {
            log::error("quit request (app.quit): " + asked.error);
        }
        // sokol quits unless the app tells it otherwise: `QUIT_REQUESTED` only asks, and if the guard
        // held the answer back, the host has to be cancelled or the window closes with the question
        // still on the screen.
        if (!asked.ok || !asked.value.value("quitting", false)) {
            sapp_cancel_quit();
        }
        return;
    }
    // Escape answers the dialog in front of the person rather than the application: at the front door
    // it means "never mind", and `app.quit` on the same key would throw away the run.
    if (ev->type == SAPP_EVENTTYPE_KEY_DOWN && ev->key_code == SAPP_KEYCODE_ESCAPE) {
        if (ev->key_repeat) return;
        if (g.state.ask_verb) {
            invoke_command("verb.ask", json{{"show", "close"}}, "close the phrase box");
            return;
        }
        if (g.state.quit_pending) {
            // The question on the screen gets the safe answer from the same key that asked it: the
            // modal has the input by then, so this is the only route by which Escape can mean
            // "never mind" rather than nothing.
            invoke_command("app.quit", json::object(), "withdraw the quit");
            return;
        }
        if (g.state.front_door != app::FrontDoor::closed) {
            invoke_command("front_door", json{{"show", "close"}}, "close the front door");
            return;
        }
        if (g.state.select.active) {
            invoke_command("tool.pointer", json{{"phase", "cancel"}},
                           "cancel the selection gesture");
            return;
        }
    }
    // A widget that owns the keyboard keeps the key: a shortcut fired through it would move the
    // canvas while the user types. `typing_in_layer_field` is asked alongside ImGui's flag because
    // ImGui's is one frame stale on the frame a card's field is re-armed.
    if (ImGui::GetIO().WantCaptureKeyboard || typing_in_layer_field(g.state)) {
        return;
    }
    const bool ctrl_letter = (ev->modifiers & SAPP_MODIFIER_CTRL) &&
                             ev->key_code >= SAPP_KEYCODE_A && ev->key_code <= SAPP_KEYCODE_Z;
    const std::optional<char> translated = ctrl_letter
        ? platform::localized_shortcut_letter(static_cast<char>(ev->key_code))
        : std::nullopt;
    const std::optional<std::string> shortcut = app::shortcut_of(*ev, translated);
    if (!shortcut) {
        return;
    }
    const std::string id = g.commands.command_for_shortcut(*shortcut);
    if (id.empty()) {
        return;
    }
    invoke_command(id, json::object(), "shortcut " + *shortcut);
}

void cleanup(void) {
    g.wire.stop();
#ifndef __EMSCRIPTEN__
    app::shutdown_native_file_dialog();
#endif
    g.canvas_texture.discard();
    g.brand_logo.discard();
    g.checker.discard();
    simgui_shutdown();
    gfx::shutdown();
}

}

int main(int argc, char** argv) {
    g.args = parse_args(argc, argv);
    g.state.runtime_dir = platform::runtime_dir();
#ifdef __EMSCRIPTEN__
    g.state.ai.resource_dir = "/assets";
#endif
    // The runtime directory is scratch: nothing in it is read back, and the only thing that has to
    // outlive a run is the document the person saved. Job blobs and captures therefore go at startup -
    // a directory that grows by a few megabytes every run, forever, is a bug with a slow fuse.
    for (const char* scratch_subdir : {"ai", "captures"}) {
        std::error_code scratch_ec;
        std::filesystem::remove_all(std::filesystem::path(g.state.runtime_dir) / scratch_subdir,
                                    scratch_ec);
    }
    // The AI tables and the transport, opened once here so no command reaches for a directory or a
    // server of its own. A table that will not load is recorded and reported by the AI commands; the
    // editor itself starts either way.
    app::open_ai_session(g.state);

    sapp_desc app{};
    app.init_cb = init;
    app.frame_cb = frame;
    app.event_cb = event;
    app.cleanup_cb = cleanup;
    app.width = g.args.width;
    app.height = g.args.height;
    app.window_title = kWindowTitle;
    // sokol asks for the drop support up front and caps what it will hand over; the cap is here
    // because a stack of forty imports would be an undo history nobody asked for.
#ifdef __EMSCRIPTEN__
    // The browser delivers File blobs, not host paths; web/bridge.js imports them into MEMFS.
    app.enable_dragndrop = false;
#else
    app.enable_dragndrop = true;
#endif
    app.max_dropped_files = kMaxDroppedFiles;
    app.max_dropped_file_path_length = kDroppedPathBytes;
    app.high_dpi = false;
    app.sample_count = 1;
    app.swap_interval = 1;
    app.enable_clipboard = true;
    app.logger.func = slog_func;
    sapp_run(&app);
    return 0;
}

#ifdef __EMSCRIPTEN__
extern "C" EMSCRIPTEN_KEEPALIVE void noise_web_dropped(const char* path) {
    if (g.state.tutorial.is_open()) return;
    if (path == nullptr || path[0] == '\0') { return; }
    if (g.state.doc.empty()) {
        invoke_command("doc.open", nlohmann::json{{"path", path}}, "browser file drop");
    } else {
        invoke_command("layer.import",
                       nlohmann::json{{"path", path},
                            {"at", nlohmann::json::array({g.state.doc.width() / 2,
                                                           g.state.doc.height() / 2})}},
                       "browser file drop");
    }
}
#endif

#ifdef __EMSCRIPTEN__
extern "C" EMSCRIPTEN_KEEPALIVE void noise_web_action(int action) {
    if (g.state.tutorial.is_open()) return;
    switch (action) {
        case 0:
            invoke_command("file.pick", nlohmann::json{{"for", "open"}}, "browser Open");
            break;
        case 1:
            invoke_command("file.pick", nlohmann::json{{"for", "image"}}, "browser Insert");
            break;
        case 2:
            invoke_command("doc.save", nlohmann::json::object(), "browser Save");
            break;
        case 3:
            invoke_command("file.pick", nlohmann::json{{"for", "flat"}}, "browser Export");
            break;
        case 4:
            invoke_command("file.new", nlohmann::json::object(), "browser New");
            break;
    }
}
#endif
