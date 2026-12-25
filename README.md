# DistVisualNodeSystem

[VisualNodeSystem](https://github.com/Azzinoth/VisualNodeSystem) packaged as an **isolated widget
plugin** for [distimgui](../distributed_imgui). The plugin is a separate project: it does not modify
the upstream library and is not part of distimgui.

The upstream sources are **downloaded unmodified at configure time** from a pinned commit
(`7eafdc60cca3904b2e4435a787438cf12ebc34ae`, archive sha256
`6fbb40dc5d37d15a8d1a62e6947e8c3df541749f1bcf8959ba39ed59cb7a5a56`) and are not committed here.
They are compiled against the host's Dear ImGui headers for types and enums only; the plugin
replaces the Dear ImGui API with a tunnel adapter (`src/imgui_tunnel_shim.cpp`) that forwards every
call to the host through `distimgui_ui_tunnel` (host services version 5, UI tunnel version 4). No
Dear ImGui source is compiled into or linked into the plugin.

## How it works

`VisualNodeSystem` draws a node editor with Dear ImGui (child windows, popups, menus, tooltips,
draw lists, fonts and input). An isolated plugin may not link the host's Dear ImGui, so the plugin
extends the tunnel instead of embedding a copy of Dear ImGui:

- upstream `.cpp` files (VisualNodeSystem, NodeArea, boundary nodes, TextInputPopup, jsoncpp) are
  compiled unmodified against the host's Dear ImGui headers;
- `src/imgui_tunnel_shim.cpp` defines the `ImGui::` functions, `ImDrawList` / `ImDrawListSplitter`
  methods, `ImGuiStyle::ScaleAllSizes` and font helpers that the linker asks for and forwards each
  one to the host through the UI tunnel: windows, child windows, popups, menus, tooltips, buttons,
  `InputText` (including the `std::string` overload), `ColorPicker4`, image widgets, text
  formatting, layout and window setup, input queries, style/color/ID stacks, the full
  `ImGuiStyle` snapshot, paths/polylines and draw channels;
- fake `ImGuiContext` / `ImGuiWindow` / `ImGuiIO` / `ImFontAtlas` storage is filled from
  `get_frame_state` at frame start and after every host window transition. Host windows are mapped
  by ID to fake `ImGuiWindow` objects so `HoveredWindow`, current window and `MouseDownIn` compare
  correctly;
- fonts: the upstream embedded base64 font is decoded by the unmodified upstream code and handed to
  the shim's `ImFontAtlas::AddFontFromMemoryTTF`, which registers the bytes in the host atlas through
  `font_add_from_memory` (the host copies them) and returns an opaque font id. `PushFont(font, size)`
  / `PopFont()` push that host font at the requested size, so the editor renders with the real
  VisualNodeSystem font;
- icons: `NodeCore::SetTextureLoader` is connected to a plugin loader that decodes the built-in PNG
  icons with vendored `stb_image.h` (`third_party/stb_image.h`) and creates them through the host's
  `texture_create`; the returned host texture handle is used by `Image`/`ImageButton` (the host UI
  tunnel resolves it to the host `ImTextureRef`); the textures are released on shutdown;
- standard execution-flow nodes are compiled in (`VISUAL_NODE_SYSTEM_BUILD_EXECUTION_FLOW_NODES`), so
  `NodeSystem::Initialize()` registers the upstream standard node types in the NodeFactory and the
  default context menu offers them.

The tunnel module `visualnodesystem` exposes free functions instead of classes: `CreateArea`,
`ShowArea`, `SetAreaName`, `SetAreaZoom`, `GetAreaJson`/`LoadAreaJson`, `CreateNode`,
`CreateNodeByType`, `AddSocket`, `Connect`, `Disconnect`, `GetNodeCount`, `GetConnectionCount`,
`PollEvent`/`GetEventCount`/`GetChangeCount`, `AddMenuEntry`/`ClearMenuEntries`/`TakeMenuClick`, ...
Node areas and nodes are integer handles; all objects (`NodeSystem`, `NodeArea`, `Node`,
`NodeSocket`, contexts) and all memory stay inside the plugin.

Node events are queued by the plugin's own `AddNodeEventCallback` and polled by the host
(`PollEvent(area, &type, &node)`, `GetEventCount`, `GetChangeCount`). The main context menu is
data-driven: the host registers entries with `AddMenuEntry(area, label, id)`, the plugin draws them
through the host ImGui tunnel and reports a click via `TakeMenuClick`. No C++ `std::function`
crosses the C ABI.

The same plugin runs in the distimgui **broker process**: the UI tunnel is proxied over IPC
(`UI_CALL`/`UI_REPLY` in the broker shared memory, 8 MiB block, broker protocol v3) so every Dear ImGui call made inside
the broker process is executed on the host's context; clipboard and textures use the broker
INTERACT channel. `tests/broker_area` exercises the whole path. The plugin links its C++ runtime
statically, exports only `distimgui_plugin_export_v1`, and imports no `imgui`/`dist_imgui` library.

## Layout

```
include/distimgui_visualnodesystem/visualnodesystem.hpp   host-side ImGui-like API (header-only)
src/plugin.cpp                                            plugin export and tunnel adapters
src/imgui_tunnel_shim.cpp/.h                              ImGui:: adapter over the host UI tunnel
third_party/stb_image.h                                   vendored single-header PNG decoder (MIT/public domain)
tests/area_smoke/                                         host test: graph, render, zoom, events, font, icons, JSON
tests/broker_area/                                        the same plugin rendered through the broker process
examples/editor_demo/                                     interactive GLFW + OpenGL 3 demo
cmake/VendorVisualNodeSystem.cmake                        pinned download of the upstream sources
tools/check_isolated.py                                   import/dependency check for the plugin binary
```

## Building

Requirements: the same toolchain as distimgui (Windows MinGW-w64 UCRT64 GCC 16+ / Clang 23+, CMake
4.5+, Ninja) and an installed distimgui with host services v5 and **UI tunnel version 4**.

The complete usage guide (host-side API, an example for every function, tunnel notes and broker
calls) is in [`doc/usage.md`](doc/usage.md).

```bash
# in the distimgui checkout
cmake --build build/mingw-debug
cmake --install build/mingw-debug --prefix /path/to/distimgui

# here
cmake -S . -B build -G Ninja -DDistImgui_DIR=/path/to/distimgui/lib/cmake/DistImgui
cmake --build build
ctest --test-dir build --output-on-failure
```

The first configure downloads and verifies the pinned VisualNodeSystem archive into
`build/_vendor/visualnodesystem`. `-DDISTVNS_SOURCE_DIR=<dir>` points at an existing extracted
checkout instead.

The demo is `build/examples/area_demo.exe` (display module `glfw_gl3` by default; pass the plugin
DLL path when it is not in the current directory):

```bash
./build/examples/area_demo.exe ./build/src/libdistimgui_visualnodesystem_plugin.dll
```

## Using it from a host

```cpp
#include "distimgui_visualnodesystem/visualnodesystem.hpp"

// after distimgui_loader_plugin_init() succeeded:
int area = VisualNodeSystem::CreateArea();
VisualNodeSystem::SetAreaFillingWindow(area, true);
int a = VisualNodeSystem::CreateNode(area, "Source", 80.0f, 90.0f);
int b = VisualNodeSystem::CreateNode(area, "Target", 380.0f, 190.0f);
VisualNodeSystem::AddSocket(a, "value", "FLOAT", true);
VisualNodeSystem::AddSocket(b, "input", "FLOAT", false);
VisualNodeSystem::Connect(area, a, 0, b, 0);

// inside a frame, inside an open host window:
VisualNodeSystem::ShowArea(area);

VisualNodeSystem::DestroyArea(area);
```

`ShowArea(area)` calls the upstream `NodeArea::Update()` (input handling plus rendering) in the
current host window; the host may also place its own Dear ImGui widgets around it. The manifest
lists all tunnel widgets and signatures (`distimgui_loader_plugin_manifest`).

## Tests

| Test | What it proves |
|---|---|
| `area_smoke` | the plugin is refused on host services v4 and loads on v5; the VisualNodeSystem font is registered in the host atlas and the 8 built-in icon textures are created through the host; area/node/socket/connection handles work; the area renders into the host draw list through the UI tunnel (hash `7b9432b2`, 160338 vertices); the frame is stable; zoom and new nodes change it; `CreateNodeByType("ArithmeticAddNode")` works; JSON round-trip restores nodes and connections; events are queued and polled; the change counter advances; menu entries register; disconnect/delete destroy handles; shutdown leaves the host running |
| `area_no_host_imports` | the plugin binary depends on no `imgui`, `dist_imgui` or host library |
| `area_broker` | the plugin runs in `distimgui_broker.exe`: calls, node events and UI tunnel traffic go over shared memory; a 3-node graph renders in the broker process (hash `1a55981a`, 160562 vertices) and stays stable; change counter and event write-back work; the host keeps running |

## Updating upstream

Bump `DISTVNS_COMMIT`, `DISTVNS_URL` and `DISTVNS_SHA256` in `cmake/VendorVisualNodeSystem.cmake`
to a new commit, archive hash and source list if files were added. If the new revision calls
additional Dear ImGui functions, add them to `src/imgui_tunnel_shim.cpp` and to
`distimgui_ui_tunnel` in distimgui: the linker (`-Wl,--no-undefined`) reports exactly which symbols
are missing. The host's Dear ImGui headers must match the version the plugin compiles against.

## License

The plugin wrapper is MIT (see `LICENSE`). VisualNodeSystem and its bundled third-party components
(GLM, jsoncpp, stduuid) keep their own MIT/OSS licenses from the upstream repository.
