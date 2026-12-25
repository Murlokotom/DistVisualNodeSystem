cmake_minimum_required(VERSION 3.20)
project(DistVisualNodeSystem VERSION 0.1.0 LANGUAGES CXX)

# VisualNodeSystem as an isolated distimgui widget plugin. The unmodified upstream sources are
# downloaded at configure time; the plugin compiles them against the host's Dear ImGui headers for
# types only and implements their Dear ImGui calls through the host UI tunnel (host services v5).
#
#   cmake -S . -B build -G Ninja -DDistImgui_DIR=<prefix>/lib/cmake/DistImgui
#   cmake --build build
#   ctest --test-dir build --output-on-failure

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(cmake/VendorVisualNodeSystem.cmake)
distvns_find_sources(DISTVNS_UPSTREAM_DIR)
message(STATUS "DistVisualNodeSystem: upstream sources at ${DISTVNS_UPSTREAM_DIR}")

find_package(DistImgui CONFIG REQUIRED)
get_filename_component(DistImgui_PREFIX "${DistImgui_DIR}/../../.." ABSOLUTE)
if(NOT DISTIMGUI_INCLUDE_DIR)
    set(DISTIMGUI_INCLUDE_DIR "${DistImgui_PREFIX}/include")
endif()
set(DISTVNS_BROKER_EXE "${DistImgui_PREFIX}/bin/distimgui_broker.exe" CACHE FILEPATH "distimgui broker executable")
if(NOT EXISTS "${DISTIMGUI_INCLUDE_DIR}/host/distimgui_host.h")
    message(FATAL_ERROR "distimgui headers not found at ${DISTIMGUI_INCLUDE_DIR}")
endif()
set(DISTIMGUICT_IMGUI_INCLUDE_DIR "${DISTIMGUI_INCLUDE_DIR}/third_party/imgui" CACHE PATH
    "Dear ImGui headers matching the host (types and enums only)")
if(NOT EXISTS "${DISTIMGUICT_IMGUI_INCLUDE_DIR}/imgui.h" OR NOT EXISTS "${DISTIMGUICT_IMGUI_INCLUDE_DIR}/imgui_internal.h")
    message(FATAL_ERROR "Dear ImGui headers not found at ${DISTIMGUICT_IMGUI_INCLUDE_DIR}")
endif()

option(DISTVNS_BUILD_TESTS "Build the node area smoke test" ON)
option(DISTVNS_BUILD_EXAMPLES "Build the interactive node area demo" ON)

add_subdirectory(src)
if(DISTVNS_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
if(DISTVNS_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()
