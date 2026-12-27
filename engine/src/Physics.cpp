#include "engine/Physics.h"
#include <algorithm>
#include <cmath>
#include <vector>
#include <glm/gtc/matrix_transform.hpp>

namespace engine {

namespace {

constexpr float kGravity       = 9.81f;
constexpr float kMaxSpeed      = 45.f;
constexpr float kMaxAngSpeed   = 360.f; // degrees per second
constexpr int   kSubsteps      = 2;
constexpr int   kSolverIters   = 4;
constexpr float kSlop          = 0.004f;
constexpr float kPosCorrection = 0.72f;

struct Body {
    Entity*   e = nullptr;
    glm::vec3 pos{0.f};
    glm::vec3 half{0.5f};
    float     radius = 0.5f;
    float     mass = 1.f;
    float     invMass = 1.f;
    float     restitution = 0.2f;
    float     friction = 0.6f;
    bool      isSphere = false;
    bool      isRound = false; // sphere or cylinder
};

inline bool isFiniteVec(const glm::vec3& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

inline void clampVel(glm::vec3& v, float maxLen) {
    if (!isFiniteVec(v)) { v = glm::vec3(0.f); return; }
    const float l = glm::length(v);
    if (l > maxLen) v *= (maxLen / l);
}

inline bool sphereVsAabb(const glm::vec3& c, float r, const Aabb& b,
                         glm::vec3& outNormal, float& outPen) {
    const glm::vec3 closest = glm::clamp(c, b.mn, b.mx);
    const glm::vec3 diff = c - closest;
    const float d2 = glm::dot(diff, diff);
    if (d2 >= r * r) return false;
    if (d2 > 1e-8f) {
        const float d = std::sqrt(d2);
        outNormal = diff / d;
        outPen = r - d;
        return true;
    }
    // Sphere center is inside the box: push out along the shallowest face.
    const float dxMin = c.x - b.mn.x, dxMax = b.mx.x - c.x;
    const float dyMin = c.y - b.mn.y, dyMax = b.mx.y - c.y;
    const float dzMin = c.z - b.mn.z, dzMax = b.mx.z - c.z;
    const float m = std::min({dxMin, dxMax, dyMin, dyMax, dzMin, dzMax});
    if (m == dyMax)      { outNormal = { 0,  1,  0}; outPen = dyMax + r; }
    else if (m == dyMin) { outNormal = { 0, -1,  0}; outPen = dyMin + r; }
    else if (m == dxMax) { outNormal = { 1,  0,  0}; outPen = dxMax + r; }
    else if (m == dxMin) { outNormal = {-1,  0,  0}; outPen = dxMin + r; }
    else if (m == dzMax) { outNormal = { 0,  0,  1}; outPen = dzMax + r; }
    else                 { outNormal = { 0,  0, -1}; outPen = dzMin + r; }
    return true;
}

inline bool aabbVsAabb(const Aabb& a, const Aabb& b,
                       glm::vec3& outNormal, float& outPen) {
    const float ox = std::min(a.mx.x, b.mx.x) - std::max(a.mn.x, b.mn.x);
    const float oy = std::min(a.mx.y, b.mx.y) - std::max(a.mn.y, b.mn.y);
    const float oz = std::min(a.mx.z, b.mx.z) - std::max(a.mn.z, b.mn.z);
    if (ox <= 0.f || oy <= 0.f || oz <= 0.f) return false;
    const glm::vec3 ca = 0.5f * (a.mn + a.mx);
    const glm::vec3 cb = 0.5f * (b.mn + b.mx);
    if (oy <= ox && oy <= oz) {
        outNormal = {0.f, (ca.y >= cb.y) ? 1.f : -1.f, 0.f};
        outPen = oy;
    } else if (ox <= oz) {
        outNormal = {(ca.x >= cb.x) ? 1.f : -1.f, 0.f, 0.f};
        outPen = ox;
    } else {
        outNormal = {0.f, 0.f, (ca.z >= cb.z) ? 1.f : -1.f};
        outPen = oz;
    }
    return true;
}

inline void applyGroundFriction(glm::vec3& v, glm::vec3& av, const glm::vec3& n,
                                float dt, bool isSphere, float radius, float mu) {
    const glm::vec3 vt = v - glm::dot(v, n) * n;
    const float speed = glm::length(vt);
    if (speed <= 1e-4f) return;
    const float drop = std::min(speed, mu * (isSphere ? 2.2f : 8.5f) * dt);
    const glm::vec3 newVt = vt * ((speed - drop) / speed);
    v += (newVt - vt);
    if (isSphere && n.y > 0.6f) {
        const float r = std::max(radius, 0.15f);
        av.x = glm::degrees(newVt.z / r);
        av.z = -glm::degrees(newVt.x / r);
    }
}

} // namespace

Aabb entityAabb(const Scene& scene, const Entity& e) {
    const glm::mat4 w = scene.meshMatrix(e.id);
    const glm::vec3 h = scene.localHalfExtents(e);
    Aabb b{glm::vec3(1e30f), glm::vec3(-1e30f)};
    for (int i = 0; i < 8; ++i) {
        const glm::vec3 c((i & 1) ? h.x : -h.x, (i & 2) ? h.y : -h.y, (i & 4) ? h.z : -h.z);
        const glm::vec3 p = glm::vec3(w * glm::vec4(c, 1.f));
        b.mn = glm::min(b.mn, p);
        b.mx = glm::max(b.mx, p);
    }
    return b;
}

void PhysicsWorld::step(Scene& scene, float dt, float time, std::vector<WaterImpulse>* impulses,
                        const std::function<bool(float x, float z, float& outSurfY, float& outDepth)>& liveWater) {
    const float frameDt = std::clamp(dt, 0.f, 0.033f);
    if (frameDt <= 1e-6f) return;

    const EntityId root = scene.root();

    // Gather static colliders and locate all players (local host + remote multiplayer clients).
    std::vector<Aabb> statics;
    std::vector<Body> bodies;
    std::vector<Entity*> playerEnts;
    scene.forEach([&](Entity& e) {
        if (e.player || e.remotePlayer) { playerEnts.push_back(&e); return; }
        if (e.shape == Shape::None || e.shape == Shape::Water) return;
        if (e.parent != root) return;
        if (e.anchored) {
            if (e.collidable) statics.push_back(entityAabb(scene, e));
            return;
        }
        Body b;
        b.e = &e;
        const Aabb ab = entityAabb(scene, e);
        b.pos = 0.5f * (ab.mn + ab.mx);
        b.half = glm::max(0.5f * (ab.mx - ab.mn), glm::vec3(0.04f));
        b.radius = std::max({b.half.x, b.half.y, b.half.z});
        b.isSphere = (e.shape == Shape::Sphere);
        b.isRound = (e.shape == Shape::Sphere || e.shape == Shape::Cylinder);
        if (b.isSphere) b.radius = std::max(0.05f, 0.5f * std::max({e.scale.x, e.scale.y, e.scale.z}));
        b.mass = std::max(e.mass, 0.05f);
        b.invMass = 1.f / b.mass;
        b.restitution = b.isSphere
            ? std::clamp(0.45f + (1.f - e.roughness) * 0.35f, 0.35f, 0.80f) // lively bouncy balls
            : std::clamp((1.f - e.roughness) * 0.38f, 0.0f, 0.38f);
        b.friction = b.isSphere
            ? std::clamp(0.18f + e.roughness * 0.28f, 0.15f, 0.45f)
            : std::clamp(0.28f + e.roughness * 0.62f, 0.25f, 0.90f);
        bodies.push_back(b);
    });

    // Track every player's velocity cleanly from position delta.
    std::vector<glm::vec3> playerVels(playerEnts.size(), glm::vec3(0.f));
    for (size_t pi = 0; pi < playerEnts.size(); ++pi) {
        Entity* pe = playerEnts[pi];
        auto it = m_prevPlayerPosById.find(pe->id);
        if (it != m_prevPlayerPosById.end()) {
            glm::vec3 pv = (pe->position - it->second) / frameDt;
            clampVel(pv, 35.f);
            playerVels[pi] = pv;
        }
        m_prevPlayerPosById[pe->id] = pe->position;
    }

    const float subDt = frameDt / (float)kSubsteps;

    for (int sub = 0; sub < kSubsteps; ++sub) {
        // ---- 1. Integrate gravity, water buoyancy (untouched logic), drag & position
        for (Body& b : bodies) {
            Entity& e = *b.e;
            glm::vec3& v = m_velocity[e.id];
            glm::vec3& av = m_angVel[e.id];
            clampVel(v, kMaxSpeed);
            clampVel(av, kMaxAngSpeed);

            if (e.gravity) v.y = std::max(v.y - kGravity * subDt, -kMaxSpeed);

            // Air damping
            const float airLin = std::max(0.f, 1.f - 0.08f * subDt);
            v.x *= airLin;
            v.z *= airLin;

            // Critically-damped, rock-solid water buoyancy (impossible to fling balls or boxes!)
            float submerged = 0.f;
            const Entity* w = waterAt(scene, b.pos.x, b.pos.z);
            if (w) {
                float surfY = 0.f;
                bool hasWater = true;
                if (w->waterSpill) {
                    float dTmp = 0.f;
                    hasWater = (liveWater && liveWater(b.pos.x, b.pos.z, surfY, dTmp));
                } else {
                    surfY = waterSurfaceY(scene, *w, b.pos.x, b.pos.z, time);
                }
                if (hasWater) {
                    const float hObj = std::max(b.isSphere ? (b.radius * 2.f) : (b.half.y * 2.f), 0.1f);
                    const float bottomY = b.pos.y - hObj * 0.5f;
                    submerged = std::clamp((surfY - bottomY) / hObj, 0.f, 1.f);
                    if (submerged > 0.f) {
                        // Gentle Archimedes lift calibrated by mass (light floats high, heavy sinks)
                        const float floatScale = std::clamp(1.65f / (0.65f + 0.45f * b.mass), 0.25f, 1.75f);
                        const float buoyA = e.gravity ? (kGravity * floatScale * submerged) : 0.f;
                        v.y += buoyA * subDt;

                        // Exponentially stable water damping (NEVER overshoots or reverses velocity!)
                        const float dampY = std::exp(-3.8f * submerged * subDt);
                        const float dampXZ = std::exp(-2.4f * submerged * subDt);
                        const float dampAng = std::exp(-4.5f * submerged * subDt);
                        v.y *= dampY;
                        v.x *= dampXZ;
                        v.z *= dampXZ;
                        av *= dampAng;

                        // Subtle gentle wave drift (non-spilling oceans only)
                        if (!w->waterSpill) {
                            const glm::vec2 slope = waterSlope(scene, *w, b.pos.x, b.pos.z, time);
                            v.x += (-slope.x * 2.8f) * submerged * subDt;
                            v.z += (-slope.y * 2.8f) * submerged * subDt;
                            if (!b.isRound) {
                                const float tiltK = std::min(1.f, 3.5f * subDt) * submerged;
                                e.rotation.x += (-glm::degrees(std::atan(slope.y)) - e.rotation.x) * tiltK;
                                e.rotation.z += ( glm::degrees(std::atan(slope.x)) - e.rotation.z) * tiltK;
                            }
                        }
                    }
                }
            }

            // Emit water splashes & wakes once per frame (on substep 0)
            if (sub == 0 && impulses && impulses->size() < 16 && w) {
                float& prev = m_wasSubmerged[e.id];
                if (prev <= 0.02f && submerged > 0.02f && std::abs(v.y) > 1.2f) {
                    const float impact = std::clamp(std::abs(v.y) / 7.f, 0.35f, 2.8f);
                    impulses->push_back({b.pos.x, b.pos.z, b.radius * 1.35f, 0.11f * b.radius * impact});
                } else if (submerged > 0.04f) {
                    const float planar = glm::length(glm::vec2(v.x, v.z));
                    if (planar > 1.0f) {
                        const glm::vec2 dir = glm::vec2(v.x, v.z) / planar;
                        const float str = std::clamp(0.018f * planar * submerged * b.radius, 0.008f, 0.12f);
                        impulses->push_back({b.pos.x - dir.x * b.radius * 0.7f, b.pos.z - dir.y * b.radius * 0.7f, b.radius * 0.9f, str});
                    }
                }
                prev = submerged;
            }

            // Integrate linear position
            e.position += v * subDt;
            b.pos += v * subDt;

            // ---- 2. Static world collisions (exact sphere-vs-AABB and box-vs-AABB MTV)
            bool grounded = false;
            if (e.collidable) {
                for (const Aabb& s : statics) {
                    glm::vec3 n(0.f);
                    float pen = 0.f;
                    bool hit = false;
                    if (b.isSphere) {
                        hit = sphereVsAabb(b.pos, b.radius, s, n, pen);
                    } else {
                        const Aabb myBox{b.pos - b.half, b.pos + b.half};
                        hit = aabbVsAabb(myBox, s, n, pen);
                    }
                    if (!hit || pen <= 0.f) continue;

                    const float corr = std::max(pen - kSlop, 0.f);
                    e.position += n * corr;
                    b.pos += n * corr;

                    const float vn = glm::dot(v, n);
                    if (vn < 0.f) {
                        const float bounceThresh = b.isSphere ? 1.1f : 2.2f;
                        const float eRest = (-vn > bounceThresh) ? b.restitution : 0.f;
                        v -= (1.f + eRest) * vn * n;
                        // Wall/ledge rebound imparts realistic spin on spheres
                        if (b.isSphere && std::abs(n.y) < 0.5f) {
                            const glm::vec3 vt = v - glm::dot(v, n) * n;
                            av.y += glm::degrees((n.x * vt.z - n.z * vt.x) / std::max(b.radius, 0.15f)) * 0.35f;
                        }
                    }
                    if (n.y > 0.6f) {
                        grounded = true;
                        applyGroundFriction(v, av, n, subDt, b.isRound, b.radius, b.friction);
                    }
                }
            }

            // Angular settle / damping & single clean rotation integration
            if (grounded && submerged <= 0.05f) {
                if (!b.isRound) {
                    const float snapK = std::min(1.f, 10.f * subDt);
                    e.rotation.x += (0.f - e.rotation.x) * snapK;
                    e.rotation.z += (0.f - e.rotation.z) * snapK;
                    av *= std::max(0.f, 1.f - 9.f * subDt);
                } else {
                    av.y *= std::max(0.f, 1.f - 4.f * subDt);
                }
                if (glm::length(glm::vec2(v.x, v.z)) < 0.08f && std::abs(v.y) < 0.08f) {
                    v.x = 0.f; v.z = 0.f;
                    if (std::abs(v.y) < 0.05f) v.y = 0.f;
                    if (glm::length(av) < 2.f) av = glm::vec3(0.f);
                }
            } else {
                av *= std::max(0.f, 1.f - (submerged > 0.f ? 4.f : 1.2f) * subDt);
            }
            clampVel(v, kMaxSpeed);
            clampVel(av, kMaxAngSpeed);
            if (glm::length(av) > 0.05f) e.rotation += av * subDt;
            if (!b.isRound) {
                e.rotation.x = std::clamp(e.rotation.x, -85.f, 85.f);
                e.rotation.z = std::clamp(e.rotation.z, -85.f, 85.f);
            }
        }

        // ---- 3. Dynamic-to-dynamic collisions (multi-iteration solver)
        for (int iter = 0; iter < kSolverIters; ++iter) {
            for (size_t i = 0; i < bodies.size(); ++i) {
                Body& A = bodies[i];
                if (!A.e->collidable) continue;
                for (size_t j = i + 1; j < bodies.size(); ++j) {
                    Body& B = bodies[j];
                    if (!B.e->collidable) continue;

                    glm::vec3 n(0.f);
                    float pen = 0.f;
                    bool hit = false;
                    if (A.isSphere && B.isSphere) {
                        const glm::vec3 d = B.pos - A.pos;
                        const float d2 = glm::dot(d, d);
                        const float rSum = A.radius + B.radius;
                        if (d2 < rSum * rSum && d2 > 1e-6f) {
                            const float dist = std::sqrt(d2);
                            n = d / dist; // normal from A -> B
                            pen = rSum - dist;
                            hit = true;
                        }
                    } else if (A.isSphere && !B.isSphere) {
                        glm::vec3 nFromB(0.f);
                        hit = sphereVsAabb(A.pos, A.radius, {B.pos - B.half, B.pos + B.half}, nFromB, pen);
                        n = -nFromB; // A -> B
                    } else if (!A.isSphere && B.isSphere) {
                        hit = sphereVsAabb(B.pos, B.radius, {A.pos - A.half, A.pos + A.half}, n, pen);
                    } else {
                        glm::vec3 nToA(0.f);
                        hit = aabbVsAabb({A.pos - A.half, A.pos + A.half}, {B.pos - B.half, B.pos + B.half}, nToA, pen);
                        n = -nToA; // A -> B
                    }
                    if (!hit || pen <= 0.f) continue;

                    const float invSum = A.invMass + B.invMass;
                    if (invSum <= 1e-6f) continue;
                    const float corrMag = std::max(pen - kSlop, 0.f) * kPosCorrection / invSum;
                    A.e->position -= n * (corrMag * A.invMass);
                    B.e->position += n * (corrMag * B.invMass);
                    A.pos -= n * (corrMag * A.invMass);
                    B.pos += n * (corrMag * B.invMass);

                    glm::vec3& va = m_velocity[A.e->id];
                    glm::vec3& vb = m_velocity[B.e->id];
                    const float vn = glm::dot(vb - va, n);
                    if (vn < 0.f) {
                        const float eRest = (-vn > 1.5f) ? std::min(A.restitution, B.restitution) : 0.f;
                        const float jImp = -(1.f + eRest) * vn / invSum;
                        va -= n * (jImp * A.invMass);
                        vb += n * (jImp * B.invMass);
                    }
                }
            }
        }
    }

    // ---- 4. Weighted Player-to-Object interaction for host + all remote players
    for (size_t pi = 0; pi < playerEnts.size(); ++pi) {
        Entity* playerEnt = playerEnts[pi];
        const glm::vec3& playerVel = playerVels[pi];
        const bool canMovePlayer = playerEnt->player; // remote peers stay authoritative from network
        const float playerMass = std::max(playerEnt->mass, 1.f);
        const float invMp = 1.f / playerMass;
        const glm::vec3 pHalf(0.95f, 2.6f, 0.95f);
        const glm::vec3 pOff(0.f, -0.4f, 0.f);

        for (Body& B : bodies) {
            Entity& e = *B.e;
            if (!e.collidable) continue;
            const glm::vec3 pCenter = playerEnt->position + pOff;
            const Aabb pBox{pCenter - pHalf, pCenter + pHalf};
            const Aabb eBox{B.pos - B.half, B.pos + B.half};
            // Manual exact collision: sphere-vs-playerBox for balls, AABB-vs-AABB for boxes
            glm::vec3& ev = m_velocity[e.id];
            glm::vec3& eav = m_angVel[e.id];
            glm::vec3 pn(0.f);
            float pen = 0.f;
            bool isTop = false;
            if (B.isSphere) {
                glm::vec3 nToBall(0.f);
                if (!sphereVsAabb(B.pos, B.radius, pBox, nToBall, pen) || pen <= 0.f) continue;
                isTop = (pBox.mn.y >= B.pos.y + B.radius * 0.45f);
                if (isTop) {
                    if (canMovePlayer) {
                        playerEnt->position.y += pen;
                        playerEnt->position.x += ev.x * frameDt;
                        playerEnt->position.z += ev.z * frameDt;
                    }
                    continue;
                }
                const glm::vec3 horiz(nToBall.x, 0.f, nToBall.z);
                const float hLen = glm::length(horiz);
                if (hLen < 1e-4f) continue;
                pn = horiz / hLen;
            } else {
                const float ox = std::min(pBox.mx.x, eBox.mx.x) - std::max(pBox.mn.x, eBox.mn.x);
                const float oy = std::min(pBox.mx.y, eBox.mx.y) - std::max(pBox.mn.y, eBox.mn.y);
                const float oz = std::min(pBox.mx.z, eBox.mx.z) - std::max(pBox.mn.z, eBox.mn.z);
                if (ox <= 0.f || oy <= 0.f || oz <= 0.f) continue;
                if (pBox.mn.y >= eBox.mx.y - 0.65f) {
                    if (canMovePlayer) {
                        playerEnt->position.y += oy;
                        playerEnt->position.x += ev.x * frameDt;
                        playerEnt->position.z += ev.z * frameDt;
                    }
                    continue;
                }
                const glm::vec3 eCenter = B.pos;
                if (ox <= oz) {
                    pn.x = (eCenter.x >= pCenter.x) ? 1.f : -1.f;
                    pen = ox;
                } else {
                    pn.z = (eCenter.z >= pCenter.z) ? 1.f : -1.f;
                    pen = oz;
                }
            }
            if (e.pushability <= 0.001f) continue;

            const float effObjMass = std::max(B.mass / std::max(e.pushability, 0.05f), 0.1f);
            const float invMo = 1.f / effObjMass;
            const float invSum = invMp + invMo;
            const float objShare = canMovePlayer ? (invMo / invSum) : 1.f;
            const float plrShare = canMovePlayer ? (invMp / invSum) : 0.f;

            // Block object only if pinned against a static WALL facing the push direction (never the floor!)
            const Aabb testBox{eBox.mn + pn * (pen * objShare), eBox.mx + pn * (pen * objShare)};
            bool blocked = false;
            for (const Aabb& s : statics) {
                glm::vec3 sn; float sp;
                if (aabbVsAabb(testBox, s, sn, sp) && sp > 0.02f && std::abs(glm::dot(sn, pn)) > 0.6f) {
                    blocked = true;
                    break;
                }
            }
            if (blocked) {
                if (canMovePlayer) playerEnt->position -= pn * pen;
                continue;
            }

            e.position += pn * (pen * objShare);
            if (canMovePlayer) playerEnt->position -= pn * (pen * plrShare);
            const float vAlong = glm::dot(playerVel - ev, pn);
            if (vAlong > 0.f) {
                const float kickMult = B.isSphere ? 1.45f : 1.0f;
                const float jImp = (std::min(vAlong, 16.f) * kickMult) / invSum;
                ev += pn * (jImp * invMo);
                if (B.isSphere && vAlong > 4.f) ev.y += std::min(vAlong * 0.18f, 3.2f); // subtle pop when kicking a ball!
                if (B.isRound) {
                    const float r = std::max(B.radius, 0.15f);
                    eav.x = glm::degrees(ev.z / r);
                    eav.z = -glm::degrees(ev.x / r);
                }
            }
        }
    }
}

} // namespace engine
