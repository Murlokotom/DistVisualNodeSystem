# Using DistVisualNodeSystem

`DistVisualNodeSystem` packages the widget library as a **distimgui** widget plugin. The host
application can call the free functions declared in
`distimgui_visualnodesystem/visualnodesystem.hpp` (integer handles, plain values and `std::string`s),
or in `STATIC`/`SHARED` include and use the original upstream `VisNodeSys::` classes directly.

The same header and library sources build in three independent modes:

| Mode | CMake target | Library | Header macro |
|---|---|---|---|
| Static | `DistVisualNodeSystem::plugin_static` | `libdistimgui_visualnodesystem_static.a` | `DISTVISUALNODESYSTEM_STATIC` |
| Shared | `DistVisualNodeSystem::plugin_shared` | `libdistimgui_visualnodesystem_shared.dll` | `DISTVISUALNODESYSTEM_SHARED` |
| Isolated | `DistVisualNodeSystem::plugin_iplugin` | `libdistimgui_visualnodesystem_iplugin.dll` | `DISTVISUALNODESYSTEM_IPLUGIN` |

If no mode macro is defined the header defaults to `IPLUGIN` (calls are no-ops/default values when
the plugin is not loaded). `STATIC`/`SHARED` require the linked library; their wrappers call the
linked `VisNodeSys::` classes directly and the host Dear ImGui directly. `IPLUGIN` uses the C ABI,
host services range 5..5 (current host services v7 is append-only compatible) and UI tunnel v6; its
tunnel module is `visualnodesystem`. In `STATIC`/`SHARED` `Initialize()` registers the
`visualnodesystem` tunnel table idempotently for Lua/IPLUGIN-style dispatch; the direct wrappers do
not use it. Upstream documentation:
[Azzinoth/VisualNodeSystem README](https://github.com/Azzinoth/VisualNodeSystem/blob/master/README.md).

In `STATIC`/`SHARED` the unmodified upstream headers and their ThirdParty headers are installed
under `include/VisualNodeSystem/`, and the plugin target propagates the include directories and
`VISUAL_NODE_SYSTEM_BUILD_EXECUTION_FLOW_NODES`. Original API code can include
`"VisualNodeSystem.h"` and use `VisNodeSys::NodeArea`, `VisNodeSys::Node`, `NODE_SYSTEM`, etc.

| Item | Value |
|---|---|
| Public header | `distimgui_visualnodesystem/visualnodesystem.hpp` (C++17, header-only) |
| Upstream headers (STATIC/SHARED) | installed under `include/VisualNodeSystem/` (upstream headers and `ThirdParty/`) |
| Library names | `libdistimgui_visualnodesystem_static.a`, `libdistimgui_visualnodesystem_shared.dll`, `libdistimgui_visualnodesystem_iplugin.dll` |
| Tunnel module name (IPLUGIN) | `visualnodesystem` |
| Host services (IPLUGIN) | services range **5..5** (current host v7 compatible) with UI tunnel version **6** |
| Lifecycle | `Available()`, `Initialize()`, `Shutdown()` in every mode |
| Manifest (IPLUGIN) | module `visualnodesystem`, services 5..5, capability `ui_tunnel=6`, 41 widgets |

## 1. Interface in the host application (distimgui side)

### 1.1 Build and link

The host consumes the installed distimgui and plugin CMake packages:

```cmake
find_package(DistImgui CONFIG REQUIRED)
find_package(DistVisualNodeSystem CONFIG REQUIRED)

add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE
    DistVisualNodeSystem::plugin_static)   # or plugin_shared / plugin_iplugin
```

The plugin target propagates its mode macro and the required distimgui runtime/tool dependencies.
In IPLUGIN mode the application additionally links the isolated-plugin host support
(`DistImgui::dist_imgui_loader`, `DistImgui::dist_imgui_host_services`,
`DistImgui::dist_imgui_widget_tunnel`, `DistImgui::dist_imgui_abi`), which is provided by the
installed package when `IPLUGIN_SUPPORT=ON`.

The public header includes `imgui.h` because the API takes Dear ImGui types and flags.

### 1.2 Initialising the plugin

STATIC and SHARED need no loading and no host services:

```cpp
#include "distimgui_visualnodesystem/visualnodesystem.hpp"

if (!VisualNodeSystem::Available() || !VisualNodeSystem::Initialize()) { /* cannot happen in direct modes */ }

int area = VisualNodeSystem::CreateArea();
int node = VisualNodeSystem::CreateNode(area, "Source", 80.0f, 90.0f);
// each frame, inside an open host window:
VisualNodeSystem::ShowArea(area);
VisualNodeSystem::DestroyArea(area);

VisualNodeSystem::Shutdown();
```

`Available()` returns true in STATIC/SHARED. `Initialize()` registers the `visualnodesystem` tunnel
table idempotently (using the host services instance) and returns true, so Lua/tunnel clients can
still dispatch calls in direct builds. In IPLUGIN, `Available()` checks whether the module is loaded
and `Initialize()` returns `Available()`; the plugin is loaded with the standard distimgui loader
and receives the host services table (declared range 5..5, UI tunnel v6), registering its widget
table under `visualnodesystem`:

```cpp
#include "distimgui_visualnodesystem/visualnodesystem.hpp"

#include "imgui.h"
#include "host/distimgui_host_services.h"
#include "host/distimgui_plugin.h"
#include "loader/distimgui_loader.h"

distimgui_plugin_handle* plugin = distimgui_loader_plugin_open("libdistimgui_visualnodesystem_iplugin.dll");
if (plugin == nullptr) { /* distimgui_loader_error() */ }
const char* reason = nullptr;
if (distimgui_loader_plugin_init(plugin, distimgui_host_services_instance(), &reason) != DISTIMGUI_PLUGIN_OK) {
    /* reason */
}
if (VisualNodeSystem::Available() && VisualNodeSystem::Initialize()) {
    /* use the API */
}
distimgui_loader_plugin_shutdown(plugin);
distimgui_loader_plugin_close(plugin);
```

### 1.3 How the header functions behave

In `STATIC`/`SHARED`, every function in `namespace VisualNodeSystem` calls the linked upstream
`VisNodeSys::` classes directly (areas and nodes are handles to real `NodeArea`/`Node` objects); no
`distimgui_arg` or tunnel invocation is used. In `IPLUGIN`, every function is one widget tunnel
call in the module `visualnodesystem`:

```cpp
inline int GetNodeCount(int area)
{
    distimgui::client::Call call("visualnodesystem", "GetNodeCount");
    call.i(&area);
    int count = 0;
    return call.exec(&count) == DISTIMGUI_CALL_OK ? count : 0;
}
```

- **Handles.** An area handle (`>= 1`) identifies a `NodeArea*` inside the plugin; a node handle
  identifies a `(area, node UUID)` pair. Node handles stay valid as long as the node exists; when
  the user deletes a node inside the editor, the handle becomes invalid (calls return `0`/`false`/
  empty string) instead of dangling. `0` means failure/no object.
- **Strings.** Output strings (`GetAreaName`, `GetNodeName`, `GetAreaJson`, `GetVersion`) are
  copied into a host `std::string`; the helper uses a 1024-byte stack buffer and retries with a heap
  buffer for longer results.
- **Frame rule.** `ShowArea(area)` runs the upstream `NodeArea::Update()` (input handling and
  drawing) and must be called inside a host Dear ImGui frame, inside an open host window. All other
  functions may be called between frames; the host can put its own widgets around `ShowArea`.
- **Errors.** Invalid handles or failed tunnel calls are reported as `0`/`false`/empty string or a
  no-op; the host never sees a C++ exception or a plugin pointer.
- **Threading.** All calls are UI-thread calls, on the same thread as the host Dear ImGui frame.

### 1.4 Calling the plugin through the broker

The header helpers use the in-process tunnel registry. When the plugin runs inside
`distimgui_broker.exe`, call the same module with `distimgui_broker_call()` and `distimgui_arg`
descriptors:

```cpp
#include "host/distimgui_broker.h"

distimgui_broker* broker = distimgui_broker_start(broker_exe, plugin_dll, &caps, &reason);

int32_t area = 0;
distimgui_broker_call(broker, "visualnodesystem", "CreateArea", nullptr, 0, &area);

const char* name = "Source";
float x = 80.0f, y = 90.0f;
distimgui_arg node_args[4] = {};
node_args[0].kind = DISTIMGUI_ARG_INT;   node_args[0].value = &area;
node_args[1].kind = DISTIMGUI_ARG_STR;   node_args[1].value = const_cast<char*>(name);
node_args[2].kind = DISTIMGUI_ARG_FLOAT; node_args[2].value = &x;
node_args[3].kind = DISTIMGUI_ARG_FLOAT; node_args[3].value = &y;
int32_t node = 0;
distimgui_broker_call(broker, "visualnodesystem", "CreateNode", node_args, 4, &node);

// in a host frame: ShowArea(area)
distimgui_arg area_arg[1] = {};
area_arg[0].kind = DISTIMGUI_ARG_INT;
area_arg[0].value = &area;
int32_t shown = 0;
distimgui_broker_call(broker, "visualnodesystem", "ShowArea", area_arg, 1, &shown);

distimgui_broker_call(broker, "visualnodesystem", "DestroyArea", area_arg, 1);
distimgui_broker_stop(broker);
```

For hosts that work without the plugin header, distimgui ships the header-only C++17/20 helper
`sdk/distimgui_broker_client.hpp` (`distimgui::broker::Session`/`Call`), which builds the argument
list and handles statuses without raw `distimgui_arg` arrays:

```cpp
#include "sdk/distimgui_broker_client.hpp"

distimgui::broker::Session session = distimgui::broker::Session::start_widget(broker_exe, plugin_dll, &caps, &reason);
auto create = session.call("visualnodesystem", "CreateArea");
int32_t area = create.exec() == 0 ? create.result() : 0;
float x = 80.0f, y = 90.0f;
auto node = session.call("visualnodesystem", "CreateNode", area, "Source", x, y);
int32_t source = node.exec() == 0 ? node.result() : 0;
auto show = session.call("visualnodesystem", "ShowArea", area);  // inside a host frame
show.exec();
session.call("visualnodesystem", "DestroyArea", area).exec();
```

Broker CALL arguments are limited: `STR` arguments to 127 bytes, and `BUF` output arguments are not
written back by the broker channel, so the string-returning functions (`GetAreaName`,
`GetNodeName`, `GetAreaJson`, `GetVersion`) return empty strings over the raw broker call. Scalar
getters, events, node/connection handles and `ShowArea` work over the broker. See
`tests/broker_area/main.cpp` for a complete broker test.

## 2. How the tunnel is organised (IPLUGIN)

In `STATIC`/`SHARED` modes the header functions call the linked `VisNodeSys::` classes directly;
this section and the tunnel notes describe the `IPLUGIN` path.

- **No Dear ImGui source in the plugin.** The upstream `.cpp` files (VisualNodeSystem, NodeArea,
  boundary nodes, TextInputPopup, jsoncpp, execution-flow nodes) are compiled against the host's
  installed Dear ImGui headers for types and enums only. `src/imgui_tunnel_shim.cpp` defines the
  `ImGui::` functions, `ImDrawList`/`ImDrawListSplitter` methods, `ImGuiStyle::ScaleAllSizes`, font
  helpers and the global `GImGui` context pointer that the linker asks for, forwarding each call to
  `distimgui_host_services::ui` (`distimgui_ui_tunnel`, version 6). The plugin exports only
  `distimgui_plugin_export_v1` and imports no `imgui`/`dist_imgui` library.
- **Fake context from the host frame.** Fake `ImGuiContext`, `ImGuiWindow`, `ImGuiIO`, `ImFontAtlas`
  and `ImDrawList` storage is filled from `get_frame_state` at the start of `ShowArea` and after
  every host window transition (`BeginChild`/`EndChild`, popups, tooltips, menus, combos). Host
  windows are mapped by ID to fake `ImGuiWindow` objects so the upstream comparisons
  (`HoveredWindow`, current window, `MouseDownIn`) work. `get_style` copies the whole host
  `ImGuiStyle`; the node area scales a copy of it with its zoom.
- **Fonts.** The unmodified upstream code decodes its embedded base64 font and calls
  `ImFontAtlas::AddFontFromMemoryTTF`; the shim forwards the bytes to the host
  (`font_add_from_memory`, the host copies them and adds them to its atlas) and remembers the
  returned font id. `PushFont(font, size)` / `PopFont` push that font at the requested size
  (`push_font_id` / `pop_font`), so the editor renders with the real VisualNodeSystem font.
- **Icons.** `NodeCore::SetTextureLoader` is connected to a plugin loader that decodes the eight
  built-in PNG icons with the vendored `stb_image.h` and creates host textures with
  `host->texture_create`. The returned host texture handle is passed to `image`/`image_button` (the
  host resolves it to its `ImTextureRef`); textures are destroyed on shutdown.
- **Widgets and interaction.** Value-based UI tunnel calls are used for `checkbox`, `input_float`,
  `input_int`, `drag_int`, `drag_float_n`, `menu_item` and `color_picker4`; `InputText` uses the
  host-owned buffer (`input_text` / `input_text_result` / `input_text_clear`) so no plugin callback
  or buffer pointer crosses the boundary. Child windows, popups, menus, tooltips, buttons, style
  and ID stacks, input queries, draw primitives, polylines and draw channels are forwarded to the
  host.
- **Broker.** In `distimgui_broker.exe` the broker's own `distimgui_ui_tunnel` table serializes every
  call as `UI_CALL` / `UI_REPLY` over the broker shared memory (8 MiB, broker protocol v3); the host
  executes them on its own ImGui context. Clipboard, input snapshot and textures use the broker
  `INTERACT` channel. `tests/broker_area` renders a graph through the broker. Each UI
  call is one synchronous IPC round trip (about 0.5 s per frame in a debug build).

## 3. API reference

All functions are in `namespace VisualNodeSystem` and declared in
`include/distimgui_visualnodesystem/visualnodesystem.hpp`. The examples assume:

```cpp
int area = VisualNodeSystem::CreateArea();  // >= 1 after plugin init
```

### 3.1 Module and version

#### `const char* Module()`
Returns the tunnel module name `"visualnodesystem"`.

```cpp
const char* module = VisualNodeSystem::Module();  // "visualnodesystem"
```

#### `std::string GetVersion()`
Returns the upstream VisualNodeSystem version string.

```cpp
std::string version = VisualNodeSystem::GetVersion();
std::printf("VisualNodeSystem %s\n", version.c_str());
```

### 3.2 Areas

#### `int CreateArea()`
Creates an empty `NodeArea` inside the plugin and returns its handle (`>= 1`), or `0` on failure.
The plugin attaches an event callback to the area so node events are queued for `PollEvent`.

```cpp
int area = VisualNodeSystem::CreateArea();
if (area == 0)
{
    std::fprintf(stderr, "CreateArea failed\n");
}
```

#### `void DestroyArea(int area)`
Destroys the area, all nodes in it and removes its handles. Invalid handles are ignored.

```cpp
VisualNodeSystem::DestroyArea(area);
area = 0;
```

#### `bool ShowArea(int area)`
Runs the node area input handling and draws it in the current host window (upstream
`NodeArea::Update()`). Call it inside a host frame, inside an open host window; returns `true`
when the area exists.

```cpp
ImGui::Begin("Node editor");
VisualNodeSystem::ShowArea(area);
ImGui::End();
```

#### `void SetAreaName(int area, const char* name)` / `std::string GetAreaName(int area)`
Sets / reads the area name.

```cpp
VisualNodeSystem::SetAreaName(area, "demo graph");
std::string name = VisualNodeSystem::GetAreaName(area);
```

#### `void SetAreaFillingWindow(int area, bool value)`
When `true`, the area fills the remaining content region of the host window (recommended when the
area is the main widget of a window). When `false`, use `SetAreaPosition` and `SetAreaSize`.

```cpp
VisualNodeSystem::SetAreaFillingWindow(area, true);
```

#### `void SetAreaPosition(int area, float x, float y)` / `void SetAreaSize(int area, float width, float height)`
Sets the area position and size inside the host window (used when `SetAreaFillingWindow` is off).
The sizes are in window-local pixels.

```cpp
VisualNodeSystem::SetAreaFillingWindow(area, false);
VisualNodeSystem::SetAreaPosition(area, 20.0f, 60.0f);
VisualNodeSystem::SetAreaSize(area, 800.0f, 500.0f);
```

#### `void SetAreaZoom(int area, float zoom)` / `float GetAreaZoom(int area)`
Sets / reads the zoom factor (1.0 is 100%).

```cpp
VisualNodeSystem::SetAreaZoom(area, 1.25f);
float zoom = VisualNodeSystem::GetAreaZoom(area);
```

#### `bool CenterViewOnAllElements(int area)`
Centers and fits the view on all nodes and elements of the area; returns `true` on success.

```cpp
bool centered = VisualNodeSystem::CenterViewOnAllElements(area);
```

#### `void ClearArea(int area)`
Removes all nodes and connections from the area (the area itself stays alive).

```cpp
VisualNodeSystem::ClearArea(area);
```

#### `void UnselectAll(int area)`
Clears the selection.

```cpp
VisualNodeSystem::UnselectAll(area);
```

#### `std::string GetAreaJson(int area)` / `bool LoadAreaJson(int area, const char* json)`
Serializes the area (nodes, sockets, connections, positions, ...) to the upstream JSON format and
loads it back. `LoadAreaJson` returns `true` on success.

```cpp
std::string json = VisualNodeSystem::GetAreaJson(area);
bool loaded = VisualNodeSystem::LoadAreaJson(area, json.c_str());
```

#### `bool SaveAreaToFile(int area, const char* path)` / `bool LoadAreaFromFile(int area, const char* path)`
Saves / loads the same JSON through a file path on the host's file system (handled inside the
plugin).

```cpp
bool saved = VisualNodeSystem::SaveAreaToFile(area, "graph.json");
bool restored = VisualNodeSystem::LoadAreaFromFile(area, "graph.json");
```

#### `int GetNodeCount(int area)` / `int GetConnectionCount(int area)`
Number of nodes / connections in the area (0 for an invalid handle).

```cpp
int nodes = VisualNodeSystem::GetNodeCount(area);
int connections = VisualNodeSystem::GetConnectionCount(area);
```

### 3.3 Nodes and sockets

#### `int CreateNode(int area, const char* name, float x, float y)`
Creates a generic node at canvas position `(x, y)` with the given title; returns its node handle
(`>= 1`), or `0` on failure.

```cpp
int source = VisualNodeSystem::CreateNode(area, "Source", 80.0f, 90.0f);
int target = VisualNodeSystem::CreateNode(area, "Target", 380.0f, 190.0f);
```

#### `int CreateNodeByType(int area, const char* type, float x, float y)`
Creates a node registered in the upstream `NodeFactory` at `(x, y)`; all upstream standard nodes
(including the execution-flow nodes) are registered at plugin startup. Returns the node handle or
`0` when the type is unknown. Example type: `"ArithmeticAddNode"`.

```cpp
int add = VisualNodeSystem::CreateNodeByType(area, "ArithmeticAddNode", 520.0f, 120.0f);
if (add == 0)
{
    std::fprintf(stderr, "unknown node type\n");
}
```

#### `bool DeleteNode(int node)`
Deletes a node (removing its connections); returns `true` on success. The handle becomes invalid.

```cpp
bool deleted = VisualNodeSystem::DeleteNode(target);
```

#### `void SetNodeName(int node, const char* name)` / `std::string GetNodeName(int node)`
Sets / reads the node title.

```cpp
VisualNodeSystem::SetNodeName(source, "Input");
std::string title = VisualNodeSystem::GetNodeName(source);
```

#### `void SetNodePosition(int node, float x, float y)` / `void GetNodePosition(int node, float* x, float* y)`
Sets / reads the node position on the canvas. Either output pointer of `GetNodePosition` may be
`nullptr`.

```cpp
VisualNodeSystem::SetNodePosition(source, 100.0f, 120.0f);
float px = 0.0f, py = 0.0f;
VisualNodeSystem::GetNodePosition(source, &px, &py);
```

#### `void SetNodeStyle(int node, int style)`
Sets the node visual style: `0` = default rectangular node, `1` = circle node.

```cpp
VisualNodeSystem::SetNodeStyle(source, 1);
```

#### `int AddSocket(int node, const char* name, const char* type, bool is_output)`
Adds an input (`is_output = false`) or output (`true`) socket to the node and returns its index in
that list, or `-1` on failure. `type` is the upstream socket type string (for example `"FLOAT"`,
`"BOOL"`, `"INT"`); sockets of different types do not connect.

```cpp
int out_value = VisualNodeSystem::AddSocket(source, "value", "FLOAT", true);
int in_a = VisualNodeSystem::AddSocket(target, "a", "FLOAT", false);
int in_b = VisualNodeSystem::AddSocket(target, "b", "FLOAT", false);
```

#### `int GetInputSocketCount(int node)` / `int GetOutputSocketCount(int node)`
Number of input / output sockets of a node.

```cpp
int inputs = VisualNodeSystem::GetInputSocketCount(target);
int outputs = VisualNodeSystem::GetOutputSocketCount(source);
```

#### `bool Connect(int area, int out_node, int out_socket, int in_node, int in_socket)`
Connects an output socket to an input socket; returns `true` when the connection was created (type
and validity rules of the upstream library apply).

```cpp
bool connected = VisualNodeSystem::Connect(area, source, out_value, target, in_a);
```

#### `bool Disconnect(int area, int out_node, int out_socket, int in_node, int in_socket)`
Removes a connection; returns `true` on success.

```cpp
bool disconnected = VisualNodeSystem::Disconnect(area, source, out_value, target, in_a);
```

#### `bool IsConnectedNodes(int area, int first_node, int second_node)`
Returns `true` when the two nodes are connected (in either direction).

```cpp
bool linked = VisualNodeSystem::IsConnectedNodes(area, source, target);
```

### 3.4 Events, change counter and context menu

#### `bool PollEvent(int area, int* type, int* node)`
Pops the next queued node event. Returns `true` when an event was popped; `*type` receives the
upstream `NODE_EVENT` value and `*node` the node handle (or `0` when no handle exists / the node
was removed). Either output pointer may be `nullptr`.

| Event `type` | Meaning |
|---|---|
| `0` | node removed from the area |
| `1` | node destroyed |
| `2` | before nodes connected |
| `3` | after nodes connected |
| `4` | before nodes disconnected |
| `5` | after nodes disconnected |

```cpp
int event_type = 0;
int event_node = 0;
while (VisualNodeSystem::PollEvent(area, &event_type, &event_node))
{
    std::printf("event %d on node %d\n", event_type, event_node);
}
```

#### `int GetEventCount(int area)`
Number of events waiting in the area's queue.

```cpp
int pending = VisualNodeSystem::GetEventCount(area);
```

#### `int GetChangeCount(int area)`
Monotonic counter of node events and API mutations of the area (creating/deleting nodes, connecting,
loading JSON, user edits inside the editor, ...). It is never reset; compare against the last seen
value to detect changes.

```cpp
int changes = VisualNodeSystem::GetChangeCount(area);
if (changes != last_changes)
{
    last_changes = changes;
    std::string snapshot = VisualNodeSystem::GetAreaJson(area);
}
```

#### `void AddMenuEntry(int area, const char* label, int id)`
Adds an entry to the area's main context menu (right click on empty canvas). Clicking the entry
later reports `id` through `TakeMenuClick`. Entries are drawn by the plugin through the host
ImGui tunnel.

```cpp
VisualNodeSystem::AddMenuEntry(area, "Add source", 1);
VisualNodeSystem::AddMenuEntry(area, "Reset graph", 2);
```

#### `void ClearMenuEntries(int area)`
Removes all main context menu entries.

```cpp
VisualNodeSystem::ClearMenuEntries(area);
```

#### `int TakeMenuClick(int area)`
Returns the id of the last clicked menu entry and clears it (`0` when none was clicked).

```cpp
const int clicked = VisualNodeSystem::TakeMenuClick(area);
if (clicked == 1)
{
    VisualNodeSystem::CreateNode(area, "Source", 120.0f, 120.0f);
}
else if (clicked == 2)
{
    VisualNodeSystem::ClearArea(area);
}
```

## 4. Complete host example

```cpp
#include "distimgui_visualnodesystem/visualnodesystem.hpp"

#include "imgui.h"
#include "dist/distimgui_renderer_null.h"  // or a display module header
#include "host/distimgui_host.h"
#include "host/distimgui_host_services.h"
#include "host/distimgui_plugin.h"
#include "loader/distimgui_loader.h"
#include "renderer/distimgui_renderer_caps.h"

struct App
{
    distimgui_plugin_handle* plugin = nullptr;
    int area = 0;
    int last_changes = 0;
};

void BuildGraph(int area)
{
    const int source = VisualNodeSystem::CreateNode(area, "Source", 90.0f, 110.0f);
    const int target = VisualNodeSystem::CreateNode(area, "Target", 380.0f, 190.0f);
    VisualNodeSystem::AddSocket(source, "value", "FLOAT", true);
    VisualNodeSystem::AddSocket(target, "input", "FLOAT", false);
    VisualNodeSystem::Connect(area, source, 0, target, 0);
    VisualNodeSystem::AddMenuEntry(area, "Add source node", 1);
}

void HostUi(App& app)
{
    ImGui::SetNextWindowSize(ImVec2(1000.0f, 700.0f), ImGuiCond_FirstUseEver);
    ImGui::Begin("Node editor");

    if (ImGui::Button("Rebuild sample"))
    {
        VisualNodeSystem::ClearArea(app.area);
        BuildGraph(app.area);
    }
    ImGui::SameLine();
    if (ImGui::Button("Center view"))
        VisualNodeSystem::CenterViewOnAllElements(app.area);
    ImGui::SameLine();
    ImGui::Text("nodes: %d, connections: %d", VisualNodeSystem::GetNodeCount(app.area),
                VisualNodeSystem::GetConnectionCount(app.area));

    VisualNodeSystem::ShowArea(app.area);

    // Events raised by the graph (creation/connection edits inside the area).
    int type = 0;
    int node = 0;
    while (VisualNodeSystem::PollEvent(app.area, &type, &node))
    {
        std::printf("node event %d for node %d\n", type, node);
    }
    const int clicked = VisualNodeSystem::TakeMenuClick(app.area);
    if (clicked == 1)
        VisualNodeSystem::CreateNode(app.area, "Source", 140.0f, 140.0f);

    const int changes = VisualNodeSystem::GetChangeCount(app.area);
    if (changes != app.last_changes)
    {
        app.last_changes = changes;
        // The graph changed: serialize or recompute here.
    }
    ImGui::End();
}

int main(int argc, char** argv)
{
    const char* plugin_path = argc > 1 ? argv[1] : "libdistimgui_visualnodesystem_iplugin.dll";

    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui::GetIO().DisplaySize = ImVec2(1280.0f, 800.0f);
    ImGui::GetIO().DeltaTime = 1.0f / 60.0f;
    ImGui::GetIO().Fonts->AddFontDefault();
    distimgui_null_init();

    distimgui_render_caps caps = {};
    distimgui_renderer_caps(&caps);
    distimgui_host_services_set_render_caps(&caps);

    App app;
    app.plugin = distimgui_loader_plugin_open(plugin_path);
    if (app.plugin == nullptr)
        return 1;
    const char* reason = nullptr;
    if (distimgui_loader_plugin_init(app.plugin, distimgui_host_services_instance(), &reason) != DISTIMGUI_PLUGIN_OK)
        return 2;

    app.area = VisualNodeSystem::CreateArea();
    VisualNodeSystem::SetAreaFillingWindow(app.area, true);
    VisualNodeSystem::SetAreaName(app.area, "demo graph");
    BuildGraph(app.area);
    app.last_changes = VisualNodeSystem::GetChangeCount(app.area);

    for (int frame = 0; frame < 3; frame++)
    {
        distimgui_null_new_frame();
        ImGui::NewFrame();
        HostUi(app);
        ImGui::Render();
        distimgui_null_render_draw_data(ImGui::GetDrawData());
        distimgui_host_services_poll();
    }

    VisualNodeSystem::DestroyArea(app.area);
    distimgui_loader_plugin_shutdown(app.plugin);
    distimgui_loader_plugin_close(app.plugin);
    distimgui_null_shutdown();
    ImGui::DestroyContext();
    return 0;
}
```

With a display module use `distimgui_display_run(display, ui_callback, user)`; see
`examples/editor_demo/main.cpp`.

## 5. Limits and notes

- **Generic and standard nodes.** Host-defined custom `Node` subclasses with a virtual `Draw()`
  cannot cross the C ABI. The plugin offers generic nodes (`CreateNode`), all upstream standard
  execution-flow nodes (`CreateNodeByType`), sockets, connections, comments, sub-areas, link nodes,
  JSON serialization, events and data-driven main context menu entries.
- **Broker limits.** In broker mode `draw_text`, `text_unformatted`, window/menu titles and
  `InputText` initial text pass through a 512-byte field (edited text returns up to 4095 bytes);
  `begin_popup_modal` ignores its `p_open` flag; each UI call is a synchronous IPC round trip, so
  broker frames are noticeably slower than in-process frames in debug builds.
- **Fake windows.** The shim keeps up to 16 host windows per frame.
- **Execution flow.** The upstream `ExecuteNodeNetwork` callback runs inside the plugin; the host
  does not execute node logic itself.
- **Headers must match.** The plugin compiles against the host's installed Dear ImGui headers; the
  host and plugin must use the same Dear ImGui version.


## 6. Runner, screenshots and calling without this header

- `distimgui::Runner` (the distimgui SDK header `sdk/distimgui_runner.hpp`) creates the window,
  loads/unloads this plugin DLL (`LoadPlugin`/`UnloadPlugin`), switches visual backends
  (`RequestBackend`) and font rasterizers (`RequestFontDriver`), runs the frame loop
  (`Run` or `BeginFrame`/`EndFrame`) and saves BMP/RGBA screenshots
  (`RequestScreenshot`/`LastScreenshot`).
- Without including this header, the host can call the plugin through the widget tunnel module
  `visualnodesystem` using `distimgui::client::Call` (SDK header `sdk/distimgui_client.hpp`) and
  discover function signatures from the manifest using `distimgui::manifest::Document`
  (`sdk/distimgui_manifest.hpp`).
- In IPLUGIN mode the plugin's upstream `ImGui::` calls are implemented by
  `src/imgui_tunnel_shim.cpp`; it snapshots the host frame state and mirrors layout state read by
  upstream code (for example `ImGuiWindow::DC.IsSameLine`), so direct (STATIC/SHARED) and isolated
  rendering match.
