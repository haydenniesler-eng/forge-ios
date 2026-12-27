#include "engine/Animation.h"

#include <algorithm>
#include <cmath>

namespace engine {

namespace {
bool sample(const Track& tr, float t, Keyframe& out) {
    if (tr.keys.empty()) return false;
    if (t <= tr.keys.front().time) { out = tr.keys.front(); return true; }
    if (t >= tr.keys.back().time)  { out = tr.keys.back();  return true; }
    for (size_t i = 0; i + 1 < tr.keys.size(); ++i) {
        const Keyframe& a = tr.keys[i];
        const Keyframe& b = tr.keys[i + 1];
        if (t >= a.time && t <= b.time) {
            float f = (t - a.time) / std::max(b.time - a.time, 1e-6f);
            f = f * f * (3.f - 2.f * f);
            out.time = t;
            out.position = glm::mix(a.position, b.position, f);
            out.rotation = glm::mix(a.rotation, b.rotation, f);
            out.scale    = glm::mix(a.scale, b.scale, f);
            return true;
        }
    }
    return false;
}
} // namespace

void applyClip(Scene& scene, EntityId root, const AnimationClip& clip, float time) {
    if (clip.duration > 0.f) {
        if (clip.loop) time = std::fmod(time, clip.duration);
        time = std::clamp(time, 0.f, clip.duration);
    }
    for (const Track& tr : clip.tracks) {
        const EntityId id = tr.bone == "@root" ? root : scene.findByName(root, tr.bone);
        Entity* e = scene.get(id);
        if (!e) continue;
        Keyframe k;
        if (!sample(tr, time, k)) continue;
        if (tr.pos) e->position = k.position;
        if (tr.rot) e->rotation = k.rotation;
        if (tr.scl) e->scale = k.scale;
    }
}

void resetPose(Scene& scene, EntityId root) {
    std::vector<EntityId> stack{root};
    while (!stack.empty()) {
        EntityId id = stack.back();
        stack.pop_back();
        if (Entity* e = scene.get(id)) {
            e->position = e->restPos;
            e->rotation = e->restRot;
            for (EntityId c : e->children) stack.push_back(c);
        }
    }
}

Track* findTrack(AnimationClip& clip, const std::string& bone) {
    for (Track& t : clip.tracks) if (t.bone == bone) return &t;
    return nullptr;
}

void recordKey(AnimationClip& clip, const std::string& bone, const Entity& e, float time) {
    Track* tr = findTrack(clip, bone);
    if (!tr) {
        clip.tracks.push_back(Track{});
        tr = &clip.tracks.back();
        tr->bone = bone;
        tr->pos = tr->rot = tr->scl = true;
    }
    Keyframe k;
    k.time = time;
    k.position = e.position; k.rotation = e.rotation; k.scale = e.scale;
    for (Keyframe& existing : tr->keys)
        if (std::abs(existing.time - time) < 0.01f) { existing = k; existing.time = time; return; }
    tr->keys.push_back(k);
    std::sort(tr->keys.begin(), tr->keys.end(), [](const Keyframe& a, const Keyframe& b) { return a.time < b.time; });
}

void removeKey(AnimationClip& clip, const std::string& bone, int index) {
    Track* tr = findTrack(clip, bone);
    if (!tr || index < 0 || index >= (int)tr->keys.size()) return;
    tr->keys.erase(tr->keys.begin() + index);
}

void ensureDefaultAnimations(Scene& scene) {
    const float pi2 = 6.28318531f;
    const char* bones[6] = {"Head", "Torso", "Left Arm", "Right Arm", "Left Leg", "Right Leg"};

    auto make = [&](const char* name, float duration, bool loop, int steps, auto pose) {
        if (scene.findClip(name)) return;
        AnimationClip c;
        c.name = name; c.duration = duration; c.loop = loop;
        for (const char* b : bones) {
            Track tr;
            tr.bone = b; tr.rot = true;
            for (int i = 0; i <= steps; ++i) {
                Keyframe k;
                k.time = duration * (float)i / (float)steps;
                const float ph = pi2 * (float)i / (float)steps;
                k.rotation = pose(std::string(b), ph, (float)i / (float)steps);
                tr.keys.push_back(k);
            }
            c.tracks.push_back(tr);
        }
        scene.animations.push_back(c);
    };

    // Default Roblox R6 Idle
    make("Idle", 3.6f, true, 16, [&](const std::string& b, float ph, float) {
        const float s = std::sin(ph);
        if (b == "Left Arm")  return glm::vec3(2.f * s, 0.f, 0.f);
        if (b == "Right Arm") return glm::vec3(-2.f * s, 0.f, 0.f);
        if (b == "Head")      return glm::vec3(0.f, 4.f * std::sin(ph * 0.5f), 0.f);
        return glm::vec3(0.f);
    });

    // Default Roblox R6 Walk (pure X-axis opposite limb swing, rigid torso, straight legs)
    make("Walk", 0.62f, true, 16, [&](const std::string& b, float ph, float) {
        const float s = std::sin(ph);
        if (b == "Right Leg") return glm::vec3(45.f * s, 0.f, 0.f);
        if (b == "Left Leg")  return glm::vec3(-45.f * s, 0.f, 0.f);
        if (b == "Right Arm") return glm::vec3(-45.f * s, 0.f, 0.f);
        if (b == "Left Arm")  return glm::vec3(45.f * s, 0.f, 0.f);
        return glm::vec3(0.f);
    });

    // Default Roblox R6 Run
    make("Run", 0.46f, true, 16, [&](const std::string& b, float ph, float) {
        const float s = std::sin(ph);
        if (b == "Right Leg") return glm::vec3(62.f * s, 0.f, 0.f);
        if (b == "Left Leg")  return glm::vec3(-62.f * s, 0.f, 0.f);
        if (b == "Right Arm") return glm::vec3(-62.f * s, 0.f, 0.f);
        if (b == "Left Arm")  return glm::vec3(62.f * s, 0.f, 0.f);
        return glm::vec3(0.f);
    });

    // Default Roblox R6 Swim
    make("Swim", 0.90f, true, 20, [&](const std::string& b, float ph, float) {
        const float s = std::sin(ph), kick = std::sin(ph * 2.f);
        if (b == "Right Arm") return glm::vec3(125.f + 45.f * s, 0.f, 0.f);
        if (b == "Left Arm")  return glm::vec3(125.f + 45.f * s, 0.f, 0.f);
        if (b == "Right Leg") return glm::vec3(20.f * kick, 0.f, 0.f);
        if (b == "Left Leg")  return glm::vec3(-20.f * kick, 0.f, 0.f);
        if (b == "Head")      return glm::vec3(35.f, 0.f, 0.f);
        return glm::vec3(0.f);
    });

    // Default Roblox R6 Jump (both arms straight up overhead, straight legs)
    make("Jump", 0.12f, false, 6, [&](const std::string& b, float, float u) {
        const float ease = 1.f - (1.f - u) * (1.f - u);
        if (b == "Right Arm") return glm::vec3(180.f * ease, 0.f, 0.f);
        if (b == "Left Arm")  return glm::vec3(180.f * ease, 0.f, 0.f);
        return glm::vec3(0.f);
    });
}

} // namespace engine