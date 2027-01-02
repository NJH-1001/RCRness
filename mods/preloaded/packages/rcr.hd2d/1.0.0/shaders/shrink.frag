in vec2 uv;
uniform sampler2D source;
uniform vec2 texel;
uniform vec2 knee;                // threshold; 0: plain copy
out vec4 color;
void main() {
    vec2 p = vec2(uv.x, 1.0 - uv.y);
    vec4 c = texture(source, p) * 0.25;       // alpha: 0 in the console's black bars
    for (int i = 0; i < 4; ++i) c += texture(source, p + (vec2(i & 1, i >> 1) * 2.0 - 1.0) * texel) * 0.1875;
    if (knee.x > 0.0) { float l = max(c.r, max(c.g, c.b)); c *= smoothstep(knee.x, knee.x + knee.y, l); c = min(c, vec4(8)); }
    color = c;
}
