#version 460 core
in vec2 TexCoords;
out vec4 FragColor;
uniform mat4 u_invProjection, u_invView;
uniform float u_radius, u_atmosphere;
uniform bool u_stars;
struct PointLight { vec3 position; vec3 color; float intensity; };
uniform PointLight u_lights[8];
uniform int u_numLights;

float hash(vec3 p) {
    p = fract(p * vec3(.1031, .1030, .0973));
    p += dot(p, p.yxz + 33.33);
    return fract((p.x + p.y) * p.z);
}

void main() {
    vec3 eye = u_invView[3].xyz;
    vec3 ray = normalize(mat3(u_invView) * (u_invProjection * vec4(TexCoords * 2.0 - 1.0, 1, 1)).xyz);
    vec3 tangent = eye - ray * dot(ray, eye);
    float altitude = max(length(tangent) - u_radius, 0.0);
    vec3 sky = mix(vec3(.009, .017, .039), vec3(.036, .067, .112), .5 + .5 * ray.y);
    if (u_stars) {
        // World-space cells keep the star field fixed as the camera orbits.
        vec3 grid = ray * 230.0;
        float seed = hash(floor(grid));
        float d = length(fract(grid) - .5);
        float star = (1.0 - smoothstep(.02, .32, d)) * pow(seed, 32.0);
        sky += mix(vec3(.58,.8,1), vec3(1,.87,.68), hash(floor(grid)+27.0)) * star;
    }
    vec3 light = vec3(.15);
    for (int i = 0; i < u_numLights; ++i) {
        vec3 L = normalize(u_lights[i].position - tangent);
        light += u_lights[i].color * u_lights[i].intensity * .4 *
                 smoothstep(-.55, .85, dot(tangent, L));
    }
    float halo = .42 * exp(-altitude * 38.0) + .105 * exp(-altitude * 8.0);
    sky += vec3(.22, .59, 1.0) * light * halo * u_atmosphere;
    FragColor = vec4(sky, 1);
}
