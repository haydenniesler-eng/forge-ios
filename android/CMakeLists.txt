cmake_minimum_required(VERSION 3.18)
project(forge_mobile_android LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(FORGE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")
set(GLM_DIR "${FORGE_ROOT}/build/_deps/glm-src")
set(IMGUI_DIR "${FORGE_ROOT}/build/_deps/imgui-src")
set(STB_DIR "${FORGE_ROOT}/build/_deps/stb-src")
set(GLUE_DIR "${ANDROID_NDK}/sources/android/native_app_glue")

add_library(native_app_glue STATIC "${GLUE_DIR}/android_native_app_glue.c")
target_include_directories(native_app_glue PUBLIC "${GLUE_DIR}")

add_library(imgui_android STATIC
    "${IMGUI_DIR}/imgui.cpp"
    "${IMGUI_DIR}/imgui_draw.cpp"
    "${IMGUI_DIR}/imgui_tables.cpp"
    "${IMGUI_DIR}/imgui_widgets.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_android.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp"
)
target_include_directories(imgui_android PUBLIC "${IMGUI_DIR}" "${IMGUI_DIR}/backends")
target_compile_definitions(imgui_android PUBLIC IMGUI_IMPL_OPENGL_ES3)

set(FORGE_ENGINE_SRCS
    "${FORGE_ROOT}/engine/src/Scene.cpp"
    "${FORGE_ROOT}/engine/src/Renderer.cpp"
    "${FORGE_ROOT}/engine/src/Physics.cpp"
    "${FORGE_ROOT}/engine/src/Water.cpp"
    "${FORGE_ROOT}/engine/src/FluidSolver.cpp"
    "${FORGE_ROOT}/engine/src/Animation.cpp"
    "${FORGE_ROOT}/engine/src/Character.cpp"
    "${FORGE_ROOT}/engine/src/Picking.cpp"
    "${FORGE_ROOT}/engine/src/StbImpl.cpp"
)

add_library(forge_engine STATIC ${FORGE_ENGINE_SRCS})
target_include_directories(forge_engine PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/compat"
    "${FORGE_ROOT}/engine/include"
    "${FORGE_ROOT}/engine/src"
    "${GLM_DIR}"
    "${STB_DIR}"
)

set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -u ANativeActivity_onCreate")

# 1. Forge Player Mobile
add_library(forge_player SHARED src/main_android.cpp)
target_include_directories(forge_player PRIVATE "${GLUE_DIR}")
target_link_libraries(forge_player forge_engine native_app_glue imgui_android android log EGL GLESv3)

# 2. Forge Editor Mobile
add_library(forge_editor SHARED src/main_android.cpp)
target_compile_definitions(forge_editor PRIVATE FORGE_EDITOR_MOBILE=1)
target_include_directories(forge_editor PRIVATE "${GLUE_DIR}")
target_link_libraries(forge_editor forge_engine native_app_glue imgui_android android log EGL GLESv3)
