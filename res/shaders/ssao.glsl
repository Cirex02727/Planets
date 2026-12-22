#type vertex
#version 450 core

out vec2 vUv;

void main() {
    vec2 pos = vec2((gl_VertexID == 1) ? 3.0 : -1.0,
                    (gl_VertexID == 2) ? 3.0 : -1.0);
    vUv = pos * 0.5 + 0.5;
    gl_Position = vec4(pos, 0.0, 1.0);
}

#type fragment
#version 450 core

in vec2 vUv;
out float FragAO;

uniform sampler2D uDepthTex;
uniform sampler2D uAoSource;

uniform int   uMode;        // 0 = Raw GTAO/SSAO, 1 = Bilateral Blur H, 2 = Bilateral Blur V
uniform int   uQuality;     // 1 = Low (4 dir x 2 steps), 2 = High (6 dir x 3 steps)
uniform float uNearClip;
uniform vec2  uFocalLen;    // (proj[0][0], proj[1][1])
uniform vec2  uInvRes;      // (1.0 / width, 1.0 / height)

const float PI = 3.14159265359;

// Interleaved Gradient Noise per rotazione per-pixel senza banding
float IGN(vec2 p) {
    return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
}

// Ricostruisce posizione in View-Space (Z negativo davanti alla camera) da UV + Reverse-Z infinito
vec3 ReconstructViewPos(vec2 uv, float hwDepth) {
    float zDist = uNearClip / max(hwDepth, 1e-7);
    vec2 ndc = uv * 2.0 - 1.0;
    return vec3((ndc.x / uFocalLen.x) * zDist,
                (ndc.y / uFocalLen.y) * zDist,
                -zDist);
}

// Ricostruzione normale di alta qualita' dalle differenze finite di depth minime (evita artefatti ai bordi)
vec3 ReconstructViewNormal(vec2 uv, vec3 P) {
    vec2 dx = vec2(uInvRes.x, 0.0);
    vec2 dy = vec2(0.0, uInvRes.y);

    float dL = texture(uDepthTex, uv - dx).r;
    float dR = texture(uDepthTex, uv + dx).r;
    float dD = texture(uDepthTex, uv - dy).r;
    float dU = texture(uDepthTex, uv + dy).r;

    vec3 pL = (dL > 0.0) ? ReconstructViewPos(uv - dx, dL) : P;
    vec3 pR = (dR > 0.0) ? ReconstructViewPos(uv + dx, dR) : P;
    vec3 pD = (dD > 0.0) ? ReconstructViewPos(uv - dy, dD) : P;
    vec3 pU = (dU > 0.0) ? ReconstructViewPos(uv + dy, dU) : P;

    vec3 dPdx = (abs(pR.z - P.z) < abs(P.z - pL.z)) ? (pR - P) : (P - pL);
    vec3 dPdy = (abs(pU.z - P.z) < abs(P.z - pD.z)) ? (pU - P) : (P - pD);

    vec3 n = cross(dPdx, dPdy);
    float len = length(n);
    return (len > 1e-6) ? (n / len) : vec3(0.0, 0.0, 1.0);
}

float ComputeGTAO(vec2 uv) {
    float hwDepth = texture(uDepthTex, uv).r;
    if (hwDepth <= 0.0) return 1.0; // Sfondo cielo/spazio: nessuna occlusione

    vec3 P = ReconstructViewPos(uv, hwDepth);
    float viewDist = -P.z;

    // Dissolvenza sopra gli 80 m (Astroneer look: pulito in distanza, profondo da vicino e in grotta)
    float distFade = 1.0 - smoothstep(75.0, 220.0, viewDist);
    if (distFade <= 0.001) return 1.0;

    vec3 N = ReconstructViewNormal(uv, P);
    vec3 V = normalize(-P);

    // Raggio mondiale adattivo (1.6 m da vicino, leggermente piu' ampio a media distanza)
    float worldRadius = clamp(1.35 + viewDist * 0.015, 1.35, 3.2);
    vec2 screenRadius = (worldRadius * uFocalLen) / max(viewDist, 0.25);
    screenRadius = clamp(screenRadius, vec2(uInvRes * 2.0), vec2(0.14));

    int numDirs  = (uQuality >= 2) ? 6 : 4;
    int numSteps = (uQuality >= 2) ? 3 : 2;

    float jitterAngle = IGN(gl_FragCoord.xy) * PI;
    float jitterStep  = fract(IGN(gl_FragCoord.xy + 17.3) * 1.6180339);

    float visibility = 0.0;

    for (int d = 0; d < numDirs; ++d) {
        float angle = jitterAngle + (float(d) / float(numDirs)) * PI;
        vec2 dir = vec2(cos(angle), sin(angle));

        // Cerca l'angolo d'orizzonte massimo su entrambi i lati (+dir e -dir)
        float maxHorizonPos = -1.0;
        float maxHorizonNeg = -1.0;

        for (int s = 0; s < numSteps; ++s) {
            float stepFrac = (float(s) + 0.35 + 0.55 * jitterStep) / float(numSteps);
            vec2 offset = dir * screenRadius * stepFrac;

            // Lato +dir
            vec2 uvPos = clamp(uv + offset, vec2(0.001), vec2(0.999));
            float dPos = texture(uDepthTex, uvPos).r;
            if (dPos > 0.0) {
                vec3 sPos = ReconstructViewPos(uvPos, dPos);
                vec3 diff = sPos - P;
                float dist = length(diff);
                if (dist > 0.03 && dist < worldRadius * 1.45) {
                    float falloff = 1.0 - smoothstep(worldRadius * 0.45, worldRadius * 1.45, dist);
                    float cosH = dot(diff / dist, V);
                    maxHorizonPos = max(maxHorizonPos, mix(-1.0, cosH, falloff));
                }
            }

            // Lato -dir
            vec2 uvNeg = clamp(uv - offset, vec2(0.001), vec2(0.999));
            float dNeg = texture(uDepthTex, uvNeg).r;
            if (dNeg > 0.0) {
                vec3 sNeg = ReconstructViewPos(uvNeg, dNeg);
                vec3 diff = sNeg - P;
                float dist = length(diff);
                if (dist > 0.03 && dist < worldRadius * 1.45) {
                    float falloff = 1.0 - smoothstep(worldRadius * 0.45, worldRadius * 1.45, dist);
                    float cosH = dot(diff / dist, V);
                    maxHorizonNeg = max(maxHorizonNeg, mix(-1.0, cosH, falloff));
                }
            }
        }

        // Proietta N sul piano definito da V e dalla direzione di campionamento
        vec3 sliceDir = normalize(vec3(dir, 0.0));
        vec3 orthoDir = sliceDir - V * dot(sliceDir, V);
        float orthoLen = length(orthoDir);
        vec3 projN = N;
        if (orthoLen > 1e-4) {
            vec3 planeN = cross(V, orthoDir / orthoLen);
            projN = N - planeN * dot(N, planeN);
        }
        float projNLen = max(length(projN), 1e-4);
        projN /= projNLen;

        float cosGamma = clamp(dot(projN, V), -1.0, 1.0);
        float gamma = acos(cosGamma);

        float h1 = acos(clamp(maxHorizonPos, -1.0, 1.0));
        float h2 = acos(clamp(maxHorizonNeg, -1.0, 1.0));

        // Clampa agli angoli dell'emisfero della superficie
        h1 = min(h1, gamma + PI * 0.5);
        h2 = min(h2, PI * 0.5 - gamma);

        float dirVis = 0.25 * (
            (-cos(2.0 * h1 - gamma) + cosGamma + 2.0 * h1 * sin(gamma)) +
            (-cos(2.0 * h2 + gamma) + cosGamma + 2.0 * h2 * sin(gamma))
        );
        visibility += clamp(dirVis, 0.0, 1.0) * projNLen;
    }

    float ao = clamp(visibility / float(numDirs), 0.0, 1.0);
    // Contrasto stilizzato Astroneer (morbido su pianure, intenso in cavita'/grotte)
    ao = pow(ao, 1.35);
    return mix(1.0, ao, distFade);
}

float BilateralBlur(vec2 uv, vec2 axis) {
    float centerDepth = texture(uDepthTex, uv).r;
    float centerAO    = texture(uAoSource, uv).r;
    if (centerDepth <= 0.0) return 1.0;

    float centerZ = uNearClip / max(centerDepth, 1e-7);

    const float weights[5] = float[5](0.227027, 0.1945946, 0.1216216, 0.054054, 0.016216);
    float sumAO = centerAO * weights[0];
    float sumW  = weights[0];

    for (int i = -4; i <= 4; ++i) {
        if (i == 0) continue;
        vec2 sampleUv = clamp(uv + axis * float(i), vec2(0.001), vec2(0.999));
        float sDepth = texture(uDepthTex, sampleUv).r;
        if (sDepth <= 0.0) continue;

        float sZ = uNearClip / max(sDepth, 1e-7);
        float zDiff = abs(sZ - centerZ) / max(centerZ * 0.06, 0.15);
        float edgeW = exp(-zDiff * zDiff * 2.5);

        float w = weights[abs(i)] * edgeW;
        sumAO += texture(uAoSource, sampleUv).r * w;
        sumW  += w;
    }

    return sumAO / max(sumW, 1e-5);
}

void main() {
    if (uMode == 0) {
        FragAO = ComputeGTAO(vUv);
    } else if (uMode == 1) {
        FragAO = BilateralBlur(vUv, vec2(uInvRes.x, 0.0));
    } else {
        FragAO = BilateralBlur(vUv, vec2(0.0, uInvRes.y));
    }
}
