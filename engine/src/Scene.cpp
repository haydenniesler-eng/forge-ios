#include "engine/Scene.h"
#include <algorithm>
#include <glm/gtc/matrix_transform.hpp>

namespace engine {

const char* shapeName(Shape s) {
    switch (s) {
        case Shape::Cube:   return "Cube";
        case Shape::Sphere: return "Sphere";
        case Shape::Plane:  return "Plane";
        case Shape::Water:  return "Water";
        case Shape::Cylinder: return "Cylinder";
        case Shape::Cone:   return "Cone";
        case Shape::Torus:  return "Torus";
        case Shape::Wedge:  return "Wedge";
        case Shape::Mesh:   return "Mesh";
        default:            return "Folder";
    }
}

Scene::Scene() {
    Entity root;
    root.id = m_next++;
    root.name = "Workspace";
    m_root = root.id;
    m_entities[root.id] = root;
}

Entity* Scene::get(EntityId id) {
    auto it = m_entities.find(id);
    return it == m_entities.end() ? nullptr : &it->second;
}
const Entity* Scene::get(EntityId id) const {
    auto it = m_entities.find(id);
    return it == m_entities.end() ? nullptr : &it->second;
}

EntityId Scene::create(const std::string& name, Shape shape, EntityId parent) {
    if (parent == kNoEntity || !get(parent)) parent = m_root;
    Entity e;
    e.id = m_next++;
    e.name = name;
    e.shape = shape;
    e.parent = parent;
    m_entities[e.id] = e;
    get(parent)->children.push_back(e.id);
    return e.id;
}

glm::mat4 Scene::localMatrix(const Entity& e) {
    glm::mat4 m = glm::translate(glm::mat4(1.f), e.position);
    m = glm::rotate(m, glm::radians(e.rotation.y), glm::vec3(0, 1, 0));
    m = glm::rotate(m, glm::radians(e.rotation.x), glm::vec3(1, 0, 0));
    m = glm::rotate(m, glm::radians(e.rotation.z), glm::vec3(0, 0, 1));
    return glm::scale(m, e.scale);
}

glm::mat4 Scene::worldMatrix(EntityId id) const {
    glm::mat4 m(1.f);
    while (id != kNoEntity && id != m_root) {
        const Entity* e = get(id);
        if (!e) break;
        m = localMatrix(*e) * m;
        id = e->parent;
    }
    return m;
}

glm::mat4 Scene::meshMatrix(EntityId id) const {
    glm::mat4 m = worldMatrix(id);
    if (const Entity* e = get(id)) m = glm::translate(m, e->meshOffset);
    return m;
}

glm::vec3 Scene::localHalfExtents(const Entity& e) const {
    switch (e.shape) {
        case Shape::Plane:
        case Shape::Water: return glm::vec3(0.5f, 0.01f, 0.5f);
        case Shape::Torus: return glm::vec3(0.5f, 0.15f, 0.5f);
        case Shape::Mesh:  if (const MeshAsset* m = findMesh(e.mesh)) return m->halfExtents; return glm::vec3(0.5f);
        default:           return glm::vec3(0.5f);
    }
}

EntityId Scene::findByName(EntityId under, const std::string& name) const {
    const Entity* e = get(under);
    if (!e) return kNoEntity;
    for (EntityId c : e->children) {
        const Entity* ce = get(c);
        if (ce && ce->name == name) return c;
        EntityId r = findByName(c, name);
        if (r != kNoEntity) return r;
    }
    return kNoEntity;
}

AssetId Scene::addMaterial(Material m) { m.id = m_nextAsset++; materials.push_back(m); return m.id; }
AssetId Scene::addMesh(std::shared_ptr<const MeshAsset> m) {
    auto copy = std::make_shared<MeshAsset>(*m);
    copy->id = m_nextAsset++;
    meshes.push_back(copy);
    return copy->id;
}
Material* Scene::findMaterial(AssetId id) {
    for (Material& m : materials) if (m.id == id) return &m;
    return nullptr;
}
const Material* Scene::findMaterial(AssetId id) const {
    for (const Material& m : materials) if (m.id == id) return &m;
    return nullptr;
}
const MeshAsset* Scene::findMesh(AssetId id) const {
    for (const auto& m : meshes) if (m->id == id) return m.get();
    return nullptr;
}
ScriptAsset* Scene::findScript(AssetId id) {
    for (ScriptAsset& sc : scripts) if (sc.id == id) return &sc;
    return nullptr;
}
const ScriptAsset* Scene::findScript(AssetId id) const {
    for (const ScriptAsset& sc : scripts) if (sc.id == id) return &sc;
    return nullptr;
}
AnimationClip* Scene::findClip(const std::string& name) {
    for (AnimationClip& c : animations) if (c.name == name) return &c;
    return nullptr;
}
const AnimationClip* Scene::findClip(const std::string& name) const {
    for (const AnimationClip& c : animations) if (c.name == name) return &c;
    return nullptr;
}
Material Scene::effectiveMaterial(const Entity& e) const {
    if (e.material != 0)
        if (const Material* m = findMaterial(e.material)) return *m;
    Material m;
    m.color = e.color; m.metallic = e.metallic; m.roughness = e.roughness;
    m.emissive = e.emissive; m.transparency = e.transparency;
    return m;
}

bool Scene::isDescendant(EntityId id, EntityId ancestor) const {
    while (id != kNoEntity) {
        if (id == ancestor) return true;
        const Entity* e = get(id);
        if (!e) return false;
        id = e->parent;
    }
    return false;
}

bool Scene::reparent(EntityId child, EntityId newParent) {
    Entity* c = get(child);
    Entity* p = get(newParent);
    if (!c || !p || child == m_root || child == newParent) return false;
    if (isDescendant(newParent, child)) return false;       // would create a cycle
    if (c->parent == newParent) return false;

    const glm::vec3 worldPos = glm::vec3(worldMatrix(child)[3]);

    if (Entity* old = get(c->parent)) {
        old->children.erase(std::remove(old->children.begin(), old->children.end(), child), old->children.end());
    }
    c->parent = newParent;
    p->children.push_back(child);
    c->position = glm::vec3(glm::inverse(worldMatrix(newParent)) * glm::vec4(worldPos, 1.f));
    return true;
}

void Scene::destroy(EntityId id) {
    if (id == m_root || !get(id)) return;
    if (Entity* e = get(id)) {
        if (Entity* p = get(e->parent))
            p->children.erase(std::remove(p->children.begin(), p->children.end(), id), p->children.end());
    }
    std::vector<EntityId> stack{id};
    while (!stack.empty()) {
        EntityId cur = stack.back();
        stack.pop_back();
        if (Entity* e = get(cur)) {
            for (EntityId c : e->children) stack.push_back(c);
            m_entities.erase(cur);
        }
    }
}

EntityId Scene::cloneRecursive(EntityId src, EntityId newParent) {
    const Entity original = *get(src);
    Entity copy = original;
    copy.id = m_next++;
    copy.parent = newParent;
    copy.children.clear();
    m_entities[copy.id] = copy;
    if (Entity* p = get(newParent)) p->children.push_back(copy.id);
    for (EntityId child : original.children) cloneRecursive(child, copy.id);
    return copy.id;
}

EntityId Scene::duplicate(EntityId id) {
    const Entity* e = get(id);
    if (!e || id == m_root) return kNoEntity;
    EntityId n = cloneRecursive(id, e->parent);
    get(n)->position.x += 1.f;   // nudge so the copy is visible
    return n;
}

} // namespace engine
