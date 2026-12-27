// Forge Mobile — Desktop Mobile Emulator App
// Uses the real Forge C++ engine_core (OpenGL 3.3, Physics, Water, R6 Character)
// inside a rotatable Phone/Tablet bezel with touch-style virtual thumbstick,
// swipe-to-look, Jump/Dive/Run buttons, and mobile-friendly Hub UI.
// (Native iOS/Android binaries require a separate Xcode / Android NDK + GLES3/Vulkan build.)

#include <glad/gl.h>
#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_opengl3.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include <glm/glm.hpp>
#include <stb_image.h>

#include "engine/Animation.h"
#include "engine/Camera.h"
#include "engine/Character.h"
#include "engine/GameLoop.h"
#include "engine/Physics.h"
#include "engine/Renderer.h"
#include "engine/Scene.h"
#include "engine/Water.h"
#include "AppIcon.h"

using namespace engine;

namespace {

enum class DevicePreset { PhoneLandscape, PhonePortrait, TabletLandscape };

struct MobileGame {
    std::string title;
    std::string subtitle;
    glm::vec3 accent;
    bool obbyVariant = false;
    int likesPct = 98;
};

void buildDemoScene(Scene& scene, bool obby) {
    scene = Scene{};
    scene.environment.timeOfDay = 13.5f;
    scene.environment.animateTime = false;
    scene.environment.waterInteraction = true;
    scene.environment.caustics = true;
    scene.environment.shadows = true;
    scene.environment.shadowQuality = 0; // Mobile-friendly 1024 shadows by default
    scene.environment.reflections = 1;
    scene.environment.clouds = true;
    scene.environment.cloudQuality = 0;

    auto make = [&](const char* name, Shape sh, glm::vec3 pos, glm::vec3 scl, glm::vec3 col,
                    float metal = 0.f, float rough = 0.55f, bool anchored = true) -> EntityId {
        EntityId id = scene.create(name, sh, scene.root());
        Entity* e = scene.get(id);
        e->position = pos;
        e->scale = scl;
        e->color = col;
        e->metallic = metal;
        e->roughness = rough;
        e->anchored = anchored;
        e->collidable = (sh != Shape::Water);
        return id;
    };

    make("Seabed", Shape::Cube, {0.f, -10.f, 0.f}, {400.f, 1.f, 400.f}, {0.72f, 0.65f, 0.48f}, 0.f, 0.92f);
    make("Island", Shape::Cube, {0.f, 0.f, 0.f}, {32.f, 2.f, 32.f}, {0.82f, 0.78f, 0.66f}, 0.f, 0.85f);

    EntityId ocean = make("Ocean", Shape::Water, {0.f, 0.f, 0.f}, {400.f, 1.f, 400.f}, {0.02f, 0.20f, 0.30f}, 0.f, 0.08f);
    if (Entity* w = scene.get(ocean)) {
        w->waveHeight = 0.62f;
        w->waterChop = 1.2f;
        w->waterReflect = 1.0f;
        w->waterClarity = 12.f;
        w->waterRefract = 1.15f;
        w->waterFoam = 1.15f;
    }

    make("Gold",     Shape::Sphere,   {-7.f, 2.2f, -3.f}, {2.4f, 2.4f, 2.4f}, {1.00f, 0.80f, 0.32f}, 1.f, 0.14f);
    make("Chrome",   Shape::Sphere,   {-3.5f, 2.2f, -3.f}, {2.4f, 2.4f, 2.4f}, {0.95f, 0.95f, 0.98f}, 1.f, 0.06f);
    make("Plastic",  Shape::Sphere,   {0.f, 2.2f, -3.f}, {2.4f, 2.4f, 2.4f}, {0.90f, 0.22f, 0.22f}, 0.f, 0.25f);
    make("Brick Pillar", Shape::Cylinder, {8.f, 4.5f, -4.f}, {2.4f, 7.f, 2.4f}, {0.72f, 0.24f, 0.20f}, 0.f, 0.85f);
    EntityId ring = make("Gold Ring", Shape::Torus, {0.f, 3.2f, -9.f}, {5.f, 5.f, 5.f}, {1.00f, 0.77f, 0.34f}, 1.f, 0.2f);
    scene.get(ring)->rotation = {90.f, 0.f, 0.f};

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

    createPlayer(scene, {0.f, 4.f, 8.f}, scene.root());
}

void applyMobileTheme(float s) {
    ImGuiStyle& st = ImGui::GetStyle();
    st = ImGuiStyle();
    ImGui::StyleColorsDark();
    st.WindowRounding    = 14.f;
    st.ChildRounding     = 14.f;
    st.FrameRounding     = 10.f;
    st.PopupRounding     = 12.f;
    st.GrabRounding      = 10.f;
    st.ScrollbarRounding = 8.f;
    st.WindowPadding     = ImVec2(14.f, 12.f);
    st.FramePadding      = ImVec2(12.f, 8.f);
    st.ItemSpacing       = ImVec2(10.f, 9.f);
    st.WindowBorderSize  = 1.f;
    st.ScaleAllSizes(s);

    ImVec4* c = st.Colors;
    c[ImGuiCol_WindowBg]      = ImVec4(0.07f, 0.08f, 0.10f, 1.f);
    c[ImGuiCol_ChildBg]       = ImVec4(0.10f, 0.115f, 0.145f, 1.f);
    c[ImGuiCol_Border]        = ImVec4(0.20f, 0.22f, 0.28f, 0.75f);
    c[ImGuiCol_FrameBg]       = ImVec4(0.13f, 0.15f, 0.19f, 1.f);
    c[ImGuiCol_Button]        = ImVec4(0.15f, 0.175f, 0.22f, 1.f);
    c[ImGuiCol_ButtonHovered] = ImVec4(0.22f, 0.25f, 0.31f, 1.f);
    c[ImGuiCol_ButtonActive]  = ImVec4(0.00f, 0.72f, 0.44f, 1.f);
    c[ImGuiCol_SliderGrab]    = ImVec4(0.00f, 0.78f, 0.48f, 1.f);
    c[ImGuiCol_CheckMark]     = ImVec4(0.00f, 0.84f, 0.52f, 1.f);
}

bool hitCircle(ImVec2 p, ImVec2 c, float r) {
    const float dx = p.x - c.x, dy = p.y - c.y;
    return (dx * dx + dy * dy) <= r * r;
}

} // namespace

int main(int, char**) {
    if (!SDL_Init(SDL_INIT_VIDEO)) return 1;
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);

    SDL_Window* window = SDL_CreateWindow("Forge Mobile Emulator", 1280, 760,
        SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
    if (!window) return 1;
    SDL_GLContext gl = SDL_GL_CreateContext(window);
    if (!gl) return 1;
    SDL_GL_MakeCurrent(window, gl);

    // Embedded Forge app icon
    {
        int iw = 0, ih = 0, in = 0;
        if (unsigned char* px = stbi_load_from_memory(kAppIconPng, (int)kAppIconPngSize, &iw, &ih, &in, 4)) {
            if (SDL_Surface* ico = SDL_CreateSurfaceFrom(iw, ih, SDL_PIXELFORMAT_RGBA32, px, iw * 4)) {
                SDL_SetWindowIcon(window, ico);
                SDL_DestroySurface(ico);
            }
            stbi_image_free(px);
        }
    }

    if (!gladLoadGL((GLADloadfunc)SDL_GL_GetProcAddress)) return 1;
    SDL_GL_SetSwapInterval(1);
    SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    SDL_ShowWindow(window);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    float uiScale = SDL_GetWindowDisplayScale(window) / SDL_GetWindowPixelDensity(window);
    if (uiScale <= 0.f) uiScale = 1.f;
    io.FontGlobalScale = uiScale;
    applyMobileTheme(uiScale);
    ImGui_ImplSDL3_InitForOpenGL(window, gl);
    ImGui_ImplOpenGL3_Init("#version 330 core");

    DevicePreset preset = DevicePreset::PhoneLandscape;
    int activeTab = 0; // 0 Home, 1 Avatar, 2 Settings
    bool inGame = false;
    bool pauseOpen = false;
    bool runToggle = false;
    int graphicsQuality = 1; // 0 Low, 1 Medium, 2 High
    float renderScale = 0.85f;
    float lookSens = 0.22f;
    float fov = 65.f;
    glm::vec3 skin{0.92f, 0.75f, 0.62f};
    glm::vec3 shirt{0.18f, 0.48f, 0.90f};
    glm::vec3 pants{0.18f, 0.22f, 0.30f};

    std::vector<MobileGame> games = {
        {"Tropical Island", "Dynamic water & physics sandbox", {0.10f, 0.60f, 0.48f}, false, 98},
        {"Sky Obby", "Jump across floating neon steps", {0.20f, 0.46f, 0.92f}, true, 96},
    };

    Scene scene;
    Renderer renderer;
    renderer.init();
    PhysicsWorld physics;
    Camera camera;
    EntityId playerId = kNoEntity;
    CharacterState charSt;
    CharacterInput charIn;
    glm::vec3 prevPlayerPos{0.f};
    bool hasPrevPlayer = false;
    float orbitDist = 14.f;
    float waterTime = 0.f;
    std::vector<WaterImpulse> impulses;

    // Touch emulation state
    bool stickDragging = false;
    glm::vec2 stickVec{0.f};
    bool lookDragging = false;
    ImVec2 lastLookPos{0.f, 0.f};
    bool jumpHeld = false;
    bool diveHeld = false;

    auto applyQuality = [&]() {
        Environment& env = scene.environment;
        if (graphicsQuality == 0) {
            env.shadows = false; env.clouds = false; env.reflections = 0;
            env.caustics = false; env.bloom = false; env.waterInteraction = false;
        } else if (graphicsQuality == 1) {
            env.shadows = true; env.shadowQuality = 0; env.shadowDistance = 36.f;
            env.clouds = true; env.cloudQuality = 0; env.reflections = 1;
            env.caustics = true; env.bloom = true; env.waterInteraction = true;
        } else {
            env.shadows = true; env.shadowQuality = 1; env.shadowDistance = 48.f;
            env.clouds = true; env.cloudQuality = 1; env.reflections = 1;
            env.caustics = true; env.bloom = true; env.waterInteraction = true;
        }
    };

    auto launchGame = [&](const MobileGame& g) {
        buildDemoScene(scene, g.obbyVariant);
        applyQuality();
        physics.reset();
        impulses.clear();
        playerId = kNoEntity;
        scene.forEach([&](Entity& e) { if (e.player && playerId == kNoEntity) playerId = e.id; });
        if (Entity* pe = scene.get(playerId)) {
            pe->skinColor = skin; pe->shirtColor = shirt; pe->pantsColor = pants;
            applyPlayerColors(scene, playerId);
            prevPlayerPos = pe->position;
            hasPrevPlayer = true;
        }
        charSt = CharacterState{};
        camera.yaw = 0.f; camera.pitch = -15.f; camera.fov = fov;
        orbitDist = 14.f;
        inGame = true;
        pauseOpen = false;
    };

    GameLoop loop;
    loop.onInput = [&] {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            ImGui_ImplSDL3_ProcessEvent(&e);
            if (e.type == SDL_EVENT_QUIT ||
                (e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && e.window.windowID == SDL_GetWindowID(window)))
                loop.stop();
        }
    };

    loop.onUpdate = [&](double dt) {
        if (!inGame || pauseOpen) return;
        waterTime += (float)dt;

        // Combine virtual thumbstick + optional keyboard fallback (WASD/Arrows/Space/C)
        glm::vec2 move = stickVec;
        float kx = (ImGui::IsKeyDown(ImGuiKey_D) || ImGui::IsKeyDown(ImGuiKey_RightArrow) ? 1.f : 0.f)
                 - (ImGui::IsKeyDown(ImGuiKey_A) || ImGui::IsKeyDown(ImGuiKey_LeftArrow)  ? 1.f : 0.f);
        float kz = (ImGui::IsKeyDown(ImGuiKey_W) || ImGui::IsKeyDown(ImGuiKey_UpArrow)    ? 1.f : 0.f)
                 - (ImGui::IsKeyDown(ImGuiKey_S) || ImGui::IsKeyDown(ImGuiKey_DownArrow)  ? 1.f : 0.f);
        if (glm::length(glm::vec2(kx, kz)) > 0.05f) move = glm::vec2(kx, kz);

        const float yawRad = glm::radians(camera.yaw);
        const glm::vec2 fwd(std::sin(yawRad), -std::cos(yawRad));
        const glm::vec2 right(std::cos(yawRad), std::sin(yawRad));
        glm::vec2 worldMv = right * move.x + fwd * move.y;
        if (glm::length(worldMv) > 1.f) worldMv = glm::normalize(worldMv);

        charIn = CharacterInput{};
        charIn.move = worldMv;
        charIn.jump = jumpHeld || ImGui::IsKeyDown(ImGuiKey_Space);
        charIn.dive = diveHeld || ImGui::IsKeyDown(ImGuiKey_C);
        charIn.run = runToggle || ImGui::IsKeyDown(ImGuiKey_LeftShift);
        charIn.pitch = camera.pitch;
        charIn.facingYaw = camera.yaw;

        if (Entity* pe = scene.get(playerId)) {
            prevPlayerPos = pe->position;
            hasPrevPlayer = true;
            stepCharacter(scene, playerId, charSt, charIn, (float)dt, waterTime, &impulses);
        }
        physics.step(scene, (float)dt, waterTime, &impulses);
    };

    loop.onRender = [&](double alpha) {
        int winW = 0, winH = 0;
        SDL_GetWindowSizeInPixels(window, &winW, &winH);
        if (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) { SDL_Delay(10); return; }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        const ImVec2 disp = io.DisplaySize;

        // ---- Emulator Control Bar (outside the phone frame) ----
        const float barH = 44.f * uiScale;
        ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(disp.x, barH));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.f * uiScale, 8.f * uiScale));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.055f, 0.062f, 0.080f, 1.f));
        ImGui::Begin("##EmuBar", nullptr,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar);
        ImGui::TextColored(ImVec4(0.00f, 0.85f, 0.52f, 1.f), "FORGE MOBILE");
        ImGui::SameLine(0.f, 8.f * uiScale);
        ImGui::TextDisabled("Emulator");
        ImGui::SameLine(0.f, 24.f * uiScale);
        auto devBtn = [&](const char* label, DevicePreset p) {
            const bool act = (preset == p);
            if (act) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.00f, 0.65f, 0.40f, 0.35f));
            if (ImGui::Button(label)) preset = p;
            if (act) ImGui::PopStyleColor();
        };
        devBtn("Phone Landscape", DevicePreset::PhoneLandscape);
        ImGui::SameLine(0.f, 6.f * uiScale);
        devBtn("Phone Portrait", DevicePreset::PhonePortrait);
        ImGui::SameLine(0.f, 6.f * uiScale);
        devBtn("Tablet", DevicePreset::TabletLandscape);
        ImGui::SameLine(0.f, 20.f * uiScale);
        ImGui::TextDisabled(inGame ? "Drag left stick to move  |  Swipe right side to look" : "Touch-emulated Mobile Hub");
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);

        // Compute centered phone/tablet viewport inside remaining area
        const float targetW = (preset == DevicePreset::PhonePortrait) ? 390.f : (preset == DevicePreset::TabletLandscape ? 1024.f : 860.f);
        const float targetH = (preset == DevicePreset::PhonePortrait) ? 800.f : (preset == DevicePreset::TabletLandscape ? 640.f : 400.f);
        const float availW = std::max(disp.x - 48.f * uiScale, 200.f);
        const float availH = std::max(disp.y - barH - 48.f * uiScale, 200.f);
        const float fit = std::min(availW / targetW, availH / targetH);
        const ImVec2 scrSize(targetW * fit, targetH * fit);
        const ImVec2 scrMin((disp.x - scrSize.x) * 0.5f, barH + (disp.y - barH - scrSize.y) * 0.5f);
        const ImVec2 scrMax(scrMin.x + scrSize.x, scrMin.y + scrSize.y);

        // Phone bezel background
        ImDrawList* bg = ImGui::GetBackgroundDrawList();
        bg->AddRectFilled(ImVec2(0, barH), disp, IM_COL32(16, 19, 25, 255));
        const float bz = 14.f * uiScale;
        bg->AddRectFilled(ImVec2(scrMin.x - bz, scrMin.y - bz), ImVec2(scrMax.x + bz, scrMax.y + bz),
                          IM_COL32(26, 30, 38, 255), 28.f * uiScale);
        bg->AddRect(ImVec2(scrMin.x - bz, scrMin.y - bz), ImVec2(scrMax.x + bz, scrMax.y + bz),
                    IM_COL32(62, 70, 86, 200), 28.f * uiScale, 0, 2.f);

        // ---- Inside Emulated Mobile Screen ----
        ImGui::SetNextWindowPos(scrMin, ImGuiCond_Always);
        ImGui::SetNextWindowSize(scrSize, ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 18.f * uiScale);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::Begin("##MobileScreen", nullptr,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar);
        ImDrawList* dl = ImGui::GetWindowDrawList();

        if (inGame) {
            // Smooth fixed-timestep interpolation for both player and camera
            bool restorePlayer = false;
            glm::vec3 savedPos{0.f};
            if (Entity* pe = scene.get(playerId)) {
                savedPos = pe->position;
                const glm::vec3 smooth = (hasPrevPlayer && glm::length(savedPos - prevPlayerPos) < 6.f)
                    ? glm::mix(prevPlayerPos, savedPos, (float)std::clamp(alpha, 0.0, 1.0))
                    : savedPos;
                pe->position = smooth;
                restorePlayer = true;
                camera.fov = fov;
                camera.position = smooth + glm::vec3(0.f, 2.2f, 0.f) - camera.forward() * orbitDist;
            }
            const int rw = std::max((int)(scrSize.x * renderScale), 1);
            const int rh = std::max((int)(scrSize.y * renderScale), 1);
            renderer.resize(rw, rh);
            renderer.render(scene, camera, waterTime, impulses);
            if (restorePlayer) if (Entity* pe = scene.get(playerId)) pe->position = savedPos;
            impulses.clear();

            dl->AddImageRounded((ImTextureID)(intptr_t)renderer.colorTexture(),
                scrMin, scrMax, ImVec2(0, 1), ImVec2(1, 0), IM_COL32(255, 255, 255, 255), 18.f * uiScale);

            // Touch geometry
            const float pad = 22.f * uiScale;
            const float stickR = std::clamp(scrSize.y * 0.145f, 44.f, 64.f);
            const ImVec2 stickCenter(scrMin.x + pad + stickR, scrMax.y - pad - stickR);
            const float jumpR = std::clamp(scrSize.y * 0.115f, 34.f, 52.f);
            const ImVec2 jumpCenter(scrMax.x - pad - jumpR, scrMax.y - pad - jumpR);
            const float diveR = jumpR * 0.72f;
            const ImVec2 diveCenter(jumpCenter.x - jumpR * 2.15f, jumpCenter.y + jumpR * 0.2f);
            const ImVec2 runCenter(jumpCenter.x, jumpCenter.y - jumpR * 2.0f);
            const float runR = jumpR * 0.62f;
            const ImVec2 menuPos(scrMin.x + 14.f * uiScale, scrMin.y + 14.f * uiScale);
            const float menuS = 38.f * uiScale;

            // Touch handling
            const ImVec2 mp = io.MousePos;
            const bool insideScr = mp.x >= scrMin.x && mp.x <= scrMax.x && mp.y >= scrMin.y && mp.y <= scrMax.y;
            if (!pauseOpen) {
                if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && insideScr) {
                    if (mp.x >= menuPos.x && mp.x <= menuPos.x + menuS && mp.y >= menuPos.y && mp.y <= menuPos.y + menuS) {
                        pauseOpen = true;
                    } else if (hitCircle(mp, jumpCenter, jumpR)) {
                        jumpHeld = true;
                    } else if (charSt.inWater && hitCircle(mp, diveCenter, diveR)) {
                        diveHeld = true;
                    } else if (hitCircle(mp, runCenter, runR)) {
                        runToggle = !runToggle;
                    } else if (hitCircle(mp, stickCenter, stickR * 1.35f)) {
                        stickDragging = true;
                    } else {
                        lookDragging = true;
                        lastLookPos = mp;
                    }
                }
                if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
                    stickDragging = false;
                    stickVec = glm::vec2(0.f);
                    lookDragging = false;
                    jumpHeld = false;
                    diveHeld = false;
                }
                if (stickDragging) {
                    glm::vec2 d((mp.x - stickCenter.x) / stickR, -(mp.y - stickCenter.y) / stickR);
                    const float l = glm::length(d);
                    if (l > 1.f) d /= l;
                    stickVec = d;
                }
                if (lookDragging) {
                    camera.yaw += (mp.x - lastLookPos.x) * lookSens;
                    camera.pitch = std::clamp(camera.pitch - (mp.y - lastLookPos.y) * lookSens, -78.f, 65.f);
                    lastLookPos = mp;
                }
                if (insideScr && io.MouseWheel != 0.f) {
                    orbitDist = std::clamp(orbitDist - io.MouseWheel * 1.5f, 4.f, 38.f);
                }
            }

            // Draw translucent touch controls
            dl->AddCircleFilled(stickCenter, stickR, IM_COL32(15, 18, 24, 95), 36);
            dl->AddCircle(stickCenter, stickR, IM_COL32(255, 255, 255, 110), 36, 2.f);
            const ImVec2 knob(stickCenter.x + stickVec.x * stickR * 0.58f,
                              stickCenter.y - stickVec.y * stickR * 0.58f);
            dl->AddCircleFilled(knob, stickR * 0.42f, IM_COL32(255, 255, 255, stickDragging ? 195 : 135), 28);

            // Jump button
            dl->AddCircleFilled(jumpCenter, jumpR, jumpHeld ? IM_COL32(0, 195, 118, 195) : IM_COL32(15, 18, 24, 115), 32);
            dl->AddCircle(jumpCenter, jumpR, IM_COL32(255, 255, 255, 140), 32, 2.f);
            const ImVec2 jTxt = ImGui::CalcTextSize("JUMP");
            dl->AddText(ImVec2(jumpCenter.x - jTxt.x * 0.5f, jumpCenter.y - jTxt.y * 0.5f), IM_COL32(255, 255, 255, 240), "JUMP");

            // Dive button (shown when in water)
            if (charSt.inWater) {
                dl->AddCircleFilled(diveCenter, diveR, diveHeld ? IM_COL32(45, 155, 255, 195) : IM_COL32(15, 18, 24, 115), 28);
                dl->AddCircle(diveCenter, diveR, IM_COL32(255, 255, 255, 140), 28, 1.8f);
                const ImVec2 dTxt = ImGui::CalcTextSize("DIVE");
                dl->AddText(ImVec2(diveCenter.x - dTxt.x * 0.5f, diveCenter.y - dTxt.y * 0.5f), IM_COL32(255, 255, 255, 240), "DIVE");
            }

            // Run toggle button
            dl->AddCircleFilled(runCenter, runR, runToggle ? IM_COL32(0, 185, 112, 185) : IM_COL32(15, 18, 24, 110), 28);
            dl->AddCircle(runCenter, runR, IM_COL32(255, 255, 255, 130), 28, 1.5f);
            const char* rLab = runToggle ? "RUN" : "WALK";
            const ImVec2 rTxt = ImGui::CalcTextSize(rLab);
            dl->AddText(ImVec2(runCenter.x - rTxt.x * 0.5f, runCenter.y - rTxt.y * 0.5f), IM_COL32(255, 255, 255, 235), rLab);

            // Top-left menu icon button
            dl->AddRectFilled(menuPos, ImVec2(menuPos.x + menuS, menuPos.y + menuS), IM_COL32(15, 18, 24, 155), 10.f);
            for (int i = 0; i < 3; ++i) {
                const float ly = menuPos.y + 11.f * uiScale + i * 8.f * uiScale;
                dl->AddLine(ImVec2(menuPos.x + 10.f * uiScale, ly), ImVec2(menuPos.x + menuS - 10.f * uiScale, ly),
                            IM_COL32(255, 255, 255, 240), 2.2f);
            }

            // Pause & Mobile Settings overlay
            if (pauseOpen) {
                dl->AddRectFilled(scrMin, scrMax, IM_COL32(6, 8, 12, 145), 18.f * uiScale);
                const float mw = std::min(scrSize.x - 40.f, 340.f * uiScale);
                ImGui::SetCursorPos(ImVec2((scrSize.x - mw) * 0.5f, std::max(28.f, (scrSize.y - 310.f * uiScale) * 0.5f)));
                ImGui::BeginChild("##MobPause", ImVec2(mw, 0.f), true, ImGuiWindowFlags_AlwaysAutoResize);
                ImGui::TextColored(ImVec4(0.00f, 0.85f, 0.52f, 1.f), "FORGE MOBILE");
                ImGui::Separator();
                static const char* kQ[3] = {"Low (Fastest)", "Medium (Balanced)", "High"};
                ImGui::SetNextItemWidth(-1.f);
                if (ImGui::Combo("Quality", &graphicsQuality, kQ, 3)) {
                    renderScale = (graphicsQuality == 0) ? 0.65f : (graphicsQuality == 1 ? 0.85f : 1.0f);
                    applyQuality();
                }
                int rp = (int)std::round(renderScale * 100.f);
                ImGui::SetNextItemWidth(-1.f);
                if (ImGui::SliderInt("Res Scale", &rp, 50, 100, "%d%%")) renderScale = (float)rp / 100.f;
                ImGui::SetNextItemWidth(-1.f);
                ImGui::SliderFloat("Look Sens", &lookSens, 0.08f, 0.45f, "%.2f");
                ImGui::Spacing();
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.00f, 0.68f, 0.42f, 1.f));
                if (ImGui::Button("Resume", ImVec2(-1.f, 38.f * uiScale))) pauseOpen = false;
                ImGui::PopStyleColor();
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.72f, 0.19f, 0.22f, 1.f));
                if (ImGui::Button("Leave to Home", ImVec2(-1.f, 36.f * uiScale))) { inGame = false; pauseOpen = false; }
                ImGui::PopStyleColor();
                ImGui::EndChild();
            }
        } else {
            // ---- Mobile Hub Home Screen ----
            const float navH = 54.f * uiScale;
            const float pad = 18.f * uiScale;
            ImGui::SetCursorPos(ImVec2(pad, pad));
            ImGui::BeginChild("##MobBody", ImVec2(scrSize.x - pad * 2.f, scrSize.y - navH - pad * 1.5f), false);
            ImGui::SetWindowFontScale(1.45f);
            ImGui::TextColored(ImVec4(0.00f, 0.85f, 0.52f, 1.f), "FORGE");
            ImGui::SameLine();
            ImGui::Text(activeTab == 0 ? "Home" : (activeTab == 1 ? "Avatar" : "Settings"));
            ImGui::SetWindowFontScale(1.0f);
            ImGui::Spacing();

            if (activeTab == 0) {
                for (size_t i = 0; i < games.size(); ++i) {
                    const auto& g = games[i];
                    ImGui::BeginChild(("##mcard_" + std::to_string(i)).c_str(),
                        ImVec2(-1.f, 96.f * uiScale), true, ImGuiWindowFlags_NoScrollbar);
                    const ImVec2 cp = ImGui::GetCursorScreenPos();
                    const float thumb = 68.f * uiScale;
                    ImDrawList* cdl = ImGui::GetWindowDrawList();
                    cdl->AddRectFilled(cp, ImVec2(cp.x + thumb, cp.y + thumb),
                        IM_COL32((int)(g.accent.r * 220), (int)(g.accent.g * 220), (int)(g.accent.b * 220), 255), 10.f);
                    ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + thumb + 12.f * uiScale, ImGui::GetCursorPosY() + 4.f * uiScale));
                    ImGui::Text("%s", g.title.c_str());
                    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + thumb + 12.f * uiScale);
                    ImGui::TextDisabled("%s", g.subtitle.c_str());
                    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + thumb + 12.f * uiScale);
                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.00f, 0.69f, 0.43f, 1.f));
                    if (ImGui::Button(("PLAY##" + std::to_string(i)).c_str(), ImVec2(96.f * uiScale, 28.f * uiScale))) {
                        launchGame(g);
                    }
                    ImGui::PopStyleColor();
                    ImGui::EndChild();
                    ImGui::Spacing();
                }
            } else if (activeTab == 1) {
                ImGui::TextDisabled("CUSTOMIZE R6 AVATAR");
                ImGui::Spacing();
                ImGui::ColorEdit3("Skin Tone", &skin.x);
                ImGui::ColorEdit3("Shirt Color", &shirt.x);
                ImGui::ColorEdit3("Pants Color", &pants.x);
            } else {
                ImGui::TextDisabled("MOBILE GRAPHICS & TOUCH");
                ImGui::Spacing();
                static const char* kQ[3] = {"Low (Fastest)", "Medium (Balanced)", "High"};
                if (ImGui::Combo("Graphics Quality", &graphicsQuality, kQ, 3)) {
                    renderScale = (graphicsQuality == 0) ? 0.65f : (graphicsQuality == 1 ? 0.85f : 1.0f);
                }
                int rp = (int)std::round(renderScale * 100.f);
                if (ImGui::SliderInt("Resolution Scale", &rp, 50, 100, "%d%%")) renderScale = (float)rp / 100.f;
                ImGui::SliderFloat("Touch Look Sens", &lookSens, 0.08f, 0.45f, "%.2f");
                ImGui::SliderFloat("Field of View", &fov, 55.f, 95.f, "%.0f deg");
            }
            ImGui::EndChild();

            // Bottom mobile tab bar
            ImGui::SetCursorPos(ImVec2(0.f, scrSize.y - navH));
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.055f, 0.064f, 0.082f, 1.f));
            ImGui::BeginChild("##MobNav", ImVec2(scrSize.x, navH), false, ImGuiWindowFlags_NoScrollbar);
            const float tw = scrSize.x / 3.f;
            auto tab = [&](const char* name, int idx) {
                const bool act = (activeTab == idx);
                ImGui::SetCursorPos(ImVec2(tw * idx, 8.f * uiScale));
                ImGui::PushStyleColor(ImGuiCol_Button, act ? ImVec4(0.00f, 0.68f, 0.42f, 0.25f) : ImVec4(0, 0, 0, 0));
                ImGui::PushStyleColor(ImGuiCol_Text, act ? ImVec4(0.00f, 0.86f, 0.54f, 1.f) : ImVec4(0.75f, 0.79f, 0.86f, 1.f));
                if (ImGui::Button(name, ImVec2(tw - 6.f, navH - 16.f * uiScale))) activeTab = idx;
                ImGui::PopStyleColor(2);
            };
            tab("Home", 0);
            tab("Avatar", 1);
            tab("Settings", 2);
            ImGui::EndChild();
            ImGui::PopStyleColor();
        }

        ImGui::End();
        ImGui::PopStyleVar(2);

        ImGui::Render();
        glViewport(0, 0, winW, winH);
        glClearColor(0.06f, 0.07f, 0.09f, 1.f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        SDL_GL_SwapWindow(window);
    };

    loop.run();
    renderer.shutdown();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    SDL_GL_DestroyContext(gl);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
