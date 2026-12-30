#version 450

layout(binding = 0) uniform sampler2D gameTex;

layout(push_constant) uniform PushConstants {
    mat4 mvp;
    vec4 lightPosAndIntensity; // xyz = 6DoF lantern pos, w = moody lighting enabled (0..1)
    vec4 timeAndParams;        // x = time_sec, y = ambient_level, z = vignette, w = unused
} pc;

layout(location = 0) in vec3 inWorldPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUV;
layout(location = 3) in float inMaterial;

layout(location = 0) out vec4 outColor;

void main() {
    float t = pc.timeAndParams.x;
    float moody = pc.lightPosAndIntensity.w;
    vec3 lightPos = pc.lightPosAndIntensity.xyz;

    // Dual-frequency organic candle/lantern flicker tailored for Doctor Hauzer's mansion.
    float flicker = 0.93 + 0.05 * sin(t * 6.7) * cos(t * 10.9) + 0.02 * sin(t * 19.3);
    vec3 toLight = lightPos - inWorldPos;
    float dist = length(toLight);
    vec3 L = toLight / max(dist, 0.001);
    vec3 N = normalize(inNormal);
    float ndotl = max(dot(N, L), 0.0);
    float atten = 1.0 / (1.0 + 0.12 * dist * dist);

    // Subtle cool gothic moonlight shadow fill + warm amber lantern color.
    vec3 lanternColor = vec3(1.06, 0.86, 0.62) * flicker;
    vec3 moonlightFill = vec3(0.14, 0.19, 0.30);

    if (inMaterial < 0.5) {
        // Live 3D room polygons or curved game portal surface.
        vec3 tex = texture(gameTex, inUV).rgb;

        if (moody > 0.01) {
            // Soft 5-tap highlight bloom on bright areas (candles, lamps, windows).
            vec2 px = vec2(1.0 / 640.0, 1.0 / 480.0);
            vec3 blur = (
                texture(gameTex, inUV + vec2( px.x,  0.0)).rgb +
                texture(gameTex, inUV + vec2(-px.x,  0.0)).rgb +
                texture(gameTex, inUV + vec2( 0.0,  px.y)).rgb +
                texture(gameTex, inUV + vec2( 0.0, -px.y)).rgb
            ) * 0.25;
            float bright = max(0.0, dot(blur, vec3(0.299, 0.587, 0.114)) - 0.62);
            vec3 bloom = blur * bright * 0.65 * vec3(1.08, 0.94, 0.76);

            // 3D normal-shaded lantern illumination + cool moonlight shadow lift.
            float luma = dot(tex, vec3(0.299, 0.587, 0.114));
            float shadowMask = clamp((0.26 - luma) * 2.5, 0.0, 1.0);
            vec3 lit = tex * mix(vec3(0.76, 0.80, 0.90), lanternColor, clamp(0.35 + 0.65 * ndotl * atten, 0.0, 1.0));
            lit = lit * (0.78 + 0.42 * ndotl * atten * flicker) + bloom + moonlightFill * shadowMask * 0.16;

            // Atmospheric mansion depth fog + gentle radial horror vignette.
            float fog = exp(-0.018 * max(dist - 2.2, 0.0) * max(dist - 2.2, 0.0));
            vec3 fogColor = vec3(0.020, 0.022, 0.036);
            vec2 centered = (inUV - 0.5) * 2.0;
            float vig = clamp(1.05 - 0.24 * dot(centered, centered), 0.64, 1.05);

            // Subtle drifting dust-mote shimmer in the lantern light.
            float mote = sin(inWorldPos.x * 11.0 + t * 0.9) * sin(inWorldPos.y * 13.0 - t * 0.7) * sin(inWorldPos.z * 9.0 + t * 0.5);
            float dust = smoothstep(0.86, 0.99, mote) * atten * 0.07;

            tex = mix(tex, mix(fogColor, lit * vig, fog) + lanternColor * dust, moody);
        }

        // Subtle brass/wood frame edge only at the extreme UV border.
        vec2 edge = min(inUV, 1.0 - inUV);
        float border = smoothstep(0.0, 0.010, min(edge.x, edge.y));
        vec3 frameCol = vec3(0.16, 0.12, 0.08) * (0.4 + 0.6 * ndotl * atten);
        outColor = vec4(mix(frameCol, tex, border), 1.0);
    } else {
        // 3D Gothic Mansion VR sanctuary (tiled stone floor + pillars).
        vec2 tile = abs(fract(inUV * 6.0) - 0.5);
        float mortar = smoothstep(0.46, 0.49, max(tile.x, tile.y));
        vec3 stone = mix(vec3(0.09, 0.085, 0.105), vec3(0.032, 0.030, 0.042), mortar);

        vec3 envLight = mix(vec3(0.65, 0.70, 0.80), lanternColor, moody);
        vec3 lit = stone * (0.16 + 1.45 * ndotl * atten * mix(0.4, 1.0, moody)) * envLight
                 + moonlightFill * 0.05 * moody;

        float fog = exp(-0.045 * dist * dist);
        vec3 fogColor = vec3(0.015, 0.016, 0.026);
        outColor = vec4(mix(fogColor, lit, fog), 1.0);
    }
}
