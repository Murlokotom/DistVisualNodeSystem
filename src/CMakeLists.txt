# Generate the version header at configure time into the build tree (the downloaded upstream tree
# stays unmodified).
set(DISTVNS_GENERATED_DIR "${CMAKE_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${DISTVNS_GENERATED_DIR}/VersionInfo")
execute_process(
    COMMAND ${CMAKE_COMMAND}
        -D PROJECT_VERSION_PREFIX=VISUAL_NODE_SYSTEM_
        -D PROJECT_VERSION_MAJOR=0
        -D PROJECT_VERSION_MINOR=5
        -D PROJECT_VERSION_PATCH=0
        -D PROJECT_VERSION_SUFFIX=WIP
        -D PROJECT_VERSION_DIR=${DISTVNS_GENERATED_DIR}/VersionInfo
        -D PROJECT_VERSION_TEMPLATE_DIR=${DISTVNS_UPSTREAM_DIR}/VersionInfo
        -D CMAKE_DISABLE_FIND_PACKAGE_Git=ON
        -P ${DISTVNS_UPSTREAM_DIR}/VersionInfo/UpdateProjectVersion.cmake
    RESULT_VARIABLE DISTVNS_VERSION_RESULT)
if(NOT DISTVNS_VERSION_RESULT EQUAL 0)
    message(FATAL_ERROR "DistVisualNodeSystem: failed to generate the VisualNodeSystem version header")
endif()

# The unmodified upstream library, compiled against the host's Dear ImGui headers. The same
# objects are linked into every plugin mode: in STATIC/SHARED their Dear ImGui calls resolve to
# the host runtime; in IPLUGIN they resolve to imgui_tunnel_shim.cpp.
set(DISTVNS_UPSTREAM_SOURCES
    "${DISTVNS_UPSTREAM_DIR}/VisualNodeSystem.cpp"
    "${DISTVNS_UPSTREAM_DIR}/GroupComment.cpp"
    "${DISTVNS_UPSTREAM_DIR}/VisualNodeFactory.cpp"
    "${DISTVNS_UPSTREAM_DIR}/VisualNode.cpp"
    "${DISTVNS_UPSTREAM_DIR}/VisualNodeSocket.cpp"
    "${DISTVNS_UPSTREAM_DIR}/VisualNodeCore.cpp"
    "${DISTVNS_UPSTREAM_DIR}/SubSystems/TextInputPopup.cpp"
    "${DISTVNS_UPSTREAM_DIR}/SubSystems/VisualNodeArea/VisualNodeArea.cpp"
    "${DISTVNS_UPSTREAM_DIR}/SubSystems/VisualNodeArea/VisualNodeAreaLogic.cpp"
    "${DISTVNS_UPSTREAM_DIR}/SubSystems/VisualNodeArea/VisualNodeAreaInput.cpp"
    "${DISTVNS_UPSTREAM_DIR}/SubSystems/VisualNodeArea/VisualNodeAreaRendering.cpp"
    "${DISTVNS_UPSTREAM_DIR}/StandardNodes/BoundaryNodes/SocketMirrorNode.cpp"
    "${DISTVNS_UPSTREAM_DIR}/StandardNodes/BoundaryNodes/LinkNode/LinkNode.cpp"
    "${DISTVNS_UPSTREAM_DIR}/StandardNodes/BoundaryNodes/SubAreaNode/SubAreaNode.cpp"
    "${DISTVNS_UPSTREAM_DIR}/StandardNodes/BoundaryNodes/SubAreaNode/SubAreaInputNode.cpp"
    "${DISTVNS_UPSTREAM_DIR}/StandardNodes/BoundaryNodes/SubAreaNode/SubAreaOutputNode.cpp"
    "${DISTVNS_UPSTREAM_DIR}/ThirdParty/jsoncpp/json_reader.cpp"
    "${DISTVNS_UPSTREAM_DIR}/ThirdParty/jsoncpp/json_value.cpp"
    "${DISTVNS_UPSTREAM_DIR}/ThirdParty/jsoncpp/json_writer.cpp")
file(GLOB_RECURSE DISTVNS_EXECUTION_FLOW_SOURCES "${DISTVNS_UPSTREAM_DIR}/StandardNodes/ExecutionFlowNodes/*.cpp")
list(APPEND DISTVNS_UPSTREAM_SOURCES ${DISTVNS_EXECUTION_FLOW_SOURCES})
add_library(distvns_upstream OBJECT ${DISTVNS_UPSTREAM_SOURCES})
target_compile_definitions(distvns_upstream PUBLIC VISUAL_NODE_SYSTEM_BUILD_EXECUTION_FLOW_NODES)
target_link_libraries(distvns_upstream PUBLIC DistImgui::imgui_config)
target_include_directories(distvns_upstream PUBLIC
    "${DISTVNS_UPSTREAM_DIR}"
    "${DISTVNS_UPSTREAM_DIR}/ThirdParty"
    "${DISTVNS_UPSTREAM_DIR}/ThirdParty/jsoncpp"
    "${DISTVNS_UPSTREAM_DIR}/ThirdParty/stduuid"
    "${DISTVNS_UPSTREAM_DIR}/ThirdParty/glm"
    "${DISTVNS_GENERATED_DIR}"
    "${DISTIMGUICT_IMGUI_INCLUDE_DIR}"
    "${DISTIMGUI_INCLUDE_DIR}")
set_target_properties(distvns_upstream PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_VISIBILITY_PRESET default
    VISIBILITY_INLINES_HIDDEN OFF
    POSITION_INDEPENDENT_CODE ON)

set(DISTVNS_PLUGIN_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/plugin.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/stb_image_impl.cpp"
    $<TARGET_OBJECTS:distvns_upstream>)

function(distimgui_vns_configure_target target direct)
    if(direct)
        target_include_directories(${target} PUBLIC
            "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>"
            "$<BUILD_INTERFACE:${DISTVNS_UPSTREAM_DIR}>"
            "$<BUILD_INTERFACE:${DISTVNS_UPSTREAM_DIR}/ThirdParty>"
            "$<BUILD_INTERFACE:${DISTVNS_UPSTREAM_DIR}/ThirdParty/stduuid>"
            "$<BUILD_INTERFACE:${DISTVNS_GENERATED_DIR}>"
            "$<INSTALL_INTERFACE:include>"
            "$<INSTALL_INTERFACE:include/VisualNodeSystem>"
            "$<INSTALL_INTERFACE:include/VisualNodeSystem/ThirdParty>"
            "$<INSTALL_INTERFACE:include/VisualNodeSystem/ThirdParty/stduuid>")
    else()
        target_include_directories(${target} PUBLIC
            "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>"
            "$<INSTALL_INTERFACE:include>")
    endif()
    target_include_directories(${target} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${PROJECT_SOURCE_DIR}/third_party"
        "${DISTIMGUI_INCLUDE_DIR}"
        "${DISTIMGUICT_IMGUI_INCLUDE_DIR}"
        "${DISTVNS_UPSTREAM_DIR}"
        "${DISTVNS_UPSTREAM_DIR}/ThirdParty"
        "${DISTVNS_UPSTREAM_DIR}/ThirdParty/jsoncpp"
        "${DISTVNS_UPSTREAM_DIR}/ThirdParty/stduuid"
        "${DISTVNS_UPSTREAM_DIR}/ThirdParty/glm"
        "${DISTVNS_GENERATED_DIR}")
    target_compile_definitions(${target} PRIVATE
        IMGUI_DEFINE_MATH_OPERATORS
        VISUAL_NODE_SYSTEM_BUILD_EXECUTION_FLOW_NODES)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    target_link_libraries(${target} PUBLIC DistImgui::imgui_config)
    set_target_properties(${target} PROPERTIES
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON
        POSITION_INDEPENDENT_CODE ON)
endfunction()

if(STATIC)
    add_library(distimgui_visualnodesystem_static STATIC ${DISTVNS_PLUGIN_SOURCES})
    distimgui_vns_configure_target(distimgui_visualnodesystem_static TRUE)
    target_compile_definitions(distimgui_visualnodesystem_static PRIVATE
        DISTVISUALNODESYSTEM_STATIC=1 DISTVISUALNODESYSTEM_DIRECT=1)
    target_compile_definitions(distimgui_visualnodesystem_static PUBLIC DISTVISUALNODESYSTEM_STATIC=1 VISUAL_NODE_SYSTEM_BUILD_EXECUTION_FLOW_NODES)
    target_link_libraries(distimgui_visualnodesystem_static PUBLIC DistImgui::runtime ${DISTVNS_PLATFORM_LIBS})
    if(TARGET DistImgui::dist_imgui_host_services)
        target_link_libraries(distimgui_visualnodesystem_static PUBLIC DistImgui::dist_imgui_host_services)
    endif()
    set_target_properties(distimgui_visualnodesystem_static PROPERTIES
        CXX_STANDARD ${DISTVNS_DIRECT_CXX_STANDARD}
        CXX_STANDARD_REQUIRED ON
        OUTPUT_NAME distimgui_visualnodesystem_static
        EXPORT_NAME plugin_static)
endif()

if(SHARED)
    add_library(distimgui_visualnodesystem_shared SHARED ${DISTVNS_PLUGIN_SOURCES})
    distimgui_vns_configure_target(distimgui_visualnodesystem_shared TRUE)
    target_compile_definitions(distimgui_visualnodesystem_shared PRIVATE
        DISTVISUALNODESYSTEM_SHARED=1 DISTVISUALNODESYSTEM_DIRECT=1)
    target_compile_definitions(distimgui_visualnodesystem_shared PUBLIC DISTVISUALNODESYSTEM_SHARED=1 VISUAL_NODE_SYSTEM_BUILD_EXECUTION_FLOW_NODES)
    target_link_libraries(distimgui_visualnodesystem_shared PUBLIC DistImgui::runtime PRIVATE ${DISTVNS_PLATFORM_LIBS})
    if(TARGET DistImgui::dist_imgui_host_services)
        target_link_libraries(distimgui_visualnodesystem_shared PUBLIC DistImgui::dist_imgui_host_services)
    endif()
    set_target_properties(distimgui_visualnodesystem_shared PROPERTIES
        CXX_VISIBILITY_PRESET default
        VISIBILITY_INLINES_HIDDEN OFF)
    if(WIN32)
        target_link_options(distimgui_visualnodesystem_shared PRIVATE
            -Wl,--export-all-symbols -Wl,--enable-runtime-pseudo-reloc)
    else()
        target_link_options(distimgui_visualnodesystem_shared PRIVATE -Wl,-z,defs)
    endif()
    set_target_properties(distimgui_visualnodesystem_shared PROPERTIES
        CXX_STANDARD ${DISTVNS_DIRECT_CXX_STANDARD}
        CXX_STANDARD_REQUIRED ON
        OUTPUT_NAME distimgui_visualnodesystem_shared
        EXPORT_NAME plugin_shared)
endif()

if(IPLUGIN)
    add_library(distimgui_visualnodesystem_iplugin SHARED
        ${DISTVNS_PLUGIN_SOURCES}
        "${CMAKE_CURRENT_SOURCE_DIR}/imgui_tunnel_shim.cpp")
    distimgui_vns_configure_target(distimgui_visualnodesystem_iplugin FALSE)
    target_compile_definitions(distimgui_visualnodesystem_iplugin PRIVATE DISTVISUALNODESYSTEM_IPLUGIN=1)
    if(UNIX AND NOT APPLE)
        # The isolated plugin resolves clipboard access through the UI tunnel; hidden Xlib stubs
        # keep the fallback branches linkable without an external libX11 dependency.
        target_sources(distimgui_visualnodesystem_iplugin PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/x11_stubs.cpp")
        if(X11_INCLUDE_DIR)
            target_include_directories(distimgui_visualnodesystem_iplugin PRIVATE "${X11_INCLUDE_DIR}")
        endif()
    endif()
    target_compile_definitions(distimgui_visualnodesystem_iplugin INTERFACE DISTVISUALNODESYSTEM_IPLUGIN=1)
    if(WIN32)
        # Isolated plugin: statically link the C/C++ runtime and winpthread into the DLL.
        target_link_options(distimgui_visualnodesystem_iplugin PRIVATE
            -static -Wl,--no-undefined -Wl,--exclude-libs,ALL -Wl,--enable-runtime-pseudo-reloc)
    else()
        target_link_options(distimgui_visualnodesystem_iplugin PRIVATE
            -static-libgcc -static-libstdc++ -Wl,-z,defs -Wl,--exclude-libs,ALL)
    endif()
    set_target_properties(distimgui_visualnodesystem_iplugin PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED ON
        OUTPUT_NAME distimgui_visualnodesystem_iplugin
        EXPORT_NAME plugin_iplugin)
endif()

