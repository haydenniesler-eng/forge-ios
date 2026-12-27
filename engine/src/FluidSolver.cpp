#include "engine/FluidSolver.h"
#include <algorithm>
#include <cmath>

namespace engine {

namespace {
constexpr float kPi = 3.14159265359f;
}

FluidSolver::FluidSolver() {
    m_head.resize(kHashSize, -1);
}

void FluidSolver::clear() {
    m_particles.clear();
}

void FluidSolver::spawnBlock(const glm::vec3& center, int nx, int ny, int nz, float spacing,
                             const glm::vec3& initialVel) {
    const glm::vec3 half((nx - 1) * spacing * 0.5f, (ny - 1) * spacing * 0.5f, (nz - 1) * spacing * 0.5f);
    for (int ix = 0; ix < nx; ++ix) {
        for (int iy = 0; iy < ny; ++iy) {
            for (int iz = 0; iz < nz; ++iz) {
                if ((int)m_particles.size() >= maxParticles) return;
                m_rng = m_rng * 1664525u + 1013904223u;
                const float jx = ((float)(m_rng & 0xFFu) / 255.f - 0.5f) * spacing * 0.14f;
                m_rng = m_rng * 1664525u + 1013904223u;
                const float jz = ((float)(m_rng & 0xFFu) / 255.f - 0.5f) * spacing * 0.14f;
                FluidParticle p;
                p.pos = center - half + glm::vec3(ix * spacing + jx, iy * spacing, iz * spacing + jz);
                p.vel = initialVel;
                p.density = restDensity;
                m_particles.push_back(p);
            }
        }
    }
}

void FluidSolver::emitStream(const glm::vec3& origin, const glm::vec3& dir, float speed,
                             int count, float spread) {
    const glm::vec3 d = glm::normalize(dir);
    glm::vec3 up = std::abs(d.y) < 0.9f ? glm::vec3(0.f, 1.f, 0.f) : glm::vec3(1.f, 0.f, 0.f);
    const glm::vec3 right = glm::normalize(glm::cross(d, up));
    const glm::vec3 ortho = glm::normalize(glm::cross(right, d));
    auto rnd = [&]() {
        m_rng = m_rng * 1664525u + 1013904223u;
        return (float)(m_rng & 0xFFFFu) / 65535.f * 2.f - 1.f;
    };
    for (int i = 0; i < count; ++i) {
        if ((int)m_particles.size() >= maxParticles) break;
        FluidParticle p;
        const float ox = rnd() * spread;
        const float oy = rnd() * spread;
        p.pos = origin + right * ox + ortho * oy;
        p.vel = d * speed + right * (rnd() * 0.6f) + ortho * (rnd() * 0.6f);
        p.density = restDensity;
        p.speedFoam = 0.25f;
        m_particles.push_back(p);
    }
}

int FluidSolver::hashCell(int cx, int cy, int cz) const {
    const unsigned h = (unsigned)(cx * 73856093) ^ (unsigned)(cy * 19349663) ^ (unsigned)(cz * 83492791);
    return (int)(h & (unsigned)(kHashSize - 1));
}

void FluidSolver::rebuildHash() {
    std::fill(m_head.begin(), m_head.end(), -1);
    m_next.resize(m_particles.size());
    const float invH = 1.f / std::max(smoothingRadius, 0.05f);
    for (int i = 0; i < (int)m_particles.size(); ++i) {
        const glm::vec3& p = m_particles[i].pos;
        const int bucket = hashCell((int)std::floor(p.x * invH),
                                    (int)std::floor(p.y * invH),
                                    (int)std::floor(p.z * invH));
        m_next[i] = m_head[bucket];
        m_head[bucket] = i;
    }
}

void FluidSolver::computeDensityAndPressure() {
    const float h = smoothingRadius;
    const float h2 = h * h;
    const float invH = 1.f / std::max(h, 0.05f);
    const float poly6 = 315.f / (64.f * kPi * std::pow(h, 9.f));

    for (int i = 0; i < (int)m_particles.size(); ++i) {
        FluidParticle& pi = m_particles[i];
        float rho = 0.f;
        const int bx = (int)std::floor(pi.pos.x * invH);
        const int by = (int)std::floor(pi.pos.y * invH);
        const int bz = (int)std::floor(pi.pos.z * invH);

        for (int dx = -1; dx <= 1; ++dx) {
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dz = -1; dz <= 1; ++dz) {
                    int j = m_head[hashCell(bx + dx, by + dy, bz + dz)];
                    while (j != -1) {
                        const glm::vec3 diff = m_particles[j].pos - pi.pos;
                        const float r2 = glm::dot(diff, diff);
                        if (r2 < h2) {
                            const float w = h2 - r2;
                            rho += particleMass * poly6 * w * w * w;
                        }
                        j = m_next[j];
                    }
                }
            }
        }
        pi.density = std::max(rho, restDensity * 0.25f);
        // Clamp negative pressure to prevent tensile clumping instability
        pi.pressure = std::max(0.f, gasStiffness * (pi.density - restDensity));
    }
}

void FluidSolver::computeForces() {
    const float h = smoothingRadius;
    const float h2 = h * h;
    const float invH = 1.f / std::max(h, 0.05f);
    const float spikyGrad = -45.f / (kPi * std::pow(h, 6.f));
    const float viscLap   =  45.f / (kPi * std::pow(h, 6.f));

    for (int i = 0; i < (int)m_particles.size(); ++i) {
        FluidParticle& pi = m_particles[i];
        glm::vec3 fPress(0.f);
        glm::vec3 fVisc(0.f);
        const int bx = (int)std::floor(pi.pos.x * invH);
        const int by = (int)std::floor(pi.pos.y * invH);
        const int bz = (int)std::floor(pi.pos.z * invH);

        for (int dx = -1; dx <= 1; ++dx) {
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dz = -1; dz <= 1; ++dz) {
                    int j = m_head[hashCell(bx + dx, by + dy, bz + dz)];
                    while (j != -1) {
                        if (j != i) {
                            const FluidParticle& pj = m_particles[j];
                            const glm::vec3 rij = pj.pos - pi.pos;
                            const float r2 = glm::dot(rij, rij);
                            if (r2 > 1e-6f && r2 < h2) {
                                const float r = std::sqrt(r2);
                                const float hr = h - r;
                                const glm::vec3 dir = rij / r;
                                // Symmetric SPH pressure repulsion
                                const float pTerm = -particleMass * (pi.pressure + pj.pressure) / (2.f * pj.density);
                                fPress += dir * (pTerm * spikyGrad * hr * hr);
                                // Viscosity cohesion
                                fVisc += (pj.vel - pi.vel) * (viscosity * particleMass / pj.density * viscLap * hr);
                            }
                        }
                        j = m_next[j];
                    }
                }
            }
        }
        pi.force = fPress + fVisc + glm::vec3(0.f, -gravity * pi.density, 0.f);
    }
}

void FluidSolver::integrateAndCollide(float dt, const std::vector<SolidCollider>& solids,
                                      const Scene& scene, const Entity* water, float time,
                                      std::vector<FluidHitEvent>* outHits) {
    const float kMaxSpeed = 28.f;
    const float kRestitution = 0.22f;
    const float kFriction = 0.96f;

    for (int i = (int)m_particles.size() - 1; i >= 0; --i) {
        FluidParticle& p = m_particles[i];
        p.vel += (p.force / std::max(p.density, 1e-3f)) * dt;

        // CFL-inspired speed clamp keeps the solver rock solid under sudden impacts
        const float spd = glm::length(p.vel);
        if (spd > kMaxSpeed) p.vel *= (kMaxSpeed / spd);
        p.pos += p.vel * dt;

        // Foaminess tracks speed + low density (aerated spray/crests turn white, calm pools stay crystal blue!)
        const float targetFoam = std::clamp((spd - 2.2f) * 0.14f + (p.density < restDensity * 0.9f ? 0.35f : 0.f), 0.f, 1.f);
        p.speedFoam += (targetFoam - p.speedFoam) * std::min(1.f, dt * 6.f);

        // Collide against all solid scene entities (exact oriented boxes & spheres!)
        for (const SolidCollider& s : solids) {
            const glm::vec3 lp = glm::vec3(s.invWorld * glm::vec4(p.pos, 1.f));
            if (s.isSphere) {
                const float r = s.sphereRadius + particleRadius;
                const glm::vec3 diff = p.pos - s.worldCenter;
                const float d2 = glm::dot(diff, diff);
                if (d2 < r * r && d2 > 1e-6f) {
                    const float d = std::sqrt(d2);
                    const glm::vec3 n = diff / d;
                    p.pos = s.worldCenter + n * r;
                    const float vn = glm::dot(p.vel, n);
                    if (vn < 0.f) {
                        if (outHits && vn < -2.2f && outHits->size() < 24)
                            outHits->push_back({p.pos, -vn, false});
                        p.vel -= (1.f + kRestitution) * vn * n;
                        p.vel *= kFriction;
                        p.speedFoam = std::min(1.f, p.speedFoam + 0.25f);
                    }
                }
            } else {
                const glm::vec3 pad = s.halfExtents + glm::vec3(particleRadius);
                if (std::abs(lp.x) < pad.x && std::abs(lp.y) < pad.y && std::abs(lp.z) < pad.z) {
                    const float dx = pad.x - std::abs(lp.x);
                    const float dy = pad.y - std::abs(lp.y);
                    const float dz = pad.z - std::abs(lp.z);
                    glm::vec3 ln(0.f);
                    glm::vec3 newLP = lp;
                    if (dy <= dx && dy <= dz) {
                        ln.y = lp.y >= 0.f ? 1.f : -1.f;
                        newLP.y = ln.y * pad.y;
                    } else if (dx <= dz) {
                        ln.x = lp.x >= 0.f ? 1.f : -1.f;
                        newLP.x = ln.x * pad.x;
                    } else {
                        ln.z = lp.z >= 0.f ? 1.f : -1.f;
                        newLP.z = ln.z * pad.z;
                    }
                    const glm::vec3 wn = glm::normalize(glm::vec3(s.world * glm::vec4(ln, 0.f)));
                    p.pos = glm::vec3(s.world * glm::vec4(newLP, 1.f));
                    const float vn = glm::dot(p.vel, wn);
                    if (vn < 0.f) {
                        if (outHits && vn < -2.0f && outHits->size() < 24)
                            outHits->push_back({p.pos, -vn, false});
                        p.vel -= (1.f + kRestitution) * vn * wn;
                        // Slide smoothly across horizontal tops/floors
                        p.vel -= (p.vel - glm::dot(p.vel, wn) * wn) * (1.f - kFriction);
                        p.speedFoam = std::min(1.f, p.speedFoam + std::min(0.4f, -vn * 0.04f));
                    }
                }
            }
        }

        // Remove particles that fall far below the world or splash back into the ocean
        if (water && p.pos.y < waterSurfaceY(scene, *water, p.pos.x, p.pos.z, time) - 0.15f) {
            if (outHits && outHits->size() < 24)
                outHits->push_back({p.pos, std::max(1.f, -p.vel.y), true});
            m_particles[i] = m_particles.back();
            m_particles.pop_back();
            continue;
        }
        if (p.pos.y < -40.f) {
            m_particles[i] = m_particles.back();
            m_particles.pop_back();
        }
    }
}

void FluidSolver::step(const Scene& scene, float dt, float time, const Entity* water,
                       std::vector<FluidHitEvent>* outHits) {
    if (m_particles.empty()) return;
    const float safeDt = std::clamp(dt, 0.f, 0.033f);
    if (safeDt <= 1e-5f) return;

    // Collect solid colliders once per frame
    std::vector<SolidCollider> solids;
    scene.forEach([&](const Entity& e) {
        if (e.shape == Shape::None || e.shape == Shape::Water || !e.collidable || !e.visible || e.player) return;
        const glm::mat4 w = scene.meshMatrix(e.id);
        const glm::vec3 lh = scene.localHalfExtents(e);
        const float sx = glm::length(glm::vec3(w[0]));
        const float sy = glm::length(glm::vec3(w[1]));
        const float sz = glm::length(glm::vec3(w[2]));
        glm::mat4 unitW = w;
        if (sx > 1e-4f) unitW[0] /= sx;
        if (sy > 1e-4f) unitW[1] /= sy;
        if (sz > 1e-4f) unitW[2] /= sz;
        SolidCollider sc;
        sc.world = unitW;
        sc.invWorld = glm::inverse(unitW);
        sc.halfExtents = lh * glm::vec3(sx, sy, sz);
        sc.worldCenter = glm::vec3(w[3]);
        sc.topY = w[3][1] + sc.halfExtents.y;
        sc.isSphere = (e.shape == Shape::Sphere);
        sc.sphereRadius = std::max(sc.halfExtents.x, std::max(sc.halfExtents.y, sc.halfExtents.z));
        solids.push_back(sc);
    });

    // Two CFL-safe substeps for crisp incompressibility and rock-solid stability
    constexpr int kSubsteps = 2;
    const float subDt = safeDt / (float)kSubsteps;
    for (int s = 0; s < kSubsteps; ++s) {
        rebuildHash();
        computeDensityAndPressure();
        computeForces();
        integrateAndCollide(subDt, solids, scene, water, time, outHits);
    }
}

} // namespace engine
