in vec2 uv;
uniform vec3 sky_top, sky_low, sun_color, sun_dir, cloud_color;
uniform vec4 sky;                 // amount of cloud, stars, where the horizon is (line), glow
uniform int pass;
uniform int owns;                 // the game's own sky, line by line from line 32; 0: the painted one
uniform vec3 own[48];
layout(location = 0) out vec4 color;
layout(location = 1) out vec4 surface;
void main() {
    float line = uv.y * 240.0;
    if (pass == 2) line = 2.0 * 124.0 - line;
    float up = clamp((sky.z - line) / sky.z, 0.0, 1.0);
    float wide = view.x * 0.12 * view.z + uv.x * view.y;                    // it hardly moves with the street
    vec3 c = mix(sky_low, sky_top, pow(up, 0.75));
    if (owns > 0) {
        color = vec4(own[clamp(int(floor(line)) - 32, 0, owns - 1)] * mix(1.03, 0.86, up), 1.0);
        surface = vec4(0.5, 0.5, 0.0, 0.0);
        return;
    }
    float side = uv.x * 2.0 - 1.0, sun_side = sign(sun_dir.x);
    c += sun_color * sky.w * exp(-up * 3.2) * (0.35 + 0.65 * clamp(side * sun_side * 0.5 + 0.5, 0.0, 1.0));
    // clouds made of dots, like everything else
    vec2 q = floor(vec2(wide + view.w * 0.9, line) / 2.0) * 2.0;
    float band = clouds(q * vec2(0.013, 0.050) + 11.0), d = smoothstep(0.52 - sky.x * 0.22, 0.62 - sky.x * 0.18, band);
    float under = clouds((q + vec2(0, 5)) * vec2(0.013, 0.050) + 11.0);
    c = mix(c, cloud_color * mix(0.72, 1.08, clamp((band - under) * 9.0 + 0.5, 0.0, 1.0)), d * 0.75 * min(sky.x * 1.6, 1.0));
    if (sky.y > 0.0) {
        vec2 s = floor(vec2(wide, line) / 1.5);
        c += step(0.9965, hash(s)) * sky.y * (0.5 + 0.5 * sin(view.w * 1.7 + hash(s + 3.0) * 40.0)) * up * (1.0 - d);
    }
    color = vec4(c, 1.0);
    surface = vec4(0.5, 0.5, 0.0, 0.0);
}
