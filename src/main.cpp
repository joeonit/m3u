#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"

#define GL_SILENCE_DEPRECATION
#include <GLFW/glfw3.h>

#include "http.h"
#include "m3u_parser.h"
#include "player.h"
#include "xtream.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <future>
#include <sstream>
#include <string>
#include <vector>

struct LoadResult {
    std::vector<M3UEntry> entries;
    std::string status;
    bool ok = false;
};

static LoadResult load_source(const std::string& src) {
    LoadResult r;

    XtreamCreds creds;
    if (parse_xtream_url(src, creds)) {
        XtreamFetchResult x = xtream_fetch(creds);
        if (!x.error.empty()) {
            r.status = "Xtream error: " + x.error;
            return r;
        }
        r.entries = std::move(x.entries);
        r.status  = "Xtream: " + std::to_string(x.live_count) + " live + " +
                    std::to_string(x.vod_count) + " vod = " +
                    std::to_string(r.entries.size()) + " entries.";
        r.ok = true;
        return r;
    }

    const bool is_url = src.rfind("http://", 0) == 0 || src.rfind("https://", 0) == 0;
    std::string body;
    if (is_url) {
        HttpResult h = http_get(src, 60);
        if (!h.error.empty() && h.body.empty()) {
            r.status = "Load error: " + h.error;
            return r;
        }
        body = std::move(h.body);
        if (h.http_code != 200) {
            r.status = "HTTP " + std::to_string(h.http_code) +
                       " (" + std::to_string(body.size()) + " bytes)";
            if (body.empty()) return r;
        }
    } else {
        std::ifstream f(src);
        if (!f) { r.status = "Could not open file"; return r; }
        std::stringstream ss; ss << f.rdbuf();
        body = ss.str();
    }

    r.entries = parse_m3u(body);
    int live = 0, vod = 0;
    for (auto& e : r.entries) {
        if (e.kind == StreamKind::Live) live++;
        else if (e.kind == StreamKind::VOD) vod++;
    }
    if (r.status.empty()) r.status.clear();
    r.status += (r.status.empty() ? "" : " — ") +
                std::string("Loaded ") + std::to_string(r.entries.size()) +
                " entries (" + std::to_string(live) + " live, " +
                std::to_string(vod) + " vod).";
    r.ok = true;
    return r;
}

static void glfw_error_cb(int err, const char* desc) {
    std::fprintf(stderr, "GLFW %d: %s\n", err, desc);
}

static std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    return s;
}

int main() {
    glfwSetErrorCallback(glfw_error_cb);
    if (!glfwInit()) return 1;

    const char* glsl_version = "#version 150";
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);

    GLFWwindow* win = glfwCreateWindow(1100, 720, "M3U Player (MVP)", nullptr, nullptr);
    if (!win) { glfwTerminate(); return 1; }
    glfwMakeContextCurrent(win);
    glfwSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

    float xscale = 1.0f, yscale = 1.0f;
    glfwGetWindowContentScale(win, &xscale, &yscale);
    const float dpi = xscale > 0.0f ? xscale : 1.0f;

    const char* font_paths[] = {
        "/System/Library/Fonts/Supplemental/Arial.ttf",
        "/System/Library/Fonts/Supplemental/Verdana.ttf",
        nullptr,
    };
    for (const char** p = font_paths; *p; ++p) {
        if (io.Fonts->AddFontFromFileTTF(*p, 16.0f * dpi)) break;
    }
    io.FontGlobalScale = 1.0f / dpi;

    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.FrameRounding   = 4.0f;
    style.GrabRounding    = 4.0f;
    style.WindowRounding  = 0.0f;
    style.FramePadding    = ImVec2(8, 5);
    style.ItemSpacing     = ImVec2(8, 6);
    style.ScrollbarSize   = 14.0f;

    ImGui_ImplGlfw_InitForOpenGL(win, true);
    ImGui_ImplOpenGL3_Init(glsl_version);

    std::array<char, 2048> src_buf{};
    std::array<char, 256>  search_buf{};
    std::array<char, 256>  group_buf{};

    std::vector<M3UEntry> entries;
    std::vector<std::string> name_lc, group_lc;
    std::vector<int> filtered;
    std::string status = "Paste an M3U URL or file path, then click Load.";
    int filter_kind = 0;
    int prev_filter_kind = -1;
    std::string prev_search, prev_group;
    bool filter_dirty = true;
    int selected = -1;
    Player player;

    std::future<LoadResult> load_future;
    bool loading = false;

    while (!glfwWindowShouldClose(win)) {
        glfwPollEvents();
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        int win_w, win_h, fb_w, fb_h;
        glfwGetWindowSize(win, &win_w, &win_h);
        glfwGetFramebufferSize(win, &fb_w, &fb_h);
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize({(float)win_w, (float)win_h});
        ImGui::Begin("M3U Player", nullptr,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
            ImGuiWindowFlags_NoBringToFrontOnFocus);

        ImGui::TextUnformatted("M3U / Xtream source (URL or local path)");
        ImGui::PushItemWidth(-140);
        ImGui::InputText("##src", src_buf.data(), src_buf.size());
        ImGui::PopItemWidth();
        ImGui::SameLine();
        ImGui::BeginDisabled(loading);
        if (ImGui::Button(loading ? "Loading..." : "Load", {120, 0})) {
            status = "Loading...";
            std::string src = src_buf.data();
            load_future = std::async(std::launch::async, load_source, src);
            loading = true;
        }
        ImGui::EndDisabled();

        if (loading && load_future.valid() &&
            load_future.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            LoadResult r = load_future.get();
            entries = std::move(r.entries);
            status  = std::move(r.status);
            selected = -1;
            loading  = false;

            name_lc.clear(); group_lc.clear();
            name_lc.reserve(entries.size());
            group_lc.reserve(entries.size());
            for (auto& e : entries) {
                name_lc.push_back(lower(e.name));
                group_lc.push_back(lower(e.group));
            }
            filter_dirty = true;
        }

        ImGui::TextDisabled("%s", status.c_str());
        ImGui::Separator();

        ImGui::TextUnformatted("Filter:");
        ImGui::SameLine(); ImGui::RadioButton("All",  &filter_kind, 0);
        ImGui::SameLine(); ImGui::RadioButton("Live", &filter_kind, 1);
        ImGui::SameLine(); ImGui::RadioButton("VOD",  &filter_kind, 2);

        ImGui::SameLine();
        ImGui::PushItemWidth(220);
        ImGui::InputTextWithHint("##search", "search name...", search_buf.data(), search_buf.size());
        ImGui::PopItemWidth();
        ImGui::SameLine();
        ImGui::PushItemWidth(180);
        ImGui::InputTextWithHint("##group", "group filter...", group_buf.data(), group_buf.size());
        ImGui::PopItemWidth();

        ImGui::SameLine();
        const bool is_running = player.running();
        if (ImGui::Button(is_running ? "Stop" : "Play", {100, 0})) {
            if (is_running) {
                player.stop();
            } else if (selected >= 0 && selected < (int)entries.size()) {
                if (!player.play(entries[selected].url)) {
                    status = "Failed to launch ffplay.";
                }
            }
        }

        ImGui::Separator();

        const std::string search_needle = lower(search_buf.data());
        const std::string group_needle  = lower(group_buf.data());
        if (filter_kind != prev_filter_kind ||
            search_needle != prev_search ||
            group_needle  != prev_group) {
            filter_dirty = true;
            prev_filter_kind = filter_kind;
            prev_search = search_needle;
            prev_group  = group_needle;
        }

        if (filter_dirty) {
            filtered.clear();
            filtered.reserve(entries.size());
            for (int i = 0; i < (int)entries.size(); ++i) {
                const auto& e = entries[i];
                if (filter_kind == 1 && e.kind != StreamKind::Live) continue;
                if (filter_kind == 2 && e.kind != StreamKind::VOD)  continue;
                if (!search_needle.empty() &&
                    name_lc[i].find(search_needle) == std::string::npos) continue;
                if (!group_needle.empty() &&
                    group_lc[i].find(group_needle) == std::string::npos) continue;
                filtered.push_back(i);
            }
            filter_dirty = false;
        }

        ImGui::Text("%d / %d entries", (int)filtered.size(), (int)entries.size());

        if (ImGui::BeginTable("entries", 4,
                ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable,
                ImVec2(0.0f, -ImGui::GetTextLineHeightWithSpacing() * 3))) {

            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("#",     ImGuiTableColumnFlags_WidthFixed, 60);
            ImGui::TableSetupColumn("Name");
            ImGui::TableSetupColumn("Group", ImGuiTableColumnFlags_WidthFixed, 240);
            ImGui::TableSetupColumn("Kind",  ImGuiTableColumnFlags_WidthFixed, 70);
            ImGui::TableHeadersRow();

            ImGuiListClipper clipper;
            clipper.Begin((int)filtered.size());
            while (clipper.Step()) {
                for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                    const int i = filtered[row];
                    const auto& e = entries[i];

                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::Text("%d", row + 1);

                    ImGui::TableSetColumnIndex(1);
                    ImGui::PushID(i);
                    const bool sel = (i == selected);
                    const char* label = e.name.empty() ? e.url.c_str() : e.name.c_str();
                    if (ImGui::Selectable(label, sel,
                            ImGuiSelectableFlags_SpanAllColumns |
                            ImGuiSelectableFlags_AllowDoubleClick)) {
                        selected = i;
                        if (ImGui::IsMouseDoubleClicked(0)) {
                            player.play(e.url);
                        }
                    }
                    ImGui::PopID();

                    ImGui::TableSetColumnIndex(2);
                    ImGui::TextUnformatted(e.group.c_str());

                    ImGui::TableSetColumnIndex(3);
                    const char* kind_s =
                        e.kind == StreamKind::Live ? "Live" :
                        e.kind == StreamKind::VOD  ? "VOD"  : "-";
                    ImGui::TextUnformatted(kind_s);
                }
            }
            ImGui::EndTable();
        }

        ImGui::Separator();
        if (selected >= 0 && selected < (int)entries.size()) {
            const auto& e = entries[selected];
            ImGui::Text("Selected: %s", e.name.c_str());
            ImGui::TextWrapped("URL: %s", e.url.c_str());
        } else {
            ImGui::TextDisabled("No selection. Double-click a row to play, or select and press Play.");
        }

        ImGui::End();

        ImGui::Render();
        glViewport(0, 0, fb_w, fb_h);
        glClearColor(0.08f, 0.08f, 0.09f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(win);
    }

    player.stop();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(win);
    glfwTerminate();
    return 0;
}
