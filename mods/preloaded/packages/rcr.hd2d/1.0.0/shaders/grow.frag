in vec2 uv;
uniform sampler2D source;
uniform vec2 texel;
uniform float weight;
out vec4 color;
void main() {
    vec2 p = vec2(uv.x, 1.0 - uv.y);
    vec3 c = texture(source, p).rgb * 4.0;
    for (int i = -1; i < 2; i += 2) {
        c += texture(source, p + vec2(i, 0) * texel).rgb * 2.0 + texture(source, p + vec2(0, i) * texel).rgb * 2.0;
        c += texture(source, p + vec2(i, i) * texel).rgb + texture(source, p + vec2(i, -i) * texel).rgb;
    }
    color = vec4(c / 16.0 * weight, 1);
}
