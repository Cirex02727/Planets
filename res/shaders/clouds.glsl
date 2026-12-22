#type vertex
#version 450 core

layout(location = 0) in vec3 aUnitPos;

uniform mat4  uViewProj;
uniform vec3  uPlanetRelCenter;
uniform float uCloudTopRadius;

out vec3 vRayDir;
out vec4 vClipPos;

void main() {
    vec3 worldRelPos = uPlanetRelCenter + aUnitPos * (uCloudTopRadius * 1.02);
    vRayDir  = worldRelPos;
    vClipPos = uViewProj * vec4(worldRelPos, 1.0);
    gl_Position = vClipPos;
}

#type fragment
#version 450 core

in vec3 vRayDir;
in vec4 vClipPos;

out vec4 FragColor;

uniform sampler2D uDepthTex;
uniform float uNearClip;

uniform vec3  uPlanetRelCenter;
uniform float uPlanetRadius;
uniform float uAtmoRadius;       // 0 = nessuna atmosfera
uniform vec3  uRayleighColor;
uniform vec3  uSunsetColor;
uniform vec3  uSunDir;

uniform int   uQuality;          // 1 = Layer, 2 = Volumetric
uniform vec3  uCloudColor;
uniform float uCloudDensity;
uniform float uCloudCoverage;
uniform float uCloudBaseRadius;
uniform float uCloudTopRadius;
uniform float uWindAngle;
uniform int   uSeed;

// Costanti atmosferiche condivise con atmosphere.glsl / planet_indirect.glsl / prop_instanced.glsl
const float kHrFrac     = 0.12;
const float kHmRatio    = 0.20;
const float kBetaM      = 0.06;
const int   kLightSteps = 4;
const float PI          = 3.14159265;

vec3 BetaR() {
    vec3 phys = vec3(0.36, 0.84, 1.80);
    vec3 tint = uRayleighColor / max(dot(uRayleighColor, vec3(1.0 / 3.0)), 1e-3);
    return 0.35 * mix(phys, tint, 0.5);
}

vec3 SunTransmittance(vec3 p, vec3 d) {
    if (uAtmoRadius <= uPlanetRadius) return vec3(1.0);
    float thick = max(uAtmoRadius - uPlanetRadius, 1.0);
    float Hr = thick * kHrFrac;
    float Hm = Hr * kHmRatio;
    float b = dot(p, d);
    float dist = length(p - d * b);
    float halfChord = sqrt(max((uAtmoRadius - dist) * (uAtmoRadius + dist), 0.0));
    float tExit = max(-b + halfChord, 0.0);

    vec2 col = vec2(0.0);
    for (int i = 0; i < kLightSteps; ++i) {
        float u  = (float(i) + 0.5) / float(kLightSteps);
        float t  = tExit * u * u;
        float ds = tExit * (2.0 * u / float(kLightSteps));
        float h  = max(length(p + d * t) - uPlanetRadius, 0.0);
        col += vec2(exp(-h / Hr) / Hr, exp(-h / Hm) / Hm) * ds;
    }
    return exp(-(BetaR() * col.x + vec3(kBetaM / 0.9) * col.y));
}

float IGN(vec2 p) {
    return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
}

// Intersezione raggio/sfera numericamente stabile (centro relativo alla camera)
vec2 RaySphereIntersect(vec3 center, float radius, vec3 dir) {
    float b = dot(-center, dir);
    vec3 closest = -center - dir * b;
    float dist = length(closest);
    if (dist >= radius) return vec2(-1.0);
    float halfChord = sqrt(max((radius - dist) * (radius + dist), 0.0));
    return vec2(-b - halfChord, -b + halfChord);
}

// Hash & Value Noise 3D deterministico
float Hash31(vec3 p, uint seed) {
    uvec3 q = uvec3(ivec3(floor(p))) * uvec3(1597334673u, 3812015801u, 2798796415u);
    q ^= (q.yzx >> 13u) ^ (seed * 2654435761u);
    q *= uvec3(1597334673u, 3812015801u, 2798796415u);
    return float(q.x) * (1.0 / 4294967296.0);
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

    return mix(mix(nx00, nx10, u.y), mix(nx01, nx11, u.y), u.z);
}

float CloudFbm(vec3 p, uint seed, int octaves) {
    float sum  = 0.0;
    float amp  = 0.52;
    float freq = 1.0;
    for (int i = 0; i < octaves; ++i) {
        sum  += amp * ValueNoise3D(p * freq, seed + uint(i) * 977u);
        freq *= 2.05;
        amp  *= 0.48;
    }
    return sum;
}

vec3 RotateY(vec3 v, float angle) {
    float c = cos(angle);
    float s = sin(angle);
    return vec3(v.x * c + v.z * s, v.y, -v.x * s + v.z * c);
}

// Densita' nuvolosa stilizzata Astroneer (bordi morbidi ma ben definiti, ZERO texture)
float SampleCloudDensity(vec3 localPlanetPos, float heightFrac, int octaves) {
    vec3 unitPos = normalize(localPlanetPos);
    vec3 windPos = RotateY(unitPos, uWindAngle);

    float macro  = CloudFbm(windPos * 4.5, uint(max(uSeed, 0)), octaves);
    float detail = ValueNoise3D(windPos * 14.0 + vec3(0.0, heightFrac * 1.5, 0.0), uint(max(uSeed, 0)) + 4099u);
    float n      = macro * 0.80 + detail * 0.20;

    // Profilo verticale a cumulo (piatto sotto, arrotondato sopra)
    float hProfile = smoothstep(0.0, 0.18, heightFrac) * (1.0 - smoothstep(0.55, 1.0, heightFrac));

    float thresh = 1.0 - clamp(uCloudCoverage, 0.0, 0.98);
    float d = smoothstep(thresh, thresh + 0.22, n) * hProfile;
    return d * uCloudDensity;
}

// Illuminazione stilizzata Astroneer coerente con Sole + Trasmittanza atmosferica
vec3 ShadeCloudPoint(vec3 localPlanetPos, vec3 sunDir, float lightAtten) {
    vec3  up       = normalize(localPlanetPos);
    float sunElev  = dot(up, sunDir);

    // Ombra del pianeta sul lato notturno
    float b         = dot(localPlanetPos, sunDir);
    float planetVis = 1.0;
    if (b < 0.0) {
        float d        = length(localPlanetPos - sunDir * b);
        float penumbra = 0.04 * uPlanetRadius;
        planetVis = smoothstep(uPlanetRadius - 0.5 * penumbra, uPlanetRadius + penumbra, d);
    }

    vec3 sunTrans = SunTransmittance(localPlanetPos, sunDir);
    float sunsetFactor = 1.0 - smoothstep(-0.05, 0.35, sunElev);
    vec3 sunsetTint = mix(vec3(1.0), uSunsetColor / max(max(uSunsetColor.r, max(uSunsetColor.g, uSunsetColor.b)), 1e-3), 0.45 * sunsetFactor);
    vec3 sunCol = vec3(1.0, 0.97, 0.92) * sunTrans * sunsetTint * planetVis;
    
    // Wrap lighting morbido per volume soffice stile Astroneer
    float ndl    = clamp((sunElev + 0.35) / 1.35, 0.0, 1.0);
    float dayAmb = smoothstep(-0.28, 0.25, sunElev);

    vec3 skyTint = uRayleighColor / max(max(uRayleighColor.r, max(uRayleighColor.g, uRayleighColor.b)), 1e-3);
    vec3 skyAmb  = (uAtmoRadius > uPlanetRadius)
        ? mix(vec3(0.006, 0.009, 0.018), (0.45 + 0.55 * skyTint) * 0.16, dayAmb)
        : vec3(0.015, 0.016, 0.020);

    vec3 baseLin = pow(max(uCloudColor, vec3(0.0)), vec3(2.2));
    return baseLin * (sunCol * ndl * lightAtten * 1.15 + skyAmb);
}

void main() {
    if (uQuality <= 0 || uCloudCoverage <= 0.005 || uCloudDensity <= 0.005) discard;

    vec3 rayDir = normalize(vRayDir);
    vec3 sunDir = normalize(uSunDir);

    // Limite massimo di distanza (terreno Reverse-Z o sfera del pianeta)
    float maxDist = 1e30;
    float hwDepth = texelFetch(uDepthTex, ivec2(gl_FragCoord.xy), 0).r;
    if (hwDepth > 0.0) {
        // Proiezione Reverse-Z infinita: z_ndc = near / viewZ => viewZ = near / hwDepth
        float viewZ = uNearClip / max(hwDepth, 1e-12);
        float cosTheta = max(abs(vClipPos.z) / max(abs(vClipPos.w), 1e-6), 1e-4);
        maxDist = viewZ / cosTheta;
    } else {
        vec2 planetHit = RaySphereIntersect(uPlanetRelCenter, uPlanetRadius * 0.998, rayDir);
        if (planetHit.x > 0.0) {
            maxDist = planetHit.x;
        }
    }

    // --- MODALITA' 1: LAYER (singolo guscio sferico leggero) ---
    if (uQuality == 1) {
        float layerR = mix(uCloudBaseRadius, uCloudTopRadius, 0.35);
        vec2  hit    = RaySphereIntersect(uPlanetRelCenter, layerR, rayDir);
        if (hit.y <= 0.0) discard;

        float t = (hit.x > 0.0) ? hit.x : hit.y;
        if (t <= 0.0 || t >= maxDist) discard;

        vec3  localPos    = rayDir * t - uPlanetRelCenter;
        float d           = SampleCloudDensity(localPos, 0.45, 3);
        if (d <= 0.002) discard;

        float grazing     = abs(dot(normalize(localPos), rayDir));
        float horizonFade = smoothstep(0.03, 0.22, grazing);

        float alpha = clamp(d * 0.95 * horizonFade, 0.0, 0.92);
        vec3  col   = ShadeCloudPoint(localPos, sunDir, 0.90);
        FragColor   = vec4(col, alpha);
        return;
    }

    // --- MODALITA' 2: VOLUMETRIC (raymarch corto tra BaseRadius e TopRadius) ---
    vec2 outerHit = RaySphereIntersect(uPlanetRelCenter, uCloudTopRadius, rayDir);
    if (outerHit.y <= 0.0) discard;

    float tStart = max(0.0, outerHit.x);
    float tEnd   = min(outerHit.y, maxDist);

    // Se la camera e' sopra la base e il raggio interseca la sfera interna, tronca li'
    float camR     = length(-uPlanetRelCenter);
    vec2  innerHit = RaySphereIntersect(uPlanetRelCenter, uCloudBaseRadius, rayDir);
    if (camR > uCloudBaseRadius && innerHit.x > 0.0) {
        tEnd = min(tEnd, innerHit.x);
    }

    float rayLen = tEnd - tStart;
    if (rayLen <= 10.0) discard;

    const int   kSteps     = 10;
    float       dt         = rayLen / float(kSteps);
    float       jitter     = IGN(gl_FragCoord.xy);
    float       shellThick = max(uCloudTopRadius - uCloudBaseRadius, 1.0);

    vec3  accumColor   = vec3(0.0);
    float transmittance = 1.0;

    for (int i = 0; i < kSteps; ++i) {
        float t        = tStart + (float(i) + jitter) * dt;
        vec3  localPos = rayDir * t - uPlanetRelCenter;
        float r        = length(localPos);

        if (r < uCloudBaseRadius || r > uCloudTopRadius) continue;

        float heightFrac = clamp((r - uCloudBaseRadius) / shellThick, 0.0, 1.0);
        float sigma      = SampleCloudDensity(localPos, heightFrac, 4);
        if (sigma <= 0.001) continue;

        // Auto-ombreggiatura a 1 campione lungo sunDir
        vec3  sunSamplePos  = localPos + sunDir * (shellThick * 0.35);
        float sunHFrac      = clamp((length(sunSamplePos) - uCloudBaseRadius) / shellThick, 0.0, 1.0);
        float shadowDensity = SampleCloudDensity(sunSamplePos, sunHFrac, 2);
        float beerLight     = mix(0.42, 1.0, exp(-shadowDensity * 1.4)) * (0.72 + 0.28 * heightFrac);

        vec3  sampleCol = ShadeCloudPoint(localPos, sunDir, beerLight);

        // Integrazione Beer-Lambert normalizzata sullo spessore del guscio
        float stepExt   = sigma * (dt / shellThick) * 2.6;
        float stepTrans = exp(-stepExt);
        float stepAlpha = 1.0 - stepTrans;

        accumColor    += transmittance * sampleCol * stepAlpha;
        transmittance *= stepTrans;

        if (transmittance < 0.02) {
            transmittance = 0.0;
            break;
        }
    }

    float finalAlpha = clamp(1.0 - transmittance, 0.0, 0.96);
    if (finalAlpha <= 0.002) discard;

    // Premultiplied -> standard alpha output
    vec3 finalRgb = accumColor / max(finalAlpha, 1e-4);
    FragColor = vec4(finalRgb, finalAlpha);
}
