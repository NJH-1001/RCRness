#version 330 core
// World units are the console's dots: x along the street, y height, z away from the viewer.
uniform vec4 view;        // world x of the left edge, width, strength of depth, time in seconds
const float NEAR_Z = -100.0, FAR_Z = 700.0;
// Everything keeps its line on the picture. Things further back move less when the street scrolls.
float parallax(float z) { return 1.0 / (1.0 + view.z * (0.35 * (clamp(z, -60.0, 113.0) - 80.0) + max(z - 113.0, 0.0)) * 0.001); }
float middle() { return view.x + view.y * 0.5; }
vec4 place(vec3 p) {
    return vec4((p.x - middle()) * parallax(p.z) / (view.y * 0.5), 1.0 - (237.0 - p.y - p.z) / 120.0,
                (p.z - NEAR_Z) / (FAR_Z - NEAR_Z) * 2.0 - 1.0, 1.0);
}
vec3 unplace(vec2 uv, float depth) {       // uv from the top left
    float z = mix(NEAR_Z, FAR_Z, depth);
    return vec3((uv.x - 0.5) * view.y / parallax(z) + middle(), 237.0 - uv.y * 240.0 - z, z);
}
float hash(vec2 p) { vec3 q = fract(vec3(p.xyx) * 0.1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
uniform sampler2D noise_map, clouds_map;      // made when the game starts
float noise(vec2 p) {
    vec2 i = floor(p), f = p - i;
    return textureLod(noise_map, (i + f * f * (3.0 - 2.0 * f) + 0.5) / 256.0, 0.0).r;
}
float clouds(vec2 p) { return textureLod(clouds_map, p / 64.0 + 0.5 / 1024.0, 0.0).r; }      // four layers of the same
float luma(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }
