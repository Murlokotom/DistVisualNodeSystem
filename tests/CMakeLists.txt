# The smoke test drives the plugin through the free functions in visualnodesystem.hpp.
add_executable(area_smoke_test area_smoke/main.cpp)
target_compile_options(area_smoke_test PRIVATE -Wall -Wextra -Wpedantic)
target_include_directories(area_smoke_test PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(area_smoke_test PRIVATE
    DistImgui::imgui_core
    DistImgui::imgui_widgets
    DistImgui::imgui_fonts_stb
    DistImgui::imgui_renderer_null
    DistImgui::dist_imgui_loader
    DistImgui::dist_imgui_host_services
    DistImgui::dist_imgui_widget_tunnel
    DistImgui::dist_imgui_abi)
add_dependencies(area_smoke_test distimgui_visualnodesystem_plugin)
add_test(NAME area_smoke COMMAND area_smoke_test $<TARGET_FILE:distimgui_visualnodesystem_plugin>)

find_program(DISTVNS_PYTHON NAMES python python3)
find_program(DISTVNS_OBJDUMP NAMES objdump HINTS "C:/msys64/ucrt64/bin")
if(DISTVNS_PYTHON AND DISTVNS_OBJDUMP)
    add_test(NAME area_no_host_imports
        COMMAND "${DISTVNS_PYTHON}" "${PROJECT_SOURCE_DIR}/tools/check_isolated.py"
                --binary $<TARGET_FILE:distimgui_visualnodesystem_plugin>
                --objdump "${DISTVNS_OBJDUMP}"
                --forbid imgui dist_imgui)
endif()

# The same plugin in the broker process: the host talks to the plugin over shared memory and the
# plugin's Dear ImGui calls travel back to the host through the UI tunnel over IPC.
if(WIN32 AND EXISTS "${DISTVNS_BROKER_EXE}")
    add_executable(area_broker_test broker_area/main.cpp)
    target_compile_options(area_broker_test PRIVATE -Wall -Wextra -Wpedantic)
    target_include_directories(area_broker_test PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_link_libraries(area_broker_test PRIVATE
        DistImgui::imgui_core
        DistImgui::imgui_widgets
        DistImgui::imgui_fonts_stb
        DistImgui::imgui_renderer_null
        DistImgui::dist_imgui_host_services
        DistImgui::dist_imgui_broker_client
        DistImgui::dist_imgui_widget_tunnel
        DistImgui::dist_imgui_abi)
    add_dependencies(area_broker_test distimgui_visualnodesystem_plugin)
    add_test(NAME area_broker
        COMMAND area_broker_test "${DISTVNS_BROKER_EXE}" $<TARGET_FILE:distimgui_visualnodesystem_plugin>)
endif()
