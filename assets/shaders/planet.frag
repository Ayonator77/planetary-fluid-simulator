#version 460 core
out vec4 FragColor;
in vec3 FragPos, Normal;
in float Elevation;
uniform vec3 u_eye;
uniform bool u_living;
uniform float u_level, u_coast, u_fill, u_waves;
uniform sampler2D u_rivers;
uniform float u_floor, u_amplitude, u_atmosphere, u_clouds, u_time;
struct PointLight { vec3 position; vec3 color; float intensity; };
uniform PointLight u_lights[8];
uniform int u_numLights;

float hash(vec3 p) {
    p = fract(p * .1031);
    p += dot(p, p.yxz + 33.33);
    return fract((p.x + p.y) * p.z);
}

float noise(vec3 p) {
    vec3 i = floor(p), f = fract(p);
    f = f*f*(3.0 - 2.0*f);
    vec2 result;
    for (int z = 0; z < 2; ++z) {
        vec3 q = i + vec3(0,0,z);
        result[z] = mix(mix(hash(q), hash(q+vec3(1,0,0)), f.x),
                        mix(hash(q+vec3(0,1,0)), hash(q+vec3(1,1,0)), f.x), f.y);
    }
    return mix(result.x, result.y, f.z);
}

float fbm(vec3 p) {
    return .52*noise(p) + .27*noise(p*2.13) + .14*noise(p*4.27) + .07*noise(p*8.71);
}

void main() {
    vec3 up = normalize(FragPos);
    vec3 V = normalize(u_eye - FragPos);
    vec3 terrain = normalize(Normal);
    float grain = fbm(up * 57.0) - .5;
    float climate = fbm(up * 5.0);
    float h = (Elevation - u_floor) / max(u_amplitude, .025) + grain * .15;
    float slope = 1.0 - max(dot(up, terrain), 0.0);
    float latitude = abs(up.y);
    float dry = smoothstep(.44,.72,climate + grain*.18 - latitude*.1);
    vec3 land = mix(vec3(.095,.29,.19), vec3(.46,.57,.26), climate);
    land = mix(land, vec3(.68,.48,.28), dry);
    // Unfilled basins expose mineral soil and patches of grass.
    vec3 soil = mix(vec3(.43,.28,.17), vec3(.77,.63,.39), climate + grain*.45);
    land = mix(soil, land, smoothstep(-.58,.12,h + .24*grain));
    float rock = smoothstep(.28,.68,h + slope*2.7 + grain*.33);
    land = mix(land, vec3(.42,.405,.38) + grain*.28, rock);
    float snow = smoothstep(.61,.83,h + .34*pow(latitude,4.0) + grain*.36 - slope*.7);
    land = mix(land, vec3(.9,.94,.96), snow);
    land *= 1.0 + grain * .68;

    float wet = 0.0;
    vec3 rippled = up;
    if (u_living) {
        float relief = max(u_amplitude, .001);
        float coast = (Elevation-u_coast)/relief;
        float coastDetail = (fbm(up*19.0)-.5)*.24 + grain*.23 + (fbm(up*240.)-.5)*.096;
        float depth = (u_level-Elevation)/relief - coastDetail;
        float sea = smoothstep(-.014,.014,depth)*smoothstep(0.0,.015,u_fill);

        // Sample the runoff mask on the sphere. A small continuous warp
        // softens the straight mesh edges without separating tributaries.
        vec3 flow = normalize(up + .009*(vec3(noise(up*88.0),noise(up.yzx*97.0),
                                                noise(up.zxy*96.0))-.5));
        vec2 uv = vec2(atan(flow.z,flow.x)*.15915494,asin(clamp(flow.y,-1.0,1.0))*.31830989)+.5;
        float channel = texture(u_rivers,uv).r;
        float river = smoothstep(.035,.85,channel)*smoothstep(.34,.85,u_fill);

        // Vegetation spreads out from the lowlands as the rain arrives.
        float moisture = smoothstep(.01,.65,u_fill);
        vec3 grass = mix(vec3(.06,.225,.115),vec3(.32,.45,.16),climate);
        grass = mix(grass,vec3(.70,.52,.28),dry*(1.0-river));
        vec3 lowland = mix(soil,grass,moisture);
        lowland = mix(lowland,vec3(.67,.58,.39),smoothstep(-.045,-.014,depth)*moisture);
        float granite = smoothstep(.20,.68,coast+slope*1.8+grain*.28);
        float ice = smoothstep(.50,.76,coast + .55*pow(latitude,5.0) + grain*.32 - .55*slope);
        land = mix(lowland,vec3(.41,.39,.35)+grain*.21,granite);
        land = mix(land,vec3(.89,.93,.97),ice) * (1.0+grain*.61);

        float shelf = exp(-max(depth,0.0)*9.5);
        vec3 ocean = mix(vec3(.009,.083,.195),vec3(.012,.33,.44),shelf);
        ocean += vec3(.056,.11,.105)*pow(shelf,4.0);
        ocean *= .84 + climate*.31 + grain*.15;
        land = mix(land,vec3(.025,.27,.39)+grain*.18,river);
        land = mix(land,ocean,sea);
        wet = max(sea,river);
        vec3 wave = up*178.0 + vec3(.61,.14,-.48)*u_time;
        vec3 ripple = vec3(noise(wave),noise(wave.yzx*1.3),noise(wave.zxy*1.7))-.5;
        rippled = normalize(up + ripple*.16*u_waves);
        terrain = normalize(mix(terrain,rippled,wet));
    }

    float rim = pow(1.0 - clamp(dot(V,up),0.0,1.0), 3.0);
    // Slowly advect a thin, broken layer of high cloud around the polar axis.
    float a = u_time*.008;
    vec3 q = up;
    q.xz = mat2(cos(a),sin(a),-sin(a),cos(a)) * q.xz;
    q.y *= 1.7;
    float cloud = smoothstep(.54,.76,fbm(q*9.0 + 3.5*fbm(q*3.2)) + .16*grain) * u_clouds;
    if (u_living) {
        float storm = smoothstep(2.0,7.0,u_time)*(1.0-smoothstep(10.0,19.0,u_time));
        cloud = clamp(cloud*(.52 + .91*u_fill + 2.0*storm),0.0,.9);
    }
    vec3 highlights = vec3(0);
    vec3 diffuse = vec3(.13,.19,.28);
    vec3 sky = vec3(.12,.18,.27);
    for (int i=0; i<u_numLights; ++i) {
        vec3 delta = u_lights[i].position - FragPos;
        float d = max(length(delta), .001);
        vec3 L = delta/d;
        vec3 energy = u_lights[i].color * u_lights[i].intensity/(1.0+.09*d+.032*d*d);
        float day = smoothstep(-.18,.16,dot(up,L));
        diffuse += energy * day * (.08 + max(dot(terrain,L),0.0));
        if (wet > 0.0) {
            float halfDot = max(dot(rippled,normalize(V+L)),0.0);
            highlights += energy * day * (.92*pow(halfDot,690.0)+.12*pow(halfDot,65.0));
        }
        sky += energy * smoothstep(-.4,.9,dot(up,L));
    }
    vec3 color = mix(land, vec3(.95,.98,1), cloud) * diffuse;
    color += wet * (1.0-cloud) * (highlights + vec3(.13,.27,.39)*sky*rim);
    color += u_atmosphere * vec3(.19,.48,.87)*sky*(rim*.49 + .025);
    // Soft shoulder preserves detail in snow and sunlit cloud banks.
    vec3 excess = max(color - .68, 0.0);
    color = min(color, vec3(.68)) + .32*(1.0-exp(-excess/.32));
    FragColor = vec4(color,1.0);
}
