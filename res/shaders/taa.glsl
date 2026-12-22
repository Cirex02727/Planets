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

uniform sampler2D uCurrentColor;  // HDR frame corrente (jitterato)
uniform sampler2D uHistoryColor;  // HDR frame storico accumulato
uniform sampler2D uDepthTex;      // Reverse-Z depth infinito

uniform mat4  uInvCurrUnjitteredVP; // Inversa di (Proj_unjittered * View_curr)
uniform mat4  uPrevUnjitteredVP;    // (Proj_unjittered * View_prev)
uniform vec3  uCamDelta;            // vec3(currCamPosD - prevCamPosD) calcolato in double su CPU
uniform vec2  uJitterUV;            // Jitter corrente in spazio UV [dx/W, dy/H]
uniform vec2  uInvRes;              // (1.0 / W, 1.0 / H)
uniform int   uFirstFrame;          // 1 = reset storia (teletrasporto / resize / attivazione)

// Conversione RGB <-> YCoCg per variance/AABB clipping senza shift cromatici
vec3 RGBToYCoCg(vec3 c) {
    float y  = dot(c, vec3(0.25, 0.50, 0.25));
    float co = dot(c, vec3(0.50, 0.00, -0.50));
    float cg = dot(c, vec3(-0.25, 0.50, -0.25));
    return vec3(y, co, cg);
}

vec3 YCoCgToRGB(vec3 c) {
    float tmp = c.x - c.z;
    return vec3(tmp + c.y, c.x + c.z, tmp - c.y);
}

// Reinhard percettivo temporaneo per evitare che singoli pixel HDR ultra-luminosi (stelle/speculari) dominino il blend
vec3 ToneWeight(vec3 c) {
    float luma = dot(c, vec3(0.2126, 0.7152, 0.0722));
    return c / (1.0 + luma);
}

vec3 UntoneWeight(vec3 c) {
    float luma = dot(c, vec3(0.2126, 0.7152, 0.0722));
    return c / max(1.0 - luma, 1e-4);
}

void main() {
    // Campiona il colore corrente compensando il sub-pixel jitter
    vec2 unjitteredUV = clamp(vUV - uJitterUV, vec2(0.0005), vec2(0.9995));
    vec3 currRGB = max(texture(uCurrentColor, unjitteredUV).rgb, vec3(0.0));

    if (uFirstFrame != 0) {
        FragColor = vec4(currRGB, 1.0);
        return;
    }

    // Ricostruzione posizione relativa alla camera corrente dal depth buffer Reverse-Z infinito
    float hwDepth = texture(uDepthTex, vUV).r;
    vec2 ndc = vUV * 2.0 - 1.0;

    vec3 prevRelPos;
    if (hwDepth > 0.0) {
        // Geometria: ricostruisci punto 3D relativo alla camera corrente e trasla di uCamDelta
        vec4 worldH = uInvCurrUnjitteredVP * vec4(ndc, hwDepth, 1.0);
        vec3 currRelPos = worldH.xyz / max(abs(worldH.w), 1e-6);
        prevRelPos = currRelPos + uCamDelta;
    } else {
        // Sfondo infinito (stelle/cielo): dipende solo dalla rotazione della camera
        vec4 farH = uInvCurrUnjitteredVP * vec4(ndc, 0.0, 1.0);
        prevRelPos = normalize(farH.xyz / max(abs(farH.w), 1e-6)) * 10000.0;
    }

    vec4 prevClip = uPrevUnjitteredVP * vec4(prevRelPos, 1.0);
    if (prevClip.w <= 1e-5) {
        FragColor = vec4(currRGB, 1.0);
        return;
    }

    vec2 prevUV = (prevClip.xy / prevClip.w) * 0.5 + 0.5;
    if (prevUV.x <= 0.001 || prevUV.x >= 0.999 || prevUV.y <= 0.001 || prevUV.y >= 0.999) {
        FragColor = vec4(currRGB, 1.0);
        return;
    }

    // Quartiere 3x3 in YCoCg (pesato in luminanza) per clamping anti-ghosting
    vec3 m1 = vec3(0.0);
    vec3 m2 = vec3(0.0);
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            vec2 sUV = clamp(unjitteredUV + vec2(float(x), float(y)) * uInvRes, vec2(0.0005), vec2(0.9995));
            vec3 sCol = RGBToYCoCg(ToneWeight(max(texture(uCurrentColor, sUV).rgb, vec3(0.0))));
            m1 += sCol;
            m2 += sCol * sCol;
        }
    }

    vec3 mean   = m1 / 9.0;
    vec3 stdDev = sqrt(max(m2 / 9.0 - mean * mean, vec3(0.0)));
    float gamma = 1.15;
    vec3 boxMin = mean - gamma * stdDev;
    vec3 boxMax = mean + gamma * stdDev;

    vec3 histRGB = max(texture(uHistoryColor, prevUV).rgb, vec3(0.0));
    vec3 histYCoCg = RGBToYCoCg(ToneWeight(histRGB));
    histYCoCg = clamp(histYCoCg, boxMin, boxMax);

    vec3 clampedHistRGB = UntoneWeight(YCoCgToRGB(histYCoCg));

    // Riduce leggermente il peso storico durante movimenti rapidi della camera per massima nitidezza
    float velocityPixels = length((prevUV - vUV) / uInvRes);
    float blendAlpha = mix(0.90, 0.72, clamp(velocityPixels * 0.08, 0.0, 1.0));

    vec3 resolved = mix(currRGB, clampedHistRGB, blendAlpha);
    FragColor = vec4(max(resolved, vec3(0.0)), 1.0);
}
