// SPDX-License-Identifier: Apache-2.0
#include "app/ui_internal.h"

#include "app/ui_theme.h"

#include "imgui.h"
#include "imgui_stdlib.h"

#include <algorithm>
#include <cfloat>
#include <string>
#include <vector>

namespace noise::app {

using nlohmann::json;

void draw_verb_section(AppState& state, CommandTable& commands, const json& intent,
                       io::Theme theme);

namespace {

constexpr float kAiWorkspaceWidthPx = 390.0f;
constexpr float kAiWorkspaceHeightPx = 680.0f;
constexpr float kAiWorkspaceMinimumWidthPx = 280.0f;
constexpr float kAiWorkspaceMinimumHeightPx = 300.0f;

void draw_latest_ai_landing_error(const AppState& state) {
    if (state.ai.jobs == nullptr || state.doc.empty()) return;
    const std::vector<ai::JobRecord> jobs = state.ai.jobs->all();
    for (auto it = jobs.rbegin(); it != jobs.rend(); ++it) {
        if (it->landing.document_epoch != state.document_epoch) continue;
        if (it->landing.land_refused) {
            ImGui::PushStyleColor(ImGuiCol_Text, ui_theme::palette(state.ui_theme).danger);
            ImGui::TextWrapped("AI result %s could not be applied: %s", it->id.c_str(),
                               it->landing.land_error.c_str());
            ImGui::PopStyleColor();
        }
        break;
    }
}

}

void draw_ai_workspace(AppState& state, CommandTable& commands, const json& intent,
                       ReferenceThumbs& thumbs, ImGuiID default_dock) {
    ImGui::SetNextWindowSize(ImVec2(kAiWorkspaceWidthPx, kAiWorkspaceHeightPx),
                             ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints(
        ImVec2(kAiWorkspaceMinimumWidthPx, kAiWorkspaceMinimumHeightPx),
        ImVec2(FLT_MAX, FLT_MAX));
    if (default_dock != 0 && !state.ai_workspace_placement_initialized) {
        ImGui::SetNextWindowDockID(default_dock, ImGuiCond_Always);
        state.ai_workspace_placement_initialized = true;
        state.ai_workspace_settings_dirty = true;
    }
    if (state.ai_workspace_focus_requested) {
        ImGui::SetNextWindowFocus();
        state.ai_workspace_focus_requested = false;
    }
    const bool was_open = state.ai_workspace_open;
    const bool visible = ImGui::Begin(kWindowAiWorkspace, &state.ai_workspace_open,
                                     ImGuiWindowFlags_NoCollapse);
    state.ai_workspace_visible = visible;
    state.ai_workspace_docked = ImGui::IsWindowDocked();
    const ImVec2 pos = ImGui::GetWindowPos();
    const ImVec2 size = ImGui::GetWindowSize();
    state.ai_workspace_window = ScreenRect{pos.x, pos.y, size.x, size.y};
    if (was_open != state.ai_workspace_open) {
        state.ai_workspace_settings_dirty = true;
    }
    if (!visible) {
        ImGui::End();
        return;
    }
    draw_ai_status_line(state, commands, intent);
    draw_latest_ai_landing_error(state);
    ImGui::Separator();
    if (!state.doc.empty()) {
        draw_ai_references(state, commands, thumbs, intent);
        ImGui::Separator();
        draw_verb_section(state, commands, intent, state.ui_theme);
    } else {
        ImGui::TextDisabled("Open or create a document to use AI editing.");
    }
    ImGui::End();
}

namespace {

void draw_ai_quote(const json& view, const ui_theme::Palette& colors) {
    if (view["estimate_s"].is_number()) {
        ImGui::SameLine();
        ImGui::TextDisabled("~%.1f s", view["estimate_s"].get<double>());
    }
    if (view["quote"].is_object()) {
        const json& quote = view["quote"];
        ImGui::SameLine();
        ImGui::TextDisabled("%d × %d%s", quote["size"][0].get<int>(),
                            quote["size"][1].get<int>(),
                            quote["resampled"].get<bool>() ? " rescaled" : "");
    }
    if (view["swap"].get<bool>()) {
        ImGui::SameLine();
        ImGui::TextColored(colors.warning,
                           "load %s (currently %s)", view["model"].get<std::string>().c_str(),
                           view["resident"].get<std::string>().c_str());
    }
}

void draw_job_status(AppState& state, CommandTable& commands, const json& job,
                     const ui_theme::Palette& colors) {
    const std::string job_state = job.contains("state") ? job["state"].get<std::string>() : "?";
    ImGui::SameLine();
    if (job_state == "queued" || job_state == "running") {
        const double started = job.value("started_at", 0.0);
        if (started > 0.0) {
            ImGui::TextDisabled("working: %s · %d s", job.value("recipe", std::string()).c_str(),
                                static_cast<int>(state.now - started));
        } else {
            ImGui::TextDisabled("working: %s", job.value("recipe", std::string()).c_str());
        }
    } else {
        ImGui::TextDisabled("%s %s", job.contains("id") ? job["id"].get<std::string>().c_str() : "",
                            job_state.c_str());
    }
    if (job_state == "succeeded") {
        ImGui::SameLine();
        const json& landing = job.contains("landing") ? job["landing"] : json::object();
        const bool refused = landing.value("land_refused", false);
        const std::string layer = landing.value("landed_layer", std::string());
        if (refused) {
            ImGui::TextColored(colors.danger, "result not applied (see AI Workspace)");
        } else if (layer.empty()) {
            ImGui::TextDisabled("landing...");
        } else {
            ImGui::TextDisabled("on '%s', Ctrl+Z", layer.c_str());
        }
    } else if (job_state == "queued" || job_state == "running") {
        ImGui::SameLine();
        if (ImGui::SmallButton("Cancel")) {
            commands.invoke("job.cancel", json{{"id", job["id"]}});
        }
    } else if (job_state == "failed" || job_state == "cancelled") {
        ImGui::SameLine();
        ImGui::TextColored(colors.danger, "%s",
                           job.contains("failure") ? job["failure"].get<std::string>().c_str() : "");
    }
}

}

namespace {

struct ServerSettingsForm {
    std::string url;
    std::string key;
    std::string error;
    bool clear_key = false;
};

constexpr const char* kServerSettingsPopup = "Server settings";
constexpr float kServerSettingsWidth = 470.0f;
constexpr float kServerSettingsMargin = 16.0f;

void draw_server_settings(ServerSettingsForm& form, CommandTable& commands, const json& view,
                          const ui_theme::Palette& colors, bool& requested) {
    const auto* viewport = ImGui::GetMainViewport();
    const float width = std::max(1.0f, std::min(kServerSettingsWidth,
        viewport->WorkSize.x - 2 * kServerSettingsMargin));
    ImGui::SetNextWindowSize(ImVec2(width, 0), ImGuiCond_Always);
    bool open = true;
    if (ImGui::BeginPopupModal(kServerSettingsPopup, &open,
                               ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        if (!requested) {
            form = {};
            ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
            return;
        }
        ImGui::TextWrapped("Enter the address of a running TheNoise server (Lemonade).");
        ImGui::TextUnformatted("Server URL");
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##server_url", "http(s)://<server address>", &form.url);
        ImGui::TextUnformatted("API key (optional)");
        ImGui::SetNextItemWidth(-1);
        const bool has_key = view["has_key"].get<bool>();
        ImGui::InputTextWithHint("##server_key", has_key ? "Leave empty to keep key for this URL" :
                                 "Enter key if required", &form.key, ImGuiInputTextFlags_Password);
        if (has_key && form.key.empty()) ImGui::Checkbox("Clear current API key", &form.clear_key);
        ImGui::PushStyleColor(ImGuiCol_Text, colors.text_secondary);
        ImGui::TextWrapped("The URL is saved locally. The API key is kept only for this session.");
        ImGui::PopStyleColor();
        if (!form.error.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, colors.danger);
            ImGui::TextWrapped("%s", form.error.c_str());
            ImGui::PopStyleColor();
        }
        if (ImGui::Button("Save & Connect")) {
            json args{{"url", form.url}};
            if (!form.key.empty() || form.clear_key) args["api_key"] = form.key;
            const CommandResult saved = commands.invoke("server.configure", args);
            if (saved.ok) {
                form.key.clear();
                form.clear_key = false;
                const CommandResult connected = commands.invoke("server.connect", json::object());
                form.error = connected.ok ? std::string() : connected.error;
                if (connected.ok) {
                    form = {};
                    requested = false;
                    ImGui::CloseCurrentPopup();
                }
            } else {
                form.error = saved.error;
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) {
            form = {};
            requested = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (!open) {
        requested = false;
        form = {};
    }
}

} // namespace

void draw_server_connection(AppState& state, CommandTable& commands, const json& view) {
    static ServerSettingsForm form;
    if (!state.server_settings_open) form = {};
    const auto& colors = ui_theme::palette(state.ui_theme);
    const bool configured = view["configured"].get<bool>();
    const bool connected = configured && view["connected"].get<bool>();
    const bool replaying = view["replaying"].get<bool>();
    ImGui::TextUnformatted(replaying ? "Recorded server" : "TheNoise Server");
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, connected ? colors.success : colors.text_disabled);
    ImGui::Bullet();
    ImGui::TextUnformatted(connected ? "Connected" : "Offline");
    ImGui::PopStyleColor();
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", replaying ? "Local recorded transport, not a live server"
                                          : "Result of the last connection check");
    }
    if (configured) {
        const std::string url = view["base_url"].get<std::string>();
        ImGui::PushStyleColor(ImGuiCol_Text, colors.text_secondary);
        ImGui::TextWrapped("%s", url.c_str());
        ImGui::PopStyleColor();
    }
    if (view["server_configurable"].get<bool>()) {
        if (ImGui::SmallButton("Server settings...")) {
            form = {};
            form.url = view["base_url"].get<std::string>();
            state.server_settings_open = true;
            ImGui::OpenPopup(kServerSettingsPopup);
        }
        if (configured && !connected) {
            ImGui::SameLine();
            if (ImGui::SmallButton("Connect")) {
                commands.invoke("ai.intent", json{{"connect", true}});
            }
        }
        if (ImGui::IsPopupOpen(kServerSettingsPopup)) {
            draw_server_settings(form, commands, view, colors, state.server_settings_open);
        }
    }
    if (!connected) {
        const std::string error = view["connect_error"].get<std::string>();
        if (!error.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, configured ? colors.danger : colors.text_secondary);
            ImGui::TextWrapped("%s", error.c_str());
            ImGui::PopStyleColor();
        } else if (!configured) {
            ImGui::TextDisabled("No server configured");
        }
    }
}

void draw_ai_status_line(AppState& state, CommandTable& commands, const json& view) {
    const auto& colors = ui_theme::palette(state.ui_theme);
    draw_server_connection(state, commands, view);
    if (!view["connected"].get<bool>()) return;
    if (view["label"].is_null() || view["model"].get<std::string>().empty()) {
        ImGui::TextDisabled("AI: %s", view["reason"].get<std::string>().c_str());
        return;
    }
    ImGui::Text("AI: %s", view["label"].get<std::string>().c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("%s", view["model"].get<std::string>().c_str());
    ImGui::SameLine();
    if (view["seed_pinned"].get<bool>()) {
        ImGui::TextDisabled("seed %llu (pinned)",
                            static_cast<unsigned long long>(view["seed"].get<std::uint64_t>()));
    } else {
        ImGui::TextDisabled("seed random (last %llu)",
                            static_cast<unsigned long long>(view["seed"].get<std::uint64_t>()));
    }
    draw_ai_quote(view, colors);
    if (view["job"].is_object()) draw_job_status(state, commands, view["job"], colors);
    const std::string error = view["error"].get<std::string>();
    if (!error.empty()) {
        ImGui::SameLine();
        ImGui::TextColored(colors.danger, "%s", error.c_str());
    }
}

}
