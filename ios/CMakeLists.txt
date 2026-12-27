cmake_minimum_required(VERSION 3.20)
project(ForgeIOS LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_compile_definitions(GLES_SILENCE_DEPRECATION GL_SILENCE_DEPRECATION)
add_compile_options(-Wno-deprecated-declarations)

set(FORGE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")

include(FetchContent)

set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON  CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_OPENGLES ON CACHE BOOL "" FORCE)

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

FetchContent_Declare(stb
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG        master
    GIT_SHALLOW    TRUE)

FetchContent_MakeAvailable(SDL3 imgui glm stb)

add_library(imgui_ios STATIC
    "${imgui_SOURCE_DIR}/imgui.cpp"
    "${imgui_SOURCE_DIR}/imgui_draw.cpp"
    "${imgui_SOURCE_DIR}/imgui_tables.cpp"
    "${imgui_SOURCE_DIR}/imgui_widgets.cpp"
    "${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp"
    "${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp"
)
target_include_directories(imgui_ios PUBLIC "${imgui_SOURCE_DIR}" "${imgui_SOURCE_DIR}/backends")
target_compile_definitions(imgui_ios PUBLIC IMGUI_IMPL_OPENGL_ES3 GL_SILENCE_DEPRECATION)
target_link_libraries(imgui_ios PUBLIC SDL3::SDL3)

set(FORGE_ENGINE_SRCS
    "${FORGE_ROOT}/engine/src/Scene.cpp"
    "${FORGE_ROOT}/engine/src/Renderer.cpp"
    "${FORGE_ROOT}/engine/src/Physics.cpp"
    "${FORGE_ROOT}/engine/src/Water.cpp"
    "${FORGE_ROOT}/engine/src/FluidSolver.cpp"
    "${FORGE_ROOT}/engine/src/Animation.cpp"
    "${FORGE_ROOT}/engine/src/Character.cpp"
    "${FORGE_ROOT}/engine/src/Picking.cpp"
    "${FORGE_ROOT}/engine/src/TextureGen.cpp"
    "${FORGE_ROOT}/engine/src/StbImpl.cpp"
)

add_library(forge_engine STATIC ${FORGE_ENGINE_SRCS})
target_include_directories(forge_engine PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/compat"
    "${FORGE_ROOT}/engine/include"
    "${FORGE_ROOT}/engine/src"
    "${glm_SOURCE_DIR}"
    "${stb_SOURCE_DIR}"
)
target_compile_definitions(forge_engine PUBLIC FORGE_IOS=1 GL_SILENCE_DEPRECATION)

set(IOS_FRAMEWORKS
    "-framework OpenGLES"
    "-framework QuartzCore"
    "-framework CoreGraphics"
    "-framework Foundation"
    "-framework UIKit"
    "-framework AudioToolbox"
    "-framework CoreAudio"
    "-framework AVFoundation"
    "-framework CoreMotion"
    "-framework GameController"
    "-framework CoreHaptics"
    "-framework Metal"
    "-framework CoreVideo"
)

function(add_forge_ios_app TARGET_NAME PLIST_IN IS_EDITOR)
    add_executable(${TARGET_NAME} MACOSX_BUNDLE src/main_ios.cpp)
    target_compile_definitions(${TARGET_NAME} PRIVATE
        FORGE_IOS=1
        GL_SILENCE_DEPRECATION
        $<$<BOOL:${IS_EDITOR}>:FORGE_EDITOR_MOBILE=1>
    )
    target_link_libraries(${TARGET_NAME} PRIVATE
        forge_engine
        imgui_ios
        SDL3::SDL3
        ${IOS_FRAMEWORKS}
    )
    set_target_properties(${TARGET_NAME} PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/${PLIST_IN}"
        XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
        XCODE_ATTRIBUTE_IPHONEOS_DEPLOYMENT_TARGET "13.0"
        XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED "NO"
        XCODE_ATTRIBUTE_CODE_SIGNING_REQUIRED "NO"
        XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY ""
        XCODE_ATTRIBUTE_ENABLE_BITCODE "NO"
    )
endfunction()

add_forge_ios_app(ForgePlayer Info_player.plist.in OFF)
add_forge_ios_app(ForgeEditor Info_editor.plist.in ON)
