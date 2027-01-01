// Sunlight made visible by haze: walk into the picture and ask the shadow map at every step.
in vec2 uv;
uniform sampler2D depth_map;
uniform int samples;
uniform float amount;
out vec4 color;
void main() {
    float end = min(mix(NEAR_Z, FAR_Z, texture(depth_map, vec2(uv.x, 1.0 - uv.y)).r), 300.0), begin = 20.0;
    float line = 237.0 - uv.y * 240.0, jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    float sum = 0.0;
    for (int i = 0; i < samples; ++i) {
        float z = mix(begin, end, (float(i) + jitter) / float(samples));
        vec3 p = vec3((uv.x - 0.5) * view.y / parallax(z) + middle(), line - z, z);
        vec4 s = sun_matrix * vec4(p, 1.0);
        float lit = texture(shadow_map, s.xyz * 0.5 + 0.5);
        if (any(greaterThan(abs(s.xyz), vec3(0.998)))) lit = 1.0;
        float thick = 0.6 + 0.8 * noise(p.xz * 0.03 + vec2(view.w * 0.12, p.y * 0.03));
        sum += lit * thick * exp(-abs(p.y - 20.0) * 0.012);
    }
    color = vec4(sum / float(samples) * max(end - begin, 0.0) * 0.004 * amount);
}
