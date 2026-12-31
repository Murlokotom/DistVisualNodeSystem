# Tests in every enabled plugin mode. STATIC and SHARED link the plugin directly; IPLUGIN loads
# the isolated DLL through distimgui's loader and UI tunnel. A parity test compares the results of
# all modes; broker and isolation tests apply to IPLUGIN only.

find_package(Python3 COMPONENTS Interpreter)

function(distimgui_vns_test_target target plugin_target is_iplugin)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    distimgui_copy_prefix_dlls(${target})
    target_link_libraries(${target} PRIVATE
        ${plugin_target}
        DistImgui::runtime
        DistImgui::imgui_renderer_null
        DistImgui::imgui_fonts_stb
        DistImgui::imgui_fonts_freetype)
    if(is_iplugin)
        target_link_libraries(${target} PRIVATE
            DistImgui::dist_imgui_loader
            DistImgui::dist_imgui_host_services
            DistImgui::dist_imgui_widget_tunnel
            DistImgui::dist_imgui_abi)
        add_dependencies(${target} ${plugin_target})
        distimgui_copy_target_dll(${target} ${plugin_target})
    endif()
endfunction()

set(DISTVNS_PARITY_ARGS "")

if(STATIC)
    add_executable(area_smoke_static area_smoke/main.cpp)
    distimgui_vns_test_target(area_smoke_static distimgui_visualnodesystem_static FALSE)
    add_test(NAME area_smoke_static COMMAND area_smoke_static)
    list(APPEND DISTVNS_PARITY_ARGS --static-exe $<TARGET_FILE:area_smoke_static>)
    add_executable(area_upstream_static upstream_smoke/main.cpp)
    distimgui_vns_test_target(area_upstream_static distimgui_visualnodesystem_static FALSE)
    add_test(NAME area_upstream_static COMMAND area_upstream_static)
endif()
if(SHARED)
    add_executable(area_smoke_shared area_smoke/main.cpp)
    distimgui_vns_test_target(area_smoke_shared distimgui_visualnodesystem_shared FALSE)
    distimgui_copy_target_dll(area_smoke_shared distimgui_visualnodesystem_shared)
    add_test(NAME area_smoke_shared COMMAND area_smoke_shared)
    list(APPEND DISTVNS_PARITY_ARGS --shared-exe $<TARGET_FILE:area_smoke_shared>)
    add_executable(area_upstream_shared upstream_smoke/main.cpp)
    distimgui_vns_test_target(area_upstream_shared distimgui_visualnodesystem_shared FALSE)
    distimgui_copy_target_dll(area_upstream_shared distimgui_visualnodesystem_shared)
    add_test(NAME area_upstream_shared COMMAND area_upstream_shared)
endif()
if(IPLUGIN)
    add_executable(area_smoke_iplugin area_smoke/main.cpp)
    distimgui_vns_test_target(area_smoke_iplugin distimgui_visualnodesystem_iplugin TRUE)
    add_test(NAME area_smoke_iplugin
        COMMAND area_smoke_iplugin $<TARGET_FILE:distimgui_visualnodesystem_iplugin>)
    list(APPEND DISTVNS_PARITY_ARGS
        --iplugin-exe $<TARGET_FILE:area_smoke_iplugin>
        --iplugin-plugin $<TARGET_FILE:distimgui_visualnodesystem_iplugin>)

    find_program(DISTVNS_OBJDUMP NAMES objdump)
    if(Python3_Interpreter_FOUND AND DISTVNS_OBJDUMP)
        add_test(NAME area_no_host_imports
            COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/check_isolated.py"
                    --binary $<TARGET_FILE:distimgui_visualnodesystem_iplugin>
                    --objdump "${DISTVNS_OBJDUMP}"
                    --forbid imgui dist_imgui)
    endif()

    # Broker test: the same plugin in the broker process (Windows IPC, IPLUGIN mode only).
    if(WIN32 AND EXISTS "${DISTVNS_BROKER_EXE}")
        add_executable(area_broker_test broker_area/main.cpp)
        target_compile_options(area_broker_test PRIVATE -Wall -Wextra -Wpedantic)
        distimgui_copy_prefix_dlls(area_broker_test)
        target_link_libraries(area_broker_test PRIVATE
            DistImgui::runtime
            DistImgui::imgui_renderer_null
            DistImgui::imgui_fonts_stb
            DistImgui::imgui_fonts_freetype
            DistImgui::dist_imgui_host_services
            DistImgui::dist_imgui_broker_client
            DistImgui::dist_imgui_widget_tunnel
            DistImgui::dist_imgui_abi)
        add_dependencies(area_broker_test distimgui_visualnodesystem_iplugin)
        distimgui_copy_target_dll(area_broker_test distimgui_visualnodesystem_iplugin)
        add_test(NAME area_broker
            COMMAND area_broker_test "${DISTVNS_BROKER_EXE}" $<TARGET_FILE:distimgui_visualnodesystem_iplugin>)
    endif()
endif()

set(_mode_count 0)
if(STATIC)
    math(EXPR _mode_count "${_mode_count} + 1")
endif()
if(SHARED)
    math(EXPR _mode_count "${_mode_count} + 1")
endif()
if(IPLUGIN)
    math(EXPR _mode_count "${_mode_count} + 1")
endif()
if(Python3_Interpreter_FOUND AND _mode_count GREATER 1)
    add_test(NAME area_mode_parity
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/check_parity.py"
                ${DISTVNS_PARITY_ARGS})
endif()
