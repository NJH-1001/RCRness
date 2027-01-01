in vec3 world;
in vec2 dot_at;
in vec3 facing;
flat in uint what;
uniform usampler2D canvas;        // colour index, layer
uniform vec3 palette[16];         // linear
uniform vec4 material_a[16];      // grain, its size, bevel, gloss
uniform vec4 material_b[16];
uniform vec4 person[9];           // x, height over the floor, z, 1 if there
uniform sampler2D reflection;
uniform vec2 reflection_size;     // 0: none
uniform int pass, show;
uniform float road;               // where the pavement ends, 0: nowhere
uniform float glow_scale, windows;      // glass shining, rooms with the light on
layout(location = 0) out vec4 color;
layout(location = 1) out vec4 surface;     // normal, how much ambient occlusion shows

uvec2 dot_here(ivec2 at) { return texelFetch(canvas, clamp(at, ivec2(0), textureSize(canvas, 0) - 1), 0).xy; }
// One picture dot is a square with its own colour: sharp, and only its edges are smoothed over one screen pixel.
vec3 dots(vec2 uv, out float light) {
    vec2 p = uv - 0.5, i = floor(p), f = p - i, w = max(fwidth(uv), vec2(1e-4));
    f = clamp((f - 0.5) / w + 0.5, 0.0, 1.0);
    uvec2 mine = dot_here(ivec2(floor(uv)));
    vec3 c[4];
    for (int k = 0; k < 4; ++k) {
        uvec2 d = dot_here(ivec2(i) + ivec2(k & 1, k >> 1));
        c[k] = palette[(d.y == mine.y ? d.x : mine.x) & 15u];
    }
    vec3 sum = mix(mix(c[0], c[1], f.x), mix(c[2], c[3], f.x), f.y);
    light = luma(sum);
    return sum;
}
float bright(vec2 uv, uint layer, float other) {
    uvec2 d = dot_here(ivec2(floor(uv)));
    return d.y == layer ? sqrt(luma(palette[d.x & 15u])) : other;
}
void main() {
    vec4 a = material_a[what], b = material_b[what];
    if (pass == 2 && (world.y < 0.7 || world.y > 105.0)) discard;          // the ground does not mirror itself
    float light;
    vec3 base = dots(dot_at, light);
    vec3 n = normalize(facing), x_axis = vec3(1, 0, 0), up = abs(n.y) > 0.5 ? vec3(0, 0, 1) : vec3(0, 1, 0);
    bool side = abs(n.x) > 0.5;

    // each dot is a small raised tile: light ones stand out, dark ones are grooves
    vec2 size = max(fwidth(dot_at), vec2(1e-4));
    if (a.z > 0.0 && !side) {
        uvec2 mine = dot_here(ivec2(floor(dot_at)));
        float m = sqrt(luma(palette[mine.x & 15u])), e = 0.30;
        float dx = bright(dot_at + vec2(e, 0), mine.y, m) - bright(dot_at - vec2(e, 0), mine.y, m);
        float dy = bright(dot_at + vec2(0, e), mine.y, m) - bright(dot_at - vec2(0, e), mine.y, m);
        float sharp = clamp(1.6 - max(size.x, size.y) * 2.2, 0.0, 1.0);
        n = normalize(n + (-dx * x_axis + dy * up) * a.z * sharp);
    }
    // what the surface is made of, finer than the dots
    int pattern = int(b.x + 0.5);
    vec2 q = dot_at;
    float fine = clamp(1.5 - max(size.x, size.y) * a.y * 1.5, 0.0, 1.0);
    float grain = (noise(q * a.y) - 0.5) * fine + (noise(q * a.y * 0.31 + 17.0) - 0.5) * 0.7;
    float blotch = clouds(q * vec2(0.045, 0.09)) - 0.47;
    if (pattern == 1) {                   // bricks under paint
        vec2 g = q / vec2(8.0, 4.0);
        g.x += 0.5 * mod(floor(g.y), 2.0);
        vec2 f = fract(g), w = size / vec2(8.0, 4.0) + vec2(0.035, 0.07);
        float joint = max(smoothstep(1.0 - w.x, 1.0, f.x) + smoothstep(w.x, 0.0, f.x), smoothstep(1.0 - w.y, 1.0, f.y) + smoothstep(w.y, 0.0, f.y));
        float one = hash(floor(g)) - 0.5;
        base *= 1.0 - 0.20 * clamp(joint, 0.0, 1.0) + 0.10 * one;
        n = normalize(n + vec3(0, 0.18, 0) * (smoothstep(w.y * 2.0, 0.0, f.y) - smoothstep(1.0 - w.y * 2.0, 1.0, f.y)) + x_axis * 0.05 * one);
    } else if (pattern == 2) {            // asphalt: stones, patches, cracks
        float stones = noise(q * 2.6) * noise(q * 3.7 + 5.0);
        float crack = abs(clouds(q * vec2(0.021, 0.05) + 40.0) - 0.47);
        base *= 1.0 + (stones - 0.27) * 0.34 * fine;
        base *= 1.0 - 0.28 * smoothstep(0.0042, 0.0, crack);
        n = normalize(n + vec3(noise(q * 2.1) - 0.5, 0, noise(q * 2.1 + 9.0) - 0.5) * 0.35 * fine);
    } else if (pattern == 3) {            // leaves
        float leaf = noise(q * 1.9 + view.w * 0.25);
        base *= 0.80 + 0.45 * leaf;
        n = normalize(n + vec3(noise(q * 1.3) - 0.5, 0.6 + 0.6 * (noise(q * 1.7 + 3.0) - 0.5), 0) * 1.1);
    } else if (pattern == 4) {            // rain and soot run down a wall
        float run = noise(vec2(q.x * 0.9, q.y * 0.06)) * noise(vec2(q.x * 0.27 + 9.0, q.y * 0.03));
        base *= 1.0 - 0.22 * smoothstep(0.25, 0.75, run);
    }
    if (road > 0.0 && facing.y > 0.5 && world.z < road) {       // before the pavement: kerb, gutter, road
        float ahead = road - world.z, joint = abs(fract(world.x / 24.0) - 0.5) * 24.0;
        float kerb = smoothstep(6.3, 5.9, ahead), lip = smoothstep(4.9, 5.3, ahead) * kerb;
        float line = smoothstep(24.0, 24.4, ahead) * smoothstep(28.0, 27.6, ahead);
        line *= smoothstep(0.30, 0.52, noise(world.xz * vec2(0.9, 1.3)) * 0.5 + noise(world.xz * 0.16) * 0.6);     // worn
        vec3 tar = base * (0.40 + 0.10 * noise(world.xz * vec2(0.05, 0.3)));
        tar *= 1.0 - 0.45 * smoothstep(10.0, 6.0, ahead);                                    // dirt gathers in the gutter
        tar = mix(tar, vec3(0.62, 0.56, 0.38), line * 0.7);
        vec3 stone = base * 1.22 * (1.0 - 0.45 * smoothstep(0.5, 0.2, 12.0 - joint)) * (1.0 - 0.5 * smoothstep(0.35, 0.0, ahead));
        n = normalize(n + vec3(0, -0.5, -0.9) * lip);
        base = mix(tar, stone * (1.0 - 0.35 * lip), kerb);
    }
    vec3 shine = base * b.y * glow_scale;
    if (pattern == 5) {                   // a window: who is still in there?
        vec2 room = floor(q / vec2(9.0, 16.0));
        float on = step(hash(room + 4.0), 0.42);
        vec3 lamp_light = mix(vec3(0.90, 0.38, 0.08), vec3(0.80, 0.55, 0.24), hash(room + 11.0));
        shine += lamp_light * on * windows * (0.55 + 0.45 * fract(q.y / 16.0)) * (0.7 + 0.6 * noise(q * 0.8));
        base += vec3(0.020, 0.026, 0.040);
    }
    base *= 1.0 + a.x * (grain + blotch * 1.4);
    if (show == 3) { base = vec3(0.6); shine *= 0.5; }

    float shade = sunlight(world, normalize(facing));
    float facing_sun = max(dot(n, sun_dir), 0.0);
    if (pattern == 3) facing_sun = mix(facing_sun, max((dot(n, sun_dir) + 0.6) / 1.6, 0.0), 0.7);      // light comes through leaves
    vec3 ambient = mix(bounce_color, sky_color, clamp(n.y * 0.5 + 0.55, 0.0, 1.0)) * (0.82 + 0.18 * -n.z);
    vec3 lit = ambient + sun_color * facing_sun * shade + lamplight(world, n, 0.2);

    bool ground = facing.y > 0.5 && world.z < 200.0;
    if (ground) {                         // somebody stands here
        float dark = 1.0;
        for (int i = 0; i < 9; ++i) {
            if (person[i].w == 0.0) continue;
            float lifted = person[i].y, wide = 8.5 + lifted * 0.12;
            vec2 d = (world.xz - person[i].xz - vec2(0.0, 1.0)) / vec2(wide, wide * 0.42);
            dark *= 1.0 - 0.62 * exp(-dot(d, d) * 1.1) / (1.0 + lifted * 0.06);
        }
        lit *= dark;
    }
    vec3 c = base * lit;

    float gloss = a.w;
    vec3 look = normalize(vec3(0.0, -0.7071, 0.7071));
    if (gloss > 0.0) {
        vec3 half_way = normalize(sun_dir - look);
        c += sun_color * shade * gloss * 0.35 * pow(max(dot(n, half_way), 0.0), 48.0);
        if (!ground) c += sky_color * gloss * 0.12 * (0.5 + 0.5 * sin((world.x + world.y * 1.6) * 0.09));
    }
    if (ground && fog.w > 0.0 && pass == 0) {     // wet ground and puddles
        float puddle = smoothstep(0.50, 0.60, clouds(world.xz * vec2(0.018, 0.045) + 3.0) + fog.w * 0.10);
        float wet = fog.w * mix(0.30, 1.0, puddle) * (world.z < road - 5.0 ? 0.6 : 1.0);
        c *= mix(1.0, 0.46, wet);
        if (reflection_size.x > 0.0) {
            vec2 r = gl_FragCoord.xy / reflection_size;
            r += (vec2(noise(world.xz * 0.9 + view.w * 0.6), noise(world.xz * 0.9 + 30.0 - view.w * 0.5)) - 0.5) * mix(0.010, 0.0022, puddle);
            vec3 m = texture(reflection, r).rgb;
            c += m * wet * mix(0.16, 0.50, puddle);
        }
    }
    c += shine;
    if (show == 5) {                      // every layer its own colour, every material its own shade
        float layer = float(dot_here(ivec2(floor(dot_at))).y);
        c = 0.15 + 0.85 * vec3(hash(vec2(layer, 1.0)), hash(vec2(layer, 7.0)), hash(vec2(layer, 13.0)));
        c *= 0.55 + 0.45 * hash(vec2(float(what), 3.0));
    }
    c = haze(c, world);
    if (pass == 2) c = mix(c, fog_color, smoothstep(45.0, 105.0, world.y));      // what is high up hardly shows in a puddle
    color = vec4(c, 1.0);
    surface = vec4(n * 0.5 + 0.5, 1.0);
}
