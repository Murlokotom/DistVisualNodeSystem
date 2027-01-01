# DistVisualNodeSystem

[VisualNodeSystem](https://github.com/Azzinoth/VisualNodeSystem) as a **distimgui** widget plugin.
The plugin is a separate project: it does not modify the upstream library and is not part of
distimgui.

The upstream sources are downloaded unmodified at configure time from the pinned commit
`7eafdc60cca3904b2e4435a787438cf12ebc34ae` (archive sha256
`6fbb40dc5d37d15a8d1a62e6947e8c3df541749f1bcf8959ba39ed59cb7a5a56`) and are not committed here.

## Three modes, one header

| Mode | Option | Output | How it draws |
|---|---|---|---|
| Static | `STATIC` | `libdistimgui_visualnodesystem_static.a` | calls the host Dear ImGui directly |
| Shared | `SHARED` | `libdistimgui_visualnodesystem_shared.dll` + import lib | calls the host shared runtime directly |
| Isolated | `IPLUGIN` | `libdistimgui_visualnodesystem_iplugin.dll` | isolated C ABI + host services 5..5 + UI tunnel v6 |

All options default to `ON`; enabled modes build together with distinct names. The single public
header `include/distimgui_visualnodesystem/visualnodesystem.hpp` selects its implementation with:

- `DISTVISUALNODESYSTEM_STATIC` / `DISTVISUALNODESYSTEM_SHARED`: direct linked calls (library
  mandatory);
- `DISTVISUALNODESYSTEM_IPLUGIN` (default when no macro is defined): TLS/tunnel calls, no-ops and
  defaults when the plugin is not loaded.

Every mode provides `Available()`, `Initialize()` and `Shutdown()`. In `STATIC`/`SHARED`
`Available()` is true and `Initialize()` registers the `visualnodesystem` tunnel table idempotently
for Lua/IPLUGIN-style dispatch; the direct wrappers call the linked upstream classes directly and
do not use the tunnel. In `IPLUGIN`, `Available()` checks that the `visualnodesystem` module is
loaded and `Initialize()` returns `Available()`; `Shutdown()` is a no-op.

In `STATIC`/`SHARED` the original upstream API is available as well. The unmodified public headers
are installed under `include/VisualNodeSystem/` (`VisualNodeSystem.h`, `VisualNode*.h`,
`SubSystems/`, `StandardNodes/`, `ThirdParty/` with GLM/jsoncpp/stduuid, and the generated
`VersionInfo/`), and the plugin target propagates `include/`, `include/VisualNodeSystem/`,
`include/VisualNodeSystem/ThirdParty/` and `include/VisualNodeSystem/ThirdParty/stduuid/` plus
`VISUAL_NODE_SYSTEM_BUILD_EXECUTION_FLOW_NODES`. Consumers can include `"VisualNodeSystem.h"` (or
`"VisualNodeSystem/VisualNodeSystem.h"`) and use the `VisNodeSys::` classes directly. Upstream
documentation: [Azzinoth/VisualNodeSystem README](https://github.com/Azzinoth/VisualNodeSystem/blob/master/README.md).
Upstream headers are only installed when `STATIC` or `SHARED` is enabled.

The namespace `VisualNodeSystem` exposes free functions (`CreateArea`, `ShowArea`, `CreateNode`,
`CreateNodeByType`, `AddSocket`, `Connect`, `GetAreaJson`, `PollEvent`, `AddMenuEntry`, ...). Node
areas and nodes are integer handles; all classes and memory stay inside the plugin. `ShowArea` draws
in the host's current window in every mode.

## How it works

The unmodified upstream `.cpp` files (VisualNodeSystem, NodeArea, boundary nodes, TextInputPopup,
jsoncpp) are compiled against the host's Dear ImGui headers and linked into every mode. In
`STATIC`/`SHARED` their `ImGui::` calls resolve to the host runtime, the wrapper functions call the
`VisNodeSys::` classes directly without tunnel serialization, and the shared library exports the
upstream symbols for original-API consumers. In `IPLUGIN`,
`src/imgui_tunnel_shim.cpp` implements those calls through `distimgui_ui_tunnel` (host services
range 5..5, UI tunnel v6), including windows/menus/input/style/draw lists/fonts; icons decoded with vendored
`stb_image.h` are created as host textures, and the VisualNodeSystem font is registered in the host
atlas.

In IPLUGIN mode the plugin links its C++ runtime statically, exports only the C ABI descriptor and
imports no host `imgui`/`dist_imgui` symbol; it can be built by a different compiler and also runs in
the distimgui broker process (`tests/broker_area`). STATIC/SHARED require the same compiler
ID/version/CRT/ABI as the host package; SHARED requires shared host packing.

## Layout

```
include/distimgui_visualnodesystem/visualnodesystem.hpp   single public header (mode-aware)
src/plugin.cpp                                            plugin implementation, direct wrappers and tunnel adapters
include/VisualNodeSystem/ (installed, direct)             unmodified upstream public headers and ThirdParty
src/imgui_tunnel_shim.cpp/.h                              ImGui:: adapter for IPLUGIN only
third_party/stb_image.h                                   vendored PNG decoder
tests/area_smoke/                                         common test source built per enabled mode
tests/broker_area/                                        broker test (IPLUGIN only)
examples/editor_demo/                                     common demo source built per enabled mode
cmake/VendorVisualNodeSystem.cmake                        pinned upstream download
tools/check_isolated.py, tools/check_parity.py            isolation and mode-parity checks
```

## Building

Requirements: same toolchain as distimgui (Windows MinGW-w64 UCRT64 GCC 16+ / Clang 23+, or Linux
GCC/Clang; CMake 4.5+, Ninja) and an installed distimgui package (`SINGLE_SHARED` + `OPENGL3_GLFW` +
`IPLUGIN_SUPPORT=ON` is the reference). On Linux the X11 headers (`libx11-dev`) are required to compile the upstream clipboard code;
the isolated `IPLUGIN` library uses hidden X11 stubs (clipboard goes through the host UI tunnel)
and therefore has no `libX11` runtime dependency.

```bash
cmake -S . -B build -G Ninja -DDistImgui_DIR=/path/to/distimgui/lib/cmake/DistImgui
cmake --build build
ctest --test-dir build --output-on-failure
```

Options: `-DSTATIC=ON|OFF`, `-DSHARED=ON|OFF`, `-DIPLUGIN=ON|OFF`,
`-DDISTVNS_BUILD_TESTS=ON|OFF`, `-DDISTVNS_BUILD_EXAMPLES=ON|OFF`. Configure validates host
packing/compiler/ABI and `IPLUGIN_SUPPORT` exactly like the other plugin repositories.

The first configure downloads and verifies the pinned archive into `build/_vendor/visualnodesystem`;
`-DDISTVNS_SOURCE_DIR=<dir>` points at an existing extracted checkout. Demos are
`area_demo_static`, `area_demo_shared`, `area_demo_iplugin`.

## Consuming from CMake

```cmake
find_package(DistImgui CONFIG REQUIRED)
find_package(DistVisualNodeSystem CONFIG REQUIRED)
target_link_libraries(app PRIVATE DistVisualNodeSystem::plugin_static) # or plugin_shared / plugin_iplugin
```

The target propagates `DISTVISUALNODESYSTEM_STATIC` / `_SHARED` / `_IPLUGIN`. IPLUGIN is loaded with
`distimgui_loader_plugin_init()` (the plugin declares host services range 5..5 and requires UI
tunnel v6; current host services v7 is append-only compatible).

## Tests

| Test | What it proves |
|---|---|
| `area_smoke_static`, `area_smoke_shared`, `area_smoke_iplugin` | area/node/socket/connection handles, font registration, icon textures, rendering (mesh and stable frames), zoom/new-node geometry changes, standard nodes, JSON round-trip, events/change counter/menu entries, disconnect/delete; IPLUGIN also checks manifest and host services refusal |
| `area_no_host_imports` | the IPLUGIN DLL imports no `imgui`/`dist_imgui` symbol |
| `area_broker` | the IPLUGIN plugin runs in `distimgui_broker.exe` over shared memory (Windows) |
| `area_mode_parity` | all built modes produce the same functional signature (vertices, textures, nodes, connections, events, changes) |

## Updating upstream

Bump `DISTVNS_COMMIT`, `DISTVNS_URL` and `DISTVNS_SHA256` in
`cmake/VendorVisualNodeSystem.cmake`. New Dear ImGui calls used by upstream must be added to
`src/imgui_tunnel_shim.cpp` and to the UI tunnel in distimgui for IPLUGIN parity.

## License

The plugin wrapper is MIT (see `LICENSE`). VisualNodeSystem and its bundled third-party components
(GLM, jsoncpp, stduuid) keep their own licenses from the upstream repository.


## Runner, screenshots and calls without the plugin header

The host can manage the window, visual/font drivers, plugin lifetime and screenshots through
`distimgui::Runner` (`include/sdk/distimgui_runner.hpp`):

```cpp
distimgui::RunnerParams params;       // empty backend: first registered (DX11_WIN32 on Windows, OPENGL3_GLFW on Linux)
params.font_driver = "stb_truetype";   // or "freetype"
params.show_gui = [&] {
    if (ImGui::Button("Screenshot")) runner.RequestScreenshot("shot.bmp");
    // ... draw the plugin window through the plugin's public API ...
};
distimgui::Runner runner(params);
runner.Initialize();
runner.LoadPlugin("libdistimgui_<name>_iplugin.dll");
// runner.RequestBackend("DX11_WIN32"); runner.RequestFontDriver("freetype");
runner.Run();
```

Screenshots use `distimgui_display_screenshot(display, path)` / `LastScreenshot` (BMP file or RGBA
buffer) and work on both OpenGL and Direct3D 11 backends.

Without including the plugin header, the host calls plugin functions by name through the widget
tunnel with `distimgui::client::Call` (`include/sdk/distimgui_client.hpp`). In `STATIC`/`SHARED`
the same interface works after `VisualNodeSystem::Initialize()` registers the tunnel table; in
`IPLUGIN` the loader installs the backend and the JSON manifest can additionally be inspected with
`distimgui::manifest::Document` (`distimgui_manifest.hpp`):

```cpp
distimgui::client::Call call("<module>", "<Function>");
call.i(&handle).str("argument");
int result = 0;
if (call.exec(&result) != DISTIMGUI_CALL_OK) { /* call.error() */ }
```

The [distimgui](https://github.com/Murlokotom/distimgui) host documentation describes the
plugin-side UI tunnel shim and the Runner/display/screenshot helpers.

## Releases

Version tags (`v<version>`) trigger the GitHub Actions release workflow. Each release attaches:

- source archives (`-source.zip` and `-source.tar.gz`);
- isolated-module archives for Windows x64 (`.zip`) and Linux x64 (`.tar.gz`) containing the
  `IPLUGIN` library, the public header, `LICENSE` and `README.md`.

The `IPLUGIN` library statically includes the C/C++ runtime and bundled helper libraries; on Windows
it imports only Windows system DLLs, and on Linux it depends only on the standard system C/math
runtime. `STATIC`/`SHARED` use the host's compiler, shared CRT, ABI and Dear ImGui headers.

## Acknowledgements

- [VisualNodeSystem](https://github.com/Azzinoth/VisualNodeSystem) — the upstream node editor and
  its [documentation](https://github.com/Azzinoth/VisualNodeSystem/blob/master/README.md).
- [GLM](https://github.com/g-truc/glm) — the math library bundled with VisualNodeSystem.
- [jsoncpp](https://github.com/open-source-parsers/jsoncpp) — JSON serialization.
- [stduuid](https://github.com/mariusbancila/stduuid) — UUID support.
- [stb](https://github.com/nothings/stb) — image decoding for node icons.
- [Dear ImGui](https://github.com/ocornut/imgui) — the UI library used by the node editor and host.
- [distimgui](https://github.com/Murlokotom/distimgui) — the host runtime, plugin infrastructure
  and helper library this project is built for.
