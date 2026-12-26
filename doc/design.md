# Design of DistVisualNodeSystem

> **Modes:** this document describes the `IPLUGIN` (isolated DLL + C ABI + UI tunnel) architecture.
> The same repository also builds `STATIC` and `SHARED` modes, where the unmodified upstream code is
> linked to the host runtime and calls the host Dear ImGui directly; one public header selects the
> mode with `*_STATIC`/`*_SHARED`/`*_IPLUGIN` macros. See the repository README and
> `distributed_imgui/doc/16-plugin-isolation.md`.

## Goal

Wrap the unmodified `Azzinoth/VisualNodeSystem` library as a distimgui **isolated plugin**: a
separate project with a C ABI boundary, its own runtime and allocator, no imports from the host, and
an API made of free functions in the `VisualNodeSystem` namespace.

The upstream sources are downloaded at configure time (pinned archive, sha256 verified) and are
never edited. They are compiled against the host's Dear ImGui **headers** for types, enums and
flags only. The plugin's `src/imgui_tunnel_shim.cpp` defines every `ImGui::`, `ImDrawList`,
`ImDrawListSplitter`, `ImGuiStyle` and `ImFontAtlas` symbol the linker requests (the list is exactly
what `-Wl,--no-undefined` asks for) and forwards it to the host through `distimgui_ui_tunnel`, the
UI tunnel of host services version 5. No Dear ImGui source is compiled into or linked into the
plugin, and the plugin's import table has no `imgui` or `dist_imgui` entry.

## UI tunnel extensions

VisualNodeSystem uses more Dear ImGui surface than the text editor, so the UI tunnel was extended
with appended fields and functions (first in version 2, still inside host services version 5):

- frame state: mouse position/delta/wheel/clicked/released/clicked positions, `WantTextInput`,
  current and hovered window IDs, window position and size, in addition to the v1 fields;
- windows and menus: `begin_window`/`end_window`, `begin_popup_modal`, `begin_menu`/`end_menu`,
  `menu_item` (selected in/out), tooltips/popups already present;
- widgets: `separator`, `spacing`, `dummy`, `set_cursor_pos_x`, `set_item_default_focus`,
  `is_item_hovered`, `is_item_focused`, `is_any_item_active`, `get_hovered_id`, `get_id`,
  `set_focus_id`, `set_key_owner`, `color_picker4`, `image`, `image_button`, `input_text` with
  callback, `text_unformatted`;
- fonts/style: `push_font(size)`/`pop_font` (host `ImGui::PushFont(nullptr, size)`), `get_style`
  copying the full host `ImGuiStyle` into the plugin's fake style;
- drawing: `draw_polyline` (for `ImDrawList::_AddPolyline` / `PathStroke` and the connection
  splines), `draw_channels_split`/`set_current`/`merge` (for the node area layered rendering).

Every call runs on the host's own Dear ImGui context and current window during the host frame, so
the node area draws directly into the host draw list with the host font, layout, input and
clipping.

## Shim state

- Host windows (by ID) map to fake `ImGuiWindow` objects in a small pool. `ApplyWindowState()`
  updates the current one and the hovered one from `get_frame_state` at frame start and after every
  window transition, so `GetCurrentWindow()->Pos/Size`, `HoveredWindow == NodeAreaWindow` and
  `MouseDownIn` comparisons behave like the upstream code expects.
- `ImGuiIO` fields are filled from the frame state; `InputQueueCharacters` comes from the queued
  UTF-8 text; `ImDrawList::_Path` and the clip stack are local `ImVector`s managed by the shim
  (`MemAlloc`/`MemFree` use `malloc`/`free`).
- Fonts: the shim exposes a fake `ImFontAtlas`; `AddFontFromMemoryTTF` registers the decoded
  upstream font in the host atlas (`font_add_from_memory`) and returns a fake `ImFont` mapped to the
  host font id, `PushFont(font, size)` / `PopFont` push and pop that host font. `AddFontDefault`
  maps to the host's current font.
- `ImGuiStyle` is a raw structure copied from the host with `get_style`; `ScaleAllSizes` is
  implemented in the shim because the upstream node area scales a style copy with the zoom.
- Texture loader / icons: the plugin calls `NodeCore::SetTextureLoader`; the built-in PNG icons are
  decoded with the vendored `stb_image.h` and created with the host `texture_create`; `Image` and
  `ImageButton` pass the host texture id through the UI tunnel.

## Plugin side

`src/plugin.cpp` registers the tunnel module `visualnodesystem` with typed adapters. Areas are
indices into a vector of `NodeArea*` owned by `NodeSystem::GetInstance()`. Nodes are handles
stored as `(area handle, FEUUID)`; every access resolves the UUID through
`NodeArea::GetNodeByID`, so a node deleted by the user inside the editor makes its handle invalid
instead of dangling. Sockets are addressed by their index in the node's input/output list.
`ShowArea` brackets `NodeArea::Update()` with `ImGuiTunnel_BeginFrame()` / `_EndFrame()`.
`GetAreaJson`/`LoadAreaJson` and the file functions expose serialization; all data stays in the
plugin heap.

The public header `include/distimgui_visualnodesystem/visualnodesystem.hpp` is header-only C++17
and maps each free function to one tunnel call; string outputs go into a caller buffer
(`ReadString` retries once with a heap buffer sized from the returned length, and integer
arguments live in a vector that outlives `exec()`).

## Implemented after the first version

- **Font registration**: `ImFontAtlas::AddFontFromMemoryTTF` forwards the decoded upstream font
  bytes to the host (`font_add_from_memory`, host copies them into its own storage and adds them
  with `FontDataOwnedByAtlas=false`); `PushFont(font, size)` pushes the mapped host font id at the
  requested size. `AddFontDefault` creates a fake entry mapped to the host's current font.
- **Icons**: `third_party/stb_image.h` (vendored single header, commit pinned in
  `third_party/VENDOR-stb_image.md`) decodes the 8 built-in PNGs in the plugin's
  `NodeCore::SetTextureLoader`; each becomes a host texture via `texture_create`, and the UI tunnel
  `image`/`image_button` now take a `distimgui_texture_id` and resolve it to the host
  `ImTextureRef`. Textures are destroyed and icon slots reset on shutdown.
- **Execution-flow nodes**: all upstream `StandardNodes/ExecutionFlowNodes/**` sources are compiled
  and `VISUAL_NODE_SYSTEM_BUILD_EXECUTION_FLOW_NODES` is defined; `CreateNodeByType(area, type, x, y)`
  creates registered node types through `NodeFactory`. New standard widgets needed by the nodes
  (`Checkbox`, `InputFloat`, `InputInt`, `DragInt`, `DragFloat2/3/4`) are value-based UI tunnel
  calls.
- **Events, change counter, context menu**: each area owns an event queue fed by
  `NodeArea::AddNodeEventCallback`; `PollEvent`, `GetEventCount`, `GetChangeCount` expose it.
  The main context menu is data-driven: `AddMenuEntry`/`ClearMenuEntries` register entries, the
  plugin installs a `SetMainContextMenuFunction` lambda that draws them through the tunnel and
  records clicks for `TakeMenuClick`.
- **Value-based calls (UI tunnel version 3)**: `menu_item` takes/returns selection bits,
  `color_picker4` takes and returns RGBA structs, `input_text` uses a host-owned buffer
  (`input_text` / `input_text_result` / `input_text_clear`) so no plugin callback or buffer pointer
  crosses the boundary, and the input widgets above use result structs. `get_style` and
  `draw_polyline` remain pointer-based in-process, and are serialized as blobs by the broker.
- **Broker UI tunnel**: `src/broker` ships a second UI tunnel implementation whose functions
  (195 calls of UI tunnel version 4) send `UI_CALL`/`UI_REPLY` messages through the broker shared
  memory (8 MiB block, broker protocol v3); the host `src/broker_client/ui_dispatch.cpp` executes
  them on its own ImGui context. Clipboard and textures use the broker INTERACT ops.
  `tests/broker_area` renders a graph in the broker process and passes (3 frames). Performance in the debug build is about 0.5 s per
  frame because each Dear ImGui call is one synchronous IPC round trip; batching draw commands
  would be the next optimisation.

## Limits

- Requires host services v5 with UI tunnel version 4; older hosts refuse the plugin with a reason.
- Broker text buffers are bounded: `draw_text`, `text_unformatted`, window/menu titles and `InputText`
  initial text pass through a 512-byte field (edited text returns up to 4095 bytes); very long
  strings are truncated in broker mode.
- `begin_popup_modal` ignores its `p_open` flag in broker mode (passes null to the host).
- Host-defined custom `Node` subclasses (with a virtual `Draw()`) still cannot cross the C ABI;
  the plugin offers generic nodes, all upstream standard execution-flow nodes, sockets,
  connections, comments, sub-areas, link nodes, serialization, events and data-driven menus.
- Fake window pool holds up to 16 host windows per frame.
- The upstream execution-flow execute callback (`ExecuteNodeNetwork`) runs inside the plugin; the
  host can drive it only through future tunnel functions.
