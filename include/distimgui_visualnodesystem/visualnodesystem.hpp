#pragma once

/**
 * VisualNodeSystem as a distimgui isolated widget plugin.
 *
 * The plugin uses the unmodified sources of https://github.com/Azzinoth/VisualNodeSystem (downloaded
 * at configure time from a pinned commit) and talks to the host only through the C ABI from
 * distimgui and the UI tunnel of host services version 5 (UI tunnel version 4): no Dear ImGui source
 * is compiled into the plugin.
 *
 * This header is the host-side abstraction layer: the library's classes (NodeSystem, NodeArea, Node,
 * NodeSocket, ...) become free functions called through the widget tunnel. Areas and nodes are
 * opaque integer handles; all objects and memory stay inside the plugin.
 *
 *     int area = VisualNodeSystem::CreateArea();
 *     VisualNodeSystem::SetAreaFillingWindow(area, true);
 *     int a = VisualNodeSystem::CreateNode(area, "Source", 80.0f, 80.0f);
 *     int b = VisualNodeSystem::CreateNode(area, "Target", 380.0f, 180.0f);
 *     int out = VisualNodeSystem::AddSocket(a, "value", "FLOAT", true);
 *     int in = VisualNodeSystem::AddSocket(b, "input", "FLOAT", false);
 *     VisualNodeSystem::Connect(area, a, out, b, in);
 *     // in your frame, inside an open host window:
 *     VisualNodeSystem::ShowArea(area);
 */

#include "imgui.h"

#include "sdk/distimgui_client.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace VisualNodeSystem
{
inline const char* Module()
{
    return "visualnodesystem";
}

namespace detail
{
inline std::string ReadString(const char* function, const int* args, int arg_count)
{
    char stack_buffer[1024];
    char* buffer = stack_buffer;
    std::uint32_t capacity = static_cast<std::uint32_t>(sizeof(stack_buffer));
    std::vector<char> heap_buffer;
    for (int attempt = 0; attempt < 2; attempt++)
    {
        std::vector<int> storage(args, args + arg_count);
        distimgui::client::Call call("visualnodesystem", function);
        for (int i = 0; i < arg_count; ++i)
        {
            call.i(&storage[static_cast<std::size_t>(i)]);
        }
        call.buf(buffer, capacity);
        int length = 0;
        if (call.exec(&length) != DISTIMGUI_CALL_OK || length < 0)
        {
            return std::string();
        }
        if (length < static_cast<int>(capacity))
        {
            return std::string(buffer, static_cast<std::size_t>(length));
        }
        heap_buffer.assign(static_cast<std::size_t>(length) + 1u, '\0');
        buffer = heap_buffer.data();
        capacity = static_cast<std::uint32_t>(heap_buffer.size());
    }
    return std::string();
}
}  // namespace detail

/* ------------------------------------------------------------------ node areas */

inline int CreateArea()
{
    distimgui::client::Call call("visualnodesystem", "CreateArea");
    int area = 0;
    return call.exec(&area) == DISTIMGUI_CALL_OK ? area : 0;
}

inline void DestroyArea(int area)
{
    distimgui::client::Call call("visualnodesystem", "DestroyArea");
    call.i(&area);
    call.exec();
}

/** Runs the node area input and draws it in the current host window (like NodeArea::Update). */
inline bool ShowArea(int area)
{
    distimgui::client::Call call("visualnodesystem", "ShowArea");
    call.i(&area);
    int ok = 0;
    return call.exec(&ok) == DISTIMGUI_CALL_OK && ok != 0;
}

inline void SetAreaName(int area, const char* name)
{
    distimgui::client::Call call("visualnodesystem", "SetAreaName");
    call.i(&area).str(name != nullptr ? name : "");
    call.exec();
}

inline std::string GetAreaName(int area)
{
    int args[] = {area};
    return detail::ReadString("GetAreaName", args, 1);
}

inline void SetAreaFillingWindow(int area, bool value)
{
    int flag = value ? 1 : 0;
    distimgui::client::Call call("visualnodesystem", "SetAreaFillingWindow");
    call.i(&area).i(&flag);
    call.exec();
}

inline void SetAreaPosition(int area, float x, float y)
{
    float xy[2] = {x, y};
    distimgui::client::Call call("visualnodesystem", "SetAreaPosition");
    call.i(&area).v2(xy);
    call.exec();
}

inline void SetAreaSize(int area, float width, float height)
{
    float xy[2] = {width, height};
    distimgui::client::Call call("visualnodesystem", "SetAreaSize");
    call.i(&area).v2(xy);
    call.exec();
}

inline void SetAreaZoom(int area, float zoom)
{
    distimgui::client::Call call("visualnodesystem", "SetAreaZoom");
    call.i(&area).f(&zoom);
    call.exec();
}

inline float GetAreaZoom(int area)
{
    float zoom = 0.0f;
    distimgui::client::Call call("visualnodesystem", "GetAreaZoom");
    call.i(&area).f(&zoom);
    call.exec();
    return zoom;
}

inline bool CenterViewOnAllElements(int area)
{
    distimgui::client::Call call("visualnodesystem", "CenterViewOnAllElements");
    call.i(&area);
    int ok = 0;
    return call.exec(&ok) == DISTIMGUI_CALL_OK && ok != 0;
}

inline void ClearArea(int area)
{
    distimgui::client::Call call("visualnodesystem", "ClearArea");
    call.i(&area);
    call.exec();
}

inline void UnselectAll(int area)
{
    distimgui::client::Call call("visualnodesystem", "UnselectAll");
    call.i(&area);
    call.exec();
}

inline std::string GetAreaJson(int area)
{
    int args[] = {area};
    return detail::ReadString("GetAreaJson", args, 1);
}

inline bool LoadAreaJson(int area, const char* json)
{
    distimgui::client::Call call("visualnodesystem", "LoadAreaJson");
    call.i(&area).str(json != nullptr ? json : "");
    int ok = 0;
    return call.exec(&ok) == DISTIMGUI_CALL_OK && ok != 0;
}

inline bool SaveAreaToFile(int area, const char* path)
{
    distimgui::client::Call call("visualnodesystem", "SaveAreaToFile");
    call.i(&area).str(path != nullptr ? path : "");
    int ok = 0;
    return call.exec(&ok) == DISTIMGUI_CALL_OK && ok != 0;
}

inline bool LoadAreaFromFile(int area, const char* path)
{
    distimgui::client::Call call("visualnodesystem", "LoadAreaFromFile");
    call.i(&area).str(path != nullptr ? path : "");
    int ok = 0;
    return call.exec(&ok) == DISTIMGUI_CALL_OK && ok != 0;
}

inline int GetNodeCount(int area)
{
    distimgui::client::Call call("visualnodesystem", "GetNodeCount");
    call.i(&area);
    int count = 0;
    return call.exec(&count) == DISTIMGUI_CALL_OK ? count : 0;
}

inline int GetConnectionCount(int area)
{
    distimgui::client::Call call("visualnodesystem", "GetConnectionCount");
    call.i(&area);
    int count = 0;
    return call.exec(&count) == DISTIMGUI_CALL_OK ? count : 0;
}

/* ------------------------------------------------------------------ nodes */

inline int CreateNode(int area, const char* name, float x, float y)
{
    distimgui::client::Call call("visualnodesystem", "CreateNode");
    call.i(&area).str(name != nullptr ? name : "").f(&x).f(&y);
    int node = 0;
    return call.exec(&node) == DISTIMGUI_CALL_OK ? node : 0;
}

/** Creates a node registered in the upstream NodeFactory (standard execution-flow nodes). Returns 0 when unknown. */
inline int CreateNodeByType(int area, const char* type, float x, float y)
{
    distimgui::client::Call call("visualnodesystem", "CreateNodeByType");
    call.i(&area).str(type != nullptr ? type : "").f(&x).f(&y);
    int node = 0;
    return call.exec(&node) == DISTIMGUI_CALL_OK ? node : 0;
}

inline bool DeleteNode(int node)
{
    distimgui::client::Call call("visualnodesystem", "DeleteNode");
    call.i(&node);
    int ok = 0;
    return call.exec(&ok) == DISTIMGUI_CALL_OK && ok != 0;
}

inline void SetNodeName(int node, const char* name)
{
    distimgui::client::Call call("visualnodesystem", "SetNodeName");
    call.i(&node).str(name != nullptr ? name : "");
    call.exec();
}

inline std::string GetNodeName(int node)
{
    int args[] = {node};
    return detail::ReadString("GetNodeName", args, 1);
}

inline void SetNodePosition(int node, float x, float y)
{
    distimgui::client::Call call("visualnodesystem", "SetNodePosition");
    call.i(&node).f(&x).f(&y);
    call.exec();
}

inline void GetNodePosition(int node, float* x, float* y)
{
    float fx = 0.0f;
    float fy = 0.0f;
    distimgui::client::Call call("visualnodesystem", "GetNodePosition");
    call.i(&node).f(x != nullptr ? x : &fx).f(y != nullptr ? y : &fy);
    call.exec();
}

/** 0 = default node, 1 = circle node (Node::NODE_STYLE). */
inline void SetNodeStyle(int node, int style)
{
    distimgui::client::Call call("visualnodesystem", "SetNodeStyle");
    call.i(&node).i(&style);
    call.exec();
}

/** Adds a socket; returns its index in the input or output list, or -1 on failure. */
inline int AddSocket(int node, const char* name, const char* type, bool is_output)
{
    int flag = is_output ? 1 : 0;
    distimgui::client::Call call("visualnodesystem", "AddSocket");
    call.i(&node).str(name != nullptr ? name : "").str(type != nullptr ? type : "").i(&flag);
    int index = -1;
    return call.exec(&index) == DISTIMGUI_CALL_OK ? index : -1;
}

inline int GetInputSocketCount(int node)
{
    distimgui::client::Call call("visualnodesystem", "GetInputSocketCount");
    call.i(&node);
    int count = 0;
    return call.exec(&count) == DISTIMGUI_CALL_OK ? count : 0;
}

inline int GetOutputSocketCount(int node)
{
    distimgui::client::Call call("visualnodesystem", "GetOutputSocketCount");
    call.i(&node);
    int count = 0;
    return call.exec(&count) == DISTIMGUI_CALL_OK ? count : 0;
}

inline bool Connect(int area, int out_node, int out_socket, int in_node, int in_socket)
{
    distimgui::client::Call call("visualnodesystem", "Connect");
    call.i(&area).i(&out_node).i(&out_socket).i(&in_node).i(&in_socket);
    int ok = 0;
    return call.exec(&ok) == DISTIMGUI_CALL_OK && ok != 0;
}

inline bool Disconnect(int area, int out_node, int out_socket, int in_node, int in_socket)
{
    distimgui::client::Call call("visualnodesystem", "Disconnect");
    call.i(&area).i(&out_node).i(&out_socket).i(&in_node).i(&in_socket);
    int ok = 0;
    return call.exec(&ok) == DISTIMGUI_CALL_OK && ok != 0;
}

inline bool IsConnectedNodes(int area, int first_node, int second_node)
{
    distimgui::client::Call call("visualnodesystem", "IsConnectedNodes");
    call.i(&area).i(&first_node).i(&second_node);
    int ok = 0;
    return call.exec(&ok) == DISTIMGUI_CALL_OK && ok != 0;
}

/* ------------------------------------------------------------------ events, context menu, change counter */

/** Pops the next node event (NODE_EVENT: 0 removed, 1 destroyed, 2/3 before/after connected, 4/5 before/after
 * disconnected) into *type and *node (a node handle, 0 when unknown). Returns true when an event was popped. */
inline bool PollEvent(int area, int* type, int* node)
{
    int fallback = 0;
    int* out_type = type != nullptr ? type : &fallback;
    int* out_node = node != nullptr ? node : &fallback;
    distimgui::client::Call call("visualnodesystem", "PollEvent");
    call.i(&area).i(out_type).i(out_node);
    int popped = 0;
    return call.exec(&popped) == DISTIMGUI_CALL_OK && popped != 0;
}

inline int GetEventCount(int area)
{
    distimgui::client::Call call("visualnodesystem", "GetEventCount");
    call.i(&area);
    int count = 0;
    return call.exec(&count) == DISTIMGUI_CALL_OK ? count : 0;
}

/** Monotonic counter of node events and mutations of the area. */
inline int GetChangeCount(int area)
{
    distimgui::client::Call call("visualnodesystem", "GetChangeCount");
    call.i(&area);
    int count = 0;
    return call.exec(&count) == DISTIMGUI_CALL_OK ? count : 0;
}

/** Adds an entry to the area's main context menu; a click is reported by TakeMenuClick with this id. */
inline void AddMenuEntry(int area, const char* label, int id)
{
    distimgui::client::Call call("visualnodesystem", "AddMenuEntry");
    call.i(&area).str(label != nullptr ? label : "").i(&id);
    call.exec();
}

inline void ClearMenuEntries(int area)
{
    distimgui::client::Call call("visualnodesystem", "ClearMenuEntries");
    call.i(&area);
    call.exec();
}

/** Returns the id of the last clicked main context menu entry and clears it (0 when none). */
inline int TakeMenuClick(int area)
{
    distimgui::client::Call call("visualnodesystem", "TakeMenuClick");
    call.i(&area);
    int id = 0;
    return call.exec(&id) == DISTIMGUI_CALL_OK ? id : 0;
}

inline std::string GetVersion()
{
    return detail::ReadString("GetVersion", nullptr, 0);
}
}  // namespace VisualNodeSystem
