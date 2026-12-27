#pragma once
#include <glm/glm.hpp>
#include "engine/Scene.h"

namespace engine {

// A splash or wake that disturbs the water surface. strength > 0 pushes the surface down (a crater that then ripples).
struct WaterImpulse {
    float x = 0.f, z = 0.f;     // world position
    float radius = 1.f;         // world units
    float strength = 0.f;       // height units
};

// First water object that covers the world position (x, z), or nullptr.
const Entity* waterAt(const Scene& scene, float x, float z);

// Height of that water's wave surface at (x, z). Matches the water shader's big waves.
float waterSurfaceY(const Scene& scene, const Entity& water, float x, float z, float time);

// Surface slope (dh/dx, dh/dz).
glm::vec2 waterSlope(const Scene& scene, const Entity& water, float x, float z, float time);

// 3D Gerstner wave orbital velocity at world point (x, y, z), decaying exponentially with depth below the surface.
glm::vec3 waterVelocity(const Scene& scene, const Entity& water, float x, float y, float z, float time);

} // namespace engine
