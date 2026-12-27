#include <sstream>
#define GLM_ENABLE_EXPERIMENTAL
#include "EditorUI.h"
#include <imgui_stdlib.h>

#include <imgui_internal.h>   // DockBuilder + BeginViewportSideBar
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/euler_angles.hpp>

#include "engine/Animation.h"
#include "engine/MeshImport.h"
#include "engine/Picking.h"
#include "engine/Serialization.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>

namespace editor {

using namespace engine;

static const ImVec4 kAccent = ImVec4(0.26f, 0.59f, 0.98f, 1.00f);

// ---------------------------------------------------------------------------
// Theme: dark-gray palette, clear borders, one high-contrast accent color
// ---------------------------------------------------------------------------
void EditorUI::applyTheme(float uiScale) {
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 0.f;
    s.ChildRounding = 3.f;
    s.FrameRounding = 3.f;
    s.PopupRounding = 3.f;
    s.TabRounding = 3.f;
    s.GrabRounding = 3.f;
    s.ScrollbarRounding = 3.f;
    s.WindowBorderSize = 1.f;
    s.FrameBorderSize = 0.f;
    s.WindowPadding = ImVec2(8, 8);
    s.FramePadding = ImVec2(8, 4);
    s.ItemSpacing = ImVec2(8, 5);
    s.SeparatorTextBorderSize = 1.f;
    m_uiScale = uiScale;
    s.ScaleAllSizes(uiScale);

    ImVec4* c = s.Colors;
    const ImVec4 bg0(0.075f, 0.078f, 0.086f, 1.f);   // deepest (viewport surround, inputs)
    const ImVec4 bg1(0.110f, 0.114f, 0.125f, 1.f);   // panels
    const ImVec4 bg2(0.157f, 0.165f, 0.180f, 1.f);   // raised (buttons, headers)
    const ImVec4 bg3(0.216f, 0.227f, 0.247f, 1.f);   // hover
    const ImVec4 border(0.255f, 0.267f, 0.290f, 1.f);
    const ImVec4 accentDim(0.26f, 0.59f, 0.98f, 0.55f);
    const ImVec4 accentSoft(0.26f, 0.59f, 0.98f, 0.30f);

    c[ImGuiCol_Text]                 = ImVec4(0.90f, 0.91f, 0.93f, 1.f);
    c[ImGuiCol_TextDisabled]         = ImVec4(0.48f, 0.50f, 0.54f, 1.f);
    c[ImGuiCol_WindowBg]             = bg1;
    c[ImGuiCol_ChildBg]              = bg0;
    c[ImGuiCol_PopupBg]              = bg1;
    c[ImGuiCol_Border]               = border;
    c[ImGuiCol_FrameBg]              = bg0;
    c[ImGuiCol_FrameBgHovered]       = bg2;
    c[ImGuiCol_FrameBgActive]        = bg3;
    c[ImGuiCol_TitleBg]              = bg0;
    c[ImGuiCol_TitleBgActive]        = bg0;
    c[ImGuiCol_TitleBgCollapsed]     = bg0;
    c[ImGuiCol_MenuBarBg]            = bg0;
    c[ImGuiCol_ScrollbarBg]          = bg0;
    c[ImGuiCol_ScrollbarGrab]        = bg3;
    c[ImGuiCol_ScrollbarGrabHovered] = border;
    c[ImGuiCol_ScrollbarGrabActive]  = accentDim;
    c[ImGuiCol_CheckMark]            = kAccent;
    c[ImGuiCol_SliderGrab]           = kAccent;
    c[ImGuiCol_SliderGrabActive]     = kAccent;
    c[ImGuiCol_Button]               = bg2;
    c[ImGuiCol_ButtonHovered]        = bg3;
    c[ImGuiCol_ButtonActive]         = accentDim;
    c[ImGuiCol_Header]               = accentSoft;
    c[ImGuiCol_HeaderHovered]        = bg3;
    c[ImGuiCol_HeaderActive]         = accentDim;
    c[ImGuiCol_Separator]            = border;
    c[ImGuiCol_SeparatorHovered]     = kAccent;
    c[ImGuiCol_SeparatorActive]      = kAccent;
    c[ImGuiCol_ResizeGrip]           = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ResizeGripHovered]    = accentDim;
    c[ImGuiCol_ResizeGripActive]     = kAccent;
    c[ImGuiCol_Tab]                  = bg0;
    c[ImGuiCol_TabHovered]           = bg3;
    c[ImGuiCol_TabSelected]          = bg1;
    c[ImGuiCol_TabSelectedOverline]  = kAccent;
    c[ImGuiCol_TabDimmed]            = bg0;
    c[ImGuiCol_TabDimmedSelected]    = bg1;
    c[ImGuiCol_DockingPreview]       = accentDim;
    c[ImGuiCol_DockingEmptyBg]       = bg0;
    c[ImGuiCol_NavHighlight]         = kAccent;
    c[ImGuiCol_TextSelectedBg]       = accentSoft;
    c[ImGuiCol_DragDropTarget]       = kAccent;
}

void EditorUI::log(LogLevel level, std::string text) {
    m_log.push_back({level, std::move(text)});
    if (m_log.size() > 2000) m_log.erase(m_log.begin(), m_log.begin() + 500);
}

static std::string trimPath(std::string s) {
    auto bad = [](char c) { return c == ' ' || c == '\t' || c == '"' || c == '\'' || c == '\r' || c == '\n'; };
    while (!s.empty() && bad(s.back())) s.pop_back();
    size_t i = 0;
    while (i < s.size() && bad(s[i])) ++i;
    return s.substr(i);
}

void EditorUI::applyMaterialTo(EntityId id, AssetId material) {
    Entity* e = m_scene.get(id);
    if (e && e->shape != Shape::None && e->shape != Shape::Water && id != m_scene.root()) e->material = material;
}

AssetId EditorUI::addRecipeMaterial(const MaterialRecipe& recipe) {
    Material m;
    std::string err;
    if (!generateMaterial(recipe, m_genFolder, m, err)) { log(LogLevel::Error, "Material generation failed: " + err); return 0; }
    const AssetId id = m_scene.addMaterial(m);
    log(LogLevel::Info, "Created material '" + m.name + "' (color, roughness and normal maps in " + std::string(m_genFolder) + ").");
    return id;
}

// ---------------------------------------------------------------------------
// Setup / scene actions
// ---------------------------------------------------------------------------
bool EditorUI::init() {
    const bool ok = m_renderer.init();
    if (!ok) log(LogLevel::Error, "Renderer error: " + m_renderer.error());
    buildDefaultScene();
    log(LogLevel::Info, "Editor started.");
    log(LogLevel::Info, "Viewport: hold right mouse + W/A/S/D to fly (Q/E = down/up, Shift = faster). Scroll to zoom.");
    log(LogLevel::Info, "Click an object to select it. Keys: Q Select, W Move, E Rotate, R Scale. Ctrl+D duplicate, Del delete.");
    log(LogLevel::Info, "Click 'Lighting & Sky' in the Explorer to edit the sky, sun, clouds and fog. Press Play to control the Player.");
    return ok;
}

void EditorUI::shutdown() {
    for (unsigned& t : m_genSwatch) m_renderer.freeTexture(t);
    for (unsigned& t : m_presetSwatch) m_renderer.freeTexture(t);
    m_renderer.shutdown();
}

void EditorUI::buildDefaultScene() {
    m_scene = Scene();
    clearHistory();
    ensureDefaultAnimations(m_scene);

    Material brick;
    brick.name = "Red Brick"; brick.color = {0.62f, 0.25f, 0.18f}; brick.color2 = {0.75f, 0.72f, 0.66f};
    brick.pattern = 3; brick.patternScale = 1.f; brick.roughness = 0.9f;
    const AssetId brickId = m_scene.addMaterial(brick);
    Material tile;
    tile.name = "Checker Tile"; tile.color = {0.9f, 0.9f, 0.9f}; tile.color2 = {0.12f, 0.12f, 0.14f};
    tile.pattern = 1; tile.patternScale = 2.f; tile.roughness = 0.3f;
    m_scene.addMaterial(tile);
    Material marble;
    marble.name = "Marble"; marble.color = {0.93f, 0.93f, 0.9f}; marble.color2 = {0.35f, 0.38f, 0.45f};
    marble.pattern = 4; marble.patternScale = 3.f; marble.roughness = 0.18f;
    m_scene.addMaterial(marble);

    auto make = [&](const char* name, Shape shape, glm::vec3 pos, glm::vec3 scale, glm::vec3 color,
                    float metallic, float roughness) {
        EntityId id = m_scene.create(name, shape);
        Entity* e = m_scene.get(id);
        e->position = pos; e->scale = scale; e->color = color;
        e->metallic = metallic; e->roughness = roughness;
        return id;
    };

    // Seabed, a sandy island, and an ocean around it
    make("Seabed", Shape::Plane, {0.f, -3.f, 0.f}, {800.f, 1.f, 800.f}, {0.62f, 0.56f, 0.42f}, 0.f, 0.95f);
    make("Island", Shape::Cube, {0.f, -1.5f, 0.f}, {20.f, 4.f, 20.f}, {0.76f, 0.68f, 0.50f}, 0.f, 0.92f);
    EntityId ocean = make("Ocean", Shape::Water, {0.f, 0.f, 0.f}, {400.f, 1.f, 400.f}, {0.02f, 0.20f, 0.30f}, 0.f, 0.f);
    m_scene.get(ocean)->collidable = false;

    // Material showcase on the island
    make("Gold",     Shape::Sphere, {-6.f, 1.5f, -4.f}, {2.f, 2.f, 2.f}, {1.00f, 0.77f, 0.34f}, 1.0f, 0.22f);
    make("Chrome",   Shape::Sphere, {-2.f, 1.5f, -4.f}, {2.f, 2.f, 2.f}, {0.90f, 0.90f, 0.92f}, 1.0f, 0.05f);
    make("Plastic",  Shape::Sphere, { 2.f, 1.5f, -4.f}, {2.f, 2.f, 2.f}, {0.80f, 0.12f, 0.10f}, 0.0f, 0.30f);
    make("Concrete", Shape::Sphere, { 6.f, 1.5f, -4.f}, {2.f, 2.f, 2.f}, {0.55f, 0.55f, 0.53f}, 0.0f, 0.92f);

    // Shapes and library materials
    EntityId pillar = make("Brick Pillar", Shape::Cylinder, {9.f, 3.5f, 3.f}, {2.5f, 6.f, 2.5f}, {1, 1, 1}, 0.f, 0.9f);
    m_scene.get(pillar)->material = brickId;
    EntityId ring = make("Gold Ring", Shape::Torus, {0.f, 3.f, -8.f}, {5.f, 5.f, 5.f}, {1.00f, 0.77f, 0.34f}, 1.0f, 0.2f);
    m_scene.get(ring)->rotation = {90.f, 0.f, 0.f};

    // Things that move during Play: a crate drops onto the island, a ball drops into the sea and floats
    EntityId crate = make("Crate", Shape::Cube, {4.f, 8.f, 6.f}, {2.f, 2.f, 2.f}, {0.45f, 0.28f, 0.14f}, 0.f, 0.65f);
    m_scene.get(crate)->anchored = false;
    EntityId ball = make("Ball", Shape::Sphere, {22.f, 7.f, 8.f}, {3.f, 3.f, 3.f}, {0.85f, 0.35f, 0.20f}, 0.f, 0.35f);
    m_scene.get(ball)->anchored = false;

    // The player stands on the island (torso center is 3 units above the feet)
    m_selected = createPlayer(m_scene, {-4.f, 3.5f, 7.f});
    m_lightingSelected = false;
}

EntityId EditorUI::spawn(Shape shape, EntityId parent) {
    EntityId id = m_scene.create(shapeName(shape), shape, parent);
    Entity* e = m_scene.get(id);
    switch (shape) {
        case Shape::Cube:     e->scale = {3.f, 3.f, 3.f};   e->color = {0.85f, 0.45f, 0.30f}; break;
        case Shape::Sphere:   e->scale = {3.f, 3.f, 3.f};   e->color = {0.30f, 0.65f, 0.85f}; break;
        case Shape::Plane:    e->scale = {12.f, 1.f, 12.f}; e->color = {0.45f, 0.75f, 0.45f}; break;
        case Shape::Cylinder: e->scale = {3.f, 4.f, 3.f};   e->color = {0.65f, 0.45f, 0.85f}; break;
        case Shape::Cone:     e->scale = {3.f, 4.f, 3.f};   e->color = {0.90f, 0.75f, 0.30f}; break;
        case Shape::Torus:    e->scale = {4.f, 4.f, 4.f};   e->color = {0.35f, 0.80f, 0.65f}; break;
        case Shape::Wedge:    e->scale = {4.f, 3.f, 4.f};   e->color = {0.75f, 0.55f, 0.45f}; break;
        case Shape::Water:    e->scale = {40.f, 1.f, 40.f}; e->color = {0.02f, 0.20f, 0.30f}; e->collidable = false; break;
        default: break;
    }
    // Appear right in front of the editor camera
    const glm::vec3 worldPos = m_camera.position + m_camera.forward() * 10.f;
    e->position = glm::vec3(glm::inverse(m_scene.worldMatrix(e->parent)) * glm::vec4(worldPos, 1.f));
    m_selected = id;
    m_lightingSelected = false;
    log(LogLevel::Info, std::string("Inserted ") + shapeName(shape) + ".");
    return id;
}

EntityId EditorUI::spawnMesh(AssetId mesh) {
    const MeshAsset* asset = m_scene.findMesh(mesh);
    if (!asset) return kNoEntity;
    EntityId id = m_scene.create(asset->name, Shape::Mesh, m_scene.root());
    Entity* e = m_scene.get(id);
    e->mesh = mesh;
    e->scale = glm::vec3(6.f);
    e->color = {0.8f, 0.8f, 0.82f};
    e->position = m_camera.position + m_camera.forward() * 12.f;
    m_selected = id;
    m_lightingSelected = false;
    log(LogLevel::Info, "Inserted model '" + asset->name + "'.");
    return id;
}

EntityId EditorUI::spawnLight(int type) {
    EntityId id = m_scene.create(type == 2 ? "Spot Light" : "Point Light", Shape::None, m_scene.root());
    Entity* e = m_scene.get(id);
    e->lightType = type;
    e->position = m_camera.position + m_camera.forward() * 10.f + glm::vec3(0.f, 2.f, 0.f);
    if (type == 2) e->rotation.x = -90.f;          // spot lights shine along their -Z axis: start pointing down
    m_selected = id;
    m_lightingSelected = false;
    log(LogLevel::Info, std::string("Inserted a ") + (type == 2 ? "spot" : "point") + " light. Move it with the gizmo; edit it in Properties.");
    return id;
}

EntityId EditorUI::spawnPlayer() {
    glm::vec3 p = m_camera.position + m_camera.forward() * 12.f;
    // stand on whatever is below that spot
    const EntityId below = pickEntity(m_scene, glm::vec3(p.x, 2000.f, p.z), glm::vec3(0, -1, 0));
    float top = p.y - 3.f;
    if (const Entity* e = m_scene.get(below)) top = entityAabb(m_scene, *e).mx.y;
    p.y = top + 3.f;
    EntityId id = createPlayer(m_scene, p, m_scene.root());
    m_selected = id;
    m_lightingSelected = false;
    log(LogLevel::Info, "Inserted Player. Press Play: WASD move, Space jump, Shift run, right mouse to look.");
    return id;
}

void EditorUI::duplicateSelected() {
    if (m_selected == kNoEntity || m_selected == m_scene.root()) return;
    EntityId n = m_scene.duplicate(m_selected);
    if (n != kNoEntity) { m_selected = n; log(LogLevel::Info, "Duplicated."); }
}

void EditorUI::deleteSelected() {
    if (m_selected == kNoEntity || m_selected == m_scene.root()) return;
    m_pendingDelete = m_selected;
}

void EditorUI::newScene() {
    if (m_playing) stopPlay();
    m_scene = Scene();
    clearHistory();
    m_selected = kNoEntity;
    m_currentFile.clear();
    m_animClip.clear();
    log(LogLevel::Info, "New empty scene.");
}

bool EditorUI::saveSceneTo(const std::string& rawPath) {
    const std::string path = trimPath(rawPath);
    std::string err;
    const Scene& src = m_playing ? m_savedScene : m_scene;
    if (!saveScene(src, path, err)) { log(LogLevel::Error, "Save failed: " + err); return false; }
    m_currentFile = path;
    clearHistory();
    std::snprintf(m_filePath, sizeof(m_filePath), "%s", path.c_str());
    log(LogLevel::Info, "Saved scene to " + path);
    return true;
}

bool EditorUI::openSceneFrom(const std::string& rawPath) {
    const std::string path = trimPath(rawPath);
    if (m_playing) stopPlay();
    std::string err;
    if (!loadScene(m_scene, path, err)) { log(LogLevel::Error, "Open failed: " + err); return false; }
    m_currentFile = path;
    m_selected = kNoEntity;
    m_lightingSelected = false;
    m_animClip.clear();
    m_editMaterial = 0;
    bool hasPlayer = false;
    m_scene.forEach([&](const Entity& e) { if (e.player) hasPlayer = true; });
    if (hasPlayer) ensureDefaultAnimations(m_scene);
    clearHistory();
    std::snprintf(m_filePath, sizeof(m_filePath), "%s", path.c_str());
    log(LogLevel::Info, "Opened " + path);
    return true;
}

void EditorUI::importMesh(const std::string& rawPath) {
    const std::string path = trimPath(rawPath);
    if (path.empty()) { log(LogLevel::Warning, "Enter or choose a .obj file first."); return; }
    std::string err;
    auto mesh = importObj(path, err);
    if (!mesh) { log(LogLevel::Error, "Import failed: " + err); return; }
    const AssetId id = m_scene.addMesh(mesh);
    log(LogLevel::Info, "Imported model '" + mesh->name + "' (" + std::to_string(mesh->indices.size() / 3) + " triangles).");
    spawnMesh(id);
}

void EditorUI::fileChosen(const std::string& kind, const std::string& path) {
    if (kind == "mesh") {
        std::snprintf(m_meshPath, sizeof(m_meshPath), "%s", path.c_str());
        importMesh(path);
    } else if (kind == "texture") {
        std::snprintf(m_texPath, sizeof(m_texPath), "%s", path.c_str());
        if (Material* m = m_scene.findMaterial(m_editMaterial)) m->texturePath = path;
    } else if (kind == "normal") {
        if (Material* m = m_scene.findMaterial(m_editMaterial)) m->normalPath = path;
    } else if (kind == "roughness") {
        if (Material* m = m_scene.findMaterial(m_editMaterial)) {
            if (m->roughnessPath.empty()) m->roughness = 1.f;   // so the map is used as painted
            m->roughnessPath = path;
        }
    } else if (kind == "face") {
        if (Entity* head = m_scene.get(m_scene.findByName(rigRoot(), "Head")))
            if (Material* fm = m_scene.findMaterial(head->material)) fm->texturePath = path;
    } else if (kind == "scene-open") {
        openSceneFrom(path);
        m_fileMode = 0;
    } else if (kind == "scene-save") {
        saveSceneTo(path);
        m_fileMode = 0;
    }
}

EntityId EditorUI::firstPlayer() const {
    EntityId found = kNoEntity;
    m_scene.forEach([&](const Entity& e) { if (found == kNoEntity && e.player) found = e.id; });
    return found;
}

// The object whose children are animated: the player the selection belongs to, else the selection itself.
EntityId EditorUI::rigRoot() const {
    if (m_selected == kNoEntity || m_selected == m_scene.root()) return kNoEntity;
    EntityId cur = m_selected;
    while (cur != kNoEntity && cur != m_scene.root()) {
        const Entity* e = m_scene.get(cur);
        if (!e) break;
        if (e->player) return cur;
        cur = e->parent;
    }
    return m_selected;
}

void EditorUI::startPlay() {
    m_savedScene = m_scene;          // snapshot: Stop restores exactly this
    m_physics.reset();
    m_chars.clear();
    m_animTimes.clear();
    m_animPlaying = false;
    m_firstPerson = false;
    m_playing = true;
    m_keysDown.clear();
    m_keysPressed.clear();
    m_scripts.start(m_scene, [this](bool isError, const std::string& text) {
        log(isError ? LogLevel::Error : LogLevel::Info, isError ? "Script error: " + text : text);
    });
    if (firstPlayer() != kNoEntity) {
        m_camera.pitch = -14.f;
        m_orbitDist = 16.f;
        log(LogLevel::Info, "Play started. WASD move, Space jump/swim up, C dive, Shift run, V first person, right mouse look, scroll zoom.");
    } else {
        log(LogLevel::Info, "Play started. Changes made while playing are discarded on Stop.");
    }
}

void EditorUI::stopPlay() {
    m_scripts.stop();
    m_scene = m_savedScene;
    m_playing = false;
    m_chars.clear();
    m_animTimes.clear();
    if (!m_scene.get(m_selected)) m_selected = kNoEntity;
    log(LogLevel::Info, "Play stopped. Scene restored.");
}

void EditorUI::update(double dt) {
    if (!m_playing) return;
    m_scripts.update((float)dt, m_keysDown, m_keysPressed);
    m_keysPressed.clear();                      // each key press is delivered to scripts exactly once
    const EntityId controlled = firstPlayer();
    std::vector<EntityId> players, animated;
    m_scene.forEach([&](const Entity& e) {
        if (e.player) players.push_back(e.id);
        else if (!e.animClip.empty()) animated.push_back(e.id);
    });
    for (EntityId id : players) {
        CharacterInput in;
        if (id == controlled) in = m_input;
        float liveSurf = -1e9f;
        const float* liveSurfPtr = nullptr;
        if (const Entity* pe = m_scene.get(id)) {
            if (const Entity* w = waterAt(m_scene, pe->position.x, pe->position.z); w && w->waterSpill) {
                float d = 0.f;
                if (m_renderer.sampleSweWater(pe->position.x, pe->position.z, liveSurf, d))
                    liveSurfPtr = &liveSurf;
            }
        }
        stepCharacter(m_scene, id, m_chars[id], in, (float)dt, m_waterTime, &m_impulses, liveSurfPtr);
    }
    // Step rigid-body physics AFTER character movement so player-to-object separation always has the final word!
    auto liveWaterFn = [this](float x, float z, float& outSurfY, float& outDepth) {
        return m_renderer.sampleSweWater(x, z, outSurfY, outDepth);
    };
    m_physics.step(m_scene, (float)dt, m_waterTime, &m_impulses, liveWaterFn);
    for (EntityId id : animated) {
        const Entity* e = m_scene.get(id);
        if (!e) continue;
        float& t = m_animTimes[id];
        t += (float)dt;
        if (const AnimationClip* c = m_scene.findClip(e->animClip)) applyClip(m_scene, id, *c, t);
    }
}

// ---------------------------------------------------------------------------
// Frame
// ---------------------------------------------------------------------------
void EditorUI::draw() {
    Environment& env = m_scene.environment;
    ImGuiIO& io = ImGui::GetIO();
    m_waterTime = (float)ImGui::GetTime();
    if (env.animateTime) env.timeOfDay = std::fmod(env.timeOfDay + io.DeltaTime * env.timeSpeed, 24.f);
    m_entityKeysOK = m_entityKeysNext;     // Delete / Ctrl+D only act while pointing at the viewport or explorer
    m_entityKeysNext = false;

    // Player input (camera-relative), consumed by update()
    m_input = CharacterInput();
    if (m_playing && !io.WantTextInput) {
        const float x = (ImGui::IsKeyDown(ImGuiKey_D) ? 1.f : 0.f) - (ImGui::IsKeyDown(ImGuiKey_A) ? 1.f : 0.f);
        const float z = (ImGui::IsKeyDown(ImGuiKey_W) ? 1.f : 0.f) - (ImGui::IsKeyDown(ImGuiKey_S) ? 1.f : 0.f);
        const float yaw = glm::radians(m_camera.yaw);
        const glm::vec2 fwd(std::sin(yaw), -std::cos(yaw)), right(std::cos(yaw), std::sin(yaw));
        glm::vec2 mv = right * x + fwd * z;
        if (glm::length(mv) > 1.f) mv = glm::normalize(mv);
        m_input.move = mv;
        m_input.jump = ImGui::IsKeyDown(ImGuiKey_Space);
        m_input.pitch = m_camera.pitch;
        m_input.run = io.KeyShift;
        m_input.dive = ImGui::IsKeyDown(ImGuiKey_C);
        m_input.lockFacing = m_firstPerson;
        m_input.facingYaw = m_camera.yaw;
    }

    // Keyboard state for scripts
    if (m_playing) {
        m_keysDown.clear();
        if (!io.WantTextInput) {
            auto note = [&](ImGuiKey key, const char* name) {
                if (ImGui::IsKeyDown(key)) m_keysDown.insert(name);
                if (ImGui::IsKeyPressed(key, false)) m_keysPressed.insert(name);
            };
            for (int i = 0; i < 26; ++i) { const char n[2] = {(char)('a' + i), 0}; note((ImGuiKey)(ImGuiKey_A + i), n); }
            for (int i = 0; i < 10; ++i) { const char n[2] = {(char)('0' + i), 0}; note((ImGuiKey)(ImGuiKey_0 + i), n); }
            note(ImGuiKey_Space, "space"); note(ImGuiKey_LeftShift, "shift"); note(ImGuiKey_LeftCtrl, "ctrl");
            note(ImGuiKey_LeftArrow, "left"); note(ImGuiKey_RightArrow, "right"); note(ImGuiKey_UpArrow, "up");
            note(ImGuiKey_DownArrow, "down"); note(ImGuiKey_Enter, "enter"); note(ImGuiKey_Escape, "escape");
            if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_keysDown.insert("mouse1");
            if (ImGui::IsMouseDown(ImGuiMouseButton_Right)) m_keysDown.insert("mouse2");
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) m_keysPressed.insert("mouse1");
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) m_keysPressed.insert("mouse2");
        }
    }

    handleShortcuts();
    if (!m_playing && !m_gizmoDragging && !ImGui::IsAnyItemActive()) {
        if (m_frameStartSig.empty()) { m_frameStartScene = m_scene; m_frameStartSig = sceneSignature(); }
    }
    drawMenuBar();
    drawToolbar();

    ImGuiViewport* vp = ImGui::GetMainViewport();
    if (m_dockId == 0) m_dockId = ImGui::GetID("EditorDockspaceV4");

    ImGuiDockNode* node = ImGui::DockBuilderGetNode(m_dockId);
    const bool noLayout = node == nullptr || (node->IsLeafNode() && node->Windows.Size == 0);
    if (m_resetLayout || noLayout) {
        buildDefaultLayout(m_dockId);
        m_resetLayout = false;
    }
    ImGui::DockSpaceOverViewport(m_dockId, vp);

    drawViewport();
    drawExplorer();
    drawProperties();
    drawEnvironment();
    drawAssets();
    drawAnimation();
    drawConsole();
    drawFileDialog();

    applyPending();
    if (!m_playing && !m_gizmoDragging && !ImGui::IsAnyItemActive() && !m_frameStartSig.empty()) {
        const std::string endSig = sceneSignature();
        if (endSig != m_frameStartSig) {
            m_undoStack.push_back(std::move(m_frameStartScene));
            if (m_undoStack.size() > 60) m_undoStack.erase(m_undoStack.begin());
            m_redoStack.clear();
            m_frameStartScene = m_scene;
            m_frameStartSig = endSig;
        }
    }
    m_mouseDX = m_mouseDY = 0.f;
}

void EditorUI::applyPending() {
    if (m_pendingChild != kNoEntity) {
        const Entity* c = m_scene.get(m_pendingChild);
        const Entity* p = m_scene.get(m_pendingNewParent);
        if (c && p) {
            const std::string msg = "Moved '" + c->name + "' into '" + p->name + "'.";
            if (m_scene.reparent(m_pendingChild, m_pendingNewParent)) log(LogLevel::Info, msg);
        }
        m_pendingChild = m_pendingNewParent = kNoEntity;
    }
    if (m_pendingAdd) {
        spawn(m_pendingAddShape, m_pendingAddParent);
        m_pendingAdd = false;
    }
    if (m_pendingDuplicate != kNoEntity) {
        EntityId n = m_scene.duplicate(m_pendingDuplicate);
        if (n != kNoEntity) { m_selected = n; log(LogLevel::Info, "Duplicated."); }
        m_pendingDuplicate = kNoEntity;
    }
    if (m_pendingDelete != kNoEntity) {
        if (m_scene.isDescendant(m_selected, m_pendingDelete)) m_selected = kNoEntity;
        if (const Entity* e = m_scene.get(m_pendingDelete)) log(LogLevel::Info, "Deleted '" + e->name + "'.");
        m_scene.destroy(m_pendingDelete);
        m_pendingDelete = kNoEntity;
    }
}

std::string EditorUI::sceneSignature() const {
    std::ostringstream oss;
    oss << m_scene.entities().size() << '|' << m_scene.materials.size() << '|' << m_scene.animations.size() << '|';
    m_scene.forEach([&](const Entity& e) {
        oss << e.id << ':' << e.name << ':' << e.parent << ':' << (int)e.shape << ':'
            << e.position.x << ',' << e.position.y << ',' << e.position.z << ':'
            << e.rotation.x << ',' << e.rotation.y << ',' << e.rotation.z << ':'
            << e.scale.x << ',' << e.scale.y << ',' << e.scale.z << ':'
            << e.color.r << ',' << e.color.g << ',' << e.color.b << ':'
            << e.metallic << ',' << e.roughness << ',' << e.emissive << ',' << e.transparency << ',' << e.material << ':'
            << e.anchored << ',' << e.collidable << ',' << e.gravity << ',' << e.mass << ',' << e.pushability << ';';
    });
    for (const Material& m : m_scene.materials) {
        oss << 'M' << m.id << ':' << m.name << ':' << m.color.r << ',' << m.color.g << ',' << m.color.b
            << ':' << m.metallic << ',' << m.roughness << ',' << m.emissive << ',' << m.transparency << ',' << m.pattern << ';';
    }
    return oss.str();
}

void EditorUI::clearHistory() {
    m_undoStack.clear();
    m_redoStack.clear();
    m_frameStartSig.clear();
}

void EditorUI::undo() {
    if (m_playing || m_undoStack.empty()) return;
    m_redoStack.push_back(m_scene);
    if (m_redoStack.size() > 60) m_redoStack.erase(m_redoStack.begin());
    m_scene = std::move(m_undoStack.back());
    m_undoStack.pop_back();
    if (m_selected != kNoEntity && !m_scene.get(m_selected)) m_selected = kNoEntity;
    m_frameStartSig = sceneSignature();
    m_frameStartScene = m_scene;
    log(LogLevel::Info, "Undo (" + std::to_string(m_undoStack.size()) + " left)");
}

void EditorUI::redo() {
    if (m_playing || m_redoStack.empty()) return;
    m_undoStack.push_back(m_scene);
    if (m_undoStack.size() > 60) m_undoStack.erase(m_undoStack.begin());
    m_scene = std::move(m_redoStack.back());
    m_redoStack.pop_back();
    if (m_selected != kNoEntity && !m_scene.get(m_selected)) m_selected = kNoEntity;
    m_frameStartSig = sceneSignature();
    m_frameStartScene = m_scene;
    log(LogLevel::Info, "Redo (" + std::to_string(m_redoStack.size()) + " left)");
}

void EditorUI::handleShortcuts() {
    ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput) return;
    if (m_paintMaterial != 0 && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) m_paintMaterial = 0;
    if (io.KeyCtrl) {
        if (ImGui::IsKeyPressed(ImGuiKey_Z, false) && !m_playing) { if (io.KeyShift) redo(); else undo(); }
        if (ImGui::IsKeyPressed(ImGuiKey_Y, false) && !m_playing) redo();
        if (ImGui::IsKeyPressed(ImGuiKey_D, false) && !m_playing && m_entityKeysOK) duplicateSelected();
        if (ImGui::IsKeyPressed(ImGuiKey_S, false)) {
            if (io.KeyShift || m_currentFile.empty()) m_fileMode = 2; else saveSceneTo(m_currentFile);
        }
        if (ImGui::IsKeyPressed(ImGuiKey_O, false)) m_fileMode = 1;
        if (ImGui::IsKeyPressed(ImGuiKey_N, false)) newScene();
        return;
    }
    if (m_playing || m_flying || io.KeyAlt) return;
    if (ImGui::IsKeyPressed(ImGuiKey_Delete, false) && m_entityKeysOK) deleteSelected();
    if (ImGui::IsKeyPressed(ImGuiKey_Q, false)) m_tool = Tool::Select;
    if (ImGui::IsKeyPressed(ImGuiKey_W, false)) m_tool = Tool::Move;
    if (ImGui::IsKeyPressed(ImGuiKey_E, false)) m_tool = Tool::Rotate;
    if (ImGui::IsKeyPressed(ImGuiKey_R, false)) m_tool = Tool::Scale;
}

void EditorUI::buildDefaultLayout(unsigned int dockId) {
    ImGuiViewport* vp = ImGui::GetMainViewport();

    ImGui::DockBuilderRemoveNode(dockId);
    ImGui::DockBuilderAddNode(dockId, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dockId, vp->WorkSize);

    ImGuiID center = dockId;
    ImGuiID left   = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left,  0.17f, nullptr, &center);
    ImGuiID right  = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.25f, nullptr, &center);
    ImGuiID bottom = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down,  0.36f, nullptr, &center);

    ImGui::DockBuilderDockWindow("Explorer",    left);
    ImGui::DockBuilderDockWindow("Properties",  right);
    ImGui::DockBuilderDockWindow("Environment", right);
    ImGui::DockBuilderDockWindow("Assets",      bottom);
    ImGui::DockBuilderDockWindow("Animation",   bottom);
    ImGui::DockBuilderDockWindow("Console",     bottom);
    ImGui::DockBuilderDockWindow("Viewport",    center);
    ImGui::DockBuilderFinish(dockId);
}

// ---------------------------------------------------------------------------
// Menu bar + file dialog
// ---------------------------------------------------------------------------
void EditorUI::drawMenuBar() {
    if (!ImGui::BeginMainMenuBar()) return;
    const bool hasSel = m_selected != kNoEntity && m_selected != m_scene.root();

    if (ImGui::BeginMenu("File")) {
        if (ImGui::MenuItem("New Scene", "Ctrl+N")) newScene();
        if (ImGui::MenuItem("Open...", "Ctrl+O")) m_fileMode = 1;
        if (ImGui::MenuItem("Save", "Ctrl+S")) {
            if (m_currentFile.empty()) m_fileMode = 2; else saveSceneTo(m_currentFile);
        }
        if (ImGui::MenuItem("Save As...", "Ctrl+Shift+S")) m_fileMode = 2;
        ImGui::Separator();
        if (ImGui::MenuItem("Exit")) m_quit = true;
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Edit")) {
        ImGui::MenuItem("Undo", "Ctrl+Z", false, false);
        ImGui::MenuItem("Redo", "Ctrl+Y", false, false);
        ImGui::Separator();
        if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, hasSel)) duplicateSelected();
        if (ImGui::MenuItem("Delete", "Del", false, hasSel)) deleteSelected();
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Insert")) {
        const Shape shapes[] = {Shape::Cube, Shape::Sphere, Shape::Cylinder, Shape::Cone, Shape::Torus,
                                Shape::Wedge, Shape::Plane, Shape::Water, Shape::None};
        for (Shape sh : shapes)
            if (ImGui::MenuItem(shapeName(sh))) spawn(sh, m_scene.root());
        ImGui::Separator();
        if (ImGui::MenuItem("Point light")) spawnLight(1);
        if (ImGui::MenuItem("Spot light")) spawnLight(2);
        ImGui::Separator();
        if (ImGui::MenuItem("Player (R6 character)")) spawnPlayer();
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("View")) {
        if (ImGui::MenuItem("Reset Layout")) m_resetLayout = true;
        if (ImGui::MenuItem("Reset Camera")) m_camera = Camera();
        ImGui::EndMenu();
    }
    ImGui::EndMainMenuBar();
}

void EditorUI::drawFileDialog() {
    if (m_fileMode != 0) ImGui::OpenPopup("Scene file");
    ImGui::SetNextWindowSize(ImVec2(480.f * m_uiScale, 0.f));
    if (ImGui::BeginPopupModal("Scene file", nullptr, ImGuiWindowFlags_NoResize)) {
        if (m_fileMode == 0) ImGui::CloseCurrentPopup();
        ImGui::TextUnformatted(m_fileMode == 1 ? "Open a scene file" : "Save the scene to a file");
        ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 6.f);
        ImGui::InputText("##scenepath", m_filePath, sizeof(m_filePath));
        ImGui::SameLine();
        if (ImGui::Button("Browse...") && onBrowse) onBrowse(m_fileMode == 1 ? "scene-open" : "scene-save");
        ImGui::TextDisabled("Tip: type a path, e.g. C:\\Users\\you\\myscene.forge");
        ImGui::Spacing();
        if (ImGui::Button(m_fileMode == 1 ? "Open" : "Save", ImVec2(100.f * m_uiScale, 0))) {
            const int mode = m_fileMode;
            m_fileMode = 0;
            if (mode == 1) openSceneFrom(m_filePath); else saveSceneTo(m_filePath);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100.f * m_uiScale, 0))) { m_fileMode = 0; ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
}

// ---------------------------------------------------------------------------
// Toolbar
// ---------------------------------------------------------------------------
bool EditorUI::toolButton(const char* label, Tool tool, const char* tooltip) {
    const bool active = (m_tool == tool);
    if (active) {
        ImGui::PushStyleColor(ImGuiCol_Button, kAccent);
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 1));
    }
    const bool clicked = ImGui::Button(label);
    if (active) ImGui::PopStyleColor(2);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tooltip);
    if (clicked) m_tool = tool;
    return clicked;
}

void EditorUI::drawToolbar() {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoScrollWithMouse;
    const float height = ImGui::GetFrameHeight() + ImGui::GetStyle().WindowPadding.y * 1.0f;

    if (ImGui::BeginViewportSideBar("##Toolbar", vp, ImGuiDir_Up, height, flags)) {
        toolButton("Select", Tool::Select, "Select (Q)");   ImGui::SameLine();
        toolButton("Move",   Tool::Move,   "Move (W)");     ImGui::SameLine();
        toolButton("Rotate", Tool::Rotate, "Rotate (E)");   ImGui::SameLine();
        toolButton("Scale",  Tool::Scale,  "Scale (R) - Drag face handles. Hold Ctrl: from center, Shift: uniform");    ImGui::SameLine();
        ImGui::BeginDisabled(m_playing || m_undoStack.empty());
        if (ImGui::Button("Undo")) undo();
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Undo (Ctrl+Z)");
        ImGui::SameLine();
        ImGui::BeginDisabled(m_playing || m_redoStack.empty());
        if (ImGui::Button("Redo")) redo();
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Redo (Ctrl+Y)");
        ImGui::SameLine();
        if (ImGui::Button(m_gizmoLocal ? "Local" : "World")) m_gizmoLocal = !m_gizmoLocal;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Handles follow the world axes or the object's own axes");
        ImGui::SameLine();
        ImGui::Checkbox("Snap", &m_snap);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 4.f);
        ImGui::DragFloat("##snapstep", &m_snapStep, 0.05f, 0.05f, 100.f, "%.2f");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Snap step (units for move/scale; rotation snaps to 15 degrees)");

        const float w = ImGui::CalcTextSize("  Stop  ").x + ImGui::GetStyle().FramePadding.x * 2.f;
        ImGui::SameLine(ImGui::GetWindowWidth() * 0.5f - w * 0.5f + ImGui::GetFontSize() * 6.f);
        if (!m_playing) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.55f, 0.30f, 1.f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.22f, 0.66f, 0.36f, 1.f));
            if (ImGui::Button("  Play  ", ImVec2(w, 0))) startPlay();
            ImGui::PopStyleColor(2);
        } else {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.70f, 0.24f, 0.24f, 1.f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.82f, 0.30f, 0.30f, 1.f));
            if (ImGui::Button("  Stop  ", ImVec2(w, 0))) stopPlay();
            ImGui::PopStyleColor(2);
        }
    }
    ImGui::End();
}

// ---------------------------------------------------------------------------
// Viewport (camera, picking, gizmo)
// ---------------------------------------------------------------------------
void EditorUI::drawViewport() {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    const bool visible = ImGui::Begin("Viewport", nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    if (!visible) { ImGui::End(); return; }

    ImVec2 size = ImGui::GetContentRegionAvail();
    if (size.x < 8.f) size.x = 8.f;
    if (size.y < 8.f) size.y = 8.f;

    const EntityId player = m_playing ? firstPlayer() : kNoEntity;
    const ImGuiIO& io = ImGui::GetIO();

    // Camera first (so the picture shows this frame's camera)
    auto setCapture = [&](bool on) {
        if (on == m_captured) return;
        if (onMouseCapture) {
            const bool ok = onMouseCapture(on);
            if (on) { m_captureWorks = ok; if (!ok) return; }
        }
        m_captured = on;
    };

    const bool fpLock = (player != 0) && m_firstPerson && !io.WantTextInput;
    if (fpLock || m_flying) { setCapture(true); ImGui::SetMouseCursor(ImGuiMouseCursor_None); }
    if (!fpLock && m_flying && !ImGui::IsMouseDown(ImGuiMouseButton_Right)) { m_flying = false; setCapture(false); }
    if (!fpLock && !m_flying && m_captured) { setCapture(false); }
    if (m_flying || fpLock) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_None);
        const float dx = m_captured ? m_mouseDX : io.MouseDelta.x;
        const float dy = m_captured ? m_mouseDY : io.MouseDelta.y;
        m_camera.yaw   += dx * 0.15f;
        m_camera.pitch -= dy * 0.15f;
        m_camera.pitch = std::clamp(m_camera.pitch, player && !m_firstPerson ? -80.f : -89.f, player && !m_firstPerson ? 60.f : 89.f);
        if (!player) {
            glm::vec3 move(0.f);
            if (ImGui::IsKeyDown(ImGuiKey_W)) move += m_camera.forward();
            if (ImGui::IsKeyDown(ImGuiKey_S)) move -= m_camera.forward();
            if (ImGui::IsKeyDown(ImGuiKey_D)) move += m_camera.right();
            if (ImGui::IsKeyDown(ImGuiKey_A)) move -= m_camera.right();
            if (ImGui::IsKeyDown(ImGuiKey_E)) move += glm::vec3(0, 1, 0);
            if (ImGui::IsKeyDown(ImGuiKey_Q)) move -= glm::vec3(0, 1, 0);
            const float speed = 10.f * (io.KeyShift ? 3.f : 1.f);
            if (glm::length(move) > 0.f) m_camera.position += glm::normalize(move) * speed * io.DeltaTime;
        }
    }

    if (player) {
        const glm::vec3 root = glm::vec3(m_scene.worldMatrix(player)[3]);
        if (m_firstPerson) {   // eyes at the head, looking where the camera looks
            glm::vec3 f = m_camera.forward();
            f.y = 0.f;
            f = glm::length(f) > 1e-4f ? glm::normalize(f) : glm::vec3(0.f, 0.f, -1.f);
            m_camera.position = root + glm::vec3(0.f, 1.75f, 0.f) + f * 0.5f;
        } else {               // third person: orbit around the player
            m_camera.position = root + glm::vec3(0.f, 2.2f, 0.f) - m_camera.forward() * m_orbitDist;
        }
        if (Entity* head = m_scene.get(m_scene.findByName(player, "Head"))) head->visible = !m_firstPerson;
    }

    m_renderer.resize((int)size.x, (int)size.y);
    m_renderer.render(m_scene, m_camera, (float)ImGui::GetTime(), m_impulses);
    m_impulses.clear();
    if (!player) m_renderer.drawSelectionBox(m_scene, m_camera, m_selected);

    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::Image((ImTextureID)(intptr_t)m_renderer.colorTexture(), size, ImVec2(0, 1), ImVec2(1, 0));
    const bool hovered = ImGui::IsItemHovered();
    if (ImGui::IsWindowHovered()) m_entityKeysNext = true;

    const glm::mat4 vp = m_camera.projection(size.x / size.y) * m_camera.view();

    // Drag a material thumbnail onto an object in the viewport
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* pl = ImGui::AcceptDragDropPayload("MATERIAL")) {
            const AssetId mat = *(const AssetId*)pl->Data;
            const float nx = (io.MousePos.x - p0.x) / size.x * 2.f - 1.f;
            const float ny = 1.f - (io.MousePos.y - p0.y) / size.y * 2.f;
            const glm::mat4 inv = glm::inverse(vp);
            const glm::vec4 n = inv * glm::vec4(nx, ny, -1.f, 1.f), f = inv * glm::vec4(nx, ny, 1.f, 1.f);
            const glm::vec3 dir = glm::normalize(glm::vec3(f) / f.w - glm::vec3(n) / n.w);
            applyMaterialTo(pickEntity(m_scene, m_camera.position, dir), mat);
        }
        ImGui::EndDragDropTarget();
    }

    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) { m_flying = true; setCapture(true); m_flying = true; setCapture(true); }
    if ((hovered || m_captured) && io.MouseWheel != 0.f) {
        if (player) {
            if (m_firstPerson) {
                if (io.MouseWheel < 0.f) { m_firstPerson = false; m_orbitDist = 6.f; }   // scroll out: back to third person
            } else {
                m_orbitDist -= io.MouseWheel * 1.5f;
                if (m_orbitDist < 3.5f && io.MouseWheel > 0.f) m_firstPerson = true;   // scroll all the way in: first person
                m_orbitDist = std::clamp(m_orbitDist, 4.f, 45.f);
            }
        }
        else if (!m_flying) m_camera.position += m_camera.forward() * io.MouseWheel * 2.5f;
    }

    // Light icons (editor only): small suns you can click to select
    auto toScreen = [&](const glm::vec3& w, ImVec2& out) {
        const glm::vec4 c = vp * glm::vec4(w, 1.f);
        if (c.w <= 0.01f) return false;
        out = ImVec2(p0.x + (c.x / c.w * 0.5f + 0.5f) * size.x, p0.y + (1.f - (c.y / c.w * 0.5f + 0.5f)) * size.y);
        return true;
    };
    auto lightIconAt = [&](ImVec2 mouse) {
        EntityId best = kNoEntity;
        float bestD = 14.f * m_uiScale;
        m_scene.forEach([&](const Entity& le) {
            ImVec2 sp;
            if (le.lightType == 0 || !toScreen(glm::vec3(m_scene.worldMatrix(le.id)[3]), sp)) return;
            const float d = std::sqrt((sp.x - mouse.x) * (sp.x - mouse.x) + (sp.y - mouse.y) * (sp.y - mouse.y));
            if (d < bestD) { bestD = d; best = le.id; }
        });
        return best;
    };
    if (!m_playing) {
        ImDrawList* idl = ImGui::GetWindowDrawList();
        m_scene.forEach([&](const Entity& le) {
            if (le.lightType == 0) return;
            const glm::mat4 w = m_scene.worldMatrix(le.id);
            ImVec2 sp;
            if (!toScreen(glm::vec3(w[3]), sp)) return;
            const ImU32 col = IM_COL32((int)(std::min(le.lightColor.r, 1.f) * 255), (int)(std::min(le.lightColor.g, 1.f) * 255),
                                       (int)(std::min(le.lightColor.b, 1.f) * 255), le.visible ? 255 : 90);
            const float r = 7.f * m_uiScale;
            idl->AddCircleFilled(sp, r, col);
            idl->AddCircle(sp, r + 3.f * m_uiScale, le.id == m_selected ? IM_COL32(66, 150, 250, 255) : IM_COL32(20, 20, 20, 200), 20, 2.f);
            for (int k = 0; k < 8; ++k) {                      // little rays
                const float a = 6.2831853f * k / 8.f;
                idl->AddLine(ImVec2(sp.x + std::cos(a) * (r + 5.f * m_uiScale), sp.y + std::sin(a) * (r + 5.f * m_uiScale)),
                             ImVec2(sp.x + std::cos(a) * (r + 9.f * m_uiScale), sp.y + std::sin(a) * (r + 9.f * m_uiScale)), col, 1.5f);
            }
            if (le.lightType == 2) {                           // the cone direction
                const glm::vec3 dir = glm::normalize(glm::vec3(w * glm::vec4(0.f, 0.f, -1.f, 0.f)));
                ImVec2 tip;
                if (toScreen(glm::vec3(w[3]) + dir * 3.f, tip)) idl->AddLine(sp, tip, col, 2.f);
            }
        });
    }

    // Gizmo, then click-to-select (disabled while controlling a player)
    if (!player) {
        const bool gizmoUsed = drawGizmo(p0, size, vp, hovered);
        if (!gizmoUsed && hovered && !m_flying && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            const float nx = (io.MousePos.x - p0.x) / size.x * 2.f - 1.f;
            const float ny = 1.f - (io.MousePos.y - p0.y) / size.y * 2.f;
            const glm::mat4 inv = glm::inverse(vp);
            const glm::vec4 n = inv * glm::vec4(nx, ny, -1.f, 1.f);
            const glm::vec4 f = inv * glm::vec4(nx, ny, 1.f, 1.f);
            const glm::vec3 dir = glm::normalize(glm::vec3(f) / f.w - glm::vec3(n) / n.w);
            EntityId hitE = pickEntity(m_scene, m_camera.position, dir);
            if (const EntityId li = lightIconAt(io.MousePos)) hitE = li;
            if (m_paintMaterial != 0) {
                applyMaterialTo(hitE, m_paintMaterial);             // paint mode: apply instead of select
            } else {
                m_selected = hitE;
                if (m_selected != kNoEntity) m_lightingSelected = false;
            }
        }
    }

    // Overlays
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (m_playing) {
        dl->AddText(ImVec2(p0.x + 12.f, p0.y + 10.f), IM_COL32(240, 90, 90, 255),
                    player ? "PLAYING - WASD move, Space jump / swim up, C dive, Shift run, V first person, right mouse look, scroll zoom"
                           : "PLAYING - changes are discarded when you press Stop");
    } else if (m_paintMaterial != 0) {
        const Material* pm = m_scene.findMaterial(m_paintMaterial);
        const std::string t = "PAINT MODE: click an object to apply '" + std::string(pm ? pm->name : "?") + "'.  Esc to stop.";
        dl->AddText(ImVec2(p0.x + 12.f, p0.y + 10.f), IM_COL32(255, 210, 90, 255), t.c_str());
    } else {
        dl->AddText(ImVec2(p0.x + 12.f, p0.y + 10.f), IM_COL32(150, 155, 165, 200),
                    "Right-mouse + WASD to fly, scroll to zoom, click to select");
    }

    ImGui::End();
}

bool EditorUI::drawGizmo(ImVec2 p0, ImVec2 size, const glm::mat4& vp, bool hovered) {
    Entity* e = m_scene.get(m_selected);
    if (!e || m_selected == m_scene.root() || m_tool == Tool::Select) { m_gizmoDragging = false; return false; }

    const glm::mat4 world = m_scene.worldMatrix(m_selected);
    const glm::vec3 origin = glm::vec3(world[3]);
    const glm::mat3 worldRot(glm::normalize(glm::vec3(world[0])), glm::normalize(glm::vec3(world[1])), glm::normalize(glm::vec3(world[2])));
    const bool localFrame = m_gizmoLocal || m_tool == Tool::Scale;     // scaling is always along the object's own axes
    glm::vec3 axes[3] = {glm::vec3(1, 0, 0), glm::vec3(0, 1, 0), glm::vec3(0, 0, 1)};
    if (localFrame) for (int i = 0; i < 3; ++i) axes[i] = worldRot[i];
    const float len = std::max(glm::length(origin - m_camera.position) * 0.18f, 0.3f);
    ImGuiIO& io = ImGui::GetIO();

    auto project = [&](const glm::vec3& w, ImVec2& out) {
        const glm::vec4 c = vp * glm::vec4(w, 1.f);
        if (c.w <= 0.001f) return false;
        out = ImVec2(p0.x + (c.x / c.w * 0.5f + 0.5f) * size.x, p0.y + (1.f - (c.y / c.w * 0.5f + 0.5f)) * size.y);
        return true;
    };
    auto segDist = [](ImVec2 p, ImVec2 a, ImVec2 b) {
        const float abx = b.x - a.x, aby = b.y - a.y;
        float t = ((p.x - a.x) * abx + (p.y - a.y) * aby) / (abx * abx + aby * aby + 1e-6f);
        t = std::clamp(t, 0.f, 1.f);
        const float dx = p.x - (a.x + abx * t), dy = p.y - (a.y + aby * t);
        return std::sqrt(dx * dx + dy * dy);
    };
    // The mouse ray in world space
    glm::vec3 rayO = m_camera.position, rayD(0.f, 0.f, -1.f);
    {
        const float nx = (io.MousePos.x - p0.x) / size.x * 2.f - 1.f;
        const float ny = 1.f - (io.MousePos.y - p0.y) / size.y * 2.f;
        const glm::mat4 inv = glm::inverse(vp);
        const glm::vec4 n = inv * glm::vec4(nx, ny, -1.f, 1.f), f = inv * glm::vec4(nx, ny, 1.f, 1.f);
        rayD = glm::normalize(glm::vec3(f) / f.w - glm::vec3(n) / n.w);
    }

    ImVec2 so(0.f, 0.f);
    const bool hasOrigin = project(origin, so);
    if (m_tool != Tool::Scale && !hasOrigin) return false;
    const ImU32 cols[3] = {IM_COL32(230, 70, 70, 255), IM_COL32(90, 200, 90, 255), IM_COL32(80, 130, 240, 255)};
    const ImU32 hotCol = IM_COL32(255, 220, 80, 255);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    bool consumed = false;

    // ---------------------------------------------------------------- rotation rings
    if (m_tool == Tool::Rotate) {
        const int segs = 72;
        static ImVec2 pts[3][73];
        static bool vis[3][73], front[3][73];
        for (int a = 0; a < 3; ++a) {
            const glm::vec3 u = axes[(a + 1) % 3], v = axes[(a + 2) % 3];
            for (int k = 0; k <= segs; ++k) {
                const float ang = 6.2831853f * (float)k / (float)segs;
                const glm::vec3 P = origin + (u * std::cos(ang) + v * std::sin(ang)) * len;
                vis[a][k] = project(P, pts[a][k]);
                front[a][k] = glm::dot(P - origin, m_camera.position - origin) >= 0.f;
            }
        }
        int hot = -1;
        if (m_gizmoDragging) {
            hot = m_gizmoAxis;
        } else if (hovered && !m_flying) {
            float best = 9.f * m_uiScale;
            for (int a = 0; a < 3; ++a)
                for (int k = 0; k < segs; ++k)
                    if (vis[a][k] && vis[a][k + 1] && front[a][k] && front[a][k + 1]) {
                        const float d = segDist(io.MousePos, pts[a][k], pts[a][k + 1]);
                        if (d < best) { best = d; hot = a; }
                    }
        }
        for (int a = 0; a < 3; ++a)
            for (int k = 0; k < segs; ++k) {
                if (!vis[a][k] || !vis[a][k + 1]) continue;
                const bool fr = front[a][k] && front[a][k + 1];
                ImU32 c = (a == hot) ? hotCol : cols[a];
                if (!fr) c = (c & 0x00FFFFFF) | (70u << 24);                 // the far half of each ring is faint
                dl->AddLine(pts[a][k], pts[a][k + 1], c, (fr ? 3.f : 1.5f) * m_uiScale);
            }

        auto planeHit = [&](const glm::vec3& n, glm::vec3& hit) {
            const float d = glm::dot(rayD, n);
            if (std::abs(d) < 0.05f) return false;                          // looking edge-on at the ring
            hit = rayO + rayD * (glm::dot(origin - rayO, n) / d);
            return true;
        };
        if (!m_gizmoDragging && hot >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            m_gizmoDragging = true;
            m_gizmoAxis = hot;
            m_rotAxis = axes[hot];
            m_rotAccum = 0.f;
            m_rotStartRot = worldRot;
            glm::vec3 hit;
            m_rotGrazing = !planeHit(m_rotAxis, hit);
            if (!m_rotGrazing) { m_rotStartVec = glm::normalize(hit - origin); m_rotLast = m_rotStartVec; }
            consumed = true;
        }
        if (m_gizmoDragging) {
            consumed = true;
            if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                const glm::vec3 n = m_rotAxis;
                glm::vec3 hit;
                if (planeHit(n, hit) && glm::length(hit - origin) > 1e-3f) {
                    const glm::vec3 cur = glm::normalize(hit - origin);
                    if (m_rotGrazing) { m_rotGrazing = false; m_rotLast = cur; m_rotStartVec = cur; }
                    else {
                        m_rotAccum += std::atan2(glm::dot(glm::cross(m_rotLast, cur), n), glm::dot(m_rotLast, cur));
                        m_rotLast = cur;
                    }
                } else {
                    m_rotAccum += io.MouseDelta.x * 0.01f;                  // edge-on: fall back to horizontal mouse motion
                }
                float angle = m_rotAccum;
                if (m_snap) angle = std::round(angle / glm::radians(15.f)) * glm::radians(15.f);

                // New orientation = rotation about the world axis, applied on top of the start orientation
                const glm::mat3 newWorld = glm::mat3(glm::rotate(glm::mat4(1.f), angle, n)) * m_rotStartRot;
                glm::mat3 parentRot(1.f);
                if (e->parent != m_scene.root()) {
                    const glm::mat4 pm = m_scene.worldMatrix(e->parent);
                    parentRot = glm::mat3(glm::normalize(glm::vec3(pm[0])), glm::normalize(glm::vec3(pm[1])), glm::normalize(glm::vec3(pm[2])));
                }
                float ry = 0.f, rx = 0.f, rz = 0.f;
                glm::extractEulerAngleYXZ(glm::mat4(glm::transpose(parentRot) * newWorld), ry, rx, rz);
                e->rotation = glm::degrees(glm::vec3(rx, ry, rz));
                for (int i = 0; i < 3; ++i) if (std::abs(e->rotation[i]) < 1e-3f) e->rotation[i] = 0.f;   // no "-0.0"

                // Show the swept angle as a filled wedge plus a number
                const glm::vec3 start = m_rotStartVec;
                const int steps = std::max(2, (int)(std::abs(angle) / 0.1f));
                ImVec2 prev;
                bool havePrev = project(origin + start * len, prev);
                for (int i = 1; i <= steps; ++i) {
                    const glm::vec3 d = glm::mat3(glm::rotate(glm::mat4(1.f), angle * (float)i / (float)steps, n)) * start;
                    ImVec2 q;
                    if (project(origin + d * len, q) && havePrev)
                        dl->AddTriangleFilled(so, prev, q, IM_COL32(255, 220, 80, 70));
                    prev = q;
                    havePrev = true;
                }
                char label[32];
                std::snprintf(label, sizeof(label), "%+.1f deg", glm::degrees(angle));
                dl->AddText(ImVec2(so.x + 14.f * m_uiScale, so.y - 26.f * m_uiScale), IM_COL32(255, 235, 140, 255), label);
            } else {
                m_gizmoDragging = false;
            }
        }
        return consumed;
    }

    // ---------------------------------------------------------------- scale handles (Roblox Studio-style)
    if (m_tool == Tool::Scale) {
        const glm::vec3 he = m_scene.localHalfExtents(*e);
        const glm::mat4 meshWorld = m_scene.meshMatrix(m_selected);
        const glm::vec3 boxCenter = glm::vec3(meshWorld[3]);
        const glm::vec3 worldHalf(
            glm::length(glm::vec3(world[0])) * he.x,
            glm::length(glm::vec3(world[1])) * he.y,
            glm::length(glm::vec3(world[2])) * he.z);

        // Anchor visual handles around the visible part of huge objects so handles never vanish off-screen
        // or behind the camera when scaling giant slabs/oceans/seabeds.
        const glm::vec3 toBox = boxCenter - m_camera.position;
        const float camDist = std::max(glm::length(toBox), 0.5f);
        const glm::vec3 camFwd = m_camera.forward();
        const float visualReach = std::clamp(camDist * 0.42f, 2.f, 60.f);
        const float handleGap = std::clamp(camDist * 0.045f, 0.12f, 8.f);
        const float handleRadius = 7.5f * m_uiScale;

        // If boxCenter is far away or behind the camera, project the camera onto the object's box
        // to find a nearby visible point along the object for clamping distant handles.
        glm::vec3 visualAnchor = boxCenter;
        {
            ImVec2 testCenter;
            if (!project(boxCenter, testCenter)) {
                const glm::vec3 pAhead = m_camera.position + camFwd * std::clamp(camDist * 0.35f, 4.f, 25.f);
                const glm::vec3 dLocal = pAhead - boxCenter;
                visualAnchor = boxCenter
                    + axes[0] * std::clamp(glm::dot(dLocal, axes[0]), -worldHalf.x, worldHalf.x)
                    + axes[1] * std::clamp(glm::dot(dLocal, axes[1]), -worldHalf.y, worldHalf.y)
                    + axes[2] * std::clamp(glm::dot(dLocal, axes[2]), -worldHalf.z, worldHalf.z);
            }
        }

        auto planeAxisT = [&](const glm::vec3& anchor, const glm::vec3& axis, const glm::vec3& normal, float& outT) {
            const float denom = glm::dot(rayD, normal);
            if (std::abs(denom) < 1e-4f) return false;
            const float tRay = glm::dot(anchor - rayO, normal) / denom;
            if (!std::isfinite(tRay) || tRay < 0.f) return false;
            const glm::vec3 hit = rayO + rayD * tRay;
            outT = glm::dot(hit - anchor, axis);
            return std::isfinite(outT);
        };

        struct ScaleHandle {
            int axis;
            int sign;
            glm::vec3 facePos;      // real world-space face position
            glm::vec3 visFace;      // visually clamped face position (stays visible on huge objects)
            glm::vec3 tipPos;
            ImVec2 sf, st;
            bool okFace, okTip;
            float depth;
        };
        ScaleHandle handles[6];
        for (int a = 0; a < 3; ++a) {
            for (int si = 0; si < 2; ++si) {
                const int idx = a * 2 + si;
                const int sgn = (si == 0) ? 1 : -1;
                const glm::vec3 dir = axes[a] * (float)sgn;
                const glm::vec3 realFace = boxCenter + dir * worldHalf[a];
                glm::vec3 visFace = realFace;
                ImVec2 tmp;
                const bool realVisible = project(realFace, tmp)
                    && tmp.x >= p0.x + 12.f && tmp.x <= p0.x + size.x - 12.f
                    && tmp.y >= p0.y + 12.f && tmp.y <= p0.y + size.y - 12.f;
                if (!realVisible) {
                    const float clampedDist = std::min(worldHalf[a], visualReach);
                    visFace = visualAnchor + dir * clampedDist;
                }
                const glm::vec3 tip = visFace + dir * handleGap;
                handles[idx].axis = a;
                handles[idx].sign = sgn;
                handles[idx].facePos = realFace;
                handles[idx].visFace = visFace;
                handles[idx].tipPos = tip;
                handles[idx].okFace = project(visFace, handles[idx].sf);
                handles[idx].okTip = project(tip, handles[idx].st);
                handles[idx].depth = glm::length(tip - m_camera.position);
            }
        }

        // Hit-test the 6 handles (prefer closest-to-cursor, then closest-to-camera on ties).
        int hotIdx = -1;
        if (m_gizmoDragging) {
            hotIdx = m_gizmoAxis * 2 + (m_scaleSign > 0 ? 0 : 1);
        } else if (hovered && !m_flying) {
            float bestD = handleRadius + 7.f * m_uiScale;
            float bestDepth = 1e30f;
            for (int i = 0; i < 6; ++i) {
                if (!handles[i].okTip) continue;
                const float dx = io.MousePos.x - handles[i].st.x;
                const float dy = io.MousePos.y - handles[i].st.y;
                const float d = std::sqrt(dx * dx + dy * dy);
                const float ds = handles[i].okFace ? segDist(io.MousePos, handles[i].sf, handles[i].st) : d;
                const float pickD = std::min(d, ds + 2.f * m_uiScale);
                if (pickD < bestD - 0.5f || (std::abs(pickD - bestD) <= 0.5f && handles[i].depth < bestDepth)) {
                    bestD = pickD;
                    bestDepth = handles[i].depth;
                    hotIdx = i;
                }
            }
        }

        // Draw far-to-near so nearer orbs cleanly sit on top of occluded ones.
        int order[6] = {0, 1, 2, 3, 4, 5};
        std::sort(order, order + 6, [&](int i, int j) { return handles[i].depth > handles[j].depth; });

        // Faint subtle wireframe box around the object while scaling for clear bounds feedback.
        if (m_gizmoDragging) {
            const glm::vec3 ex = axes[0] * worldHalf.x;
            const glm::vec3 ey = axes[1] * worldHalf.y;
            const glm::vec3 ez = axes[2] * worldHalf.z;
            glm::vec3 corners[8] = {
                boxCenter - ex - ey - ez, boxCenter + ex - ey - ez,
                boxCenter + ex + ey - ez, boxCenter - ex + ey - ez,
                boxCenter - ex - ey + ez, boxCenter + ex - ey + ez,
                boxCenter + ex + ey + ez, boxCenter - ex + ey + ez,
            };
            ImVec2 sc[8];
            bool okC[8];
            for (int i = 0; i < 8; ++i) okC[i] = project(corners[i], sc[i]);
            static const int edges[12][2] = {
                {0,1},{1,2},{2,3},{3,0},{4,5},{5,6},{6,7},{7,4},{0,4},{1,5},{2,6},{3,7}
            };
            const ImU32 boxCol = IM_COL32(255, 220, 90, 110);
            for (auto& ed : edges) {
                if (okC[ed[0]] && okC[ed[1]])
                    dl->AddLine(sc[ed[0]], sc[ed[1]], boxCol, 1.25f * m_uiScale);
            }
        }

        for (int oi = 0; oi < 6; ++oi) {
            const int i = order[oi];
            const ScaleHandle& h = handles[i];
            if (!h.okTip) continue;
            const bool isHot = (i == hotIdx);
            const bool isOpposite = m_gizmoDragging && h.axis == m_gizmoAxis && h.sign == -m_scaleSign;
            const ImU32 baseCol = cols[h.axis];
            const ImU32 col = isHot ? hotCol : baseCol;
            const float r = isHot ? handleRadius * 1.18f : handleRadius;

            if (h.okFace) {
                dl->AddLine(h.sf, h.st, isHot ? hotCol : ((baseCol & 0x00FFFFFF) | (190u << 24)),
                            (isHot ? 3.f : 2.f) * m_uiScale);
            }
            // Dark outline + colored orb + soft specular highlight (classic Roblox Studio look).
            dl->AddCircleFilled(h.st, r + 1.5f * m_uiScale, IM_COL32(15, 18, 22, isOpposite ? 160 : 210));
            dl->AddCircleFilled(h.st, r, col);
            dl->AddCircleFilled(ImVec2(h.st.x - r * 0.3f, h.st.y - r * 0.3f), r * 0.32f,
                                IM_COL32(255, 255, 255, isHot ? 170 : 120));
            if (isHot) {
                dl->AddCircle(h.st, r + 3.f * m_uiScale, IM_COL32(255, 235, 140, 200), 24, 1.5f * m_uiScale);
            }
        }

        // Start dragging on click.
        if (!m_gizmoDragging && hotIdx >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            const ScaleHandle& h = handles[hotIdx];
            m_gizmoDragging = true;
            m_gizmoAxis = h.axis;
            m_scaleSign = h.sign;
            m_startPos = e->position;
            m_startRot = e->rotation;
            m_startScale = e->scale;
            m_startWorld = origin;
            m_scaleStartCenter = boxCenter;
            m_scaleStartHalf = worldHalf;
            m_scaleAxisWorld = axes[h.axis] * (float)h.sign;
            m_scaleDragOrigin = h.tipPos;
            const float localScaleMag = std::max(std::abs(e->scale[h.axis]), 1e-4f);
            m_scaleWorldPerUnit = std::max(glm::length(glm::vec3(world[h.axis])) / localScaleMag, 1e-4f);

            // Lock a single camera-facing drag plane containing the drag axis at mouse-down.
            // Never flip between plane-drag and screen-fallback mid-drag so scaling is 100% smooth.
            const glm::vec3 toCam = m_camera.position - m_scaleDragOrigin;
            const glm::vec3 side = glm::cross(toCam, m_scaleAxisWorld);
            const float sideLen = glm::length(side);
            m_scaleUsePlane = false;
            m_scaleStartT = 0.f;
            if (sideLen > 1e-3f * std::max(glm::length(toCam), 1.f)) {
                m_scaleDragNormal = glm::normalize(glm::cross(m_scaleAxisWorld, side / sideLen));
                if (std::abs(glm::dot(rayD, m_scaleDragNormal)) > 0.08f) {
                    float t0 = 0.f;
                    if (planeAxisT(m_scaleDragOrigin, m_scaleAxisWorld, m_scaleDragNormal, t0)) {
                        m_scaleStartT = t0;
                        m_scaleUsePlane = true;
                    }
                }
            }
            m_gizmoAccum = 0.f;
            consumed = true;
        }

        if (m_gizmoDragging) {
            consumed = true;
            if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                const int a = m_gizmoAxis;
                const bool centerScale = io.KeyCtrl;      // Ctrl: scale symmetrically from center
                const bool uniformScale = io.KeyShift;    // Shift: scale uniformly on all 3 axes

                float rawDeltaWorld = 0.f;
                if (m_scaleUsePlane) {
                    float tNow = m_scaleStartT;
                    if (planeAxisT(m_scaleDragOrigin, m_scaleAxisWorld, m_scaleDragNormal, tNow)) {
                        rawDeltaWorld = tNow - m_scaleStartT;
                        m_gizmoAccum = rawDeltaWorld;
                    } else {
                        rawDeltaWorld = m_gizmoAccum;
                    }
                } else {
                    const int iHot = a * 2 + (m_scaleSign > 0 ? 0 : 1);
                    ImVec2 pA = handles[iHot].okFace ? handles[iHot].sf : so;
                    ImVec2 pB = handles[iHot].okTip ? handles[iHot].st : pA;
                    float dx = pB.x - pA.x, dy = pB.y - pA.y;
                    const float l = std::sqrt(dx * dx + dy * dy) + 1e-6f;
                    const float handleDist = std::max(glm::length(m_scaleDragOrigin - m_camera.position), 0.5f);
                    const float sens = std::clamp(handleDist * 0.008f, 0.01f, 0.5f);
                    m_gizmoAccum += (io.MouseDelta.x * (dx / l) + io.MouseDelta.y * (dy / l)) * sens;
                    rawDeltaWorld = m_gizmoAccum;
                }

                // World-space movement of the dragged face along its outward axis.
                const float step = std::max(m_snapStep, 0.01f);
                const float heAxis = std::max(he[a], 1e-4f);
                // When dragging one side, face move = Δsize; when dragging from center (Ctrl), face move = Δsize / 2.
                float deltaWorldSize = centerScale ? rawDeltaWorld * 2.f : rawDeltaWorld;
                const float startWorldSize = 2.f * m_scaleStartHalf[a];
                float newWorldSize = startWorldSize + deltaWorldSize;
                if (m_snap) {
                    newWorldSize = std::max(step, std::round(newWorldSize / step) * step);
                } else {
                    newWorldSize = std::max(0.01f * 2.f * heAxis * m_scaleWorldPerUnit, newWorldSize);
                }

                // Convert world-space size back to local scale along the dragged axis.
                const float denom = std::max(2.f * heAxis * m_scaleWorldPerUnit, 1e-4f);
                const float newScaleA = std::max(0.01f, newWorldSize / denom);
                const float ratio = newScaleA / std::max(m_startScale[a], 1e-4f);

                glm::vec3 newScale = m_startScale;
                if (uniformScale) {
                    newScale = glm::max(glm::vec3(0.01f), m_startScale * ratio);
                } else {
                    newScale[a] = newScaleA;
                }

                // Compute local-to-parent rotation R_L (Y * X * Z) to keep the opposite face (or center) pinned!
                glm::mat4 rMat(1.f);
                rMat = glm::rotate(rMat, glm::radians(m_startRot.y), glm::vec3(0, 1, 0));
                rMat = glm::rotate(rMat, glm::radians(m_startRot.x), glm::vec3(1, 0, 0));
                rMat = glm::rotate(rMat, glm::radians(m_startRot.z), glm::vec3(0, 0, 1));
                const glm::mat3 rLocal(rMat);

                glm::vec3 anchorLocal = e->meshOffset;
                if (!centerScale) anchorLocal[a] -= (float)m_scaleSign * he[a];
                e->position = m_startPos + rLocal * ((m_startScale - newScale) * anchorLocal);
                e->scale = newScale;

                // Axis guide line through the object + pinned face marker + live dimension pill.
                const glm::vec3 curCenter = glm::vec3(m_scene.meshMatrix(m_selected)[3]);
                const float guideReach = std::min(m_scaleStartHalf[a] + std::abs(deltaWorldSize) + handleGap * 2.f, visualReach + handleGap * 3.f);
                const glm::vec3 lineA = visualAnchor - m_scaleAxisWorld * guideReach;
                const glm::vec3 lineB = visualAnchor + m_scaleAxisWorld * guideReach;
                ImVec2 sLA, sLB;
                if (project(lineA, sLA) && project(lineB, sLB)) {
                    dl->AddLine(sLA, sLB, (cols[a] & 0x00FFFFFF) | (140u << 24), 1.5f * m_uiScale);
                }
                if (!centerScale) {
                    const glm::vec3 oppWorld = curCenter - m_scaleAxisWorld * (glm::length(glm::vec3(m_scene.worldMatrix(m_selected)[a])) * he[a]);
                    ImVec2 sOpp;
                    if (project(oppWorld, sOpp)) {
                        dl->AddCircleFilled(sOpp, 4.f * m_uiScale, IM_COL32(255, 235, 140, 220));
                    }
                }

                const float finalWorldSize = 2.f * heAxis * m_scaleWorldPerUnit * newScale[a];
                const float finalDelta = finalWorldSize - startWorldSize;
                char label[96];
                if (uniformScale) {
                    std::snprintf(label, sizeof(label), "%.2fx (%.2f, %.2f, %.2f)",
                                  ratio, newScale.x, newScale.y, newScale.z);
                } else {
                    static const char* axName[3] = {"X", "Y", "Z"};
                    std::snprintf(label, sizeof(label), "%s: %.2f (%+.2f)", axName[a], finalWorldSize, finalDelta);
                }
                ImVec2 textPos = handles[hotIdx].okTip
                    ? ImVec2(handles[hotIdx].st.x + 14.f * m_uiScale, handles[hotIdx].st.y - 24.f * m_uiScale)
                    : ImVec2(io.MousePos.x + 14.f * m_uiScale, io.MousePos.y - 24.f * m_uiScale);
                ImVec2 textSz = ImGui::CalcTextSize(label);
                dl->AddRectFilled(ImVec2(textPos.x - 5.f * m_uiScale, textPos.y - 3.f * m_uiScale),
                                  ImVec2(textPos.x + textSz.x + 5.f * m_uiScale, textPos.y + textSz.y + 3.f * m_uiScale),
                                  IM_COL32(18, 20, 26, 220), 4.f * m_uiScale);
                dl->AddText(textPos, IM_COL32(255, 238, 150, 255), label);

                const char* hint = "Ctrl: from center   Shift: uniform";
                dl->AddText(ImVec2(p0.x + 12.f, p0.y + size.y - 24.f * m_uiScale),
                            IM_COL32(215, 220, 230, 210), hint);
            } else {
                m_gizmoDragging = false;
            }
        }
        return consumed;
    }

    // ---------------------------------------------------------------- move arrows
    ImVec2 se[3];
    bool ok[3];
    for (int i = 0; i < 3; ++i) ok[i] = project(origin + axes[i] * len, se[i]);
    int hot = -1;
    if (m_gizmoDragging) {
        hot = m_gizmoAxis;
    } else if (hovered && !m_flying) {
        float best = 9.f * m_uiScale;
        for (int i = 0; i < 3; ++i)
            if (ok[i]) {
                const float d = segDist(io.MousePos, so, se[i]);
                if (d < best) { best = d; hot = i; }
            }
    }
    const float s = 7.f * m_uiScale;
    for (int i = 0; i < 3; ++i) {
        if (!ok[i]) continue;
        const ImU32 col = (i == hot) ? hotCol : cols[i];
        dl->AddLine(so, se[i], col, 3.f * m_uiScale);
        float dx = se[i].x - so.x, dy = se[i].y - so.y;
        const float l = std::sqrt(dx * dx + dy * dy) + 1e-6f;
        dx /= l; dy /= l;
        if (m_tool == Tool::Move) {
            dl->AddTriangleFilled(ImVec2(se[i].x + dx * s * 1.8f, se[i].y + dy * s * 1.8f),
                                  ImVec2(se[i].x - dy * s * 0.7f, se[i].y + dx * s * 0.7f),
                                  ImVec2(se[i].x + dy * s * 0.7f, se[i].y - dx * s * 0.7f), col);
        } else {
            dl->AddRectFilled(ImVec2(se[i].x - s * 0.7f, se[i].y - s * 0.7f), ImVec2(se[i].x + s * 0.7f, se[i].y + s * 0.7f), col);
        }
    }

    if (!m_gizmoDragging && hot >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        m_gizmoDragging = true;
        m_gizmoAxis = hot;
        m_gizmoAccum = 0.f;
        m_startPos = e->position; m_startRot = e->rotation; m_startScale = e->scale;
        m_startWorld = origin;
        const float dx = se[hot].x - so.x, dy = se[hot].y - so.y;
        m_gizmoWorldPerPixel = len / (std::sqrt(dx * dx + dy * dy) + 1e-6f);
        consumed = true;
    }
    if (m_gizmoDragging) {
        consumed = true;
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            const int a = m_gizmoAxis;
            float dx = se[a].x - so.x, dy = se[a].y - so.y;
            const float l = std::sqrt(dx * dx + dy * dy) + 1e-6f;
            dx /= l; dy /= l;
            m_gizmoAccum += io.MouseDelta.x * dx + io.MouseDelta.y * dy;

            const float step = std::max(m_snapStep, 0.01f);
            if (m_tool == Tool::Move) {
                float dist = m_gizmoAccum * m_gizmoWorldPerPixel;
                glm::vec3 worldDelta = axes[a] * dist;
                if (m_snap) {
                    if (!localFrame) {      // world axes: snap to the world grid
                        glm::vec3 nw = m_startWorld + worldDelta;
                        nw[a] = std::round(nw[a] / step) * step;
                        worldDelta = nw - m_startWorld;
                    } else {                // object axes: snap the distance moved
                        worldDelta = axes[a] * (std::round(dist / step) * step);
                    }
                }
                const glm::mat4 parentInv = glm::inverse(m_scene.worldMatrix(e->parent));
                e->position = m_startPos + glm::vec3(parentInv * glm::vec4(worldDelta, 0.f));
            } else {
                e->scale = m_startScale;
                e->scale[a] = std::max(0.01f, m_startScale[a] * (1.f + m_gizmoAccum / 120.f));
                if (m_snap) e->scale[a] = std::max(step, std::round(e->scale[a] / step) * step);
            }
        } else {
            m_gizmoDragging = false;
        }
    }
    return consumed;
}

// ---------------------------------------------------------------------------
// Explorer
// ---------------------------------------------------------------------------
void EditorUI::drawExplorerNode(EntityId id) {
    Entity* e = m_scene.get(id);
    if (!e) return;
    const bool isRoot = (id == m_scene.root());

    ImGuiTreeNodeFlags f = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanFullWidth;
    if (e->children.empty()) f |= ImGuiTreeNodeFlags_Leaf;
    if (id == m_selected) f |= ImGuiTreeNodeFlags_Selected;
    if (isRoot) f |= ImGuiTreeNodeFlags_DefaultOpen;

    const bool open = ImGui::TreeNodeEx((void*)(intptr_t)id, f, "%s", e->name.c_str());
    if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) { m_selected = id; m_lightingSelected = false; }

    if (ImGui::BeginPopupContextItem()) {
        m_selected = id;
        m_lightingSelected = false;
        if (ImGui::BeginMenu("Add child")) {
            const Shape shapes[] = {Shape::Cube, Shape::Sphere, Shape::Cylinder, Shape::Cone, Shape::Torus,
                                    Shape::Wedge, Shape::Plane, Shape::Water, Shape::None};
            for (Shape sh : shapes)
                if (ImGui::MenuItem(shapeName(sh))) { m_pendingAdd = true; m_pendingAddShape = sh; m_pendingAddParent = id; }
            ImGui::EndMenu();
        }
        if (!isRoot) {
            if (ImGui::MenuItem("Duplicate", "Ctrl+D")) m_pendingDuplicate = id;
            if (ImGui::MenuItem("Delete", "Del")) m_pendingDelete = id;
        }
        ImGui::EndPopup();
    }

    if (!isRoot && ImGui::BeginDragDropSource()) {
        ImGui::SetDragDropPayload("ENTITY", &id, sizeof(EntityId));
        ImGui::TextUnformatted(e->name.c_str());
        ImGui::EndDragDropSource();
    }
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload("ENTITY")) {
            m_pendingChild = *(const EntityId*)p->Data;
            m_pendingNewParent = id;
        }
        if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload("MATERIAL")) applyMaterialTo(id, *(const AssetId*)p->Data);
        ImGui::EndDragDropTarget();
    }

    if (open) {
        const std::vector<EntityId> kids = e->children;   // copy: the tree may change next frame
        for (EntityId k : kids) drawExplorerNode(k);
        ImGui::TreePop();
    }
}

void EditorUI::drawExplorer() {
    ImGui::Begin("Explorer");
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows)) m_entityKeysNext = true;

    if (ImGui::Selectable("Lighting & Sky", m_lightingSelected && m_selected == kNoEntity)) {
        m_lightingSelected = true;
        m_selected = kNoEntity;
    }
    ImGui::Separator();
    drawExplorerNode(m_scene.root());

    // Empty space below the tree: click to deselect, drop here to move an object to the top level
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    if (avail.y > 8.f) {
        ImGui::InvisibleButton("##explorer_empty", avail);
        if (ImGui::IsItemClicked()) { m_selected = kNoEntity; m_lightingSelected = false; }
        if (ImGui::BeginDragDropTarget()) {
            if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload("ENTITY")) {
                m_pendingChild = *(const EntityId*)p->Data;
                m_pendingNewParent = m_scene.root();
            }
            ImGui::EndDragDropTarget();
        }
    }
    ImGui::End();
}

// ---------------------------------------------------------------------------
// Material presets (shared by objects and library materials)
// ---------------------------------------------------------------------------
namespace {
struct MatPreset { const char* name; glm::vec3 color; float metallic, roughness, emissive, transparency; };
const MatPreset kMatPresets[] = {
    {"Plastic",       {0.80f, 0.15f, 0.12f}, 0.f, 0.35f, 0.f, 0.f},
    {"Matte",         {0.75f, 0.75f, 0.75f}, 0.f, 0.95f, 0.f, 0.f},
    {"Rubber",        {0.08f, 0.08f, 0.09f}, 0.f, 0.90f, 0.f, 0.f},
    {"Concrete",      {0.55f, 0.55f, 0.53f}, 0.f, 0.92f, 0.f, 0.f},
    {"Wood",          {0.45f, 0.28f, 0.14f}, 0.f, 0.65f, 0.f, 0.f},
    {"Sand",          {0.76f, 0.68f, 0.50f}, 0.f, 0.95f, 0.f, 0.f},
    {"Grass",         {0.25f, 0.45f, 0.15f}, 0.f, 0.95f, 0.f, 0.f},
    {"Gold",          {1.00f, 0.77f, 0.34f}, 1.f, 0.25f, 0.f, 0.f},
    {"Copper",        {0.95f, 0.55f, 0.40f}, 1.f, 0.30f, 0.f, 0.f},
    {"Chrome",        {0.90f, 0.90f, 0.92f}, 1.f, 0.05f, 0.f, 0.f},
    {"Brushed metal", {0.75f, 0.76f, 0.78f}, 1.f, 0.45f, 0.f, 0.f},
    {"Glass",         {0.85f, 0.95f, 1.00f}, 0.f, 0.03f, 0.f, 0.85f},
    {"Neon",          {0.20f, 0.90f, 0.80f}, 0.f, 0.40f, 4.f, 0.f},
};

void presetCombo(const char* label, glm::vec3& color, float& metallic, float& roughness, float& emissive, float& transparency) {
    if (ImGui::BeginCombo(label, "Start from a preset...")) {
        for (const MatPreset& p : kMatPresets)
            if (ImGui::Selectable(p.name)) {
                color = p.color; metallic = p.metallic; roughness = p.roughness;
                emissive = p.emissive; transparency = p.transparency;
            }
        ImGui::EndCombo();
    }
}
} // namespace

void EditorUI::drawMaterialEditor(Material& m) {
    char buf[128];
    std::snprintf(buf, sizeof(buf), "%s", m.name.c_str());
    if (ImGui::InputText("Name", buf, sizeof(buf))) m.name = buf;

    presetCombo("##matpreset", m.color, m.metallic, m.roughness, m.emissive, m.transparency);
    ImGui::ColorEdit3("Color", &m.color.x);

    const char* patterns[] = {"None", "Checker", "Stripes", "Bricks", "Noise", "Face (smiley / image decal)"};
    ImGui::Combo("Pattern", &m.pattern, patterns, 6);
    if (m.pattern > 0) {
        ImGui::ColorEdit3(m.pattern == 3 ? "Mortar color" : m.pattern == 5 ? "Face color" : "Second color", &m.color2.x);
        if (m.pattern != 5) ImGui::DragFloat("Pattern size", &m.patternScale, 0.05f, 0.05f, 100.f);
        else ImGui::TextDisabled("Shows on the -Z side. Add an image below to use your own face.");
    }

    // Image texture (type or paste a path, or use Browse)
    ImGui::Separator();
    ImGui::TextUnformatted("Image texture (optional)");
    char tbuf[512];
    std::snprintf(tbuf, sizeof(tbuf), "%s", m.texturePath.c_str());
    ImGui::SetNextItemWidth(-1.f);
    if (ImGui::InputTextWithHint("##texpath", "path to a PNG / JPG / BMP / TGA image", tbuf, sizeof(tbuf))) m.texturePath = trimPath(tbuf);
    if (ImGui::Button("Browse...##color") && onBrowse) onBrowse("texture");
    ImGui::SameLine();
    if (ImGui::Button("Clear image##color")) m.texturePath.clear();
    if (!m.texturePath.empty()) {
        std::string err;
        if (!m_renderer.textureOk(m.texturePath, &err)) ImGui::TextColored(ImVec4(0.95f, 0.4f, 0.4f, 1.f), "%s", err.c_str());
    }
    if (!m.texturePath.empty() || !m.normalPath.empty() || !m.roughnessPath.empty())
        ImGui::DragFloat("Image size", &m.tiling, 0.05f, 0.05f, 200.f, "%.2f units per repeat");
    ImGui::Separator();

    ImGui::SliderFloat("Metallic", &m.metallic, 0.f, 1.f);
    ImGui::SliderFloat("Roughness", &m.roughness, 0.f, 1.f);
    ImGui::SliderFloat("Emissive", &m.emissive, 0.f, 10.f);
    ImGui::SliderFloat("Transparency", &m.transparency, 0.f, 1.f);

    // Detail maps
    auto mapRow = [&](const char* title, const char* hint, const char* kind, std::string& path) {
        ImGui::Separator();
        ImGui::TextUnformatted(title);
        char b[512];
        std::snprintf(b, sizeof(b), "%s", path.c_str());
        ImGui::PushID(kind);
        ImGui::SetNextItemWidth(-1.f);
        if (ImGui::InputTextWithHint("##path", hint, b, sizeof(b))) {
            const bool wasEmpty = path.empty();
            path = trimPath(b);
            if (std::string(kind) == "roughness" && wasEmpty && !path.empty()) m.roughness = 1.f;
        }
        if (ImGui::Button("Browse...") && onBrowse) onBrowse(kind);
        ImGui::SameLine();
        if (ImGui::Button("Clear")) path.clear();
        if (!path.empty()) {
            std::string err;
            if (!m_renderer.textureOk(path, &err)) ImGui::TextColored(ImVec4(0.95f, 0.4f, 0.4f, 1.f), "%s", err.c_str());
        }
        ImGui::PopID();
    };
    mapRow("Normal map (bumps and dents)", "path to a normal map image", "normal", m.normalPath);
    if (!m.normalPath.empty()) {
        ImGui::SliderFloat("Bump strength", &m.normalStrength, 0.f, 3.f);
        ImGui::Checkbox("Flip green (if the bumps look inverted)", &m.normalFlipY);
    }
    mapRow("Roughness map (shiny / matte detail)", "path to a roughness image", "roughness", m.roughnessPath);
    if (!m.roughnessPath.empty()) {
        ImGui::Checkbox("This is a gloss map (white = shiny)", &m.roughnessInvert);
        ImGui::TextDisabled("The Roughness slider above scales the map (1.0 = as painted).");
    }
    ImGui::TextDisabled("Maps use the same 'Image size' as the color image.");
}

// ---------------------------------------------------------------------------
// Properties
// ---------------------------------------------------------------------------
void EditorUI::drawProperties() {
    ImGui::Begin("Properties");
    if (m_lightingSelected && m_selected == kNoEntity) {
        ImGui::TextUnformatted("Lighting & Sky");
        ImGui::Separator();
        drawLightingControls();
        ImGui::End();
        return;
    }
    Entity* e = m_scene.get(m_selected);
    if (!e) {
        ImGui::TextDisabled("Nothing selected.");
        ImGui::TextDisabled("Click an object in the Viewport or Explorer,");
        ImGui::TextDisabled("or pick 'Lighting & Sky' in the Explorer.");
        ImGui::End();
        return;
    }
    if (m_selected == m_scene.root()) {
        ImGui::TextUnformatted(e->name.c_str());
        ImGui::TextDisabled("Top-level container for the scene.");
        ImGui::End();
        return;
    }

    ImGui::PushID((int)m_selected);
    char buf[128];
    std::snprintf(buf, sizeof(buf), "%s", e->name.c_str());
    if (ImGui::InputText("Name", buf, sizeof(buf))) e->name = buf;
    ImGui::TextDisabled("Type: %s%s", shapeName(e->shape), e->player ? " (Player)" : "");

    if (ImGui::CollapsingHeader("Transform", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::DragFloat3("Position", &e->position.x, 0.05f);
        ImGui::DragFloat3("Rotation", &e->rotation.x, 0.5f, 0.f, 0.f, "%.1f");
        ImGui::DragFloat3("Scale", &e->scale.x, 0.05f, 0.01f, 10000.f);
        if (e->shape != Shape::None && ImGui::TreeNode("Pivot (advanced)")) {
            ImGui::DragFloat3("Shape offset", &e->meshOffset.x, 0.01f);
            ImGui::TextDisabled("Moves the shape away from the object's origin.");
            ImGui::TextDisabled("Rotation happens around the origin (like a joint).");
            ImGui::TreePop();
        }
    }

    if (e->lightType != 0) {
        if (ImGui::CollapsingHeader("Light", ImGuiTreeNodeFlags_DefaultOpen)) {
            int lt = e->lightType - 1;
            const char* types[] = {"Point light (all directions)", "Spot light (a cone)"};
            if (ImGui::Combo("Type", &lt, types, 2)) e->lightType = lt + 1;
            ImGui::ColorEdit3("Color", &e->lightColor.x);
            ImGui::DragFloat("Brightness", &e->lightIntensity, 0.5f, 0.f, 2000.f);
            ImGui::DragFloat("Reach", &e->lightRange, 0.2f, 0.5f, 500.f);
            if (e->lightType == 2) {
                ImGui::SliderFloat("Cone angle", &e->spotAngle, 5.f, 170.f, "%.0f deg");
                ImGui::SliderFloat("Edge softness", &e->spotSoftness, 0.f, 0.95f);
                ImGui::TextDisabled("The spot shines along the object's forward (-Z) direction.");
                ImGui::TextDisabled("Use the Rotate tool to aim it.");
            }
            ImGui::Checkbox("On", &e->visible);
        }
    }
    if (e->shape == Shape::Water) {
        if (ImGui::CollapsingHeader("Water look", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::SliderFloat("Reflectiveness", &e->waterReflect, 0.f, 3.f);
            ImGui::SliderFloat("Clarity", &e->waterClarity, 1.f, 60.f, "%.1f units");
            ImGui::SliderFloat("Refraction", &e->waterRefract, 0.f, 2.f);
            ImGui::ColorEdit3("Deep color", &e->color.x);
            ImGui::ColorEdit3("Shallow color", &e->waterShallow.x);
            ImGui::SliderFloat("Foam", &e->waterFoam, 0.f, 2.f);
            ImGui::SliderFloat("Opacity", &e->transparency, 0.f, 0.9f, "transparency %.2f");
        }
        if (ImGui::CollapsingHeader("Waves and deformation", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::SliderFloat("Wave height", &e->waveHeight, 0.f, 1.5f);
            ImGui::SliderFloat("Choppiness", &e->waterChop, 0.f, 2.f);
            ImGui::SliderFloat("Wave speed", &e->waveSpeed, 0.f, 3.f);
            ImGui::SliderFloat("Splash / wake strength", &e->waterRipple, 0.f, 3.f);
            if (ImGui::Checkbox("Spill out", &e->waterSpill)) {
                m_renderer.resetSwe();
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Uses the Swash shallow-water solver to physically spill out across the floor,\nstop against walls, and drain off open edges (no particle blobs).");
            if (e->waterSpill) {
                ImGui::SameLine();
                if (ImGui::Button("Refill")) m_renderer.resetSwe();
            }
            ImGui::TextDisabled("Objects float on the real waves, tilt, and drift.");
            ImGui::TextDisabled("Anything moving through the water makes ripples.");
        }
    } else if (e->shape != Shape::None) {
        if (e->shape == Shape::Mesh && ImGui::CollapsingHeader("Model", ImGuiTreeNodeFlags_DefaultOpen)) {
            const MeshAsset* cur = m_scene.findMesh(e->mesh);
            if (ImGui::BeginCombo("Mesh", cur ? cur->name.c_str() : "(missing)")) {
                for (const auto& m : m_scene.meshes)
                    if (ImGui::Selectable(m->name.c_str(), e->mesh == m->id)) e->mesh = m->id;
                ImGui::EndCombo();
            }
        }
        if (ImGui::CollapsingHeader("Material", ImGuiTreeNodeFlags_DefaultOpen)) {
            const Material* cur = m_scene.findMaterial(e->material);
            if (cur) {
                ImGui::Image((ImTextureID)(intptr_t)m_renderer.materialPreview(*cur), ImVec2(56.f * m_uiScale, 56.f * m_uiScale), ImVec2(0, 1), ImVec2(1, 0));
                ImGui::SameLine();
            }
            if (ImGui::Button("Pick from gallery...")) ImGui::OpenPopup("##matpick");
            drawMaterialPicker(m_selected);
            if (ImGui::BeginCombo("Library material", cur ? cur->name.c_str() : "Custom (this object only)")) {
                if (ImGui::Selectable("Custom (this object only)", cur == nullptr)) e->material = 0;
                for (const Material& m : m_scene.materials) {
                    ImGui::PushID((int)m.id);
                    if (ImGui::Selectable(m.name.c_str(), e->material == m.id)) e->material = m.id;
                    ImGui::PopID();
                }
                ImGui::EndCombo();
            }
            if (cur) {
                if (ImGui::Button("Edit this material")) { m_editMaterial = cur->id; ImGui::SetWindowFocus("Assets"); }
                ImGui::SameLine();
                if (ImGui::Button("Detach")) {
                    e->color = cur->color; e->metallic = cur->metallic; e->roughness = cur->roughness;
                    e->emissive = cur->emissive; e->transparency = cur->transparency; e->material = 0;
                }
                ImGui::TextDisabled("Changes to the library material affect every object using it.");
            } else {
                presetCombo("##preset", e->color, e->metallic, e->roughness, e->emissive, e->transparency);
                ImGui::ColorEdit3("Color", &e->color.x);
                ImGui::SliderFloat("Metallic", &e->metallic, 0.f, 1.f);
                ImGui::SliderFloat("Roughness", &e->roughness, 0.f, 1.f);
                ImGui::SliderFloat("Emissive", &e->emissive, 0.f, 10.f);
                ImGui::SliderFloat("Transparency", &e->transparency, 0.f, 1.f);
                if (ImGui::Button("Save as library material (patterns, textures...)")) {
                    Material m;
                    m.name = e->name + " Material"; m.color = e->color; m.metallic = e->metallic; m.roughness = e->roughness;
                    m.emissive = e->emissive; m.transparency = e->transparency;
                    e->material = m_scene.addMaterial(m);
                    m_editMaterial = e->material;
                    ImGui::SetWindowFocus("Assets");
                }
            }
        }
    }
    if (e->shape != Shape::None) {
        if (ImGui::CollapsingHeader("Physics")) {
            ImGui::Checkbox("Anchored", &e->anchored);
            ImGui::Checkbox("Collidable", &e->collidable);
            ImGui::Checkbox("Gravity", &e->gravity);
            ImGui::DragFloat("Mass", &e->mass, 0.1f, 0.01f, 100000.f);
            ImGui::SliderFloat("Pushable", &e->pushability, 0.f, 3.f, "%.2f");
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("0 = cannot be pushed by the player. Higher values make unanchored objects easier to push around.");
            if (!e->anchored) ImGui::TextDisabled("Not anchored: this object falls when you press Play.");
            else ImGui::TextDisabled("Anchored: stays in place, others can land on it.");
        }
    }

    // Animation assignment helper
    auto clipCombo = [&](const char* label, std::string& value, bool allowNone) {
        if (ImGui::BeginCombo(label, value.empty() ? "(none)" : value.c_str())) {
            if (allowNone && ImGui::Selectable("(none)", value.empty())) value.clear();
            for (const AnimationClip& c : m_scene.animations)
                if (ImGui::Selectable(c.name.c_str(), value == c.name)) value = c.name;
            ImGui::EndCombo();
        }
    };

    if (e->player) {
        if (ImGui::CollapsingHeader("Player", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::DragFloat("Walk speed", &e->walkSpeed, 0.2f, 1.f, 200.f);
            ImGui::DragFloat("Run speed", &e->runSpeed, 0.2f, 1.f, 300.f);
            ImGui::DragFloat("Jump height", &e->jumpHeight, 0.1f, 0.5f, 60.f);
            bool changed = false;
            changed |= ImGui::ColorEdit3("Skin", &e->skinColor.x);
            changed |= ImGui::ColorEdit3("Shirt", &e->shirtColor.x);
            changed |= ImGui::ColorEdit3("Pants", &e->pantsColor.x);
            if (changed) applyPlayerColors(m_scene, m_selected);
            clipCombo("Idle animation", e->animIdle, false);
            clipCombo("Walk animation", e->animWalk, false);
            clipCombo("Run animation", e->animRun, false);
            clipCombo("Jump animation", e->animJump, false);
            clipCombo("Swim animation", e->animSwim, false);
            if (Entity* head = m_scene.get(m_scene.findByName(m_selected, "Head"))) {
                if (Material* fm = m_scene.findMaterial(head->material)) {
                    ImGui::TextUnformatted("Face image (optional)");
                    char fb[512];
                    std::snprintf(fb, sizeof(fb), "%s", fm->texturePath.c_str());
                    ImGui::SetNextItemWidth(-1.f);
                    if (ImGui::InputTextWithHint("##faceimg", "path to a PNG, or empty for the smiley", fb, sizeof(fb)))
                        fm->texturePath = trimPath(fb);
                    if (ImGui::Button("Browse...##face") && onBrowse) onBrowse("face");
                    ImGui::SameLine();
                    if (ImGui::Button("Back to smiley")) fm->texturePath.clear();
                }
            }
            if (ImGui::Button("Reset pose")) resetPose(m_scene, m_selected);
            ImGui::TextDisabled("Play: WASD move, Space jump / swim up, C dive, Shift run, V first person.");
            ImGui::TextDisabled("Edit or add animations in the Animation tab.");
        }
    } else if (ImGui::CollapsingHeader("Animation")) {
        clipCombo("Play in Play mode", e->animClip, true);
        if (ImGui::Button("Reset pose")) resetPose(m_scene, m_selected);
        ImGui::TextDisabled("Create animations in the Animation tab at the bottom.");
    }
    if (ImGui::CollapsingHeader("Script")) {
        const ScriptAsset* cur = m_scene.findScript(e->script);
        if (ImGui::BeginCombo("Run script", cur ? cur->name.c_str() : "(none)")) {
            if (ImGui::Selectable("(none)", cur == nullptr)) e->script = 0;
            for (const ScriptAsset& sc : m_scene.scripts) {
                ImGui::PushID((int)sc.id);
                if (ImGui::Selectable(sc.name.c_str(), e->script == sc.id)) e->script = sc.id;
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        if (cur && ImGui::Button("Edit this script")) { m_editScript = cur->id; ImGui::SetWindowFocus("Assets"); }
        ImGui::TextDisabled("The script runs on this object while the game is playing.");
        ImGui::TextDisabled("Make scripts in Assets > Scripts.");
    }
    ImGui::PopID();
    ImGui::End();
}

// ---------------------------------------------------------------------------
// Lighting & Sky controls (used by the Properties panel and the Environment tab)
// ---------------------------------------------------------------------------
void EditorUI::drawLightingControls() {
    Environment& env = m_scene.environment;

    ImGui::TextDisabled("Quick looks");
    for (int i = 0; i < Environment::kPresetCount; ++i) {
        if (i % 3 != 0) ImGui::SameLine();
        if (ImGui::Button(Environment::presetName(i))) {
            const bool grid = env.showGrid;
            env = Environment::preset(i);
            env.showGrid = grid;
        }
    }

    ImGui::SeparatorText("Sun and sky");
    ImGui::SliderFloat("Time of day", &env.timeOfDay, 0.f, 24.f, "%.1f h");
    ImGui::Checkbox("Animate time", &env.animateTime);
    if (env.animateTime) {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6.f);
        ImGui::SliderFloat("##speed", &env.timeSpeed, 0.05f, 4.f, "%.2f h/s");
    }
    ImGui::SliderFloat("Sun brightness", &env.sunIntensity, 0.f, 3.f);
    ImGui::SliderFloat("Sun size", &env.sunSize, 0.3f, 4.f);
    ImGui::ColorEdit3("Sky color", &env.skyTint.x, ImGuiColorEditFlags_Float);
    ImGui::ColorEdit3("Horizon color", &env.horizonTint.x, ImGuiColorEditFlags_Float);
    ImGui::SliderFloat("Star brightness", &env.starBrightness, 0.f, 3.f);
    ImGui::TextDisabled("Sky/horizon colors are tints on top of the time-of-day colors.");

    ImGui::SliderFloat("Sun direction", &env.sunAzimuth, 0.f, 360.f, "%.0f deg");
    ImGui::SliderFloat("Sun path tilt", &env.sunTilt, -1.f, 1.f);

    ImGui::SeparatorText("Clouds");
    ImGui::Checkbox("Enable clouds", &env.clouds);
    if (env.clouds) {
        ImGui::SliderFloat("Coverage", &env.cloudCoverage, 0.f, 1.f);
        ImGui::SliderFloat("Density", &env.cloudDensity, 0.2f, 3.f);
        ImGui::SliderFloat("Brightness", &env.cloudBrightness, 0.f, 2.f);
        ImGui::SliderFloat("Altitude", &env.cloudAltitude, 200.f, 3000.f, "%.0f");
        ImGui::SliderFloat("Thickness", &env.cloudThickness, 200.f, 2500.f, "%.0f");
        ImGui::SliderFloat("Wind", &env.cloudWind, 0.f, 6.f);
        const char* q[] = {"Low (fast)", "Medium", "High"};
        ImGui::Combo("Quality", &env.cloudQuality, q, 3);
    }

    ImGui::SeparatorText("Atmosphere");
    ImGui::SliderFloat("Fog", &env.fogDensity, 0.f, 0.03f, "%.4f");
    ImGui::ColorEdit3("Fog tint", &env.fogTint.x, ImGuiColorEditFlags_Float);
    ImGui::SliderFloat("Ambient light", &env.ambient, 0.f, 3.f);
    ImGui::SliderFloat("Ground fog", &env.fogHeightFalloff, 0.f, 0.5f, "%.3f");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("0 = fog everywhere. Higher = fog collects near the ground and clears higher up.");

    ImGui::SeparatorText("Shadows");
    ImGui::Checkbox("Shadows on", &env.shadows);
    const char* sq[] = {"Low (1024)", "Medium (2048)", "High (4096)"};
    ImGui::Combo("Shadow quality", &env.shadowQuality, sq, 3);
    ImGui::SliderFloat("Shadow reach", &env.shadowDistance, 10.f, 300.f, "%.0f");
    ImGui::SliderFloat("Shadow softness", &env.shadowSoftness, 0.f, 3.f);

    ImGui::SeparatorText("Glow and film effects");
    ImGui::Checkbox("Bloom (glow)", &env.bloom);
    if (env.bloom) {
        ImGui::SliderFloat("Bloom strength", &env.bloomIntensity, 0.f, 1.5f);
        ImGui::SliderFloat("Bloom threshold", &env.bloomThreshold, 0.2f, 4.f);
    }
    ImGui::SliderFloat("Vignette", &env.vignette, 0.f, 1.f);
    ImGui::SliderFloat("Film grain", &env.filmGrain, 0.f, 1.f);
    ImGui::SliderFloat("Lens color fringing", &env.chromaticAberration, 0.f, 2.f);
    ImGui::SliderFloat("Warm / cool", &env.warmth, -1.f, 1.f);

    ImGui::SeparatorText("Water (global)");
    const char* refl[] = {"Sky only (fastest)", "Objects + clouds, half resolution", "Objects + clouds, full resolution"};
    ImGui::Combo("Reflections", &env.reflections, refl, 3);
    ImGui::Checkbox("Splashes and wakes", &env.waterInteraction);
    ImGui::Checkbox("Underwater light patterns", &env.caustics);
    ImGui::TextDisabled("Select a Water object to edit its reflectiveness, waves and colors.");

    ImGui::SeparatorText("Camera look");
    ImGui::SliderFloat("Exposure", &env.exposure, 0.2f, 3.f);
    ImGui::SliderFloat("Saturation", &env.saturation, 0.f, 2.f);
    ImGui::SliderFloat("Contrast", &env.contrast, 0.5f, 1.8f);
    ImGui::Checkbox("Show grid", &env.showGrid);
    ImGui::TextDisabled("Anti-aliasing: %dx MSAA", m_renderer.msaaSamples());
    if (ImGui::Button("Reset all")) { const bool g = env.showGrid; env = Environment(); env.showGrid = g; }
}

void EditorUI::drawEnvironment() {
    ImGui::Begin("Environment");
    drawLightingControls();
    ImGui::End();
}

// ---------------------------------------------------------------------------
// Assets: insert shapes, materials library, imported models
// ---------------------------------------------------------------------------

namespace {
struct ScriptTemplate { const char* name; const char* source; };
const ScriptTemplate kScriptTemplates[] = {
{"Empty", R"(-- This script runs while the game is playing.
-- self is the object it is attached to.

function onStart()
  -- runs once when Play starts
end

function onUpdate(dt)
  -- runs every frame; dt is the time since the last frame, in seconds
end
)"},
{"Spin", R"(-- Spins the object.
local speed = 90   -- degrees per second

function onUpdate(dt)
  self:rotate(0, speed * dt, 0)
end
)"},
{"Bob up and down", R"(-- Floats the object up and down.
local baseY
local height = 1.5

function onStart()
  local x, y, z = self:getPosition()
  baseY = y
end

function onUpdate(dt)
  local x, y, z = self:getPosition()
  self:setPosition(x, baseY + math.sin(time() * 2) * height, z)
end
)"},
{"Move with the arrow keys", R"(-- Move the object with the arrow keys.
local speed = 10

function onUpdate(dt)
  if Input.down("left")  then self:move(-speed * dt, 0, 0) end
  if Input.down("right") then self:move( speed * dt, 0, 0) end
  if Input.down("up")    then self:move(0, 0, -speed * dt) end
  if Input.down("down")  then self:move(0, 0,  speed * dt) end
end
)"},
{"Day and night cycle", R"(-- Makes time of day pass.
local hoursPerSecond = 0.5

function onUpdate(dt)
  local t = getEnvironment("timeOfDay") + hoursPerSecond * dt
  if t >= 24 then t = t - 24 end
  setEnvironment("timeOfDay", t)
end
)"},
{"Pulsing color and glow", R"(-- Pulses the object's color.
function onUpdate(dt)
  local k = 0.5 + 0.5 * math.sin(time() * 3)
  self:setColor(1.0, 0.2 + 0.6 * k, 0.1)
  self:setEmissive(k * 4)
end
)"},
{"Spawn a ball when you press space", R"(-- Press space to drop a ball from above this object.
function onUpdate(dt)
  if Input.pressed("space") then
    local x, y, z = self:getPosition()
    local ball = spawn("sphere", x, y + 6, z, "Ball")
    ball:setColor(math.random(), math.random(), math.random())
    ball:setAnchored(false)     -- let it fall
  end
end
)"},
};
} // namespace

void EditorUI::drawMaterialPicker(EntityId target) {
    if (!ImGui::BeginPopup("##matpick")) return;
    Entity* e = m_scene.get(target);
    ImGui::TextDisabled("Click a material to use it");
    if (ImGui::Button("None (custom for this object)") && e) { e->material = 0; ImGui::CloseCurrentPopup(); }
    ImGui::Separator();
    const float cell = 64.f * m_uiScale;
    int col = 0;
    for (const Material& m : m_scene.materials) {
        ImGui::PushID((int)m.id);
        if (col % 6 != 0) ImGui::SameLine();
        if (ImGui::ImageButton("##t", (ImTextureID)(intptr_t)m_renderer.materialPreview(m), ImVec2(cell, cell), ImVec2(0, 1), ImVec2(1, 0)) && e) {
            e->material = m.id;
            ImGui::CloseCurrentPopup();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", m.name.c_str());
        ImGui::PopID();
        ++col;
    }
    if (m_scene.materials.empty()) ImGui::TextDisabled("No materials yet: open Assets > Presets.");
    ImGui::EndPopup();
}

void EditorUI::drawAssets() {
    ImGui::Begin("Assets");
    if (ImGui::BeginTabBar("##assettabs")) {
        // ------------------------------------------------------------------ Insert
        if (ImGui::BeginTabItem("Insert")) {
            ImGui::TextDisabled("Click to insert in front of the camera");
            const Shape shapes[] = {Shape::Cube, Shape::Sphere, Shape::Cylinder, Shape::Cone, Shape::Torus,
                                    Shape::Wedge, Shape::Plane, Shape::Water, Shape::None};
            for (size_t i = 0; i < sizeof(shapes) / sizeof(shapes[0]); ++i) {
                if (i > 0) ImGui::SameLine();
                if (ImGui::Button(shapeName(shapes[i]))) spawn(shapes[i], m_scene.root());
            }
            if (ImGui::Button("Point light")) spawnLight(1);
            ImGui::SameLine();
            if (ImGui::Button("Spot light")) spawnLight(2);
            ImGui::SameLine();
            if (ImGui::Button("Player (R6 character)")) spawnPlayer();
            ImGui::EndTabItem();
        }

        // ------------------------------------------------------------------ Materials: gallery + editor
        if (ImGui::BeginTabItem("Materials")) {
            const ImVec2 avail = ImGui::GetContentRegionAvail();
            ImGui::BeginChild("##matgrid", ImVec2(avail.x * 0.42f, 0), true);
            if (ImGui::Button("+ New")) {
                Material m;
                m.name = "Material " + std::to_string(m_scene.materials.size() + 1);
                m_editMaterial = m_scene.addMaterial(m);
            }
            ImGui::SameLine();
            if (ImGui::Button("Copy")) {
                if (const Material* cur = m_scene.findMaterial(m_editMaterial)) {
                    Material m = *cur;
                    m.name += " copy";
                    m_editMaterial = m_scene.addMaterial(m);
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Delete") && m_editMaterial != 0) {
                for (size_t i = 0; i < m_scene.materials.size(); ++i)
                    if (m_scene.materials[i].id == m_editMaterial) { m_scene.materials.erase(m_scene.materials.begin() + i); break; }
                if (m_paintMaterial == m_editMaterial) m_paintMaterial = 0;
                m_editMaterial = 0;
            }
            bool paint = m_paintMaterial != 0;
            if (ImGui::Checkbox("Paint mode", &paint)) m_paintMaterial = (paint && m_editMaterial) ? m_editMaterial : 0;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Click objects in the viewport to apply the selected material. Esc to stop.");
            if (m_paintMaterial != 0) m_paintMaterial = m_editMaterial;
            ImGui::TextDisabled("Drag a thumbnail onto an object, or double-click to apply to the selection.");
            ImGui::Separator();

            const float cell = 66.f * m_uiScale;
            const float availW = ImGui::GetContentRegionAvail().x;
            const int perRow = std::max(1, (int)(availW / (cell + 10.f * m_uiScale)));
            int col = 0;
            for (const Material& m : m_scene.materials) {
                ImGui::PushID((int)m.id);
                if (col % perRow != 0) ImGui::SameLine();
                ImGui::BeginGroup();
                const bool sel = m_editMaterial == m.id;
                if (sel) ImGui::PushStyleColor(ImGuiCol_Button, kAccent);
                if (ImGui::ImageButton("##thumb", (ImTextureID)(intptr_t)m_renderer.materialPreview(m), ImVec2(cell, cell), ImVec2(0, 1), ImVec2(1, 0)))
                    m_editMaterial = m.id;
                if (sel) ImGui::PopStyleColor();
                if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) applyMaterialTo(m_selected, m.id);
                if (ImGui::BeginDragDropSource()) {
                    const AssetId id = m.id;
                    ImGui::SetDragDropPayload("MATERIAL", &id, sizeof(id));
                    ImGui::Image((ImTextureID)(intptr_t)m_renderer.materialPreview(m), ImVec2(48.f * m_uiScale, 48.f * m_uiScale), ImVec2(0, 1), ImVec2(1, 0));
                    ImGui::TextUnformatted(m.name.c_str());
                    ImGui::EndDragDropSource();
                }
                ImGui::Text("%.9s", m.name.c_str());
                ImGui::EndGroup();
                ImGui::PopID();
                ++col;
            }
            if (m_scene.materials.empty()) ImGui::TextDisabled("No materials yet. Try the Presets tab!");
            ImGui::EndChild();
            ImGui::SameLine();
            ImGui::BeginChild("##mated", ImVec2(0, 0), true);
            if (Material* m = m_scene.findMaterial(m_editMaterial)) {
                if (Entity* sel = m_scene.get(m_selected)) {
                    if (sel->shape != Shape::None && sel->shape != Shape::Water) {
                        if (ImGui::Button("Apply to selected object")) sel->material = m->id;
                    }
                }
                drawMaterialEditor(*m);
            } else {
                ImGui::TextDisabled("Pick a material from the gallery to edit it.");
                ImGui::TextDisabled("Need ideas? The Presets tab has brick, wood, stone, metal, fabric...");
                ImGui::TextDisabled("and the Generate tab makes your own, with color, roughness");
                ImGui::TextDisabled("and normal maps created for you.");
            }
            ImGui::EndChild();
            ImGui::EndTabItem();
        }

        // ------------------------------------------------------------------ Presets: one-click materials
        if (ImGui::BeginTabItem("Presets")) {
            ImGui::TextDisabled("Click one to add it to your materials. If an object is selected, it is applied right away.");
            const auto& recipes = builtinRecipes();
            if (m_presetSwatch.size() != recipes.size()) {
                m_presetSwatch.assign(recipes.size(), 0);
                for (size_t i = 0; i < recipes.size(); ++i) {
                    MaterialRecipe r = recipes[i];
                    r.size = 96;
                    const MaterialMaps maps = generateMaps(r);
                    m_renderer.updateSwatch(m_presetSwatch[i], maps.color.data(), 96, 96);
                }
            }
            ImGui::BeginChild("##presetscroll", ImVec2(0, 0), false);
            ImGui::SeparatorText("With color, roughness and normal maps");
            const float cell = 66.f * m_uiScale;
            const int perRow = std::max(1, (int)(ImGui::GetContentRegionAvail().x / (cell + 10.f * m_uiScale)));
            for (size_t i = 0; i < recipes.size(); ++i) {
                ImGui::PushID((int)i);
                if (i % perRow != 0) ImGui::SameLine();
                ImGui::BeginGroup();
                if (ImGui::ImageButton("##p", (ImTextureID)(intptr_t)m_presetSwatch[i], ImVec2(cell, cell))) {
                    const AssetId id = addRecipeMaterial(recipes[i]);
                    if (id) {
                        m_editMaterial = id;
                        applyMaterialTo(m_selected, id);
                    }
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", recipes[i].name.c_str());
                ImGui::Text("%.9s", recipes[i].name.c_str());
                ImGui::EndGroup();
                ImGui::PopID();
            }
            ImGui::SeparatorText("Simple colors and metals");
            int n = 0;
            for (const MatPreset& pr : kMatPresets) {
                if (n++ % 12 != 0) ImGui::SameLine();
                ImGui::PushID(n);
                if (ImGui::ColorButton(pr.name, ImVec4(pr.color.r, pr.color.g, pr.color.b, 1.f), ImGuiColorEditFlags_NoAlpha, ImVec2(cell * 0.7f, cell * 0.7f))) {
                    Material m;
                    m.name = pr.name; m.color = pr.color; m.metallic = pr.metallic; m.roughness = pr.roughness;
                    m.emissive = pr.emissive; m.transparency = pr.transparency;
                    const AssetId id = m_scene.addMaterial(m);
                    m_editMaterial = id;
                    applyMaterialTo(m_selected, id);
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", pr.name);
                ImGui::PopID();
            }
            ImGui::EndChild();
            ImGui::EndTabItem();
        }

        // ------------------------------------------------------------------ Generate: make your own
        if (ImGui::BeginTabItem("Generate")) {
            MaterialRecipe& r = m_recipe;
            const ImVec2 avail = ImGui::GetContentRegionAvail();
            ImGui::BeginChild("##genleft", ImVec2(avail.x * 0.55f, 0), true);
            if (ImGui::BeginCombo("##start", "Start from a preset...")) {
                for (const MaterialRecipe& pr : builtinRecipes())
                    if (ImGui::Selectable(pr.name.c_str())) r = pr;
                ImGui::EndCombo();
            }
            char nb[96];
            std::snprintf(nb, sizeof(nb), "%s", r.name.c_str());
            if (ImGui::InputText("Name", nb, sizeof(nb))) r.name = nb;
            const char* types[] = {"noise", "stone", "bricks", "planks", "tiles", "metal", "rust", "fabric"};
            const char* typeNames[] = {"Ground / plaster / noise", "Stone / cobble / cracks", "Bricks", "Wood planks", "Tiles", "Brushed / scratched metal", "Rusty metal", "Fabric weave"};
            int ti = 0;
            for (int i = 0; i < 8; ++i) if (r.type == types[i]) ti = i;
            if (ImGui::Combo("Kind", &ti, typeNames, 8)) r.type = types[ti];
            ImGui::ColorEdit3("Main color", &r.colorA.x);
            ImGui::ColorEdit3("Second color", &r.colorB.x);
            ImGui::ColorEdit3("Accent (cracks, mortar, rust)", &r.colorC.x);
            ImGui::SliderFloat("Pattern scale", &r.scale, 1.f, 24.f, "%.0f");
            ImGui::SliderFloat("Color variation", &r.contrast, 0.f, 3.f);
            ImGui::SliderFloat("Fine detail", &r.detail, 0.f, 2.f);
            ImGui::SliderFloat("Wear / dirt", &r.wear, 0.f, 1.f);
            ImGui::SliderFloat("Bumpiness", &r.bump, 0.f, 4.f);
            ImGui::SliderFloat("Roughness (min)", &r.roughMin, 0.f, 1.f);
            ImGui::SliderFloat("Roughness (max)", &r.roughMax, 0.f, 1.f);
            ImGui::SliderFloat("Metallic", &r.metallic, 0.f, 1.f);
            ImGui::InputInt("Seed", &r.seed);
            ImGui::SameLine();
            if (ImGui::Button("Random")) r.seed = (int)(ImGui::GetTime() * 1000.0) % 100000;
            const int sizes[] = {256, 512, 1024};
            const char* sizeNames[] = {"256 px (fast)", "512 px", "1024 px (sharp)"};
            int si = r.size <= 256 ? 0 : r.size <= 512 ? 1 : 2;
            if (ImGui::Combo("Image size", &si, sizeNames, 3)) r.size = sizes[si];
            ImGui::InputText("Save images in", m_genFolder, sizeof(m_genFolder));
            if (ImGui::Button("Generate and add to materials")) {
                const AssetId id = addRecipeMaterial(r);
                if (id) { m_editMaterial = id; applyMaterialTo(m_selected, id); }
            }
            if (Material* cur = m_scene.findMaterial(m_editMaterial)) {
                ImGui::SameLine();
                if (ImGui::Button("Replace the selected material")) {
                    Material fresh;
                    std::string err;
                    if (generateMaterial(r, m_genFolder, fresh, err)) {
                        fresh.id = cur->id;
                        *cur = fresh;
                    } else log(LogLevel::Error, "Material generation failed: " + err);
                }
            }
            ImGui::EndChild();
            ImGui::SameLine();
            ImGui::BeginChild("##genright", ImVec2(0, 0), true);
            // Live preview, regenerated when a setting changes
            char key[512];
            std::snprintf(key, sizeof(key), "%s|%d|%d|%.3f|%.3f|%.3f|%.3f|%.3f|%.3f|%.3f|%.3f|%.3f|%.3f|%.3f|%.3f|%.3f|%.3f|%.3f|%.3f|%.3f",
                          r.type.c_str(), r.seed, r.size, r.scale, r.contrast, r.detail, r.wear, r.bump, r.roughMin, r.roughMax,
                          r.colorA.x, r.colorA.y, r.colorA.z, r.colorB.x, r.colorB.y, r.colorB.z, r.colorC.x, r.colorC.y, r.colorC.z, 0.f);
            if (m_genKey != key) {
                m_genKey = key;
                MaterialRecipe pr = r;
                pr.size = 128;
                const MaterialMaps maps = generateMaps(pr);
                m_renderer.updateSwatch(m_genSwatch[0], maps.color.data(), 128, 128);
                m_renderer.updateSwatch(m_genSwatch[1], maps.roughness.data(), 128, 128);
                m_renderer.updateSwatch(m_genSwatch[2], maps.normal.data(), 128, 128);
            }
            const float img = std::min(128.f * m_uiScale, ImGui::GetContentRegionAvail().x * 0.48f);
            ImGui::TextUnformatted("Color map"); ImGui::SameLine(img + 18.f * m_uiScale); ImGui::TextUnformatted("Roughness map");
            ImGui::Image((ImTextureID)(intptr_t)m_genSwatch[0], ImVec2(img, img)); ImGui::SameLine();
            ImGui::Image((ImTextureID)(intptr_t)m_genSwatch[1], ImVec2(img, img));
            ImGui::TextUnformatted("Normal map");
            ImGui::Image((ImTextureID)(intptr_t)m_genSwatch[2], ImVec2(img, img));
            ImGui::TextDisabled("These tile seamlessly. Three PNG files are saved,");
            ImGui::TextDisabled("so you can also open them in an image editor.");
            ImGui::EndChild();
            ImGui::EndTabItem();
        }

        // ------------------------------------------------------------------ Scripts
        if (ImGui::BeginTabItem("Scripts")) {
            const ImVec2 avail = ImGui::GetContentRegionAvail();
            ImGui::BeginChild("##scriptlist", ImVec2(avail.x * 0.26f, 0), true);
            if (ImGui::Button("+ New script")) ImGui::OpenPopup("##newscript");
            if (ImGui::BeginPopup("##newscript")) {
                ImGui::TextDisabled("Start from a template");
                for (const ScriptTemplate& t : kScriptTemplates)
                    if (ImGui::MenuItem(t.name)) {
                        ScriptAsset sc;
                        sc.name = std::string(t.name) == "Empty" ? "New Script" : t.name;
                        sc.source = t.source;
                        m_editScript = m_scene.addScript(sc);
                        m_scriptStatus.clear();
                    }
                ImGui::EndPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Delete") && m_editScript != 0) {
                for (size_t i = 0; i < m_scene.scripts.size(); ++i)
                    if (m_scene.scripts[i].id == m_editScript) { m_scene.scripts.erase(m_scene.scripts.begin() + i); break; }
                m_scene.forEach([&](Entity& e) { if (e.script == m_editScript) e.script = 0; });
                m_editScript = 0;
            }
            ImGui::Separator();
            for (const ScriptAsset& sc : m_scene.scripts) {
                ImGui::PushID((int)sc.id);
                if (ImGui::Selectable(sc.name.c_str(), m_editScript == sc.id)) { m_editScript = sc.id; m_scriptStatus.clear(); }
                ImGui::PopID();
            }
            if (m_scene.scripts.empty()) ImGui::TextDisabled("No scripts yet.");
            ImGui::EndChild();
            ImGui::SameLine();
            ImGui::BeginChild("##scriptedit", ImVec2(0, 0), true);
            if (ScriptAsset* sc = m_scene.findScript(m_editScript)) {
                ImGui::SetNextItemWidth(180.f * m_uiScale);
                ImGui::InputText("Name", &sc->name);
                ImGui::SameLine();
                if (ImGui::Button("Check for errors")) {
                    std::string err;
                    m_scriptStatusOk = ScriptEngine::check(sc->source, err);
                    m_scriptStatus = m_scriptStatusOk ? "No errors found." : err;
                }
                if (Entity* sel = m_scene.get(m_selected)) {
                    if (m_selected != m_scene.root()) {
                        ImGui::SameLine();
                        if (ImGui::Button("Attach to selected object")) sel->script = sc->id;
                    }
                }
                if (!m_scriptStatus.empty())
                    ImGui::TextColored(m_scriptStatusOk ? ImVec4(0.4f, 0.85f, 0.5f, 1.f) : ImVec4(0.95f, 0.4f, 0.4f, 1.f), "%s", m_scriptStatus.c_str());
                if (ImGui::TreeNode("Scripting reference")) {
                    ImGui::TextUnformatted(
                        "Define  onStart()  and/or  onUpdate(dt).     self = the object this script is on.\n"
                        "find(\"Name\")   spawn(\"cube\", x, y, z)   destroy(obj)   time()   print(...)\n"
                        "obj:getPosition() / setPosition(x,y,z) / move(dx,dy,dz)        (also Rotation, Scale)\n"
                        "obj:rotate(dx,dy,dz)   obj:distanceTo(other)   obj:child(\"Name\")\n"
                        "obj:setColor(r,g,b)  setTransparency(t)  setMetallic(m)  setRoughness(r)  setEmissive(e)\n"
                        "obj:setVisible(bool)  setAnchored(bool)  setLight(r,g,b,brightness)\n"
                        "Input.down(\"w\")   Input.pressed(\"space\")   keys: a-z 0-9 space shift ctrl\n"
                        "left right up down enter escape mouse1 mouse2\n"
                        "setEnvironment(\"timeOfDay\", 18)   getEnvironment(\"cloudCoverage\")");
                    ImGui::TreePop();
                }
                const float h = ImGui::GetContentRegionAvail().y;
                ImGui::InputTextMultiline("##src", &sc->source, ImVec2(-1.f, std::max(h, 60.f)), ImGuiInputTextFlags_AllowTabInput);
            } else {
                ImGui::TextDisabled("Pick a script on the left, or press '+ New script' and choose a template.");
                ImGui::TextDisabled("Scripts are written in Lua. They make objects move, react to keys, change");
                ImGui::TextDisabled("the sky, spawn things... Attach one to an object in its Properties.");
            }
            ImGui::EndChild();
            ImGui::EndTabItem();
        }

        // ------------------------------------------------------------------ Models
        if (ImGui::BeginTabItem("Models")) {
            ImGui::TextDisabled("Import a 3D model (.obj). It is centered and scaled to fit, then inserted.");
            ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 12.f);
            ImGui::InputText("##meshpath", m_meshPath, sizeof(m_meshPath));
            ImGui::SameLine();
            if (ImGui::Button("Browse...") && onBrowse) onBrowse("mesh");
            ImGui::SameLine();
            if (ImGui::Button("Import")) importMesh(m_meshPath);
            ImGui::Separator();
            if (m_scene.meshes.empty()) ImGui::TextDisabled("No models imported yet.");
            int removeIndex = -1;
            for (size_t i = 0; i < m_scene.meshes.size(); ++i) {
                const auto& m = m_scene.meshes[i];
                ImGui::PushID((int)m->id);
                ImGui::Text("%s  (%d triangles)", m->name.c_str(), (int)(m->indices.size() / 3));
                ImGui::SameLine();
                if (ImGui::SmallButton("Insert")) spawnMesh(m->id);
                ImGui::SameLine();
                if (ImGui::SmallButton("Remove")) removeIndex = (int)i;
                ImGui::PopID();
            }
            if (removeIndex >= 0) m_scene.meshes.erase(m_scene.meshes.begin() + removeIndex);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::End();
}

// ---------------------------------------------------------------------------
// Animation maker: clips, dopesheet timeline, keyframing, preview
// ---------------------------------------------------------------------------
void EditorUI::drawAnimation() {
    ImGui::Begin("Animation");
    if (m_playing) {
        ImGui::TextDisabled("Stop Play mode to edit animations.");
        ImGui::End();
        return;
    }
    Scene& S = m_scene;
    ImGuiIO& io = ImGui::GetIO();
    const float sc = m_uiScale;

    auto uniqueName = [&](const std::string& base) {
        std::string n = base;
        for (int i = 2; S.findClip(n); ++i) n = base + " " + std::to_string(i);
        return n;
    };

    AnimationClip* clip = S.findClip(m_animClip);
    if (!clip && !S.animations.empty()) { m_animClip = S.animations[0].name; clip = &S.animations[0]; }

    // ---- clip selection row
    ImGui::SetNextItemWidth(160.f * sc);
    if (ImGui::BeginCombo("##clip", clip ? clip->name.c_str() : "(no animations)")) {
        for (const AnimationClip& c : S.animations)
            if (ImGui::Selectable(c.name.c_str(), c.name == m_animClip)) { m_animClip = c.name; m_animTime = 0.f; m_selKey = -1; m_animPlaying = false; }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::Button("New")) {
        AnimationClip c;
        c.name = uniqueName("Animation");
        S.animations.push_back(c);
        m_animClip = c.name; m_animTime = 0.f; m_selKey = -1;
        clip = S.findClip(m_animClip);
    }
    if (clip) {
        ImGui::SameLine();
        if (ImGui::Button("Duplicate")) {
            AnimationClip c = *clip;
            c.name = uniqueName(c.name + " copy");
            S.animations.push_back(c);
            m_animClip = c.name;
            clip = S.findClip(m_animClip);
        }
        ImGui::SameLine();
        if (ImGui::Button("Delete")) {
            for (size_t i = 0; i < S.animations.size(); ++i)
                if (S.animations[i].name == m_animClip) { S.animations.erase(S.animations.begin() + i); break; }
            m_animClip.clear(); m_selKey = -1; m_animPlaying = false;
            ImGui::End();
            return;
        }
    }
    if (!clip) {
        ImGui::TextDisabled("Create an animation with 'New', then pose an object and press 'Key'.");
        ImGui::End();
        return;
    }

    // ---- clip settings row
    char nb[64];
    std::snprintf(nb, sizeof(nb), "%s", clip->name.c_str());
    ImGui::SameLine();
    ImGui::SetNextItemWidth(130.f * sc);
    if (ImGui::InputText("Name", nb, sizeof(nb)) && nb[0] && (!S.findClip(nb) || clip->name == nb)) {
        clip->name = nb;
        m_animClip = nb;
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(90.f * sc);
    ImGui::DragFloat("Length", &clip->duration, 0.05f, 0.1f, 120.f, "%.2f s");
    ImGui::SameLine();
    ImGui::Checkbox("Loop", &clip->loop);

    const EntityId root = rigRoot();
    if (root == kNoEntity) {
        ImGui::TextDisabled("Select the object you want to animate (a Player, or any object) in the Explorer or Viewport.");
        ImGui::End();
        return;
    }

    // Bones = the animated object itself plus everything under it
    std::vector<std::pair<std::string, EntityId>> bones;
    bones.push_back({"@root", root});
    {
        std::vector<EntityId> stack;
        if (const Entity* r = S.get(root)) for (auto it = r->children.rbegin(); it != r->children.rend(); ++it) stack.push_back(*it);
        while (!stack.empty() && bones.size() < 60) {
            EntityId id = stack.back(); stack.pop_back();
            const Entity* e = S.get(id);
            if (!e) continue;
            // list the main parts (direct children) plus any deeper part that already has animation
            if (e->parent == root || findTrack(*clip, e->name)) bones.push_back({e->name, id});
            for (auto it = e->children.rbegin(); it != e->children.rend(); ++it) stack.push_back(*it);
        }
    }
    const Entity* rootEnt = S.get(root);

    // ---- transport row
    bool timeChanged = false;
    if (ImGui::Button(m_animPlaying ? "Pause" : "Play preview")) m_animPlaying = !m_animPlaying;
    ImGui::SameLine();
    if (ImGui::Button("|<")) { m_animTime = 0.f; timeChanged = true; }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(80.f * sc);
    if (ImGui::DragFloat("##time", &m_animTime, 0.01f, 0.f, clip->duration, "%.2f s")) timeChanged = true;
    ImGui::SameLine();
    ImGui::SetNextItemWidth(70.f * sc);
    ImGui::DragFloat("Speed", &m_animSpeed, 0.02f, 0.1f, 4.f, "%.2fx");
    ImGui::SameLine();
    ImGui::TextDisabled("Target: %s", rootEnt ? rootEnt->name.c_str() : "?");

    if (m_animPlaying) {
        m_animTime += io.DeltaTime * m_animSpeed;
        if (m_animTime > clip->duration) {
            if (clip->loop) m_animTime = std::fmod(m_animTime, std::max(clip->duration, 0.01f));
            else { m_animTime = clip->duration; m_animPlaying = false; }
        }
        timeChanged = true;
    }
    m_animTime = std::clamp(m_animTime, 0.f, clip->duration);

    // ---- layout: dopesheet (left) + bone editor (right)
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float rightW = std::min(270.f * sc, avail.x * 0.4f);
    ImGui::BeginChild("##dope", ImVec2(avail.x - rightW - 6.f, 0), true);

    const float labelW = 120.f * sc, rowH = 19.f * sc, rulerH = 20.f * sc;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float areaW = std::max(ImGui::GetContentRegionAvail().x, 200.f * sc);
    const float x0 = origin.x + labelW, x1 = origin.x + areaW - 10.f * sc;
    const float dur = std::max(clip->duration, 0.05f);
    const float pps = (x1 - x0) / dur;
    const float totalH = rulerH + rowH * (float)bones.size();
    ImGui::InvisibleButton("##dopearea", ImVec2(areaW, totalH));
    const bool areaActive = ImGui::IsItemActive();
    const bool areaHovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // ruler
    dl->AddRectFilled(origin, ImVec2(origin.x + areaW, origin.y + rulerH), IM_COL32(32, 34, 40, 255));
    const float step = pps > 260.f ? 0.05f : pps > 110.f ? 0.1f : pps > 50.f ? 0.25f : 0.5f;
    for (float t = 0.f; t <= dur + 1e-4f; t += step) {
        const float x = x0 + t * pps;
        const bool major = std::fmod(t + 1e-4f, 1.f) < 1e-3f + step * 0.5f && std::fmod(t + 1e-4f, 1.f) < step;
        dl->AddLine(ImVec2(x, origin.y + rulerH * (major ? 0.3f : 0.65f)), ImVec2(x, origin.y + rulerH), IM_COL32(120, 125, 135, 255));
        if (major) {
            char tl[16]; std::snprintf(tl, sizeof(tl), "%.0fs", t);
            dl->AddText(ImVec2(x + 3.f, origin.y + 1.f), IM_COL32(150, 155, 165, 255), tl);
        }
    }

    // rows + keys
    for (size_t i = 0; i < bones.size(); ++i) {
        const float y = origin.y + rulerH + rowH * (float)i;
        const bool selRow = bones[i].first == m_selBone;
        dl->AddRectFilled(ImVec2(origin.x, y), ImVec2(origin.x + areaW, y + rowH),
                          selRow ? IM_COL32(44, 70, 110, 255) : (i % 2 ? IM_COL32(26, 27, 32, 255) : IM_COL32(30, 31, 37, 255)));
        dl->AddText(ImVec2(origin.x + 6.f, y + 2.f), IM_COL32(215, 218, 224, 255),
                    bones[i].first == "@root" ? "(whole object)" : bones[i].first.c_str());
        if (const Track* tr = findTrack(*clip, bones[i].first)) {
            for (size_t k = 0; k < tr->keys.size(); ++k) {
                const float cx = x0 + tr->keys[k].time * pps, cy = y + rowH * 0.5f, r = rowH * 0.32f;
                const bool selKey = selRow && (int)k == m_selKey;
                dl->AddQuadFilled(ImVec2(cx, cy - r), ImVec2(cx + r, cy), ImVec2(cx, cy + r), ImVec2(cx - r, cy),
                                  selKey ? IM_COL32(255, 220, 80, 255) : IM_COL32(120, 190, 255, 255));
            }
        }
    }
    dl->AddLine(ImVec2(x0, origin.y), ImVec2(x0, origin.y + totalH), IM_COL32(70, 74, 84, 255));
    const float px = x0 + m_animTime * pps;
    dl->AddLine(ImVec2(px, origin.y), ImVec2(px, origin.y + totalH), IM_COL32(240, 80, 80, 255), 2.f);

    // interaction
    auto rowAt = [&](float my) { return my < origin.y + rulerH ? -1 : (int)((my - origin.y - rulerH) / rowH); };
    auto timeAt = [&](float mx) { return std::clamp((mx - x0) / pps, 0.f, clip->duration); };
    auto keyAt = [&](int row, float mx) {
        if (row < 0 || row >= (int)bones.size()) return -1;
        const Track* tr = findTrack(*clip, bones[row].first);
        if (!tr) return -1;
        for (size_t k = 0; k < tr->keys.size(); ++k)
            if (std::abs(x0 + tr->keys[k].time * pps - mx) < 7.f * sc) return (int)k;
        return -1;
    };
    auto selectBone = [&](int row) {
        m_selBone = bones[row].first;
        m_selected = bones[row].second;
        m_lightingSelected = false;
    };
    if (areaHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        const int row = rowAt(io.MousePos.y);
        m_scrubbing = m_draggingKey = false;
        if (row >= 0 && row < (int)bones.size()) {
            selectBone(row);
            if (io.MousePos.x >= x0) {
                const int k = keyAt(row, io.MousePos.x);
                if (k >= 0) {
                    m_selKey = k; m_draggingKey = true;
                    m_animTime = findTrack(*clip, m_selBone)->keys[k].time;
                    timeChanged = true;
                } else {
                    m_selKey = -1; m_scrubbing = true;
                    m_animTime = timeAt(io.MousePos.x); timeChanged = true;
                }
            } else {
                m_selKey = -1;
            }
        } else {
            m_scrubbing = true;
            m_animTime = timeAt(io.MousePos.x); timeChanged = true;
        }
        m_animPlaying = false;
    }
    if (areaHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {   // right-click a key to delete it
        const int row = rowAt(io.MousePos.y);
        const int k = keyAt(row, io.MousePos.x);
        if (k >= 0) { removeKey(*clip, bones[row].first, k); m_selKey = -1; }
    }
    if (areaActive && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        if (m_scrubbing) { m_animTime = timeAt(io.MousePos.x); timeChanged = true; }
        if (m_draggingKey && m_selKey >= 0) {
            if (Track* tr = findTrack(*clip, m_selBone)) {
                const float nt = timeAt(io.MousePos.x);
                tr->keys[m_selKey].time = nt;
                std::sort(tr->keys.begin(), tr->keys.end(), [](const Keyframe& a, const Keyframe& b) { return a.time < b.time; });
                for (size_t k = 0; k < tr->keys.size(); ++k) if (tr->keys[k].time == nt) { m_selKey = (int)k; break; }
                m_animTime = nt; timeChanged = true;
            }
        }
    } else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        m_scrubbing = m_draggingKey = false;
    }
    if (areaHovered && ImGui::IsKeyPressed(ImGuiKey_Delete) && m_selKey >= 0) { removeKey(*clip, m_selBone, m_selKey); m_selKey = -1; }
    ImGui::EndChild();

    if (timeChanged) applyClip(S, root, *clip, m_animTime);

    // ---- bone editor
    ImGui::SameLine();
    ImGui::BeginChild("##bone", ImVec2(0, 0), true);
    EntityId boneId = kNoEntity;
    for (auto& b : bones) if (b.first == m_selBone) boneId = b.second;
    Entity* be = S.get(boneId);
    if (!be) {
        ImGui::TextDisabled("Click a row on the left to choose a part,");
        ImGui::TextDisabled("then pose it (rotate with the gizmo or the");
        ImGui::TextDisabled("sliders below) and press 'Key this part'.");
    } else {
        ImGui::Text("%s", m_selBone == "@root" ? "Whole object" : m_selBone.c_str());
        bool edited = false;
        edited |= ImGui::DragFloat3("Rotation", &be->rotation.x, 0.5f, 0.f, 0.f, "%.1f");
        edited |= ImGui::DragFloat3("Position", &be->position.x, 0.02f);
        edited |= ImGui::DragFloat3("Scale", &be->scale.x, 0.02f, 0.01f, 1000.f);
        if (ImGui::Button("Key this part")) recordKey(*clip, m_selBone, *be, m_animTime);
        if (edited && m_autoKey) recordKey(*clip, m_selBone, *be, m_animTime);
        if (Track* tr = findTrack(*clip, m_selBone)) {
            ImGui::TextDisabled("Animated channels:");
            ImGui::Checkbox("Pos", &tr->pos); ImGui::SameLine();
            ImGui::Checkbox("Rot", &tr->rot); ImGui::SameLine();
            ImGui::Checkbox("Scale##channel", &tr->scl);
            if (ImGui::Button("Remove track")) {
                for (size_t i = 0; i < clip->tracks.size(); ++i)
                    if (clip->tracks[i].bone == m_selBone) { clip->tracks.erase(clip->tracks.begin() + i); break; }
                m_selKey = -1;
            }
        }
    }
    ImGui::Separator();
    if (ImGui::Button("Key all parts")) {
        for (auto& b : bones) {
            const Entity* e = S.get(b.second);
            if (!e) continue;
            const bool has = findTrack(*clip, b.first) != nullptr;
            if (has || (b.first != "@root" && e->parent == root)) recordKey(*clip, b.first, *e, m_animTime);
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Reset pose")) resetPose(S, root);
    ImGui::Checkbox("Auto-key edits", &m_autoKey);
    ImGui::TextDisabled("Tip: scrub the red line, pose the parts, press Key.");
    ImGui::TextDisabled("Drag diamonds to retime, right-click to delete.");
    ImGui::EndChild();

    ImGui::End();
}

void EditorUI::drawConsole() {
    ImGui::Begin("Console");
    if (ImGui::Button("Clear")) m_log.clear();
    ImGui::SameLine();
    ImGui::Checkbox("Auto-scroll", &m_autoScroll);
    ImGui::Separator();

    ImGui::BeginChild("##log", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
    for (const LogEntry& e : m_log) {
        ImVec4 col(0.80f, 0.82f, 0.85f, 1.f);
        if (e.level == LogLevel::Warning) col = ImVec4(0.95f, 0.78f, 0.30f, 1.f);
        if (e.level == LogLevel::Error)   col = ImVec4(0.95f, 0.35f, 0.35f, 1.f);
        ImGui::PushStyleColor(ImGuiCol_Text, col);
        ImGui::TextUnformatted(e.text.c_str());
        ImGui::PopStyleColor();
    }
    if (m_autoScroll && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.f) ImGui::SetScrollHereY(1.f);
    ImGui::EndChild();
    ImGui::End();
}


} // namespace editor