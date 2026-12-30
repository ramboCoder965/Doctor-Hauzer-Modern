#version 450

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUV;
layout(location = 3) in float inMaterial; // 0.0 = game surface, 1.0 = 3D mansion environment

layout(push_constant) uniform PushConstants {
    mat4 mvp;
    vec4 lightPosAndIntensity; // xyz = 6DoF lantern pos, w = dynamic light strength (0..1)
    vec4 timeAndParams;        // x = time_sec, y = ambient_level, z = vignette, w = unused
} pc;

layout(location = 0) out vec3 outWorldPos;
layout(location = 1) out vec3 outNormal;
layout(location = 2) out vec2 outUV;
layout(location = 3) out float outMaterial;

void main() {
    gl_Position = pc.mvp * vec4(inPos, 1.0);
    outWorldPos = inPos;
    outNormal = inNormal;
    outUV = inUV;
    outMaterial = inMaterial;
}
