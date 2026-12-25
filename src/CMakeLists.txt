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

# The unmodified upstream library, compiled against the host's Dear ImGui headers for types only.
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
add_library(distvns_upstream STATIC ${DISTVNS_UPSTREAM_SOURCES})
target_compile_definitions(distvns_upstream PUBLIC VISUAL_NODE_SYSTEM_BUILD_EXECUTION_FLOW_NODES)
target_include_directories(distvns_upstream PUBLIC
    "${DISTVNS_UPSTREAM_DIR}"
    "${DISTVNS_UPSTREAM_DIR}/ThirdParty"
    "${DISTVNS_UPSTREAM_DIR}/ThirdParty/stduuid"
    "${DISTVNS_UPSTREAM_DIR}/ThirdParty/glm"
    "${DISTVNS_GENERATED_DIR}"
    "${DISTIMGUICT_IMGUI_INCLUDE_DIR}"
    "${DISTIMGUI_INCLUDE_DIR}")
set_target_properties(distvns_upstream PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    POSITION_INDEPENDENT_CODE ON)

# The plugin: tunnel adapters plus the Dear ImGui API adapter over the host UI tunnel. No Dear ImGui
# source is compiled or linked here.
add_library(distimgui_visualnodesystem_plugin SHARED
    plugin.cpp
    imgui_tunnel_shim.cpp
    stb_image_impl.cpp)
target_include_directories(distimgui_visualnodesystem_plugin PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${PROJECT_SOURCE_DIR}/third_party"
    "${DISTIMGUI_INCLUDE_DIR}"
    "${DISTIMGUICT_IMGUI_INCLUDE_DIR}"
    "${DISTVNS_UPSTREAM_DIR}"
    "${DISTVNS_UPSTREAM_DIR}/ThirdParty/stduuid"
    "${DISTVNS_GENERATED_DIR}")
target_compile_definitions(distimgui_visualnodesystem_plugin PRIVATE IMGUI_DEFINE_MATH_OPERATORS)
target_compile_options(distimgui_visualnodesystem_plugin PRIVATE -Wall -Wextra -Wpedantic)
set_target_properties(distimgui_visualnodesystem_plugin PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    POSITION_INDEPENDENT_CODE ON)
target_link_libraries(distimgui_visualnodesystem_plugin PRIVATE distvns_upstream)
if(WIN32)
    target_link_options(distimgui_visualnodesystem_plugin PRIVATE
        -static-libgcc -static-libstdc++
        -Wl,--no-undefined
        -Wl,--exclude-libs,ALL
        -Wl,--enable-runtime-pseudo-reloc)
else()
    target_link_options(distimgui_visualnodesystem_plugin PRIVATE
        -static-libgcc -static-libstdc++
        -Wl,-z,defs
        -Wl,--exclude-libs,ALL)
endif()
