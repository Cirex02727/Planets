#type vertex
#version 450 core

layout(location = 0) in vec3 aPos;
layout(location = 2) in vec4 iRelPosAndScale;   // xyz = camera-relative pos, w = scale
layout(location = 3) in vec4 iUpNormalAndYaw;   // xyz = surface normal, w = yaw radians

uniform mat4 uLightViewProj;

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
    gl_Position = uLightViewProj * vec4(worldRelPos, 1.0);
}

#type fragment
#version 450 core

void main() {
    // Depth-only pass
}
