#version 460 core

layout(location = 0) in vec3 aPos;
layout(location = 1) in vec4 aNormal;
out float Elevation;

out vec3 FragPos;
out vec3 Normal;

uniform bool u_living;
uniform float u_level, u_coast;
uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;

void main(){
  vec3 pos = aPos;
  // Expose the actual bed for this shot. Raise only submerged vertices,
  // keeping the dry terrain in the other scenes unchanged.
  if (u_living) {
      float surface = max(aNormal.w, u_level);
      pos = normalize(aPos) * (1.0 + u_coast + (surface-u_coast)*.52);
  }
  FragPos = vec3(model * vec4(pos, 1.0));
  Normal = mat3(transpose(inverse(model))) * aNormal.xyz;
  Elevation = aNormal.w;
  gl_Position = projection * view * vec4(FragPos, 1.0);
}

