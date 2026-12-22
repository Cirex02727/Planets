#type vertex
#version 450 core
#extension GL_ARB_shader_draw_parameters : require

layout(location = 0) in vec3 aLocalPosNorm; // [0..1] nel chunk

struct ChunkGPUData {
    vec4 offsetAndScale; // xyz = minCorner relative to camera, w = worldSize
    uint lod;
    uint transitionMask;
    uint _pad0;
    uint _pad1;
};

layout(std430, binding = 0) readonly buffer ChunkBuffer {
    ChunkGPUData chunks[];
};

uniform mat4 uLightViewProj;

void main() {
    ChunkGPUData data = chunks[gl_BaseInstanceARB];
    vec3 worldRelPos = data.offsetAndScale.xyz + aLocalPosNorm * data.offsetAndScale.w;
    gl_Position = uLightViewProj * vec4(worldRelPos, 1.0);
}

#type fragment
#version 450 core

void main() {
    // Depth-only pass: la profondità viene scritta automaticamente nel GL_TEXTURE_2D_ARRAY
}
