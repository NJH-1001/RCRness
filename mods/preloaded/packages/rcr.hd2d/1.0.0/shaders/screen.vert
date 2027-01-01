out vec2 uv;                      // from the top left
void main() { vec2 k = vec2(gl_VertexID & 1, gl_VertexID >> 1); uv = vec2(k.x, 1.0 - k.y); gl_Position = vec4(k * 2.0 - 1.0, 0.99999, 1.0); }
