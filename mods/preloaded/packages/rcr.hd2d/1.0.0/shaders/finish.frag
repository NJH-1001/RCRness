in vec2 uv;
uniform sampler2D picture, depth_map, occlusion, air, bloom, soft, over;
uniform vec3 sun_color;
uniform vec4 amount;              // occlusion, air, bloom, blur
uniform vec4 grade;               // exposure, saturation, contrast, vignette
uniform vec3 tint;
uniform vec2 dark;                // behind the status bar, behind messages
uniform vec2 field;               // first and last line of the scenery; black beyond, as on the console
uniform int show;                 // 0 picture, 1 depth, 2 normals, 3 light, 4 occlusion, 5 layers
uniform sampler2D normals;
out vec4 color;
vec3 to_srgb(vec3 c) { return mix(c * 12.92, 1.055 * pow(max(c, vec3(0)), vec3(1.0 / 2.4)) - 0.055, step(0.0031308, c)); }
// Straight up to 0.8, so an evenly lit dot keeps the console's colour; only highlights are bent.
vec3 shoulder(vec3 c) { const float s = 0.80; vec3 over = max(c - s, 0.0); return min(c, vec3(s)) + (1.0 - s) * over / (over + (1.0 - s)); }
void main() {
    vec2 p = vec2(uv.x, 1.0 - uv.y);
    float d = texture(depth_map, p).r, z = mix(NEAR_Z, FAR_Z, d), line = uv.y * 240.0;
    vec3 c = texture(picture, p).rgb;
    float inside = step(field.x, line) * step(line, field.y), bars = step(1.0, field.x);
    float far = smoothstep(150.0, 330.0, z), tilt = (1.0 - bars) * (smoothstep(40.0, 0.0, line) + smoothstep(196.0, 240.0, line));
    float blurred = clamp(far * 0.55 + tilt, 0.0, 1.0) * amount.w * inside;
    vec4 dim = texture(soft, p);
    c = mix(c, dim.rgb / max(dim.a, 0.05), blurred);
    float ao = mix(1.0, texture(occlusion, p).r, amount.x * (d > 0.9999 ? 0.0 : 1.0));
    c *= mix(vec3(ao), vec3(1), 0.15 * (1.0 - ao));
    c += texture(air, p).r * amount.y * sun_color * inside;
    c = mix(c, texture(bloom, p).rgb, amount.z * inside);
    c *= grade.x * tint;
    float l = luma(c);
    c = max(mix(vec3(l), c, grade.y), 0.0);
    c = shoulder(c);
    c = to_srgb(c);
    c = mix(c, c * c * (3.0 - 2.0 * c), grade.z);
    vec2 v = vec2(uv.x * 2.0 - 1.0, (line - field.x) / (field.y - field.x) * 2.0 - 1.0);
    v.y = clamp(v.y, -1.0, 1.0);
    c *= 1.0 - grade.w * dot(v * v, vec2(0.22, 0.30));
    c *= 1.0 - dark.x * smoothstep(40.0, 10.0, line) - dark.y * smoothstep(186.0, 204.0, line);
    if (show == 1) c = vec3(1.0 - clamp((z - 40.0) / 300.0, 0.0, 1.0));
    if (show == 2) c = texture(normals, p).rgb;
    if (show == 3 || show == 5) c = to_srgb(texture(picture, p).rgb);
    if (show == 4) c = vec3(texture(occlusion, p).r);
    if (show != 0) c *= inside;
    // bars and words: the console's own dots, their edges smoothed over one screen pixel
    vec2 o_at = uv * vec2(textureSize(over, 0)) - 0.5, i = floor(o_at), f = clamp((o_at - i - 0.5) / max(fwidth(o_at), vec2(1e-4)) + 0.5, 0.0, 1.0);
    ivec2 o_last = textureSize(over, 0) - 1;
    vec4 o = vec4(0);
    for (int k = 0; k < 4; ++k) {
        vec2 s = vec2(k & 1, k >> 1), m = mix(1.0 - f, f, s);
        vec4 t = texelFetch(over, clamp(ivec2(i + s), ivec2(0), o_last), 0);
        o += vec4(t.rgb * t.a, t.a) * m.x * m.y;
    }
    c = c * (1.0 - o.a) + o.rgb;
    c += (fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) - 0.5) / 255.0;
    color = vec4(c, 1);
}
