// Interactive VisualNodeSystem demo: distimgui::Runner owns the window, context, platform/renderer
// and plugin loading; the node plugin draws the area inside the Runner frame.

#include "distimgui_visualnodesystem/visualnodesystem.hpp"

#include "imgui.h"

#include "sdk/distimgui_runner.hpp"

#include <cstdio>
#include <filesystem>
#include <string>

#if !defined(DISTVISUALNODESYSTEM_STATIC) && !defined(DISTVISUALNODESYSTEM_SHARED)
#define VNS_DEMO_IPLUGIN 1
#endif

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace
{
int g_area = 0;
int g_node_count = 0;

const char* const kPluginFileName =
#if defined(_WIN32)
    "libdistimgui_visualnodesystem_iplugin.dll";
#else
    "libdistimgui_visualnodesystem_iplugin.so";
#endif

std::string ExecutableDir(const char* argv0)
{
#if defined(_WIN32)
    char buffer[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameA(nullptr, buffer, static_cast<DWORD>(sizeof(buffer)));
    if (length > 0 && length < sizeof(buffer))
    {
        return std::filesystem::path(std::string(buffer, length)).parent_path().string();
    }
#elif defined(__linux__)
    char buffer[4096] = {};
    const ssize_t length = readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
    if (length > 0)
    {
        buffer[length] = '\0';
        return std::filesystem::path(std::string(buffer, static_cast<std::size_t>(length))).parent_path().string();
    }
#endif
    std::error_code ec;
    const std::filesystem::path path = std::filesystem::weakly_canonical(std::filesystem::absolute(argv0), ec);
    return ec ? std::filesystem::current_path().string() : path.parent_path().string();
}

std::string PluginPath(const char* argv0)
{
    const std::filesystem::path beside_exe = std::filesystem::path(ExecutableDir(argv0)) / kPluginFileName;
    std::error_code ec;
    if (std::filesystem::exists(beside_exe, ec))
    {
        return beside_exe.string();
    }
    return kPluginFileName;
}

int AddNode(const char* name, float x, float y)
{
    return VisualNodeSystem::CreateNode(g_area, name, x, y);
}

void BuildSampleGraph()
{
    const int source = AddNode("Source", 90.0f, 110.0f);
    const int math = AddNode("Add", 350.0f, 190.0f);
    const int target = AddNode("Target", 610.0f, 280.0f);
    AddNode("Comment", 360.0f, 390.0f);

    VisualNodeSystem::AddSocket(source, "value", "FLOAT", true);
    VisualNodeSystem::AddSocket(math, "a", "FLOAT", false);
    VisualNodeSystem::AddSocket(math, "b", "FLOAT", false);
    VisualNodeSystem::AddSocket(math, "sum", "FLOAT", true);
    VisualNodeSystem::AddSocket(target, "result", "FLOAT", false);
    VisualNodeSystem::AddSocket(target, "flag", "BOOL", true);

    VisualNodeSystem::Connect(g_area, source, 0, math, 0);
    VisualNodeSystem::Connect(g_area, math, 0, target, 0);
    g_node_count += 4;
}

void DrawUi()
{
    ImGui::SetNextWindowPos(ImVec2(8.0f, 8.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(ImGui::GetIO().DisplaySize.x - 16.0f, ImGui::GetIO().DisplaySize.y - 16.0f), ImGuiCond_Always);
    ImGui::Begin("VisualNodeSystem", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoTitleBar);

    if (ImGui::Button("Add node"))
    {
        char name[64];
        std::snprintf(name, sizeof(name), "Node %d", g_node_count + 1);
        const int node = AddNode(name, 120.0f + static_cast<float>((g_node_count % 5) * 70), 90.0f + static_cast<float>((g_node_count % 4) * 80));
        VisualNodeSystem::AddSocket(node, "in", "FLOAT", false);
        VisualNodeSystem::AddSocket(node, "out", "FLOAT", true);
        g_node_count++;
    }
    ImGui::SameLine();
    if (ImGui::Button("Rebuild sample"))
    {
        VisualNodeSystem::ClearArea(g_area);
        g_node_count = 0;
        BuildSampleGraph();
    }
    ImGui::SameLine();
    if (ImGui::Button("Center view"))
    {
        VisualNodeSystem::CenterViewOnAllElements(g_area);
    }
    ImGui::SameLine();
    ImGui::Text("nodes: %d | connections: %d", VisualNodeSystem::GetNodeCount(g_area), VisualNodeSystem::GetConnectionCount(g_area));

    VisualNodeSystem::ShowArea(g_area);
    ImGui::End();
}
}  // namespace

int main(int argc, char** argv)
{
#if defined(VNS_DEMO_IPLUGIN)
    const std::string plugin_path = argc > 1 ? argv[1] : PluginPath(argc > 0 ? argv[0] : nullptr);
#else
    (void)argc;
    (void)argv;
#endif

    distimgui::RunnerParams params;
    params.window.title = "VisualNodeSystem - distimgui";
    params.window.width = 1100;
    params.window.height = 720;
    params.window.visible = true;
    params.show_gui = []()
    {
        DrawUi();
    };

    distimgui::Runner runner(params);
    if (!runner.Initialize())
    {
        std::fprintf(stderr, "demo: %s\n", runner.Error().c_str());
        return 1;
    }

#if defined(VNS_DEMO_IPLUGIN)
    std::string error;
    if (!runner.LoadPlugin(plugin_path, &error))
    {
        std::fprintf(stderr, "demo: cannot load %s: %s\n", plugin_path.c_str(), error.c_str());
        runner.Shutdown();
        return 2;
    }
#endif

    if (!VisualNodeSystem::Available() || !VisualNodeSystem::Initialize())
    {
        std::fprintf(stderr, "demo: node system plugin is not available\n");
        runner.Shutdown();
        return 2;
    }

    g_area = VisualNodeSystem::CreateArea();
    VisualNodeSystem::SetAreaFillingWindow(g_area, true);
    VisualNodeSystem::SetAreaName(g_area, "demo graph");
    BuildSampleGraph();

    while (runner.BeginFrame())
    {
        runner.Params().show_gui();
        runner.EndFrame();
    }

    VisualNodeSystem::DestroyArea(g_area);
    g_area = 0;
    VisualNodeSystem::Shutdown();
    runner.Shutdown();
    return 0;
}
