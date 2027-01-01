// VisualNodeSystem as an isolated distimgui widget plugin (host services range 5..5, UI tunnel v6).
//
// The unmodified upstream sources (downloaded at configure time from the pinned repository commit)
// are compiled against the host's Dear ImGui headers for types and enums only; every ImGui call
// they make is implemented by imgui_tunnel_shim.cpp and forwarded to the host through
// distimgui_ui_tunnel. No Dear ImGui source is compiled into the plugin.
//
// The tunnel module "visualnodesystem" exposes free functions instead of the library's classes:
// node areas and nodes are integer handles, all objects and memory stay inside the plugin.

#include "imgui.h"
#if defined(DISTVISUALNODESYSTEM_DIRECT)
#include "imgui_internal.h"
#endif

#include "StandardNodes/BoundaryNodes/SocketMirrorNode.h"
#include "VisualNodeFactory.h"
#include "VisualNodeSystem.h"
#include "host/distimgui_host.h"
#include "stb_image.h"
#include "tunnel/distimgui_tunnel.h"

#if defined(DISTVISUALNODESYSTEM_DIRECT)
#define DISTVNS_DIRECT 1
#include "distimgui_visualnodesystem/visualnodesystem.hpp"

#include "host/distimgui_host_services.h"
#else
#include "imgui_tunnel_shim.h"

#include "host/distimgui_plugin.h"
#include "host/distimgui_ui_tunnel.h"
#include "sdk/distimgui_sdk.hpp"
#endif

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace
{
#if !defined(DISTVNS_DIRECT)
const distimgui_host_services* g_host = nullptr;
#endif

struct NodeRef
{
    int32_t area = 0;
    VisNodeSys::FEUUID id;
};

struct NodeEvent
{
    int32_t type = 0;
    int32_t node = 0;
};

struct MenuEntry
{
    std::string label;
    int32_t id = 0;
};

struct AreaSlot
{
    VisNodeSys::NodeArea* area = nullptr;
    std::deque<NodeEvent> events;
    int32_t changes = 0;
    std::vector<MenuEntry> menu;
    int32_t pending_menu_click = 0;
};

struct PluginState
{
#if !defined(DISTVNS_DIRECT)
    const distimgui_host_services* host = nullptr;
#endif
    std::vector<AreaSlot*> areas;  // area handle = index + 1
    std::vector<NodeRef> nodes;    // node handle = index + 1
    std::vector<distimgui_texture_id> textures;
};

PluginState* g_state = nullptr;

AreaSlot* SlotFromHandle(int32_t handle)
{
    if (g_state == nullptr || handle < 1 || static_cast<std::size_t>(handle) > g_state->areas.size())
    {
        return nullptr;
    }
    return g_state->areas[static_cast<std::size_t>(handle - 1)];
}

VisNodeSys::NodeArea* AreaFromHandle(int32_t handle)
{
    AreaSlot* slot = SlotFromHandle(handle);
    return slot != nullptr ? slot->area : nullptr;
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
    const VisNodeSys::FEUUID id = node->GetID();
    for (std::size_t i = 0; i < g_state->nodes.size(); i++)
    {
        if (g_state->nodes[i].area == area_handle && g_state->nodes[i].id == id)
        {
            return static_cast<int32_t>(i + 1);
        }
    }
    NodeRef ref;
    ref.area = area_handle;
    ref.id = id;
    g_state->nodes.push_back(ref);
    return static_cast<int32_t>(g_state->nodes.size());
}

struct IconAccess : public VisNodeSys::SocketMirrorNode
{
    static void Reset()
    {
        LinkIconTextureID = 0;
        BrokenLinkIconTextureID = 0;
        PlusIconTextureID = 0;
        EditIconTextureID = 0;
        TrashBinIconTextureID = 0;
        RenameIconTextureID = 0;
        ChangeAllowedTypesIconTextureID = 0;
        SubAreaIconTextureID = 0;
    }
};

void ResetIconTextures()
{
    IconAccess::Reset();
}

#if defined(DISTVNS_DIRECT)
distimgui_texture_id CreateDirectTexture(const unsigned char* pixels, int width, int height)
{
    if (pixels == nullptr || width <= 0 || height <= 0 || ImGui::GetCurrentContext() == nullptr)
    {
        return 0;
    }
    ImTextureData* tex = IM_NEW(ImTextureData)();
    tex->Create(ImTextureFormat_RGBA32, width, height);
    std::memcpy(tex->GetPixels(), pixels, static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u);
    tex->SetStatus(ImTextureStatus_WantCreate);
    ImGui::RegisterUserTexture(tex);
    return static_cast<distimgui_texture_id>(reinterpret_cast<uintptr_t>(tex));
}
#endif

void SetupTextureLoader(PluginState* state)
{
    (void)state;
    ResetIconTextures();
    NODE_CORE.SetTextureLoader(
        [state](const unsigned char* data, std::size_t size) -> ImTextureID
        {
            if (data == nullptr || size == 0u)
            {
                return 0;
            }
            int width = 0;
            int height = 0;
            int components = 0;
            unsigned char* pixels = stbi_load_from_memory(data, static_cast<int>(size), &width, &height, &components, 4);
            if (pixels == nullptr || width <= 0 || height <= 0)
            {
                if (pixels != nullptr)
                {
                    stbi_image_free(pixels);
                }
                return 0;
            }
            distimgui_texture_desc desc = {};
            desc.struct_size = sizeof(desc);
            desc.width = static_cast<uint32_t>(width);
            desc.height = static_cast<uint32_t>(height);
            desc.format = DISTIMGUI_TEXTURE_RGBA32;
            desc.pixels = pixels;
            desc.pixels_size = static_cast<uint32_t>(width) * static_cast<uint32_t>(height) * 4u;
            (void)desc;
            distimgui_texture_id id = 0;
#if defined(DISTVNS_DIRECT)
            id = CreateDirectTexture(pixels, width, height);
#else
            const int32_t status = state->host->texture_create(state->host->user, &desc, &id);
            if (status != 0)
            {
                id = 0;
            }
#endif
            stbi_image_free(pixels);
            if (id == 0)
            {
                return 0;
            }
            state->textures.push_back(id);
            return static_cast<ImTextureID>(id);
        });
}

#if defined(DISTVNS_DIRECT)
PluginState* EnsureState()
{
    if (g_state == nullptr)
    {
        PluginState* state = new PluginState();
        g_state = state;
        NODE_SYSTEM.Initialize();
        SetupTextureLoader(state);
    }
    return g_state;
}
#endif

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
    const int32_t handle = static_cast<int32_t>(g_state->areas.size()) + 1;
    AreaSlot* slot = new AreaSlot();
    slot->area = area;
    g_state->areas.push_back(slot);
    area->AddNodeEventCallback(
        [slot, handle](VisNodeSys::Node* node, VisNodeSys::NODE_EVENT event)
        {
            NodeEvent record;
            record.type = static_cast<int32_t>(event);
            record.node = node != nullptr ? HandleForNode(node, handle) : 0;
            slot->events.push_back(record);
            slot->changes++;
        });
    if (result != nullptr)
    {
        *result = handle;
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
    AreaSlot* slot = SlotFromHandle(*handle);
    if (slot == nullptr || slot->area == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    g_state->areas[static_cast<std::size_t>(*handle - 1)] = nullptr;
    VisNodeSys::NodeArea* area = slot->area;
    slot->area = nullptr;
    NODE_SYSTEM.DeleteNodeArea(area);
    delete slot;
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
    AreaSlot* slot = SlotFromHandle(*handle);
    if (slot == nullptr || slot->area == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
#if !defined(DISTVNS_DIRECT)
    ImGuiTunnel_BeginFrame();
#endif
    slot->area->Update();
#if !defined(DISTVNS_DIRECT)
    ImGuiTunnel_EndFrame();
#endif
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

int32_t AdaptCenterView(distimgui_arg* args, uint32_t count, int32_t* result)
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
    const bool ok = area->CenterViewOnAllElements();
    if (result != nullptr)
    {
        *result = ok ? 1 : 0;
    }
    return DISTIMGUI_CALL_OK;
}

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
        AreaSlot* slot = SlotFromHandle(*handle);                             \
        if (slot == nullptr || slot->area == nullptr)                         \
        {                                                                     \
            return DISTIMGUI_CALL_UNKNOWN_FUNCTION;                           \
        }                                                                     \
        const bool ok = slot->area->Method(std::string(text));                \
        if (ok)                                                               \
        {                                                                     \
            slot->changes++;                                                  \
        }                                                                     \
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

/* ------------------------------------------------------------------ events, menu, change counter */

int32_t AdaptPollEvent(distimgui_arg* args, uint32_t count, int32_t* result)
{
    if (count != 3u)
    {
        return Arity(count, 3u);
    }
    int32_t* handle = nullptr;
    int32_t* type = nullptr;
    int32_t* node = nullptr;
    if (!IntArg(args[0], &handle) || !IntArg(args[1], &type) || !IntArg(args[2], &node))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    AreaSlot* slot = SlotFromHandle(*handle);
    if (slot == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    if (slot->events.empty())
    {
        if (result != nullptr)
        {
            *result = 0;
        }
        return DISTIMGUI_CALL_OK;
    }
    const NodeEvent event = slot->events.front();
    slot->events.pop_front();
    *type = event.type;
    *node = event.node;
    if (result != nullptr)
    {
        *result = 1;
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptGetEventCount(distimgui_arg* args, uint32_t count, int32_t* result)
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
    AreaSlot* slot = SlotFromHandle(*handle);
    if (slot == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    if (result != nullptr)
    {
        *result = static_cast<int32_t>(slot->events.size());
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptGetChangeCount(distimgui_arg* args, uint32_t count, int32_t* result)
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
    AreaSlot* slot = SlotFromHandle(*handle);
    if (slot == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    if (result != nullptr)
    {
        *result = slot->changes;
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptAddMenuEntry(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    if (count != 3u)
    {
        return Arity(count, 3u);
    }
    int32_t* handle = nullptr;
    const char* label = nullptr;
    int32_t* id = nullptr;
    if (!IntArg(args[0], &handle) || !StrArg(args[1], &label) || !IntArg(args[2], &id))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    AreaSlot* slot = SlotFromHandle(*handle);
    if (slot == nullptr || slot->area == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    MenuEntry entry;
    entry.label = label;
    entry.id = *id;
    slot->menu.push_back(entry);
    if (slot->menu.size() == 1u)
    {
        slot->area->SetMainContextMenuFunction(
            [slot]()
            {
                for (std::size_t i = 0; i < slot->menu.size(); i++)
                {
                    if (ImGui::MenuItem(slot->menu[i].label.c_str()))
                    {
                        slot->pending_menu_click = slot->menu[i].id;
                    }
                }
            });
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptClearMenuEntries(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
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
    AreaSlot* slot = SlotFromHandle(*handle);
    if (slot == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    slot->menu.clear();
    if (slot->area != nullptr)
    {
        slot->area->SetMainContextMenuFunction(nullptr);
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptTakeMenuClick(distimgui_arg* args, uint32_t count, int32_t* result)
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
    AreaSlot* slot = SlotFromHandle(*handle);
    if (slot == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    if (result != nullptr)
    {
        *result = slot->pending_menu_click;
    }
    slot->pending_menu_click = 0;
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
    AreaSlot* slot = SlotFromHandle(*area_handle);
    if (slot == nullptr || slot->area == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    VisNodeSys::Node* node = new VisNodeSys::Node();
    node->SetName(name);
    node->SetPosition(ImVec2(*x, *y));
    if (!slot->area->AddNode(node))
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    slot->changes++;
    if (result != nullptr)
    {
        *result = HandleForNode(node, *area_handle);
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptCreateNodeByType(distimgui_arg* args, uint32_t count, int32_t* result)
{
    if (count != 4u)
    {
        return Arity(count, 4u);
    }
    int32_t* area_handle = nullptr;
    const char* type = nullptr;
    float* x = nullptr;
    float* y = nullptr;
    if (!IntArg(args[0], &area_handle) || !StrArg(args[1], &type) || !FloatArg(args[2], &x) || !FloatArg(args[3], &y))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    AreaSlot* slot = SlotFromHandle(*area_handle);
    if (slot == nullptr || slot->area == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    VisNodeSys::Node* node = NODE_FACTORY.CreateNode(type);
    if (node == nullptr)
    {
        if (result != nullptr)
        {
            *result = 0;
        }
        return DISTIMGUI_CALL_OK;
    }
    node->SetPosition(ImVec2(*x, *y));
    if (!slot->area->AddNode(node))
    {
        if (result != nullptr)
        {
            *result = 0;
        }
        return DISTIMGUI_CALL_OK;
    }
    slot->changes++;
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
    AreaSlot* slot = SlotFromHandle(ref.area);
    VisNodeSys::Node* node = slot != nullptr && slot->area != nullptr ? slot->area->GetNodeByID(ref.id) : nullptr;
    bool ok = false;
    if (slot != nullptr && slot->area != nullptr && node != nullptr)
    {
        ok = slot->area->Delete(node);
        if (ok)
        {
            slot->changes++;
        }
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
    AreaSlot* slot = SlotFromHandle(*area_handle);
    VisNodeSys::Node* out = NodeFromHandle(*out_node);
    VisNodeSys::Node* in = NodeFromHandle(*in_node);
    if (slot == nullptr || slot->area == nullptr || out == nullptr || in == nullptr || *out_socket < 0 || *in_socket < 0)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    const bool ok = connect ? slot->area->TryToConnect(out, static_cast<std::size_t>(*out_socket), in, static_cast<std::size_t>(*in_socket))
                            : slot->area->TryToDisconnect(out, static_cast<std::size_t>(*out_socket), in, static_cast<std::size_t>(*in_socket));
    if (ok)
    {
        slot->changes++;
    }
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
const uint32_t kIntIntInt[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT};
const uint32_t kIntStrInt[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_STR, DISTIMGUI_ARG_INT};
const uint32_t kConnect[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT};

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
    {"PollEvent", 3u, 3u, 1u, kIntIntInt, &AdaptPollEvent},
    {"GetEventCount", 1u, 1u, 1u, kNone, &AdaptGetEventCount},
    {"GetChangeCount", 1u, 1u, 1u, kNone, &AdaptGetChangeCount},
    {"AddMenuEntry", 3u, 3u, 0u, kIntStrInt, &AdaptAddMenuEntry},
    {"ClearMenuEntries", 1u, 1u, 0u, kNone, &AdaptClearMenuEntries},
    {"TakeMenuClick", 1u, 1u, 1u, kNone, &AdaptTakeMenuClick},
    {"CreateNode", 4u, 4u, 1u, kIntStrFloatFloat, &AdaptCreateNode},
    {"CreateNodeByType", 4u, 4u, 1u, kIntStrFloatFloat, &AdaptCreateNodeByType},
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

#if defined(DISTVNS_DIRECT)
#if defined(DISTVISUALNODESYSTEM_SHARED) && defined(_WIN32)
#define DISTIMGUI_PLUGIN_EXPORT __declspec(dllexport)
#elif !defined(_WIN32)
#define DISTIMGUI_PLUGIN_EXPORT __attribute__((visibility("default")))
#else
#define DISTIMGUI_PLUGIN_EXPORT
#endif

extern "C" DISTIMGUI_PLUGIN_EXPORT int distimgui_vns_invoke(const char* function, distimgui_arg* args, std::uint32_t count, std::int32_t* result)
{
    if (function == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    EnsureState();
    for (const distimgui_tunnel_entry& entry : kEntries)
    {
        if (entry.name != nullptr && std::strcmp(entry.name, function) == 0)
        {
            return entry.adapter(args, count, result);
        }
    }
    return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
}
}  // namespace
#else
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
        ui->input_text == nullptr || ui->input_text_result == nullptr || ui->menu_item == nullptr || ui->begin_menu == nullptr ||
        ui->draw_rect_filled == nullptr || ui->draw_line == nullptr || ui->draw_polyline == nullptr || ui->draw_channels_split == nullptr ||
        ui->draw_channels_merge == nullptr || ui->calc_text_size == nullptr || ui->is_key_down == nullptr || ui->push_clip_rect == nullptr ||
        ui->pop_clip_rect == nullptr || ui->get_style == nullptr || ui->push_font_id == nullptr || ui->font_add_from_memory == nullptr ||
        ui->pop_font == nullptr || host->io_get_clipboard == nullptr || host->io_set_clipboard == nullptr || host->texture_create == nullptr ||
        host->texture_destroy == nullptr)
    {
        if (out_reason != nullptr)
        {
            *out_reason = "host services version 5 with UI tunnel version 6 are required";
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
    SetupTextureLoader(state);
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
    for (std::size_t i = 0; i < state->areas.size(); i++)
    {
        delete state->areas[i];
    }
    state->areas.clear();
    state->nodes.clear();
    for (distimgui_texture_id texture : state->textures)
    {
        if (state->host != nullptr && state->host->texture_destroy != nullptr)
        {
            state->host->texture_destroy(state->host->user, texture);
        }
    }
    state->textures.clear();
    ResetIconTextures();
    NODE_CORE.SetTextureLoader(std::function<ImTextureID(const unsigned char*, std::size_t)>());
    if (g_host != nullptr && g_host->ui != nullptr && g_host->ui->input_text_clear != nullptr)
    {
        g_host->ui->input_text_clear(g_host->user);
    }
    delete state;
    g_state = nullptr;
    g_host = nullptr;
    ImGuiTunnel_SetHost(nullptr);
}

const char* PluginManifest()
{
    static const std::string manifest = []()
    {
        distimgui::sdk::Manifest m("visualnodesystem", "VisualNodeSystem isolated node editor", "0.5.0.01", CompilerName());
        m.services(5, 5)
            .capability("widgets", "true")
            .capability("node_editor", "true")
            .capability("ui_tunnel", "6")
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
            .widget("visualnodesystem", "PollEvent", "int,int,int", 3, 3, "int", "Pops the next node event (type, node handle)")
            .widget("visualnodesystem", "GetEventCount", "int", 1, 1, "int", "Queued node events for the area")
            .widget("visualnodesystem", "GetChangeCount", "int", 1, 1, "int", "Monotonic change counter for the area")
            .widget("visualnodesystem", "AddMenuEntry", "int,str,int", 3, 3, "void", "Adds an entry to the main context menu")
            .widget("visualnodesystem", "ClearMenuEntries", "int", 1, 1, "void", "Removes all main context menu entries")
            .widget("visualnodesystem", "TakeMenuClick", "int", 1, 1, "int", "Returns and clears the last clicked menu entry id")
            .widget("visualnodesystem", "CreateNode", "int,str,float,float", 4, 4, "int", "Creates a generic node at (x, y); returns its handle")
            .widget("visualnodesystem", "CreateNodeByType", "int,str,float,float", 4, 4, "int", "Creates a registered node type at (x, y)")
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
    "0.5.0.01",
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
#endif  // DISTVNS_DIRECT

#if defined(DISTVNS_DIRECT)
extern "C" DISTIMGUI_PLUGIN_EXPORT int distimgui_vns_register_tunnel()
{
    EnsureState();
    const distimgui_host_services* host = distimgui_host_services_instance();
    if (host == nullptr || host->tunnel_register == nullptr)
    {
        return 1;
    }
    return host->tunnel_register(host->user, "visualnodesystem", kEntries, static_cast<std::uint32_t>(sizeof(kEntries) / sizeof(kEntries[0]))) == 0
             ? 0
             : 1;
}

namespace VisualNodeSystem
{
int CreateArea()
{
    EnsureState();
    VisNodeSys::NodeArea* area = NODE_SYSTEM.CreateNodeArea();
    if (area == nullptr)
    {
        return 0;
    }
    const int32_t handle = static_cast<int32_t>(g_state->areas.size()) + 1;
    AreaSlot* slot = new AreaSlot();
    slot->area = area;
    g_state->areas.push_back(slot);
    area->AddNodeEventCallback(
        [slot, handle](VisNodeSys::Node* node, VisNodeSys::NODE_EVENT event)
        {
            NodeEvent record;
            record.type = static_cast<int32_t>(event);
            record.node = node != nullptr ? HandleForNode(node, handle) : 0;
            slot->events.push_back(record);
            slot->changes++;
        });
    return handle;
}

void DestroyArea(int area)
{
    AreaSlot* slot = SlotFromHandle(area);
    if (slot == nullptr || slot->area == nullptr)
    {
        return;
    }
    g_state->areas[static_cast<std::size_t>(area - 1)] = nullptr;
    VisNodeSys::NodeArea* node_area = slot->area;
    slot->area = nullptr;
    NODE_SYSTEM.DeleteNodeArea(node_area);
    delete slot;
}

bool ShowArea(int area)
{
    AreaSlot* slot = SlotFromHandle(area);
    if (slot == nullptr || slot->area == nullptr)
    {
        return false;
    }
    slot->area->Update();
    return true;
}

void SetAreaName(int area, const char* name)
{
    if (VisNodeSys::NodeArea* node_area = AreaFromHandle(area))
    {
        node_area->SetName(name != nullptr ? name : "");
    }
}

std::string GetAreaName(int area)
{
    VisNodeSys::NodeArea* node_area = AreaFromHandle(area);
    return node_area != nullptr ? node_area->GetName() : std::string();
}

void SetAreaFillingWindow(int area, bool value)
{
    if (VisNodeSys::NodeArea* node_area = AreaFromHandle(area))
    {
        node_area->SetIsFillingWindow(value);
    }
}

void SetAreaPosition(int area, float x, float y)
{
    if (VisNodeSys::NodeArea* node_area = AreaFromHandle(area))
    {
        node_area->SetPosition(ImVec2(x, y));
    }
}

void SetAreaSize(int area, float width, float height)
{
    if (VisNodeSys::NodeArea* node_area = AreaFromHandle(area))
    {
        node_area->SetSize(ImVec2(width, height));
    }
}

void SetAreaZoom(int area, float zoom)
{
    if (VisNodeSys::NodeArea* node_area = AreaFromHandle(area))
    {
        node_area->SetZoomFactor(zoom);
    }
}

float GetAreaZoom(int area)
{
    VisNodeSys::NodeArea* node_area = AreaFromHandle(area);
    return node_area != nullptr ? node_area->GetZoomFactor() : 0.0f;
}

bool CenterViewOnAllElements(int area)
{
    VisNodeSys::NodeArea* node_area = AreaFromHandle(area);
    return node_area != nullptr && node_area->CenterViewOnAllElements();
}

void ClearArea(int area)
{
    if (VisNodeSys::NodeArea* node_area = AreaFromHandle(area))
    {
        node_area->Clear();
    }
}

void UnselectAll(int area)
{
    if (VisNodeSys::NodeArea* node_area = AreaFromHandle(area))
    {
        node_area->UnSelectAll();
    }
}

std::string GetAreaJson(int area)
{
    VisNodeSys::NodeArea* node_area = AreaFromHandle(area);
    return node_area != nullptr ? node_area->ToJson() : std::string();
}

bool LoadAreaJson(int area, const char* json)
{
    AreaSlot* slot = SlotFromHandle(area);
    if (slot == nullptr || slot->area == nullptr)
    {
        return false;
    }
    const bool ok = slot->area->LoadFromJson(std::string(json != nullptr ? json : ""));
    if (ok)
    {
        slot->changes++;
    }
    return ok;
}

bool SaveAreaToFile(int area, const char* path)
{
    AreaSlot* slot = SlotFromHandle(area);
    if (slot == nullptr || slot->area == nullptr)
    {
        return false;
    }
    const bool ok = slot->area->SaveToFile(std::string(path != nullptr ? path : ""));
    if (ok)
    {
        slot->changes++;
    }
    return ok;
}

bool LoadAreaFromFile(int area, const char* path)
{
    AreaSlot* slot = SlotFromHandle(area);
    if (slot == nullptr || slot->area == nullptr)
    {
        return false;
    }
    const bool ok = slot->area->LoadFromFile(std::string(path != nullptr ? path : ""));
    if (ok)
    {
        slot->changes++;
    }
    return ok;
}

int GetNodeCount(int area)
{
    VisNodeSys::NodeArea* node_area = AreaFromHandle(area);
    return node_area != nullptr ? static_cast<int>(node_area->GetNodeCount()) : 0;
}

int GetConnectionCount(int area)
{
    VisNodeSys::NodeArea* node_area = AreaFromHandle(area);
    return node_area != nullptr ? static_cast<int>(node_area->GetConnectionCount()) : 0;
}

int CreateNode(int area, const char* name, float x, float y)
{
    AreaSlot* slot = SlotFromHandle(area);
    if (slot == nullptr || slot->area == nullptr)
    {
        return 0;
    }
    VisNodeSys::Node* node = new VisNodeSys::Node();
    node->SetName(name != nullptr ? name : "");
    node->SetPosition(ImVec2(x, y));
    if (!slot->area->AddNode(node))
    {
        return 0;
    }
    slot->changes++;
    return HandleForNode(node, area);
}

int CreateNodeByType(int area, const char* type, float x, float y)
{
    AreaSlot* slot = SlotFromHandle(area);
    if (slot == nullptr || slot->area == nullptr)
    {
        return 0;
    }
    VisNodeSys::Node* node = NODE_FACTORY.CreateNode(type != nullptr ? type : "");
    if (node == nullptr)
    {
        return 0;
    }
    node->SetPosition(ImVec2(x, y));
    if (!slot->area->AddNode(node))
    {
        return 0;
    }
    slot->changes++;
    return HandleForNode(node, area);
}

bool DeleteNode(int node)
{
    if (g_state == nullptr || node < 1 || static_cast<std::size_t>(node) > g_state->nodes.size())
    {
        return false;
    }
    const NodeRef ref = g_state->nodes[static_cast<std::size_t>(node - 1)];
    AreaSlot* slot = SlotFromHandle(ref.area);
    VisNodeSys::Node* found = slot != nullptr && slot->area != nullptr ? slot->area->GetNodeByID(ref.id) : nullptr;
    if (slot == nullptr || slot->area == nullptr || found == nullptr)
    {
        return false;
    }
    const bool ok = slot->area->Delete(found);
    if (ok)
    {
        slot->changes++;
    }
    return ok;
}

void SetNodeName(int node, const char* name)
{
    if (VisNodeSys::Node* found = NodeFromHandle(node))
    {
        found->SetName(name != nullptr ? name : "");
    }
}

std::string GetNodeName(int node)
{
    VisNodeSys::Node* found = NodeFromHandle(node);
    return found != nullptr ? found->GetName() : std::string();
}

void SetNodePosition(int node, float x, float y)
{
    if (VisNodeSys::Node* found = NodeFromHandle(node))
    {
        found->SetPosition(ImVec2(x, y));
    }
}

void GetNodePosition(int node, float* x, float* y)
{
    float fx = 0.0f;
    float fy = 0.0f;
    if (VisNodeSys::Node* found = NodeFromHandle(node))
    {
        const ImVec2 position = found->GetPosition();
        fx = position.x;
        fy = position.y;
    }
    if (x != nullptr)
    {
        *x = fx;
    }
    if (y != nullptr)
    {
        *y = fy;
    }
}

void SetNodeStyle(int node, int style)
{
    if (VisNodeSys::Node* found = NodeFromHandle(node))
    {
        found->SetStyle(style == 1 ? VisNodeSys::NODE_STYLE::CIRCLE : VisNodeSys::NODE_STYLE::DEFAULT);
    }
}

int AddSocket(int node, const char* name, const char* type, bool is_output)
{
    VisNodeSys::Node* found = NodeFromHandle(node);
    if (found == nullptr)
    {
        return -1;
    }
    const VisNodeSys::NodeSocket::SocketFlow flow =
        is_output ? VisNodeSys::NodeSocket::SocketFlow::Output : VisNodeSys::NodeSocket::SocketFlow::Input;
    VisNodeSys::NodeSocket* socket = new VisNodeSys::NodeSocket(found, type != nullptr ? type : "", name != nullptr ? name : "", flow);
    if (!found->AddSocket(socket))
    {
        return -1;
    }
    return static_cast<int>(flow == VisNodeSys::NodeSocket::SocketFlow::Input ? found->GetInputSocketCount() : found->GetOutputSocketCount()) - 1;
}

int GetInputSocketCount(int node)
{
    VisNodeSys::Node* found = NodeFromHandle(node);
    return found != nullptr ? static_cast<int>(found->GetInputSocketCount()) : 0;
}

int GetOutputSocketCount(int node)
{
    VisNodeSys::Node* found = NodeFromHandle(node);
    return found != nullptr ? static_cast<int>(found->GetOutputSocketCount()) : 0;
}

static bool ConnectLike(int area, int out_node, int out_socket, int in_node, int in_socket, bool connect)
{
    AreaSlot* slot = SlotFromHandle(area);
    VisNodeSys::Node* out = NodeFromHandle(out_node);
    VisNodeSys::Node* in = NodeFromHandle(in_node);
    if (slot == nullptr || slot->area == nullptr || out == nullptr || in == nullptr || out_socket < 0 || in_socket < 0)
    {
        return false;
    }
    const bool ok = connect ? slot->area->TryToConnect(out, static_cast<std::size_t>(out_socket), in, static_cast<std::size_t>(in_socket))
                            : slot->area->TryToDisconnect(out, static_cast<std::size_t>(out_socket), in, static_cast<std::size_t>(in_socket));
    if (ok)
    {
        slot->changes++;
    }
    return ok;
}

bool Connect(int area, int out_node, int out_socket, int in_node, int in_socket)
{
    return ConnectLike(area, out_node, out_socket, in_node, in_socket, true);
}

bool Disconnect(int area, int out_node, int out_socket, int in_node, int in_socket)
{
    return ConnectLike(area, out_node, out_socket, in_node, in_socket, false);
}

bool IsConnectedNodes(int area, int first_node, int second_node)
{
    VisNodeSys::NodeArea* node_area = AreaFromHandle(area);
    VisNodeSys::Node* a = NodeFromHandle(first_node);
    VisNodeSys::Node* b = NodeFromHandle(second_node);
    return node_area != nullptr && a != nullptr && b != nullptr && node_area->IsConnected(a, b);
}

bool PollEvent(int area, int* type, int* node)
{
    AreaSlot* slot = SlotFromHandle(area);
    if (slot == nullptr || slot->events.empty())
    {
        return false;
    }
    const NodeEvent event = slot->events.front();
    slot->events.pop_front();
    if (type != nullptr)
    {
        *type = event.type;
    }
    if (node != nullptr)
    {
        *node = event.node;
    }
    return true;
}

int GetEventCount(int area)
{
    AreaSlot* slot = SlotFromHandle(area);
    return slot != nullptr ? static_cast<int>(slot->events.size()) : 0;
}

int GetChangeCount(int area)
{
    AreaSlot* slot = SlotFromHandle(area);
    return slot != nullptr ? slot->changes : 0;
}

void AddMenuEntry(int area, const char* label, int id)
{
    AreaSlot* slot = SlotFromHandle(area);
    if (slot == nullptr || slot->area == nullptr)
    {
        return;
    }
    MenuEntry entry;
    entry.label = label != nullptr ? label : "";
    entry.id = id;
    slot->menu.push_back(entry);
    if (slot->menu.size() == 1u)
    {
        slot->area->SetMainContextMenuFunction(
            [slot]()
            {
                for (std::size_t i = 0; i < slot->menu.size(); i++)
                {
                    if (ImGui::MenuItem(slot->menu[i].label.c_str()))
                    {
                        slot->pending_menu_click = slot->menu[i].id;
                    }
                }
            });
    }
}

void ClearMenuEntries(int area)
{
    AreaSlot* slot = SlotFromHandle(area);
    if (slot == nullptr)
    {
        return;
    }
    slot->menu.clear();
    if (slot->area != nullptr)
    {
        slot->area->SetMainContextMenuFunction(nullptr);
    }
}

int TakeMenuClick(int area)
{
    AreaSlot* slot = SlotFromHandle(area);
    if (slot == nullptr)
    {
        return 0;
    }
    const int id = slot->pending_menu_click;
    slot->pending_menu_click = 0;
    return id;
}

std::string GetVersion()
{
    return NODE_SYSTEM.GetVersion();
}
}  // namespace VisualNodeSystem
#endif
