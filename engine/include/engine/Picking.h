#pragma once
#include "engine/Scene.h"

namespace engine {
// Returns the closest entity hit by the ray, or kNoEntity.
EntityId pickEntity(const Scene& scene, const glm::vec3& origin, const glm::vec3& dir);
}
