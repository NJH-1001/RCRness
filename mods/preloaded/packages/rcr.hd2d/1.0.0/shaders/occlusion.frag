// How much of the sky a surface sees: dark in corners and under things.
in vec2 uv;
uniform sampler2D depth_map, normals;
uniform vec2 texel;
uniform int samples;
out vec4 color;
void main() {
    float d = texture(depth_map, vec2(uv.x, 1.0 - uv.y)).r;
    if (d > 0.9999) { color = vec4(1); return; }
    vec3 p = unplace(uv, d), n = normalize(texture(normals, vec2(uv.x, 1.0 - uv.y)).xyz * 2.0 - 1.0);
    float turn = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) * 6.2832, dark = 0.0;
    vec3 t = normalize(abs(n.y) > 0.9 ? vec3(1, 0, 0) : cross(n, vec3(0, 1, 0))), b = cross(n, t);
    for (int i = 0; i < samples; ++i) {
        float f = (float(i) + 0.5) / float(samples), a = turn + float(i) * 2.39996, up = 0.25 + 0.65 * fract(float(i) * 0.618);
        float flat_part = sqrt(1.0 - up * up), r = mix(1.5, 13.0, f * f);
        vec3 s = p + (t * cos(a) * flat_part + b * sin(a) * flat_part + n * up) * r + n * 0.4;
        vec4 c = place(s);
        float z = mix(NEAR_Z, FAR_Z, texture(depth_map, c.xy * 0.5 + 0.5).r);
        float in_front = s.z - z;
        dark += step(0.5, in_front) * smoothstep(40.0, 10.0, in_front) * (1.0 - 0.5 * f);
    }
    color = vec4(1.0 - 0.95 * dark / float(samples));
}
