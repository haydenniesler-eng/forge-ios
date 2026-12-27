#include "engine/Picking.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <glm/gtc/matrix_transform.hpp>

namespace engine {

static bool rayBox(const glm::vec3& o, const glm::vec3& d, const glm::vec3& half, float& tOut) {
    float tmin = 0.f, tmax = std::numeric_limits<float>::max();
    for (int i = 0; i < 3; ++i) {
        if (std::abs(d[i]) < 1e-8f) {
            if (o[i] < -half[i] || o[i] > half[i]) return false;
        } else {
            float t1 = (-half[i] - o[i]) / d[i], t2 = (half[i] - o[i]) / d[i];
            if (t1 > t2) std::swap(t1, t2);
            tmin = std::max(tmin, t1);
            tmax = std::min(tmax, t2);
            if (tmin > tmax) return false;
        }
    }
    tOut = tmin;
    return true;
}

static bool raySphere(const glm::vec3& o, const glm::vec3& d, float r, float& tOut) {
    const float a = glm::dot(d, d), b = 2.f * glm::dot(o, d), c = glm::dot(o, o) - r * r;
    const float disc = b * b - 4.f * a * c;
    if (disc < 0.f) return false;
    const float s = std::sqrt(disc);
    float t = (-b - s) / (2.f * a);
    if (t < 0.f) t = (-b + s) / (2.f * a);
    if (t < 0.f) return false;
    tOut = t;
    return true;
}

EntityId pickEntity(const Scene& scene, const glm::vec3& origin, const glm::vec3& dir) {
    EntityId best = kNoEntity;
    float bestT = std::numeric_limits<float>::max();

    scene.forEach([&](const Entity& e) {
        if (e.shape == Shape::None) return;
        const glm::mat4 inv = glm::inverse(scene.worldMatrix(e.id));
        const glm::vec3 o = glm::vec3(inv * glm::vec4(origin, 1.f));
        const glm::vec3 d = glm::vec3(inv * glm::vec4(dir, 0.f));
        float t = 0.f;
        bool hit = false;
        const glm::mat4 off = glm::inverse(glm::translate(glm::mat4(1.f), e.meshOffset));
        const glm::vec3 oo = glm::vec3(off * glm::vec4(o, 1.f));
        const glm::vec3 dd = glm::vec3(off * glm::vec4(d, 0.f));
        if (e.shape == Shape::Sphere) {
            hit = raySphere(oo, dd, 0.5f, t);
        } else {
            glm::vec3 he = scene.localHalfExtents(e);
            he.y = std::max(he.y, 0.05f);
            hit = rayBox(oo, dd, he, t);
        }
        if (hit && t < bestT) { bestT = t; best = e.id; }
    });
    return best;
}

} // namespace engine
