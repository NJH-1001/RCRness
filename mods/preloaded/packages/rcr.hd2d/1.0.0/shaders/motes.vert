// Dust in the light, now and then a leaf, and rain with its splashes. Nothing is stored: a mote's place follows from its number and the time.
uniform vec2 picture;             // pixels
uniform float leaves, drops;
out vec2 k;
out float shine;
flat out int leaf;
out vec3 world;
void main() {
    float id = float(gl_InstanceID), t = view.w;
    k = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2.0 - 1.0;
    leaf = gl_InstanceID < int(leaves) ? 1 : gl_InstanceID < int(leaves + drops) ? 2 + (gl_InstanceID & 1) : 0;
    vec4 r = vec4(hash(vec2(id, 1.3)), hash(vec2(id, 7.9)), hash(vec2(id, 3.1)), hash(vec2(id, 9.7)));
    if (leaf >= 2) {
        float span = view.y + 80.0, z = mix(45.0, 200.0, r.z * r.z), age = fract(r.y + t * (1.5 + 0.4 * r.w)), turn = floor(r.y + t * (1.5 + 0.4 * r.w));
        float x = mod(hash(vec2(id, turn)) * span * 5.0 - view.x, span) + view.x - 40.0;
        world = leaf == 2 ? vec3(x - (1.0 - age) * 16.0, 200.0 * (1.0 - age), z) : vec3(x, 0.2, mix(46.0, 110.0, r.z));
        shine = leaf == 2 ? 0.55 : (1.0 - age);
        vec4 q = place(world);
        vec2 s = leaf == 2 ? vec2(k.x * 0.22 + k.y * -0.55, k.y * 7.0) : k * vec2(3.4, 1.5) * (0.25 + age);
        gl_Position = q + vec4(s / vec2(view.y * 0.5, 120.0), 0, 0);
        return;
    }
    float span = view.y + 120.0, speed = leaf == 1 ? 14.0 + 10.0 * r.w : 2.0 + 3.0 * r.w;
    float x = mod(r.x * span * 7.0 + t * speed - view.x, span) + view.x - 60.0;
    float fall = leaf == 1 ? fract(r.y + t * (0.05 + 0.04 * r.z)) : r.y;
    world = vec3(x + sin(t * 0.7 + id) * 5.0, leaf == 1 ? 95.0 * (1.0 - fall) : 4.0 + 90.0 * fall + 4.0 * sin(t * 0.5 + id * 2.0), mix(50.0, 150.0, r.z));
    shine = leaf == 1 ? 1.0 : 0.35 + 0.65 * pow(0.5 + 0.5 * sin(t * (0.6 + r.w) + id * 5.0), 3.0);
    vec4 p = place(world);
    vec2 size = leaf == 1 ? vec2(1.5, 0.9 + 0.5 * sin(t * 3.0 + id)) : vec2(0.45 + 0.35 * r.w);
    vec2 o = k * size;
    if (leaf == 1) { float a = t * 1.5 + id; o = mat2(cos(a), sin(a), -sin(a), cos(a)) * o; }
    gl_Position = p + vec4(o / vec2(view.y * 0.5, 120.0), 0, 0);
}
