// VisualNodeSystem as an isolated distimgui widget plugin (host services version 5, UI tunnel v2).
//
// The unmodified upstream sources (downloaded at configure time from the pinned repository commit)
// are compiled against the host's Dear ImGui headers for types and enums only; every ImGui call
// they make is implemented by imgui_tunnel_shim.cpp and forwarded to the host through
// distimgui_ui_tunnel. No Dear ImGui source is compiled into the plugin.
//
// The tunnel module "visualnodesystem" exposes free functions instead of the library's classes:
// node areas and nodes are integer handles, all objects and memory stay inside the plugin.

#include "imgui.h"
#include "imgui_tunnel_shim.h"

#include "VisualNodeSystem.h"
#include "host/distimgui_host.h"
#include "host/distimgui_plugin.h"
#include "host/distimgui_ui_tunnel.h"
#include "sdk/distimgui_sdk.hpp"
#include "tunnel/distimgui_tunnel.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace
{
const distimgui_host_services* g_host = nullptr;

struct NodeRef
{
    int32_t area = 0;
    VisNodeSys::FEUUID id;
};

struct PluginState
{
    const distimgui_host_services* host = nullptr;
    std::vector<VisNodeSys::NodeArea*> areas;  // area handle = index + 1
    std::vector<NodeRef> nodes;                // node handle = index + 1
};

PluginState* g_state = nullptr;

VisNodeSys::NodeArea* AreaFromHandle(int32_t handle)
{
    if (g_state == nullptr || handle < 1 || static_cast<std::size_t>(handle) > g_state->areas.size())
    {
        return nullptr;
    }
    return g_state->areas[static_cast<std::size_t>(handle - 1)];
}

VisNodeSys::Node* NodeFromHandle(int32_t handle)
{
    if (g_state == nullptr || handle < 1 || static_cast<std::size_t>(handle) > g_state->nodes.size())
    {
        return nullptr;
    }
    const NodeRef& ref = g_state->nodes[static_cast<std::size_t>(handle - 1)];
    VisNodeSys::NodeArea* area = AreaFromHandle(ref.area);
    if (area == nullptr)
    {
        return nullptr;
    }
    return area->GetNodeByID(ref.id);
}

int32_t HandleForNode(VisNodeSys::Node* node, int32_t area_handle)
{
    if (g_state == nullptr || node == nullptr)
    {
        return 0;
    }
    NodeRef ref;
    ref.area = area_handle;
    ref.id = node->GetID();
    g_state->nodes.push_back(ref);
    return static_cast<int32_t>(g_state->nodes.size());
}

/* ------------------------------------------------------------------ tunnel argument helpers */

int32_t Arity(uint32_t count, uint32_t expected)
{
    return count < expected ? DISTIMGUI_CALL_TOO_FEW_ARGS : DISTIMGUI_CALL_TOO_MANY_ARGS;
}

bool IntArg(const distimgui_arg& arg, int32_t** out)
{
    if (arg.kind != DISTIMGUI_ARG_INT || arg.value == nullptr)
    {
        return false;
    }
    *out = static_cast<int32_t*>(arg.value);
    return true;
}

bool FloatArg(const distimgui_arg& arg, float** out)
{
    if (arg.kind != DISTIMGUI_ARG_FLOAT || arg.value == nullptr)
    {
        return false;
    }
    *out = static_cast<float*>(arg.value);
    return true;
}

bool StrArg(const distimgui_arg& arg, const char** out)
{
    if (arg.kind != DISTIMGUI_ARG_STR || arg.value == nullptr)
    {
        return false;
    }
    *out = static_cast<const char*>(arg.value);
    return true;
}

bool BufArg(const distimgui_arg& arg, char** out)
{
    if (arg.kind != DISTIMGUI_ARG_BUF || arg.value == nullptr)
    {
        return false;
    }
    *out = static_cast<char*>(arg.value);
    return true;
}

bool Vec2Arg(const distimgui_arg& arg, float** out)
{
    if (arg.kind != DISTIMGUI_ARG_VEC2 || arg.value == nullptr)
    {
        return false;
    }
    *out = static_cast<float*>(arg.value);
    return true;
}

void WriteString(const std::string& text, distimgui_arg* arg, int32_t* result)
{
    char* buffer = static_cast<char*>(arg->value);
    const uint32_t capacity = arg->capacity;
    if (buffer != nullptr && capacity > 0u)
    {
        const std::size_t copy = text.size() < capacity - 1u ? text.size() : capacity - 1u;
        if (copy != 0u)
        {
            std::memcpy(buffer, text.data(), copy);
        }
        buffer[copy] = '\0';
    }
    if (result != nullptr)
    {
        *result = static_cast<int32_t>(text.size());
    }
}

/* ------------------------------------------------------------------ area adapters */

int32_t AdaptCreateArea(distimgui_arg* /*args*/, uint32_t count, int32_t* result)
{
    if (count != 0u)
    {
        return DISTIMGUI_CALL_TOO_MANY_ARGS;
    }
    if (g_state == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    VisNodeSys::NodeArea* area = NODE_SYSTEM.CreateNodeArea();
    if (area == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    g_state->areas.push_back(area);
    if (result != nullptr)
    {
        *result = static_cast<int32_t>(g_state->areas.size());
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptDestroyArea(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    int32_t* handle = nullptr;
    if (count != 1u)
    {
        return Arity(count, 1u);
    }
    if (!IntArg(args[0], &handle))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    VisNodeSys::NodeArea* area = AreaFromHandle(*handle);
    if (area == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    g_state->areas[static_cast<std::size_t>(*handle - 1)] = nullptr;
    NODE_SYSTEM.DeleteNodeArea(area);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptShowArea(distimgui_arg* args, uint32_t count, int32_t* result)
{
    int32_t* handle = nullptr;
    if (count != 1u)
    {
        return Arity(count, 1u);
    }
    if (!IntArg(args[0], &handle))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    VisNodeSys::NodeArea* area = AreaFromHandle(*handle);
    if (area == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    ImGuiTunnel_BeginFrame();
    area->Update();
    ImGuiTunnel_EndFrame();
    if (result != nullptr)
    {
        *result = 1;
    }
    return DISTIMGUI_CALL_OK;
}

#define AREA_STR_SETTER(AdapterName, Method)                                      \
    int32_t AdapterName(distimgui_arg* args, uint32_t count, int32_t* /*result*/) \
    {                                                                             \
        if (count != 2u)                                                          \
        {                                                                         \
            return Arity(count, 2u);                                              \
        }                                                                         \
        int32_t* handle = nullptr;                                                \
        const char* text = nullptr;                                               \
        if (!IntArg(args[0], &handle) || !StrArg(args[1], &text))                 \
        {                                                                         \
            return DISTIMGUI_CALL_KIND_MISMATCH;                                  \
        }                                                                         \
        VisNodeSys::NodeArea* area = AreaFromHandle(*handle);                     \
        if (area == nullptr)                                                      \
        {                                                                         \
            return DISTIMGUI_CALL_UNKNOWN_FUNCTION;                               \
        }                                                                         \
        area->Method(text);                                                       \
        return DISTIMGUI_CALL_OK;                                                 \
    }

AREA_STR_SETTER(AdaptSetAreaName, SetName)

int32_t AdaptGetAreaName(distimgui_arg* args, uint32_t count, int32_t* result)
{
    if (count != 2u)
    {
        return Arity(count, 2u);
    }
    int32_t* handle = nullptr;
    char* buffer = nullptr;
    if (!IntArg(args[0], &handle) || !BufArg(args[1], &buffer))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    (void)buffer;
    VisNodeSys::NodeArea* area = AreaFromHandle(*handle);
    if (area == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    WriteString(area->GetName(), &args[1], result);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptSetAreaFillingWindow(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    if (count != 2u)
    {
        return Arity(count, 2u);
    }
    int32_t* handle = nullptr;
    int32_t* value = nullptr;
    if (!IntArg(args[0], &handle) || !IntArg(args[1], &value))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    VisNodeSys::NodeArea* area = AreaFromHandle(*handle);
    if (area == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    area->SetIsFillingWindow(*value != 0);
    return DISTIMGUI_CALL_OK;
}

#define AREA_VEC2_SETTER(AdapterName, Method)                                     \
    int32_t AdapterName(distimgui_arg* args, uint32_t count, int32_t* /*result*/) \
    {                                                                             \
        if (count != 2u)                                                          \
        {                                                                         \
            return Arity(count, 2u);                                              \
        }                                                                         \
        int32_t* handle = nullptr;                                                \
        float* value = nullptr;                                                   \
        if (!IntArg(args[0], &handle) || !Vec2Arg(args[1], &value))               \
        {                                                                         \
            return DISTIMGUI_CALL_KIND_MISMATCH;                                  \
        }                                                                         \
        VisNodeSys::NodeArea* area = AreaFromHandle(*handle);                     \
        if (area == nullptr)                                                      \
        {                                                                         \
            return DISTIMGUI_CALL_UNKNOWN_FUNCTION;                               \
        }                                                                         \
        area->Method(ImVec2(value[0], value[1]));                                 \
        return DISTIMGUI_CALL_OK;                                                 \
    }

AREA_VEC2_SETTER(AdaptSetAreaPosition, SetPosition)
AREA_VEC2_SETTER(AdaptSetAreaSize, SetSize)

int32_t AdaptSetAreaZoom(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    if (count != 2u)
    {
        return Arity(count, 2u);
    }
    int32_t* handle = nullptr;
    float* value = nullptr;
    if (!IntArg(args[0], &handle) || !FloatArg(args[1], &value))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    VisNodeSys::NodeArea* area = AreaFromHandle(*handle);
    if (area == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    area->SetZoomFactor(*value);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptGetAreaZoom(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    if (count != 2u)
    {
        return Arity(count, 2u);
    }
    int32_t* handle = nullptr;
    float* value = nullptr;
    if (!IntArg(args[0], &handle) || !FloatArg(args[1], &value))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    VisNodeSys::NodeArea* area = AreaFromHandle(*handle);
    if (area == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    *value = area->GetZoomFactor();
    return DISTIMGUI_CALL_OK;
}

#define AREA_BOOL_ACTION(AdapterName, Method)                                 \
    int32_t AdapterName(distimgui_arg* args, uint32_t count, int32_t* result) \
    {                                                                         \
        int32_t* handle = nullptr;                                            \
        if (count != 1u)                                                      \
        {                                                                     \
            return Arity(count, 1u);                                          \
        }                                                                     \
        if (!IntArg(args[0], &handle))                                        \
        {                                                                     \
            return DISTIMGUI_CALL_KIND_MISMATCH;                              \
        }                                                                     \
        VisNodeSys::NodeArea* area = AreaFromHandle(*handle);                 \
        if (area == nullptr)                                                  \
        {                                                                     \
            return DISTIMGUI_CALL_UNKNOWN_FUNCTION;                           \
        }                                                                     \
        const bool ok = area->Method();                                       \
        if (result != nullptr)                                                \
        {                                                                     \
            *result = ok ? 1 : 0;                                             \
        }                                                                     \
        return DISTIMGUI_CALL_OK;                                             \
    }

AREA_BOOL_ACTION(AdaptCenterView, CenterViewOnAllElements)

#define AREA_VOID_ACTION(AdapterName, Method)                                     \
    int32_t AdapterName(distimgui_arg* args, uint32_t count, int32_t* /*result*/) \
    {                                                                             \
        int32_t* handle = nullptr;                                                \
        if (count != 1u)                                                          \
        {                                                                         \
            return Arity(count, 1u);                                              \
        }                                                                         \
        if (!IntArg(args[0], &handle))                                            \
        {                                                                         \
            return DISTIMGUI_CALL_KIND_MISMATCH;                                  \
        }                                                                         \
        VisNodeSys::NodeArea* area = AreaFromHandle(*handle);                     \
        if (area == nullptr)                                                      \
        {                                                                         \
            return DISTIMGUI_CALL_UNKNOWN_FUNCTION;                               \
        }                                                                         \
        area->Method();                                                           \
        return DISTIMGUI_CALL_OK;                                                 \
    }

AREA_VOID_ACTION(AdaptClearArea, Clear)
AREA_VOID_ACTION(AdaptUnselectAll, UnSelectAll)

int32_t AdaptGetAreaJson(distimgui_arg* args, uint32_t count, int32_t* result)
{
    if (count != 2u)
    {
        return Arity(count, 2u);
    }
    int32_t* handle = nullptr;
    char* buffer = nullptr;
    if (!IntArg(args[0], &handle) || !BufArg(args[1], &buffer))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    (void)buffer;
    VisNodeSys::NodeArea* area = AreaFromHandle(*handle);
    if (area == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    WriteString(area->ToJson(), &args[1], result);
    return DISTIMGUI_CALL_OK;
}

#define AREA_TEXT_ACTION(AdapterName, Method)                                 \
    int32_t AdapterName(distimgui_arg* args, uint32_t count, int32_t* result) \
    {                                                                         \
        if (count != 2u)                                                      \
        {                                                                     \
            return Arity(count, 2u);                                          \
        }                                                                     \
        int32_t* handle = nullptr;                                            \
        const char* text = nullptr;                                           \
        if (!IntArg(args[0], &handle) || !StrArg(args[1], &text))             \
        {                                                                     \
            return DISTIMGUI_CALL_KIND_MISMATCH;                              \
        }                                                                     \
        VisNodeSys::NodeArea* area = AreaFromHandle(*handle);                 \
        if (area == nullptr)                                                  \
        {                                                                     \
            return DISTIMGUI_CALL_UNKNOWN_FUNCTION;                           \
        }                                                                     \
        const bool ok = area->Method(std::string(text));                      \
        if (result != nullptr)                                                \
        {                                                                     \
            *result = ok ? 1 : 0;                                             \
        }                                                                     \
        return DISTIMGUI_CALL_OK;                                             \
    }

AREA_TEXT_ACTION(AdaptLoadAreaJson, LoadFromJson)
AREA_TEXT_ACTION(AdaptSaveAreaToFile, SaveToFile)
AREA_TEXT_ACTION(AdaptLoadAreaFromFile, LoadFromFile)

int32_t AdaptGetNodeCount(distimgui_arg* args, uint32_t count, int32_t* result)
{
    int32_t* handle = nullptr;
    if (count != 1u)
    {
        return Arity(count, 1u);
    }
    if (!IntArg(args[0], &handle))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    VisNodeSys::NodeArea* area = AreaFromHandle(*handle);
    if (area == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    if (result != nullptr)
    {
        *result = static_cast<int32_t>(area->GetNodeCount());
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptGetConnectionCount(distimgui_arg* args, uint32_t count, int32_t* result)
{
    int32_t* handle = nullptr;
    if (count != 1u)
    {
        return Arity(count, 1u);
    }
    if (!IntArg(args[0], &handle))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    VisNodeSys::NodeArea* area = AreaFromHandle(*handle);
    if (area == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    if (result != nullptr)
    {
        *result = static_cast<int32_t>(area->GetConnectionCount());
    }
    return DISTIMGUI_CALL_OK;
}

/* ------------------------------------------------------------------ node adapters */

int32_t AdaptCreateNode(distimgui_arg* args, uint32_t count, int32_t* result)
{
    if (count != 4u)
    {
        return Arity(count, 4u);
    }
    int32_t* area_handle = nullptr;
    const char* name = nullptr;
    float* x = nullptr;
    float* y = nullptr;
    if (!IntArg(args[0], &area_handle) || !StrArg(args[1], &name) || !FloatArg(args[2], &x) || !FloatArg(args[3], &y))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    VisNodeSys::NodeArea* area = AreaFromHandle(*area_handle);
    if (area == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    VisNodeSys::Node* node = new VisNodeSys::Node();
    node->SetName(name);
    node->SetPosition(ImVec2(*x, *y));
    if (!area->AddNode(node))
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    if (result != nullptr)
    {
        *result = HandleForNode(node, *area_handle);
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptDeleteNode(distimgui_arg* args, uint32_t count, int32_t* result)
{
    int32_t* handle = nullptr;
    if (count != 1u)
    {
        return Arity(count, 1u);
    }
    if (!IntArg(args[0], &handle))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    if (g_state == nullptr || *handle < 1 || static_cast<std::size_t>(*handle) > g_state->nodes.size())
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    const NodeRef ref = g_state->nodes[static_cast<std::size_t>(*handle - 1)];
    VisNodeSys::NodeArea* area = AreaFromHandle(ref.area);
    VisNodeSys::Node* node = area != nullptr ? area->GetNodeByID(ref.id) : nullptr;
    bool ok = false;
    if (area != nullptr && node != nullptr)
    {
        ok = area->Delete(node);
    }
    if (result != nullptr)
    {
        *result = ok ? 1 : 0;
    }
    return DISTIMGUI_CALL_OK;
}

#define NODE_STR_SETTER(AdapterName, Method)                                      \
    int32_t AdapterName(distimgui_arg* args, uint32_t count, int32_t* /*result*/) \
    {                                                                             \
        if (count != 2u)                                                          \
        {                                                                         \
            return Arity(count, 2u);                                              \
        }                                                                         \
        int32_t* handle = nullptr;                                                \
        const char* text = nullptr;                                               \
        if (!IntArg(args[0], &handle) || !StrArg(args[1], &text))                 \
        {                                                                         \
            return DISTIMGUI_CALL_KIND_MISMATCH;                                  \
        }                                                                         \
        VisNodeSys::Node* node = NodeFromHandle(*handle);                         \
        if (node == nullptr)                                                      \
        {                                                                         \
            return DISTIMGUI_CALL_UNKNOWN_FUNCTION;                               \
        }                                                                         \
        node->Method(text);                                                       \
        return DISTIMGUI_CALL_OK;                                                 \
    }

NODE_STR_SETTER(AdaptSetNodeName, SetName)

int32_t AdaptGetNodeName(distimgui_arg* args, uint32_t count, int32_t* result)
{
    if (count != 2u)
    {
        return Arity(count, 2u);
    }
    int32_t* handle = nullptr;
    char* buffer = nullptr;
    if (!IntArg(args[0], &handle) || !BufArg(args[1], &buffer))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    (void)buffer;
    VisNodeSys::Node* node = NodeFromHandle(*handle);
    if (node == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    WriteString(node->GetName(), &args[1], result);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptSetNodePosition(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    if (count != 3u)
    {
        return Arity(count, 3u);
    }
    int32_t* handle = nullptr;
    float* x = nullptr;
    float* y = nullptr;
    if (!IntArg(args[0], &handle) || !FloatArg(args[1], &x) || !FloatArg(args[2], &y))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    VisNodeSys::Node* node = NodeFromHandle(*handle);
    if (node == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    node->SetPosition(ImVec2(*x, *y));
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptGetNodePosition(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    if (count != 3u)
    {
        return Arity(count, 3u);
    }
    int32_t* handle = nullptr;
    float* x = nullptr;
    float* y = nullptr;
    if (!IntArg(args[0], &handle) || !FloatArg(args[1], &x) || !FloatArg(args[2], &y))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    VisNodeSys::Node* node = NodeFromHandle(*handle);
    if (node == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    const ImVec2 position = node->GetPosition();
    *x = position.x;
    *y = position.y;
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptSetNodeStyle(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    if (count != 2u)
    {
        return Arity(count, 2u);
    }
    int32_t* handle = nullptr;
    int32_t* style = nullptr;
    if (!IntArg(args[0], &handle) || !IntArg(args[1], &style))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    VisNodeSys::Node* node = NodeFromHandle(*handle);
    if (node == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    node->SetStyle(*style == 1 ? VisNodeSys::NODE_STYLE::CIRCLE : VisNodeSys::NODE_STYLE::DEFAULT);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptAddSocket(distimgui_arg* args, uint32_t count, int32_t* result)
{
    if (count != 4u)
    {
        return Arity(count, 4u);
    }
    int32_t* handle = nullptr;
    const char* name = nullptr;
    const char* type = nullptr;
    int32_t* is_output = nullptr;
    if (!IntArg(args[0], &handle) || !StrArg(args[1], &name) || !StrArg(args[2], &type) || !IntArg(args[3], &is_output))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    VisNodeSys::Node* node = NodeFromHandle(*handle);
    if (node == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    const VisNodeSys::NodeSocket::SocketFlow flow =
        *is_output != 0 ? VisNodeSys::NodeSocket::SocketFlow::Output : VisNodeSys::NodeSocket::SocketFlow::Input;
    VisNodeSys::NodeSocket* socket = new VisNodeSys::NodeSocket(node, type, name, flow);
    if (!node->AddSocket(socket))
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    if (result != nullptr)
    {
        *result =
            static_cast<int32_t>(flow == VisNodeSys::NodeSocket::SocketFlow::Input ? node->GetInputSocketCount() : node->GetOutputSocketCount()) - 1;
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptGetSocketCount(distimgui_arg* args, uint32_t count, int32_t* result, bool output)
{
    int32_t* handle = nullptr;
    if (count != 1u)
    {
        return Arity(count, 1u);
    }
    if (!IntArg(args[0], &handle))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    VisNodeSys::Node* node = NodeFromHandle(*handle);
    if (node == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    if (result != nullptr)
    {
        *result = static_cast<int32_t>(output ? node->GetOutputSocketCount() : node->GetInputSocketCount());
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptGetInputSocketCount(distimgui_arg* args, uint32_t count, int32_t* result)
{
    return AdaptGetSocketCount(args, count, result, false);
}

int32_t AdaptGetOutputSocketCount(distimgui_arg* args, uint32_t count, int32_t* result)
{
    return AdaptGetSocketCount(args, count, result, true);
}

int32_t AdaptConnectLike(distimgui_arg* args, uint32_t count, int32_t* result, bool connect)
{
    if (count != 5u)
    {
        return Arity(count, 5u);
    }
    int32_t* area_handle = nullptr;
    int32_t* out_node = nullptr;
    int32_t* out_socket = nullptr;
    int32_t* in_node = nullptr;
    int32_t* in_socket = nullptr;
    if (!IntArg(args[0], &area_handle) || !IntArg(args[1], &out_node) || !IntArg(args[2], &out_socket) || !IntArg(args[3], &in_node) ||
        !IntArg(args[4], &in_socket))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    VisNodeSys::NodeArea* area = AreaFromHandle(*area_handle);
    VisNodeSys::Node* out = NodeFromHandle(*out_node);
    VisNodeSys::Node* in = NodeFromHandle(*in_node);
    if (area == nullptr || out == nullptr || in == nullptr || *out_socket < 0 || *in_socket < 0)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    const bool ok = connect ? area->TryToConnect(out, static_cast<std::size_t>(*out_socket), in, static_cast<std::size_t>(*in_socket))
                            : area->TryToDisconnect(out, static_cast<std::size_t>(*out_socket), in, static_cast<std::size_t>(*in_socket));
    if (result != nullptr)
    {
        *result = ok ? 1 : 0;
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptConnect(distimgui_arg* args, uint32_t count, int32_t* result)
{
    return AdaptConnectLike(args, count, result, true);
}

int32_t AdaptDisconnect(distimgui_arg* args, uint32_t count, int32_t* result)
{
    return AdaptConnectLike(args, count, result, false);
}

int32_t AdaptIsConnectedNodes(distimgui_arg* args, uint32_t count, int32_t* result)
{
    if (count != 3u)
    {
        return Arity(count, 3u);
    }
    int32_t* area_handle = nullptr;
    int32_t* first = nullptr;
    int32_t* second = nullptr;
    if (!IntArg(args[0], &area_handle) || !IntArg(args[1], &first) || !IntArg(args[2], &second))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    VisNodeSys::NodeArea* area = AreaFromHandle(*area_handle);
    VisNodeSys::Node* a = NodeFromHandle(*first);
    VisNodeSys::Node* b = NodeFromHandle(*second);
    if (area == nullptr || a == nullptr || b == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    if (result != nullptr)
    {
        *result = area->IsConnected(a, b) ? 1 : 0;
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptGetVersion(distimgui_arg* args, uint32_t count, int32_t* result)
{
    char* buffer = nullptr;
    if (count != 1u)
    {
        return Arity(count, 1u);
    }
    if (!BufArg(args[0], &buffer))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    (void)buffer;
    WriteString(NODE_SYSTEM.GetVersion(), &args[0], result);
    return DISTIMGUI_CALL_OK;
}

/* ------------------------------------------------------------------ tunnel table */

const uint32_t kNone[] = {DISTIMGUI_ARG_INT};
const uint32_t kIntInt[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT};
const uint32_t kIntFloat[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_FLOAT};
const uint32_t kIntVec2[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_VEC2};
const uint32_t kIntStr[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_STR};
const uint32_t kIntBuf[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_BUF};
const uint32_t kBuf[] = {DISTIMGUI_ARG_BUF};
const uint32_t kIntFloatFloat[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_FLOAT, DISTIMGUI_ARG_FLOAT};
const uint32_t kIntStrFloatFloat[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_STR, DISTIMGUI_ARG_FLOAT, DISTIMGUI_ARG_FLOAT};
const uint32_t kIntStrStrInt[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_STR, DISTIMGUI_ARG_STR, DISTIMGUI_ARG_INT};
const uint32_t kConnect[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT};
const uint32_t kIntIntInt[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT};

const distimgui_tunnel_entry kEntries[] = {
    {"CreateArea", 0u, 0u, 1u, nullptr, &AdaptCreateArea},
    {"DestroyArea", 1u, 1u, 0u, kNone, &AdaptDestroyArea},
    {"ShowArea", 1u, 1u, 1u, kNone, &AdaptShowArea},
    {"SetAreaName", 2u, 2u, 0u, kIntStr, &AdaptSetAreaName},
    {"GetAreaName", 2u, 2u, 1u, kIntBuf, &AdaptGetAreaName},
    {"SetAreaFillingWindow", 2u, 2u, 0u, kIntInt, &AdaptSetAreaFillingWindow},
    {"SetAreaPosition", 2u, 2u, 0u, kIntVec2, &AdaptSetAreaPosition},
    {"SetAreaSize", 2u, 2u, 0u, kIntVec2, &AdaptSetAreaSize},
    {"SetAreaZoom", 2u, 2u, 0u, kIntFloat, &AdaptSetAreaZoom},
    {"GetAreaZoom", 2u, 2u, 0u, kIntFloat, &AdaptGetAreaZoom},
    {"CenterViewOnAllElements", 1u, 1u, 1u, kNone, &AdaptCenterView},
    {"ClearArea", 1u, 1u, 0u, kNone, &AdaptClearArea},
    {"UnselectAll", 1u, 1u, 0u, kNone, &AdaptUnselectAll},
    {"GetAreaJson", 2u, 2u, 1u, kIntBuf, &AdaptGetAreaJson},
    {"LoadAreaJson", 2u, 2u, 1u, kIntStr, &AdaptLoadAreaJson},
    {"SaveAreaToFile", 2u, 2u, 1u, kIntStr, &AdaptSaveAreaToFile},
    {"LoadAreaFromFile", 2u, 2u, 1u, kIntStr, &AdaptLoadAreaFromFile},
    {"GetNodeCount", 1u, 1u, 1u, kNone, &AdaptGetNodeCount},
    {"GetConnectionCount", 1u, 1u, 1u, kNone, &AdaptGetConnectionCount},
    {"CreateNode", 4u, 4u, 1u, kIntStrFloatFloat, &AdaptCreateNode},
    {"DeleteNode", 1u, 1u, 1u, kNone, &AdaptDeleteNode},
    {"SetNodeName", 2u, 2u, 0u, kIntStr, &AdaptSetNodeName},
    {"GetNodeName", 2u, 2u, 1u, kIntBuf, &AdaptGetNodeName},
    {"SetNodePosition", 3u, 3u, 0u, kIntFloatFloat, &AdaptSetNodePosition},
    {"GetNodePosition", 3u, 3u, 0u, kIntFloatFloat, &AdaptGetNodePosition},
    {"SetNodeStyle", 2u, 2u, 0u, kIntInt, &AdaptSetNodeStyle},
    {"AddSocket", 4u, 4u, 1u, kIntStrStrInt, &AdaptAddSocket},
    {"GetInputSocketCount", 1u, 1u, 1u, kNone, &AdaptGetInputSocketCount},
    {"GetOutputSocketCount", 1u, 1u, 1u, kNone, &AdaptGetOutputSocketCount},
    {"Connect", 5u, 5u, 1u, kConnect, &AdaptConnect},
    {"Disconnect", 5u, 5u, 1u, kConnect, &AdaptDisconnect},
    {"IsConnectedNodes", 3u, 3u, 1u, kIntIntInt, &AdaptIsConnectedNodes},
    {"GetVersion", 1u, 1u, 1u, kBuf, &AdaptGetVersion},
};

/* ------------------------------------------------------------------ plugin lifecycle */

const char* CompilerName()
{
#if defined(__clang__)
    return "clang " __clang_version__;
#elif defined(__GNUC__)
    return "gcc " __VERSION__;
#else
    return "unknown";
#endif
}

int32_t PluginInit(const distimgui_host_services* host, void** out_state, const char** out_reason)
{
    if (out_state != nullptr)
    {
        *out_state = nullptr;
    }
    if (host == nullptr || out_state == nullptr)
    {
        if (out_reason != nullptr)
        {
            *out_reason = "host services are missing";
        }
        return DISTIMGUI_PLUGIN_ERROR;
    }
    const distimgui_ui_tunnel* ui = host->ui;
    if (host->version < 5u || host->struct_size < sizeof(distimgui_host_services) || ui == nullptr || ui->struct_size < sizeof(distimgui_ui_tunnel) ||
        ui->version < DISTIMGUI_UI_TUNNEL_VERSION || ui->get_frame_state == nullptr || ui->set_want_capture_mouse == nullptr ||
        ui->begin_window == nullptr || ui->end_window == nullptr || ui->begin_child == nullptr || ui->end_child == nullptr ||
        ui->input_text == nullptr || ui->menu_item == nullptr || ui->begin_menu == nullptr || ui->draw_rect_filled == nullptr ||
        ui->draw_line == nullptr || ui->draw_polyline == nullptr || ui->draw_channels_split == nullptr || ui->draw_channels_merge == nullptr ||
        ui->calc_text_size == nullptr || ui->is_key_down == nullptr || ui->push_clip_rect == nullptr || ui->pop_clip_rect == nullptr ||
        ui->get_style == nullptr || ui->push_font == nullptr || ui->pop_font == nullptr || host->io_get_clipboard == nullptr ||
        host->io_set_clipboard == nullptr)
    {
        if (out_reason != nullptr)
        {
            *out_reason = "host services version 5 with UI tunnel version 2 are required";
        }
        return DISTIMGUI_PLUGIN_UNSUPPORTED;
    }

    PluginState* state = new PluginState();
    state->host = host;
    g_host = host;
    g_state = state;
    ImGuiTunnel_SetHost(host);
    if (host->tunnel_register(host->user, "visualnodesystem", kEntries, static_cast<uint32_t>(sizeof(kEntries) / sizeof(kEntries[0]))) != 0)
    {
        g_state = nullptr;
        g_host = nullptr;
        ImGuiTunnel_SetHost(nullptr);
        delete state;
        if (out_reason != nullptr)
        {
            *out_reason = "tunnel registration failed";
        }
        return DISTIMGUI_PLUGIN_ERROR;
    }
    NODE_SYSTEM.Initialize();
    *out_state = state;
    return DISTIMGUI_PLUGIN_OK;
}

void PluginShutdown(void* state_ptr)
{
    PluginState* state = static_cast<PluginState*>(state_ptr);
    if (state == nullptr)
    {
        return;
    }
    NODE_SYSTEM.Clear();
    state->areas.clear();
    state->nodes.clear();
    delete state;
    g_state = nullptr;
    g_host = nullptr;
    ImGuiTunnel_SetHost(nullptr);
}

const char* PluginManifest()
{
    static const std::string manifest = []()
    {
        distimgui::sdk::Manifest m("visualnodesystem", "VisualNodeSystem isolated node editor", "0.1.0", CompilerName());
        m.services(5, 5)
            .capability("widgets", "true")
            .capability("node_editor", "true")
            .capability("ui_tunnel", "2")
            .requirement("host_services", "5")
            .widget("visualnodesystem", "CreateArea", "", 0, 0, "int", "Creates a node area inside the plugin; returns its handle")
            .widget("visualnodesystem", "DestroyArea", "int", 1, 1, "void", "Destroys a node area")
            .widget("visualnodesystem", "ShowArea", "int", 1, 1, "int", "Updates input and draws the node area in the current host window")
            .widget("visualnodesystem", "SetAreaName", "int,str", 2, 2, "void", "Sets the area name")
            .widget("visualnodesystem", "GetAreaName", "int,buf", 2, 2, "int", "Copies the area name into a caller buffer")
            .widget("visualnodesystem", "SetAreaFillingWindow", "int,int", 2, 2, "void", "Makes the area fill its host window")
            .widget("visualnodesystem", "SetAreaPosition", "int,vec2", 2, 2, "void", "Sets the area position inside the host window")
            .widget("visualnodesystem", "SetAreaSize", "int,vec2", 2, 2, "void", "Sets the area size")
            .widget("visualnodesystem", "SetAreaZoom", "int,float", 2, 2, "void", "Sets the zoom factor")
            .widget("visualnodesystem", "GetAreaZoom", "int,float", 2, 2, "void", "Reads the zoom factor through an in/out pointer")
            .widget("visualnodesystem", "CenterViewOnAllElements", "int", 1, 1, "int", "Centers the view on all elements")
            .widget("visualnodesystem", "ClearArea", "int", 1, 1, "void", "Removes all elements from the area")
            .widget("visualnodesystem", "UnselectAll", "int", 1, 1, "void", "Clears the selection")
            .widget("visualnodesystem", "GetAreaJson", "int,buf", 2, 2, "int", "Serializes the area to JSON text")
            .widget("visualnodesystem", "LoadAreaJson", "int,str", 2, 2, "int", "Loads the area from JSON text")
            .widget("visualnodesystem", "SaveAreaToFile", "int,str", 2, 2, "int", "Saves the area to a file")
            .widget("visualnodesystem", "LoadAreaFromFile", "int,str", 2, 2, "int", "Loads the area from a file")
            .widget("visualnodesystem", "GetNodeCount", "int", 1, 1, "int", "Number of nodes in the area")
            .widget("visualnodesystem", "GetConnectionCount", "int", 1, 1, "int", "Number of connections in the area")
            .widget("visualnodesystem", "CreateNode", "int,str,float,float", 4, 4, "int", "Creates a generic node at (x, y); returns its handle")
            .widget("visualnodesystem", "DeleteNode", "int", 1, 1, "int", "Deletes a node")
            .widget("visualnodesystem", "SetNodeName", "int,str", 2, 2, "void", "Sets the node title")
            .widget("visualnodesystem", "GetNodeName", "int,buf", 2, 2, "int", "Copies the node title into a caller buffer")
            .widget("visualnodesystem", "SetNodePosition", "int,float,float", 3, 3, "void", "Sets the node position")
            .widget("visualnodesystem", "GetNodePosition", "int,float,float", 3, 3, "void", "Reads the node position through in/out pointers")
            .widget("visualnodesystem", "SetNodeStyle", "int,int", 2, 2, "void", "0 = default, 1 = circle")
            .widget("visualnodesystem", "AddSocket", "int,str,str,int", 4, 4, "int", "Adds a socket (name, type, output flag); returns its index")
            .widget("visualnodesystem", "GetInputSocketCount", "int", 1, 1, "int", "Number of input sockets")
            .widget("visualnodesystem", "GetOutputSocketCount", "int", 1, 1, "int", "Number of output sockets")
            .widget("visualnodesystem", "Connect", "int,int,int,int,int", 5, 5, "int", "Connects output socket to input socket")
            .widget("visualnodesystem", "Disconnect", "int,int,int,int,int", 5, 5, "int", "Disconnects sockets")
            .widget("visualnodesystem", "IsConnectedNodes", "int,int,int", 3, 3, "int", "Whether two nodes are connected")
            .widget("visualnodesystem", "GetVersion", "buf", 1, 1, "int", "VisualNodeSystem version string");
        return m.json();
    }();
    return manifest.c_str();
}

const distimgui_plugin_export kExport = {
    sizeof(distimgui_plugin_export),
    DISTIMGUI_PLUGIN_ISOLATION_C_ABI,
    5u,
    5u,
    "visualnodesystem",
    "VisualNodeSystem isolated node editor",
    "0.1.0",
#if defined(__clang__)
    "clang " __clang_version__,
#elif defined(__GNUC__)
    "gcc " __VERSION__,
#else
    "unknown",
#endif
    &PluginInit,
    &PluginShutdown,
    nullptr,
    &PluginManifest,
};
}  // namespace

extern "C" DISTIMGUI_PLUGIN_API const distimgui_plugin_export* distimgui_plugin_export_v1(void)
{
    return &kExport;
}
