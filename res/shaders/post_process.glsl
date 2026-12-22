#type vertex
#version 450 core

out vec2 vUV;

void main() {
    vec2 pos = vec2((gl_VertexID == 1) ? 3.0 : -1.0,
                    (gl_VertexID == 2) ? 3.0 : -1.0);
    vUV = pos * 0.5 + 0.5;
    gl_Position = vec4(pos, 0.0, 1.0);
}

#type fragment
#version 450 core

in vec2 vUV;
out vec4 FragColor;

uniform sampler2D uSceneColor;   // HDR
uniform sampler2D uBloom;        // livello 0 della catena bloom (gia' accumulata)
uniform sampler2D uExposureTex;  // 1x1: .r = esposizione automatica corrente
uniform sampler2D uDepthTex;     // Reverse-Z depth infinito

uniform int   uEnableBloom;
uniform float uBloomMix;         // quota di bloom nel mix energetico
uniform float uBloomNorm;        // 1 / numero livelli
uniform float uExposure;         // esposizione manuale (moltiplicatore)
uniform int   uAutoExposure;
uniform float uVignetteStrength;
uniform float uSaturation;
uniform float uChromatic;
uniform int   uEnableFXAA;
uniform vec2  uInvRes;

// Light Shafts & Lens Flare (G7)
uniform int   uEnableGodRays;
uniform float uGodRaysIntensity;
uniform int   uEnableLensFlare;
uniform float uLensFlareIntensity;
uniform vec2  uSunScreenUV;
uniform float uSunVisibility;
uniform vec3  uSunColorTint;

const mat3 ACESInputMat = mat3(
    0.59719, 0.35458, 0.04823,
    0.07600, 0.90834, 0.01566,
    0.02840, 0.13383, 0.83777
);
const mat3 ACESOutputMat = mat3(
     1.60475, -0.53108, -0.07367,
    -0.10208,  1.10813, -0.00605,
    -0.00327, -0.07276,  1.07602
);

vec3 RRTAndODTFit(vec3 v) {
    vec3 a = v * (v + 0.0245786) - 0.000090537;
    vec3 b = v * (0.983729 * v + 0.4329510) + 0.238081;
    return a / b;
}

vec3 ACES(vec3 color) {
    color = color * ACESInputMat;
    color = RRTAndODTFit(color);
    color = color * ACESOutputMat;
    return clamp(color, 0.0, 1.0);
}

float IGN(vec2 p) {
    return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
}

float RgbLuma(vec3 rgb) {
    return dot(rgb, vec3(0.299, 0.587, 0.114));
}

// God Rays (Light Shafts): radial blur occlusion-aware dal sole su schermo
vec3 EvalGodRays(vec2 uv) {
    if (uEnableGodRays == 0 || uSunVisibility <= 0.001 || uGodRaysIntensity <= 0.001) {
        return vec3(0.0);
    }

    vec2 delta = (uv - uSunScreenUV);
    float distToSun = length(delta);
    // Attenuazione angolare morbida oltre il raggio utile
    float radialFade = exp(-distToSun * 1.65);
    if (radialFade <= 0.002) return vec3(0.0);

    const int kSamples = 12;
    const float density = 0.88;
    const float decay = 0.91;

    vec2 stepUV = (delta * density) / float(kSamples);
    float jitter = IGN(gl_FragCoord.xy);
    vec2 sampleUV = uv - stepUV * jitter;

    vec3 accum = vec3(0.0);
    float weight = 1.0;

    for (int i = 0; i < kSamples; ++i) {
        sampleUV -= stepUV;
        if (sampleUV.x < 0.0 || sampleUV.x > 1.0 || sampleUV.y < 0.0 || sampleUV.y > 1.0) {
            break;
        }
        // Reverse-Z infinito: depth == 0.0 significa cielo/atmosfera libera (occlusa da montagne/alberi dove depth > 0.0)
        float d = texture(uDepthTex, sampleUV).r;
        float skyMask = (d == 0.0) ? 1.0 : 0.0;

        vec3 bright = texture(uBloom, sampleUV).rgb * uBloomNorm;
        accum += bright * skyMask * weight;
        weight *= decay;
    }

    return (accum / float(kSamples)) * uSunColorTint * (uGodRaysIntensity * 0.85 * radialFade * uSunVisibility);
}

// Lens Flare procedurale: ghost esagonali/circolari + anello anamorfico guidati dalla posizione del sole
vec3 EvalLensFlare(vec2 uv) {
    if (uEnableLensFlare == 0 || uSunVisibility <= 0.001 || uLensFlareIntensity <= 0.001) {
        return vec3(0.0);
    }

    // Verifica occlusione diretta del disco solare sul depth buffer (5 campioni intorno al sole)
    if (uSunScreenUV.x < -0.15 || uSunScreenUV.x > 1.15 || uSunScreenUV.y < -0.15 || uSunScreenUV.y > 1.15) {
        return vec3(0.0);
    }

    vec2 clampedSun = clamp(uSunScreenUV, vec2(0.002), vec2(0.998));
    float vis = 0.0;
    vis += (texture(uDepthTex, clampedSun).r == 0.0) ? 1.0 : 0.0;
    vis += (texture(uDepthTex, clamp(clampedSun + vec2( 2.0,  0.0) * uInvRes, vec2(0.002), vec2(0.998))).r == 0.0) ? 1.0 : 0.0;
    vis += (texture(uDepthTex, clamp(clampedSun + vec2(-2.0,  0.0) * uInvRes, vec2(0.002), vec2(0.998))).r == 0.0) ? 1.0 : 0.0;
    vis += (texture(uDepthTex, clamp(clampedSun + vec2( 0.0,  2.0) * uInvRes, vec2(0.002), vec2(0.998))).r == 0.0) ? 1.0 : 0.0;
    vis += (texture(uDepthTex, clamp(clampedSun + vec2( 0.0, -2.0) * uInvRes, vec2(0.002), vec2(0.998))).r == 0.0) ? 1.0 : 0.0;
    vis *= 0.2;

    if (vis <= 0.01) return vec3(0.0);

    float aspect = uInvRes.y / max(uInvRes.x, 1e-5);
    vec2 center = vec2(0.5);
    vec2 sunVec = center - uSunScreenUV;

    vec3 flare = vec3(0.0);

    // 1. 5 Ghost lungo l'asse sole -> centro schermo -> lato opposto
    const float ghostOffsets[5] = float[5](0.35, 0.75, 1.25, 1.75, 2.25);
    const float ghostRadii[5]   = float[5](0.035, 0.065, 0.045, 0.095, 0.055);
    const vec3  ghostTints[5]   = vec3[5](
        vec3(1.00, 0.85, 0.55),
        vec3(0.55, 0.85, 1.00),
        vec3(0.75, 1.00, 0.70),
        vec3(0.45, 0.65, 1.00),
        vec3(1.00, 0.65, 0.45)
    );

    for (int i = 0; i < 5; ++i) {
        vec2 gPos = uSunScreenUV + sunVec * ghostOffsets[i];
        vec2 d = (uv - gPos) * vec2(aspect, 1.0);
        float r = length(d);
        float rad = ghostRadii[i];

        float disc = smoothstep(rad, rad * 0.25, r);
        float ring = smoothstep(rad * 0.25, 0.0, abs(r - rad * 0.82)) * 0.65;
        flare += ghostTints[i] * (disc * 0.35 + ring);
    }

    // 2. Alone ad anello centrato sul sole
    vec2 dSun = (uv - uSunScreenUV) * vec2(aspect, 1.0);
    float rSun = length(dSun);
    float halo = exp(-pow((rSun - 0.14) / 0.032, 2.0)) * 0.35;
    flare += vec3(0.85, 0.92, 1.0) * halo;

    // 3. Sottile striscia anamorfica orizzontale
    float streakX = exp(-abs(dSun.x) * 4.5);
    float streakY = exp(-abs(dSun.y) * 95.0);
    flare += vec3(0.70, 0.85, 1.0) * (streakX * streakY * 0.55);

    // Dissolvenza morbida quando il sole esce dai bordi dello schermo
    float edgeDist = max(abs(uSunScreenUV.x - 0.5), abs(uSunScreenUV.y - 0.5)) * 2.0;
    float screenFade = 1.0 - smoothstep(0.75, 1.15, edgeDist);

    return flare * uSunColorTint * (uLensFlareIntensity * 0.45 * vis * uSunVisibility * screenFade);
}

// Calcola il colore tonemappato sRGB (prima del dithering) per un dato UV
vec3 EvalTonemapped(vec2 uv) {
    vec2 fromCenter = uv - 0.5;
    vec2 caOffset = fromCenter * dot(fromCenter, fromCenter) * uChromatic * 0.012;
    vec3 hdr;
    if (uChromatic > 0.001) {
        hdr = vec3(
            texture(uSceneColor, uv + caOffset).r,
            texture(uSceneColor, uv).g,
            texture(uSceneColor, uv - caOffset).b
        );
    } else {
        hdr = texture(uSceneColor, uv).rgb;
    }

    if (uEnableBloom != 0) {
        vec3 bloom = texture(uBloom, uv).rgb * uBloomNorm;
        hdr = mix(hdr, bloom, uBloomMix);
    }

    // Somma God Rays e Lens Flare in spazio HDR lineare prima del tone mapping ACES
    hdr += EvalGodRays(uv) + EvalLensFlare(uv);

    float exposure = uExposure;
    if (uAutoExposure != 0) {
        exposure *= texelFetch(uExposureTex, ivec2(0), 0).r;
    }
    hdr *= exposure;

    float lum = dot(hdr, vec3(0.2126, 0.7152, 0.0722));
    hdr = max(mix(vec3(lum), hdr, uSaturation), vec3(0.0));

    vec3 mapped = ACES(hdr * (1.0 / 0.6));

    float vig = 1.0 - dot(fromCenter * 2.0, fromCenter * 2.0) * uVignetteStrength;
    mapped *= clamp(vig, 0.30, 1.0);

    return pow(max(mapped, vec3(0.0)), vec3(1.0 / 2.2));
}

// FXAA 3.11 Quality leggero sulla luma tonemappata
vec3 ApplyFXAA(vec2 uv) {
    vec3 rgbM = EvalTonemapped(uv);
    if (uEnableFXAA == 0) return rgbM;

    vec3 rgbNW = EvalTonemapped(uv + vec2(-1.0, -1.0) * uInvRes);
    vec3 rgbNE = EvalTonemapped(uv + vec2( 1.0, -1.0) * uInvRes);
    vec3 rgbSW = EvalTonemapped(uv + vec2(-1.0,  1.0) * uInvRes);
    vec3 rgbSE = EvalTonemapped(uv + vec2( 1.0,  1.0) * uInvRes);

    float lumaM  = RgbLuma(rgbM);
    float lumaNW = RgbLuma(rgbNW);
    float lumaNE = RgbLuma(rgbNE);
    float lumaSW = RgbLuma(rgbSW);
    float lumaSE = RgbLuma(rgbSE);

    float lumaMin = min(lumaM, min(min(lumaNW, lumaNE), min(lumaSW, lumaSE)));
    float lumaMax = max(lumaM, max(max(lumaNW, lumaNE), max(lumaSW, lumaSE)));
    float lumaRange = lumaMax - lumaMin;

    if (lumaRange < max(0.0312, lumaMax * 0.125)) {
        return rgbM;
    }

    vec2 dir;
    dir.x = -((lumaNW + lumaNE) - (lumaSW + lumaSE));
    dir.y =  ((lumaNW + lumaSW) - (lumaNE + lumaSE));

    float dirReduce = max((lumaNW + lumaNE + lumaSW + lumaSE) * (0.25 * (1.0 / 8.0)), 1.0 / 128.0);
    float rcpDirMin = 1.0 / (min(abs(dir.x), abs(dir.y)) + dirReduce);
    dir = clamp(dir * rcpDirMin, vec2(-8.0), vec2(8.0)) * uInvRes;

    vec3 rgbA = 0.5 * (
        EvalTonemapped(uv + dir * (1.0 / 3.0 - 0.5)) +
        EvalTonemapped(uv + dir * (2.0 / 3.0 - 0.5))
    );
    vec3 rgbB = rgbA * 0.5 + 0.25 * (
        EvalTonemapped(uv + dir * -0.5) +
        EvalTonemapped(uv + dir *  0.5)
    );

    float lumaB = RgbLuma(rgbB);
    if (lumaB < lumaMin || lumaB > lumaMax) {
        return rgbA;
    }
    return rgbB;
}

void main() {
    vec3 finalColor = ApplyFXAA(vUV);

    // Dithering triangolare finale: elimina il banding nei gradienti del cielo (target RGBA8)
    float n1 = IGN(gl_FragCoord.xy);
    float n2 = IGN(gl_FragCoord.xy + vec2(5.588238, 5.588238));
    finalColor += (n1 + n2 - 1.0) / 255.0;

    FragColor = vec4(finalColor, 1.0);
}
