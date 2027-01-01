layout(location = 0) in vec3 at;
layout(location = 1) in vec2 uv;
layout(location = 2) in vec3 normal;
layout(location = 3) in uint material;
uniform vec4 material_b[16];      // pattern, glow, sway, softness
uniform mat4 sun_matrix;
uniform int pass;                 // 0 picture, 1 shadow map, 2 mirrored in the ground
out vec3 world;
out vec2 dot_at;
out vec3 facing;
flat out uint what;
void main() {
    vec3 p = at;
    float sway = material_b[material].z;
    if (sway > 0.0) p.x += sway * (sin(view.w * 1.1 + p.x * 0.05 + p.y * 0.09) + 0.5 * sin(view.w * 2.7 + p.x * 0.23 + p.z * 0.3));
    world = p; dot_at = uv; facing = normal; what = material;
    if (pass == 1) gl_Position = sun_matrix * vec4(p, 1.0);
    else gl_Position = place(pass == 2 ? vec3(p.x, -p.y, p.z) : p);
}
