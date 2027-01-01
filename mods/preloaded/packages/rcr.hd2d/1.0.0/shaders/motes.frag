in vec2 k;
in float shine;
flat in int leaf;
in vec3 world;
uniform vec3 leaf_color;
layout(location = 0) out vec4 color;
layout(location = 1) out vec4 surface;
void main() {
    float sun = sunlight(world, vec3(0));
    surface = vec4(0);
    if (leaf == 2) { color = vec4((sky_color + sun_color) * 0.30 * shine * (1.0 - abs(k.x)) * (0.5 - 0.5 * k.y), 0.0); return; }
    if (leaf == 3) { float d = length(k); color = vec4((sky_color + sun_color) * 0.35 * shine * smoothstep(0.55, 0.85, d) * smoothstep(1.0, 0.85, d), 0.0); return; }
    if (leaf == 1) {
        if (abs(k.x) + abs(k.y) > 1.1) discard;
        color = vec4(leaf_color * (sky_color + sun_color * sun * 0.8), 1.0);
        return;
    }
    float a = exp(-dot(k, k) * 2.5) * shine * sun;
    color = vec4(sun_color * a * 0.30, 0.0);
}
