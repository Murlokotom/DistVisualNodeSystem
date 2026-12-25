# The interactive demo: a display module plus the VisualNodeSystem plugin; no graphics header in the app.
set(DISTVNS_DISPLAY "glfw_gl3" CACHE STRING "Display module used by the node editor demo")
set(_display "DistImgui::imgui_display_${DISTVNS_DISPLAY}")
if(NOT TARGET ${_display})
    message(FATAL_ERROR "the installed package has no ${_display}; set DISTVNS_DISPLAY to a display module this composition provides")
endif()

add_executable(area_demo editor_demo/main.cpp)
target_include_directories(area_demo PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_compile_options(area_demo PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(area_demo PRIVATE
    ${_display}
    DistImgui::imgui_fonts_stb
    DistImgui::dist_imgui_widget_tunnel
    DistImgui::dist_imgui_loader
    DistImgui::dist_imgui_host_services)
add_dependencies(area_demo distimgui_visualnodesystem_plugin)
