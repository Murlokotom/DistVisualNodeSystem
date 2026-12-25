#pragma once

#include "host/distimgui_host.h"

// Plugin-side adapter that implements the Dear ImGui calls used by the unmodified upstream
// VisualNodeSystem sources in terms of the host's UI tunnel (host services version 5, UI tunnel
// version 2). No Dear ImGui source is compiled into the plugin; only the public headers for types
// and enums are used.

void ImGuiTunnel_SetHost(const distimgui_host_services* host);
void ImGuiTunnel_BeginFrame();
void ImGuiTunnel_EndFrame();
