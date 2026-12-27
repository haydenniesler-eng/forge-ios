#pragma once
#include <vector>
#include <glm/glm.hpp>
#include "engine/Scene.h"
#include "engine/Water.h"

namespace engine {

struct FluidParticle {
    glm::vec3 pos{0.f};
    glm::vec3 vel{0.f};
    glm::vec3 force{0.f};
    float     density = 1000.f;
    float     pressure = 0.f;
    float     speedFoam = 0.f; // 0 = clear blue water, 1 = aerated white foam/spray
};

struct FluidHitEvent {
    glm::vec3 pos{0.f};
    float     impactSpeed = 0.f;
    bool      hitWater = false;
};

// Real-time 3D Spatial-Hash SPH (Smoothed Particle Hydrodynamics) Fluid Solver.
// Implements Poly6 density, Spiky pressure gradient, Viscosity Laplacian,
// CFL-clamped substepping, and 3D collision against scene solids (boxes, spheres, pillars).
class FluidSolver {
public:
    FluidSolver();

    void clear();
    void spawnBlock(const glm::vec3& center, int nx, int ny, int nz, float spacing,
                    const glm::vec3& initialVel = glm::vec3(0.f));
    void emitStream(const glm::vec3& origin, const glm::vec3& dir, float speed,
                    int count, float spread = 0.35f);

    void step(const Scene& scene, float dt, float time, const Entity* water,
              std::vector<FluidHitEvent>* outHits = nullptr);

    const std::vector<FluidParticle>& particles() const { return m_particles; }
    bool active() const { return !m_particles.empty(); }

    // Solver tuning parameters
    float smoothingRadius = 0.55f;
    float restDensity     = 10.0f;
    float gasStiffness    = 14.0f;
    float viscosity       = 0.14f;
    float particleMass    = 1.0f;
    float particleRadius  = 0.18f;
    float gravity         = 9.81f;
    int   maxParticles    = 2200;

private:
    struct SolidCollider {
        glm::mat4 invWorld;
        glm::mat4 world;
        glm::vec3 halfExtents;
        glm::vec3 worldCenter;
        float     topY;
        bool      isSphere;
        float     sphereRadius;
    };

    void rebuildHash();
    void computeDensityAndPressure();
    void computeForces();
    void integrateAndCollide(float dt, const std::vector<SolidCollider>& solids,
                             const Scene& scene, const Entity* water, float time,
                             std::vector<FluidHitEvent>* outHits);

    int hashCell(int cx, int cy, int cz) const;

    static constexpr int kHashSize = 4096;
    std::vector<FluidParticle> m_particles;
    std::vector<int> m_head;
    std::vector<int> m_next;
    unsigned m_rng = 987654321u;
};

} // namespace engine
