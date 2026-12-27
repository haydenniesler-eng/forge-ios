#include <SDL3/SDL.h>
#include <glad/gl.h>

#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl3.h>

#include <stb_image.h>

#include "AppIcon.h"
#include "EditorUI.h"
#include "engine/GameLoop.h"

#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>

// ---- native file dialogs (results arrive on another thread; the main loop picks them up) ----
namespace {
struct DialogResult {
    std::mutex mutex;
    std::string kind, path;
    bool ready = false;
};
DialogResult g_dialog;
std::string g_pendingKind;   // kind of the dialog currently open (only one at a time)

void SDLCALL onDialogDone(void*, const char* const* files, int) {
    if (!files || !files[0]) return;   // cancelled or failed
    std::lock_guard<std::mutex> lock(g_dialog.mutex);
    g_dialog.kind = g_pendingKind;
    g_dialog.path = files[0];
    g_dialog.ready = true;
}

void openDialog(SDL_Window* window, const std::string& kind) {
    static const SDL_DialogFileFilter meshFilters[]  = {{"3D models (.obj)", "obj"}, {"All files", "*"}};
    static const SDL_DialogFileFilter imageFilters[] = {{"Images", "png;jpg;jpeg;bmp;tga"}, {"All files", "*"}};
    static const SDL_DialogFileFilter sceneFilters[] = {{"Forge scenes", "forge"}, {"All files", "*"}};
    g_pendingKind = kind;
    if (kind == "mesh")            SDL_ShowOpenFileDialog(onDialogDone, nullptr, window, meshFilters, 2, nullptr, false);
    else if (kind == "texture" || kind == "normal" || kind == "roughness" || kind == "face")
                                   SDL_ShowOpenFileDialog(onDialogDone, nullptr, window, imageFilters, 2, nullptr, false);
    else if (kind == "scene-open") SDL_ShowOpenFileDialog(onDialogDone, nullptr, window, sceneFilters, 2, nullptr, false);
    else if (kind == "scene-save") SDL_ShowSaveFileDialog(onDialogDone, nullptr, window, sceneFilters, 2, "scene.forge");
}
} // namespace

int main(int, char**) {
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    // OpenGL 3.3 core (WebGL2-compatible feature set to keep the web port easy later).
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
#ifdef __APPLE__
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
#endif
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);

    SDL_Window* window = SDL_CreateWindow("Forge Editor", 1600, 900,
        SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
    if (!window) {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GLContext gl = SDL_GL_CreateContext(window);
    if (!gl) {
        std::fprintf(stderr, "SDL_GL_CreateContext failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_MakeCurrent(window, gl);

    // Window / taskbar icon
    {
        int iw = 0, ih = 0, in = 0;
        unsigned char* pixels = stbi_load_from_memory(kAppIconPng, (int)kAppIconPngSize, &iw, &ih, &in, 4);
        if (pixels) {
            if (SDL_Surface* icon = SDL_CreateSurfaceFrom(iw, ih, SDL_PIXELFORMAT_RGBA32, pixels, iw * 4)) {
                SDL_SetWindowIcon(window, icon);
                SDL_DestroySurface(icon);
            }
            stbi_image_free(pixels);
        }
    }
    if (!gladLoadGL((GLADloadfunc)SDL_GL_GetProcAddress)) {
        std::fprintf(stderr, "Failed to load OpenGL functions.\n");
        return 1;
    }
    SDL_GL_SetSwapInterval(1);   // vsync
    SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    SDL_ShowWindow(window);

    // Dear ImGui with docking enabled
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;   // no keyboard nav: Space must not press buttons while playing
    io.IniFilename = "editor_layout.ini";   // panel sizes persist between runs

    // Windows reports pixels (scale = display scale); macOS reports points (scale cancels out).
    float uiScale = SDL_GetWindowDisplayScale(window) / SDL_GetWindowPixelDensity(window);
    if (uiScale <= 0.f) uiScale = 1.f;
    io.FontGlobalScale = uiScale;

    editor::EditorUI ui;
    ui.applyTheme(uiScale);
    ui.init();

    // Looking around: lock + hide the mouse, and put the cursor back where it was when the button is released.
    float savedMouseX = 0.f, savedMouseY = 0.f;
    bool g_mouseCaptured = false;
    ui.onMouseCapture = [&](bool capture) {
        if (capture) {
            SDL_GetMouseState(&savedMouseX, &savedMouseY);
            g_mouseCaptured = SDL_SetWindowRelativeMouseMode(window, true);
            if (g_mouseCaptured) ImGui::GetIO().AddMousePosEvent(-1e6f, -1e6f);
            return g_mouseCaptured;
        }
        g_mouseCaptured = false;
        SDL_SetWindowRelativeMouseMode(window, false);
        SDL_WarpMouseInWindow(window, savedMouseX, savedMouseY);
        ImGui::GetIO().AddMousePosEvent(savedMouseX, savedMouseY);
        return true;
    };
    ui.onBrowse = [&](const std::string& kind) { openDialog(window, kind); };

    ImGui_ImplSDL3_InitForOpenGL(window, gl);
    ImGui_ImplOpenGL3_Init("#version 330 core");

    if (const char* openAtStart = std::getenv("FORGE_OPEN")) ui.fileChosen("scene-open", openAtStart);   // handy for testing

    // The game loop: Input -> Update -> Audio -> Render
    engine::GameLoop loop;

    loop.onInput = [&] {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            ImGui_ImplSDL3_ProcessEvent(&e);
            if (g_mouseCaptured && e.type == SDL_EVENT_MOUSE_MOTION) ImGui::GetIO().AddMousePosEvent(-1e6f, -1e6f);
            if (e.type == SDL_EVENT_MOUSE_MOTION) ui.addMouseDelta(e.motion.xrel, e.motion.yrel);
            if (e.type == SDL_EVENT_QUIT ||
                (e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && e.window.windowID == SDL_GetWindowID(window)))
                loop.stop();
        }
        if (ui.wantsQuit()) loop.stop();

        std::string kind, path;
        {
            std::lock_guard<std::mutex> lock(g_dialog.mutex);
            if (g_dialog.ready) { kind = g_dialog.kind; path = g_dialog.path; g_dialog.ready = false; }
        }
        if (!kind.empty()) ui.fileChosen(kind, path);
    };

    loop.onUpdate = [&](double dt) {
        ui.update(dt);   // physics runs here while playing
    };

    loop.onAudio = [&](double /*dt*/) {
        // Phase 7: audio system.
    };

    loop.onRender = [&](double /*alpha*/) {
        if (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) {
            SDL_Delay(10);
            return;
        }
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();

        ui.draw();

        ImGui::Render();
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(window, &w, &h);
        glViewport(0, 0, w, h);
        glClearColor(0.075f, 0.078f, 0.086f, 1.f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        SDL_GL_SwapWindow(window);
    };

    loop.run();

    ui.shutdown();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    SDL_GL_DestroyContext(gl);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
