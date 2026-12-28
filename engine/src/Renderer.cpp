#include "engine/Renderer.h"
#include "Shaders.h"

#include <glad/gl.h>
#include <stb_image.h>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <sstream>
#include <utility>
#include <vector>

namespace engine {

using namespace shaders;

static unsigned compile(unsigned type, const std::string& src, std::string& err, const char* name) {
    unsigned s = glCreateShader(type);
#if defined(__ANDROID__) || defined(FORGE_IOS)
    std::string patched = src;
    const size_t vpos = patched.find("#version 330 core");
    if (vpos != std::string::npos) {
        patched.replace(vpos, 17,
            "#version 300 es\n"
            "precision highp float;\n"
            "precision highp int;\n"
            "precision highp sampler2D;\n"
            "precision highp sampler2DShadow;\n");
    }
    size_t cpos = 0;
    while ((cpos = patched.find("gl_ClipDistance[0]", cpos)) != std::string::npos) {
        const size_t semi = patched.find(';', cpos);
        if (semi != std::string::npos) patched.erase(cpos, semi - cpos + 1);
        else break;
    }
    // Optimize underwater sun raymarch on mobile GPUs (28 -> 10 steps with jittered sampling = ~3x faster)
    const size_t rpos = patched.find("const int kSteps = 28;");
    if (rpos != std::string::npos) {
        patched.replace(rpos, 22, "const int kSteps = 10;");
    }
    const size_t mdpos = patched.find("float maxDist = 48.0;");
    if (mdpos != std::string::npos) {
        patched.replace(mdpos, 21, "float maxDist = 32.0;");
    }
    const char* c = patched.c_str();
#else
    const char* c = src.c_str();
#endif
    glShaderSource(s, 1, &c, nullptr);
    glCompileShader(s);
    int ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetShaderInfoLog(s, sizeof(log), nullptr, log);
        err += std::string("[") + name + "] " + log + "\n";
    }
    return s;
}

unsigned Renderer::makeProgram(const std::string& vs, const std::string& fs) {
    unsigned v = compile(GL_VERTEX_SHADER, vs, m_error, "vertex");
    unsigned f = compile(GL_FRAGMENT_SHADER, fs, m_error, "fragment");
    unsigned p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    int ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(p, sizeof(log), nullptr, log);
        m_error += std::string("[link] ") + log + "\n";
    }
    glDeleteShader(v);
    glDeleteShader(f);
    return p;
}

Renderer::Mesh Renderer::makeMesh(const std::vector<float>& verts, const std::vector<unsigned>& idx) {
    Mesh m;
    m.count = (int)idx.size();
    glGenVertexArrays(1, &m.vao);
    glGenBuffers(1, &m.vbo);
    glGenBuffers(1, &m.ebo);
    glBindVertexArray(m.vao);
    glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
    glBufferData(GL_ARRAY_BUFFER, verts.size() * sizeof(float), verts.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, idx.size() * sizeof(unsigned), idx.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)(3 * sizeof(float)));
    glBindVertexArray(0);
    return m;
}

void Renderer::drawMesh(const Mesh& m) const {
    glBindVertexArray(m.vao);
    glDrawElements(GL_TRIANGLES, m.count, GL_UNSIGNED_INT, nullptr);
}

const Renderer::Mesh* Renderer::meshFor(const Scene& scene, const Entity& e) {
    // Give classic Roblox R6 character parts authentic beveled edges and a smooth rounded head!
    if (const Entity* par = scene.get(e.parent)) {
        if (par->player || par->remotePlayer) {
            if (e.shape == Shape::Cylinder && e.name == "Head") return &m_r6Head;
            if (e.shape == Shape::Cube) return &m_r6Limb;
        }
    }
    switch (e.shape) {
        case Shape::Cube:     return &m_cube;
        case Shape::Sphere:   return &m_sphere;
        case Shape::Water:    return &m_water;
        case Shape::Cylinder: return &m_cylinder;
        case Shape::Cone:     return &m_cone;
        case Shape::Torus:    return &m_torus;
        case Shape::Wedge:    return &m_wedge;
        case Shape::Mesh: {
            const MeshAsset* asset = scene.findMesh(e.mesh);
            if (!asset || asset->vertices.empty()) return nullptr;
            auto it = m_custom.find(e.mesh);
            if (it == m_custom.end() || it->second.first != asset) {
                if (it != m_custom.end()) {
                    glDeleteVertexArrays(1, &it->second.second.vao);
                    glDeleteBuffers(1, &it->second.second.vbo);
                    glDeleteBuffers(1, &it->second.second.ebo);
                }
                m_custom[e.mesh] = {asset, makeMesh(asset->vertices, asset->indices)};
                it = m_custom.find(e.mesh);
            }
            return &it->second.second;
        }
        default: return &m_plane;
    }
}

unsigned Renderer::textureFor(const std::string& path) {
    using clock = std::chrono::steady_clock;
    static const auto t0 = clock::now();
    const double now = std::chrono::duration<double>(clock::now() - t0).count();

    TexInfo& info = m_textures[path];
    if (now < info.nextCheck) return info.tex;
    info.nextCheck = now + 1.0;

    std::error_code ec;
    const auto ft = std::filesystem::last_write_time(path, ec);
    const long long mtime = ec ? -1 : (long long)ft.time_since_epoch().count();
    if (info.mtime == mtime && (info.tex || mtime == -1 || m_textureErrors.count(path))) return info.tex;   // unchanged
    info.mtime = mtime;

    if (info.tex) { glDeleteTextures(1, &info.tex); info.tex = 0; }
    m_textureErrors.erase(path);
    int w = 0, h = 0, n = 0;
    unsigned char* data = stbi_load(path.c_str(), &w, &h, &n, 4);
    if (!data) {
        m_textureErrors[path] = "Could not load this image (use PNG, JPG, BMP or TGA).";
    } else {
        glGenTextures(1, &info.tex);
        glBindTexture(GL_TEXTURE_2D, info.tex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        stbi_image_free(data);
    }
    return info.tex;
}

bool Renderer::textureOk(const std::string& path, std::string* error) {
    if (path.empty()) return true;
    const unsigned t = textureFor(path);
    if (!t && error) *error = m_textureErrors[path];
    return t != 0;
}

void Renderer::setSkyUniforms(unsigned prog, const Environment& env, const glm::vec3& sun) const {
    auto L = [&](const char* n) { return glGetUniformLocation(prog, n); };
    glUniform3fv(L("uSunDir"), 1, glm::value_ptr(sun));
    glUniform1f(L("uSunIntensity"), env.sunIntensity);
    glUniform1f(L("uSunSize"), env.sunSize);
    glUniform3fv(L("uSkyTint"), 1, glm::value_ptr(env.skyTint));
    glUniform3fv(L("uHorizonTint"), 1, glm::value_ptr(env.horizonTint));
    glUniform1f(L("uAmbient"), env.ambient);
    glUniform1f(L("uStarBright"), env.starBrightness);
}

void Renderer::buildMeshes() {
    // Cube: 6 faces, each (normal n, u, v) with u x v = n so winding is counter-clockwise from outside.
    {
        struct Face { glm::vec3 n, u, v; };
        const Face faces[6] = {
            {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}},   {{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}},
            {{0, 1, 0}, {0, 0, 1}, {1, 0, 0}},   {{0, -1, 0}, {1, 0, 0}, {0, 0, 1}},
            {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}},   {{0, 0, -1}, {0, 1, 0}, {1, 0, 0}},
        };
        std::vector<float> vb;
        std::vector<unsigned> ib;
        for (int f = 0; f < 6; ++f) {
            const Face& fc = faces[f];
            const glm::vec3 corners[4] = {
                fc.n * 0.5f + (-fc.u - fc.v) * 0.5f, fc.n * 0.5f + (fc.u - fc.v) * 0.5f,
                fc.n * 0.5f + (fc.u + fc.v) * 0.5f,  fc.n * 0.5f + (-fc.u + fc.v) * 0.5f};
            unsigned base = (unsigned)(vb.size() / 6);
            for (const glm::vec3& c : corners) vb.insert(vb.end(), {c.x, c.y, c.z, fc.n.x, fc.n.y, fc.n.z});
            ib.insert(ib.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
        }
        m_cube = makeMesh(vb, ib);
    }
    // Classic Roblox R6 beveled limb block (rounded plastic-toy edges in [-0.5, 0.5]^3)
    {
        const int S = 10;
        const float r = 0.085f;
        const float inner = 0.5f - r;
        struct Face { glm::vec3 n, u, v; };
        const Face faces[6] = {
            {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}},   {{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}},
            {{0, 1, 0}, {0, 0, 1}, {1, 0, 0}},   {{0, -1, 0}, {1, 0, 0}, {0, 0, 1}},
            {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}},   {{0, 0, -1}, {0, 1, 0}, {1, 0, 0}},
        };
        std::vector<float> vb;
        std::vector<unsigned> ib;
        for (int f = 0; f < 6; ++f) {
            const Face& fc = faces[f];
            unsigned base = (unsigned)(vb.size() / 6);
            for (int iy = 0; iy <= S; ++iy) {
                const float tv = (float)iy / (float)S - 0.5f;
                for (int ix = 0; ix <= S; ++ix) {
                    const float tu = (float)ix / (float)S - 0.5f;
                    const glm::vec3 p = fc.n * 0.5f + fc.u * tu + fc.v * tv;
                    const glm::vec3 q = glm::clamp(p, glm::vec3(-inner), glm::vec3(inner));
                    const glm::vec3 d = p - q;
                    const float dl = glm::length(d);
                    const glm::vec3 nrm = (dl > 1e-5f) ? (d / dl) : fc.n;
                    const glm::vec3 bp = q + nrm * r;
                    vb.insert(vb.end(), {bp.x, bp.y, bp.z, nrm.x, nrm.y, nrm.z});
                }
            }
            const unsigned stride = (unsigned)(S + 1);
            for (int iy = 0; iy < S; ++iy) {
                for (int ix = 0; ix < S; ++ix) {
                    unsigned i0 = base + (unsigned)iy * stride + (unsigned)ix;
                    unsigned i1 = i0 + 1;
                    unsigned i2 = i0 + stride + 1;
                    unsigned i3 = i0 + stride;
                    ib.insert(ib.end(), {i0, i1, i2, i0, i2, i3});
                }
            }
        }
        m_r6Limb = makeMesh(vb, ib);
    }
    // Classic Roblox R6 Head: smooth rounded-top/bottom pill-cylinder lathe in [-0.5, 0.5]
    {
        const int segs = 36;
        const int arcSteps = 7;
        const float bevel = 0.21f;
        const float rCyl = 0.5f;
        const float yStraight = 0.5f - bevel;
        struct RingPt { float r, y, nr, ny; };
        std::vector<RingPt> prof;
        // Bottom cap center to lower bevel
        prof.push_back({0.0f, -0.5f, 0.0f, -1.0f});
        for (int i = 0; i <= arcSteps; ++i) {
            const float a = -1.5707963f + 1.5707963f * ((float)i / (float)arcSteps);
            const float ca = std::cos(a), sa = std::sin(a);
            prof.push_back({(rCyl - bevel) + bevel * ca, -yStraight + bevel * sa, ca, sa});
        }
        // Upper bevel to top cap center
        for (int i = 0; i <= arcSteps; ++i) {
            const float a = 1.5707963f * ((float)i / (float)arcSteps);
            const float ca = std::cos(a), sa = std::sin(a);
            prof.push_back({(rCyl - bevel) + bevel * ca, yStraight + bevel * sa, ca, sa});
        }
        prof.push_back({0.0f, 0.5f, 0.0f, 1.0f});

        std::vector<float> vb;
        std::vector<unsigned> ib;
        for (const auto& rp : prof) {
            for (int s = 0; s <= segs; ++s) {
                const float th = 6.2831853f * ((float)s / (float)segs);
                const float ct = std::cos(th), st = std::sin(th);
                vb.insert(vb.end(), {rp.r * ct, rp.y, rp.r * st, rp.nr * ct, rp.ny, rp.nr * st});
            }
        }
        const unsigned stride = (unsigned)(segs + 1);
        for (size_t i = 0; i + 1 < prof.size(); ++i) {
            for (int s = 0; s < segs; ++s) {
                unsigned i0 = (unsigned)i * stride + (unsigned)s;
                unsigned i1 = i0 + 1;
                unsigned i2 = i0 + stride + 1;
                unsigned i3 = i0 + stride;
                ib.insert(ib.end(), {i0, i3, i2, i0, i2, i1});
            }
        }
        m_r6Head = makeMesh(vb, ib);
    }
    // Plane: unit quad in XZ, normal +Y (counter-clockwise when viewed from +Y)
    {
        std::vector<float> vb = {
            -0.5f, 0, -0.5f, 0, 1, 0,   0.5f, 0, -0.5f, 0, 1, 0,
             0.5f, 0,  0.5f, 0, 1, 0,  -0.5f, 0,  0.5f, 0, 1, 0};
        std::vector<unsigned> ib = {0, 2, 1, 0, 3, 2};
        m_plane = makeMesh(vb, ib);
    }
    // Water: finely subdivided unit grid (waves are displaced per-vertex in the shader)
    {
        const int N = 256;
        std::vector<float> vb;
        std::vector<unsigned> ib;
        vb.reserve((N + 1) * (N + 1) * 6);
        for (int z = 0; z <= N; ++z)
            for (int x = 0; x <= N; ++x)
                vb.insert(vb.end(), {(float)x / N - 0.5f, 0.f, (float)z / N - 0.5f, 0.f, 1.f, 0.f});
        for (int z = 0; z < N; ++z)
            for (int x = 0; x < N; ++x) {
                unsigned a = z * (N + 1) + x, b = a + 1, c = a + (N + 1), d = c + 1;
                ib.insert(ib.end(), {a, d, b, a, c, d});   // CCW from above
            }
        m_water = makeMesh(vb, ib);
    }
    // Helper that builds meshes with automatically correct (counter-clockwise) winding
    struct Builder {
        std::vector<float> vb;
        std::vector<unsigned> ib;
        unsigned v(glm::vec3 p, glm::vec3 n) {
            unsigned i = (unsigned)(vb.size() / 6);
            vb.insert(vb.end(), {p.x, p.y, p.z, n.x, n.y, n.z});
            return i;
        }
        glm::vec3 pos(unsigned i) const { return {vb[i * 6], vb[i * 6 + 1], vb[i * 6 + 2]}; }
        glm::vec3 nrm(unsigned i) const { return {vb[i * 6 + 3], vb[i * 6 + 4], vb[i * 6 + 5]}; }
        void tri(unsigned a, unsigned b, unsigned c) {
            const glm::vec3 g = glm::cross(pos(b) - pos(a), pos(c) - pos(a));
            if (glm::dot(g, nrm(a) + nrm(b) + nrm(c)) < 0.f) std::swap(b, c);
            ib.insert(ib.end(), {a, b, c});
        }
        void quad(unsigned a, unsigned b, unsigned c, unsigned d) { tri(a, b, c); tri(a, c, d); }
    };
    const float pi = 3.14159265358979f;
    {   // Cylinder: radius 0.5, height 1
        Builder B;
        const int seg = 40;
        for (int i = 0; i <= seg; ++i) {
            float ph = 2.f * pi * i / seg, c = std::cos(ph), s = std::sin(ph);
            B.v({0.5f * c, 0.5f, 0.5f * s}, {c, 0, s});
            B.v({0.5f * c, -0.5f, 0.5f * s}, {c, 0, s});
        }
        for (int i = 0; i < seg; ++i) B.quad(2 * i, 2 * i + 1, 2 * (i + 1) + 1, 2 * (i + 1));
        const unsigned topC = B.v({0, 0.5f, 0}, {0, 1, 0}), botC = B.v({0, -0.5f, 0}, {0, -1, 0});
        std::vector<unsigned> topR, botR;
        for (int i = 0; i <= seg; ++i) {
            float ph = 2.f * pi * i / seg;
            topR.push_back(B.v({0.5f * std::cos(ph), 0.5f, 0.5f * std::sin(ph)}, {0, 1, 0}));
            botR.push_back(B.v({0.5f * std::cos(ph), -0.5f, 0.5f * std::sin(ph)}, {0, -1, 0}));
        }
        for (int i = 0; i < seg; ++i) { B.tri(topC, topR[i], topR[i + 1]); B.tri(botC, botR[i], botR[i + 1]); }
        m_cylinder = makeMesh(B.vb, B.ib);
    }
    {   // Cone: base radius 0.5 at y=-0.5, apex at y=+0.5
        Builder B;
        const int seg = 40;
        auto slope = [&](float ph) { return glm::normalize(glm::vec3(std::cos(ph), 0.5f, std::sin(ph))); };
        for (int i = 0; i < seg; ++i) {
            float p0 = 2.f * pi * i / seg, p1 = 2.f * pi * (i + 1) / seg, pm = 0.5f * (p0 + p1);
            unsigned apex = B.v({0, 0.5f, 0}, slope(pm));
            unsigned a = B.v({0.5f * std::cos(p0), -0.5f, 0.5f * std::sin(p0)}, slope(p0));
            unsigned b = B.v({0.5f * std::cos(p1), -0.5f, 0.5f * std::sin(p1)}, slope(p1));
            B.tri(apex, a, b);
        }
        const unsigned bc = B.v({0, -0.5f, 0}, {0, -1, 0});
        std::vector<unsigned> ring;
        for (int i = 0; i <= seg; ++i) {
            float ph = 2.f * pi * i / seg;
            ring.push_back(B.v({0.5f * std::cos(ph), -0.5f, 0.5f * std::sin(ph)}, {0, -1, 0}));
        }
        for (int i = 0; i < seg; ++i) B.tri(bc, ring[i], ring[i + 1]);
        m_cone = makeMesh(B.vb, B.ib);
    }
    {   // Torus: ring radius 0.35, tube radius 0.15 (fits in a 1 x 0.3 x 1 box)
        Builder B;
        const int maj = 48, mnr = 24;
        const float R = 0.35f, r = 0.15f;
        for (int i = 0; i <= maj; ++i)
            for (int j = 0; j <= mnr; ++j) {
                float ph = 2.f * pi * i / maj, th = 2.f * pi * j / mnr;
                glm::vec3 n(std::cos(th) * std::cos(ph), std::sin(th), std::cos(th) * std::sin(ph));
                glm::vec3 p((R + r * std::cos(th)) * std::cos(ph), r * std::sin(th), (R + r * std::cos(th)) * std::sin(ph));
                B.v(p, n);
            }
        for (int i = 0; i < maj; ++i)
            for (int j = 0; j < mnr; ++j) {
                unsigned a = i * (mnr + 1) + j, b = (i + 1) * (mnr + 1) + j;
                B.quad(a, b, b + 1, a + 1);
            }
        m_torus = makeMesh(B.vb, B.ib);
    }
    {   // Wedge (ramp): slopes up toward +Z, vertical back face at z = +0.5
        Builder B;
        const glm::vec3 A0(-0.5f, -0.5f, -0.5f), A1(0.5f, -0.5f, -0.5f);
        const glm::vec3 B0(-0.5f, -0.5f, 0.5f),  B1(0.5f, -0.5f, 0.5f);
        const glm::vec3 C0(-0.5f, 0.5f, 0.5f),   C1(0.5f, 0.5f, 0.5f);
        B.quad(B.v(A0, {0, -1, 0}), B.v(A1, {0, -1, 0}), B.v(B1, {0, -1, 0}), B.v(B0, {0, -1, 0}));
        B.quad(B.v(B0, {0, 0, 1}), B.v(B1, {0, 0, 1}), B.v(C1, {0, 0, 1}), B.v(C0, {0, 0, 1}));
        const glm::vec3 sn = glm::normalize(glm::vec3(0, 1, -1));
        B.quad(B.v(A0, sn), B.v(A1, sn), B.v(C1, sn), B.v(C0, sn));
        B.tri(B.v(A1, {1, 0, 0}), B.v(B1, {1, 0, 0}), B.v(C1, {1, 0, 0}));
        B.tri(B.v(A0, {-1, 0, 0}), B.v(B0, {-1, 0, 0}), B.v(C0, {-1, 0, 0}));
        m_wedge = makeMesh(B.vb, B.ib);
    }
    // Sphere: UV sphere radius 0.5
    {
        const int stacks = 28, sectors = 48;
        std::vector<float> vb;
        std::vector<unsigned> ib;
        for (int i = 0; i <= stacks; ++i) {
            float th = pi * i / stacks;
            for (int j = 0; j <= sectors; ++j) {
                float ph = 2.f * pi * j / sectors;
                glm::vec3 n(std::sin(th) * std::cos(ph), std::cos(th), std::sin(th) * std::sin(ph));
                glm::vec3 p = n * 0.5f;
                vb.insert(vb.end(), {p.x, p.y, p.z, n.x, n.y, n.z});
            }
        }
        for (int i = 0; i < stacks; ++i)
            for (int j = 0; j < sectors; ++j) {
                unsigned a = i * (sectors + 1) + j, b = (i + 1) * (sectors + 1) + j;
                unsigned c = b + 1, d = a + 1;
                ib.insert(ib.end(), {a, c, b, a, d, c});
            }
        m_sphere = makeMesh(vb, ib);
    }
}

void Renderer::buildLines() {
    // Grid on the XZ plane, with colored X (red) and Z (blue) axes. Values are linear (HDR pipeline).
    std::vector<float> g;
    auto line = [&](glm::vec3 a, glm::vec3 b, glm::vec3 c) {
        g.insert(g.end(), {a.x, a.y, a.z, c.x, c.y, c.z, b.x, b.y, b.z, c.x, c.y, c.z});
    };
    const int N = 50;
    for (int i = -N; i <= N; ++i) {
        if (i == 0) continue;
        glm::vec3 c = (i % 10 == 0) ? glm::vec3(0.10f) : glm::vec3(0.05f);
        line({(float)i, 0, (float)-N}, {(float)i, 0, (float)N}, c);
        line({(float)-N, 0, (float)i}, {(float)N, 0, (float)i}, c);
    }
    line({(float)-N, 0, 0}, {(float)N, 0, 0}, {0.55f, 0.07f, 0.07f});
    line({0, 0, (float)-N}, {0, 0, (float)N}, {0.07f, 0.15f, 0.55f});
    m_gridCount = (int)(g.size() / 6);
    glGenVertexArrays(1, &m_gridVao);
    glGenBuffers(1, &m_gridVbo);
    glBindVertexArray(m_gridVao);
    glBindBuffer(GL_ARRAY_BUFFER, m_gridVbo);
    glBufferData(GL_ARRAY_BUFFER, g.size() * sizeof(float), g.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)(3 * sizeof(float)));

    // Unit wire box (12 edges) in the selection color (drawn after tone mapping, so it is sRGB).
    const glm::vec3 col(0.26f, 0.59f, 0.98f);
    std::vector<float> b;
    const int e[12][2] = {{0,1},{2,3},{4,5},{6,7},{0,2},{1,3},{4,6},{5,7},{0,4},{1,5},{2,6},{3,7}};
    for (auto& ed : e)
        for (int k = 0; k < 2; ++k) {
            int i = ed[k];
            b.insert(b.end(), {(i & 1) ? 0.5f : -0.5f, (i & 2) ? 0.5f : -0.5f, (i & 4) ? 0.5f : -0.5f, col.r, col.g, col.b});
        }
    glGenVertexArrays(1, &m_boxVao);
    glGenBuffers(1, &m_boxVbo);
    glBindVertexArray(m_boxVao);
    glBindBuffer(GL_ARRAY_BUFFER, m_boxVbo);
    glBufferData(GL_ARRAY_BUFFER, b.size() * sizeof(float), b.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)(3 * sizeof(float)));
    glBindVertexArray(0);
}

bool Renderer::init() {
    const std::string ver = kVersion;
    m_meshProg   = makeProgram(ver + kMeshVS, ver + kNoise + kSky + kMeshFS);
    m_waterProg  = makeProgram(ver + kWaterVS, ver + kNoise + kSky + kWaterFS);
    m_skyProg    = makeProgram(ver + kFullscreenVS, ver + kNoise + kSky + kSkyFS);
    m_toneProg   = makeProgram(ver + kFullscreenVS, ver + kTonemapFS);
    m_shadowProg = makeProgram(ver + kShadowVS, ver + kShadowFS);
    m_lineProg   = makeProgram(ver + kLineVS, ver + kLineFS);
    m_rippleProg = makeProgram(ver + kFullscreenVS, ver + kRippleFS);
    m_sweProgPrep = makeProgram(ver + kFullscreenVS, ver + kSweCommon + kSwePrepareFS);
    m_sweProgMom  = makeProgram(ver + kFullscreenVS, ver + kSweCommon + kSweMomentumFS);
    m_sweProgCont = makeProgram(ver + kFullscreenVS, ver + kSweCommon + kSweContinuityFS);
    m_bloomDownProg = makeProgram(ver + kFullscreenVS, ver + kBloomDownFS);
    m_bloomUpProg = makeProgram(ver + kFullscreenVS, ver + kBloomUpFS);
    m_splashProg = makeProgram(ver + kSplashVS, ver + kSplashFS);
    {
        static const float quad[12] = {
            -0.5f, -0.5f,  0.5f, -0.5f,  0.5f,  0.5f,
            -0.5f, -0.5f,  0.5f,  0.5f, -0.5f,  0.5f
        };
        glGenVertexArrays(1, &m_splashVao);
        glBindVertexArray(m_splashVao);
        unsigned qbo = 0;
        glGenBuffers(1, &qbo);
        glBindBuffer(GL_ARRAY_BUFFER, qbo);
        glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), (void*)0);
        glGenBuffers(1, &m_splashVbo);
        glBindBuffer(GL_ARRAY_BUFFER, m_splashVbo);
        glBufferData(GL_ARRAY_BUFFER, (kMaxDrops + 2400) * 10 * sizeof(float), nullptr, GL_DYNAMIC_DRAW);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 10 * sizeof(float), (void*)0);
        glVertexAttribDivisor(1, 1);
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, 10 * sizeof(float), (void*)(3 * sizeof(float)));
        glVertexAttribDivisor(2, 1);
        glEnableVertexAttribArray(3);
        glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, 10 * sizeof(float), (void*)(6 * sizeof(float)));
        glVertexAttribDivisor(3, 1);
        glBindVertexArray(0);
    }
    glGenVertexArrays(1, &m_emptyVao);
    buildMeshes();
    buildLines();
    createRipple();
    createSwe();

    int maxSamples = 0;
    glGetIntegerv(GL_MAX_SAMPLES, &maxSamples);
#if defined(__ANDROID__) || defined(FORGE_IOS)
    m_samples = 0; // Avoid MSAA RGBA16F depth-blit bugs causing clear water on Android GPUs/emulators
#else
    m_samples = std::min(4, maxSamples);
#endif
    resize(16, 16);
    return m_error.empty();
}

void Renderer::destroyTargets() {
    unsigned fbos[4] = {m_msFbo, m_resolveFbo, m_ldrFbo, m_copyFbo};
    glDeleteFramebuffers(4, fbos);
    unsigned texs[4] = {m_resolveTex, m_ldrTex, m_copyColor, m_copyDepth};
    glDeleteTextures(4, texs);
    unsigned rbos[2] = {m_msColor, m_msDepth};
    glDeleteRenderbuffers(2, rbos);
    glDeleteFramebuffers(5, m_bloomFbo);
    glDeleteTextures(5, m_bloomTex);
    for (int i = 0; i < 5; ++i) m_bloomFbo[i] = m_bloomTex[i] = 0;
    m_msFbo = m_resolveFbo = m_ldrFbo = m_copyFbo = 0;
    m_resolveTex = m_ldrTex = m_copyColor = m_copyDepth = m_msColor = m_msDepth = 0;
}

static unsigned makeColorTexture(int w, int h, unsigned internalFormat, unsigned format, unsigned type) {
    unsigned t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, w, h, 0, format, type, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return t;
}

bool Renderer::buildTargets(int samples) {
    destroyTargets();

    // Multisampled HDR scene target
    glGenRenderbuffers(1, &m_msColor);
    glBindRenderbuffer(GL_RENDERBUFFER, m_msColor);
    if (samples > 0) glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA16F, m_w, m_h);
    else             glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA16F, m_w, m_h);
    glGenRenderbuffers(1, &m_msDepth);
    glBindRenderbuffer(GL_RENDERBUFFER, m_msDepth);
    if (samples > 0) glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH_COMPONENT24, m_w, m_h);
    else             glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, m_w, m_h);
    glGenFramebuffers(1, &m_msFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, m_msFbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, m_msColor);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m_msDepth);
    const bool okMs = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;

    // Resolved HDR texture
    m_resolveTex = makeColorTexture(m_w, m_h, GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT);
    glGenFramebuffers(1, &m_resolveFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, m_resolveFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_resolveTex, 0);
    const bool okRes = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;

    // Final LDR texture shown by the editor
    m_ldrTex = makeColorTexture(m_w, m_h, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE);
    glGenFramebuffers(1, &m_ldrFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, m_ldrFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_ldrTex, 0);
    const bool okLdr = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;

    // Copy of the opaque scene (color + depth), sampled by the water for refraction and shoreline depth
    m_copyColor = makeColorTexture(m_w, m_h, GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT);
    glGenTextures(1, &m_copyDepth);
    glBindTexture(GL_TEXTURE_2D, m_copyDepth);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, m_w, m_h, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenFramebuffers(1, &m_copyFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, m_copyFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_copyColor, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, m_copyDepth, 0);
    const bool okCopy = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;

    // Bloom: a chain of progressively smaller (blurrier) copies
    bool okBloom = true;
    for (int i = 0; i < 5; ++i) {
        m_bloomW[i] = std::max(m_w >> (i + 1), 1);
        m_bloomH[i] = std::max(m_h >> (i + 1), 1);
        m_bloomTex[i] = makeColorTexture(m_bloomW[i], m_bloomH[i], GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT);
        glGenFramebuffers(1, &m_bloomFbo[i]);
        glBindFramebuffer(GL_FRAMEBUFFER, m_bloomFbo[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_bloomTex[i], 0);
        okBloom = okBloom && glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return okMs && okRes && okLdr && okCopy && okBloom;
}

void Renderer::resize(int w, int h) {
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (w == m_w && h == m_h && m_msFbo) return;
    m_w = w; m_h = h;

    if (!buildTargets(m_samples) && m_samples > 0) {
        m_samples = 0;                       // multisampling not supported here: fall back
        buildTargets(0);
    }

    if (!m_shadowFbo) {
        glGenTextures(1, &m_shadowTex);
        glBindTexture(GL_TEXTURE_2D, m_shadowTex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, m_shadowSize, m_shadowSize, 0,
                     GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
        const float border[4] = {1.f, 1.f, 1.f, 1.f};
        glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
        glGenFramebuffers(1, &m_shadowFbo);
        glBindFramebuffer(GL_FRAMEBUFFER, m_shadowFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, m_shadowTex, 0);
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }
}

void Renderer::ensureReflection(int w, int h) {
    if (w == m_reflW && h == m_reflH && m_reflFbo) return;
    if (m_reflFbo) glDeleteFramebuffers(1, &m_reflFbo);
    if (m_reflColor) glDeleteTextures(1, &m_reflColor);
    if (m_reflDepth) glDeleteRenderbuffers(1, &m_reflDepth);
    m_reflW = w; m_reflH = h;
    m_reflColor = makeColorTexture(w, h, GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT);
    glGenRenderbuffers(1, &m_reflDepth);
    glBindRenderbuffer(GL_RENDERBUFFER, m_reflDepth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
    glGenFramebuffers(1, &m_reflFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, m_reflFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_reflColor, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m_reflDepth);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

// Two RGBA16F textures (height, velocity, persistent foam, obstacle mask) ping-ponged on the GPU.
void Renderer::createRipple() {
    const float zero[4] = {0.f, 0.f, 0.f, 0.f};
    std::vector<unsigned short> zeroBuf(kRippleSize * kRippleSize * 4, 0);
    for (int i = 0; i < 2; ++i) {
        glGenTextures(1, &m_rippleTex[i]);
        glBindTexture(GL_TEXTURE_2D, m_rippleTex[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, kRippleSize, kRippleSize, 0, GL_RGBA, GL_HALF_FLOAT, zeroBuf.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
        glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, zero);
        glGenFramebuffers(1, &m_rippleFbo[i]);
        glBindFramebuffer(GL_FRAMEBUFFER, m_rippleFbo[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_rippleTex[i], 0);
        glClearColor(0.f, 0.f, 0.f, 0.f);
        glClear(GL_COLOR_BUFFER_BIT);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Renderer::stepRipples(const glm::vec2& center, const std::vector<WaterImpulse>& impulses, const std::vector<glm::vec4>& obstacles, int steps) {
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glViewport(0, 0, kRippleSize, kRippleSize);
    glUseProgram(m_rippleProg);
    glUniform2f(glGetUniformLocation(m_rippleProg, "uTexel"), 1.f / kRippleSize, 1.f / kRippleSize);
    glUniform1f(glGetUniformLocation(m_rippleProg, "uDamp"), 0.9945f);
    glUniform1f(glGetUniformLocation(m_rippleProg, "uK"), 1.38f);
    glUniform1f(glGetUniformLocation(m_rippleProg, "uSimTime"), m_lastTime);
    glUniform1i(glGetUniformLocation(m_rippleProg, "uState"), 0);
    const int uShift = glGetUniformLocation(m_rippleProg, "uShift");
    const int uCount = glGetUniformLocation(m_rippleProg, "uCount");
    const int oCount = std::min((int)obstacles.size(), 16);
    glUniform1i(glGetUniformLocation(m_rippleProg, "uObsCount"), oCount);
    if (oCount > 0) {
        glm::vec4 obsUV[16];
        for (int i = 0; i < oCount; ++i) {
            const glm::vec4& o = obstacles[i];
            obsUV[i] = glm::vec4(
                (o.x - center.x) / kRippleWorld + 0.5f,
                (o.y - center.y) / kRippleWorld + 0.5f,
                (o.z - center.x) / kRippleWorld + 0.5f,
                (o.w - center.y) / kRippleWorld + 0.5f);
        }
        glUniform4fv(glGetUniformLocation(m_rippleProg, "uObsUV"), oCount, glm::value_ptr(obsUV[0]));
    }

    float data[16 * 4] = {};
    int count = 0;
    for (const WaterImpulse& i : impulses) {
        if (count >= 16) break;
        data[count * 4 + 0] = (i.x - center.x) / kRippleWorld + 0.5f;
        data[count * 4 + 1] = (i.z - center.y) / kRippleWorld + 0.5f;
        data[count * 4 + 2] = std::max(i.radius, 0.2f) / kRippleWorld;
        data[count * 4 + 3] = i.strength;
        ++count;
    }
    glUniform4fv(glGetUniformLocation(m_rippleProg, "uImpulse"), 16, data);

    glBindVertexArray(m_emptyVao);
    for (int s = 0; s < steps; ++s) {
        const int src = m_rippleIdx, dst = 1 - m_rippleIdx;
        const glm::vec2 shift = s == 0 ? (center - m_rippleCenter) / kRippleWorld : glm::vec2(0.f);
        glUniform2f(uShift, shift.x, shift.y);
        glUniform1i(uCount, s == 0 ? count : 0);
        glBindFramebuffer(GL_FRAMEBUFFER, m_rippleFbo[dst]);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, m_rippleTex[src]);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        m_rippleIdx = dst;
    }
    m_rippleCenter = center;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Renderer::shutdown() {
    destroyTargets();
    if (m_shadowFbo) glDeleteFramebuffers(1, &m_shadowFbo);
    if (m_shadowTex) glDeleteTextures(1, &m_shadowTex);
    if (m_reflFbo) glDeleteFramebuffers(1, &m_reflFbo);
    if (m_reflColor) glDeleteTextures(1, &m_reflColor);
    if (m_reflDepth) glDeleteRenderbuffers(1, &m_reflDepth);
    glDeleteFramebuffers(2, m_rippleFbo);
    glDeleteTextures(2, m_rippleTex);
    glDeleteFramebuffers(2, m_sweFbo);
    glDeleteTextures(2, m_sweTex);
    for (auto& kv : m_custom) {
        glDeleteVertexArrays(1, &kv.second.second.vao);
        glDeleteBuffers(1, &kv.second.second.vbo);
        glDeleteBuffers(1, &kv.second.second.ebo);
    }
    for (auto& kv : m_textures) if (kv.second.tex) glDeleteTextures(1, &kv.second.tex);
    for (auto& kv : m_previews) { if (kv.second.tex) glDeleteTextures(1, &kv.second.tex); if (kv.second.fbo) glDeleteFramebuffers(1, &kv.second.fbo); }
    for (Mesh* m : {&m_cube, &m_sphere, &m_plane, &m_water, &m_cylinder, &m_cone, &m_torus, &m_wedge}) {
        glDeleteVertexArrays(1, &m->vao);
        glDeleteBuffers(1, &m->vbo);
        glDeleteBuffers(1, &m->ebo);
    }
    glDeleteVertexArrays(1, &m_gridVao); glDeleteBuffers(1, &m_gridVbo);
    glDeleteVertexArrays(1, &m_boxVao);  glDeleteBuffers(1, &m_boxVbo);
    glDeleteVertexArrays(1, &m_splashVao); glDeleteBuffers(1, &m_splashVbo);
    glDeleteVertexArrays(1, &m_emptyVao);
    for (unsigned p : {m_meshProg, m_waterProg, m_skyProg, m_toneProg, m_shadowProg, m_lineProg, m_rippleProg, m_sweProgPrep, m_sweProgMom, m_sweProgCont, m_bloomDownProg, m_bloomUpProg, m_splashProg}) glDeleteProgram(p);
}

void Renderer::createSwe() {
    const float zero[4] = {0.f, 0.f, 0.f, 0.f};
    for (int i = 0; i < 2; ++i) {
        glGenTextures(1, &m_sweTex[i]);
        glBindTexture(GL_TEXTURE_2D, m_sweTex[i]);
#if defined(__ANDROID__) || defined(FORGE_IOS)
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, kSweSize, kSweSize, 0, GL_RGBA, GL_HALF_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
#else
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, kSweSize, kSweSize, 0, GL_RGBA, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
#endif
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, zero);
        glGenFramebuffers(1, &m_sweFbo[i]);
        glBindFramebuffer(GL_FRAMEBUFFER, m_sweFbo[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_sweTex[i], 0);
        glClearColor(0.f, 0.f, 0.f, -20.f);
        glClear(GL_COLOR_BUFFER_BIT);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    m_sweReset = true;
}

bool Renderer::sampleSweWater(float x, float z, float& outSurfY, float& outDepth) const {
    outSurfY = -1e9f;
    outDepth = 0.f;
    if (!m_sweFbo[m_sweIdx]) return false;
    const float u = x / kSweWorld + 0.5f;
    const float v = z / kSweWorld + 0.5f;
    if (u < 0.f || u >= 1.f || v < 0.f || v >= 1.f) return false;
    const int px = std::clamp((int)(u * kSweSize), 0, kSweSize - 1);
    const int py = std::clamp((int)(v * kSweSize), 0, kSweSize - 1);
    float cell[4] = {0.f, 0.f, 0.f, -3.f};
    glBindFramebuffer(GL_READ_FRAMEBUFFER, m_sweFbo[m_sweIdx]);
    glReadPixels(px, py, 1, 1, GL_RGBA, GL_FLOAT, cell);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    outDepth = cell[0];
    outSurfY = cell[0] + cell[3];
    return outDepth > 0.08f;
}

void Renderer::stepSwe(const Scene& scene, float dt, float time, const Entity* water,
                       const std::vector<WaterImpulse>& impulses) {
    if (!water || !m_sweProgPrep || !m_sweProgMom || !m_sweProgCont) return;
    const float dx = kSweWorld / (float)kSweSize; // 0.25m per cell
    const glm::mat4 wmW = scene.worldMatrix(water->id);
    const float seaLevel = wmW[3][1];
    // Compute the real ground floor from the lowest collidable surface (never float an invisible floor under raised water!)
    float floorY = -3.f;
    bool haveFloor = false;
    scene.forEach([&](const Entity& e) {
        if (e.shape == Shape::None || e.shape == Shape::Water || !e.collidable || !e.visible || e.player) return;
        const glm::mat4 wm = scene.meshMatrix(e.id);
        const glm::vec3 lh = scene.localHalfExtents(e);
        const float hy = std::abs(wm[0][1]) * lh.x + std::abs(wm[1][1]) * lh.y + std::abs(wm[2][1]) * lh.z;
        const float topY = wm[3][1] + hy;
        if (!haveFloor || topY < floorY) { floorY = topY; haveFloor = true; }
    });
    if (floorY > seaLevel - 1.f) floorY = seaLevel - 3.f;
    const float frameDt = std::clamp(dt, 0.001f, 0.033f);
    const bool spillMode = water->waterSpill;
    if (spillMode != m_swePrevSpill) { m_sweReset = true; m_swePrevSpill = spillMode; }
    const float spHalfX = std::clamp(glm::length(glm::vec3(wmW[0])) * 0.5f, 1.f, 14.f);
    const float spHalfZ = std::clamp(glm::length(glm::vec3(wmW[2])) * 0.5f, 1.f, 14.f);
    const float spillDepth = std::clamp(glm::length(glm::vec3(wmW[1])) * 3.2f, 3.0f, 5.5f);

    // Collect solid scene obstacles (platforms, walls, pillars, spheres) for exact bed height baking
    glm::vec4 obsPos[16] = {}, obsHalf[16] = {};
    int obsCount = 0;
    scene.forEach([&](const Entity& e) {
        if (obsCount >= 16 || e.shape == Shape::None || e.shape == Shape::Water || !e.collidable || !e.visible || e.player) return;
        const glm::mat4 wm = scene.meshMatrix(e.id);
        const glm::vec3 lh = scene.localHalfExtents(e);
        const float hx = std::abs(wm[0][0]) * lh.x + std::abs(wm[1][0]) * lh.y + std::abs(wm[2][0]) * lh.z;
        const float hy = std::abs(wm[0][1]) * lh.x + std::abs(wm[1][1]) * lh.y + std::abs(wm[2][1]) * lh.z;
        const float hz = std::abs(wm[0][2]) * lh.x + std::abs(wm[1][2]) * lh.y + std::abs(wm[2][2]) * lh.z;
        const float botY = wm[3][1] - hy;
        const float topY = wm[3][1] + hy;
        // Only bake objects actually touching/intersecting the water into the SWE bed (never floating cubes/balls in mid-air!)
        if (botY > seaLevel + 0.35f || topY < seaLevel - 1.5f) return;
        obsPos[obsCount]  = glm::vec4(wm[3][0], wm[3][1], wm[3][2], topY);
        obsHalf[obsCount] = glm::vec4(hx, hy, hz, e.shape == Shape::Sphere ? 1.f : 0.f);
        ++obsCount;
    });

    // Pack live impulses (splashes, wakes, moving objects)
    glm::vec4 imp[16] = {}, impVel[16] = {};
    int impCount = 0;
    for (const WaterImpulse& wi : impulses) {
        if (impCount >= 16) break;
        imp[impCount] = glm::vec4(wi.x, wi.z, std::max(wi.radius, 0.35f), -std::clamp(wi.strength, -0.6f, 0.6f) * 0.42f);
        impVel[impCount] = glm::vec4(0.f, 0.f, std::clamp(wi.strength, -0.6f, 0.6f) * 2.2f, 0.f);
        ++impCount;
    }

    // CFL-safe substepping matching swash-main/src/sim/Water.ts
    const float waveSpeed = std::sqrt(9.81f * 8.5f);
    const float maxSubDt = 0.52f * dx / std::max(waveSpeed, 1.f);
    const int steps = std::clamp((int)std::ceil(frameDt / maxSubDt), 1, 6);
    const float subDt = frameDt / (float)steps;

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glViewport(0, 0, kSweSize, kSweSize);
    glBindVertexArray(m_emptyVao);

    // 1. Prepare pass: update solid bed + apply impulses
    {
        const int src = m_sweIdx, dst = 1 - m_sweIdx;
        glUseProgram(m_sweProgPrep);
        glUniform1i(glGetUniformLocation(m_sweProgPrep, "uState"), 0);
        glUniform1f(glGetUniformLocation(m_sweProgPrep, "uDt"), subDt);
        glUniform1f(glGetUniformLocation(m_sweProgPrep, "uFrameDt"), frameDt);
        glUniform1f(glGetUniformLocation(m_sweProgPrep, "uDx"), dx);
        glUniform1f(glGetUniformLocation(m_sweProgPrep, "uSeaLevel"), seaLevel);
        glUniform1f(glGetUniformLocation(m_sweProgPrep, "uFloorY"), floorY);
        glUniform1f(glGetUniformLocation(m_sweProgPrep, "uTime"), time);
        glUniform1i(glGetUniformLocation(m_sweProgPrep, "uReset"), m_sweReset ? 1 : 0);
        glUniform1i(glGetUniformLocation(m_sweProgPrep, "uSpillMode"), spillMode ? 1 : 0);
        glUniform4f(glGetUniformLocation(m_sweProgPrep, "uSpillBounds"),
                    wmW[3][0] - spHalfX, wmW[3][2] - spHalfZ, wmW[3][0] + spHalfX, wmW[3][2] + spHalfZ);
        glUniform1f(glGetUniformLocation(m_sweProgPrep, "uSpillDepth"), spillDepth);
        glUniform1i(glGetUniformLocation(m_sweProgPrep, "uObsCount"), obsCount);
        if (obsCount > 0) {
            glUniform4fv(glGetUniformLocation(m_sweProgPrep, "uObsPos"), obsCount, glm::value_ptr(obsPos[0]));
            glUniform4fv(glGetUniformLocation(m_sweProgPrep, "uObsHalf"), obsCount, glm::value_ptr(obsHalf[0]));
        }
        glUniform1i(glGetUniformLocation(m_sweProgPrep, "uImpCount"), impCount);
        if (impCount > 0) {
            glUniform4fv(glGetUniformLocation(m_sweProgPrep, "uImp"), impCount, glm::value_ptr(imp[0]));
            glUniform4fv(glGetUniformLocation(m_sweProgPrep, "uImpVel"), impCount, glm::value_ptr(impVel[0]));
        }
        glBindFramebuffer(GL_FRAMEBUFFER, m_sweFbo[dst]);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, m_sweTex[src]);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        m_sweIdx = dst;
        m_sweReset = false;
    }

    // 2. Stelling & Duinmeijer (2003) substeps: Momentum -> Continuity
    for (int s = 0; s < steps; ++s) {
        {
            const int src = m_sweIdx, dst = 1 - m_sweIdx;
            glUseProgram(m_sweProgMom);
            glUniform1i(glGetUniformLocation(m_sweProgMom, "uState"), 0);
            glUniform1f(glGetUniformLocation(m_sweProgMom, "uDt"), subDt);
            glUniform1f(glGetUniformLocation(m_sweProgMom, "uDx"), dx);
            glUniform1f(glGetUniformLocation(m_sweProgMom, "uG"), 9.81f);
            glUniform1f(glGetUniformLocation(m_sweProgMom, "uManning"), 0.021f);
            glUniform1f(glGetUniformLocation(m_sweProgMom, "uCalm"), 0.01f);
            glUniform1i(glGetUniformLocation(m_sweProgMom, "uSpillMode"), spillMode ? 1 : 0);
            glBindFramebuffer(GL_FRAMEBUFFER, m_sweFbo[dst]);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, m_sweTex[src]);
            glDrawArrays(GL_TRIANGLES, 0, 3);
            m_sweIdx = dst;
        }
        {
            const int src = m_sweIdx, dst = 1 - m_sweIdx;
            glUseProgram(m_sweProgCont);
            glUniform1i(glGetUniformLocation(m_sweProgCont, "uState"), 0);
            glUniform1f(glGetUniformLocation(m_sweProgCont, "uDt"), subDt);
            glUniform1f(glGetUniformLocation(m_sweProgCont, "uDx"), dx);
            glUniform1f(glGetUniformLocation(m_sweProgCont, "uSeaLevel"), seaLevel);
            glUniform1f(glGetUniformLocation(m_sweProgCont, "uRim"), 6.f);
            glUniform1f(glGetUniformLocation(m_sweProgCont, "uTime"), time * water->waveSpeed);
            glUniform1f(glGetUniformLocation(m_sweProgCont, "uWaveAmp"), water->waveHeight);
            glUniform1i(glGetUniformLocation(m_sweProgCont, "uSpillMode"), spillMode ? 1 : 0);
            glBindFramebuffer(GL_FRAMEBUFFER, m_sweFbo[dst]);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, m_sweTex[src]);
            glDrawArrays(GL_TRIANGLES, 0, 3);
            m_sweIdx = dst;
        }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Renderer::addPuddle(const glm::vec3& pos, float maxRadius, float life) {
    // Merge slightly if close to an existing puddle so wet patches grow organically instead of stacking
    for (Puddle& p : m_puddles) {
        const float d = glm::length(glm::vec2(p.pos.x - pos.x, p.pos.z - pos.z));
        if (std::abs(p.pos.y - pos.y) < 0.45f && d < std::max(p.maxRadius, maxRadius) * 0.65f) {
            p.maxRadius = std::min(std::max(p.maxRadius, maxRadius) + 0.35f, 5.5f);
            p.age = std::min(p.age, 0.45f);
            p.life = std::max(p.life, life);
            return;
        }
    }
    if ((int)m_puddles.size() >= kMaxPuddles) {
        // Replace the oldest puddle
        int oldest = 0;
        for (int i = 1; i < (int)m_puddles.size(); ++i)
            if (m_puddles[i].age / m_puddles[i].life > m_puddles[oldest].age / m_puddles[oldest].life) oldest = i;
        m_puddles.erase(m_puddles.begin() + oldest);
    }
    m_splashSeed = m_splashSeed * 1664525u + 1013904223u;
    const float seed = (float)(m_splashSeed & 0xFFFFu) / 65535.f * 100.f;
    m_puddles.push_back({pos, 0.25f, std::clamp(maxRadius, 0.6f, 5.5f), 0.f, life, seed});
}

void Renderer::stepSplashes(const Scene& scene, const Entity* water, float dt, float time, const std::vector<WaterImpulse>& impulses) {
    auto rnd = [&]() {
        m_splashSeed = m_splashSeed * 1664525u + 1013904223u;
        return (float)(m_splashSeed & 0xFFFFFFu) / (float)0xFFFFFFu;
    };

    // Collect top surfaces of solid objects above water so droplets splash, pool & drip based on material!
    struct Surf { float mnX, mxX, mnZ, mxZ, topY, botY, roughness; bool isCurved; };
    std::vector<Surf> surfs;
    const float baseWaterY = water ? scene.worldMatrix(water->id)[3][1] : -1e9f;
    if (water) {
        scene.forEach([&](const Entity& e) {
            if (e.shape == Shape::None || e.shape == Shape::Water || !e.collidable || !e.visible || e.parent != scene.root()) return;
            const glm::mat4 wm = scene.meshMatrix(e.id);
            const glm::vec3 lh = scene.localHalfExtents(e);
            const float hx = std::abs(wm[0][0]) * lh.x + std::abs(wm[1][0]) * lh.y + std::abs(wm[2][0]) * lh.z;
            const float hy = std::abs(wm[0][1]) * lh.x + std::abs(wm[1][1]) * lh.y + std::abs(wm[2][1]) * lh.z;
            const float hz = std::abs(wm[0][2]) * lh.x + std::abs(wm[1][2]) * lh.y + std::abs(wm[2][2]) * lh.z;
            const float topY = wm[3][1] + hy;
            const float botY = wm[3][1] - hy;
            if (topY > baseWaterY - 0.5f && topY < baseWaterY + 12.f) {
                const Material em = scene.effectiveMaterial(e);
                const bool curved = (e.shape == Shape::Sphere || e.shape == Shape::Cylinder || e.shape == Shape::Torus);
                surfs.push_back({wm[3][0] - hx, wm[3][0] + hx, wm[3][2] - hz, wm[3][2] + hz, topY, botY, em.roughness, curved});
            }
        });
    }

    // Spawn 3D splash droplets & billowing white mist spray from water impulses
    if (water) {
        for (const WaterImpulse& imp : impulses) {
            const float absStr = std::abs(imp.strength);
            if (absStr < 0.01f) continue;
            const float sy = waterSurfaceY(scene, *water, imp.x, imp.z, time);
            const bool big = absStr > 0.06f;
            const int count = big ? std::clamp((int)(absStr * 65.f), 14, 42) : (absStr > 0.025f ? 5 : 2);
            for (int i = 0; i < count && (int)m_drops.size() < kMaxDrops; ++i) {
                const float ang = rnd() * 6.2831853f;
                const float rOff = std::sqrt(rnd()) * imp.radius * 0.65f;
                const bool isMist = (rnd() < (big ? 0.36f : 0.48f));
                const float spdOut = (big ? (2.2f + rnd() * 5.8f) : (0.8f + rnd() * 2.4f)) * (isMist ? 0.65f : 1.f);
                const float spdUp = (big ? (3.5f + rnd() * 7.5f * std::min(absStr * 4.f, 1.8f)) : (1.2f + rnd() * 2.6f)) * (isMist ? 0.72f : 1.f);
                SplashDrop d;
                d.pos = glm::vec3(imp.x + std::cos(ang) * rOff, sy + 0.08f, imp.z + std::sin(ang) * rOff);
                d.vel = glm::vec3(std::cos(ang) * spdOut, spdUp, std::sin(ang) * spdOut);
                d.age = 0.f;
                d.life = isMist ? (0.45f + rnd() * 0.55f) : (0.65f + rnd() * 0.85f);
                d.size = isMist ? (0.38f + rnd() * 0.65f) : (0.09f + rnd() * 0.14f);
                d.kind = isMist ? 1.f : 0.f;
                m_drops.push_back(d);
            }
            // Big splash right next to a platform edge also splashes a puddle onto the dry top!
            if (big) {
                for (const Surf& s : surfs) {
                    const float cx = std::clamp(imp.x, s.mnX, s.mxX);
                    const float cz = std::clamp(imp.z, s.mnZ, s.mxZ);
                    const float d = glm::length(glm::vec2(cx - imp.x, cz - imp.z));
                    if (d < imp.radius * 1.8f && s.topY - sy < 3.5f) {
                        addPuddle(glm::vec3(cx, s.topY, cz), 1.4f + std::min(absStr * 4.f, 2.2f), 18.f);
                    }
                }
            }
        }
    }

    // Localized SPH-style fluid coupling between nearby airborne droplets (pressure repulsion + viscosity)
    const size_t nDrops = m_drops.size();
    const float hRad = 0.55f;
    const float hRad2 = hRad * hRad;
    for (size_t i = 0; i < nDrops; ++i) {
        SplashDrop& a = m_drops[i];
        if (a.kind > 0.5f) continue; // only fluid droplets interact with SPH pressure/viscosity
        const size_t jEnd = std::min(nDrops, i + 28); // fast bounded neighborhood pass
        for (size_t j = i + 1; j < jEnd; ++j) {
            SplashDrop& b = m_drops[j];
            if (b.kind > 0.5f) continue;
            const glm::vec3 d = b.pos - a.pos;
            const float d2 = glm::dot(d, d);
            if (d2 <= 1e-4f || d2 >= hRad2) continue;
            const float dist = std::sqrt(d2);
            const float q = 1.f - dist / hRad;
            const glm::vec3 n = d / dist;
            // Pressure repulsion keeps droplets forming organic fluid sheets instead of clumping to one point
            const float press = q * q * 6.5f * dt;
            a.vel -= n * press;
            b.vel += n * press;
            // Viscosity blends relative velocities gently for cohesive liquid motion
            const glm::vec3 dv = (b.vel - a.vel) * (0.14f * q * dt);
            a.vel += dv;
            b.vel -= dv;
        }
    }

    // Update airborne droplets (gravity, light air drag, puddle spawning when hitting dry surfaces)
    for (int i = (int)m_drops.size() - 1; i >= 0; --i) {
        SplashDrop& d = m_drops[i];
        d.age += dt;
        if (d.age >= d.life) { m_drops[i] = m_drops.back(); m_drops.pop_back(); continue; }
        const float grav = (d.kind > 0.5f) ? 3.2f : 9.81f;
        d.vel.y -= grav * dt;
        const float airDrag = std::clamp(1.f - (d.kind > 0.5f ? 2.6f : 0.35f) * dt, 0.2f, 1.f);
        d.vel *= airDrag;
        if (d.kind > 0.5f) d.size += dt * 0.55f; // mist puffs gently expand as they fade
        d.pos += d.vel * dt;

        // Check droplet falling back into the water surface -> feeds a real ripple back into the GPU heightfield!
        if (d.kind < 0.5f && d.vel.y < -0.5f && water) {
            const float sy = waterSurfaceY(scene, *water, d.pos.x, d.pos.z, time);
            if (d.pos.y <= sy + 0.04f && (int)m_returnImpulses.size() < 8) {
                const float rStr = std::clamp(-d.vel.y * 0.0045f * (d.size / 0.14f), 0.004f, 0.025f);
                m_returnImpulses.push_back({d.pos.x, d.pos.z, 0.45f + d.size * 2.f, rStr});
                m_drops[i] = m_drops.back(); m_drops.pop_back();
                continue;
            }
        }
        // Check droplet landing on a solid surface above water -> forms/grows a wet puddle that slowly evaporates!
        if (d.kind < 0.5f && d.vel.y < 0.f) {
            for (const Surf& s : surfs) {
                if (d.pos.x >= s.mnX && d.pos.x <= s.mxX && d.pos.z >= s.mnZ && d.pos.z <= s.mxZ &&
                    d.pos.y <= s.topY + 0.08f && d.pos.y >= s.topY - 0.6f) {
                    if (rnd() < 0.35f) addPuddle(glm::vec3(d.pos.x, s.topY, d.pos.z), 1.15f + rnd() * 0.9f, 16.f + rnd() * 6.f);
                    m_drops[i] = m_drops.back(); m_drops.pop_back();
                    break;
                }
            }
        }
    }

    // Update puddle spread & slow evaporation lifecycle
    for (int i = (int)m_puddles.size() - 1; i >= 0; --i) {
        Puddle& p = m_puddles[i];
        p.age += dt;
        if (p.age >= p.life) { m_puddles.erase(m_puddles.begin() + i); continue; }
        const float spreadT = std::clamp(p.age / 0.85f, 0.f, 1.f);
        const float easeOut = 1.f - (1.f - spreadT) * (1.f - spreadT);
        p.radius = p.maxRadius * (0.35f + 0.65f * easeOut);

        // Material-aware dripping: smooth/metallic/curved surfaces shed real falling water drips off their edges!
        for (const Surf& s : surfs) {
            if (p.pos.x >= s.mnX - 0.2f && p.pos.x <= s.mxX + 0.2f &&
                p.pos.z >= s.mnZ - 0.2f && p.pos.z <= s.mxZ + 0.2f &&
                std::abs(p.pos.y - s.topY) < 0.6f) {
                const float shedRate = (1.f - glm::clamp(s.roughness, 0.f, 1.f)) * (s.isCurved ? 1.8f : 1.0f);
                if (shedRate > 0.25f && (int)m_drops.size() < kMaxDrops && rnd() < std::min(shedRate * dt * 2.5f, 0.35f)) {
                    const float edgePick = rnd();
                    float dx = p.pos.x, dz = p.pos.z;
                    if (edgePick < 0.25f) dx = s.mnX - 0.05f;
                    else if (edgePick < 0.5f) dx = s.mxX + 0.05f;
                    else if (edgePick < 0.75f) dz = s.mnZ - 0.05f;
                    else dz = s.mxZ + 0.05f;
                    SplashDrop drip;
                    drip.pos = glm::vec3(dx, s.topY - 0.05f, dz);
                    drip.vel = glm::vec3((rnd() - 0.5f) * 0.25f, -0.35f - rnd() * 0.6f, (rnd() - 0.5f) * 0.25f);
                    drip.age = 0.f;
                    drip.life = 0.75f + rnd() * 0.5f;
                    drip.size = 0.06f + rnd() * 0.06f;
                    drip.kind = 0.f;
                    m_drops.push_back(drip);
                }
                break;
            }
        }
    }
}

void Renderer::drawSplashes(const glm::mat4& vp, const Camera& cam, const Environment& env, const glm::vec3& sun) {
    if (m_drops.empty() || !m_splashProg) return;
    static std::vector<float> buf;
    buf.resize(m_drops.size() * 10);
    for (size_t i = 0; i < m_drops.size(); ++i) {
        const SplashDrop& d = m_drops[i];
        const float t = d.age / std::max(d.life, 0.01f);
        const float fadeIn = std::clamp(t / 0.08f, 0.f, 1.f);
        const float fadeOut = std::pow(1.f - t, d.kind > 0.5f ? 1.5f : 1.1f);
        float* o = &buf[i * 10];
        o[0] = d.pos.x; o[1] = d.pos.y; o[2] = d.pos.z;
        o[3] = d.vel.x; o[4] = d.vel.y; o[5] = d.vel.z;
        o[6] = fadeIn * fadeOut * (d.kind > 0.5f ? 0.58f : 0.88f);
        o[7] = d.size; o[8] = d.kind; o[9] = t;
    }
    glBindBuffer(GL_ARRAY_BUFFER, m_splashVbo);
    glBufferSubData(GL_ARRAY_BUFFER, 0, buf.size() * sizeof(float), buf.data());

    const glm::vec3 forward = cam.forward();
    const glm::vec3 right = glm::normalize(glm::cross(forward, glm::vec3(0.f, 1.f, 0.f)));
    const glm::vec3 up = glm::normalize(glm::cross(right, forward));
    const float day = glm::clamp(sun.y * 2.5f + 0.35f, 0.15f, 1.f);
    const glm::vec3 sunCol = glm::mix(glm::vec3(1.f, 0.65f, 0.4f), glm::vec3(1.f, 0.96f, 0.9f), glm::clamp(sun.y * 2.f, 0.f, 1.f)) * day * env.sunIntensity;
    const glm::vec3 ambCol = glm::vec3(0.55f, 0.68f, 0.82f) * (0.35f + 0.65f * day) * env.ambient;

    glUseProgram(m_splashProg);
    glUniformMatrix4fv(glGetUniformLocation(m_splashProg, "uViewProj"), 1, GL_FALSE, glm::value_ptr(vp));
    glUniform3fv(glGetUniformLocation(m_splashProg, "uCamRight"), 1, glm::value_ptr(right));
    glUniform3fv(glGetUniformLocation(m_splashProg, "uCamUp"), 1, glm::value_ptr(up));
    glUniform3fv(glGetUniformLocation(m_splashProg, "uSunColor"), 1, glm::value_ptr(sunCol));
    glUniform3fv(glGetUniformLocation(m_splashProg, "uAmbColor"), 1, glm::value_ptr(ambCol));

    glBindVertexArray(m_splashVao);
    glDrawArraysInstanced(GL_TRIANGLES, 0, 6, (int)m_drops.size());
    glBindVertexArray(0);
}

void Renderer::spawnFluidBlock(const glm::vec3& center, int nx, int ny, int nz, float spacing) {
    m_fluid.spawnBlock(center, nx, ny, nz, spacing, glm::vec3(0.f, -1.5f, 0.f));
}

void Renderer::drawFluidParticles(const glm::mat4& vp, const Camera& cam, const Environment& env, const glm::vec3& sun) {
    const auto& pts = m_fluid.particles();
    if (pts.empty() || !m_splashProg) return;
    static std::vector<float> buf;
    const size_t cnt = std::min(pts.size(), (size_t)2200);
    buf.resize(cnt * 10);
    for (size_t i = 0; i < cnt; ++i) {
        const FluidParticle& p = pts[i];
        float* o = &buf[i * 10];
        o[0] = p.pos.x; o[1] = p.pos.y; o[2] = p.pos.z;
        o[3] = p.vel.x; o[4] = p.vel.y; o[5] = p.vel.z;
        // Overlapping smooth glossy blue-turquoise water spheres read like a continuous liquid body!
        o[6] = 0.76f;
        o[7] = m_fluid.particleRadius * (3.1f + p.speedFoam * 0.35f);
        o[8] = p.speedFoam > 0.72f ? 1.f : 0.f; // stay crystal blue/teal unless splashing super fast
        o[9] = p.speedFoam;
    }
    glBindBuffer(GL_ARRAY_BUFFER, m_splashVbo);
    glBufferSubData(GL_ARRAY_BUFFER, 0, buf.size() * sizeof(float), buf.data());

    const glm::vec3 forward = cam.forward();
    const glm::vec3 right = glm::normalize(glm::cross(forward, glm::vec3(0.f, 1.f, 0.f)));
    const glm::vec3 up = glm::normalize(glm::cross(right, forward));
    const float day = glm::clamp(sun.y * 2.5f + 0.35f, 0.15f, 1.f);
    const glm::vec3 sunCol = glm::mix(glm::vec3(0.30f, 0.75f, 0.88f), glm::vec3(0.45f, 0.88f, 0.96f), glm::clamp(sun.y * 2.f, 0.f, 1.f)) * day * env.sunIntensity;
    const glm::vec3 ambCol = glm::vec3(0.06f, 0.46f, 0.62f) * (0.55f + 0.45f * day) * env.ambient;

    glUseProgram(m_splashProg);
    glUniformMatrix4fv(glGetUniformLocation(m_splashProg, "uViewProj"), 1, GL_FALSE, glm::value_ptr(vp));
    glUniform3fv(glGetUniformLocation(m_splashProg, "uCamRight"), 1, glm::value_ptr(right));
    glUniform3fv(glGetUniformLocation(m_splashProg, "uCamUp"), 1, glm::value_ptr(up));
    glUniform3fv(glGetUniformLocation(m_splashProg, "uSunColor"), 1, glm::value_ptr(sunCol));
    glUniform3fv(glGetUniformLocation(m_splashProg, "uAmbColor"), 1, glm::value_ptr(ambCol));

    glBindVertexArray(m_splashVao);
    glDrawArraysInstanced(GL_TRIANGLES, 0, 6, (int)cnt);
    glBindVertexArray(0);
}

// ---------------------------------------------------------------------------
// Shadow map: orthographic view from the sun, fitted around the area in front of the camera.
// ---------------------------------------------------------------------------
void Renderer::ensureShadowSize(int size) {
    if (size == m_shadowSize || !m_shadowTex) return;
    m_shadowSize = size;
    glBindTexture(GL_TEXTURE_2D, m_shadowTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, size, size, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
}

void Renderer::renderShadowMap(const Scene& scene, const Camera& cam, const glm::vec3& sun, float extent, glm::mat4& lightVP) {
    glm::vec3 center = cam.position + cam.forward() * 24.f;
    center.y = 0.f;
    const glm::vec3 up = std::abs(sun.y) > 0.98f ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0);
    const float eyeDist = std::max(120.f, extent * 1.6f);
    const glm::mat4 lightView = glm::lookAt(center + sun * eyeDist, center, up);

    // Snap to shadow-texel increments so shadows don't shimmer while the camera moves
    glm::vec4 c = lightView * glm::vec4(center, 1.f);
    const float texel = 2.f * extent / (float)m_shadowSize;
    c.x = std::round(c.x / texel) * texel;
    c.y = std::round(c.y / texel) * texel;
    const glm::mat4 lightProj = glm::ortho(c.x - extent, c.x + extent, c.y - extent, c.y + extent, 1.f, eyeDist + extent * 1.5f + 200.f);
    lightVP = lightProj * lightView;

    glBindFramebuffer(GL_FRAMEBUFFER, m_shadowFbo);
    glViewport(0, 0, m_shadowSize, m_shadowSize);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDisable(GL_CULL_FACE);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(2.f, 4.f);
    glUseProgram(m_shadowProg);
    glUniformMatrix4fv(glGetUniformLocation(m_shadowProg, "uLightVP"), 1, GL_FALSE, glm::value_ptr(lightVP));
    const int uModel = glGetUniformLocation(m_shadowProg, "uModel");
    scene.forEach([&](const Entity& e) {
        if (e.shape == Shape::None || e.shape == Shape::Water || scene.effectiveMaterial(e).transparency > 0.5f) return;
        const Mesh* mesh = meshFor(scene, e);
        if (!mesh) return;
        const glm::mat4 model = scene.meshMatrix(e.id);
        glUniformMatrix4fv(uModel, 1, GL_FALSE, glm::value_ptr(model));
        drawMesh(*mesh);
    });
    glDisable(GL_POLYGON_OFFSET_FILL);
}

// ---------------------------------------------------------------------------
// Main render
// ---------------------------------------------------------------------------
void Renderer::render(const Scene& scene, const Camera& cam, float time, const std::vector<WaterImpulse>& impulses) {
    const Environment& env = scene.environment;
    const glm::vec3 sun = env.sunDirection();
    const glm::mat4 view = cam.view();
    const glm::mat4 proj = cam.projection((float)m_w / (float)m_h);
    const glm::mat4 vp = proj * view;

    // ---- Water bookkeeping
    const Entity* primaryWater = nullptr;
    scene.forEach([&](const Entity& e) { if (!primaryWater && e.shape == Shape::Water) primaryWater = &e; });
    const float waterY = primaryWater ? scene.worldMatrix(primaryWater->id)[3][1] : -1e9f;
    bool underwater = false;
    if (const Entity* w = waterAt(scene, cam.position.x, cam.position.z)) {
        if (!w->waterSpill) {
            underwater = cam.position.y < waterSurfaceY(scene, *w, cam.position.x, cam.position.z, time);
        }
    }
    float fogDensity = env.fogDensity;
    glm::vec3 fogTint = env.fogTint;
    if (underwater) { fogDensity = 0.045f; fogTint = glm::vec3(0.12f, 0.5f, 0.62f); }

    // ---- Interactive ripples (splashes, wakes): simulate on the GPU around the camera
    std::vector<glm::vec4> waterObs;
    {
        const float texel = kRippleWorld / (float)kRippleSize;
        const glm::vec2 snapped(std::round(cam.position.x / texel) * texel, std::round(cam.position.z / texel) * texel);
        const float dt = std::clamp(time - m_lastTime, 0.f, 0.1f);
        m_lastTime = time;
        const int steps = std::clamp((int)std::round(dt * 60.f), 1, 4);
        static const std::vector<WaterImpulse> none;
        if (primaryWater) {
            scene.forEach([&](const Entity& e) {
                if ((int)waterObs.size() >= 16 || e.shape == Shape::None || e.shape == Shape::Water || !e.collidable || !e.visible || e.parent != scene.root() || e.player) return;
                const glm::mat4 wm = scene.meshMatrix(e.id);
                const glm::vec3 lh = scene.localHalfExtents(e);
                const float hx = std::abs(wm[0][0]) * lh.x + std::abs(wm[1][0]) * lh.y + std::abs(wm[2][0]) * lh.z;
                const float hy = std::abs(wm[0][1]) * lh.x + std::abs(wm[1][1]) * lh.y + std::abs(wm[2][1]) * lh.z;
                const float hz = std::abs(wm[0][2]) * lh.x + std::abs(wm[1][2]) * lh.y + std::abs(wm[2][2]) * lh.z;
                if (wm[3][1] + hy > waterY - 1.5f && wm[3][1] - hy < waterY + 2.5f) {
                    waterObs.push_back(glm::vec4(wm[3][0] - hx, wm[3][2] - hz, wm[3][0] + hx, wm[3][2] + hz));
                }
            });
        }
        // Merge live scene impulses + closed-loop droplet return ripples into the GPU heightfield!
        std::vector<WaterImpulse> combined;
        if (env.waterInteraction) {
            combined.reserve(impulses.size() + m_returnImpulses.size());
            for (const WaterImpulse& imp : impulses) if (combined.size() < 16) combined.push_back(imp);
            for (const WaterImpulse& imp : m_returnImpulses) if (combined.size() < 16) combined.push_back(imp);
        }
        m_returnImpulses.clear();
        stepRipples(snapped, combined, waterObs, steps);
        stepSwe(scene, dt, time, primaryWater, combined);
        // Active exact underwater query: read the 1x1 live SWE texel (h, u, v, bed) right at the camera's XZ!
        if (primaryWater && primaryWater->waterSpill) {
            const float u = cam.position.x / kSweWorld + 0.5f;
            const float v = cam.position.z / kSweWorld + 0.5f;
            if (u >= 0.f && u < 1.f && v >= 0.f && v < 1.f) {
                const int px = std::clamp((int)(u * kSweSize), 0, kSweSize - 1);
                const int py = std::clamp((int)(v * kSweSize), 0, kSweSize - 1);
                float cell[4] = {0.f, 0.f, 0.f, -3.f};
                glBindFramebuffer(GL_READ_FRAMEBUFFER, m_sweFbo[m_sweIdx]);
                glReadPixels(px, py, 1, 1, GL_RGBA, GL_FLOAT, cell);
                glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
                const float h = cell[0];
                const float bed = cell[3];
                const float surfY = h + bed;
                underwater = (h > 0.04f && cam.position.y < surfY - 0.02f && cam.position.y >= bed - 0.2f);
                if (underwater) {
                    fogDensity = 0.045f;
                    fogTint = glm::vec3(0.12f, 0.5f, 0.62f);
                } else {
                    fogDensity = env.fogDensity;
                    fogTint = env.fogTint;
                }
            } else {
                underwater = false;
                fogDensity = env.fogDensity;
                fogTint = env.fogTint;
            }
        }
        stepSplashes(scene, primaryWater, dt, time, env.waterInteraction ? impulses : none);
    }

    // ---- 1. Shadow map (sun by day, moon by night)
    const glm::vec3 lightDir = sun.y >= -0.02f ? sun : -sun;      // matches lightDir() in the shaders
    const bool shadowOn = env.shadows && lightDir.y > 0.03f;
    glm::mat4 lightVP(1.f);
    ensureShadowSize(env.shadowQuality <= 0 ? 1024 : env.shadowQuality >= 2 ? 4096 : 2048);
    if (shadowOn) renderShadowMap(scene, cam, lightDir, std::clamp(env.shadowDistance, 10.f, 400.f), lightVP);

    // ---- Point and spot lights
    float lightPos[16 * 4] = {}, lightCol[16 * 4] = {}, lightDirA[16 * 4] = {};
    int lightCount = 0;
    scene.forEach([&](const Entity& e) {
        if (e.lightType == 0 || !e.visible || lightCount >= 16) return;
        const glm::mat4 w = scene.worldMatrix(e.id);
        const glm::vec3 pos = glm::vec3(w[3]);
        const glm::vec3 dir = glm::normalize(glm::vec3(w * glm::vec4(0.f, 0.f, -1.f, 0.f)));
        float cosOuter = -1.f, cosInner = -1.f;
        if (e.lightType == 2) {
            const float outer = glm::radians(glm::clamp(e.spotAngle, 2.f, 170.f) * 0.5f);
            const float inner = outer * (1.f - glm::clamp(e.spotSoftness, 0.f, 0.95f));
            cosOuter = std::cos(outer); cosInner = std::cos(inner);
        }
        const int i = lightCount++;
        const glm::vec3 col = e.lightColor * e.lightIntensity;
        for (int k = 0; k < 3; ++k) { lightPos[i * 4 + k] = pos[k]; lightCol[i * 4 + k] = col[k]; lightDirA[i * 4 + k] = dir[k]; }
        lightPos[i * 4 + 3] = std::max(e.lightRange, 0.1f);
        lightCol[i * 4 + 3] = cosInner;
        lightDirA[i * 4 + 3] = cosOuter;
    });

    // ---- Drawing helpers shared by the main pass and the reflection pass
    struct View { glm::mat4 vp; glm::vec3 pos; int w, h; };
#if defined(FORGE_IOS) || defined(__ANDROID__)
    const int stepsTable[3] = {6, 10, 14};
#else
    const int stepsTable[3] = {16, 28, 48};
#endif

    auto drawSky = [&](const View& v, int steps, int cloudsMode) {
        glDisable(GL_DEPTH_TEST);
        glUseProgram(m_skyProg);
        setSkyUniforms(m_skyProg, env, sun);
        glUniformMatrix4fv(glGetUniformLocation(m_skyProg, "uInvVP"), 1, GL_FALSE, glm::value_ptr(glm::inverse(v.vp)));
        glUniform3fv(glGetUniformLocation(m_skyProg, "uCamPos"), 1, glm::value_ptr(v.pos));
        glUniform2f(glGetUniformLocation(m_skyProg, "uRes"), (float)v.w, (float)v.h);
        glUniform1f(glGetUniformLocation(m_skyProg, "uTime"), time);
        glUniform1f(glGetUniformLocation(m_skyProg, "uCoverage"), env.cloudCoverage);
        glUniform1f(glGetUniformLocation(m_skyProg, "uDensity"), env.cloudDensity);
        glUniform1f(glGetUniformLocation(m_skyProg, "uWind"), env.cloudWind);
        glUniform1f(glGetUniformLocation(m_skyProg, "uCloudBase"), env.cloudAltitude);
        glUniform1f(glGetUniformLocation(m_skyProg, "uCloudThick"), env.cloudThickness);
        glUniform1f(glGetUniformLocation(m_skyProg, "uCloudBright"), env.cloudBrightness);
        glUniform1i(glGetUniformLocation(m_skyProg, "uSteps"), steps);
        glUniform1i(glGetUniformLocation(m_skyProg, "uCloudsOn"), cloudsMode);
        glBindVertexArray(m_emptyVao);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
    };

    auto drawEntities = [&](const View& v, bool transparentPass, const glm::vec4& clip) {
        glUseProgram(m_meshProg);
        setSkyUniforms(m_meshProg, env, sun);
        glUniformMatrix4fv(glGetUniformLocation(m_meshProg, "uViewProj"), 1, GL_FALSE, glm::value_ptr(v.vp));
        glUniform3fv(glGetUniformLocation(m_meshProg, "uCamPos"), 1, glm::value_ptr(v.pos));
        glUniform4fv(glGetUniformLocation(m_meshProg, "uClipPlane"), 1, glm::value_ptr(clip));
        glUniform1f(glGetUniformLocation(m_meshProg, "uFogDensity"), fogDensity);
        glUniform1f(glGetUniformLocation(m_meshProg, "uFogHeight"), env.fogHeightFalloff);
        glUniform1f(glGetUniformLocation(m_meshProg, "uShadowSoft"), env.shadowSoftness);
        glUniform1i(glGetUniformLocation(m_meshProg, "uLightCount"), lightCount);
        if (lightCount > 0) {
            glUniform4fv(glGetUniformLocation(m_meshProg, "uLightPos"), lightCount, lightPos);
            glUniform4fv(glGetUniformLocation(m_meshProg, "uLightColor"), lightCount, lightCol);
            glUniform4fv(glGetUniformLocation(m_meshProg, "uLightDir"), lightCount, lightDirA);
        }
        glUniform3fv(glGetUniformLocation(m_meshProg, "uFogTint"), 1, glm::value_ptr(fogTint));
        glUniform1f(glGetUniformLocation(m_meshProg, "uWaterY"), waterY);
        glUniform1f(glGetUniformLocation(m_meshProg, "uTime"), time);
const float reflBoost = (env.reflections > 0) ? (0.12f * (float)env.reflections) : 0.f;
glUniform1f(glGetUniformLocation(m_meshProg, "uReflBoost"), reflBoost);
glUniform4f(glGetUniformLocation(m_meshProg, "uReflSkyInfo"), env.clouds ? 1.f : 0.f, env.cloudCoverage, env.cloudDensity, env.cloudWind);
if (env.reflections > 0) {
struct WsCand { float d2; glm::vec4 pos, rot, box, col, col2, mat; };
std::vector<WsCand> cands;
scene.forEach([&](const Entity& re) {
const bool isHiddenPlayerHead = (!re.visible && re.name == "Head" && re.parent != 0); if (re.shape == Shape::None || re.shape == Shape::Water || (!re.visible && !isHiddenPlayerHead)) return;
const Material rm = scene.effectiveMaterial(re);
if (rm.transparency >= 0.92f) return;
const glm::mat4 wm = scene.meshMatrix(re.id);
const glm::vec3 wp(wm[3]);
const glm::vec3 sx(glm::length(wm[0]), glm::length(wm[1]), glm::length(wm[2]));
const glm::vec3 he = scene.localHalfExtents(re) * sx;
const glm::vec3 worldHe = glm::abs(glm::vec3(wm[0])) * scene.localHalfExtents(re).x
+ glm::abs(glm::vec3(wm[1])) * scene.localHalfExtents(re).y
+ glm::abs(glm::vec3(wm[2])) * scene.localHalfExtents(re).z;
if (worldHe.x > 45.f && worldHe.z > 45.f) return;
glm::mat3 rotMat(
sx.x > 1e-5f ? glm::vec3(wm[0]) / sx.x : glm::vec3(1, 0, 0),
sx.y > 1e-5f ? glm::vec3(wm[1]) / sx.y : glm::vec3(0, 1, 0),
sx.z > 1e-5f ? glm::vec3(wm[2]) / sx.z : glm::vec3(0, 0, 1)
);
glm::quat qInv = glm::conjugate(glm::quat_cast(rotMat));
const glm::vec3 clamped = glm::clamp(v.pos, wp - worldHe, wp + worldHe);
const glm::vec3 dv = clamped - v.pos;
float sid = 1.f;
if (re.shape == Shape::Sphere) sid = 2.f;
else if (re.shape == Shape::Cylinder) sid = 4.f;
else if (re.shape == Shape::Torus) sid = 5.f;
cands.push_back({glm::dot(dv, dv), glm::vec4(wp, sid), glm::vec4(qInv.x, qInv.y, qInv.z, qInv.w), glm::vec4(he, rm.metallic), glm::vec4(rm.color, rm.roughness), glm::vec4(rm.color2, (float)rm.pattern), glm::vec4(rm.metallic, rm.roughness, rm.patternScale, 0.f)});
});
std::sort(cands.begin(), cands.end(), [](const WsCand& a, const WsCand& b) { return b.d2 > a.d2; });
if (cands.size() > 24) cands.resize(24);
const int cnt = (int)cands.size();
glUniform1i(glGetUniformLocation(m_meshProg, "uWsCount"), cnt);
if (cnt > 0) {
glm::vec4 posArr[24], rotArr[24], boxArr[24], colArr[24], col2Arr[24], matArr[24];
for (int k = 0; cnt > k; ++k) { posArr[k] = cands[k].pos; rotArr[k] = cands[k].rot; boxArr[k] = cands[k].box; colArr[k] = cands[k].col; col2Arr[k] = cands[k].col2; matArr[k] = cands[k].mat; }
glUniform4fv(glGetUniformLocation(m_meshProg, "uWsPos"), cnt, glm::value_ptr(posArr[0]));
glUniform4fv(glGetUniformLocation(m_meshProg, "uWsRot"), cnt, glm::value_ptr(rotArr[0]));
glUniform4fv(glGetUniformLocation(m_meshProg, "uWsBox"), cnt, glm::value_ptr(boxArr[0]));
glUniform4fv(glGetUniformLocation(m_meshProg, "uWsCol"), cnt, glm::value_ptr(colArr[0]));
glUniform4fv(glGetUniformLocation(m_meshProg, "uWsCol2"), cnt, glm::value_ptr(col2Arr[0]));
                glUniform4fv(glGetUniformLocation(m_meshProg, "uWsMat"), cnt, glm::value_ptr(matArr[0]));
}
} else {
glUniform1i(glGetUniformLocation(m_meshProg, "uWsCount"), 0);
}
glUniform1i(glGetUniformLocation(m_meshProg, "uCaustics"), (env.caustics && primaryWater) ? 1 : 0);
        if (primaryWater) {
            const glm::mat4 wm = scene.meshMatrix(primaryWater->id);
            const glm::vec3 wp(wm[3]);
            const glm::vec3 lh = scene.localHalfExtents(*primaryWater);
            const float hx = std::abs(wm[0][0]) * lh.x + std::abs(wm[1][0]) * lh.y + std::abs(wm[2][0]) * lh.z;
            const float hz = std::abs(wm[0][2]) * lh.x + std::abs(wm[1][2]) * lh.y + std::abs(wm[2][2]) * lh.z;
            glUniform4f(glGetUniformLocation(m_meshProg, "uWaterBounds"), wp.x - hx, wp.z - hz, wp.x + hx, wp.z + hz);
            glUniform1f(glGetUniformLocation(m_meshProg, "uWaterWaveAmp"), primaryWater->waveHeight);
            glUniform1f(glGetUniformLocation(m_meshProg, "uWaterWaveSpeed"), primaryWater->waveSpeed);
            glUniform1f(glGetUniformLocation(m_meshProg, "uWaterSpacing"), std::max(std::abs(wm[0][0]), std::abs(wm[2][2])) / 256.f);
        } else {
            glUniform4f(glGetUniformLocation(m_meshProg, "uWaterBounds"), -1e9f, -1e9f, 1e9f, 1e9f);
            glUniform1f(glGetUniformLocation(m_meshProg, "uWaterWaveAmp"), 0.f);
            glUniform1f(glGetUniformLocation(m_meshProg, "uWaterWaveSpeed"), 1.f);
            glUniform1f(glGetUniformLocation(m_meshProg, "uWaterSpacing"), 1.f);
        }
        // Upload active lingering puddles (wetness, foam rim, evaporation)
        const int pCount = std::min((int)m_puddles.size(), kMaxPuddles);
        glUniform1i(glGetUniformLocation(m_meshProg, "uPuddleCount"), pCount);
        if (pCount > 0) {
            glm::vec4 pPos[kMaxPuddles], pMeta[kMaxPuddles];
            for (int i = 0; i < pCount; ++i) {
                const Puddle& p = m_puddles[i];
                const float t = std::clamp(p.age / std::max(p.life, 0.1f), 0.f, 1.f);
                // Wetness holds strong while fresh, then slowly evaporates over the last 65% of life
                const float wet = 1.f - glm::smoothstep(0.32f, 1.f, t);
                // Frothy white foam rim stays bright at the start, then dissolves slowly
                const float foam = 1.f - glm::smoothstep(0.05f, 0.42f, t);
                pPos[i] = glm::vec4(p.pos.x, p.pos.y, p.pos.z, p.radius);
                pMeta[i] = glm::vec4(wet, foam, p.seed, p.age);
            }
            glUniform4fv(glGetUniformLocation(m_meshProg, "uPuddles"), pCount, glm::value_ptr(pPos[0]));
            glUniform4fv(glGetUniformLocation(m_meshProg, "uPuddleMeta"), pCount, glm::value_ptr(pMeta[0]));
        }
        glUniform1i(glGetUniformLocation(m_meshProg, "uShadowOn"), shadowOn ? 1 : 0);
        glUniform1i(glGetUniformLocation(m_meshProg, "uSweSpill"), (primaryWater && primaryWater->waterSpill) ? 1 : 0);
        glUniform1f(glGetUniformLocation(m_meshProg, "uSweSize"), kSweWorld);
        glActiveTexture(GL_TEXTURE5);
        glBindTexture(GL_TEXTURE_2D, m_sweTex[m_sweIdx]);
        glUniform1i(glGetUniformLocation(m_meshProg, "uSwe"), 5);
        glActiveTexture(GL_TEXTURE0);
        glUniformMatrix4fv(glGetUniformLocation(m_meshProg, "uLightVP"), 1, GL_FALSE, glm::value_ptr(lightVP));
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, m_shadowTex);
        glUniform1i(glGetUniformLocation(m_meshProg, "uShadowMap"), 1);
        glUniform1i(glGetUniformLocation(m_meshProg, "uTex"), 2);
        glUniform1i(glGetUniformLocation(m_meshProg, "uNormalTex"), 3);
        glUniform1i(glGetUniformLocation(m_meshProg, "uRoughTex"), 4);
        glActiveTexture(GL_TEXTURE0);
        const int uHasNormal = glGetUniformLocation(m_meshProg, "uHasNormal");
        const int uHasRough = glGetUniformLocation(m_meshProg, "uHasRough");
        const int uNormalStrength = glGetUniformLocation(m_meshProg, "uNormalStrength");
        const int uNormalFlipY = glGetUniformLocation(m_meshProg, "uNormalFlipY");
        const int uRoughInvert = glGetUniformLocation(m_meshProg, "uRoughInvert");
        const int uModel = glGetUniformLocation(m_meshProg, "uModel");
        const int uColor = glGetUniformLocation(m_meshProg, "uColor");
        const int uColor2 = glGetUniformLocation(m_meshProg, "uColor2");
        const int uMetal = glGetUniformLocation(m_meshProg, "uMetallic");
        const int uRough = glGetUniformLocation(m_meshProg, "uRoughness");
        const int uEmis  = glGetUniformLocation(m_meshProg, "uEmissive");
        const int uPattern = glGetUniformLocation(m_meshProg, "uPattern");
        const int uPatScale = glGetUniformLocation(m_meshProg, "uPatternScale");
        const int uHasTex = glGetUniformLocation(m_meshProg, "uHasTex");
        const int uTiling = glGetUniformLocation(m_meshProg, "uTiling");
        scene.forEach([&](const Entity& e) {
            if (e.shape == Shape::None || e.shape == Shape::Water || !e.visible) return;
            const Material m = scene.effectiveMaterial(e);
            if (m.transparency >= 0.99f) return;
            if ((m.transparency > 0.01f) != transparentPass) return;
            const Mesh* mesh = meshFor(scene, e);
            if (!mesh) return;
            const glm::mat4 model = scene.meshMatrix(e.id);
            glUniformMatrix4fv(uModel, 1, GL_FALSE, glm::value_ptr(model));
            glUniform4f(uColor, m.color.r, m.color.g, m.color.b, 1.f - m.transparency);
            glUniform3fv(uColor2, 1, glm::value_ptr(m.color2));
            glUniform1f(uMetal, m.metallic);
            glUniform1f(uRough, m.roughness);
            glUniform1f(uEmis, m.emissive);
            unsigned tex = m.texturePath.empty() ? 0 : textureFor(m.texturePath);
            glUniform1i(uHasTex, tex ? 1 : 0);
            glUniform1f(uTiling, std::max(m.tiling, 0.01f));
            if (tex) {
                glActiveTexture(GL_TEXTURE2);
                glBindTexture(GL_TEXTURE_2D, tex);
                glActiveTexture(GL_TEXTURE0);
            }
            const unsigned nTex = m.normalPath.empty() ? 0 : textureFor(m.normalPath);
            const unsigned rTex = m.roughnessPath.empty() ? 0 : textureFor(m.roughnessPath);
            glUniform1i(uHasNormal, nTex ? 1 : 0);
            glUniform1i(uHasRough, rTex ? 1 : 0);
            glUniform1f(uNormalStrength, m.normalStrength);
            glUniform1i(uNormalFlipY, m.normalFlipY ? 1 : 0);
            glUniform1i(uRoughInvert, m.roughnessInvert ? 1 : 0);
            if (nTex) { glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_2D, nTex); }
            if (rTex) { glActiveTexture(GL_TEXTURE4); glBindTexture(GL_TEXTURE_2D, rTex); }
            glActiveTexture(GL_TEXTURE0);
            glUniform1i(uPattern, m.pattern);
            glUniform1f(uPatScale, m.patternScale);
            drawMesh(*mesh);
        });
    };

    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);

    // ---- 2. Planar water reflection: render the scene mirrored in the water plane
    const bool useRefl = primaryWater && env.reflections > 0 && !underwater && cam.position.y > waterY + 0.05f;
    if (useRefl) {
        const int rw = env.reflections >= 2 ? m_w : std::max(m_w / 2, 1);
        const int rh = env.reflections >= 2 ? m_h : std::max(m_h / 2, 1);
        ensureReflection(rw, rh);
        Camera rc = cam;
        rc.position.y = 2.f * waterY - cam.position.y;
        rc.pitch = -cam.pitch;
        const View rv{rc.projection((float)m_w / (float)m_h) * rc.view(), rc.position, rw, rh};
        glBindFramebuffer(GL_FRAMEBUFFER, m_reflFbo);
        glViewport(0, 0, rw, rh);
        glClear(GL_DEPTH_BUFFER_BIT);
        glEnable(GL_CLIP_DISTANCE0);
#if defined(FORGE_IOS) || defined(__ANDROID__)
        drawSky(rv, stepsTable[0], env.clouds ? 2 : 0); // Fast fake clouds in mobile water reflections
#else
        drawSky(rv, stepsTable[0], env.clouds ? (env.cloudMode == 1 ? 2 : 1) : 0);
#endif
        drawEntities(rv, false, glm::vec4(0.f, 1.f, 0.f, -waterY + 0.02f));
        glDisable(GL_CLIP_DISTANCE0);
    }

    // ---- 3. HDR scene
    const View mainView{vp, cam.position, m_w, m_h};
    glBindFramebuffer(GL_FRAMEBUFFER, m_msFbo);
    glViewport(0, 0, m_w, m_h);
    glClear(GL_DEPTH_BUFFER_BIT);
    drawSky(mainView, stepsTable[std::clamp(env.cloudQuality, 0, 2)], env.clouds ? (env.cloudMode == 1 ? 2 : 1) : 0);
    drawEntities(mainView, false, glm::vec4(0.f, 0.f, 0.f, 1.f));

    // Grid (offset slightly so it wins over coplanar ground planes)
    if (env.showGrid) {
        glUseProgram(m_lineProg);
        glUniformMatrix4fv(glGetUniformLocation(m_lineProg, "uViewProj"), 1, GL_FALSE, glm::value_ptr(vp));
        const glm::mat4 id(1.f);
        glUniformMatrix4fv(glGetUniformLocation(m_lineProg, "uModel"), 1, GL_FALSE, glm::value_ptr(id));
        glEnable(GL_POLYGON_OFFSET_LINE);
        glPolygonOffset(-2.f, -2.f);
        glBindVertexArray(m_gridVao);
        glDrawArrays(GL_LINES, 0, m_gridCount);
        glDisable(GL_POLYGON_OFFSET_LINE);
    }

    // Copy the opaque scene (color + depth): used for water refraction/depth, lens flare occlusion, and underwater rays
    {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, m_msFbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_copyFbo);
        glBlitFramebuffer(0, 0, m_w, m_h, 0, 0, m_w, m_h, GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT, GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER, m_msFbo);
    }

    // ---- 4. Transparent: water, then glass-like objects
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);

    if (primaryWater) {
        glUseProgram(m_waterProg);
        setSkyUniforms(m_waterProg, env, sun);
        auto L = [&](const char* n) { return glGetUniformLocation(m_waterProg, n); };
        glUniformMatrix4fv(L("uViewProj"), 1, GL_FALSE, glm::value_ptr(vp));
        glUniform3fv(L("uCamPos"), 1, glm::value_ptr(cam.position));
        glUniform1f(L("uTime"), time);
        glUniform1f(L("uFogDensity"), fogDensity);
        glUniform1f(L("uFogHeight"), env.fogHeightFalloff);
        glUniform3fv(L("uFogTint"), 1, glm::value_ptr(fogTint));
        glUniform2f(L("uRes"), (float)m_w, (float)m_h);
        glUniform1f(L("uNear"), cam.nearZ);
        glUniform1f(L("uFar"), cam.farZ);
        glUniform1i(L("uUseReflect"), useRefl ? 1 : 0);
        glUniform1i(L("uUnderwater"), underwater ? 1 : 0);
        glUniform2f(L("uRippleCenter"), m_rippleCenter.x, m_rippleCenter.y);
        glUniform1f(L("uRippleSize"), kRippleWorld);
        const int woCount = std::min((int)waterObs.size(), 16);
        glUniform1i(L("uObsCount"), woCount);
        if (woCount > 0) glUniform4fv(L("uObs"), woCount, glm::value_ptr(waterObs[0]));
        glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_2D, useRefl ? m_reflColor : m_copyColor);
        glActiveTexture(GL_TEXTURE4); glBindTexture(GL_TEXTURE_2D, m_copyColor);
        glActiveTexture(GL_TEXTURE5); glBindTexture(GL_TEXTURE_2D, m_copyDepth);
        glActiveTexture(GL_TEXTURE6); glBindTexture(GL_TEXTURE_2D, m_rippleTex[m_rippleIdx]);
        glActiveTexture(GL_TEXTURE7); glBindTexture(GL_TEXTURE_2D, m_sweTex[m_sweIdx]);
        glUniform1i(L("uReflect"), 3);
        glUniform1i(L("uSceneColor"), 4);
        glUniform1i(L("uSceneDepth"), 5);
        glUniform1i(L("uRipple"), 6);
        glUniform1i(L("uSwe"), 7);
        glUniform1i(L("uSweOn"), primaryWater ? 1 : 0);
        glUniform1i(L("uSweSpill"), (primaryWater && primaryWater->waterSpill) ? 1 : 0);
        glUniform1f(L("uSweSize"), kSweWorld);
        glActiveTexture(GL_TEXTURE0);
        scene.forEach([&](const Entity& e) {
            if (e.shape != Shape::Water || e.transparency >= 0.99f || !e.visible) return;
            glm::mat4 model = scene.worldMatrix(e.id);
            if (e.waterSpill) {
                // Use full 256x256 mesh density right across the 64x64 SWE domain (0.25m/vertex instead of 1.56m/vertex!)
                model = glm::translate(glm::mat4(1.f), glm::vec3(0.f, model[3][1], 0.f));
                model = glm::scale(model, glm::vec3(kSweWorld, 1.f, kSweWorld));
            }
            glUniformMatrix4fv(L("uModel"), 1, GL_FALSE, glm::value_ptr(model));
            glUniform4f(L("uColor"), e.color.r, e.color.g, e.color.b, 1.f - e.transparency);
            glUniform3fv(L("uShallow"), 1, glm::value_ptr(e.waterShallow));
            glUniform1f(L("uAmp"), e.waveHeight);
            glUniform1f(L("uSpeed"), e.waveSpeed);
            glUniform1f(L("uChop"), e.waterChop);
            glUniform1f(L("uReflectivity"), e.waterReflect);
            glUniform1f(L("uFoam"), e.waterFoam);
            glUniform1f(L("uRippleGain"), 2.2f * e.waterRipple);
            glUniform1f(L("uClarity"), e.waterClarity);
            glUniform1f(L("uRefract"), e.waterRefract);
            glUniform1f(L("uSpacing"), std::max(std::abs(model[0][0]), std::abs(model[2][2])) / 256.f);
            drawMesh(m_water);
        });
    }

    drawEntities(mainView, true, glm::vec4(0.f, 0.f, 0.f, 1.f));
    drawSplashes(vp, cam, env, sun);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);

    // ---- 5. Resolve MSAA -> HDR texture
    glBindFramebuffer(GL_READ_FRAMEBUFFER, m_msFbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_resolveFbo);
    glBlitFramebuffer(0, 0, m_w, m_h, 0, 0, m_w, m_h, GL_COLOR_BUFFER_BIT, GL_NEAREST);

    // ---- 5b. Bloom: bright parts glow
    const bool useBloom = env.bloom && env.bloomIntensity > 0.001f;
    if (useBloom) {
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_BLEND);
        glBindVertexArray(m_emptyVao);
        unsigned src = m_resolveTex;
        int sw = m_w, sh = m_h;
        glUseProgram(m_bloomDownProg);
        glUniform1i(glGetUniformLocation(m_bloomDownProg, "uSrc"), 0);
        glUniform1f(glGetUniformLocation(m_bloomDownProg, "uThreshold"), env.bloomThreshold);
        for (int i = 0; i < 5; ++i) {
            glBindFramebuffer(GL_FRAMEBUFFER, m_bloomFbo[i]);
            glViewport(0, 0, m_bloomW[i], m_bloomH[i]);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, src);
            glUniform2f(glGetUniformLocation(m_bloomDownProg, "uSrcTexel"), 1.f / sw, 1.f / sh);
            glUniform2f(glGetUniformLocation(m_bloomDownProg, "uDstTexel"), 1.f / m_bloomW[i], 1.f / m_bloomH[i]);
            glUniform1i(glGetUniformLocation(m_bloomDownProg, "uFirst"), i == 0 ? 1 : 0);
            glDrawArrays(GL_TRIANGLES, 0, 3);
            src = m_bloomTex[i];
            sw = m_bloomW[i]; sh = m_bloomH[i];
        }
        glUseProgram(m_bloomUpProg);
        glUniform1i(glGetUniformLocation(m_bloomUpProg, "uSrc"), 0);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE);
        for (int i = 4; i >= 1; --i) {
            glBindFramebuffer(GL_FRAMEBUFFER, m_bloomFbo[i - 1]);
            glViewport(0, 0, m_bloomW[i - 1], m_bloomH[i - 1]);
            glBindTexture(GL_TEXTURE_2D, m_bloomTex[i]);
            glUniform2f(glGetUniformLocation(m_bloomUpProg, "uSrcTexel"), 1.f / m_bloomW[i], 1.f / m_bloomH[i]);
            glUniform2f(glGetUniformLocation(m_bloomUpProg, "uDstTexel"), 1.f / m_bloomW[i - 1], 1.f / m_bloomH[i - 1]);
            glDrawArrays(GL_TRIANGLES, 0, 3);
        }
        glDisable(GL_BLEND);
    }

    // ---- 6. Tone mapping + color grading -> LDR texture
    glBindFramebuffer(GL_FRAMEBUFFER, m_ldrFbo);
    glViewport(0, 0, m_w, m_h);
    glDisable(GL_DEPTH_TEST);
    glUseProgram(m_toneProg);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_resolveTex);
    glUniform1i(glGetUniformLocation(m_toneProg, "uHdr"), 0);
    glUniform1f(glGetUniformLocation(m_toneProg, "uExposure"), env.exposure);
    glUniform1f(glGetUniformLocation(m_toneProg, "uSaturation"), env.saturation);
    glUniform1f(glGetUniformLocation(m_toneProg, "uContrast"), env.contrast);
    glUniform1f(glGetUniformLocation(m_toneProg, "uUnderwater"), underwater ? 1.f : 0.f);
    glUniform1f(glGetUniformLocation(m_toneProg, "uBloomIntensity"), useBloom ? env.bloomIntensity : 0.f);
    glUniform1f(glGetUniformLocation(m_toneProg, "uVignette"), env.vignette);
    glUniform1f(glGetUniformLocation(m_toneProg, "uGrain"), env.filmGrain);
    glUniform1f(glGetUniformLocation(m_toneProg, "uCA"), env.chromaticAberration);
    glUniform1f(glGetUniformLocation(m_toneProg, "uTime"), time);
    glUniform3f(glGetUniformLocation(m_toneProg, "uWhite"), 1.f + 0.18f * env.warmth, 1.f + 0.02f * env.warmth, 1.f - 0.18f * env.warmth);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, useBloom ? m_bloomTex[0] : m_resolveTex);
    glUniform1i(glGetUniformLocation(m_toneProg, "uBloom"), 1);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, m_copyDepth);
    glUniform1i(glGetUniformLocation(m_toneProg, "uDepth"), 2);
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D, m_shadowTex);
    glUniform1i(glGetUniformLocation(m_toneProg, "uShadowMap"), 3);
    glUniformMatrix4fv(glGetUniformLocation(m_toneProg, "uLightVP"), 1, GL_FALSE, glm::value_ptr(lightVP));
    glUniform1i(glGetUniformLocation(m_toneProg, "uShadowOn"), shadowOn ? 1 : 0);
    // Project the sun direction into screen UV for lens flare & underwater god rays
    glm::vec2 sunUV(0.5f, 1.15f);
    float sunVis = 0.f;
    {
        const glm::vec4 sc = vp * glm::vec4(cam.position + lightDir * 500.f, 1.f);
        if (sc.w > 0.001f) {
            const glm::vec2 ndc = glm::vec2(sc.x, sc.y) / sc.w;
            sunUV = ndc * 0.5f + 0.5f;
            const float edgeDist = std::max(std::abs(ndc.x), std::abs(ndc.y));
            const float edgeFade = 1.f - glm::smoothstep(0.85f, 1.35f, edgeDist);
            const float elevFade = glm::smoothstep(-0.02f, 0.14f, lightDir.y);
            sunVis = edgeFade * elevFade;
        }
    }
    const float sunDay = glm::smoothstep(-0.04f, 0.18f, sun.y);
    const glm::vec3 sunCol = glm::mix(glm::vec3(1.0f, 0.56f, 0.28f), glm::vec3(1.0f, 0.94f, 0.80f), glm::clamp(sun.y * 2.2f, 0.f, 1.f));
    const float flareStrength = (env.lensFlare && !underwater ? 1.f : 0.f) * sunDay * std::max(env.sunIntensity, 0.f) * std::max(env.lensFlareIntensity, 0.f);
    const float raysStrength  = (env.underwaterRays && underwater ? 1.f : 0.f) * (0.25f + 0.75f * sunDay) * std::max(env.sunIntensity, 0.f) * std::max(env.underwaterRaysIntensity, 0.f);
    glUniform2f(glGetUniformLocation(m_toneProg, "uSunUV"), sunUV.x, sunUV.y);
    glUniform1f(glGetUniformLocation(m_toneProg, "uSunVis"), sunVis);
    glUniform1f(glGetUniformLocation(m_toneProg, "uFlareStrength"), flareStrength);
    glUniform1i(glGetUniformLocation(m_toneProg, "uFlareEnhanced"), env.lensFlareEnhanced ? 1 : 0);
    glUniform1f(glGetUniformLocation(m_toneProg, "uRaysStrength"), raysStrength);
    glUniform3fv(glGetUniformLocation(m_toneProg, "uSunColor"), 1, glm::value_ptr(sunCol));
    glUniform1f(glGetUniformLocation(m_toneProg, "uAspect"), (float)m_w / (float)std::max(m_h, 1));
    glUniform1f(glGetUniformLocation(m_toneProg, "uUseDepth"), 1.f);
    glUniform1f(glGetUniformLocation(m_toneProg, "uNear"), cam.nearZ);
    glUniform1f(glGetUniformLocation(m_toneProg, "uFar"), cam.farZ);
    const glm::mat4 invVP = glm::inverse(vp);
    glUniformMatrix4fv(glGetUniformLocation(m_toneProg, "uInvVP"), 1, GL_FALSE, glm::value_ptr(invVP));
    glUniform3fv(glGetUniformLocation(m_toneProg, "uCamPos"), 1, glm::value_ptr(cam.position));
    glUniform3fv(glGetUniformLocation(m_toneProg, "uLightDir"), 1, glm::value_ptr(lightDir));
    glUniform1f(glGetUniformLocation(m_toneProg, "uWaterY"), waterY);
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(m_emptyVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glBindVertexArray(0);
    glEnable(GL_DEPTH_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Renderer::drawSelectionBox(const Scene& scene, const Camera& cam, EntityId selected) {
    const Entity* e = scene.get(selected);
    if (!e || selected == scene.root() || e->shape == Shape::None) return;

    glBindFramebuffer(GL_FRAMEBUFFER, m_ldrFbo);
    glViewport(0, 0, m_w, m_h);
    glDisable(GL_DEPTH_TEST);
    glm::vec3 he = scene.localHalfExtents(*e);
    he.y = std::max(he.y, 0.025f);
    const glm::mat4 model = glm::scale(scene.meshMatrix(selected), he * 2.f);   // unit box (+-0.5) -> shape box
    const glm::mat4 vp = cam.projection((float)m_w / (float)m_h) * cam.view();
    glUseProgram(m_lineProg);
    glUniformMatrix4fv(glGetUniformLocation(m_lineProg, "uViewProj"), 1, GL_FALSE, glm::value_ptr(vp));
    glUniformMatrix4fv(glGetUniformLocation(m_lineProg, "uModel"), 1, GL_FALSE, glm::value_ptr(model));
    glBindVertexArray(m_boxVao);
    glDrawArrays(GL_LINES, 0, 24);
    glBindVertexArray(0);
    glEnable(GL_DEPTH_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Renderer::updateSwatch(unsigned& tex, const unsigned char* rgb, int w, int h) {
    if (!tex) {
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, rgb);
}

void Renderer::freeTexture(unsigned& tex) {
    if (tex) glDeleteTextures(1, &tex);
    tex = 0;
}

// A small lit sphere showing what a material looks like. Cached; redrawn when anything about the material
// (including the image files on disk) changes.
unsigned Renderer::materialPreview(const Material& m) {
    constexpr int S = 96;
    std::ostringstream key;
    key << m.color.r << ',' << m.color.g << ',' << m.color.b << '|' << m.color2.r << ',' << m.color2.g << ',' << m.color2.b << '|'
        << m.metallic << ',' << m.roughness << ',' << m.emissive << ',' << m.transparency << '|' << m.pattern << ','
        << m.patternScale << ',' << m.tiling << ',' << m.normalStrength << m.normalFlipY << m.roughnessInvert << '|'
        << m.texturePath << '|' << m.normalPath << '|' << m.roughnessPath;
    for (const std::string* path : {&m.texturePath, &m.normalPath, &m.roughnessPath}) {
        if (path->empty()) continue;
        std::error_code ec;
        const auto ft = std::filesystem::last_write_time(*path, ec);
        key << '@' << (ec ? -1 : (long long)ft.time_since_epoch().count());
    }
    Preview& pv = m_previews[m.id];
    if (pv.tex && pv.key == key.str()) return pv.tex;
    pv.key = key.str();

    if (!m_prevFbo) {
        m_prevHdr = makeColorTexture(S, S, GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT);
        glGenRenderbuffers(1, &m_prevDepth);
        glBindRenderbuffer(GL_RENDERBUFFER, m_prevDepth);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, S, S);
        glGenFramebuffers(1, &m_prevFbo);
        glBindFramebuffer(GL_FRAMEBUFFER, m_prevFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_prevHdr, 0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m_prevDepth);
    }
    if (!pv.fbo) {
        pv.tex = makeColorTexture(S, S, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE);
        glGenFramebuffers(1, &pv.fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, pv.fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, pv.tex, 0);
    }

    Environment env;
    env.timeOfDay = 13.f;
    const glm::vec3 sun = env.sunDirection();
    Camera cam;
    cam.position = glm::vec3(0.f, 0.f, 2.7f);
    cam.yaw = 0.f; cam.pitch = 0.f; cam.fov = 32.f;
    const glm::mat4 vp = cam.projection(1.f) * cam.view();

    glBindFramebuffer(GL_FRAMEBUFFER, m_prevFbo);
    glViewport(0, 0, S, S);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glClearColor(0.085f, 0.09f, 0.10f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    glUseProgram(m_meshProg);
    setSkyUniforms(m_meshProg, env, sun);
    auto L = [&](const char* n) { return glGetUniformLocation(m_meshProg, n); };
    const glm::vec4 noClip(0.f, 0.f, 0.f, 1.f);
    const glm::mat4 model = glm::scale(glm::mat4(1.f), glm::vec3(1.45f));
    const glm::mat4 ident(1.f);
    glUniformMatrix4fv(L("uViewProj"), 1, GL_FALSE, glm::value_ptr(vp));
    glUniformMatrix4fv(L("uModel"), 1, GL_FALSE, glm::value_ptr(model));
    glUniformMatrix4fv(L("uLightVP"), 1, GL_FALSE, glm::value_ptr(ident));
    glUniform3fv(L("uCamPos"), 1, glm::value_ptr(cam.position));
    glUniform4fv(L("uClipPlane"), 1, glm::value_ptr(noClip));
    glUniform1f(L("uFogDensity"), 0.f);
    glUniform1f(L("uFogHeight"), 0.f);
    glUniform1f(L("uShadowSoft"), 1.f);
    glUniform1i(L("uLightCount"), 0);
    glUniform3f(L("uFogTint"), 1.f, 1.f, 1.f);
    glUniform1f(L("uWaterY"), -1e9f);
    glUniform1f(L("uTime"), 0.f);
    glUniform1i(L("uCaustics"), 0);
    glUniform1i(L("uShadowOn"), 0);
    glUniform1i(L("uSweSpill"), 0);
    glUniform1i(L("uPuddleCount"), 0);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, m_shadowTex);
    glUniform1i(L("uShadowMap"), 1);
    glUniform1i(L("uTex"), 2);
    glUniform1i(L("uNormalTex"), 3);
    glUniform1i(L("uRoughTex"), 4);
    glUniform4f(L("uColor"), m.color.r, m.color.g, m.color.b, 1.f - m.transparency);
    glUniform3fv(L("uColor2"), 1, glm::value_ptr(m.color2));
    glUniform1f(L("uMetallic"), m.metallic);
    glUniform1f(L("uRoughness"), m.roughness);
    glUniform1f(L("uEmissive"), m.emissive);
    glUniform1i(L("uPattern"), m.pattern);
    glUniform1f(L("uPatternScale"), m.patternScale);
    glUniform1f(L("uTiling"), std::max(m.tiling, 0.01f));
    const unsigned tex = m.texturePath.empty() ? 0 : textureFor(m.texturePath);
    const unsigned nTex = m.normalPath.empty() ? 0 : textureFor(m.normalPath);
    const unsigned rTex = m.roughnessPath.empty() ? 0 : textureFor(m.roughnessPath);
    glUniform1i(L("uHasTex"), tex ? 1 : 0);
    glUniform1i(L("uHasNormal"), nTex ? 1 : 0);
    glUniform1i(L("uHasRough"), rTex ? 1 : 0);
    glUniform1f(L("uNormalStrength"), m.normalStrength);
    glUniform1i(L("uNormalFlipY"), m.normalFlipY ? 1 : 0);
    glUniform1i(L("uRoughInvert"), m.roughnessInvert ? 1 : 0);
    if (tex)  { glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, tex); }
    if (nTex) { glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_2D, nTex); }
    if (rTex) { glActiveTexture(GL_TEXTURE4); glBindTexture(GL_TEXTURE_2D, rTex); }
    glActiveTexture(GL_TEXTURE0);
    drawMesh(m_sphere);

    // tone map into this material's own small texture
    glBindFramebuffer(GL_FRAMEBUFFER, pv.fbo);
    glViewport(0, 0, S, S);
    glDisable(GL_DEPTH_TEST);
    glUseProgram(m_toneProg);
    glBindTexture(GL_TEXTURE_2D, m_prevHdr);
    glUniform1i(glGetUniformLocation(m_toneProg, "uHdr"), 0);
    glUniform1f(glGetUniformLocation(m_toneProg, "uExposure"), 0.9f);
    glUniform1f(glGetUniformLocation(m_toneProg, "uSaturation"), 1.f);
    glUniform1f(glGetUniformLocation(m_toneProg, "uContrast"), 1.f);
    glUniform1f(glGetUniformLocation(m_toneProg, "uUnderwater"), 0.f);
    glUniform1f(glGetUniformLocation(m_toneProg, "uBloomIntensity"), 0.f);
    glUniform1f(glGetUniformLocation(m_toneProg, "uVignette"), 0.f);
    glUniform1f(glGetUniformLocation(m_toneProg, "uGrain"), 0.f);
    glUniform1f(glGetUniformLocation(m_toneProg, "uCA"), 0.f);
    glUniform1f(glGetUniformLocation(m_toneProg, "uTime"), 0.f);
    glUniform3f(glGetUniformLocation(m_toneProg, "uWhite"), 1.f, 1.f, 1.f);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, m_prevHdr);
    glUniform1i(glGetUniformLocation(m_toneProg, "uBloom"), 1);
    glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, m_copyDepth);
    glUniform1i(glGetUniformLocation(m_toneProg, "uDepth"), 2);
    glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_2D, m_shadowTex);
    glUniform1i(glGetUniformLocation(m_toneProg, "uShadowMap"), 3);
    glUniformMatrix4fv(glGetUniformLocation(m_toneProg, "uLightVP"), 1, GL_FALSE, glm::value_ptr(glm::mat4(1.f)));
    glUniform1i(glGetUniformLocation(m_toneProg, "uShadowOn"), 0);
    glUniform1f(glGetUniformLocation(m_toneProg, "uFlareStrength"), 0.f);
    glUniform1f(glGetUniformLocation(m_toneProg, "uRaysStrength"), 0.f);
    glUniform1f(glGetUniformLocation(m_toneProg, "uSunVis"), 0.f);
    glUniform1f(glGetUniformLocation(m_toneProg, "uUseDepth"), 0.f);
    glUniform1f(glGetUniformLocation(m_toneProg, "uAspect"), 1.f);
    glUniform1f(glGetUniformLocation(m_toneProg, "uNear"), 0.1f);
    glUniform1f(glGetUniformLocation(m_toneProg, "uFar"), 100.f);
    glUniformMatrix4fv(glGetUniformLocation(m_toneProg, "uInvVP"), 1, GL_FALSE, glm::value_ptr(glm::mat4(1.f)));
    glUniform3f(glGetUniformLocation(m_toneProg, "uCamPos"), 0.f, 0.f, 0.f);
    glUniform3f(glGetUniformLocation(m_toneProg, "uLightDir"), 0.f, 1.f, 0.f);
    glUniform1f(glGetUniformLocation(m_toneProg, "uWaterY"), -1e9f);
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(m_emptyVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glEnable(GL_DEPTH_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return pv.tex;
}

} // namespace engine
