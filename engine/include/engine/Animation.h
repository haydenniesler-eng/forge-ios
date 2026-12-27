#pragma once
#include "engine/Scene.h"

namespace engine {

// Pose every object animated by 'clip' at 'time' (seconds). Bones are found by name under 'root'.
void applyClip(Scene& scene, EntityId root, const AnimationClip& clip, float time);

// Put every descendant of 'root' (and the root) back to its stored rest pose.
void resetPose(Scene& scene, EntityId root);

// Adds Idle, Walk, Run and Jump clips for the R6 rig if they don't exist yet.
void ensureDefaultAnimations(Scene& scene);

// Find a bone's track (nullptr if none)
Track* findTrack(AnimationClip& clip, const std::string& bone);
// Record the entity's current transform as a keyframe at 'time' (creating the track if needed).
void recordKey(AnimationClip& clip, const std::string& bone, const Entity& e, float time);
// Remove a key by index.
void removeKey(AnimationClip& clip, const std::string& bone, int index);

} // namespace engine
