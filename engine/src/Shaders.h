// GLSL sources used by Renderer.cpp. Kept in pieces (each literal < 16 KB for MSVC).
#pragma once

namespace engine::shaders {

static const char* kVersion = "#version 330 core\n";

// ---------------------------------------------------------------- noise ----
static const char* kNoise = R"(
float hash13(vec3 p) {
    p = fract(p * 0.1031);
    p += dot(p, p.zyx + 31.32);
    return fract((p.x + p.y) * p.z);
}
float vnoise(vec3 x) {
    vec3 i = floor(x), f = fract(x);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(mix(hash13(i),                  hash13(i + vec3(1, 0, 0)), f.x),
                   mix(hash13(i + vec3(0, 1, 0)),  hash13(i + vec3(1, 1, 0)), f.x), f.y),
               mix(mix(hash13(i + vec3(0, 0, 1)),  hash13(i + vec3(1, 0, 1)), f.x),
                   mix(hash13(i + vec3(0, 1, 1)),  hash13(i + vec3(1, 1, 1)), f.x), f.y), f.z);
}
float fbm(vec3 p, int octaves) {
    float a = 0.5, s = 0.0;
    for (int i = 0; i < octaves; i++) {
        s += a * vnoise(p);
        p = p * 2.02 + vec3(17.1, 3.7, 9.2);
        a *= 0.5;
    }
    return s;
}
)";

// ------------------------------------------------------------------ sky ----
static const char* kSky = R"(
uniform vec3 uSunDir;   // unit vector pointing toward the sun
uniform float uSunIntensity;
uniform float uSunSize;
uniform vec3  uSkyTint;
uniform vec3  uHorizonTint;
uniform float uAmbient;
uniform float uStarBright;

float dayAmt() { return smoothstep(-0.12, 0.25, uSunDir.y); }

// Irradiance-like sun color: warm and dim near the horizon, white and strong high up, zero at night.
vec3 sunRadiance() {
    float h = uSunDir.y;
    vec3 warm = vec3(1.0, 0.48, 0.20), white = vec3(1.0, 0.95, 0.88);
    return mix(warm, white, smoothstep(0.0, 0.45, h)) * 3.6 * smoothstep(-0.04, 0.12, h) * uSunIntensity;
}

// Sky gradient + sunset glow (no sun disc), used for ambient light and fog too.
vec3 skyBase(vec3 rd) {
    float day = dayAmt();
    float h = uSunDir.y;
    vec3 zenith  = mix(vec3(0.006, 0.011, 0.035), vec3(0.09, 0.22, 0.62), day) * uSkyTint;
    vec3 horizon = mix(vec3(0.014, 0.022, 0.055), vec3(0.50, 0.64, 0.82), day) * uHorizonTint;
    float mu = max(dot(rd, uSunDir), 0.0);
    float t = clamp(rd.y, 0.0, 1.0);
    vec3 col = mix(horizon, zenith, pow(t, 0.5));
    float twilight = 1.0 - smoothstep(0.0, 0.35, abs(h));
    float sunUp = smoothstep(-0.18, 0.05, h);
    col += vec3(1.0, 0.42, 0.14) * twilight * sunUp * pow(mu, 3.0) * (1.0 - t) * 0.9;
    col += mix(vec3(1.0, 0.55, 0.25), vec3(1.0, 0.9, 0.75), smoothstep(0.0, 0.4, h)) * pow(mu, 48.0) * 0.45 * sunUp;
    vec3 ground = vec3(0.12, 0.115, 0.11) * (0.06 + 0.94 * day);
    col = mix(col, ground, 1.0 - smoothstep(-0.12, 0.0, rd.y));
    return col;
}

vec3 sunDisc(vec3 rd) {
    float mu = dot(rd, uSunDir);
    float sunUp = smoothstep(-0.05, 0.03, uSunDir.y);
    float sz = 0.0002 * uSunSize * uSunSize;
    return vec3(1.0, 0.93, 0.8) * smoothstep(1.0 - sz * 1.75, 1.0 - sz * 0.75, mu) * 40.0 * sunUp * step(0.0, rd.y);
}

// Night: stars and a moon opposite the sun
vec3 nightSky(vec3 rd) {
    float night = 1.0 - smoothstep(-0.20, 0.0, uSunDir.y);
    if (night <= 0.0 || rd.y <= 0.0) return vec3(0.0);
    vec3 p = rd * 420.0;
    vec3 id = floor(p);
    vec3 f = fract(p) - 0.5;
    float h = hash13(id);
    float star = step(0.9965, h) * smoothstep(0.32, 0.0, length(f)) * (0.5 + 1.5 * hash13(id + 7.7));
    vec3 moonDir = -uSunDir;
    float mu = dot(rd, moonDir);
    vec3 moon = vec3(0.75, 0.82, 1.0) * smoothstep(0.99955, 0.9998, mu) * 3.0;
    return (vec3(star) * vec3(0.9, 0.95, 1.0) * uStarBright + moon) * night;
}

vec3 skyColor(vec3 rd) { return skyBase(rd) + sunDisc(rd) + nightSky(rd); }

// Direct light: the sun by day, the moon (opposite side of the sky) by night.
vec3 lightDir() { return uSunDir.y >= -0.02 ? uSunDir : -uSunDir; }
vec3 lightRadiance() {
    float moon = 1.0 - smoothstep(-0.15, -0.02, uSunDir.y);
    return sunRadiance() + vec3(0.45, 0.55, 0.85) * 0.32 * moon;
}

vec3 skyAmbient(vec3 n) {
    float day = dayAmt();
    vec3 up  = skyBase(vec3(0.0, 1.0, 0.0));
    vec3 hor = skyBase(normalize(vec3(n.x, 0.05, n.z)));
    vec3 ground = vec3(0.10, 0.09, 0.08) * (0.05 + 0.95 * day);
    vec3 sky = mix(hor, up, clamp(n.y, 0.0, 1.0));
    return mix(ground, sky, smoothstep(-0.35, 0.35, n.y)) * uAmbient;
}
)";

// ------------------------------------------------------- fullscreen VS ----
static const char* kFullscreenVS = R"(
void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)";

// --------------------------------------------- sky + volumetric clouds ----
static const char* kSkyFS = R"(
uniform mat4  uInvVP;
uniform vec3  uCamPos;
uniform vec2  uRes;
uniform float uTime;
uniform float uCoverage;
uniform float uDensity;
uniform float uWind;
uniform int   uSteps;
uniform int   uCloudsOn;
out vec4 frag;

uniform float uCloudBase;
uniform float uCloudThick;
uniform float uCloudBright;
#define CLOUD_BASE uCloudBase
#define CLOUD_TOP  (uCloudBase + uCloudThick)

float cloudDensityFast(vec3 p) {
    float h = (p.y - CLOUD_BASE) / (CLOUD_TOP - CLOUD_BASE);
    float profile = smoothstep(0.0, 0.14, h) * (1.0 - smoothstep(0.55, 1.0, h));
    if (profile <= 0.0) return 0.0;
    vec3 wind = vec3(uTime * 7.0, 0.0, uTime * 3.0) * uWind;
    vec3 q = (p + wind) * 0.00045;
    float base = fbm(q * vec3(1.0, 1.7, 1.0), 2);
    float threshold = mix(0.78, 0.30, uCoverage);
    return clamp((base - threshold) * 6.5, 0.0, 1.0) * profile;
}

float cloudDensity(vec3 p, bool detail) {
    float h = (p.y - CLOUD_BASE) / (CLOUD_TOP - CLOUD_BASE);
    float profile = smoothstep(0.0, 0.12, h) * (1.0 - smoothstep(0.55, 1.0, h));
    if (profile <= 0.0) return 0.0;
    vec3 wind = vec3(uTime * 7.0, 0.0, uTime * 3.0) * uWind;
    vec3 q = (p + wind) * 0.00045;
    float base = fbm(q * vec3(1.0, 1.7, 1.0), 4);
    float threshold = mix(0.80, 0.30, uCoverage);
    float d = clamp((base - threshold) * 7.0, 0.0, 1.0) * profile;
    if (detail && d > 0.0) {
        float e = fbm(q * 5.5, 3);
        d = clamp(d - (1.0 - e) * 0.30 * (1.0 - d * 0.6), 0.0, 1.0);
    }
    return d;
}

float hgN(float c, float g) {   // Henyey-Greenstein * 4pi (isotropic = 1)
    float g2 = g * g;
    return (1.0 - g2) / pow(max(1.0 + g2 - 2.0 * g * c, 1e-3), 1.5);
}

void main() {
    vec2 ndc = gl_FragCoord.xy / uRes * 2.0 - 1.0;
    vec4 far4 = uInvVP * vec4(ndc, 1.0, 1.0);
    vec3 rd = normalize(far4.xyz / far4.w - uCamPos);
    vec3 col = skyColor(rd);

    if (uCloudsOn == 2 && rd.y > 0.015) {
        // Fast fake clouds: single curved sky-dome projection + sun-offset rim lighting (~100x faster than raymarch)
        float denom = max(rd.y + 0.10, 0.10);
        vec3 p = uCamPos + rd * (CLOUD_BASE / denom);
        vec3 wind = vec3(uTime * 7.0, 0.0, uTime * 3.0) * uWind;
        vec3 q = (p + wind) * 0.00038;
        float base = fbm(vec3(q.x, 0.35, q.z), 3);
        float thresh = mix(0.76, 0.28, uCoverage);
        float dens = clamp((base - thresh) * 5.2, 0.0, 1.0);
        if (dens > 0.002) {
            vec3 sp = q + vec3(uSunDir.x, 0.0, uSunDir.z) * 0.045;
            float sunOcc = clamp((fbm(vec3(sp.x, 0.35, sp.z), 2) - thresh) * 4.5, 0.0, 1.0);
            float lit = clamp(1.0 - sunOcc * 0.65, 0.22, 1.0);
            vec3 sunE = sunRadiance();
            vec3 skyUp = skyBase(vec3(0.0, 1.0, 0.0));
            vec3 amb = vec3(dot(skyUp, vec3(0.333))) * 1.45 + skyUp * 0.35;
            float cosT = dot(rd, uSunDir);
            float silver = pow(max(cosT, 0.0), 8.0) * 0.45 * (1.0 - dens * 0.65);
            vec3 cloudCol = (amb * mix(0.55, 1.0, lit) + sunE * (0.28 * lit + silver)) * uCloudBright;
            float haze = smoothstep(0.015, 0.18, rd.y);
            col = mix(col, cloudCol, clamp(dens * (0.72 + 0.28 * uDensity), 0.0, 0.96) * haze);
        }
    } else if (uCloudsOn == 1 && rd.y > 0.02 && uCamPos.y < CLOUD_TOP) {
        float tMin = max((CLOUD_BASE - uCamPos.y) / rd.y, 0.0);
        float tMax = (CLOUD_TOP - uCamPos.y) / rd.y;
        tMax = min(tMax, tMin + 7000.0);
        float dt = (tMax - tMin) / float(uSteps);
        float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
        float t = tMin + dt * jitter;

        float sigma = 0.012 * uDensity;
        float cosT = dot(rd, uSunDir);
        float phase = min(mix(hgN(cosT, 0.6), hgN(cosT, -0.2), 0.3), 4.0);
        vec3 sunE = sunRadiance();
        vec3 skyUp = skyBase(vec3(0.0, 1.0, 0.0));
        vec3 ambTop = vec3(dot(skyUp, vec3(0.333))) * 1.5 + skyUp * 0.35;   // desaturated: clouds scatter white
        bool fastVol = (uSteps <= 16);
        int lightTaps = fastVol ? 1 : (uSteps <= 24 ? 2 : 5);

        float T = 1.0;
        vec3 L = vec3(0.0);
        for (int i = 0; i < uSteps; i++) {
            if (T < 0.04) break;
            vec3 p = uCamPos + rd * t;
            float d = fastVol ? cloudDensityFast(p) : cloudDensity(p, true);
            if (d > 0.002) {
                float od = 0.0, ls = fastVol ? 110.0 : 45.0;
                vec3 lp = p;
                for (int j = 0; j < 5; j++) {
                    if (j >= lightTaps) break;
                    lp += uSunDir * ls;
                    od += (fastVol ? cloudDensityFast(lp) : cloudDensity(lp, false)) * sigma * ls;
                    ls *= fastVol ? 2.2 : 1.6;
                }
                float tr = exp(-od);
                float powder = mix(1.0, 1.0 - exp(-od * 2.0), 0.4);
                float h = clamp((p.y - CLOUD_BASE) / (CLOUD_TOP - CLOUD_BASE), 0.0, 1.0);
                vec3 S = sunE * 0.34 * phase * tr * powder + ambTop * mix(0.40, 1.0, h) * 0.9;
                float stepT = exp(-d * sigma * dt);
                L += T * (1.0 - stepT) * S;
                T *= stepT;
            }
            t += dt;
        }
        float haze = exp(-tMin * 0.00005) * smoothstep(0.02, 0.14, rd.y);
        col = mix(col, col * T + L * uCloudBright, haze);
    }
    frag = vec4(col, 1.0);
}
)";

// ---------------------------------------------------- PBR mesh shaders ----
static const char* kMeshVS = R"(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
uniform mat4 uModel;
uniform mat4 uViewProj;
out vec3 vWorldPos;
out vec3 vNormal;
out vec3 vLocal;     // object-space position scaled to world units (patterns/textures stick to the object)
out vec3 vLocalN;
out mat3 vNM;        // object -> world normal matrix (used to apply normal maps)
out float vClipDist; // cross-platform clip plane distance (works on both GL 3.3 and ES 3.0!)
uniform vec4 uClipPlane;   // used by the water reflection pass (keeps everything above the water)
void main() {
    vec4 wp = uModel * vec4(aPos, 1.0);
    vClipDist = dot(vec4(wp.xyz, 1.0), uClipPlane);
    gl_ClipDistance[0] = vClipDist;
    vWorldPos = wp.xyz;
    vLocal = aPos * vec3(length(uModel[0].xyz), length(uModel[1].xyz), length(uModel[2].xyz));
    vLocalN = aNormal;
    vNM = mat3(normalize(uModel[0].xyz), normalize(uModel[1].xyz), normalize(uModel[2].xyz));
    vNormal = vNM * aNormal;
    gl_Position = uViewProj * wp;
}
)";

static const char* kMeshFS = R"(
in vec3 vWorldPos;
in vec3 vNormal;
in vec3 vLocal;
in vec3 vLocalN;
in mat3 vNM;
in float vClipDist;
uniform vec3  uCamPos;
uniform vec4  uColor;
uniform vec3  uColor2;
uniform sampler2D uNormalTex;
uniform sampler2D uRoughTex;
uniform int   uHasNormal;
uniform int   uHasRough;
uniform float uNormalStrength;
uniform int   uNormalFlipY;
uniform int   uRoughInvert;
uniform int   uPattern;
uniform float uPatternScale;
uniform int   uHasTex;
uniform float uTiling;
uniform sampler2D uTex;
uniform vec3  uFogTint;
uniform float uWaterY;
uniform float uWaterWaveAmp;
uniform float uWaterWaveSpeed;
uniform float uWaterSpacing;
uniform float uTime;
uniform int   uCaustics;
uniform vec4  uWaterBounds;
uniform sampler2D uSwe;
uniform int   uSweSpill;
uniform float uSweSize;
uniform int   uPuddleCount;
uniform vec4  uPuddles[24];      // xyz = world center, w = current radius
uniform vec4  uPuddleMeta[24];   // x = wetness (0..1), y = foam (0..1), z = seed, w = age
uniform float uShadowSoft;
uniform float uFogHeight;
uniform int   uLightCount;
uniform vec4  uLightPos[16];     // xyz position, w range
uniform vec4  uLightColor[16];   // rgb color * intensity, w = cos(inner cone)
uniform vec4  uLightDir[16];     // xyz direction the light points, w = cos(outer cone), -1 for point lights
uniform float uMetallic;
uniform float uRoughness;
uniform float uEmissive;
uniform float uFogDensity;
uniform int   uShadowOn;
uniform mat4  uLightVP;
uniform sampler2DShadow uShadowMap;
out vec4 frag;
const float PI = 3.14159265;

float shadowFactor(vec3 wp, vec3 n, float NdotL) {
    if (uShadowOn == 0) return 1.0;
    vec4 lp = uLightVP * vec4(wp + n * 0.08, 1.0);
    vec3 pc = lp.xyz / lp.w * 0.5 + 0.5;
    if (pc.x < 0.0 || pc.x > 1.0 || pc.y < 0.0 || pc.y > 1.0 || pc.z > 1.0) return 1.0;
    float bias = 0.0005 + 0.0015 * (1.0 - NdotL);
    vec2 texel = 1.0 / vec2(textureSize(uShadowMap, 0));
    float s = 0.0;
    for (int x = -2; x <= 2; x++)
        for (int y = -2; y <= 2; y++)
            s += texture(uShadowMap, vec3(pc.xy + vec2(x, y) * texel * (0.5 * uShadowSoft + 0.25), pc.z - bias));
    return s / 25.0;
}

vec3 triplanar(vec3 p, vec3 n) {
    vec3 w = pow(abs(n), vec3(4.0));
    w /= (w.x + w.y + w.z + 1e-5);
    return texture(uTex, p.zy / uTiling).rgb * w.x + texture(uTex, p.xz / uTiling).rgb * w.y +
           texture(uTex, p.xy / uTiling).rgb * w.z;
}

vec3 triplanarSampler(sampler2D t, vec3 p, vec3 n) {
    vec3 w = pow(abs(n), vec3(4.0));
    w /= (w.x + w.y + w.z + 1e-5);
    return texture(t, p.zy / uTiling).rgb * w.x + texture(t, p.xz / uTiling).rgb * w.y +
           texture(t, p.xy / uTiling).rgb * w.z;
}

// Triplanar normal mapping ("whiteout" blend): returns the perturbed object-space normal.
vec3 mapNormal(vec3 nL) {
    vec3 w = pow(abs(nL), vec3(4.0));
    w /= (w.x + w.y + w.z + 1e-5);
    vec3 tX = texture(uNormalTex, vLocal.zy / uTiling).xyz * 2.0 - 1.0;
    vec3 tY = texture(uNormalTex, vLocal.xz / uTiling).xyz * 2.0 - 1.0;
    vec3 tZ = texture(uNormalTex, vLocal.xy / uTiling).xyz * 2.0 - 1.0;
    if (uNormalFlipY == 1) { tX.y = -tX.y; tY.y = -tY.y; tZ.y = -tZ.y; }
    tX.xy *= uNormalStrength; tY.xy *= uNormalStrength; tZ.xy *= uNormalStrength;
    tX = vec3(tX.xy + nL.zy, abs(tX.z) * nL.x);
    tY = vec3(tY.xy + nL.xz, abs(tY.z) * nL.y);
    tZ = vec3(tZ.xy + nL.xy, abs(tZ.z) * nL.z);
    return normalize(tX.zyx * w.x + tY.xzy * w.y + tZ.xyz * w.z);
}

vec2 dominantUV(vec3 p, vec3 n) {
    vec3 a = abs(n);
    if (a.y >= a.x && a.y >= a.z) return p.xz;
    if (a.x >= a.z) return p.zy;
    return p.xy;
}

// A face drawn on the front (-Z side) of a head-sized object: a smiley, or the material's image as a decal.
vec3 faceColor(vec3 base) {
    vec3 n = normalize(vLocalN);
    float side = 1.0 - smoothstep(-0.5, -0.15, n.z);
    if (side <= 0.0) return base;
    vec2 q = vec2(vLocal.x, vLocal.y) / 0.6;               // -1..1 across the head
    if (uHasTex == 1) {
        vec4 t = texture(uTex, vec2(q.x * 0.5 + 0.5, 0.5 - q.y * 0.5));
        float inside = step(abs(q.x), 1.0) * step(abs(q.y), 1.0);
        return mix(base, t.rgb, t.a * inside * side);
    }
    vec2 e1 = (q - vec2(-0.30, 0.22)) / vec2(0.10, 0.18);
    vec2 e2 = (q - vec2( 0.30, 0.22)) / vec2(0.10, 0.18);
    float eyes = 1.0 - smoothstep(0.80, 1.0, min(length(e1), length(e2)));
    vec2 sc = q - vec2(0.0, 0.12);
    float smile = (1.0 - smoothstep(0.05, 0.085, abs(length(sc) - 0.52))) * (1.0 - smoothstep(-0.30, -0.18, sc.y));
    return mix(base, uColor2, max(eyes, smile) * side);
}

float causticPattern(vec2 p, float t) {
    float a = vnoise(vec3(p * 0.55, t * 0.35));
    float b = vnoise(vec3(p * 0.55 + vec2(17.3 + t * 0.2, 9.1), t * 0.35 + 9.0));
    return pow(1.0 - clamp(abs(a - b) * 4.0, 0.0, 1.0), 5.0);
}
// Matches Water.cpp & kWaterVS (12-wave FFT-inspired directional spectrum)
float meshWaterSurfaceY(vec2 xz) {
    const vec4 W[12] = vec4[12](
        vec4( 0.96,  0.28, 0.14,  64.0),
        vec4( 0.72, -0.69, 0.11,  43.0),
        vec4(-0.48,  0.88, 0.10,  31.0),
        vec4( 0.85,  0.52, 0.09,  22.0),
        vec4(-0.82, -0.57, 0.08,  16.0),
        vec4( 0.34, -0.94, 0.07,  12.0),
        vec4( 0.99, -0.14, 0.06,   8.8),
        vec4(-0.24,  0.97, 0.05,   6.5),
        vec4( 0.61,  0.79, 0.045,  4.9),
        vec4(-0.91,  0.41, 0.04,   3.7),
        vec4( 0.19, -0.98, 0.035,  2.8),
        vec4(-0.68, -0.73, 0.03,   2.1)
    );
    float t = uTime * uWaterWaveSpeed;
    float y = uWaterY;
    for (int i = 0; i < 12; ++i) {
        vec2 d = normalize(W[i].xy);
        float lod = smoothstep(uWaterSpacing * 2.0, uWaterSpacing * 5.0, W[i].w);
        float q = W[i].z * uWaterWaveAmp * lod;
        float k = 6.28318 / W[i].w;
        float c = sqrt(9.81 / k);
        float f = k * (d.x * xz.x + d.y * xz.y - c * t);
        y += (q / k) * sin(f);
    }
    return y;
}

vec3 patternColor(vec3 base) {
    vec2 uv = dominantUV(vLocal, normalize(vLocalN)) / max(uPatternScale, 0.01);
    if (uPattern == 1) {                       // checker
        return mix(base, uColor2, mod(floor(uv.x) + floor(uv.y), 2.0));
    } else if (uPattern == 2) {                // stripes
        return mix(base, uColor2, step(0.5, fract(uv.x)));
    } else if (uPattern == 3) {                // bricks (2 x 1 tiles, color2 = mortar)
        float row = floor(uv.y);
        float bx = uv.x * 0.5 + mod(row, 2.0) * 0.5;
        vec2 f = vec2(fract(bx), fract(uv.y));
        float mortar = (f.x < 0.04 || f.y < 0.08) ? 1.0 : 0.0;
        float tone = 0.85 + 0.3 * hash13(vec3(floor(bx), row, 3.0));
        return mix(base * tone, uColor2, mortar);
    } else if (uPattern == 4) {                // noise
        float n = fbm(vec3(uv * 2.0, 1.7), 4);
        return mix(base, uColor2, smoothstep(0.3, 0.7, n));
    }
    return base;
}

// Cook-Torrance (GGX) reflectance for one light direction, multiplied by N.L (light color is applied by the caller)
vec3 brdf(vec3 N, vec3 V, vec3 L, vec3 albedo, float rough, float metal, vec3 F0) {
    vec3 H = normalize(V + L);
    float NdotL = max(dot(N, L), 0.0);
    float NdotV = max(dot(N, V), 1e-3);
    float NdotH = max(dot(N, H), 0.0);
    float VdotH = max(dot(V, H), 0.0);
    float a = rough * rough, a2 = a * a;
    float dd = NdotH * NdotH * (a2 - 1.0) + 1.0;
    float D = a2 / (PI * dd * dd);
    float k = (rough + 1.0) * (rough + 1.0) / 8.0;
    float G = (NdotL / (NdotL * (1.0 - k) + k)) * (NdotV / (NdotV * (1.0 - k) + k));
    vec3 F = F0 + (1.0 - F0) * pow(1.0 - VdotH, 5.0);
    vec3 spec = D * G * F / (4.0 * NdotV * NdotL + 1e-3);
    vec3 kD = (1.0 - F) * (1.0 - metal);
    return (kD * albedo / PI + spec) * NdotL;
}

uniform int  uWsCount;
uniform vec4 uWsPos[24];
uniform vec4 uWsRot[24];
uniform vec4 uWsBox[24];
uniform vec4 uWsCol[24];
uniform vec4 uWsCol2[24];
uniform vec4 uWsMat[24];
uniform vec4 uReflSkyInfo;
uniform float uReflBoost;

vec3 qrot(vec4 q, vec3 v) {
    return v + 2.0 * cross(q.xyz, cross(q.xyz, v) + q.w * v);
}

vec3 evalReflPattern(int idx, vec3 lp, vec3 ln, vec3 he) {
    vec3 c1 = uWsCol[idx].rgb;
    vec3 c2 = uWsCol2[idx].rgb;
    int pat = int(uWsCol2[idx].w + 0.5);
    float pScale = max(uWsMat[idx].z, 0.01);
    vec2 uv = dominantUV(lp, normalize(ln)) / pScale;

    if (pat == 1) {
        return mix(c1, c2, mod(floor(uv.x) + floor(uv.y), 2.0));
    } else if (pat == 2) {
        return mix(c1, c2, step(0.5, fract(uv.x)));
    } else if (pat == 3) {
        float row = floor(uv.y);
        float bx = uv.x * 0.5 + mod(row, 2.0) * 0.5;
        vec2 f = vec2(fract(bx), fract(uv.y));
        float mortar = (0.04 > f.x || 0.08 > f.y) ? 1.0 : 0.0;
        float tone = 0.85 + 0.3 * hash13(vec3(floor(bx), row, 3.0));
        return mix(c1 * tone, c2, mortar);
    } else if (pat == 4) {
        float n = vnoise(vec3(uv * 2.0, 1.7)) * 0.65 + vnoise(vec3(uv * 4.5, 3.1)) * 0.35;
        return mix(c1, c2, smoothstep(0.3, 0.7, n));
    } else if (pat == 5) {
        vec3 n = normalize(ln);
        float side = 1.0 - smoothstep(-0.5, -0.15, n.z);
        if (side > 0.0) {
            vec2 q = vec2(lp.x, lp.y) / max(he.x, 0.3);
            vec2 e1 = (q - vec2(-0.30, 0.22)) / vec2(0.10, 0.18);
            vec2 e2 = (q - vec2( 0.30, 0.22)) / vec2(0.10, 0.18);
            float eyes = 1.0 - smoothstep(0.80, 1.0, min(length(e1), length(e2)));
            vec2 sc = q - vec2(0.0, 0.12);
            float smile = (1.0 - smoothstep(0.05, 0.085, abs(length(sc) - 0.52))) * (1.0 - smoothstep(-0.30, -0.18, sc.y));
            return mix(c1, c2, max(eyes, smile) * side);
        }
    }
    return c1;
}

vec3 evalReflSkyEnv(vec3 ro, vec3 rd, float rough) {
    vec3 L = lightDir();
    vec3 sunCol = lightRadiance();
    vec3 ambUp = skyAmbient(vec3(0.0, 1.0, 0.0));
    float discFade = pow(clamp(1.0 - rough * 2.2, 0.0, 1.0), 2.0);
    vec3 envCol = skyBase(rd) + sunDisc(rd) * discFade + nightSky(rd) * discFade;

    if (rd.y < 0.0) {
        float tG = -ro.y / min(rd.y, -0.015);
        vec3 gp = ro + rd * tG;
        bool onIsland = (10.5 > abs(gp.x) && 10.5 > abs(gp.z));
        vec3 gAlb = onIsland ? vec3(0.56, 0.45, 0.25) : vec3(0.01, 0.09, 0.18);
        if (onIsland) {
            float grain = vnoise(vec3(gp.xz * 2.5, 0.0)) * 0.12 - 0.06;
            gAlb += vec3(grain);
        } else {
            float rip = vnoise(vec3(gp.xz * 0.45 + vec2(uTime * 0.4, uTime * 0.25), uTime * 0.2));
            gAlb += vec3(0.02, 0.06, 0.09) * rip;
        }
        float gShadow = 1.0;
        for (int s = 0; 24 > s; ++s) {
            if (s >= uWsCount) break;
            vec3 d = gp - uWsPos[s].xyz;
            float r = max(uWsBox[s].x, uWsBox[s].z) * 1.15;
            if (uWsPos[s].y > 0.0 && (r * r) > dot(d.xz, d.xz)) {
                gShadow = min(gShadow, mix(0.35, 1.0, clamp(length(d.xz) / max(r, 0.1), 0.0, 1.0)));
            }
        }
        envCol = gAlb * (ambUp + sunCol * max(L.y, 0.0) * 0.85 * gShadow);
        if (!onIsland) envCol = mix(envCol, skyBase(vec3(rd.x, -rd.y, rd.z)), 0.50);
        float fog = 1.0 - exp(-tG * max(uFogDensity, 0.0015));
        envCol = mix(envCol, skyBase(normalize(vec3(rd.x, 0.04, rd.z))) * uFogTint, clamp(fog, 0.0, 1.0));
    } else if (uReflSkyInfo.x > 0.5 && rd.y > 0.01 && 0.80 > rough && 700.0 > ro.y) {
        float tCloud = max((420.0 - ro.y) / rd.y, 0.0);
        vec3 cp = ro + rd * tCloud;
        vec3 windOff = vec3(uTime * 8.0, 0.0, uTime * 3.5) * max(uReflSkyInfo.w, 0.2);
        vec3 q = (cp + windOff) * 0.00055;
        float n1 = vnoise(q * vec3(1.0, 1.6, 1.0));
        float n2 = vnoise(q * 2.3 + vec3(1.7, 0.0, 2.3));
        float n3 = vnoise(q * 5.2);
        float cloudNoise = n1 * 0.58 + n2 * 0.28 + n3 * 0.14;
        float thresh = mix(0.72, 0.34, clamp(uReflSkyInfo.y, 0.0, 1.0));
        float d = clamp((cloudNoise - thresh) * 6.0, 0.0, 1.0) * clamp(max(uReflSkyInfo.z, 0.65), 0.0, 1.5);
        if (d > 0.005) {
            vec3 skyUp = skyBase(vec3(0.0, 1.0, 0.0));
            float topShade = clamp(0.65 + (n3 - 0.5) * 0.55 + max(L.y, 0.0) * 0.35, 0.35, 1.25);
            vec3 cLit = (sunCol * 0.55 + (vec3(dot(skyUp, vec3(0.333))) * 1.45 + skyUp * 0.35) * 0.90) * topShade;
            float haze = exp(-tCloud * 0.000035) * smoothstep(0.01, 0.10, rd.y) * (1.0 - rough * 1.15);
            envCol = mix(envCol, mix(envCol, cLit, d * 0.95), clamp(haze, 0.0, 1.0));
        }
    }
    return envCol;
}

bool traceWsScene(vec3 ro, vec3 rd, out int hit, out float bestT, out vec3 hitLP, out vec3 hitLN, out vec3 hitHE) {
    bestT = 1e9;
    hit = -1;
    hitLP = vec3(0.0);
    hitLN = vec3(0.0, 1.0, 0.0);
    hitHE = vec3(0.5);
    const float kMinT = 0.03;

    for (int i = 0; 24 > i; ++i) {
        if (i >= uWsCount) break;
        vec4 qInv = uWsRot[i];
        vec3 rro = qrot(qInv, ro - uWsPos[i].xyz);
        vec3 rrd = qrot(qInv, rd);
        vec3 he  = uWsBox[i].xyz;
        float shape = uWsPos[i].w;

        if (abs(shape - 2.0) < 0.5) {
            float r = max(he.x, max(he.y, he.z));
            if (dot(rro, rro) <= r * r * 0.998) continue;
            float b = dot(rro, rrd), c = dot(rro, rro) - r * r;
            float h = b * b - c;
            if (h > 0.0) {
                float t = -b - sqrt(h);
                if (t > kMinT && bestT > t) { bestT = t; hit = i; hitLP = rro + rrd * t; hitLN = normalize(hitLP); hitHE = he; }
            }
        } else if (abs(shape - 4.0) < 0.5) {
            float r = max(he.x, he.z);
            if (abs(rro.y) <= he.y * 0.998 && dot(rro.xz, rro.xz) <= r * r * 0.998) continue;
            float a = dot(rrd.xz, rrd.xz), b = dot(rro.xz, rrd.xz), c = dot(rro.xz, rro.xz) - r * r;
            float disc = b * b - a * c;
            if (disc > 0.0 && a > 1e-6) {
                float t = (-b - sqrt(disc)) / a;
                vec3 p = rro + rrd * t;
                if (t > kMinT && bestT > t && he.y >= abs(p.y)) { bestT = t; hit = i; hitLP = p; hitLN = normalize(vec3(p.x, 0.0, p.z)); hitHE = he; }
            }
            if (abs(rrd.y) > 1e-5) {
                for (int cap = -1; 1 >= cap; cap += 2) {
                    float t = (he.y * float(cap) - rro.y) / rrd.y;
                    vec3 p = rro + rrd * t;
                    if (t > kMinT && bestT > t && (r * r) >= dot(p.xz, p.xz)) { bestT = t; hit = i; hitLP = p; hitLN = vec3(0.0, float(cap), 0.0); hitHE = he; }
                }
            }
        } else if (abs(shape - 5.0) < 0.5) {
            float R_out = max(he.x, he.z);
            float r_tube = R_out * 0.28;
            float R_maj  = R_out - r_tube;
            if (length(vec2(length(rro.xz) - R_maj, rro.y)) <= r_tube * 0.995) continue;
            vec3 invD = 1.0 / (rrd + sign(rrd) * 1e-7 + vec3(1e-9));
            vec3 t0 = (-he - rro) * invD, t1 = (he - rro) * invD;
            float tN = max(max(min(t0.x, t1.x), min(t0.y, t1.y)), min(t0.z, t1.z));
            float tF = min(min(max(t0.x, t1.x), max(t0.y, t1.y)), max(t0.z, t1.z));
            if (tF >= max(tN, kMinT) && bestT > tN) {
                float tm = max(tN, kMinT);
                for (int s = 0; 14 > s; ++s) {
                    vec3 p = rro + rrd * tm;
                    float dist = length(vec2(length(p.xz) - R_maj, p.y)) - r_tube;
                    if (0.008 > dist) {
                        if (bestT > tm) {
                            bestT = tm; hit = i; hitLP = p; hitHE = he;
                            vec2 q = normalize(p.xz + vec2(1e-6)) * R_maj;
                            hitLN = normalize(p - vec3(q.x, 0.0, q.y));
                        }
                        break;
                    }
                    tm += max(dist, 0.02);
                    if (tm > tF) break;
                }
            }
        } else {
            if (he.x > abs(rro.x) && he.y > abs(rro.y) && he.z > abs(rro.z)) continue;
            vec3 invD = 1.0 / (rrd + sign(rrd) * 1e-7 + vec3(1e-9));
            vec3 t0 = (-he - rro) * invD, t1 = (he - rro) * invD;
            vec3 tmin = min(t0, t1), tmax = max(t0, t1);
            float tN = max(max(tmin.x, tmin.y), tmin.z), tF = min(min(tmax.x, tmax.y), tmax.z);
            if (tF >= max(tN, kMinT) && tN > kMinT && bestT > tN) {
                bestT = tN; hit = i; hitLP = rro + rrd * tN; hitHE = he;
                vec3 p = hitLP / max(he, vec3(1e-4));
                vec3 ap = abs(p);
                if (ap.x > ap.y && ap.x > ap.z) hitLN = vec3(sign(p.x), 0.0, 0.0);
                else if (ap.y > ap.z)            hitLN = vec3(0.0, sign(p.y), 0.0);
                else                             hitLN = vec3(0.0, 0.0, sign(p.z));
                // Soften sharp box edges on small character-sized limbs so reflected R6 looks beveled
                if (max(he.x, max(he.y, he.z)) < 1.35) {
                    vec3 bev = smoothstep(0.76, 1.0, ap) * sign(p) * 0.38;
                    hitLN = normalize(hitLN + bev);
                }
            }
        }
    }
    return hit >= 0;
}

vec3 shadeWsHit(int hit, vec3 hitLP, vec3 hitLN, vec3 hitHE, vec3 rd, vec3 reflColor) {
    vec3 L = lightDir();
    vec3 sunCol = lightRadiance();
    vec4 qFwd = vec4(-uWsRot[hit].xyz, uWsRot[hit].w);
    vec3 hitN = normalize(qrot(qFwd, hitLN));
    vec3 srgb = evalReflPattern(hit, hitLP, hitLN, hitHE);
    vec3 alb = pow(srgb, vec3(2.2));
    float mMetal = uWsBox[hit].w;
    float mRough = uWsCol[hit].w;
    float ndv = max(dot(hitN, -rd), 0.001);
    vec3 F0 = mix(vec3(0.04), alb, mMetal);
    vec3 F = F0 + (max(vec3(1.0 - mRough), F0) - F0) * pow(1.0 - ndv, 4.0);
    vec3 diffuse = (1.0 - F) * (1.0 - mMetal) * alb * (skyAmbient(hitN) + sunCol * max(dot(hitN, L), 0.0) * 1.05);
    vec3 H = normalize(L - rd);
    vec3 spec = F0 * sunCol * pow(max(dot(hitN, H), 0.0), mix(160.0, 10.0, mRough)) * 1.25;
    float gloss = clamp(1.0 - mRough * 1.15, 0.0, 1.0);
    return diffuse + reflColor * F * gloss + spec;
}

vec3 evalWorkspaceReflection(vec3 ro, vec3 rd, float rough) {
    vec3 L = lightDir();
    vec3 sunCol = lightRadiance();
    vec3 envCol = evalReflSkyEnv(ro, rd, rough);

    if (uWsCount > 0 && 0.78 > rough) {
        int hit = -1;
        float bestT = 1e9;
        vec3 hitLP, hitLN, hitHE;
        bool hasHit = traceWsScene(ro, rd, hit, bestT, hitLP, hitLN, hitHE);

        if (hasHit) {
            vec4 qFwd = vec4(-uWsRot[hit].xyz, uWsRot[hit].w);
            vec3 hitN = normalize(qrot(qFwd, hitLN));
            vec3 hitW = ro + rd * bestT;
            float mMetal = uWsBox[hit].w;
            float mRough = uWsCol[hit].w;
            vec3 R2 = reflect(rd, hitN);
            vec3 bounceCol = evalReflSkyEnv(hitW + hitN * 0.05, R2, max(rough, mRough));

            // Recursive Bounce 2: glossy/metallic reflected objects reflect OTHER objects inside them!
            if (mMetal > 0.15 || mRough < 0.45) {
                int hit2 = -1;
                float bestT2 = 1e9;
                vec3 lp2, ln2, he2;
                if (traceWsScene(hitW + hitN * 0.06, R2, hit2, bestT2, lp2, ln2, he2)) {
                    vec4 qFwd2 = vec4(-uWsRot[hit2].xyz, uWsRot[hit2].w);
                    vec3 hitN2 = normalize(qrot(qFwd2, ln2));
                    vec3 hitW2 = hitW + hitN * 0.06 + R2 * bestT2;
                    vec3 R3 = reflect(R2, hitN2);
                    vec3 sky3 = evalReflSkyEnv(hitW2 + hitN2 * 0.05, R3, max(mRough, uWsCol[hit2].w));
                    vec3 obj2 = shadeWsHit(hit2, lp2, ln2, he2, R2, sky3);
                    float f2 = 1.0 - smoothstep(55.0, 140.0, bestT2);
                    bounceCol = mix(bounceCol, obj2, f2 * clamp(1.0 - mRough * 1.15, 0.0, 1.0));
                }
            }

            vec3 objCol = shadeWsHit(hit, hitLP, hitLN, hitHE, rd, bounceCol);
            float fade = 1.0 - smoothstep(65.0, 150.0, bestT);
            envCol = mix(envCol, objCol, fade * clamp(1.0 - rough * 1.25, 0.0, 1.0));
        }

        // Real water-plane reflection for glossy/metallic objects looking down toward the ocean
        if (uWaterBounds.z > uWaterBounds.x && rd.y < -0.001 && ro.y > uWaterY) {
            float tW = (uWaterY - ro.y) / rd.y;
            if (tW > 0.05 && tW < bestT) {
                vec3 wp = ro + rd * tW;
                if (wp.x >= uWaterBounds.x && wp.x <= uWaterBounds.z && wp.z >= uWaterBounds.y && wp.z <= uWaterBounds.w) {
                    float wn = vnoise(vec3(wp.xz * 0.65 + uTime * 0.25, uTime * 0.35)) - 0.5;
                    vec3 wN = normalize(vec3(wn * 0.18, 1.0, (vnoise(vec3(wp.xz * 0.65 + 17.3, uTime * 0.32)) - 0.5) * 0.18));
                    vec3 wR = reflect(rd, wN);
                    wR.y = max(wR.y, 0.02);
                    float wF = 0.06 + 0.94 * pow(1.0 - clamp(dot(wN, -rd), 0.0, 1.0), 4.0);
                    vec3 wDeep = vec3(0.02, 0.14, 0.24) * (skyAmbient(vec3(0.0, 1.0, 0.0)) + sunCol * 0.15);
                    vec3 wCol = mix(wDeep, evalReflSkyEnv(wp + wN * 0.05, wR, 0.08), wF);
                    vec3 wH = normalize(L - rd);
                    wCol += sunCol * pow(max(dot(wN, wH), 0.0), 220.0) * 1.4;
                    float wFade = 1.0 - smoothstep(80.0, 220.0, tW);
                    envCol = mix(envCol, wCol, wFade * clamp(1.0 - rough * 1.25, 0.0, 1.0));
                }
            }
        }
    }
    return mix(envCol, skyAmbient(rd), rough * rough);
}

// Fog amount along the view ray. With a height falloff the fog is thickest near the ground.
float fogAmount(vec3 camPos, vec3 wp) {
    float dist = length(wp - camPos);
    if (uFogHeight <= 0.0001) return 1.0 - exp(-dist * uFogDensity);
    float y0 = max(camPos.y, -5.0), y1 = max(wp.y, -5.0);
    float dy = y1 - y0;
    float avg = abs(dy * uFogHeight) < 1e-3 ? exp(-uFogHeight * y0) : (exp(-uFogHeight * y0) - exp(-uFogHeight * y1)) / (uFogHeight * dy);
    return 1.0 - exp(-dist * uFogDensity * avg);
}

void main() {
    if (vClipDist < 0.0) discard;
    vec3 N = normalize(vNormal);
    if (uHasNormal == 1) N = normalize(vNM * mapNormal(normalize(vLocalN)));
    vec3 V = normalize(uCamPos - vWorldPos);
    if (!gl_FrontFacing) N = -N;

    vec3 baseSrgb = uColor.rgb;
    if (uPattern == 5) baseSrgb = faceColor(baseSrgb);
    else if (uHasTex == 1) baseSrgb *= triplanar(vLocal, normalize(vLocalN));
    else if (uPattern != 0) baseSrgb = patternColor(baseSrgb);
    vec3 albedo = pow(baseSrgb, vec3(2.2));
    float rough = clamp(uRoughness, 0.04, 1.0);
    if (uHasRough == 1) {
        float r = triplanarSampler(uRoughTex, vLocal, normalize(vLocalN)).r;
        if (uRoughInvert == 1) r = 1.0 - r;
        rough = clamp(uRoughness * r, 0.04, 1.0);
    }
    float metal = clamp(uMetallic, 0.0, 1.0);
    vec3 F0 = mix(vec3(0.04), albedo, metal);
    float NdotV = max(dot(N, V), 1e-3);

    // ---- Dynamic lingering wetness, spreading puddles, frothy foam rims & slow evaporation
    float maxWet = 0.0;
    float maxFoam = 0.0;
    if (uPuddleCount > 0 && N.y > 0.35) {
        for (int i = 0; i < 24; ++i) {
            if (i >= uPuddleCount) break;
            vec4 pd = uPuddles[i];
            vec4 pm = uPuddleMeta[i];
            float dy = abs(vWorldPos.y - pd.y);
            if (dy > 0.65) continue;
            vec2 dp = vWorldPos.xz - pd.xz;
            float dist = length(dp);
            if (dist > pd.w * 1.45) continue;
            float nEdge = vnoise(vec3(vWorldPos.xz * 0.9 + pm.z, 1.7)) * 0.45
                        + vnoise(vec3(vWorldPos.xz * 2.4 - pm.z * 0.7, 3.1)) * 0.25;
            float effR = pd.w * (0.72 + nEdge);
            float inside = 1.0 - smoothstep(effR * 0.55, effR * 1.08, dist);
            float hMask = 1.0 - smoothstep(0.18, 0.65, dy);
            float w = inside * hMask * pm.x;
            maxWet = max(maxWet, w);
            // Frothy white foam rim hugs the leading outer edge while the puddle is fresh
            float ring = smoothstep(effR * 0.52, effR * 0.80, dist) * (1.0 - smoothstep(effR * 0.82, effR * 1.08, dist));
            float foamNoise = smoothstep(0.28, 0.78, vnoise(vec3(vWorldPos.xz * 3.8 + pm.z, uTime * 0.12)));
            maxFoam = max(maxFoam, ring * foamNoise * pm.y * hMask);
        }
        if (maxWet > 0.001) {
            // Natural damp surface darkening without harsh mirror/light-bending distortion on splashed objects
            albedo *= mix(1.0, 0.48, clamp(maxWet * 1.15, 0.0, 1.0));
            rough = mix(rough, 0.30, smoothstep(0.18, 0.85, maxWet));
        }
    }

    // Sun (or moon) with shadows
    vec3 L = lightDir();
    float NdotL = max(dot(N, L), 0.0);
    float sh = shadowFactor(vWorldPos, N, NdotL);
    vec3 Lo = brdf(N, V, L, albedo, rough, metal, F0) * lightRadiance() * sh;
    // Only project caustics on genuinely submerged underwater surfaces — never on wet/splash-damp tops.
    if (uCaustics == 1 && L.y > 0.0 && maxWet < 0.05 &&
        vWorldPos.x > uWaterBounds.x && uWaterBounds.z > vWorldPos.x &&
        vWorldPos.z > uWaterBounds.y && uWaterBounds.w > vWorldPos.z) {
        bool allowCaust = true;
        float caustMask = 1.0;
        float depth = 0.0;
        if (uSweSpill == 1) {
            vec2 csuv = vWorldPos.xz / uSweSize + 0.5;
            float ce = max(abs(csuv.x - 0.5), abs(csuv.y - 0.5));
            vec4 sws = texture(uSwe, csuv);
            caustMask = smoothstep(0.49, 0.36, ce) * smoothstep(0.45, 1.15, sws.r);
            depth = (sws.a + sws.r) - vWorldPos.y;
            if (caustMask < 0.005 || depth < 0.45) allowCaust = false;
        } else {
            float surfY = meshWaterSurfaceY(vWorldPos.xz);
            depth = surfY - vWorldPos.y;
            if (depth < 0.65) allowCaust = false;
        }
        if (allowCaust && depth > 0.0) {
            float edgeX = min(vWorldPos.x - uWaterBounds.x, uWaterBounds.z - vWorldPos.x);
            float edgeZ = min(vWorldPos.z - uWaterBounds.y, uWaterBounds.w - vWorldPos.z);
            float edgeFade = smoothstep(0.0, 0.35, min(edgeX, edgeZ));
            float waterFade = (uSweSpill == 1) ? smoothstep(0.45, 1.15, depth) : smoothstep(0.65, 1.35, depth);
            vec2 caustXZ = vWorldPos.xz + L.xz * (depth / max(L.y, 0.28));
            float upBias = 0.35 + 0.65 * clamp(N.y, 0.0, 1.0);
            Lo += albedo / PI * lightRadiance() * NdotL * sh * causticPattern(caustXZ, uTime) * 2.2 * exp(-depth * 0.16) * edgeFade * waterFade * upBias * caustMask;
        }
    }
    if (maxFoam > 0.001) {
        vec3 fCol = vec3(0.92, 0.95, 0.97) * (skyAmbient(vec3(0.0, 1.0, 0.0)) * 0.85 + lightRadiance() * 0.18 * max(L.y, 0.0));
        albedo = mix(albedo, fCol, clamp(maxFoam * 0.85, 0.0, 0.85));
        Lo += fCol * clamp(maxFoam * 0.35, 0.0, 0.35);
    }

    // Point and spot lights
    for (int i = 0; i < 16; i++) {
        if (i >= uLightCount) break;
        vec3 toL = uLightPos[i].xyz - vWorldPos;
        float d = length(toL);
        float range = uLightPos[i].w;
        if (d >= range) continue;
        vec3 Ld = toL / d;
        float x = d / range;
        float atten = clamp(1.0 - x * x * x * x, 0.0, 1.0);
        atten = atten * atten / (d * d + 1.0);
        float spot = 1.0;
        if (uLightDir[i].w > -0.5) spot = smoothstep(uLightDir[i].w, uLightColor[i].w, dot(-Ld, uLightDir[i].xyz));
        Lo += brdf(N, V, Ld, albedo, rough, metal, F0) * uLightColor[i].rgb * (atten * spot);
    }

    // Ambient light and reflections from the procedural sky
    vec3 amb = skyAmbient(N);
    vec3 R = reflect(-V, N);
    vec3 env = evalWorkspaceReflection(vWorldPos + N * 0.035, R, rough);
    vec3 Fa = F0 + (max(vec3(1.0 - rough), F0) - F0) * pow(1.0 - NdotV, 5.0);
    float smoothFactor = clamp(1.0 - rough, 0.0, 1.0); vec3 reflWeight = clamp(Fa + vec3(uReflBoost * smoothFactor * smoothFactor * smoothFactor), 0.0, 1.0); vec3 ambient = (1.0 - reflWeight) * (1.0 - metal) * albedo * amb + env * reflWeight * mix(0.45, 1.0, sh);

    vec3 col = Lo + ambient + albedo * uEmissive;

    float fog = fogAmount(uCamPos, vWorldPos);
    col = mix(col, skyBase(normalize(vec3(-V.x, 0.03, -V.z))) * uFogTint, fog);

    frag = vec4(col, uColor.a);
}
)";


// --------------------------------------------------------------- shadow ----
static const char* kShadowVS = R"(
layout(location = 0) in vec3 aPos;
uniform mat4 uModel;
uniform mat4 uLightVP;
void main() { gl_Position = uLightVP * uModel * vec4(aPos, 1.0); }
)";
static const char* kShadowFS = R"(
void main() {}
)";

// ---------------------------------------------------------------- water ----
static const char* kWaterVS = R"(
layout(location = 0) in vec3 aPos;
uniform mat4  uModel;
uniform mat4  uViewProj;
uniform float uTime;
uniform float uAmp;
uniform float uSpeed;
uniform float uChop;
uniform float uSpacing;   // distance between grid vertices in world units
uniform sampler2D uRipple;
uniform vec2  uRippleCenter;
uniform float uRippleSize;
uniform float uRippleGain;
uniform int   uObsCount;
uniform vec4  uObs[16];    // (minX, minZ, maxX, maxZ) solid obstacles in world space
uniform sampler2D uSwe;    // Swash Stelling-Duinmeijer RGBA32F: r=h, g=u, b=v, a=bed
uniform int   uSweOn;
uniform int   uSweSpill;
uniform float uSweSize;    // world width of the SWE domain (e.g. 64m)
out vec3  vWorldPos;
out vec3  vNormal;
out float vHeight;
out float vSweDepth;
out float vSweSpeed;
out float vSweBlend;
out float vSweDryBed;

// 12-wave FFT-inspired directional ocean spectrum: (dir.x, dir.y, steepness, wavelength)
const vec4 W[12] = vec4[12](
    vec4( 0.96,  0.28, 0.14,  64.0),
    vec4( 0.72, -0.69, 0.11,  43.0),
    vec4(-0.48,  0.88, 0.10,  31.0),
    vec4( 0.85,  0.52, 0.09,  22.0),
    vec4(-0.82, -0.57, 0.08,  16.0),
    vec4( 0.34, -0.94, 0.07,  12.0),
    vec4( 0.99, -0.14, 0.06,   8.8),
    vec4(-0.24,  0.97, 0.05,   6.5),
    vec4( 0.61,  0.79, 0.045,  4.9),
    vec4(-0.91,  0.41, 0.04,   3.7),
    vec4( 0.19, -0.98, 0.035,  2.8),
    vec4(-0.68, -0.73, 0.03,   2.1));

void main() {
    vec3 wp = (uModel * vec4(aPos, 1.0)).xyz;
    vec3 p = wp;
    vec3 tangent = vec3(1.0, 0.0, 0.0);
    vec3 binormal = vec3(0.0, 0.0, 1.0);
    float t = uTime * uSpeed;
    for (int i = 0; i < 12; i++) {
        vec2 d = normalize(W[i].xy);
        // fade out waves too short for the mesh resolution (prevents aliasing on large oceans)
        float lod = smoothstep(uSpacing * 2.0, uSpacing * 5.0, W[i].w);
        float q = W[i].z * uAmp * lod;
        float k = 6.28318 / W[i].w;
        float c = sqrt(9.81 / k);
        float f = k * (dot(d, wp.xz) - c * t);
        float a = q / k;
        float s = sin(f), co = cos(f);
        p.x += d.x * a * co * uChop;
        p.z += d.y * a * co * uChop;
        p.y += a * s;
        tangent  += vec3(-d.x * d.x * q * s * uChop, d.x * q * co, -d.x * d.y * q * s * uChop);
        binormal += vec3(-d.x * d.y * q * s * uChop, d.y * q * co, -d.y * d.y * q * s * uChop);
    }
    // Interactive ripples: a height field simulated on the GPU (splashes, wakes)
    vec2 ruv = (wp.xz - uRippleCenter) / uRippleSize + 0.5;
    float edge = 1.0 - smoothstep(0.38, 0.5, max(abs(ruv.x - 0.5), abs(ruv.y - 0.5)));
    float rEps = 1.0 / 256.0;
    float rC = textureLod(uRipple, ruv, 0.0).r;
    float rL = textureLod(uRipple, ruv - vec2(rEps, 0.0), 0.0).r;
    float rR = textureLod(uRipple, ruv + vec2(rEps, 0.0), 0.0).r;
    float rD = textureLod(uRipple, ruv - vec2(0.0, rEps), 0.0).r;
    float rU = textureLod(uRipple, ruv + vec2(0.0, rEps), 0.0).r;
    float rScale = edge * uRippleGain;
    p.y += rC * rScale;
    float worldTexel = max(uRippleSize * rEps * 2.0, 0.05);
    tangent.y  += (rR - rL) * rScale / worldTexel;
    binormal.y += (rU - rD) * rScale / worldTexel;

    // Obstacle interaction: waves wrap/calm slightly around solid obstacles with a subtle pile-up rim
    if (uObsCount > 0) {
        float obsCalm = 1.0;
        float surge = 0.0;
        for (int i = 0; i < 16; ++i) {
            if (i >= uObsCount) break;
            vec4 ob = uObs[i];
            float dx = max(max(ob.x - wp.x, 0.0), wp.x - ob.z);
            float dz = max(max(ob.y - wp.z, 0.0), wp.z - ob.w);
            float dist = sqrt(dx * dx + dz * dz);
            // Calm vertical amplitude right inside/against solid walls so waves don't clip flatly through
            obsCalm = min(obsCalm, smoothstep(0.0, 1.35, dist));
            // Subtle physical run-up crest right outside the obstacle edge
            float rim = exp(-pow((dist - 0.55) / 0.65, 2.0));
            surge = max(surge, rim);
        }
        float waveY = p.y - wp.y;
        p.y = wp.y + waveY * mix(0.28, 1.0, obsCalm) + surge * 0.14 * max(uAmp, 0.25);
    }

    vWorldPos = p;
    vNormal = normalize(cross(binormal, tangent));
    vHeight = p.y - wp.y;
    vSweDepth = 99.0;
    vSweSpeed = 0.0;
    vSweBlend = 0.0;
    vSweDryBed = 0.0;

    // Swash Stelling & Duinmeijer (2003) real shallow-water surface override inside the solver domain!
    if (uSweOn == 1) {
        vec2 suv = wp.xz / uSweSize + 0.5;
        float bEdge = max(abs(suv.x - 0.5), abs(suv.y - 0.5));
        if (bEdge < 0.495) {
            float blend = (uSweSpill == 1) ? 1.0 : (1.0 - smoothstep(0.39, 0.485, bEdge));
            float e = 1.0 / 256.0;
            vec4 sC = textureLod(uSwe, suv, 0.0);
            vec4 sL = textureLod(uSwe, suv - vec2(e, 0.0), 0.0);
            vec4 sR = textureLod(uSwe, suv + vec2(e, 0.0), 0.0);
            vec4 sD = textureLod(uSwe, suv - vec2(0.0, e), 0.0);
            vec4 sU = textureLod(uSwe, suv + vec2(0.0, e), 0.0);
            float zC = sC.r + sC.a;
            float zL = sL.r + sL.a;
            float zR = sR.r + sR.a;
            float zD = sD.r + sD.a;
            float zU = sU.r + sU.a;
            float dxW = max(uSweSize * e * 2.0, 0.05);
            vec3 sweN = normalize(vec3(zL - zR, dxW, zD - zU));
            // Clamp single-cell height spikes & smooth the thin leading edge cleanly
            float maxNb = max(max(zL, zR), max(zD, zU));
            float clampedZ = min(zC, maxNb + 0.06);
            float smoothZ = (clampedZ * 2.0 + zL + zR + zD + zU) / 6.0;
            float edgeSmooth = 1.0 - smoothstep(0.02, 0.35, sC.r);
            bool dryBed = (uSweSpill == 1) ? (sC.r < 0.015) : (sC.a > wp.y + 0.02);
            float sweY = (uSweSpill == 1)
                ? mix(clampedZ, smoothZ, edgeSmooth)
                : ((!dryBed && sC.r > 0.01) ? clamp(zC, wp.y - 8.5, wp.y + 4.0) : wp.y);
            vWorldPos.x = mix(p.x, wp.x, blend);
            vWorldPos.z = mix(p.z, wp.z, blend);
            vWorldPos.y = (uSweSpill == 1) ? sweY : mix(p.y, sweY, blend * (dryBed ? 0.0 : 1.0));
            vNormal = normalize(mix(vNormal, sweN, (uSweSpill == 1) ? 0.9 : (blend * (dryBed ? 0.0 : 0.85))));
            vHeight = vWorldPos.y - wp.y;
            vSweDepth = sC.r;
            vSweSpeed = length(vec2(sC.g, sC.b));
            vSweBlend = blend;
            vSweDryBed = dryBed ? 1.0 : 0.0;
        } else if (uSweSpill == 1) {
            // Keep outer discarded ring at the actual edge SWE height (no vertical sky curtain!)
            vec4 sEdge = textureLod(uSwe, clamp(suv, vec2(0.005), vec2(0.995)), 0.0);
            vWorldPos.y = sEdge.r + sEdge.a;
            vSweBlend = 1.0;
            vSweDepth = 0.0;
            vSweDryBed = 1.0;
        }
    }
    gl_Position = uViewProj * vec4(vWorldPos, 1.0);
}
)";

static const char* kWaterFS = R"(
in vec3  vWorldPos;
in vec3  vNormal;
in float vHeight;
in float vSweDepth;
in float vSweSpeed;
in float vSweBlend;
in float vSweDryBed;
uniform vec3  uCamPos;
uniform vec4  uColor;          // deep water color (rgb), opacity (a)
uniform vec3  uShallow;
uniform float uTime;
uniform float uAmp;
uniform float uFogDensity;
uniform float uFogHeight;
uniform vec3  uFogTint;
uniform float uReflectivity;
uniform float uFoam;
uniform float uRippleGain;
uniform float uClarity;
uniform float uRefract;
uniform vec2  uRes;
uniform float uNear;
uniform float uFar;
uniform int   uUseReflect;
uniform int   uUnderwater;
uniform vec2  uRippleCenter;
uniform float uRippleSize;
uniform int   uObsCount;
uniform vec4  uObs[16];    // (minX, minZ, maxX, maxZ) solid obstacles in world space
uniform int   uSweSpill;
uniform float uSweSize;
uniform sampler2D uRipple;
uniform sampler2D uReflect;
uniform sampler2D uSceneColor;
uniform sampler2D uSceneDepth;
out vec4 frag;

float linearDepth(float d) {
    float z = d * 2.0 - 1.0;
    return 2.0 * uNear * uFar / (uFar + uNear - z * (uFar - uNear));
}

void main() {
    float bDist = max(abs(vWorldPos.x), abs(vWorldPos.z));
    // Clean per-pixel cutoff at the SWE solver domain border when Spill out is ON
    if (uSweSpill == 1 && bDist > uSweSize * 0.495) discard;
    // Clean cutoff on dry cells & thin spike fringe in Spill mode
    if (uSweSpill == 1 && vSweDepth < 0.028) discard;
    if (vSweBlend > 0.35 && vSweDryBed > 0.5 && vSweDepth < 0.008) discard;
    vec3 V = normalize(uCamPos - vWorldPos);
    vec3 N = normalize(vNormal);
    if (!gl_FrontFacing) N = -N;
    float distToCam = length(uCamPos - vWorldPos);
    vec2 uv = vWorldPos.xz;

    // Swash-style crisp, calm glass-clear ocean micro-ripples
    float rippleFade = 1.0 - smoothstep(35.0, 200.0, distToCam);
    float nearFade = 1.0 - smoothstep(8.0, 65.0, distToCam);
    float microFade = 1.0 - smoothstep(3.0, 30.0, distToCam);
    float r1 = vnoise(vec3(uv * 0.75 + vec2(uTime * 0.30, uTime * 0.18), uTime * 0.22));
    float r2 = vnoise(vec3(uv * 0.75 + vec2(-uTime * 0.22, uTime * 0.26) + 31.7, uTime * 0.20));
    float r3 = vnoise(vec3(uv * 2.6 + vec2(uTime * 0.42, -uTime * 0.30) + 7.3, uTime * 0.38));
    float r4 = vnoise(vec3(uv * 2.6 + vec2(-uTime * 0.34, -uTime * 0.22) + 55.1, uTime * 0.34));
    float r5 = vnoise(vec3(uv * 7.2 + vec2(uTime * 0.55, uTime * 0.40) + 19.4, uTime * 0.62));
    float r6 = vnoise(vec3(uv * 7.2 + vec2(-uTime * 0.48, uTime * 0.35) + 83.2, uTime * 0.56));
    N = normalize(N + vec3(r1 - 0.5, 0.0, r2 - 0.5) * 0.14 * rippleFade
                    + vec3(r3 - 0.5, 0.0, r4 - 0.5) * 0.09 * nearFade
                    + vec3(r5 - 0.5, 0.0, r6 - 0.5) * 0.055 * microFade);

    // Splashes, wakes & persistent advected foam from the RGBA16F shallow-water simulation
    vec2 ruv = (vWorldPos.xz - uRippleCenter) / uRippleSize + 0.5;
    float redge = 1.0 - smoothstep(0.38, 0.5, max(abs(ruv.x - 0.5), abs(ruv.y - 0.5)));
    const float e = 1.0 / 256.0;
    vec4 sC = texture(uRipple, ruv);
    float hL = texture(uRipple, ruv - vec2(e, 0.0)).r, hR = texture(uRipple, ruv + vec2(e, 0.0)).r;
    float hD = texture(uRipple, ruv - vec2(0.0, e)).r, hU = texture(uRipple, ruv + vec2(0.0, e)).r;
    float hC = sC.r;
    float simFoam = clamp(sC.b, 0.0, 1.0) * redge;
    N = normalize(N + vec3(hL - hR, 0.0, hD - hU) * uRippleGain * redge * 1.6);

    float cosT = clamp(dot(N, V), 0.0, 1.0);
    float F = 0.02 + 0.98 * pow(1.0 - cosT, 4.0);
    F = clamp(F * uReflectivity, 0.0, 1.0);
    F = max(F, (uReflectivity - 1.0) * 0.25);          // reflectiveness above 1 also lifts head-on reflections

    vec3 light = skyAmbient(vec3(0.0, 1.0, 0.0)) * 1.6 + lightRadiance() * 0.15 * max(lightDir().y, 0.0);
    vec3 deep = pow(uColor.rgb, vec3(2.2));
    vec3 shallow = pow(uShallow, vec3(2.2));

    // Seen from below the surface: Snell's Window (clear see-through sky/sun/world) + total internal reflection
    if (uUnderwater == 1) {
        vec2 suv = gl_FragCoord.xy / uRes;
        float waterZ = linearDepth(gl_FragCoord.z);

        // Water (n=1.333) -> Air (n=1.0): critical angle sin(theta_c) = 0.75, cos(theta_c) = 0.661
        const float eta = 1.333;
        float cosThetaI = clamp(dot(N, V), 0.0, 1.0);
        float sin2T = eta * eta * (1.0 - cosThetaI * cosThetaI);

        // Smooth edge around the critical angle so wave ripples shimmer along Snell's window rim
        float windowMask = 1.0 - smoothstep(0.86, 1.03, sin2T);

        // Refracted ray going UP into the air (Snell's law)
        vec3 Rair = refract(-V, N, eta);
        if (length(Rair) < 0.001) Rair = vec3(-V.x, max(-V.y, 0.2), -V.z);
        else Rair = normalize(vec3(Rair.x, max(Rair.y, 0.01), Rair.z));

        // Real sky + sun seen clearly through Snell's window
        vec3 airSky = skyColor(Rair);
        // Bright crisp refracted sun disc & corona through the rippling surface
        float sDot = max(dot(Rair, lightDir()), 0.0);
        airSky += lightRadiance() * (pow(sDot, 420.0) * 6.0 + pow(sDot, 36.0) * 0.75);

        // Refracted above-water scene geometry (pillars, characters, islands, etc.)
        vec2 refrOff = N.xz * 0.045 * uRefract * (1.0 + 0.6 * (1.0 - windowMask));
        vec2 uvR = clamp(suv + refrOff * 1.12, 0.002, 0.998);
        vec2 uvG = clamp(suv + refrOff,        0.002, 0.998);
        vec2 uvB = clamp(suv + refrOff * 0.88, 0.002, 0.998);
        float sdR = texture(uSceneDepth, uvG).r;
        vec3 aboveScene = vec3(
            texture(uSceneColor, uvR).r,
            texture(uSceneColor, uvG).g,
            texture(uSceneColor, uvB).b
        );
        // Only mix in refracted geometry if it is actually behind (above) the water surface
        float hasAboveObj = (sdR < 0.9999 && linearDepth(sdR) > waterZ) ? 1.0 : 0.0;
        vec3 throughCol = mix(airSky, mix(airSky, aboveScene, 0.88), hasAboveObj);

        // Subtle chromatic dispersion rainbow sheen right along Snell's window ring
        float rimBand = smoothstep(0.76, 0.96, sin2T) * (1.0 - smoothstep(0.96, 1.10, sin2T));
        vec3 dispGlow = vec3(0.95, 0.72, 1.0) * rimBand * 0.22 * (0.4 + 0.6 * max(lightDir().y, 0.0));

        // Total internal reflection outside Snell's window (shimmering dark teal mirror with caustics)
        float ca1 = vnoise(vec3(uv * 0.48, uTime * 0.38));
        float ca2 = vnoise(vec3(uv * 0.48 + vec2(17.3 + uTime * 0.22, 9.1), uTime * 0.38 + 9.0));
        float cb1 = vnoise(vec3(uv * 1.05 + 13.7, uTime * 0.52));
        float cb2 = vnoise(vec3(uv * 1.05 + vec2(31.0 - uTime * 0.25, 4.2), uTime * 0.52 + 5.0));
        float cPat = pow(1.0 - clamp(abs(ca1 - ca2) * 4.0, 0.0, 1.0), 4.5)
                   + 0.45 * pow(1.0 - clamp(abs(cb1 - cb2) * 4.0, 0.0, 1.0), 4.5);
        vec3 tirDeep = mix(deep, shallow, 0.32) * (light * 0.65);
        vec3 tirCaust = (shallow * 1.35 + lightRadiance() * 0.22) * cPat * 0.42 * (0.35 + 0.65 * max(lightDir().y, 0.0));
        vec3 tirCol = tirDeep + tirCaust;

        // Bright silver-aqua Fresnel rim highlight matching real underwater footage
        float fresRim = pow(1.0 - cosThetaI, 3.2);
        vec3 rimSpec = mix(vec3(0.55, 0.92, 1.0), lightRadiance() * 0.6 + vec3(0.4, 0.8, 0.95), 0.35) * fresRim * 0.28;

        vec3 underCol = mix(tirCol, throughCol, windowMask) + dispGlow + rimSpec;

        // Gentle Beer-Lambert absorption over distance from submerged eye to the water surface
        float k = 5.0 / max(uClarity, 0.5);
        vec3 trans = exp(-distToCam * vec3(0.18, 0.06, 0.035) * k * 0.35);
        vec3 fogCol = mix(deep, shallow, 0.28) * light * 0.85;
        underCol = mix(fogCol, underCol, clamp(trans.g, 0.08, 1.0));

        // Wave crest specular glint seen from below
        float fog = 1.0 - exp(-distToCam * uFogDensity);
        underCol = mix(underCol, skyBase(normalize(vec3(-V.x, 0.03, -V.z))) * uFogTint, fog * 0.85);

        frag = vec4(underCol, 0.96);
        return;
    }

    // Depth of water along the view ray, from the scene depth behind the surface
    vec2 suv = gl_FragCoord.xy / uRes;
    float waterZ = linearDepth(gl_FragCoord.z);
    float sd = texture(uSceneDepth, suv).r;
    float pathLen = sd >= 0.99999 ? 1000.0 : max(linearDepth(sd) - waterZ, 0.0);
    float vDepth = pathLen * abs(V.y);

    // Refraction: bend the view of whatever is under the surface
    vec2 off = N.xz * 0.06 * uRefract * clamp(vDepth * 0.4, 0.0, 1.0) / (1.0 + distToCam * 0.01);
    float sd2 = texture(uSceneDepth, suv + off).r;
    if (linearDepth(sd2) < waterZ) { off = vec2(0.0); sd2 = sd; }
    vec3 sceneCol = texture(uSceneColor, suv + off).rgb;
    float path2 = sd2 >= 0.99999 ? 1000.0 : max(linearDepth(sd2) - waterZ, 0.0);

    // Light is absorbed with depth (red first), and deep water scatters its own color back
    float k = 10.0 / max(uClarity, 0.5);
    if (uSweSpill == 1) k *= 2.8; // make shallow spilled sheets clearly visible turquoise water instead of invisible glass!
    vec3 trans = exp(-path2 * vec3(0.42, 0.11, 0.07) * k);
    float scat = 1.0 - exp(-path2 * 0.10 * k);
    vec3 body = mix(shallow, deep, scat) * light;
    vec3 refracted = sceneCol * trans + body * (1.0 - trans);

    // Reflection: a real mirror image of the scene (objects and clouds), or just the sky
    vec3 R = reflect(-V, N);
    R.y = abs(R.y);
    vec3 refl;
    if (uUseReflect == 1) {
        vec2 ruvR = vec2(suv.x, 1.0 - suv.y) + N.xz * 0.04;
        refl = texture(uReflect, clamp(ruvR, 0.002, 0.998)).rgb;
    } else {
        refl = skyColor(R);
    }

    // Sun-only sparkle road across the wave swells (suppressed at night so the moon has no fake reflection streak)
    vec3 H = normalize(V + lightDir());
    float nh = max(dot(N, H), 0.0);
    float dayGlintMask = smoothstep(-0.02, 0.14, uSunDir.y);
    float glint = (pow(nh, 650.0) * 3.6 + pow(nh, 120.0) * 0.42 + pow(nh, 26.0) * 0.07) * dayGlintMask;
    float reflSpillFade = (uSweSpill == 1) ? smoothstep(0.08, 0.34, vSweDepth) : 1.0;

    vec3 col = mix(refracted, refl, F * reflSpillFade) + lightRadiance() * glint;

    // Swash-style photographic water optics: clear glass bottom, soft patchy foam clouds, zero worm-lines!
    float f1 = vnoise(vec3(uv * 1.15 + vec2(uTime * 0.08, -uTime * 0.05), uTime * 0.22));
    float f2 = vnoise(vec3(uv * 2.9  + vec2(-uTime * 0.12, uTime * 0.10) + 11.7, uTime * 0.35));
    float f3 = vnoise(vec3(uv * 6.8  + vec2(uTime * 0.16, uTime * 0.14) + 27.3, uTime * 0.48));
    // Soft organic patchy foam breakup (matches real sea foam clusters in Swash!)
    float foamPatch = smoothstep(0.46, 0.82, f1 * 0.48 + f2 * 0.34 + f3 * 0.18);

    // Subtle breaking crest foam only on high steep crests
    float crest = smoothstep(0.88, 1.18, vHeight / (uAmp * 1.85 + 1e-3));
    float crestFoam = crest * foamPatch * 0.65 * (1.0 - smoothstep(55.0, 180.0, distToCam));

    // Gentle contact foam right where water meets walls/rocks (suppressed on thin Spill leading edges to prevent white sawtooth spikes!)
    float shoreMask = (uSweSpill == 1) ? smoothstep(0.08, 0.32, vSweDepth) : 1.0;
    float shore = (1.0 - smoothstep(0.0, 0.48, vDepth)) * foamPatch * 0.72 * shoreMask;

    // Wake & splash foam driven directly by live SWE speed + ripple energy
    float rSteep = length(vec2(hL - hR, hD - hU)) * uRippleGain * redge;
    float rEnergy = max(abs(hC) * uRippleGain * redge, rSteep * 1.6);
    float sweFoam = vSweBlend * smoothstep(0.55, 2.6, vSweSpeed);
    float splash = max(max(simFoam * 0.75, sweFoam * 0.65), smoothstep(0.09, 0.42, rEnergy)) * foamPatch * 0.85;

    // Very subtle emerald-teal subsurface tint through wave crests
    vec3 L = lightDir();
    float sss = pow(clamp(dot(V, -L + N * 0.55), 0.0, 1.0), 3.4) * smoothstep(0.05, uAmp * 1.2 + 0.1, vHeight);
    col += vec3(0.08, 0.65, 0.58) * lightRadiance() * sss * 0.22 * max(L.y, 0.0);

    float foam = clamp((crestFoam + shore + splash) * min(uFoam, 1.0), 0.0, 0.88);
    vec3 foamCol = vec3(0.94, 0.95, 0.96) * (skyAmbient(vec3(0.0, 1.0, 0.0)) * 0.90 + lightRadiance() * 0.18 * max(L.y, 0.0));
    col = mix(col, foamCol, foam);

    float fog = 1.0 - exp(-distToCam * uFogDensity * (uFogHeight > 0.0001 ? exp(-uFogHeight * max(vWorldPos.y, -5.0)) : 1.0));
    col = mix(col, skyBase(normalize(vec3(-V.x, 0.03, -V.z))) * uFogTint, fog);

    float alpha = (uSweSpill == 1)
        ? max(smoothstep(0.0, 0.06, vSweDepth), foam) * max(uColor.a, 0.82) * smoothstep(uSweSize * 0.495, uSweSize * 0.36, bDist)
        : max(smoothstep(0.0, 0.35, vDepth), foam) * uColor.a;     // soft edge where the water meets land
    frag = vec4(col, alpha);
}
)";

// ------------------------------------------------- ripple simulation ----
static const char* kRippleFS = R"(
uniform sampler2D uState;      // (height, velocity)
uniform vec2  uTexel;
uniform vec2  uShift;          // uv shift when the simulated window follows the camera
uniform float uDamp;
uniform float uK;
uniform int   uCount;
uniform vec4  uImpulse[16];    // (uv.x, uv.y, radius in uv, strength)
uniform int   uObsCount;
uniform vec4  uObsUV[16];      // (minU, minV, maxU, maxV) solid obstacles in ripple UV space
uniform float uSimTime;
out vec4 frag;

vec4 st(vec2 uv) { return texture(uState, uv + uShift); }
bool inObs(vec2 uv) {
    for (int i = 0; i < 16; ++i) {
        if (i >= uObsCount) break;
        vec4 ob = uObsUV[i];
        if (uv.x >= ob.x && uv.x <= ob.z && uv.y >= ob.y && uv.y <= ob.w) return true;
    }
    return false;
}

void main() {
    vec2 uv = gl_FragCoord.xy * uTexel;
    if (inObs(uv)) { frag = vec4(0.0, 0.0, 0.0, 1.0); return; }
    vec4 s = st(uv);
    float h = s.r, v = s.g, foam = s.b;
    // Neumann free-slip boundary reflection: waves bounce & wrap cleanly around solid obstacles!
    vec2 uvL = uv - vec2(uTexel.x, 0.0), uvR = uv + vec2(uTexel.x, 0.0);
    vec2 uvD = uv - vec2(0.0, uTexel.y), uvU = uv + vec2(0.0, uTexel.y);
    bool obsL = inObs(uvL), obsR = inObs(uvR), obsD = inObs(uvD), obsU = inObs(uvU);
    vec4 sL = obsL ? s : st(uvL);
    vec4 sR = obsR ? s : st(uvR);
    vec4 sD = obsD ? s : st(uvD);
    vec4 sU = obsU ? s : st(uvU);
    float avg = 0.25 * (sL.r + sR.r + sD.r + sU.r);
    // Semi-Lagrangian flow advection: height slope drives a 2D slipstream that pulls persistent foam outward
    vec2 flowVel = vec2(sL.r - sR.r, sD.r - sU.r) * 1.35;
    vec2 advUV = clamp(uv - flowVel * uTexel * 2.2, vec2(0.002), vec2(0.998));
    float advFoam = inObs(advUV) ? s.b : st(advUV).b;
    float foamAvg = 0.25 * (sL.b + sR.b + sD.b + sU.b);
    v += (avg - h) * uK;          // waves spread
    v *= uDamp;                   // and fade
    foam = mix(advFoam, foamAvg, 0.22) * 0.994; // foam drifts along flow slipstream and slowly pops away!
    // Live ambient wave-slap energy & contact foam right along obstacle walls
    if (obsL || obsR || obsD || obsU) {
        float slap = sin(uSimTime * 2.8 + uv.x * 24.0 + uv.y * 19.0) * 0.0028;
        v += slap;
        foam = max(foam, 0.35 + 0.35 * max(sin(uSimTime * 2.2 + uv.x * 16.0 - uv.y * 14.0), 0.0));
    }
    h += v;
    for (int i = 0; i < 16; i++) {
        if (i >= uCount) break;
        vec2 d = uv - uImpulse[i].xy;
        float r = uImpulse[i].z;
        float g = exp(-dot(d, d) / (r * r));
        h -= uImpulse[i].w * g;
        // Inject persistent lacy foam proportional to splash/wake impulse energy!
        foam = min(foam + abs(uImpulse[i].w) * g * 4.5, 1.0);
    }
    vec2 b = abs(uv - 0.5);
    float border = mix(0.85, 1.0, 1.0 - smoothstep(0.40, 0.5, max(b.x, b.y)));
    h *= border;
    foam *= border;
    frag = vec4(clamp(h, -2.0, 2.0), v, clamp(foam, 0.0, 1.0), 0.0);
}
)";

// ------------------------------------------------------------- tonemap ----
static const char* kTonemapFS = R"(
uniform sampler2D uHdr;
uniform sampler2D uBloom;
uniform sampler2D uDepth;
uniform sampler2DShadow uShadowMap;
uniform mat4  uLightVP;
uniform int   uShadowOn;
uniform float uExposure;
uniform float uSaturation;
uniform float uContrast;
uniform float uUnderwater;
uniform float uBloomIntensity;
uniform float uVignette;
uniform float uGrain;
uniform float uCA;
uniform float uTime;
uniform vec3  uWhite;
uniform vec2  uSunUV;
uniform float uSunVis;
uniform float uFlareStrength;
uniform int   uFlareEnhanced;
uniform float uRaysStrength;
uniform vec3  uSunColor;
uniform float uAspect;
uniform float uUseDepth;
uniform float uNear;
uniform float uFar;
uniform mat4  uInvVP;
uniform vec3  uCamPos;
uniform vec3  uLightDir;
uniform float uWaterY;
out vec4 frag;
float hash12(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}
float linearizeDepthPost(float d) {
    float z = d * 2.0 - 1.0;
    return 2.0 * uNear * uFar / (uFar + uNear - z * (uFar - uNear));
}
// Smooth 2D value noise and organic wave-caustic lens pattern for true 3D volumetric sun shafts
float pHash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453123); }
float pNoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(pHash(i), pHash(i + vec2(1.0, 0.0)), f.x),
               mix(pHash(i + vec2(0.0, 1.0)), pHash(i + vec2(1.0, 1.0)), f.x), f.y);
}
// Returns crisp, silky sunlight beam intensity projected through moving water ripples at world XZ
float waterSurfaceCaustic(vec2 xz, float t) {
    // Domain-warp slightly so beams ripple organically instead of looking grid-like
    vec2 q = vec2(
        pNoise(xz * 0.11 + vec2(t * 0.12, -t * 0.09)),
        pNoise(xz * 0.11 + vec2(-t * 0.10 + 17.3, t * 0.13 + 9.1))
    );
    vec2 p = xz * 0.22 + (q - 0.5) * 1.45;
    // Two interfering wave-crest ridges create natural bright sun-curtain shafts with dark gaps
    float a = pNoise(p + vec2(t * 0.22, t * 0.14));
    float b = pNoise(p * 1.18 + vec2(11.4 - t * 0.19, 5.7 + t * 0.21));
    float r1 = 1.0 - abs(a - b) * 2.6;
    float c1 = pow(clamp(r1, 0.0, 1.0), 3.6);

    // Finer secondary shimmer ribbons
    float d = pNoise(p * 2.3 + vec2(-t * 0.28, t * 0.18) + 23.1);
    float e = pNoise(p * 2.4 + vec2(t * 0.24, -t * 0.22) + 41.7);
    float c2 = pow(clamp(1.0 - abs(d - e) * 2.8, 0.0, 1.0), 4.0);

    // Broad cloud/swell modulation so rays group into dramatic clusters
    float macro = smoothstep(0.28, 0.78, pNoise(xz * 0.055 + vec2(t * 0.04, -t * 0.03)));
    return (c1 * 0.85 + c2 * 0.45) * (0.35 + 0.65 * macro);
}
// Henyey-Greenstein scattering phase function (brighter looking toward the sun)
float hgPhase(float cosTheta, float g) {
    float g2 = g * g;
    return (1.0 - g2) / (4.0 * 3.14159265 * pow(max(1.0 + g2 - 2.0 * g * cosTheta, 0.01), 1.5));
}
// Procedural cinematic lens flare in linear HDR space
vec3 computeLensFlare(vec2 uv, vec2 sunUV, float vis, float aspect, vec3 sunCol) {
    if (vis <= 0.001) return vec3(0.0);
    vec2 sunP = (sunUV - 0.5) * vec2(aspect, 1.0);
    vec2 curP = (uv - 0.5) * vec2(aspect, 1.0);
    vec2 d = curP - sunP;
    float r = length(d);

    vec3 flare = vec3(0.0);
    // Soft sun halo glow
    float enh = (uFlareEnhanced == 1) ? 1.55 : 1.0;
    flare += sunCol * ((uFlareEnhanced == 1 ? 0.20 : 0.14) / (r * r * (uFlareEnhanced == 1 ? 9.5 : 14.0) + 0.07));
    // Gentle chromatic rainbow ring around the sun (richer dispersion when Enhanced)
    float ringR = abs(r - 0.22);
    float ring = exp(-ringR * ringR * 120.0);
    flare += vec3(0.95, 0.65, 0.35) * ring * 0.06 * enh;
    float ringG = abs(r - 0.228);
    if (uFlareEnhanced == 1) flare += vec3(0.45, 0.98, 0.62) * exp(-ringG * ringG * 150.0) * 0.065;
    float ringB = abs(r - 0.235);
    flare += vec3(0.35, 0.70, 1.0) * exp(-ringB * ringB * 140.0) * 0.05 * enh;

    // Horizontal anamorphic streak (wider cinematic blue-cyan lens flare when Enhanced)
    float streak = exp(-abs(d.y) * (uFlareEnhanced == 1 ? 38.0 : 52.0)) * exp(-abs(d.x) * (uFlareEnhanced == 1 ? 1.25 : 2.1));
    flare += mix(sunCol, vec3(0.55, 0.82, 1.0), uFlareEnhanced == 1 ? 0.55 : 0.35) * streak * (uFlareEnhanced == 1 ? 0.38 : 0.22);

    // Subtle 6-ray starburst (crisper 12-spike diffraction star when Enhanced)
    float ang = atan(d.y, d.x);
    float star = pow(abs(cos(ang * 3.0)), 24.0) * exp(-r * 6.5);
    if (uFlareEnhanced == 1) star += pow(abs(cos(ang * 6.0 + 0.26)), 42.0) * exp(-r * 8.0) * 0.65;
    flare += sunCol * star * (uFlareEnhanced == 1 ? 0.26 : 0.16);

    // Optical ghosts along the line from the sun through the screen center
    vec2 axis = -sunP;
    const float gPos[6]  = float[6](0.32, 0.62, 0.95, 1.32, 1.62, 1.92);
    const float gRad[6]  = float[6](0.045, 0.08, 0.032, 0.11, 0.065, 0.16);
    const float gGain[6] = float[6](0.08, 0.055, 0.095, 0.045, 0.07, 0.035);
    vec3 gCol[6];
    gCol[0] = vec3(1.0, 0.80, 0.50);
    gCol[1] = vec3(0.45, 0.90, 0.85);
    gCol[2] = vec3(1.0, 0.95, 0.75);
    gCol[3] = vec3(0.55, 0.70, 1.0);
    gCol[4] = vec3(1.0, 0.58, 0.42);
    gCol[5] = vec3(0.68, 0.55, 1.0);
    for (int i = 0; i < 6; ++i) {
        vec2 gp = sunP + axis * gPos[i];
        float gd = length(curP - gp) / gRad[i];
        float disc = smoothstep(1.0, 0.72, gd);
        float rim  = smoothstep(1.0, 0.86, gd) * smoothstep(0.68, 0.86, gd);
        flare += gCol[i] * (disc * 0.55 + rim * 0.95) * gGain[i];
    }

    return flare * vis;
}
void main() {
    vec2 res = vec2(textureSize(uHdr, 0));
    vec2 uv = gl_FragCoord.xy / res;
    vec3 c;
    if (uCA > 0.0) {                                   // chromatic aberration: color fringes toward the edges
        vec2 d = (uv - 0.5) * uCA * 0.012;
        c = vec3(texture(uHdr, uv + d).r, texture(uHdr, uv).g, texture(uHdr, uv - d).b);
    } else {
        c = texelFetch(uHdr, ivec2(gl_FragCoord.xy), 0).rgb;
    }
    vec3 bloomCol = texture(uBloom, uv).rgb;
    if (any(isnan(c)) || any(isinf(c))) c = vec3(0.0);
    if (any(isnan(bloomCol)) || any(isinf(bloomCol))) bloomCol = vec3(0.0);
    c = clamp(c, vec3(0.0), vec3(64.0)) + clamp(bloomCol, vec3(0.0), vec3(64.0)) * uBloomIntensity;

    // ---- Above-water cinematic lens flare (occluded by scene depth)
    if (uFlareStrength > 0.001 && uSunVis > 0.001 && uUnderwater < 0.5) {
        float occ = 1.0;
        if (uUseDepth > 0.5) {
            vec2 texel = 1.0 / res;
            float openCnt = 0.0;
            openCnt += texture(uDepth, clamp(uSunUV, 0.0, 1.0)).r >= 0.9994 ? 1.0 : 0.0;
            openCnt += texture(uDepth, clamp(uSunUV + vec2( texel.x * 6.0, 0.0), 0.0, 1.0)).r >= 0.9994 ? 1.0 : 0.0;
            openCnt += texture(uDepth, clamp(uSunUV + vec2(-texel.x * 6.0, 0.0), 0.0, 1.0)).r >= 0.9994 ? 1.0 : 0.0;
            openCnt += texture(uDepth, clamp(uSunUV + vec2(0.0,  texel.y * 6.0), 0.0, 1.0)).r >= 0.9994 ? 1.0 : 0.0;
            openCnt += texture(uDepth, clamp(uSunUV + vec2(0.0, -texel.y * 6.0), 0.0, 1.0)).r >= 0.9994 ? 1.0 : 0.0;
            occ = openCnt * 0.2;
        }
        c += computeLensFlare(uv, uSunUV, uSunVis * occ * uFlareStrength, uAspect, uSunColor);
    }

    // ---- True 3D volumetric underwater sun rays (world-space ray-marching)
    if (uUnderwater > 0.5 && uRaysStrength > 0.001) {
        // Reconstruct exact 3D world-space ray for this pixel
        vec2 ndc = uv * 2.0 - 1.0;
        vec4 farH = uInvVP * vec4(ndc, 1.0, 1.0);
        vec3 worldFar = farH.xyz / max(farH.w, 1e-5);
        vec3 rd = normalize(worldFar - uCamPos);

        // Exact world-space distance to opaque scene geometry (stops shafts behind objects!)
        float maxDist = 48.0;
        if (uUseDepth > 0.5) {
            float dRaw = texture(uDepth, uv).r;
            if (dRaw < 0.9999) {
                vec4 hitH = uInvVP * vec4(ndc, dRaw * 2.0 - 1.0, 1.0);
                vec3 hitW = hitH.xyz / max(hitH.w, 1e-5);
                maxDist = min(maxDist, length(hitW - uCamPos));
            }
        }
        // Also stop the march where the view ray exits upward through the water surface
        if (rd.y > 0.001 && uWaterY > uCamPos.y) {
            float tSurf = (uWaterY - uCamPos.y) / rd.y;
            maxDist = min(maxDist, max(tSurf, 0.0));
        }

        const int kSteps = 28;
        float tStart = 0.35;
        float marchLen = max(maxDist - tStart, 0.0);
        if (marchLen > 0.05) {
            float dt = marchLen / float(kSteps);
            // Animated per-pixel jitter eliminates banding completely
            float jitter = hash12(gl_FragCoord.xy + fract(uTime * 0.73) * 137.0);
            float t = tStart + dt * jitter;

            vec3 L = normalize(vec3(uLightDir.x, max(uLightDir.y, 0.22), uLightDir.z));
            float cosTheta = dot(rd, L);
            // Bright luminous beams toward the sun, soft delicate beams everywhere else
            float phase = 0.42 + hgPhase(cosTheta, 0.58) * 1.45;
            vec3 sunLight = mix(vec3(0.45, 0.92, 1.0), uSunColor, 0.42);

            vec3 accum = vec3(0.0);
            float stepAtten = dt * 0.068;
            for (int i = 0; i < kSteps; ++i) {
                vec3 P = uCamPos + rd * t;
                float depthBelow = max(uWaterY - P.y, 0.0);
                float sToSurf = depthBelow / L.y;
                // Sample real-time shadow map at P so roofs, bridges, walls, and underwater objects block shafts!
                float sh = 1.0;
                if (uShadowOn == 1) {
                    vec4 lp = uLightVP * vec4(P, 1.0);
                    lp.xyz = (lp.xyz / max(lp.w, 1e-5)) * 0.5 + 0.5;
                    if (lp.x >= 0.0 && lp.x <= 1.0 && lp.y >= 0.0 && lp.y <= 1.0 && lp.z >= 0.0 && lp.z <= 1.0) {
                        sh = texture(uShadowMap, vec3(lp.xy, lp.z - 0.0025));
                    }
                }
                if (sh < 0.005) { t += dt; continue; }

                // Project sample straight up along sun ray onto the rippling water surface
                vec2 surfXZ = P.xz + L.xz * sToSurf;
                float beam = waterSurfaceCaustic(surfXZ, uTime) * sh;

                // Beer-Lambert color absorption from water surface down to P (red fades first!)
                vec3 sunTrans = exp(-sToSurf * vec3(0.22, 0.058, 0.028));
                // View-distance scattering fade so distant beams melt smoothly into water fog
                float viewTrans = exp(-t * 0.048);
                // Fade very gently right in front of the camera lens
                float nearFade = smoothstep(0.35, 2.2, t);

                accum += sunLight * sunTrans * (beam * viewTrans * nearFade * stepAtten);
                t += dt;
            }

            // Subtle shimmering suspended particles only sparkle where real sunlight reaches them
            vec3 moteP = uCamPos + rd * (min(maxDist, 12.0) * 0.55);
            float mote = pow(pNoise(moteP.xy * 1.7 + vec2(uTime * 0.11, -uTime * 0.07) + moteP.z * 0.9), 18.0);
            float sunlitAmt = clamp(dot(accum, vec3(0.333)) * 2.5, 0.0, 1.0);
            accum += sunLight * mote * sunlitAmt * 0.18 * smoothstep(1.0, 6.0, maxDist);

            c += accum * phase * uRaysStrength * 1.35;
        }
    }
    c *= uExposure * uWhite;
    float luma = dot(c, vec3(0.2126, 0.7152, 0.0722));
    c = mix(vec3(luma), c, uSaturation);
    c = max(c, vec3(0.0));
    c = (c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14);   // ACES filmic
    c = pow(clamp(c, 0.0, 1.0), vec3(1.0 / 2.2));
    c = clamp((c - 0.5) * uContrast + 0.5, 0.0, 1.0);
    c *= 1.0 - uVignette * smoothstep(0.35, 1.05, length(uv - 0.5) * 1.5);
    c += (hash12(gl_FragCoord.xy + fract(uTime) * 91.0) - 0.5) * uGrain * 0.2;
    if (uUnderwater > 0.5) {
        float depthVignette = smoothstep(0.0, 0.78, uv.y);
        c = clamp(c * mix(vec3(0.30, 0.68, 0.84), vec3(0.72, 0.94, 1.0), depthVignette) * (0.58 + 0.42 * depthVignette), 0.0, 1.0);
    }
    c += (hash12(gl_FragCoord.xy) - 0.5) / 255.0;                    // dither, hides banding
    frag = vec4(c, 1.0);
}
)";

// ---------------------------------------------------------------- bloom ----
static const char* kBloomDownFS = R"(
uniform sampler2D uSrc;
uniform vec2  uSrcTexel;
uniform vec2  uDstTexel;
uniform float uThreshold;
uniform int   uFirst;
out vec4 frag;
vec3 sanitizeHdr(vec3 c) {
    if (any(isnan(c)) || any(isinf(c))) return vec3(0.0);
    return clamp(c, vec3(0.0), vec3(64.0));
}
vec3 prefilter(vec3 c) {
    c = sanitizeHdr(c);
    float br = max(max(c.r, c.g), c.b);
    float knee = max(br - uThreshold, 0.0);
    float w = knee / max(br, 1e-4);
    // Karis weight prevents 1-pixel specular fireflies from flickering or blowing up
    return (c * w) / (1.0 + br * 0.25);
}
void main() {
    vec2 uv = gl_FragCoord.xy * uDstTexel;
    vec3 a = sanitizeHdr(texture(uSrc, uv + uSrcTexel * vec2(-1.0, -1.0)).rgb);
    vec3 b = sanitizeHdr(texture(uSrc, uv + uSrcTexel * vec2( 1.0, -1.0)).rgb);
    vec3 c = sanitizeHdr(texture(uSrc, uv + uSrcTexel * vec2(-1.0,  1.0)).rgb);
    vec3 d = sanitizeHdr(texture(uSrc, uv + uSrcTexel * vec2( 1.0,  1.0)).rgb);
    if (uFirst == 1) { a = prefilter(a); b = prefilter(b); c = prefilter(c); d = prefilter(d); }
    frag = vec4(sanitizeHdr((a + b + c + d) * 0.25), 1.0);
}
)";
static const char* kBloomUpFS = R"(
uniform sampler2D uSrc;
uniform vec2  uSrcTexel;
uniform vec2  uDstTexel;
out vec4 frag;
void main() {
    vec2 uv = gl_FragCoord.xy * uDstTexel;
    vec3 s = vec3(0.0);
    s += texture(uSrc, uv + uSrcTexel * vec2(-1.0, -1.0)).rgb;
    s += texture(uSrc, uv + uSrcTexel * vec2( 0.0, -1.0)).rgb * 2.0;
    s += texture(uSrc, uv + uSrcTexel * vec2( 1.0, -1.0)).rgb;
    s += texture(uSrc, uv + uSrcTexel * vec2(-1.0,  0.0)).rgb * 2.0;
    s += texture(uSrc, uv).rgb * 4.0;
    s += texture(uSrc, uv + uSrcTexel * vec2( 1.0,  0.0)).rgb * 2.0;
    s += texture(uSrc, uv + uSrcTexel * vec2(-1.0,  1.0)).rgb;
    s += texture(uSrc, uv + uSrcTexel * vec2( 0.0,  1.0)).rgb * 2.0;
    s += texture(uSrc, uv + uSrcTexel * vec2( 1.0,  1.0)).rgb;
    vec3 upCol = s / 16.0; if (any(isnan(upCol)) || any(isinf(upCol))) upCol = vec3(0.0); frag = vec4(clamp(upCol, vec3(0.0), vec3(64.0)), 1.0);
}
)";

// ---------------------------------------------------------------- lines ----
static const char* kLineVS = R"(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aColor;
uniform mat4 uModel;
uniform mat4 uViewProj;
out vec3 vColor;
void main() {
    vColor = aColor;
    gl_Position = uViewProj * uModel * vec4(aPos, 1.0);
}
)";
static const char* kLineFS = R"(
in vec3 vColor;
out vec4 frag;
void main() { frag = vec4(vColor, 1.0); }
)";

// ------------------------------------------------ 3D water splash spray ----
static const char* kSplashVS = R"(
layout(location = 0) in vec2 aCorner;   // -0.5..0.5 quad
layout(location = 1) in vec3 aPos;
layout(location = 2) in vec3 aVel;
layout(location = 3) in vec4 aMeta;     // x = alpha, y = size, z = kind (0=droplet,1=mist), w = ageRatio
uniform mat4 uViewProj;
uniform vec3 uCamRight;
uniform vec3 uCamUp;
out vec2 vUV;
out vec4 vMeta;
void main() {
    vUV = aCorner * 2.0;
    vMeta = aMeta;
    float sz = aMeta.y;
    vec3 right = uCamRight * sz;
    vec3 up = uCamUp * sz;
    if (aMeta.z < 0.5) {
        // Stretch crisp water droplets slightly along their flight velocity
        float spd = length(aVel);
        if (spd > 1.0) {
            vec3 dir = aVel / spd;
            up = normalize(mix(uCamUp, dir, 0.68)) * sz * (1.0 + clamp(spd * 0.14, 0.0, 1.8));
            right = uCamRight * sz * 0.62;
        }
    }
    vec3 wp = aPos + right * aCorner.x + up * aCorner.y;
    gl_Position = uViewProj * vec4(wp, 1.0);
}
)";
static const char* kSplashFS = R"(
in vec2 vUV;
in vec4 vMeta;
uniform vec3 uSunColor;
uniform vec3 uAmbColor;
out vec4 frag;
void main() {
    float d = length(vUV);
    if (d > 1.0) discard;
    float isMist = vMeta.z;
    float shape = isMist > 0.5
        ? pow(1.0 - d, 1.85) * 0.62
        : smoothstep(1.0, 0.25, d) * 0.90;
    // Soft sun-catching rim on droplets & bright white froth on mist puffs
    float sheen = smoothstep(0.65, 0.0, length(vUV - vec2(-0.22, 0.26)));
    vec3 col = mix(vec3(0.76, 0.90, 0.96), vec3(1.0, 0.99, 0.97), isMist * 0.6 + sheen * 0.4);
    col *= (uAmbColor * 0.78 + uSunColor * 0.62);
    float alpha = shape * vMeta.x;
    if (alpha < 0.01) discard;
    frag = vec4(col, alpha);
}
)";

// ---------------------------------------------------------------------------
// Swash Stelling & Duinmeijer (2003) Staggered-Grid Shallow-Water Solver
// Ported directly from swash-main/src/sim/water.wgsl to OpenGL 3.3 GLSL!
// state (RGBA32F): r = depth h, g = +x face vel u, b = +z face vel v, a = bed
// ---------------------------------------------------------------------------
static const char* kSweCommon = R"(
const float SWE_DRY = 0.0004;
const float SWE_WAVE_COURANT = 0.66;
const float SWE_FLOW_COURANT_THIN = 0.45;
const float SWE_FLOW_COURANT_DEEP = 0.30;

float sweDeepShare(float h) { return smoothstep(0.6, 1.5, h); }

vec4 sweLoad(sampler2D t, ivec2 i, ivec2 dim) {
    return texelFetch(t, clamp(i, ivec2(0), dim - ivec2(1)), 0);
}

// Upwinded depth that can actually pass a face between cell a and cell b.
float sweFaceDepth(vec4 a, vec4 b, float vel) {
    float bed = max(a.a, b.a);
    float za = a.r + a.a;
    float zb = b.r + b.a;
    float up = vel > 0.0 ? za : (vel < 0.0 ? zb : max(za, zb));
    return max(up - bed, 0.0);
}

// Gravity on the face capped by WAVE_COURANT so deep floods never blow up.
float sweFaceGravity(vec4 a, vec4 b, float k, float g) {
    float h = max(max(a.r + a.a, b.r + b.a) - max(a.a, b.a), 1e-4);
    return min(g, SWE_WAVE_COURANT * SWE_WAVE_COURANT / (k * k * h));
}
)";

static const char* kSwePrepareFS = R"(
uniform sampler2D uState;
uniform float uDt;
uniform float uFrameDt;
uniform float uDx;
uniform float uSeaLevel;
uniform float uFloorY;
uniform float uTime;
uniform int   uReset;
uniform int   uSpillMode;
uniform vec4  uSpillBounds;    // (minX, minZ, maxX, maxZ) initial water footprint when spilling
uniform float uSpillDepth;     // initial water depth inside uSpillBounds
uniform int   uObsCount;
uniform vec4  uObsPos[16];     // xyz = center, w = topY (for boxes/pillars)
uniform vec4  uObsHalf[16];    // xyz = halfExtents, w = 1 if sphere else 0
uniform int   uImpCount;
uniform vec4  uImp[16];        // xy = world xz, z = radius, w = lift (negative digs crater)
uniform vec4  uImpVel[16];     // xy = push vel xz, z = radial push, w = unused
out vec4 frag;

void main() {
    ivec2 dim = textureSize(uState, 0);
    ivec2 i = ivec2(gl_FragCoord.xy);
    vec2 p = (vec2(i) + 0.5 - 0.5 * vec2(dim)) * uDx;

    // Effective bed height from all solid scene objects (platforms, walls, pillars, spheres)
    float bed = uFloorY;
    for (int k = 0; k < 16; ++k) {
        if (k >= uObsCount) break;
        vec3 c = uObsPos[k].xyz;
        vec3 he = uObsHalf[k].xyz;
        if (uObsHalf[k].w > 0.5) {
            float r = max(he.x, max(he.y, he.z));
            float d2 = dot(p - c.xz, p - c.xz);
            if (d2 < r * r) {
                float top = c.y + sqrt(max(r * r - d2, 0.0));
                bed = max(bed, top);
            }
        } else {
            if (abs(p.x - c.x) <= he.x && abs(p.y - c.z) <= he.z) {
                bed = max(bed, uObsPos[k].w);
            }
        }
    }

    vec4 s;
    if (uReset == 1) {
        if (uSpillMode == 1) {
            bool inBox = (p.x >= uSpillBounds.x && p.x <= uSpillBounds.z &&
                          p.y >= uSpillBounds.y && p.y <= uSpillBounds.w);
            float h0 = inBox ? min(uSpillDepth, 6.0) : 0.0;
            s = vec4(h0, 0.0, 0.0, bed);
        } else {
            s = vec4(max(uSeaLevel - bed, 0.0), 0.0, 0.0, bed);
        }
    } else {
        s = sweLoad(uState, i, dim);
        float rate = 6.0 * max(uFrameDt, 0.001);
        float newBed = clamp(bed, s.a - 20.0 * rate, s.a + rate);
            // Preserve water mass when an object enters, and keep craters bounded so deep pools never punch holes
            float bedRise = max(newBed - s.a, 0.0);
            s.r = max(s.r - bedRise * 0.35, 0.0);
            s.a = newBed;
        }

        // Apply live impulses (splashes, wakes, moving objects)
        for (int k = 0; k < 16; ++k) {
            if (k >= uImpCount) break;
            vec2 d = p - uImp[k].xy;
            float rad = max(uImp[k].z, 0.05);
            float r2 = dot(d, d) / (rad * rad);
            if (r2 < 6.0 && s.r > 0.02) {
                float w = exp(-r2);
                float nextH = s.r + uImp[k].w * w * min(1.0, s.r / 0.25);
                s.r = max(nextH, s.r * 0.55); // never drain a cell completely dry from a single splash!
                vec2 push = (uImpVel[k].xy + normalize(d + vec2(1e-5)) * uImpVel[k].z * sqrt(r2)) * w;
                s.g += push.x;
                s.b += push.y;
            }
        }

    // Guard against NaN/Inf
    if (isnan(s.r) || isinf(s.r) || isnan(s.g) || isinf(s.g) || isnan(s.b) || isinf(s.b)) {
        s = vec4(max(uSeaLevel - s.a, 0.0), 0.0, 0.0, s.a);
    }
    frag = s;
}
)";

static const char* kSweMomentumFS = R"(
uniform sampler2D uState;
uniform float uDt;
uniform float uDx;
uniform float uG;
uniform float uManning;
uniform float uCalm;
uniform int   uSpillMode;
out vec4 frag;

void main() {
    ivec2 dim = textureSize(uState, 0);
    ivec2 i = ivec2(gl_FragCoord.xy);
    vec4 C = sweLoad(uState, i, dim);
    vec4 E = sweLoad(uState, i + ivec2(1, 0), dim);
    vec4 W = sweLoad(uState, i + ivec2(-1, 0), dim);
    vec4 S = sweLoad(uState, i + ivec2(0, 1), dim);
    vec4 N = sweLoad(uState, i + ivec2(0, -1), dim);

    if (C.r + E.r + S.r < SWE_DRY) {
        frag = vec4(C.r, 0.0, 0.0, C.a);
        return;
    }

    vec4 EE = sweLoad(uState, i + ivec2(2, 0), dim);
    vec4 SS = sweLoad(uState, i + ivec2(0, 2), dim);
    vec4 SE = sweLoad(uState, i + ivec2(1, 1), dim);
    vec4 NE = sweLoad(uState, i + ivec2(1, -1), dim);
    vec4 SW = sweLoad(uState, i + ivec2(-1, 1), dim);

    float k = uDt / uDx;
    float headC = C.r + C.a;

    float qxW = sweFaceDepth(W, C, W.g) * W.g;
    float hE  = sweFaceDepth(C, E, C.g);
    float qxC = hE * C.g;
    float qxE = sweFaceDepth(E, EE, E.g) * E.g;
    float qzN = sweFaceDepth(N, C, N.b) * N.b;
    float hS  = sweFaceDepth(C, S, C.b);
    float qzC = hS * C.b;
    float qzS = sweFaceDepth(S, SS, S.b) * S.b;
    float qzE = sweFaceDepth(E, SE, E.b) * E.b;
    float qzNE = sweFaceDepth(NE, E, NE.b) * NE.b;
    float qxS = sweFaceDepth(S, SE, S.g) * S.g;
    float qxSW = sweFaceDepth(SW, S, SW.g) * SW.g;

    float calm = min(uCalm, 0.07 * uDx * uDx / max(uDt, 1e-5)) * uDt / (uDx * uDx);
    float outC = qxC - qxW + qzC - qzN;
    float outE = qxE - qxC + qzE - qzNE;
    float outS = qxS - qxSW + qzS - qzC;

    float u = 0.0;
    if (hE > SWE_DRY) {
        float hm = max(0.5 * (C.r + E.r), 0.5 * hE);
        float a = 0.5 * (qxW + qxC);
        float b = 0.5 * (qxC + qxE);
        float c = 0.5 * (qzN + qzNE);
        float d = 0.5 * (qzC + qzE);
        float adv = max(a, 0.0) * (C.g - W.g) + min(b, 0.0) * (E.g - C.g)
                  + max(c, 0.0) * (C.g - N.g) + min(d, 0.0) * (S.g - C.g);
        float headE = E.r + E.a;
        u = C.g - k * adv / max(hm, 0.004) - sweFaceGravity(C, E, k, uG) * k * (headE - headC)
          + calm * smoothstep(0.015, 0.12, min(C.r, E.r)) * (outE - outC) / max(hm, 0.004);
        float vm = 0.25 * (C.b + E.b + N.b + NE.b);
        float speed = sqrt(u * u + vm * vm);
        float hf = max(hm, 0.002);
        u /= 1.0 + uDt * (uG * uManning * uManning * speed / pow(hf, 4.0 / 3.0) + 3.0e-6 / (hf * hf));
        float cap = min(mix(SWE_FLOW_COURANT_THIN, SWE_FLOW_COURANT_DEEP, sweDeepShare(hf)) / k, 3.2 * sqrt(uG * (hf + 0.02)));
        u = clamp(u, -cap, cap);
    }

    float v = 0.0;
    if (hS > SWE_DRY) {
        float hm = max(0.5 * (C.r + S.r), 0.5 * hS);
        float a = 0.5 * (qzN + qzC);
        float b = 0.5 * (qzC + qzS);
        float c = 0.5 * (qxW + qxSW);
        float d = 0.5 * (qxC + qxS);
        float adv = max(a, 0.0) * (C.b - N.b) + min(b, 0.0) * (S.b - C.b)
                  + max(c, 0.0) * (C.b - W.b) + min(d, 0.0) * (E.b - C.b);
        float headS = S.r + S.a;
        v = C.b - k * adv / max(hm, 0.004) - sweFaceGravity(C, S, k, uG) * k * (headS - headC)
          + calm * smoothstep(0.015, 0.12, min(C.r, S.r)) * (outS - outC) / max(hm, 0.004);
        float um = 0.25 * (C.g + S.g + W.g + SW.g);
        float speed = sqrt(v * v + um * um);
        float hf = max(hm, 0.002);
        v /= 1.0 + uDt * (uG * uManning * uManning * speed / pow(hf, 4.0 / 3.0) + 3.0e-6 / (hf * hf));
        float cap = min(mix(SWE_FLOW_COURANT_THIN, SWE_FLOW_COURANT_DEEP, sweDeepShare(hf)) / k, 3.2 * sqrt(uG * (hf + 0.02)));
        v = clamp(v, -cap, cap);
    }

    if (uSpillMode == 0) {
        if (i.x >= dim.x - 1) u = 0.0;
        if (i.y >= dim.y - 1) v = 0.0;
    }
    frag = vec4(C.r, u, v, C.a);
}
)";

static const char* kSweContinuityFS = R"(
uniform sampler2D uState;
uniform float uDt;
uniform float uDx;
uniform float uSeaLevel;
uniform float uRim;
uniform float uTime;
uniform float uWaveAmp;
uniform int   uSpillMode;
out vec4 frag;

void main() {
    ivec2 dim = textureSize(uState, 0);
    ivec2 i = ivec2(gl_FragCoord.xy);
    vec4 C = sweLoad(uState, i, dim);
    vec4 E = sweLoad(uState, i + ivec2(1, 0), dim);
    vec4 S = sweLoad(uState, i + ivec2(0, 1), dim);
    vec4 W = sweLoad(uState, i + ivec2(-1, 0), dim);
    vec4 N = sweLoad(uState, i + ivec2(0, -1), dim);
    if (uSpillMode == 0) {
        if (i.x == 0) W.g = 0.0;
        if (i.y == 0) N.b = 0.0;
    }

    float outFlux = sweFaceDepth(C, E, C.g) * C.g - sweFaceDepth(W, C, W.g) * W.g
                  + sweFaceDepth(C, S, C.b) * C.b - sweFaceDepth(N, C, N.b) * N.b;
    vec4 s = C;
    s.r = max(C.r - (uDt / uDx) * outFlux, 0.0);
    // Suppress 1-cell numerical spikes right along the thin wet/dry front
    float avgH = 0.25 * (E.r + W.r + S.r + N.r);
    if (s.r > avgH * 1.18 + 0.08) {
        s.r = mix(s.r, avgH, 0.65);
        s.g *= 0.7;
        s.b *= 0.7;
    }

    // Relaxation rim: feeds incoming rolling ocean swells cleanly into the SWE solver & absorbs outgoing waves.
    // Disabled in Spill mode so water actually drains out over open edges instead of endlessly refilling!
    if (uSpillMode == 0) {
        vec2 p = (vec2(i) + 0.5 - 0.5 * vec2(dim)) * uDx;
        float e = 0.5 * uDx * float(dim.x) - max(abs(p.x), abs(p.y));
        if (e < uRim) {
            float q = 1.0 - e / max(uRim, 0.1);
            float f = (1.0 - exp(-uDt * 12.0 * q * q)) * smoothstep(0.05, 0.5, uSeaLevel - C.a);
            float sw = (sin(p.x * 0.24 - uTime * 1.45) * 0.55 + sin((p.x * 0.16 + p.y * 0.21) - uTime * 1.95) * 0.45) * uWaveAmp * 0.45;
            float vx = cos(p.x * 0.24 - uTime * 1.45) * uWaveAmp * 0.35;
            s.r = mix(s.r, max(uSeaLevel + sw - s.a, 0.0), f);
            s.g = mix(s.g, vx, f);
            s.b = mix(s.b, 0.0, f);
        }
    } else {
        // Open outflow boundary: no invisible glass box — water flows right off the edge and drains!
        vec2 p = (vec2(i) + 0.5 - 0.5 * vec2(dim)) * uDx;
        float e = 0.5 * uDx * float(dim.x) - max(abs(p.x), abs(p.y));
        if (e < 2.2) {
            float drain = smoothstep(2.2, 0.0, e);
            s.r *= mix(1.0, 0.88, drain);
            s.g *= mix(1.0, 0.96, drain);
            s.b *= mix(1.0, 0.96, drain);
        }
    }
    frag = s;
}
)";

} // namespace engine::shaders
