#include "engine/Water.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

namespace engine {

const Entity* waterAt(const Scene& scene, float x, float z) {
    const Entity* found = nullptr;
    scene.forEach([&](const Entity& e) {
        if (found || e.shape != Shape::Water) return;
        const glm::mat4 inv = glm::inverse(scene.worldMatrix(e.id));
        const glm::vec3 p = glm::vec3(inv * glm::vec4(x, 0.f, z, 1.f));
        if (std::abs(p.x) <= 0.5f && std::abs(p.z) <= 0.5f) found = &e;
    });
    return found;
}

namespace {
// 12-wave FFT-inspired directional ocean spectrum: (dir.x, dir.y, steepness, wavelength)
// Combines long rolling swells, angled cross-swells, choppy wind waves, and short ripples
// so the ocean looks organic and non-repetitive (exact match to kWaterVS & kMeshFS).
const glm::vec4 kOceanWaves[12] = {
    { 0.96f,  0.28f, 0.14f, 64.0f},
    { 0.72f, -0.69f, 0.11f, 43.0f},
    {-0.48f,  0.88f, 0.10f, 31.0f},
    { 0.85f,  0.52f, 0.09f, 22.0f},
    {-0.82f, -0.57f, 0.08f, 16.0f},
    { 0.34f, -0.94f, 0.07f, 12.0f},
    { 0.99f, -0.14f, 0.06f,  8.8f},
    {-0.24f,  0.97f, 0.05f,  6.5f},
    { 0.61f,  0.79f, 0.045f, 4.9f},
    {-0.91f,  0.41f, 0.04f,  3.7f},
    { 0.19f, -0.98f, 0.035f, 2.8f},
    {-0.68f, -0.73f, 0.03f,  2.1f},
};
} // namespace

float waterSurfaceY(const Scene& scene, const Entity& water, float x, float z, float time) {
    const glm::mat4 m = scene.worldMatrix(water.id);
    const float spacing = std::max(std::abs(m[0][0]), std::abs(m[2][2])) / 256.f;
    const float t = time * water.waveSpeed;
    float y = m[3][1];
    for (const glm::vec4& w : kOceanWaves) {
        const glm::vec2 d = glm::normalize(glm::vec2(w.x, w.y));
        const float lod = glm::smoothstep(spacing * 2.0f, spacing * 5.0f, w.w);
        const float q = w.z * water.waveHeight * lod;
        const float k = 6.28318f / w.w;
        const float c = std::sqrt(9.81f / k);
        const float f = k * (d.x * x + d.y * z - c * t);
        y += (q / k) * std::sin(f);
    }
    return y;
}

glm::vec2 waterSlope(const Scene& scene, const Entity& water, float x, float z, float time) {
    const float e = 0.30f;
    const float dx = waterSurfaceY(scene, water, x + e, z, time) - waterSurfaceY(scene, water, x - e, z, time);
    const float dz = waterSurfaceY(scene, water, x, z + e, time) - waterSurfaceY(scene, water, x, z - e, time);
    return glm::vec2(dx, dz) / (2.f * e);
}

glm::vec3 waterVelocity(const Scene& scene, const Entity& water, float x, float y, float z, float time) {
    const glm::mat4 m = scene.worldMatrix(water.id);
    const float spacing = std::max(std::abs(m[0][0]), std::abs(m[2][2])) / 256.f;
    const float t = time * water.waveSpeed;
    const float surfY = waterSurfaceY(scene, water, x, z, time);
    const float depth = std::max(surfY - y, 0.f);
    glm::vec3 vel(0.f);
    for (const glm::vec4& w : kOceanWaves) {
        const glm::vec2 d = glm::normalize(glm::vec2(w.x, w.y));
        const float lod = glm::smoothstep(spacing * 2.0f, spacing * 5.0f, w.w);
        const float q = w.z * water.waveHeight * lod;
        const float k = 6.28318f / w.w;
        const float c = std::sqrt(9.81f / k);
        const float omega = k * c;
        const float f = k * (d.x * x + d.y * z - c * t);
        // Gerstner orbital particle velocity decays exponentially with depth: e^(-k * depth)
        const float amp = (q / k) * omega * std::exp(-k * depth) * water.waveSpeed;
        const float horiz = amp * std::sin(f) * water.waterChop;
        vel.x += d.x * horiz;
        vel.z += d.y * horiz;
        vel.y += -amp * std::cos(f);
    }
    return vel;
}

} // namespace engine
