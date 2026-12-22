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
out vec4 FragColor;

uniform sampler2D uDepthTex;
uniform sampler2D uAoTex;
uniform float uStrength; // Es. 0.72 (forte in cavita', naturale all'aperto)

void main() {
    // Non toccare mai i pixel di cielo/spazio (Reverse-Z infinito: depth == 0.0)
    float hwDepth = texelFetch(uDepthTex, ivec2(gl_FragCoord.xy), 0).r;
    if (hwDepth <= 0.0) {
        FragColor = vec4(1.0);
        return;
    }

    float ao = texture(uAoTex, vUv).r;
    float factor = mix(1.0, ao, uStrength);
    FragColor = vec4(vec3(factor), 1.0);
}
