#type vertex
#version 450 core

layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;

layout(location = 2) in vec4 iRelPosAndScale;   // xyz = camera-relative pos, w = scale
layout(location = 3) in vec4 iUpNormalAndYaw;   // xyz = surface normal, w = yaw radians
layout(location = 4) in vec4 iColorAndEmissive; // rgb = color (sRGB), a = emissive boost

uniform mat4 uViewProj;

out vec3 vNormal;
out vec3 vColor;
out vec3 vRelPos;
out float vEmissive;

mat3 AlignToUp(vec3 up, float yaw) {
    vec3 ref = (abs(up.y) < 0.9) ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
    vec3 tangent = normalize(cross(ref, up));
    vec3 bitangent = cross(up, tangent);

    float c = cos(yaw);
    float s = sin(yaw);
    vec3 rotT = tangent * c + bitangent * s;
    vec3 rotB = -tangent * s + bitangent * c;

    return mat3(rotT, up, rotB);
}

void main() {
    vec3 up = normalize(iUpNormalAndYaw.xyz);
    mat3 rotMat = AlignToUp(up, iUpNormalAndYaw.w);

    vec3 worldRelPos = iRelPosAndScale.xyz + rotMat * (aPos * iRelPosAndScale.w);
    vNormal   = normalize(rotMat * aNormal);
    vColor    = iColorAndEmissive.rgb;
    vRelPos   = worldRelPos;
    vEmissive = iColorAndEmissive.a;

    gl_Position = uViewProj * vec4(worldRelPos, 1.0);
}

#type fragment
#version 450 core

in vec3 vNormal;
in vec3 vColor;
in vec3 vRelPos;
in float vEmissive;

uniform vec3  uSunDir;
uniform int   uSimpleShading;     // 1 = preset Minimal (atmosfera/speculare semplificati)
uniform vec3  uCamForward;
uniform int   uFlashlightOn;
uniform float uFlashlightIntensity;

uniform vec3  uPlanetRelCenter;
uniform float uPlanetRadius;
uniform float uAtmoRadius;      // 0 = nessuna atmosfera
uniform vec3  uRayleighColor;

// Cascaded Shadow Maps (G4)
uniform sampler2DArrayShadow uShadowMap;
uniform mat4  uLightViewProj[4];
uniform float uCascadeSplits[4];
uniform int   uShadowQuality;     // 0 = Off, 1 = Low (2 cascades), 2 = High (4 cascades + PCF)
uniform int   uCascadeCount;

float ComputeSunShadowFactor(vec3 relPos, float distToCam, float ndotl) {
    if (uShadowQuality <= 0 || uCascadeCount <= 0) return 1.0;

    int layer = -1;
    for (int i = 0; i < uCascadeCount; ++i) {
        if (distToCam < uCascadeSplits[i]) {
            layer = i;
            break;
        }
    }
    if (layer < 0) return 1.0;

    vec4 sc = uLightViewProj[layer] * vec4(relPos, 1.0);
    vec3 proj = sc.xyz / max(sc.w, 1e-5);
    vec2 uv = proj.xy * 0.5 + 0.5;
    if (uv.x <= 0.001 || uv.x >= 0.999 || uv.y <= 0.001 || uv.y >= 0.999 || proj.z <= 0.0 || proj.z >= 1.0) {
        return 1.0;
    }

    float bias = max(0.0016 * (1.0 - max(ndotl, 0.0)), 0.00035) * (1.0 + float(layer) * 0.45);
    float currentDepth = proj.z - bias;

    float shadow = 0.0;
    if (uShadowQuality == 1) {
        shadow = texture(uShadowMap, vec4(uv, float(layer), currentDepth));
    } else {
        vec2 texelSize = 1.0 / vec2(textureSize(uShadowMap, 0).xy);
        for (int y = -1; y <= 1; ++y) {
            for (int x = -1; x <= 1; ++x) {
                vec2 offset = vec2(float(x), float(y)) * texelSize;
                shadow += texture(uShadowMap, vec4(uv + offset, float(layer), currentDepth));
            }
        }
        shadow /= 9.0;
    }

    // Dissolvenza morbida al bordo dell'ultima cascade
    float maxSplit = uCascadeSplits[uCascadeCount - 1];
    float edgeFade = smoothstep(maxSplit * 0.85, maxSplit, distToCam);
    return mix(shadow, 1.0, edgeFade);
}

out vec4 FragColor;

// Stesso modello atmosferico di atmosphere.glsl / planet_indirect.glsl
const float kHrFrac     = 0.12;
const float kHmRatio    = 0.20;
const float kBetaM      = 0.06;
const int   kLightSteps = 4;

vec3 BetaR() {
    vec3 phys = vec3(0.36, 0.84, 1.80);
    vec3 tint = uRayleighColor / max(dot(uRayleighColor, vec3(1.0 / 3.0)), 1e-3);
    return 0.35 * mix(phys, tint, 0.5);
}

vec3 SunTransmittance(vec3 p, vec3 d) {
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

void main() {
    vec3 N = normalize(vNormal);
    vec3 sunDir = normalize(uSunDir);
    float distToCam = length(vRelPos);
    vec3 viewDir = -vRelPos / max(distToCam, 1e-3);

    vec3 fromCenter = vRelPos - uPlanetRelCenter;
    vec3 up = normalize(fromCenter);
    bool hasAtmo = uAtmoRadius > 0.0;

    vec3 cVal = max(vColor, vec3(0.0));
    vec3 linearAlbedo = (uSimpleShading != 0) ? cVal * cVal : pow(cVal, vec3(2.2));

    vec3 sunTrans = vec3(1.0);
    if (hasAtmo) {
        if (uSimpleShading != 0) {
            float e = max(dot(up, sunDir), 0.0);
            sunTrans = exp(-vec3(0.03, 0.06, 0.125) / (e + 0.08));
        } else {
            sunTrans = SunTransmittance(fromCenter, sunDir);
        }
    }
    vec3 sunColor = vec3(1.0, 0.97, 0.92) * sunTrans;

    // Wrap lighting: foglie/alberi non diventano mai completamente neri sul lato in ombra
    float ndl = dot(N, sunDir);
    float csmShadow = ComputeSunShadowFactor(vRelPos, distToCam, ndl);
    float ndotl = max(0.0, (ndl + 0.25) / 1.25) * csmShadow;
    float dayMask = smoothstep(-0.25, 0.25, ndl) * csmShadow;

    float sunElev = dot(up, sunDir);
    float dayAmb  = smoothstep(-0.30, 0.25, sunElev);
    vec3 skyTint  = uRayleighColor / max(max(uRayleighColor.r, max(uRayleighColor.g, uRayleighColor.b)), 1e-3);
    vec3 skyDay   = (0.35 + 0.65 * skyTint) * 0.12;
    vec3 skyAmbient = hasAtmo ? mix(vec3(0.004, 0.006, 0.012), skyDay, dayAmb) : vec3(0.012, 0.013, 0.016);
    float hemi = 0.55 + 0.45 * dot(N, up);

    vec3 halfVec = normalize(sunDir + viewDir);
    float spec = (uSimpleShading != 0) ? 0.0 : pow(max(dot(N, halfVec), 0.0), 32.0) * (vEmissive > 0.1 ? 0.35 : 0.06) * dayMask;

    vec3 emissiveGlow = linearAlbedo * (vEmissive * 0.85);
    vec3 lit = linearAlbedo * (sunColor * ndotl * 0.95 + skyAmbient * hemi) + sunColor * spec + emissiveGlow;

    // Torcia adattiva (allineata a planet_indirect.glsl, con wrap lighting per chiome e rocce)
    if (uFlashlightOn != 0 && distToCam < 180.0) {
        vec3 toFrag = vRelPos / max(distToCam, 0.001);
        float spotCos = dot(toFrag, normalize(uCamForward));
        float spotCone = smoothstep(0.84, 0.965, spotCos);

        float distFade = 1.0 - smoothstep(45.0, 180.0, distToCam);
        float safeDist = max(distToCam, 3.0);
        float attenuation = (distFade * distFade) / (1.0 + 0.008 * safeDist * safeDist);

        // Attenua la torcia solo in pieno giorno locale (non in base alla singola faccia)
        float localSunMask = smoothstep(-0.12, 0.25, sunElev) * length(sunTrans);
        float darknessMask = mix(1.0, 0.12, clamp(localSunMask, 0.0, 1.0));

        // Wrap diffuse (0.35) affinche' chiome, foglie e rocce sfaccettate ricevano bene il fascio
        float torchNdotL = max(0.0, (dot(N, viewDir) + 0.35) / 1.35);
        vec3 torchColor = vec3(1.0, 0.92, 0.78) * (uFlashlightIntensity * 1.15);
        lit += linearAlbedo * torchNdotL * torchColor * spotCone * attenuation * darknessMask;
    }

    FragColor = vec4(min(lit, vec3(64.0)), 1.0);
}
