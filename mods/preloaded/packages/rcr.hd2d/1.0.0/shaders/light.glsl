// Shared by the scenery and the people.
uniform vec3 sun_dir, sun_color, sky_color, bounce_color, fog_color;
uniform vec4 fog;                 // density, where it starts, height falloff, wetness
uniform mat4 sun_matrix;
uniform sampler2DShadow shadow_map;
uniform vec4 shadow;              // texel size, softness in texels, taps, strength
uniform vec4 lamp[8];             // x, height, z, reach
uniform vec3 lamp_color[8];
uniform int lamps;
uniform float shade;               // trees and wires outside the picture: how much of the sun they take
const vec2 TAP[12] = vec2[](vec2(-.326,-.406), vec2(-.840,-.074), vec2(-.696,.457), vec2(-.203,.621), vec2(.962,-.195), vec2(.473,-.480),
                            vec2(.519,.767), vec2(.185,-.893), vec2(.507,.064), vec2(.896,.412), vec2(-.322,-.933), vec2(-.792,-.598));
// Where the same ray would meet the ground, so the shade falls over walls and people alike.
float tree_shade(vec3 p) {
    vec2 q = p.xz - sun_dir.xz * p.y / max(sun_dir.y, 0.2);
    q.x += sin(view.w * 0.55 + q.y * 0.03) * 1.6 + sin(view.w * 1.3 + q.x * 0.05) * 0.7;
    float crowd = smoothstep(0.40, 0.62, clouds(q * vec2(0.0085, 0.017) + 21.0));
    float leaves = smoothstep(0.30, 0.66, noise(q * vec2(0.105, 0.19)) * 0.62 + noise(q * vec2(0.27, 0.45) + 5.0) * 0.38);
    return 1.0 - shade * crowd * mix(0.55, 1.0, leaves);
}
float sunlight(vec3 p, vec3 n) {
    vec4 s = sun_matrix * vec4(p + n * 0.9 + sun_dir * 0.5, 1.0);
    vec3 c = s.xyz * 0.5 + 0.5;
    float open = shade > 0.0 ? tree_shade(p) : 1.0;
    if (c.z >= 1.0 || any(lessThan(c.xy, vec2(0.002))) || any(greaterThan(c.xy, vec2(0.998)))) return open;
    float sum = 0.0;
    int n_taps = int(shadow.z);
    for (int i = 0; i < n_taps; ++i) sum += texture(shadow_map, vec3(c.xy + TAP[i] * shadow.x * shadow.y, c.z));
    return mix(1.0, sum / float(n_taps), shadow.w) * open;
}
vec3 lamplight(vec3 p, vec3 n, float wrap) {
    vec3 sum = vec3(0);
    for (int i = 0; i < lamps; ++i) {
        vec3 d = lamp[i].xyz - p;
        float far = length(d), fade = clamp(1.0 - far / lamp[i].w, 0.0, 1.0);
        sum += lamp_color[i] * fade * fade * max((dot(n, d / max(far, 0.1)) + wrap) / (1.0 + wrap), 0.0);
    }
    return sum;
}
vec3 haze(vec3 c, vec3 p) {
    float amount = 1.0 - exp(-max(p.z - fog.y, 0.0) * fog.x * exp(-max(p.y, 0.0) * fog.z));
    return mix(c, fog_color, amount);
}
