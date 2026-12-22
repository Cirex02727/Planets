#type vertex
#version 450 core

layout(location = 0) in vec3 aUnitPos;

uniform mat4 uViewProj;
uniform vec3 uPlanetRelCenter;
uniform float uAtmoRadius;

out vec3 vRayDir;
out vec4 vClipPos;

void main() {
    // Guscio leggermente piu' grande (icosfera inscritta): nessun taglio ai bordi dell'atmosfera
    vec3 worldRelPos = uPlanetRelCenter + aUnitPos * (uAtmoRadius * 1.02);
    vRayDir = worldRelPos;
    vClipPos = uViewProj * vec4(worldRelPos, 1.0);
    gl_Position = vClipPos;
}

#type fragment
#version 450 core

in vec3 vRayDir;
in vec4 vClipPos;

// Dual-source blending: dst = src0 + dst * src1  (in-scattering + trasmittanza per canale)
layout(location = 0, index = 0) out vec4 FragColor;
layout(location = 0, index = 1) out vec4 Transmittance;

uniform sampler2D uDepthTex;
uniform float uNearClip;

uniform vec3  uPlanetRelCenter;
uniform float uPlanetRadius;
uniform float uAtmoRadius;
uniform vec3  uSunDir;
uniform vec3  uRayleighColor;
uniform vec3  uSunsetColor;

// ---------------------------------------------------------------------------
// Modello fisico single-scattering (Rayleigh + Mie), scale height relative allo spessore
// NOTA: le stesse costanti sono usate in planet_indirect.glsl / prop_instanced.glsl
// ---------------------------------------------------------------------------
const float kHrFrac     = 0.12;   // scale height Rayleigh = 12% dello spessore
const float kHmRatio    = 0.20;   // scale height Mie = 20% di quella Rayleigh
const float kSunE       = 3.0;    // irradianza solare (coerente con 0.95 * pi del Lambert)
const float kSkyBoost   = 1.6;    // compensazione grossolana del multiple scattering
const float kMieG       = 0.76;
const int   kSteps      = 16;
const int   kLightSteps = 4;
const float PI          = 3.14159265;

vec3 BetaR() {
    vec3 phys = vec3(0.36, 0.84, 1.80);
    vec3 tint = uRayleighColor / max(dot(uRayleighColor, vec3(1.0 / 3.0)), 1e-3);
    return 0.35 * mix(phys, tint, 0.5);
}
vec3 MieTint() {
    return mix(vec3(1.0), uSunsetColor / max(max(uSunsetColor.r, max(uSunsetColor.g, uSunsetColor.b)), 1e-3), 0.35);
}
const float kBetaM = 0.06;

float IGN(vec2 p) {
    return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
}

// Intersezione raggio/sfera numericamente stabile (centro relativo alla camera, origine = camera)
vec2 RaySphereIntersect(vec3 center, float radius, vec3 dir) {
    float b = dot(-center, dir);
    vec3 closest = -center - dir * b;
    float dist = length(closest);
    if (dist >= radius) return vec2(-1.0);
    float halfChord = sqrt(max((radius - dist) * (radius + dist), 0.0));
    return vec2(-b - halfChord, -b + halfChord);
}

// Colonna di densita' normalizzata (Rayleigh, Mie) da p (relativo al centro pianeta) verso lo spazio lungo d
vec2 LightColumn(vec3 p, vec3 d, float Hr, float Hm) {
    float b = dot(p, d);
    float dist = length(p - d * b);
    float halfChord = sqrt(max((uAtmoRadius - dist) * (uAtmoRadius + dist), 0.0));
    float tExit = max(-b + halfChord, 0.0);

    vec2 col = vec2(0.0);
    for (int i = 0; i < kLightSteps; ++i) {
        float u  = (float(i) + 0.5) / float(kLightSteps);
        float t  = tExit * u * u;                       // campionamento denso vicino al punto
        float ds = tExit * (2.0 * u / float(kLightSteps));
        float h  = max(length(p + d * t) - uPlanetRadius, 0.0);
        col += vec2(exp(-h / Hr) / Hr, exp(-h / Hm) / Hm) * ds;
    }
    return col;
}

void main() {
    vec3 rayDir = normalize(vRayDir);

    vec2 atmoHit = RaySphereIntersect(uPlanetRelCenter, uAtmoRadius, rayDir);
    if (atmoHit.y <= 0.0) discard;

    float tStart = max(0.0, atmoHit.x);
    float tEnd   = atmoHit.y;
    bool  hitSolid = false;

    // Occlusione col depth buffer Reverse-Z infinito (depth = near / viewZ). 0 = nessuna geometria.
    float hwDepth = texelFetch(uDepthTex, ivec2(gl_FragCoord.xy), 0).r;
    if (hwDepth > 0.0) {
        float viewZ = uNearClip / hwDepth;
        float terrainDist = viewZ * length(vRayDir) / max(0.001, vClipPos.w);
        tEnd = min(tEnd, terrainDist);
        hitSolid = true;
    } else {
        vec2 planetHit = RaySphereIntersect(uPlanetRelCenter, uPlanetRadius * 0.998, rayDir);
        if (planetHit.x > 0.0) {
            tEnd = min(tEnd, planetHit.x);
            hitSolid = true;
        }
    }

    float rayLen = tEnd - tStart;
    if (rayLen <= 1500.0) discard;   // effetto trascurabile (< 0.2% di una scale height)

    float thick = max(uAtmoRadius - uPlanetRadius, 1.0);
    float Hr = thick * kHrFrac;
    float Hm = Hr * kHmRatio;

    vec3 betaR = BetaR();
    vec3 betaM = vec3(kBetaM) * MieTint();
    vec3 betaMExt = betaM / 0.9;

    vec3 sunDir = normalize(uSunDir);
    float mu = dot(rayDir, sunDir);
    float phaseR = 3.0 / (16.0 * PI) * (1.0 + mu * mu);
    float g2 = kMieG * kMieG;
    float phaseM = 3.0 / (8.0 * PI) * ((1.0 - g2) * (1.0 + mu * mu)) /
                   ((2.0 + g2) * pow(max(1.0 + g2 - 2.0 * kMieG * mu, 1e-4), 1.5));

    float ds = rayLen / float(kSteps);
    float jitter = IGN(gl_FragCoord.xy);

    vec3 inscatter = vec3(0.0);
    vec3 viewTau = vec3(0.0);
    float penumbra = 0.25 * thick;

    for (int i = 0; i < kSteps; ++i) {
        float t = tStart + (float(i) + jitter) * ds;
        vec3 p = rayDir * t - uPlanetRelCenter;
        float h = max(length(p) - uPlanetRadius, 0.0);

        float dR = exp(-h / Hr) * ds / Hr;
        float dM = exp(-h / Hm) * ds / Hm;
        vec3 stepTau = betaR * dR + betaMExt * dM;

        // Ombra del pianeta (terminatore morbido) per i campioni di aria
        float b = dot(p, sunDir);
        float vis = 1.0;
        if (b < 0.0) {
            float d = length(p - sunDir * b);
            vis = smoothstep(uPlanetRadius - 0.3 * penumbra, uPlanetRadius + penumbra, d);
        }

        vec2 col = LightColumn(p, sunDir, Hr, Hm);
        vec3 sunTau = betaR * col.x + betaMExt * col.y;

        vec3 viewMid = viewTau + 0.5 * stepTau;
        vec3 sunLight = kSunE * vis * exp(-sunTau - viewMid);
        inscatter += sunLight * (betaR * dR * phaseR + betaM * dM * phaseM);
        viewTau += stepTau;
    }

    vec3 T = exp(-viewTau);
    vec3 color = inscatter * kSkyBoost;

    // Disco solare fisico (solo se il raggio esce nello spazio), attenuato dall'atmosfera -> tramonti rossi
    if (!hitSolid) {
        const float cosOuter = 0.99997;   // ~0.45 gradi
        const float cosInner = 0.999985;
        float disk = smoothstep(cosOuter, cosInner, mu);
        color += vec3(1.0, 0.93, 0.80) * 60.0 * disk * T;
    }

    FragColor = vec4(color, 1.0);
    Transmittance = vec4(T, 1.0);
}
