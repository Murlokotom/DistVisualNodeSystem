// Dear ImGui API adapter for the plugin side of the UI tunnel (VisualNodeSystem).
//
// The unmodified upstream VisualNodeSystem sources include imgui.h / imgui_internal.h and call
// ImGui::... functions, ImDrawList methods, ImFontAtlas and ImGuiStyle operations. This translation
// unit defines exactly the symbols the linker asks for and forwards every call to the host through
// distimgui_ui_tunnel (host services version 5, UI tunnel version 2). No Dear ImGui source code is
// compiled into the plugin: the headers are used only for types and enums.

#ifndef IMGUI_DEFINE_MATH_OPERATORS
#define IMGUI_DEFINE_MATH_OPERATORS
#endif

#include "imgui_tunnel_shim.h"

#include "imgui.h"
#include "imgui_internal.h"

#include "host/distimgui_ui_tunnel.h"

#include <cfloat>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace
{
const distimgui_host_services* g_host = nullptr;
const distimgui_ui_tunnel* g_ui = nullptr;

// Raw storage avoids running any Dear ImGui constructor (no Dear ImGui code is linked).
alignas(ImGuiContext) unsigned char g_context_storage[sizeof(ImGuiContext)];
alignas(ImGuiViewportP) unsigned char g_viewport_storage[sizeof(ImGuiViewportP)];
alignas(ImDrawList) unsigned char g_draw_list_storage[sizeof(ImDrawList)];
alignas(ImFontAtlas) unsigned char g_atlas_storage[sizeof(ImFontAtlas)];
ImGuiContext& g_context = *reinterpret_cast<ImGuiContext*>(g_context_storage);
ImGuiViewportP& g_viewport = *reinterpret_cast<ImGuiViewportP*>(g_viewport_storage);
ImDrawList& g_draw_list = *reinterpret_cast<ImDrawList*>(g_draw_list_storage);
ImFontAtlas& g_atlas = *reinterpret_cast<ImFontAtlas*>(g_atlas_storage);
std::string g_clipboard;

// Fake ImFont entries returned to the widget; each maps to a font registered in the host atlas
// (host_font_id, 0 = the host's current font).
const int kMaxFakeFonts = 8;
alignas(ImFont) unsigned char g_fonts_storage[kMaxFakeFonts][sizeof(ImFont)];
alignas(ImFontConfig) unsigned char g_font_configs_storage[kMaxFakeFonts][sizeof(ImFontConfig)];
uint64_t g_font_host_ids[kMaxFakeFonts] = {};
int g_font_count = 0;

ImFont* CreateFakeFont(const char* name, uint64_t host_font_id)
{
    if (g_font_count >= kMaxFakeFonts)
    {
        return nullptr;
    }
    const int slot = g_font_count++;
    std::memset(g_fonts_storage[slot], 0, sizeof(ImFont));
    std::memset(g_font_configs_storage[slot], 0, sizeof(ImFontConfig));
    ImFont* font = reinterpret_cast<ImFont*>(g_fonts_storage[slot]);
    ImFontConfig* config = reinterpret_cast<ImFontConfig*>(g_font_configs_storage[slot]);
    std::snprintf(config->Name, sizeof(config->Name), "%s", name != nullptr ? name : "");
    config->FontDataOwnedByAtlas = false;
    font->OwnerAtlas = &g_atlas;
    font->Sources.push_back(config);
    g_atlas.Fonts.push_back(font);
    g_font_host_ids[slot] = host_font_id;
    return font;
}

uint64_t HostFontId(ImFont* font)
{
    for (int i = 0; i < g_font_count; i++)
    {
        if (reinterpret_cast<ImFont*>(g_fonts_storage[i]) == font)
        {
            return g_font_host_ids[i];
        }
    }
    return 0u;
}

// Each host ImGuiWindow (by ID) gets its own fake ImGuiWindow object so the widget can compare
// window pointers (NodeAreaWindow, HoveredWindow, MouseDownIn).
const int kMaxFakeWindows = 16;
alignas(ImGuiWindow) unsigned char g_windows_storage[kMaxFakeWindows][sizeof(ImGuiWindow)];
ImGuiID g_window_ids[kMaxFakeWindows] = {};
int g_window_count = 0;

ImGuiWindow* FindWindow(ImGuiID id, bool create)
{
    if (id == 0u)
    {
        return nullptr;
    }
    for (int i = 0; i < g_window_count; i++)
    {
        if (g_window_ids[i] == id)
        {
            return reinterpret_cast<ImGuiWindow*>(g_windows_storage[i]);
        }
    }
    if (!create || g_window_count >= kMaxFakeWindows)
    {
        return nullptr;
    }
    const int slot = g_window_count++;
    g_window_ids[slot] = id;
    std::memset(g_windows_storage[slot], 0, sizeof(ImGuiWindow));
    ImGuiWindow* window = reinterpret_cast<ImGuiWindow*>(g_windows_storage[slot]);
    window->ID = id;
    window->ParentWindow = window;
    window->DrawList = &g_draw_list;
    window->Viewport = &g_viewport;
    window->DC.NavLayerCurrent = static_cast<ImGuiNavLayer>(0);
    return window;
}

uint32_t DecodeUtf8(const char*& text)
{
    const unsigned char* s = reinterpret_cast<const unsigned char*>(text);
    const unsigned char c = *s;
    if (c < 0x80u)
    {
        text += 1;
        return c;
    }
    if ((c & 0xE0u) == 0xC0u && (s[1] & 0xC0u) == 0x80u)
    {
        text += 2;
        return ((c & 0x1Fu) << 6) | (s[1] & 0x3Fu);
    }
    if ((c & 0xF0u) == 0xE0u && (s[1] & 0xC0u) == 0x80u && (s[2] & 0xC0u) == 0x80u)
    {
        text += 3;
        return ((c & 0x0Fu) << 12) | ((s[1] & 0x3Fu) << 6) | (s[2] & 0x3Fu);
    }
    if ((c & 0xF8u) == 0xF0u && (s[1] & 0xC0u) == 0x80u && (s[2] & 0xC0u) == 0x80u && (s[3] & 0xC0u) == 0x80u)
    {
        text += 4;
        return ((c & 0x07u) << 18) | ((s[1] & 0x3Fu) << 12) | ((s[2] & 0x3Fu) << 6) | (s[3] & 0x3Fu);
    }
    text += 1;
    return 0xFFFDu;
}

void ResetClipStack(const float clip[4])
{
    g_draw_list._ClipRectStack.resize(0);
    g_draw_list._ClipRectStack.push_back(ImVec4(clip[0], clip[1], clip[2], clip[3]));
}

void ApplyWindowState(const distimgui_ui_frame_state& state)
{
    ImGuiWindow* window = FindWindow(static_cast<ImGuiID>(state.window_id), true);
    if (window != nullptr)
    {
        window->ID = static_cast<ImGuiID>(state.window_id);
        window->Pos = ImVec2(state.window_pos[0], state.window_pos[1]);
        window->Size = ImVec2(state.window_size[0], state.window_size[1]);
        window->InnerRect =
            ImRect(ImVec2(state.window_inner_min[0], state.window_inner_min[1]), ImVec2(state.window_inner_max[0], state.window_inner_max[1]));
        window->ScrollbarX = state.window_scrollbar_x != 0;
        window->ScrollbarY = state.window_scrollbar_y != 0;
        window->ParentWindow = window;
        window->DrawList = &g_draw_list;
        window->Viewport = &g_viewport;
        g_context.CurrentWindow = window;
    }
    else
    {
        g_context.CurrentWindow = FindWindow(1u, true);
    }
    g_context.HoveredWindow = state.hovered_window_id != 0u ? FindWindow(static_cast<ImGuiID>(state.hovered_window_id), true) : nullptr;
    g_viewport.ID = static_cast<ImGuiID>(state.viewport_id);
    g_context.NavCursorVisible = state.nav_cursor_visible != 0;
    ResetClipStack(state.clip_rect);
}

// Refreshes the fake current window, hovered window and clip stack from the host. Called after host
// operations that change the current window (Begin/End, child windows, popups, menus, tooltips).
void RefreshWindow()
{
    if (g_host == nullptr || g_ui == nullptr)
    {
        return;
    }
    distimgui_ui_frame_state state;
    std::memset(&state, 0, sizeof(state));
    state.struct_size = sizeof(state);
    g_ui->get_frame_state(g_host->user, &state);
    ApplyWindowState(state);
}

}  // namespace

// Global context pointer declared in imgui_internal.h. The plugin's copy is hidden in the DLL.
ImGuiContext* GImGui = &g_context;

void ImGuiTunnel_SetHost(const distimgui_host_services* host)
{
    g_host = host;
    g_ui = host != nullptr && host->version >= 5u ? host->ui : nullptr;
    std::memset(g_context_storage, 0, sizeof(g_context_storage));
    std::memset(g_viewport_storage, 0, sizeof(g_viewport_storage));
    std::memset(g_draw_list_storage, 0, sizeof(g_draw_list_storage));
    std::memset(g_atlas_storage, 0, sizeof(g_atlas_storage));
    std::memset(g_fonts_storage, 0, sizeof(g_fonts_storage));
    std::memset(g_font_configs_storage, 0, sizeof(g_font_configs_storage));
    std::memset(g_font_host_ids, 0, sizeof(g_font_host_ids));
    g_font_count = 0;
    std::memset(g_windows_storage, 0, sizeof(g_windows_storage));
    std::memset(g_window_ids, 0, sizeof(g_window_ids));
    g_window_count = 0;
    g_clipboard.clear();
    g_context.IO.Fonts = &g_atlas;
    g_viewport.ID = 0;
    g_context.CurrentWindow = FindWindow(1u, true);
}

void ImGuiTunnel_BeginFrame()
{
    if (g_host == nullptr || g_ui == nullptr)
    {
        return;
    }
    distimgui_ui_frame_state state;
    std::memset(&state, 0, sizeof(state));
    state.struct_size = sizeof(state);
    g_ui->get_frame_state(g_host->user, &state);

    ImGuiIO& io = g_context.IO;
    io.Fonts = &g_atlas;
    io.ConfigInputTextCursorBlink = state.config_input_text_cursor_blink != 0;
    io.ConfigMacOSXBehaviors = state.config_macosx_behaviors != 0;
    io.DeltaTime = state.delta_time;
    io.MouseDoubleClickTime = state.mouse_double_click_time;
    io.WantCaptureMouse = state.want_capture_mouse != 0;
    io.WantTextInput = state.want_text_input != 0;
    io.MousePos = ImVec2(state.mouse_pos[0], state.mouse_pos[1]);
    io.MouseDelta = ImVec2(state.mouse_delta[0], state.mouse_delta[1]);
    io.MouseWheel = state.mouse_wheel;
    for (int button = 0; button < 3; button++)
    {
        io.MouseClicked[button] = state.mouse_clicked[button] != 0;
        io.MouseReleased[button] = state.mouse_released[button] != 0;
        io.MouseClickedPos[button] = ImVec2(state.mouse_clicked_pos[button][0], state.mouse_clicked_pos[button][1]);
    }
    io.InputQueueCharacters.resize(0);
    if (state.text_length != 0u)
    {
        const char* text = state.text;
        const char* end = state.text + (state.text_length < sizeof(state.text) - 1u ? state.text_length : sizeof(state.text) - 1u);
        while (text < end && *text != '\0')
        {
            const uint32_t codepoint = DecodeUtf8(text);
            io.InputQueueCharacters.push_back(codepoint <= 0xFFFFu ? static_cast<ImWchar>(codepoint) : static_cast<ImWchar>(0xFFFDu));
        }
    }

    g_ui->get_style(g_host->user, static_cast<void*>(&g_context.Style), static_cast<uint32_t>(sizeof(ImGuiStyle)));
    std::memset(static_cast<void*>(&g_context.PlatformImeData), 0, sizeof(g_context.PlatformImeData));
    ApplyWindowState(state);
}

void ImGuiTunnel_EndFrame()
{
    if (g_host == nullptr || g_ui == nullptr)
    {
        return;
    }
    g_ui->set_want_capture_mouse(g_host->user, g_context.IO.WantCaptureMouse ? 1 : 0);
}

/* ------------------------------------------------------------------ ImDrawList and splitter methods */

void ImDrawList::AddRectFilled(const ImVec2& p_min, const ImVec2& p_max, ImU32 col, float rounding, ImDrawFlags flags)
{
    if (g_ui != nullptr)
    {
        g_ui->draw_rect_filled(g_host->user, p_min.x, p_min.y, p_max.x, p_max.y, col, rounding, static_cast<int32_t>(flags));
    }
}

void ImDrawList::AddRect(const ImVec2& p_min, const ImVec2& p_max, ImU32 col, float rounding, float thickness, ImDrawFlags flags)
{
    if (g_ui != nullptr)
    {
        g_ui->draw_rect(g_host->user, p_min.x, p_min.y, p_max.x, p_max.y, col, rounding, thickness, static_cast<int32_t>(flags));
    }
}

void ImDrawList::AddLine(const ImVec2& p1, const ImVec2& p2, ImU32 col, float thickness, ImDrawFlags flags)
{
    if (g_ui != nullptr)
    {
        g_ui->draw_line(g_host->user, p1.x, p1.y, p2.x, p2.y, col, thickness, static_cast<int32_t>(flags));
    }
}

void ImDrawList::AddCircle(const ImVec2& center, float radius, ImU32 col, int num_segments, float thickness, ImDrawFlags /*flags*/)
{
    if (g_ui != nullptr)
    {
        g_ui->draw_circle(g_host->user, center.x, center.y, radius, col, num_segments, thickness);
    }
}

void ImDrawList::AddCircleFilled(const ImVec2& center, float radius, ImU32 col, int num_segments)
{
    if (g_ui != nullptr)
    {
        g_ui->draw_circle_filled(g_host->user, center.x, center.y, radius, col, num_segments);
    }
}

void ImDrawList::AddText(const ImVec2& pos, ImU32 col, const char* text_begin, const char* text_end)
{
    if (g_ui != nullptr)
    {
        g_ui->draw_text(g_host->user, pos.x, pos.y, col, text_begin, text_end);
    }
}

void ImDrawList::_AddPolyline(const ImVec2* points, int num_points, ImU32 col, float thickness, ImDrawFlags flags, float /*max_inner_offset*/)
{
    if (g_ui == nullptr || points == nullptr || num_points <= 0)
    {
        return;
    }
    std::vector<float> xy(static_cast<std::size_t>(num_points) * 2u);
    for (int i = 0; i < num_points; i++)
    {
        xy[static_cast<std::size_t>(i) * 2u] = points[i].x;
        xy[static_cast<std::size_t>(i) * 2u + 1u] = points[i].y;
    }
    g_ui->draw_polyline(g_host->user, xy.data(), num_points, col, thickness, static_cast<int32_t>(flags));
}

void ImDrawList::PushClipRect(const ImVec2& clip_rect_min, const ImVec2& clip_rect_max, bool intersect_with_current_clip_rect)
{
    ImVec4 clip(clip_rect_min.x, clip_rect_min.y, clip_rect_max.x, clip_rect_max.y);
    if (intersect_with_current_clip_rect && _ClipRectStack.Size > 0)
    {
        const ImVec4& prev = _ClipRectStack.back();
        clip.x = clip.x > prev.x ? clip.x : prev.x;
        clip.y = clip.y > prev.y ? clip.y : prev.y;
        clip.z = clip.z < prev.z ? clip.z : prev.z;
        clip.w = clip.w < prev.w ? clip.w : prev.w;
    }
    _ClipRectStack.push_back(clip);
    if (g_ui != nullptr)
    {
        g_ui->push_clip_rect(
            g_host->user, clip_rect_min.x, clip_rect_min.y, clip_rect_max.x, clip_rect_max.y, intersect_with_current_clip_rect ? 1 : 0);
    }
}

void ImDrawList::PopClipRect()
{
    if (_ClipRectStack.Size > 0)
    {
        _ClipRectStack.pop_back();
    }
    if (g_ui != nullptr)
    {
        g_ui->pop_clip_rect(g_host->user);
    }
}

void ImDrawListSplitter::Split(ImDrawList* /*draw_list*/, int channels_count)
{
    if (g_ui != nullptr)
    {
        g_ui->draw_channels_split(g_host->user, channels_count);
    }
}

void ImDrawListSplitter::Merge(ImDrawList* /*draw_list*/)
{
    if (g_ui != nullptr)
    {
        g_ui->draw_channels_merge(g_host->user);
    }
}

void ImDrawListSplitter::SetCurrentChannel(ImDrawList* /*draw_list*/, int channel_idx)
{
    if (g_ui != nullptr)
    {
        g_ui->draw_channels_set_current(g_host->user, channel_idx);
    }
}

void ImFont::RenderChar(ImDrawList* /*draw_list*/, float size, const ImVec2& pos, ImU32 col, ImWchar c, const ImVec4* /*cpu_fine_clip*/)
{
    if (g_ui != nullptr)
    {
        g_ui->draw_glyph(g_host->user, pos.x, pos.y, size, col, static_cast<uint32_t>(c));
    }
}

/* ------------------------------------------------------------------ font atlas and config (dead paths) */

ImFontConfig::ImFontConfig()
{
    std::memset(static_cast<void*>(this), 0, sizeof(*this));
    FontDataOwnedByAtlas = true;
    OversampleH = 0;
    OversampleV = 0;
    GlyphMaxAdvanceX = FLT_MAX;
    RasterizerDensity = 1.0f;
}

ImFont* ImFontAtlas::AddFontDefault(const ImFontConfig* font_cfg)
{
    const char* name = font_cfg != nullptr && font_cfg->Name[0] != '\0' ? font_cfg->Name : "<default>";
    return CreateFakeFont(name, 0u);
}

ImFont* ImFontAtlas::AddFontFromMemoryTTF(
    void* font_data, int font_data_size, float size_pixels, const ImFontConfig* font_cfg, const ImWchar* /*glyph_ranges*/)
{
    const char* name = font_cfg != nullptr && font_cfg->Name[0] != '\0' ? font_cfg->Name : "font";
    uint64_t host_font_id = 0u;
    if (g_ui != nullptr && font_data != nullptr && font_data_size > 0)
    {
        host_font_id = g_ui->font_add_from_memory(g_host->user, font_data, static_cast<uint32_t>(font_data_size), size_pixels, name);
    }
    return CreateFakeFont(name, host_font_id);
}

void ImGuiStyle::ScaleAllSizes(float scale_factor)
{
    _MainScale *= scale_factor;
    WindowPadding = ImTrunc(WindowPadding * scale_factor);
    WindowRounding = ImTrunc(WindowRounding * scale_factor);
    WindowBorderSize = ImTrunc(WindowBorderSize * scale_factor);
    WindowBorderHoverPadding = ImTrunc(WindowBorderHoverPadding * scale_factor);
    WindowMinSize = ImTrunc(WindowMinSize * scale_factor);
    ChildRounding = ImTrunc(ChildRounding * scale_factor);
    ChildBorderSize = ImTrunc(ChildBorderSize * scale_factor);
    PopupRounding = ImTrunc(PopupRounding * scale_factor);
    PopupBorderSize = ImTrunc(PopupBorderSize * scale_factor);
    FramePadding = ImTrunc(FramePadding * scale_factor);
    FrameRounding = ImTrunc(FrameRounding * scale_factor);
    FrameBorderSize = ImTrunc(FrameBorderSize * scale_factor);
    ItemSpacing = ImTrunc(ItemSpacing * scale_factor);
    ItemInnerSpacing = ImTrunc(ItemInnerSpacing * scale_factor);
    CellPadding = ImTrunc(CellPadding * scale_factor);
    TouchExtraPadding = ImTrunc(TouchExtraPadding * scale_factor);
    IndentSpacing = ImTrunc(IndentSpacing * scale_factor);
    ColumnsMinSpacing = ImTrunc(ColumnsMinSpacing * scale_factor);
    ScrollbarSize = ImTrunc(ScrollbarSize * scale_factor);
    ScrollbarRounding = ImTrunc(ScrollbarRounding * scale_factor);
    ScrollbarPadding = ImTrunc(ScrollbarPadding * scale_factor);
    GrabMinSize = ImTrunc(GrabMinSize * scale_factor);
    GrabRounding = ImTrunc(GrabRounding * scale_factor);
    LogSliderDeadzone = ImTrunc(LogSliderDeadzone * scale_factor);
    ImageRounding = ImTrunc(ImageRounding * scale_factor);
    ImageBorderSize = ImTrunc(ImageBorderSize * scale_factor);
    TabRounding = ImTrunc(TabRounding * scale_factor);
    TabBorderSize = ImTrunc(TabBorderSize * scale_factor);
    TabMinWidthBase = ImTrunc(TabMinWidthBase * scale_factor);
    TabMinWidthShrink = ImTrunc(TabMinWidthShrink * scale_factor);
    TabBarBorderSize = ImTrunc(TabBarBorderSize * scale_factor);
    TabBarOverlineSize = ImTrunc(TabBarOverlineSize * scale_factor);
    TreeLinesSize = ImTrunc(TreeLinesSize * scale_factor);
    TreeLinesRounding = ImTrunc(TreeLinesRounding * scale_factor);
    MenuItemRounding = ImTrunc(MenuItemRounding * scale_factor);
    SelectableRounding = ImTrunc(SelectableRounding * scale_factor);
    DragDropTargetRounding = ImTrunc(DragDropTargetRounding * scale_factor);
    DragDropTargetBorderSize = ImTrunc(DragDropTargetBorderSize * scale_factor);
    DragDropTargetPadding = ImTrunc(DragDropTargetPadding * scale_factor);
    ColorMarkerSize = ImTrunc(ColorMarkerSize * scale_factor);
    SeparatorSize = ImTrunc(SeparatorSize * scale_factor);
    SeparatorTextBorderSize = ImTrunc(SeparatorTextBorderSize * scale_factor);
    SeparatorTextPadding = ImTrunc(SeparatorTextPadding * scale_factor);
    DisplayWindowPadding = ImTrunc(DisplayWindowPadding * scale_factor);
    DisplaySafeAreaPadding = ImTrunc(DisplaySafeAreaPadding * scale_factor);
    DockingSeparatorSize = ImTrunc(DockingSeparatorSize * scale_factor);
    MouseCursorScale = ImTrunc(MouseCursorScale * scale_factor);
}

/* ------------------------------------------------------------------ context, IO, style, font, draw list */

namespace ImGui
{
ImGuiContext* GetCurrentContext()
{
    return &g_context;
}

ImGuiIO& GetIO()
{
    return g_context.IO;
}

ImGuiStyle& GetStyle()
{
    return g_context.Style;
}

ImFont* GetFont()
{
    return g_font_count > 0 ? reinterpret_cast<ImFont*>(g_fonts_storage[g_font_count - 1]) : nullptr;
}

float GetFontSize()
{
    return g_ui != nullptr ? g_ui->get_font_size(g_host->user) : 0.0f;
}

ImDrawList* GetWindowDrawList()
{
    return &g_draw_list;
}

void* MemAlloc(size_t sz)
{
    return std::malloc(sz != 0 ? sz : 1);
}

void MemFree(void* ptr)
{
    std::free(ptr);
}

void PushFont(ImFont* font, float font_size_base_unscaled)
{
    if (g_ui != nullptr)
    {
        g_ui->push_font_id(g_host->user, HostFontId(font), font_size_base_unscaled);
    }
}

void PopFont()
{
    if (g_ui != nullptr)
    {
        g_ui->pop_font(g_host->user);
    }
}

/* ------------------------------------------------------------------ windows, menus, popups, tooltips */

bool Begin(const char* name, bool* /*p_open*/, ImGuiWindowFlags flags)
{
    const bool open = g_ui != nullptr && g_ui->begin_window(g_host->user, name, static_cast<int32_t>(flags)) != 0;
    RefreshWindow();
    return open;
}

void End()
{
    if (g_ui != nullptr)
    {
        g_ui->end_window(g_host->user);
    }
    RefreshWindow();
}

bool BeginChild(const char* str_id, const ImVec2& size, ImGuiChildFlags child_flags, ImGuiWindowFlags window_flags)
{
    const bool open =
        g_ui != nullptr &&
        g_ui->begin_child(g_host->user, str_id, size.x, size.y, static_cast<int32_t>(child_flags), static_cast<int32_t>(window_flags)) != 0;
    RefreshWindow();
    return open;
}

void EndChild()
{
    if (g_ui != nullptr)
    {
        g_ui->end_child(g_host->user);
    }
    RefreshWindow();
}

void BeginDisabled(bool disabled)
{
    if (g_ui != nullptr)
    {
        g_ui->begin_disabled(g_host->user, disabled ? 1 : 0);
    }
}

void EndDisabled()
{
    if (g_ui != nullptr)
    {
        g_ui->end_disabled(g_host->user);
    }
}

bool BeginPopup(const char* str_id, ImGuiWindowFlags flags)
{
    const bool open = g_ui != nullptr && g_ui->begin_popup(g_host->user, str_id, static_cast<int32_t>(flags)) != 0;
    RefreshWindow();
    return open;
}

bool BeginPopupModal(const char* name, bool* p_open, ImGuiWindowFlags flags)
{
    const bool open = g_ui != nullptr && g_ui->begin_popup_modal(g_host->user, name, p_open, static_cast<int32_t>(flags)) != 0;
    RefreshWindow();
    return open;
}

void EndPopup()
{
    if (g_ui != nullptr)
    {
        g_ui->end_popup(g_host->user);
    }
    RefreshWindow();
}

bool BeginMenu(const char* label, bool /*enabled*/)
{
    const bool open = g_ui != nullptr && g_ui->begin_menu(g_host->user, label) != 0;
    RefreshWindow();
    return open;
}

void EndMenu()
{
    if (g_ui != nullptr)
    {
        g_ui->end_menu(g_host->user);
    }
    RefreshWindow();
}

bool MenuItem(const char* label, const char* shortcut, bool selected, bool enabled)
{
    if (g_ui == nullptr)
    {
        return false;
    }
    const int32_t result = g_ui->menu_item(g_host->user, label, shortcut, selected ? 1 : 0, enabled ? 1 : 0);
    return (result & 1) != 0;
}

bool MenuItem(const char* label, const char* shortcut, bool* selected, bool enabled)
{
    if (g_ui == nullptr)
    {
        return false;
    }
    const int32_t result = g_ui->menu_item(g_host->user, label, shortcut, selected != nullptr && *selected ? 1 : 0, enabled ? 1 : 0);
    if (selected != nullptr)
    {
        *selected = (result & 2) != 0;
    }
    return (result & 1) != 0;
}

bool BeginTooltip()
{
    const bool open = g_ui != nullptr && g_ui->begin_tooltip(g_host->user) != 0;
    RefreshWindow();
    return open;
}

void EndTooltip()
{
    if (g_ui != nullptr)
    {
        g_ui->end_tooltip(g_host->user);
    }
    RefreshWindow();
}

void CloseCurrentPopup()
{
    if (g_ui != nullptr)
    {
        g_ui->close_current_popup(g_host->user);
    }
}

bool OpenPopup(const char* str_id, ImGuiPopupFlags popup_flags)
{
    if (g_ui != nullptr)
    {
        g_ui->open_popup(g_host->user, str_id, static_cast<int32_t>(popup_flags));
    }
    return true;
}

bool IsPopupOpen(const char* str_id, ImGuiPopupFlags flags)
{
    return g_ui != nullptr && g_ui->is_popup_open(g_host->user, str_id, static_cast<int32_t>(flags)) != 0;
}

/* ------------------------------------------------------------------ widgets */

bool Button(const char* label, const ImVec2& size)
{
    return g_ui != nullptr && g_ui->button(g_host->user, label, size.x, size.y) != 0;
}

bool InvisibleButton(const char* str_id, const ImVec2& size, ImGuiButtonFlags flags)
{
    return g_ui != nullptr && g_ui->invisible_button(g_host->user, str_id, size.x, size.y, static_cast<int32_t>(flags)) != 0;
}

bool InputText(const char* label, char* buf, size_t buf_size, ImGuiInputTextFlags flags, ImGuiInputTextCallback /*callback*/, void* /*user_data*/)
{
    if (g_ui == nullptr || buf == nullptr || buf_size == 0)
    {
        return false;
    }
    const bool changed = g_ui->input_text(g_host->user, label, buf, static_cast<int32_t>(flags)) != 0;
    uint32_t length = 0u;
    const char* result = g_ui->input_text_result(g_host->user, &length);
    if (result != nullptr)
    {
        const size_t copy = length < buf_size - 1u ? static_cast<size_t>(length) : buf_size - 1u;
        std::memcpy(buf, result, copy);
        buf[copy] = '\0';
    }
    return changed;
}

bool InputText(const char* label, std::string* str, ImGuiInputTextFlags flags, ImGuiInputTextCallback /*callback*/, void* /*user_data*/)
{
    if (g_ui == nullptr || str == nullptr)
    {
        return false;
    }
    const bool changed = g_ui->input_text(g_host->user, label, str->c_str(), static_cast<int32_t>(flags)) != 0;
    uint32_t length = 0u;
    const char* result = g_ui->input_text_result(g_host->user, &length);
    if (result != nullptr)
    {
        str->assign(result, static_cast<size_t>(length));
    }
    return changed;
}

void Text(const char* fmt, ...)
{
    char buffer[1024];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buffer, sizeof(buffer), fmt != nullptr ? fmt : "", args);
    va_end(args);
    if (g_ui != nullptr)
    {
        g_ui->text_unformatted(g_host->user, buffer, nullptr);
    }
}

void TextColored(const ImVec4& col, const char* fmt, ...)
{
    char buffer[1024];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buffer, sizeof(buffer), fmt != nullptr ? fmt : "", args);
    va_end(args);
    if (g_ui == nullptr)
    {
        return;
    }
    g_ui->push_style_color_vec4(g_host->user, static_cast<int32_t>(ImGuiCol_Text), col.x, col.y, col.z, col.w);
    g_ui->text_unformatted(g_host->user, buffer, nullptr);
    g_ui->pop_style_color(g_host->user, 1);
}

void TextUnformatted(const char* text, const char* text_end)
{
    if (g_ui != nullptr)
    {
        g_ui->text_unformatted(g_host->user, text, text_end);
    }
}

void Separator()
{
    if (g_ui != nullptr)
    {
        g_ui->separator(g_host->user);
    }
}

void Spacing()
{
    if (g_ui != nullptr)
    {
        g_ui->spacing(g_host->user);
    }
}

void Dummy(const ImVec2& size)
{
    if (g_ui != nullptr)
    {
        g_ui->dummy(g_host->user, size.x, size.y);
    }
}

void Image(ImTextureRef tex_ref, const ImVec2& image_size, const ImVec2& uv0, const ImVec2& uv1)
{
    if (g_ui == nullptr)
    {
        return;
    }
    const uint64_t texture_id = static_cast<uint64_t>(tex_ref._TexData != nullptr ? tex_ref._TexData->TexID : tex_ref._TexID);
    g_ui->image(g_host->user, texture_id, image_size.x, image_size.y, uv0.x, uv0.y, uv1.x, uv1.y);
}

bool ImageButton(const char* str_id,
                 ImTextureRef tex_ref,
                 const ImVec2& image_size,
                 const ImVec2& uv0,
                 const ImVec2& uv1,
                 const ImVec4& bg_col,
                 const ImVec4& tint_col)
{
    if (g_ui == nullptr)
    {
        return false;
    }
    const uint64_t texture_id = static_cast<uint64_t>(tex_ref._TexData != nullptr ? tex_ref._TexData->TexID : tex_ref._TexID);
    const float bg[4] = {bg_col.x, bg_col.y, bg_col.z, bg_col.w};
    const float tint[4] = {tint_col.x, tint_col.y, tint_col.z, tint_col.w};
    return g_ui->image_button(g_host->user, str_id, texture_id, image_size.x, image_size.y, uv0.x, uv0.y, uv1.x, uv1.y, bg, tint) != 0;
}

bool Checkbox(const char* label, bool* v)
{
    if (g_ui == nullptr || v == nullptr)
    {
        return false;
    }
    const distimgui_int_result result = g_ui->checkbox(g_host->user, label, *v ? 1 : 0);
    *v = result.value != 0;
    return result.changed != 0;
}

bool InputFloat(const char* label, float* v, float step, float step_fast, const char* format, ImGuiInputTextFlags flags)
{
    if (g_ui == nullptr || v == nullptr)
    {
        return false;
    }
    const distimgui_float_result result = g_ui->input_float(g_host->user, label, *v, step, step_fast, format, static_cast<int32_t>(flags));
    *v = result.value;
    return result.changed != 0;
}

bool InputInt(const char* label, int* v, int step, int step_fast, ImGuiInputTextFlags flags)
{
    if (g_ui == nullptr || v == nullptr)
    {
        return false;
    }
    const distimgui_int_result result = g_ui->input_int(g_host->user, label, *v, step, step_fast, static_cast<int32_t>(flags));
    *v = result.value;
    return result.changed != 0;
}

bool DragInt(const char* label, int* v, float v_speed, int v_min, int v_max, const char* format, ImGuiSliderFlags flags)
{
    if (g_ui == nullptr || v == nullptr)
    {
        return false;
    }
    const distimgui_int_result result = g_ui->drag_int(g_host->user, label, *v, v_speed, v_min, v_max, format, static_cast<int32_t>(flags));
    *v = result.value;
    return result.changed != 0;
}

bool DragFloat2(const char* label, float* v, float v_speed, float v_min, float v_max, const char* format, ImGuiSliderFlags flags)
{
    if (g_ui == nullptr || v == nullptr)
    {
        return false;
    }
    const distimgui_float4_result result =
        g_ui->drag_float_n(g_host->user, label, 2, v[0], v[1], 0.0f, 0.0f, v_speed, v_min, v_max, format, static_cast<int32_t>(flags));
    v[0] = result.value[0];
    v[1] = result.value[1];
    return result.changed != 0;
}

bool DragFloat3(const char* label, float* v, float v_speed, float v_min, float v_max, const char* format, ImGuiSliderFlags flags)
{
    if (g_ui == nullptr || v == nullptr)
    {
        return false;
    }
    const distimgui_float4_result result =
        g_ui->drag_float_n(g_host->user, label, 3, v[0], v[1], v[2], 0.0f, v_speed, v_min, v_max, format, static_cast<int32_t>(flags));
    v[0] = result.value[0];
    v[1] = result.value[1];
    v[2] = result.value[2];
    return result.changed != 0;
}

bool DragFloat4(const char* label, float* v, float v_speed, float v_min, float v_max, const char* format, ImGuiSliderFlags flags)
{
    if (g_ui == nullptr || v == nullptr)
    {
        return false;
    }
    const distimgui_float4_result result =
        g_ui->drag_float_n(g_host->user, label, 4, v[0], v[1], v[2], v[3], v_speed, v_min, v_max, format, static_cast<int32_t>(flags));
    v[0] = result.value[0];
    v[1] = result.value[1];
    v[2] = result.value[2];
    v[3] = result.value[3];
    return result.changed != 0;
}

bool ColorPicker4(const char* label, float col[4], ImGuiColorEditFlags flags, const float* ref_col)
{
    if (g_ui == nullptr || col == nullptr)
    {
        return false;
    }
    distimgui_color_rgba value;
    value.r = col[0];
    value.g = col[1];
    value.b = col[2];
    value.a = col[3];
    distimgui_color_rgba reference;
    reference.r = ref_col != nullptr ? ref_col[0] : 0.0f;
    reference.g = ref_col != nullptr ? ref_col[1] : 0.0f;
    reference.b = ref_col != nullptr ? ref_col[2] : 0.0f;
    reference.a = ref_col != nullptr ? ref_col[3] : 0.0f;
    const distimgui_color_rgba result =
        g_ui->color_picker4(g_host->user, label, value, static_cast<int32_t>(flags), reference, ref_col != nullptr ? 1 : 0);
    col[0] = result.r;
    col[1] = result.g;
    col[2] = result.b;
    col[3] = result.a;
    return true;
}

void SetItemDefaultFocus()
{
    if (g_ui != nullptr)
    {
        g_ui->set_item_default_focus(g_host->user);
    }
}

/* ------------------------------------------------------------------ layout and window setup */

void SameLine(float offset_from_start_x, float spacing)
{
    if (g_ui != nullptr)
    {
        g_ui->same_line(g_host->user, offset_from_start_x, spacing);
    }
}

void SetNextItemWidth(float item_width)
{
    if (g_ui != nullptr)
    {
        g_ui->set_next_item_width(g_host->user, item_width);
    }
}

void SetNextWindowContentSize(const ImVec2& size)
{
    if (g_ui != nullptr)
    {
        g_ui->set_next_window_content_size(g_host->user, size.x, size.y);
    }
}

void SetNextWindowPos(const ImVec2& pos, ImGuiCond cond, const ImVec2& pivot)
{
    if (g_ui != nullptr)
    {
        g_ui->set_next_window_pos(g_host->user, pos.x, pos.y, static_cast<int32_t>(cond), pivot.x, pivot.y);
    }
}

void SetNextWindowSize(const ImVec2& size, ImGuiCond cond)
{
    if (g_ui != nullptr)
    {
        g_ui->set_next_window_size(g_host->user, size.x, size.y, static_cast<int32_t>(cond));
    }
}

void SetNextWindowFocus()
{
    if (g_ui != nullptr)
    {
        g_ui->set_next_window_focus(g_host->user);
    }
}

void SetNextWindowBgAlpha(float alpha)
{
    if (g_ui != nullptr)
    {
        g_ui->set_next_window_bg_alpha(g_host->user, alpha);
    }
}

void SetScrollHereY(float center_y_ratio)
{
    if (g_ui != nullptr)
    {
        g_ui->set_scroll_here_y(g_host->user, center_y_ratio);
    }
}

void SetScrollX(float scroll_x)
{
    if (g_ui != nullptr)
    {
        g_ui->set_scroll_x(g_host->user, scroll_x);
    }
}

void SetScrollY(float scroll_y)
{
    if (g_ui != nullptr)
    {
        g_ui->set_scroll_y(g_host->user, scroll_y);
    }
}

void SetCursorScreenPos(const ImVec2& pos)
{
    if (g_ui != nullptr)
    {
        g_ui->set_cursor_screen_pos(g_host->user, pos.x, pos.y);
    }
}

void SetCursorPosX(float local_x)
{
    if (g_ui != nullptr)
    {
        g_ui->set_cursor_pos_x(g_host->user, local_x);
    }
}

void SetKeyboardFocusHere(int offset)
{
    if (g_ui != nullptr)
    {
        g_ui->set_keyboard_focus_here(g_host->user, offset);
    }
}

void SetWindowFocus(const char* name)
{
    if (g_ui != nullptr)
    {
        g_ui->set_window_focus(g_host->user, name);
    }
}

void SetMouseCursor(ImGuiMouseCursor cursor_type)
{
    if (g_ui != nullptr)
    {
        g_ui->set_mouse_cursor(g_host->user, static_cast<int32_t>(cursor_type));
    }
}

void SetNextFrameWantCaptureKeyboard(bool want_capture_keyboard)
{
    if (g_ui != nullptr)
    {
        g_ui->set_next_frame_want_capture_keyboard(g_host->user, want_capture_keyboard ? 1 : 0);
    }
}

void BringWindowToDisplayFront(ImGuiWindow* /*window*/)
{
    if (g_ui != nullptr)
    {
        g_ui->bring_current_window_to_front(g_host->user);
    }
}

/* ------------------------------------------------------------------ queries */

ImVec2 GetContentRegionAvail()
{
    float width = 0.0f;
    float height = 0.0f;
    if (g_ui != nullptr)
    {
        g_ui->get_content_region_avail(g_host->user, &width, &height);
    }
    return ImVec2(width, height);
}

ImVec2 GetCursorScreenPos()
{
    float x = 0.0f;
    float y = 0.0f;
    if (g_ui != nullptr)
    {
        g_ui->get_cursor_screen_pos(g_host->user, &x, &y);
    }
    return ImVec2(x, y);
}

float GetScrollX()
{
    return g_ui != nullptr ? g_ui->get_scroll_x(g_host->user) : 0.0f;
}

float GetScrollY()
{
    return g_ui != nullptr ? g_ui->get_scroll_y(g_host->user) : 0.0f;
}

float GetScrollMaxY()
{
    return g_ui != nullptr ? g_ui->get_scroll_max_y(g_host->user) : 0.0f;
}

ImVec2 GetWindowPos()
{
    float x = 0.0f;
    float y = 0.0f;
    if (g_ui != nullptr)
    {
        g_ui->get_window_pos(g_host->user, &x, &y);
    }
    return ImVec2(x, y);
}

ImVec2 GetWindowSize()
{
    float width = 0.0f;
    float height = 0.0f;
    if (g_ui != nullptr)
    {
        g_ui->get_window_size(g_host->user, &width, &height);
    }
    return ImVec2(width, height);
}

float GetWindowWidth()
{
    return g_ui != nullptr ? g_ui->get_window_width(g_host->user) : 0.0f;
}

float GetFrameHeight()
{
    return g_ui != nullptr ? g_ui->get_frame_height(g_host->user) : 0.0f;
}

float GetFrameHeightWithSpacing()
{
    return g_ui != nullptr ? g_ui->get_frame_height_with_spacing(g_host->user) : 0.0f;
}

float GetTextLineHeightWithSpacing()
{
    return g_ui != nullptr ? g_ui->get_text_line_height_with_spacing(g_host->user) : 0.0f;
}

double GetTime()
{
    return g_ui != nullptr ? g_ui->get_time(g_host->user) : 0.0;
}

ImGuiID GetID(const char* str_id)
{
    return g_ui != nullptr ? static_cast<ImGuiID>(g_ui->get_id(g_host->user, str_id)) : 0u;
}

ImGuiID GetHoveredID()
{
    return g_ui != nullptr ? static_cast<ImGuiID>(g_ui->get_hovered_id(g_host->user)) : 0u;
}

void SetFocusID(ImGuiID id, ImGuiWindow* /*window*/)
{
    if (g_ui != nullptr)
    {
        g_ui->set_focus_id(g_host->user, static_cast<uint32_t>(id));
    }
}

void SetKeyOwner(ImGuiKey key, ImGuiID owner_id, ImGuiInputFlags flags)
{
    if (g_ui != nullptr)
    {
        g_ui->set_key_owner(g_host->user, static_cast<int32_t>(key), static_cast<uint32_t>(owner_id), static_cast<int32_t>(flags));
    }
}

ImRect GetWindowScrollbarRect(ImGuiWindow* /*window*/, ImGuiAxis axis)
{
    float x0 = 0.0f;
    float y0 = 0.0f;
    float x1 = 0.0f;
    float y1 = 0.0f;
    if (g_ui != nullptr)
    {
        g_ui->get_window_scrollbar_rect(g_host->user, static_cast<int32_t>(axis), &x0, &y0, &x1, &y1);
    }
    return ImRect(ImVec2(x0, y0), ImVec2(x1, y1));
}

ImVec2 CalcTextSize(const char* text, const char* text_end, bool hide_text_after_double_hash, float wrap_width)
{
    float width = 0.0f;
    float height = 0.0f;
    if (g_ui != nullptr)
    {
        g_ui->calc_text_size(g_host->user, text, text_end, hide_text_after_double_hash ? 1 : 0, wrap_width, &width, &height);
    }
    return ImVec2(width, height);
}

ImU32 ColorConvertFloat4ToU32(const ImVec4& in)
{
    const float r = in.x < 0.0f ? 0.0f : (in.x > 1.0f ? 1.0f : in.x);
    const float g = in.y < 0.0f ? 0.0f : (in.y > 1.0f ? 1.0f : in.y);
    const float b = in.z < 0.0f ? 0.0f : (in.z > 1.0f ? 1.0f : in.z);
    const float a = in.w < 0.0f ? 0.0f : (in.w > 1.0f ? 1.0f : in.w);
    return static_cast<ImU32>(static_cast<int>(r * 255.0f + 0.5f)) | (static_cast<ImU32>(static_cast<int>(g * 255.0f + 0.5f)) << 8) |
           (static_cast<ImU32>(static_cast<int>(b * 255.0f + 0.5f)) << 16) | (static_cast<ImU32>(static_cast<int>(a * 255.0f + 0.5f)) << 24);
}

ImVec4 ColorConvertU32ToFloat4(ImU32 in)
{
    return ImVec4(static_cast<float>(in & 0xFFu) / 255.0f,
                  static_cast<float>((in >> 8) & 0xFFu) / 255.0f,
                  static_cast<float>((in >> 16) & 0xFFu) / 255.0f,
                  static_cast<float>((in >> 24) & 0xFFu) / 255.0f);
}

ImU32 GetColorU32(ImGuiCol idx, float alpha_mul)
{
    return g_ui != nullptr ? g_ui->get_color_u32_idx(g_host->user, static_cast<int32_t>(idx), alpha_mul) : 0u;
}

ImU32 GetColorU32(const ImVec4& col)
{
    return ColorConvertFloat4ToU32(ImVec4(col.x, col.y, col.z, col.w * g_context.Style.Alpha));
}

ImU32 GetColorU32(ImU32 col, float alpha_mul)
{
    return g_ui != nullptr ? g_ui->get_color_u32_col(g_host->user, col, alpha_mul) : col;
}

void PushStyleColor(ImGuiCol idx, ImU32 col)
{
    if (g_ui != nullptr)
    {
        g_ui->push_style_color_u32(g_host->user, static_cast<int32_t>(idx), col);
    }
}

void PushStyleColor(ImGuiCol idx, const ImVec4& col)
{
    if (g_ui != nullptr)
    {
        g_ui->push_style_color_vec4(g_host->user, static_cast<int32_t>(idx), col.x, col.y, col.z, col.w);
    }
}

void PopStyleColor(int count)
{
    if (g_ui != nullptr)
    {
        g_ui->pop_style_color(g_host->user, count);
    }
}

void PushStyleVar(ImGuiStyleVar idx, float val)
{
    if (g_ui != nullptr)
    {
        g_ui->push_style_var_vec2(g_host->user, static_cast<int32_t>(idx), val, val);
    }
}

void PushStyleVar(ImGuiStyleVar idx, const ImVec2& val)
{
    if (g_ui != nullptr)
    {
        g_ui->push_style_var_vec2(g_host->user, static_cast<int32_t>(idx), val.x, val.y);
    }
}

void PopStyleVar(int count)
{
    if (g_ui != nullptr)
    {
        g_ui->pop_style_var(g_host->user, count);
    }
}

void PushID(const char* str_id)
{
    if (g_ui != nullptr && str_id != nullptr)
    {
        g_ui->push_id(g_host->user, static_cast<int32_t>(static_cast<uint32_t>(GetID(str_id))));
    }
}

void PushID(int int_id)
{
    if (g_ui != nullptr)
    {
        g_ui->push_id(g_host->user, int_id);
    }
}

void PopID()
{
    if (g_ui != nullptr)
    {
        g_ui->pop_id(g_host->user);
    }
}

const char* GetClipboardText()
{
    if (g_host == nullptr || g_host->io_get_clipboard == nullptr)
    {
        return "";
    }
    const uint32_t length = g_host->io_get_clipboard(g_host->user, nullptr, 0);
    g_clipboard.resize(static_cast<std::size_t>(length) + 1u);
    if (length != 0u)
    {
        g_host->io_get_clipboard(g_host->user, &g_clipboard[0], length + 1u);
    }
    g_clipboard.resize(static_cast<std::size_t>(length));
    return g_clipboard.c_str();
}

void SetClipboardText(const char* text)
{
    if (g_host != nullptr && g_host->io_set_clipboard != nullptr)
    {
        g_host->io_set_clipboard(g_host->user, text != nullptr ? text : "");
    }
}

/* ------------------------------------------------------------------ input queries */

bool IsItemClicked(ImGuiMouseButton mouse_button)
{
    return g_ui != nullptr && g_ui->is_item_clicked(g_host->user, static_cast<int32_t>(mouse_button)) != 0;
}

bool IsItemHovered(ImGuiHoveredFlags flags)
{
    return g_ui != nullptr && g_ui->is_item_hovered(g_host->user, static_cast<int32_t>(flags)) != 0;
}

bool IsItemFocused()
{
    return g_ui != nullptr && g_ui->is_item_focused(g_host->user) != 0;
}

bool IsItemDeactivated()
{
    return g_ui != nullptr && g_ui->is_item_deactivated(g_host->user) != 0;
}

bool IsAnyItemActive()
{
    return g_ui != nullptr && g_ui->is_any_item_active(g_host->user) != 0;
}

bool IsItemVisible()
{
    return g_ui != nullptr && g_ui->is_item_visible(g_host->user) != 0;
}

bool IsWindowAppearing()
{
    return g_ui != nullptr && g_ui->is_window_appearing(g_host->user) != 0;
}

bool IsWindowFocused(ImGuiFocusedFlags flags)
{
    return g_ui != nullptr && g_ui->is_window_focused(g_host->user, static_cast<int32_t>(flags)) != 0;
}

bool IsWindowHovered(ImGuiHoveredFlags flags)
{
    return g_ui != nullptr && g_ui->is_window_hovered(g_host->user, static_cast<int32_t>(flags)) != 0;
}

bool IsMouseClicked(ImGuiMouseButton button, bool repeat)
{
    return g_ui != nullptr && g_ui->is_mouse_clicked(g_host->user, static_cast<int32_t>(button), repeat ? 1 : 0) != 0;
}

bool IsMouseDoubleClicked(ImGuiMouseButton button)
{
    return g_ui != nullptr && g_ui->is_mouse_double_clicked(g_host->user, static_cast<int32_t>(button)) != 0;
}

bool IsMouseDown(ImGuiMouseButton button)
{
    return g_ui != nullptr && g_ui->is_mouse_down(g_host->user, static_cast<int32_t>(button)) != 0;
}

bool IsMouseReleased(ImGuiMouseButton button)
{
    return g_ui != nullptr && g_ui->is_mouse_released(g_host->user, static_cast<int32_t>(button)) != 0;
}

bool IsMouseDragging(ImGuiMouseButton button, float lock_threshold)
{
    return g_ui != nullptr && g_ui->is_mouse_dragging(g_host->user, static_cast<int32_t>(button), lock_threshold) != 0;
}

ImVec2 GetMouseDragDelta(ImGuiMouseButton button, float lock_threshold)
{
    float dx = 0.0f;
    float dy = 0.0f;
    if (g_ui != nullptr)
    {
        g_ui->get_mouse_drag_delta(g_host->user, static_cast<int32_t>(button), lock_threshold, &dx, &dy);
    }
    return ImVec2(dx, dy);
}

void ResetMouseDragDelta(ImGuiMouseButton button)
{
    if (g_ui != nullptr)
    {
        g_ui->reset_mouse_drag_delta(g_host->user, static_cast<int32_t>(button));
    }
}

bool IsMouseHoveringRect(const ImVec2& r_min, const ImVec2& r_max, bool clip)
{
    return g_ui != nullptr && g_ui->is_mouse_hovering_rect(g_host->user, r_min.x, r_min.y, r_max.x, r_max.y, clip ? 1 : 0) != 0;
}

ImVec2 GetMousePos()
{
    float x = 0.0f;
    float y = 0.0f;
    if (g_ui != nullptr)
    {
        g_ui->get_mouse_pos(g_host->user, &x, &y);
    }
    return ImVec2(x, y);
}

bool IsKeyDown(ImGuiKey key)
{
    return g_ui != nullptr && g_ui->is_key_down(g_host->user, static_cast<int32_t>(key)) != 0;
}

bool IsKeyPressed(ImGuiKey key, bool repeat)
{
    return g_ui != nullptr && g_ui->is_key_pressed(g_host->user, static_cast<int32_t>(key), repeat ? 1 : 0) != 0;
}

bool IsKeyChordPressed(ImGuiKeyChord key_chord)
{
    return g_ui != nullptr && g_ui->is_key_chord_pressed(g_host->user, static_cast<int32_t>(key_chord)) != 0;
}

bool Shortcut(ImGuiKeyChord key_chord, ImGuiInputFlags flags)
{
    return g_ui != nullptr && g_ui->shortcut(g_host->user, static_cast<int32_t>(key_chord), static_cast<int32_t>(flags)) != 0;
}
}  // namespace ImGui
