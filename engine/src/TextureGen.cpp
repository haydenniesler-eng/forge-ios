#include "engine/TextureGen.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <stb_image_write.h>

namespace engine {

namespace {

// ---- tileable noise ---------------------------------------------------------
inline unsigned hash2(int x, int y, int seed) {
    unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u + (unsigned)seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}
inline float rnd(int x, int y, int seed) { return (float)(hash2(x, y, seed) & 0xFFFFFF) / 16777215.f; }
inline int wrap(int v, int p) { return ((v % p) + p) % p; }
inline float smooth(float t) { return t * t * (3.f - 2.f * t); }
inline float clamp01(float v) { return std::clamp(v, 0.f, 1.f); }
inline float mixf(float a, float b, float t) { return a + (b - a) * t; }
inline glm::vec3 mixv(const glm::vec3& a, const glm::vec3& b, float t) { return a + (b - a) * t; }

// value noise with period 'px' x 'py' lattice cells over the unit square
float vnoise(float u, float v, int px, int py, int seed) {
    const float x = u * px, y = v * py;
    const int x0 = (int)std::floor(x), y0 = (int)std::floor(y);
    const float fx = smooth(x - x0), fy = smooth(y - y0);
    const float a = rnd(wrap(x0, px), wrap(y0, py), seed), b = rnd(wrap(x0 + 1, px), wrap(y0, py), seed);
    const float c = rnd(wrap(x0, px), wrap(y0 + 1, py), seed), d = rnd(wrap(x0 + 1, px), wrap(y0 + 1, py), seed);
    return mixf(mixf(a, b, fx), mixf(c, d, fx), fy);
}
float fbm(float u, float v, int px, int py, int octaves, int seed) {
    float sum = 0.f, amp = 0.5f, norm = 0.f;
    for (int i = 0; i < octaves; ++i) {
        sum += amp * vnoise(u, v, px << i, py << i, seed + i * 17);
        norm += amp;
        amp *= 0.5f;
    }
    return sum / norm;
}

// tileable voronoi: returns F1, F2 and the id of the closest cell
struct Vor { float f1, f2; unsigned id; };
Vor voronoi(float u, float v, int n, int seed) {
    const float x = u * n, y = v * n;
    const int cx = (int)std::floor(x), cy = (int)std::floor(y);
    Vor r{9.f, 9.f, 0};
    for (int j = -1; j <= 1; ++j)
        for (int i = -1; i <= 1; ++i) {
            const int gx = cx + i, gy = cy + j;
            const int wx = wrap(gx, n), wy = wrap(gy, n);
            const float px = gx + 0.15f + 0.7f * rnd(wx, wy, seed), py = gy + 0.15f + 0.7f * rnd(wx, wy, seed + 91);
            const float d = std::sqrt((px - x) * (px - x) + (py - y) * (py - y));
            if (d < r.f1) { r.f2 = r.f1; r.f1 = d; r.id = hash2(wx, wy, seed); }
            else if (d < r.f2) r.f2 = d;
        }
    return r;
}

struct Texel { glm::vec3 albedo; float rough; float height; };

// ---- the material types -----------------------------------------------------
Texel shade(const MaterialRecipe& r, float u, float v) {
    const int s = r.seed;
    const int N = std::max(1, (int)std::round(r.scale));
    Texel t{r.colorA, 0.6f, 0.5f};
    const float grain = fbm(u, v, 64, 64, 3, s + 5);                    // fine grain used by several types

    if (r.type == "noise") {
        const float h = fbm(u, v, N, N, 5, s);
        const float k = clamp01((h - 0.5f) * r.contrast * 2.f + 0.5f);
        t.albedo = mixv(r.colorA, r.colorB, k);
        const float speck = fbm(u, v, 48, 48, 2, s + 9);
        if (speck > 0.72f) t.albedo = mixv(t.albedo, r.colorC, clamp01((speck - 0.72f) * 6.f) * r.wear);
        t.albedo *= 1.f - r.detail * 0.25f * (grain - 0.5f);
        t.height = clamp01(h * 0.8f + grain * 0.2f * r.detail);
        t.rough = mixf(r.roughMin, r.roughMax, clamp01(0.6f * (1.f - h) + 0.4f * grain));
    } else if (r.type == "stone") {
        const Vor vr = voronoi(u, v, N, s);
        const float edge = vr.f2 - vr.f1;
        const float cell = (float)(vr.id & 0xFFFF) / 65535.f;
        const float low = fbm(u, v, N, N, 4, s + 3);
        const float crack = 1.f - smooth(clamp01(edge / 0.10f));
        t.albedo = mixv(r.colorA, r.colorB, clamp01(cell * 0.7f + low * 0.3f * r.contrast));
        t.albedo *= 1.f - r.detail * 0.3f * (grain - 0.5f);
        t.albedo = mixv(t.albedo, r.colorC, crack * (0.6f + 0.4f * r.wear));
        t.height = clamp01(smooth(clamp01(edge / 0.16f)) * (0.55f + 0.35f * low) + 0.1f * grain);
        t.rough = mixf(r.roughMin, r.roughMax, clamp01(0.5f * (1.f - low) + 0.5f * crack + 0.25f * grain));
    } else if (r.type == "bricks") {
        const float rows = (float)N * 2.f;
        const float row = std::floor(v * rows);
        const float cols = (float)N;
        const float bu = u * cols + (std::fmod(row, 2.f) >= 1.f ? 0.5f : 0.f);
        const float fu = bu - std::floor(bu), fv = v * rows - row;
        const float mw = 0.07f;
        const float inBrick = smooth(clamp01((std::min({fu, 1.f - fu}) - mw * 0.5f) / 0.03f)) *
                              smooth(clamp01((std::min(fv, 1.f - fv) - mw) / 0.06f));
        const int bi = wrap((int)std::floor(bu), N), bj = wrap((int)row, (int)rows);
        const float tone = rnd(bi, bj, s);
        const float n1 = fbm(u, v, 32, 32, 4, s + 1);
        glm::vec3 brick = mixv(r.colorA, r.colorB, clamp01(tone * r.contrast + (n1 - 0.5f) * 0.4f));
        brick *= 1.f - r.detail * 0.35f * (grain - 0.5f);
        t.albedo = mixv(r.colorC, brick, inBrick);
        t.height = clamp01(inBrick * (0.75f + 0.2f * n1) + (1.f - inBrick) * 0.1f);
        t.rough = mixf(r.roughMin, r.roughMax, clamp01(inBrick * (0.55f + 0.45f * grain) + (1.f - inBrick) * 1.f));
    } else if (r.type == "planks") {
        const float planks = (float)N;
        const float pv = v * planks;
        const int pi = (int)std::floor(pv);
        const float fv = pv - pi;
        const float ptone = rnd(pi, 0, s);
        const float warp = fbm(u, v, 4, N * 2, 4, s + 2);
        const float ring = 0.5f + 0.5f * std::sin((fv * 5.f + warp * 6.f + ptone * 10.f) * 3.14159f * 2.f * 0.5f);
        const float fine = fbm(u + ptone, fv * 0.2f + ptone, 2, 96, 3, s + 7);
        float wood = clamp01(0.5f * ring + 0.5f * fine);
        glm::vec3 base = mixv(r.colorA, r.colorB, clamp01(ptone * r.contrast));
        t.albedo = mixv(base, base * 0.55f, wood * 0.7f * (0.5f + r.detail));
        const float joint = std::abs(std::fmod(u * 2.f + ptone * 3.f, 1.f) - 0.5f);
        const float groove = std::min(smooth(clamp01((std::min(fv, 1.f - fv) - 0.012f) / 0.02f)),
                                      smooth(clamp01((joint - 0.004f) / 0.01f)));
        t.albedo = mixv(r.colorC, t.albedo, groove);
        t.height = clamp01(groove * (0.7f + 0.2f * fine));
        t.rough = mixf(r.roughMin, r.roughMax, clamp01(0.4f + 0.4f * fine + (1.f - groove)));
    } else if (r.type == "tiles") {
        const float fu = u * N - std::floor(u * N), fv = v * N - std::floor(v * N);
        const float gw = 0.035f;
        const float d = std::min({fu, 1.f - fu, fv, 1.f - fv});
        const float inTile = smooth(clamp01((d - gw) / 0.025f));
        const int ti = wrap((int)std::floor(u * N), N), tj = wrap((int)std::floor(v * N), N);
        const float tone = rnd(ti, tj, s);
        const float n1 = fbm(u, v, N, N, 3, s + 4);
        glm::vec3 tile = mixv(r.colorA, r.colorB, clamp01(tone * r.contrast * 0.5f + (n1 - 0.5f) * 0.3f));
        tile *= 1.f - r.detail * 0.12f * (grain - 0.5f);
        t.albedo = mixv(r.colorC, tile, inTile);
        t.height = clamp01(inTile * 0.85f + 0.05f);
        t.rough = mixf(r.roughMin, r.roughMax, clamp01(inTile < 0.5f ? 1.f : 0.15f + 0.5f * r.wear * (1.f - n1)));
    } else if (r.type == "metal") {
        const float brushed = fbm(u, v, 2, 192, 3, s);                     // fine lines along u
        const float scratches = fbm(u, v, 3, 256, 2, s + 11);
        const float blotch = fbm(u, v, N, N, 4, s + 3);
        t.albedo = mixv(r.colorA, r.colorB, clamp01(blotch * r.contrast));
        t.albedo *= 0.88f + 0.24f * brushed * r.detail * 2.f;
        const float dirt = clamp01((fbm(u, v, N * 2, N * 2, 5, s + 8) - (1.f - r.wear)) * 4.f);
        t.albedo = mixv(t.albedo, r.colorC, dirt * 0.8f);
        const float sc = clamp01((scratches - 0.68f) * 8.f) * r.wear;
        t.albedo = mixv(t.albedo, r.colorA * 1.25f, sc * 0.5f);
        t.height = clamp01(0.5f + (brushed - 0.5f) * 0.25f * r.detail - sc * 0.15f);
        t.rough = mixf(r.roughMin, r.roughMax, clamp01(0.35f * brushed + 0.35f * blotch + dirt * 0.6f + sc * 0.5f));
    } else if (r.type == "rust") {
        const float p = fbm(u, v, N, N, 6, s);
        const float amount = clamp01((p - (1.f - r.wear * 1.2f)) * 5.f);
        const float pit = fbm(u, v, 48, 48, 4, s + 6);
        glm::vec3 rustCol = mixv(r.colorB, r.colorC, clamp01(pit * r.contrast));
        t.albedo = mixv(r.colorA, rustCol, amount);
        t.albedo *= 1.f - r.detail * 0.25f * (grain - 0.5f);
        t.height = clamp01(0.55f - amount * 0.25f * (0.5f + pit) + (grain - 0.5f) * 0.1f * r.detail);
        t.rough = mixf(r.roughMin, r.roughMax, clamp01(amount * (0.7f + 0.3f * pit) + 0.1f * grain));
    } else if (r.type == "fabric") {
        const float tu = u * N * 6.f, tv = v * N * 6.f;
        const float wx = 0.5f + 0.5f * std::sin(tu * 6.28318f), wy = 0.5f + 0.5f * std::sin(tv * 6.28318f);
        const bool over = (((int)std::floor(tu) + (int)std::floor(tv)) & 1) == 0;
        const float thread = over ? wx : wy;
        const float n1 = fbm(u, v, 128, 128, 2, s);
        t.albedo = mixv(over ? r.colorA : r.colorB, r.colorC, 0.15f * r.wear * (1.f - thread));
        t.albedo *= 0.8f + 0.25f * thread + 0.12f * (n1 - 0.5f) * r.detail * 2.f;
        t.height = clamp01(0.3f + 0.6f * thread);
        t.rough = mixf(r.roughMin, r.roughMax, clamp01(1.f - thread * 0.4f + 0.2f * n1));
    }
    t.albedo = glm::clamp(t.albedo, glm::vec3(0.f), glm::vec3(1.f));
    return t;
}

} // namespace

MaterialMaps generateMaps(const MaterialRecipe& r) {
    const int n = std::clamp(r.size, 32, 2048);
    MaterialMaps m;
    m.size = n;
    m.color.resize((size_t)n * n * 3);
    m.roughness.resize((size_t)n * n * 3);
    m.normal.resize((size_t)n * n * 3);
    std::vector<float> height((size_t)n * n);

    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            const Texel t = shade(r, (x + 0.5f) / n, (y + 0.5f) / n);
            const size_t i = (size_t)y * n + x;
            height[i] = t.height;
            for (int c = 0; c < 3; ++c) m.color[i * 3 + c] = (unsigned char)std::lround(clamp01(t.albedo[c]) * 255.f);
            const unsigned char g = (unsigned char)std::lround(clamp01(t.rough) * 255.f);
            m.roughness[i * 3 + 0] = m.roughness[i * 3 + 1] = m.roughness[i * 3 + 2] = g;
        }

    // Normal map from the height field (wrapping, so it tiles). OpenGL convention: green points up in the image.
    const float k = r.bump * (float)n / 24.f;
    auto H = [&](int x, int y) { return height[(size_t)wrap(y, n) * n + wrap(x, n)]; };
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            const float dx = (H(x + 1, y) - H(x - 1, y)) * 0.5f * k;
            const float dy = (H(x, y + 1) - H(x, y - 1)) * 0.5f * k;    // y grows downward in the image
            glm::vec3 nrm = glm::normalize(glm::vec3(-dx, dy, 1.f));
            const size_t i = ((size_t)y * n + x) * 3;
            for (int c = 0; c < 3; ++c) m.normal[i + c] = (unsigned char)std::lround((nrm[c] * 0.5f + 0.5f) * 255.f);
        }
    return m;
}

bool writePng(const std::string& path, int w, int h, int channels, const unsigned char* data) {
    return stbi_write_png(path.c_str(), w, h, channels, data, w * channels) != 0;
}

bool generateMaterial(const MaterialRecipe& r, const std::string& dir, Material& out, std::string& error) {
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) { error = "Could not create the folder '" + dir + "'."; return false; }
    const MaterialMaps maps = generateMaps(r);
    std::string base = r.name;
    for (char& c : base) if (!std::isalnum((unsigned char)c)) c = '_';
    const std::string prefix = (std::filesystem::absolute(std::filesystem::path(dir)) / base).string();
    const std::string pc = prefix + "_color.png", pr = prefix + "_roughness.png", pn = prefix + "_normal.png";
    if (!writePng(pc, maps.size, maps.size, 3, maps.color.data()) ||
        !writePng(pr, maps.size, maps.size, 3, maps.roughness.data()) ||
        !writePng(pn, maps.size, maps.size, 3, maps.normal.data())) {
        error = "Could not write the texture files into '" + dir + "'.";
        return false;
    }
    out.name = r.name;
    out.color = glm::vec3(1.f);                 // the color map carries the color
    out.texturePath = pc;
    out.roughnessPath = pr;
    out.normalPath = pn;
    out.roughness = 1.f;                        // roughness comes from the map
    out.metallic = r.metallic;
    out.normalStrength = 1.f;
    out.normalFlipY = false;
    out.tiling = 4.f;                           // one tile covers 4 world units (adjustable on the material)
    return true;
}

const std::vector<MaterialRecipe>& builtinRecipes() {
    static const std::vector<MaterialRecipe> list = [] {
        std::vector<MaterialRecipe> v;
        auto add = [&](const char* name, const char* type, glm::vec3 a, glm::vec3 b, glm::vec3 c, float scale, float rmin,
                       float rmax, float bump, float metallic, float wear, float contrast = 1.f, float detail = 0.5f, int seed = 1) {
            MaterialRecipe r;
            r.name = name; r.type = type; r.colorA = a; r.colorB = b; r.colorC = c; r.scale = scale;
            r.roughMin = rmin; r.roughMax = rmax; r.bump = bump; r.metallic = metallic; r.wear = wear;
            r.contrast = contrast; r.detail = detail; r.seed = seed;
            v.push_back(r);
        };
        add("Red Brick",      "bricks", {0.55f, 0.22f, 0.15f}, {0.40f, 0.15f, 0.10f}, {0.62f, 0.60f, 0.55f}, 6, 0.65f, 0.95f, 1.2f, 0.f, 0.3f);
        add("Old Brick",      "bricks", {0.50f, 0.34f, 0.26f}, {0.30f, 0.22f, 0.18f}, {0.40f, 0.38f, 0.34f}, 5, 0.75f, 1.0f, 1.5f, 0.f, 0.6f, 1.4f, 0.8f, 7);
        add("Cobblestone",    "stone",  {0.48f, 0.47f, 0.45f}, {0.30f, 0.30f, 0.31f}, {0.07f, 0.07f, 0.07f}, 7, 0.6f, 0.95f, 1.6f, 0.f, 0.5f);
        add("Cracked Rock",   "stone",  {0.38f, 0.34f, 0.30f}, {0.22f, 0.20f, 0.18f}, {0.05f, 0.05f, 0.05f}, 4, 0.7f, 1.0f, 2.0f, 0.f, 0.8f, 1.2f, 0.7f, 3);
        add("Concrete",       "noise",  {0.52f, 0.52f, 0.51f}, {0.40f, 0.40f, 0.40f}, {0.20f, 0.20f, 0.20f}, 6, 0.8f, 1.0f, 0.6f, 0.f, 0.3f, 0.8f, 0.8f);
        add("Sand",           "noise",  {0.76f, 0.66f, 0.46f}, {0.66f, 0.55f, 0.37f}, {0.50f, 0.42f, 0.30f}, 10, 0.85f, 1.0f, 0.5f, 0.f, 0.2f, 0.7f, 1.0f, 2);
        add("Grass",          "noise",  {0.22f, 0.42f, 0.12f}, {0.14f, 0.30f, 0.07f}, {0.35f, 0.45f, 0.14f}, 12, 0.7f, 0.95f, 1.0f, 0.f, 0.4f, 1.3f, 1.0f, 5);
        add("Wood Planks",    "planks", {0.58f, 0.38f, 0.20f}, {0.42f, 0.26f, 0.12f}, {0.08f, 0.05f, 0.03f}, 6, 0.45f, 0.8f, 0.9f, 0.f, 0.3f, 1.0f, 0.7f);
        add("Dark Wood",      "planks", {0.30f, 0.17f, 0.09f}, {0.20f, 0.11f, 0.06f}, {0.04f, 0.025f, 0.02f}, 5, 0.4f, 0.75f, 0.9f, 0.f, 0.3f, 1.0f, 0.8f, 4);
        add("White Tiles",    "tiles",  {0.88f, 0.88f, 0.86f}, {0.80f, 0.80f, 0.79f}, {0.35f, 0.35f, 0.34f}, 6, 0.08f, 0.9f, 0.7f, 0.f, 0.3f);
        add("Checker Floor",  "tiles",  {0.15f, 0.15f, 0.16f}, {0.75f, 0.75f, 0.74f}, {0.10f, 0.10f, 0.10f}, 4, 0.1f, 0.8f, 0.5f, 0.f, 0.2f, 3.f, 0.1f);
        add("Brushed Steel",  "metal",  {0.72f, 0.73f, 0.75f}, {0.58f, 0.59f, 0.62f}, {0.25f, 0.25f, 0.26f}, 4, 0.22f, 0.6f, 0.6f, 1.f, 0.3f, 1.0f, 0.8f);
        add("Scratched Gold", "metal",  {1.00f, 0.77f, 0.34f}, {0.85f, 0.62f, 0.22f}, {0.35f, 0.25f, 0.10f}, 4, 0.18f, 0.5f, 0.5f, 1.f, 0.4f, 1.0f, 1.0f, 9);
        add("Rusty Metal",    "rust",   {0.55f, 0.56f, 0.58f}, {0.45f, 0.20f, 0.08f}, {0.30f, 0.12f, 0.05f}, 5, 0.35f, 1.0f, 1.8f, 0.5f, 0.7f, 1.0f, 0.8f, 6);
        add("Denim",          "fabric", {0.16f, 0.24f, 0.42f}, {0.20f, 0.30f, 0.50f}, {0.05f, 0.08f, 0.15f}, 8, 0.85f, 1.0f, 1.4f, 0.f, 0.4f);
        add("Red Carpet",     "fabric", {0.50f, 0.07f, 0.08f}, {0.45f, 0.06f, 0.07f}, {0.20f, 0.03f, 0.03f}, 10, 0.9f, 1.0f, 1.2f, 0.f, 0.3f);
        return v;
    }();
    return list;
}

} // namespace engine
