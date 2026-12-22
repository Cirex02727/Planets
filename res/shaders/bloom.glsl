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

uniform sampler2D uSource;   // sorgente della passata
uniform sampler2D uPrev;     // esposizione precedente (1x1) - solo mode 3
uniform vec2  uTexelSize;    // 1 / dimensione della SORGENTE
uniform int   uMode;         // 0 = prefilter (Karis), 1 = downsample, 2 = upsample, 3 = auto-esposizione
uniform float uBloomRadius;
uniform float uDeltaTime;
uniform float uKey;          // grigio medio target
uniform float uExpMin;
uniform float uExpMax;
uniform int   uGrid;         // lato della griglia di campioni per l'auto-esposizione (8 = livello bloom, 12 = HDR diretto)

vec3 S(vec2 uv) { return min(texture(uSource, uv).rgb, vec3(64.0)); }
float Luma(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }

vec3 Downsample13(vec2 uv, vec2 t) {
    vec3 a = S(uv + t * vec2(-2.0,  2.0));
    vec3 b = S(uv + t * vec2( 0.0,  2.0));
    vec3 c = S(uv + t * vec2( 2.0,  2.0));
    vec3 d = S(uv + t * vec2(-2.0,  0.0));
    vec3 e = S(uv);
    vec3 f = S(uv + t * vec2( 2.0,  0.0));
    vec3 g = S(uv + t * vec2(-2.0, -2.0));
    vec3 h = S(uv + t * vec2( 0.0, -2.0));
    vec3 i = S(uv + t * vec2( 2.0, -2.0));
    vec3 j = S(uv + t * vec2(-1.0,  1.0));
    vec3 k = S(uv + t * vec2( 1.0,  1.0));
    vec3 l = S(uv + t * vec2(-1.0, -1.0));
    vec3 m = S(uv + t * vec2( 1.0, -1.0));
    return e * 0.125 + (a + c + g + i) * 0.03125 + (b + d + f + h) * 0.0625 + (j + k + l + m) * 0.125;
}

// Prima passata: media di Karis (sopprime i fireflies del disco solare) sui 5 gruppi del filtro 13-tap
vec3 Prefilter13(vec2 uv, vec2 t) {
    vec3 a = S(uv + t * vec2(-2.0,  2.0));
    vec3 b = S(uv + t * vec2( 0.0,  2.0));
    vec3 c = S(uv + t * vec2( 2.0,  2.0));
    vec3 d = S(uv + t * vec2(-2.0,  0.0));
    vec3 e = S(uv);
    vec3 f = S(uv + t * vec2( 2.0,  0.0));
    vec3 g = S(uv + t * vec2(-2.0, -2.0));
    vec3 h = S(uv + t * vec2( 0.0, -2.0));
    vec3 i = S(uv + t * vec2( 2.0, -2.0));
    vec3 j = S(uv + t * vec2(-1.0,  1.0));
    vec3 k = S(uv + t * vec2( 1.0,  1.0));
    vec3 l = S(uv + t * vec2(-1.0, -1.0));
    vec3 m = S(uv + t * vec2( 1.0, -1.0));

    vec3 g0 = (a + b + d + e) * 0.25;
    vec3 g1 = (b + c + e + f) * 0.25;
    vec3 g2 = (d + e + g + h) * 0.25;
    vec3 g3 = (e + f + h + i) * 0.25;
    vec3 g4 = (j + k + l + m) * 0.25;

    float w0 = 0.125 / (1.0 + Luma(g0));
    float w1 = 0.125 / (1.0 + Luma(g1));
    float w2 = 0.125 / (1.0 + Luma(g2));
    float w3 = 0.125 / (1.0 + Luma(g3));
    float w4 = 0.500 / (1.0 + Luma(g4));
    return (g0 * w0 + g1 * w1 + g2 * w2 + g3 * w3 + g4 * w4) / (w0 + w1 + w2 + w3 + w4);
}

vec3 UpsampleTent(vec2 uv, vec2 t) {
    vec2 r = t * uBloomRadius;
    vec3 s  = texture(uSource, uv + r * vec2(-1.0,  1.0)).rgb;
    s += texture(uSource, uv + r * vec2( 0.0,  1.0)).rgb * 2.0;
    s += texture(uSource, uv + r * vec2( 1.0,  1.0)).rgb;
    s += texture(uSource, uv + r * vec2(-1.0,  0.0)).rgb * 2.0;
    s += texture(uSource, uv).rgb * 4.0;
    s += texture(uSource, uv + r * vec2( 1.0,  0.0)).rgb * 2.0;
    s += texture(uSource, uv + r * vec2(-1.0, -1.0)).rgb;
    s += texture(uSource, uv + r * vec2( 0.0, -1.0)).rgb * 2.0;
    s += texture(uSource, uv + r * vec2( 1.0, -1.0)).rgb;
    return s * (1.0 / 16.0);
}

void main() {
    if (uMode == 0) {
        FragColor = vec4(Prefilter13(vUV, uTexelSize), 1.0);
    } else if (uMode == 1) {
        FragColor = vec4(Downsample13(vUV, uTexelSize), 1.0);
    } else if (uMode == 2) {
        FragColor = vec4(UpsampleTent(vUV, uTexelSize), 1.0);
    } else {
        // Luminanza media logaritmica (pesata verso il centro) sul livello piu' piccolo della catena bloom
        float sumLog = 0.0;
        float sumW = 0.0;
        float gridF = float(uGrid);
        for (int y = 0; y < uGrid; ++y) {
            for (int x = 0; x < uGrid; ++x) {
                vec2 uv = (vec2(float(x), float(y)) + 0.5) / gridF;
                float w = 1.0 - 0.6 * length(uv - 0.5) * 1.414;
                float lum = Luma(min(texture(uSource, uv).rgb, vec3(64.0)));
                sumLog += w * log2(lum + 1e-4);
                sumW += w;
            }
        }
        float avgLum = exp2(sumLog / sumW);
        float target = clamp(uKey / max(avgLum, 1e-4), uExpMin, uExpMax);

        float prev = texelFetch(uPrev, ivec2(0), 0).r;
        // Adattamento: verso il buio piu' lento (occhio), verso la luce piu' rapido
        float speed = (target > prev) ? 0.8 : 2.5;
        float cur = mix(prev, target, 1.0 - exp(-uDeltaTime * speed));
        FragColor = vec4(cur, avgLum, 0.0, 1.0);
    }
}
