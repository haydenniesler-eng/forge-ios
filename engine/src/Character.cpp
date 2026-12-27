#include "engine/Character.h"
#include "engine/Animation.h"
#include "engine/Physics.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace engine {

namespace {
void style(Entity* e, glm::vec3 color, float rough = 0.6f) {
    e->color = color; e->roughness = rough; e->metallic = 0.f;
    e->collidable = false; e->anchored = true;
}
}

EntityId createPlayer(Scene& scene, const glm::vec3& position, EntityId parent) {
    ensureDefaultAnimations(scene);

    EntityId root = scene.create("Player", Shape::None, parent);
    Entity* r = scene.get(root);
    r->player = true;
    r->position = position;
    const glm::vec3 skin = r->skinColor, shirt = r->shirtColor, pants = r->pantsColor;

    auto part = [&](const char* name, Shape shape, glm::vec3 pos, glm::vec3 scale, glm::vec3 offset, glm::vec3 color) {
        EntityId id = scene.create(name, shape, root);
        Entity* e = scene.get(id);
        e->position = pos; e->scale = scale; e->meshOffset = offset;
        e->restPos = pos; e->restRot = glm::vec3(0.f);
        style(e, color);
        return id;
    };

    part("Torso",     Shape::Cube,     {0.f, 0.f, 0.f},     {2.f, 2.f, 1.f},   {0.f, 0.f, 0.f},   shirt);
    EntityId head =
    part("Head",      Shape::Cylinder, {0.f, 1.f, 0.f},     {1.2f, 1.2f, 1.2f}, {0.f, 0.5f, 0.f}, skin);
    {
        Material face;
        face.name = "Player Face"; face.color = skin; face.color2 = {0.05f, 0.05f, 0.06f};
        face.pattern = 5; face.roughness = 0.55f;
        scene.get(head)->material = scene.addMaterial(face);
    }
    part("Right Arm", Shape::Cube,     {1.5f, 1.f, 0.f},    {1.f, 2.f, 1.f},   {0.f, -0.5f, 0.f}, skin);
    part("Left Arm",  Shape::Cube,     {-1.5f, 1.f, 0.f},   {1.f, 2.f, 1.f},   {0.f, -0.5f, 0.f}, skin);
    part("Right Leg", Shape::Cube,     {0.5f, -1.f, 0.f},   {1.f, 2.f, 1.f},   {0.f, -0.5f, 0.f}, pants);
    part("Left Leg",  Shape::Cube,     {-0.5f, -1.f, 0.f},  {1.f, 2.f, 1.f},   {0.f, -0.5f, 0.f}, pants);

    return root;
}

void applyPlayerColors(Scene& scene, EntityId player) {
    const Entity* r = scene.get(player);
    if (!r) return;
    const glm::vec3 skin = r->skinColor, shirt = r->shirtColor, pants = r->pantsColor;
    auto set = [&](const char* name, glm::vec3 c) {
        if (Entity* e = scene.get(scene.findByName(player, name))) { e->color = c; e->material = 0; }
    };
    if (Entity* h = scene.get(scene.findByName(player, "Head"))) {
        if (Material* m = scene.findMaterial(h->material)) m->color = skin; else h->color = skin;
    }
    set("Left Arm", skin); set("Right Arm", skin);
    set("Torso", shirt); set("Left Leg", pants); set("Right Leg", pants);
}

void stepCharacter(Scene& scene, EntityId id, CharacterState& st, const CharacterInput& in, float dt,
                   float time, std::vector<WaterImpulse>* impulses, const float* liveWaterSurfaceY) {
    Entity* p = scene.get(id);
    if (!p) return;
    if (!st.spawnSet) { st.spawn = p->position; st.spawnSet = true; }

    const float halfW = 0.9f, feetOff = 3.f, headOff = 2.f, gravity = 72.f;

    std::vector<Aabb> statics;
    scene.forEach([&](const Entity& e) {
        if (e.shape == Shape::None || e.shape == Shape::Water) return;
        if (e.collidable && e.id != id && e.parent != id) { Aabb b = entityAabb(scene, e); if (e.anchored || 0.001f >= e.pushability || (p->position.y - 2.6f) >= b.mx.y) statics.push_back(b); }
    });

    glm::vec3 pos = p->position;

    // Water detection with hysteresis so surface waves never cause swim/walk flicker
    float surface = -1e9f;
    const Entity* water = waterAt(scene, pos.x, pos.z);
    if (water) {
        if (water->waterSpill) {
            if (liveWaterSurfaceY) surface = *liveWaterSurfaceY;
            else water = nullptr; // never swim in mid-air above spilled water!
        } else {
            surface = waterSurfaceY(scene, *water, pos.x, pos.z, time);
        }
    }
    const float feet0 = pos.y - feetOff;
    const float subDepth = water ? (surface - feet0) : -10.f;
    const bool nearWater = water && subDepth > -0.5f;
    if (st.wasInWater) st.inWater = water && subDepth > 1.35f;
    else               st.inWater = water && subDepth > 2.15f;

    glm::vec2 mv = in.move;
    const float len = glm::length(mv);
    if (len > 1.f) mv /= len;
    const float targetSpeed = (in.run ? p->runSpeed : p->walkSpeed) * (st.inWater ? 0.72f : 1.f);

    // Snappy Roblox ground acceleration + responsive air/water steering
    glm::vec2 targetVelXZ = mv * targetSpeed;
    const float accel = st.inWater ? 45.f : (st.onGround ? 180.f : 95.f);
    glm::vec2 curXZ(st.velocity.x, st.velocity.z);
    glm::vec2 diffXZ = targetVelXZ - curXZ;
    const float diffLen = glm::length(diffXZ);
    if (diffLen > 1e-4f) {
        const float stepV = std::min(diffLen, accel * dt);
        curXZ += (diffXZ / diffLen) * stepV;
    }
    st.velocity.x = curXZ.x;
    st.velocity.z = curXZ.y;

    const float stepHeight = nearWater ? 4.2f : 0.8f;
    auto blocked = [&](const glm::vec3& c) {
        const float feet = c.y - feetOff, top = c.y + headOff;
        for (const Aabb& b : statics)
            if (c.x + halfW > b.mn.x && c.x - halfW < b.mx.x && c.z + halfW > b.mn.z && c.z - halfW < b.mx.z &&
                (top - 0.01f) > b.mn.y && (b.mx.y - stepHeight) > feet)
                return true;
        return false;
    };
    glm::vec3 tryPos = pos;
    tryPos.x += st.velocity.x * dt;
    if (!blocked(tryPos)) pos.x = tryPos.x; else st.velocity.x = 0.f;
    tryPos = pos;
    tryPos.z += st.velocity.z * dt;
    if (!blocked(tryPos)) pos.z = tryPos.z; else st.velocity.z = 0.f;

    // Vertical movement & Roblox 3D camera-pitch swimming
    float feet = pos.y - feetOff;
    float bestTop = -1e9f;
    bool ledge = false;
    for (const Aabb& b : statics)
        if (pos.x + halfW > b.mn.x && pos.x - halfW < b.mx.x && pos.z + halfW > b.mn.z && pos.z - halfW < b.mx.z) {
            if (b.mx.y <= feet + 0.8f + 1e-3f) bestTop = std::max(bestTop, b.mx.y);
            else if (nearWater && len > 0.05f && b.mx.y <= feet + stepHeight) ledge = true;
        }

    if (st.onGround) st.coyoteTime = 0.11f;
    else             st.coyoteTime = std::max(0.f, st.coyoteTime - dt);

    bool hoppedOut = false;
    if (st.inWater) {
        // Roblox 3D swim: moving forward while looking up/down swims along camera pitch!
        const float pitchSin = std::sin(glm::radians(in.pitch));
        float pitchSwim = (len > 0.05f) ? (pitchSin * targetSpeed * 0.85f) : 0.f;
        // Buoyancy gently floats you toward chest-at-surface (surface + 1.20f) when neutral
        float buoy = (surface + 1.20f - pos.y) * 4.5f;
        float desired = (len > 0.05f && std::abs(pitchSin) > 0.15f) ? pitchSwim : buoy;
        // Clamp at surface unless jumping out
        if (pos.y > surface + 1.25f && desired > 0.f) desired = buoy;

        if (in.dive) {
            desired = -13.f;
        } else if (in.jump) {
            if (pos.y >= surface + 0.70f) {
                st.velocity.y = std::sqrt(2.f * gravity * std::max(p->jumpHeight, 1.6f));
                st.inWater = false;
                hoppedOut = true;
            } else {
                desired = 12.f;
            }
        }
        if (!hoppedOut) {
            st.velocity.y += (desired - st.velocity.y) * std::min(1.f, 8.f * dt);
            // Gently carry the swimmer with real 3D Gerstner wave orbital currents
            const glm::vec3 wv = waterVelocity(scene, *water, pos.x, pos.y, pos.z, time);
            pos.x += wv.x * 0.28f * dt;
            pos.z += wv.z * 0.28f * dt;
            if (len <= 0.05f && !in.dive && !in.jump) st.velocity.y += wv.y * 0.35f * dt;
        }
    } else {
        st.velocity.y -= gravity * dt;
        if (in.jump && (st.onGround || st.coyoteTime > 0.f)) {
            st.velocity.y = std::sqrt(2.f * gravity * std::max(p->jumpHeight, 0.1f));
            st.onGround = false;
            st.coyoteTime = 0.f;
        }
    }
    if (ledge) {
        st.velocity.y = std::max(st.velocity.y, 17.f);
        st.inWater = false;
    }

    float newFeet = feet + st.velocity.y * dt;
    st.onGround = false;
    if (st.velocity.y <= 0.f && newFeet <= bestTop + 1e-3f && bestTop > -1e8f) {
        newFeet = bestTop;
        st.velocity.y = 0.f;
        st.onGround = true;
    } else if (st.velocity.y > 0.f) {
        const float newTop = newFeet + feetOff + headOff;
        for (const Aabb& b : statics)
            if (pos.x + halfW > b.mn.x && pos.x - halfW < b.mx.x && pos.z + halfW > b.mn.z && pos.z - halfW < b.mx.z &&
                b.mn.y >= pos.y + headOff - 0.01f && b.mn.y < newTop) {
                newFeet = b.mn.y - headOff - feetOff;
                st.velocity.y = 0.f;
            }
    }
    pos.y = newFeet + feetOff;

    if (pos.y < -80.f) { pos = st.spawn; st.velocity = glm::vec3(0.f); }

    // Water splashes & realistic dual trailing V-wakes (only when near the surface, not deep underwater)
    if (impulses && impulses->size() < 16 && water) {
        const float headDepth = surface - (pos.y + headOff);
        const float surfFactor = std::clamp(1.f - headDepth / 1.1f, 0.f, 1.f);
        const float planar = glm::length(glm::vec2(st.velocity.x, st.velocity.z));
        if (!st.wasInWater && st.inWater && st.velocity.y < -2.5f && surfFactor > 0.1f) {
            const float impact = std::clamp(-st.velocity.y / 10.f, 0.4f, 2.4f) * surfFactor;
            impulses->push_back({pos.x, pos.z, 2.8f, 0.48f * impact});
            if (impulses->size() < 16 && impact > 0.7f)
                impulses->push_back({pos.x, pos.z, 4.0f, -0.14f * impact});
        } else if (st.inWater && surfFactor > 0.05f && (planar > 0.5f || std::abs(st.velocity.y) > 0.8f)) {
            if (planar > 1.8f) {
                const glm::vec2 dir = glm::vec2(st.velocity.x, st.velocity.z) / planar;
                const glm::vec2 side(-dir.y, dir.x);
                const float str = std::clamp(0.022f * planar, 0.012f, 0.14f) * surfFactor;
                // Bow-wave crest pushed up ahead of the swimmer
                impulses->push_back({pos.x + dir.x * 0.85f, pos.z + dir.y * 0.85f, 1.3f, -str * 0.7f});
                if (impulses->size() < 16)
                    impulses->push_back({pos.x - dir.x * 1.1f + side.x * 0.8f,
                                         pos.z - dir.y * 1.1f + side.y * 0.8f, 1.5f, str});
                if (impulses->size() < 16)
                    impulses->push_back({pos.x - dir.x * 1.1f - side.x * 0.8f,
                                         pos.z - dir.y * 1.1f - side.y * 0.8f, 1.5f, str});
            } else {
                impulses->push_back({pos.x, pos.z, 1.7f, 0.020f * (planar + std::abs(st.velocity.y)) * surfFactor});
            }
        }
    }
    st.wasInWater = st.inWater;
    p->position = pos;

    // Character yaw facing
    if (in.lockFacing) {
        const float target = -in.facingYaw;
        const float diff = std::fmod(target - p->rotation.y + 540.f, 360.f) - 180.f;
        p->rotation.y += diff * std::min(1.f, 20.f * dt);
    } else if (len > 0.05f) {
        const float target = glm::degrees(std::atan2(-mv.x, -mv.y));
        const float diff = std::fmod(target - p->rotation.y + 540.f, 360.f) - 180.f;
        p->rotation.y += diff * std::min(1.f, 15.f * dt);
    }

    // Dynamic swim pitch based on 3D swim velocity
    float targetPitch = 0.f;
    if (st.inWater) {
        if (in.dive) targetPitch = -78.f;
        else if (len > 0.05f) targetPitch = std::clamp(-55.f + st.velocity.y * 2.2f, -82.f, -20.f);
        else if (in.jump) targetPitch = -30.f;
        else targetPitch = -10.f;
    }
    p->rotation.x += (targetPitch - p->rotation.x) * std::min(1.f, 9.f * dt);

    // Animation state machine with smooth crossfade blending
    const float planarSpd = glm::length(glm::vec2(st.velocity.x, st.velocity.z));
    const bool moving = planarSpd > 0.8f;
    const std::string& want =
        st.inWater ? p->animSwim :
        !st.onGround ? p->animJump :
        moving ? (in.run ? p->animRun : p->animWalk) : p->animIdle;
    if (want != st.clip) {
        st.prevClip = st.clip;
        st.prevAnimTime = st.animTime;
        st.clip = want;
        st.animTime = 0.f;
        st.blendAlpha = st.prevClip.empty() ? 1.f : 0.f;
    }
    float rate = 1.f;
    if (st.inWater) rate = (moving || in.jump || in.dive) ? 1.15f : 0.45f;
    else if (moving && (st.clip == p->animWalk || st.clip == p->animRun))
        rate = std::clamp(planarSpd / std::max(p->walkSpeed, 1.f), 0.45f, 2.2f);
    st.animTime += dt * rate;
    st.prevAnimTime += dt;
    st.blendAlpha = std::min(1.f, st.blendAlpha + dt / 0.06f);

    if (const AnimationClip* c = scene.findClip(st.clip)) {
        if (st.blendAlpha < 0.99f && !st.prevClip.empty()) {
            if (const AnimationClip* prevC = scene.findClip(st.prevClip)) {
                const char* bones[6] = {"Head", "Torso", "Left Arm", "Right Arm", "Left Leg", "Right Leg"};
                glm::vec3 prevRot[6];
                applyClip(scene, id, *prevC, st.prevAnimTime);
                for (int b = 0; 6 > b; ++b) {
                    if (Entity* be = scene.get(scene.findByName(id, bones[b]))) prevRot[b] = be->rotation;
                }
                applyClip(scene, id, *c, st.animTime);
                for (int b = 0; 6 > b; ++b) {
                    if (Entity* be = scene.get(scene.findByName(id, bones[b]))) {
                        be->rotation = glm::mix(prevRot[b], be->rotation, st.blendAlpha);
                    }
                }
                return;
            }
        }
        applyClip(scene, id, *c, st.animTime);
    }
}

} // namespace engine