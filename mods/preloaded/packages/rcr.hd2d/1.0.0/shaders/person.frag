in vec3 world;
in vec2 cell_at;
uniform sampler2D cells;          // colour (sRGB bytes), coverage
uniform sampler2D shapes;         // normal
uniform int pass, show;
uniform float rim;
layout(location = 0) out vec4 color;
layout(location = 1) out vec4 surface;
vec3 linear(vec3 c) { return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(0.04045, c)); }
void main() {
    vec2 p = cell_at - 0.5, i = floor(p), f = p - i, w = max(fwidth(cell_at), vec2(1e-4));
    f = clamp((f - 0.5) / w + 0.5, 0.0, 1.0);
    vec4 sum = vec4(0);
    for (int k = 0; k < 4; ++k) {
        vec2 s = vec2(k & 1, k >> 1);
        vec4 t = texelFetch(cells, ivec2(i + s), 0);
        vec2 m = mix(1.0 - f, f, s);
        sum += vec4(linear(t.rgb) * t.a, t.a) * m.x * m.y;
    }
    if (pass == 1) { if (texelFetch(cells, ivec2(floor(cell_at)), 0).a < 0.5) discard; return; }
    if (sum.a < 0.02) discard;
    vec3 base = sum.rgb / sum.a;
    vec3 n = normalize(texture(shapes, cell_at / vec2(textureSize(shapes, 0))).xyz * 2.0 - 1.0);
    float shade = sunlight(world + sun_dir * 3.0, vec3(0));
    float facing_sun = max((dot(n, sun_dir) + 0.35) / 1.35, 0.0);
    vec3 lit = mix(bounce_color, sky_color, clamp(n.y * 0.5 + 0.55, 0.0, 1.0)) + sun_color * facing_sun * shade + lamplight(world, n, 0.5);
    lit = max(lit, vec3(0.42) * (0.4 + 0.6 * lit / max(luma(lit), 0.01)));      // nobody disappears in the dark
    if (show == 3) base = vec3(0.6);
    vec3 c = base * lit;
    float edge = pow(clamp(1.0 + n.z, 0.0, 1.0), 2.0);
    c += sun_color * shade * edge * max(dot(n, sun_dir), 0.0) * rim * (0.15 + base);
    color = vec4(haze(c, world), 1.0) * sum.a;
    surface = vec4(n * 0.5 + 0.5, 1.0) * sum.a;
}
