// One upright plane for each person, standing at his depth in the street.
uniform vec4 where;               // x, height, z, cell
uniform vec4 reach;               // used part of the cell: left, top, right, bottom (from the feet, up is positive)
uniform mat4 sun_matrix;
uniform int pass;
out vec3 world;
out vec2 cell_at;
void main() {
    vec2 k = vec2(gl_VertexID & 1, gl_VertexID >> 1);
    vec2 o = vec2(mix(reach.x, reach.z, k.x), mix(reach.y, reach.w, k.y));
    world = vec3(where.x + o.x, where.y + o.y, where.z);
    cell_at = vec2(where.w * 128.0 + 64.0 + o.x, 80.0 - o.y);
    if (pass == 1) { gl_Position = sun_matrix * vec4(world, 1.0); return; }
    // the feet are where the ground puts them; the figure keeps its size however far away
    vec4 p = place(vec3(where.x, pass == 2 ? -world.y : world.y, where.z));
    p.x += o.x / (view.y * 0.5);
    gl_Position = p;
}
