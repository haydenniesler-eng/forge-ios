#pragma once
#include <functional>
#include <map>
#include <vector>
#include "engine/Scene.h"
#include "engine/Water.h"

namespace engine {

struct Aabb { glm::vec3 mn, mx; };
Aabb entityAabb(const Scene& scene, const Entity& e);   // world-space box of the drawn shape

class PhysicsWorld {
public:
    void reset() {
        m_velocity.clear();
        m_angVel.clear();
        m_wasSubmerged.clear();
        m_prevPlayerPosById.clear();
        m_hasPrevPlayer = false;
    }
    glm::vec3 velocity(EntityId id) const {
        auto it = m_velocity.find(id);
        return (it != m_velocity.end()) ? it->second : glm::vec3(0.f);
    }
    void setVelocity(EntityId id, const glm::vec3& v) { m_velocity[id] = v; }
    void step(Scene& scene, float dt, float time, std::vector<WaterImpulse>* impulses = nullptr,
              const std::function<bool(float x, float z, float& outSurfY, float& outDepth)>& liveWater = nullptr);
private:
    std::map<EntityId, glm::vec3> m_velocity;
    std::map<EntityId, glm::vec3> m_angVel;
    std::map<EntityId, float> m_wasSubmerged;
    std::map<EntityId, glm::vec3> m_prevPlayerPosById;
    glm::vec3 m_prevPlayerPos{0.f};
    bool m_hasPrevPlayer = false;
};

} // namespace engine