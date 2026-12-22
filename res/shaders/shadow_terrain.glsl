#type vertex
#version 450 core
#extension GL_ARB_shader_draw_parameters : require

layout(location = 0) in vec3 aLocalPosNorm; // [0..1] nel chunk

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

uniform mat4 uLightViewProj;
uniform dvec3 uPlanetWorldPos;  // posizione del pianeta nel mondo (doubles)
uniform dvec3 uCameraPos;       // posizione della camera nel mondo (doubles)

void main() {
    ChunkGPUData data = chunks[gl_BaseInstanceARB];
    
    // Ricalcola la posizione camera-relative in double (invariante 1: floating origin)
    dvec3 worldPos = uPlanetWorldPos + data.localCenter;
    dvec3 relCenterD = worldPos - uCameraPos;
    vec3 relCenter = vec3(relCenterD);
    
    // Min corner del chunk (camera-relative, float)
    vec3 relMinCorner = relCenter - vec3(data.worldSize * 0.5);
    vec3 worldRelPos = relMinCorner + aLocalPosNorm * data.worldSize;
    
    gl_Position = uLightViewProj * vec4(worldRelPos, 1.0);
}

#type fragment
#version 450 core

void main() {
    // Depth-only pass: la profondità viene scritta automaticamente nel GL_TEXTURE_2D_ARRAY
}
