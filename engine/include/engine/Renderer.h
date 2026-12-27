#pragma once
#include <map>
#include <set>
#include <string>
#include <vector>
#include <glm/glm.hpp>
#include "engine/Camera.h"
#include "engine/FluidSolver.h"
#include "engine/Scene.h"
#include "engine/Water.h"

namespace engine {

// Renders a Scene into an offscreen texture (shown inside the editor's Viewport panel).
// Pipeline: shadow map -> HDR scene (sky, volumetric clouds, PBR meshes, water; 4x MSAA)
//           -> resolve -> ACES tone mapping -> LDR texture.
// Requires a current OpenGL 3.3 context with glad already loaded.
class Renderer {
public:
    bool init();
    void shutdown();
    void resize(int width, int height);
    void render(const Scene& scene, const Camera& camera, float time, const std::vector<WaterImpulse>& impulses);
    void drawSelectionBox(const Scene& scene, const Camera& camera, EntityId selected);

    unsigned int colorTexture() const { return m_ldrTex; }
    const std::string& error() const { return m_error; }
    int msaaSamples() const { return m_samples; }
    FluidSolver& fluid() { return m_fluid; }
    const FluidSolver& fluid() const { return m_fluid; }
    void spawnFluidBlock(const glm::vec3& center, int nx = 9, int ny = 9, int nz = 9, float spacing = 0.30f);
    void clearFluid() { m_fluid.clear(); m_spilledWater.clear(); }
    void resetWaterSpill(EntityId id) { m_spilledWater.erase(id); m_fluid.clear(); }
    void resetSwe() { m_sweReset = true; }
    bool sampleSweWater(float x, float z, float& outSurfY, float& outDepth) const;
    // Image textures are loaded on demand. Returns false (and an error message) if a file could not be loaded.
    bool textureOk(const std::string& path, std::string* error = nullptr);

    // UI helpers: a lit preview sphere for a material (cached, refreshed when the material or its files change),
    // and small plain images for galleries.
    unsigned materialPreview(const Material& m);
    void updateSwatch(unsigned& tex, const unsigned char* rgb, int w, int h);
    void freeTexture(unsigned& tex);

private:
    struct Mesh { unsigned vao = 0, vbo = 0, ebo = 0; int count = 0; };

    unsigned makeProgram(const std::string& vs, const std::string& fs);
    Mesh     makeMesh(const std::vector<float>& verts, const std::vector<unsigned>& idx);
    void     drawMesh(const Mesh& m) const;
    void     buildMeshes();
    void     buildLines();
    void     destroyTargets();
    void     ensureReflection(int w, int h);
    void     createRipple();
    void     stepRipples(const glm::vec2& center, const std::vector<WaterImpulse>& impulses, const std::vector<glm::vec4>& obstacles, int steps);
    bool     buildTargets(int samples);
    void     renderShadowMap(const Scene& scene, const Camera& camera, const glm::vec3& sun, float extent, glm::mat4& lightVP);
    void     ensureShadowSize(int size);
    const Mesh* meshFor(const Scene& scene, const Entity& e);
    unsigned textureFor(const std::string& path);
    void setSkyUniforms(unsigned prog, const Environment& env, const glm::vec3& sun) const;

    unsigned m_meshProg = 0, m_waterProg = 0, m_skyProg = 0, m_toneProg = 0, m_shadowProg = 0, m_lineProg = 0;
    unsigned m_rayProg = 0;
    Mesh     m_cube, m_sphere, m_plane, m_water, m_cylinder, m_cone, m_torus, m_wedge, m_r6Limb, m_r6Head;
    std::map<AssetId, std::pair<const MeshAsset*, Mesh>> m_custom;   // imported meshes uploaded to the GPU
    struct TexInfo { unsigned tex = 0; long long mtime = 0; double nextCheck = 0.0; };
    std::map<std::string, TexInfo> m_textures;                       // reloaded automatically when the file changes
    struct Preview { std::string key; unsigned tex = 0, fbo = 0; };
    std::map<AssetId, Preview> m_previews;
    unsigned m_prevFbo = 0, m_prevHdr = 0, m_prevDepth = 0;
    std::map<std::string, std::string> m_textureErrors;
    unsigned m_emptyVao = 0;
    unsigned m_gridVao = 0, m_gridVbo = 0; int m_gridCount = 0;
    unsigned m_boxVao = 0,  m_boxVbo = 0;

    unsigned m_msFbo = 0, m_msColor = 0, m_msDepth = 0;
    unsigned m_resolveFbo = 0, m_resolveTex = 0;
    unsigned m_ldrFbo = 0, m_ldrTex = 0;
    unsigned m_shadowFbo = 0, m_shadowTex = 0;
    unsigned m_copyFbo = 0, m_copyColor = 0, m_copyDepth = 0;           // opaque scene copy (for water refraction/depth)
    unsigned m_reflFbo = 0, m_reflColor = 0, m_reflDepth = 0; int m_reflW = 0, m_reflH = 0;   // planar reflection
    unsigned m_rippleFbo[2] = {0, 0}, m_rippleTex[2] = {0, 0}; int m_rippleIdx = 0;          // ripple height field
    glm::vec2 m_rippleCenter{0.f};
    float m_lastTime = 0.f;
    unsigned m_rippleProg = 0;
    // Swash Stelling & Duinmeijer (2003) Staggered-Grid Shallow-Water Solver (RGBA32F: h, u, v, bed)
    unsigned m_sweProgPrep = 0, m_sweProgMom = 0, m_sweProgCont = 0;
    unsigned m_sweFbo[2] = {0, 0}, m_sweTex[2] = {0, 0};
    int      m_sweIdx = 0;
    bool     m_sweReset = true;
    static constexpr int   kSweSize  = 256;
    static constexpr float kSweWorld = 160.f;
    void     createSwe();
    void     stepSwe(const Scene& scene, float dt, float time, const Entity* water,
                     const std::vector<WaterImpulse>& impulses);
    bool     m_swePrevSpill = false;
    unsigned m_bloomDownProg = 0, m_bloomUpProg = 0;
    unsigned m_bloomFbo[5] = {0, 0, 0, 0, 0}, m_bloomTex[5] = {0, 0, 0, 0, 0};
    int m_bloomW[5] = {1, 1, 1, 1, 1}, m_bloomH[5] = {1, 1, 1, 1, 1};
    // 3D splash droplets & spray particles
    struct SplashDrop {
        glm::vec3 pos{0.f};
        glm::vec3 vel{0.f};
        float age = 0.f, life = 1.f, size = 0.12f, kind = 0.f; // kind: 0 = droplet, 1 = white mist puff
    };
    struct Puddle {
        glm::vec3 pos{0.f};
        float radius = 0.5f, maxRadius = 2.0f;
        float age = 0.f, life = 18.f;
        float seed = 0.f;
    };
    std::vector<SplashDrop>   m_drops;
    std::vector<Puddle>       m_puddles;
    std::vector<WaterImpulse> m_returnImpulses; // droplets falling back into the water feed ripples back into the GPU heightfield!
    FluidSolver               m_fluid;
    std::set<EntityId>        m_spilledWater;
    void     drawFluidParticles(const glm::mat4& vp, const Camera& cam, const Environment& env, const glm::vec3& sun);
    unsigned m_splashProg = 0, m_splashVao = 0, m_splashVbo = 0;
    unsigned m_splashSeed = 1337u;
    void     stepSplashes(const Scene& scene, const Entity* water, float dt, float time, const std::vector<WaterImpulse>& impulses);
    void     drawSplashes(const glm::mat4& vp, const Camera& cam, const Environment& env, const glm::vec3& sun);
    void     addPuddle(const glm::vec3& pos, float maxRadius, float life = 18.f);
    static constexpr int kMaxDrops = 1024;
    static constexpr int kMaxPuddles = 24;
    static constexpr int kRippleSize = 256;
    static constexpr float kRippleWorld = 128.f;
    int m_w = 0, m_h = 0, m_samples = 4;
    int m_shadowSize = 2048;
    std::string m_error;
};

} // namespace engine
