#type vertex
#version 450 core
#extension GL_ARB_shader_draw_parameters : require

layout(location = 0) in vec3 aLocalPosNorm; // [0..1] nel chunk
layout(location = 1) in vec3 aNormal;       // [-1..1]
layout(location = 2) in vec4 aColor;        // RGBA (sRGB)

struct ChunkGPUData {
    dvec3 localCenter;   // posizione locale al pianeta (doubles per 1e8 m)
    float worldSize;
    uint lod;
    uint transitionMask;
    uint vboOffset;
    uint iboOffset;
    uint indexCount;
    uint _pad0;
};

layout(std430, binding = 0) readonly buffer ChunkBuffer {
    ChunkGPUData chunks[];
};

uniform mat4 uViewProj;
uniform dvec3 uPlanetWorldPos;  // posizione del pianeta nel mondo (doubles)
uniform dvec3 uCameraPos;       // posizione della camera nel mondo (doubles)

out vec3 vNormal;
out vec3 vColor;
out vec3 vRelPos;

void main() {
    ChunkGPUData data = chunks[gl_BaseInstanceARB];
    
    // Ricalcola la posizione camera-relative in double (invariante 1: floating origin)
    dvec3 worldPos = uPlanetWorldPos + data.localCenter;
    dvec3 relCenterD = worldPos - uCameraPos;
    vec3 relCenter = vec3(relCenterD);
    
    // Min corner del chunk (camera-relative, float)
    vec3 relMinCorner = relCenter - vec3(data.worldSize * 0.5);
    vec3 worldRelPos = relMinCorner + aLocalPosNorm * data.worldSize;

    vNormal = normalize(aNormal);
    vColor  = aColor.rgb;
    vRelPos = worldRelPos;

    gl_Position = uViewProj * vec4(worldRelPos, 1.0);
}

#type fragment
#version 450 core

in vec3 vNormal;
in vec3 vColor;
in vec3 vRelPos;

uniform vec3  uSunDir;
uniform vec3  uCamForward;
uniform int   uFlashlightOn;
uniform float uFlashlightIntensity;
uniform int   uSimpleShading;    // 1 = preset Minimal: niente micro-dettaglio, atmosfera e speculare semplificati
uniform float uFlatShading;       // 0 = normali morbide, 1 = facce piatte (look low-poly)

// Per-pianeta (impostati da main.cpp prima di planet->Render)
uniform vec3  uPlanetRelCenter;   // centro del pianeta relativo alla camera
uniform float uPlanetRadius;
uniform float uAtmoRadius;        // 0 = nessuna atmosfera
uniform vec3  uRayleighColor;
uniform vec3  uWorldAnchor;       // fmod(posizione camera globale, 65536) in double sulla CPU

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

// ---------------------------------------------------------------------------
// Atmosfera: trasmittanza solare (stesso modello di atmosphere.glsl)
// ---------------------------------------------------------------------------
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

// ---------------------------------------------------------------------------
// Noise value 3D periodico con derivate analitiche (1 valutazione = valore + gradiente)
// ---------------------------------------------------------------------------
float hash31(vec3 p) {
    p = fract(p * 0.1031);
    p += dot(p, p.yzx + 33.33);
    return fract((p.x + p.y) * p.z);
}

vec4 noised(vec3 x, float period) {
    vec3 i  = floor(x);
    vec3 w  = fract(x);
    vec3 u  = w * w * w * (w * (w * 6.0 - 15.0) + 10.0);
    vec3 du = 30.0 * w * w * (w - 1.0) * (w - 1.0);

    vec3 i0 = mod(i, period);
    vec3 i1 = mod(i + 1.0, period);

    float a = hash31(vec3(i0.x, i0.y, i0.z));
    float b = hash31(vec3(i1.x, i0.y, i0.z));
    float c = hash31(vec3(i0.x, i1.y, i0.z));
    float d = hash31(vec3(i1.x, i1.y, i0.z));
    float e = hash31(vec3(i0.x, i0.y, i1.z));
    float f = hash31(vec3(i1.x, i0.y, i1.z));
    float g = hash31(vec3(i0.x, i1.y, i1.z));
    float h = hash31(vec3(i1.x, i1.y, i1.z));

    float k0 = a;
    float k1 = b - a;
    float k2 = c - a;
    float k3 = e - a;
    float k4 = a - b - c + d;
    float k5 = a - c - e + g;
    float k6 = a - b - e + f;
    float k7 = -a + b + c - d + e - f - g + h;

    float v = k0 + k1 * u.x + k2 * u.y + k3 * u.z + k4 * u.x * u.y + k5 * u.y * u.z + k6 * u.z * u.x + k7 * u.x * u.y * u.z;
    vec3 grad = du * vec3(k1 + k4 * u.y + k6 * u.z + k7 * u.y * u.z,
                          k2 + k5 * u.z + k4 * u.x + k7 * u.z * u.x,
                          k3 + k6 * u.x + k5 * u.y + k7 * u.x * u.y);
    return vec4(v, grad);
}

// 2 ottave (x2, offset intero per rompere l'allineamento): xyz = gradiente, w = valore
vec4 detailFBM(vec3 p, float period) {
    vec4 n1 = noised(p, period);
    vec4 n2 = noised(p * 2.0 + vec3(37.0, 11.0, 23.0), period * 2.0);
    float v = 0.55 * n1.x + 0.30 * n2.x;
    vec3 g  = 0.55 * n1.yzw + 0.60 * n2.yzw;
    return vec4(g, v);
}

void main() {
    float distToCam = length(vRelPos);
    vec3 viewDir = -vRelPos / max(distToCam, 1e-3);
    vec3 geomN = normalize(vNormal);

    // Look "facciato" stile Astroneer: mescola la normale morbida con quella della faccia (derivate dello schermo).
    // dFdx/dFdy devono stare in flusso uniforme: sono calcolate subito, prima di qualsiasi ramo.
    vec3 faceN = cross(dFdx(vRelPos), dFdy(vRelPos));
    float faceLen = length(faceN);
    if (uFlatShading > 0.001 && faceLen > 1e-10) {
        faceN /= faceLen;
        if (dot(faceN, geomN) < 0.0) faceN = -faceN;   // orientamento coerente con la normale esterna
        geomN = normalize(mix(geomN, faceN, uFlatShading));
    }

    vec3 fromCenter = vRelPos - uPlanetRelCenter;
    vec3 up = normalize(fromCenter);
    vec3 sunDir = normalize(uSunDir);
    bool hasAtmo = uAtmoRadius > 0.0;

    // 1. Micro-dettaglio logaritmico ancorato al mondo (niente "swimming" quando la camera si muove)
    float detailFade = 1.0 - smoothstep(30000.0, 110000.0, distToCam);
    float n0 = 0.5;
    vec3 detailGrad = vec3(0.0);
    if (uSimpleShading == 0 && detailFade > 0.001) {
        float logDist = log2(max(distToCam, 1.0));
        float octIdx  = min(floor(logDist), 16.0);
        float blend   = fract(logDist);

        float scaleA = exp2(2.0 - octIdx);   // potenze di 2 -> periodo 65536*scale intero
        float scaleB = scaleA * 0.5;
        vec3 wpos = vRelPos + uWorldAnchor;

        vec4 nA = detailFBM(wpos * scaleA, 65536.0 * scaleA);
        vec4 nB = detailFBM(wpos * scaleB, 65536.0 * scaleB);

        n0 = mix(nA.w, nB.w, blend);
        detailGrad = mix(nA.xyz, nB.xyz, blend) * detailFade;
    }
    // Il micro-dettaglio si attenua col flat shading: altrimenti rompe la pulizia delle facce piatte
    vec3 N = normalize(geomN + detailGrad * 0.24 * (1.0 - 0.7 * uFlatShading));

    // 2. Albedo: sRGB -> lineare, variazione tonale, roccia sui pendii ripidi, cavity AO
    vec3 cVal = max(vColor, vec3(0.0));
    vec3 linearAlbedo = (uSimpleShading != 0) ? cVal * cVal : pow(cVal, vec3(2.2));   // gamma 2.0 al posto di 2.2 nel preset Minimal
    linearAlbedo *= 0.84 + 0.32 * n0;

    float slope = 1.0 - clamp(dot(geomN, up), 0.0, 1.0);
    float rockMask = smoothstep(0.32, 0.58, slope + (n0 - 0.5) * 0.14) * 0.65;
    float lum = dot(linearAlbedo, vec3(0.3333));
    vec3 rockAlbedo = mix(vec3(0.17, 0.155, 0.14), vec3(0.30, 0.27, 0.24), n0) * (0.85 + 0.6 * lum);
    linearAlbedo = mix(linearAlbedo, rockAlbedo, rockMask);

    float cavityAO = clamp(0.78 + 0.40 * n0, 0.62, 1.10);
    vec3 albedo = linearAlbedo * cavityAO;

    // 3. Sole: colore filtrato dall'atmosfera (tramonti arancioni, alba rosata)
    vec3 sunTrans = vec3(1.0);
    if (hasAtmo) {
        if (uSimpleShading != 0) {
            // Approssimazione a un solo exp: sole bianco a mezzogiorno, arancione al tramonto
            float e = max(dot(up, sunDir), 0.0);
            sunTrans = exp(-vec3(0.03, 0.06, 0.125) / (e + 0.08));
        } else {
            sunTrans = SunTransmittance(fromCenter, sunDir);
        }
    }
    vec3 sunColor = vec3(1.0, 0.97, 0.92) * sunTrans;

    float ndotl     = dot(N, sunDir);
    float geomNdotL = dot(geomN, sunDir);
    float csmShadow = ComputeSunShadowFactor(vRelPos, distToCam, geomNdotL);
    float sunShadow = smoothstep(-0.18, 0.22, geomNdotL) * csmShadow;
    float diffuse   = max(0.0, ndotl) * sunShadow;

    // Speculare Blinn-Phong normalizzato, piu' lucido sul blu (acqua/ghiaccio)
    vec3 halfVec = normalize(sunDir + viewDir);
    float specPower = mix(16.0, 64.0, smoothstep(0.6, 0.95, vColor.b));
    float spec = (uSimpleShading != 0) ? 0.0
               : pow(max(dot(N, halfVec), 0.0), specPower) * (specPower + 8.0) / (8.0 * 3.14159265) * 0.035 * sunShadow;

    // 4. Ambiente: cielo (emisfero) + rimbalzo del terreno + crepuscolo
    float sunElev = dot(up, sunDir);
    float dayAmb  = smoothstep(-0.30, 0.25, sunElev);
    vec3 skyTint  = uRayleighColor / max(max(uRayleighColor.r, max(uRayleighColor.g, uRayleighColor.b)), 1e-3);
    vec3 skyDay   = (0.35 + 0.65 * skyTint) * 0.12;
    vec3 skyAmbient;
    if (hasAtmo) {
        float twilight = smoothstep(-0.25, 0.0, sunElev) * (1.0 - smoothstep(0.0, 0.30, sunElev));
        skyAmbient = mix(vec3(0.004, 0.006, 0.012), skyDay, dayAmb) + vec3(0.050, 0.024, 0.030) * twilight;
    } else {
        skyAmbient = vec3(0.012, 0.013, 0.016);   // vuoto: ombre quasi nere
    }
    float hemi = 0.55 + 0.45 * dot(N, up);
    vec3 bounce = albedo * sunColor * (0.06 * dayAmb * (0.5 - 0.5 * dot(N, up)));
    vec3 ambient = albedo * skyAmbient * hemi + bounce;

    vec3 litColor = albedo * sunColor * (diffuse * 0.95) + ambient + sunColor * spec;

    // 5. Torcia adattiva (forte in grotta/ombra/notte, attenuata di giorno)
    if (uFlashlightOn != 0 && distToCam < 160.0) {
        vec3 toFrag = vRelPos / max(distToCam, 0.001);
        float spotCos = dot(toFrag, normalize(uCamForward));

        float spotCone = smoothstep(0.86, 0.975, spotCos);
        float beamPattern = 0.92 + 0.08 * n0;

        float distFade = 1.0 - smoothstep(35.0, 160.0, distToCam);
        float safeDist = max(distToCam, 3.5);
        float attenuation = (distFade * distFade) / (1.0 + 0.012 * safeDist * safeDist);

        float darknessMask = mix(1.0, 0.10, diffuse);

        float torchNdotL = max(0.0, dot(N, viewDir));
        float torchSpec = pow(max(dot(N, viewDir), 0.0), 24.0) * 0.05;

        vec3 torchColor = vec3(1.0, 0.92, 0.78) * (uFlashlightIntensity * 0.65);
        litColor += (albedo * torchNdotL + vec3(torchSpec)) * torchColor * spotCone * attenuation * beamPattern * darknessMask;
    }

    // 6. Rim Fresnel atmosferico (solo con atmosfera, colore preso dal cielo)
    if (hasAtmo) {
        float fresnel = pow(1.0 - clamp(dot(N, viewDir), 0.0, 1.0), 5.0);
        float sunFacing = clamp(geomNdotL * 0.6 + 0.4, 0.0, 1.0);
        litColor += skyTint * vec3(0.5, 0.8, 1.0) * fresnel * sunFacing * 0.10 * dayAmb;
    }

    FragColor = vec4(min(litColor, vec3(64.0)), 1.0);
}
