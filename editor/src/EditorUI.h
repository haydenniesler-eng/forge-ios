#pragma once
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <imgui.h>
#include <glm/glm.hpp>

#include "engine/Camera.h"
#include "engine/Character.h"
#include "engine/Physics.h"
#include "engine/Renderer.h"
#include "engine/Scene.h"
#include "engine/Script.h"
#include "engine/TextureGen.h"

namespace editor {

enum class Tool     { Select, Move, Rotate, Scale };
enum class LogLevel { Info, Warning, Error };

struct LogEntry {
    LogLevel    level;
    std::string text;
};

// All editor panels: toolbar, Viewport, Explorer, Properties, Assets, Animation, Console.
class EditorUI {
public:
    // Provided by main.cpp (window / OS integration)
    std::function<bool(bool)>                    onMouseCapture;   // lock + hide the mouse while looking around
    std::function<void(const std::string& kind)> onBrowse;         // open a native file dialog

    bool init();                                  // needs a current GL context (glad loaded)
    void shutdown();
    void applyTheme(float uiScale);
    void update(double dt);                       // fixed-step update (physics, player while playing)
    void draw();                                  // call between ImGui::NewFrame() and ImGui::Render()
    void log(LogLevel level, std::string text);
    void addMouseDelta(float dx, float dy) { m_mouseDX += dx; m_mouseDY += dy; }
    void fileChosen(const std::string& kind, const std::string& path);

    bool wantsQuit() const { return m_quit; }
    bool isPlaying() const { return m_playing; }

private:
    // actions
    void startPlay();
    void stopPlay();
    engine::EntityId spawn(engine::Shape shape, engine::EntityId parent);
    engine::EntityId spawnMesh(engine::AssetId mesh);
    engine::EntityId spawnPlayer();
    engine::EntityId spawnLight(int type);
    void duplicateSelected();
    void deleteSelected();
    void buildDefaultScene();
    void newScene();
    bool saveSceneTo(const std::string& path);
    bool openSceneFrom(const std::string& path);
    void importMesh(const std::string& path);
    engine::EntityId firstPlayer() const;
    engine::EntityId rigRoot() const;

    // ui
    void handleShortcuts();
    void drawMenuBar();
    void drawToolbar();
    bool toolButton(const char* label, Tool tool, const char* tooltip);
    void buildDefaultLayout(unsigned int dockId);
    void drawViewport();
    bool drawGizmo(ImVec2 p0, ImVec2 size, const glm::mat4& viewProj, bool hovered);
    void drawExplorer();
    void drawExplorerNode(engine::EntityId id);
    void drawProperties();
    void drawLightingControls();
    void drawEnvironment();
    void drawMaterialEditor(engine::Material& m);
    void drawAssets();
    void drawAnimation();
    void drawConsole();
    void drawFileDialog();
    void drawMaterialPicker(engine::EntityId target);
    void applyMaterialTo(engine::EntityId id, engine::AssetId material);
    engine::AssetId addRecipeMaterial(const engine::MaterialRecipe& recipe);
    void applyPending();
    void undo();
    void redo();
    void clearHistory();
    std::string sceneSignature() const;

    engine::Scene        m_scene;
    engine::Scene        m_savedScene;            // snapshot taken on Play, restored on Stop
    engine::Scene        m_frameStartScene;
    std::string          m_frameStartSig;
    std::vector<engine::Scene> m_undoStack;
    std::vector<engine::Scene> m_redoStack;
    engine::Camera       m_camera;
    engine::Renderer     m_renderer;
    engine::PhysicsWorld m_physics;
    engine::EntityId     m_selected = engine::kNoEntity;
    bool                 m_lightingSelected = false;

    Tool  m_tool = Tool::Select;
    bool  m_playing = false;
    bool  m_quit = false;
    bool  m_resetLayout = false;
    bool  m_autoScroll = true;
    bool  m_flying = false;
    bool  m_entityKeysOK = false, m_entityKeysNext = false;
    bool  m_snap = false;
    float m_snapStep = 1.0f;
    unsigned int m_dockId = 0;
    float m_uiScale = 1.f;

    // mouse capture while looking around
    bool  m_captured = false;
    bool  m_captureWorks = true;
    float m_mouseDX = 0.f, m_mouseDY = 0.f;

    // gizmo drag state
    bool      m_gizmoDragging = false;
    int       m_gizmoAxis = 0;
    float     m_gizmoAccum = 0.f;
    float     m_gizmoWorldPerPixel = 0.f;
    glm::vec3 m_startPos{0.f}, m_startRot{0.f}, m_startScale{1.f};
    glm::vec3 m_startWorld{0.f};
    bool      m_gizmoLocal = false;                 // handles follow the object's own axes
    glm::vec3 m_rotAxis{0.f, 1.f, 0.f};
    glm::vec3 m_rotStartVec{1.f, 0.f, 0.f}, m_rotLast{1.f, 0.f, 0.f};
    float     m_rotAccum = 0.f;
    bool      m_rotGrazing = false;
    glm::mat3 m_rotStartRot{1.f};
    int       m_scaleSign = 1;                      // +1 or -1 face handle
    float     m_scaleStartT = 0.f;                  // initial ray-axis parameter
    glm::vec3 m_scaleAxisWorld{1.f, 0.f, 0.f};      // frozen world axis during drag
    glm::vec3 m_scaleStartCenter{0.f};              // frozen mesh center in world space
    glm::vec3 m_scaleStartHalf{0.5f};               // frozen world half-extents at drag start
    glm::vec3 m_scaleDragOrigin{0.f};               // frozen handle/face anchor point for plane drag
    glm::vec3 m_scaleDragNormal{0.f, 1.f, 0.f};     // frozen camera-facing drag plane normal
    bool      m_scaleUsePlane = false;              // true when locked to plane drag, false for screen fallback
    float     m_scaleWorldPerUnit = 1.f;            // world units per 1.0 local scale along axis

    // deferred explorer operations (applied after the tree is drawn)
    engine::EntityId m_pendingChild = 0, m_pendingNewParent = 0;
    engine::EntityId m_pendingDelete = 0, m_pendingDuplicate = 0;
    engine::EntityId m_pendingAddParent = 0;
    engine::Shape    m_pendingAddShape = engine::Shape::None;
    bool             m_pendingAdd = false;

    // files
    std::string m_currentFile;
    char  m_filePath[512] = "scene.forge";
    int   m_fileMode = 0;                // 0 none, 1 open, 2 save
    char  m_meshPath[512] = "";
    char  m_texPath[512] = "";
    engine::AssetId m_editMaterial = 0;
    engine::AssetId m_paintMaterial = 0;            // paint mode: clicking an object applies this material
    engine::MaterialRecipe m_recipe;                // the Generate tab
    std::string m_genKey;
    unsigned m_genSwatch[3] = {0, 0, 0};
    std::vector<unsigned> m_presetSwatch;
    char m_genFolder[256] = "generated_materials";
    engine::ScriptEngine m_scripts;
    std::set<std::string> m_keysDown, m_keysPressed;   // keyboard state handed to scripts
    engine::AssetId m_editScript = 0;
    std::string m_scriptStatus;
    bool m_scriptStatusOk = true;
    bool  m_focusAssets = false;

    // play mode
    std::map<engine::EntityId, engine::CharacterState> m_chars;
    std::map<engine::EntityId, float> m_animTimes;
    engine::CharacterInput m_input;
    float m_orbitDist = 16.f;
    bool  m_firstPerson = false;
    float m_waterTime = 0.f;
    std::vector<engine::WaterImpulse> m_impulses;   // splashes and wakes produced this frame

    // animation maker
    std::string m_animClip;
    float m_animTime = 0.f;
    bool  m_animPlaying = false;
    float m_animSpeed = 1.f;
    std::string m_selBone;
    int   m_selKey = -1;
    bool  m_autoKey = false;
    bool  m_scrubbing = false;
    bool  m_draggingKey = false;

    std::vector<LogEntry> m_log;
};

} // namespace editor
