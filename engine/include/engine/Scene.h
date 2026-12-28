#pragma once
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include <glm/glm.hpp>

namespace engine {

using EntityId = std::uint32_t;
using AssetId  = std::uint32_t;
constexpr EntityId kNoEntity = 0;

enum class Shape { None, Cube, Sphere, Plane, Water, Cylinder, Cone, Torus, Wedge, Mesh };   // None = folder / empty
const char* shapeName(Shape s);

// ---- Assets ---------------------------------------------------------------
// A reusable material. pattern: 0 none, 1 checker, 2 stripes, 3 bricks, 4 noise.
struct Material {
    AssetId     id = 0;
    std::string name = "Material";
    glm::vec3   color{0.75f};
    float       metallic = 0.f, roughness = 0.6f, emissive = 0.f, transparency = 0.f;
    int         pattern = 0;           // 5 = face: draws a smiley (or your image) on the -Z side of the object
    glm::vec3   color2{0.15f};         // second pattern color (mortar for bricks, features of the smiley)
    float       patternScale = 1.f;    // size of one pattern tile in world units
    std::string texturePath;           // optional image (PNG/JPG/BMP/TGA); tinted by 'color'
    float       tiling = 4.f;          // world units covered by one image repeat

    // Detail maps (use the same 'tiling' as the color image)
    std::string normalPath;            // normal map: adds fine bumps and dents to the lighting
    float       normalStrength = 1.f;
    bool        normalFlipY = false;   // tick if the bumps look inverted (DirectX-style maps)
    std::string roughnessPath;         // roughness map: black = shiny, white = matte (multiplied by 'roughness')
    bool        roughnessInvert = false;   // tick for gloss maps (white = shiny)
};

// An imported 3D model, normalised to fit in a unit box. Shared between scene copies.
struct MeshAsset {
    AssetId     id = 0;
    std::string name;
    std::string sourcePath;
    std::vector<float>    vertices;    // interleaved position(3) + normal(3)
    std::vector<unsigned> indices;
    glm::vec3   halfExtents{0.5f};
};

struct Keyframe {
    float     time = 0.f;
    glm::vec3 position{0.f}, rotation{0.f}, scale{1.f};
};
// One animated object ("bone"). bone is the entity name inside the rig, or "@root" for the rig root itself.
struct Track {
    std::string bone;
    bool pos = false, rot = true, scl = false;     // which channels this track drives
    std::vector<Keyframe> keys;                    // sorted by time
};
struct AnimationClip {
    std::string name = "Animation";
    float duration = 1.f;
    bool  loop = true;
    std::vector<Track> tracks;
};

// A Lua script. Attach it to an object; it runs while the game is playing.
struct ScriptAsset {
    AssetId     id = 0;
    std::string name = "Script";
    std::string source;
};

// ---- Entities -------------------------------------------------------------
struct Entity {
    EntityId id = kNoEntity;
    std::string name;
    EntityId parent = kNoEntity;
    std::vector<EntityId> children;

    // Transform (local to parent). Rotation is Euler degrees, applied Y * X * Z.
    glm::vec3 position{0.f};
    glm::vec3 rotation{0.f};
    glm::vec3 scale{1.f};
    glm::vec3 meshOffset{0.f};         // shifts the drawn shape (in unit-shape space) so the origin can be a joint

    // Appearance / inline material
    Shape     shape = Shape::None;
    glm::vec3 color{0.75f};
    float     transparency = 0.f;
    float     metallic  = 0.f;
    float     roughness = 0.6f;
    float     emissive  = 0.f;
    AssetId   material = 0;            // library material (overrides the inline values above)
    AssetId   mesh = 0;                // for Shape::Mesh

    bool visible = true;               // hidden objects are not drawn (they still cast shadows)

    // Water only
    float waveHeight = 0.68f;
    float waveSpeed  = 1.15f;
    float waterChop = 1.35f;           // sideways wave motion: 0 = rolling swell, 2 = sharp choppy crests
    float waterReflect = 1.15f;        // reflectiveness: 0 = see-through, 1 = natural, 3 = mirror
    float waterRipple = 1.25f;         // strength of splashes and wakes (interactive ripples)
    float waterFoam = 1.25f;
    float waterClarity = 12.f;         // how far you can see into the water (units)
    float waterRefract = 1.15f;        // how much the view of underwater objects is bent
    glm::vec3 waterShallow{0.06f, 0.72f, 0.68f};   // tropical turquoise shallow water color
    bool  waterSpill = false;          // if true, uses Swash SWE solver to spill out over the floor and stop at walls

    // Physics
    bool  anchored   = true;
    bool  collidable = true;
    bool  gravity    = true;
    float mass       = 1.f;
    float pushability = 1.f;

    // Player (R6 character) - set on the character's root entity
    bool        player = false;
    bool        remotePlayer = false;
    float       walkSpeed = 16.f, runSpeed = 28.f, jumpHeight = 5.f;
    std::string animIdle = "Idle", animWalk = "Walk", animRun = "Run", animJump = "Jump", animSwim = "Swim";
    glm::vec3   skinColor{0.93f, 0.74f, 0.56f}, shirtColor{0.20f, 0.45f, 0.85f}, pantsColor{0.20f, 0.22f, 0.30f};

    // Light (point or spot). A light is an object with lightType != 0; spot lights point along their -Z axis.
    int       lightType = 0;                       // 0 none, 1 point, 2 spot
    glm::vec3 lightColor{1.f, 0.88f, 0.70f};
    float     lightIntensity = 40.f;
    float     lightRange = 30.f;
    float     spotAngle = 40.f;                    // full cone angle in degrees
    float     spotSoftness = 0.3f;                 // 0 = hard edge, 1 = very soft

    // Animation
    glm::vec3   restPos{0.f}, restRot{0.f};   // pose used by "Reset pose"
    std::string animClip;                     // clip played automatically in Play mode (non-player objects)
    AssetId     script = 0;                   // Lua script that runs on this object in Play mode
};

// ---- Environment ----------------------------------------------------------
struct Environment {
    float timeOfDay = 15.f;            // hours, 0..24 (12 = noon)
    bool  animateTime = false;
    float timeSpeed = 0.5f;            // hours per second when animating

    float     sunIntensity = 1.f;
    float     sunSize = 1.f;
    glm::vec3 skyTint{1.f};            // multiplies the upper sky color
    glm::vec3 horizonTint{1.f};        // multiplies the horizon color
    float     starBrightness = 1.f;

    bool  clouds = true;
    float cloudCoverage = 0.55f;
    float cloudDensity = 1.0f;
    float cloudWind = 1.0f;
    float cloudAltitude = 900.f;
    float cloudThickness = 800.f;
    float cloudBrightness = 1.0f;
    int   cloudQuality = 1;            // 0 low, 1 medium, 2 high
    int   cloudMode = 0;               // 0 volumetric 3D, 1 fake (fast 2D sky layer)

    int   reflections = 1;             // water reflections: 0 sky only, 1 half resolution, 2 full resolution
    bool  waterInteraction = true;     // splashes, wakes and ripples
    bool  caustics = true;             // light patterns on things under water

    bool      shadows = true;
    float     fogDensity = 0.0025f;
    glm::vec3 fogTint{1.f};
    float     ambient = 1.f;

    float exposure = 0.9f;
    float saturation = 1.f;
    float contrast = 1.f;
    bool  showGrid = false;

    // Sun position (on top of time of day), shadows, fog and post effects
    float sunAzimuth = 0.f;            // turns the sun's path around the world (degrees)
    float sunTilt = 0.35f;             // how far the sun's path leans away from east-west
    int   shadowQuality = 1;           // 0 = 1024, 1 = 2048, 2 = 4096
    float shadowDistance = 48.f;       // how far from the camera shadows reach
    float shadowSoftness = 1.f;
    float fogHeightFalloff = 0.f;      // 0 = even fog, larger = fog hugs the ground
    float warmth = 0.f;                // -1 cool .. +1 warm
    bool  bloom = true;
    float bloomIntensity = 0.30f;
    float bloomThreshold = 1.0f;
    bool  lensFlare = true;
    float lensFlareIntensity = 1.0f;
    bool  lensFlareEnhanced = false;
    bool  underwaterRays = true;
    float underwaterRaysIntensity = 1.0f;
    float vignette = 0.15f;
    float filmGrain = 0.f;
    float chromaticAberration = 0.f;

    // Direction pointing TOWARD the sun.
    glm::vec3 sunDirection() const {
        const float a = (timeOfDay - 6.f) / 12.f * 3.14159265f;
        const glm::vec3 d = glm::normalize(glm::vec3(std::cos(a), std::sin(a), sunTilt));
        const float az = sunAzimuth * 3.14159265f / 180.f, c = std::cos(az), s = std::sin(az);
        return glm::vec3(d.x * c + d.z * s, d.y, -d.x * s + d.z * c);
    }

    static constexpr int kPresetCount = 6;
    static const char* presetName(int i) {
        static const char* n[kPresetCount] = {"Clear day", "Golden hour", "Overcast", "Storm", "Foggy morning", "Night"};
        return n[i];
    }
    static Environment preset(int i) {
        Environment e;
        switch (i) {
            case 0: e.timeOfDay = 13.f; e.cloudCoverage = 0.45f; break;
            case 1: e.timeOfDay = 17.6f; e.cloudCoverage = 0.5f; e.sunIntensity = 1.1f; break;
            case 2: e.timeOfDay = 14.f; e.cloudCoverage = 0.95f; e.cloudDensity = 1.5f; e.sunIntensity = 0.35f;
                    e.skyTint = {0.7f, 0.75f, 0.8f}; e.horizonTint = {0.85f, 0.85f, 0.85f}; e.ambient = 1.25f;
                    e.cloudBrightness = 0.85f; e.fogDensity = 0.004f; break;
            case 3: e.timeOfDay = 15.f; e.cloudCoverage = 1.f; e.cloudDensity = 2.4f; e.sunIntensity = 0.2f;
                    e.skyTint = {0.4f, 0.45f, 0.5f}; e.horizonTint = {0.5f, 0.5f, 0.55f}; e.cloudBrightness = 0.55f;
                    e.cloudWind = 3.f; e.fogDensity = 0.007f; e.ambient = 0.9f; break;
            case 4: e.timeOfDay = 8.f; e.cloudCoverage = 0.3f; e.fogDensity = 0.018f; e.fogTint = {1.05f, 1.0f, 0.95f};
                    e.sunIntensity = 0.7f; break;
            default: e.timeOfDay = 23.5f; break;
        }
        return e;
    }
};

class Scene {
public:
    Scene();

    Environment environment;
    std::vector<Material>      materials;
    std::vector<std::shared_ptr<const MeshAsset>> meshes;
    std::vector<AnimationClip> animations;
    std::vector<ScriptAsset>   scripts;

    EntityId root() const { return m_root; }
    EntityId create(const std::string& name, Shape shape, EntityId parent = kNoEntity);
    EntityId duplicate(EntityId id);                  // deep copy of the subtree
    void     destroy(EntityId id);                    // removes the subtree
    bool     reparent(EntityId child, EntityId newParent);   // keeps world position
    bool     isDescendant(EntityId id, EntityId ancestor) const;
    EntityId findByName(EntityId under, const std::string& name) const;   // searches descendants

    Entity*       get(EntityId id);
    const Entity* get(EntityId id) const;

    static glm::mat4 localMatrix(const Entity& e);
    glm::mat4        worldMatrix(EntityId id) const;  // root is identity
    glm::mat4        meshMatrix(EntityId id) const;   // worldMatrix * meshOffset (what gets drawn)
    glm::vec3        localHalfExtents(const Entity& e) const;   // half size of the shape's box in unit space

    // Assets
    AssetId addMaterial(Material m);
    AssetId addMesh(std::shared_ptr<const MeshAsset> m);
    Material*          findMaterial(AssetId id);
    const Material*    findMaterial(AssetId id) const;
    const MeshAsset*   findMesh(AssetId id) const;
    ScriptAsset*       findScript(AssetId id);
    const ScriptAsset* findScript(AssetId id) const;
    AssetId addScript(ScriptAsset s) { s.id = m_nextAsset++; scripts.push_back(s); return s.id; }
    AnimationClip*       findClip(const std::string& name);
    const AnimationClip* findClip(const std::string& name) const;
    Material effectiveMaterial(const Entity& e) const;   // library material if linked, else inline values
    AssetId nextAssetId() const { return m_nextAsset; }
    void    setNextAssetId(AssetId v) { m_nextAsset = v; }

    // Serialization access
    const std::map<EntityId, Entity>& entities() const { return m_entities; }
    EntityId nextEntityId() const { return m_next; }
    void replaceEntities(std::map<EntityId, Entity> e, EntityId root, EntityId next) {
        m_entities = std::move(e); m_root = root; m_next = next;
    }

    template <class F> void forEach(F&& f)       { for (auto& kv : m_entities) f(kv.second); }
    template <class F> void forEach(F&& f) const { for (const auto& kv : m_entities) f(kv.second); }

private:
    EntityId cloneRecursive(EntityId src, EntityId newParent);

    std::map<EntityId, Entity> m_entities;
    EntityId m_next = 1;
    EntityId m_root = kNoEntity;
    AssetId  m_nextAsset = 1;
};

} // namespace engine
