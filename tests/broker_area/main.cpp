// Broker test for the VisualNodeSystem plugin: the plugin runs in a separate broker process, its
// node calls go through the broker CALL channel and its Dear ImGui calls travel back to the host
// through the UI tunnel over shared memory (UI_CALL / UI_REPLY).

#include "imgui.h"

#include "dist/distimgui_renderer_null.h"
#include "host/distimgui_broker.h"
#include "host/distimgui_host.h"
#include "host/distimgui_host_services.h"
#include "host/distimgui_ui_tunnel.h"
#include "renderer/distimgui_renderer_caps.h"

#include <windows.h>

#include <cmath>
#include <cstdio>
#include <cstring>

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

int32_t Call(distimgui_broker* broker, const char* function, distimgui_arg* args, uint32_t count, int32_t* result = nullptr)
{
    return distimgui_broker_call(broker, "visualnodesystem", function, args, count, result);
}

struct FrameResult
{
    uint32_t hash = 0;
    bool shown = false;
    int vertices = 0;
};

FrameResult RunFrame(distimgui_broker* broker, int32_t area)
{
    distimgui_null_new_frame();
    ImGui::SetNextWindowPos(ImVec2(10.0f, 10.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(720.0f, 520.0f), ImGuiCond_Always);
    ImGui::NewFrame();
    ImGui::Begin("vns host");
    distimgui_arg args[1] = {};
    args[0].kind = DISTIMGUI_ARG_INT;
    args[0].value = &area;
    int32_t shown = 0;
    const int32_t status = Call(broker, "ShowArea", args, 1, &shown);
    ImGui::End();
    ImGui::Render();
    ImDrawData* draw_data = ImGui::GetDrawData();
    distimgui_null_render_draw_data(draw_data);
    distimgui_host_services_poll();
    FrameResult result;
    result.hash = HashGeometry(draw_data);
    result.shown = status == 0 && shown != 0;
    result.vertices = draw_data->TotalVtxCount;
    return result;
}
}  // namespace

int main(int argc, char** argv)
{
    if (argc < 3)
    {
        std::fprintf(stderr, "usage: area_broker_test <broker-exe> <plugin>\n");
        return 2;
    }

    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(800.0f, 600.0f);
    io.DeltaTime = 1.0f / 60.0f;
    io.Fonts->AddFontDefault();
    io.AddMousePosEvent(-3.402823466e+38F, -3.402823466e+38F);
    distimgui_null_init();

    distimgui_render_caps caps = {};
    CHECK(distimgui_renderer_caps(&caps) == 0, "null renderer caps");
    distimgui_host_services_set_render_caps(&caps);
    const distimgui_host_services* services = distimgui_host_services_instance();
    CHECK(services->ui != nullptr && services->ui->version == DISTIMGUI_UI_TUNNEL_VERSION, "host UI tunnel");

    const char* reason = nullptr;
    distimgui_broker* broker = distimgui_broker_start(argv[1], argv[2], &caps, &reason);
    CHECK(broker != nullptr, reason != nullptr && reason[0] != '\0' ? reason : "broker start");
    if (broker == nullptr)
    {
        std::fprintf(stderr, "broker start failed: %s\n", reason != nullptr ? reason : "(no reason)");
        return 1;
    }
    std::printf(
        "broker: process %u (host %u)\n", static_cast<unsigned>(distimgui_broker_process_id(broker)), static_cast<unsigned>(GetCurrentProcessId()));
    CHECK(distimgui_broker_process_id(broker) != GetCurrentProcessId(), "the plugin runs in another process");

    int32_t area = 0;
    CHECK(Call(broker, "CreateArea", nullptr, 0, &area) == 0 && area >= 1, "CreateArea over the broker");
    int32_t one = 1;
    distimgui_arg flag_args[2] = {};
    flag_args[0].kind = DISTIMGUI_ARG_INT;
    flag_args[0].value = &area;
    flag_args[1].kind = DISTIMGUI_ARG_INT;
    flag_args[1].value = &one;
    CHECK(Call(broker, "SetAreaFillingWindow", flag_args, 2) == 0, "SetAreaFillingWindow over the broker");

    const char* source_name = "Source";
    const char* target_name = "Target";
    float sx = 80.0f, sy = 90.0f, tx = 380.0f, ty = 190.0f;
    distimgui_arg source_args[4] = {};
    source_args[0].kind = DISTIMGUI_ARG_INT;
    source_args[0].value = &area;
    source_args[1].kind = DISTIMGUI_ARG_STR;
    source_args[1].value = const_cast<char*>(source_name);
    source_args[2].kind = DISTIMGUI_ARG_FLOAT;
    source_args[2].value = &sx;
    source_args[3].kind = DISTIMGUI_ARG_FLOAT;
    source_args[3].value = &sy;
    int32_t source = 0;
    CHECK(Call(broker, "CreateNode", source_args, 4, &source) == 0 && source >= 1, "CreateNode source over the broker");
    distimgui_arg target_args[4] = {};
    target_args[0] = source_args[0];
    target_args[1].kind = DISTIMGUI_ARG_STR;
    target_args[1].value = const_cast<char*>(target_name);
    target_args[2].kind = DISTIMGUI_ARG_FLOAT;
    target_args[2].value = &tx;
    target_args[3].kind = DISTIMGUI_ARG_FLOAT;
    target_args[3].value = &ty;
    int32_t target = 0;
    CHECK(Call(broker, "CreateNode", target_args, 4, &target) == 0 && target >= 1, "CreateNode target over the broker");

    const char* out_name = "result";
    const char* out_type = "FLOAT";
    const char* in_name = "value";
    int32_t zero = 0;
    distimgui_arg out_args[4] = {};
    out_args[0].kind = DISTIMGUI_ARG_INT;
    out_args[0].value = &source;
    out_args[1].kind = DISTIMGUI_ARG_STR;
    out_args[1].value = const_cast<char*>(out_name);
    out_args[2].kind = DISTIMGUI_ARG_STR;
    out_args[2].value = const_cast<char*>(out_type);
    out_args[3].kind = DISTIMGUI_ARG_INT;
    out_args[3].value = &one;
    int32_t out_socket = -1;
    CHECK(Call(broker, "AddSocket", out_args, 4, &out_socket) == 0 && out_socket == 0, "AddSocket output");
    distimgui_arg in_args[4] = {};
    in_args[0].kind = DISTIMGUI_ARG_INT;
    in_args[0].value = &target;
    in_args[1].kind = DISTIMGUI_ARG_STR;
    in_args[1].value = const_cast<char*>(in_name);
    in_args[2].kind = DISTIMGUI_ARG_STR;
    in_args[2].value = const_cast<char*>(out_type);
    in_args[3].kind = DISTIMGUI_ARG_INT;
    in_args[3].value = &zero;
    int32_t in_socket = -1;
    CHECK(Call(broker, "AddSocket", in_args, 4, &in_socket) == 0 && in_socket == 0, "AddSocket input");

    int32_t out_socket_index = 0;
    int32_t in_socket_index = 0;
    distimgui_arg connect_args[5] = {};
    connect_args[0].kind = DISTIMGUI_ARG_INT;
    connect_args[0].value = &area;
    connect_args[1].kind = DISTIMGUI_ARG_INT;
    connect_args[1].value = &source;
    connect_args[2].kind = DISTIMGUI_ARG_INT;
    connect_args[2].value = &out_socket_index;
    connect_args[3].kind = DISTIMGUI_ARG_INT;
    connect_args[3].value = &target;
    connect_args[4].kind = DISTIMGUI_ARG_INT;
    connect_args[4].value = &in_socket_index;
    int32_t connected = 0;
    CHECK(Call(broker, "Connect", connect_args, 5, &connected) == 0 && connected != 0, "Connect over the broker");

    distimgui_arg area_arg[1] = {};
    area_arg[0].kind = DISTIMGUI_ARG_INT;
    area_arg[0].value = &area;
    int32_t node_count = 0;
    CHECK(Call(broker, "GetNodeCount", area_arg, 1, &node_count) == 0 && node_count == 2, "GetNodeCount over the broker");

    const char* type_name = "ArithmeticAddNode";
    float nx = 520.0f, ny = 120.0f;
    distimgui_arg type_args[4] = {};
    type_args[0] = area_arg[0];
    type_args[1].kind = DISTIMGUI_ARG_STR;
    type_args[1].value = const_cast<char*>(type_name);
    type_args[2].kind = DISTIMGUI_ARG_FLOAT;
    type_args[2].value = &nx;
    type_args[3].kind = DISTIMGUI_ARG_FLOAT;
    type_args[3].value = &ny;
    int32_t standard = 0;
    CHECK(Call(broker, "CreateNodeByType", type_args, 4, &standard) == 0 && standard >= 1, "CreateNodeByType over the broker");

    // Render the area through the broker; every Dear ImGui call travels over UI_CALL/UI_REPLY.
    FrameResult frame;
    const ULONGLONG start = GetTickCount64();
    for (int i = 0; i < 3; i++)
    {
        frame = RunFrame(broker, area);
    }
    const ULONGLONG elapsed = GetTickCount64() - start;
    std::printf("broker area: hash %08x, vertices %d, 3 frames in %llu ms\n", frame.hash, frame.vertices, static_cast<unsigned long long>(elapsed));
    CHECK(frame.shown, "ShowArea over the broker");
    CHECK(frame.vertices > 100, "the node area drawn in the broker has geometry");
    CHECK(frame.hash != 0u, "geometry hash from the broker");
    const FrameResult stable = RunFrame(broker, area);
    CHECK(stable.hash == frame.hash, "the broker-rendered frame is stable");

    int32_t change_count = 0;
    CHECK(Call(broker, "GetChangeCount", area_arg, 1, &change_count) == 0 && change_count > 0, "GetChangeCount over the broker");

    int32_t disconnected = 0;
    CHECK(Call(broker, "Disconnect", connect_args, 5, &disconnected) == 0 && disconnected != 0, "Disconnect over the broker");
    int32_t event_type = -1;
    int32_t event_node = 0;
    distimgui_arg event_args[3] = {};
    event_args[0] = area_arg[0];
    event_args[1].kind = DISTIMGUI_ARG_INT;
    event_args[1].value = &event_type;
    event_args[2].kind = DISTIMGUI_ARG_INT;
    event_args[2].value = &event_node;
    int32_t polled = 0;
    CHECK(Call(broker, "PollEvent", event_args, 3, &polled) == 0 && polled == 1, "PollEvent over the broker");
    CHECK(event_type >= 0 && event_type <= 5, "event type written back over the broker");

    CHECK(Call(broker, "DestroyArea", area_arg, 1) == 0, "DestroyArea over the broker");
    distimgui_broker_stop(broker);
    distimgui_host_services_reset();
    distimgui_null_shutdown();
    ImGui::DestroyContext();

    if (g_failures != 0)
    {
        std::fprintf(stderr, "area broker: %d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("area broker: ok\n");
    return 0;
}
