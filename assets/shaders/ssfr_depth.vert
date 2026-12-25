#version 460 core

layout(location = 0) in vec4 aPos; // xyz = position, w = density

layout(location = 1) in vec3 aPrevious;
layout(location = 2) in vec3 aVelocity;
uniform bool u_spray, u_rain;
uniform float u_interpolation, u_floor;
uniform float u_kernel;
uniform mat4 view;
uniform mat4 projection;
uniform float u_particleRadius;
uniform float u_height;

out vec3 v_ViewPos;
out float v_Radius, v_Altitude, v_Foam, v_Spray;

void main() {
    vec3 position = mix(aPrevious, aPos.xyz, u_interpolation);
    float clearance = length(position) - u_floor;
    vec4 viewPos = view * vec4(position, 1.0);
    v_ViewPos = viewPos.xyz;
    v_Altitude = length(position) - 1.0;
    // Render sparse, airborne samples as fine spray. Inside a pool the
    // overlapping footprints estimate a continuous surface.
    // Poly6 self density is 315 / (64*pi*h^3). A particle with only its own
    // contribution has no nearby surface to reconstruct, even at ground level.
    float density = aPos.w * pow(u_kernel, 3.0);
    float connected = smoothstep(1.60, 3.15 + smoothstep(.03,.105,clearance), density);
    float speed = length(aVelocity);
    v_Foam = smoothstep(.6,3.2,speed) * (1.0-smoothstep(.06,.32,clearance));
    v_Spray = (1.0 - smoothstep(.04,.72,connected)) * smoothstep(.35,2.8,speed);
    if (u_rain) v_Spray = smoothstep(.2,1.5,speed) * smoothstep(.0,.07,clearance);
    v_Radius = u_particleRadius * (u_spray ? .14 : mix(.33, 1.0, connected));

    if (u_rain) v_Radius = .0045;
    gl_Position = projection * viewPos;
    if (u_spray ? v_Spray <= .001 : connected < .22) gl_Position = vec4(2,2,2,1);

    // Dynamically scale the point size based on projection matrix and camera distance
    gl_PointSize = (projection[1][1] * v_Radius * u_height) / -viewPos.z;
}