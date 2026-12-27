// Forge Mobile — Real Desktop engine::Renderer running natively on Android OpenGL ES 3.0!
// Exact same volumetric clouds, recursive workspace reflections, Swash SWE water + ripples,
// 3D splash droplets, Snell's window, shadowed volumetric underwater god rays, bloom & lens flare as PC.

#include <android/log.h>
#include <android/native_window.h>
#include <android_native_app_glue.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>

#include <imgui.h>
#include <imgui_impl_android.h>
#include <imgui_impl_opengl3.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>
#include <vector>

#include <glm/glm.hpp>

#include "engine/Animation.h"
#include "engine/Camera.h"
#include "engine/Character.h"
#include "engine/Physics.h"
#include "engine/Renderer.h"
#include "engine/Scene.h"
#include "engine/Water.h"

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "ForgeMobile", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "ForgeMobile", __VA_ARGS__)

using namespace engine;

namespace {

struct AppState {
    android_app* app = nullptr;
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLSurface surface = EGL_NO_SURFACE;
    EGLContext context = EGL_NO_CONTEXT;
    int width = 0, height = 0;
    bool ready = false;
    bool imguiReady = false;

    Scene scene;
    Renderer renderer;
    PhysicsWorld physics;
    Camera camera;
    EntityId playerId = kNoEntity;
    CharacterState charSt;
    float orbitDist = 14.f;
    float waterTime = 0.f;
    std::vector<WaterImpulse> impulses;

    // UI & Settings matching PC Forge Player
    bool inGame = false;
    bool pauseOpen = false;
    int activeTab = 0;       // 0 Home, 1 Avatar, 2 Settings
    int graphicsQuality = 4; // 0 Low, 1 Medium, 2 High, 3 Best (Default PC), 4 PC Ultra (Full Desktop, No Limits)
    int graphicsEngine = 0;  // 0 OpenGL ES 3.0 (Exact PC), 1 Performance, 2 Compatibility
    float renderScale = 1.0f;
    float lookSens = 0.22f;
    float fov = 60.f;
    bool runToggle = false;
    glm::vec3 skin{0.92f, 0.75f, 0.62f};
    glm::vec3 shirt{0.18f, 0.48f, 0.90f};
    glm::vec3 pants{0.18f, 0.22f, 0.30f};

#ifdef FORGE_EDITOR_MOBILE
    bool isEditorPlaying = false;
    bool showInspector = true;
    int edTab = 0; // 0 Explorer/Props, 1 Lighting/Sky
    EntityId selectedId = kNoEntity;
    glm::vec3 editorCamPos{0.f, 11.f, 22.f};
    float editorCamYaw = 0.f;
    float editorCamPitch = -20.f;
    int flyUpId = -1;
    bool flyUp = false;
    int flyDownId = -1;
    bool flyDown = false;
#endif

    // Multi-touch state
    int stickId = -1;
    glm::vec2 stickOrigin{0.f};
    glm::vec2 stickVec{0.f};
    int lookId = -1;
    glm::vec2 lookLast{0.f};
    int jumpId = -1;
    bool jumpHeld = false;
    int diveId = -1;
    bool diveHeld = false;
};

void applyGraphics(AppState& s) {
    Environment& env = s.scene.environment;
    if (s.graphicsEngine == 2) {
        env.shadows = false; env.clouds = false; env.reflections = 0;
        env.caustics = false; env.bloom = false; env.waterInteraction = false;
        return;
    }
    if (s.graphicsEngine == 1) {
        env.shadows = true; env.shadowQuality = 0; env.shadowDistance = 36.f;
        env.clouds = true; env.cloudQuality = 0; env.reflections = 0;
        env.caustics = false; env.bloom = false; env.waterInteraction = true;
        return;
    }
    switch (s.graphicsQuality) {
        case 0: // Low
            env.shadows = false; env.clouds = false; env.reflections = 0;
            env.caustics = false; env.bloom = false; env.waterInteraction = false;
            break;
        case 1: // Medium
            env.shadows = true; env.shadowQuality = 0; env.shadowDistance = 36.f;
            env.clouds = true; env.cloudQuality = 0; env.reflections = 1;
            env.caustics = true; env.bloom = true; env.waterInteraction = true;
            break;
        case 2: // High
            env.shadows = true; env.shadowQuality = 1; env.shadowDistance = 48.f;
            env.clouds = true; env.cloudQuality = 1; env.reflections = 1;
            env.caustics = true; env.bloom = true; env.waterInteraction = true;
            break;
        case 3: // Best (Exact PC defaults)
            env.shadows = true; env.shadowQuality = 1; env.shadowDistance = 48.f;
            env.clouds = true; env.cloudQuality = 1; env.reflections = 1;
            env.caustics = true; env.bloom = true; env.waterInteraction = true;
            break;
        default: // 4 = PC Ultra (Full Desktop, No Limits!)
            env.shadows = true; env.shadowQuality = 2; env.shadowDistance = 80.f;
            env.clouds = true; env.cloudQuality = 2; env.reflections = 2;
            env.caustics = true; env.bloom = true; env.waterInteraction = true;
            break;
    }
}

void buildWorld(AppState& s, bool obby) {
    s.scene = Scene{};
    s.scene.environment.timeOfDay = 13.5f;
    s.scene.environment.animateTime = false;
    auto make = [&](const char* name, Shape sh, glm::vec3 pos, glm::vec3 scl, glm::vec3 col,
                    float metal = 0.f, float rough = 0.55f, bool anchored = true) -> EntityId {
        EntityId id = s.scene.create(name, sh, s.scene.root());
        Entity* e = s.scene.get(id);
        e->position = pos; e->scale = scl; e->color = col;
        e->metallic = metal; e->roughness = rough;
        e->anchored = anchored; e->collidable = (sh != Shape::Water);
        return id;
    };
    make("Seabed", Shape::Cube, {0.f, -10.f, 0.f}, {400.f, 1.f, 400.f}, {0.72f, 0.65f, 0.48f}, 0.f, 0.92f);
    make("Island", Shape::Cube, {0.f, 0.f, 0.f}, {32.f, 2.f, 32.f}, {0.82f, 0.78f, 0.66f}, 0.f, 0.85f);
    EntityId ocean = make("Ocean", Shape::Water, {0.f, 0.f, 0.f}, {400.f, 1.f, 400.f}, {0.02f, 0.20f, 0.30f}, 0.f, 0.08f);
    if (Entity* w = s.scene.get(ocean)) {
        w->waveHeight = 0.68f;
        w->waterChop = 1.35f;
        w->waterReflect = 1.15f;
        w->waterClarity = 12.f;
        w->waterRefract = 1.15f;
        w->waterFoam = 1.25f;
        w->waterRipple = 1.25f;
    }

    make("Gold",         Shape::Sphere,   {-7.f, 2.2f, -3.f}, {2.4f, 2.4f, 2.4f}, {1.00f, 0.80f, 0.32f}, 1.f, 0.14f);
    make("Chrome",       Shape::Sphere,   {-3.5f, 2.2f, -3.f}, {2.4f, 2.4f, 2.4f}, {0.95f, 0.95f, 0.98f}, 1.f, 0.06f);
    make("Plastic",      Shape::Sphere,   {0.f, 2.2f, -3.f}, {2.4f, 2.4f, 2.4f}, {0.90f, 0.22f, 0.22f}, 0.f, 0.25f);
    make("Brick Pillar", Shape::Cylinder, {8.f, 4.5f, -4.f}, {2.4f, 7.f, 2.4f}, {0.72f, 0.24f, 0.20f}, 0.f, 0.85f);
    {
        EntityId bp = s.scene.findByName(s.scene.root(), "Brick Pillar");
        if (Entity* be = s.scene.get(bp)) {
            Material bm;
            bm.name = "Red Brick";
            bm.color = {0.72f, 0.24f, 0.20f};
            bm.color2 = {0.78f, 0.76f, 0.72f};
            bm.pattern = 3; // procedural brick pattern (1=checker, 2=stripes, 3=bricks, 4=noise, 5=face)
            bm.roughness = 0.85f;
            be->material = s.scene.addMaterial(bm);
        }
    }
    EntityId ring = make("Gold Ring", Shape::Torus, {0.f, 3.2f, -9.f}, {5.f, 5.f, 5.f}, {1.00f, 0.77f, 0.34f}, 1.f, 0.2f);
    s.scene.get(ring)->rotation = {90.f, 0.f, 0.f};
    make("Crate",      Shape::Cube,   {4.f, 2.f, 6.f},  {2.f, 2.f, 2.f}, {0.48f, 0.30f, 0.15f}, 0.f, 0.65f, false);
    make("Beach Ball", Shape::Sphere, {-4.f, 2.f, 6.f}, {2.f, 2.f, 2.f}, {0.95f, 0.45f, 0.12f}, 0.f, 0.35f, false);

    if (obby) {
        for (int i = 0; i < 6; ++i) {
            make("Obby Step", Shape::Cube,
                 {-12.f + i * 4.5f, 1.8f + i * 1.3f, -13.f},
                 {3.2f, 0.6f, 3.2f},
                 {0.12f + 0.13f * i, 0.78f - 0.08f * i, 0.92f}, 0.f, 0.3f, true);
        }
    }

    s.playerId = createPlayer(s.scene, {0.f, 4.f, 8.f}, s.scene.root());
    if (Entity* pe = s.scene.get(s.playerId)) {
        pe->skinColor = s.skin; pe->shirtColor = s.shirt; pe->pantsColor = s.pants;
        applyPlayerColors(s.scene, s.playerId);
    }
#ifdef FORGE_EDITOR_MOBILE
    s.selectedId = s.scene.findByName(s.scene.root(), "Beach Ball");
    s.inGame = true;
    s.isEditorPlaying = false;
#endif
    s.charSt = CharacterState{};
    s.physics.reset();
    s.impulses.clear();
    applyGraphics(s);
    s.camera.yaw = 0.f; s.camera.pitch = -15.f; s.camera.fov = s.fov;
    s.orbitDist = 14.f;
}

void applyTheme(float uiScale) {
    ImGuiStyle& st = ImGui::GetStyle();
    st = ImGuiStyle();
    ImGui::StyleColorsDark();
    st.WindowRounding = 16.f;
    st.ChildRounding = 14.f;
    st.FrameRounding = 10.f;
    st.GrabRounding = 10.f;
    st.WindowPadding = ImVec2(18.f, 14.f);
    st.FramePadding = ImVec2(14.f, 10.f);
    st.ItemSpacing = ImVec2(12.f, 10.f);
    st.ScaleAllSizes(uiScale);
    ImVec4* c = st.Colors;
    c[ImGuiCol_WindowBg]      = ImVec4(0.067f, 0.075f, 0.094f, 0.96f);
    c[ImGuiCol_ChildBg]       = ImVec4(0.100f, 0.114f, 0.145f, 1.00f);
    c[ImGuiCol_Border]        = ImVec4(0.200f, 0.220f, 0.275f, 0.80f);
    c[ImGuiCol_FrameBg]       = ImVec4(0.135f, 0.155f, 0.195f, 1.00f);
    c[ImGuiCol_Button]        = ImVec4(0.155f, 0.175f, 0.225f, 1.00f);
    c[ImGuiCol_ButtonHovered] = ImVec4(0.220f, 0.250f, 0.315f, 1.00f);
    c[ImGuiCol_ButtonActive]  = ImVec4(0.000f, 0.720f, 0.440f, 1.00f);
    c[ImGuiCol_SliderGrab]    = ImVec4(0.000f, 0.780f, 0.480f, 1.00f);
}

bool initEGL(AppState& s) {
    const EGLint attribs[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
        EGL_DEPTH_SIZE, 24, EGL_NONE
    };
    s.display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    eglInitialize(s.display, nullptr, nullptr);
    EGLConfig cfg; EGLint nCfg = 0;
    eglChooseConfig(s.display, attribs, &cfg, 1, &nCfg);
    if (nCfg < 1) { LOGE("No ES3 EGL config"); return false; }
    const EGLint ctxAttr[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    s.context = eglCreateContext(s.display, cfg, EGL_NO_CONTEXT, ctxAttr);
    s.surface = eglCreateWindowSurface(s.display, cfg, s.app->window, nullptr);
    if (!eglMakeCurrent(s.display, s.surface, s.surface, s.context)) return false;
    eglQuerySurface(s.display, s.surface, EGL_WIDTH, &s.width);
    eglQuerySurface(s.display, s.surface, EGL_HEIGHT, &s.height);

    if (!s.renderer.init()) {
        LOGE("Renderer init errors: %s", s.renderer.error().c_str());
    } else if (!s.renderer.error().empty()) {
        LOGE("Renderer shader notes: %s", s.renderer.error().c_str());
    }
    buildWorld(s, false);

    if (!s.imguiReady) {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        const float uiScale = std::clamp((float)s.height / 480.f, 1.25f, 2.6f);
        io.FontGlobalScale = uiScale;
        applyTheme(uiScale);
        ImGui_ImplAndroid_Init(s.app->window);
        ImGui_ImplOpenGL3_Init("#version 300 es");
        s.imguiReady = true;
    }
    s.ready = true;
    LOGI("Forge Mobile (REAL PC Renderer) ready: %dx%d", s.width, s.height);
    return true;
}

void termEGL(AppState& s) {
    if (s.imguiReady) {
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplAndroid_Shutdown();
        ImGui::DestroyContext();
        s.imguiReady = false;
    }
    s.renderer.shutdown();
    if (s.display != EGL_NO_DISPLAY) {
        eglMakeCurrent(s.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (s.context != EGL_NO_CONTEXT) eglDestroyContext(s.display, s.context);
        if (s.surface != EGL_NO_SURFACE) eglDestroySurface(s.display, s.surface);
        eglTerminate(s.display);
    }
    s.display = EGL_NO_DISPLAY;
    s.context = EGL_NO_CONTEXT;
    s.surface = EGL_NO_SURFACE;
    s.ready = false;
}

void drawSettingsUI(AppState& s) {
    static const char* kQ[5] = {"Low (Fast)", "Medium (Balanced)", "High (Smooth)", "Best (Exact PC)", "PC Ultra (Full Desktop)"};
    ImGui::SetNextItemWidth(-1.f);
    if (ImGui::Combo("Graphics Quality", &s.graphicsQuality, kQ, 5)) {
        s.renderScale = (s.graphicsQuality == 0) ? 0.65f : (s.graphicsQuality == 1 ? 0.85f : 1.0f);
        applyGraphics(s);
    }
    static const char* kEng[3] = {"OpenGL ES 3.0 (Exact PC)", "Performance (High FPS)", "Compatibility (Low-End)"};
    ImGui::SetNextItemWidth(-1.f);
    if (ImGui::Combo("Graphics Engine", &s.graphicsEngine, kEng, 3)) {
        if (s.graphicsEngine == 2) s.renderScale = 0.65f;
        else if (s.graphicsEngine == 1) s.renderScale = 0.80f;
        else s.renderScale = 1.0f;
        applyGraphics(s);
    }
    if (s.graphicsQuality == 4 && s.graphicsEngine == 0) {
        ImGui::TextColored(ImVec4(0.0f, 0.85f, 0.52f, 1.f), "4096 shadows, high clouds, full-res reflections, caustics & bloom ON.");
    }
    if (!s.renderer.error().empty()) {
        ImGui::TextColored(ImVec4(1.f, 0.45f, 0.35f, 1.f), "Shader log: %s", s.renderer.error().c_str());
    }
    int rp = (int)std::round(s.renderScale * 100.f);
    ImGui::SetNextItemWidth(-1.f);
    if (ImGui::SliderInt("Resolution Scale", &rp, 50, 100, "%d%%")) s.renderScale = (float)rp / 100.f;
    ImGui::SetNextItemWidth(-1.f);
    ImGui::SliderFloat("Touch Sensitivity", &s.lookSens, 0.08f, 0.45f, "%.2f");
    ImGui::SetNextItemWidth(-1.f);
    ImGui::SliderFloat("Field of View", &s.fov, 55.f, 95.f, "%.0f deg");
}

void drawFrame(AppState& s, float dt) {
    if (!s.ready) return;

#ifdef FORGE_EDITOR_MOBILE
    const bool simActive = s.isEditorPlaying && !s.pauseOpen;
#else
    const bool simActive = s.inGame && !s.pauseOpen;
#endif
    if (simActive) {
        s.waterTime += dt;
        const float yawRad = glm::radians(s.camera.yaw);
        const glm::vec2 fwd(std::sin(yawRad), -std::cos(yawRad));
        const glm::vec2 right(std::cos(yawRad), std::sin(yawRad));
        glm::vec2 worldMv = right * s.stickVec.x + fwd * s.stickVec.y;
        if (glm::length(worldMv) > 1.f) worldMv = glm::normalize(worldMv);

        CharacterInput ci;
        ci.move = worldMv;
        ci.jump = s.jumpHeld;
        ci.dive = s.diveHeld;
        ci.run  = s.runToggle;
        ci.pitch = s.camera.pitch;
        ci.facingYaw = s.camera.yaw;
        stepCharacter(s.scene, s.playerId, s.charSt, ci, dt, s.waterTime, &s.impulses);
        s.physics.step(s.scene, dt, s.waterTime, &s.impulses);
    }

#ifdef FORGE_EDITOR_MOBILE
    if (!s.isEditorPlaying) {
        // Real free-fly Editor camera! Move with left thumbstick + Up/Down buttons, swipe open viewport to look.
        s.waterTime += dt * 0.65f;
        const float speed = 22.f;
        s.camera.yaw = s.editorCamYaw;
        s.camera.pitch = s.editorCamPitch;
        const glm::vec3 fwd = s.camera.forward();
        const glm::vec3 right = glm::normalize(glm::cross(fwd, glm::vec3(0, 1, 0)));
        s.editorCamPos += (fwd * s.stickVec.y + right * s.stickVec.x) * (speed * dt);
        if (s.flyUp)   s.editorCamPos.y += speed * 0.75f * dt;
        if (s.flyDown) s.editorCamPos.y -= speed * 0.75f * dt;
        s.camera.fov = s.fov;
        s.camera.position = s.editorCamPos;
    } else if (Entity* pe = s.scene.get(s.playerId)) {
        s.camera.fov = s.fov;
        s.camera.position = pe->position + glm::vec3(0.f, 2.2f, 0.f) - s.camera.forward() * s.orbitDist;
    }
#else
    if (Entity* pe = s.scene.get(s.playerId)) {
        s.camera.fov = s.fov;
        s.camera.position = pe->position + glm::vec3(0.f, 2.2f, 0.f) - s.camera.forward() * s.orbitDist;
    }
#endif

    // Render using Forge's REAL desktop Renderer (volumetric clouds, recursive reflections, ripples, splashes!)
    const int rw = std::max((int)(s.width * s.renderScale), 1);
    const int rh = std::max((int)(s.height * s.renderScale), 1);
    s.renderer.resize(rw, rh);
    s.renderer.render(s.scene, s.camera, s.waterTime, s.impulses);
    s.impulses.clear();

    // Present rendered texture + Dear ImGui Mobile UI
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, s.width, s.height);
    glClearColor(0.05f, 0.06f, 0.08f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT);

    if (s.imguiReady) {
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplAndroid_NewFrame();
        ImGui::NewFrame();
        const ImVec2 disp = ImGui::GetIO().DisplaySize;
        const float uis = ImGui::GetIO().FontGlobalScale;

        ImGui::GetBackgroundDrawList()->AddImage(
            (ImTextureID)(intptr_t)s.renderer.colorTexture(),
            ImVec2(0, 0), disp, ImVec2(0, 1), ImVec2(1, 0));

        if (!s.inGame) {
            ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0, 0), disp, IM_COL32(8, 10, 15, 185));
            const float navH = 56.f * uis;
            ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
            ImGui::SetNextWindowSize(ImVec2(disp.x, disp.y - navH));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
            ImGui::Begin("##MobHome", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove);
            ImGui::SetWindowFontScale(1.4f);
            ImGui::TextColored(ImVec4(0.00f, 0.85f, 0.52f, 1.f), "FORGE");
            ImGui::SameLine();
            ImGui::Text(s.activeTab == 0 ? "Home" : (s.activeTab == 1 ? "Avatar" : "Settings"));
            ImGui::SetWindowFontScale(1.0f);
            ImGui::Separator();
            ImGui::Spacing();

            if (s.activeTab == 0) {
                auto card = [&](const char* title, const char* desc, ImU32 col1, bool obby, int idx) {
                    ImGui::BeginChild(("##gc" + std::to_string(idx)).c_str(), ImVec2(-1.f, 98.f * uis), true);
                    ImVec2 cp = ImGui::GetCursorScreenPos();
                    float th = 68.f * uis;
                    ImGui::GetWindowDrawList()->AddRectFilled(cp, ImVec2(cp.x + th, cp.y + th), col1, 10.f);
                    ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + th + 14.f * uis, ImGui::GetCursorPosY() + 2.f * uis));
                    ImGui::Text("%s", title);
                    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + th + 14.f * uis);
                    ImGui::TextDisabled("%s", desc);
                    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + th + 14.f * uis);
                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.00f, 0.69f, 0.43f, 1.f));
                    if (ImGui::Button(("PLAY##" + std::to_string(idx)).c_str(), ImVec2(110.f * uis, 30.f * uis))) {
                        buildWorld(s, obby);
                        s.inGame = true;
                        s.pauseOpen = false;
                    }
                    ImGui::PopStyleColor();
                    ImGui::EndChild();
                    ImGui::Spacing();
                };
                card("Tropical Island Sandbox", "Exact PC renderer: clouds, reflections & dynamic water", IM_COL32(24, 148, 122, 255), false, 0);
                card("Sky Obby", "Jump across floating neon steps", IM_COL32(52, 118, 232, 255), true, 1);
            } else if (s.activeTab == 1) {
                ImGui::TextDisabled("CUSTOMIZE R6 AVATAR");
                ImGui::Spacing();
                bool ch = false;
                ch |= ImGui::ColorEdit3("Skin Tone", &s.skin.x);
                ch |= ImGui::ColorEdit3("Shirt Color", &s.shirt.x);
                ch |= ImGui::ColorEdit3("Pants Color", &s.pants.x);
                if (ch) {
                    if (Entity* pe = s.scene.get(s.playerId)) {
                        pe->skinColor = s.skin; pe->shirtColor = s.shirt; pe->pantsColor = s.pants;
                        applyPlayerColors(s.scene, s.playerId);
                    }
                }
            } else {
                drawSettingsUI(s);
            }
            ImGui::End();
            ImGui::PopStyleVar();

            ImGui::SetNextWindowPos(ImVec2(0, disp.y - navH), ImGuiCond_Always);
            ImGui::SetNextWindowSize(ImVec2(disp.x, navH));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
            ImGui::Begin("##MobNav", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar);
            const float bw = (disp.x - 40.f * uis) / 3.f;
            auto tab = [&](const char* name, int idx) {
                bool act = (s.activeTab == idx);
                ImGui::PushStyleColor(ImGuiCol_Button, act ? ImVec4(0.00f, 0.68f, 0.42f, 0.30f) : ImVec4(0, 0, 0, 0));
                if (ImGui::Button(name, ImVec2(bw, 36.f * uis))) s.activeTab = idx;
                ImGui::PopStyleColor();
            };
            tab("Home", 0); ImGui::SameLine(); tab("Avatar", 1); ImGui::SameLine(); tab("Settings", 2);
            ImGui::End();
            ImGui::PopStyleVar();
        } else {
#ifdef FORGE_EDITOR_MOBILE
            const bool showTouchControls = !s.pauseOpen;
#else
            const bool showTouchControls = !s.pauseOpen;
#endif
            ImDrawList* dl = ImGui::GetForegroundDrawList();
            if (showTouchControls) {
                const float pad = disp.y * 0.06f;
                const float stickR = disp.y * 0.145f;
                const ImVec2 stickC = (s.stickId >= 0) ? ImVec2(s.stickOrigin.x, s.stickOrigin.y) : ImVec2(pad + stickR, disp.y - pad - stickR);
                dl->AddCircleFilled(stickC, stickR, IM_COL32(15, 18, 24, 95), 36);
                dl->AddCircle(stickC, stickR, IM_COL32(255, 255, 255, 120), 36, 2.f);
                dl->AddCircleFilled(ImVec2(stickC.x + s.stickVec.x * stickR * 0.55f, stickC.y - s.stickVec.y * stickR * 0.55f),
                                    stickR * 0.42f, IM_COL32(255, 255, 255, s.stickId >= 0 ? 195 : 135), 28);

#ifdef FORGE_EDITOR_MOBILE
                if (s.isEditorPlaying) {
                    const float jumpR = disp.y * 0.115f;
                    const ImVec2 jumpC(disp.x - pad - jumpR, disp.y - pad - jumpR);
                    dl->AddCircleFilled(jumpC, jumpR, s.jumpHeld ? IM_COL32(0, 195, 118, 195) : IM_COL32(15, 18, 24, 120), 32);
                    dl->AddCircle(jumpC, jumpR, IM_COL32(255, 255, 255, 145), 32, 2.f);
                    ImVec2 jt = ImGui::CalcTextSize("JUMP");
                    dl->AddText(ImVec2(jumpC.x - jt.x * 0.5f, jumpC.y - jt.y * 0.5f), IM_COL32(255, 255, 255, 240), "JUMP");
                } else {
                    // Compact Up / Down fly buttons beside the thumbstick while editing
                    const float br = disp.y * 0.068f;
                    const ImVec2 upC(pad + stickR * 2.55f, disp.y - pad - br * 2.4f);
                    const ImVec2 dnC(pad + stickR * 2.55f, disp.y - pad - br * 0.8f);
                    dl->AddCircleFilled(upC, br, s.flyUp ? IM_COL32(0, 195, 118, 195) : IM_COL32(15, 18, 24, 130), 24);
                    dl->AddCircle(upC, br, IM_COL32(255, 255, 255, 135), 24, 1.5f);
                    ImVec2 ut = ImGui::CalcTextSize("UP");
                    dl->AddText(ImVec2(upC.x - ut.x * 0.5f, upC.y - ut.y * 0.5f), IM_COL32(255, 255, 255, 240), "UP");
                    dl->AddCircleFilled(dnC, br, s.flyDown ? IM_COL32(0, 195, 118, 195) : IM_COL32(15, 18, 24, 130), 24);
                    dl->AddCircle(dnC, br, IM_COL32(255, 255, 255, 135), 24, 1.5f);
                    ImVec2 dtTxt = ImGui::CalcTextSize("DN");
                    dl->AddText(ImVec2(dnC.x - dtTxt.x * 0.5f, dnC.y - dtTxt.y * 0.5f), IM_COL32(255, 255, 255, 240), "DN");
                }
#else
                const float jumpR = disp.y * 0.115f;
                const ImVec2 jumpC(disp.x - pad - jumpR, disp.y - pad - jumpR);
                dl->AddCircleFilled(jumpC, jumpR, s.jumpHeld ? IM_COL32(0, 195, 118, 195) : IM_COL32(15, 18, 24, 120), 32);
                dl->AddCircle(jumpC, jumpR, IM_COL32(255, 255, 255, 145), 32, 2.f);
                ImVec2 jt = ImGui::CalcTextSize("JUMP");
                dl->AddText(ImVec2(jumpC.x - jt.x * 0.5f, jumpC.y - jt.y * 0.5f), IM_COL32(255, 255, 255, 240), "JUMP");
#endif
            }

            ImGui::SetNextWindowPos(ImVec2(14.f, 14.f), ImGuiCond_Always);
            ImGui::Begin("##TopBtn", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoBackground);
#ifdef FORGE_EDITOR_MOBILE
            if (ImGui::Button(s.isEditorPlaying ? "Stop" : "Play", ImVec2(0.f, 34.f * uis))) s.isEditorPlaying = !s.isEditorPlaying;
            ImGui::SameLine();
            if (ImGui::Button(s.showInspector ? "Hide Panel" : "Inspector", ImVec2(0.f, 34.f * uis))) s.showInspector = !s.showInspector;
            ImGui::SameLine();
            if (ImGui::Button("Settings", ImVec2(0.f, 34.f * uis))) s.pauseOpen = !s.pauseOpen;
#else
            if (ImGui::Button("Menu", ImVec2(0.f, 34.f * uis))) s.pauseOpen = !s.pauseOpen;
#endif
            ImGui::End();

#ifdef FORGE_EDITOR_MOBILE
            if (s.showInspector && !s.isEditorPlaying && !s.pauseOpen) {
                const float pw = std::min(disp.x * 0.40f, 350.f * uis);
                ImGui::SetNextWindowPos(ImVec2(disp.x - pw - 10.f, 10.f), ImGuiCond_Always);
                ImGui::SetNextWindowSize(ImVec2(pw, disp.y - 20.f), ImGuiCond_Always);
                ImGui::Begin("##MobEdPanel", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove);
                ImGui::TextColored(ImVec4(0.00f, 0.85f, 0.52f, 1.f), "FORGE EDITOR");
                ImGui::SameLine(pw - 135.f * uis);
                if (ImGui::Button("Scene")) s.edTab = 0;
                ImGui::SameLine();
                if (ImGui::Button("Sky")) s.edTab = 1;
                ImGui::Separator();

                if (s.edTab == 0) {
                    // Add Shape toolbar
                    auto spawnShape = [&](const char* label, const char* nm, Shape sh, glm::vec3 pos, glm::vec3 scl, bool anch) {
                        if (ImGui::Button(label)) {
                            EntityId id = s.scene.create(nm, sh, s.scene.root());
                            if (Entity* ne = s.scene.get(id)) {
                                ne->position = pos; ne->scale = scl; ne->anchored = anch;
                                ne->collidable = (sh != Shape::Water);
                                s.selectedId = id;
                            }
                        }
                    };
                    spawnShape("+Cube",   "Part",     Shape::Cube,     {0,4,0}, {2,2,2},   false); ImGui::SameLine();
                    spawnShape("+Ball",   "Ball",     Shape::Sphere,   {0,5,0}, {2,2,2},   false); ImGui::SameLine();
                    spawnShape("+Cyl",    "Cylinder", Shape::Cylinder, {0,4,0}, {2,3,2},   false); ImGui::SameLine();
                    spawnShape("+Water",  "Water",    Shape::Water,    {0,0,0}, {24,1,24}, true);
                    spawnShape("+Cone",   "Cone",     Shape::Cone,     {0,4,0}, {2,3,2},   false); ImGui::SameLine();
                    spawnShape("+Torus",  "Torus",    Shape::Torus,    {0,4,0}, {3,3,3},   false); ImGui::SameLine();
                    spawnShape("+Wedge",  "Wedge",    Shape::Wedge,    {0,4,0}, {2,2,3},   false); ImGui::SameLine();
                    spawnShape("+Plane",  "Plane",    Shape::Plane,    {0,1.2f,0}, {8,1,8}, true);
                    ImGui::Separator();

                    ImGui::TextDisabled("EXPLORER");
                    ImGui::BeginChild("##MobExp", ImVec2(-1.f, disp.y * 0.22f), true);
                    s.scene.forEach([&](const Entity& e) {
                        if (e.id == s.scene.root() || e.parent != s.scene.root()) return;
                        if (ImGui::Selectable(e.name.c_str(), e.id == s.selectedId)) s.selectedId = e.id;
                    });
                    ImGui::EndChild();

                    if (Entity* sel = s.scene.get(s.selectedId)) {
                        if (ImGui::Button("Duplicate")) {
                            EntityId dup = s.scene.duplicate(sel->id);
                            if (Entity* de = s.scene.get(dup)) { de->position.x += 2.f; s.selectedId = dup; }
                        }
                        ImGui::SameLine();
                        if (sel->id != s.scene.root() && !sel->player) {
                            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.68f, 0.18f, 0.20f, 1.f));
                            if (ImGui::Button("Delete")) {
                                s.scene.destroy(sel->id);
                                s.selectedId = kNoEntity;
                                ImGui::PopStyleColor();
                                ImGui::End();
                                goto after_mob_ed;
                            }
                            ImGui::PopStyleColor();
                        }
                        ImGui::Separator();
                        char nbuf[64];
                        std::snprintf(nbuf, sizeof(nbuf), "%s", sel->name.c_str());
                        if (ImGui::InputText("Name", nbuf, sizeof(nbuf))) sel->name = nbuf;

                        if (ImGui::CollapsingHeader("Transform", ImGuiTreeNodeFlags_DefaultOpen)) {
                            ImGui::DragFloat3("Pos", &sel->position.x, 0.1f);
                            ImGui::DragFloat3("Rot", &sel->rotation.x, 1.f);
                            ImGui::DragFloat3("Scale", &sel->scale.x, 0.1f, 0.1f, 400.f);
                        }
                        if (ImGui::CollapsingHeader("Appearance", ImGuiTreeNodeFlags_DefaultOpen)) {
                            ImGui::ColorEdit3("Color", &sel->color.x);
                            ImGui::SliderFloat("Metal", &sel->metallic, 0.f, 1.f);
                            ImGui::SliderFloat("Rough", &sel->roughness, 0.04f, 1.f);
                            ImGui::SliderFloat("Transparency", &sel->transparency, 0.f, 1.f);
                            ImGui::SliderFloat("Emissive", &sel->emissive, 0.f, 5.f);
                            static const char* kPat[6] = {"None", "Checker", "Stripes", "Bricks", "Noise", "Face"};
                            Material* mat = s.scene.findMaterial(sel->material);
                            int curPat = mat ? mat->pattern : 0;
                            if (ImGui::Combo("Pattern", &curPat, kPat, 6)) {
                                if (curPat == 0) { sel->material = 0; }
                                else {
                                    Material nm;
                                    nm.name = kPat[curPat];
                                    nm.color = sel->color;
                                    nm.color2 = (curPat == 3) ? glm::vec3(0.78f, 0.76f, 0.72f) : glm::vec3(0.95f);
                                    nm.pattern = curPat;
                                    nm.roughness = sel->roughness;
                                    sel->material = s.scene.addMaterial(nm);
                                }
                            }
                            ImGui::Checkbox("Visible", &sel->visible);
                        }
                        if (ImGui::CollapsingHeader("Physics", ImGuiTreeNodeFlags_DefaultOpen)) {
                            ImGui::Checkbox("Anchored", &sel->anchored);
                            ImGui::Checkbox("Collidable", &sel->collidable);
                            ImGui::DragFloat("Mass", &sel->mass, 0.1f, 0.05f, 100.f);
                            ImGui::SliderFloat("Pushable", &sel->pushability, 0.f, 3.f);
                        }
                        if (sel->shape == Shape::Water && ImGui::CollapsingHeader("Water", ImGuiTreeNodeFlags_DefaultOpen)) {
                            ImGui::SliderFloat("Wave Height", &sel->waveHeight, 0.f, 3.f);
                            ImGui::SliderFloat("Choppiness", &sel->waterChop, 0.f, 2.5f);
                            ImGui::SliderFloat("Speed", &sel->waveSpeed, 0.f, 3.f);
                            ImGui::SliderFloat("Reflect", &sel->waterReflect, 0.f, 2.5f);
                            ImGui::SliderFloat("Clarity", &sel->waterClarity, 1.f, 40.f);
                            ImGui::SliderFloat("Refract", &sel->waterRefract, 0.f, 2.5f);
                            ImGui::SliderFloat("Foam", &sel->waterFoam, 0.f, 2.5f);
                            ImGui::SliderFloat("Ripples", &sel->waterRipple, 0.f, 3.f);
                            ImGui::ColorEdit3("Shallow", &sel->waterShallow.x);
                            ImGui::Checkbox("Spill Out", &sel->waterSpill);
                            ImGui::SameLine();
                            if (ImGui::Button("Refill")) s.renderer.resetSwe();
                        }
                    }
                } else {
                    // Lighting & Sky / Environment Tab (exact PC Forge controls!)
                    Environment& env = s.scene.environment;
                    ImGui::TextDisabled("WEATHER PRESETS");
                    for (int p = 0; p < Environment::kPresetCount; ++p) {
                        if (p % 2 == 1) ImGui::SameLine();
                        if (ImGui::Button(Environment::presetName(p))) env = Environment::preset(p);
                    }
                    ImGui::Separator();
                    ImGui::SliderFloat("Time of Day", &env.timeOfDay, 0.f, 24.f, "%.1f h");
                    ImGui::Checkbox("Animate Time", &env.animateTime);
                    ImGui::SliderFloat("Sun Azimuth", &env.sunAzimuth, -180.f, 180.f);
                    ImGui::SliderFloat("Sun Tilt", &env.sunTilt, -1.f, 1.f);
                    ImGui::Separator();
                    ImGui::Checkbox("Clouds", &env.clouds);
                    ImGui::SliderFloat("Coverage", &env.cloudCoverage, 0.f, 1.f);
                    ImGui::SliderFloat("Wind", &env.cloudWind, 0.f, 5.f);
                    ImGui::Checkbox("Shadows", &env.shadows);
                    static const char* kSh[3] = {"1024", "2048", "4096"};
                    ImGui::Combo("Shadow Res", &env.shadowQuality, kSh, 3);
                    static const char* kRefl[3] = {"Sky Only", "Half Res", "Full Res"};
                    ImGui::Combo("Reflections", &env.reflections, kRefl, 3);
                    ImGui::Checkbox("Caustics", &env.caustics);
                    ImGui::Checkbox("Bloom", &env.bloom);
                    ImGui::Checkbox("Water Ripples", &env.waterInteraction);
                    ImGui::SliderFloat("Fog Density", &env.fogDensity, 0.f, 0.04f, "%.4f");
                    ImGui::SliderFloat("Exposure", &env.exposure, 0.3f, 2.5f);
                }
                ImGui::End();
            }
            after_mob_ed:;
#endif

            if (s.pauseOpen) {
                dl->AddRectFilled(ImVec2(0, 0), disp, IM_COL32(6, 8, 12, 130));
                ImGui::SetNextWindowPos(ImVec2(disp.x * 0.5f, disp.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
                ImGui::SetNextWindowSize(ImVec2(std::min(disp.x - 40.f, 440.f * uis), 0.f));
                ImGui::Begin("##MobPause", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove);
                ImGui::TextColored(ImVec4(0.00f, 0.85f, 0.52f, 1.f), "FORGE SETTINGS");
                ImGui::Separator();
                drawSettingsUI(s);
                ImGui::Spacing();
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.00f, 0.68f, 0.42f, 1.f));
                if (ImGui::Button("Resume", ImVec2(-1.f, 36.f * uis))) s.pauseOpen = false;
                ImGui::PopStyleColor();
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.72f, 0.19f, 0.22f, 1.f));
                if (ImGui::Button("Leave to Home", ImVec2(-1.f, 36.f * uis))) { s.inGame = false; s.pauseOpen = false; }
                ImGui::PopStyleColor();
                ImGui::End();
            }
        }

        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    }

    eglSwapBuffers(s.display, s.surface);
}

int32_t onInput(android_app* app, AInputEvent* ev) {
    auto* s = reinterpret_cast<AppState*>(app->userData);
    if (s->imguiReady) ImGui_ImplAndroid_HandleInputEvent(ev);
    if (!s->inGame || s->pauseOpen) return 1;
    if (AInputEvent_getType(ev) != AINPUT_EVENT_TYPE_MOTION) return 0;

    const int32_t action = AMotionEvent_getAction(ev);
    const int32_t code = action & AMOTION_EVENT_ACTION_MASK;
    const int32_t idx = (action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;
    const float pad = (float)s->height * 0.06f;
    const float stickR = (float)s->height * 0.145f;
    const float jumpR = (float)s->height * 0.115f;
    const glm::vec2 jumpC(s->width - pad - jumpR, s->height - pad - jumpR);
#ifdef FORGE_EDITOR_MOBILE
    const float br = (float)s->height * 0.068f;
    const glm::vec2 upC(pad + stickR * 2.55f, (float)s->height - pad - br * 2.4f);
    const glm::vec2 dnC(pad + stickR * 2.55f, (float)s->height - pad - br * 0.8f);
#endif

    if (code == AMOTION_EVENT_ACTION_DOWN || code == AMOTION_EVENT_ACTION_POINTER_DOWN) {
        const int32_t pid = AMotionEvent_getPointerId(ev, idx);
        const float x = AMotionEvent_getX(ev, idx), y = AMotionEvent_getY(ev, idx);
        if (x < s->width * 0.28f && y < s->height * 0.18f) return 0;
#ifdef FORGE_EDITOR_MOBILE
        if (!s->isEditorPlaying && s->showInspector && x > s->width * 0.62f) return 0; // let ImGui handle Inspector panel
        if (!s->isEditorPlaying) {
            if (glm::length(glm::vec2(x, y) - upC) <= br * 1.35f) { s->flyUpId = pid; s->flyUp = true; return 1; }
            if (glm::length(glm::vec2(x, y) - dnC) <= br * 1.35f) { s->flyDownId = pid; s->flyDown = true; return 1; }
        } else if (glm::length(glm::vec2(x, y) - jumpC) <= jumpR * 1.25f) {
            s->jumpId = pid; s->jumpHeld = true; return 1;
        }
#else
        if (glm::length(glm::vec2(x, y) - jumpC) <= jumpR * 1.25f) {
            s->jumpId = pid; s->jumpHeld = true; return 1;
        }
#endif
        if (x < s->width * 0.35f && s->stickId < 0) {
            s->stickId = pid; s->stickOrigin = {x, y}; s->stickVec = {0.f, 0.f};
        } else if (s->lookId < 0) {
            s->lookId = pid; s->lookLast = {x, y};
        }
        return 1;
    }
    if (code == AMOTION_EVENT_ACTION_MOVE) {
        const size_t n = AMotionEvent_getPointerCount(ev);
        for (size_t i = 0; i < n; ++i) {
            const int32_t pid = AMotionEvent_getPointerId(ev, i);
            const float x = AMotionEvent_getX(ev, i), y = AMotionEvent_getY(ev, i);
            if (pid == s->stickId) {
                glm::vec2 d((x - s->stickOrigin.x) / std::max(stickR, 40.f), -(y - s->stickOrigin.y) / std::max(stickR, 40.f));
                float l = glm::length(d);
                if (l > 1.f) d /= l;
                s->stickVec = d;
            } else if (pid == s->lookId) {
#ifdef FORGE_EDITOR_MOBILE
                if (!s->isEditorPlaying) {
                    s->editorCamYaw += (x - s->lookLast.x) * s->lookSens;
                    s->editorCamPitch = std::clamp(s->editorCamPitch - (y - s->lookLast.y) * s->lookSens, -85.f, 85.f);
                } else {
                    s->camera.yaw += (x - s->lookLast.x) * s->lookSens;
                    s->camera.pitch = std::clamp(s->camera.pitch - (y - s->lookLast.y) * s->lookSens, -75.f, 65.f);
                }
#else
                s->camera.yaw += (x - s->lookLast.x) * s->lookSens;
                s->camera.pitch = std::clamp(s->camera.pitch - (y - s->lookLast.y) * s->lookSens, -75.f, 65.f);
#endif
                s->lookLast = {x, y};
            }
        }
        return 1;
    }
    if (code == AMOTION_EVENT_ACTION_UP || code == AMOTION_EVENT_ACTION_POINTER_UP || code == AMOTION_EVENT_ACTION_CANCEL) {
        const int32_t pid = AMotionEvent_getPointerId(ev, idx);
        if (pid == s->stickId || code == AMOTION_EVENT_ACTION_CANCEL) { s->stickId = -1; s->stickVec = {0.f, 0.f}; }
        if (pid == s->lookId || code == AMOTION_EVENT_ACTION_CANCEL)  { s->lookId = -1; }
        if (pid == s->jumpId || code == AMOTION_EVENT_ACTION_CANCEL)  { s->jumpId = -1; s->jumpHeld = false; }
#ifdef FORGE_EDITOR_MOBILE
        if (pid == s->flyUpId || code == AMOTION_EVENT_ACTION_CANCEL)   { s->flyUpId = -1; s->flyUp = false; }
        if (pid == s->flyDownId || code == AMOTION_EVENT_ACTION_CANCEL) { s->flyDownId = -1; s->flyDown = false; }
#endif
        return 1;
    }
    return 0;
}

void onCmd(android_app* app, int32_t cmd) {
    auto* s = reinterpret_cast<AppState*>(app->userData);
    if (cmd == APP_CMD_INIT_WINDOW && app->window) initEGL(*s);
    else if (cmd == APP_CMD_TERM_WINDOW) termEGL(*s);
}

} // namespace

void android_main(android_app* app) {
    AppState state;
    state.app = app;
    app->userData = &state;
    app->onAppCmd = onCmd;
    app->onInputEvent = onInput;

    auto prev = std::chrono::steady_clock::now();
    for (;;) {
        int events = 0;
        android_poll_source* src = nullptr;
        while (ALooper_pollOnce(state.ready ? 0 : -1, nullptr, &events, reinterpret_cast<void**>(&src)) >= 0) {
            if (src) src->process(app, src);
            if (app->destroyRequested) { termEGL(state); return; }
        }
        auto now = std::chrono::steady_clock::now();
        float dt = std::clamp(std::chrono::duration<float>(now - prev).count(), 0.001f, 0.05f);
        prev = now;
        drawFrame(state, dt);
    }
}
