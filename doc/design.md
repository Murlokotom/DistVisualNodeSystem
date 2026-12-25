# Design of DistVisualNodeSystem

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

## UI tunnel version 2

VisualNodeSystem uses more Dear ImGui surface than the text editor, so the UI tunnel was extended
with appended fields and functions (version 2, still inside host services version 5):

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
- Fonts: the shim exposes a fake `ImFontAtlas` containing one fake `ImFont` whose debug name is
  `VisualNodeSystem`. The upstream `NodeCore::InitializeFonts()` looks for that name, finds it and
  does not load its embedded base64 font; `PushFont(font, size)` ignores the font pointer and asks
  the host to change the font size, `PopFont` restores it. `AddFontDefault` and
  `AddFontFromMemoryTTF` are stubs returning the fake font so the dead path links.
- `ImGuiStyle` is a raw structure copied from the host with `get_style`; `ScaleAllSizes` is
  implemented in the shim because the upstream node area scales a style copy with the zoom.
- Texture loader / icons: the plugin does not call `NodeCore::SetTextureLoader`; icon texture IDs
  stay 0, `Image` becomes a `Dummy` and `ImageButton` with id 0 becomes a host `Button`.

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

## Limits

- Requires host services v5 with UI tunnel version 2; older hosts refuse the plugin with a reason.
- The plugin passes a few plugin pointers to the host for the duration of a call (`InputText`
  buffer and resize callback, `ColorPicker4` colour array, `menu_item` selected int). This works
  in-process, which is where an isolated plugin runs; the broker process has no UI tunnel yet.
- The upstream execution-flow nodes module (`VISUAL_NODE_SYSTEM_BUILD_EXECUTION_FLOW_NODES`, OFF by
  default upstream) is not compiled; generic nodes and sockets, boundary/link/sub-area code,
  serialization and default context menus (group comments, rename/delete/connections) are.
- The upstream embedded font is not loaded; text uses the host's font at the requested sizes.
  Built-in icon textures are not loaded (no texture loader callback across the C ABI).
- Fake window pool holds up to 16 host windows (enough for an area, its child window and a few
  popups/menus in one frame).
- Callbacks that take/return library C++ types (node event callbacks, main context menu callback,
  texture loaders) are not exposed in this version.
