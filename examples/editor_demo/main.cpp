// Interactive VisualNodeSystem demo: a display module draws the window, the isolated plugin draws
// the node area. The app includes no Dear ImGui backend header and no node system class: only the
// free functions from distimgui_visualnodesystem/visualnodesystem.hpp.

#include "distimgui_visualnodesystem/visualnodesystem.hpp"

#include "imgui.h"

#include "dist/distimgui_backend.h"
#include "dist/distimgui_display.h"
#include "dist/distimgui_fonts.h"

#if defined(DISTVISUALNODESYSTEM_STATIC) || defined(DISTVISUALNODESYSTEM_SHARED)
#define VNS_DEMO_DIRECT 1
#else
#include "host/distimgui_host_services.h"
#include "host/distimgui_plugin.h"
#include "loader/distimgui_loader.h"
#include "renderer/distimgui_renderer_caps.h"
#endif

#include <cstdio>

namespace
{
int g_area = 0;
int g_node_count = 0;
#if !defined(VNS_DEMO_DIRECT)
distimgui_plugin_handle* g_plugin = nullptr;
const char* kPluginPath = "libdistimgui_visualnodesystem_iplugin.dll";
#endif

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

void Ui(void* /*user*/)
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
#if defined(VNS_DEMO_DIRECT)
    (void)argc;
    (void)argv;
#else
    if (argc > 1)
    {
        kPluginPath = argv[1];
    }
#endif

    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    if (distimgui_fonts_apply() != 0)
    {
        std::fprintf(stderr, "font module failed\n");
        return 1;
    }
    ImGui::GetIO().Fonts->AddFontDefault();

#if defined(VNS_DEMO_DIRECT)
    if (!VisualNodeSystem::Available() || !VisualNodeSystem::Initialize())
    {
        std::fprintf(stderr, "node system plugin is not available\n");
        return 2;
    }
#else
    distimgui_render_caps caps = {};
    caps.struct_size = sizeof(caps);
    std::snprintf(caps.backend, sizeof(caps.backend), "%s", "opengl3");
    caps.pixel_formats = DISTIMGUI_TEXTURE_RGBA32 | DISTIMGUI_TEXTURE_ALPHA8;
    caps.max_texture_size = 16384u;
    caps.flags = DISTIMGUI_RENDER_FLAG_TEXTURE_UPDATES;
    distimgui_host_services_set_render_caps(&caps);

    g_plugin = distimgui_loader_plugin_open(kPluginPath);
    if (g_plugin == nullptr)
    {
        std::fprintf(stderr, "cannot open %s: %s\n", kPluginPath, distimgui_loader_error());
        return 2;
    }
    const char* reason = nullptr;
    if (distimgui_loader_plugin_init(g_plugin, distimgui_host_services_instance(), &reason) != DISTIMGUI_PLUGIN_OK)
    {
        std::fprintf(stderr, "plugin init failed: %s\n", reason != nullptr ? reason : "(no reason)");
        return 3;
    }
#endif

    g_area = VisualNodeSystem::CreateArea();
    VisualNodeSystem::SetAreaFillingWindow(g_area, true);
    VisualNodeSystem::SetAreaName(g_area, "demo graph");
    BuildSampleGraph();

    distimgui_display_desc description = {};
    description.width = 1100;
    description.height = 720;
    description.title = "VisualNodeSystem - distimgui";
    description.visible = 1;
    distimgui_display* display = nullptr;
    if (distimgui_display_create(&description, &display) != 0)
    {
        std::fprintf(stderr, "display failed (backend '%s')\n", distimgui_backend_current());
        return 4;
    }
    const int status = distimgui_display_run(display, Ui, nullptr);
    distimgui_display_destroy(display);

    VisualNodeSystem::DestroyArea(g_area);
#if defined(VNS_DEMO_DIRECT)
    VisualNodeSystem::Shutdown();
#else
    distimgui_loader_plugin_shutdown(g_plugin);
    distimgui_loader_plugin_close(g_plugin);
    distimgui_host_services_reset();
#endif
    ImGui::DestroyContext();
    return status;
}
