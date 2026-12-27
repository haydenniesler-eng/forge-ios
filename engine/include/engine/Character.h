#pragma once
#include <string>
#include <glm/glm.hpp>
#include <vector>
#include "engine/Scene.h"
#include "engine/Water.h"

namespace engine {

// Builds an R6 character (Head, Torso, Left/Right Arm, Left/Right Leg + a face) under 'parent'.
// 'position' is where the torso center goes. Returns the character's root entity.
EntityId createPlayer(Scene& scene, const glm::vec3& position, EntityId parent = kNoEntity);

// Re-applies the skin / shirt / pants colors stored on the player root to its body parts.
void applyPlayerColors(Scene& scene, EntityId player);

struct CharacterInput {
    glm::vec2 move{0.f};      // world-space X/Z direction (already camera-relative), length <= 1
    bool jump = false;          // jump / swim up
    bool run = false;
    bool dive = false;          // swim down
    bool lockFacing = false;    // first person: always face the camera direction
    float facingYaw = 0.f;
    float pitch = 0.f;      // camera yaw in degrees (used when lockFacing)
};

struct CharacterState {
    glm::vec3 velocity{0.f};
    bool onGround = false;
    bool inWater = false;
    bool wasInWater = false;
    glm::vec3 spawn{0.f};
    bool spawnSet = false;
    float animTime = 0.f;
    float coyoteTime = 0.f;
    std::string prevClip;
    float prevAnimTime = 0.f;
    float blendAlpha = 1.f;
    std::string clip;
};

// Moves the character with gravity, jumping, simple box collision against anchored objects and water floating,
// then plays the matching animation.
void stepCharacter(Scene& scene, EntityId player, CharacterState& state, const CharacterInput& input, float dt,
                   float time = 0.f, std::vector<WaterImpulse>* impulses = nullptr,
                   const float* liveWaterSurfaceY = nullptr);

} // namespace engine
