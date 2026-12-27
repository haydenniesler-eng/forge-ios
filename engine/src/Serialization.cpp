#include "engine/Serialization.h"

#include <fstream>
#include <nlohmann/json.hpp>

namespace engine {

using nlohmann::json;

namespace {

json v3(const glm::vec3& v) { return json::array({v.x, v.y, v.z}); }
glm::vec3 getV3(const json& j, const char* k, glm::vec3 def) {
    if (!j.contains(k)) return def;
    const json& a = j[k];
    if (a.is_array() && a.size() == 3) return glm::vec3(a[0].get<float>(), a[1].get<float>(), a[2].get<float>());
    return def;
}
template <class T> T get(const json& j, const char* k, T def) {
    if (!j.contains(k) || j[k].is_null()) return def;
    try { return j[k].get<T>(); } catch (...) { return def; }
}

json toJson(const Environment& e) {
    json j;
    j["timeOfDay"] = e.timeOfDay; j["animateTime"] = e.animateTime; j["timeSpeed"] = e.timeSpeed;
    j["sunIntensity"] = e.sunIntensity; j["sunSize"] = e.sunSize;
    j["skyTint"] = v3(e.skyTint); j["horizonTint"] = v3(e.horizonTint); j["starBrightness"] = e.starBrightness;
    j["clouds"] = e.clouds; j["cloudCoverage"] = e.cloudCoverage; j["cloudDensity"] = e.cloudDensity;
    j["cloudWind"] = e.cloudWind; j["cloudAltitude"] = e.cloudAltitude; j["cloudThickness"] = e.cloudThickness;
    j["cloudBrightness"] = e.cloudBrightness; j["cloudQuality"] = e.cloudQuality;
    j["reflections"] = e.reflections; j["waterInteraction"] = e.waterInteraction; j["caustics"] = e.caustics;
    j["shadows"] = e.shadows; j["fogDensity"] = e.fogDensity; j["fogTint"] = v3(e.fogTint); j["ambient"] = e.ambient;
    j["exposure"] = e.exposure; j["saturation"] = e.saturation; j["contrast"] = e.contrast; j["showGrid"] = e.showGrid;
    j["sunAzimuth"] = e.sunAzimuth; j["sunTilt"] = e.sunTilt; j["shadowQuality"] = e.shadowQuality;
    j["shadowDistance"] = e.shadowDistance; j["shadowSoftness"] = e.shadowSoftness;
    j["fogHeightFalloff"] = e.fogHeightFalloff; j["warmth"] = e.warmth; j["bloom"] = e.bloom;
    j["bloomIntensity"] = e.bloomIntensity; j["bloomThreshold"] = e.bloomThreshold; j["vignette"] = e.vignette;
    j["filmGrain"] = e.filmGrain; j["chromaticAberration"] = e.chromaticAberration;
    return j;
}
Environment envFromJson(const json& j) {
    Environment e;
    e.timeOfDay = get(j, "timeOfDay", e.timeOfDay); e.animateTime = get(j, "animateTime", e.animateTime);
    e.timeSpeed = get(j, "timeSpeed", e.timeSpeed);
    e.sunIntensity = get(j, "sunIntensity", e.sunIntensity); e.sunSize = get(j, "sunSize", e.sunSize);
    e.skyTint = getV3(j, "skyTint", e.skyTint); e.horizonTint = getV3(j, "horizonTint", e.horizonTint);
    e.starBrightness = get(j, "starBrightness", e.starBrightness);
    e.clouds = get(j, "clouds", e.clouds); e.cloudCoverage = get(j, "cloudCoverage", e.cloudCoverage);
    e.cloudDensity = get(j, "cloudDensity", e.cloudDensity); e.cloudWind = get(j, "cloudWind", e.cloudWind);
    e.cloudAltitude = get(j, "cloudAltitude", e.cloudAltitude); e.cloudThickness = get(j, "cloudThickness", e.cloudThickness);
    e.cloudBrightness = get(j, "cloudBrightness", e.cloudBrightness); e.cloudQuality = get(j, "cloudQuality", e.cloudQuality);
    e.reflections = get(j, "reflections", e.reflections); e.waterInteraction = get(j, "waterInteraction", e.waterInteraction);
    e.caustics = get(j, "caustics", e.caustics);
    e.shadows = get(j, "shadows", e.shadows); e.fogDensity = get(j, "fogDensity", e.fogDensity);
    e.fogTint = getV3(j, "fogTint", e.fogTint); e.ambient = get(j, "ambient", e.ambient);
    e.exposure = get(j, "exposure", e.exposure); e.saturation = get(j, "saturation", e.saturation);
    e.contrast = get(j, "contrast", e.contrast); e.showGrid = get(j, "showGrid", e.showGrid);
    e.sunAzimuth = get(j, "sunAzimuth", e.sunAzimuth); e.sunTilt = get(j, "sunTilt", e.sunTilt);
    e.shadowQuality = get(j, "shadowQuality", e.shadowQuality); e.shadowDistance = get(j, "shadowDistance", e.shadowDistance);
    e.shadowSoftness = get(j, "shadowSoftness", e.shadowSoftness);
    e.fogHeightFalloff = get(j, "fogHeightFalloff", e.fogHeightFalloff); e.warmth = get(j, "warmth", e.warmth);
    e.bloom = get(j, "bloom", e.bloom); e.bloomIntensity = get(j, "bloomIntensity", e.bloomIntensity);
    e.bloomThreshold = get(j, "bloomThreshold", e.bloomThreshold); e.vignette = get(j, "vignette", e.vignette);
    e.filmGrain = get(j, "filmGrain", e.filmGrain); e.chromaticAberration = get(j, "chromaticAberration", e.chromaticAberration);
    return e;
}

json toJson(const Material& m) {
    json j;
    j["id"] = m.id; j["name"] = m.name; j["color"] = v3(m.color); j["metallic"] = m.metallic;
    j["roughness"] = m.roughness; j["emissive"] = m.emissive; j["transparency"] = m.transparency;
    j["pattern"] = m.pattern; j["color2"] = v3(m.color2); j["patternScale"] = m.patternScale;
    j["texturePath"] = m.texturePath; j["tiling"] = m.tiling;
    j["normalPath"] = m.normalPath; j["normalStrength"] = m.normalStrength; j["normalFlipY"] = m.normalFlipY;
    j["roughnessPath"] = m.roughnessPath; j["roughnessInvert"] = m.roughnessInvert;
    return j;
}
Material materialFromJson(const json& j) {
    Material m;
    m.id = get<AssetId>(j, "id", 0); m.name = get<std::string>(j, "name", "Material");
    m.color = getV3(j, "color", m.color); m.metallic = get(j, "metallic", 0.f); m.roughness = get(j, "roughness", 0.6f);
    m.emissive = get(j, "emissive", 0.f); m.transparency = get(j, "transparency", 0.f);
    m.pattern = get(j, "pattern", 0); m.color2 = getV3(j, "color2", m.color2);
    m.patternScale = get(j, "patternScale", 1.f); m.texturePath = get<std::string>(j, "texturePath", "");
    m.tiling = get(j, "tiling", 4.f);
    m.normalPath = get<std::string>(j, "normalPath", ""); m.normalStrength = get(j, "normalStrength", 1.f);
    m.normalFlipY = get(j, "normalFlipY", false);
    m.roughnessPath = get<std::string>(j, "roughnessPath", ""); m.roughnessInvert = get(j, "roughnessInvert", false);
    return m;
}

json toJson(const MeshAsset& m) {
    json j;
    j["id"] = m.id; j["name"] = m.name; j["sourcePath"] = m.sourcePath; j["halfExtents"] = v3(m.halfExtents);
    j["vertices"] = m.vertices; j["indices"] = m.indices;
    return j;
}
std::shared_ptr<MeshAsset> meshFromJson(const json& j) {
    auto m = std::make_shared<MeshAsset>();
    m->id = get<AssetId>(j, "id", 0); m->name = get<std::string>(j, "name", "Mesh");
    m->sourcePath = get<std::string>(j, "sourcePath", "");
    m->halfExtents = getV3(j, "halfExtents", glm::vec3(0.5f));
    m->vertices = get<std::vector<float>>(j, "vertices", {});
    m->indices = get<std::vector<unsigned>>(j, "indices", {});
    return m;
}

json toJson(const AnimationClip& c) {
    json j;
    j["name"] = c.name; j["duration"] = c.duration; j["loop"] = c.loop;
    json tracks = json::array();
    for (const Track& t : c.tracks) {
        json tj;
        tj["bone"] = t.bone; tj["pos"] = t.pos; tj["rot"] = t.rot; tj["scl"] = t.scl;
        json keys = json::array();
        for (const Keyframe& k : t.keys)
            keys.push_back({{"t", k.time}, {"p", v3(k.position)}, {"r", v3(k.rotation)}, {"s", v3(k.scale)}});
        tj["keys"] = keys;
        tracks.push_back(tj);
    }
    j["tracks"] = tracks;
    return j;
}
AnimationClip clipFromJson(const json& j) {
    AnimationClip c;
    c.name = get<std::string>(j, "name", "Animation"); c.duration = get(j, "duration", 1.f); c.loop = get(j, "loop", true);
    if (j.contains("tracks"))
        for (const json& tj : j["tracks"]) {
            Track t;
            t.bone = get<std::string>(tj, "bone", ""); t.pos = get(tj, "pos", false);
            t.rot = get(tj, "rot", true); t.scl = get(tj, "scl", false);
            if (tj.contains("keys"))
                for (const json& kj : tj["keys"]) {
                    Keyframe k;
                    k.time = get(kj, "t", 0.f);
                    k.position = getV3(kj, "p", glm::vec3(0.f));
                    k.rotation = getV3(kj, "r", glm::vec3(0.f));
                    k.scale = getV3(kj, "s", glm::vec3(1.f));
                    t.keys.push_back(k);
                }
            c.tracks.push_back(t);
        }
    return c;
}

json toJson(const Entity& e) {
    json j;
    j["id"] = e.id; j["name"] = e.name; j["parent"] = e.parent; j["children"] = e.children;
    j["position"] = v3(e.position); j["rotation"] = v3(e.rotation); j["scale"] = v3(e.scale);
    j["meshOffset"] = v3(e.meshOffset);
    j["shape"] = (int)e.shape; j["color"] = v3(e.color); j["transparency"] = e.transparency;
    j["metallic"] = e.metallic; j["roughness"] = e.roughness; j["emissive"] = e.emissive;
    j["material"] = e.material; j["mesh"] = e.mesh;
    j["waveHeight"] = e.waveHeight; j["waveSpeed"] = e.waveSpeed; j["visible"] = e.visible;
    j["waterChop"] = e.waterChop; j["waterReflect"] = e.waterReflect; j["waterRipple"] = e.waterRipple;
    j["waterFoam"] = e.waterFoam; j["waterClarity"] = e.waterClarity; j["waterRefract"] = e.waterRefract;
    j["waterShallow"] = v3(e.waterShallow); j["waterSpill"] = e.waterSpill; j["animSwim"] = e.animSwim;
    j["anchored"] = e.anchored; j["collidable"] = e.collidable; j["gravity"] = e.gravity; j["mass"] = e.mass;
    j["player"] = e.player; j["walkSpeed"] = e.walkSpeed; j["runSpeed"] = e.runSpeed; j["jumpHeight"] = e.jumpHeight;
    j["animIdle"] = e.animIdle; j["animWalk"] = e.animWalk; j["animRun"] = e.animRun; j["animJump"] = e.animJump;
    j["skinColor"] = v3(e.skinColor); j["shirtColor"] = v3(e.shirtColor); j["pantsColor"] = v3(e.pantsColor);
    j["restPos"] = v3(e.restPos); j["restRot"] = v3(e.restRot); j["animClip"] = e.animClip;
    j["script"] = e.script; j["lightType"] = e.lightType; j["lightColor"] = v3(e.lightColor); j["lightIntensity"] = e.lightIntensity;
    j["lightRange"] = e.lightRange; j["spotAngle"] = e.spotAngle; j["spotSoftness"] = e.spotSoftness;
    return j;
}
Entity entityFromJson(const json& j) {
    Entity e;
    e.id = get<EntityId>(j, "id", 0); e.name = get<std::string>(j, "name", "Object");
    e.parent = get<EntityId>(j, "parent", 0); e.children = get<std::vector<EntityId>>(j, "children", {});
    e.position = getV3(j, "position", glm::vec3(0.f)); e.rotation = getV3(j, "rotation", glm::vec3(0.f));
    e.scale = getV3(j, "scale", glm::vec3(1.f)); e.meshOffset = getV3(j, "meshOffset", glm::vec3(0.f));
    e.shape = (Shape)get(j, "shape", 0); e.color = getV3(j, "color", glm::vec3(0.75f));
    e.transparency = get(j, "transparency", 0.f); e.metallic = get(j, "metallic", 0.f);
    e.roughness = get(j, "roughness", 0.6f); e.emissive = get(j, "emissive", 0.f);
    e.material = get<AssetId>(j, "material", 0); e.mesh = get<AssetId>(j, "mesh", 0);
    e.waveHeight = get(j, "waveHeight", 0.5f); e.waveSpeed = get(j, "waveSpeed", 1.f);
    e.visible = get(j, "visible", true);
    e.waterChop = get(j, "waterChop", 1.f); e.waterReflect = get(j, "waterReflect", 1.f);
    e.waterRipple = get(j, "waterRipple", 1.f); e.waterFoam = get(j, "waterFoam", 1.f);
    e.waterClarity = get(j, "waterClarity", 10.f); e.waterRefract = get(j, "waterRefract", 1.f);
    e.waterShallow = getV3(j, "waterShallow", e.waterShallow);
    e.waterSpill = get(j, "waterSpill", false);
    e.animSwim = get<std::string>(j, "animSwim", "Swim");
    e.anchored = get(j, "anchored", true); e.collidable = get(j, "collidable", true);
    e.gravity = get(j, "gravity", true); e.mass = get(j, "mass", 1.f);
    e.player = get(j, "player", false); e.walkSpeed = get(j, "walkSpeed", 16.f);
    e.runSpeed = get(j, "runSpeed", 28.f); e.jumpHeight = get(j, "jumpHeight", 5.f);
    e.animIdle = get<std::string>(j, "animIdle", "Idle"); e.animWalk = get<std::string>(j, "animWalk", "Walk");
    e.animRun = get<std::string>(j, "animRun", "Run"); e.animJump = get<std::string>(j, "animJump", "Jump");
    e.skinColor = getV3(j, "skinColor", e.skinColor); e.shirtColor = getV3(j, "shirtColor", e.shirtColor);
    e.pantsColor = getV3(j, "pantsColor", e.pantsColor);
    e.restPos = getV3(j, "restPos", glm::vec3(0.f)); e.restRot = getV3(j, "restRot", glm::vec3(0.f));
    e.animClip = get<std::string>(j, "animClip", "");
    e.script = get<AssetId>(j, "script", 0);
    e.lightType = get(j, "lightType", 0); e.lightColor = getV3(j, "lightColor", e.lightColor);
    e.lightIntensity = get(j, "lightIntensity", 40.f); e.lightRange = get(j, "lightRange", 30.f);
    e.spotAngle = get(j, "spotAngle", 40.f); e.spotSoftness = get(j, "spotSoftness", 0.3f);
    return e;
}

} // namespace

bool saveScene(const Scene& scene, const std::string& path, std::string& error) {
    json j;
    j["format"] = "forge-scene"; j["version"] = 1;
    j["environment"] = toJson(scene.environment);
    j["root"] = scene.root(); j["nextEntity"] = scene.nextEntityId(); j["nextAsset"] = scene.nextAssetId();
    json mats = json::array(), meshes = json::array(), anims = json::array(), ents = json::array();
    for (const Material& m : scene.materials) mats.push_back(toJson(m));
    for (const auto& m : scene.meshes) meshes.push_back(toJson(*m));
    for (const AnimationClip& c : scene.animations) anims.push_back(toJson(c));
    for (const auto& kv : scene.entities()) ents.push_back(toJson(kv.second));
    json scripts = json::array();
    for (const ScriptAsset& sc : scene.scripts) scripts.push_back({{"id", sc.id}, {"name", sc.name}, {"source", sc.source}});
    j["scripts"] = scripts;
    j["materials"] = mats; j["meshes"] = meshes; j["animations"] = anims; j["entities"] = ents;

    std::ofstream f(path);
    if (!f) { error = "Could not write to that path."; return false; }
    f << j.dump(1);
    if (!f) { error = "Writing the file failed."; return false; }
    return true;
}

bool loadScene(Scene& scene, const std::string& path, std::string& error) {
    std::ifstream f(path);
    if (!f) { error = "Could not open the file."; return false; }
    json j;
    try { j = json::parse(f); }
    catch (const std::exception& ex) { error = std::string("Not a valid scene file: ") + ex.what(); return false; }
    if (get<std::string>(j, "format", "") != "forge-scene") { error = "This is not a Forge scene file."; return false; }

    Scene s;
    if (j.contains("environment")) s.environment = envFromJson(j["environment"]);
    if (j.contains("materials")) for (const json& mj : j["materials"]) s.materials.push_back(materialFromJson(mj));
    if (j.contains("meshes")) for (const json& mj : j["meshes"]) s.meshes.push_back(meshFromJson(mj));
    if (j.contains("animations")) for (const json& cj : j["animations"]) s.animations.push_back(clipFromJson(cj));
    if (j.contains("scripts"))
        for (const json& sj : j["scripts"]) {
            ScriptAsset sc;
            sc.id = get<AssetId>(sj, "id", 0); sc.name = get<std::string>(sj, "name", "Script");
            sc.source = get<std::string>(sj, "source", "");
            s.scripts.push_back(sc);
        }
    std::map<EntityId, Entity> ents;
    if (j.contains("entities"))
        for (const json& ej : j["entities"]) { Entity e = entityFromJson(ej); ents[e.id] = e; }
    const EntityId root = get<EntityId>(j, "root", 0);
    if (!ents.count(root)) { error = "The scene has no root object."; return false; }
    s.replaceEntities(std::move(ents), root, get<EntityId>(j, "nextEntity", 1));
    s.setNextAssetId(get<AssetId>(j, "nextAsset", 1));
    scene = std::move(s);
    return true;
}

} // namespace engine
