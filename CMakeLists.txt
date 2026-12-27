cmake_minimum_required(VERSION 3.20)
project(Forge LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(FetchContent)

# ---- Dependencies (downloaded at configure time) ---------------------------
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON  CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)

FetchContent_Declare(SDL3
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG        release-3.2.10
    GIT_SHALLOW    TRUE)

FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG        v1.91.9-docking
    GIT_SHALLOW    TRUE)

FetchContent_Declare(glm
    GIT_REPOSITORY https://github.com/g-truc/glm.git
    GIT_TAG        1.0.1
    GIT_SHALLOW    TRUE)

FetchContent_Declare(lua
    GIT_REPOSITORY https://github.com/lua/lua.git
    GIT_TAG        v5.4.7
    GIT_SHALLOW    TRUE)

FetchContent_Declare(json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG        v3.11.3
    GIT_SHALLOW    TRUE)

FetchContent_Declare(stb
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG        master
    GIT_SHALLOW    TRUE)

set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(SDL3 imgui glm json stb lua)

# Lua has no CMake build of its own: compile its sources (not the command-line programs) as a library
file(GLOB LUA_SOURCES ${lua_SOURCE_DIR}/*.c)
list(FILTER LUA_SOURCES EXCLUDE REGEX "/(lua|luac|onelua|ltests)\\.c$")
add_library(lua_lib STATIC ${LUA_SOURCES})
target_include_directories(lua_lib PUBLIC ${lua_SOURCE_DIR})
set_target_properties(lua_lib PROPERTIES C_STANDARD 99)
if(NOT WIN32)
    target_compile_definitions(lua_lib PRIVATE LUA_USE_POSIX)
endif()

find_package(OpenGL REQUIRED)

add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/imgui_demo.cpp
    ${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp)
target_include_directories(imgui PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends ${imgui_SOURCE_DIR}/misc/cpp)
target_link_libraries(imgui PUBLIC SDL3::SDL3 OpenGL::GL)

# ---- Engine runtime (no UI, no windowing) ----------------------------------
add_library(glad STATIC third_party/glad/src/gl.c)
target_include_directories(glad PUBLIC third_party/glad/include)

add_library(engine_core STATIC
    engine/src/GameLoop.cpp
    engine/src/Scene.cpp
    engine/src/Renderer.cpp
    engine/src/Physics.cpp
    engine/src/Water.cpp
    engine/src/FluidSolver.cpp
    engine/src/Picking.cpp
    engine/src/MeshImport.cpp
    engine/src/Animation.cpp
    engine/src/Character.cpp
    engine/src/Serialization.cpp
    engine/src/TextureGen.cpp
    engine/src/Script.cpp
    engine/src/StbImpl.cpp)
target_include_directories(engine_core PUBLIC engine/include)
target_include_directories(engine_core PRIVATE ${stb_SOURCE_DIR})
target_link_libraries(engine_core PUBLIC glad glm::glm nlohmann_json::nlohmann_json lua_lib)

# ---- Editor application ----------------------------------------------------
set(FORGE_EDITOR_SOURCES editor/src/main.cpp editor/src/EditorUI.cpp)
if(WIN32)
    enable_language(RC)
    configure_file(editor/forge.rc.in ${CMAKE_BINARY_DIR}/forge.rc @ONLY)
    list(APPEND FORGE_EDITOR_SOURCES ${CMAKE_BINARY_DIR}/forge.rc)
endif()
add_executable(forge_editor ${FORGE_EDITOR_SOURCES})
target_include_directories(forge_editor PRIVATE ${stb_SOURCE_DIR})
target_link_libraries(forge_editor PRIVATE engine_core imgui)
if(MSVC)
    target_compile_options(forge_editor PRIVATE /W4)
else()
    target_compile_options(forge_editor PRIVATE -Wall -Wextra)
endif()

# ---- Standalone Player client (Roblox Player-style, zero editor tools + multiplayer) ----

set(FORGE_PLAYER_SOURCES player/src/main.cpp)
if(WIN32)
list(APPEND FORGE_PLAYER_SOURCES ${CMAKE_BINARY_DIR}/forge.rc)
endif()
add_executable(forge_player ${FORGE_PLAYER_SOURCES})
target_include_directories(forge_player PRIVATE editor/src ${stb_SOURCE_DIR})
target_link_libraries(forge_player PRIVATE engine_core imgui)
if(WIN32)
target_link_libraries(forge_player PRIVATE ws2_32)
endif()
if(MSVC)
target_compile_options(forge_player PRIVATE /W4)
else()
target_compile_options(forge_player PRIVATE -Wall -Wextra)
endif()

# ---- Mobile Emulator client (touch UI + rotatable phone/tablet bezel) ----
set(FORGE_MOBILE_SOURCES mobile/src/main.cpp)
if(WIN32)
    list(APPEND FORGE_MOBILE_SOURCES ${CMAKE_BINARY_DIR}/forge.rc)
endif()
add_executable(forge_mobile ${FORGE_MOBILE_SOURCES})
target_include_directories(forge_mobile PRIVATE editor/src ${stb_SOURCE_DIR})
target_link_libraries(forge_mobile PRIVATE engine_core imgui)
if(MSVC)
    target_compile_options(forge_mobile PRIVATE /W4)
else()
    target_compile_options(forge_mobile PRIVATE -Wall -Wextra)
endif()
