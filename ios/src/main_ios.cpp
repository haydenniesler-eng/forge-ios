// Forge Mobile (iOS) — Real Desktop engine::Renderer running natively on iOS OpenGL ES 3.0 via SDL3.
// Builds both Forge Player (default) and Forge Editor (-DFORGE_EDITOR_MOBILE=1).

#ifndef GL_SILENCE_DEPRECATION
#define GL_SILENCE_DEPRECATION
#endif

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <OpenGLES/ES3/gl.h>

#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl3.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include <glm/glm.hpp>

#include "engine/Animation.h"
#include "engine/Camera.h"
#include "engine/Character.h"
#include "engine/Physics.h"
#include "engine/Renderer.h"
#include "engine/Scene.h"
#include "engine/Script.h"
#include "engine/Serialization.h"
#include "engine/TextureGen.h"
#include "engine/Water.h"

namespace fs = std::filesystem;

using namespace engine;

namespace {

struct AppState {
    SDL_Window* window = nullptr;
    SDL_GLContext glCtx = nullptr;
    int width = 1280;
    int height = 720;
    int logW = 1280;
    int logH = 720;
    GLint screenFbo = 0;
    bool running = true;

    Scene scene;
    Renderer renderer;
    PhysicsWorld physics;
    Camera camera;
    EntityId playerId = kNoEntity;
    CharacterState charSt;
    float orbitDist = 14.f;
    float waterTime = 0.f;
    std::vector<WaterImpulse> impulses;

    bool inGame = false;
    bool pauseOpen = false;
    int activeTab = 0;       // 0 Home, 1 Avatar, 2 Settings
    int graphicsQuality = 4; // 0 Low, 1 Medium, 2 High, 3 Best, 4 PC Ultra
    int graphicsEngine = 0;  // 0 OpenGL ES 3.0 (Exact PC), 1 Performance, 2 Compatibility
    int cloudSetting = 0;    // 0 Fake Clouds (Super Fast), 1 Volumetric Clouds (Optimized 3D), 2 Off
    float renderScale = 0.85f;
    float lookSens = 0.22f;
    float fov = 60.f;
    bool runToggle = false;
    glm::vec3 skin{0.92f, 0.75f, 0.62f};
    glm::vec3 shirt{0.18f, 0.48f, 0.90f};
    glm::vec3 pants{0.18f, 0.22f, 0.30f};

#ifdef FORGE_EDITOR_MOBILE
    bool isEditorPlaying = false;
    bool showInspector = true;
    int edTab = 0;  // 0 Scene, 1 Mat, 2 Script, 3 Sky
    int edTool = 0; // 0 Move, 1 Rotate, 2 Scale
    float edStep = 1.0f;
    int matGenSeed = 1;
    MaterialRecipe matRecipe{};
    int matPresetIdx = -1;
    GLuint prevColorTex = 0, prevRoughTex = 0, prevNormTex = 0;
    bool prevDirty = true;
    std::string matSaveDir = "generated_materials";
    std::string matStatus;
    std::string levelName = "my_level";
    std::string levelStatus;
    bool autoSave = false;
    float autoSaveInterval = 60.f;
    float autoSaveTimer = 0.f;
    std::string scriptLog;
    ScriptEngine scripts;
    Scene playSnapshot;
    EntityId playPlayerBackup = kNoEntity;
    float edPanelW = 0.f;
    // 3D RGB gizmo drag state (0=X red, 1=Y green, 2=Z blue)
    int gizmoAxis = -1;
    int scaleSign = 1;
    SDL_FingerID gizmoFinger = 0;
    glm::vec2 gizmoLast{0.f};
    glm::vec2 gizmoDir{1.f, 0.f};
    // Simple on-screen GUI widgets (visible & interactive in Play mode, with optional Lua scripts!)
    struct GuiWidget {
        int type = 0; // 0 Label, 1 Button, 2 Bar
        std::string text = "Hello Forge";
        float x = 0.5f, y = 0.12f; // normalized 0..1 screen position
        float w = 180.f, h = 42.f;
        glm::vec3 color{0.00f, 0.68f, 0.42f};
        bool visible = true;
        int clicks = 0;
        std::string scriptSource;
        std::string status;
    };
    std::vector<GuiWidget> guiWidgets;
    int selGuiIdx = -1;
    EntityId selectedId = kNoEntity;
    glm::vec3 editorCamPos{0.f, 11.f, 22.f};
    float editorCamYaw = 0.f;
    float editorCamPitch = -20.f;
    SDL_FingerID flyUpId = 0;
    bool flyUp = false;
    SDL_FingerID flyDownId = 0;
    bool flyDown = false;
#endif

    // Multi-touch state
    SDL_FingerID stickId = 0;
    bool stickActive = false;
    glm::vec2 stickOrigin{0.f};
    glm::vec2 stickVec{0.f};
    SDL_FingerID lookId = 0;
    bool lookActive = false;
    glm::vec2 lookLast{0.f};
    SDL_FingerID jumpId = 0;
    bool jumpHeld = false;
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
        case 0:
            env.shadows = false; env.clouds = false; env.reflections = 0;
            env.caustics = false; env.bloom = false; env.waterInteraction = false;
            break;
        case 1:
            env.shadows = true; env.shadowQuality = 0; env.shadowDistance = 36.f;
            env.clouds = true; env.cloudQuality = 0; env.reflections = 1;
            env.caustics = true; env.bloom = true; env.waterInteraction = true;
            break;
        case 2:
            env.shadows = true; env.shadowQuality = 1; env.shadowDistance = 52.f;
            env.clouds = true; env.cloudQuality = 1; env.reflections = 1;
            env.caustics = true; env.bloom = true; env.waterInteraction = true;
            break;
        case 3:
            env.shadows = true; env.shadowQuality = 1; env.shadowDistance = 68.f;
            env.clouds = true; env.cloudQuality = 1; env.reflections = 2;
            env.caustics = true; env.bloom = true; env.waterInteraction = true;
            break;
        default: // 4: PC Ultra
            env.shadows = true; env.shadowQuality = 2; env.shadowDistance = 90.f;
            env.clouds = true; env.cloudQuality = 2; env.reflections = 2;
            env.caustics = true; env.bloom = true; env.waterInteraction = true;
            break;
    }
    if (s.cloudSetting == 0) {
        env.clouds = true;
        env.cloudMode = 1; // Fake fast 2D sky-dome clouds
    } else if (s.cloudSetting == 1) {
        env.clouds = true;
        env.cloudMode = 0; // Optimized volumetric 3D clouds
    } else {
        env.clouds = false;
    }
}

void buildWorld(AppState& s, bool obby) {
    s.scene = Scene{};
    s.scene.environment.timeOfDay = 13.5f;
    s.scene.environment.animateTime = false;
    auto make = [&](const char* name, Shape sh, glm::vec3 pos, glm::vec3 scl,
                    glm::vec3 col, float met, float rough, bool anch = true) {
        EntityId id = s.scene.create(name, sh, s.scene.root());
        if (Entity* e = s.scene.get(id)) {
            e->position = pos;
            e->scale = scl;
            e->color = col;
            e->metallic = met;
            e->roughness = rough;
            e->anchored = anch;
            e->collidable = (sh != Shape::Water);
        }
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
            bm.pattern = 3;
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
        pe->skinColor = s.skin;
        pe->shirtColor = s.shirt;
        pe->pantsColor = s.pants;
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
    s.camera.yaw = 0.f;
    s.camera.pitch = -15.f;
    s.camera.fov = s.fov;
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
    st.ScrollbarSize = 24.f;
    st.ScrollbarRounding = 12.f;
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
    static const char* kCloudModes[3] = {"Fake Clouds (Super Fast)", "Volumetric 3D (Optimized)", "Off"};
    ImGui::SetNextItemWidth(-1.f);
    if (ImGui::Combo("Clouds", &s.cloudSetting, kCloudModes, 3)) {
        applyGraphics(s);
    }
    int rp = (int)std::round(s.renderScale * 100.f);
    ImGui::SetNextItemWidth(-1.f);
    if (ImGui::SliderInt("Resolution Scale", &rp, 50, 100, "%d%%")) s.renderScale = (float)rp / 100.f;
    ImGui::SetNextItemWidth(-1.f);
    ImGui::SliderFloat("Touch Sensitivity", &s.lookSens, 0.08f, 0.45f, "%.2f");
    ImGui::SetNextItemWidth(-1.f);
    ImGui::SliderFloat("Field of View", &s.fov, 55.f, 95.f, "%.0f deg");
    ImGui::Separator();
    Environment& env = s.scene.environment;
    ImGui::Checkbox("Lens Flare", &env.lensFlare);
    if (env.lensFlare) {
        ImGui::Checkbox("Realistic / Cinema Flare", &env.lensFlareEnhanced);
        ImGui::SetNextItemWidth(-1.f);
        ImGui::SliderFloat("Flare Intensity", &env.lensFlareIntensity, 0.f, 3.f, "%.2f");
    }
    ImGui::Checkbox("Underwater Rays", &env.underwaterRays);
    if (env.underwaterRays) {
        ImGui::SetNextItemWidth(-1.f);
        ImGui::SliderFloat("Rays Intensity", &env.underwaterRaysIntensity, 0.f, 3.f, "%.2f");
    }
#ifdef FORGE_EDITOR_MOBILE
    ImGui::Separator();
    ImGui::Checkbox("Auto-Save Level", &s.autoSave);
    if (s.autoSave) {
        ImGui::SetNextItemWidth(-1.f);
        ImGui::SliderFloat("Auto-Save Every", &s.autoSaveInterval, 15.f, 300.f, "%.0f s");
    }
#endif
}

void handleTouchEvent(AppState& s, const SDL_Event& ev) {
    if (!s.inGame || s.pauseOpen) return;
    if (ev.type != SDL_EVENT_FINGER_DOWN &&
        ev.type != SDL_EVENT_FINGER_MOTION &&
        ev.type != SDL_EVENT_FINGER_UP) {
        return;
    }
    const float fx = ev.tfinger.x * (float)s.logW;
    const float fy = ev.tfinger.y * (float)s.logH;
    const SDL_FingerID fid = ev.tfinger.fingerID;

    const float pad = (float)s.logH * 0.06f;
    const float stickR = (float)s.logH * 0.145f;
    const float jumpR = (float)s.logH * 0.115f;
    const glm::vec2 jumpC((float)s.logW - pad - jumpR, (float)s.logH - pad - jumpR);

    if (ev.type == SDL_EVENT_FINGER_DOWN) {
#ifdef FORGE_EDITOR_MOBILE
        if (!s.isEditorPlaying && s.showInspector && fx >= (float)s.logW - s.edPanelW - 18.f) {
            return; // Touch started on the Editor Inspector panel — let ImGui scroll it without moving camera!
        }
        // Check 3D RGB gizmo handle hit in Editor viewport (disabled in Select/None mode: edTool == 3)
        if (!s.isEditorPlaying && s.edTool != 3 && s.selectedId != kNoEntity) {
            if (Entity* sel = s.scene.get(s.selectedId)) {
                const glm::mat4 vp = s.camera.projection((float)s.width / std::max((float)s.height, 1.f)) * s.camera.view();
                auto proj = [&](const glm::vec3& wp, glm::vec2& out) -> bool {
                    glm::vec4 c = vp * glm::vec4(wp, 1.f);
                    if (c.w <= 0.05f) return false;
                    glm::vec2 ndc = glm::vec2(c.x, c.y) / c.w;
                    out = glm::vec2((ndc.x * 0.5f + 0.5f) * (float)s.logW, (0.5f - ndc.y * 0.5f) * (float)s.logH);
                    return true;
                };
                glm::vec2 p0;
                const glm::mat4 world = s.scene.worldMatrix(s.selectedId);
                const glm::vec3 localAxes[3] = {
                    glm::length(glm::vec3(world[0])) > 1e-4f ? glm::normalize(glm::vec3(world[0])) : glm::vec3(1,0,0),
                    glm::length(glm::vec3(world[1])) > 1e-4f ? glm::normalize(glm::vec3(world[1])) : glm::vec3(0,1,0),
                    glm::length(glm::vec3(world[2])) > 1e-4f ? glm::normalize(glm::vec3(world[2])) : glm::vec3(0,0,1),
                };
                if (s.edTool == 2) {
                    // New Roblox-style 6 face-handle Scale gizmo hit test
                    const glm::vec3 he = s.scene.localHalfExtents(*sel);
                    const glm::vec3 boxCenter = glm::vec3(s.scene.meshMatrix(s.selectedId)[3]);
                    const glm::vec3 worldHalf(
                        glm::length(glm::vec3(world[0])) * he.x,
                        glm::length(glm::vec3(world[1])) * he.y,
                        glm::length(glm::vec3(world[2])) * he.z);
                    const float camDist = std::max(glm::length(boxCenter - s.camera.position), 0.5f);
                    const float visualReach = std::clamp(camDist * 0.42f, 2.f, 60.f);
                    const float handleGap = std::clamp(camDist * 0.045f, 0.12f, 8.f);
                    glm::vec3 visualAnchor = boxCenter;
                    glm::vec2 testC;
                    if (!proj(boxCenter, testC)) {
                        const glm::vec3 pAhead = s.camera.position + s.camera.forward() * std::clamp(camDist * 0.35f, 4.f, 25.f);
                        const glm::vec3 dLocal = pAhead - boxCenter;
                        visualAnchor = boxCenter
                            + localAxes[0] * std::clamp(glm::dot(dLocal, localAxes[0]), -worldHalf.x, worldHalf.x)
                            + localAxes[1] * std::clamp(glm::dot(dLocal, localAxes[1]), -worldHalf.y, worldHalf.y)
                            + localAxes[2] * std::clamp(glm::dot(dLocal, localAxes[2]), -worldHalf.z, worldHalf.z);
                    }
                    int bestAxis = -1, bestSign = 1;
                    float bestD = 32.f;
                    glm::vec2 bestDir(1, 0);
                    for (int a = 0; a < 3; ++a) {
                        for (int sgn : {-1, 1}) {
                            const glm::vec3 dir = localAxes[a] * (float)sgn;
                            glm::vec3 visFace = boxCenter + dir * worldHalf[a];
                            glm::vec2 tmp;
                            if (!proj(visFace, tmp) || tmp.x < 12.f || tmp.x > (float)s.logW - 12.f || tmp.y < 12.f || tmp.y > (float)s.logH - 12.f) {
                                visFace = visualAnchor + dir * std::min(worldHalf[a], visualReach);
                            }
                            glm::vec2 sf, st;
                            if (!proj(visFace + dir * handleGap, st)) continue;
                            const float d = glm::length(glm::vec2(fx, fy) - st);
                            if (d < bestD) {
                                bestD = d;
                                bestAxis = a;
                                bestSign = sgn;
                                if (proj(visFace, sf) && glm::length(st - sf) > 1e-3f) bestDir = glm::normalize(st - sf);
                                else if (proj(boxCenter, sf) && glm::length(st - sf) > 1e-3f) bestDir = glm::normalize(st - sf);
                            }
                        }
                    }
                    if (bestAxis >= 0) {
                        s.gizmoAxis = bestAxis;
                        s.scaleSign = bestSign;
                        s.gizmoFinger = fid;
                        s.gizmoLast = {fx, fy};
                        s.gizmoDir = bestDir;
                        return;
                    }
                } else if (proj(sel->position, p0)) {
                    const float distCam = glm::length(s.camera.position - sel->position);
                    const float axisLen = std::clamp(distCam * 0.22f, 2.0f, 10.0f);
                    const glm::vec3 dirs[3] = {{1,0,0}, {0,1,0}, {0,0,1}};
                    int bestAxis = -1;
                    float bestD = 34.f;
                    glm::vec2 bestDir(1, 0);
                    for (int a = 0; a < 3; ++a) {
                        glm::vec2 p1;
                        if (!proj(sel->position + dirs[a] * axisLen, p1)) continue;
                        const float d = glm::length(glm::vec2(fx, fy) - p1);
                        if (d < bestD) {
                            bestD = d;
                            bestAxis = a;
                            glm::vec2 dv = p1 - p0;
                            bestDir = glm::length(dv) > 1e-3f ? glm::normalize(dv) : glm::vec2(1, 0);
                        }
                    }
                    if (bestAxis >= 0) {
                        s.gizmoAxis = bestAxis;
                        s.gizmoFinger = fid;
                        s.gizmoLast = {fx, fy};
                        s.gizmoDir = bestDir;
                        return;
                    }
                }
            }
        }
        if (!s.isEditorPlaying) {
            const float br = (float)s.logH * 0.068f;
            const glm::vec2 upC(pad + stickR * 2.55f, (float)s.logH - pad - br * 2.4f);
            const glm::vec2 dnC(pad + stickR * 2.55f, (float)s.logH - pad - br * 0.8f);
            if (glm::length(glm::vec2(fx, fy) - upC) <= br * 1.3f) {
                s.flyUpId = fid;
                s.flyUp = true;
                return;
            }
            if (glm::length(glm::vec2(fx, fy) - dnC) <= br * 1.3f) {
                s.flyDownId = fid;
                s.flyDown = true;
                return;
            }
        } else
#endif
        if (glm::length(glm::vec2(fx, fy) - jumpC) <= jumpR * 1.35f) {
            s.jumpId = fid;
            s.jumpHeld = true;
            return;
        }

        if (fx < (float)s.logW * 0.42f && !s.stickActive) {
            s.stickId = fid;
            s.stickActive = true;
            s.stickOrigin = {fx, fy};
            s.stickVec = {0.f, 0.f};
            return;
        }

        if (!s.lookActive) {
            s.lookId = fid;
            s.lookActive = true;
            s.lookLast = {fx, fy};
        }
    } else if (ev.type == SDL_EVENT_FINGER_MOTION) {
#ifdef FORGE_EDITOR_MOBILE
        if (s.gizmoAxis >= 0 && fid == s.gizmoFinger) {
            const glm::vec2 cur(fx, fy);
            const float projDelta = glm::dot(cur - s.gizmoLast, s.gizmoDir);
            s.gizmoLast = cur;
            if (Entity* sel = s.scene.get(s.selectedId)) {
                if (s.edTool == 0)      sel->position[s.gizmoAxis] += projDelta * 0.05f;
                else if (s.edTool == 1) sel->rotation[s.gizmoAxis] += projDelta * 0.6f;
                else {
                    // New Roblox-style one-side Scale: grows dragged face while keeping opposite face anchored!
                    const glm::mat4 world = s.scene.worldMatrix(s.selectedId);
                    const glm::vec3 axisW = glm::length(glm::vec3(world[s.gizmoAxis])) > 1e-4f
                        ? glm::normalize(glm::vec3(world[s.gizmoAxis])) : glm::vec3(0.f);
                    const float heLocal = s.scene.localHalfExtents(*sel)[s.gizmoAxis];
                    const float oldScale = sel->scale[s.gizmoAxis];
                    const float delta = projDelta * 0.04f;
                    const float newScale = std::max(0.1f, oldScale + delta);
                    const float actualDelta = newScale - oldScale;
                    sel->scale[s.gizmoAxis] = newScale;
                    sel->position += axisW * ((float)s.scaleSign * actualDelta * heLocal);
                }
            }
            return;
        }
#endif
        if (s.stickActive && fid == s.stickId) {
            glm::vec2 d(fx - s.stickOrigin.x, s.stickOrigin.y - fy);
            const float len = glm::length(d);
            if (len > stickR) d = (d / len) * stickR;
            s.stickVec = d / stickR;
        } else if (s.lookActive && fid == s.lookId) {
            const glm::vec2 d(fx - s.lookLast.x, fy - s.lookLast.y);
            s.lookLast = {fx, fy};
#ifdef FORGE_EDITOR_MOBILE
            if (!s.isEditorPlaying) {
                s.editorCamYaw += d.x * s.lookSens;
                s.editorCamPitch = std::clamp(s.editorCamPitch - d.y * s.lookSens, -82.f, 82.f);
            } else
#endif
            {
                s.camera.yaw += d.x * s.lookSens;
                s.camera.pitch = std::clamp(s.camera.pitch - d.y * s.lookSens, -78.f, 65.f);
            }
        }
    } else if (ev.type == SDL_EVENT_FINGER_UP) {
#ifdef FORGE_EDITOR_MOBILE
        if (s.gizmoAxis >= 0 && fid == s.gizmoFinger) {
            s.gizmoAxis = -1;
            return;
        }
#endif
        if (s.stickActive && fid == s.stickId) {
            s.stickActive = false;
            s.stickVec = {0.f, 0.f};
        }
        if (s.lookActive && fid == s.lookId) {
            s.lookActive = false;
        }
        if (s.jumpHeld && fid == s.jumpId) {
            s.jumpHeld = false;
        }
#ifdef FORGE_EDITOR_MOBILE
        if (s.flyUp && fid == s.flyUpId) s.flyUp = false;
        if (s.flyDown && fid == s.flyDownId) s.flyDown = false;
#endif
    }
}

void drawFrame(AppState& s, float dt) {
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
#ifdef FORGE_EDITOR_MOBILE
        if (s.scripts.running()) {
            std::set<std::string> emptyKeys;
            s.scripts.update(dt, emptyKeys, emptyKeys);
        }
#endif
    }

#ifdef FORGE_EDITOR_MOBILE
    if (!s.isEditorPlaying) {
        if (s.autoSave && !s.pauseOpen) {
            s.autoSaveTimer += dt;
            if (s.autoSaveTimer >= s.autoSaveInterval) {
                s.autoSaveTimer = 0.f;
                char* pref = SDL_GetPrefPath("Forge", "Levels");
                std::string dir = pref ? std::string(pref) : ".";
                if (pref) SDL_free(pref);
                std::string err;
                if (saveScene(s.scene, dir + s.levelName + ".forge.json", err)) {
                    s.levelStatus = "Auto-saved " + s.levelName;
                }
            }
        }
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

    // On iOS UIKit/EAGL, SDL3 exposes the real window FBO & RBO via SDL_GetWindowProperties (FBO 0 does not exist!).
    const SDL_PropertiesID props = SDL_GetWindowProperties(s.window);
    const GLuint uikitFbo = (GLuint)SDL_GetNumberProperty(props, SDL_PROP_WINDOW_UIKIT_OPENGL_FRAMEBUFFER_NUMBER, 0);
    const GLuint uikitRbo = (GLuint)SDL_GetNumberProperty(props, SDL_PROP_WINDOW_UIKIT_OPENGL_RENDERBUFFER_NUMBER, 0);
    if (uikitFbo != 0) s.screenFbo = (GLint)uikitFbo;

    const int rw = std::max((int)(s.width * s.renderScale), 1);
    const int rh = std::max((int)(s.height * s.renderScale), 1);
    s.renderer.resize(rw, rh);
    s.renderer.render(s.scene, s.camera, s.waterTime, s.impulses);
    s.impulses.clear();

    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)s.screenFbo);
    if (uikitRbo != 0) glBindRenderbuffer(GL_RENDERBUFFER, uikitRbo);
    glViewport(0, 0, s.width, s.height);
    glClearColor(0.08f, 0.14f, 0.24f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT);

    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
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
        ImDrawList* dl = ImGui::GetForegroundDrawList();
        if (!s.pauseOpen) {
            const float pad = disp.y * 0.06f;
            const float stickR = disp.y * 0.145f;
            const ImVec2 stickC = s.stickActive ? ImVec2(s.stickOrigin.x, s.stickOrigin.y) : ImVec2(pad + stickR, disp.y - pad - stickR);
            dl->AddCircleFilled(stickC, stickR, IM_COL32(15, 18, 24, 95), 36);
            dl->AddCircle(stickC, stickR, IM_COL32(255, 255, 255, 120), 36, 2.f);
            dl->AddCircleFilled(ImVec2(stickC.x + s.stickVec.x * stickR * 0.55f, stickC.y - s.stickVec.y * stickR * 0.55f),
                                stickR * 0.42f, IM_COL32(255, 255, 255, s.stickActive ? 195 : 135), 28);

#ifdef FORGE_EDITOR_MOBILE
            if (!s.isEditorPlaying) {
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
            } else
#endif
            {
                const float jumpR = disp.y * 0.115f;
                const ImVec2 jumpC(disp.x - pad - jumpR, disp.y - pad - jumpR);
                dl->AddCircleFilled(jumpC, jumpR, s.jumpHeld ? IM_COL32(0, 195, 118, 195) : IM_COL32(15, 18, 24, 120), 32);
                dl->AddCircle(jumpC, jumpR, IM_COL32(255, 255, 255, 145), 32, 2.f);
                ImVec2 jt = ImGui::CalcTextSize("JUMP");
                dl->AddText(ImVec2(jumpC.x - jt.x * 0.5f, jumpC.y - jt.y * 0.5f), IM_COL32(255, 255, 255, 240), "JUMP");
            }
        }

        ImGui::SetNextWindowPos(ImVec2(14.f, 14.f), ImGuiCond_Always);
        ImGui::Begin("##TopBtn", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoBackground);
#ifdef FORGE_EDITOR_MOBILE
        if (ImGui::Button(s.isEditorPlaying ? "Stop" : "Play", ImVec2(0.f, 34.f * uis))) {
            if (!s.isEditorPlaying) {
                s.playSnapshot = s.scene;
                s.playPlayerBackup = s.playerId;
                s.isEditorPlaying = true;
                s.scriptLog.clear();
                s.scripts.start(s.scene, [&](bool isErr, const std::string& msg) {
                    s.scriptLog += (isErr ? "[ERR] " : "") + msg + "\n";
                });
            } else {
                s.scripts.stop();
                s.scene = s.playSnapshot;
                s.playerId = s.playPlayerBackup;
                s.charSt = CharacterState{};
                s.physics.reset();
                s.impulses.clear();
                s.renderer.resetSwe();
                s.isEditorPlaying = false;
            }
        }
        ImGui::SameLine();
        if (ImGui::Button(s.showInspector ? "Hide Panel" : "Inspector", ImVec2(0.f, 34.f * uis))) s.showInspector = !s.showInspector;
        ImGui::SameLine();
        if (ImGui::Button("Settings", ImVec2(0.f, 34.f * uis))) s.pauseOpen = !s.pauseOpen;
#else
        if (ImGui::Button("Menu", ImVec2(0.f, 34.f * uis))) s.pauseOpen = !s.pauseOpen;
#endif
        ImGui::End();

#ifdef FORGE_EDITOR_MOBILE
        // Draw PC-style 3D RGB Move/Rotate/Scale gizmo on BACKGROUND draw list (never bleeds through UI panels!)
        if (!s.isEditorPlaying && !s.pauseOpen && s.edTool != 3) {
            if (Entity* sel = s.scene.get(s.selectedId)) {
                ImDrawList* bg = ImGui::GetBackgroundDrawList();
                const glm::mat4 vp = s.camera.projection((float)s.width / std::max((float)s.height, 1.f)) * s.camera.view();
                auto proj = [&](const glm::vec3& wp, ImVec2& out) -> bool {
                    glm::vec4 c = vp * glm::vec4(wp, 1.f);
                    if (c.w <= 0.05f) return false;
                    glm::vec2 ndc = glm::vec2(c.x, c.y) / c.w;
                    out = ImVec2((ndc.x * 0.5f + 0.5f) * disp.x, (0.5f - ndc.y * 0.5f) * disp.y);
                    return true;
                };
                const glm::vec3 origin = sel->position;
                ImVec2 p0;
                if (proj(origin, p0)) {
                    const float distCam = glm::length(s.camera.position - origin);
                    const float axisLen = std::clamp(distCam * 0.22f, 2.0f, 10.0f);
                    const glm::vec3 axes[3] = {{1,0,0}, {0,1,0}, {0,0,1}};
                    const ImU32 cols[3] = {IM_COL32(235, 65, 65, 255), IM_COL32(65, 210, 85, 255), IM_COL32(65, 140, 245, 255)};
                    const ImU32 hotCol = IM_COL32(255, 225, 75, 255);

                    if (s.edTool == 1) {
                        // PC-style Rotate: 3 full 3D circular RGB rings (front bright, back faint)
                        const int segs = 48;
                        for (int a = 0; a < 3; ++a) {
                            const glm::vec3 u = axes[(a + 1) % 3], v = axes[(a + 2) % 3];
                            const ImU32 baseCol = (s.gizmoAxis == a) ? hotCol : cols[a];
                            ImVec2 prevPt; bool prevOk = false, prevFront = false;
                            for (int k = 0; k <= segs; ++k) {
                                const float ang = 6.2831853f * (float)k / (float)segs;
                                const glm::vec3 P = origin + (u * std::cos(ang) + v * std::sin(ang)) * axisLen;
                                ImVec2 pt; bool ok = proj(P, pt);
                                bool fr = glm::dot(P - origin, s.camera.position - origin) >= 0.f;
                                if (k > 0 && ok && prevOk) {
                                    bool bothFr = fr && prevFront;
                                    ImU32 cc = bothFr ? baseCol : ((baseCol & 0x00FFFFFF) | (70u << 24));
                                    bg->AddLine(prevPt, pt, cc, bothFr ? 3.5f : 1.5f);
                                }
                                prevPt = pt; prevOk = ok; prevFront = fr;
                            }
                        }
                    } else if (s.edTool == 2) {
                        // New PC Roblox-style Scale gizmo: 6 face-handle orbs, clamped on huge objects, depth-sorted, wireframe bounds when dragging!
                        const glm::mat4 world = s.scene.worldMatrix(s.selectedId);
                        const glm::vec3 localAxes[3] = {
                            glm::length(glm::vec3(world[0])) > 1e-4f ? glm::normalize(glm::vec3(world[0])) : glm::vec3(1,0,0),
                            glm::length(glm::vec3(world[1])) > 1e-4f ? glm::normalize(glm::vec3(world[1])) : glm::vec3(0,1,0),
                            glm::length(glm::vec3(world[2])) > 1e-4f ? glm::normalize(glm::vec3(world[2])) : glm::vec3(0,0,1),
                        };
                        const glm::vec3 he = s.scene.localHalfExtents(*sel);
                        const glm::vec3 boxCenter = glm::vec3(s.scene.meshMatrix(s.selectedId)[3]);
                        const glm::vec3 worldHalf(
                            glm::length(glm::vec3(world[0])) * he.x,
                            glm::length(glm::vec3(world[1])) * he.y,
                            glm::length(glm::vec3(world[2])) * he.z);
                        const float camDist = std::max(glm::length(boxCenter - s.camera.position), 0.5f);
                        const float visualReach = std::clamp(camDist * 0.42f, 2.f, 60.f);
                        const float handleGap = std::clamp(camDist * 0.045f, 0.12f, 8.f);
                        const float handleRadius = 8.5f * uis;
                        glm::vec3 visualAnchor = boxCenter;
                        ImVec2 testC;
                        if (!proj(boxCenter, testC)) {
                            const glm::vec3 pAhead = s.camera.position + s.camera.forward() * std::clamp(camDist * 0.35f, 4.f, 25.f);
                            const glm::vec3 dLocal = pAhead - boxCenter;
                            visualAnchor = boxCenter
                                + localAxes[0] * std::clamp(glm::dot(dLocal, localAxes[0]), -worldHalf.x, worldHalf.x)
                                + localAxes[1] * std::clamp(glm::dot(dLocal, localAxes[1]), -worldHalf.y, worldHalf.y)
                                + localAxes[2] * std::clamp(glm::dot(dLocal, localAxes[2]), -worldHalf.z, worldHalf.z);
                        }
                        if (s.gizmoAxis >= 0) {
                            const glm::vec3 ex = localAxes[0] * worldHalf.x, ey = localAxes[1] * worldHalf.y, ez = localAxes[2] * worldHalf.z;
                            glm::vec3 corners[8] = {
                                boxCenter - ex - ey - ez, boxCenter + ex - ey - ez, boxCenter + ex + ey - ez, boxCenter - ex + ey - ez,
                                boxCenter - ex - ey + ez, boxCenter + ex - ey + ez, boxCenter + ex + ey + ez, boxCenter - ex + ey + ez
                            };
                            ImVec2 sc[8]; bool okC[8];
                            for (int i = 0; i < 8; ++i) okC[i] = proj(corners[i], sc[i]);
                            static const int edges[12][2] = {{0,1},{1,2},{2,3},{3,0},{4,5},{5,6},{6,7},{7,4},{0,4},{1,5},{2,6},{3,7}};
                            for (auto& ed : edges) if (okC[ed[0]] && okC[ed[1]]) bg->AddLine(sc[ed[0]], sc[ed[1]], IM_COL32(255, 220, 90, 125), 1.5f);
                        }
                        struct SHandle { int a, sgn; ImVec2 sf, st; bool okF, okT; float depth; };
                        SHandle hs[6];
                        int idx = 0;
                        for (int a = 0; a < 3; ++a) {
                            for (int sgn : {-1, 1}) {
                                const glm::vec3 dir = localAxes[a] * (float)sgn;
                                glm::vec3 visFace = boxCenter + dir * worldHalf[a];
                                ImVec2 tmp;
                                if (!proj(visFace, tmp) || tmp.x < 12.f || tmp.x > disp.x - 12.f || tmp.y < 12.f || tmp.y > disp.y - 12.f) {
                                    visFace = visualAnchor + dir * std::min(worldHalf[a], visualReach);
                                }
                                glm::vec3 tip = visFace + dir * handleGap;
                                hs[idx].a = a;
                                hs[idx].sgn = sgn;
                                hs[idx].okF = proj(visFace, hs[idx].sf);
                                hs[idx].okT = proj(tip, hs[idx].st);
                                hs[idx].depth = glm::length(tip - s.camera.position);
                                ++idx;
                            }
                        }
                        int order[6] = {0, 1, 2, 3, 4, 5};
                        std::sort(order, order + 6, [&](int i, int j) { return hs[i].depth > hs[j].depth; });
                        for (int oi = 0; oi < 6; ++oi) {
                            const SHandle& h = hs[order[oi]];
                            if (!h.okT) continue;
                            const bool isHot = (s.gizmoAxis == h.a && s.scaleSign == h.sgn);
                            const bool isOpp = (s.gizmoAxis == h.a && s.scaleSign == -h.sgn);
                            const ImU32 baseCol = cols[h.a];
                            const ImU32 c = isHot ? hotCol : baseCol;
                            const float r = isHot ? handleRadius * 1.18f : handleRadius;
                            if (h.okF) bg->AddLine(h.sf, h.st, isHot ? hotCol : ((baseCol & 0x00FFFFFF) | (190u << 24)), isHot ? 3.f : 2.f);
                            bg->AddCircleFilled(h.st, r + 1.5f, IM_COL32(15, 18, 22, isOpp ? 160 : 210));
                            bg->AddCircleFilled(h.st, r, c);
                            bg->AddCircleFilled(ImVec2(h.st.x - r * 0.3f, h.st.y - r * 0.3f), r * 0.32f, IM_COL32(255, 255, 255, isHot ? 175 : 125));
                            if (isHot) bg->AddCircle(h.st, r + 3.f, IM_COL32(255, 235, 140, 200), 20, 1.5f);
                        }
                    } else {
                        // PC-style Move: thick RGB shafts + filled triangle arrowheads + white center pivot
                        for (int a = 0; a < 3; ++a) {
                            const ImU32 c = (s.gizmoAxis == a) ? hotCol : cols[a];
                            ImVec2 p1;
                            if (!proj(origin + axes[a] * axisLen, p1)) continue;
                            bg->AddLine(p0, p1, c, (s.gizmoAxis == a) ? 5.f : 3.5f);
                            float dx = p1.x - p0.x, dy = p1.y - p0.y;
                            float l = std::sqrt(dx * dx + dy * dy);
                            if (l > 6.f) {
                                dx /= l; dy /= l;
                                float px = -dy, py = dx;
                                ImVec2 base(p1.x - dx * 16.f, p1.y - dy * 16.f);
                                ImVec2 tip(p1.x + dx * 4.f, p1.y + dy * 4.f);
                                bg->AddTriangleFilled(tip, ImVec2(base.x + px * 7.f, base.y + py * 7.f),
                                                      ImVec2(base.x - px * 7.f, base.y - py * 7.f), c);
                            }
                        }
                        bg->AddCircleFilled(p0, 5.f, IM_COL32(255, 255, 255, 235), 14);
                    }
                }
            }
        }
        // Render interactive user-created GUI widgets during Play mode
        if (s.isEditorPlaying && !s.pauseOpen) {
            for (size_t i = 0; i < s.guiWidgets.size(); ++i) {
                auto& gw = s.guiWidgets[i];
                if (!gw.visible) continue;
                ImVec2 pos(gw.x * disp.x - gw.w * 0.5f, gw.y * disp.y - gw.h * 0.5f);
                ImVec4 col4(gw.color.r, gw.color.g, gw.color.b, 0.92f);
                if (gw.type == 1) {
                    // Real clickable button with optional Lua onClick() script!
                    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
                    ImGui::SetNextWindowSize(ImVec2(gw.w, gw.h), ImGuiCond_Always);
                    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
                    ImGui::Begin(("##UserGuiBtn" + std::to_string(i)).c_str(), nullptr,
                                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings);
                    ImGui::PushStyleColor(ImGuiCol_Button, col4);
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(std::min(col4.x + 0.1f, 1.f), std::min(col4.y + 0.1f, 1.f), std::min(col4.z + 0.1f, 1.f), 1.f));
                    if (ImGui::Button(gw.text.c_str(), ImVec2(gw.w, gw.h))) {
                        ++gw.clicks;
                        std::string err;
                        if (!gw.scriptSource.empty()) {
                            if (!ScriptEngine::runGuiClick(s.scene, gw.scriptSource, gw.text, gw.visible, gw.color, gw.clicks, err)) {
                                gw.status = "[ERR] " + err;
                            } else {
                                gw.status.clear();
                            }
                        }
                    }
                    ImGui::PopStyleColor(2);
                    ImGui::End();
                    ImGui::PopStyleVar();
                } else {
                    ImU32 bgc = IM_COL32((int)(gw.color.r * 255), (int)(gw.color.g * 255), (int)(gw.color.b * 255), 225);
                    if (gw.type == 0) {
                        ImVec2 ts = ImGui::CalcTextSize(gw.text.c_str());
                        dl->AddText(ImVec2(gw.x * disp.x - ts.x * 0.5f, gw.y * disp.y - ts.y * 0.5f), bgc, gw.text.c_str());
                    } else {
                        dl->AddRectFilled(pos, ImVec2(pos.x + gw.w, pos.y + gw.h), bgc, 10.f);
                        ImVec2 ts = ImGui::CalcTextSize(gw.text.c_str());
                        dl->AddText(ImVec2(pos.x + (gw.w - ts.x) * 0.5f, pos.y + (gw.h - ts.y) * 0.5f), IM_COL32(255, 255, 255, 255), gw.text.c_str());
                    }
                }
            }
        }
        if (s.showInspector && !s.isEditorPlaying && !s.pauseOpen) {
            const float pw = std::min(disp.x * 0.42f, 360.f * uis);
            s.edPanelW = pw;
            ImGui::SetNextWindowPos(ImVec2(disp.x - pw - 10.f, 10.f), ImGuiCond_Always);
            ImGui::SetNextWindowSize(ImVec2(pw, disp.y - 20.f), ImGuiCond_Always);
            ImGui::Begin("##MobEdPanel", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove);
            ImGui::TextColored(ImVec4(0.00f, 0.85f, 0.52f, 1.f), "FORGE EDITOR");
            // Two clean tab rows so Sky is never clipped by the touch scrollbar
            if (ImGui::Button("Scene"))  s.edTab = 0; ImGui::SameLine();
            if (ImGui::Button("Mat"))    s.edTab = 1; ImGui::SameLine();
            if (ImGui::Button("Script")) s.edTab = 2;
            if (ImGui::Button("GUI"))    s.edTab = 4; ImGui::SameLine();
            if (ImGui::Button("Sky"))    s.edTab = 3;
            ImGui::Separator();

            if (s.edTab == 0) {
                // Touch-friendly Select (No Gizmo) / Move / Rotate / Scale tool switcher + nudge buttons
                ImGui::PushStyleColor(ImGuiCol_Button, s.edTool == 3 ? ImVec4(0.00f, 0.68f, 0.42f, 1.f) : ImVec4(0.16f, 0.18f, 0.23f, 1.f));
                if (ImGui::SmallButton("Select")) s.edTool = 3;
                ImGui::PopStyleColor(); ImGui::SameLine();
                ImGui::PushStyleColor(ImGuiCol_Button, s.edTool == 0 ? ImVec4(0.00f, 0.68f, 0.42f, 1.f) : ImVec4(0.16f, 0.18f, 0.23f, 1.f));
                if (ImGui::SmallButton("Move")) s.edTool = 0;
                ImGui::PopStyleColor(); ImGui::SameLine();
                ImGui::PushStyleColor(ImGuiCol_Button, s.edTool == 1 ? ImVec4(0.00f, 0.68f, 0.42f, 1.f) : ImVec4(0.16f, 0.18f, 0.23f, 1.f));
                if (ImGui::SmallButton("Rotate")) s.edTool = 1;
                ImGui::PopStyleColor(); ImGui::SameLine();
                ImGui::PushStyleColor(ImGuiCol_Button, s.edTool == 2 ? ImVec4(0.00f, 0.68f, 0.42f, 1.f) : ImVec4(0.16f, 0.18f, 0.23f, 1.f));
                if (ImGui::SmallButton("Scale")) s.edTool = 2;
                ImGui::PopStyleColor();
                if (Entity* selT = s.scene.get(s.selectedId)) {
                    const float d = (s.edTool == 1) ? (s.edStep * 15.f) : s.edStep;
                    glm::vec3& vec = (s.edTool == 0) ? selT->position : (s.edTool == 1 ? selT->rotation : selT->scale);
                    auto axisRow = [&](const char* ax, float& comp) {
                        ImGui::Text("%s:", ax); ImGui::SameLine();
                        if (ImGui::Button((std::string("-##") + ax).c_str())) comp = (s.edTool == 2) ? std::max(0.1f, comp - d) : comp - d;
                        ImGui::SameLine();
                        ImGui::SetNextItemWidth(70.f * uis);
                        ImGui::DragFloat((std::string("##v") + ax).c_str(), &comp, s.edTool == 1 ? 1.f : 0.1f);
                        ImGui::SameLine();
                        if (ImGui::Button((std::string("+##") + ax).c_str())) comp += d;
                    };
                    axisRow("X", vec.x);
                    axisRow("Y", vec.y);
                    axisRow("Z", vec.z);
                    ImGui::TextDisabled("Step:"); ImGui::SameLine();
                    if (ImGui::SmallButton("0.25")) s.edStep = 0.25f; ImGui::SameLine();
                    if (ImGui::SmallButton("1"))    s.edStep = 1.0f;  ImGui::SameLine();
                    if (ImGui::SmallButton("5"))    s.edStep = 5.0f;
                }
                ImGui::Separator();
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

                ImGui::TextDisabled("SAVE / LOAD LEVEL");
                char lbuf[64];
                std::snprintf(lbuf, sizeof(lbuf), "%s", s.levelName.c_str());
                if (ImGui::InputText("##LvlName", lbuf, sizeof(lbuf))) s.levelName = lbuf;
                if (ImGui::Button("Save Level")) {
                    char* pref = SDL_GetPrefPath("Forge", "Levels");
                    std::string dir = pref ? std::string(pref) : ".";
                    if (pref) SDL_free(pref);
                    std::string path = dir + s.levelName + ".forge.json";
                    std::string err;
                    if (saveScene(s.scene, path, err)) s.levelStatus = "Saved " + s.levelName;
                    else s.levelStatus = "Err: " + err;
                }
                ImGui::SameLine();
                if (ImGui::Button("Load Level")) {
                    char* pref = SDL_GetPrefPath("Forge", "Levels");
                    std::string dir = pref ? std::string(pref) : ".";
                    if (pref) SDL_free(pref);
                    std::string path = dir + s.levelName + ".forge.json";
                    std::string err;
                    if (loadScene(s.scene, path, err)) {
                        s.playerId = s.scene.findByName(s.scene.root(), "Player");
                        s.selectedId = kNoEntity;
                        s.physics.reset();
                        s.renderer.resetSwe();
                        s.levelStatus = "Loaded " + s.levelName;
                    } else s.levelStatus = "Err: " + err;
                }
                if (!s.levelStatus.empty()) ImGui::TextDisabled("%s", s.levelStatus.c_str());
                ImGui::Checkbox("Auto-Save", &s.autoSave);
                if (s.autoSave) {
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth(90.f * uis);
                    ImGui::SliderFloat("##ASInt", &s.autoSaveInterval, 15.f, 300.f, "%.0fs");
                }
                ImGui::TextDisabled("SAVED LEVELS");
                ImGui::BeginChild("##SavedLvls", ImVec2(-1.f, disp.y * 0.14f), true);
                {
                    char* pref = SDL_GetPrefPath("Forge", "Levels");
                    if (pref) {
                        std::string dir(pref);
                        SDL_free(pref);
                        std::error_code ec;
                        int count = 0;
                        if (fs::exists(dir, ec)) {
                            for (const auto& entry : fs::directory_iterator(dir, ec)) {
                                if (!entry.is_regular_file()) continue;
                                std::string fn = entry.path().filename().string();
                                const std::string suffix = ".forge.json";
                                if (fn.size() <= suffix.size() || fn.substr(fn.size() - suffix.size()) != suffix) continue;
                                std::string stem = fn.substr(0, fn.size() - suffix.size());
                                ImGui::PushID(stem.c_str());
                                if (ImGui::SmallButton(stem.c_str())) {
                                    std::string err;
                                    if (loadScene(s.scene, entry.path().string(), err)) {
                                        s.levelName = stem;
                                        s.playerId = s.scene.findByName(s.scene.root(), "Player");
                                        s.selectedId = kNoEntity;
                                        s.physics.reset();
                                        s.renderer.resetSwe();
                                        s.levelStatus = "Loaded " + stem;
                                    } else s.levelStatus = "Err: " + err;
                                }
                                ImGui::SameLine();
                                if (ImGui::SmallButton("Del")) {
                                    std::error_code rec;
                                    fs::remove(entry.path(), rec);
                                    s.levelStatus = "Deleted " + stem;
                                }
                                ImGui::PopID();
                                ++count;
                            }
                        }
                        if (count == 0) ImGui::TextDisabled("No saved levels yet.");
                    }
                }
                ImGui::EndChild();
                ImGui::Separator();

                ImGui::TextDisabled("EXPLORER");
                ImGui::BeginChild("##MobExp", ImVec2(-1.f, disp.y * 0.22f), true);
                s.scene.forEach([&](const Entity& e) {
                    if (e.id == s.scene.root() || e.parent != s.scene.root()) return;
                    ImGui::PushID((int)e.id);
                    if (ImGui::Selectable(e.name.c_str(), e.id == s.selectedId)) s.selectedId = e.id;
                    ImGui::PopID();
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
            } else if (s.edTab == 1) {
                Entity* sel = s.scene.get(s.selectedId);
                if (!sel) {
                    ImGui::TextDisabled("Select an object in Scene first.");
                } else {
                    auto uploadPreview = [](GLuint& tex, int sz, const std::vector<unsigned char>& rgb) {
                        if (!tex) glGenTextures(1, &tex);
                        glBindTexture(GL_TEXTURE_2D, tex);
                        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
                        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
                        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
                        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, sz, sz, 0, GL_RGB, GL_UNSIGNED_BYTE, rgb.data());
                    };

                    const auto& recipes = builtinRecipes();
                    const char* curPreset = (s.matPresetIdx >= 0 && s.matPresetIdx < (int)recipes.size())
                        ? recipes[s.matPresetIdx].name.c_str() : "Start from a preset...";
                    if (ImGui::BeginCombo("##MatPreset", curPreset)) {
                        for (int i = 0; i < (int)recipes.size(); ++i) {
                            if (ImGui::Selectable(recipes[i].name.c_str(), s.matPresetIdx == i)) {
                                s.matPresetIdx = i;
                                s.matRecipe = recipes[i];
                                s.prevDirty = true;
                            }
                        }
                        ImGui::EndCombo();
                    }

                    char mname[64];
                    std::snprintf(mname, sizeof(mname), "%s", s.matRecipe.name.c_str());
                    if (ImGui::InputText("Name", mname, sizeof(mname))) s.matRecipe.name = mname;

                    static const char* kKinds[8] = {"noise", "stone", "bricks", "planks", "tiles", "metal", "rust", "fabric"};
                    static const char* kKindLbl[8] = {
                        "Noise / organic", "Stone / cobble / cracks", "Bricks", "Wood planks",
                        "Tiles", "Brushed metal", "Rust", "Fabric"
                    };
                    int kindIdx = 1;
                    for (int i = 0; i < 8; ++i) if (s.matRecipe.type == kKinds[i]) kindIdx = i;
                    if (ImGui::Combo("Kind", &kindIdx, kKindLbl, 8)) {
                        s.matRecipe.type = kKinds[kindIdx];
                        s.prevDirty = true;
                    }

                    bool ch = false;
                    ch |= ImGui::ColorEdit3("Main color", &s.matRecipe.colorA.x);
                    ch |= ImGui::ColorEdit3("Second color", &s.matRecipe.colorB.x);
                    ch |= ImGui::ColorEdit3("Accent (cracks, mortar, rust)", &s.matRecipe.colorC.x);
                    ch |= ImGui::SliderFloat("Pattern scale", &s.matRecipe.scale, 1.f, 12.f, "%.0f");
                    ch |= ImGui::SliderFloat("Color variation", &s.matRecipe.contrast, 0.f, 2.f);
                    ch |= ImGui::SliderFloat("Fine detail", &s.matRecipe.detail, 0.f, 1.f);
                    ch |= ImGui::SliderFloat("Wear / dirt", &s.matRecipe.wear, 0.f, 1.f);
                    ch |= ImGui::SliderFloat("Bumpiness", &s.matRecipe.bump, 0.f, 3.f);
                    ch |= ImGui::SliderFloat("Roughness (min)", &s.matRecipe.roughMin, 0.f, 1.f);
                    ch |= ImGui::SliderFloat("Roughness (max)", &s.matRecipe.roughMax, 0.f, 1.f);
                    ch |= ImGui::SliderFloat("Metallic", &s.matRecipe.metallic, 0.f, 1.f);

                    ImGui::InputInt("##MatSeed", &s.matRecipe.seed, 0);
                    ImGui::SameLine();
                    if (ImGui::Button("-##sd") && s.matRecipe.seed > 1) { --s.matRecipe.seed; ch = true; }
                    ImGui::SameLine();
                    if (ImGui::Button("+##sd")) { ++s.matRecipe.seed; ch = true; }
                    ImGui::SameLine();
                    if (ImGui::Button("Random##sd")) {
                        s.matRecipe.seed = 1 + (int)((SDL_GetTicks() * 2654435761u) % 9999u);
                        ch = true;
                    }
                    ImGui::SameLine();
                    ImGui::Text("Seed");

                    static const int kSizes[4] = {128, 256, 512, 1024};
                    static const char* kSizeLbl[4] = {"128 px", "256 px", "512 px", "1024 px"};
                    int szIdx = 2;
                    for (int i = 0; i < 4; ++i) if (s.matRecipe.size == kSizes[i]) szIdx = i;
                    if (ImGui::Combo("Image size", &szIdx, kSizeLbl, 4)) s.matRecipe.size = kSizes[szIdx];

                    char dirBuf[128];
                    std::snprintf(dirBuf, sizeof(dirBuf), "%s", s.matSaveDir.c_str());
                    if (ImGui::InputText("Save images in", dirBuf, sizeof(dirBuf))) s.matSaveDir = dirBuf;

                    if (ch) s.prevDirty = true;

                    if (s.prevDirty || !s.prevColorTex) {
                        MaterialRecipe prev = s.matRecipe;
                        prev.size = 128; // Fast live preview on mobile
                        MaterialMaps maps = generateMaps(prev);
                        uploadPreview(s.prevColorTex, maps.size, maps.color);
                        uploadPreview(s.prevRoughTex, maps.size, maps.roughness);
                        uploadPreview(s.prevNormTex,  maps.size, maps.normal);
                        s.prevDirty = false;
                    }

                    const float th = std::min((pw - 44.f * uis) / 3.f, 92.f * uis);
                    ImGui::TextDisabled("Color map / Roughness map / Normal map");
                    ImGui::Image((ImTextureID)(intptr_t)s.prevColorTex, ImVec2(th, th)); ImGui::SameLine();
                    ImGui::Image((ImTextureID)(intptr_t)s.prevRoughTex, ImVec2(th, th)); ImGui::SameLine();
                    ImGui::Image((ImTextureID)(intptr_t)s.prevNormTex,  ImVec2(th, th));
                    ImGui::TextWrapped("These tile seamlessly. Three PNG files are saved, so you can also open them in an image editor.");

                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.00f, 0.68f, 0.42f, 1.f));
                    if (ImGui::Button("Generate and add to materials", ImVec2(-1.f, 36.f * uis))) {
                        char* pref = SDL_GetPrefPath("Forge", s.matSaveDir.empty() ? "generated_materials" : s.matSaveDir.c_str());
                        std::string dir = pref ? std::string(pref) : ".";
                        if (pref) SDL_free(pref);
                        Material out;
                        std::string err;
                        if (generateMaterial(s.matRecipe, dir, out, err)) {
                            sel->material = s.scene.addMaterial(out);
                            s.matStatus = "Added & applied: " + out.name;
                        } else {
                            s.matStatus = "Error: " + err;
                        }
                    }
                    ImGui::PopStyleColor();
                    if (!s.matStatus.empty()) ImGui::TextDisabled("%s", s.matStatus.c_str());

                    ImGui::Separator();
                    ImGui::TextDisabled("CUSTOM MATERIAL IMAGES");
                    char* pref = SDL_GetPrefPath("Forge", s.matSaveDir.empty() ? "generated_materials" : s.matSaveDir.c_str());
                    if (pref) {
                        std::string dir(pref);
                        SDL_free(pref);
                        std::error_code ec;
                        int shown = 0;
                        if (fs::exists(dir, ec)) {
                            for (const auto& entry : fs::directory_iterator(dir, ec)) {
                                if (!entry.is_regular_file()) continue;
                                std::string ext = entry.path().extension().string();
                                if (ext != ".png" && ext != ".jpg" && ext != ".jpeg" && ext != ".PNG" && ext != ".JPG") continue;
                                std::string fn = entry.path().filename().string();
                                ImGui::PushID(fn.c_str());
                                if (ImGui::SmallButton(("Apply " + fn).c_str())) {
                                    Material* cur = sel->material ? s.scene.findMaterial(sel->material) : nullptr;
                                    Material m = cur ? *cur : Material{};
                                    m.name = fn;
                                    m.texturePath = entry.path().string();
                                    m.roughness = sel->roughness;
                                    m.metallic = sel->metallic;
                                    sel->material = s.scene.addMaterial(m);
                                    s.matStatus = "Image: " + fn;
                                }
                                ImGui::PopID();
                                if (++shown >= 8) break;
                            }
                        }
                        if (shown == 0) ImGui::TextDisabled("No PNG/JPG files yet. Generate one above!");
                    }
                }
            } else if (s.edTab == 2) {
                Entity* sel = s.scene.get(s.selectedId);
                if (!sel) {
                    ImGui::TextDisabled("Select an object in Scene first.");
                } else {
                    ScriptAsset* sa = sel->script ? s.scene.findScript(sel->script) : nullptr;
                    if (!sa) {
                        ImGui::TextDisabled("No script attached to %s.", sel->name.c_str());
                        if (ImGui::Button("+ Attach New Script", ImVec2(-1.f, 34.f * uis))) {
                            ScriptAsset ns;
                            ns.name = sel->name + "Script";
                            ns.source = "function onStart()\n  print(\"Hello from \" .. self:getName())\nend\n\nfunction onUpdate(dt)\n  self:rotate(0, 45 * dt, 0)\nend\n";
                            sel->script = s.scene.addScript(ns);
                        }
                    } else {
                        ImGui::TextColored(ImVec4(0.00f, 0.85f, 0.52f, 1.f), "%s", sa->name.c_str());
                        if (ImGui::SmallButton("Spin")) sa->source = "function onUpdate(dt)\n  self:rotate(0, 60 * dt, 0)\nend\n";
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Bounce")) sa->source = "local t = 0\nlocal x, y0, z = 0, 2, 0\nfunction onStart()\n  x, y0, z = self:getPosition()\nend\nfunction onUpdate(dt)\n  t = t + dt\n  self:setPosition(x, y0 + math.sin(t * 4) * 1.2, z)\nend\n";
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Rainbow")) sa->source = "local t = 0\nfunction onUpdate(dt)\n  t = t + dt\n  self:setColor(0.5 + 0.5 * math.sin(t), 0.5 + 0.5 * math.sin(t + 2), 0.5 + 0.5 * math.sin(t + 4))\nend\n";
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Check")) {
                            std::string err;
                            if (ScriptEngine::check(sa->source, err)) s.scriptLog = "Syntax OK!";
                            else s.scriptLog = "[ERR] " + err;
                        }
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Detach")) sel->script = 0;
                        char sbuf[2048];
                        std::snprintf(sbuf, sizeof(sbuf), "%s", sa->source.c_str());
                        if (ImGui::InputTextMultiline("##ScriptSrc", sbuf, sizeof(sbuf), ImVec2(-1.f, disp.y * 0.36f))) {
                            sa->source = sbuf;
                        }
                        if (!s.scriptLog.empty()) ImGui::TextWrapped("%s", s.scriptLog.c_str());
                    }
                }
            } else if (s.edTab == 4) {
                ImGui::TextDisabled("ON-SCREEN GUI / HUD (SHOWN IN PLAY)");
                if (ImGui::Button("+ Label"))  { AppState::GuiWidget w; w.type = 0; w.text = "Score: 0"; s.guiWidgets.push_back(w); s.selGuiIdx = (int)s.guiWidgets.size() - 1; }
                ImGui::SameLine();
                if (ImGui::Button("+ Button")) { AppState::GuiWidget w; w.type = 1; w.text = "Press Me"; s.guiWidgets.push_back(w); s.selGuiIdx = (int)s.guiWidgets.size() - 1; }
                ImGui::SameLine();
                if (ImGui::Button("+ Bar"))    { AppState::GuiWidget w; w.type = 2; w.text = "HP"; w.h = 26.f; s.guiWidgets.push_back(w); s.selGuiIdx = (int)s.guiWidgets.size() - 1; }
                ImGui::Separator();
                for (int i = 0; i < (int)s.guiWidgets.size(); ++i) {
                    ImGui::PushID(10000 + i);
                    if (ImGui::Selectable(s.guiWidgets[i].text.c_str(), s.selGuiIdx == i)) s.selGuiIdx = i;
                    ImGui::PopID();
                }
                if (s.selGuiIdx >= 0 && s.selGuiIdx < (int)s.guiWidgets.size()) {
                    auto& gw = s.guiWidgets[s.selGuiIdx];
                    ImGui::Separator();
                    char gbuf[64];
                    std::snprintf(gbuf, sizeof(gbuf), "%s", gw.text.c_str());
                    if (ImGui::InputText("Text", gbuf, sizeof(gbuf))) gw.text = gbuf;
                    ImGui::SliderFloat("Pos X", &gw.x, 0.f, 1.f);
                    ImGui::SliderFloat("Pos Y", &gw.y, 0.f, 1.f);
                    ImGui::SliderFloat("Width", &gw.w, 40.f, 400.f);
                    ImGui::SliderFloat("Height", &gw.h, 16.f, 140.f);
                    ImGui::ColorEdit3("Color", &gw.color.x);
                    ImGui::Checkbox("Visible", &gw.visible);
                    if (gw.type == 1) {
                        ImGui::Separator();
                        ImGui::TextDisabled("BUTTON CLICK SCRIPT (LUA)");
                        if (ImGui::SmallButton("Counter")) gw.scriptSource = "function onClick()\n  gui.text = \"Clicks: \" .. gui.clicks\nend\n";
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Hide"))    gw.scriptSource = "function onClick()\n  gui.visible = false\nend\n";
                        ImGui::SameLine();
                        if (ImGui::SmallButton("ColorBall")) gw.scriptSource = "function onClick()\n  local b = find(\"Beach Ball\")\n  if b then b:setColor(math.random(), math.random(), math.random()) end\nend\n";
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Spawn"))   gw.scriptSource = "function onClick()\n  spawn(\"cube\", 0, 8, 0)\nend\n";
                        char gsc[1024];
                        std::snprintf(gsc, sizeof(gsc), "%s", gw.scriptSource.c_str());
                        if (ImGui::InputTextMultiline("##GuiScript", gsc, sizeof(gsc), ImVec2(-1.f, 110.f * uis))) {
                            gw.scriptSource = gsc;
                        }
                        if (!gw.status.empty()) ImGui::TextWrapped("%s", gw.status.c_str());
                    }
                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.68f, 0.18f, 0.20f, 1.f));
                    if (ImGui::Button("Delete GUI")) {
                        s.guiWidgets.erase(s.guiWidgets.begin() + s.selGuiIdx);
                        s.selGuiIdx = -1;
                    }
                    ImGui::PopStyleColor();
                }
            } else {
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
                static const char* kCloudStyle[2] = {"Volumetric 3D (Optimized)", "Fake Clouds (Super Fast)"};
                if (ImGui::Combo("Cloud Type", &env.cloudMode, kCloudStyle, 2)) {
                    s.cloudSetting = env.clouds ? (env.cloudMode == 1 ? 0 : 1) : 2;
                }
                ImGui::SliderFloat("Coverage", &env.cloudCoverage, 0.f, 1.f);
                ImGui::SliderFloat("Wind", &env.cloudWind, 0.f, 5.f);
                ImGui::Checkbox("Shadows", &env.shadows);
                static const char* kSh[3] = {"1024", "2048", "4096"};
                ImGui::Combo("Shadow Res", &env.shadowQuality, kSh, 3);
                static const char* kRefl[3] = {"Sky Only", "Half Res", "Full Res"};
                ImGui::Combo("Reflections", &env.reflections, kRefl, 3);
                ImGui::Checkbox("Caustics", &env.caustics);
                ImGui::Checkbox("Bloom", &env.bloom);
                ImGui::Checkbox("Lens Flare", &env.lensFlare);
                if (env.lensFlare) {
                    ImGui::Checkbox("Realistic / Cinema Flare", &env.lensFlareEnhanced);
                    ImGui::SliderFloat("Flare Intensity", &env.lensFlareIntensity, 0.f, 3.f, "%.2f");
                }
                ImGui::Checkbox("Underwater Rays", &env.underwaterRays);
                if (env.underwaterRays) {
                    ImGui::SliderFloat("Rays Intensity", &env.underwaterRaysIntensity, 0.f, 3.f, "%.2f");
                }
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
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)s.screenFbo);
    if (uikitRbo != 0) glBindRenderbuffer(GL_RENDERBUFFER, uikitRbo);
    glViewport(0, 0, s.width, s.height);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    SDL_GL_SwapWindow(s.window);
}

} // namespace

int main(int, char**) {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);

    AppState s;
    const char* title =
#ifdef FORGE_EDITOR_MOBILE
        "Forge Editor";
#else
        "Forge Player";
#endif
    s.window = SDL_CreateWindow(title, 1280, 720,
        SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!s.window) {
        SDL_Log("SDL_CreateWindow failed: %s", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    s.glCtx = SDL_GL_CreateContext(s.window);
    if (!s.glCtx) {
        SDL_Log("SDL_GL_CreateContext failed: %s", SDL_GetError());
        SDL_DestroyWindow(s.window);
        SDL_Quit();
        return 1;
    }
    SDL_GL_MakeCurrent(s.window, s.glCtx);
    SDL_GL_SetSwapInterval(1);
    {
        const SDL_PropertiesID props = SDL_GetWindowProperties(s.window);
        s.screenFbo = (GLint)SDL_GetNumberProperty(props, SDL_PROP_WINDOW_UIKIT_OPENGL_FRAMEBUFFER_NUMBER, 0);
    }
    SDL_GetWindowSize(s.window, &s.logW, &s.logH);
    SDL_GetWindowSizeInPixels(s.window, &s.width, &s.height);

    s.renderer.init();
    buildWorld(s, false);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    const float uiScale = std::clamp((float)s.logH / 360.f, 0.85f, 1.45f);
    io.FontGlobalScale = uiScale;
    applyTheme(uiScale);
    ImGui_ImplSDL3_InitForOpenGL(s.window, s.glCtx);
    ImGui_ImplOpenGL3_Init("#version 300 es");

    Uint64 lastTick = SDL_GetPerformanceCounter();
    const double freq = (double)SDL_GetPerformanceFrequency();

    while (s.running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            ImGui_ImplSDL3_ProcessEvent(&ev);
            if (ev.type == SDL_EVENT_QUIT) s.running = false;
            else if (ev.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED || ev.type == SDL_EVENT_WINDOW_RESIZED) {
                SDL_GetWindowSize(s.window, &s.logW, &s.logH);
                SDL_GetWindowSizeInPixels(s.window, &s.width, &s.height);
            } else {
                handleTouchEvent(s, ev);
            }
        }
        const Uint64 now = SDL_GetPerformanceCounter();
        const float dt = std::min((float)((now - lastTick) / freq), 0.05f);
        lastTick = now;
        drawFrame(s, dt);
    }

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    s.renderer.shutdown();
    SDL_GL_DestroyContext(s.glCtx);
    SDL_DestroyWindow(s.window);
    SDL_Quit();
    return 0;
}
