#type vertex
#version 450 core

out vec2 vNdc;

void main() {
    // Fullscreen triangle senza VBO
    vec2 pos = vec2((gl_VertexID == 1) ? 3.0 : -1.0,
                    (gl_VertexID == 2) ? 3.0 : -1.0);
    vNdc = pos;
    gl_Position = vec4(pos, 0.0, 1.0);
}

#type fragment
#version 450 core

in vec2 vNdc;
out vec4 FragColor;

uniform sampler2D uDepthTex;
uniform mat4 uInvRotViewProj; // Inversa di (Proj * mat4(mat3(View))) -> solo rotazione, zero traslazione

uniform int   uEnableStars;
uniform float uStarDensityMult;
uniform int   uEnableGalaxies;
uniform float uBlendFactor;   // 0.0 = Galaxy A, 1.0 = Galaxy B

struct GalaxyUniforms {
    int   seed;
    float starDensity;
    vec3  starColorCool;
    vec3  starColorWarm;
    float starBrightness;
    vec3  bandColor;
    float bandWidth;
    vec3  bandNormal;
    float bandIntensity;
    int   visibleGalaxyCount;
    float galaxySizeScale;
    vec3  galaxyCoreColor;
    vec3  galaxyArmColor;
    vec3  nebulaTint;
    float nebulaIntensity;
};

uniform GalaxyUniforms uGalA;
uniform GalaxyUniforms uGalB;

const float PI = 3.14159265359;

// Hash deterministico 3D -> vec3 [0,1)
vec3 Hash33(vec3 p, uint seed) {
    uvec3 q = uvec3(ivec3(floor(p))) * uvec3(1597334673u, 3812015801u, 2798796415u);
    q ^= (q.yzx >> 13u) ^ (seed * 2654435761u);
    q *= uvec3(1597334673u, 3812015801u, 2798796415u);
    return vec3(q) * (1.0 / 4294967296.0);
}

float Hash31(vec3 p, uint seed) {
    return Hash33(p, seed).x;
}

float ValueNoise3D(vec3 p, uint seed) {
    vec3 i = floor(p);
    vec3 f = fract(p);
    vec3 u = f * f * (3.0 - 2.0 * f);

    float n000 = Hash31(i + vec3(0.0, 0.0, 0.0), seed);
    float n100 = Hash31(i + vec3(1.0, 0.0, 0.0), seed);
    float n010 = Hash31(i + vec3(0.0, 1.0, 0.0), seed);
    float n110 = Hash31(i + vec3(1.0, 1.0, 0.0), seed);
    float n001 = Hash31(i + vec3(0.0, 0.0, 1.0), seed);
    float n101 = Hash31(i + vec3(1.0, 0.0, 1.0), seed);
    float n011 = Hash31(i + vec3(0.0, 1.0, 1.0), seed);
    float n111 = Hash31(i + vec3(1.0, 1.0, 1.0), seed);

    float nx00 = mix(n000, n100, u.x);
    float nx10 = mix(n010, n110, u.x);
    float nx01 = mix(n001, n101, u.x);
    float nx11 = mix(n011, n111, u.x);

    float nxy0 = mix(nx00, nx10, u.y);
    float nxy1 = mix(nx01, nx11, u.y);
    return mix(nxy0, nxy1, u.z);
}

float Fbm3D(vec3 p, uint seed, int octaves) {
    float sum = 0.0;
    float amp = 0.5;
    float freq = 1.0;
    for (int i = 0; i < octaves; ++i) {
        sum += amp * ValueNoise3D(p * freq, seed + uint(i) * 1013u);
        freq *= 2.07;
        amp *= 0.5;
    }
    return sum;
}

// Singolo layer di stelle su griglia cubica 3D proiettata sulla sfera unitaria
vec3 EvalStarLayer(vec3 dir, float scale, float threshold, float sizeScale, GalaxyUniforms gal) {
    vec3 p = dir * scale;
    vec3 cell = floor(p);
    vec3 f = fract(p);
    uint gSeed = uint(gal.seed);

    vec3 acc = vec3(0.0);
    for (int dz = -1; dz <= 1; ++dz) {
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                vec3 offset = vec3(float(dx), float(dy), float(dz));
                vec3 cId = cell + offset;
                vec3 rnd = Hash33(cId, gSeed);
                if (rnd.x > threshold) continue;

                vec3 starPos = offset + 0.15 + 0.70 * rnd;
                float d = length(f - starPos);

                float mag = fract(rnd.y * 17.31);
                float radius = (0.042 + 0.052 * mag * mag) * sizeScale;
                if (d < radius) {
                    float core = 1.0 - (d / radius);
                    float intensity = pow(core, 2.8) * (0.35 + 1.95 * mag * mag);
                    vec3 col = mix(gal.starColorWarm, gal.starColorCool, rnd.z);
                    acc += col * intensity;
                }
            }
        }
    }
    return acc;
}

// Galassie distanti procedurali (ellittiche / spirali a 2 bracci, compatte e definite)
vec3 EvalDistantGalaxies(vec3 dir, GalaxyUniforms gal) {
    if (uEnableGalaxies == 0 || gal.visibleGalaxyCount <= 0) return vec3(0.0);

    vec3 total = vec3(0.0);
    int count = min(gal.visibleGalaxyCount, 16);
    uint gSeed = uint(gal.seed);

    for (int i = 0; i < count; ++i) {
        vec3 seedVec = vec3(float(i) * 13.7, float(i) * 29.3, float(i) * 7.1);
        vec3 r1 = Hash33(seedVec, gSeed + 9187u);
        vec3 r2 = Hash33(seedVec + 41.0, gSeed + 3571u);

        float z = r1.x * 2.0 - 1.0;
        float phi = r1.y * 2.0 * PI;
        float rXy = sqrt(max(1.0 - z * z, 0.0));
        vec3 gDir = normalize(vec3(rXy * cos(phi), z, rXy * sin(phi)));

        float cosAng = dot(dir, gDir);
        float maxAng = (0.016 + 0.024 * r1.z) * gal.galaxySizeScale;
        if (cosAng < cos(maxAng * 1.6)) continue;

        vec3 upRef = (abs(gDir.y) < 0.9) ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
        vec3 t1 = normalize(cross(upRef, gDir));
        vec3 t2 = cross(gDir, t1);

        vec3 delta = dir - gDir * cosAng;
        vec2 uv = vec2(dot(delta, t1), dot(delta, t2)) / max(maxAng, 1e-4);

        float rot = r2.x * PI;
        float cr = cos(rot), sr = sin(rot);
        uv = mat2(cr, -sr, sr, cr) * uv;
        float tilt = 0.25 + 0.65 * r2.y;
        uv.y /= tilt;

        float dist = length(uv);
        if (dist > 1.3) continue;

        float angle = atan(uv.y, uv.x);
        bool isSpiral = (r2.z > 0.25);

        float core = exp(-dist * dist * 24.0);
        float disk = exp(-dist * 5.2);
        float pattern = 1.0;

        if (isSpiral) {
            float armPhase = 2.0 * angle + dist * 7.5 * (r1.x > 0.5 ? 1.0 : -1.0);
            float arms = 0.5 + 0.5 * cos(armPhase);
            pattern = mix(0.20, 1.35, pow(arms, 2.2)) * smoothstep(0.06, 0.35, dist);
        }

        vec3 gCol = mix(gal.galaxyArmColor * pattern, gal.galaxyCoreColor, clamp(core * 1.5, 0.0, 1.0));
        float brightness = (core * 1.8 + disk * 0.55 * pattern) * smoothstep(1.3, 0.2, dist);
        total += gCol * brightness * 0.95;
    }

    return total;
}

vec3 RenderSingleGalaxy(vec3 dir, GalaxyUniforms gal) {
    vec3 sky = vec3(0.0);
    uint gSeed = uint(gal.seed);

    // 1. Poche sacche isolate di nebulosa (non copre l'intero cielo)
    float nebNoise = Fbm3D(dir * 2.8 + vec3(float(gSeed & 255u) * 0.1), gSeed + 311u, 3);
    float nebMask = smoothstep(0.60, 0.94, nebNoise);
    sky += gal.nebulaTint * nebMask * (gal.nebulaIntensity * 0.35);

    // 2. Fascia Galattica (Via Lattea) piu' sottile, contrastata e non fumosa
    vec3 bNorm = normalize(gal.bandNormal);
    float lat = abs(dot(dir, bNorm));
    float bandWidth = max(gal.bandWidth * 0.55, 0.04);
    float bandProfile = exp(-(lat * lat) / (2.0 * bandWidth * bandWidth));

    if (bandProfile > 0.004 && gal.bandIntensity > 0.0) {
        float cloud = Fbm3D(dir * 6.5, gSeed + 701u, 4);
        float dustLane = Fbm3D(dir * 14.0 + 3.7, gSeed + 1301u, 3);
        float dustCut = 1.0 - 0.72 * smoothstep(0.42, 0.75, dustLane) * exp(-(lat * lat) / (0.22 * bandWidth * bandWidth));
        float bandVal = bandProfile * smoothstep(0.42, 0.90, cloud) * dustCut;
        sky += gal.bandColor * bandVal * (gal.bandIntensity * 0.65);
    }

    // 3. Galassie distanti sparse
    sky += EvalDistantGalaxies(dir, gal);

    // 4. Campo stellare multi-scala (concentrato leggermente verso il piano galattico)
    if (uEnableStars != 0) {
        float density = clamp(gal.starDensity * uStarDensityMult, 0.05, 3.0);
        float bandBoost = 1.0 + 1.15 * bandProfile;

        float threshFar  = clamp(0.105 * density * bandBoost, 0.005, 0.45);
        float threshMid  = clamp(0.042 * density * bandBoost, 0.002, 0.25);
        float threshNear = clamp(0.013 * density, 0.001, 0.10);

        vec3 stars = vec3(0.0);
        stars += EvalStarLayer(dir, 58.0, threshFar,  0.80, gal) * 0.45;
        stars += EvalStarLayer(dir, 26.0, threshMid,  0.95, gal) * 0.85;
        stars += EvalStarLayer(dir, 11.0, threshNear, 1.20, gal) * 1.45;

        sky += stars * gal.starBrightness;
    }

    return sky;
}

void main() {
    // Disegna SOLO sui pixel di sfondo vuoto (Reverse-Z infinito: depth == 0.0 -> nessuna geometria)
    float hwDepth = texelFetch(uDepthTex, ivec2(gl_FragCoord.xy), 0).r;
    if (hwDepth > 0.0) discard;

    // Ricostruzione direzione raggio camera-rotation-only (zero traslazione -> precisione illimitata)
    vec4 farH = uInvRotViewProj * vec4(vNdc, 0.0, 1.0);
    vec3 rayDir = normalize(farH.xyz / max(abs(farH.w), 1e-6));

    vec3 colA = RenderSingleGalaxy(rayDir, uGalA);
    if (uBlendFactor <= 0.001) {
        FragColor = vec4(colA, 1.0);
    } else if (uBlendFactor >= 0.999) {
        FragColor = vec4(RenderSingleGalaxy(rayDir, uGalB), 1.0);
    } else {
        vec3 colB = RenderSingleGalaxy(rayDir, uGalB);
        FragColor = vec4(mix(colA, colB, uBlendFactor), 1.0);
    }
}
