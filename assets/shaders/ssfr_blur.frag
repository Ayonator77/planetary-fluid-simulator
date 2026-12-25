#version 460 core
in vec2 TexCoords;
out float result;
uniform sampler2D u_depth, u_thickness;
uniform float u_pixelScale, u_radius;
uniform bool u_horizontal;

void main() {
    float z = texture(u_depth, TexCoords).r;
    result = z;
    if (z <= 0.0) return;

    // A lone droplet already has an analytic sphere normal. Filtering its
    // silhouette flattens the sphere and creates streaks across the specular.
    float overlap = smoothstep(1.9, 5.5, texture(u_thickness, TexCoords).r / u_radius);
    if (overlap == 0.0) return;
    vec2 axis = u_horizontal ? vec2(1,0) : vec2(0,1);
    vec2 stepUV = axis / textureSize(u_depth,0);
    int extent = int(clamp(ceil(u_pixelScale * u_radius * 1.25 / z), 2.0, 16.0));
    float sum = z, weights = 1.0;
    for (int i = -extent; i <= extent; ++i) {
        if (i == 0) continue;
        float sampleZ = texture(u_depth, TexCoords + i*stepUV).r;
        if (sampleZ <= 0.0) continue;
        float dz = (sampleZ-z) / (u_radius * 1.65);
        float dx = float(i) / extent;
        float w = exp(-2.0*dx*dx - .5*dz*dz);
        sum += sampleZ*w;
        weights += w;
    }
    result = mix(z, sum / weights, overlap);
}
