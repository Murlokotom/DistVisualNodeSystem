#pragma once

/**
 * VisualNodeSystem as a distimgui widget plugin.
 *
 * One public header for the three plugin modes, selected by a compile definition:
 *
 *   - DISTVISUALNODESYSTEM_STATIC: links the static plugin archive into the executable; the plugin
 *     uses the host's Dear ImGui directly (same compiler/CRT/ABI as the host).
 *   - DISTVISUALNODESYSTEM_SHARED: links the plugin DLL import library; the plugin uses the host's
 *     shared Dear ImGui runtime (host must be SINGLE_SHARED or SEPARATED_SHARED).
 *   - DISTVISUALNODESYSTEM_IPLUGIN (also the default when no mode macro is defined): the plugin is
 *     isolated behind the C ABI and the host UI tunnel; calls are no-ops/defaults when the plugin
 *     is not loaded. Works with every host packing mode.
 *
 * The plugin uses the unmodified sources of https://github.com/Azzinoth/VisualNodeSystem.
 * The library's classes stay inside the plugin: areas and nodes are opaque integer handles and
 * all objects and memory stay inside the plugin.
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
 *
 * Available()/Initialize()/Shutdown() are lifecycle hooks: always true/no-ops in STATIC/SHARED;
 * in IPLUGIN they check whether the plugin module is loaded.
 */

#if (defined(DISTVISUALNODESYSTEM_STATIC) && defined(DISTVISUALNODESYSTEM_SHARED)) ||  \
    (defined(DISTVISUALNODESYSTEM_STATIC) && defined(DISTVISUALNODESYSTEM_IPLUGIN)) || \
    (defined(DISTVISUALNODESYSTEM_SHARED) && defined(DISTVISUALNODESYSTEM_IPLUGIN))
#error "define at most one of DISTVISUALNODESYSTEM_STATIC, DISTVISUALNODESYSTEM_SHARED, DISTVISUALNODESYSTEM_IPLUGIN"
#endif
#if defined(DISTVISUALNODESYSTEM_STATIC) || defined(DISTVISUALNODESYSTEM_SHARED)
#define DISTVISUALNODESYSTEM_DIRECT 1
#endif
#if !defined(DISTVISUALNODESYSTEM_DIRECT) && !defined(DISTVISUALNODESYSTEM_IPLUGIN)
#define DISTVISUALNODESYSTEM_IPLUGIN 1
#endif

#include "imgui.h"

#if defined(DISTVISUALNODESYSTEM_DIRECT)
#include "tunnel/distimgui_tunnel.h"
#else
#include "sdk/distimgui_client.hpp"
#endif

#include <cstdint>
#include <string>
#include <vector>

#if defined(DISTVISUALNODESYSTEM_DIRECT)
extern "C" int distimgui_vns_invoke(const char* function, distimgui_arg* args, std::uint32_t count, std::int32_t* result);
#endif

namespace VisualNodeSystem
{
inline const char* Module()
{
    return "visualnodesystem";
}

/** True when the plugin is ready to be called (direct modes) or loaded (IPLUGIN). */
inline bool Available()
{
#if defined(DISTVISUALNODESYSTEM_DIRECT)
    return true;
#else
    distimgui_signature signature = {};
    return distimgui_call_describe("visualnodesystem", "CreateArea", &signature) == DISTIMGUI_CALL_OK;
#endif
}

/** Lifecycle hook: no-op (returns true) in STATIC/SHARED; checks the loaded module in IPLUGIN. */
inline bool Initialize()
{
#if defined(DISTVISUALNODESYSTEM_DIRECT)
    return true;
#else
    return Available();
#endif
}

/** Lifecycle hook: no-op in all modes (the library stays loaded). */
inline void Shutdown() {}

namespace detail
{
class Call
{
public:
#if defined(DISTVISUALNODESYSTEM_DIRECT)
    Call(const char* /*module*/, const char* function)
        : function_(function)
    {
    }
    Call& i(int* value)
    {
        return Push(DISTIMGUI_ARG_INT, value, 0u, 0u);
    }
    Call& f(float* value)
    {
        return Push(DISTIMGUI_ARG_FLOAT, value, 0u, 0u);
    }
    Call& d(double* value)
    {
        return Push(DISTIMGUI_ARG_DOUBLE, value, 0u, 0u);
    }
    Call& b(int* value)
    {
        return Push(DISTIMGUI_ARG_BOOL, value, 0u, 0u);
    }
    Call& str(const char* value)
    {
        return Push(DISTIMGUI_ARG_STR, const_cast<char*>(value), 0u, 0u);
    }
    Call& buf(char* value, std::uint32_t capacity)
    {
        return Push(DISTIMGUI_ARG_BUF, value, 0u, capacity);
    }
    Call& v2(float* value)
    {
        return Push(DISTIMGUI_ARG_VEC2, value, 0u, 0u);
    }
    Call& v4(float* value)
    {
        return Push(DISTIMGUI_ARG_VEC4, value, 0u, 0u);
    }
    Call& floats(float* value, std::uint32_t count)
    {
        return Push(DISTIMGUI_ARG_FLOATS, value, count, 0u);
    }
    Call& doubles(double* value, std::uint32_t count)
    {
        return Push(DISTIMGUI_ARG_DOUBLES, value, count, 0u);
    }
    Call& ints(int* value, std::uint32_t count)
    {
        return Push(DISTIMGUI_ARG_INTS, value, count, 0u);
    }
    Call& ptr(void* value)
    {
        return Push(DISTIMGUI_ARG_PTR, value, 0u, 0u);
    }
    int exec(int* result = nullptr)
    {
        return distimgui_vns_invoke(function_, args_.empty() ? nullptr : args_.data(), static_cast<std::uint32_t>(args_.size()), result);
    }
    const char* error() const
    {
        return "direct plugin call failed";
    }
    static int describe(const char*, const char*, distimgui_signature*)
    {
        return DISTIMGUI_CALL_OK;
    }

private:
    Call& Push(std::uint32_t kind, void* value, std::uint32_t count, std::uint32_t capacity)
    {
        distimgui_arg arg = {};
        arg.kind = kind;
        arg.count = count;
        arg.value = value;
        arg.capacity = capacity;
        args_.push_back(arg);
        return *this;
    }
    const char* function_;
    std::vector<distimgui_arg> args_;
#else
    Call(const char* module, const char* function)
        : call_(module, function)
    {
    }
    Call& i(int* value)
    {
        call_.i(value);
        return *this;
    }
    Call& f(float* value)
    {
        call_.f(value);
        return *this;
    }
    Call& d(double* value)
    {
        call_.d(value);
        return *this;
    }
    Call& b(int* value)
    {
        call_.b(value);
        return *this;
    }
    Call& str(const char* value)
    {
        call_.str(value);
        return *this;
    }
    Call& buf(char* value, std::uint32_t capacity)
    {
        call_.buf(value, capacity);
        return *this;
    }
    Call& v2(float* value)
    {
        call_.v2(value);
        return *this;
    }
    Call& v4(float* value)
    {
        call_.v4(value);
        return *this;
    }
    Call& floats(float* value, std::uint32_t count)
    {
        call_.floats(value, count);
        return *this;
    }
    Call& doubles(double* value, std::uint32_t count)
    {
        call_.doubles(value, count);
        return *this;
    }
    Call& ints(int* value, std::uint32_t count)
    {
        call_.ints(value, count);
        return *this;
    }
    Call& ptr(void* value)
    {
        call_.ptr(value);
        return *this;
    }
    int exec(int* result = nullptr)
    {
        return call_.exec(result);
    }
    const char* error() const
    {
        return call_.error();
    }
    static int describe(const char* module, const char* function, distimgui_signature* out)
    {
        return distimgui::client::Call::describe(module, function, out);
    }

private:
    distimgui::client::Call call_;
#endif
};

inline std::string ReadString(const char* function, const int* args, int arg_count)
{
    char stack_buffer[1024];
    char* buffer = stack_buffer;
    std::uint32_t capacity = static_cast<std::uint32_t>(sizeof(stack_buffer));
    std::vector<char> heap_buffer;
    for (int attempt = 0; attempt < 2; attempt++)
    {
        std::vector<int> storage(args, args + arg_count);
        ::VisualNodeSystem::detail::Call call("visualnodesystem", function);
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
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "CreateArea");
    int area = 0;
    return call.exec(&area) == DISTIMGUI_CALL_OK ? area : 0;
}

inline void DestroyArea(int area)
{
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "DestroyArea");
    call.i(&area);
    call.exec();
}

/** Runs the node area input and draws it in the current host window (like NodeArea::Update). */
inline bool ShowArea(int area)
{
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "ShowArea");
    call.i(&area);
    int ok = 0;
    return call.exec(&ok) == DISTIMGUI_CALL_OK && ok != 0;
}

inline void SetAreaName(int area, const char* name)
{
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "SetAreaName");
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
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "SetAreaFillingWindow");
    call.i(&area).i(&flag);
    call.exec();
}

inline void SetAreaPosition(int area, float x, float y)
{
    float xy[2] = {x, y};
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "SetAreaPosition");
    call.i(&area).v2(xy);
    call.exec();
}

inline void SetAreaSize(int area, float width, float height)
{
    float xy[2] = {width, height};
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "SetAreaSize");
    call.i(&area).v2(xy);
    call.exec();
}

inline void SetAreaZoom(int area, float zoom)
{
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "SetAreaZoom");
    call.i(&area).f(&zoom);
    call.exec();
}

inline float GetAreaZoom(int area)
{
    float zoom = 0.0f;
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "GetAreaZoom");
    call.i(&area).f(&zoom);
    call.exec();
    return zoom;
}

inline bool CenterViewOnAllElements(int area)
{
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "CenterViewOnAllElements");
    call.i(&area);
    int ok = 0;
    return call.exec(&ok) == DISTIMGUI_CALL_OK && ok != 0;
}

inline void ClearArea(int area)
{
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "ClearArea");
    call.i(&area);
    call.exec();
}

inline void UnselectAll(int area)
{
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "UnselectAll");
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
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "LoadAreaJson");
    call.i(&area).str(json != nullptr ? json : "");
    int ok = 0;
    return call.exec(&ok) == DISTIMGUI_CALL_OK && ok != 0;
}

inline bool SaveAreaToFile(int area, const char* path)
{
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "SaveAreaToFile");
    call.i(&area).str(path != nullptr ? path : "");
    int ok = 0;
    return call.exec(&ok) == DISTIMGUI_CALL_OK && ok != 0;
}

inline bool LoadAreaFromFile(int area, const char* path)
{
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "LoadAreaFromFile");
    call.i(&area).str(path != nullptr ? path : "");
    int ok = 0;
    return call.exec(&ok) == DISTIMGUI_CALL_OK && ok != 0;
}

inline int GetNodeCount(int area)
{
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "GetNodeCount");
    call.i(&area);
    int count = 0;
    return call.exec(&count) == DISTIMGUI_CALL_OK ? count : 0;
}

inline int GetConnectionCount(int area)
{
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "GetConnectionCount");
    call.i(&area);
    int count = 0;
    return call.exec(&count) == DISTIMGUI_CALL_OK ? count : 0;
}

/* ------------------------------------------------------------------ nodes */

inline int CreateNode(int area, const char* name, float x, float y)
{
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "CreateNode");
    call.i(&area).str(name != nullptr ? name : "").f(&x).f(&y);
    int node = 0;
    return call.exec(&node) == DISTIMGUI_CALL_OK ? node : 0;
}

/** Creates a node registered in the upstream NodeFactory (standard execution-flow nodes). Returns 0 when unknown. */
inline int CreateNodeByType(int area, const char* type, float x, float y)
{
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "CreateNodeByType");
    call.i(&area).str(type != nullptr ? type : "").f(&x).f(&y);
    int node = 0;
    return call.exec(&node) == DISTIMGUI_CALL_OK ? node : 0;
}

inline bool DeleteNode(int node)
{
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "DeleteNode");
    call.i(&node);
    int ok = 0;
    return call.exec(&ok) == DISTIMGUI_CALL_OK && ok != 0;
}

inline void SetNodeName(int node, const char* name)
{
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "SetNodeName");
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
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "SetNodePosition");
    call.i(&node).f(&x).f(&y);
    call.exec();
}

inline void GetNodePosition(int node, float* x, float* y)
{
    float fx = 0.0f;
    float fy = 0.0f;
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "GetNodePosition");
    call.i(&node).f(x != nullptr ? x : &fx).f(y != nullptr ? y : &fy);
    call.exec();
}

/** 0 = default node, 1 = circle node (Node::NODE_STYLE). */
inline void SetNodeStyle(int node, int style)
{
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "SetNodeStyle");
    call.i(&node).i(&style);
    call.exec();
}

/** Adds a socket; returns its index in the input or output list, or -1 on failure. */
inline int AddSocket(int node, const char* name, const char* type, bool is_output)
{
    int flag = is_output ? 1 : 0;
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "AddSocket");
    call.i(&node).str(name != nullptr ? name : "").str(type != nullptr ? type : "").i(&flag);
    int index = -1;
    return call.exec(&index) == DISTIMGUI_CALL_OK ? index : -1;
}

inline int GetInputSocketCount(int node)
{
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "GetInputSocketCount");
    call.i(&node);
    int count = 0;
    return call.exec(&count) == DISTIMGUI_CALL_OK ? count : 0;
}

inline int GetOutputSocketCount(int node)
{
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "GetOutputSocketCount");
    call.i(&node);
    int count = 0;
    return call.exec(&count) == DISTIMGUI_CALL_OK ? count : 0;
}

inline bool Connect(int area, int out_node, int out_socket, int in_node, int in_socket)
{
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "Connect");
    call.i(&area).i(&out_node).i(&out_socket).i(&in_node).i(&in_socket);
    int ok = 0;
    return call.exec(&ok) == DISTIMGUI_CALL_OK && ok != 0;
}

inline bool Disconnect(int area, int out_node, int out_socket, int in_node, int in_socket)
{
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "Disconnect");
    call.i(&area).i(&out_node).i(&out_socket).i(&in_node).i(&in_socket);
    int ok = 0;
    return call.exec(&ok) == DISTIMGUI_CALL_OK && ok != 0;
}

inline bool IsConnectedNodes(int area, int first_node, int second_node)
{
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "IsConnectedNodes");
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
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "PollEvent");
    call.i(&area).i(out_type).i(out_node);
    int popped = 0;
    return call.exec(&popped) == DISTIMGUI_CALL_OK && popped != 0;
}

inline int GetEventCount(int area)
{
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "GetEventCount");
    call.i(&area);
    int count = 0;
    return call.exec(&count) == DISTIMGUI_CALL_OK ? count : 0;
}

/** Monotonic counter of node events and mutations of the area. */
inline int GetChangeCount(int area)
{
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "GetChangeCount");
    call.i(&area);
    int count = 0;
    return call.exec(&count) == DISTIMGUI_CALL_OK ? count : 0;
}

/** Adds an entry to the area's main context menu; a click is reported by TakeMenuClick with this id. */
inline void AddMenuEntry(int area, const char* label, int id)
{
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "AddMenuEntry");
    call.i(&area).str(label != nullptr ? label : "").i(&id);
    call.exec();
}

inline void ClearMenuEntries(int area)
{
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "ClearMenuEntries");
    call.i(&area);
    call.exec();
}

/** Returns the id of the last clicked main context menu entry and clears it (0 when none). */
inline int TakeMenuClick(int area)
{
    ::VisualNodeSystem::detail::Call call("visualnodesystem", "TakeMenuClick");
    call.i(&area);
    int id = 0;
    return call.exec(&id) == DISTIMGUI_CALL_OK ? id : 0;
}

inline std::string GetVersion()
{
    return detail::ReadString("GetVersion", nullptr, 0);
}
}  // namespace VisualNodeSystem
