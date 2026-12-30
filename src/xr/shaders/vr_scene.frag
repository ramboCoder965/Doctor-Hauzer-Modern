#version 450

layout(binding = 0) uniform sampler2D gameTex;

layout(push_constant) uniform PushConstants {
    mat4 mvp;
    vec4 lightPosAndIntensity; // xyz = 6DoF lantern pos, w = dynamic light strength (0..1)
    vec4 timeAndParams;        // x = time_sec, y = ambient_level, z = vignette, w = unused
} pc;

layout(location = 0) in vec3 inWorldPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUV;
layout(location = 3) in float inMaterial;

layout(location = 0) out vec4 outColor;

void main() {
    float t = pc.timeAndParams.x;
    float dynLight = pc.lightPosAndIntensity.w;
    vec3 lightPos = pc.lightPosAndIntensity.xyz;

    // Subtle organic lantern flicker for Doctor Hauzer's mansion atmosphere.
    float flicker = 0.94 + 0.06 * sin(t * 7.3) * cos(t * 11.1);
    vec3 toLight = lightPos - inWorldPos;
    float dist = length(toLight);
    vec3 L = toLight / max(dist, 0.001);
    vec3 N = normalize(inNormal);
    float ndotl = max(dot(N, L), 0.0);
    float atten = 1.0 / (1.0 + 0.14 * dist * dist);

    if (inMaterial < 0.5) {
        // 3D curved game portal surface.
        vec3 tex = texture(gameTex, inUV).rgb;
        if (dynLight > 0.01) {
            // Subtle warm lantern rim/fill + depth contrast without crushing dark scenes.
            vec3 warm = vec3(1.06, 0.99, 0.90);
            float boost = mix(1.0, 0.86 + 0.34 * ndotl * atten * flicker, dynLight);
            tex = tex * mix(vec3(1.0), warm, dynLight * 0.35) * boost;
        }
        // Subtle edge frame glow around the 3D screen border.
        vec2 edge = min(inUV, 1.0 - inUV);
        float border = smoothstep(0.0, 0.012, min(edge.x, edge.y));
        vec3 frameCol = vec3(0.18, 0.14, 0.09) * (0.4 + 0.6 * ndotl * atten);
        outColor = vec4(mix(frameCol, tex, border), 1.0);
    } else {
        // 3D Gothic Mansion VR surroundings (stone floor tiles + atmospheric columns).
        vec2 tile = abs(fract(inUV * 6.0) - 0.5);
        float mortar = smoothstep(0.46, 0.49, max(tile.x, tile.y));
        vec3 stone = mix(vec3(0.09, 0.085, 0.10), vec3(0.035, 0.032, 0.04), mortar);

        vec3 lanternColor = vec3(1.0, 0.76, 0.45) * flicker;
        vec3 lit = stone * (0.18 + 1.35 * ndotl * atten * dynLight) * mix(vec3(0.75, 0.8, 0.9), lanternColor, dynLight);

        // Distance fog into deep mansion darkness.
        float fog = exp(-0.045 * dist * dist);
        vec3 fogColor = vec3(0.015, 0.014, 0.022);
        outColor = vec4(mix(fogColor, lit, fog), 1.0);
    }
}
