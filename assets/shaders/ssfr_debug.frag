#version 460 core
in vec2 TexCoords;
out vec4 FragColor;
uniform sampler2D u_depth, u_scene, u_sceneDepth, u_thickness;
uniform mat4 u_projection, u_invProjection, u_view;
uniform float u_opacity, u_floor;
uniform float u_radius, u_clarity, u_refraction, u_waves, u_time, u_atmosphere;
uniform vec3 u_waterColor;
struct PointLight { vec3 position; vec3 color; float intensity; };
uniform PointLight u_lights[8];
uniform int u_numLights;

vec3 viewPos(vec2 uv, float z) {
    vec3 ray = (u_invProjection * vec4(uv*2.0 - 1.0, -1, 1)).xyz;
    return ray * (-z / ray.z);
}

// Use central differences on continuous surfaces and one-sided ones at silhouettes.
vec3 slope(vec2 offset, vec3 p) {
    float a = texture(u_depth, TexCoords - offset).r;
    float b = texture(u_depth, TexCoords + offset).r;
    bool left = a > 0.0 && abs(a+p.z) < 2.5*u_radius;
    bool right = b > 0.0 && abs(b+p.z) < 2.5*u_radius;
    if (left && right) return viewPos(TexCoords+offset,b) - viewPos(TexCoords-offset,a);
    if (left) return p - viewPos(TexCoords-offset,a);
    return viewPos(TexCoords+offset, right ? b : -p.z) - p;
}

// Continuous 3D noise avoids seams at the poles and repeating wave grids.
vec3 hash3(vec3 p) {
    p = fract(p * vec3(.1031,.1030,.0973));
    p += dot(p, p.yxz + 33.33);
    return fract((p.xxy + p.yxx)*p.zyx) - .5;
}

vec3 noise3(vec3 p) {
    vec3 cell = floor(p);
    vec3 t = fract(p);
    t = t*t*(3.0-2.0*t);
    vec3 layers[2];
    for (int z=0; z<2; ++z) {
        vec3 q = cell + vec3(0,0,z);
        layers[z] = mix(mix(hash3(q), hash3(q+vec3(1,0,0)), t.x),
                        mix(hash3(q+vec3(0,1,0)), hash3(q+vec3(1,1,0)), t.x), t.y);
    }
    return mix(layers[0], layers[1], t.z);
}

void main() {
    float z = texture(u_depth,TexCoords).r;
    float sceneZ = texture(u_sceneDepth,TexCoords).r;
    float depth = .5 + .5 * (u_projection[3][2] / max(z,.001) - u_projection[2][2]);
    if (z <= 0.0 || depth >= sceneZ) {
        gl_FragDepth = sceneZ;
        FragColor = texture(u_scene,TexCoords);
        return;
    }
    gl_FragDepth = depth;
    vec3 p = viewPos(TexCoords,z);
    vec2 pixel = 1.0 / textureSize(u_depth,0);
    vec3 N = normalize(cross(slope(vec2(pixel.x,0),p), slope(vec2(0,pixel.y),p)));
    vec3 world = transpose(mat3(u_view)) * (p - u_view[3].xyz);
    vec3 radial = normalize(world);
    vec3 up = mat3(u_view) * radial;
    vec3 V = normalize(-p);

    // Average the water column across nearby splats. In connected pools the
    // equipotential surface is spherical, so suppress particle-scale curvature.
    vec3 sampleHere = texture(u_thickness, TexCoords).rgb;
    vec3 sums = sampleHere * 2.0;
    float footprint = u_radius * u_projection[1][1] / (z * pixel.y);
    vec2 spread = pixel * clamp(footprint * .52, 1.0, 32.0);
    for (int i=0; i<16; ++i) {
        float angle = float(i) * 2.4;
        vec2 offset = spread * sqrt((i+.5)/8.0) * vec2(cos(angle),sin(angle));
        sums += texture(u_thickness, TexCoords+offset).rgb;
    }
    float thickness = sampleHere.x;
    float column = sums.x / 18.0;
    float pool = smoothstep(.5, 2.8, column / u_radius);
    float meanRadius = 1.0 + sums.y / max(sums.x, .0001);
    // A suspended formation has its own shape, independent of the planet.
    float surface = 1.0 - smoothstep(.10,.30,meanRadius-u_floor);
    float calm = surface * pool * (1.0 - smoothstep(.05,.19,abs(length(world)-meanRadius)));

    // At a grazing angle individual splats extend past the free surface.
    // Trim their outlines at the locally measured waterline, leaving spray intact.
    float impact = length(cross(V, u_view[3].xyz));
    float waterline = meanRadius + .35 * u_radius;
    float rimWidth = 2.5 * z * pixel.y / u_projection[1][1];
    float edge = smoothstep(waterline-rimWidth, waterline+rimWidth, impact);
    float connected = smoothstep(.25, 1.5, column / u_radius);
    float silhouette = 1.0 - edge * connected * surface *
                       (1.0-smoothstep(.04,.11,abs(length(world)-meanRadius)));
    if (silhouette < .001) {
        gl_FragDepth = sceneZ;
        FragColor = texture(u_scene, TexCoords);
        return;
    }
    // Sample the wave field on the local mean sphere. This keeps ripples
    // stable as individual neighbors trade places in the surface depth pass.
    float alongRay = dot(-V, u_view[3].xyz);
    float nearSide = alongRay - sqrt(max(0.0,waterline*waterline-impact*impact));
    vec3 meanUp = normalize(-V * nearSide - u_view[3].xyz);
    up = normalize(mix(up,meanUp,calm));
    radial = transpose(mat3(u_view)) * up;
    N = normalize(mix(N, up, calm * .98));

    vec3 wind = vec3(.75, .16, -.38)*u_time;
    vec3 swell = noise3(radial * 45.0 + wind*.43);
    vec3 ripple = .65*swell + noise3(radial*143.0 + wind + swell)
                + .74*noise3(radial*318.0 - wind.yzx*1.7 + swell*1.5);
    N = normalize(N + mat3(u_view) * ripple * (.20 * u_waves));
    float fresnel = .021 + .979*pow(1.0-clamp(dot(N,V),0.0,1.0),5.0);
    // Estimate the depth to the visible bed, excluding the overlap between
    // neighboring splats. Peaks stay shallower and brighter than basins.
    float bed = u_projection[3][2] / (2.0*sceneZ - 1.0 + u_projection[2][2]);
    float path = max(.018, bed / V.z - nearSide);
    float optical = mix(log(1.0 + column * 2.8)*.63, min(1.7, path*10.0),
                        calm * smoothstep(.18,.65,dot(V,up))) / u_clarity;

    // Reject refraction through a foreground ridge or over the edge of the image.
    vec2 bend = -N.xy * vec2(u_projection[0][0], u_projection[1][1]);
    vec2 uv = TexCoords + bend * u_refraction * min(.09,column*.12) / z;
    if (any(lessThan(uv,vec2(0))) || any(greaterThan(uv,vec2(1))) ||
        texture(u_sceneDepth,uv).r < depth) uv = TexCoords;
    vec3 background = texture(u_scene,uv).rgb;
    vec3 transmission = exp(-vec3(5.6,2.5,1.7)*optical);

    vec3 R = transpose(mat3(u_view)) * reflect(-V,N);
    vec3 reflection = mix(vec3(.07,.18,.28),vec3(.46,.71,.88),smoothstep(-.45,.55,R.y));
    reflection += .24 * noise3(R*4.0 + wind*.035).x;
    vec3 illumination = vec3(.25,.31,.40);
    vec3 glint = vec3(0);
    for (int i=0; i<u_numLights; ++i) {
        vec3 delta = (u_view*vec4(u_lights[i].position,1)).xyz - p;
        float d = max(length(delta),.001);
        vec3 L = delta/d;
        vec3 energy = u_lights[i].color * u_lights[i].intensity/(1.0+.09*d+.032*d*d);
        illumination += energy * (.12 + .68*max(dot(N,L),0.0));
        float nh = max(dot(N,normalize(L+V)),0.0);
        glint += energy * (pow(nh,920.0)*.88 + pow(nh,95.0)*.052);
    }
    vec3 scatter = u_waterColor + vec3(.015,.42,.25) * exp(-optical*2.7);
    vec3 liquid = mix(scatter * illumination, background, transmission);
    vec3 color = mix(liquid, reflection, fresnel) + glint;
    float horizon = pow(1.0-clamp(dot(up,V),0.0,1.0), 3.0);
    color += vec3(.14,.38,.73) * horizon * illumination * u_atmosphere * pool * surface;
    // Aerated crests follow high-speed water at the leading edge of a surge.
    float motion = sums.z / max(.0001,sums.x);
    float bubbles = noise3(world*26.0 + wind*.5).x + .64*noise3(world*85.0 + wind*1.3).y
                  + .35*noise3(world*203.0).x;
    float froth = motion * smoothstep(.12,.74,bubbles + .38*(1.0-pool) + .15);
    color = mix(color, vec3(.78,.96,1.0) * (.48+.52*illumination), froth);
    color += (1.0-surface) * (vec3(.035,.20,.25)*fresnel + vec3(.015,.07,.095));
    vec3 excess = max(color - .75, 0.0);
    color = min(color,vec3(.75)) + .25*(1.0-exp(-4.0*excess));
    // Feather connected shorelines across the kernel instead of tracing each splat.
    float coverage = smoothstep(0.0, u_radius*.55, thickness);
    float shoreline = smoothstep(.26, 2.3, column / u_radius);
    coverage *= mix(.24, 1.0, shoreline);
    FragColor = vec4(mix(texture(u_scene,TexCoords).rgb,mix(background,color,coverage),silhouette*u_opacity),1);
}
