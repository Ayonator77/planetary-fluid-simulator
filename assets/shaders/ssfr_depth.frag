#version 460 core
in vec3 v_ViewPos;
in float v_Radius, v_Altitude, v_Foam, v_Spray;
out vec4 result;
uniform bool u_spray;
uniform float u_opacity;
uniform mat4 projection;
uniform sampler2D u_sceneDepth;
uniform bool u_thickness;

void main() {
    vec2 p = gl_PointCoord * 2.0 - 1.0;
    float r2 = dot(p, p);
    if (r2 >= 1.0) discard;
    if (u_spray) {
        gl_FragDepth = gl_FragCoord.z;
        result = vec4(.62,.88,1.0, .38 * v_Spray * (1.0-r2) * u_opacity);
        return;
    }
    float chord = sqrt(1.0 - r2) * v_Radius;
    float front = -v_ViewPos.z - chord;
    float sceneZ = texelFetch(u_sceneDepth, ivec2(gl_FragCoord.xy), 0).r;
    float limit = projection[3][2] / (2.0 * sceneZ - 1.0 + projection[2][2]);
    if (front <= 0.0 || front >= limit) discard;
    gl_FragDepth = .5 + .5 * (projection[3][2] / front - projection[2][2]);
    // The second additive channel accumulates height weighted by chord length.
    float path = min(2.0 * chord, limit - front);
    result = u_thickness ? vec4(path, path*v_Altitude, path*v_Foam, 0) : vec4(front, 0, 0, 1);
}
