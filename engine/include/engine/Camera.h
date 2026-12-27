#pragma once
#include <cmath>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace engine {

struct Camera {
    glm::vec3 position{0.f, 9.f, 25.f};
    float yaw   = 0.f;      // degrees, 0 looks down -Z
    float pitch = -17.f;    // degrees
    float fov   = 60.f;
    float nearZ = 0.1f;
    float farZ  = 1000.f;

    glm::vec3 forward() const {
        const float y = glm::radians(yaw), p = glm::radians(pitch);
        return glm::normalize(glm::vec3(std::sin(y) * std::cos(p), std::sin(p), -std::cos(y) * std::cos(p)));
    }
    glm::vec3 right() const { return glm::normalize(glm::cross(forward(), glm::vec3(0, 1, 0))); }
    glm::mat4 view() const { return glm::lookAt(position, position + forward(), glm::vec3(0, 1, 0)); }
    glm::mat4 projection(float aspect) const { return glm::perspective(glm::radians(fov), aspect, nearZ, farZ); }
};

} // namespace engine
