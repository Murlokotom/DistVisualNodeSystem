// Host side of the VisualNodeSystem plugin test.
//
// The host links Dear ImGui (null renderer) and distimgui, loads the isolated plugin and uses only
// the free functions from distimgui_visualnodesystem/visualnodesystem.hpp. The host never sees
// NodeSystem, NodeArea, Node or NodeSocket.

#include "distimgui_visualnodesystem/visualnodesystem.hpp"

#include "imgui.h"

#if defined(DISTVISUALNODESYSTEM_STATIC) || defined(DISTVISUALNODESYSTEM_SHARED)
#define VNS_TEST_DIRECT 1
#endif

#include "dist/distimgui_renderer_null.h"
#include "tunnel/distimgui_tunnel.h"
#if !defined(VNS_TEST_DIRECT)
#include "host/distimgui_host.h"
#include "host/distimgui_host_services.h"
#include "host/distimgui_plugin.h"
#include "host/distimgui_ui_tunnel.h"
#include "loader/distimgui_loader.h"
#include "renderer/distimgui_renderer_caps.h"
#include "sdk/distimgui_manifest.hpp"
#endif

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace
{
int g_failures = 0;

#define CHECK(condition, what)                                                   \
    do                                                                           \
    {                                                                            \
        if (!(condition))                                                        \
        {                                                                        \
            std::fprintf(stderr, "FAIL %s (%s:%d)\n", what, __FILE__, __LINE__); \
            g_failures++;                                                        \
        }                                                                        \
    } while (0)

uint32_t HashGeometry(ImDrawData* draw_data)
{
    uint32_t hash = 2166136261u;
    const int lists = draw_data->CmdLists.Size;
    hash = (hash ^ static_cast<uint32_t>(lists)) * 16777619u;
    for (int list_index = 0; list_index < lists; list_index++)
    {
        const ImDrawList* list = draw_data->CmdLists[list_index];
        for (int vertex_index = 0; vertex_index < list->VtxBuffer.Size; vertex_index++)
        {
            const ImDrawVert& vertex = list->VtxBuffer[vertex_index];
            const float values[4] = {vertex.pos.x, vertex.pos.y, vertex.uv.x, vertex.uv.y};
            const unsigned char* bytes = reinterpret_cast<const unsigned char*>(values);
            for (size_t i = 0; i < sizeof(values); i++)
            {
                hash = (hash ^ bytes[i]) * 16777619u;
            }
            hash = (hash ^ vertex.col) * 16777619u;
        }
        for (int index_index = 0; index_index < list->IdxBuffer.Size; index_index++)
        {
            hash = (hash ^ static_cast<uint16_t>(list->IdxBuffer[index_index])) * 16777619u;
        }
        for (int command_index = 0; command_index < list->CmdBuffer.Size; command_index++)
        {
            hash = (hash ^ list->CmdBuffer[command_index].ElemCount) * 16777619u;
        }
    }
    return hash;
}

struct FrameResult
{
    ImDrawData* draw_data = nullptr;
    uint32_t hash = 0;
    bool shown = false;
    int vertices = 0;
};

FrameResult RunFrame(int area)
{
    distimgui_null_new_frame();
    ImGui::SetNextWindowPos(ImVec2(10.0f, 10.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(720.0f, 520.0f), ImGuiCond_Always);
    ImGui::NewFrame();
    ImGui::Begin("vns host");
    FrameResult result;
    result.shown = VisualNodeSystem::ShowArea(area);
    ImGui::End();
    ImGui::Render();
    ImDrawData* draw_data = ImGui::GetDrawData();
    distimgui_null_render_draw_data(draw_data);
#if !defined(VNS_TEST_DIRECT)
    distimgui_host_services_poll();
#endif
    result.draw_data = draw_data;
    result.hash = HashGeometry(draw_data);
    result.vertices = draw_data->TotalVtxCount;
    return result;
}
}  // namespace

int main(int argc, char** argv)
{
#if !defined(VNS_TEST_DIRECT)
    if (argc < 2)
    {
        std::fprintf(stderr, "usage: area_smoke_test <path-to-plugin>\n");
        return 2;
    }
#else
    (void)argc;
    (void)argv;
#endif

    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(800.0f, 600.0f);
    io.DeltaTime = 1.0f / 60.0f;
    io.Fonts->AddFontDefault();
    io.AddMousePosEvent(-3.402823466e+38F, -3.402823466e+38F);
    distimgui_null_init();

#if defined(VNS_TEST_DIRECT)
    CHECK(VisualNodeSystem::Available(), "direct plugin is available");
    CHECK(VisualNodeSystem::Initialize(), "direct plugin initialize registers the tunnel table");
    {
        char buffer[64] = {};
        distimgui_arg arg = {};
        arg.kind = DISTIMGUI_ARG_BUF;
        arg.value = buffer;
        arg.capacity = sizeof(buffer);
        int result = 0;
        CHECK(distimgui_tunnel_dispatch("visualnodesystem", "GetVersion", &arg, 1u, &result) == DISTIMGUI_CALL_OK && buffer[0] != '\0',
              "direct Initialize registers the visualnodesystem tunnel table");
    }
#else
    distimgui_render_caps caps = {};
    CHECK(distimgui_renderer_caps(&caps) == 0, "null renderer reports its caps");
    distimgui_host_services_set_render_caps(&caps);
    const distimgui_host_services* services = distimgui_host_services_instance();
    CHECK(services->ui != nullptr && services->ui->version == DISTIMGUI_UI_TUNNEL_VERSION, "UI tunnel version");

    distimgui_plugin_handle* plugin = distimgui_loader_plugin_open(argv[1]);
    CHECK(plugin != nullptr, distimgui_loader_error());
    if (plugin == nullptr)
    {
        std::fprintf(stderr, "cannot open %s: %s\n", argv[1], distimgui_loader_error());
        return 1;
    }
    const distimgui_plugin_info* info = distimgui_loader_plugin_info(plugin);
    CHECK(info != nullptr && std::strcmp(info->module_id, "visualnodesystem") == 0, "module id from the descriptor");
    std::printf(
        "plugin: %s %s (%s), services %u..%u\n", info->module_id, info->module_version, info->compiler, info->services_min, info->services_max);

    const char* manifest_text = distimgui_loader_plugin_manifest(plugin);
    distimgui::manifest::Document document;
    std::string parse_error;
    CHECK(distimgui::manifest::parse(manifest_text, document, &parse_error), parse_error.c_str());
    CHECK(document.module_id == "visualnodesystem", "manifest module id");
    CHECK(document.services_min == 5 && document.services_max == 5, "manifest service range");
    CHECK(document.find("visualnodesystem", "ShowArea") != nullptr, "manifest lists ShowArea");
    CHECK(document.find("visualnodesystem", "CreateNode") != nullptr, "manifest lists CreateNode");
    std::printf(
        "manifest: %u bytes, %u widgets\n", static_cast<unsigned>(std::strlen(manifest_text)), static_cast<unsigned>(document.widgets.size()));

    distimgui_host_services old_services = *services;
    old_services.version = 4u;
    const char* reason = nullptr;
    int32_t code = distimgui_loader_plugin_init(plugin, &old_services, &reason);
    CHECK(code == DISTIMGUI_PLUGIN_UNSUPPORTED, "plugin refuses host services v4");
    CHECK(reason != nullptr && std::strstr(reason, "services") != nullptr, "the refusal names the services");
    std::printf("refused v4 as expected: %s\n", reason != nullptr ? reason : "(no reason)");

    reason = nullptr;
    code = distimgui_loader_plugin_init(plugin, services, &reason);
    CHECK(code == DISTIMGUI_PLUGIN_OK, reason != nullptr && reason[0] != '\0' ? reason : "plugin init");
    if (code != DISTIMGUI_PLUGIN_OK)
    {
        return 1;
    }
    CHECK(VisualNodeSystem::Available(), "isolated plugin is loaded and available");
    CHECK(VisualNodeSystem::Initialize(), "isolated plugin initialize succeeds");
#endif
    std::printf("library version: %s\n", VisualNodeSystem::GetVersion().c_str());

    // Create an area and a small graph through the free functions.
    const int area = VisualNodeSystem::CreateArea();
    CHECK(area >= 1, "CreateArea returns a handle");

    bool found_library_font = false;
    for (int i = 0; i < ImGui::GetIO().Fonts->Fonts.Size; i++)
    {
        const ImFont* font = ImGui::GetIO().Fonts->Fonts[i];
        if (font != nullptr && std::strcmp(font->GetDebugName(), "VisualNodeSystem") == 0)
        {
            found_library_font = true;
        }
    }
    CHECK(found_library_font, "the VisualNodeSystem font is registered in the host atlas");
    VisualNodeSystem::SetAreaFillingWindow(area, true);
    VisualNodeSystem::SetAreaName(area, "demo graph");
    CHECK(VisualNodeSystem::GetAreaName(area) == "demo graph", "area name round-trip");
    VisualNodeSystem::SetAreaZoom(area, 1.0f);
    CHECK(std::fabs(VisualNodeSystem::GetAreaZoom(area) - 1.0f) < 0.001f, "zoom round-trip");

    const int source = VisualNodeSystem::CreateNode(area, "Source", 80.0f, 90.0f);
    const int target = VisualNodeSystem::CreateNode(area, "Target", 380.0f, 190.0f);
    CHECK(source >= 1 && target >= 1 && source != target, "CreateNode returns handles");
    CHECK(VisualNodeSystem::GetNodeCount(area) == 2, "two nodes in the area");
    CHECK(VisualNodeSystem::GetNodeName(source) == "Source", "node name round-trip");
    float px = 0.0f;
    float py = 0.0f;
    VisualNodeSystem::GetNodePosition(source, &px, &py);
    CHECK(std::fabs(px - 80.0f) < 0.01f && std::fabs(py - 90.0f) < 0.01f, "node position round-trip");
    VisualNodeSystem::SetNodePosition(source, 95.0f, 105.0f);
    VisualNodeSystem::GetNodePosition(source, &px, &py);
    CHECK(std::fabs(px - 95.0f) < 0.01f && std::fabs(py - 105.0f) < 0.01f, "SetNodePosition");

    const int out_index = VisualNodeSystem::AddSocket(source, "result", "FLOAT", true);
    const int in_index = VisualNodeSystem::AddSocket(target, "value", "FLOAT", false);
    CHECK(out_index == 0 && in_index == 0, "AddSocket returns socket indices");
    CHECK(VisualNodeSystem::GetOutputSocketCount(source) == 1 && VisualNodeSystem::GetInputSocketCount(source) == 0, "source sockets");
    CHECK(VisualNodeSystem::GetInputSocketCount(target) == 1 && VisualNodeSystem::GetOutputSocketCount(target) == 0, "target sockets");
    CHECK(VisualNodeSystem::AddSocket(target, "flag", "BOOL", true) == 0, "second output socket");
    CHECK(VisualNodeSystem::GetOutputSocketCount(target) == 1, "target output socket count");

    CHECK(VisualNodeSystem::Connect(area, source, out_index, target, in_index), "Connect");
    CHECK(VisualNodeSystem::GetConnectionCount(area) == 1, "one connection");
    CHECK(VisualNodeSystem::IsConnectedNodes(area, source, target), "IsConnectedNodes");
    CHECK(!VisualNodeSystem::Connect(area, source, out_index, target, 5), "invalid socket index refused");

    // Render the area inside a host window.
    FrameResult frame;
    for (int i = 0; i < 4; i++)
    {
        frame = RunFrame(area);
    }
    std::printf("area frame: hash %08x, vertices %d\n", frame.hash, frame.vertices);
    CHECK(frame.shown, "ShowArea reports success");
    CHECK(frame.vertices > 100, "the node area draws a substantial mesh");
    CHECK(ImGui::GetPlatformIO().Textures.Size >= 9u, "the host atlas and the built-in icon textures are present");
    CHECK(frame.hash != 0u, "geometry hash");
    const uint32_t base_hash = frame.hash;
    const int base_vertices = frame.vertices;
    const int base_textures = ImGui::GetPlatformIO().Textures.Size;
    const FrameResult stable = RunFrame(area);
    CHECK(stable.hash == base_hash, "the frame is stable when nothing changes");

    // Changing the zoom changes the geometry.
    VisualNodeSystem::SetAreaZoom(area, 1.4f);
    FrameResult zoomed;
    for (int i = 0; i < 2; i++)
    {
        zoomed = RunFrame(area);
    }
    CHECK(zoomed.hash != base_hash, "zoom changes the drawn geometry");
    CHECK(std::fabs(VisualNodeSystem::GetAreaZoom(area) - 1.4f) < 0.001f, "zoom value");
    VisualNodeSystem::SetAreaZoom(area, 1.0f);
    for (int i = 0; i < 2; i++)
    {
        RunFrame(area);
    }

    // Add a third node: the frame changes and the counts follow.
    const int third = VisualNodeSystem::CreateNode(area, "Extra", 240.0f, 330.0f);
    CHECK(third >= 1 && VisualNodeSystem::GetNodeCount(area) == 3, "third node");
    VisualNodeSystem::SetNodeStyle(third, 1);
    FrameResult added = RunFrame(area);
    CHECK(added.hash != base_hash, "a new node changes the drawn geometry");

    // Serialize to JSON, clear the area, load the text back.
    const std::string json = VisualNodeSystem::GetAreaJson(area);
    CHECK(json.size() > 100u && json.find("Nodes") != std::string::npos, "area JSON");
    VisualNodeSystem::ClearArea(area);
    CHECK(VisualNodeSystem::GetNodeCount(area) == 0, "Cleared area is empty");
    CHECK(VisualNodeSystem::LoadAreaJson(area, json.c_str()), "LoadAreaJson");
    CHECK(VisualNodeSystem::GetNodeCount(area) == 3, "nodes restored from JSON");
    CHECK(VisualNodeSystem::GetConnectionCount(area) == 1, "connections restored from JSON");
    std::printf("json round-trip: %u bytes, %d nodes, %d connections\n",
                static_cast<unsigned>(json.size()),
                VisualNodeSystem::GetNodeCount(area),
                VisualNodeSystem::GetConnectionCount(area));

    // Disconnect and delete through handles.
    CHECK(VisualNodeSystem::Disconnect(area, 1, 0, 2, 0), "Disconnect");
    CHECK(VisualNodeSystem::GetConnectionCount(area) == 0, "disconnected");
    int polled_events = 0;
    int event_type = 0;
    int event_node = 0;
    while (VisualNodeSystem::PollEvent(area, &event_type, &event_node))
    {
        CHECK(event_type >= 0 && event_type <= 5, "event type in range");
        polled_events++;
    }
    CHECK(polled_events > 0, "node events were queued and polled");
    CHECK(VisualNodeSystem::GetChangeCount(area) > 0, "change counter advanced");
    VisualNodeSystem::AddMenuEntry(area, "Custom action", 42);
    CHECK(VisualNodeSystem::TakeMenuClick(area) == 0, "no menu click before the menu was used");
    VisualNodeSystem::ClearMenuEntries(area);

    const int standard_node = VisualNodeSystem::CreateNodeByType(area, "ArithmeticAddNode", 520.0f, 120.0f);
    CHECK(standard_node >= 1, "CreateNodeByType creates a registered standard node");
    CHECK(VisualNodeSystem::GetNodeCount(area) == 4, "standard node added");
    CHECK(VisualNodeSystem::CreateNodeByType(area, "NoSuchNodeType", 0.0f, 0.0f) == 0, "unknown node type returns 0");
    FrameResult standard_frame = RunFrame(area);
    CHECK(standard_frame.hash != added.hash, "the standard node changes the geometry");
    CHECK(VisualNodeSystem::DeleteNode(third), "DeleteNode");
    CHECK(VisualNodeSystem::DeleteNode(standard_node), "DeleteNode standard");
    CHECK(VisualNodeSystem::GetNodeCount(area) == 2, "node removed");
    CHECK(!VisualNodeSystem::DeleteNode(third), "deleted node handle is refused");

    const int parity_nodes = VisualNodeSystem::GetNodeCount(area);
    const int parity_connections = VisualNodeSystem::GetConnectionCount(area);
    const int parity_changes = VisualNodeSystem::GetChangeCount(area);
    VisualNodeSystem::DestroyArea(area);
    CHECK(!VisualNodeSystem::ShowArea(area), "destroyed area handle is refused");

#if defined(VNS_TEST_DIRECT)
    VisualNodeSystem::Shutdown();
#else
    distimgui_loader_plugin_shutdown(plugin);
#endif
    for (int i = 0; i < 2; i++)
    {
        distimgui_null_new_frame();
        ImGui::NewFrame();
        ImGui::Begin("after");
        ImGui::TextUnformatted("host still alive");
        ImGui::End();
        ImGui::Render();
        distimgui_null_render_draw_data(ImGui::GetDrawData());
#if !defined(VNS_TEST_DIRECT)
        distimgui_host_services_poll();
#endif
    }
#if !defined(VNS_TEST_DIRECT)
    distimgui_loader_plugin_close(plugin);
    distimgui_host_services_reset();
#endif
    distimgui_null_shutdown();
    ImGui::DestroyContext();
    std::printf("PARITY_SIGNATURE vertices=%d textures=%d nodes=%d connections=%d events=%d changes=%d\n",
                base_vertices,
                base_textures,
                parity_nodes,
                parity_connections,
                polled_events,
                parity_changes);

    if (g_failures != 0)
    {
        std::fprintf(stderr, "area smoke: %d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("area smoke: ok\n");
    return 0;
}
